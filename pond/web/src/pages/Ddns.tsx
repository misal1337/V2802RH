// SPDX-License-Identifier: GPL-2.0-only
// SPDX-FileCopyrightText: 2026 misal1337

/*
 * Dynamic DNS: names at providers that follow the ONU's address, IPv4 and
 * IPv6 each by itself, and the panel's certificate for one of them. A family
 * is offered only while its address is one the internet reaches: greyed out,
 * with the reason, while it is private, and there again as soon as it is not.
 * The page reads the addresses every few seconds, so that it needs no reload.
 */

import { Pencil, Plus, Trash2 } from "lucide-react";
import { type FormEvent, type ReactNode, useRef, useState } from "react";
import { useDdns, useDdnsChange } from "../api/config";
import type { DdnsName, DdnsState } from "../api/types";
import { Field, SaveState, useChangeState } from "../components/Field";
import { QueryNote } from "../components/Read";
import { PanelCard, SidePanel, withPanel } from "../components/SidePanel";
import { Card, Dot, NotYet } from "../components/ui";
import { useI18n } from "../i18n";
import {
  CUSTOM,
  type Family,
  familiesOf,
  HOST,
  offerOf,
  PROVIDERS,
  providerName,
} from "../lib/ddns";
import type { Tone } from "../lib/state";
import type { T } from "./internet/shared";

const FAMILIES: readonly Family[] = ["4", "6", "both"];
const FAMILY_NAME: Record<Family, string> = { "4": "IPv4", "6": "IPv6", both: "IPv4 + IPv6" };
const CA_NAME: Record<string, string> = { letsencrypt: "Let's Encrypt", zerossl: "ZeroSSL" };
const TONE: Record<DdnsState["state"], Tone> = {
  ok: "good",
  working: "warn",
  waiting: "neutral",
  private: "neutral",
  failed: "bad",
};

/* A connection by its kind and place (lib/lanPorts.ts): from ipoe:6 on it is one by DHCP. */
function connText(t: T, id: string) {
  const [kind, n] = id.split(":");
  if (kind === "pppoe") return `PPPoE ${n}`;
  return Number(n) > 5 ? `DHCP ${Number(n) - 5}` : `${t("internet.modeStatic")} ${n}`;
}

function Select({
  id,
  label,
  value,
  onChange,
  children,
}: {
  id: string;
  label: string;
  value: string;
  onChange: (v: string) => void;
  children: ReactNode;
}) {
  return (
    <div className="grid content-start gap-1">
      <label htmlFor={id} className="text-sm font-semibold">
        {label}
      </label>
      <select
        id={id}
        className="select w-full"
        value={value}
        onChange={(e) => onChange(e.currentTarget.value)}
      >
        {children}
      </select>
    </div>
  );
}

/** What became of one of a name's: IPv4, IPv6 or the certificate. */
function State({ label, s, cert = false }: { label: string; s: DdnsState | null; cert?: boolean }) {
  const { t, lang } = useI18n();
  const until =
    cert && s?.what && /^\d+$/.test(s.what)
      ? new Date(Number(s.what) * 1000).toLocaleDateString(lang, { dateStyle: "medium" })
      : null;
  const words = !s
    ? t("ddns.starting")
    : s.state === "ok"
      ? cert
        ? t("ddns.certUntil", { date: until ?? "–" })
        : t("ddns.ok")
      : t(`ddns.${s.state}`);
  return (
    <span className="grid gap-0.5 text-sm">
      <span className="flex items-center gap-2">
        <Dot tone={s ? TONE[s.state] : "neutral"} />
        <span className="font-medium">{label}</span>
        <span className="text-base-content/70">{words}</span>
      </span>
      {!cert && s?.what && <span className="tabular break-all pl-4 text-xs">{s.what}</span>}
      {s?.state === "failed" && s.why && (
        <span className="break-words pl-4 text-xs text-error">{s.why}</span>
      )}
    </span>
  );
}

/** Why a family is not offered, in words; nothing for one that is. */
function why(t: T, o: ReturnType<typeof offerOf>, six: boolean) {
  const out: string[] = [];
  if (!o.v4) out.push(o.private4 ? t("ddns.private4", { address: o.private4 }) : t("ddns.no4"));
  if (!six) out.push(t("ddns.noSix"));
  else if (!o.v6) out.push(t("ddns.no6"));
  return out;
}

