// SPDX-License-Identifier: GPL-2.0-only
// SPDX-FileCopyrightText: 2026 misal1337

/*
 * The tests of ddnsd's parts that need no network. With "until FILE NAME" it
 * prints the end of a certificate in PEM instead, which tests/until.sh
 * compares with openssl's.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "acme.h"
#include "conf.h"
#include "text.h"

static int g_failed, g_run;

static void check(bool ok, const char *what)
{
	g_run++;
	if (!ok)
		g_failed++;
	printf("  %s  %s\n", ok ? "ok" : "FAILED", what);
}

static void test_json(void)
{
	static const char s[] =
		"{ \"a\" : [ 1, {\"b\":\"x\\\"y\\u0041\\n\"} , [], {} ], \"url\":\"https:\\/\\/h\\/p\",\"status\" :\"valid\", \"n\": null }";
	char v[64];

	puts("JSON");
	check(json_at(s, "a[1].b", v, sizeof(v)) && !strcmp(v, "x\"yA\n"), "a string deep within");
	check(json_at(s, "a[0]", v, sizeof(v)) && !strcmp(v, "1"), "a number as it stands");
	check(json_at(s, "url", v, sizeof(v)) && !strcmp(v, "https://h/p"), "escaped slashes");
	check(json_at(s, "status", v, sizeof(v)) && !strcmp(v, "valid"), "a member further on");
	check(!json_at(s, "a[4]", v, sizeof(v)) && !json_at(s, "b", v, sizeof(v)),
	      "none where there is none");
	check(json_at("[{\"id\":7},{\"id\":8}]", "[1].id", v, sizeof(v)) && !strcmp(v, "8"),
	      "an array at the top");
	check(!json_at("{\"a\":", "a", v, sizeof(v)) && !json_at("{\"a\":\"x", "a", v, sizeof(v)) &&
	      !json_at("", "a", v, sizeof(v)) && !json_at("[[[", "[0][0]", v, sizeof(v)),
	      "a text cut short has no values");
	check(json_at(s, "url", v, 6) && !strcmp(v, "https"), "a value is cut to its room");
}

static void test_text(void)
{
	char out[64];
	struct text t = TEXT(out);
	uint8_t b[16];

	puts("texts");
	text_b64(&t, "\xfb\xff\xfe\x61", 4, true);
	check(!strcmp(out, "-__-YQ"), "base64url without padding");
	t = (struct text)TEXT(out);
	text_b64(&t, "\xfb\xff\xfe\x61", 4, false);
	check(!strcmp(out, "+//+YQ=="), "base64 with it");
	check(b64_bytes("-__-YQ", 6, b, sizeof(b)) == 4 && !memcmp(b, "\xfb\xff\xfe\x61", 4) &&
	      b64_bytes("a*", 2, b, sizeof(b)) == -1 && b64_bytes("YWJj", 4, b, 2) == -1,
	      "and back, but no other character, nor past the room");
	t = (struct text)TEXT(out);
	text_url(&t, "a b&c=%/");
	check(!strcmp(out, "a%20b%26c%3D%25%2F"), "a value as a URL takes it");
	t = (struct text){ .p = out, .cap = 4 };
	text_add(&t, "abcdef");
	check(t.cut && !strcmp(out, "abc"), "a text that does not fit is cut, and says so");
}

static void test_dns(void)
{
	static const uint8_t a[] = {
		0x12, 0x34, 0x81, 0x80, 0, 1, 0, 2, 0, 0, 0, 0,
		4, 'h', 'o', 'm', 'e', 2, 'd', 'n', 0, 0, 1, 0, 1,
		0xc0, 12, 0, 5, 0, 1, 0, 0, 0, 9, 0, 2, 0xc0, 12,
		0xc0, 12, 0, 1, 0, 1, 0, 0, 0, 9, 0, 4, 203, 0, 113, 7,
	};
	static const uint8_t none[] = { 0x12, 0x34, 0x81, 0x83, 0, 0, 0, 0, 0, 0, 0, 0 };
	char out[4][NET_NAME_MAX + 2];
	uint8_t q[300];

	puts("DNS");
	check(dns_query(0x1234, "home.dn", NET_A, q, sizeof(q)) == 25 && q[0] == 0x12 &&
	      !memcmp(q + 12, a + 12, 13), "a question");
	check(!dns_query(1, "a..b", NET_A, q, sizeof(q)) && !dns_query(1, "", NET_A, q, sizeof(q)),
	      "a name that is none is not asked for");
	check(dns_answer(a, sizeof(a), 0x1234, NET_A, out, 4) == 1 && !strcmp(out[0], "203.0.113.7"),
	      "an address, past the name it is another's of");
	check(dns_answer(a, sizeof(a), 0x1235, NET_A, out, 4) == -1, "not another question's answer");
	check(dns_answer(none, sizeof(none), 0x1234, NET_A, out, 4) == 0, "no such name: no records");
	for (size_t n = 0; n < sizeof(a); n++)
		if (dns_answer(a, n, 0x1234, NET_A, out, 4) > 0)
			check(false, "an answer cut short is read past its end");
	check(true, "an answer cut short anywhere gives nothing");
}

static void test_http(void)
{
	static const char plain[] = "HTTP/1.1 200 OK\r\nreplay-nonce: n1\r\nLocation:/x\r\n\r\ngood 1";
	static const char chunks[] =
		"HTTP/1.1 201 C\r\nTransfer-Encoding: chunked\r\n\r\n4\r\nabcd\r\n3;x=1\r\nefg\r\n0\r\n\r\n";
	static struct answer a;
	struct url u;

	puts("HTTP");
	check(url_parse("https://us%40er:p%3Aw@h.example:8443/a?b=c@d", &u) && u.tls &&
	      !strcmp(u.host, "h.example") && u.port == 8443 && !strcmp(u.user, "us@er") &&
	      !strcmp(u.pass, "p:w") && !strcmp(u.path, "/a?b=c@d"), "an address with an account");
	check(url_parse("http://h?x=1", &u) && !u.tls && u.port == 80 && !strcmp(u.path, "?x=1"),
	      "and without a path");
	check(!url_parse("ftp://h/", &u) && !url_parse("https:///x", &u) &&
	      !url_parse("https://h:0/", &u) && !url_parse("https://h\r\nX: y/", &u),
	      "what is no address, or would add a line, is none");
	check(!http_parse(plain, sizeof(plain) - 1, &a) && a.status == 200 &&
	      !strcmp(a.nonce, "n1") && !strcmp(a.location, "/x") && !strcmp(a.body, "good 1"),
	      "an answer and its headers, in any case of letters");
	check(!http_parse(chunks, sizeof(chunks) - 1, &a) && a.status == 201 &&
	      !strcmp(a.body, "abcdefg"), "an answer in chunks");
	check(http_parse("garbage garbage", 15, &a) && http_parse("HTTP/1.1 200 OK\r\nX", 18, &a),
	      "what is no answer is none");
}

static void test_providers(void)
{
	struct entry e = { .service = "duckdns.org", .host = "nas.myhome.duckdns.org",
			   .pass = "tok en", .user = "" };
	char u[HTTP_URL_MAX];

	puts("the providers");
	check(provider_url(&e, false, "203.0.113.7", u, sizeof(u)) &&
	      !strcmp(u, "https://www.duckdns.org/update?domains=myhome&token=tok%20en&ip=203.0.113.7"),
	      "Duck DNS takes the token and its own part of the name");
	check(provider_url(&e, true, "2001:db8::1", u, sizeof(u)) && strstr(u, "&ipv6=2001:db8::1"),
	      "and IPv6 by a parameter of its own");
	snprintf(e.host, sizeof(e.host), "%s", "myhome");
	check(provider_url(&e, false, "203.0.113.7", u, sizeof(u)) && strstr(u, "domains=myhome&"),
	      "or the name typed alone");
	snprintf(e.service, sizeof(e.service), "%s", "desec.io");
	snprintf(e.host, sizeof(e.host), "%s", "me.dedyn.io");
	check(provider_url(&e, false, "203.0.113.7", u, sizeof(u)) &&
	      strstr(u, "username=me.dedyn.io&password=tok%20en&hostname=me.dedyn.io"),
	      "deSEC's user name is the name");
	snprintf(e.service, sizeof(e.service), "%s", "dyn.com");
	snprintf(e.user, sizeof(e.user), "%s", "a@b");
	check(provider_url(&e, true, "2001:db8::1", u, sizeof(u)) &&
	      strstr(u, "https://a%40b:tok%20en@members") && strstr(u, "myip=2001:db8::1"),
	      "one address for both families");
	snprintf(e.service, sizeof(e.service), "%s", "3322.org");
	check(!provider_url(&e, true, "2001:db8::1", u, sizeof(u)), "a provider without IPv6 has none");
	snprintf(e.service, sizeof(e.service), "%s", "custom");
	snprintf(e.url, sizeof(e.url), "%s", "https://x.example/?h=[DOMAIN]&t=[PASSWORD]&a=[IP]&[z]");
	check(provider_url(&e, false, "203.0.113.7", u, sizeof(u)) &&
	      !strcmp(u, "https://x.example/?h=me.dedyn.io&t=tok%20en&a=203.0.113.7&[z]"),
	      "an address of one's own");
	check(provider_took("good|nochg", 200, "nochg 203.0.113.7") &&
	      !provider_took("good|nochg", 200, "badauth") && !provider_took("good", 500, "good") &&
	      provider_took(NULL, 200, "whatever") && !provider_took("OK", 200, "KO"),
	      "whether an answer took the update");
	for (size_t i = 0; i < providers_n; i++) {
		struct url p;

		snprintf(e.service, sizeof(e.service), "%s", providers[i].name);
		if (providers[i].way == WAY_URL &&
		    (!provider_url(&e, false, "203.0.113.7", u, sizeof(u)) || !url_parse(u, &p) ||
		     (strchr(u, '[') && !strstr(u, "host["))))
			check(false, providers[i].name);
		if (providers[i].url6 && (!provider_url(&e, true, "2001:db8::1", u, sizeof(u)) ||
					  !url_parse(u, &p)))
			check(false, providers[i].name);
	}
	check(providers_n > 60 && provider_find("cloudflare.com-v4") && !provider_find("x"),
	      "every provider's address can be made and read");
}

static void test_conf(void)
{
	struct entry e[ENTRIES];
	struct conn_up c[CONNS];

	puts("the settings and the connections");
	check(conf_entries("DDNS1_SERVICE=\nDDNS2_SERVICE=duckdns.org\nDDNS2_HOST=a.duckdns.org\n"
			   "DDNS2_PASS=a=b c\nDDNS2_FAMILY=both\nDDNS2_ON=on\nDDNS2_CA=zerossl\n"
			   "DDNS9_HOST=x\nDDNS3_SERVICE=dyn.com\nX=1\nDDNS2_ONE", e) == 1 &&
	      e[0].id == 2 && !strcmp(e[0].pass, "a=b c") && e[0].v4 && e[0].v6 && e[0].on &&
	      !strcmp(e[0].ca, "zerossl"), "an entry with a provider and a name, and no other");
	check(conf_entries("DDNS1_SERVICE=x\nDDNS1_HOST=y\nDDNS1_FAMILY=6\n", e) == 1 && !e[0].v4 &&
	      e[0].v6 && !e[0].on, "one family alone, turned off");
	check(conf_conns("pppoe:1 ppp1 203.0.113.7 192.0.2.1,2001:db8::1,192.0.2.2 lan1,lan2\n"
			 "ipoe:2 wan100 10.0.0.2 192.0.2.1\nbroken\n", c) == 2 &&
	      !strcmp(c[0].way.iface, "ppp1") && c[0].way.ndns == 2 && c[0].nlan == 2 &&
	      !strcmp(c[0].lan[1], "lan2") && !strcmp(c[1].name, "ipoe:2") && !c[1].nlan,
	      "the connections, their servers of IPv4 and their networks");
	check(public4("203.0.113.7") && public4("8.8.8.8") && public4("100.63.0.1") &&
	      public4("172.32.0.1") && public4("192.169.0.1") && public4("100.128.0.1"),
	      "public addresses");
	check(!public4("192.168.1.2") && !public4("10.9.8.7") && !public4("172.16.0.1") &&
	      !public4("172.31.255.1") && !public4("100.64.0.1") && !public4("100.127.1.1") &&
	      !public4("169.254.1.1") && !public4("127.0.0.1") && !public4("0.0.0.0") &&
	      !public4("224.0.0.1") && !public4("") && !public4("x"),
	      "private ones, those of an operator's NAT, and none");
	check(public6("2001:db8::1") && !public6("fd00::1") && !public6("fe80::1") && !public6("::1"),
	      "of IPv6 too");
}

static int until(const char *path, const char *name)
{
	static char pem[32768];
	static uint8_t der[ACME_CHAIN_MAX];
	FILE *f = fopen(path, "r");
	long n;

	if (!f)
		return 1;
	pem[fread(pem, 1, sizeof(pem) - 1, f)] = '\0';
	fclose(f);
	n = acme_pem(pem, der, sizeof(der));
	printf("%lld\n", n < 0 ? -1LL : (long long)acme_until(der, (size_t)n, name));
	return 0;
}

int main(int argc, char **argv)
{
	uint8_t key[32], csr[768];
	char path[256];
	size_t n;
	FILE *f;

	if (argc == 4 && !strcmp(argv[1], "until"))
		return until(argv[2], argv[3]);
	test_json();
	test_text();
	test_dns();
	test_http();
	test_providers();
	test_conf();
	memset(key, 0x5a, sizeof(key));
	n = acme_csr("home.example.com", key, csr, sizeof(csr));
	check(n > 100, "a request for a certificate, which openssl reads next");
	snprintf(path, sizeof(path), "%s/csr.der", argc > 1 ? argv[1] : ".");
	f = fopen(path, "wb");
	if (!f || fwrite(csr, 1, n, f) != n || fclose(f))
		check(false, "the request is written");
	printf("%d checks, %d failed\n", g_run, g_failed);
	return g_failed != 0;
}
