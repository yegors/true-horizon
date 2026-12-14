// The look of the MFD's information pages (WPT, NRST, Aux, checklists): the dark grey page, the
// group boxes with their titles in the top-left of the border, labels and values, the rounded
// frequency boxes, the cyan cursor, scroll bars, waypoint symbols, and number formats that follow
// the units chosen on Aux - System Setup.
import { COL, Ctx, SIZE, font, line, measure, poly, rect, roundRect, text } from "../gdu/draw";
import type { Sys } from "../sys/contracts";
import type { Airport, Facility, Runway } from "../nav/navdb";
import { fmtCourse, norm360, pad } from "../nav/geo";

// Colours sampled from the unit's own screenshots (Aux - Databases, EIS - Engine).
export const UI = {
  bg: "#262a2b", // page background
  bgLight: "#353938", // the lighter page panel some Aux pages sit on
  boxFill: "#262a2d",
  border: "#8e9ba3",
  label: "#c4c9cc", // field labels inside boxes
  value: "#fcffff",
  dim: "#7c8286", // greyed (unavailable) items
  cyan: "#5ff4f6",
  green: "#3ee05a",
  magenta: COL.magenta,
  amber: COL.yellow,
  freqEdge: "#b9c1c6",
  tabSel: "#2e5560",
};

export const RIGHT = { x: 744, w: 275 }; // the right-hand column of boxes on WPT and NRST pages
export const LEFT_MAP = { x: 151, y: 55, w: 590, h: 683 };

// The page background inside x 151..1023, y 55..738 (or the full width when the engine strip hides).
export function pageBackground(ctx: Ctx, full = false, color = UI.bg) {
  rect(ctx, full ? 0 : 151, 55, full ? 1024 : 873, 683, color);
}

// A group box: rounded thin border, title written into the top-left of the border line.
export function box(ctx: Ctx, x: number, y: number, w: number, h: number, title?: string, fill: string | null = UI.boxFill, titleSize = 17) {
  roundRect(ctx, x + 0.5, y + 0.5, w - 1, h - 1, 7, fill ?? undefined, UI.border, 1.2);
  if (title) {
    // Native p478 ("Status", "System Databases"): 17 px titles from x + 19, the edge broken 1-2 px
    // either side of the text.
    // (Pop-up windows such as Direct To and Procedures use 15 px titles: PG Figs 5-45, 5-76.)
    font(ctx, titleSize, 500);
    const tw = ctx.measureText(title).width;
    rect(ctx, x + 17, y - 2, tw + 5, 5, fill ?? UI.bg);
    text(ctx, title, x + 19, y + 2, UI.value, titleSize, "left", 500);
  }
}

// Text with an optional cyan cursor highlight behind it (black text when highlighted).
export function field(ctx: Ctx, s: string, x: number, y: number, opts: { color?: string; size?: number; align?: CanvasTextAlign; hl?: boolean; flash?: boolean; minW?: number; weight?: number } = {}) {
  const size = opts.size ?? SIZE.label;
  const align = opts.align ?? "left";
  const w = Math.max(opts.minW ?? 0, measure(ctx, s, size, opts.weight ?? 500));
  if (opts.hl && (!opts.flash || Math.floor(performance.now() / 400) % 2 === 0)) {
    const x0 = align === "left" ? x - 2 : align === "right" ? x - w - 2 : x - w / 2 - 2;
    rect(ctx, x0, y - size * 0.62, w + 4, size * 1.24, UI.cyan);
    text(ctx, s, x, y, "#000", size, align, opts.weight ?? 500);
    return w;
  }
  text(ctx, s, x, y, opts.color ?? UI.value, size, align, opts.weight ?? 500);
  return w;
}

