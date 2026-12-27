// SPDX-License-Identifier: GPL-2.0-only
// SPDX-FileCopyrightText: 2026 misal1337

/* ACME: the account, the order, its proof and its certificate (acme.h). */

#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include <unistd.h>

#include "acme.h"
#include "text.h"

#define LETSENCRYPT "https://acme-v02.api.letsencrypt.org/directory"
#define ZEROSSL "https://acme.zerossl.com/v2/DV90"
#define ZEROSSL_EAB "https://api.zerossl.com/acme/eab-credentials-email"
#define ADDRESS_MAX 512
/* The rounds of a wait for the authority, two seconds each. */
#define ROUNDS 90

int (*acme_proof)(const struct way *w, const struct entry *e, const char *value, bool put,
		  char *why, size_t cap) = provider_proof;
int acme_wait_s = 180;

/* An errand at an authority: who asks, by which way, and what was said last. */
struct errand {
	const struct way *w;
	uint8_t key[32];		/* the account's */
	uint8_t pub[65];
	char kid[ADDRESS_MAX];		/* the account's address, once it has one */
	char nonce[256];
	char new_nonce[ADDRESS_MAX];
	char *why;
	size_t cap;
};

static struct answer g_a;

static void sha256(const void *p, size_t n, uint8_t out[32])
{
	br_sha256_context c;

	br_sha256_init(&c);
	br_sha256_update(&c, p, n);
	br_sha256_out(&c, out);
}

/* A new key of P-256, and its public point. */
static bool new_key(uint8_t key[32], uint8_t pub[65])
{
	br_ec_private_key sk = { .curve = BR_EC_secp256r1, .x = key, .xlen = 32 };
	int fd = open("/dev/urandom", O_RDONLY | O_CLOEXEC);
	br_hmac_drbg_context rng;
	uint8_t seed[48];
	bool ok = false;

	if (fd < 0)
		return false;
	ok = read(fd, seed, sizeof(seed)) == sizeof(seed);
	close(fd);
	if (!ok)
		return false;
	br_hmac_drbg_init(&rng, &br_sha256_vtable, seed, sizeof(seed));
	explicit_bzero(seed, sizeof(seed));
	ok = br_ec_keygen(&rng.vtable, &br_ec_prime_i31, &sk, key, BR_EC_secp256r1) == 32 &&
	     br_ec_compute_pub(&br_ec_prime_i31, NULL, pub, &sk) == 65;
	explicit_bzero(&rng, sizeof(rng));
	return ok;
}

/* The signature of the hash of @n bytes at @p by @key, r and s, 64 bytes. */
static bool sign(const uint8_t key[32], const void *p, size_t n, uint8_t sig[64])
{
	br_ec_private_key sk = { .curve = BR_EC_secp256r1, .x = (unsigned char *)key,
				 .xlen = 32 };
	uint8_t hash[32];

	sha256(p, n, hash);
	return br_ecdsa_i31_sign_raw(&br_ec_prime_i31, &br_sha256_vtable, hash, &sk, sig) == 64;
}

/* The account's public key as JWK, its members in the order a thumbprint takes them. */
static void jwk(const struct errand *r, struct text *t)
{
	text_add(t, "{\"crv\":\"P-256\",\"kty\":\"EC\",\"x\":\"");
	text_b64(t, r->pub + 1, 32, true);
	text_add(t, "\",\"y\":\"");
	text_b64(t, r->pub + 33, 32, true);
	text_add(t, "\"}");
}

static int fail(struct errand *r, const char *what)
{
	char said[160];

	if (*g_a.why)
		snprintf(r->why, r->cap, "%s: %s", what, g_a.why);
	else if (json_at(g_a.body, "detail", said, sizeof(said)))
		snprintf(r->why, r->cap, "%s: %s", what, said);
	else
		snprintf(r->why, r->cap, "%s: the authority answered %d", what, g_a.status);
	return -1;
}

/*
 * Ask @url with @payload signed by the account, or with an empty one, which
 * reads what is there. A number used once that the authority no longer takes
 * is asked for again. Return: 0 with an answer of 2xx in g_a.
 */
