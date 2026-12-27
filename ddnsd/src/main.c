// SPDX-License-Identifier: GPL-2.0-only
// SPDX-FileCopyrightText: 2026 misal1337

/*
 * ddnsd: keeps names at Dynamic DNS providers pointed at the stick's address
 * on the internet, IPv4 and IPv6 each by itself, and gets the panel a
 * certificate for one of them (README.rst).
 *
 * It reads /run/onu-ddns, the settings, once, as onu-config starts it again
 * after a change, and /run/onu-conns, the connections that are up, which
 * onu-apply writes, every few seconds. An address the internet does not
 * reach, private or behind the operator's NAT, is told to no one: the name
 * waits until the connection has a public one. What became of each is in
 * /run/ddnsd/state, a line for each family and the certificate:
 *
 *   ID v4|v6|cert ok|waiting|private|working|failed TIME ADDRESS|- [WHY]
 */

#include <arpa/inet.h>
#include <fcntl.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "acme.h"
#include "conf.h"
#include "text.h"

#define CONF "/run/onu-ddns"
#define CONNS_FILE "/run/onu-conns"
#define STATE "/run/ddnsd/state"
#define OWN "/run/ddnsd/own"
#define CALL "/usr/lib/onu/onu-call ddns_cert -"

#define LOOK_S 10
/* An address is told again after three days, as a provider may forget a name that is silent. */
#define AGAIN_S (3 * 86400)
#define RETRY_S 60
#define RETRY_MAX_S 3600
/* A certificate is renewed this long before its end. */
#define RENEW_S (20 * 86400)
#define CERT_RETRY_S 3600
#define CERT_RETRY_MAX_S 86400
/* No clock that is right is before this: December 2026. */
#define CLOCK_MIN 1798329600

enum { V4, V6, CERT, KINDS };

struct state {
	const char *what;
	int64_t at;		/* the time of it, 0 while it is not known */
	char addr[64];
	char why[200];
	time_t next;		/* when to try again, by the steady clock */
	int wait_s;
	bool asked;		/* the name was looked up, once */
};

static struct entry g_entries[ENTRIES];
static struct state g_state[ENTRIES][KINDS];
static int g_n;
/* What the stick's clock lacks to the time a public server gave. */
static int64_t g_ahead;

static time_t steady(void)
{
	struct timespec ts;

	clock_gettime(CLOCK_MONOTONIC, &ts);
	return ts.tv_sec;
}

static int64_t now(void)
{
	int64_t t = time(NULL);

	return t >= CLOCK_MIN ? t : t + g_ahead;
}

static size_t slurp(const char *path, char *out, size_t cap)
{
	size_t n = 0;
	FILE *f = fopen(path, "r");

	if (f) {
		n = fread(out, 1, cap - 1, f);
		fclose(f);
	}
	out[n] = '\0';
	return n;
}

static void write_state(void)
{
	static const char *const kinds[] = { "v4", "v6", "cert" };
	static char last[4096], text[4096];
	struct text t = TEXT(text);
	FILE *f;

	text[0] = '\0';
	for (int i = 0; i < g_n; i++)
		for (int k = 0; k < KINDS; k++) {
			const struct state *s = &g_state[i][k];

			if (s->what)
				text_addf(&t, "%d %s %s %lld %s%s%s\n", g_entries[i].id, kinds[k],
					  s->what, (long long)s->at, *s->addr ? s->addr : "-",
					  *s->why ? " " : "", s->why);
		}
	if (!strcmp(last, text))
		return;
	f = fopen(STATE ".new", "w");
	if (!f)
		return;
	fputs(text, f);
	if (!fclose(f) && !rename(STATE ".new", STATE))
		memcpy(last, text, sizeof(last));
}

static void say(int i, int k, const char *what, const char *addr, const char *why)
{
	struct state *s = &g_state[i][k];

	s->what = what;
	s->at = now() >= CLOCK_MIN ? now() : 0;
	snprintf(s->addr, sizeof(s->addr), "%s", addr ? addr : "");
	snprintf(s->why, sizeof(s->why), "%s", why ? why : "");
	write_state();
	if (strcmp(what, "working"))
		printf("ddnsd: %s: %s: %s%s%s\n", g_entries[i].host,
		       k == CERT ? "certificate" : k == V6 ? "IPv6" : "IPv4", what,
		       *s->why ? ": " : "", s->why);
	fflush(stdout);
}

