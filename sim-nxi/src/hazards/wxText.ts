// METARs and TAFs from the weather model, in the real text formats: routine reports at hh:53 (US)
// or hh:00 (Canada), SPECIs when the flight category changes, TAFs every six hours. Near the
// aircraft they agree with the sim's own wind, temperature and pressure (its instructor controls).
import type { Airport } from "../nav/navdb";
import { WxModel, toKm, clamp, hash, hashStr, cellI } from "./wxModel";

export type Cat = "VFR" | "MVFR" | "IFR" | "LIFR";
export interface Station {
  ident: string;
  name: string;
  lat: number;
  lon: number;
  elev: number;
  towered: boolean;
  taf: boolean;
  h: number; // hash of the ident
}
export interface Layer {
  cover: "FEW" | "SCT" | "BKN" | "OVC";
  base: number; // ft AGL
  cb?: "CB" | "TCU";
}
export interface Obs {
  windDir: number; // 0 calm, -1 variable
  windKt: number;
  gust: number;
  vis: number; // SM
  wx: string;
  clouds: Layer[];
  temp: number;
  dew: number;
  altim: number; // inHg
  slp: number; // hPa
  precipIn: number; // inches in the hour
  cat: Cat;
}
export interface Report extends Obs {
  ident: string;
  lat: number;
  lon: number;
  obs: number; // UTC s
  speci: boolean;
  raw: string;
}

export function stationsOf(apts: Airport[]): Station[] {
  const out: Station[] = [];
  for (const a of apts) {
    const id = (a.icao || a.ident || "").toUpperCase();
    if (!/^(K[A-Z0-9]{3}|C[A-Z0-9]{3})$/.test(id) || a.lat === undefined) continue;
    const types = (a.freqs ?? []).map((f) => f.type);
    const kind = (a as any).type ?? (a as any).kind;
    const towered = types.includes("TOWER");
    const obs = types.some((t) => t === "ASOS" || t === "AWOS" || t === "AWOS-3P" || t === "ATIS" || t === "D-ATIS");
    if (!(towered || obs || kind === "large_airport" || (kind === "medium_airport" && id[0] === "C"))) continue;
    out.push({ ident: id, name: a.name, lat: a.lat, lon: a.lon, elev: a.elev ?? 0, towered, taf: towered && (kind === "large_airport" || kind === "medium_airport" || id[0] === "C"), h: hashStr(id) });
  }
  return out;
}

export function flightCategory(ceil: number | null, vis: number): Cat {
  const c = ceil ?? 99999;
  if (c < 500 || vis < 1) return "LIFR";
  if (c < 1000 || vis < 3) return "IFR";
  if (c <= 3000 || vis <= 5) return "MVFR";
  return "VFR";
}
export function ceilingOf(l: Layer[]): number | null {
  const c = l.find((x) => x.cover === "BKN" || x.cover === "OVC");
  return c ? c.base : null;
}

const VIS = [10, 9, 8, 7, 6, 5, 4, 3, 2.5, 2, 1.75, 1.5, 1.25, 1, 0.75, 0.5, 0.25];
function quantVis(v: number) {
  for (const q of VIS) if (v >= q - 0.01) return q;
  return 0.25;
}
function visText(v: number): string {
  const w = Math.floor(v), f = v - w;
  const fr = f > 0.7 ? "3/4" : f > 0.4 ? "1/2" : f > 0.1 ? "1/4" : "";
  if (!w) return `${fr}SM`;
  return fr ? `${w} ${fr}SM` : `${w}SM`;
}
function roundBase(ft: number) {
  if (ft < 5000) return Math.max(100, Math.round(ft / 100) * 100);
  if (ft < 10000) return Math.round(ft / 500) * 500;
  return Math.round(ft / 1000) * 1000;
}
const p2 = (n: number) => String(Math.abs(Math.round(n))).padStart(2, "0");
const p3 = (n: number) => String(Math.abs(Math.round(n))).padStart(3, "0");
const tc = (c: number) => (Math.round(c) < 0 ? "M" + p2(-c) : p2(c));