static int ask(struct errand *r, const char *url, const char *payload, const char *what)
{
	static char head[1024], sealed[3072], body[3584];

	for (int again = 0; again < 4; again++) {
		struct text h = TEXT(head), s = TEXT(sealed), b = TEXT(body);
		uint8_t sig[64];
		char type[80];

		if (!*r->nonce) {
			if (http_do(r->w, "HEAD", r->new_nonce, NULL, NULL, &g_a))
				return fail(r, what);
			snprintf(r->nonce, sizeof(r->nonce), "%s", g_a.nonce);
		}
		text_add(&h, "{\"alg\":\"ES256\",\"nonce\":\"");
		text_json(&h, r->nonce);
		text_add(&h, "\",\"url\":\"");
		text_json(&h, url);
		if (*r->kid) {
			text_add(&h, "\",\"kid\":\"");
			text_json(&h, r->kid);
			text_add(&h, "\"}");
		} else {
			text_add(&h, "\",\"jwk\":");
			jwk(r, &h);
			text_add(&h, "}");
		}
		text_b64(&s, h.p, h.len, true);
		text_add(&s, ".");
		text_b64(&s, payload, strlen(payload), true);
		if (h.cut || s.cut || !sign(r->key, s.p, s.len, sig)) {
			snprintf(r->why, r->cap, "%s: the request cannot be signed", what);
			return -1;
		}
		text_add(&b, "{\"protected\":\"");
		text_b64(&b, h.p, h.len, true);
		text_add(&b, "\",\"payload\":\"");
		text_b64(&b, payload, strlen(payload), true);
		text_add(&b, "\",\"signature\":\"");
		text_b64(&b, sig, sizeof(sig), true);
		text_add(&b, "\"}");
		if (b.cut || http_do(r->w, "POST", url, "Content-Type: application/jose+json\r\n",
				     body, &g_a))
			return fail(r, what);
		snprintf(r->nonce, sizeof(r->nonce), "%s", g_a.nonce);
		if (g_a.status >= 200 && g_a.status < 300)
			return 0;
		if (!json_at(g_a.body, "type", type, sizeof(type)) || !strstr(type, "badNonce"))
			break;
	}
	return fail(r, what);
}

/* The account's tie to ZeroSSL, which gives its keys for an e-mail address. */
static int zerossl_tie(struct errand *r, const char *email, const char *new_account,
		       struct text *out)
{
	char body[400], kid[128], mac[256], head[1024], sealed[1536];
	struct text b = TEXT(body), h = TEXT(head), s = TEXT(sealed), p = { 0 };
	char pub[256];
	br_hmac_key_context kc;
	br_hmac_context hc;
	uint8_t key[128], tag[32];
	long n;

	text_add(&b, "email=");
	text_url(&b, email);
	g_a.why[0] = '\0';
	if (http_do(r->w, "POST", ZEROSSL_EAB,
		    "Content-Type: application/x-www-form-urlencoded\r\n", body, &g_a) ||
	    !json_at(g_a.body, "eab_kid", kid, sizeof(kid)) ||
	    !json_at(g_a.body, "eab_hmac_key", mac, sizeof(mac)))
		return fail(r, "ZeroSSL's account");
	n = b64_bytes(mac, strlen(mac), key, sizeof(key));
	if (n <= 0) {
		snprintf(r->why, r->cap, "ZeroSSL's account: its key cannot be read");
		return -1;
	}
	text_add(&h, "{\"alg\":\"HS256\",\"kid\":\"");
	text_json(&h, kid);
	text_add(&h, "\",\"url\":\"");
	text_json(&h, new_account);
	text_add(&h, "\"}");
	p = (struct text)TEXT(pub);
	jwk(r, &p);
	text_b64(&s, h.p, h.len, true);
	text_add(&s, ".");
	text_b64(&s, p.p, p.len, true);
	br_hmac_key_init(&kc, &br_sha256_vtable, key, (size_t)n);
	br_hmac_init(&hc, &kc, 0);
	br_hmac_update(&hc, s.p, s.len);
	br_hmac_out(&hc, tag);
	text_add(out, ",\"externalAccountBinding\":{\"protected\":\"");
	text_b64(out, h.p, h.len, true);
	text_add(out, "\",\"payload\":\"");
	text_b64(out, p.p, p.len, true);
	text_add(out, "\",\"signature\":\"");
	text_b64(out, tag, sizeof(tag), true);
	text_add(out, "\"}");
	return 0;
}

