// Drawing the SiriusXM products on any map (the renderer calls this painter), the product age boxes,
// the overlay status icons, the product icons and the legends, and what the map pointer reads.
import type { MapCtx, MapPainter, PointerHit } from "../map/types";
import { setupOf } from "../map/setup";
import { COL, Ctx, font, measure, roundRect, text } from "../gdu/draw";
import {
  WxProducts, SCHED, Raster, NEX_RAIN, NEX_MIX, NEX_SNOW, NO_COVERAGE, greyOf, pad3, SigAir, Tfr, Pirep, City, Sfc,
} from "./wxProducts";
import { cnxtExpiry } from "./connext";
import { toKm, DOM } from "./wxModel";
import type { Report } from "./wxText";
import { wxInfo } from "./wxInfo";

export const CAT_COL: Record<string, string> = { VFR: "#98D8D8", MVFR: "#78C058", IFR: "#F8E828", LIFR: "#9868B8", UNK: "#A8A8A8" };
export const AMBER = "#ffc000";
const FRZ_COL: Record<number, string> = { 2000: "#ff5ad0", 4000: "#ff9030", 6000: "#ffe040", 8000: "#48d048", 10000: "#a8f070", 12000: "#b8f0f0", 14000: "#30e0f0", 16000: "#3878f0", 18000: "#a050e0", 20000: "#d080f0" };
export const SIG_COL: Record<SigAir["kind"], string> = { SIGMET: "#f0e040", CONV: "#f0e040", ICE: "#30d0d0", TURB: "#f0a030", IFR: "#b060e0", MTN: "#ff4090", WIND: "#70d040" };
const SIG_DASH: Record<SigAir["kind"], number[]> = { SIGMET: [7, 4], CONV: [7, 4], ICE: [6, 3, 2, 3], TURB: [6, 3, 2, 3], IFR: [6, 3, 2, 3], MTN: [6, 3, 2, 3], WIND: [6, 3, 2, 3] };

// Which product key of Map Setup limits a layer on maps other than the weather page.
// The layers each source can draw.
const CNXT_LAYERS = new Set(["nexrad", "irSat", "lightning", "sigAir", "metar", "winds", "pireps", "tfr"]);
const FISB_LAYERS = new Set(["nexrad", "sigAir", "metar", "winds", "pireps", "tfr"]);

const SETUP_KEY: Record<string, string> = {
  nexrad: "wxNexrad", lightning: "wxLightning", metar: "wxMetar", tfr: "tfr",
  cellMov: "wxCellMov",
};

// The Weather Data Link page's own maximum ranges (MENU > Weather Setup, PG p260-261), NM per page
// layer; kept with the map settings. A source switch keeps them: the comparable product of another
// source uses the same range.
export const WDL_RANGE_DEFAULT = 1000;
export function wdlRanges(sys: { settings: { mfdMap: any; save(): void } }): Record<string, number> {
  const st = setupOf(sys.settings.mfdMap) as any;
  if (!st.wdlRange || typeof st.wdlRange !== "object") st.wdlRange = {};
  return st.wdlRange;
}

export function ageText(age: number | null, expired: boolean): string {
  if (age === null) return "N/A";
  if (expired) return "--";
  const m = Math.max(0, Math.floor(age / 60));
  return m < 60 ? `${m}m` : `${Math.floor(m / 60)}h ${m % 60}m`;
}

// ---- Geometry helpers ----------------------------------------------------------------------------
// A raster on the domain grid drawn with the map's transform (affine about the map's centre).
function drawGeo(ctx: Ctx, mc: MapCtx, r: Raster) {
  const c = mc.view.center, d = 0.5;
  const A = mc.toScreen(c.lat, c.lon), B = mc.toScreen(c.lat, c.lon + d), C = mc.toScreen(c.lat + d, c.lon);
  const ex = [(B[0] - A[0]) / d, (B[1] - A[1]) / d], ey = [(C[0] - A[0]) / d, (C[1] - A[1]) / d];
  const a = ex[0] * r.dLon, b = ex[1] * r.dLon, cc = -ey[0] * r.dLat, dd = -ey[1] * r.dLat;
  const e = A[0] + ex[0] * (r.west - c.lon) + ey[0] * (r.north - c.lat), f = A[1] + ex[1] * (r.west - c.lon) + ey[1] * (r.north - c.lat);
  const px = Math.hypot(a, b);
  ctx.save();
  ctx.transform(a, b, cc, dd, e, f);
  ctx.imageSmoothingEnabled = px < 1.3;
  ctx.drawImage(r.canvas, 0, 0);
  ctx.restore();
}
function rasterValue(r: Raster, lat: number, lon: number): number {
  if (!r.values) return 0;
  const row = Math.floor((r.north - lat) / r.dLat), col = Math.floor((lon - r.west) / r.dLon);
  if (row < 0 || col < 0 || row >= r.rows || col >= r.cols) return 0;
  return r.values[row * r.cols + col];
}
function dirOf(mc: MapCtx, trueDeg: number): [number, number] {
  const a = mc.screenAngle(trueDeg);
  return [Math.cos(a), Math.sin(a)];
}
function inPoly(lat: number, lon: number, pts: { lat: number; lon: number }[]) {
  let inside = false;
  for (let i = 0, j = pts.length - 1; i < pts.length; j = i++) {
    const a = pts[i], b = pts[j];
    if (a.lat > lat !== b.lat > lat && lon < ((b.lon - a.lon) * (lat - a.lat)) / (b.lat - a.lat) + a.lon) inside = !inside;
  }
  return inside;
}

