// SPDX-License-Identifier: GPL-2.0-only
// SPDX-FileCopyrightText: 2026 misal1337

/*
 * The two LAN ports of the V2802RH and the internet connections they are given: a
 * connection is a bridge, or PPPoE, DHCP or a static address of the ONU's, and has
 * one port or both. A port of no connection reaches the ONU alone.
 *
 * There are two places for a connection, as there are two ports. Place N has the
 * ONU's connections "pppoe:N", "ipoe:N" for a static address and "ipoe:N+5" for
 * DHCP, and keeps what each was given while another is in use, or none, so that a
 * person can go back to it. Port N's network is untagged.
 */

import type { Live } from "../api/types";
import { BOARD } from "./board";
import { ip4, ip4s, net4 } from "./ipv4";
import { poolFor } from "./pool";
import {
  fibre,
  type IpoeView,
  ipoes,
  type LanView,
  lans,
  port,
  type SessionView,
  savedIpoes,
  savedSessions,
  sessions,
  type Tone,
} from "./state";

export type PortId = 1 | 2;
export type PortMode = "bridge" | "pppoe" | "dhcp" | "static" | "lan";

/** 1 is the blue 2.5G port, 2 the yellow 1G one. */
export const LAN_PORTS: readonly { id: PortId; dev: "eth0" | "eth1"; setting: "" | "eth1" }[] = [
  { id: 1, dev: "eth0", setting: "" },
  { id: 2, dev: "eth1", setting: "eth1" },
];

/** The number of place @id's connection of @kind; DHCP had the static one's before v0.8. */
const ipoeSlot = (id: PortId, kind: "static" | "dhcp") => (kind === "static" ? id : id + 5);

/** What the ONU keeps of each type of connection of place @id, in use or not. */
export function savedOf(live: Live | undefined, id: PortId) {
  const at = (n: number) => savedIpoes(live).find((x) => x.id === n);
  const first = at(ipoeSlot(id, "static"));
  const second = at(ipoeSlot(id, "dhcp"));
  return {
    pppoe: savedSessions(live).find((x) => x.id === id),
    static: first?.kind === "static" ? first : undefined,
    dhcp: second?.kind === "dhcp" ? second : first?.kind === "dhcp" ? first : undefined,
  } as { pppoe?: SessionView; static?: IpoeView; dhcp?: IpoeView };
}

/** The connection @mode is in place @id. */
export const connOf = (id: PortId, mode: "pppoe" | "dhcp" | "static") =>
  mode === "pppoe" ? `pppoe:${id}` : `ipoe:${ipoeSlot(id, mode)}`;

type Lines = Record<string, string | undefined>;

/** The settings that turn off what place @id has, but for the connection @keep: its values stay. */
export function turnOff(live: Live | undefined, id: PortId, keep: string | null): Lines {
  const s = savedOf(live, id);
  const out: Lines = {};
  if (s.pppoe && !s.pppoe.off && keep !== `pppoe:${id}`) out[`SESSION${id}_ON`] = "off";
  for (const x of [s.static, s.dhcp])
    if (x && !x.off && keep !== `ipoe:${x.id}`) out[`IPOE${x.id}_ON`] = "off";
  return out;
}

/** The settings that forget every connection place @id was given. */
export function forget(live: Live | undefined, id: PortId): Lines {
  const s = savedOf(live, id);
  const out: Lines = {};
  if (s.pppoe) out[`PPPOE${id}_USER`] = "";
  for (const x of [s.static, s.dhcp]) if (x) out[`IPOE${x.id}_KIND`] = "";
  return out;
}

export interface LanPort {
  id: PortId;
  mode: PortMode;
  /** The ONU's connection it has, "pppoe:N" or "ipoe:N"; none for a bridge or a LAN port. */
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
  const ppp = sessions(live).find((x) => lan?.conn === `pppoe:${x.id}`);
  if (ppp)
    return {
      ...base,
      mode: "pppoe",
      conn: `pppoe:${ppp.id}`,
      up: ppp.up,
      address: ppp.up ? ppp.ipv4 : null,
      prefix: ppp.up ? ppp.prefix : null,
    };
  const ip = ipoes(live).find((x) => lan?.conn === `ipoe:${x.id}`);
  if (ip)
    return {
      ...base,
      mode: ip.kind,
      conn: `ipoe:${ip.id}`,
      up: ip.up,
      address: ip.up ? (ip.ipv4?.split("/")[0] ?? null) : null,
      prefix: ip.up ? ip.prefix : null,
    };
  /* Without a setting the first port is in the provider's bridge, the second a LAN port. */
  const bridged = !lan && (id === 1 || (live?.settings?.lans ?? []).some(isBridged));
  if (bridged) return { ...base, ...none, mode: "bridge", up: link && fibre(live).connected };
  return { ...base, ...none, mode: "lan" };
}

