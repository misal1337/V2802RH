// SPDX-License-Identifier: GPL-2.0-only
// SPDX-FileCopyrightText: 2026 misal1337

/* The updates of the providers, and the TXT records of proofs (provider.h). */

#include <stdio.h>
#include <string.h>
#include <strings.h>

#include "provider.h"
#include "text.h"

#define CLOUDFLARE "https://api.cloudflare.com/client/v4"
#define HETZNER "https://api.hetzner.cloud/v1"
#define GANDI "https://api.gandi.net/v5/livedns"
#define PORKBUN "https://api.porkbun.com/api/json/v3/dns"
#define DYNV6 "https://dynv6.com/api/v2"

/* The one answer at a time, too large for the stack. */
static struct answer g_a;

const struct provider *provider_find(const char *name)
{
	for (size_t i = 0; i < providers_n; i++)
		if (!strcmp(providers[i].name, name))
			return &providers[i];
	return NULL;
}

/* The name as the provider wants it: Duck DNS takes the part before its own. */
static void name_for(const struct entry *e, char *out, size_t cap)
{
	size_t n = strlen(e->host);

	if (!strcmp(e->service, "duckdns.org") && n > 12 &&
	    !strcasecmp(e->host + n - 12, ".duckdns.org")) {
		const char *dot;

		n -= 12;
		/* A name below one's own is that one's record. */
		for (dot = e->host + n; dot > e->host && dot[-1] != '.'; dot--)
			;
		snprintf(out, cap, "%.*s", (int)(e->host + n - dot), dot);
		return;
	}
	snprintf(out, cap, "%s", e->host);
}

bool provider_url(const struct entry *e, bool v6, const char *ip, char *out, size_t cap)
{
	const struct provider *p = provider_find(e->service);
	const char *s = p ? v6 && p->url6 && strcmp(p->url6, SAME) ? p->url6 : p->url : e->url;
	struct text t = { .p = out, .cap = cap };
	char name[NET_NAME_MAX + 2];
	/* deSEC's user name is the name itself, which its token stands for. */
	const char *user = *e->user || strcmp(e->service, "desec.io") ? e->user : e->host;

	if (!s || (p && v6 && !p->url6))
		return false;
	name_for(e, name, sizeof(name));
	out[0] = '\0';
	while (*s) {
		if (!strncmp(s, "[DOMAIN]", 8)) {
			text_url(&t, name);
			s += 8;
		} else if (!strncmp(s, "[USERNAME]", 10)) {
			text_url(&t, user);
			s += 10;
		} else if (!strncmp(s, "[PASSWORD]", 10)) {
			text_url(&t, e->pass);
			s += 10;
		} else if (!strncmp(s, "[IP]", 4)) {
			text_add(&t, ip);
			s += 4;
		} else {
			text_addn(&t, s++, 1);
		}
	}
	return !t.cut;
}

bool provider_took(const char *good, int status, const char *body)
{
	if (status < 200 || status > 299)
		return false;
	while (good && *good) {
		char word[32];
		size_t n = strcspn(good, "|");

		snprintf(word, sizeof(word), "%.*s", (int)n, good);
		if (strstr(body, word))
			return true;
		good += n;
		if (!*good)
			return false;
		good++;
	}
	return true;
}

/*
 * Why the provider said no: its own words, one line of printable ones, but
 * never the password should the answer have it.
 */
static int refused(const struct entry *e, const char *said, char *why, size_t cap)
{
	struct text t = { .p = why, .cap = cap };
	size_t n = 0;

	why[0] = '\0';
	if (g_a.status == 401 || g_a.status == 403)
		text_add(&t, "the provider does not take the account");
	else
		text_addf(&t, "the provider answered %d", g_a.status);
	if (!said || !*said || *said == '<' || (*e->pass && strstr(said, e->pass)))
		return -1;
	text_add(&t, ": ");
	for (; *said && n < 80; said++, n++) {
		char c = *said;

		if (c == '\n' || c == '\r')
			break;
		if (c >= ' ' && c <= '~')
			text_addn(&t, &c, 1);
	}
	return -1;
}

static int no_answer(char *why, size_t cap)
{
	snprintf(why, cap, "%s", g_a.why);
	return -1;
}

