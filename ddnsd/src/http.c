// SPDX-License-Identifier: GPL-2.0-only
// SPDX-FileCopyrightText: 2026 misal1337

/* HTTP and HTTPS (http.h). */

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#include "http.h"
#include "text.h"

#define TIMEOUT_S 20
/* The most a whole answer may take, however slowly it comes. */
#define ANSWER_S 60
#define DAY_S 86400
/* The days from the year 0, BearSSL's, to 1970. */
#define DAYS_1970 719528
#define CERT_MAX 4096

static int64_t now_of_clock(void)
{
	return time(NULL);
}

int64_t (*http_now)(void) = now_of_clock;
const br_x509_trust_anchor *http_anchors = anchors;
size_t http_anchors_n;

static void decode(char *out, size_t cap, const char *s, size_t n)
{
	size_t len = 0;

	for (size_t i = 0; i < n && len + 1 < cap; i++) {
		if (s[i] == '%' && i + 2 < n) {
			char hex[3] = { s[i + 1], s[i + 2], 0 };

			out[len++] = (char)strtoul(hex, NULL, 16);
			i += 2;
		} else {
			out[len++] = s[i];
		}
	}
	out[len] = '\0';
}

bool url_parse(const char *s, struct url *u)
{
	const char *end, *at = NULL, *colon;
	size_t n;

	memset(u, 0, sizeof(*u));
	if (!strncasecmp(s, "https://", 8)) {
		u->tls = true;
		s += 8;
	} else if (!strncasecmp(s, "http://", 7)) {
		s += 7;
	} else {
		return false;
	}
	u->port = u->tls ? 443 : 80;
	end = s + strcspn(s, "/?");
	for (const char *p = s; p < end; p++)
		if (*p == '@')
			at = p;
	if (at) {
		colon = memchr(s, ':', (size_t)(at - s));
		decode(u->user, sizeof(u->user), s, (size_t)((colon ? colon : at) - s));
		if (colon)
			decode(u->pass, sizeof(u->pass), colon + 1, (size_t)(at - colon - 1));
		s = at + 1;
	}
	colon = memchr(s, ':', (size_t)(end - s));
	n = (size_t)((colon ? colon : end) - s);
	if (!n || n > NET_NAME_MAX)
		return false;
	memcpy(u->host, s, n);
	for (size_t i = 0; i < n; i++)
		if ((unsigned char)u->host[i] <= ' ' || (unsigned char)u->host[i] > '~')
			return false;
	if (colon) {
		u->port = atoi(colon + 1);
		if (u->port < 1 || u->port > 65535)
			return false;
	}
	u->path = end;
	return true;
}

/*
 * The judge of a server's chain, BearSSL's, given each certificate once: a
 * server may send the same one twice in a row (dyn.dns.he.net does), which a
 * browser passes over and BearSSL takes for a chain that is broken.
 */
struct judge {
	const br_x509_class *vtable;
	br_x509_minimal_context min;
	uint8_t cert[2][CERT_MAX];
	size_t len[2];
	int at;
	bool large;
};

static void judge_start_chain(const br_x509_class **c, const char *name)
{
	struct judge *j = (struct judge *)(void *)c;

	j->len[0] = 0;
	j->len[1] = 0;
	j->at = 0;
	j->large = false;
	j->min.vtable->start_chain(&j->min.vtable, name);
}

static void judge_start_cert(const br_x509_class **c, uint32_t len)
{
	struct judge *j = (struct judge *)(void *)c;

	j->len[j->at] = 0;
	if (len > CERT_MAX)
		j->large = true;
}

static void judge_append(const br_x509_class **c, const unsigned char *p, size_t n)
{
	struct judge *j = (struct judge *)(void *)c;
	size_t *len = &j->len[j->at];

	if (*len + n > CERT_MAX) {
		j->large = true;
		return;
	}
	memcpy(j->cert[j->at] + *len, p, n);
	*len += n;
}