function Form({
  x,
  free,
  taken,
  conns,
  onClose,
}: {
  x: DdnsName | null;
  /** The place of a new one. */
  free: number;
  /** Whether another name has the certificate. */
  taken: boolean;
  conns: { id: string; ipv4: string; ipv4_public: boolean; ipv6: string | null }[];
  onClose: () => void;
}) {
  const { t } = useI18n();
  const change = useDdnsChange();
  const state = useChangeState(change);
  const [service, setService] = useState(x?.service ?? "cloudflare.com-v4");
  const [host, setHost] = useState(x?.host ?? "");
  const [user, setUser] = useState(x?.user ?? "");
  const [pass, setPass] = useState("");
  const [url, setUrl] = useState("");
  const [conn, setConn] = useState(x?.conn ?? "");
  const [picked, setPicked] = useState<Family | null>(x?.family || null);
  const [on, setOn] = useState(x?.on ?? true);
  const [ca, setCa] = useState(x?.ca ?? "");
  const [email, setEmail] = useState(x?.email ?? "");
  const [tried, setTried] = useState(false);

  const p = PROVIDERS.find((y) => y.id === service);
  const custom = service === CUSTOM;
  const asks = p?.asks ?? "user";
  const six = p?.six ?? true;
  const cert = p?.cert ?? false;
  const same = x?.service === service;
  const passKept = same && !!x?.pass_set;
  const urlKept = custom && same && !!x?.url_set;
  const offer = offerOf(conns, conn);
  const can = familiesOf(offer, six);
  /* What was chosen, or else the most there is; one that went stays shown, greyed. */
  const family: Family = picked ?? (can.both ? "both" : can["4"] ? "4" : "6");
  const reasons = why(t, offer, six);
  const put = (set: (v: string) => void) => (e: FormEvent<HTMLInputElement>) =>
    set(e.currentTarget.value);

  const name = host.trim();
  const hostBad = !HOST.test(name);
  const passBad = custom ? /\[PASSWORD\]/.test(url) && !pass && !passKept : !pass && !passKept;
  const userBad = custom
    ? /\[USERNAME\]/.test(url) && !user.trim()
    : asks === "user" && !user.trim();
  const urlBad = custom && !/^https?:\/\/[^\s]+$/i.test(url.trim()) && !(urlKept && !url);
  const mail = cert && ca === "zerossl";
  const mailBad = mail && !/^[^@\s]+@[^@\s]+\.[A-Za-z]{2,}$/.test(email.trim());
  /* A name there already may be saved as it is while its address is private: it waits. */
  const familyOk = can[family] || (!!x && family === x.family && (six || family === "4"));
  const valid = !hostBad && !passBad && !userBad && !urlBad && !mailBad && familyOk;
  const must = (bad: boolean) => (tried && bad ? t("form.required") : undefined);

  const save = (e: FormEvent) => {
    e.preventDefault();
    setTried(true);
    if (!valid) return;
    change.mutate(
      {
        ID: String(x?.id ?? free),
        SERVICE: service,
        HOST: name,
        USER: custom || asks === "user" ? user.trim() : "",
        /* Of another provider the one before is of no use; not sent, it stays. */
        PASS: pass || (same ? undefined : ""),
        URL: custom ? url.trim() || (urlKept ? undefined : "") : "",
        CONN: conn,
        FAMILY: family,
        CA: cert ? ca : "",
        EMAIL: mail ? email.trim() : "",
        ON: on ? "on" : "off",
      },
      { onSuccess: onClose },
    );
  };

  return (
    <PanelCard
      id="ddns-form"
      title={x ? t("ddns.edit") : t("ddns.add")}
      line={t("ddns.formLine")}
      onClose={onClose}
    >
      <form onSubmit={save} noValidate className="flex min-h-0 flex-1 flex-col">
        <div className="grid min-h-0 flex-1 content-start gap-4 p-4 xl:overflow-auto">
          <Select id="ddns-service" label={t("ddns.service")} value={service} onChange={setService}>
            {PROVIDERS.map((y) => (
              <option key={y.id} value={y.id}>
                {y.name}
              </option>
            ))}
            <option value={CUSTOM}>{t("ddns.custom")}</option>
          </Select>
          <Field
            name="ddns-host"
            label={t("ddns.host")}
            placeholder="home.example.com"
            value={host}
            onInput={put(setHost)}
            error={tried && hostBad ? t("ddns.hostBad") : undefined}
          />
          {custom && (
            <Field
              name="ddns-url"
              label={t("ddns.url")}
              placeholder={
                urlKept ? t("ddns.kept") : "https://example.com/update?host=[DOMAIN]&ip=[IP]"
              }
              hint={t("ddns.urlHint")}
              value={url}
              onInput={put(setUrl)}
              error={tried && urlBad ? t("ddns.urlBad") : undefined}
            />
          )}
          {(custom || asks === "user") && (
            <Field
              name="ddns-user"
              label={service === "porkbun.com-v3" ? "API key" : t("ddns.user")}
              value={user}
              onInput={put(setUser)}
              error={must(userBad)}
            />
          )}
          <Field
            name="ddns-pass"
            secret
            label={
              asks === "token"
                ? t("ddns.token")
                : service === "porkbun.com-v3"
                  ? "Secret key"
                  : t("ddns.pass")
            }
            placeholder={passKept ? t("ddns.kept") : undefined}
            hint={service === "cloudflare.com-v4" ? t("ddns.cloudflareHint") : undefined}
            value={pass}
            onInput={put(setPass)}
            error={must(passBad)}
          />
          <Select id="ddns-conn" label={t("ddns.conn")} value={conn} onChange={setConn}>
            <option value="">{t("ddns.connAny")}</option>
            {[...new Set([...conns.map((c) => c.id), ...(conn ? [conn] : [])])].map((id) => (
              <option key={id} value={id}>
                {connText(t, id)}
              </option>
            ))}
          </Select>
          <fieldset className="grid gap-1">
            <legend className="mb-1 text-sm font-semibold">{t("ddns.address")}</legend>
            <div className="join flex">
              {FAMILIES.map((f) => (
                <button
                  key={f}
                  type="button"
                  aria-pressed={family === f}
                  disabled={!can[f]}
                  className={`btn btn-sm join-item min-w-0 flex-1 px-1.5 ${family === f && can[f] ? "btn-primary" : ""}`}
                  onClick={() => setPicked(f)}
                >
                  {FAMILY_NAME[f]}
                </button>
              ))}
            </div>
            {reasons.map((r) => (
              <p key={r} className="text-xs text-base-content/70">
                {r}
              </p>
            ))}
          </fieldset>
          <label className="flex items-center gap-2 text-sm">
            <input
              type="checkbox"
              className="toggle toggle-sm"
              checked={on}
              onChange={(e) => setOn(e.currentTarget.checked)}
            />
            {t("ddns.on")}
          </label>
          {cert && (
            <div className="grid gap-3 border-t border-base-300 pt-4">
              <Select id="ddns-ca" label={t("ddns.cert")} value={ca} onChange={setCa}>
                <option value="">{t("ddns.certNone")}</option>
                {Object.entries(CA_NAME).map(([id, n]) => (
                  <option key={id} value={id} disabled={taken}>
                    {n}
                  </option>
                ))}
              </Select>
              <p className="text-xs text-base-content/70">
                {taken ? t("ddns.certTaken") : t("ddns.certHint")}
              </p>
              {mail && (
                <Field
                  name="ddns-email"
                  label={t("ddns.email")}
                  placeholder="you@example.com"
                  value={email}
                  onInput={put(setEmail)}
                  error={tried && mailBad ? t("ddns.emailBad") : undefined}
                />
              )}
            </div>
          )}
        </div>
        <div className="flex min-h-16 shrink-0 flex-wrap items-center gap-3 border-t border-base-300 px-4 py-2.5">
          <button
            type="submit"
            className="btn btn-primary"
            disabled={change.isPending || !familyOk}
          >
            {t("internet.save")}
          </button>
          <SaveState {...state} />
        </div>
      </form>
    </PanelCard>
  );
}