// A value with a small unit right after it ("12.7NM"), right-aligned at x unless align says otherwise.
export function valueUnit(ctx: Ctx, value: string, unit: string, x: number, y: number, color: string = UI.value, size: number = SIZE.label, align: "left" | "right" = "right", hl = false) {
  const us = Math.round(size * 0.72);
  const vw = measure(ctx, value, size), uw = unit ? measure(ctx, unit, us) : 0;
  const x0 = align === "right" ? x - vw - uw : x;
  if (hl) rect(ctx, x0 - 2, y - size * 0.62, vw + uw + 4, size * 1.24, UI.cyan);
  text(ctx, value, x0, y, hl ? "#000" : color, size, "left");
  if (unit) text(ctx, unit, x0 + vw, y + size * 0.12, hl ? "#000" : color, us, "left");
  return vw + uw;
}

// An option field drawn as ◂value▸ with green arrows when the cursor is not on it.
export function option(ctx: Ctx, s: string, xRight: number, y: number, hl: boolean, color = UI.cyan, size: number = SIZE.label) {
  const w = measure(ctx, s, size);
  if (hl) {
    rect(ctx, xRight - w - 14, y - size * 0.62, w + 16, size * 1.24, UI.cyan);
    text(ctx, s, xRight - 7, y, "#000", size, "right");
    return;
  }
  text(ctx, "◂", xRight - w - 12, y, UI.green, size - 3, "center");
  text(ctx, s, xRight - 7, y, color, size, "right");
  text(ctx, "▸", xRight, y, UI.green, size - 3, "center");
}

// A frequency in its rounded frame, as the airport and nearest pages show them.
export function freqBox(ctx: Ctx, mhz: string, xRight: number, y: number, hl = false, color: string = UI.value, size = SIZE.label) {
  const w = measure(ctx, mhz, size) + 12;
  roundRect(ctx, xRight - w, y - 10, w, 20, 9, hl ? UI.cyan : undefined, hl ? UI.cyan : UI.freqEdge, 1);
  text(ctx, mhz, xRight - w / 2, y + 1, hl ? "#000" : color, size, "center");
  return w;
}

// A button such as "Create" or "Temporary": rounded frame, grey when unavailable.
export function button(ctx: Ctx, label: string, x: number, y: number, hl = false, enabled = true, size: number = SIZE.small) {
  const w = measure(ctx, label, size) + 14;
  roundRect(ctx, x, y - 10, w, 20, 9, hl ? UI.cyan : undefined, enabled ? UI.freqEdge : UI.dim, 1);
  text(ctx, label, x + w / 2, y + 1, hl ? "#000" : enabled ? UI.value : UI.dim, size, "center");
  return w;
}

export function checkbox(ctx: Ctx, x: number, y: number, on: boolean, hl = false) {
  rect(ctx, x, y - 6, 12, 12, hl ? UI.cyan : undefined, hl ? UI.cyan : UI.value, 1);
  if (on) {
    ctx.beginPath();
    ctx.moveTo(x + 2, y);
    ctx.lineTo(x + 5, y + 4);
    ctx.lineTo(x + 11, y - 5);
    ctx.strokeStyle = hl ? "#000" : UI.green;
    ctx.lineWidth = 2;
    ctx.stroke();
  }
}

// A scroll bar along the right edge of a list: shown only when the list is longer than its box.
export function scrollbar(ctx: Ctx, x: number, y: number, h: number, total: number, visible: number, first: number) {
  if (total <= visible) return;
  rect(ctx, x, y, 4, h, "#4a5054");
  const th = Math.max(12, (h * visible) / total);
  const ty = y + ((h - th) * first) / Math.max(1, total - visible);
  roundRect(ctx, x - 1, ty, 6, th, 2, "#c9cfd3");
}

// First visible row of a list so that `sel` stays in view.
export function scrollFirst(sel: number, total: number, visible: number, prevFirst: number) {
  let f = prevFirst;
  if (sel < f) f = sel;
  if (sel >= f + visible) f = sel - visible + 1;
  return Math.max(0, Math.min(f, Math.max(0, total - visible)));
}

