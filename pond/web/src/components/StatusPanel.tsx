// SPDX-License-Identifier: GPL-2.0-only
// SPDX-FileCopyrightText: 2026 misal1337

/*
 * The panel beside the overview: the ONU itself with its state, how it is
 * connected (as a bridge, or by its own connection), and the provider.
 */

import { Link } from "@tanstack/react-router";
import { ArrowDown, ArrowUp, Globe } from "lucide-react";
import { type ReactNode, useState } from "react";
import { useMgmt } from "../api/config";
import { useLive, useTraffic } from "../api/live";
import { useI18n } from "../i18n";
import { BOARD } from "../lib/board";
import { deviceName } from "../lib/deviceName";
import { bitrate, bytes, dbmText, decimal, duration, percent } from "../lib/format";
import { type Isp, logoOf, useIsp } from "../lib/isp";
import { madeOf } from "../lib/kernel";
import type { LanPort } from "../lib/lanPorts";
import { fibre, hostLink, LIGHT_TONE, memory, session, thermal } from "../lib/state";
import { used } from "../pages/internet/conns";
import { DeviceLights } from "./DeviceLights";
import { BridgeDot, Dot } from "./ui";

function Line({
  name,
  below,
  children,
}: {
  name: ReactNode;
  /** Said by a card right below on a phone, which leaves it out here. */
  below?: boolean;
  children: ReactNode;
}) {
  return (
    <div
      className={`flex h-5 items-center justify-between gap-3 leading-5 ${below ? "max-sm:hidden" : ""}`}
    >
      <dt className="shrink-0 text-base-content/80">{name}</dt>
      <dd className="tabular min-w-0 truncate text-right font-medium">{children}</dd>
    </div>
  );
}

export const PORT_KIND = {
  bridge: "overview.bridge",
  pppoe: "ports.pppoe",
  dhcp: "ports.dhcp",
  static: "internet.modeStatic",
  lan: "ports.lanPort",
} as const;

const KIND = { pppoe: "PPPoE", static: "internet.tabStatic", dhcp: "DHCP" } as const;

/** Both ways of the traffic, down and up in their two colours. */
export function UpDown({ up, down }: { up?: number; down?: number }) {
  const { lang } = useI18n();
  return (
    <span className="tabular inline-flex items-center gap-2 whitespace-nowrap">
      <span className="inline-flex items-center text-down">
        <ArrowDown className="size-3" />
        {bitrate(down, lang)}
      </span>
      <span className="inline-flex items-center text-up">
        <ArrowUp className="size-3" />
        {bitrate(up, lang)}
      </span>
    </span>
  );
}

/* The provider's logo, or a globe while there is none. */
function Logo({ isp, className }: { isp: Isp | null; className: string }) {
  const [bad, setBad] = useState(0);
  return isp && bad !== isp.asn ? (
    <img
      src={logoOf(isp)}
      alt=""
      referrerPolicy="no-referrer"
      className={`soft-in rounded-md ${className}`}
      onError={() => setBad(isp.asn)}
    />
  ) : (
    <Globe className={`text-base-content/60 ${className}`} />
  );
}

/**
 * "Internet 1 | Internet 2": the chosen one blue, a dot each for up and down. There
 * is no switch for a port alone.
 */
function InternetSwitch({
  list,
  chosen,
  onChoose,
}: {
  list: LanPort[];
  chosen: LanPort | undefined;
  onChoose: (id: LanPort["id"]) => void;
}) {
  const { t } = useI18n();
  if (list.length < 2) return null;
  return (
    <fieldset
      aria-label={t("ports.switch")}
      className="flex h-8 items-center divide-x divide-base-content/20 rounded-md border border-base-content/15"
    >
      {list.map((p) => (
        <button
          key={p.id}
          type="button"
          aria-pressed={p.id === chosen?.id}
          onClick={() => onChoose(p.id)}
          className={`flex h-3.5 min-w-0 flex-1 cursor-pointer items-center justify-center gap-1.5 whitespace-nowrap px-2 text-[13px] transition-colors ${p.id === chosen?.id ? "text-info" : ""}`}
        >
          {p.mode === "bridge" ? (
            <BridgeDot up={p.up} />
          ) : (
            <Dot tone={p.up ? "good" : "bad"} />
          )}
          {t("ports.internet", { n: p.id })}
        </button>
      ))}
    </fieldset>
  );
}

/**
 * @nets are the internets of a board with two LAN ports, null on one with a single
 * port, and @net is the one shown.
 */