// ---- Product icons (the age boxes, legends, status icons) -----------------------------------------
export type IconKind = "irSat" | "nexrad" | "echoTops" | "cloudTops" | "lightning" | "cellMov" | "metar" | "city" | "sfc" | "frzLvl" | "winds" | "county" | "cyclone" | "icing" | "pirep" | "airep" | "turb";
export function drawIcon(ctx: Ctx, kind: IconKind, x: number, y: number, s = 16) {
  ctx.save();
  ctx.translate(x, y);
  ctx.scale(s / 16, s / 16);
  const fill = (c: string) => (ctx.fillStyle = c);
  switch (kind) {
    case "nexrad":
      fill("#59AE47"), ctx.fillRect(1, 3, 14, 11), ctx.fillRect(4, 1, 8, 14);
      fill("#FFDC2C"), ctx.fillRect(3, 4, 9, 8);
      fill("#F37329"), ctx.fillRect(5, 6, 5, 4);
      fill("#EF4426"), ctx.fillRect(7, 7, 2, 2);
      break;
    case "irSat":
    case "echoTops":
    case "cloudTops": {
      fill(kind === "echoTops" ? "#c8d0dc" : "#e8edf2");
      ctx.beginPath();
      ctx.arc(5, 10, 3.5, 0, Math.PI * 2), ctx.arc(9, 7.5, 4.5, 0, Math.PI * 2), ctx.arc(13, 10.5, 2.8, 0, Math.PI * 2);
      ctx.fill();
      ctx.fillRect(4, 10, 10, 3.2);
      if (kind === "cloudTops") fill("#8a96a8"), ctx.fillRect(2, 13, 13, 1.5);
      break;
    }
    case "lightning":
      ctx.strokeStyle = "#ffd000";
      ctx.lineWidth = 2;
      for (const [a, b] of [[4, 4], [11, 5], [6, 12]]) {
        ctx.beginPath(), ctx.moveTo(a - 3, b), ctx.lineTo(a + 3, b), ctx.moveTo(a, b - 3), ctx.lineTo(a, b + 3), ctx.stroke();
      }
      break;
    case "cellMov":
      fill("#f08020"), ctx.fillRect(1, 8, 7, 7);
      fill("#fff"), ctx.fillRect(2.5, 9.5, 4, 4);
      ctx.strokeStyle = "#f08020", ctx.lineWidth = 2;
      ctx.beginPath(), ctx.moveTo(7, 9), ctx.lineTo(14, 2), ctx.stroke();
      ctx.beginPath(), ctx.moveTo(15, 1), ctx.lineTo(9, 2.5), ctx.lineTo(13.5, 7), ctx.closePath(), ctx.fill();
      break;
    case "metar":
      fill("#c8f0f0"), ctx.fillRect(3, 2, 2.5, 13);
      fill("#98D8D8");
      ctx.beginPath(), ctx.moveTo(5, 2), ctx.lineTo(15, 2), ctx.lineTo(15, 5.5), ctx.lineTo(5, 5.5), ctx.fill();
      break;
    case "city":
      fill("#f0b020"), ctx.beginPath(), ctx.arc(6, 6, 4, 0, Math.PI * 2), ctx.fill();
      fill("#e0e0e0"), ctx.fillRect(8, 8, 3, 7), ctx.fillRect(11.5, 10, 3, 5);
      break;
    case "sfc":
      ctx.strokeStyle = "#3a6df0", ctx.lineWidth = 2.5;
      ctx.beginPath(), ctx.moveTo(2, 2), ctx.lineTo(8, 8), ctx.stroke();
      ctx.strokeStyle = "#f0b020";
      ctx.beginPath(), ctx.moveTo(8, 8), ctx.lineTo(14, 14), ctx.stroke();
      fill("#3a6df0"), ctx.beginPath(), ctx.moveTo(4, 4), ctx.lineTo(7, 2), ctx.lineTo(7, 5), ctx.fill();
      break;
    case "frzLvl":
      ctx.strokeStyle = "#c070e0", ctx.lineWidth = 1.6;
      for (let a = 0; a < 3; a++) {
        const t = (a * Math.PI) / 3;
        ctx.beginPath(), ctx.moveTo(8 - 6 * Math.cos(t), 8 - 6 * Math.sin(t)), ctx.lineTo(8 + 6 * Math.cos(t), 8 + 6 * Math.sin(t)), ctx.stroke();
      }
      ctx.beginPath(), ctx.arc(8, 8, 3, 0, Math.PI * 2), ctx.stroke();
      break;
    case "winds":
      ctx.strokeStyle = "#fff", ctx.lineWidth = 1.6, fill("#fff");
      ctx.beginPath(), ctx.arc(3, 13, 2, 0, Math.PI * 2), ctx.fill();
      ctx.beginPath(), ctx.moveTo(3, 13), ctx.lineTo(13, 3), ctx.lineTo(15, 7), ctx.moveTo(10.5, 5.5), ctx.lineTo(12.5, 9), ctx.stroke();
      break;
    case "county":
      fill("#f0d020"), ctx.beginPath(), ctx.arc(4.5, 5, 3.3, 0, Math.PI * 2), ctx.fill();
      fill("#f09020"), ctx.beginPath(), ctx.arc(11.5, 5, 3.3, 0, Math.PI * 2), ctx.fill();
      fill("#20b8f0"), ctx.beginPath(), ctx.arc(8, 11.5, 3.3, 0, Math.PI * 2), ctx.fill();
      break;
    case "cyclone":
      ctx.strokeStyle = "#f07020", ctx.lineWidth = 2.5;
      ctx.beginPath(), ctx.arc(8, 8, 4, 0.5, 4), ctx.stroke();
      ctx.beginPath(), ctx.arc(8, 8, 6.5, 3.6, 7), ctx.stroke();
      break;
    case "icing":
      fill("#c050d0");
      for (let i = 0; i < 4; i++) for (let j = 0; j < 4; j++) ctx.fillRect(1.5 + i * 4, 1.5 + j * 4, 1.8, 1.8);
      break;
    case "pirep":
      fill("#1a4fd0"), ctx.fillRect(1, 1, 9, 9);
      ctx.strokeStyle = "#fff", ctx.lineWidth = 1, ctx.strokeRect(1, 1, 9, 9);
      fill("#f0d020"), ctx.fillRect(6, 6, 9, 9);
      ctx.strokeRect(6, 6, 9, 9);
      break;
    case "airep":
      fill("#40c040"), ctx.fillRect(3, 3, 10, 10);
      ctx.strokeStyle = "#fff", ctx.lineWidth = 1.2, ctx.strokeRect(3, 3, 10, 10);
      break;
    case "turb":
      ctx.strokeStyle = "#f0d020", ctx.lineWidth = 1.8;
      ctx.beginPath(), ctx.moveTo(2, 14), ctx.lineTo(8, 2), ctx.lineTo(14, 14), ctx.moveTo(5, 14), ctx.lineTo(8, 8), ctx.lineTo(11, 14), ctx.stroke();
      break;
  }
  ctx.restore();
}

// ---- Map symbols ---------------------------------------------------------------------------------
function metarFlag(ctx: Ctx, x: number, y: number, col: string) {
  ctx.fillStyle = "#000";
  ctx.fillRect(x - 1.5, y - 16, 3.5, 16);
  ctx.fillStyle = "#e8e8e8";
  ctx.fillRect(x - 0.5, y - 15, 1.6, 15);
  ctx.beginPath();
  ctx.moveTo(x, y - 16);
  ctx.lineTo(x + 12, y - 16);
  ctx.lineTo(x + 4, y - 6);
  ctx.closePath();
  ctx.fillStyle = col;
  ctx.fill();
  ctx.strokeStyle = "#000";
  ctx.lineWidth = 1;
  ctx.stroke();
}
function windBarb(ctx: Ctx, mc: MapCtx, x: number, y: number, fromTrue: number, kt: number) {
  ctx.fillStyle = "#fff";
  ctx.strokeStyle = "#fff";
  ctx.lineWidth = 1.5;
  const k = Math.round(kt / 5) * 5;
  if (k < 5) {
    ctx.beginPath(), ctx.arc(x, y, 4, 0, Math.PI * 2), ctx.stroke();
    return;
  }
  ctx.beginPath(), ctx.arc(x, y, 2.5, 0, Math.PI * 2), ctx.fill();
  const [dx, dy] = dirOf(mc, fromTrue);
  const L = 24;
  const ex = x + dx * L, ey = y + dy * L;
  ctx.beginPath(), ctx.moveTo(x, y), ctx.lineTo(ex, ey), ctx.stroke();
  // Feathers on the clockwise side of the staff, from its outer end.
  const px = -dy, py = dx;
  let rem = k, at = 0;
  while (rem >= 50) {
    const bx = ex - dx * at, by = ey - dy * at;
    ctx.beginPath(), ctx.moveTo(bx, by), ctx.lineTo(bx + px * 9 - dx * 2, by + py * 9 - dy * 2), ctx.lineTo(bx - dx * 5, by - dy * 5), ctx.closePath(), ctx.fill();
    rem -= 50, at += 7;
  }
  while (rem >= 10) {
    const bx = ex - dx * at, by = ey - dy * at;
    ctx.beginPath(), ctx.moveTo(bx, by), ctx.lineTo(bx + px * 9 + dx * 3, by + py * 9 + dy * 3), ctx.stroke();
    rem -= 10, at += 4;
  }
  if (rem >= 5) {
    if (at === 0) at = 4;
    const bx = ex - dx * at, by = ey - dy * at;
    ctx.beginPath(), ctx.moveTo(bx, by), ctx.lineTo(bx + px * 5 + dx * 1.5, by + py * 5 + dy * 1.5), ctx.stroke();
  }
}
function cityIcon(ctx: Ctx, icon: City["icon"], x: number, y: number) {
  const cloud = (cx: number, cy: number, col = "#e8ecf0") => {
    ctx.fillStyle = col;
    ctx.beginPath();
    ctx.arc(cx - 6, cy + 1, 4.5, 0, Math.PI * 2), ctx.arc(cx, cy - 3, 6, 0, Math.PI * 2), ctx.arc(cx + 6, cy + 1, 4.5, 0, Math.PI * 2);
    ctx.fill();
    ctx.fillRect(cx - 6, cy + 1, 12, 4.5);
  };
  const sun = (cx: number, cy: number, r = 5) => {
    ctx.strokeStyle = "#f0b020";
    ctx.lineWidth = 1.5;
    for (let a = 0; a < 8; a++) {
      const t = (a * Math.PI) / 4;
      ctx.beginPath(), ctx.moveTo(cx + Math.cos(t) * (r + 2), cy + Math.sin(t) * (r + 2)), ctx.lineTo(cx + Math.cos(t) * (r + 5), cy + Math.sin(t) * (r + 5)), ctx.stroke();
    }
    ctx.fillStyle = "#f8c020";
    ctx.beginPath(), ctx.arc(cx, cy, r, 0, Math.PI * 2), ctx.fill();
  };
  switch (icon) {
    case "SUNNY":
      sun(x, y, 6);
      break;
    case "PARTLY":
      sun(x - 4, y - 4, 5);
      cloud(x + 3, y + 3);
      break;
    case "CLOUDY":
      cloud(x - 2, y - 2, "#b8c0c8"), cloud(x + 3, y + 2);
      break;
    case "RAIN":
    case "SNOW":
    case "TSTORM":
      cloud(x, y - 4, "#a8b0bc");
      if (icon === "TSTORM") {
        ctx.fillStyle = "#f8d020";
        ctx.beginPath(), ctx.moveTo(x + 1, y + 1), ctx.lineTo(x - 3, y + 8), ctx.lineTo(x, y + 8), ctx.lineTo(x - 2, y + 13), ctx.lineTo(x + 4, y + 6), ctx.lineTo(x + 1, y + 6), ctx.closePath(), ctx.fill();
      } else {
        ctx.fillStyle = icon === "RAIN" ? "#40a0ff" : "#fff";
        for (const [a, b] of [[-5, 4], [0, 7], [5, 4]]) ctx.fillRect(x + a - 1, y + b, 2, 3.5);
      }
      break;
    case "WINDY":
      ctx.strokeStyle = "#e8ecf0", ctx.lineWidth = 2;
      for (const b of [-4, 1, 6]) {
        ctx.beginPath(), ctx.moveTo(x - 9, y + b), ctx.quadraticCurveTo(x, y + b - 4, x + 8, y + b), ctx.stroke();
      }
      break;
    case "FOG":
    case "HAZE":
      ctx.strokeStyle = "#c8ccd0", ctx.lineWidth = 2;
      for (const b of [-5, 0, 5]) ctx.beginPath(), ctx.moveTo(x - 9, y + b), ctx.lineTo(x + 9, y + b), ctx.stroke();
      break;
  }
}
function countyIcon(ctx: Ctx, kind: "FLOOD" | "TSTORM" | "TORNADO", x: number, y: number, r = 9) {
  ctx.fillStyle = kind === "FLOOD" ? "#20b4ee" : kind === "TSTORM" ? "#f2d22a" : "#e83030";
  ctx.beginPath(), ctx.arc(x, y, r, 0, Math.PI * 2), ctx.fill();
  if (kind === "FLOOD") {
    ctx.strokeStyle = "#fff";
    ctx.lineWidth = 1.3;
    for (const b of [-3.5, 0, 3.5]) {
      ctx.beginPath();
      for (let i = -6; i <= 6; i++) {
        const xx = x + i, yy = y + b + Math.sin(i * 1.1) * 1.2;
        if (i === -6) ctx.moveTo(xx, yy);
        else ctx.lineTo(xx, yy);
      }
      ctx.stroke();
    }
  } else {
    ctx.fillStyle = "#606870";
    ctx.beginPath(), ctx.arc(x - 3, y - 1, 3.5, 0, Math.PI * 2), ctx.arc(x + 2, y - 3, 4, 0, Math.PI * 2), ctx.arc(x + 5, y, 3, 0, Math.PI * 2), ctx.fill();
    ctx.fillStyle = "#fff";
    ctx.beginPath(), ctx.moveTo(x, y + 1), ctx.lineTo(x - 2, y + 6), ctx.lineTo(x + 1, y + 5), ctx.lineTo(x, y + 8), ctx.lineTo(x + 3, y + 3), ctx.lineTo(x + 1, y + 3.5), ctx.closePath(), ctx.fill();
  }
}