/* Ask an API that takes the entry's token as a Bearer's. */
static int api(const struct way *w, const struct entry *e, const char *method, const char *url,
	       const char *body, char *why, size_t cap)
{
	char head[400];
	int rc;

	snprintf(head, sizeof(head),
		 "Authorization: Bearer %s\r\nContent-Type: application/json\r\n", e->pass);
	rc = http_do(w, method, url, head, body, &g_a);
	explicit_bzero(head, sizeof(head));
	return rc ? no_answer(why, cap) : 0;
}

static bool well(void)
{
	return g_a.status >= 200 && g_a.status < 300;
}

/* The next name up, "example.com" of "home.example.com", while it has a dot. */
static const char *parent(const char *name)
{
	const char *dot = strchr(name, '.');

	return dot && strchr(dot + 1, '.') ? dot + 1 : NULL;
}

/* The name @host within @zone: "home", or "@" for the zone itself. */
static void within(const char *host, const char *zone, char *out, size_t cap)
{
	size_t h = strlen(host), z = strlen(zone);

	if (h <= z)
		snprintf(out, cap, "@");
	else
		snprintf(out, cap, "%.*s", (int)(h - z - 1), host);
}

/* Cloudflare's zone of @name, its identifier in @id. */
static int cf_zone(const struct way *w, const struct entry *e, const char *name, char *id,
		   size_t idcap, char *why, size_t cap)
{
	char url[HTTP_URL_MAX], msg[128];

	for (const char *z = name; z; z = parent(z)) {
		snprintf(url, sizeof(url), CLOUDFLARE "/zones?name=%s", z);
		if (api(w, e, "GET", url, NULL, why, cap))
			return -1;
		if (!well())
			return refused(e, json_at(g_a.body, "errors[0].message", msg, sizeof(msg)) ?
				       msg : NULL, why, cap);
		if (json_at(g_a.body, "result[0].id", id, idcap))
			return 0;
	}
	snprintf(why, cap, "the token has no zone with this name");
	return -1;
}

/*
 * The record @type of @name at Cloudflare with @value: changed or made, or
 * with @value NULL taken away. A TXT of another value stays beside it.
 */
static int cf_record(const struct way *w, const struct entry *e, const char *name,
		     const char *type, const char *value, const char *old, char *why, size_t cap)
{
	char url[HTTP_URL_MAX], body[768], zone[64], id[64], have[256];
	struct text t = TEXT(body);
	bool found;

	if (cf_zone(w, e, name, zone, sizeof(zone), why, cap))
		return -1;
	snprintf(url, sizeof(url), CLOUDFLARE "/zones/%s/dns_records?name=%s&type=%s", zone,
		 name, type);
	if (api(w, e, "GET", url, NULL, why, cap))
		return -1;
	found = false;
	for (int i = 0; well() && !found && i < 20; i++) {
		char path[48];

		snprintf(path, sizeof(path), "result[%d].id", i);
		if (!json_at(g_a.body, path, id, sizeof(id)))
			break;
		snprintf(path, sizeof(path), "result[%d].content", i);
		if (!json_at(g_a.body, path, have, sizeof(have)))
			have[0] = '\0';
		found = !old || strstr(have, old);
	}
	if (well() && !value) {
		if (!found)
			return 0;
		snprintf(url, sizeof(url), CLOUDFLARE "/zones/%s/dns_records/%s", zone, id);
		if (api(w, e, "DELETE", url, NULL, why, cap))
			return -1;
		return well() ? 0 : refused(e, NULL, why, cap);
	}
	if (well()) {
		if (found && !strcmp(have, value))
			return 0;
		text_addf(&t, "{\"type\":\"%s\",\"name\":\"", type);
		text_json(&t, name);
		text_add(&t, "\",\"content\":\"");
		text_json(&t, value);
		text_add(&t, found ? "\"}" : "\",\"ttl\":60,\"proxied\":false}");
		if (found)
			snprintf(url, sizeof(url), CLOUDFLARE "/zones/%s/dns_records/%s", zone, id);
		else
			snprintf(url, sizeof(url), CLOUDFLARE "/zones/%s/dns_records", zone);
		if (api(w, e, found ? "PATCH" : "POST", url, body, why, cap))
			return -1;
	}
	if (well())
		return 0;
	return refused(e, json_at(g_a.body, "errors[0].message", have, sizeof(have)) ? have : NULL,
		       why, cap);
}