// The weather at a station at time t.
export function observe(m: WxModel, st: Station, t: number): Obs {
  const [x, y] = toKm(st.lat, st.lon);
  const f = m.front(x, y, t);
  const hv = (k: number) => hash(st.h, k, Math.floor(t / 3600), 17);
  // The precipitation over the field: the radar mosaic's own block value, so a station under a
  // painted block (more than 10 dBZ, the legend's first step) reports precipitation and one under
  // an empty block does not.
  const { dbz, cell } = m.radarBlock(st.lat, st.lon, t);
  const T = m.tempC(st.elev, f);
  const sw = m.simWind();
  const wet = clamp((dbz - 12) / 28, 0, 1);
  const east = st.lon > -121.1;
  const coastal = st.lon < -123.6;
  // Weather.
  let wx = "", vis = 10;
  const precip = dbz > 10;
  const ty = T <= 0.5 ? 2 : T <= 2 ? 1 : 0;
  const ts = !!cell && cellI(cell, t) >= 46 && dbz >= 42;
  const sh = !!cell && !cell.ncfr && f.dcf < -10;
  if (precip) {
    const intens = dbz < 28 ? "-" : dbz < 42 ? "" : "+";
    // The faintest stratiform echoes of the warm sector are drizzle where an observer augments
    // the report (ASOS alone calls it light rain). [EST]
    const dz = ty === 0 && !cell && dbz < 16 && f.dcf > 0 && st.towered && hv(14) > 0.3;
    wx = dz ? "-DZ" : intens + (ts ? "TS" : sh ? "SH" : "") + (ty === 2 ? "SN" : ty === 1 ? "RASN" : "RA");
    vis = ty === 2 ? 10 - wet * 9.4 : 10 - wet * 9 - hv(1) * 2.5;
    if (ts) vis = Math.min(vis, 3 + hv(9) * 2);
  } else if (f.dcf > 0 && f.dcf < 200 && hv(10) > 0.75) {
    vis = 6 + hv(11) * 3; // haze of moist air
  }
  vis = quantVis(clamp(vis, 0.25, 10));
  // Clouds.
  const L: Layer[] = [];
  const add = (cover: Layer["cover"], base: number, cb?: Layer["cb"]) => L.push({ cover, base: roundBase(Math.max(200, base - st.elev * 0.35)), cb });
  if (f.dcf > -15 && f.dcf < 280 && f.dwf < 160) {
    const cig = 650 + (1 - wet) * 2300 + hv(2) * 1000 - (coastal ? 300 : 0) - (f.dcf < 60 ? 250 : 0) + (east ? 2500 : 0);
    if (wet > 0.35 && hv(3) > 0.3) add(hv(12) > 0.5 ? "SCT" : "FEW", cig * 0.45);
    if (wet > 0.45 && !east) add("OVC", cig, ts ? "CB" : undefined);
    else {
      add("BKN", cig, ts ? "CB" : undefined);
      add("OVC", cig + 1500 + hv(4) * 2500);
    }
  } else if (f.dwf >= 0 && f.dwf < 320) {
    add("BKN", 2500 + hv(2) * 2500);
    add("OVC", 5000 + hv(3) * 4000);
  } else if (f.dcf <= -15) {
    if (precip) {
      add("BKN", 2200 + hv(2) * 1500, ts ? "CB" : dbz > 35 ? "TCU" : undefined);
      add("BKN", 6000 + hv(3) * 3000);
    } else {
      add("SCT", 2800 + hv(2) * 1500);
      if (hv(3) > 0.45) add("BKN", 5000 + hv(4) * 3000);
    }
  } else if (f.dcf >= 280) {
    if (hv(2) > 0.4) add("BKN", 9000 + hv(3) * 6000);
    else add("SCT", 12000 + hv(3) * 6000);
    if (hv(4) > 0.5) add("FEW", 25000);
  } else add("FEW", 4000 + hv(2) * 2000);
  L.sort((a, b) => a.base - b.base);
  const clouds: Layer[] = [];
  for (const l of L) {
    if (clouds.length && l.base <= clouds[clouds.length - 1].base) l.base = clouds[clouds.length - 1].base + 500;
    clouds.push(l);
    if (l.cover === "OVC" || clouds.length === 3) break;
  }
  // Mist when the visibility is reduced and the air nearly saturated.
  const spread = precip ? 0.5 + (1 - wet) * 1.5 : f.dcf > 0 && f.dcf < 300 ? 2 + hv(5) * 2 : 4 + hv(5) * 4;
  if (vis < 1 && !precip) wx = "FG";
  else if (vis <= 6 && spread < 2.5 && !wx.includes("SN")) wx = wx ? wx + " BR" : "BR";
  // Wind: the sim's.
  let windKt = Math.round(sw.kt * (0.82 + hv(7) * 0.25));
  let windDir = Math.round(((sw.from + (hv(6) - 0.5) * 20 + 360) % 360) / 10) * 10 || 360;
  if (windKt < 3) (windKt = 0), (windDir = 0);
  else if (windKt <= 6 && hv(13) > 0.75) windDir = -1;
  const g = sw.gust * 1.94 * 2.2 + (sh ? 8 : 0) + (ts ? 12 : 0);
  const gust = g >= 5 && windKt >= 8 ? windKt + Math.round(g) : 0;
  const slp = m.slpHpa() + (hv(8) - 0.5) * 0.6;
  const temp = Math.round(T), dew = Math.min(temp, Math.round(T - spread));
  const rate = precip ? Math.pow(Math.pow(10, dbz / 10) / 200, 0.625) / 25.4 : 0;
  return { windDir, windKt, gust, vis, wx, clouds, temp, dew, altim: slp / 33.8639, slp, precipIn: rate, cat: flightCategory(ceilingOf(clouds), vis) };
}

