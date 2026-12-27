// SPDX-License-Identifier: GPL-2.0-only
// SPDX-FileCopyrightText: 2026 misal1337

/*
 * What the panel says and shows of the board it is built for. vite.config.ts
 * picks one by POND_BOARD, the host name of the build's configuration, for lib/board.ts and
 * index.html; its picture takes the place of the Wave Fiber's there too.
 */
export type Board = {
  /** The device's name, and the one its maker gives it in full. */
  name: string;
  full: string;
  host: string;
  /** Where its firmware is published. */
  repo: string;
  /** What follows the product name in the title and the browser's tab. */
  title: string;
  /** Whether the picture shows the front with its lights. */
  lights: boolean;
  /** Its LAN ports: with two, each has a service of its own (lib/lanPorts.ts). */
  lanPorts: 1 | 2;
  /** The laser driver, and the MiB of memory and flash. */
  optics: string;
  ramMib: number;
  flashMib: number;
  /** The colours of the waves, from their start to their end, and where the middle one is. */
  wave: readonly [string, string, string];
  waveMid: number;
};

export const WAVE_FIBER: Board = {
  name: "Wave Fiber",
  full: "Ubiquiti Wave Fiber ONU",
  host: "wave-fiber-onu",
  repo: "https://github.com/misal1337/waveos",
  title: "GPON",
  lights: true,
  lanPorts: 1,
  optics: "RTL8290C",
  ramMib: 64,
  flashMib: 16,
  wave: ["#1f6feb", "#1c86e8", "#17b8d0"],
  waveMid: 0.55,
};

export const V2802RH: Board = {
  name: "V2802RH",
  full: "V2802RH ONU",
  host: "v2802rh",
  repo: "https://github.com/misal1337/V2802RH",
  title: "V2802RH",
  lights: false,
  lanPorts: 2,
  optics: "GN25L95",
  ramMib: 32,
  flashMib: 4,
  wave: ["#e6000a", "#ec1c0a", "#ff7d1a"],
  waveMid: 0.6,
};

/** The board of the configuration's host name @host; the Wave Fiber for any other. */
export const boardOf = (host: string | undefined): Board =>
  host === "vsol-v2802rh" ? V2802RH : WAVE_FIBER;

/** The model @model without the name of the V2802RH's maker. */
export const modelName = (model: string | undefined) => model?.replace(/^VSOL (?=V2802RH)/, "");

/** The page @html, which is written for the Wave Fiber, with the title and the icon of @board. */
export function boardPage(html: string, board: Board): string {
  const hash = (c: string) => c.replace("#", "%23");
  const at = (n: number) => `offset='${String(n).replace(/^0/, "")}'`;
  let page = html
    .replace(` – ${WAVE_FIBER.title}</title>`, ` – ${board.title}</title>`)
    .replace(at(WAVE_FIBER.waveMid), at(board.waveMid));
  WAVE_FIBER.wave.forEach((c, i) => {
    page = page.replace(hash(c), hash(board.wave[i] ?? c));
  });
  return page;
}