/** The colour of the first port's link: blue for a bridge, up or down, all over the panel. */
export function linkTone(live: Live | undefined, up: boolean): Tone {
  if (BOARD.lanPorts === 2 && lanPort(live, 1).mode === "bridge") return "info";
  return up ? "good" : "bad";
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

/** An internet connection, as the list on the page has it: one row, whatever ports it has. */
export interface Wan {
  /** The place its values are kept in. */
  place: PortId;
  kind: Exclude<PortMode, "lan">;
  ports: PortId[];
  conn: string | null;
  up: boolean;
  address: string | null;
  prefix: string | null;
}

/** The place of the connection @conn. */
const placeOf = (conn: string): PortId => {
  const n = Number(conn.split(":")[1]);
  return (n > 5 ? n - 5 : n) === 2 ? 2 : 1;
};

export function wans(live: Live | undefined): Wan[] {
  const out: Wan[] = [];
  const at = LAN_PORTS.map((p) => lanPort(live, p.id));
  for (const p of at) {
    if (p.mode === "lan") continue;
    const same = out.find((w) => w.conn === p.conn && w.kind === p.mode);
    if (same) {
      same.ports.push(p.id);
      same.up ||= p.up;
      continue;
    }
    out.push({
      place: p.conn ? placeOf(p.conn) : p.id,
      kind: p.mode,
      ports: [p.id],
      conn: p.conn,
      up: p.up,
      address: p.address,
      prefix: p.prefix,
    });
  }
  /* A bridge has the place the ONU's connection beside it leaves. */
  for (const w of out)
    if (!w.conn && out.some((x) => x !== w && x.place === w.place)) w.place = w.place === 1 ? 2 : 1;
  return out;
}

/** The ports of no connection. */
export const freePorts = (live: Live | undefined): PortId[] =>
  LAN_PORTS.map((p) => p.id).filter((id) => lanPort(live, id).mode === "lan");

/** The place a new connection takes: that of its first port, where it is free. */
export function freePlace(live: Live | undefined): PortId {
  const used = wans(live).map((w) => w.place);
  const first = freePorts(live)[0] ?? 1;
  return used.includes(first) ? (first === 1 ? 2 : 1) : first;
}

/**
 * The settings that give the ports @ports to @conn, "bridge" or a connection of the ONU's,
 * and take it from the ports of @had that are not among them; a port that has no
 * network yet gets one, the ONU's address @mgmt where the other port's has not got it.
 * @drop is the network of the blue port that a bridge takes away. A session's IPv6
 * (@v6) goes to the first of its ports.
 */
export function givePorts(
  live: Live | undefined,
  conn: string,
  ports: PortId[],
  had: PortId[],
  mgmt: string,
  v6: boolean,
): { values: Lines; drop: number | null } {
  const values: Lines = {};
  let drop: number | null = null;
  const address: Partial<Record<PortId, string>> = {};
  const next = (id: PortId) => (ports.includes(id) ? conn : had.includes(id) ? "none" : undefined);
  for (const { id } of LAN_PORTS) {
    const now = lanPort(live, id);
    if (next(id) === undefined && now.mode !== "bridge" && now.lan) address[id] = now.lan.address;
  }
  for (const { id, setting } of LAN_PORTS) {
    const to = next(id);
    if (to === undefined) continue;
    const has = lanPort(live, id).lan;
    if (to === "bridge" && id === 1) {
      drop = has?.id ?? null;
      continue;
    }
    const n = lanSlot(live, id);
    values[`LAN${n}_CONN`] = to;
    values[`LAN${n}_VLAN`] = "";
    values[`LAN${n}_PORT`] = setting;
    if (to === "bridge") continue;
    const other = address[id === 1 ? 2 : 1];
    const mine =
      has?.address && !(other && overlap(has.address, other))
        ? has.address
        : startAddress(mgmt, other);
    address[id] = mine;
    values[`LAN${n}_ADDRESS`] = mine;
    values[`LAN${n}_DHCP`] = "on";
    /* The ONU hands a session's prefix to one network: that of its first port. */
    values[`LAN${n}_IPV6`] = v6 && id === ports[0] ? "on" : "off";
    if (has?.address !== mine) {
      const pool = poolFor(mine);
      values[`LAN${n}_POOL_FROM`] = pool?.from;
      values[`LAN${n}_POOL_TO`] = pool?.to;
    }
  }
  return { values, drop };
}

/** The connections of the dashboard, each by its first port: a bridge where it has a cable. */
export function internets(live: Live | undefined): LanPort[] {
  const at = LAN_PORTS.map((p) => lanPort(live, p.id));
  return at.filter(
    (p, i) =>
      p.mode !== "lan" &&
      (p.mode !== "bridge" || p.link) &&
      !at.slice(0, i).some((x) => x.conn && x.conn === p.conn),
  );
}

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