/* The first public IPv6 address of the interface @name, or NULL. */
static const char *address6(const struct ifaddrs *all, const char *name)
{
	static char ip[INET6_ADDRSTRLEN];

	for (const struct ifaddrs *a = all; a; a = a->ifa_next) {
		if (!a->ifa_addr || a->ifa_addr->sa_family != AF_INET6 || strcmp(a->ifa_name, name))
			continue;
		inet_ntop(AF_INET6, &((const struct sockaddr_in6 *)(const void *)
				      a->ifa_addr)->sin6_addr, ip, sizeof(ip));
		if (public6(ip))
			return ip;
	}
	return NULL;
}

/* The address of family @k of the connection: its own, or for IPv6 its network's. */
static bool address_of(const struct conn_up *c, int k, char *out, size_t cap)
{
	const char *ip = NULL;
	struct ifaddrs *all;

	if (k == V4) {
		snprintf(out, cap, "%s", c->way.addr);
		return public4(out);
	}
	out[0] = '\0';
	if (getifaddrs(&all))
		return false;
	ip = address6(all, c->way.iface);
	for (int i = 0; !ip && i < c->nlan; i++)
		ip = address6(all, c->lan[i]);
	if (ip)
		snprintf(out, cap, "%s", ip);
	freeifaddrs(all);
	return ip;
}

/* The connection @e goes by for family @k: the one it names, or the first with an address. */
static const struct conn_up *conn_for(const struct entry *e, int k, const struct conn_up *c, int n)
{
	const struct conn_up *first = NULL;
	char ip[64];

	for (int i = 0; i < n; i++) {
		if (*e->conn && strcmp(e->conn, c[i].name))
			continue;
		if (!first)
			first = &c[i];
		if (address_of(&c[i], k, ip, sizeof(ip)))
			return &c[i];
	}
	return first;
}

/* Whether the time is known, asked of the internet when the stick's clock is not set. */
static bool timed(const struct way *w)
{
	static time_t next;
	int64_t t;

	if (now() >= CLOCK_MIN)
		return true;
	if (steady() < next)
		return false;
	next = steady() + RETRY_S;
	t = net_time(w);
	if (t < CLOCK_MIN)
		return false;
	g_ahead = t - time(NULL);
	return true;
}

static void later(struct state *s, int first, int most)
{
	s->wait_s = s->wait_s ? 2 * s->wait_s : first;
	if (s->wait_s > most)
		s->wait_s = most;
	s->next = steady() + s->wait_s;
}

static void look(int i, int k, const struct conn_up *conns, int n)
{
	const struct entry *e = &g_entries[i];
	struct state *s = &g_state[i][k];
	const struct conn_up *c = conn_for(e, k, conns, n);
	char ip[64] = "", why[200] = "", at[4][NET_NAME_MAX + 2];
	bool changed;

	if (!c || !address_of(c, k, ip, sizeof(ip))) {
		const char *what = c && *ip ? "private" : "waiting";

		if (!s->what || strcmp(s->what, what) || strcmp(s->addr, ip))
			say(i, k, what, ip, !c ? "the connection is down" : *ip ?
			    "the internet does not reach this address" :
			    "the connection has no public address");
		s->next = 0;
		s->wait_s = 0;
		return;
	}
	changed = !s->what || strcmp(s->addr, ip);
	if (!changed && steady() < s->next)
		return;
	if (changed)
		s->wait_s = 0;
	if (!timed(&c->way)) {
		if (!s->what || strcmp(s->what, "waiting"))
			say(i, k, "waiting", ip, "the ONU does not know the time yet");
		return;
	}
	/* After a start the name may have the address already: nothing to tell. */
	if (!s->asked) {
		int got = net_lookup(&c->way, e->host, k == V6 ? NET_AAAA : NET_A, at, 4);

		s->asked = true;
		if (got == 1 && !strcmp(at[0], ip)) {
			s->next = steady() + AGAIN_S;
			say(i, k, "ok", ip, NULL);
			return;
		}
	}
	say(i, k, "working", ip, NULL);
	if (provider_update(&c->way, e, k == V6, ip, why, sizeof(why))) {
		later(s, RETRY_S, RETRY_MAX_S);
		say(i, k, "failed", ip, why);
		return;
	}
	s->wait_s = 0;
	s->next = steady() + AGAIN_S;
	say(i, k, "ok", ip, NULL);
}