export function wrapText(ctx: Ctx, s: string, width: number, size: number): string[] {
  font(ctx, size, 500);
  const out: string[] = [];
  for (const para of s.split("\n")) {
    let cur = "";
    for (const word of para.split(/\s+/)) {
      const t = cur ? cur + " " + word : word;
      if (ctx.measureText(t).width > width && cur) {
        out.push(cur);
        cur = word;
      } else cur = t;
    }
    out.push(cur);
  }
  return out;
}

// ---- Waypoint symbols -----------------------------------------------------------------------------
export const SYM = {
  airportUntowered: "#d860d0",
  airportTowered: "#5a9cf0",
  vor: "#4fc8e0",
  ndb: "#c890e0",
  int: "#f0f0f0",
  user: "#ff9a2e",
};

export function airportTowered(a: Airport) {
  return a.freqs.some((f) => f.type === "TOWER");
}
export function airportHard(a: Airport) {
  return a.runways.some((r) => (r.surface ?? "HARD") === "HARD");
}
export function longestRunway(a: Airport): Runway | undefined {
  return [...a.runways].sort((x, y) => (y.length ?? 0) - (x.length ?? 0))[0];
}

// The airport symbol: a disc (hard surface, with the longest runway across it and the four service
// ticks when fuel is sold) or a ring (soft surface), blue when towered, magenta otherwise.
export function airportSymbol(ctx: Ctx, a: Airport, x: number, y: number, r = 7) {
  const c = airportTowered(a) ? SYM.airportTowered : SYM.airportUntowered;
  const hard = airportHard(a);
  const services = a.type === "medium_airport" || a.type === "large_airport";
  ctx.save();
  ctx.translate(x, y);
  if (a.private) {
    ctx.beginPath();
    ctx.arc(0, 0, r - 1, 0, Math.PI * 2);
    ctx.strokeStyle = c;
    ctx.lineWidth = 2;
    ctx.stroke();
    text(ctx, "R", 0, 1, c, 10, "center", 700);
    ctx.restore();
    return;
  }
  if (services) {
    ctx.strokeStyle = c;
    ctx.lineWidth = 2;
    for (let i = 0; i < 4; i++) {
      const t = (i * Math.PI) / 2 + Math.PI / 4;
      line(ctx, Math.cos(t) * r, Math.sin(t) * r, Math.cos(t) * (r + 3.5), Math.sin(t) * (r + 3.5), c, 2);
    }
  }
  ctx.beginPath();
  ctx.arc(0, 0, r, 0, Math.PI * 2);
  if (hard) {
    ctx.fillStyle = c;
    ctx.fill();
    const rw = longestRunway(a);
    const t = (((rw?.bearing_mag ?? 0) + (a.var ?? 15)) * Math.PI) / 180;
    line(ctx, -Math.sin(t) * (r - 1.5), Math.cos(t) * (r - 1.5), Math.sin(t) * (r - 1.5), -Math.cos(t) * (r - 1.5), "#fff", 2.2);
  } else {
    ctx.strokeStyle = c;
    ctx.lineWidth = 2;
    ctx.stroke();
  }
  ctx.restore();
}

export function vorSymbol(ctx: Ctx, type: string, x: number, y: number, s = 7) {
  ctx.save();
  ctx.translate(x, y);
  const hex: number[] = [];
  for (let i = 0; i < 6; i++) hex.push(Math.cos((i * Math.PI) / 3) * s, Math.sin((i * Math.PI) / 3) * s);
  if (type === "DME") {
    rect(ctx, -s, -s * 0.8, 2 * s, 1.6 * s, undefined, SYM.vor, 1.5);
  } else {
    if (type.includes("DME") || type.includes("TAC")) rect(ctx, -s - 1, -s * 0.9, 2 * s + 2, 1.8 * s, undefined, SYM.vor, 1.5);
    poly(ctx, hex, undefined, SYM.vor, 1.5);
    if (type.includes("VORTAC") || type === "TACAN") {
      for (const a of [Math.PI / 2, Math.PI / 2 + (2 * Math.PI) / 3, Math.PI / 2 + (4 * Math.PI) / 3]) {
        const cx = Math.cos(a) * s, cy = Math.sin(a) * s;
        rect(ctx, cx - 2.5, cy - 2.5, 5, 5, SYM.vor);
      }
    }
  }
  rect(ctx, -1.5, -1.5, 3, 3, SYM.vor);
  ctx.restore();
}