export function StatusPanel({
  nets,
  net,
  onChoose,
}: {
  nets: LanPort[] | null;
  net: LanPort | undefined;
  onChoose: (id: LanPort["id"]) => void;
}) {
  const { t, lang } = useI18n();
  const { data: live } = useLive();
  const now = useTraffic().at(-1);
  const mgmt = useMgmt().data;
  const f = fibre(live);
  const s = session(live);
  /*
   * The ONU asks over a connection of its own, and the answer is that one's alone:
   * whose line a bridged port is on, only the router behind it knows.
   */
  const asks = nets?.find((p) => p.address);
  const found = useIsp(nets ? (asks?.address ?? null) : s.up ? (s.address ?? "") : null);
  const isp = nets && net?.id !== asks?.id ? null : found;
  const own = net ? net.mode !== "bridge" : s.configured;
  const address = net ? net.address : s.address;
  const prefix = net ? net.prefix : s.prefix;
  const link = hostLink(live);
  const mem = memory(live);
  const th = thermal(live);
  const kinds = [...new Set(used(live).map((c) => c.kind))].map((k) =>
    k === "static" ? t(KIND.static) : KIND[k],
  );
  const cpu = now?.cpuBusy;
  const made = madeOf(live?.kernel);

  return (
    <aside className="grid grid-cols-[minmax(0,1fr)] content-start gap-4 p-5 text-xs sm:max-lg:mx-auto sm:max-lg:max-w-3xl sm:max-lg:grid-cols-2 sm:max-lg:gap-10">
      <div className="grid content-start gap-4">
        <div className="grid gap-4 max-sm:flex max-sm:items-center">
          <Link to="/switch/fibre" className="group mx-auto block max-sm:mx-0">
            <DeviceLights className="size-36 max-sm:size-20 transition-transform duration-300 group-hover:scale-105" />
          </Link>
          <div className="-mt-2 grid gap-0.5 text-center max-sm:mt-0 max-sm:text-left">
            <p className="truncate text-sm font-semibold">
              {deviceName(live?.hostname || BOARD.host)}
            </p>
            <p className="text-base-content/60">
              {live ? t("overview.upFor", { time: duration(live.uptime.up_s, lang) }) : "–"}
            </p>
          </div>
        </div>
        <div className="grid grid-cols-2 divide-x divide-base-content/20 rounded-lg border border-base-content/15 bg-base-content/8 py-2">
          <span className="flex min-w-0 items-center justify-center gap-1.5 px-2">
            <Dot tone={f.tone} />
            {t("nav.fibre")}
          </span>
          <span className="flex min-w-0 items-center justify-center gap-1.5 px-2">
            {net ? (
              <>
                {own ? <Dot tone={net.up ? "good" : "bad"} /> : <BridgeDot up={net.up} />}
                {t(PORT_KIND[net.mode])}
              </>
            ) : (
              <>
                {s.configured ? (
                  <Dot tone={s.up ? "good" : "bad"} />
                ) : (
                  <BridgeDot up={link.up} />
                )}
                {s.configured ? kinds.join(", ") : t("overview.bridge")}
              </>
            )}
          </span>
        </div>
      </div>
      <div className="grid content-start gap-2">
        {nets && <InternetSwitch list={nets} chosen={net} onChoose={onChoose} />}
        {own && (
          <div
            className="flex h-5 items-center gap-2 leading-5"
            title={isp ? `AS${isp.asn}` : undefined}
          >
            <Logo isp={isp} className="size-5" />
            <span key={isp?.asn} className="soft-in min-w-0 truncate text-sm font-medium">
              {isp?.name ?? t("overview.isp")}
            </span>
          </div>
        )}
        <dl className="grid gap-2">
          {own && (
            <Line name={t("overview.address4")}>
              <span key={address} className="soft-in">
                {address ?? "–"}
              </span>
            </Line>
          )}
          {prefix && <Line name={t("overview.address6")}>{prefix}</Line>}
          {net && !own && <Line name={t("ports.connection")}>{t("overview.bridge")}</Line>}
          <Line name="LAN IP">
            <span key={mgmt?.address} className="soft-in">
              {mgmt?.address?.split("/")[0] ?? "–"}
            </span>
          </Line>
          <Line name={t("overview.received")} below>
            <span className="inline-flex items-center gap-1.5">
              <Dot tone={LIGHT_TONE[f.quality]} />
              {dbmText(f.rxDbm, lang)}
            </span>
          </Line>
          <Line name={`${t("overview.cpu")} / ${t("overview.ram")}`} below>
            {cpu == null ? "–" : percent(cpu, lang)}
            {mem && ` · ${bytes(mem.usedBytes, lang)} / ${bytes(mem.totalBytes, lang)}`}
          </Line>
          {th?.dieC != null && (
            <Line name={t("overview.temp")} below>{`${decimal(th.dieC, 0, lang)} °C`}</Line>
          )}
        </dl>
        <Link to="/system/software" className="group">
          <dl className="grid gap-2">
            <Line name={live?.image?.name?.split(" ")[0] || "WaveOS"}>
              {live?.image?.version || live?.image?.build || "–"}
            </Line>
            <Line name="Linux">{made.linux ?? "–"}</Line>
            {made.buildroot && <Line name="Buildroot">{made.buildroot}</Line>}
          </dl>
        </Link>
        <dl className="grid gap-2">
          <Line name={t("overview.throughput")}>
            <UpDown up={now?.wanUp} down={now?.wanDown} />
          </Line>
        </dl>
      </div>
    </aside>
  );
}