// Fronts: a line with its symbols on the side it moves toward.
function drawFront(ctx: Ctx, mc: MapCtx, kind: "COLD" | "WARM" | "OCCL" | "TROUGH", pts: { lat: number; lon: number }[]) {
  const col = kind === "COLD" ? "#3a6df0" : kind === "WARM" ? "#e83a30" : kind === "OCCL" ? "#b048d0" : "#f0a030";
  const sp = pts.map((p) => mc.toScreen(p.lat, p.lon));
  ctx.save();
  ctx.strokeStyle = col;
  ctx.fillStyle = col;
  ctx.lineWidth = 2.5;
  if (kind === "TROUGH") ctx.setLineDash([9, 6]);
  ctx.beginPath();
  sp.forEach(([x, y], i) => (i ? ctx.lineTo(x, y) : ctx.moveTo(x, y)));
  ctx.stroke();
  ctx.setLineDash([]);
  if (kind !== "TROUGH") {
    let acc = 0, n = 0;
    for (let i = 1; i < sp.length; i++) {
      const [ax, ay] = sp[i - 1], [bx, by] = sp[i];
      // Side: the km-frame left normal of the line, on screen.
      const ka = toKm(pts[i - 1].lat, pts[i - 1].lon), kb = toKm(pts[i].lat, pts[i].lon);
      const kl = Math.hypot(kb[0] - ka[0], kb[1] - ka[1]) || 1;
      const nlat = (pts[i - 1].lat + pts[i].lat) / 2 + ((kb[0] - ka[0]) / kl) * 0.2, nlon = (pts[i - 1].lon + pts[i].lon) / 2 - ((kb[1] - ka[1]) / kl) * 0.2 / Math.cos(47 * Math.PI / 180);
      const ns = mc.toScreen(nlat, nlon);
      const L = Math.hypot(bx - ax, by - ay);
      if (L < 1) continue;
      const ux = (bx - ax) / L, uy = (by - ay) / L;
      let nx = -uy, ny = ux;
      const mx = (ax + bx) / 2, my = (ay + by) / 2;
      if ((ns[0] - mx) * nx + (ns[1] - my) * ny < 0) (nx = -nx), (ny = -ny);
      for (let d = (34 - acc % 34) % 34; d < L; d += 34) {
        const x = ax + ux * d, y = ay + uy * d;
        if (!mc.inside(x, y, 10)) continue;
        const tri = kind === "COLD" || (kind === "OCCL" && n % 2 === 0);
        ctx.beginPath();
        if (tri) {
          ctx.moveTo(x - ux * 6, y - uy * 6);
          ctx.lineTo(x + nx * 8, y + ny * 8);
          ctx.lineTo(x + ux * 6, y + uy * 6);
        } else {
          const a = Math.atan2(uy, ux);
          ctx.moveTo(x - ux * 6, y - uy * 6);
          ctx.arc(x, y, 6, a + Math.PI, a, (nx * -uy + ny * ux) < 0 ? false : true);
        }
        ctx.closePath();
        ctx.fill();
        n++;
      }
      acc += L;
    }
  }
  ctx.restore();
}

// ---- The painter ---------------------------------------------------------------------------------
export class WxPainter implements MapPainter {
  constructor(public p: WxProducts) {}

  private wxPage(mc: MapCtx) {
    return mc.view.owner === "MFD_WEATHER";
  }
  // Whether a layer shows on this map (its switch, the GPS, the declutter level, its Map Setup range).
  on(mc: MapCtx, layer: string): boolean {
    const L = mc.layers as any;
    let v = L[layer];
    // Navigation maps: Cell Movement rides on the NEXRAD softkey when the Map Settings' Weather group
    // has it On (PG p285); the PFD maps do not show it (Table 6-4).
    if (layer === "cellMov" && !this.wxPage(mc)) v = !mc.pfd && !!L.nexrad && setupOf(mc.sys.settings.mfdMap).on.wxCellMov !== false;
    if (v === false || v === null || v === undefined || v === "OFF") return false;
    // What the source has: Connext and FIS-B carry fewer products than SiriusXM.
    if (this.p.source === "CNXT" && !CNXT_LAYERS.has(layer)) return false;
    if (this.p.source !== "CNXT" && layer === "irSat") return false;
    if (this.p.source === "FISB" && !FISB_LAYERS.has(layer)) return false;
    if (this.wxPage(mc)) {
      // The page's own maximum range for the product (Weather Setup).
      const r = wdlRanges(mc.sys as any)[layer];
      return !r || mc.showAt(r);
    }
    const gps = mc.sys.sensors.gps;
    if (!gps.valid && !gps.dr) return false;
    if (mc.declutter >= 3 && (layer === "nexrad" || layer === "lightning" || layer === "metar" || layer === "tfr")) return false;
    const key = SETUP_KEY[layer];
    if (key) {
      const su = setupOf(mc.sys.settings.mfdMap);
      if (su.on[key] === false) return false;
      const r = su.range[key];
      if (r && !mc.showAt(r)) return false;
    }
    return true;
  }
  region(): "US" | "CNDA" {
    return setupOf(this.p.sys.settings.mfdMap).nexradRegion;
  }
  // A latitude band of the weather domain shaded as no radar coverage (the region not selected).
  private bands = new Map<string, Raster>();
  private band(north: number, south: number, west: number): Raster {
    const k = `${north}/${south}/${west}`;
    let r = this.bands.get(k);
    if (!r) {
      const cv = document.createElement("canvas");
      cv.width = cv.height = 1;
      const x = cv.getContext("2d")!;
      x.fillStyle = NO_COVERAGE;
      x.fillRect(0, 0, 1, 1);
      r = { canvas: cv, north, west, dLat: north - south, dLon: DOM.E - west, rows: 1, cols: 1 };
      this.bands.set(k, r);
    }
    return r;
  }