export function ndbSymbol(ctx: Ctx, x: number, y: number, s = 7) {
  ctx.fillStyle = SYM.ndb;
  for (const rr of [s, s * 0.6]) {
    const n = Math.round(rr * 2);
    for (let i = 0; i < n; i++) {
      const t = (i / n) * Math.PI * 2;
      ctx.fillRect(x + Math.cos(t) * rr - 0.8, y + Math.sin(t) * rr - 0.8, 1.6, 1.6);
    }
  }
  ctx.beginPath();
  ctx.arc(x, y, 2, 0, Math.PI * 2);
  ctx.fill();
}

export function intSymbol(ctx: Ctx, x: number, y: number, s = 6, color: string = SYM.int) {
  poly(ctx, [x, y - s, x + s * 0.9, y + s * 0.6, x - s * 0.9, y + s * 0.6], color);
}

export function userSymbol(ctx: Ctx, x: number, y: number, s = 5) {
  rect(ctx, x - s / 2 - 0.5, y - s / 2 - 0.5, s + 1, s + 1, SYM.user);
}

export function facilitySymbol(ctx: Ctx, f: Facility, x: number, y: number, s = 7) {
  switch (f.kind) {
    case "airport":
      return airportSymbol(ctx, f, x, y, s);
    case "vor":
      return vorSymbol(ctx, f.type, x, y, s);
    case "ndb":
      return ndbSymbol(ctx, x, y, s);
    case "int":
      return intSymbol(ctx, x, y, s - 1);
    case "user":
      return userSymbol(ctx, x, y, s - 1);
  }
}

// ---- Formats that follow the units settings --------------------------------------------------------
export function units(s: Sys) {
  return s.settings.sys.units as any as { navAngle: string; distance: string; altitude: string; temp: string; fuel: string; position: string };
}
export function distUnit(s: Sys) {
  return units(s).distance === "KM" ? "KM" : "NM";
}
export function toDist(s: Sys, nm: number) {
  return distUnit(s) === "KM" ? nm * 1.852 : nm;
}
export function fmtDistance(s: Sys, nm: number | null | undefined): [string, string] {
  const u = distUnit(s);
  if (nm === null || nm === undefined || !isFinite(nm)) return ["___._", u];
  const v = toDist(s, nm);
  return [v < 100 ? v.toFixed(1) : Math.round(v).toString(), u];
}
export function speedUnit(s: Sys) {
  return distUnit(s) === "KM" ? "KPH" : "KT";
}
export function toSpeed(s: Sys, kt: number) {
  return distUnit(s) === "KM" ? kt * 1.852 : kt;
}
export function altUnit(s: Sys) {
  return units(s).altitude === "METERS" ? "M" : "FT";
}
export function toAlt(s: Sys, ft: number) {
  return altUnit(s) === "M" ? ft * 0.3048 : ft;
}
export function fmtAlt(s: Sys, ft: number | null | undefined): [string, string] {
  if (ft === null || ft === undefined || !isFinite(ft)) return ["_____", altUnit(s)];
  return [String(Math.round(toAlt(s, ft))), altUnit(s)];
}
export function fuelUnit(s: Sys): string {
  switch (units(s).fuel) {
    case "LITERS":
      return "LT";
    case "IMP GALS":
      return "IG";
    case "KILOGRAMS":
      return "KG";
    case "POUNDS":
      return "LB";
  }
  return "GAL";
}
// Jet-A (the DA40 NG burns diesel/Jet-A): 6.7 lb/gal.
export function toFuel(s: Sys, gal: number) {
  switch (units(s).fuel) {
    case "LITERS":
      return gal * 3.78541;
    case "IMP GALS":
      return gal * 0.832674;
    case "KILOGRAMS":
      return gal * 3.0391;
    case "POUNDS":
      return gal * 6.7;
  }
  return gal;
}
export function tempUnit(s: Sys) {
  return units(s).temp === "°F" ? "°F" : "°C";
}
export function toTemp(s: Sys, c: number) {
  return tempUnit(s) === "°F" ? c * 1.8 + 32 : c;
}
export function fromTemp(s: Sys, v: number) {
  return tempUnit(s) === "°F" ? (v - 32) / 1.8 : v;
}

