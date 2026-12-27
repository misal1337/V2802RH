/* SPDX-License-Identifier: GPL-2.0-only */
/* SPDX-FileCopyrightText: 2026 misal1337 */

/* Texts in buffers of a fixed size, base64, and what is read out of JSON. */

#ifndef DDNSD_TEXT_H
#define DDNSD_TEXT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* A text being written; one that does not fit is cut and says so. */
struct text {
	char *p;
	size_t len, cap;
	bool cut;
};

#define ARRAY_SIZE(a) (sizeof(a) / sizeof((a)[0]))
#define TEXT(buf) { .p = (buf), .cap = sizeof(buf) }

void text_add(struct text *t, const char *s);
void text_addn(struct text *t, const char *s, size_t n);
__attribute((format(printf, 2, 3))) void text_addf(struct text *t, const char *fmt, ...);
/* @s with each byte that is not of a name's in a URL as %XX. */
void text_url(struct text *t, const char *s);
/* @s as the inside of a JSON string. */
void text_json(struct text *t, const char *s);
/* The bytes in base64, or in base64url without padding. */
void text_b64(struct text *t, const void *p, size_t n, bool url);

/* The bytes of base64 of either alphabet, white space passed over; -1 for another character. */
long b64_bytes(const char *s, size_t n, uint8_t *out, size_t cap);

/*
 * json_at() - The value at @path in the JSON text @s, "a.b[2].c", a path
 * that begins with "[" for a text that is an array. A string is read as text,
 * any other value as it stands.
 * Return: true with the value in @out, cut at @cap.
 */
bool json_at(const char *s, const char *path, char *out, size_t cap);

#endif
