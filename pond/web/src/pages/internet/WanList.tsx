// SPDX-License-Identifier: GPL-2.0-only
// SPDX-FileCopyrightText: 2026 misal1337

/*
 * Internet -> WAN on a board with two LAN ports: the internet connections, and at
 * their right, while it is open, the form that adds or changes one. A connection is
 * a bridge, PPPoE, DHCP or a static address, and has one LAN port or both; once
 * every port has one, there is no room for another. The form opens with what the
 * ONU keeps of each type, which goes only when a person clears it.
 */

import { Check, Pencil, Plus, Trash2 } from "lucide-react";
import { type FormEvent, useMemo, useRef, useState } from "react";
import { useChanges, useLanChange, useMgmt, useSettingsChange, useSfpPvid } from "../../api/config";
import { getSettings } from "../../api/gen/pond";
import { useLive } from "../../api/live";
import type { Family, OltLogin } from "../../api/types";
import { Field } from "../../components/Field";
import { PanelCard, SidePanel, withPanel } from "../../components/SidePanel";
import { Badge, BridgeDot, Card, Dot } from "../../components/ui";
import { useI18n } from "../../i18n";
import { ip4, net4, withPrefix } from "../../lib/ipv4";
import { kept } from "../../lib/keep";
import {
  connOf,
  forget,
  freePlace,
  freePorts,
  givePorts,
  LAN_PORTS,
  lanPort,
  type PortId,
  savedOf,
  turnOff,
  type Wan,
  wans,
} from "../../lib/lanPorts";
import { SERVICE_NAME } from "../../lib/schemas";
import { linkSpeed } from "../../lib/state";
import { internetVlan } from "../../lib/vlans";
import { DnsFields, joinDns, retry, splitDns, validDns } from "./ModeCard";
import { FAMILY, useServices } from "./shared";
import { useVlanKind, VlanField, vlanOptions } from "./VlanField";

type Kind = Wan["kind"];
type Values = Record<string, string | undefined>;

const PORT = { 1: "ports.blue", 2: "ports.yellow" } as const;
const FAMILIES = ["both", "ipv4", "ipv6"] as const;
const KINDS = ["bridge", "pppoe", "dhcp", "static"] as const;
const LABEL = {
  bridge: "ports.bridge",
  pppoe: "ports.pppoe",
  dhcp: "ports.dhcp",
  static: "internet.modeStatic",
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
          className={`btn btn-sm join-item min-w-0 flex-1 px-1.5 ${value === o.id ? "btn-primary" : ""}`}
          onClick={() => onChange(o.id)}
        >
          {o.text}
        </button>
      ))}
    </fieldset>
  );
}

const Swatch = ({ id }: { id: PortId }) => (
  <span
    className={`size-3 shrink-0 rounded-sm ${id === 1 ? "bg-[#2f7fe6]" : "bg-[#f2c230]"}`}
    aria-hidden
  />
);

/** What changes the connections: the settings in one change, then kept. */
function useSave() {
  const { data: live } = useLive();
  const settings = useSettingsChange();
  const lan = useLanChange();
  const changes = useChanges();
  /** Gives @ports to @conn; @more are the settings of the connection itself. */
  return async (
    conn: string,
    ports: PortId[],
    had: PortId[],
    mgmt: string,
    v6: boolean,
    more: Values,
  ) => {
    const { values, drop } = givePorts(live, conn, ports, had, mgmt, v6);
    const all = { ...more, ...values };
    /* A network goes with what hangs on it, which pond's own removal takes along. */
    if (drop != null) await retry(() => lan.mutateAsync({ ID: String(drop), CONN: "" }));
    if (Object.keys(all).length) await retry(() => settings.mutateAsync(all));
    await kept(
      () => changes.mutateAsync({ CONFIRM: "1" }),
      async () => (await getSettings()).value,
      (s) =>
        LAN_PORTS.every(({ id, setting }) => {
          if (!ports.includes(id) && !had.includes(id)) return true;
          const net = (s.lans ?? []).find((l) => !l.vlan && (l.port ?? "") === setting);
          if (!ports.includes(id)) return net?.conn === "none";
          return conn === "bridge" && id === 1 ? !net : net?.conn === conn;
        }),
    );
  };
}

