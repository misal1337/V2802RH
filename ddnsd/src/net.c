// SPDX-License-Identifier: GPL-2.0-only
// SPDX-FileCopyrightText: 2026 misal1337

/* Names, connections and the time by one of the stick's connections (net.h). */

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

#include "net.h"

/* The seconds from 1900, NTP's, to 1970. */
#define NTP_1970 2208988800u

size_t dns_query(uint16_t id, const char *name, int type, uint8_t *out, size_t cap)
{
	size_t n = 12, len = strlen(name);

	if (!len || len > NET_NAME_MAX - 1 || cap < len + 18)
		return 0;
	memset(out, 0, 12);
	out[0] = (uint8_t)(id >> 8);
	out[1] = (uint8_t)id;
	out[2] = 1;		/* recursion desired */
	out[5] = 1;		/* one question */
	while (*name) {
		size_t l = strcspn(name, ".");

		if (!l || l > 63)
			return 0;
		out[n++] = (uint8_t)l;
		memcpy(out + n, name, l);
		n += l;
		name += l;
		if (*name == '.')
			name++;
	}
	out[n++] = 0;
	out[n++] = 0;
	out[n++] = (uint8_t)type;
	out[n++] = 0;
	out[n++] = 1;		/* IN */
	return n;
}

/* The place after the name at @at, or 0 when it runs past the message. */
static size_t skip_name(const uint8_t *m, size_t len, size_t at)
{
	while (at < len) {
		uint8_t l = m[at];

		if (!l)
			return at + 1;
		if ((l & 0xc0) == 0xc0)
			return at + 2 <= len ? at + 2 : 0;
		if (l & 0xc0)
			return 0;
		at += (size_t)l + 1;
	}
	return 0;
}

int dns_answer(const uint8_t *m, size_t len, uint16_t id, int type,
	       char (*out)[NET_NAME_MAX + 2], int max)
{
	unsigned int qd, an;
	size_t at = 12;
	int got = 0;

	if (len < 12 || (m[0] << 8 | m[1]) != id || !(m[2] & 0x80))
		return -1;
	/* No such name is an answer, and says that there is no record. */
	if ((m[3] & 15) == 3)
		return 0;
	if (m[3] & 15)
		return -1;
	qd = (unsigned int)(m[4] << 8 | m[5]);
	an = (unsigned int)(m[6] << 8 | m[7]);
	while (qd--) {
		at = skip_name(m, len, at);
		if (!at || at + 4 > len)
			return -1;
		at += 4;
	}
	while (an-- && got < max) {
		size_t rl;
		int t;

		at = skip_name(m, len, at);
		if (!at || at + 10 > len)
			return -1;
		t = m[at] << 8 | m[at + 1];
		rl = (size_t)(m[at + 8] << 8 | m[at + 9]);
		at += 10;
		if (at + rl > len)
			return -1;
		if (t == type && type == NET_A && rl == 4) {
			inet_ntop(AF_INET, m + at, out[got++], NET_NAME_MAX);
		} else if (t == type && type == NET_AAAA && rl == 16) {
			inet_ntop(AF_INET6, m + at, out[got++], NET_NAME_MAX);
		} else if (t == type && type == NET_TXT && rl && m[at] < rl) {
			memcpy(out[got], m + at + 1, m[at]);
			out[got++][m[at]] = '\0';
		}
		at += rl;
	}
	return got;
}

/* A socket that leaves by the way: its interface, and for IPv4 its address. */
static int way_socket(const struct way *w, int family, int type, int timeout_s)
{
	struct timeval tv = { .tv_sec = timeout_s };
	int fd = socket(family, type | SOCK_CLOEXEC, 0);

	if (fd < 0)
		return -1;
	setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
	setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
	if (*w->iface && setsockopt(fd, SOL_SOCKET, SO_BINDTODEVICE, w->iface,
				    (socklen_t)strlen(w->iface) + 1)) {
		close(fd);
		return -1;
	}
	if (family == AF_INET && *w->addr) {
		struct sockaddr_in a = { .sin_family = AF_INET };

		if (inet_pton(AF_INET, w->addr, &a.sin_addr) != 1 ||
		    bind(fd, (struct sockaddr *)&a, sizeof(a))) {
			close(fd);
			return -1;
		}
	}
	return fd;
}

static uint16_t random16(void)
{
	uint16_t v = (uint16_t)time(NULL);
	int fd = open("/dev/urandom", O_RDONLY | O_CLOEXEC);

	if (fd >= 0) {
		if (read(fd, &v, sizeof(v)) != sizeof(v))
			v ^= (uint16_t)getpid();
		close(fd);
	}
	return v;
}