  draw(ctx: Ctx, mc: MapCtx, phase: "under" | "over" | "top") {
    if (phase === "top") return;
    const cnxt = this.p.source === "CNXT" ? this.p.cnxt : null;
    if (!cnxt) return this.drawPhase(ctx, mc, phase);
    // Connext: only inside the area requested, and its white boundary over the precipitation.
    if (!cnxt.areasDelivered().length) return;
    ctx.save();
    cnxt.pathOn(ctx, mc);
    ctx.clip("nonzero");
    this.drawPhase(ctx, mc, phase);
    ctx.restore();
    // The request's boundary: always on the WDL page, with PRECIP on the other maps.
    if (phase === "over" && ((mc.view as any).owner === "MFD_WEATHER" || this.on(mc, "nexrad"))) cnxt.drawBoundary(ctx, mc);
  }
  private drawPhase(ctx: Ctx, mc: MapCtx, phase: "under" | "over" | "top") {
    const p = this.p;
    if (phase === "under") {
      if (this.on(mc, "irSat")) {
        const r = p.irSat();
        if (r) drawGeo(ctx, mc, r);
      }
      if (this.on(mc, "nexrad")) {
        // Connext precipitation is the US composite with Canada's base reflectivity beside it.
        // SiriusXM shows the NEXRAD Region selected (Weather Setup); the other region is shaded as
        // having no radar coverage (PG p269-270).
        const cnxt = p.source === "CNXT";
        const region = this.region();
        if (cnxt || region === "US") {
          const us = p.nexrad("US");
          if (us) drawGeo(ctx, mc, us);
        } else if (p.current("nexrad") !== null) drawGeo(ctx, mc, this.band(49, DOM.S, -126));
        if (cnxt || region === "CNDA") {
          const cn = p.nexrad("CN");
          if (cn) drawGeo(ctx, mc, cn);
        } else if (p.current("nexradCN") !== null) drawGeo(ctx, mc, this.band(DOM.N, 49, DOM.W));
      }
      if (this.on(mc, "echoTops")) {
        const r = p.echoTops();
        if (r) drawGeo(ctx, mc, r);
      } else if (this.on(mc, "cloudTops")) {
        const r = p.cloudTops();
        if (r) drawGeo(ctx, mc, r);
      }
      const ic = (mc.layers as any).icing;
      if (ic !== null && ic !== undefined && this.on(mc, "icing")) {
        const r = p.icing(ic);
        if (r) {
          drawGeo(ctx, mc, r);
          this.sldDots(ctx, mc, r);
        }
      }
      const tb = (mc.layers as any).turb;
      if (tb !== null && tb !== undefined && this.on(mc, "turb")) {
        const r = p.turbulence(tb);
        if (r) drawGeo(ctx, mc, r);
      }
      return;
    }
    if (phase !== "over") return;
    const L = mc.layers;
    if (L.frzLvl && this.on(mc, "frzLvl")) this.drawFrz(ctx, mc);
    if (this.on(mc, "sfc")) this.drawSfc(ctx, mc, ({ CURRENT: 0, "12 HR": 12, "24 HR": 24, "36 HR": 36, "48 HR": 48 } as Record<string, number>)[L.sfc] ?? 0);
    if (this.on(mc, "sigAir")) this.drawSigAir(ctx, mc);
    if (this.on(mc, "tfr")) this.drawTfr(ctx, mc);
    if (L.county && this.on(mc, "county")) this.drawCounty(ctx, mc);
    if (L.winds !== null && L.winds !== undefined && this.on(mc, "winds")) this.drawWinds(ctx, mc, L.winds);
    if (this.on(mc, "pireps") || this.on(mc, "aireps")) this.drawPireps(ctx, mc);
    if (this.on(mc, "cellMov")) this.drawCells(ctx, mc);
    if (this.on(mc, "lightning")) this.drawLightning(ctx, mc);
    if (this.on(mc, "metar")) this.drawMetars(ctx, mc);
  }

  private sldDots(ctx: Ctx, mc: MapCtx, r: Raster) {
    if (!r.values) return;
    const c = mc.toLatLon(mc.cx, mc.cy);
    const span = mc.radiusNm / 60 + 0.5;
    ctx.fillStyle = "#e050e0";
    for (let row = 0; row < r.rows; row++) {
      const lat = r.north - (row + 0.5) * r.dLat;
      if (Math.abs(lat - c.lat) > span) continue;
      for (let col = 0; col < r.cols; col++) {
        if (!(r.values[row * r.cols + col] & 8)) continue;
        const lon = r.west + (col + 0.5) * r.dLon;
        const [x, y] = mc.toScreen(lat, lon);
        if (!mc.inside(x, y, 20)) continue;
        const cell = r.dLat * 60 * mc.ppn;
        const step = Math.max(4, cell / 4);
        for (let a = -cell / 2 + step / 2; a < cell / 2; a += step) for (let b = -cell / 2 + step / 2; b < cell / 2; b += step) ctx.fillRect(x + a - 1, y + b - 1, 2, 2);
      }
    }
  }

