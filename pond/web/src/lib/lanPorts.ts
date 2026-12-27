// SPDX-License-Identifier: GPL-2.0-only
// SPDX-FileCopyrightText: 2026 misal1337

/*
 * The two LAN ports of the V2802RH, each of which has a service of the fibre's of
 * its own, a bridge or a connection of the ONU's, or is a LAN port. Port N has
 * network N, untagged, and the connections "pppoe:N" and "ipoe:N".
 */

import type { Live } from "../api/types";
import { ip4, ip4s, net4 } from "./ipv4";
import { fibre, ipoes, type LanView, lans, port, sessions } from "./state";

export type PortId = 1 | 2;
export type PortMode = "bridge" | "pppoe" | "dhcp" | "static" | "lan";

/** 1 is the blue 2.5G port, 2 the yellow 1G one. */
export const LAN_PORTS: readonly { id: PortId; dev: "eth0" | "eth1"; setting: "" | "eth1" }[] = [
  { id: 1, dev: "eth0", setting: "" },
  { id: 2, dev: "eth1", setting: "eth1" },
];

export const otherPort = (id: PortId): PortId => (id === 1 ? 2 : 1);

export interface LanPort {
  id: PortId;
  mode: PortMode;
  /** The connection of its own, "pppoe:N" or "ipoe:N"; none for a bridge or a LAN port. */
  conn: string | null;
  /** Its network, where a setting names one. */
  lan: LanView | undefined;
  /** Whether a cable's other end answers. */
  link: boolean;
  speedMbit: number | null;
  /** Whether its internet is there: the connection, or for a bridge the fibre and the cable. */
  up: boolean;
  address: string | null;
  prefix: string | null;
}

export function lanPort(live: Live | undefined, id: PortId): LanPort {
  const { dev, setting } = LAN_PORTS[id - 1] as (typeof LAN_PORTS)[number];
  const lan = lans(live).find((l) => l.vlan === "" && l.port === setting);
  const at = port(live, dev === "eth0" ? "sfp" : dev);
  const link = at?.carrier === 1;
  const base = { id, lan, link, speedMbit: at && at.speed_mbit > 0 ? at.speed_mbit : null };
  const none = { conn: null, up: false, address: null, prefix: null };
  const ppp = lan?.conn === `pppoe:${id}` && sessions(live).find((x) => x.id === id);
  if (ppp)
    return {
      ...base,
      mode: "pppoe",
      conn: `pppoe:${id}`,
      up: ppp.up,
      address: ppp.up ? ppp.ipv4 : null,
      prefix: ppp.up ? ppp.prefix : null,
    };
  const ip = lan?.conn === `ipoe:${id}` && ipoes(live).find((x) => x.id === id);
  if (ip)
    return {
      ...base,
      mode: ip.kind,
      conn: `ipoe:${id}`,
      up: ip.up,
      address: ip.up ? (ip.ipv4?.split("/")[0] ?? null) : null,
      prefix: ip.up ? ip.prefix : null,
    };
  /* Without a setting the first port is in the provider's bridge, the second a LAN port. */
  const bridged = !lan && (id === 1 || (live?.settings?.lans ?? []).some(isBridged));
  if (bridged) return { ...base, ...none, mode: "bridge", up: link && fibre(live).connected };
  return { ...base, ...none, mode: "lan" };
}

const isBridged = (l: { conn: string }) => l.conn === "bridge";

/**
 * The number port @id's network is saved under: the one it has, its own where that is
 * free, or else the first free one of the eight.
 */
export function lanSlot(live: Live | undefined, id: PortId): number {
  const all = live?.settings?.lans ?? [];
  const { setting } = LAN_PORTS[id - 1] as (typeof LAN_PORTS)[number];
  const has = all.find((l) => !l.vlan && (l.port ?? "") === setting);
  if (has) return has.id;
  const free = [id, 1, 2, 3, 4, 5, 6, 7, 8].filter((n) => !all.some((l) => l.id === n));
  /* Port 1 leaves the number of port 2 alone, and the other way round. */
  return free.find((n) => n === id || n > 2) ?? free[0] ?? id;
}

/** The ports that have an internet: "Internet 1" and "Internet 2" of the dashboard. */
export const internets = (live: Live | undefined): LanPort[] =>
  LAN_PORTS.map((p) => lanPort(live, p.id)).filter(
    (p) => p.mode !== "lan" && (p.mode !== "bridge" || p.link),
  );

const overlap = (a: string, b: string) => {
  const x = net4(a);
  const y = net4(b);
  return !!x && !!y && x.first <= y.last && y.first <= x.last;
};

/**
 * The address a port's network starts with: the management address @mgmt, or ten
 * networks on where the other port's network, @other, has that.
 */
export function startAddress(mgmt: string, other: string | undefined): string {
  if (!other || !overlap(mgmt, other)) return mgmt;
  const [host = "", len = "24"] = mgmt.split("/");
  const n = ip4(host);
  return n == null ? mgmt : `${ip4s(n + 10 * 256)}/${len}`;
}

/** Whether the networks @a and @b have an address in common. */
export const sharesAddresses = overlap;
