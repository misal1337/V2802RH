// SPDX-License-Identifier: GPL-2.0-only
// SPDX-FileCopyrightText: 2026 misal1337

/*
 * Internet -> WAN on a board with two LAN ports: a card for each. A port is WAN,
 * with a service of the fibre's for what is behind it, in a bridge or by PPPoE,
 * DHCP or a static address of the ONU's, or it is LAN. What one port has says
 * nothing of the other: both may be bridges, or have a connection each.
 */

import { Check } from "lucide-react";
import { type FormEvent, useMemo, useState } from "react";
import {
  useChanges,
  useIpoeChange,
  useLanChange,
  useMgmt,
  useSessionChange,
  useSfpPvid,
} from "../../api/config";
import { getSettings } from "../../api/gen/pond";
import { useLive } from "../../api/live";
import type { Family } from "../../api/types";
import { Field } from "../../components/Field";
import { Badge, Card, Dot } from "../../components/ui";
import { useI18n } from "../../i18n";
import { ip4, net4 } from "../../lib/ipv4";
import { kept } from "../../lib/keep";
import {
  LAN_PORTS,
  lanPort,
  lanSlot,
  otherPort,
  type PortId,
  type PortMode,
  sharesAddresses,
  startAddress,
} from "../../lib/lanPorts";
import { poolFor } from "../../lib/pool";
import { ipoes, linkSpeed, sessions } from "../../lib/state";
import { internetVlan } from "../../lib/vlans";
import { DnsFields, joinDns, retry, splitDns, validDns } from "./ModeCard";
import { FAMILY, useServices } from "./shared";
import { useVlanKind, VlanField, vlanOptions } from "./VlanField";

const NAME = { 1: "ports.blue", 2: "ports.yellow" } as const;
const FAMILIES = ["both", "ipv4", "ipv6"] as const;
const WAN_MODES = ["bridge", "pppoe", "dhcp", "static"] as const;
const LABEL = {
  bridge: "ports.bridge",
  pppoe: "ports.pppoe",
  dhcp: "ports.dhcp",
  static: "internet.modeStatic",
  lan: "ports.lanPort",
} as const;

function Choice<T extends string>({
  value,
  options,
  onChange,
  label,
}: {
  value: T;
  options: readonly { id: T; text: string }[];
  onChange: (v: T) => void;
  label: string;
}) {
  return (
    <fieldset className="join flex" aria-label={label}>
      {options.map((o) => (
        <button
          key={o.id}
          type="button"
          aria-pressed={value === o.id}
          className={`btn btn-sm join-item min-w-0 flex-1 px-2 ${value === o.id ? "btn-primary" : ""}`}
          onClick={() => onChange(o.id)}
        >
          {o.text}
        </button>
      ))}
    </fieldset>
  );
}

