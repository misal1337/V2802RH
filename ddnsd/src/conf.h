/* SPDX-License-Identifier: GPL-2.0-only */
/* SPDX-FileCopyrightText: 2026 misal1337 */

/* What ddnsd reads: its settings, and the stick's connections. */

#ifndef DDNSD_CONF_H
#define DDNSD_CONF_H

#include "provider.h"

#define ENTRIES 4
#define CONNS 14
#define LANS 8

/* A connection that is up, a line of /run/onu-conns: "NAME IFACE ADDRESS DNS,... LAN,...". */
struct conn_up {
	char name[16];
	struct way way;
	char lan[LANS][16];	/* its networks' interfaces */
	int nlan;
};

/* The entries of the lines DDNSn_KEY=VALUE of @text, in @e of ENTRIES: how many. */
int conf_entries(const char *text, struct entry *e);

/* The connections of @text, in @c of CONNS: how many. */
int conf_conns(const char *text, struct conn_up *c);

/* Whether the internet reaches the address: no private one, nor one behind the operator's NAT. */
bool public4(const char *ip);
bool public6(const char *ip);

#endif
