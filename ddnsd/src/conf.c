// SPDX-License-Identifier: GPL-2.0-only
// SPDX-FileCopyrightText: 2026 misal1337

/* The settings and the connections (conf.h). */

#include <arpa/inet.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "conf.h"
#include "text.h"

static void set(char *out, size_t cap, const char *v, size_t n)
{
	if (n >= cap)
		n = cap - 1;
	memcpy(out, v, n);
	out[n] = '\0';
}

int conf_entries(const char *text, struct entry *e)
{
	struct entry all[ENTRIES];
	int n = 0;

	memset(all, 0, sizeof(all));
	for (const char *s = text; *s; s += strcspn(s, "\n"), s += *s == '\n') {
		size_t len = strcspn(s, "\n"), k;
		const char *key, *v;
		struct entry *it;

		if (len < 8 || strncmp(s, "DDNS", 4) || s[4] < '1' || s[4] >= '1' + ENTRIES ||
		    s[5] != '_')
			continue;
		it = &all[s[4] - '1'];
		key = s + 6;
		k = strcspn(key, "=\n");
		if (key[k] != '=')
			continue;
		v = key + k + 1;
		len = (size_t)(s + len - v);
#define IS(name) (k == sizeof(name) - 1 && !strncmp(key, name, k))
		if (IS("SERVICE"))
			set(it->service, sizeof(it->service), v, len);
		else if (IS("HOST"))
			set(it->host, sizeof(it->host), v, len);
		else if (IS("USER"))
			set(it->user, sizeof(it->user), v, len);
		else if (IS("PASS"))
			set(it->pass, sizeof(it->pass), v, len);
		else if (IS("URL"))
			set(it->url, sizeof(it->url), v, len);
		else if (IS("CONN"))
			set(it->conn, sizeof(it->conn), v, len);
		else if (IS("CA"))
			set(it->ca, sizeof(it->ca), v, len);
		else if (IS("EMAIL"))
			set(it->email, sizeof(it->email), v, len);
		else if (IS("ON"))
			it->on = len == 2 && !strncmp(v, "on", 2);
		else if (IS("FAMILY")) {
			it->v4 = len && *v != '6';
			it->v6 = len && *v != '4';
		}
#undef IS
	}
	for (int i = 0; i < ENTRIES; i++) {
		if (!*all[i].service || !*all[i].host)
			continue;
		all[i].id = i + 1;
		e[n++] = all[i];
	}
	return n;
}

int conf_conns(const char *text, struct conn_up *c)
{
	int n = 0;

	for (const char *s = text; *s && n < CONNS; s += strcspn(s, "\n"), s += *s == '\n') {
		char line[512], *at, *word[5] = { NULL }, *part;
		int k = 0;

		set(line, sizeof(line), s, strcspn(s, "\n"));
		for (char *w = strtok_r(line, " ", &at); w && k < 5; w = strtok_r(NULL, " ", &at))
			word[k++] = w;
		if (k < 4)
			continue;
		memset(&c[n], 0, sizeof(c[n]));
		snprintf(c[n].name, sizeof(c[n].name), "%s", word[0]);
		snprintf(c[n].way.iface, sizeof(c[n].way.iface), "%s", word[1]);
		snprintf(c[n].way.addr, sizeof(c[n].way.addr), "%s", word[2]);
		for (part = strtok_r(word[3], ",", &at); part; part = strtok_r(NULL, ",", &at))
			if (c[n].way.ndns < NET_DNS_MAX && strcmp(part, "-") && !strchr(part, ':'))
				snprintf(c[n].way.dns[c[n].way.ndns++], 16, "%.15s", part);
		for (part = word[4] ? strtok_r(word[4], ",", &at) : NULL; part;
		     part = strtok_r(NULL, ",", &at))
			if (c[n].nlan < LANS && strcmp(part, "-"))
				snprintf(c[n].lan[c[n].nlan++], 16, "%.15s", part);
		n++;
	}
	return n;
}

bool public4(const char *ip)
{
	static const struct { uint32_t net; int len; } private[] = {
		{ 0x00000000, 8 }, { 0x0a000000, 8 }, { 0x64400000, 10 }, { 0x7f000000, 8 },
		{ 0xa9fe0000, 16 }, { 0xac100000, 12 }, { 0xc0000000, 24 }, { 0xc0a80000, 16 },
		{ 0xe0000000, 3 },
	};
	struct in_addr a;

	if (inet_pton(AF_INET, ip, &a) != 1)
		return false;
	for (size_t i = 0; i < ARRAY_SIZE(private); i++)
		if (!((ntohl(a.s_addr) ^ private[i].net) >> (32 - private[i].len)))
			return false;
	return true;
}

bool public6(const char *ip)
{
	struct in6_addr a;

	return inet_pton(AF_INET6, ip, &a) == 1 && (a.s6_addr[0] & 0xe0) == 0x20;
}
