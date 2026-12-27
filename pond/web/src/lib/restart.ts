// SPDX-License-Identifier: GPL-2.0-only
// SPDX-FileCopyrightText: 2026 misal1337

/*
 * What follows an update on an ONU that writes it over the running system: it
 * goes on answering while it writes, falls silent as it restarts, and answers
 * again. The page tells which by whether /api/health answers.
 */

/** The seconds that are counted down once the ONU is silent. */
export const RESTART_S = 60;
/** A shorter silence is a lost answer, no restart. */
export const SILENT_S = 8;
/** After this long without an answer something may be wrong. */
export const LATE_S = 240;

export type Restart =
  | { stage: "installing" }
  /** @left is 0 once the time is over and the ONU is not back. */
  | { stage: "restarting"; left: number; late: boolean }
  | { stage: "back" };

/** Since when, in ms, the ONU has not answered; null while it does. */
export type Silence = { since: number | null; back: boolean };

export const START: Silence = { since: null, back: false };

/** @s after an attempt that was begun at @at and was answered or not. */
export function heard(s: Silence, answered: boolean, at: number): Silence {
  if (s.back) return s;
  if (!answered) return s.since == null ? { since: at, back: false } : s;
  return { since: null, back: s.since != null && at - s.since >= SILENT_S * 1000 };
}

export function restartOf(s: Silence, now: number): Restart {
  if (s.back) return { stage: "back" };
  const silent = s.since == null ? 0 : (now - s.since) / 1000;
  if (silent < SILENT_S) return { stage: "installing" };
  return {
    stage: "restarting",
    left: Math.max(0, Math.ceil(RESTART_S - silent)),
    late: silent >= LATE_S,
  };
}
