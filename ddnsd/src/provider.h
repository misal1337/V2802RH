/* SPDX-License-Identifier: GPL-2.0-only */
/* SPDX-FileCopyrightText: 2026 misal1337 */

/* The Dynamic DNS providers, and what ddnsd asks of them. */

#ifndef DDNSD_PROVIDER_H
#define DDNSD_PROVIDER_H

#include <stdbool.h>
#include <stddef.h>

#include "http.h"

enum provider_way { WAY_URL, WAY_CLOUDFLARE, WAY_HETZNER, WAY_GANDI, WAY_PORKBUN };

struct provider {
	const char *name;
	enum provider_way way;
	const char *url;	/* the address of an update of IPv4 */
	const char *url6;	/* of IPv6; NULL: the provider takes none */
	const char *good;	/* what an answer that took it has one of, or NULL */
};

/* The update of IPv6 is that of IPv4. */
#define SAME "="

extern const struct provider providers[];
extern const size_t providers_n;

/* An entry of the settings: a name at a provider. */
struct entry {
	int id;
	char service[32];	/* a provider's name, or "custom" */
	char host[NET_NAME_MAX + 2];
	char user[128];
	char pass[256];
	char url[512];		/* the update address of "custom" */
	char conn[16];		/* pppoe:N or ipoe:N, or empty: the first that is up */
	bool v4, v6, on;
	char ca[16];		/* letsencrypt or zerossl, or empty */
	char email[128];
};

const struct provider *provider_find(const char *name);

/*
 * provider_url() - The address to ask for the update of @e to @ip, with each
 * value as a URL takes it. Return: false when the provider takes no such
 * address, or when it does not fit.
 */
bool provider_url(const struct entry *e, bool v6, const char *ip, char *out, size_t cap);

/* Whether the answer @body of @status took an update: @good's words, one of them. */
bool provider_took(const char *good, int status, const char *body);

/* Tell the provider that @e has the address @ip. Return: 0, or -1 with why. */
int provider_update(const struct way *w, const struct entry *e, bool v6, const char *ip,
		    char *why, size_t cap);

/* Whether ddnsd can prove a name there. */
bool provider_proves(const char *service);

/*
 * provider_proof() - Put the TXT record _acme-challenge of @e's name with
 * @value, or with @put false take it away. Return: 0, or -1 with why.
 */
int provider_proof(const struct way *w, const struct entry *e, const char *value, bool put,
		   char *why, size_t cap);

#endif
