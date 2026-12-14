// Terminal charts (FliteCharts: the FAA's d-TPP plates, rendered by tools/charts.py into charts/):
// the chart index, the images, and the chart view the WPT - Airport Information page shows: the
// chart with zoom and pan on the joystick, the aircraft on geo-referenced charts, the chart scale or
// "NOT TO SCALE", day and night schemes, and the "No Available Charts" banner.
import type { Sys } from "../sys/contracts";
import { COL, Ctx, SIZE, line, measure, rect, roundRect, text } from "../gdu/draw";
import { UI } from "./ui";

export type ChartCat = "info" | "dp" | "star" | "apr";
export interface ChartEntry {
  id: string;
  code: string; // FAA chart code: APD IAP DP ODP DAU STR MIN HOT LAH
  name: string; // "ILS OR LOC RWY 14R"
  file: string; // path under charts/
  w: number;
  h: number;
  // Geo-reference: x = gx[0]*lon + gx[1]*lat + gx[2], y = gy[0]*lon + gy[1]*lat + gy[2] (image pixels).
  gx?: [number, number, number];
  gy?: [number, number, number];
  plan?: [number, number, number, number]; // the geo-referenced area (image px): x0 y0 x1 y1
  insets?: [number, number, number, number][]; // boxes inside the plan view that are not to scale (image px)
  procedure?: string; // the CIFP procedure ident the chart is for, when matched
}
export interface ChartIndex {
  cycle: string;
  effective: string;
  expires: string;
  airports: Record<string, { name: string; charts: ChartEntry[] }>;
}

export function chartCat(code: string): ChartCat {
  if (code === "IAP") return "apr";
  if (code === "DP" || code === "ODP" || code === "DAU") return "dp";
  if (code === "STR") return "star";
  return "info";
}

class ChartStore {
  index: ChartIndex | null = null;
  state: "idle" | "loading" | "ready" | "none" = "idle";
  private images = new Map<string, HTMLImageElement>();
  load() {
    if (this.state !== "idle") return;
    this.state = "loading";
    fetch("charts/index.json")
      .then((r) => (r.ok ? r.json() : null))
      .then((j) => {
        this.index = j;
        this.state = j ? "ready" : "none";
      })
      .catch(() => (this.state = "none"));
  }
  charts(ident: string): ChartEntry[] {
    this.load();
    return this.index?.airports[ident]?.charts ?? [];
  }
  has(ident: string) {
    return this.charts(ident).length > 0;
  }
  image(c: ChartEntry): HTMLImageElement | null {
    let im = this.images.get(c.file);
    if (!im) {
      im = new Image();
      im.src = "charts/" + c.file;
      this.images.set(c.file, im);
      // Keep memory bounded: forget the oldest beyond 24 images.
      if (this.images.size > 24) {
        const first = this.images.keys().next().value as string;
        this.images.delete(first);
      }
    }
    return im.complete && im.naturalWidth ? im : null;
  }
  failed(c: ChartEntry) {
    const im = this.images.get(c.file);
    return !!im && im.complete && !im.naturalWidth;
  }
}
export const charts = new ChartStore();

export interface ChartSetup {
  fullScreen: boolean;
  scheme: "Day" | "Auto" | "Night";
  autoPercent: number;
}

