// SPDX-License-Identifier: GPL-2.0-only
// SPDX-FileCopyrightText: 2026 misal1337

import type { Board } from "./boards";

/* Put here by vite.config.ts. */
declare const __BOARD__: Board;

/** The board this panel is built for. */
export const BOARD: Board = __BOARD__;