// A bearing (true in) shown as magnetic or true per the NAV Angle setting.
export function fmtBearing(s: Sys, trueDeg: number, magVar: number): string {
  if (units(s).navAngle === "TRUE") return fmtCourse(trueDeg) + "T";
  return fmtCourse(norm360(trueDeg - magVar));
}
export function magVar(s: Sys) {
  return s.sensors.gps.magVar ?? 15;
}

// Lat/lon per the Position format setting.
export function fmtLatPos(s: Sys, lat: number): string {
  const h = lat >= 0 ? "N" : "S", a = Math.abs(lat), d = Math.floor(a), mf = (a - d) * 60;
  if (units(s).position.includes("SS")) {
    const m = Math.floor(mf), sec = (mf - m) * 60;
    return `${h} ${pad(d, 2)}°${pad(m, 2)}'${sec.toFixed(1).padStart(4, "0")}"`;
  }
  return `${h} ${pad(d, 2)}°${mf.toFixed(2).padStart(5, "0")}'`;
}
export function fmtLonPos(s: Sys, lon: number): string {
  const h = lon >= 0 ? "E" : "W", a = Math.abs(lon), d = Math.floor(a), mf = (a - d) * 60;
  if (units(s).position.includes("SS")) {
    const m = Math.floor(mf), sec = (mf - m) * 60;
    return `${h}${pad(d, 3)}°${pad(m, 2)}'${sec.toFixed(1).padStart(4, "0")}"`;
  }
  return `${h}${pad(d, 3)}°${mf.toFixed(2).padStart(5, "0")}'`;
}

// Time of day per the Time Format setting: [text, suffix] e.g. ["15:46:57", "UTC"] or ["3:46:57", "pm"].
export function localOffsetMin(s: Sys) {
  return s.settings.sys.dateTimeFormat === "UTC" ? 0 : s.settings.sys.timeOffsetMin;
}
export function fmtClock(s: Sys, date: Date, seconds = true): [string, string] {
  const f = s.settings.sys.dateTimeFormat;
  const t = new Date(date.getTime() + localOffsetMin(s) * 60000);
  let h = t.getUTCHours();
  const m = pad(t.getUTCMinutes(), 2), sec = pad(t.getUTCSeconds(), 2);
  if (f === "LOCAL 12hr") {
    const pm = h >= 12;
    h = h % 12 || 12;
    return [`${h}:${m}${seconds ? ":" + sec : ""}`, pm ? "pm" : "am"];
  }
  return [`${pad(h, 2)}:${m}${seconds ? ":" + sec : ""}`, f === "UTC" ? "UTC" : "LCL"];
}
const MONTHS = ["JAN", "FEB", "MAR", "APR", "MAY", "JUN", "JUL", "AUG", "SEP", "OCT", "NOV", "DEC"];
export function fmtDate(d: Date, offsetMin = 0): string {
  const t = new Date(d.getTime() + offsetMin * 60000);
  return `${pad(t.getUTCDate(), 2)}-${MONTHS[t.getUTCMonth()]}-${pad(t.getUTCFullYear() % 100, 2)}`;
}
export function fmtDateLong(d: Date): string {
  return `${pad(d.getUTCDate(), 2)}-${MONTHS[d.getUTCMonth()]}-${d.getUTCFullYear()}`;
}