/* Hetzner's and Gandi's records are asked for within a zone: the first that is there. */
static int zoned_record(const struct way *w, const struct entry *e, const char *type,
			const char *value, char *why, size_t cap)
{
	bool hetzner = !strcmp(e->service, "hetzner.cloud");
	char url[HTTP_URL_MAX], body[256], name[NET_NAME_MAX + 2], msg[128];

	for (const char *z = e->host; z; z = parent(z)) {
		within(e->host, z, name, sizeof(name));
		if (hetzner) {
			snprintf(url, sizeof(url), HETZNER "/zones/%s/rrsets/%s/%s/actions/set_records",
				 z, name, type);
			snprintf(body, sizeof(body), "{\"records\":[{\"value\":\"%s\"}]}", value);
		} else {
			snprintf(url, sizeof(url), GANDI "/domains/%s/records/%s/%s", z, name, type);
			snprintf(body, sizeof(body), "{\"rrset_ttl\":300,\"rrset_values\":[\"%s\"]}",
				 value);
		}
		if (api(w, e, hetzner ? "POST" : "PUT", url, body, why, cap))
			return -1;
		if (hetzner && g_a.status == 404) {
			int n;

			/* The zone may be there without the record: make it. */
			snprintf(url, sizeof(url), HETZNER "/zones/%s/rrsets", z);
			n = snprintf(body, sizeof(body),
				     "{\"name\":\"%s\",\"type\":\"%s\",\"ttl\":60,\"records\":[{\"value\":\"%s\"}]}",
				     name, type, value);
			if (n < 0 || (size_t)n >= sizeof(body))
				break;
			if (api(w, e, "POST", url, body, why, cap))
				return -1;
		}
		if (well())
			return 0;
		if (g_a.status != 404)
			break;
	}
	if (g_a.status == 404) {
		snprintf(why, cap, "the token has no zone with this name");
		return -1;
	}
	return refused(e, json_at(g_a.body, hetzner ? "error.message" : "message", msg,
				  sizeof(msg)) ? msg : NULL, why, cap);
}

/* Porkbun's: a domain of two parts, its keys in each request's body. */
static int porkbun(const struct way *w, const struct entry *e, const char *type,
		   const char *value, char *why, size_t cap)
{
	char url[HTTP_URL_MAX], body[1024], name[NET_NAME_MAX + 2], msg[128];
	static const char head[] = "Content-Type: application/json\r\n";
	const char *zone = e->host;
	struct text t;
	int rc;

	while (parent(zone))
		zone = parent(zone);
	within(e->host, zone, name, sizeof(name));
	if (*name == '@')
		name[0] = '\0';
	for (int make = 0; make < 2; make++) {
		t = (struct text)TEXT(body);
		text_add(&t, "{\"apikey\":\"");
		text_json(&t, e->user);
		text_add(&t, "\",\"secretapikey\":\"");
		text_json(&t, e->pass);
		text_addf(&t, "\",\"content\":\"%s\",\"ttl\":\"600\"", value);
		if (make)
			text_addf(&t, ",\"name\":\"%s\",\"type\":\"%s\"", name, type);
		text_add(&t, "}");
		if (make)
			snprintf(url, sizeof(url), PORKBUN "/create/%s", zone);
		else
			snprintf(url, sizeof(url), PORKBUN "/editByNameType/%s/%s/%s", zone, type,
				 name);
		rc = http_do(w, "POST", url, head, body, &g_a);
		explicit_bzero(body, sizeof(body));
		if (rc)
			return no_answer(why, cap);
		if (well() && json_at(g_a.body, "status", msg, sizeof(msg)) &&
		    !strcmp(msg, "SUCCESS"))
			return 0;
		if (g_a.status == 401 || g_a.status == 403)
			break;
	}
	return refused(e, json_at(g_a.body, "message", msg, sizeof(msg)) ? msg : NULL, why, cap);
}

int provider_update(const struct way *w, const struct entry *e, bool v6, const char *ip,
		    char *why, size_t cap)
{
	const struct provider *p = provider_find(e->service);
	const char *type = v6 ? "AAAA" : "A";
	char url[HTTP_URL_MAX];
	int rc;

	if (!p && strcmp(e->service, "custom")) {
		snprintf(why, cap, "no such provider");
		return -1;
	}
	if (p && p->way == WAY_CLOUDFLARE)
		return cf_record(w, e, e->host, type, ip, NULL, why, cap);
	if (p && p->way == WAY_PORKBUN)
		return porkbun(w, e, type, ip, why, cap);
	if (p && p->way != WAY_URL)
		return zoned_record(w, e, type, ip, why, cap);
	if (!provider_url(e, v6, ip, url, sizeof(url))) {
		snprintf(why, cap, v6 ? "the provider takes no IPv6 address" :
			 "the update address is too long");
		return -1;
	}
	rc = http_do(w, "GET", url, NULL, NULL, &g_a);
	explicit_bzero(url, sizeof(url));
	if (rc)
		return no_answer(why, cap);
	if (provider_took(p ? p->good : NULL, g_a.status, g_a.body))
		return 0;
	return refused(e, g_a.body, why, cap);
}

