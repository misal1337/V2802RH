// SPDX-License-Identifier: GPL-2.0-only
// SPDX-FileCopyrightText: 2026 misal1337

/*
 * The names at Dynamic DNS providers: what onu-config keeps of them, without
 * their passwords, what ddnsd says became of each, and the addresses each
 * connection has, by which the panel offers a name for IPv4 and for IPv6 or
 * does not: only what the internet reaches is worth telling.
 */

#define _GNU_SOURCE

#include <arpa/inet.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "bus.h"
#include "prov.h"
#include "providers.h"

#define ENTRIES 4
#define PUBLIC_FILE "/run/onu-ddns-public"

/* The comma before what follows in an object or an array, but for the first there. */
static void item(struct prov_buf *out)
{
	char last = !out->overflow && out->len ? out->buf[out->len - 1] : '{';

	if (last != '{' && last != '[')
		pv_comma(out);
}

static void key(struct prov_buf *out, const char *k)
{
	item(out);
	pv_key(out, k);
}

/* The value of DDNS@id_@name in @text, "" when it has none. */
static const char *value_of(const char *text, int id, const char *name, char *out, size_t cap)
{
	char want[32];
	size_t n = (size_t)snprintf(want, sizeof(want), "DDNS%d_%s=", id, name);

	out[0] = '\0';
	for (const char *p = text; *p; p += strcspn(p, "\n"), p += *p == '\n')
		if (!strncmp(p, want, n)) {
			snprintf(out, cap, "%.*s", (int)strcspn(p + n, "\n"), p + n);
			break;
		}
	return out;
}

/* Whether the internet reaches the address: ddnsd's own rules (ddnsd/src/conf.c). */
static bool public4(const char *ip)
{
	struct in_addr a;
	uint32_t h;

	if (inet_pton(AF_INET, ip, &a) != 1)
		return false;
	h = ntohl(a.s_addr);
	return h >> 24 != 0 && h >> 24 != 10 && h >> 24 != 127 && h >> 24 < 224 &&
	       h >> 22 != (100U << 2 | 1) && h >> 20 != (172U << 4 | 1) &&
	       h >> 16 != (192U << 8 | 168) && h >> 16 != (169U << 8 | 254) && h >> 8 != 192U << 16;
}

/* A line of /proc/net/if_inet6: the public address of @iface it has, in @out. */
static bool line6(const char *line, const char *iface, char *out, size_t cap)
{
	char hex[33], name[32];
	struct in6_addr a;

	if (sscanf(line, "%32[0-9a-f] %*x %*x %*x %*x %31s", hex, name) != 2 ||
	    strcmp(name, iface) || strlen(hex) != 32 || (hex[0] != '2' && hex[0] != '3'))
		return false;
	for (int i = 0; i < 16; i++) {
		char two[3] = { hex[2 * i], hex[2 * i + 1], '\0' };

		a.s6_addr[i] = (uint8_t)strtoul(two, NULL, 16);
	}
	return inet_ntop(AF_INET6, &a, out, (socklen_t)cap) != NULL;
}

/* The first public IPv6 address of the interfaces "A" and "B,C,...", in @out. */
static bool address6(const char *text, const char *iface, const char *lans, char *out, size_t cap)
{
	char name[32];

	for (;;) {
		for (const char *p = text; *p; p += strcspn(p, "\n"), p += *p == '\n')
			if (line6(p, iface, out, cap))
				return true;
		if (!*lans || !strcmp(lans, "-"))
			return false;
		snprintf(name, sizeof(name), "%.*s", (int)strcspn(lans, ","), lans);
		lans += strcspn(lans, ",");
		lans += *lans == ',';
		iface = name;
	}
}

/* The connections that are up, of /run/onu-conns, and the addresses of each. */
static void lines_up(struct prov_buf *out)
{
	static char up[2048], six[8192];

	if (prov_slurp("/run/onu-conns", up, sizeof(up), NULL))
		up[0] = '\0';
	if (prov_slurp("/proc/net/if_inet6", six, sizeof(six), NULL))
		six[0] = '\0';
	pv_open(out, '[');
	for (const char *p = up; *p; p += strcspn(p, "\n"), p += *p == '\n') {
		char line[256], id[16], iface[16], ip[48], lans[160], ip6[INET6_ADDRSTRLEN];

		snprintf(line, sizeof(line), "%.*s", (int)strcspn(p, "\n"), p);
		if (sscanf(line, "%15s %15s %47s %*s %159s", id, iface, ip, lans) != 4)
			continue;
		item(out);
		pv_open(out, '{');
		key(out, "id");
		pv_str(out, id);
		key(out, "ipv4");
		pv_str(out, ip);
		key(out, "ipv4_public");
		pv_bool(out, public4(ip));
		key(out, "ipv6");
		if (address6(six, iface, lans, ip6, sizeof(ip6)))
			pv_str(out, ip6);
		else
			pv_null(out);
		pv_close(out, '}');
	}
	pv_close(out, ']');
}

