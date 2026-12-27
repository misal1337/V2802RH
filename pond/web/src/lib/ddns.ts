// SPDX-License-Identifier: GPL-2.0-only
// SPDX-FileCopyrightText: 2026 misal1337

/*
 * The Dynamic DNS providers the ONU can tell its address, as ddnsd's table
 * has them (ddnsd/src/providers.c): what each asks for, a user name and a
 * password, a password alone or one token; whether it takes an IPv6 address;
 * and whether ddnsd can prove a name there for a certificate.
 */

export type Asks = "user" | "password" | "token";

export interface Provider {
  id: string;
  name: string;
  asks: Asks;
  six: boolean;
  cert: boolean;
}

const row = (id: string, name: string, asks: Asks, six = true, cert = false): Provider => ({
  id,
  name,
  asks,
  six,
  cert,
});

export const CUSTOM = "custom";

export const PROVIDERS: Provider[] = [
  row("cloudflare.com-v4", "Cloudflare", "token", true, true),
  row("3322.org", "3322.org", "user", false),
  row("all-inkl.com", "all-inkl.com", "user"),
  row("alviy.com", "alviy.com", "user", false),
  row("apertodns.com", "apertodns.com", "user"),
  row("apertodns.com-token", "apertodns.com, token", "token"),
  row("changeip.com", "changeip.com", "user", false),
  row("core-networks.de", "core-networks.de", "user"),
  row("ddo.jp", "ddo.jp", "password", false),
  row("desec.io", "deSEC", "token"),
  row("dhis.org", "dhis.org", "user"),
  row("dnsever.com", "dnsever.com", "user", false),
  row("dnsexit.com", "dnsexit.com", "user", false),
  row("dnshome.de", "dnshome.de", "user"),
  row("dnsmadeeasy.com", "dnsmadeeasy.com", "user", false),
  row("do.de", "do.de", "user"),
  row("dondominio.com", "dondominio.com", "user", false),
  row("duckdns.org", "Duck DNS", "token", true, true),
  row("dy.fi", "dy.fi", "user", false),
  row("dyn.com", "Dyn (DynDNS)", "user"),
  row("dyndns.it", "dyndns.it", "user", false),
  row("dynu.com", "dynu.com", "user"),
  row("dynv6.com", "dynv6", "token", true, true),
  row("easydns.com", "easydns.com", "user"),
  row("eurodns.com", "eurodns.com", "user"),
  row("afraid.org-v2-token", "FreeDNS (afraid.org), token", "token"),
  row("afraid.org-v2-basic", "FreeDNS (afraid.org), user name", "user"),
  row("gandi.net-v2", "Gandi", "token"),
  row("goip.de", "goip.de", "user"),
  row("he.net", "he.net", "password"),
  row("hetzner.cloud", "Hetzner", "token"),
  row("hosting.de", "hosting.de", "user"),
  row("infomaniak.com", "infomaniak.com", "user"),
  row("inwx.de", "inwx.de", "user"),
  row("ionos.com", "ionos.com", "token"),
  row("ipnodns.ru", "ipnodns.ru", "user", false),
  row("ipv64.net", "ipv64.net", "token"),
  row("joker.com", "joker.com", "user"),
  row("loopia.se", "loopia.se", "user"),
  row("moniker.com", "moniker.com", "password", false),
  row("mydns.jp", "mydns.jp", "user"),
  row("myonlineportal.net", "myonlineportal.net", "user"),
  row("mythic-beasts.com", "mythic-beasts.com", "user"),
  row("mythic-beasts.com-v2", "mythic-beasts.com (v2)", "user"),
  row("namecheap.com", "namecheap.com", "user", false),
  row("netcup.com-v2", "netcup.com", "token"),
  row("njal.la", "njal.la", "token"),
  row("no-ip.com", "No-IP", "user"),
  row("no-ip.pl", "no-ip.pl", "user"),
  row("nomadns.net", "nomadns.net", "user"),
  row("now-dns.com", "now-dns.com", "user"),
  row("nsupdate.info", "nsupdate.info", "user"),
  row("opendns.com", "opendns.com", "user", false),
  row("oray.com", "oray.com", "user", false),
  row("ovh.com", "ovh.com", "user"),
  row("porkbun.com-v3", "Porkbun", "user"),
  row("regfish.de", "regfish.de", "token"),
  row("schokokeks.org", "schokokeks.org", "user", false),
  row("selfhost.de", "selfhost.de", "user", false),
  row("simply.com", "simply.com", "user"),
  row("sitelutions.com", "sitelutions.com", "user", false),
  row("spdyn.de", "spdyn.de", "user"),
  row("strato.com", "strato.com", "user"),
  row("udmedia.de", "udmedia.de", "user"),
  row("variomedia.de", "variomedia.de", "user"),
  row("ydns.io", "ydns.io", "user"),
  row("zoneedit.com", "zoneedit.com", "user", false),
];

export const providerName = (id: string) => PROVIDERS.find((p) => p.id === id)?.name ?? id;

interface Up {
  id: string;
  ipv4: string;
  ipv4_public: boolean;
  ipv6: string | null;
}

export interface Offer {
  /** Whether a name can have the address of that family: only what the internet reaches. */
  v4: boolean;
  v6: boolean;
  /** The private IPv4 address there is instead of a public one. */
  private4: string | null;
}

/** What the connection @conn, or without one any of @conns, offers a name. */
export function offerOf(conns: readonly Up[], conn: string): Offer {
  const mine = conns.filter((c) => !conn || c.id === conn);
  const v4 = mine.some((c) => c.ipv4_public);
  return {
    v4,
    v6: mine.some((c) => c.ipv6 != null),
    private4: v4 ? null : (mine[0]?.ipv4 ?? null),
  };
}

export type Family = "4" | "6" | "both";

/** The families to choose from: each only with its public address, and IPv6 where the provider takes it. */
export const familiesOf = (o: Offer, six: boolean): Record<Family, boolean> => ({
  "4": o.v4,
  "6": o.v6 && six,
  both: o.v4 && o.v6 && six,
});

/** A full name, of letters, digits, hyphens and underscores between dots. */
export const HOST = /^(?=.{1,253}$)[A-Za-z0-9_-]+(\.[A-Za-z0-9_-]+)+$/;
