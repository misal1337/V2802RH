// SPDX-License-Identifier: GPL-2.0-only
// SPDX-FileCopyrightText: 2026 misal1337

import { describe, expect, it } from "vitest";
import { familiesOf, HOST, offerOf, PROVIDERS } from "./ddns";

const open = { id: "pppoe:1", ipv4: "203.0.113.7", ipv4_public: true, ipv6: "2001:db8::7" };
const nat = { id: "ipoe:2", ipv4: "100.64.0.7", ipv4_public: false, ipv6: null };

describe("what a connection offers a name", () => {
  it("is each family with a public address, by itself", () => {
    expect(offerOf([open, nat], "pppoe:1")).toEqual({ v4: true, v6: true, private4: null });
    expect(offerOf([open, nat], "ipoe:2")).toEqual({
      v4: false,
      v6: false,
      private4: "100.64.0.7",
    });
    expect(offerOf([{ ...nat, ipv6: "2001:db8::8" }], "")).toMatchObject({ v4: false, v6: true });
    expect(offerOf([nat, open], "").v4).toBe(true);
    expect(offerOf([], "pppoe:1")).toEqual({ v4: false, v6: false, private4: null });
  });

  it("changes with the address, private to public and back", () => {
    const at = (c: typeof nat) => familiesOf(offerOf([c], "ipoe:2"), true)["4"];
    expect(at(nat)).toBe(false);
    expect(at({ ...nat, ipv4: "203.0.113.9", ipv4_public: true })).toBe(true);
    expect(at(nat)).toBe(false);
  });

  it("has IPv6 only where the provider takes it, and both only with both", () => {
    expect(familiesOf(offerOf([open], ""), false)).toEqual({ "4": true, "6": false, both: false });
    expect(familiesOf({ v4: false, v6: true, private4: null }, true)).toEqual({
      "4": false,
      "6": true,
      both: false,
    });
  });
});

it("a name is a full one", () => {
  expect(HOST.test("home.example.com")).toBe(true);
  for (const bad of ["home", "a b.example.com", ".example.com", "a..b", "x.y;z", ""])
    expect(HOST.test(bad)).toBe(false);
});

it("the providers of certificates take a token, and Duck DNS does", () => {
  expect(PROVIDERS.filter((p) => p.cert).every((p) => p.asks === "token")).toBe(true);
  expect(PROVIDERS.find((p) => p.id === "duckdns.org")?.asks).toBe("token");
  expect(new Set(PROVIDERS.map((p) => p.id)).size).toBe(PROVIDERS.length);
});