/* Wait until public name servers show the proof, for acme_wait_s at most. */
static void seen(const struct way *w, const char *host, const char *value)
{
	struct way pub = *w;
	char name[NET_NAME_MAX + 32], txt[8][NET_NAME_MAX + 2];

	snprintf(name, sizeof(name), "_acme-challenge.%s", host);
	snprintf(pub.dns[0], sizeof(pub.dns[0]), "1.1.1.1");
	snprintf(pub.dns[1], sizeof(pub.dns[1]), "8.8.8.8");
	pub.ndns = 2;
	/* Asked too early, a server would remember that there is none. */
	for (int s = 0; s < acme_wait_s; s += 20) {
		int n;

		sleep(20);
		n = net_lookup(&pub, name, NET_TXT, txt, 8);
		for (int i = 0; i < n; i++) {
			if (strcmp(txt[i], value))
				continue;
			/* The authority asks from several places: a little more. */
			sleep(10);
			return;
		}
	}
}

/* Read @url until its status is neither of the two that say to wait. */
static int settled(struct errand *r, const char *url, const char *what)
{
	char status[24], said[160];

	for (int i = 0; i < ROUNDS; i++) {
		if (ask(r, url, "", what))
			return -1;
		if (!json_at(g_a.body, "status", status, sizeof(status)))
			break;
		if (!strcmp(status, "valid"))
			return 0;
		if (!strcmp(status, "invalid")) {
			for (int c = 0; c < 8; c++) {
				char path[40];

				snprintf(path, sizeof(path), "challenges[%d].error.detail", c);
				if (json_at(g_a.body, path, said, sizeof(said))) {
					snprintf(r->why, r->cap, "%s: %s", what, said);
					return -1;
				}
			}
			break;
		}
		sleep(2);
	}
	return fail(r, what);
}

/* Prove the name: the answer to the challenge of the authorization at @url. */
static int prove(struct errand *r, const struct entry *e, const char *url)
{
	char path[40], v[160], token[160] = "", address[ADDRESS_MAX] = "", text[512], value[48];
	struct text t = TEXT(text), o = TEXT(value);
	uint8_t hash[32];
	int rc;

	if (ask(r, url, "", "the proof"))
		return -1;
	if (json_at(g_a.body, "status", v, sizeof(v)) && !strcmp(v, "valid"))
		return 0;
	for (int i = 0; i < 8 && !*token; i++) {
		snprintf(path, sizeof(path), "challenges[%d].type", i);
		if (!json_at(g_a.body, path, v, sizeof(v)))
			break;
		if (strcmp(v, "dns-01"))
			continue;
		snprintf(path, sizeof(path), "challenges[%d].url", i);
		json_at(g_a.body, path, address, sizeof(address));
		snprintf(path, sizeof(path), "challenges[%d].token", i);
		json_at(g_a.body, path, token, sizeof(token));
	}
	if (!*token || !*address) {
		snprintf(r->why, r->cap, "the authority offers no proof by DNS");
		return -1;
	}
	jwk(r, &t);
	sha256(t.p, t.len, hash);
	t = (struct text)TEXT(text);
	text_add(&t, token);
	text_add(&t, ".");
	text_b64(&t, hash, sizeof(hash), true);
	sha256(t.p, t.len, hash);
	text_b64(&o, hash, sizeof(hash), true);

	if (acme_proof(r->w, e, value, true, r->why, r->cap))
		return -1;
	seen(r->w, e->host, value);
	rc = ask(r, address, "{}", "the proof");
	if (!rc)
		rc = settled(r, url, "the proof");
	acme_proof(r->w, e, value, false, text, sizeof(text));
	return rc;
}