function WanForm({
  wan,
  login,
  onClose,
}: {
  /** The connection changed; none for a new one. */
  wan: Wan | null;
  login: OltLogin | null;
  onClose: () => void;
}) {
  const { t, lang } = useI18n();
  const { data: live } = useLive();
  const mgmt = useMgmt().data;
  const pvid = useSfpPvid().data;
  const kindOf = useVlanKind();
  const { list: services, ready } = useServices();
  const options = useMemo(() => vlanOptions(services), [services]);
  const save = useSave();
  /* What it is of stays as it was when the form opened. */
  const [place] = useState<PortId>(() => wan?.place ?? freePlace(live));
  const has = savedOf(live, place);
  const ppp = has.pppoe;
  const had = wan?.ports ?? [];
  const free = freePorts(live);

  const [kind, setKind] = useState<Kind>(
    () => wan?.kind ?? (login || !has.static || has.pppoe ? "pppoe" : "static"),
  );
  const [ports, setPorts] = useState<PortId[]>(() => wan?.ports ?? free.slice(0, 1));
  /* What is typed, by the type it is of; until then each field shows what the ONU keeps. */
  const [typed, setTyped] = useState<Values>(() =>
    login ? { "pppoe.user": login.user, "pppoe.secret": login.secret } : {},
  );
  const [families, setFamilies] = useState<{ pppoe?: Family; dhcp?: Family }>({});
  const [typedDns, setTypedDns] = useState<Partial<Record<Kind, [string, string]>>>({});
  const [err, setErr] = useState<string | null>(null);
  const [busy, setBusy] = useState(false);

  const ip = kind === "dhcp" ? has.dhcp : has.static;
  const own = kind === "pppoe" ? ppp : ip;
  const get = (key: string, saved: string | undefined) => typed[`${kind}.${key}`] ?? saved ?? "";
  const set = (key: string, v: string) => setTyped((x) => ({ ...x, [`${kind}.${key}`]: v }));
  const put = (key: string) => (e: FormEvent<HTMLInputElement>) => set(key, e.currentTarget.value);

  const mgmtAddr = mgmt?.address ?? "192.168.0.1/24";
  const user = get("user", ppp?.user).trim();
  const secret = get("secret", "");
  const passKept = !!ppp?.secretSet && user === ppp.user;
  const service = get("service", ppp?.service).trim();
  const family: Family =
    kind === "pppoe"
      ? (families.pppoe ?? ppp?.family ?? "both")
      : kind === "dhcp"
        ? (families.dhcp ?? has.dhcp?.family ?? "both")
        : "ipv4";
  const vlan = get("vlan", own?.vlan || internetVlan(pvid, mgmt?.vlan));
  /* An address alone is one of a /24. */
  const wanAddr = withPrefix(get("wan", has.static?.address));
  const gw = get("gw", has.static?.gateway).trim();
  const dns = typedDns[kind] ?? splitDns(own?.dnsSet ?? "");
  const mac = get("mac", own?.mac).trim().replace(/-/g, ":").toUpperCase();

  const vlanOk = /^\d+$/.test(vlan) && +vlan >= 1 && +vlan <= 4094;
  const macOk = mac === "" || /^([0-9A-F]{2}:){5}[0-9A-F]{2}$/.test(mac);
  const serviceOk = SERVICE_NAME.test(service);
  const net = net4(wanAddr);
  const gwN = ip4(gw);
  const typeOk =
    kind === "pppoe"
      ? user !== "" && serviceOk && (secret !== "" || passKept)
      : kind !== "static" || (!!net && gwN != null && gwN > net.first && gwN < net.last);
  const valid =
    ports.length > 0 && (kind === "bridge" || (vlanOk && macOk && typeOk && dns.every(validDns)));

  const work = async (what: () => Promise<void>) => {
    setErr(null);
    setBusy(true);
    try {
      await what();
      onClose();
    } catch (e) {
      setErr(e instanceof Error ? e.message || String(e) : String(e));
      setBusy(false);
    }
  };

  const apply = () =>
    work(async () => {
      const conn = kind === "bridge" ? "bridge" : connOf(place, kind);
      const more: Values = turnOff(live, place, conn);
      if (kind === "pppoe")
        Object.assign(more, {
          [`PPPOE${place}_USER`]: user,
          [`PPPOE${place}_SECRET`]: secret || undefined,
          [`SESSION${place}_VLAN`]: vlan,
          [`SESSION${place}_GEM`]: "auto",
          [`SESSION${place}_MAC`]: mac,
          [`SESSION${place}_SERVICE`]: service,
          [`SESSION${place}_FAMILY`]: family,
          [`SESSION${place}_DNS_SET`]: joinDns(...dns),
          [`SESSION${place}_PASS`]: "off",
          [`SESSION${place}_HOST_VLAN`]: "",
          [`SESSION${place}_ON`]: "on",
        });
      else if (kind !== "bridge") {
        const n = conn.split(":")[1];
        Object.assign(more, {
          [`IPOE${n}_KIND`]: kind,
          [`IPOE${n}_VLAN`]: vlan,
          [`IPOE${n}_GEM`]: "auto",
          [`IPOE${n}_MAC`]: mac,
          [`IPOE${n}_FAMILY`]: family,
          [`IPOE${n}_ADDRESS`]: kind === "static" ? wanAddr : "",
          [`IPOE${n}_GATEWAY`]: kind === "static" ? gw : "",
          [`IPOE${n}_DNS`]: joinDns(...dns),
          [`IPOE${n}_ON`]: "on",
        });
      }
      await save(conn, ports, had, mgmtAddr, kind === "pppoe" && family !== "ipv4", more);
    });

  const forgets = forget(live, place);
  const clear = () => {
    if (!window.confirm(t("ports.clearConfirm"))) return;
    void work(async () => {
      if (wan || Object.keys(forgets).length) await save("none", [], had, mgmtAddr, false, forgets);
    });
  };

  return (
    <PanelCard
      id="wan-form"
      title={wan ? t("ports.change") : t("ports.add")}
      line={t("ports.keptHint")}
      onClose={onClose}
    >
      <div className="grid gap-4 p-4">
        <Choice
          label={t("internet.modeWanType")}
          value={kind}
          options={KINDS.map((k) => ({ id: k, text: t(LABEL[k]) }))}
          onChange={setKind}
        />
        <fieldset className="grid gap-2">
          <legend className="mb-1 text-sm font-semibold">{t("ports.which")}</legend>
          {LAN_PORTS.map(({ id }) => {
            const taken = !had.includes(id) && !free.includes(id);
            const at = lanPort(live, id);
            return (
              <label
                key={id}
                className={`flex items-center gap-2 text-sm ${taken ? "opacity-60" : "cursor-pointer"}`}
              >
                <input
                  type="checkbox"
                  className="checkbox checkbox-primary checkbox-sm"
                  checked={ports.includes(id)}
                  disabled={taken || busy}
                  onChange={(e) => {
                    const on = e.currentTarget.checked;
                    setPorts((x) =>
                      on ? ([...x, id].sort() as PortId[]) : x.filter((y) => y !== id),
                    );
                  }}
                />
                <Swatch id={id} />
                {t(PORT[id])}
                <span className="ml-auto text-xs text-base-content/70">
                  {taken
                    ? t("ports.taken")
                    : at.link
                      ? (linkSpeed(at.speedMbit, lang) ?? t("ports.linked"))
                      : t("ports.noCable")}
                </span>
              </label>
            );
          })}
          {ports.length === 0 && <p className="text-xs text-error">{t("ports.needPort")}</p>}
        </fieldset>
        {kind === "bridge" && (
          <p className="text-xs text-base-content/70">{t("ports.bridgeHint")}</p>
        )}
        {kind === "pppoe" && (
          <>
            <Field
              label={t("internet.user")}
              value={get("user", ppp?.user)}
              onInput={put("user")}
            />
            <Field
              label={t("internet.modePassword")}
              secret
              value={secret}
              placeholder={passKept ? t("internet.passwordSaved") : undefined}
              onInput={put("secret")}
            />
            <Field
              label={t("internet.service")}
              value={get("service", ppp?.service)}
              onInput={put("service")}
              hint={t("internet.serviceHint")}
              error={serviceOk ? undefined : t("internet.serviceBad")}
            />
          </>
        )}
        {kind === "static" && (
          <>
            <Field
              label={t("internet.modeStaticIp")}
              placeholder="198.51.100.10"
              mono
              value={get("wan", has.static?.address)}
              onInput={put("wan")}
              hint={t("ports.wanHint")}
              error={wanAddr !== "" && !net ? t("ports.wanBad") : undefined}
            />
            <Field
              label={t("internet.modeStaticGw")}
              placeholder="198.51.100.1"
              mono
              value={get("gw", has.static?.gateway)}
              onInput={put("gw")}
            />
          </>
        )}
        {(kind === "pppoe" || kind === "dhcp") && (
          <div className="grid gap-1">
            <span className="text-sm font-semibold">{t("internet.family")}</span>
            <Choice
              label={t("internet.family")}
              value={family}
              options={FAMILIES.filter((f) => kind === "pppoe" || f !== "ipv6").map((f) => ({
                id: f,
                text: t(FAMILY[f]),
              }))}
              onChange={(f) => setFamilies((x) => ({ ...x, [kind]: f }))}
            />
          </div>
        )}
        {kind !== "bridge" && (
          <>
            <VlanField
              value={vlan}
              onChange={(v) => set("vlan", v)}
              onBlur={() => {}}
              options={options}
              use={kindOf}
              known={ready && options.length > 0}
              error={vlan !== "" && !vlanOk ? t("form.vlan") : undefined}
            />
            <DnsFields
              value={dns}
              onChange={(v) => setTypedDns((x) => ({ ...x, [kind]: v }))}
              hint={t(kind === "static" ? "internet.modeDnsHintStatic" : "internet.modeDnsHint")}
            />
            <Field
              label={t("internet.modeMac")}
              placeholder="00:00:5E:00:53:01"
              mono
              value={get("mac", own?.mac)}
              onInput={put("mac")}
              error={!macOk ? t("internet.modeMacBad") : undefined}
            />
          </>
        )}
        {err && (
          <div role="alert" className="alert alert-error alert-soft text-sm text-base-content">
            {err}
          </div>
        )}
        <div className="flex flex-wrap items-center gap-3">
          <button
            type="button"
            className="btn btn-primary btn-sm"
            disabled={!live || busy || !valid}
            onClick={apply}
          >
            <Check className="size-4" />
            {busy ? t("internet.saving") : t("internet.modeApply")}
          </button>
          <button type="button" className="btn btn-sm" disabled={!live || busy} onClick={clear}>
            {t("ports.clear")}
          </button>
        </div>
      </div>
    </PanelCard>
  );
}

