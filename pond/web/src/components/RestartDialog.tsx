// SPDX-License-Identifier: GPL-2.0-only
// SPDX-FileCopyrightText: 2026 misal1337

/*
 * The window over the page from the moment an update is accepted until the ONU
 * is back: installing, restarting with the seconds counted down, and done. The
 * page is then loaded again, as the new system brings its own.
 */

import { CircleAlert, CircleCheck } from "lucide-react";
import { useEffect, useRef, useState } from "react";
import { useI18n } from "../i18n";
import { heard, RESTART_S, restartOf, START } from "../lib/restart";

/** How often the ONU is asked, and how long an answer may take, in ms. */
const EVERY = 2_000;
const WAIT = 4_000;

async function answers(): Promise<boolean> {
  try {
    const r = await fetch("/api/health", {
      cache: "no-store",
      signal: AbortSignal.timeout(WAIT),
    });
    return r.ok;
  } catch {
    return false;
  }
}

export function RestartDialog({ version }: { version: string }) {
  const { t } = useI18n();
  const dialog = useRef<HTMLDialogElement>(null);
  const [silence, setSilence] = useState(START);
  const [now, setNow] = useState(Date.now());
  const r = restartOf(silence, now);
  const back = r.stage === "back";

  useEffect(() => {
    dialog.current?.showModal();
    const id = setInterval(() => setNow(Date.now()), 250);
    return () => clearInterval(id);
  }, []);

  useEffect(() => {
    if (back) {
      const id = setTimeout(() => window.location.reload(), 2_500);
      return () => clearTimeout(id);
    }
    let on = true;
    let id: ReturnType<typeof setTimeout>;
    const ask = async () => {
      const at = Date.now();
      const ok = await answers();
      if (!on) return;
      setSilence((s) => heard(s, ok, at));
      id = setTimeout(ask, EVERY);
    };
    void ask();
    return () => {
      on = false;
      clearTimeout(id);
    };
  }, [back]);

  return (
    <dialog
      ref={dialog}
      className="modal"
      aria-label={t("system.update")}
      onCancel={(e) => e.preventDefault()}
    >
      <div className="modal-box grid max-w-sm justify-items-center gap-4 text-center">
        <h2 className="text-base font-semibold" aria-live="polite">
          {t(
            back
              ? "system.updDone"
              : r.stage === "restarting"
                ? "system.updRestarting"
                : "system.updInstalling",
          )}
        </h2>
        {back ? (
          <CircleCheck className="size-16 text-success" aria-hidden />
        ) : r.stage === "restarting" && r.left > 0 ? (
          <div
            className="radial-progress tabular text-2xl font-semibold text-info"
            style={{
              "--value": (r.left / RESTART_S) * 100,
              "--size": "6rem",
              "--thickness": "5px",
            }}
            role="timer"
          >
            <span className="text-base-content">{r.left}</span>
          </div>
        ) : (
          <progress className="progress progress-info my-4 h-2 w-full" />
        )}
        <p className="text-sm text-base-content/70">
          {back
            ? t("system.updReload")
            : r.stage === "installing"
              ? t("system.updVersion", { version })
              : r.left > 0
                ? t("system.updSeconds")
                : t("system.updLonger")}
        </p>
        {!back && (
          <p className="flex items-center gap-2 text-sm font-medium">
            <CircleAlert className="size-4 shrink-0 text-warning" aria-hidden />
            {t("system.updPower")}
          </p>
        )}
        {r.stage === "restarting" && r.late && (
          <p role="alert" className="text-sm">
            {t("system.updLate")}
          </p>
        )}
      </div>
    </dialog>
  );
}