static void judge_end_cert(const br_x509_class **c)
{
	struct judge *j = (struct judge *)(void *)c;
	int at = j->at;

	if (j->large ||
	    (j->len[0] == j->len[1] && !memcmp(j->cert[0], j->cert[1], j->len[0])))
		return;
	j->min.vtable->start_cert(&j->min.vtable, (uint32_t)j->len[at]);
	j->min.vtable->append(&j->min.vtable, j->cert[at], j->len[at]);
	j->min.vtable->end_cert(&j->min.vtable);
	j->at = !at;
}

static unsigned int judge_end_chain(const br_x509_class **c)
{
	struct judge *j = (struct judge *)(void *)c;
	unsigned int err = j->min.vtable->end_chain(&j->min.vtable);

	return j->large ? BR_ERR_X509_LIMIT_EXCEEDED : err;
}

static const br_x509_pkey *judge_pkey(const br_x509_class *const *c, unsigned int *usages)
{
	const struct judge *j = (const struct judge *)(const void *)c;

	return j->min.vtable->get_pkey(&j->min.vtable, usages);
}

static const br_x509_class judge_vtable = {
	sizeof(struct judge),
	judge_start_chain,
	judge_start_cert,
	judge_append,
	judge_end_cert,
	judge_end_chain,
	judge_pkey,
};

static br_ssl_client_context g_tls;
static struct judge g_judge;
static uint8_t g_io[BR_SSL_BUFSIZE_MONO];

static void tls_begin(const char *host)
{
	static const uint16_t suites[] = {
		BR_TLS_ECDHE_ECDSA_WITH_CHACHA20_POLY1305_SHA256,
		BR_TLS_ECDHE_RSA_WITH_CHACHA20_POLY1305_SHA256,
		BR_TLS_ECDHE_ECDSA_WITH_AES_128_GCM_SHA256,
		BR_TLS_ECDHE_RSA_WITH_AES_128_GCM_SHA256,
	};
	br_ssl_engine_context *e = &g_tls.eng;
	br_x509_minimal_context *x = &g_judge.min;
	int64_t now = http_now();

	br_ssl_client_zero(&g_tls);
	br_ssl_engine_set_versions(e, BR_TLS12, BR_TLS12);
	br_ssl_engine_set_suites(e, suites, sizeof(suites) / sizeof(suites[0]));
	br_ssl_client_set_rsapub(&g_tls, br_rsa_i31_public);
	br_ssl_engine_set_rsavrfy(e, br_rsa_i31_pkcs1_vrfy);
	br_ssl_engine_set_ec(e, &br_ec_prime_i31);
	br_ssl_engine_set_ecdsa(e, br_ecdsa_i31_vrfy_asn1);
	br_ssl_engine_set_hash(e, br_sha256_ID, &br_sha256_vtable);
	br_ssl_engine_set_hash(e, br_sha384_ID, &br_sha384_vtable);
	br_ssl_engine_set_prf_sha256(e, br_tls12_sha256_prf);
	br_ssl_engine_set_default_chapol(e);
	br_ssl_engine_set_gcm(e, &br_sslrec_in_gcm_vtable, &br_sslrec_out_gcm_vtable);
	br_ssl_engine_set_aes_ctr(e, &br_aes_small_ctr_vtable);
	br_ssl_engine_set_ghash(e, br_ghash_ctmul32);

	br_x509_minimal_init(x, &br_sha256_vtable, http_anchors,
			     http_anchors_n ? http_anchors_n : anchors_n);
	br_x509_minimal_set_rsa(x, br_rsa_i31_pkcs1_vrfy);
	br_x509_minimal_set_ecdsa(x, &br_ec_prime_i31, br_ecdsa_i31_vrfy_asn1);
	br_x509_minimal_set_hash(x, br_sha256_ID, &br_sha256_vtable);
	br_x509_minimal_set_hash(x, br_sha384_ID, &br_sha384_vtable);
	br_x509_minimal_set_time(x, (uint32_t)(now / DAY_S) + DAYS_1970, (uint32_t)(now % DAY_S));
	g_judge.vtable = &judge_vtable;
	br_ssl_engine_set_x509(e, &g_judge.vtable);
	br_ssl_engine_set_buffer(e, g_io, sizeof(g_io), 0);
	br_ssl_client_reset(&g_tls, host, 0);
}