/* DER, written from the end of a buffer to its start: a length is known when it is due. */
struct der {
	uint8_t *p;
	size_t at;
	bool cut;
};

static void der_put(struct der *d, const void *p, size_t n)
{
	if (n > d->at) {
		d->cut = true;
		return;
	}
	d->at -= n;
	memcpy(d->p + d->at, p, n);
}

/* The tag and the length of what was written since the place @end. */
static void der_wrap(struct der *d, uint8_t tag, size_t end)
{
	size_t n = end - d->at;
	uint8_t h[4] = { tag, (uint8_t)n };
	size_t hl = 2;

	if (n > 255) {
		h[1] = 0x82;
		h[2] = (uint8_t)(n >> 8);
		h[3] = (uint8_t)n;
		hl = 4;
	} else if (n > 127) {
		h[1] = 0x81;
		h[2] = (uint8_t)n;
		hl = 3;
	}
	der_put(d, h, hl);
}

/* An INTEGER of 32 bytes, big-endian. */
static void der_int(struct der *d, const uint8_t v[32])
{
	size_t end = d->at, skip = 0;

	while (skip < 31 && !v[skip])
		skip++;
	der_put(d, v + skip, 32 - skip);
	if (v[skip] & 0x80)
		der_put(d, "", 1);
	der_wrap(d, 0x02, end);
}

size_t acme_csr(const char *host, const uint8_t key[32], uint8_t *out, size_t cap)
{
	static const uint8_t alg_ec[] = {	/* id-ecPublicKey, prime256v1 */
		0x30, 0x13, 0x06, 0x07, 0x2a, 0x86, 0x48, 0xce, 0x3d, 0x02, 0x01,
		0x06, 0x08, 0x2a, 0x86, 0x48, 0xce, 0x3d, 0x03, 0x01, 0x07
	};
	static const uint8_t alg_sig[] = {	/* ecdsa-with-SHA256 */
		0x30, 0x0a, 0x06, 0x08, 0x2a, 0x86, 0x48, 0xce, 0x3d, 0x04, 0x03, 0x02
	};
	static const uint8_t oid_san[] = { 0x06, 0x03, 0x55, 0x1d, 0x11 };
	static const uint8_t oid_ext[] = {	/* extensionRequest */
		0x06, 0x09, 0x2a, 0x86, 0x48, 0x86, 0xf7, 0x0d, 0x01, 0x09, 0x0e
	};
	static const uint8_t version[] = { 0x02, 0x01, 0x00 };
	br_ec_private_key sk = { .curve = BR_EC_secp256r1, .x = (unsigned char *)key,
				 .xlen = 32 };
	uint8_t info[512], pub[65], sig[64];
	struct der d = { .p = info, .at = sizeof(info) };
	size_t end = d.at, bits, n;

	if (br_ec_compute_pub(&br_ec_prime_i31, NULL, pub, &sk) != 65)
		return 0;
	/* CertificationRequestInfo, its last part first: the name, as an extension. */
	der_put(&d, host, strlen(host));
	der_wrap(&d, 0x82, end);
	der_wrap(&d, 0x30, end);
	der_wrap(&d, 0x04, end);
	der_put(&d, oid_san, sizeof(oid_san));
	der_wrap(&d, 0x30, end);
	der_wrap(&d, 0x30, end);
	der_wrap(&d, 0x31, end);
	der_put(&d, oid_ext, sizeof(oid_ext));
	der_wrap(&d, 0x30, end);
	der_wrap(&d, 0xa0, end);
	/* The key; no subject; version 0. */
	bits = d.at;
	der_put(&d, pub, sizeof(pub));
	der_put(&d, "", 1);
	der_wrap(&d, 0x03, bits);
	der_put(&d, alg_ec, sizeof(alg_ec));
	der_wrap(&d, 0x30, bits);
	der_wrap(&d, 0x30, d.at);
	der_put(&d, version, sizeof(version));
	der_wrap(&d, 0x30, end);
	n = end - d.at;
	if (d.cut || !sign(key, info + d.at, n, sig))
		return 0;

	{
		struct der o = { .p = out, .at = cap };

		der_int(&o, sig + 32);
		der_int(&o, sig);
		der_wrap(&o, 0x30, cap);
		der_put(&o, "", 1);
		der_wrap(&o, 0x03, cap);
		der_put(&o, alg_sig, sizeof(alg_sig));
		der_put(&o, info + d.at, n);
		der_wrap(&o, 0x30, cap);
		if (o.cut)
			return 0;
		memmove(out, out + o.at, cap - o.at);
		return cap - o.at;
	}
}