function Row({ x, editing, onEdit }: { x: DdnsName; editing: boolean; onEdit: () => void }) {
  const { t } = useI18n();
  const change = useDdnsChange();
  const state = useChangeState(change);
  return (
    <article
      className={`flex flex-wrap items-start gap-x-6 gap-y-2 rounded-box border px-4 py-3 ${editing ? "border-primary" : "border-base-300"} ${x.on ? "" : "text-base-content/70"}`}
    >
      <div className="grid min-w-0 gap-0.5">
        <span className="break-all font-semibold">{x.host}</span>
        <span className="text-xs text-base-content/70">
          {x.service === CUSTOM ? t("ddns.custom") : providerName(x.service)}
          {x.conn && ` · ${connText(t, x.conn)}`}
        </span>
        {x.cert?.state === "ok" && (
          <a
            className="link link-primary break-all text-xs"
            href={`https://${x.host}`}
            target="_blank"
            rel="noreferrer"
            title={t("ddns.openHint")}
          >
            {`https://${x.host}`}
          </a>
        )}
      </div>
      <div className="grid min-w-0 gap-1.5">
        {!x.on && <span className="text-sm">{t("nat.off")}</span>}
        {x.on && x.family !== "6" && <State label="IPv4" s={x.v4} />}
        {x.on && x.family !== "4" && <State label="IPv6" s={x.v6} />}
        {x.on && x.ca && <State label={CA_NAME[x.ca] ?? x.ca} s={x.cert} cert />}
        {state.state === "bad" && <p className="text-xs text-error">{state.message}</p>}
      </div>
      <div className="ml-auto flex gap-1">
        <button type="button" className="btn btn-ghost btn-sm" onClick={onEdit}>
          <Pencil className="size-4" />
          {t("internet.edit")}
        </button>
        <button
          type="button"
          className="btn btn-ghost btn-sm"
          disabled={change.isPending}
          onClick={() => {
            if (window.confirm(t("ddns.removeConfirm", { name: x.host })))
              change.mutate({ ID: String(x.id), SERVICE: "" });
          }}
        >
          <Trash2 className="size-4" />
          {t("internet.remove")}
        </button>
      </div>
    </article>
  );
}