// One chart on screen: zoom and pan state, drawing.
export class ChartView {
  chart: ChartEntry | null = null;
  zoom = 1; // 1 = the whole chart fits
  cx = 0.5; // centre of the view in chart fractions
  cy = 0.5;
  fitWidth = false;
  constructor(public sys: Sys, public setup: ChartSetup) {}
  set(c: ChartEntry | null) {
    if (c === this.chart) return;
    this.chart = c;
    this.all();
  }
  all() {
    this.zoom = 1;
    this.cx = 0.5;
    this.cy = 0.5;
    this.fitWidth = false;
  }
  fitWidthNow(rectW: number, rectH: number) {
    if (!this.chart) return;
    const base = Math.min(rectW / this.chart.w, rectH / this.chart.h);
    this.zoom = rectW / this.chart.w / base;
    this.cx = 0.5;
    this.cy = Math.min(0.5, (rectH / (this.chart.h * base * this.zoom)) / 2);
    this.fitWidth = true;
  }
  // The whole chart already spans the view's width (Fit WDTH has nothing to do).
  fitsWidth(rectW: number, rectH: number) {
    if (!this.chart) return true;
    const base = Math.min(rectW / this.chart.w, rectH / this.chart.h);
    return this.chart.w * base * this.zoom >= rectW - 1;
  }
  zoomBy(d: number) {
    // Joystick anticlockwise zooms in (as on the maps).
    this.zoom = Math.max(1, Math.min(8, this.zoom * (d < 0 ? 1.25 : 0.8)));
    this.fitWidth = false;
  }
  pan(dx: number, dy: number) {
    const step = 0.06 / this.zoom;
    this.cx = Math.max(0, Math.min(1, this.cx + dx * step));
    this.cy = Math.max(0, Math.min(1, this.cy + dy * step));
  }
  night(): boolean {
    if (this.setup.scheme === "Night") return true;
    if (this.setup.scheme === "Day") return false;
    // Auto: the display backlight below the threshold means night. The sim's backlight follows the
    // time of day at the aircraft [EST]: dark between sunset and sunrise.
    const b = this.sys.ext.mfdBacklightPercent as number | undefined;
    return b !== undefined ? b < this.setup.autoPercent : isDark(this.sys);
  }

  draw(ctx: Ctx, R: { x: number; y: number; w: number; h: number }, now: number) {
    const night = this.night();
    rect(ctx, R.x, R.y, R.w, R.h, night ? "#000" : "#fff");
    const c = this.chart;
    if (!c) {
      banner(ctx, R, "No Available Charts");
      return;
    }
    const im = charts.image(c);
    if (!im) {
      if (charts.failed(c)) banner(ctx, R, "Unable To Display Chart");
      return;
    }
    const base = Math.min(R.w / c.w, R.h / c.h);
    const s = base * this.zoom;
    const vw = c.w * s, vh = c.h * s;
    // Keep the chart filling the view where it can.
    let ox = R.x + R.w / 2 - this.cx * vw;
    let oy = R.y + R.h / 2 - this.cy * vh;
    if (vw <= R.w) ox = R.x + (R.w - vw) / 2;
    else ox = Math.min(R.x, Math.max(R.x + R.w - vw, ox));
    if (vh <= R.h) oy = R.y + (R.h - vh) / 2;
    else oy = Math.min(R.y, Math.max(R.y + R.h - vh, oy));
    ctx.save();
    ctx.beginPath();
    ctx.rect(R.x, R.y, R.w, R.h);
    ctx.clip();
    ctx.imageSmoothingQuality = "high";
    if (night) ctx.filter = "invert(1) hue-rotate(180deg)";
    ctx.drawImage(im, ox, oy, vw, vh);
    ctx.filter = "none";
    // The aircraft, on geo-referenced charts inside the plan view.
    const g = this.sys.sensors.gps;
    let shown = false;
    if (c.gx && c.gy && (g.valid || g.dr)) {
      const px = c.gx[0] * g.lon + c.gx[1] * g.lat + c.gx[2];
      const py = c.gy[0] * g.lon + c.gy[1] * g.lat + c.gy[2];
      const pl = c.plan ?? [0, 0, c.w, c.h];
      const inInset = (c.insets ?? []).some((b) => px >= b[0] && px <= b[2] && py >= b[1] && py <= b[3]);
      if (px >= pl[0] && px <= pl[2] && py >= pl[1] && py <= pl[3] && !inInset) {
        const sx = ox + px * s, sy = oy + py * s;
        if (sx > R.x && sx < R.x + R.w && sy > R.y && sy < R.y + R.h) {
          // Rotation of true north on the chart.
          const northRot = Math.atan2(c.gx[1], -c.gy[1]);
          aircraft(ctx, sx, sy, (g.track * Math.PI) / 180 + northRot, COL.magenta);
          shown = true;
        }
      }
    }
    ctx.restore();
    // Scale box (or NOT TO SCALE), lower right; the Aircraft Not Shown icon beside it.
    const bx = R.x + R.w - 6, by = R.y + R.h - 6;
    if (c.gx && c.gy) {
      // Pixels per NM on screen from the geo-reference.
      const ppdLat = Math.hypot(c.gx[1], c.gy[1]) * s; // per degree of latitude
      const ppn = ppdLat / 60;
      // The scale: a cyan bracket as long as the distance it names ("500 FT", "1 NM"), "0" at its left.
      const nice: [number, string][] = [[200 / 6076, "200 FT"], [500 / 6076, "500 FT"], [1000 / 6076, "1000 FT"], [2000 / 6076, "2000 FT"], [0.5, "0.5 NM"], [1, "1 NM"], [2, "2 NM"], [5, "5 NM"], [10, "10 NM"], [20, "20 NM"]];
      let pick = nice[0];
      for (const n of nice) if (n[0] * ppn <= 140 && n[0] * ppn >= 50) pick = n;
      const L = Math.max(60, pick[0] * ppn);
      rect(ctx, bx - L - 22, by - 22, L + 22, 22, "#000");
      text(ctx, "0", bx - L - 11, by - 11, COL.cyan, SIZE.tiny, "center");
      roundRect(ctx, bx - L, by - 20, L, 18, 4, null as any, COL.cyan, 1.5);
      text(ctx, pick[1], bx - L / 2, by - 11, COL.cyan, SIZE.tiny, "center");
      if (!shown) notShownIcon(ctx, bx - L - 96, by - 22);
    } else {
      roundRect(ctx, bx - 116, by - 22, 116, 22, 3, "#000", UI.border, 1);
      text(ctx, "NOT TO SCALE", bx - 58, by - 11, COL.cyan, SIZE.tiny, "center");
      notShownIcon(ctx, bx - 148, by - 22);
    }
    void now;
  }
}