static const char *tls_why(int err)
{
	switch (err) {
	case BR_ERR_X509_NOT_TRUSTED:
		return "the server's certificate is of an authority the ONU does not know";
	case BR_ERR_X509_EXPIRED:
		return "the server's certificate is not in force: is the clock right?";
	case BR_ERR_X509_BAD_SERVER_NAME:
		return "the server's certificate is for another name";
	case BR_ERR_OK:
	case BR_ERR_IO:
		return "the server closed the connection";
	}
	return "no secure connection with the server";
}

/* A connection, plain or secured, with the time by which it has to be done. */
struct conn {
	int fd;
	bool tls;
	time_t until;
	br_sslio_context io;
};

static time_t steady(void)
{
	struct timespec ts;

	clock_gettime(CLOCK_MONOTONIC, &ts);
	return ts.tv_sec;
}

static int low_read(void *ctx, unsigned char *p, size_t n)
{
	struct conn *c = ctx;

	for (;;) {
		ssize_t got = steady() > c->until ? 0 : read(c->fd, p, n);

		if (got < 0 && errno == EINTR)
			continue;
		return got > 0 ? (int)got : -1;
	}
}

static int low_write(void *ctx, const unsigned char *p, size_t n)
{
	struct conn *c = ctx;

	for (;;) {
		ssize_t put = steady() > c->until ? 0 : send(c->fd, p, n, MSG_NOSIGNAL);

		if (put < 0 && errno == EINTR)
			continue;
		return put > 0 ? (int)put : -1;
	}
}

static bool put_all(struct conn *c, const char *p, size_t n)
{
	if (c->tls)
		return !br_sslio_write_all(&c->io, p, n) && !br_sslio_flush(&c->io);
	while (n) {
		int put = low_write(c, (const unsigned char *)p, n);

		if (put <= 0)
			return false;
		p += put;
		n -= (size_t)put;
	}
	return true;
}

static int get_some(struct conn *c, char *p, size_t n)
{
	return c->tls ? br_sslio_read(&c->io, p, n) : low_read(c, (unsigned char *)p, n);
}

/* The value of the header line at @p, for the name @name, into @out. */
static bool header(const char *p, const char *end, const char *name, char *out, size_t cap)
{
	size_t n = strlen(name), len;

	if ((size_t)(end - p) <= n || strncasecmp(p, name, n) || p[n] != ':')
		return false;
	p += n + 1;
	while (p < end && (*p == ' ' || *p == '\t'))
		p++;
	len = (size_t)(end - p);
	if (len >= cap)
		len = cap - 1;
	memcpy(out, p, len);
	out[len] = '\0';
	return true;
}