// Durations as the system prints them: mm:ss below an hour, h+mm above.
export function fmtDur(seconds: number | null | undefined): string {
  if (seconds === null || seconds === undefined || !isFinite(seconds) || seconds < 0) return "__:__";
  const s = Math.round(seconds);
  if (s < 3600) return `${pad(Math.floor(s / 60), 2)}:${pad(s % 60, 2)}`;
  const h = Math.floor(s / 3600), m = Math.floor((s % 3600) / 60);
  return h > 99 ? "__:__" : `${h}+${pad(m, 2)}`;
}

export function fmtMhz(mhz: number, kind: "com" | "nav" | "ndb" = "com") {
  if (kind === "ndb") return mhz.toFixed(1);
  if (kind === "nav") return mhz.toFixed(2);
  return mhz.toFixed(3);
}

// ---- Region names as the database prints them ------------------------------------------------------
export function regionName(code: string | undefined, lat: number, lon: number): string {
  if (code?.startsWith("CY") || code === "CY") return "CANADA";
  if (lat > 49 && lon > -123.5) return "CANADA";
  return "NW USA"; // [EST] the region text for ICAO area K1 (Pacific Northwest)
}

// Airport usage as the database gives it.
export function usage(a: Airport): string {
  if (a.type === "heliport") return "Heliport";
  if (/\b(AAF|NAS|AFB|ANGB|ARMY|JOINT BASE|MCCHORD|GRAY)\b/.test(a.name.toUpperCase())) return "Military";
  if (a.private) return "Private";
  return "Public";
}

export function titleCase(s: string): string {
  return s
    .toLowerCase()
    .replace(/\b([a-z])/g, (m) => m.toUpperCase())
    .replace(/\bIntl\b/g, "Intl")
    .replace(/\b(Rgnl|Muni|Fld|Nas|Aaf|Afb)\b/gi, (m) => m[0].toUpperCase() + m.slice(1).toLowerCase());
}

// The frequency name the airport page shows for a database frequency type.
export function freqLabel(type: string, name: string): string {
  const t = type.toUpperCase();
  const map: Record<string, string> = {
    APPROACH: "APPROACH", DEPARTURE: "DEPARTURE", ATIS: "ATIS", "D-ATIS": "ATIS", ASOS: "ASOS", AWOS: "AWOS", "AWOS-3P": "AWOS",
    CENTER: "CENTER", CLEARANCE: "CLEARANCE", GROUND: "GROUND", TOWER: "TOWER", UNICOM: "UNICOM", CTAF: "MULTICOM", MF: "MULTICOM",
    ATF: "MULTICOM", RDO: "FSS", FSS: "FSS", OPS: "OTHER", MISC: "OTHER", PMSV: "OTHER", TML: "TERMINAL", ARR: "ARRIVAL", "A/G": "UNICOM",
    "PVT ADV": "OTHER", INFO: "OTHER", POST: "OTHER", ACP: "OTHER", AAS: "OTHER", MIL: "OTHER",
  };
  if (map[t]) {
    // CTAF/UNICOM shared: the database calls it CTAF.
    if (t === "CTAF" && /UNICOM/.test(name)) return "UNICOM";
    return map[t];
  }
  if (/APP\/DEP|APP/.test(t)) return "APPROACH";
  return "OTHER";
}
// "RX" (receive only, e.g. ASOS), "TX", "PT" (part time), "i" (more information): what the database says.
export function freqTag(type: string, name: string): string {
  const t = type.toUpperCase();
  if (t === "ASOS" || t === "AWOS" || t === "ATIS" || t === "D-ATIS" || t === "AWOS-3P") return "RX";
  if (/\(/.test(name)) return "i";
  return "";
}

export function labelValue(ctx: Ctx, label: string, value: string, x: number, xr: number, y: number, color: string = UI.value) {
  text(ctx, label, x, y, UI.label, SIZE.small, "left");
  text(ctx, value, xr, y, color, SIZE.label, "right");
}

export { COL, SIZE, text, rect, line, roundRect, measure, font, poly };