function cloudText(l: Layer[]) {
  if (!l.length) return "CLR";
  return l.map((c) => `${c.cover}${p3(c.base / 100)}${c.cb ?? ""}`).join(" ");
}
function windText(o: { windDir: number; windKt: number; gust: number }) {
  if (o.windKt === 0) return "00000KT";
  return `${o.windDir < 0 ? "VRB" : p3(o.windDir)}${p2(o.windKt)}${o.gust ? "G" + p2(o.gust) : ""}KT`;
}
function ddhhmm(t: number) {
  const d = new Date(t * 1000);
  return `${p2(d.getUTCDate())}${p2(d.getUTCHours())}${p2(d.getUTCMinutes())}`;
}

function format(st: Station, t: number, o: Obs, speci: boolean): string {
  const cn = st.ident[0] === "C";
  const parts = [speci ? "SPECI" : "METAR", st.ident, ddhhmm(t) + "Z"];
  if (!cn && !st.towered) parts.push("AUTO");
  parts.push(windText(o), visText(o.vis));
  if (o.wx) parts.push(o.wx);
  parts.push(cloudText(o.clouds), `${tc(o.temp)}/${tc(o.dew)}`, `A${String(Math.round(o.altim * 100)).padStart(4, "0")}`);
  const rmk: string[] = ["RMK"];
  const slp = String(Math.round(o.slp * 10) % 1000).padStart(3, "0");
  if (cn) {
    const okta = { FEW: 2, SCT: 4, BKN: 6, OVC: 8 } as const;
    let acc = 0;
    rmk.push(
      o.clouds
        .map((c) => {
          const k = Math.max(1, okta[c.cover] - acc);
          acc += k;
          return (c.cb ? c.cb : c.base < 6500 ? (c.cover === "OVC" && o.wx.includes("RA") ? "NS" : "SC") : c.base < 18000 ? "AC" : "CI") + k;
        })
        .join("") || "",
    );
    rmk.push(`SLP${slp}`);
  } else {
    rmk.push("AO2");
    if (o.wx.includes("TS")) rmk.push("TS OHD MOV NE");
    rmk.push(`SLP${slp}`);
    if (o.precipIn > 0) rmk.push(`P${String(Math.max(1, Math.round(o.precipIn * 100))).padStart(4, "0")}`);
    const tt = (c: number) => (c < 0 ? "1" : "0") + String(Math.round(Math.abs(c) * 10)).padStart(3, "0");
    rmk.push(`T${tt(o.temp + 0.3 * ((st.h % 7) / 7 - 0.5))}${tt(o.dew - 0.2)}`);
  }
  return [...parts, ...rmk.filter((x) => x)].join(" ");
}

