// SPDX-License-Identifier: GPL-2.0-only
// SPDX-FileCopyrightText: 2026 misal1337

import { describe, expect, it } from "vitest";
import type { Live } from "../api/types";
import {
  connOf,
  forget,
  freePlace,
  freePorts,
  givePorts,
  internets,
  lanPort,
  lanSlot,
  savedOf,
  startAddress,
  turnOff,
  wans,
} from "./lanPorts";

const lan = (id: number, conn: string, port = "", address = "192.0.2.1/24") => ({
  id,
  conn,
  port,
  vlan: "",
  address,
  dhcp: "on",
  pool_from: "",
  pool_to: "",
  lease_s: 86400,
});
const at = (name: string, carrier: number) => ({
  name,
  carrier,
  operstate: carrier ? "up" : "down",
  speed_mbit: 1000,
});
const live = (settings: object, yellow = 1) =>
  ({
    ports: [at("eth0", 1), at("eth1", yellow)],
    settings: { sessions: [], ipoe: [], lans: [], ...settings },
  }) as unknown as Live;
const ip = (id: number, kind: string) => ({
  id,
  kind,
  up: true,
  ipv4: "203.0.113.9",
  vlan: "100",
  dns: "",
  dns_now: "",
});

describe("the LAN ports", () => {
  it("are a bridge and a LAN port where nothing is set", () => {
    expect(lanPort(live({}), 1).mode).toBe("bridge");
    expect(lanPort(live({}), 2).mode).toBe("lan");
    expect(internets(live({})).map((p) => p.id)).toEqual([1]);
  });

  it("are both bridges where the second is set as one", () => {
    const x = live({ lans: [lan(2, "bridge", "eth1")] });
    expect(lanPort(x, 2).mode).toBe("bridge");
    expect(internets(x).map((p) => p.id)).toEqual([1, 2]);
  });

  it("shows no bridge without a cable", () => {
    expect(internets(live({ lans: [lan(2, "bridge", "eth1")] }, 0)).map((p) => p.id)).toEqual([1]);
  });

  it("have a connection each", () => {
    const x = live({
      ipoe: [ip(1, "static"), ip(2, "dhcp")],
      lans: [lan(1, "ipoe:1"), lan(2, "ipoe:2", "eth1", "198.51.100.1/24")],
    });
    expect([lanPort(x, 1).mode, lanPort(x, 2).mode]).toEqual(["static", "dhcp"]);
    expect(lanPort(x, 2).address).toBe("203.0.113.9");
  });

  it("are one internet where both have one connection", () => {
    const x = live({
      ipoe: [ip(6, "dhcp")],
      lans: [lan(1, "ipoe:6"), lan(2, "ipoe:6", "eth1", "198.51.100.1/24")],
    });
    expect(lanPort(x, 2).mode).toBe("dhcp");
    expect(internets(x).map((p) => p.id)).toEqual([1]);
    expect(wans(x)).toMatchObject([{ place: 1, kind: "dhcp", ports: [1, 2] }]);
    expect(freePorts(x)).toEqual([]);
  });
});

describe("the list of connections", () => {
  it("has the bridge of a new ONU, and room for one more", () => {
    expect(wans(live({}))).toMatchObject([{ place: 1, kind: "bridge", ports: [1] }]);
    expect([freePorts(live({})), freePlace(live({}))]).toEqual([[2], 2]);
  });

  it("has one bridge for both ports, and no two in one place", () => {
    expect(wans(live({ lans: [lan(2, "bridge", "eth1")] }))).toMatchObject([
      { place: 1, ports: [1, 2] },
    ]);
    /* The connection made on the blue port, moved to the yellow one. */
    const x = live({ ipoe: [ip(1, "static")], lans: [lan(2, "ipoe:1", "eth1")] });
    expect(wans(x)).toMatchObject([
      { place: 2, kind: "bridge", ports: [1] },
      { place: 1, kind: "static", ports: [2] },
    ]);
  });
});