  private drawMetars(ctx: Ctx, mc: MapCtx) {
    for (const reg of ["US", "CN"] as const) {
      const list = this.p.metarsShown(reg);
      if (!list) continue;
      for (const r of list) {
        const [x, y] = mc.toScreen(r.lat, r.lon);
        if (!mc.inside(x, y, 12)) continue;
        metarFlag(ctx, x, y, CAT_COL[r.cat] ?? CAT_COL.UNK);
      }
    }
  }
  private drawLightning(ctx: Ctx, mc: MapCtx) {
    const list = this.p.lightning();
    if (!list) return;
    ctx.strokeStyle = "#ffd800";
    ctx.lineWidth = 2;
    ctx.beginPath();
    for (const s of list) {
      const [x, y] = mc.toScreen(s.lat, s.lon);
      if (!mc.inside(x, y, 6)) continue;
      ctx.moveTo(x - 4, y), ctx.lineTo(x + 4, y), ctx.moveTo(x, y - 4), ctx.lineTo(x, y + 4);
    }
    ctx.stroke();
  }
  private drawCells(ctx: Ctx, mc: MapCtx) {
    const list = this.p.cellMov();
    if (!list) return;
    for (const c of list) {
      const [x, y] = mc.toScreen(c.lat, c.lon);
      if (!mc.inside(x, y, 30)) continue;
      const [dx, dy] = dirOf(mc, c.dirTrue);
      const len = 10 + c.kt * 0.5;
      ctx.strokeStyle = "#f08020";
      ctx.fillStyle = "#f08020";
      ctx.lineWidth = 2.5;
      const sx = x + dx * 5, sy = y + dy * 5, ex = x + dx * (5 + len), ey = y + dy * (5 + len);
      ctx.beginPath(), ctx.moveTo(sx, sy), ctx.lineTo(ex - dx * 4, ey - dy * 4), ctx.stroke();
      ctx.beginPath(), ctx.moveTo(ex, ey), ctx.lineTo(ex - dx * 7 - dy * 4, ey - dy * 7 + dx * 4), ctx.lineTo(ex - dx * 7 + dy * 4, ey - dy * 7 - dx * 4), ctx.closePath(), ctx.fill();
      ctx.fillRect(x - 5, y - 5, 10, 10);
      ctx.fillStyle = "#fff";
      ctx.fillRect(x - 3, y - 3, 6, 6);
    }
  }
  private drawSigAir(ctx: Ctx, mc: MapCtx) {
    const list = this.p.sigAir();
    if (!list) return;
    ctx.save();
    for (const s of list) {
      ctx.strokeStyle = SIG_COL[s.kind];
      ctx.setLineDash(SIG_DASH[s.kind]);
      ctx.lineWidth = 2;
      ctx.beginPath();
      s.pts.forEach((p, i) => {
        const [x, y] = mc.toScreen(p.lat, p.lon);
        if (i) ctx.lineTo(x, y);
        else ctx.moveTo(x, y);
      });
      ctx.closePath();
      ctx.stroke();
      if (s.kind === "CONV") {
        const c = s.pts.reduce((a, p) => ({ lat: a.lat + p.lat / s.pts.length, lon: a.lon + p.lon / s.pts.length }), { lat: 0, lon: 0 });
        const [x, y] = mc.toScreen(c.lat, c.lon);
        ctx.setLineDash([]);
        font(ctx, 13, 600);
        const t = s.id.replace("CONV-", "");
        const w = ctx.measureText(t).width + 8;
        roundRect(ctx, x - w / 2, y - 8, w, 16, 2, "#000");
        text(ctx, t, x, y + 1, COL.cyan, 13, "center", 600);
      }
    }
    ctx.restore();
  }
  private drawTfr(ctx: Ctx, mc: MapCtx) {
    const list = this.p.tfrs();
    if (!list) return;
    const now = this.p.now();
    for (const t of list) {
      if (now > t.end) continue;
      const [x, y] = mc.toScreen(t.lat, t.lon);
      for (const ring of t.rings) {
        const r = ring.nm * mc.ppn;
        if (r < 2) continue;
        ctx.beginPath();
        ctx.arc(x, y, r, 0, Math.PI * 2);
        ctx.strokeStyle = now >= t.start ? "#f2b324" : "#c8a040";
        ctx.lineWidth = 3;
        ctx.stroke();
      }
    }
  }
  private drawCounty(ctx: Ctx, mc: MapCtx) {
    const list = this.p.counties();
    if (!list) return;
    for (const c of list) {
      const [x, y] = mc.toScreen(c.lat, c.lon);
      if (!mc.inside(x, y, 30)) continue;
      // A small cluster over the county where the scale allows.
      const off = 9 * mc.ppn / 1.852;
      const spots: [number, number][] = off > 16 ? [[0, 0], [off, -off * 0.6], [-off, off * 0.5], [off * 0.3, off]] : [[0, 0]];
      for (const [a, b] of spots) countyIcon(ctx, c.kind, x + a, y + b);
    }
  }
  private drawWinds(ctx: Ctx, mc: MapCtx, ft: number) {
    if (this.p.current("winds") === null) return;
    const now = this.p.now();
    const px = 60 * mc.ppn; // pixels per degree of latitude
    const step = [0.25, 0.5, 1, 2, 4, 8].find((s) => s * px >= 62) ?? 8;
    const c = mc.view.center;
    const span = mc.radiusNm / 60 + step;
    for (let lat = Math.floor((c.lat - span) / step) * step; lat <= c.lat + span; lat += step) {
      const lspan = span / Math.cos((lat * Math.PI) / 180);
      const lstep = step * 1.5;
      for (let lon = Math.floor((c.lon - lspan) / lstep) * lstep; lon <= c.lon + lspan; lon += lstep) {
        const [x, y] = mc.toScreen(lat, lon);
        if (!mc.inside(x, y, -6)) continue;
        const w = this.p.model.windAt(lat, lon, ft, now);
        windBarb(ctx, mc, x, y, w.fromTrue, w.kt);
      }
    }
  }
  private drawFrz(ctx: Ctx, mc: MapCtx) {
    const lv = this.p.frzLvl();
    if (!lv) return;
    ctx.save();
    for (const l of lv) {
      ctx.strokeStyle = FRZ_COL[l.level] ?? "#fff";
      ctx.lineWidth = 1.6;
      ctx.beginPath();
      let label: [number, number] | null = null, bestD = Infinity;
      for (const s of l.segs) {
        const [ax, ay] = mc.toScreen(s[0], s[1]), [bx, by] = mc.toScreen(s[2], s[3]);
        ctx.moveTo(ax, ay);
        ctx.lineTo(bx, by);
        const d = Math.hypot(ax - (mc.rect.x + mc.rect.w * 0.3), ay - (mc.rect.y + mc.rect.h * 0.6));
        if (mc.inside(ax, ay, -40) && d < bestD) (bestD = d), (label = [ax, ay]);
      }
      ctx.stroke();
      if (label) {
        font(ctx, 13, 600);
        ctx.lineWidth = 3;
        ctx.strokeStyle = "#000";
        ctx.strokeText(`${l.level}ft`, label[0] + 2, label[1]);
        text(ctx, `${l.level}ft`, label[0] + 2, label[1], "#fff", 13, "left", 600);
      }
    }
    ctx.restore();
  }
  private drawSfc(ctx: Ctx, mc: MapCtx, hours: number) {
    const s: Sfc | null = this.p.sfc(hours);
    if (s) {
      for (const f of s.fronts) drawFront(ctx, mc, f.kind, f.pts);
      for (const c of s.centers) {
        const [x, y] = mc.toScreen(c.lat, c.lon);
        if (!mc.inside(x, y, 20)) continue;
        font(ctx, 26, 700);
        ctx.lineWidth = 3;
        ctx.strokeStyle = "#000";
        ctx.textAlign = "center";
        ctx.strokeText(c.kind, x, y);
        text(ctx, c.kind, x, y, c.kind === "H" ? "#3a7df0" : "#f04030", 26, "center", 700);
      }
    }
    const cities = this.p.cities(hours);
    if (cities)
      for (const c of cities) {
        const [x, y] = mc.toScreen(c.lat, c.lon);
        if (mc.inside(x, y, 10)) cityIcon(ctx, c.icon, x, y);
      }
  }
  private drawPireps(ctx: Ctx, mc: MapCtx) {
    const list = this.p.pireps();
    if (!list) return;
    const showP = this.on(mc, "pireps"), showA = this.on(mc, "aireps");
    for (const r of list) {
      if (r.airep ? !showA : !showP) continue;
      const [x, y] = mc.toScreen(r.lat, r.lon);
      if (!mc.inside(x, y, 8)) continue;
      ctx.fillStyle = r.airep ? "#40c040" : r.urgent ? "#f0d020" : "#1a4fd0";
      ctx.fillRect(x - 4.5, y - 4.5, 9, 9);
      ctx.strokeStyle = r.airep ? "#fff" : "#c8d0e0";
      ctx.lineWidth = 1;
      ctx.strokeRect(x - 4.5, y - 4.5, 9, 9);
    }
  }

  // ---- What the pointer reads -------------------------------------------------------------------
  pointer(mc: MapCtx, x: number, y: number): PointerHit | null {
    let best: PointerHit | null = null;
    const consider = (h: PointerHit) => {
      if (!best || h.distPx < best.distPx) best = h;
    };
    const near = (lat: number, lon: number, r = 9) => {
      const [sx, sy] = mc.toScreen(lat, lon);
      const d = Math.hypot(sx - x, sy - y);
      return d <= r ? d : -1;
    };
    const ll = mc.toLatLon(x, y);
    if (this.on(mc, "metar"))
      for (const reg of ["US", "CN"] as const)
        for (const r of this.p.metarsShown(reg) ?? []) {
          const [sx, sy] = mc.toScreen(r.lat, r.lon);
          // The whole flag answers: its foot, its pennant and the top of its pole.
          const d0 = Math.min(Math.hypot(sx - x, sy - y), Math.hypot(sx + 5 - x, sy - 11 - y), Math.hypot(sx - x, sy - 16 - y), Math.hypot(sx + 9 - x, sy - 15 - y));
          // On the weather page the flag wins over the airport under it.
          const d = this.wxPage(mc) ? d0 * 0.4 - 1 : d0 + 0.5;
          if (d0 <= 11) consider({ lines: wrap(r.raw, 30), distPx: d, kind: "metar", ident: r.ident, enter: () => openMetar(r) });
        }
    if (this.on(mc, "cellMov"))
      for (const c of this.p.cellMov() ?? []) {
        const d = near(c.lat, c.lon);
        if (d >= 0) consider({ lines: [`SCIT (PATH ${pad3(Math.round((c.dirTrue - mc.sys.sensors.gps.magVar + 360) % 360) || 360)}° AT ${c.kt}KT)`, `TOP: ${c.top}FT`], distPx: d, kind: "cell" });
      }
    if (this.on(mc, "pireps") || this.on(mc, "aireps"))
      for (const r of this.p.pireps() ?? []) {
        const d = near(r.lat, r.lon, 8);
        if (d >= 0) consider({ lines: [r.summary], distPx: d, kind: "pirep", enter: () => openPirep(r, this.p.now()) });
      }
    if ((mc.layers as any).county && this.on(mc, "county"))
      for (const c of this.p.counties() ?? []) {
        const d = near(c.lat, c.lon, 12);
        if (d >= 0) consider({ lines: [`COUNTY WARN: ${c.name}`, c.kind === "FLOOD" ? "FLOODING" : c.kind === "TSTORM" ? "SEVERE THUNDERSTORM" : "TORNADO"], distPx: d, kind: "county" });
      }
    if (this.on(mc, "tfr"))
      for (const t of this.p.tfrs() ?? []) {
        const [sx, sy] = mc.toScreen(t.lat, t.lon);
        const outer = t.rings[t.rings.length - 1].nm * mc.ppn;
        const d = Math.hypot(sx - x, sy - y);
        if (d <= outer + 5) consider({ lines: t.summary ?? [], distPx: Math.abs(d - outer) < 6 ? 6 : 12, kind: "tfr", enter: () => openTfr(t) });
      }
    if (this.on(mc, "sigAir"))
      for (const s of this.p.sigAir() ?? [])
        if (inPoly(ll.lat, ll.lon, s.pts)) consider({ lines: [s.kind === "CONV" ? "SIGMET" : s.label], distPx: s.kind === "CONV" ? 11.5 : 12, kind: "sigmet", enter: () => openSig(s) });
    if (this.on(mc, "echoTops")) {
      const r = this.p.echoTops();
      const v = r ? rasterValue(r, ll.lat, ll.lon) : 0;
      if (v) consider({ lines: [`ECHO TOP: ${v * 100}FT`], distPx: 12.5, kind: "echotop" });
    } else if (this.on(mc, "cloudTops")) {
      const r = this.p.cloudTops();
      const v = r ? rasterValue(r, ll.lat, ll.lon) : 0;
      if (v) consider({ lines: [`CLOUD TOP: ${v * 100}FT`], distPx: 12.5, kind: "cloudtop" });
    }
    // IR satellite: the cloud-top temperature band under the pointer, °F (Figure 6-30).
    if (this.on(mc, "irSat")) {
      const r = this.p.irSat();
      const v = r ? rasterValue(r, ll.lat, ll.lon) : 0;
      if (v) {
        const f = Math.round((v * 9) / 5 + 32);
        const lo = Math.floor((f - 1) / 15) * 15 - 7, hi = lo + 30;
        consider({ lines: [`IR SAT TEMPERATURE RANGE: ${lo}°F to ${hi}°F`], distPx: 12.6, kind: "irsat" });
      }
    }
    const L = mc.layers as any;
    if (L.icing !== null && L.icing !== undefined && this.on(mc, "icing")) {
      const r = this.p.icing(L.icing);
      const v = r ? rasterValue(r, ll.lat, ll.lon) : 0;
      if (v) consider({ lines: [`ICING: ${["", "LIGHT", "MODERATE", "SEVERE", "EXTREME"][v & 7]}${v & 8 ? " SLD" : ""}`, `${L.icing}FT`], distPx: 12.5, kind: "icing" });
    }
    if (L.turb !== null && L.turb !== undefined && this.on(mc, "turb")) {
      const r = this.p.turbulence(L.turb);
      const v = r ? rasterValue(r, ll.lat, ll.lon) : 0;
      if (v) consider({ lines: [`TURBULENCE: ${["", "LIGHT", "MODERATE", "SEVERE", "EXTREME"][v]}`, `${L.turb}FT`], distPx: 12.5, kind: "turb" });
    }
    if (this.on(mc, "sfc")) {
      const hours = { CURRENT: 0, "12 HR": 12, "24 HR": 24, "36 HR": 36, "48 HR": 48 }[L.sfc as string] ?? 0;
      for (const c of this.p.cities(hours) ?? []) {
        const d = near(c.lat, c.lon, 12);
        if (d >= 0) consider({ lines: [c.name.toUpperCase(), `${cityWord(c.icon)}`, `HIGH ${c.hi}°F LOW ${c.lo}°F`], distPx: d, kind: "city" });
      }
    }
    return best;
  }

