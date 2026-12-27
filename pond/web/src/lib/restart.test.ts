// SPDX-License-Identifier: GPL-2.0-only
// SPDX-FileCopyrightText: 2026 misal1337

import { expect, test } from "vitest";
import { heard, restartOf, START } from "./restart";

test("it installs while the ONU answers, and over one lost answer", () => {
  let s = heard(START, true, 0);
  s = heard(s, false, 2_000);
  expect(restartOf(s, 5_000).stage).toBe("installing");
  s = heard(s, true, 6_000);
  expect(s.back).toBe(false);
  expect(restartOf(s, 60_000).stage).toBe("installing");
});

test("a silent ONU restarts, counted down from its first silence", () => {
  const s = heard(heard(START, false, 1_000), false, 9_000);
  expect(restartOf(s, 11_000)).toEqual({ stage: "restarting", left: 50, late: false });
  expect(restartOf(s, 100_000)).toEqual({ stage: "restarting", left: 0, late: false });
  expect(restartOf(s, 241_000)).toEqual({ stage: "restarting", left: 0, late: true });
});

test("it is back with its first answer after that, and stays so", () => {
  let s = heard(START, false, 0);
  s = heard(s, true, 45_000);
  expect(restartOf(s, 45_000).stage).toBe("back");
  expect(heard(s, false, 46_000).back).toBe(true);
});