const reports = new Map<string, Report>();
function report(m: WxModel, st: Station, t: number, speci: boolean, o?: Obs): Report {
  const key = `${st.ident}|${t}|${speci}`;
  let r = reports.get(key);
  if (r) return r;
  const ob = o ?? observe(m, st, t);
  r = { ...ob, ident: st.ident, lat: st.lat, lon: st.lon, obs: t, speci, raw: format(st, t, ob, speci) };
  reports.set(key, r);
  if (reports.size > 6000) reports.delete(reports.keys().next().value!);
  return r;
}

// The latest report a station issued at or before t: the routine one, or a SPECI after it.
export function metarFor(m: WxModel, st: Station, t: number): Report | null {
  const off = st.ident[0] === "C" ? 0 : 53 * 60;
  const routine = Math.floor((t - off) / 3600) * 3600 + off;
  let rep = report(m, st, routine, false);
  for (let j = 1; j <= 5; j++) {
    const ts = routine + j * 600 + Math.floor(hash(st.h, routine, j, 23) * 8) * 60;
    if (ts > t) break;
    const o = observe(m, st, ts);
    if (o.cat !== rep.cat) rep = report(m, st, ts, true, o);
  }
  return rep;
}

const tafs = new Map<string, string>();
export function tafFor(m: WxModel, st: Station, t: number): string | null {
  const cycle = Math.floor((t + 40 * 60) / 21600) * 21600;
  const issue = cycle - 40 * 60 + Math.floor(hash(st.h, cycle, 0, 29) * 15) * 60;
  const key = `${st.ident}|${cycle}`;
  const have = tafs.get(key);
  if (have) return have;
  const hours = st.ident === "KSEA" || st.ident === "KPDX" || st.ident === "CYVR" ? 30 : 24;
  const sw = m.simWind();
  const sig = (o: Obs) => `${o.cat}|${o.wx.replace(/[-+]/g, "").split(" ")[0]}`;
  const groups: { t: number; o: Obs; post: boolean }[] = [];
  for (let h = 0; h < hours; h++) {
    const at = cycle + h * 3600 + 1800;
    const o = observe(m, st, at);
    const [x, y] = toKm(st.lat, st.lon);
    const post = m.front(x, y, at).dcf < 0;
    const last = groups[groups.length - 1];
    if (!last || (sig(o) !== sig(last.o) && (at - last.t) >= 3 * 3600 && groups.length < 5) || (post && !last.post && groups.length < 5)) groups.push({ t: cycle + h * 3600, o, post });
  }
  const d = (s: number) => {
    const x = new Date(s * 1000);
    return `${p2(x.getUTCDate())}${p2(x.getUTCHours())}`;
  };
  const body = groups.map((g, i) => {
    const o = g.o;
    let dir = o.windDir, kt = o.windKt, gust = o.gust;
    if (g.post) {
      dir = 240 + Math.round((hash(st.h, i, 0, 31) - 0.5) * 2) * 10;
      kt = Math.max(kt, Math.round(sw.kt * 0.9) + 4);
      gust = kt >= 14 ? kt + 10 : 0;
    }
    const w = windText({ windDir: dir, windKt: kt, gust });
    const vis = o.vis > 6 ? "P6SM" : visText(o.vis);
    const wx = o.wx ? " " + o.wx.replace("TS", "") : "";
    const cl = o.clouds.length ? cloudText(o.clouds.map((c) => ({ ...c, base: roundBase(c.base) }))) : "SKC";
    return `${i ? "FM" + ddhhmm(g.t).slice(0, 4) + "00 " : ""}${w} ${vis}${wx} ${cl}`.replace(/  +/g, " ");
  });
  const raw = `TAF ${st.ident} ${ddhhmm(issue)}Z ${d(cycle)}/${d(cycle + hours * 3600)} ${body.join(" ")}`;
  tafs.set(key, raw);
  return raw;
}

export function clearTextCaches() {
  reports.clear();
  tafs.clear();
}
