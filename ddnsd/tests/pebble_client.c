// SPDX-License-Identifier: GPL-2.0-only
// SPDX-FileCopyrightText: 2026 misal1337

/*
 * A certificate from Pebble (tests/pebble.sh), by the code that asks Let's
 * Encrypt, the proof put at Pebble's own test name server. It prints the
 * key and the chain as onu-config tls own takes them.
 */

#include <stdio.h>
#include <string.h>

#include "acme.h"
#include "text.h"

/* The test's authority, which tests/anchor.py writes. */
#include "pebble_anchor.h"

static int proof(const struct way *w, const struct entry *e, const char *value, bool put,
		 char *why, size_t cap)
{
	static struct answer a;
	char body[400];

	snprintf(body, sizeof(body), "{\"host\":\"_acme-challenge.%s.\",\"value\":\"%s\"}", e->host,
		 value);
	if (http_do(w, "POST", put ? "http://127.0.0.1:8055/set-txt" :
		    "http://127.0.0.1:8055/clear-txt", NULL, body, &a) || a.status != 200) {
		snprintf(why, cap, "the test's name server: %d %s", a.status, a.why);
		return -1;
	}
	return 0;
}

int main(int argc, char **argv)
{
	struct way w = { .dns = { "127.0.0.1" }, .ndns = 1, .dns_port = 8053 };
	struct entry e = { .id = 1, .service = "test", .host = "home.example.com",
			   .ca = "letsencrypt", .email = "test@example.com" };
	static struct acme_cert c;
	static char chain[ACME_CHAIN_MAX * 2];
	struct text t = TEXT(chain);
	char why[200] = "";

	if (argc != 2)
		return 2;
	acme_proof = proof;
	acme_wait_s = 0;
	if (!acme_get(&w, &e, argv[1], &c, why, sizeof(why))) {
		fputs("ddnsd takes a server of an authority it does not know\n", stderr);
		return 1;
	}
	printf("# without the authority: %s\n", why);
	http_anchors = pebble_anchors;
	http_anchors_n = 1;
	if (acme_get(&w, &e, argv[1], &c, why, sizeof(why))) {
		fprintf(stderr, "no certificate: %s\n", why);
		return 1;
	}
	text_b64(&t, c.chain, c.len, false);
	printf("KEY=");
	for (size_t i = 0; i < sizeof(c.key); i++)
		printf("%02x", c.key[i]);
	printf("\nCHAIN=%s\n", chain);
	return 0;
}