/* What ddnsd says of @what, "v4", "v6" or "cert", of the name @id: its line, or null. */
static void state_of(struct prov_buf *out, const char *text, int id, const char *what)
{
	char want[16];
	size_t n = (size_t)snprintf(want, sizeof(want), "%d %s ", id, what);

	key(out, what);
	for (const char *p = text; *p; p += strcspn(p, "\n"), p += *p == '\n') {
		char line[512], word[16], addr[64];
		long long at;
		int used = 0;

		if (strncmp(p, want, n))
			continue;
		snprintf(line, sizeof(line), "%.*s", (int)(strcspn(p, "\n") - n), p + n);
		if (sscanf(line, "%15s %lld %63s%n", word, &at, addr, &used) != 3)
			break;
		pv_open(out, '{');
		key(out, "state");
		pv_str(out, word);
		key(out, "at_s");
		pv_num(out, at);
		key(out, "what");
		if (strcmp(addr, "-"))
			pv_str(out, addr);
		else
			pv_null(out);
		key(out, "why");
		if (line[used] == ' ' && line[used + 1])
			pv_str(out, line + used + 1);
		else
			pv_null(out);
		pv_close(out, '}');
		return;
	}
	pv_null(out);
}

int prov_ddns(struct prov_buf *out)
{
	static const char *const keys[][2] = {
		{ "SERVICE", "service" }, { "HOST", "host" }, { "USER", "user" },
		{ "CONN", "conn" }, { "FAMILY", "family" }, { "CA", "ca" }, { "EMAIL", "email" },
	};
	static char text[4096], state[4096];
	char v[512], path[256];
	FILE *f = fopen(prov_path("/usr/sbin/ddnsd", path, sizeof(path)), "r");

	if (f)
		fclose(f);
	if (prov_slurp(PUBLIC_FILE, text, sizeof(text), NULL))
		text[0] = '\0';
	if (prov_slurp("/run/ddnsd/state", state, sizeof(state), NULL))
		state[0] = '\0';
	pv_open(out, '{');
	key(out, "present");
	pv_bool(out, f != NULL);
	key(out, "max");
	pv_num(out, ENTRIES);
	key(out, "conns");
	lines_up(out);
	key(out, "names");
	pv_open(out, '[');
	for (int id = 1; id <= ENTRIES; id++) {
		if (!*value_of(text, id, "SERVICE", v, sizeof(v)))
			continue;
		item(out);
		pv_open(out, '{');
		key(out, "id");
		pv_num(out, id);
		for (size_t k = 0; k < sizeof(keys) / sizeof(*keys); k++) {
			key(out, keys[k][1]);
			pv_str(out, value_of(text, id, keys[k][0], v, sizeof(v)));
		}
		key(out, "on");
		pv_bool(out, strcmp(value_of(text, id, "ON", v, sizeof(v)), "off") != 0);
		key(out, "pass_set");
		pv_bool(out, *value_of(text, id, "PASS_SET", v, sizeof(v)));
		key(out, "url_set");
		pv_bool(out, *value_of(text, id, "URL_SET", v, sizeof(v)));
		state_of(out, state, id, "v4");
		state_of(out, state, id, "v6");
		state_of(out, state, id, "cert");
		pv_close(out, '}');
	}
	pv_close(out, ']');
	pv_close(out, '}');
	return 0;
}

static struct prov_change g_ddns;

static void ddns_stored(void *ctx, int code, const char *output)
{
	(void)ctx;
	(void)output;
	prov_change_end(&g_ddns, code ? -EIO : 0,
			"the name was not stored: onu-config refused it, or the store is full");
}

/* The value of the line @name= of @val, or NULL. */
static const char *line_of(const char *val, const char *name, char *out, size_t cap)
{
	size_t n = strlen(name);

	for (const char *p = val; *p; p += strcspn(p, "\n"), p += *p == '\n')
		if (!strncmp(p, name, n) && p[n] == '=') {
			snprintf(out, cap, "%.*s", (int)strcspn(p + n + 1, "\r\n"), p + n + 1);
			return out;
		}
	return NULL;
}

int prov_ddns_write(const char *val, char *err, size_t errcap, prov_done done, void *ctx)
{
	static char text[4096];
	char id[8], ca[16], other[16];
	int rc;

	if (!line_of(val, "ID", id, sizeof(id)) || !id[0] || id[1] || id[0] < '1' ||
	    id[0] > '0' + ENTRIES) {
		snprintf(err, errcap, "ID: 1 to %d", ENTRIES);
		return -EINVAL;
	}
	/* The panel has one certificate, so one name can have it. */
	if (line_of(val, "CA", ca, sizeof(ca)) && *ca &&
	    !prov_slurp(PUBLIC_FILE, text, sizeof(text), NULL))
		for (int n = 1; n <= ENTRIES; n++)
			if (n != id[0] - '0' && *value_of(text, n, "CA", other, sizeof(other))) {
				snprintf(err, errcap, "CA: another name has the certificate");
				return -EINVAL;
			}
	rc = prov_change_take(&g_ddns, done, ctx, err, errcap);
	if (rc)
		return rc;
	if (bus_act_begin("ddns_set", NULL, NULL, 0, val, ddns_stored, NULL)) {
		prov_change_drop(&g_ddns);
		snprintf(err, errcap, "the name was not stored");
		return -EIO;
	}
	return -EINPROGRESS;
}

int prov_ddns_set(const char *val, char *err, size_t errcap)
{
	struct prov_wait w = { .err = err, .errcap = errcap };

	return prov_wait(prov_ddns_write(val, err, errcap, prov_waited, &w), &w);
}