long acme_pem(const char *pem, uint8_t *out, size_t cap)
{
	static const char begin[] = "-----BEGIN CERTIFICATE-----";
	size_t len = 0;

	while ((pem = strstr(pem, begin))) {
		const char *end;
		long n;

		pem += sizeof(begin) - 1;
		end = strstr(pem, "-----END");
		if (!end)
			return -1;
		n = b64_bytes(pem, (size_t)(end - pem), out + len, cap - len);
		if (n <= 0)
			return -1;
		len += (size_t)n;
		pem = end;
	}
	return len ? (long)len : -1;
}

/* The next element of the DER at *@p of *@n bytes: its tag, and *@p, *@n past it. */
static int der_next(const uint8_t **p, size_t *n, const uint8_t **v, size_t *vn)
{
	const uint8_t *s = *p;
	size_t len, h = 2;
	int tag;

	if (*n < 2)
		return -1;
	tag = s[0];
	len = s[1];
	if (len & 0x80) {
		size_t k = len & 0x7f;

		if (!k || k > 3 || *n < 2 + k)
			return -1;
		len = 0;
		for (size_t i = 0; i < k; i++)
			len = len << 8 | s[2 + i];
		h += k;
	}
	if (len > *n - h)
		return -1;
	*v = s + h;
	*vn = len;
	*p = s + h + len;
	*n -= h + len;
	return tag;
}

/* UTCTime or GeneralizedTime, always in UTC in a certificate, as seconds since 1970. */
static int64_t der_time(int tag, const uint8_t *v, size_t n)
{
	int d[7], at = 0, y;
	int64_t days;

	if ((tag != 0x17 || n != 13) && (tag != 0x18 || n != 15))
		return 0;
	for (size_t i = 0; i + 1 < n; i += 2) {
		if (v[i] < '0' || v[i] > '9' || v[i + 1] < '0' || v[i + 1] > '9')
			return 0;
		d[at++] = (v[i] - '0') * 10 + v[i + 1] - '0';
	}
	if (tag == 0x17) {
		memmove(d + 1, d, 6 * sizeof(*d));
		d[0] = d[1] < 50 ? 20 : 19;
	}
	/* The days from 1970 of a date, the year taken to begin in March. */
	y = d[0] * 100 + d[1] - (d[2] <= 2);
	days = 365LL * y + y / 4 - y / 100 + y / 400 +
	       (153 * (d[2] + (d[2] > 2 ? -3 : 9)) + 2) / 5 + d[3] - 1 - 719468;
	return days * 86400 + d[4] * 3600 + d[5] * 60 + d[6];
}

