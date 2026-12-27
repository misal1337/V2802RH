// SPDX-License-Identifier: GPL-2.0-only
// SPDX-FileCopyrightText: 2026 misal1337

/* Texts, base64 and JSON (text.h). */

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "text.h"

#define DEPTH_MAX 24

void text_addn(struct text *t, const char *s, size_t n)
{
	if (t->len + n >= t->cap) {
		t->cut = true;
		n = t->cap > t->len ? t->cap - t->len - 1 : 0;
	}
	memcpy(t->p + t->len, s, n);
	t->len += n;
	if (t->cap)
		t->p[t->len] = '\0';
}

void text_add(struct text *t, const char *s)
{
	text_addn(t, s, strlen(s));
}

void text_addf(struct text *t, const char *fmt, ...)
{
	size_t left = t->cap - t->len;
	va_list ap;
	int n;

	va_start(ap, fmt);
	n = vsnprintf(t->p + t->len, left, fmt, ap);
	va_end(ap);
	if (n < 0 || (size_t)n >= left) {
		t->cut = true;
		t->len = t->cap - 1;
	} else {
		t->len += (size_t)n;
	}
}

static bool of_name(char c)
{
	return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
	       c == '-' || c == '.' || c == '_' || c == '~';
}

void text_url(struct text *t, const char *s)
{
	for (; *s; s++) {
		if (of_name(*s))
			text_addn(t, s, 1);
		else
			text_addf(t, "%%%02X", (unsigned char)*s);
	}
}

void text_json(struct text *t, const char *s)
{
	for (; *s; s++) {
		if (*s == '"' || *s == '\\')
			text_addf(t, "\\%c", *s);
		else if ((unsigned char)*s < 0x20)
			text_addf(t, "\\u%04x", *s);
		else
			text_addn(t, s, 1);
	}
}

void text_b64(struct text *t, const void *data, size_t n, bool url)
{
	static const char abc[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
	const uint8_t *p = data;

	for (size_t i = 0; i < n; i += 3) {
		size_t have = n - i < 3 ? n - i : 3;
		uint32_t v = (uint32_t)p[i] << 16 | (have > 1 ? (uint32_t)p[i + 1] << 8 : 0) |
			     (have > 2 ? p[i + 2] : 0);

		for (size_t k = 0; k < 4; k++) {
			char c = k <= have ? abc[v >> (18 - 6 * k) & 63] : '=';

			if (url && c == '=')
				break;
			if (url && k <= have)
				c = c == '+' ? '-' : c == '/' ? '_' : c;
			text_addn(t, &c, 1);
		}
	}
}

long b64_bytes(const char *s, size_t n, uint8_t *out, size_t cap)
{
	uint32_t v = 0;
	size_t len = 0;
	int bits = 0;

	for (size_t i = 0; i < n; i++) {
		char c = s[i];
		int d;

		if (c == '=' || c == '\n' || c == '\r' || c == ' ' || c == '\t')
			continue;
		if (c >= 'A' && c <= 'Z')
			d = c - 'A';
		else if (c >= 'a' && c <= 'z')
			d = c - 'a' + 26;
		else if (c >= '0' && c <= '9')
			d = c - '0' + 52;
		else if (c == '+' || c == '-')
			d = 62;
		else if (c == '/' || c == '_')
			d = 63;
		else
			return -1;
		v = v << 6 | (uint32_t)d;
		bits += 6;
		if (bits >= 8) {
			bits -= 8;
			if (len == cap)
				return -1;
			out[len++] = (uint8_t)(v >> bits);
		}
	}
	return (long)len;
}

static const char *space(const char *s)
{
	return s + strspn(s, " \t\r\n");
}

/* The place after the string that begins at @s, or NULL. */
static const char *string_end(const char *s)
{
	for (s++; *s && *s != '"'; s++)
		if (*s == '\\' && !*++s)
			return NULL;
	return *s ? s + 1 : NULL;
}

/* The place after the value at @s, or NULL for a text that is no JSON. */
static const char *value_end(const char *s, int depth)
{
	char close;

	s = space(s);
	if (*s == '"')
		return string_end(s);
	if (*s != '{' && *s != '[') {
		size_t n = strcspn(s, ",]} \t\r\n");

		return n ? s + n : NULL;
	}
	if (depth >= DEPTH_MAX)
		return NULL;
	close = *s == '{' ? '}' : ']';
	s = space(s + 1);
	if (*s == close)
		return s + 1;
	for (;;) {
		if (close == '}') {
			s = *s == '"' ? string_end(s) : NULL;
			if (!s)
				return NULL;
			s = space(s);
			if (*s++ != ':')
				return NULL;
		}
		s = value_end(s, depth + 1);
		if (!s)
			return NULL;
		s = space(s);
		if (*s == close)
			return s + 1;
		if (*s++ != ',')
			return NULL;
		s = space(s);
	}
}

/* The member @key, @n characters, of the object at @s, or NULL. */
static const char *member(const char *s, const char *key, size_t n)
{
	s = space(s);
	if (*s != '{')
		return NULL;
	s = space(s + 1);
	while (*s == '"') {
		const char *k = s + 1, *e = string_end(s);
		bool it;

		if (!e)
			return NULL;
		it = (size_t)(e - 1 - k) == n && !strncmp(k, key, n);
		s = space(e);
		if (*s++ != ':')
			return NULL;
		if (it)
			return space(s);
		s = value_end(s, 0);
		if (!s)
			return NULL;
		s = space(s);
		if (*s != ',')
			return NULL;
		s = space(s + 1);
	}
	return NULL;
}

static const char *element(const char *s, unsigned long i)
{
	s = space(s);
	if (*s != '[')
		return NULL;
	s = space(s + 1);
	if (*s == ']')
		return NULL;
	while (i--) {
		s = value_end(s, 0);
		if (!s)
			return NULL;
		s = space(s);
		if (*s != ',')
			return NULL;
		s = space(s + 1);
	}
	return s;
}

static void unescape(const char *s, const char *end, struct text *t)
{
	for (; s < end; s++) {
		char c = *s;

		if (c == '\\' && s + 1 < end) {
			c = *++s;
			if (c == 'n' || c == 'r' || c == 't') {
				c = c == 'n' ? '\n' : c == 'r' ? '\r' : '\t';
			} else if (c == 'u' && end - s > 4) {
				char hex[5] = { s[1], s[2], s[3], s[4], 0 };
				unsigned long v = strtoul(hex, NULL, 16);

				s += 4;
				c = v && v < 0x80 ? (char)v : '?';
			}
		}
		text_addn(t, &c, 1);
	}
}

bool json_at(const char *s, const char *path, char *out, size_t cap)
{
	struct text t = { .p = out, .cap = cap };
	const char *end;

	while (s && *path) {
		if (*path == '[') {
			char *e;

			s = element(s, strtoul(path + 1, &e, 10));
			path = *e == ']' ? e + 1 : e;
		} else {
			size_t n = strcspn(path, ".[");

			s = member(s, path, n);
			path += n;
		}
		if (*path == '.')
			path++;
	}
	if (!s || !cap)
		return false;
	s = space(s);
	end = value_end(s, 0);
	if (!end)
		return false;
	out[0] = '\0';
	if (*s == '"')
		unescape(s + 1, end - 1, &t);
	else
		text_addn(&t, s, (size_t)(end - s));
	return true;
}
