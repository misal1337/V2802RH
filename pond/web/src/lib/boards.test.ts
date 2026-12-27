// SPDX-License-Identifier: GPL-2.0-only
// SPDX-FileCopyrightText: 2026 misal1337

import { readFileSync } from "node:fs";
import { describe, expect, it } from "vitest";
import { boardOf, boardPage, modelName, V2802RH, WAVE_FIBER } from "./boards";

const html = readFileSync(new URL("../../index.html", import.meta.url), "utf8");

describe("the board of a build", () => {
  it("is the one of its host name, else the Wave Fiber", () => {
    expect(boardOf("vsol-v2802rh")).toBe(V2802RH);
    expect(boardOf("wave-fiber-onu")).toBe(WAVE_FIBER);
    expect(boardOf(undefined)).toBe(WAVE_FIBER);
  });

  it("leaves the Wave Fiber's page as it is", () => {
    expect(boardPage(html, WAVE_FIBER)).toBe(html);
  });

  it("puts the V2802RH's name and colours in the page, and none of the Wave Fiber's", () => {
    const page = boardPage(html, V2802RH);
    expect(page).toContain("<title>WaveOS – V2802RH</title>");
    for (const c of V2802RH.wave) expect(page).toContain(c.replace("#", "%23"));
    for (const c of WAVE_FIBER.wave) expect(page).not.toContain(c.replace("#", "%23"));
    expect(page).toContain("offset='.6'");
  });

  it("calls the V2802RH by its name alone, and any other by its whole one", () => {
    expect(modelName("VSOL V2802RH")).toBe("V2802RH");
    expect(modelName(WAVE_FIBER.full)).toBe(WAVE_FIBER.full);
    expect(modelName(undefined)).toBeUndefined();
  });

  it("has the host name that the V2802RH's firmware has", () => {
    const at = "../../../../br2-external";
    const read = (p: string) => readFileSync(new URL(`${at}/${p}`, import.meta.url), "utf8");
    const built = /BR2_TARGET_GENERIC_HOSTNAME="(.*)"/.exec(read("configs/vsol_v2802rh_defconfig"));
    expect(boardOf(built?.[1])).toBe(V2802RH);
    expect(read("board/vsol_v2802rh/overlay/etc/hostname").trim()).toBe(V2802RH.host);
  });
});
