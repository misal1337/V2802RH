/* SPDX-License-Identifier: GPL-2.0-only */
/* SPDX-FileCopyrightText: 2026 misal1337 */

/*
 * One request over HTTP or HTTPS, a connection each. A server of HTTPS is
 * taken only with a certificate for its name, in force, that one of the
 * authorities of anchors.c vouches for, and only with TLS 1.2 and forward
 * secrecy, which every provider and authority here speaks (README.rst).
 */

#ifndef DDNSD_HTTP_H
#define DDNSD_HTTP_H

#include <bearssl.h>
#include <stdbool.h>
#include <stdint.h>

#include "net.h"

/* The most of an answer that is kept: a chain of certificates, or a zone's list. */
#define HTTP_BODY_MAX 24576
#define HTTP_URL_MAX 1536

struct url {
	bool tls;
	char host[NET_NAME_MAX + 2];
	int port;
	char user[256], pass[512];	/* before the '@', decoded */
	const char *path;		/* within the text given, "" or from '/' or '?' */
};

/* Take @s apart. Return: whether it is an address of http or https. */
bool url_parse(const char *s, struct url *u);

struct answer {
	int status;
	char nonce[256];		/* Replay-Nonce */
	char location[512];
	char why[96];			/* why there is no answer */
	char body[HTTP_BODY_MAX + 1];
	size_t len;
};

/*
 * http_do() - Ask @method of @url by the way @w, with the header lines
 * @headers, each with its CR LF, and @body, or NULL.
 * Return: 0 with an answer of any status in @a, or -1 with why in @a.
 */
int http_do(const struct way *w, const char *method, const char *url, const char *headers,
	    const char *body, struct answer *a);

/* Take the answer @raw of @n bytes apart into @a. Return: 0, or -1 for none. */
int http_parse(const char *raw, size_t n, struct answer *a);

/* The time of day the certificates are judged by, seconds since 1970. */
extern int64_t (*http_now)(void);

/* The authorities: anchors.c's, or a test's. */
extern const br_x509_trust_anchor *http_anchors;
extern size_t http_anchors_n;

extern const br_x509_trust_anchor anchors[];
extern const size_t anchors_n;

#endif