export function DdnsSection() {
  const { t } = useI18n();
  const reads = useDdns();
  const [open, setOpen] = useState<number | "new" | null>(null);
  const form = useRef<HTMLDivElement>(null);
  const d = reads.data;
  if (!d) return <QueryNote reads={reads} />;
  if (!d.present) return <NotYet>{t("ddns.absent")}</NotYet>;
  const places = Array.from({ length: d.max }, (_, i) => i + 1);
  const free = places.find((n) => !d.names.some((x) => x.id === n));
  const offer = offerOf(d.conns, "");
  const none = !offer.v4 && !offer.v6;
  const x = typeof open === "number" ? d.names.find((y) => y.id === open) : undefined;
  const shown = (open === "new" && free != null) || !!x;
  const show = (o: number | "new") => {
    setOpen(o);
    requestAnimationFrame(() => form.current?.scrollIntoView({ block: "nearest" }));
  };
  return (
    <div className={withPanel(shown)}>
      <Card
        title={t("nav.ddns")}
        action={
          <button
            type="button"
            className="btn btn-primary btn-sm"
            disabled={none || free == null}
            title={free == null ? t("ddns.full", { max: d.max }) : undefined}
            onClick={() => show("new")}
          >
            <Plus className="size-4" />
            {t("ddns.add")}
          </button>
        }
      >
        <div className="grid gap-3">
          <QueryNote reads={reads} aside />
          {none && (
            <p className="rounded-box border border-base-300 px-3 py-2 text-sm">
              {why(t, offer, true).join(" ")} {t("ddns.back")}
            </p>
          )}
          {d.names.length === 0 && !none && (
            <p className="text-sm text-base-content/70">{t("ddns.empty")}</p>
          )}
          {d.names.map((y) => (
            <Row key={y.id} x={y} editing={open === y.id} onEdit={() => show(y.id)} />
          ))}
        </div>
      </Card>
      {shown && (
        <SidePanel ref={form} onClose={() => setOpen(null)}>
          <Form
            key={String(open)}
            x={x ?? null}
            free={free ?? 1}
            taken={d.names.some((y) => y.id !== x?.id && y.ca !== "")}
            conns={d.conns}
            onClose={() => setOpen(null)}
          />
        </SidePanel>
      )}
    </div>
  );
}