  // ---- Age boxes ---------------------------------------------------------------------------------
  ageBoxes(ctx: Ctx, mc: MapCtx, right: number, top: number): number {
    const L = mc.layers as any;
    const p = this.p;
    const wxPage = this.wxPage(mc);
    const gpsOk = mc.sys.sensors.gps.valid || mc.sys.sensors.gps.dr;
    if (!wxPage && !gpsOk) return top;
    const w = mc.pfd ? 86 : 100;
    const x = right - w;
    let y = top;
    const cnxtSrc = p.source === "CNXT";
    const row = (key: string, label: string, yy: number, icon?: IconKind | null, extraRight?: string) => {
      const st = p.state(key);
      const t = ageText(st.age, st.expired);
      const expiry = cnxtSrc ? cnxtExpiry(key) : SCHED[key].expiry;
      const amber = st.age !== null && !st.expired && st.age >= expiry / 2;
      if (icon) drawIcon(ctx, icon, x + 3, yy - 8, 16);
      if (label) text(ctx, label, icon ? x + 24 : x + 5, yy + 1, "#fff", 12, "left", 600);
      text(ctx, t, right - 5, yy + 1, amber ? AMBER : "#fff", 12, "right", 600);
      void extraRight;
    };
    const box = (lines: number) => {
      const h = lines * 15 + 6;
      roundRect(ctx, x, y, w, h, 3, "#000", "#8a9098", 1);
      const r = y + 10.5;
      y += h + 2;
      return r;
    };
    const cn = this.region() === "CNDA";
    if (!wxPage) {
      // The provider's name heads the stack on the nav maps (and the PFD's WX LGND box).
      const h = 18;
      roundRect(ctx, x, y, w, h, 3, "#000", "#8a9098", 1);
      text(ctx, cnxtSrc ? "Connext" : p.source === "FISB" ? "FIS-B" : "SiriusXM", x + 5, y + h / 2 + 1, "#fff", 12, "left", 600);
      y += h + 2;
    }
    const on = (k: string) => this.on(mc, k);
    if (cnxtSrc) {
      if (on("irSat")) row("irSat", "", box(1), "irSat");
      if (on("nexrad")) row("nexrad", "", box(1), "nexrad");
      if (on("lightning")) row("lightning", "", box(1), "lightning");
      if (on("sigAir")) {
        const r = box(2);
        row("sigmet", "SIGM", r, null);
        row("airmet", "AIRM", r + 15, null);
      }
      if (on("metar")) row("metar", "", box(1), "metar");
      if (L.winds !== null && L.winds !== undefined && on("winds")) {
        const r = box(2);
        row("winds", "", r, "winds");
        text(ctx, L.winds === 0 ? "SFC" : `${L.winds}FT`, right - 5, r + 16, COL.cyan, 12, "right", 600);
      }
      if (on("pireps")) row("pirep", "", box(1), "pirep");
      if (!wxPage && !mc.pfd && on("tfr")) row("tfr", "TFR", box(1), null);
      return y;
    }
    // NEXRAD: the region selected, tagged US or CN (PG p270, Figure 6-4).
    if (on("nexrad")) row(cn ? "nexradCN" : "nexrad", cn ? "CN" : "US", box(1), "nexrad");
    if (on("echoTops")) row("echoTops", "", box(1), "echoTops");
    else if (on("cloudTops")) row("cloudTops", "", box(1), "cloudTops");
    if (on("lightning")) row("lightning", "", box(1), "lightning");
    if (on("cellMov")) row("cellMov", "", box(1), "cellMov");
    if (on("sigAir")) {
      const r = box(2);
      row("sigmet", "SIGM", r, null);
      row("airmet", "AIRM", r + 15, null);
    }
    if (on("metar")) {
      const r = box(2);
      row("metar", "US", r, "metar");
      row("metarCN", "CN", r + 15, null);
    }
    if (on("sfc")) {
      const r = box(3);
      row("sfc", "", r, "sfc");
      row("city", "", r + 15, "city");
      text(ctx, L.sfc === "CURRENT" ? "CURRENT" : L.sfc, right - 5, r + 31, COL.cyan, 12, "right", 600);
    }
    if (L.frzLvl && on("frzLvl")) row("frzLvl", "", box(1), "frzLvl");
    if (L.winds !== null && L.winds !== undefined && on("winds")) {
      const r = box(3);
      row("winds", "US", r, "winds");
      row("windsCN", "CN", r + 15, null);
      text(ctx, L.winds === 0 ? "SFC" : `${L.winds}FT`, right - 5, r + 31, COL.cyan, 12, "right", 600);
    }
    if (L.county && on("county")) row("county", "", box(1), "county");
    if (L.cyclone && on("cyclone")) row("cyclone", "", box(1), "cyclone");
    if (L.icing !== null && L.icing !== undefined && on("icing")) {
      const r = box(2);
      row("icing", "", r, "icing");
      text(ctx, `${L.icing}FT`, right - 5, r + 16, COL.cyan, 12, "right", 600);
    }
    if (L.turb !== null && L.turb !== undefined && on("turb")) {
      const r = box(2);
      row("turb", "", r, "turb");
      text(ctx, `${L.turb}FT`, right - 5, r + 16, COL.cyan, 12, "right", 600);
    }
    if (on("aireps")) row("airep", "", box(1), "airep");
    if (on("pireps")) row("pirep", "", box(1), "pirep");
    // The nav map lists the TFR data's age too; the weather page shows only "TFR N/A" (drawn by the page).
    if (!wxPage && !mc.pfd && on("tfr")) {
      const r = box(1);
      row("tfr", "TFR", r, null);
    }
    return y;
  }