// "NO AVAILABLE CHARTS" / "UNABLE TO DISPLAY CHART" (PG Fig 8-6, 8-18): large white capitals on black
// between white bracket-ended rules.
function banner(ctx: Ctx, R: { x: number; y: number; w: number; h: number }, msg: string) {
  const s = msg.toUpperCase();
  const tw = measure(ctx, s, 24, 700);
  const w = tw + 34, h = 40;
  const x = R.x + R.w / 2 - w / 2, y = R.y + R.h / 2 - h / 2;
  rect(ctx, x, y, w, h, "#000");
  ctx.save();
  ctx.strokeStyle = "#fff";
  ctx.lineWidth = 2;
  for (const side of [-1, 1]) {
    const ex = side < 0 ? x + 6 : x + w - 6;
    ctx.beginPath();
    ctx.moveTo(ex + side * -6, y + 5);
    ctx.quadraticCurveTo(ex, y + 5, ex, y + 12);
    ctx.lineTo(ex, y + h - 12);
    ctx.quadraticCurveTo(ex, y + h - 5, ex + side * -6, y + h - 5);
    ctx.stroke();
  }
  ctx.restore();
  text(ctx, s, R.x + R.w / 2, R.y + R.h / 2 + 1, "#fff", 24, "center", 700);
}