bool provider_proves(const char *service)
{
	return !strcmp(service, "cloudflare.com-v4") || !strcmp(service, "duckdns.org") ||
	       !strcmp(service, "dynv6.com");
}

static int duck_proof(const struct way *w, const struct entry *e, const char *value, bool put,
		      char *why, size_t cap)
{
	char url[HTTP_URL_MAX], name[NET_NAME_MAX + 2];
	struct text t = TEXT(url);
	int rc;

	name_for(e, name, sizeof(name));
	text_add(&t, "https://www.duckdns.org/update?domains=");
	text_url(&t, name);
	text_add(&t, "&token=");
	text_url(&t, e->pass);
	text_add(&t, "&txt=");
	text_url(&t, value);
	if (!put)
		text_add(&t, "&clear=true");
	rc = http_do(w, "GET", url, NULL, NULL, &g_a);
	explicit_bzero(url, sizeof(url));
	if (rc)
		return no_answer(why, cap);
	return provider_took("OK", g_a.status, g_a.body) ? 0 : refused(e, g_a.body, why, cap);
}

static int dynv6_proof(const struct way *w, const struct entry *e, const char *value, bool put,
		       char *why, size_t cap)
{
	char url[HTTP_URL_MAX], body[512], id[32] = "", v[NET_NAME_MAX + 2];
	char name[NET_NAME_MAX + 32] = "_acme-challenge", path[32];
	size_t h = strlen(e->host);

	if (api(w, e, "GET", DYNV6 "/zones", NULL, why, cap))
		return -1;
	for (int i = 0; well() && !*id && i < 64; i++) {
		size_t z;

		snprintf(path, sizeof(path), "[%d].name", i);
		if (!json_at(g_a.body, path, v, sizeof(v)))
			break;
		z = strlen(v);
		if (z > h || strcasecmp(e->host + h - z, v) || (z < h && e->host[h - z - 1] != '.'))
			continue;
		snprintf(path, sizeof(path), "[%d].id", i);
		if (!json_at(g_a.body, path, id, sizeof(id)))
			break;
		if (z < h)
			snprintf(name, sizeof(name), "_acme-challenge.%.*s", (int)(h - z - 1),
				 e->host);
	}
	if (!well())
		return refused(e, NULL, why, cap);
	if (!*id) {
		snprintf(why, cap, "the token has no zone with this name");
		return -1;
	}
	snprintf(url, sizeof(url), DYNV6 "/zones/%s/records", id);
	if (put) {
		snprintf(body, sizeof(body),
			 "{\"name\":\"%s\",\"type\":\"TXT\",\"data\":\"%s\"}", name, value);
		if (api(w, e, "POST", url, body, why, cap))
			return -1;
		return well() ? 0 : refused(e, NULL, why, cap);
	}
	if (api(w, e, "GET", url, NULL, why, cap))
		return -1;
	for (int i = 0; well() && i < 64; i++) {
		snprintf(path, sizeof(path), "[%d].data", i);
		if (!json_at(g_a.body, path, v, sizeof(v)))
			break;
		if (strcmp(v, value))
			continue;
		snprintf(path, sizeof(path), "[%d].id", i);
		if (!json_at(g_a.body, path, v, sizeof(v)))
			break;
		snprintf(url, sizeof(url), DYNV6 "/zones/%s/records/%.20s", id, v);
		return api(w, e, "DELETE", url, NULL, why, cap);
	}
	return 0;
}

int provider_proof(const struct way *w, const struct entry *e, const char *value, bool put,
		   char *why, size_t cap)
{
	char name[NET_NAME_MAX + 32], quoted[80];

	if (!strcmp(e->service, "duckdns.org"))
		return duck_proof(w, e, value, put, why, cap);
	if (!strcmp(e->service, "dynv6.com"))
		return dynv6_proof(w, e, value, put, why, cap);
	snprintf(name, sizeof(name), "_acme-challenge.%s", e->host);
	snprintf(quoted, sizeof(quoted), "\"%s\"", value);
	return cf_record(w, e, name, "TXT", put ? quoted : NULL, value, why, cap);
}