  // ---- The overlay status icons (nav map strip) ----------------------------------------------------
  statusIcon(ctx: Ctx, mc: MapCtx, right: number, bottom: number): number {
    if (this.wxPage(mc)) return 0;
    const L = mc.layers;
    // Crossed out without a valid GPS position, dead reckoning included (CRG p109).
    const gpsOk = mc.sys.sensors.gps.valid;
    const icons: [IconKind, boolean][] = [];
    if (L.nexrad) icons.push(["nexrad", !gpsOk || this.p.current("nexrad") === null]);
    if (L.lightning) icons.push(["lightning", !gpsOk || this.p.current("lightning") === null]);
    if (L.metar) icons.push(["metar", !gpsOk || this.p.current("metar") === null]);
    let x = right;
    for (const [k, crossed] of icons) {
      const s = 22;
      x -= s;
      roundRect(ctx, x, bottom - s, s, s, 2, "#000", "#8a9098", 1);
      drawIcon(ctx, k, x + 3, bottom - s + 3, 16);
      if (crossed) {
        ctx.strokeStyle = "#fff";
        ctx.lineWidth = 2;
        ctx.beginPath(), ctx.moveTo(x + 3, bottom - s + 3), ctx.lineTo(x + s - 3, bottom - 3), ctx.moveTo(x + s - 3, bottom - s + 3), ctx.lineTo(x + 3, bottom - 3), ctx.stroke();
      }
      x -= 3;
    }
    return right - x;
  }
}

function cityWord(i: City["icon"]) {
  return { SUNNY: "SUNNY", PARTLY: "PARTLY SUNNY", CLOUDY: "CLOUDY", RAIN: "RAINY", TSTORM: "T-STORMS", SNOW: "SNOW", WINDY: "WINDY", FOG: "FOGGY", HAZE: "HAZE" }[i];
}

export function wrap(s: string, n: number): string[] {
  const out: string[] = [];
  for (const para of s.split("\n")) {
    let line = "";
    for (const w of para.split(" ")) {
      if ((line + " " + w).trim().length > n && line) {
        out.push(line);
        line = w;
      } else line = (line + " " + w).trim();
    }
    out.push(line);
  }
  return out;
}

// Set by the weather module: shows the WPT - Weather Information page for an airport.
export const wxHooks: { openAirportWx?: (ident: string) => boolean } = {};
// ENT on a METAR flag: the airport's Weather Information page with its METAR and TAF (PG p289);
// a station that is not an airport of the database gets its METAR in the Information window.
function openMetar(r: Report) {
  if (wxHooks.openAirportWx?.(r.ident)) return;
  wxInfo.open([{ title: "METAR", lines: wrap(r.raw, 26), color: "#fff" }]);
}
function openPirep(r: Pirep, now: number) {
  const age = Math.max(0, Math.round((now - r.time) / 60));
  const lat = Math.abs(r.lat), lon = Math.abs(r.lon);
  const dm = (v: number, w: number) => `${String(Math.floor(v)).padStart(w, "0")}°${((v % 1) * 60).toFixed(2).padStart(5, "0")}'`;
  wxInfo.open([
    { title: "Location", lines: [`N  ${dm(lat, 2)}`, `W${dm(lon, 3)}`], fixed: true },
    { title: "Age", lines: [`${Math.floor(age / 60)}+${String(age % 60).padStart(2, "0")}`], fixed: true },
    { title: r.airep ? "AIREPS" : "PIREPS", lines: [...r.decoded, "", `ORIGINAL ${r.airep ? "AIREP" : "PIREP"} TEXT:`, ...r.raw.split("/").map((p, i) => (i ? "/" + p : p)).flatMap((l) => wrap(l, 26))] },
  ], 'Press the "ENT" key to return to the base page');
}
function openTfr(t: Tfr) {
  // ENT on a TFR: the pop-up first, then its full text (PG p302-303).
  wxInfo.pick(["Review Airspaces"], () => wxInfo.open([{ title: "TFR", lines: t.text.split("\n").flatMap((l) => wrap(l, 30)) }]));
}
function openSig(s: SigAir) {
  wxInfo.open([{ title: "SIGMET / AIRMET", lines: s.text.split("\n").flatMap((l) => wrap(l, 22)), color: COL.cyan }]);
}