int64_t acme_until(const uint8_t *der, size_t len, const char *host)
{
	size_t n = len, tn, vn, hn = strlen(host);
	const uint8_t *p = der, *t, *v;
	bool named = false;
	int64_t until;

	/* Certificate, then its TBSCertificate. */
	if (der_next(&p, &n, &t, &tn) != 0x30)
		return 0;
	p = t;
	n = tn;
	if (der_next(&p, &n, &t, &tn) != 0x30)
		return 0;
	/* The name, a dNSName, within it. */
	for (size_t i = 0; hn && hn < 128 && i + 2 + hn <= tn && !named; i++)
		named = t[i] == 0x82 && t[i + 1] == hn &&
			!strncasecmp((const char *)t + i + 2, host, hn);
	if (!named)
		return 0;
	/* [0] version, serial, algorithm, issuer, then validity. */
	if (tn && t[0] == 0xa0 && der_next(&t, &tn, &v, &vn) < 0)
		return 0;
	for (int i = 0; i < 3; i++)
		if (der_next(&t, &tn, &v, &vn) < 0)
			return 0;
	if (der_next(&t, &tn, &v, &vn) != 0x30)
		return 0;
	t = v;
	tn = vn;
	if (der_next(&t, &tn, &v, &vn) < 0)
		return 0;
	{
		int tag = der_next(&t, &tn, &v, &vn);

		until = tag < 0 ? 0 : der_time(tag, v, vn);
	}
	return until;
}

int acme_get(const struct way *w, const struct entry *e, const char *directory,
	     struct acme_cert *out, char *why, size_t cap)
{
	bool zero = !strcmp(e->ca, "zerossl");
	static struct errand r;
	char account[ADDRESS_MAX], order[ADDRESS_MAX], address[ADDRESS_MAX], finalize[ADDRESS_MAX];
	static char body[2048];
	struct text b = TEXT(body);
	uint8_t csr[768], pub[65];
	size_t n;
	long len;

	memset(&r, 0, sizeof(r));
	r.w = w;
	r.why = why;
	r.cap = cap;
	if (!new_key(r.key, r.pub) || !new_key(out->key, pub)) {
		snprintf(why, cap, "no new key");
		return -1;
	}
	if (!directory)
		directory = zero ? ZEROSSL : LETSENCRYPT;
	if (http_do(w, "GET", directory, NULL, NULL, &g_a) || g_a.status != 200 ||
	    !json_at(g_a.body, "newNonce", r.new_nonce, sizeof(r.new_nonce)) ||
	    !json_at(g_a.body, "newAccount", account, sizeof(account)) ||
	    !json_at(g_a.body, "newOrder", order, sizeof(order)))
		return fail(&r, "the authority");

	text_add(&b, "{\"termsOfServiceAgreed\":true");
	if (*e->email) {
		text_add(&b, ",\"contact\":[\"mailto:");
		text_json(&b, e->email);
		text_add(&b, "\"]");
	}
	if (zero && zerossl_tie(&r, e->email, account, &b))
		return -1;
	text_add(&b, "}");
	if (ask(&r, account, body, "the account"))
		return -1;
	snprintf(r.kid, sizeof(r.kid), "%s", g_a.location);

	b = (struct text)TEXT(body);
	text_add(&b, "{\"identifiers\":[{\"type\":\"dns\",\"value\":\"");
	text_json(&b, e->host);
	text_add(&b, "\"}]}");
	if (ask(&r, order, body, "the order"))
		return -1;
	snprintf(order, sizeof(order), "%s", g_a.location);
	if (!json_at(g_a.body, "authorizations[0]", address, sizeof(address)) ||
	    !json_at(g_a.body, "finalize", finalize, sizeof(finalize)))
		return fail(&r, "the order");
	if (prove(&r, e, address))
		return -1;

	n = acme_csr(e->host, out->key, csr, sizeof(csr));
	if (!n) {
		snprintf(why, cap, "the request for the certificate cannot be made");
		return -1;
	}
	b = (struct text)TEXT(body);
	text_add(&b, "{\"csr\":\"");
	text_b64(&b, csr, n, true);
	text_add(&b, "\"}");
	if (ask(&r, finalize, body, "the certificate") || settled(&r, order, "the certificate"))
		return -1;
	if (!json_at(g_a.body, "certificate", address, sizeof(address)) ||
	    ask(&r, address, "", "the certificate"))
		return fail(&r, "the certificate");
	len = acme_pem(g_a.body, out->chain, sizeof(out->chain));
	if (len < 0 || !acme_until(out->chain, (size_t)len, e->host)) {
		snprintf(why, cap, "the certificate that came cannot be read");
		return -1;
	}
	out->len = (size_t)len;
	return 0;
}