export function WanList({ login }: { login: OltLogin | null }) {
  const { t, lang } = useI18n();
  const { data: live } = useLive();
  const mgmt = useMgmt().data;
  const save = useSave();
  const list = wans(live);
  const free = freePorts(live);
  /* The form: of the place of a connection there is, of a new one, or shut. */
  const [open, setOpen] = useState<PortId | "new" | null>(login && free.length ? "new" : null);
  const [err, setErr] = useState<string | null>(null);
  const [busy, setBusy] = useState(false);
  const form = useRef<HTMLDivElement>(null);
  const editing = list.find((w) => w.place === open) ?? null;
  const shown = open === "new" || editing != null;
  const show = (what: PortId | "new") => {
    setErr(null);
    setOpen(what);
    requestAnimationFrame(() => form.current?.scrollIntoView({ block: "nearest" }));
  };
  const remove = async (w: Wan) => {
    if (!window.confirm(t("ports.removeConfirm", { name: t(LABEL[w.kind]) }))) return;
    setErr(null);
    setBusy(true);
    setOpen(null);
    try {
      const off = w.conn ? turnOff(live, w.place, null) : {};
      await save("none", [], w.ports, mgmt?.address ?? "192.168.0.1/24", false, off);
    } catch (e) {
      setErr(e instanceof Error ? e.message || String(e) : String(e));
    } finally {
      setBusy(false);
    }
  };

  return (
    <div className={withPanel(shown)}>
      <Card
        title={t("ports.list")}
        action={
          <button
            type="button"
            className="btn btn-primary btn-sm"
            disabled={!live || busy || free.length === 0}
            title={free.length === 0 ? t("ports.full") : undefined}
            onClick={() => show("new")}
          >
            <Plus className="size-4" />
            {t("ports.add")}
          </button>
        }
      >
        <div className="grid gap-3">
          {err && (
            <div role="alert" className="alert alert-error alert-soft text-sm text-base-content">
              {err}
            </div>
          )}
          {live && list.length === 0 && (
            <p className="text-sm text-base-content/70">{t("ports.empty")}</p>
          )}
          {list.map((w) => (
            <article
              key={w.place}
              className={`flex flex-wrap items-center gap-x-4 gap-y-2 rounded-box border px-4 py-3 ${open === w.place ? "border-primary" : "border-base-300"}`}
            >
              <Badge tone={w.kind === "bridge" ? "info" : w.up ? "good" : "neutral"}>
                {t(LABEL[w.kind])}
              </Badge>
              <div className="grid min-w-0 gap-1">
                {w.ports.map((id) => {
                  const at = lanPort(live, id);
                  return (
                    <span key={id} className="flex items-center gap-2 text-sm">
                      <Swatch id={id} />
                      {t(PORT[id])}
                      {w.kind === "bridge" ? (
                        <BridgeDot up={at.link} />
                      ) : (
                        <Dot tone={at.link ? "good" : "neutral"} />
                      )}
                      <span className="text-xs text-base-content/70">
                        {at.link
                          ? (linkSpeed(at.speedMbit, lang) ?? t("ports.linked"))
                          : t("ports.noCable")}
                      </span>
                    </span>
                  );
                })}
              </div>
              <div className="grid min-w-0 gap-1 text-sm">
                <span>{t(w.up ? "internet.up" : "internet.down")}</span>
                {w.address && <span className="tabular font-medium">{w.address}</span>}
                {w.prefix && <span className="tabular break-all text-xs">{w.prefix}</span>}
              </div>
              <div className="ml-auto flex gap-1">
                <button
                  type="button"
                  className="btn btn-ghost btn-sm"
                  disabled={busy}
                  onClick={() => show(w.place)}
                >
                  <Pencil className="size-4" />
                  {t("ports.edit")}
                </button>
                <button
                  type="button"
                  className="btn btn-ghost btn-sm"
                  disabled={busy}
                  onClick={() => remove(w)}
                >
                  <Trash2 className="size-4" />
                  {t("internet.remove")}
                </button>
              </div>
            </article>
          ))}
          {live &&
            free.map((id) => (
              <p key={id} className="flex items-center gap-2 text-xs text-base-content/70">
                <Swatch id={id} />
                {t("ports.unused", { port: t(PORT[id]) })}
              </p>
            ))}
          {live && free.length === 0 && (
            <p className="text-xs text-base-content/70">{t("ports.full")}</p>
          )}
        </div>
      </Card>
      {shown && (
        <SidePanel ref={form} onClose={() => setOpen(null)}>
          <WanForm
            key={String(open)}
            wan={editing}
            login={open === "new" ? login : null}
            onClose={() => setOpen(null)}
          />
        </SidePanel>
      )}
    </div>
  );
}