int http_parse(const char *raw, size_t n, struct answer *a)
{
	const char *end = raw + n, *p, *nl;
	bool chunked = false;
	char v[64];

	a->status = 0;
	a->len = 0;
	a->nonce[0] = '\0';
	a->location[0] = '\0';
	a->body[0] = '\0';
	if (n < 12 || memcmp(raw, "HTTP/1.", 7))
		return -1;
	a->status = atoi(raw + 9);
	if (a->status < 100 || a->status > 599)
		return -1;
	for (p = raw;; p = nl + 1) {
		const char *e;

		nl = memchr(p, '\n', (size_t)(end - p));
		if (!nl)
			return -1;
		e = nl > p && nl[-1] == '\r' ? nl - 1 : nl;
		if (e == p)
			break;
		header(p, e, "Replay-Nonce", a->nonce, sizeof(a->nonce));
		header(p, e, "Location", a->location, sizeof(a->location));
		if (header(p, e, "Transfer-Encoding", v, sizeof(v)) && !strcasecmp(v, "chunked"))
			chunked = true;
	}
	p = nl + 1;
	while (p < end) {
		size_t want = (size_t)(end - p);

		if (chunked) {
			char *e;
			unsigned long c = strtoul(p, &e, 16);

			nl = memchr(p, '\n', (size_t)(end - p));
			if (e == p || !nl || !c)
				break;
			p = nl + 1;
			want = c < (size_t)(end - p) ? c : (size_t)(end - p);
		}
		if (want > HTTP_BODY_MAX - a->len)
			want = HTTP_BODY_MAX - a->len;
		memcpy(a->body + a->len, p, want);
		a->len += want;
		if (!chunked || a->len == HTTP_BODY_MAX)
			break;
		p += want;
		while (p < end && (*p == '\r' || *p == '\n'))
			p++;
	}
	a->body[a->len] = '\0';
	return 0;
}

int http_do(const struct way *w, const char *method, const char *url, const char *headers,
	    const char *body, struct answer *a)
{
	static char raw[HTTP_BODY_MAX + 4096];
	char head[HTTP_URL_MAX + 2048];
	struct text t = TEXT(head);
	const char *why = NULL;
	struct conn c = { 0 };
	struct url u;
	size_t len = 0;
	int n;

	a->status = 0;
	a->why[0] = '\0';
	a->len = 0;
	a->body[0] = '\0';
	if (!url_parse(url, &u)) {
		snprintf(a->why, sizeof(a->why), "the update address cannot be read");
		return -1;
	}
	text_addf(&t, "%s %s%s HTTP/1.1\r\nHost: %s", method, *u.path == '/' ? "" : "/", u.path,
		  u.host);
	if (u.port != (u.tls ? 443 : 80))
		text_addf(&t, ":%d", u.port);
	text_add(&t, "\r\nUser-Agent: WaveOS-ddnsd/1.0\r\nAccept: */*\r\nConnection: close\r\n");
	if (*u.user || *u.pass) {
		char pair[sizeof(u.user) + sizeof(u.pass) + 1];

		n = snprintf(pair, sizeof(pair), "%s:%s", u.user, u.pass);
		text_add(&t, "Authorization: Basic ");
		text_b64(&t, pair, (size_t)n, false);
		text_add(&t, "\r\n");
	}
	text_add(&t, headers ? headers : "");
	if (body)
		text_addf(&t, "Content-Length: %zu\r\n", strlen(body));
	text_add(&t, "\r\n");
	if (t.cut) {
		snprintf(a->why, sizeof(a->why), "the request is too long");
		return -1;
	}

	c.fd = net_connect(w, u.host, u.port, TIMEOUT_S, &why);
	if (c.fd < 0) {
		snprintf(a->why, sizeof(a->why), "%s", why);
		return -1;
	}
	c.tls = u.tls;
	c.until = steady() + ANSWER_S;
	if (c.tls) {
		tls_begin(u.host);
		br_sslio_init(&c.io, &g_tls.eng, low_read, &c, low_write, &c);
	}
	if (put_all(&c, head, t.len) && (!body || put_all(&c, body, strlen(body)))) {
		while (len < sizeof(raw)) {
			n = get_some(&c, raw + len, sizeof(raw) - len);
			if (n <= 0)
				break;
			len += (size_t)n;
		}
	}
	close(c.fd);
	explicit_bzero(head, sizeof(head));
	if (len && !http_parse(raw, len, a))
		return 0;
	n = c.tls ? br_ssl_engine_last_error(&g_tls.eng) : 0;
	snprintf(a->why, sizeof(a->why), "%s", len ? "the server's answer cannot be read" :
		 c.tls ? tls_why(n) : "the server gave no answer");
	return -1;
}
