/* SPDX-License-Identifier: GPL-2.0-only */
/* SPDX-FileCopyrightText: 2026 misal1337 */

/*
 * A certificate from Let's Encrypt or ZeroSSL by ACME (RFC 8555), the name
 * proven by a TXT record at its provider (dns-01), so no port is opened.
 */

#ifndef DDNSD_ACME_H
#define DDNSD_ACME_H

#include "provider.h"

#define ACME_CHAIN_MAX 8192

struct acme_cert {
	uint8_t key[32];		/* its private key, a scalar of P-256 */
	uint8_t chain[ACME_CHAIN_MAX];	/* the certificates in DER, its own first */
	size_t len;
};

/*
 * acme_get() - A new certificate for the name of @e from its authority, or
 * from the directory @directory when not NULL.
 * Return: 0, or -1 with why in @why.
 */
int acme_get(const struct way *w, const struct entry *e, const char *directory,
	     struct acme_cert *out, char *why, size_t cap);

/* How the proof is put, provider_proof() but for a test, and the wait for it to be seen. */
extern int (*acme_proof)(const struct way *w, const struct entry *e, const char *value,
			 bool put, char *why, size_t cap);
extern int acme_wait_s;

/* The request for a certificate for @host with the key @key, in DER. Return: its length, or 0. */
size_t acme_csr(const char *host, const uint8_t key[32], uint8_t *out, size_t cap);

/* The certificates of @pem in DER, one after another. Return: the bytes, or -1. */
long acme_pem(const char *pem, uint8_t *out, size_t cap);

/*
 * acme_until() - The end of the first certificate of @der, seconds since
 * 1970, when it is for @host by name; 0 when it is not, or cannot be read.
 */
int64_t acme_until(const uint8_t *der, size_t len, const char *host);

#endif