describe("the ports given to a connection", () => {
  const M = "192.168.0.1/24";
  it("have a network each, the first at the ONU's address", () => {
    const { values, drop } = givePorts(live({}), "pppoe:1", [1, 2], [1], M, true);
    expect(drop).toBeNull();
    expect(values).toMatchObject({
      LAN1_CONN: "pppoe:1",
      LAN1_PORT: "",
      LAN1_ADDRESS: M,
      LAN1_IPV6: "on",
      LAN2_CONN: "pppoe:1",
      LAN2_PORT: "eth1",
      LAN2_ADDRESS: "192.168.10.1/24",
      LAN2_IPV6: "off",
    });
  });

  it("keep the addresses they have, and leave the other port alone", () => {
    const x = live({ ipoe: [ip(2, "static")], lans: [lan(2, "ipoe:2", "eth1", M)] });
    const { values } = givePorts(x, "pppoe:1", [1], [1], M, false);
    expect(values).toMatchObject({ LAN1_ADDRESS: "192.168.10.1/24", LAN1_IPV6: "off" });
    expect(Object.keys(values).some((k) => k.startsWith("LAN2"))).toBe(false);
  });

  it("stay LAN ports when they are taken away", () => {
    const x = live({ ipoe: [ip(2, "static")], lans: [lan(2, "ipoe:2", "eth1", M)] });
    expect(givePorts(x, "ipoe:2", [], [2], M, false).values).toMatchObject({
      LAN2_CONN: "none",
      LAN2_ADDRESS: M,
    });
  });

  it("have no network in the blue port's bridge", () => {
    const x = live({ ipoe: [ip(1, "static")], lans: [lan(1, "ipoe:1")] });
    expect(givePorts(x, "bridge", [1, 2], [1], M, false)).toEqual({
      drop: 1,
      values: { LAN2_CONN: "bridge", LAN2_VLAN: "", LAN2_PORT: "eth1" },
    });
  });
});

describe("a port's network", () => {
  it("has the port's number, or a free one beside a guest network", () => {
    expect(lanSlot(live({}), 2)).toBe(2);
    expect(lanSlot(live({ lans: [{ ...lan(2, "ipoe:1"), vlan: "20" }] }), 2)).toBe(3);
    expect(lanSlot(live({ lans: [lan(5, "bridge", "eth1")] }), 2)).toBe(5);
  });
});

describe("a network's first address", () => {
  it("is the management address unless the other port has it", () => {
    expect(startAddress("192.0.2.1/24", undefined)).toBe("192.0.2.1/24");
    expect(startAddress("192.0.2.1/24", "198.51.100.1/24")).toBe("192.0.2.1/24");
    expect(startAddress("192.168.0.1/24", "192.168.0.1/24")).toBe("192.168.10.1/24");
  });
});

describe("what a port was given", () => {
  const ppp = (on?: string) => ({
    id: 2,
    user: "u",
    secret_set: true,
    vlan: "100",
    family: "both",
    on,
  });
  const x = live({
    sessions: [ppp("off")],
    ipoe: [ip(2, "static"), { ...ip(7, "dhcp"), on: "off" }],
    lans: [lan(2, "ipoe:2", "eth1")],
  });

  it("stays while another type is in use", () => {
    const s = savedOf(x, 2);
    expect([s.pppoe?.user, s.static?.id, s.dhcp?.id]).toEqual(["u", 2, 7]);
    expect(lanPort(x, 2).mode).toBe("static");
    expect(savedOf(x, 1)).toEqual({});
  });

  it("is turned off, not removed, by another type", () => {
    expect(turnOff(x, 2, connOf(2, "pppoe"))).toEqual({ IPOE2_ON: "off" });
    expect(turnOff(x, 2, connOf(2, "static"))).toEqual({});
  });

  it("goes when a person clears it", () => {
    expect(forget(x, 2)).toEqual({ PPPOE2_USER: "", IPOE2_KIND: "", IPOE7_KIND: "" });
  });

  it("is nothing where nothing was given", () => {
    expect(turnOff(live({}), 2, null)).toEqual({});
    expect(forget(live({}), 2)).toEqual({});
  });
});