/* The end of the certificate the panel has, when it is for @host. */
static int64_t own_until(const char *host)
{
	static char text[ACME_CHAIN_MAX * 4 / 3 + 16];
	static uint8_t der[ACME_CHAIN_MAX];
	size_t n = slurp(OWN, text, sizeof(text));
	long len = b64_bytes(text, n, der, sizeof(der));

	return len > 0 ? acme_until(der, (size_t)len, host) : 0;
}

/* Hand the certificate to onu-config, by onu-act, and keep what it is of. */
static bool hand_over(const struct acme_cert *c)
{
	static char chain[ACME_CHAIN_MAX * 4 / 3 + 16];
	struct text t = TEXT(chain);
	FILE *p, *f;
	int rc;

	chain[0] = '\0';
	text_b64(&t, c->chain, c->len, false);
	p = popen(CALL, "w");
	if (!p)
		return false;
	fputs("KEY=", p);
	for (size_t i = 0; i < sizeof(c->key); i++)
		fprintf(p, "%02x", c->key[i]);
	fprintf(p, "\nCHAIN=%s\n", chain);
	rc = pclose(p);
	if (rc == -1 || !WIFEXITED(rc) || WEXITSTATUS(rc))
		return false;
	f = fopen(OWN, "w");
	if (f) {
		fputs(chain, f);
		fclose(f);
	}
	return true;
}

static void look_cert(int i, const struct conn_up *conns, int n)
{
	static struct acme_cert cert;
	const struct entry *e = &g_entries[i];
	struct state *s = &g_state[i][CERT];
	const struct conn_up *c;
	int64_t until;
	char why[200] = "", end[24];
	int k;

	if (!*e->ca || !provider_proves(e->service))
		return;
	for (k = V4; k < CERT; k++)
		if (g_state[i][k].what && !strcmp(g_state[i][k].what, "ok"))
			break;
	if (now() < CLOCK_MIN || steady() < s->next)
		return;
	until = own_until(e->host);
	snprintf(end, sizeof(end), "%lld", (long long)until);
	if (until > now() + RENEW_S) {
		s->next = steady() + 3600;
		if (!s->what || strcmp(s->what, "ok") || strcmp(s->addr, end))
			say(i, CERT, "ok", end, NULL);
		return;
	}
	if (k == CERT) {
		if (!s->what || strcmp(s->what, "waiting"))
			say(i, CERT, "waiting", until ? end : NULL, "the name has no address yet");
		return;
	}
	c = conn_for(e, k, conns, n);
	if (!c)
		return;
	say(i, CERT, "working", until ? end : NULL, NULL);
	if (acme_get(&c->way, e, NULL, &cert, why, sizeof(why)) == 0 && !hand_over(&cert))
		snprintf(why, sizeof(why), "the certificate is not kept: the ONU refused it");
	explicit_bzero(cert.key, sizeof(cert.key));
	if (*why) {
		later(s, CERT_RETRY_S, CERT_RETRY_MAX_S);
		say(i, CERT, "failed", until ? end : NULL, why);
		return;
	}
	s->wait_s = 0;
	s->next = 0;
}

int main(void)
{
	static char text[8192];
	static struct conn_up conns[CONNS];

	signal(SIGPIPE, SIG_IGN);
	umask(022);
	http_now = now;
	slurp(CONF, text, sizeof(text));
	g_n = conf_entries(text, g_entries);
	explicit_bzero(text, sizeof(text));
	for (;;) {
		int n;

		slurp(CONNS_FILE, text, sizeof(text));
		n = conf_conns(text, conns);
		for (int i = 0; i < g_n; i++) {
			if (!g_entries[i].on)
				continue;
			if (g_entries[i].v4)
				look(i, V4, conns, n);
			if (g_entries[i].v6)
				look(i, V6, conns, n);
			look_cert(i, conns, n);
		}
		write_state();
		sleep(LOOK_S);
	}
}
