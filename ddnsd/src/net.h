/* SPDX-License-Identifier: GPL-2.0-only */
/* SPDX-FileCopyrightText: 2026 misal1337 */

/*
 * The way out to the internet: a connection of the stick's, its interface
 * and address, and the name servers it brought. The stick has no resolver of
 * its own, so names are asked for here, over UDP.
 */

#ifndef DDNSD_NET_H
#define DDNSD_NET_H

#include <stddef.h>
#include <stdint.h>

#define NET_DNS_MAX 4
#define NET_NAME_MAX 254

struct way {
	char iface[16];		/* its interface; empty: any, for the tests */
	char addr[16];		/* its IPv4 address, or empty */
	char dns[NET_DNS_MAX][16];
	int ndns;
	int dns_port;		/* 53, but for the tests */
};

enum { NET_A = 1, NET_TXT = 16, NET_AAAA = 28 };

/*
 * dns_query() - Write the question for @type of @name into @out of @cap.
 * Return: its length, or 0 for a name that is none.
 */
size_t dns_query(uint16_t id, const char *name, int type, uint8_t *out, size_t cap);

/*
 * dns_answer() - The records of @type in the answer @msg to the question @id,
 * as text, @out of @max: an address, or the text of a TXT.
 * Return: how many, or -1 for a message that is no answer to it.
 */
int dns_answer(const uint8_t *msg, size_t len, uint16_t id, int type,
	       char (*out)[NET_NAME_MAX + 2], int max);

/* The records of @type of @name, asked of the way's servers; -1 without an answer. */
int net_lookup(const struct way *w, const char *name, int type,
	       char (*out)[NET_NAME_MAX + 2], int max);

/* A TCP connection to @host, a name or an address, with a limit on each wait; -1 and why. */
int net_connect(const struct way *w, const char *host, int port, int timeout_s,
		const char **why);

/* The time now of a public NTP server, in seconds since 1970, or 0. */
int64_t net_time(const struct way *w);

#endif