int net_lookup(const struct way *w, const char *name, int type,
	       char (*out)[NET_NAME_MAX + 2], int max)
{
	uint8_t q[300], a[1500];

	for (int i = 0; i < 2 * w->ndns; i++) {
		struct sockaddr_in to = { .sin_family = AF_INET };
		uint16_t id = random16();
		size_t len = dns_query(id, name, type, q, sizeof(q));
		int fd, got = -1;
		ssize_t n;

		to.sin_port = htons((uint16_t)(w->dns_port ? w->dns_port : 53));
		if (!len || inet_pton(AF_INET, w->dns[i % w->ndns], &to.sin_addr) != 1)
			continue;
		fd = way_socket(w, AF_INET, SOCK_DGRAM, 3);
		if (fd < 0)
			continue;
		/* Connected, the socket takes the server's answer and no other's. */
		if (!connect(fd, (struct sockaddr *)&to, sizeof(to)) &&
		    send(fd, q, len, 0) == (ssize_t)len) {
			n = recv(fd, a, sizeof(a), 0);
			if (n > 0)
				got = dns_answer(a, (size_t)n, id, type, out, max);
		}
		close(fd);
		if (got >= 0)
			return got;
	}
	return -1;
}

static int dial(const struct way *w, int family, const char *ip, int port, int timeout_s)
{
	struct sockaddr_in6 a6 = { .sin6_family = AF_INET6, .sin6_port = htons((uint16_t)port) };
	struct sockaddr_in a4 = { .sin_family = AF_INET, .sin_port = htons((uint16_t)port) };
	int fd, rc;

	if (inet_pton(family, ip, family == AF_INET ? (void *)&a4.sin_addr :
			      (void *)&a6.sin6_addr) != 1)
		return -1;
	fd = way_socket(w, family, SOCK_STREAM, timeout_s);
	if (fd < 0)
		return -1;
	/* A connect waits as long as SO_SNDTIMEO says. */
	rc = family == AF_INET ? connect(fd, (struct sockaddr *)&a4, sizeof(a4)) :
				 connect(fd, (struct sockaddr *)&a6, sizeof(a6));
	if (rc) {
		close(fd);
		return -1;
	}
	return fd;
}

int net_connect(const struct way *w, const char *host, int port, int timeout_s,
		const char **why)
{
	static const int types[] = { NET_A, NET_AAAA };
	char ip[4][NET_NAME_MAX + 2];
	struct in_addr a;
	int fd, found = 0, asked = 0;

	*why = "the server cannot be reached";
	if (inet_pton(AF_INET, host, &a) == 1)
		return dial(w, AF_INET, host, port, timeout_s);
	for (int t = 0; t < 2; t++) {
		int n = net_lookup(w, host, types[t], ip, 4);

		if (n >= 0)
			asked = 1;
		for (int i = 0; i < n; i++) {
			found = 1;
			fd = dial(w, t ? AF_INET6 : AF_INET, ip[i], port, timeout_s);
			if (fd >= 0)
				return fd;
		}
	}
	if (!asked)
		*why = "no name server answers";
	else if (!found)
		*why = "the server's name has no address";
	return -1;
}

int64_t net_time(const struct way *w)
{
	static const char *const names[] = { "pool.ntp.org", "time.cloudflare.com" };
	char ip[2][NET_NAME_MAX + 2];

	for (size_t s = 0; s < 2; s++) {
		int n = net_lookup(w, names[s], NET_A, ip, 2);

		for (int i = 0; i < n; i++) {
			struct sockaddr_in to = { .sin_family = AF_INET, .sin_port = htons(123) };
			uint8_t m[48] = { 0x23 };
			int fd = way_socket(w, AF_INET, SOCK_DGRAM, 3);
			uint32_t t = 0;

			if (fd < 0)
				continue;
			if (inet_pton(AF_INET, ip[i], &to.sin_addr) == 1 &&
			    !connect(fd, (struct sockaddr *)&to, sizeof(to)) &&
			    send(fd, m, sizeof(m), 0) == sizeof(m) &&
			    recv(fd, m, sizeof(m), 0) == sizeof(m) && (m[0] & 7) == 4 && m[1])
				t = (uint32_t)m[40] << 24 | (uint32_t)m[41] << 16 |
				    (uint32_t)m[42] << 8 | m[43];
			close(fd);
			if (t > NTP_1970)
				return (int64_t)t - NTP_1970;
		}
	}
	return 0;
}
