// SPDX-License-Identifier: GPL-2.0-only
// SPDX-FileCopyrightText: 2026 misal1337

import { useId } from "react";
import { BOARD } from "../lib/board";

/* The mark of WaveOS, three waves in the colours of the board: blue that ends in turquoise, or red that ends in orange. */
export function WaveLogo({ className = "size-6" }: { className?: string }) {
  const id = useId();
  return (
    <svg
      viewBox="0 0 24 24"
      fill="none"
      stroke={`url(#${id})`}
      strokeWidth="2.4"
      strokeLinecap="round"
      aria-hidden="true"
      className={className}
    >
      <linearGradient id={id} gradientUnits="userSpaceOnUse" x1="2" y1="5" x2="22" y2="19">
        <stop offset="0" stopColor={BOARD.wave[0]} />
        <stop offset={BOARD.waveMid} stopColor={BOARD.wave[1]} />
        <stop offset="1" stopColor={BOARD.wave[2]} />
      </linearGradient>
      <path d="M2.5 7c3.2-3.2 6.3-3.2 9.5 0s6.3 3.2 9.5 0" />
      <path d="M2.5 12.5c3.2-3.2 6.3-3.2 9.5 0s6.3 3.2 9.5 0" />
      <path d="M2.5 18c3.2-3.2 6.3-3.2 9.5 0s6.3 3.2 9.5 0" />
    </svg>
  );
}