// ---- Legends -------------------------------------------------------------------------------------
// One section per active product; returns its height. Drawn into the Weather Legend window.
export function legendSections(L: any, region: "US" | "CNDA", source: "XM" | "FISB" | "CNXT" = "XM"): { title: string; h: number; draw: (ctx: Ctx, x: number, y: number, w: number) => void }[] {
  const out: { title: string; h: number; draw: (ctx: Ctx, x: number, y: number, w: number) => void }[] = [];
  const head = (ctx: Ctx, t: string, x: number, y: number, w: number) => {
    ctx.fillStyle = "#c8ccd0";
    ctx.fillRect(x + 10, y + 2, w - 20, 1);
    text(ctx, t, x + w / 2, y + 14, "#fff", 14, "center", 500);
  };
  const rowsSection = (title: string, rows: [string, (ctx: Ctx, x: number, y: number) => void][]) =>
    out.push({
      title,
      h: 30 + rows.length * 26,
      draw: (ctx, x, y, w) => {
        head(ctx, title, x, y, w);
        rows.forEach(([label, sample], i) => {
          const yy = y + 40 + i * 26;
          text(ctx, label, x + 10, yy, "#fff", 14, "left", 500);
          sample(ctx, x + w - 70, yy);
        });
      },
    });
  if (L.nexrad) {
    out.push({
      title: source === "CNXT" ? "Precipitation" : "NEXRAD",
      h: 30 + 20 + 7 * 24 + 36 + (source === "CNXT" ? 30 : 0),
      draw: (ctx, x, y, w) => {
        head(ctx, source === "CNXT" ? "Precipitation" : "NEXRAD", x, y, w);
        const cw = (w - 70) / 3;
        ["Rain", "Mixed", "Snow"].forEach((t, i) => text(ctx, t, x + 60 + cw * i + cw / 2, y + 36, "#fff", 13, "center"));
        text(ctx, "DBZ", x + 8, y + 36, "#fff", 13, "left");
        [NEX_RAIN, NEX_MIX, NEX_SNOW].forEach((pal, i) => pal.forEach((c, j) => {
          ctx.fillStyle = c;
          ctx.fillRect(x + 60 + cw * i + 3, y + 48 + j * 24, cw - 6, 24);
        }));
        [">55", ">50", ">45", ">40", ">30", ">20", ">10"].forEach((t, j) => text(ctx, t, x + 10, y + 60 + j * 24, "#fff", 13, "left"));
        const yy = y + 48 + 7 * 24 + 18;
        text(ctx, "No Coverage", x + 10, yy, "#fff", 13, "left");
        ctx.fillStyle = NO_COVERAGE;
        ctx.fillRect(x + w - 70, yy - 9, 58, 18);
        void region;
        if (source === "CNXT") {
          // The request's boundary (Figure 6-20).
          text(ctx, "Coverage Boundary", x + 10, yy + 30, "#fff", 13, "left");
          ctx.save();
          ctx.strokeStyle = "#fff";
          ctx.lineWidth = 3;
          ctx.setLineDash([4, 3]);
          ctx.strokeRect(x + w - 68, yy + 24, 54, 12);
          ctx.restore();
        }
      },
    });
  }
  // IR satellite: cold (bright) to warm (dark) cloud tops (Figure 6-31).
  if (L.irSat && source === "CNXT")
    out.push({
      title: "IR Satellite",
      h: 30 + 140,
      draw: (ctx, x, y, w) => {
        head(ctx, "IR Satellite", x, y, w);
        const bx = x + w - 90, by = y + 30;
        for (let i = 0; i < 16; i++) {
          const g = Math.round(250 - i * 11);
          ctx.fillStyle = `rgb(${g},${g},${g})`;
          ctx.fillRect(bx, by + i * 8, 70, 8);
        }
        text(ctx, "-150°F", x + 10, by + 6, "#fff", 13, "left");
        text(ctx, "32°F", x + 10, by + 64, "#fff", 13, "left");
        text(ctx, "125°F", x + 10, by + 124, "#fff", 13, "left");
      },
    });
  const greyBar = (title: string, lo: string, ground: boolean) =>
    out.push({
      title,
      h: 30 + 150 + (ground ? 30 : 0),
      draw: (ctx, x, y, w) => {
        head(ctx, title, x, y, w);
        const bx = x + w - 80, by = y + 30;
        for (let i = 0; i < 14; i++) {
          const g = greyOf(70000 - (i * 65000) / 13);
          ctx.fillStyle = `rgb(${g},${g},${g})`;
          ctx.fillRect(bx, by + i * 9, 60, 9);
        }
        text(ctx, "70000 FT", x + 10, by + 6, "#fff", 13, "left");
        text(ctx, lo, x + 10, by + 120, "#fff", 13, "left");
        if (ground) {
          text(ctx, "Ground", x + 10, by + 138, "#fff", 13, "left");
          text(ctx, "No Coverage", x + 10, by + 166, "#fff", 13, "left");
          ctx.fillStyle = NO_COVERAGE;
          ctx.fillRect(bx, by + 157, 60, 18);
        }
      },
    });
  if (L.echoTops) greyBar("Echo Tops", "5000 FT", true);
  if (L.cloudTops) greyBar("Cloud Tops", "0 FT", false);
  if (L.lightning) rowsSection("Lightning", [["Lightning Strike", (ctx, x, y) => {
    ctx.strokeStyle = "#ffd800"; ctx.lineWidth = 2;
    ctx.beginPath(), ctx.moveTo(x + 25, y), ctx.lineTo(x + 33, y), ctx.moveTo(x + 29, y - 4), ctx.lineTo(x + 29, y + 4), ctx.stroke();
  }]]);
  if (L.cellMov) rowsSection("Cell Movement", [["Storm Cell", (ctx, x, y) => drawIcon(ctx, "cellMov", x + 20, y - 8)]]);
  if (L.sigAir) {
    const line = (k: SigAir["kind"]) => (ctx: Ctx, x: number, y: number) => {
      ctx.save(); ctx.strokeStyle = SIG_COL[k]; ctx.setLineDash(SIG_DASH[k]); ctx.lineWidth = 2;
      ctx.beginPath(), ctx.moveTo(x, y), ctx.lineTo(x + 58, y), ctx.stroke(); ctx.restore();
    };
    rowsSection("SIGMET / AIRMET", [["SIGMET", line("SIGMET")], ["Localized SIGMET", (ctx, x, y) => {
      ctx.strokeStyle = "#f0e040"; ctx.lineWidth = 1.5; ctx.beginPath(); ctx.moveTo(x + 29, y - 6); ctx.lineTo(x + 35, y); ctx.lineTo(x + 29, y + 6); ctx.lineTo(x + 23, y); ctx.closePath(); ctx.stroke();
    }], ["Icing", line("ICE")], ["Turbulence", line("TURB")], ["IFR", line("IFR")], ["MTN Obscuration", line("MTN")], ["Surface Winds", line("WIND")]]);
  }
  if (L.metar) rowsSection("METAR", (["VFR", "MVFR", "IFR", "LIFR", "UNK"] as const).map((k) => [{ VFR: "VFR", MVFR: "Marginal VFR", IFR: "IFR", LIFR: "Low IFR", UNK: "Unknown" }[k], (ctx: Ctx, x: number, y: number) => metarFlag(ctx, x + 26, y + 7, CAT_COL[k])]));
  if (L.sfc && L.sfc !== "OFF") {
    const fl = (kind: "COLD" | "WARM" | "OCCL" | "TROUGH") => (ctx: Ctx, x: number, y: number) => {
      const col = kind === "COLD" ? "#3a6df0" : kind === "WARM" ? "#e83a30" : kind === "OCCL" ? "#b048d0" : "#f0a030";
      ctx.save(); ctx.strokeStyle = col; ctx.fillStyle = col; ctx.lineWidth = 2.5; if (kind === "TROUGH") ctx.setLineDash([8, 5]);
      ctx.beginPath(), ctx.moveTo(x, y), ctx.lineTo(x + 58, y), ctx.stroke(); ctx.setLineDash([]);
      if (kind !== "TROUGH") for (const d of [14, 40]) {
        ctx.beginPath();
        if (kind === "COLD" || (kind === "OCCL" && d === 14)) ctx.moveTo(x + d - 6, y), ctx.lineTo(x + d, y - 8), ctx.lineTo(x + d + 6, y);
        else ctx.arc(x + d, y, 6, Math.PI, 0);
        ctx.closePath(), ctx.fill();
      }
      ctx.restore();
    };
    rowsSection("Surface Analysis", [["Cold Front", fl("COLD")], ["Warm Front", fl("WARM")], ["Occluded Front", fl("OCCL")], ["Trough", fl("TROUGH")],
      ["High Pressure", (ctx, x, y) => text(ctx, "H", x + 29, y, "#3a7df0", 20, "center", 700)], ["Low Pressure", (ctx, x, y) => text(ctx, "L", x + 29, y, "#f04030", 20, "center", 700)]]);
    rowsSection("City Forecast", (["SUNNY", "PARTLY", "CLOUDY", "RAIN", "TSTORM", "SNOW", "WINDY", "FOG"] as City["icon"][]).map((i) => [cityWord(i).replace(/\b\w+/g, (w) => w[0] + w.slice(1).toLowerCase()), (ctx: Ctx, x: number, y: number) => cityIcon(ctx, i, x + 29, y)]));
  }
  if (L.frzLvl) rowsSection("Freezing Levels", Object.entries(FRZ_COL).map(([lv, c]) => [`${lv}ft`, (ctx: Ctx, x: number, y: number) => {
    ctx.strokeStyle = c; ctx.lineWidth = 2; ctx.beginPath(), ctx.moveTo(x, y), ctx.lineTo(x + 58, y), ctx.stroke();
  }]));
  if (L.winds !== null && L.winds !== undefined) rowsSection("Winds", ([0, 5, 10, 50] as number[]).map((k) => [`${k} Knots`, (ctx: Ctx, x: number, y: number) => {
    const fake: any = { screenAngle: () => 0 };
    windBarb(ctx, fake, x + 10, y, 0, k);
  }]));
  if (L.county) rowsSection("County Warnings", [["Flood", (ctx, x, y) => countyIcon(ctx, "FLOOD", x + 29, y)], ["Severe Thunderstorm", (ctx, x, y) => countyIcon(ctx, "TSTORM", x + 29, y)], ["Tornado", (ctx, x, y) => countyIcon(ctx, "TORNADO", x + 29, y)]]);
  if (L.cyclone) rowsSection("Cyclone", [["Cyclone Warning", (ctx, x, y) => drawIcon(ctx, "cyclone", x + 21, y - 8)]]);
  if (L.icing !== null && L.icing !== undefined)
    rowsSection("Icing Potential", [...["#33C6EA", "#1A8DD2", "#0A5BA4", "#073C78"].map((c, i) => [["LIGHT", "MODERATE", "SEVERE", "EXTREME"][i], (ctx: Ctx, x: number, y: number) => { ctx.fillStyle = c; ctx.fillRect(x, y - 8, 58, 16); }] as [string, (ctx: Ctx, x: number, y: number) => void]),
      ["SLD THREAT", (ctx, x, y) => { ctx.fillStyle = "#e050e0"; for (let a = 0; a < 5; a++) for (let b = 0; b < 3; b++) ctx.fillRect(x + 20 + a * 4, y - 5 + b * 4, 2, 2); }]]);
  if (L.turb !== null && L.turb !== undefined)
    rowsSection("Turbulence", ["#B8E04A", "#F2C230", "#F08A1E", "#E02A20"].map((c, i) => [["Light", "Moderate", "Severe", "Extreme"][i], (ctx: Ctx, x: number, y: number) => { ctx.fillStyle = c; ctx.fillRect(x, y - 8, 58, 16); }]));
  // AIREPs and PIREPs: a section each (Figure 6-54).
  if (L.aireps) rowsSection("AIREPS", [["All Aireps", (ctx, x, y) => { ctx.fillStyle = "#40c040"; ctx.fillRect(x + 24, y - 5, 10, 10); ctx.strokeStyle = "#fff"; ctx.strokeRect(x + 24, y - 5, 10, 10); }]]);
  if (L.pireps) rowsSection("PIREPS", [["Urgent", (ctx, x, y) => { ctx.fillStyle = "#f0d020"; ctx.fillRect(x + 24, y - 5, 10, 10); }], ["Routine", (ctx, x, y) => { ctx.fillStyle = "#1a4fd0"; ctx.fillRect(x + 24, y - 5, 10, 10); }]]);
  if (L.tfr) rowsSection("TFR", [["TFR", (ctx, x, y) => { ctx.strokeStyle = "#f2b324"; ctx.lineWidth = 3; ctx.beginPath(); ctx.arc(x + 29, y, 8, 0, Math.PI * 2); ctx.stroke(); }]]);
  return out;
}
export { measure, DOM };