function aircraft(ctx: Ctx, x: number, y: number, rot: number, color: string) {
  ctx.save();
  ctx.translate(x, y);
  ctx.rotate(rot);
  ctx.beginPath();
  // A small airliner-like silhouette, nose up.
  const pts = [0, -14, 2.5, -8, 2.5, -3, 13, 3, 13, 6, 2.5, 3, 2, 10, 6, 13, 6, 15, 0, 13.5, -6, 15, -6, 13, -2, 10, -2.5, 3, -13, 6, -13, 3, -2.5, -3, -2.5, -8];
  ctx.moveTo(pts[0], pts[1]);
  for (let i = 2; i < pts.length; i += 2) ctx.lineTo(pts[i], pts[i + 1]);
  ctx.closePath();
  ctx.fillStyle = color;
  ctx.fill();
  ctx.strokeStyle = "#000";
  ctx.lineWidth = 1;
  ctx.stroke();
  ctx.restore();
}

// Magenta aircraft with a white X: the aircraft is not on this chart.
function notShownIcon(ctx: Ctx, x: number, y: number) {
  roundRect(ctx, x, y, 28, 22, 3, "#000", UI.border, 1);
  aircraft(ctx, x + 14, y + 11, 0, COL.magenta);
  line(ctx, x + 5, y + 3, x + 23, y + 19, "#fff", 2);
  line(ctx, x + 23, y + 3, x + 5, y + 19, "#fff", 2);
}

// Sun below the horizon at the aircraft (for Auto).
export function isDark(sys: Sys): boolean {
  const g = sys.sensors.gps;
  const { elevation } = sunPosition(sys.time.utc, g.lat || 47.5, g.lon || -122.3);
  return elevation < -3;
}

// Solar elevation (degrees) at a time and place (NOAA approximation).
export function sunPosition(d: Date, lat: number, lon: number): { elevation: number } {
  const rad = Math.PI / 180;
  const jd = d.getTime() / 86400000 + 2440587.5;
  const n = jd - 2451545.0;
  const L = (280.46 + 0.9856474 * n) % 360;
  const g = ((357.528 + 0.9856003 * n) % 360) * rad;
  const lambda = (L + 1.915 * Math.sin(g) + 0.02 * Math.sin(2 * g)) * rad;
  const eps = (23.439 - 0.0000004 * n) * rad;
  const dec = Math.asin(Math.sin(eps) * Math.sin(lambda));
  const ra = Math.atan2(Math.cos(eps) * Math.sin(lambda), Math.cos(lambda));
  const gmst = (18.697374558 + 24.06570982441908 * n) % 24;
  const lst = ((gmst * 15 + lon) * rad);
  const ha = lst - ra;
  const el = Math.asin(Math.sin(lat * rad) * Math.sin(dec) + Math.cos(lat * rad) * Math.cos(dec) * Math.cos(ha));
  return { elevation: el / rad };
}

// Sunrise and sunset (UTC Date) for the day of `d` at a place; null in polar day/night.
export function sunTimes(d: Date, lat: number, lon: number): { rise: Date | null; set: Date | null } {
  const rad = Math.PI / 180;
  const day = Date.UTC(d.getUTCFullYear(), d.getUTCMonth(), d.getUTCDate());
  const n = Math.round(day / 86400000 + 2440587.5 - 2451545.0 + 0.0008);
  const Jstar = n - lon / 360;
  const M = ((357.5291 + 0.98560028 * Jstar) % 360) * rad;
  const C = 1.9148 * Math.sin(M) + 0.02 * Math.sin(2 * M) + 0.0003 * Math.sin(3 * M);
  const lam = ((M / rad + C + 180 + 102.9372) % 360) * rad;
  const Jtransit = 2451545.0 + Jstar + 0.0053 * Math.sin(M) - 0.0069 * Math.sin(2 * lam);
  const dec = Math.asin(Math.sin(lam) * Math.sin(23.44 * rad));
  const cosw = (Math.sin(-0.833 * rad) - Math.sin(lat * rad) * Math.sin(dec)) / (Math.cos(lat * rad) * Math.cos(dec));
  if (cosw < -1 || cosw > 1) return { rise: null, set: null };
  const w = Math.acos(cosw) / rad;
  const toDate = (j: number) => new Date((j - 2440587.5) * 86400000);
  return { rise: toDate(Jtransit - w / 360), set: toDate(Jtransit + w / 360) };
}