/** @saving is the port whose change is being saved: one at a time, as each looks at the other. */
function PortCard({
  id,
  saving,
  onSaving,
}: {
  id: PortId;
  saving: PortId | null;
  onSaving: (id: PortId | null) => void;
}) {
  const { t, lang } = useI18n();
  const { data: live } = useLive();
  const mgmt = useMgmt().data;
  const pvid = useSfpPvid().data;
  const kindOf = useVlanKind();
  const { list: services, ready } = useServices();
  const options = useMemo(() => vlanOptions(services), [services]);
  const now = lanPort(live, id);
  const beside = lanPort(live, otherPort(id));
  const ppp = sessions(live).find((x) => x.id === id);
  const ip = ipoes(live).find((x) => x.id === id);

  /* What is typed; until then each field shows what the ONU has. */
  const [typed, setTyped] = useState<Record<string, string>>({});
  const [typedMode, setMode] = useState<PortMode | null>(null);
  const [typedFamily, setFamily] = useState<Family | null>(null);
  const [typedDns, setDns] = useState<[string, string] | null>(null);
  const [err, setErr] = useState<string | null>(null);
  const [saved, setSaved] = useState(false);
  const busy = saving === id;
  const mode = typedMode ?? now.mode;
  const family = typedFamily ?? ppp?.family ?? "both";
  const own = mode === "pppoe" || mode === "dhcp" || mode === "static";
  const fixed = ip?.kind === "static" ? ip : undefined;
  const get = (key: string, has: string | undefined) => typed[key] ?? has ?? "";
  const put = (key: string) => (e: FormEvent<HTMLInputElement>) => {
    const v = e.currentTarget.value;
    setTyped((x) => ({ ...x, [key]: v }));
  };

  const mgmtAddr = mgmt?.address ?? "192.168.0.1/24";
  const besideAddr = beside.mode === "bridge" ? undefined : beside.lan?.address;
  const address = get("lan", now.lan?.address || startAddress(mgmtAddr, besideAddr)).trim();
  const user = get("user", ppp?.user).trim();
  const secret = get("secret", "");
  const passKept = !!ppp?.secretSet && user === ppp.user;
  const vlan = get("vlan", (mode === "pppoe" ? ppp : ip)?.vlan || internetVlan(pvid, mgmt?.vlan));
  const wan = get("wan", fixed?.address).trim();
  const gw = get("gw", fixed?.gateway).trim();
  const dns = typedDns ?? splitDns((mode === "pppoe" ? ppp?.dnsSet : ip?.dnsSet) ?? "");
  const mac = get("mac", (mode === "pppoe" ? ppp : ip)?.mac ?? "")
    .trim()
    .replace(/-/g, ":")
    .toUpperCase();

  const vlanOk = /^\d+$/.test(vlan) && +vlan >= 1 && +vlan <= 4094;
  const macOk = mac === "" || /^([0-9A-F]{2}:){5}[0-9A-F]{2}$/.test(mac);
  const pool = poolFor(address);
  const shared = !!besideAddr && sharesAddresses(address, besideAddr);
  const net = net4(wan);
  const gwN = ip4(gw);
  const wanOk =
    mode === "pppoe"
      ? user !== "" && (secret !== "" || passKept)
      : mode !== "static" || (!!net && gwN != null && gwN > net.first && gwN < net.last);
  const valid =
    mode === "bridge" ||
    (!!pool && !shared && (mode === "lan" || (vlanOk && macOk && wanOk && dns.every(validDns))));
  const changed =
    mode !== now.mode ||
    Object.keys(typed).length > 0 ||
    typedDns != null ||
    (mode === "pppoe" && family !== (ppp?.family ?? "both"));

  const ipoe = useIpoeChange();
  const session = useSessionChange();
  const lan = useLanChange();
  const changes = useChanges();

  const apply = async () => {
    setErr(null);
    setSaved(false);
    onSaving(id);
    try {
      const { setting } = LAN_PORTS[id - 1] as (typeof LAN_PORTS)[number];
      const ID = String(id);
      const key = mode === "pppoe" ? `pppoe:${id}` : own ? `ipoe:${id}` : null;
      /* A LAN port goes out by the other's connection, where it has one. */
      const conn = key ?? (mode === "lan" ? (beside.conn ?? "none") : "bridge");
      /* The other, a LAN port, follows this one: its network before the connection goes. */
      const follows = beside.mode === "lan" && beside.lan && beside.lan.conn !== (key ?? "none");
      if (follows && beside.lan)
        await retry(() => lan.mutateAsync({ ID: String(beside.lan?.id), CONN: "none" }));

      if (mode === "pppoe")
        await retry(() =>
          session.mutateAsync({
            ID,
            USER: user,
            SECRET: secret || undefined,
            VLAN: vlan,
            GEM: "auto",
            MAC: mac,
            FAMILY: family,
            DNS_SET: joinDns(...dns),
            PASS: "off",
            HOST_VLAN: "",
          }),
        );
      else if (own)
        await retry(() =>
          ipoe.mutateAsync({
            ID,
            KIND: mode,
            VLAN: vlan,
            GEM: "auto",
            MAC: mac,
            FAMILY: mode === "static" ? "ipv4" : "both",
            ...(mode === "static" ? { ADDRESS: wan, GATEWAY: gw } : {}),
            DNS: joinDns(...dns),
          }),
        );

      if (mode === "bridge" && id === 1) {
        if (now.lan) await retry(() => lan.mutateAsync({ ID: String(now.lan?.id), CONN: "" }));
      } else {
        await retry(() =>
          lan.mutateAsync(
            mode === "bridge"
              ? { ID: String(lanSlot(live, id)), CONN: conn, VLAN: "", PORT: setting }
              : {
                  ID: String(lanSlot(live, id)),
                  CONN: conn,
                  VLAN: "",
                  PORT: setting,
                  ADDRESS: address,
                  DHCP: "on",
                  ...(now.lan?.address === address
                    ? {}
                    : { POOL_FROM: pool?.from, POOL_TO: pool?.to }),
                  IPV6: mode === "pppoe" && family !== "ipv4" ? "on" : "off",
                },
          ),
        );
      }
      /* The connections it had before, which nothing goes out by now. */
      if (now.conn?.startsWith("pppoe") && mode !== "pppoe")
        await retry(() => session.mutateAsync({ ID, USER: "" }));
      if (now.conn?.startsWith("ipoe") && (mode === "pppoe" || !own))
        await retry(() => ipoe.mutateAsync({ ID, KIND: "" }));
      if (follows && beside.lan && key)
        await retry(() => lan.mutateAsync({ ID: String(beside.lan?.id), CONN: key }));

      await kept(
        () => changes.mutateAsync({ CONFIRM: "1" }),
        async () => (await getSettings()).value,
        (s) =>
          mode === "bridge" && id === 1
            ? !(s.lans ?? []).some((l) => l.vlan === "" && !l.port)
            : (s.lans ?? []).some((l) => l.conn === conn && (l.port ?? "") === setting),
      );
      setTyped({});
      setDns(null);
      setFamily(null);
      setMode(null);
      setSaved(true);
    } catch (e) {
      setErr(e instanceof Error ? e.message || String(e) : String(e));
    } finally {
      onSaving(null);
    }
  };

  return (
    <Card
      title={
        <span className="flex items-center gap-2">
          <span
            className={`size-3 rounded-sm ${id === 1 ? "bg-[#2f7fe6]" : "bg-[#f2c230]"}`}
            aria-hidden
          />
          {t(NAME[id])}
        </span>
      }
      action={<Badge tone={now.up ? "good" : "neutral"}>{t(LABEL[now.mode])}</Badge>}
    >
      <div className="grid gap-4">
        <p className="flex h-5 items-center gap-2 text-xs text-base-content/70">
          <Dot tone={now.link ? "good" : "neutral"} />
          {now.link ? (linkSpeed(now.speedMbit, lang) ?? t("ports.linked")) : t("ports.noCable")}
          {now.address && <span className="tabular ml-auto font-medium">{now.address}</span>}
        </p>
        <Choice
          label={t("ports.use")}
          value={mode === "lan" ? "lan" : "wan"}
          options={[
            { id: "wan", text: "WAN" },
            { id: "lan", text: "LAN" },
          ]}
          onChange={(v) => setMode(v === "lan" ? "lan" : now.mode === "lan" ? "bridge" : now.mode)}
        />
        {mode !== "lan" && (
          <Choice
            label={t("internet.modeWanType")}
            value={mode}
            options={WAN_MODES.map((m) => ({ id: m, text: t(LABEL[m]) }))}
            onChange={(m) => {
              setMode(m);
              setDns(null);
            }}
          />
        )}
        {(mode === "bridge" || mode === "lan") && (
          <p className="text-xs text-base-content/70">
            {mode === "bridge"
              ? t("ports.bridgeHint")
              : beside.conn
                ? t("ports.lanSharedHint")
                : t("ports.lanHint")}
          </p>
        )}
        {mode === "pppoe" && (
          <div className="grid gap-4 sm:grid-cols-2">
            <Field label={t("internet.user")} value={user} onInput={put("user")} />
            <Field
              label={t("internet.modePassword")}
              secret
              value={secret}
              placeholder={passKept ? t("internet.passwordSaved") : undefined}
              onInput={put("secret")}
            />
            <div className="grid gap-1 sm:col-span-2">
              <span className="text-sm font-semibold">{t("internet.family")}</span>
              <Choice
                label={t("internet.family")}
                value={family}
                options={FAMILIES.map((f) => ({ id: f, text: t(FAMILY[f]) }))}
                onChange={setFamily}
              />
            </div>
          </div>
        )}
        {mode === "static" && (
          <div className="grid gap-4 sm:grid-cols-2">
            <Field
              label={t("internet.modeStaticIp")}
              placeholder="198.51.100.10/24"
              mono
              value={wan}
              onInput={put("wan")}
              error={wan !== "" && !net ? t("internet.modeLanIpBad") : undefined}
            />
            <Field
              label={t("internet.modeStaticGw")}
              placeholder="198.51.100.1"
              mono
              value={gw}
              onInput={put("gw")}
            />
          </div>
        )}
        {own && (
          <>
            <VlanField
              value={vlan}
              onChange={(v) => setTyped((x) => ({ ...x, vlan: v }))}
              onBlur={() => {}}
              options={options}
              use={kindOf}
              known={ready && options.length > 0}
              error={vlan !== "" && !vlanOk ? t("form.vlan") : undefined}
            />
            <DnsFields
              value={dns}
              onChange={setDns}
              hint={t(mode === "static" ? "internet.modeDnsHintStatic" : "internet.modeDnsHint")}
            />
            <Field
              label={t("internet.modeMac")}
              placeholder="00:00:5E:00:53:01"
              mono
              value={get("mac", (mode === "pppoe" ? ppp : ip)?.mac ?? "")}
              onInput={put("mac")}
              error={!macOk ? t("internet.modeMacBad") : undefined}
            />
          </>
        )}
        {mode !== "bridge" && (
          <Field
            label={t("ports.address")}
            mono
            value={get("lan", now.lan?.address || startAddress(mgmtAddr, besideAddr))}
            onInput={put("lan")}
            error={
              !pool ? t("internet.modeLanIpBad") : shared ? t("ports.addressShared") : undefined
            }
          />
        )}
        <div className="flex flex-wrap items-center gap-3">
          <button
            type="button"
            className="btn btn-primary btn-sm"
            disabled={!live || saving != null || !valid || !changed}
            onClick={apply}
          >
            <Check className="size-4" />
            {busy ? t("internet.saving") : t("internet.modeApply")}
          </button>
          {saved && !changed && (
            <span role="status" className="text-xs text-success">
              {t("ports.saved")}
            </span>
          )}
        </div>
        {err && (
          <div role="alert" className="alert alert-error alert-soft text-sm text-base-content">
            {err}
          </div>
        )}
      </div>
    </Card>
  );
}

export function PortCards() {
  const [saving, setSaving] = useState<PortId | null>(null);
  return (
    <div className="grid items-start gap-4 lg:grid-cols-2">
      {LAN_PORTS.map((p) => (
        <PortCard key={p.id} id={p.id} saving={saving} onSaving={setSaving} />
      ))}
    </div>
  );
}
