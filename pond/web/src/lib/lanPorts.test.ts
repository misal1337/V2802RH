// SPDX-License-Identifier: GPL-2.0-only
// SPDX-FileCopyrightText: 2026 misal1337

import { describe, expect, it } from "vitest";
import type { Live } from "../api/types";
import { internets, lanPort, lanSlot, startAddress } from "./lanPorts";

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

  it("leaves a port that goes out by the other's connection a LAN port", () => {
    const x = live({
      ipoe: [ip(1, "dhcp")],
      lans: [lan(1, "ipoe:1"), lan(2, "ipoe:1", "eth1", "198.51.100.1/24")],
    });
    expect(lanPort(x, 2).mode).toBe("lan");
    expect(internets(x).map((p) => p.id)).toEqual([1]);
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
