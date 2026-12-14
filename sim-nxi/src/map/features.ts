// The map's vector layers: land (borders, water names, cities), airspace, airways, runways and
// SafeTaxi, airports, navaids, intersections, user waypoints and obstacles. Each knows its Map
// Setup item, range and declutter level, and records what it drew for the map pointer.
import type { Ctx } from "../gdu/draw";
import { font } from "../gdu/draw";
import type { Airport, Facility, Vor, Ndb, Intersection, UserWaypoint } from "../nav/navdb";
import { destination, distance } from "../nav/geo";
import type { Obstacle, TerrainRunway } from "../sim/core";
import type { MapCtx, PointerHit } from "./types";
import { setupOf } from "./setup";
import { CITIES, WATERS, BORDERS } from "./land";
import { AirspaceDb, Airspace, AsKind, AS_KIND_NAME, limitText } from "./airspace";
import * as sym from "./symbols";
import { drawHotSpots } from "./hotspots";

// Label placement: rectangles already taken this draw; a label that would overlap one is left out.
export class Labeler {
  boxes: number[] = [];
  reset() {
    this.boxes.length = 0;
  }
  free(x: number, y: number, w: number, h: number): boolean {
    const b = this.boxes;
    for (let i = 0; i < b.length; i += 4) if (x < b[i] + b[i + 2] && x + w > b[i] && y < b[i + 1] + b[i + 3] && y + h > b[i + 1]) return false;
    return true;
  }
  take(x: number, y: number, w: number, h: number) {
    this.boxes.push(x, y, w, h);
  }
  // Places centred text at (x, y) if free; returns whether it went down.
  place(ctx: Ctx, s: string, x: number, y: number, size: number, weight = 700): boolean {
    font(ctx, size, weight);
    const w = ctx.measureText(s).width + 4;
    const h = size + 2;
    if (!this.free(x - w / 2, y - h / 2, w, h)) return false;
    this.take(x - w / 2, y - h / 2, w, h);
    return true;
  }
}

// What the pointer can land on: kept from the last draw of each map.
export interface Pickable {
  x: number;
  y: number;
  hit: () => PointerHit;
}

// Airports: size class, tower, surface, the symbol's runway stroke.
interface AptInfo {
  size: "large" | "medium" | "small";
  style: sym.AptStyle;
  longestFt: number;
  rwyTrue: number;
  ident: string;
}
const aptInfoCache = new WeakMap<Airport, AptInfo>();
export function aptInfo(a: Airport): AptInfo {
  let i = aptInfoCache.get(a);
  if (i) return i;
  const towered = a.freqs.some((f) => f.type === "TOWER");
  let longest = 0, rwyTrue = 0, hard = false, soft = false, water = false;
  for (const r of a.runways) {
    const len = r.length ?? 0;
    const surf = (r.surface ?? "").toUpperCase();
    if (surf === "HARD") hard = true;
    else if (surf === "WATER") water = true;
    else if (surf) soft = true;
    if (len > longest) {
      longest = len;
      rwyTrue = (r.bearing_true ?? (r.bearing_mag ?? 0) + (a.var ?? 15)) % 180;
    }
  }
  const heli = !a.runways.length && /HELI|HOSP|MEDICAL/i.test(a.name);
  const unknown = !a.runways.length && !heli;
  const size: AptInfo["size"] = longest >= 8100 ? "large" : longest >= 5000 || towered ? "medium" : "small";
  const services = towered || longest >= 3500 && hard && !a.private && a.freqs.some((f) => /UNICOM|CTAF|AWOS|ASOS/.test(f.type)); // [EST] no fuel data
  i = {
    size,
    longestFt: longest,
    rwyTrue,
    ident: a.ident,
    style: { towered, hard: hard || (!soft && !water && !!a.runways.length), services, private: !!a.private, heli, unknown, rwyRot: 0 },
  };
  void water;
  aptInfoCache.set(a, i);
  return i;
}

// Runway outlines near a point: from the terrain region's runway table (both ends and width), or
// built from the navigation database's thresholds where the region has none.
export interface RwyShape {
  ends: [[number, number], [number, number]];
  widthFt: number;
  ident: [string, string];
  hard: boolean;
}
const rwyCache = new WeakMap<Airport, RwyShape[]>();
export function runwaysOf(a: Airport, regionRunways: TerrainRunway[]): RwyShape[] {
  let list = rwyCache.get(a);
  if (list) return list;
  list = [];
  for (const r of regionRunways) {
    const d = distance(a, { lat: r.lat[0], lon: r.lon[0] });
    if (d >= 2.5) continue;
    // The runway must be this airport's: one of its idents, at its threshold when the database
    // has one (a heliport or strip next to a big field would otherwise take the field's runways).
    const mine = a.runways.find((x) => x.id === r.ident[0] || x.id === r.ident[1]);
    if (!mine) continue;
    if (mine.lat !== undefined && mine.lon !== undefined) {
      const k = mine.id === r.ident[0] ? 0 : 1;
      if (distance({ lat: mine.lat, lon: mine.lon }, { lat: r.lat[k], lon: r.lon[k] }) > 0.3) continue;
    }
    list.push({ ends: [[r.lat[0], r.lon[0]], [r.lat[1], r.lon[1]]], widthFt: r.widthFt || 75, ident: r.ident, hard: r.surface !== 1 });
  }
  if (!list.length) {
    const done = new Set<string>();
    for (const r of a.runways) {
      if (r.lat === undefined || r.lon === undefined || !r.length || done.has(r.id)) continue;
      const num = parseInt(r.id, 10);
      const side = r.id.replace(/^\d+/, "");
      const oppSide = side === "L" ? "R" : side === "R" ? "L" : side;
      const opp = a.runways.find((o) => o !== r && (((parseInt(o.id, 10) - num + 36) % 36) === 18) && o.id.replace(/^\d+/, "") === oppSide);
      const brg = r.bearing_true ?? (r.bearing_mag ?? num * 10) + (a.var ?? 15);
      const far = opp?.lat !== undefined ? { lat: opp.lat!, lon: opp.lon! } : destination({ lat: r.lat, lon: r.lon }, brg, r.length / 6076);
      done.add(r.id);
      if (opp) done.add(opp.id);
      list.push({ ends: [[r.lat, r.lon], [far.lat, far.lon]], widthFt: r.width ?? 75, ident: [r.id, opp?.id ?? ""], hard: (r.surface ?? "HARD") === "HARD" });
    }
  }
  rwyCache.set(a, list);
  return list;
}

// Obstacles in cells of a tenth of a degree.
export class ObstacleIndex {
  cells = new Map<number, Obstacle[]>();
  built = 0;
  build(list: Obstacle[]) {
    this.cells.clear();
    for (const o of list) {
      const k = Math.floor(o.lat * 10) * 4000 + Math.floor(o.lon * 10);
      let c = this.cells.get(k);
      if (!c) this.cells.set(k, (c = []));
      c.push(o);
    }
    this.built = list.length;
  }
  within(lat: number, lon: number, nm: number): Obstacle[] {
    const dLat = nm / 60, dLon = nm / (60 * Math.cos((lat * Math.PI) / 180));
    const out: Obstacle[] = [];
    for (let i = Math.floor((lat - dLat) * 10); i <= Math.floor((lat + dLat) * 10); i++)
      for (let j = Math.floor((lon - dLon) * 10); j <= Math.floor((lon + dLon) * 10); j++) {
        const c = this.cells.get(i * 4000 + j);
        if (c) for (const o of c) out.push(o);
      }
    return out;
  }
}

// ---- Land ---------------------------------------------------------------------------------------
export function drawLand(ctx: Ctx, mc: MapCtx, lab: Labeler) {
  const st = setupOf(mc.settings === mc.sys.settings.pfdMap ? mc.sys.settings.mfdMap : mc.settings);
  if (mc.declutter >= 1) return; // Detail 3 removes land
  if (mc.view.owner === "MFD_TERRAIN" && !mc.layers.aviation) return; // goes with the aviation data there
  // Borders.
  if (st.on.state && mc.showAt(st.range.state)) {
    ctx.save();
    ctx.strokeStyle = "rgba(200,200,200,0.75)";
    ctx.lineWidth = 1.3;
    for (const line of BORDERS) {
      ctx.beginPath();
      line.forEach(([la, lo], i) => {
        const [x, y] = mc.toScreen(la, lo);
        if (i) ctx.lineTo(x, y);
        else ctx.moveTo(x, y);
      });
      ctx.stroke();
    }
    ctx.restore();
  }
  // Water names.
  if (st.on.river && mc.showAt(st.range.river)) {
    for (const w of WATERS) {
      if (!w.big && !mc.showAt(25)) continue;
      const [x, y] = mc.toScreen(w.lat, w.lon);
      if (!mc.inside(x, y, -20)) continue;
      if (!lab.place(ctx, w.name, x, y, 11)) continue;
      sym.mapLabel(ctx, w.name, x, y, "#3ea6ff", 11, "center", 700);
    }
  }
  // Cities.
  for (const c of CITIES) {
    const key = c.size === "large" ? "largeCity" : c.size === "medium" ? "mediumCity" : "smallCity";
    if (!st.on[key] || !mc.showAt(st.range[key])) continue;
    const [x, y] = mc.toScreen(c.lat, c.lon);
    if (!mc.inside(x, y, -10)) continue;
    const size = c.size === "large" ? 13 : c.size === "medium" ? 12 : 11;
    if (!lab.place(ctx, c.name, x, y, size, 600)) continue;
    sym.mapLabel(ctx, c.name, x, y, "#e8e8e8", size, "center", 600);
  }
}

// ---- Airspace -----------------------------------------------------------------------------------
const AS_BLUE = "#4f92e6";
const AS_MAG = "#c43cc4";
function asItem(k: AsKind): string {
  switch (k) {
    case AsKind.ClassB:
      return "classB";
    case AsKind.ClassC:
      return "classC";
    case AsKind.ClassD:
      return "classD";
    case AsKind.Moa:
      return "moa";
    case AsKind.Advisory:
      return "otherAirspace";
    default:
      return "restricted";
  }
}
export function drawAirspace(ctx: Ctx, mc: MapCtx, db: AirspaceDb, picks: Pickable[], visible: Airspace[]) {
  const st = setupOf(mc.sys.settings.mfdMap);
  const s = mc.sys;
  const alt = s.sensors.gps.valid ? s.sensors.gps.altFt : s.sensors.air.alt;
  const ground = s.sim.get("GroundFt");
  const lat0 = mc.view.center.lat, lon0 = mc.view.center.lon;
  const dLat = mc.radiusNm / 60 + 0.05, dLon = mc.radiusNm / (60 * Math.cos((lat0 * Math.PI) / 180)) + 0.05;
  const labels: [Airspace, number, number, boolean][] = [];
  // Draw low-precedence kinds first so Class B sits on top.
  const order = [AsKind.Moa, AsKind.Advisory, AsKind.Alert, AsKind.Warning, AsKind.Danger, AsKind.Restricted, AsKind.Prohibited, AsKind.ClassD, AsKind.ClassC, AsKind.ClassB];
  const sorted = [...db.list].sort((a, b) => order.indexOf(a.kind) - order.indexOf(b.kind));
  for (const a of sorted) {
    if (a.north < lat0 - dLat || a.south > lat0 + dLat || a.east < lon0 - dLon || a.west > lon0 + dLon) continue;
    const item = asItem(a.kind);
    if (!st.on[item] || !mc.showAt(st.range[item])) continue;
    const controlled = a.kind <= AsKind.ClassD || a.kind === AsKind.Advisory;
    if (controlled && mc.declutter >= 2) continue;
    if (!controlled && mc.declutter >= 3) continue;
    // Smart airspace: subdued when its limits are more than 1100 ft from the aircraft's altitude.
    let subdued = false;
    if (st.on.smartAirspace) {
      const floor = a.flags & 1 ? a.floorFt + ground : a.floorFt;
      const ceil = a.flags & 4 ? 99999 : a.flags & 2 ? a.ceilingFt + ground : a.ceilingFt;
      subdued = alt < floor - 1100 || alt > ceil + 1100;
    }
    visible.push(a);
    const blue = a.kind === AsKind.ClassB || a.kind === AsKind.ClassD || (a.kind >= AsKind.Restricted && a.kind <= AsKind.Alert);
    const color = blue ? AS_BLUE : AS_MAG;
    ctx.save();
    ctx.globalAlpha = subdued ? 0.35 : 1;
    for (const ring of a.rings) {
      const n = ring.length / 2;
      const pts = new Float64Array(n * 2);
      for (let i = 0; i < n; i++) {
        const [x, y] = mc.toScreen(ring[i * 2], ring[i * 2 + 1]);
        pts[i * 2] = x;
        pts[i * 2 + 1] = y;
      }
      const path = () => {
        ctx.beginPath();
        for (let i = 0; i < n; i++) i ? ctx.lineTo(pts[i * 2], pts[i * 2 + 1]) : ctx.moveTo(pts[0], pts[1]);
        ctx.closePath();
      };
      if (a.kind === AsKind.Advisory) {
        // Other/ADIZ: a translucent blue band inside a magenta dotted line.
        ctx.save();
        path();
        ctx.clip();
        path();
        ctx.lineWidth = 14;
        ctx.strokeStyle = "rgba(40,70,200,0.45)";
        ctx.stroke();
        ctx.restore();
        path();
        ctx.setLineDash([2, 4]);
        ctx.lineWidth = 2;
        ctx.strokeStyle = AS_MAG;
        ctx.stroke();
        ctx.setLineDash([]);
        continue;
      }
      path();
      ctx.lineWidth = a.kind === AsKind.ClassB ? 2.2 : 2;
      ctx.strokeStyle = color;
      if (a.kind === AsKind.ClassD) ctx.setLineDash([7, 5]);
      ctx.stroke();
      ctx.setLineDash([]);
      if (a.kind >= AsKind.Restricted) {
        // The comb: short ticks every 3 px toward the inside (the airspace is on the rings' left).
        ctx.beginPath();
        for (let i = 0; i < n; i++) {
          const j = (i + 1) % n;
          const x0 = pts[i * 2], y0 = pts[i * 2 + 1], x1 = pts[j * 2], y1 = pts[j * 2 + 1];
          const dx = x1 - x0, dy = y1 - y0;
          const len = Math.hypot(dx, dy);
          if (len < 0.5) continue;
          if (!mc.inside(x0, y0, 40) && !mc.inside(x1, y1, 40)) continue;
          const ux = dx / len, uy = dy / len;
          const nx = uy, ny = -ux; // left of travel on screen
          for (let t = 1.5; t < len; t += 3) {
            const px = x0 + ux * t, py = y0 + uy * t;
            ctx.moveTo(px, py);
            ctx.lineTo(px + nx * 6, py + ny * 6);
          }
        }
        ctx.lineWidth = 1;
        ctx.strokeStyle = color;
        ctx.stroke();
      }
    }
    ctx.restore();
    if (a.kind <= AsKind.ClassD) labels.push([a, ...mc.toScreen(a.labelLat, a.labelLon), subdued]);
  }
  // Altitude labels: Class B ceiling over floor, Class C the same in magenta, Class D the ceiling.
  if (st.on.airspaceLabels) {
    for (const [a, x, y, subdued] of labels) {
      if (!mc.inside(x, y, -12)) continue;
      ctx.save();
      ctx.globalAlpha = subdued ? 0.45 : 1;
      const top = a.flags & 4 ? "UNL" : String(Math.round(a.ceilingFt / 100));
      const bot = a.floorFt <= 0 ? "SFC" : String(Math.round(a.floorFt / 100));
      font(ctx, 11, 700);
      ctx.textAlign = "center";
      ctx.textBaseline = "middle";
      if (a.kind === AsKind.ClassD) {
        const w = Math.max(18, ctx.measureText(top).width + 8);
        ctx.fillStyle = "#0b1a36";
        ctx.fillRect(x - w / 2, y - 8, w, 16);
        ctx.setLineDash([3, 2]);
        ctx.strokeStyle = AS_BLUE;
        ctx.lineWidth = 1.2;
        ctx.strokeRect(x - w / 2, y - 8, w, 16);
        ctx.setLineDash([]);
        ctx.fillStyle = "#fff";
        ctx.fillText(top, x, y + 0.5);
      } else {
        const w = Math.max(20, ctx.measureText(bot).width + 6, ctx.measureText(top).width + 6);
        ctx.fillStyle = a.kind === AsKind.ClassB ? "#1d3f78" : "#5a1f5a";
        ctx.fillRect(x - w / 2, y - 13, w, 26);
        ctx.fillStyle = "#fff";
        ctx.fillText(top, x, y - 6);
        ctx.fillText(bot, x, y + 7);
        ctx.fillRect(x - w / 2 + 3, y, w - 6, 1);
      }
      ctx.restore();
    }
  }
  void picks;
}
export function airspaceHit(a: Airspace): PointerHit {
  const cls = a.kind <= AsKind.ClassD ? `${a.name} CLASS ${"BCD"[a.kind]}` : `${a.kind === AsKind.Moa ? "" : AS_KIND_NAME[a.kind] + " "}${a.ident}${a.kind === AsKind.Moa ? " MOA" : ""}`;
  return {
    lines: [cls.toUpperCase(), `CEILING ${limitText(a, true)}`, `FLOOR ${limitText(a, false)}`],
    distPx: 50,
    kind: "airspace",
  };
}

// ---- Airways ------------------------------------------------------------------------------------
export function drawAirways(ctx: Ctx, mc: MapCtx, lab: Labeler, shownFixes: Set<string>) {
  const s = mc.sys;
  const mode = s.settings.mfdMap.airways;
  if (mode === "OFF" || !mc.layers.aviation || mc.declutter >= 3 || mc.view.owner === "MFD_WEATHER") return;
  const st = setupOf(s.settings.mfdMap);
  const lowOn = (mode === "ALL" || mode === "LO ALT") && st.on.lowAwy && mc.showAt(st.range.lowAwy);
  const highOn = (mode === "ALL" || mode === "HI ALT") && st.on.highAwy && mc.showAt(st.range.highAwy);
  if (!lowOn && !highOn) return;
  const c = mc.view.center;
  const r = mc.radiusNm + 20;
  const segs: { a: [number, number]; b: [number, number]; high: boolean; id: string; fa: string; fb: string }[] = [];
  for (const aw of s.db.airways) {
    const f = aw.fixes;
    for (let i = 1; i < f.length; i++) {
      const p = f[i - 1], q = f[i];
      if (Math.abs(p.lat - c.lat) > r / 60 + 3 && Math.abs(q.lat - c.lat) > r / 60 + 3) continue;
      const lvl = q.level ?? p.level ?? "L";
      const high = lvl === "H" || /^[JQ]/.test(aw.id);
      if (high ? !highOn : !lowOn) continue;
      const a = mc.toScreen(p.lat, p.lon), b = mc.toScreen(q.lat, q.lon);
      if (!segIntersectsRect(a, b, mc)) continue;
      segs.push({ a, b, high, id: aw.id, fa: p.id, fb: q.id });
    }
  }
  // Low first, then high on top.
  for (const high of [false, true]) {
    ctx.beginPath();
    for (const sg of segs) if (sg.high === high) {
      ctx.moveTo(sg.a[0], sg.a[1]);
      ctx.lineTo(sg.b[0], sg.b[1]);
    }
    ctx.lineWidth = 4;
    ctx.strokeStyle = "rgba(0,0,0,0.75)";
    ctx.stroke();
    ctx.lineWidth = 2;
    ctx.strokeStyle = high ? "#58b048" : "#9b9fa4";
    ctx.stroke();
  }
  for (const sg of segs) {
    shownFixes.add(sg.fa);
    shownFixes.add(sg.fb);
  }
  // Labels at the middle of long segments; overlapping airways share one label ("V4-V187").
  const byMid = new Map<string, { x: number; y: number; ids: string[]; high: boolean }>();
  for (const sg of segs) {
    const len = Math.hypot(sg.b[0] - sg.a[0], sg.b[1] - sg.a[1]);
    if (len < 110) continue;
    const key = [sg.fa, sg.fb].sort().join("-");
    const m = byMid.get(key);
    if (m) {
      if (!m.ids.includes(sg.id)) m.ids.push(sg.id);
    } else byMid.set(key, { x: (sg.a[0] + sg.b[0]) / 2, y: (sg.a[1] + sg.b[1]) / 2, ids: [sg.id], high: sg.high });
  }
  for (const m of byMid.values()) {
    if (!mc.inside(m.x, m.y, -15)) continue;
    const t = m.ids.slice(0, 2).join("-");
    font(ctx, 11, 700);
    const w = ctx.measureText(t).width + 8;
    if (!lab.free(m.x - w / 2, m.y - 8, w, 16)) continue;
    lab.take(m.x - w / 2, m.y - 8, w, 16);
    // A dark grey tag with a light border and white text (Figure 5-16).
    ctx.fillStyle = "#303438";
    ctx.fillRect(m.x - w / 2, m.y - 8, w, 16);
    ctx.strokeStyle = "#c8ccd0";
    ctx.lineWidth = 1;
    ctx.strokeRect(m.x - w / 2 + 0.5, m.y - 7.5, w - 1, 15);
    ctx.fillStyle = "#fff";
    ctx.textAlign = "center";
    ctx.textBaseline = "middle";
    ctx.fillText(t, m.x, m.y + 0.5);
  }
}
function segIntersectsRect(a: [number, number], b: [number, number], mc: MapCtx) {
  const r = mc.rect;
  const minX = Math.min(a[0], b[0]), maxX = Math.max(a[0], b[0]), minY = Math.min(a[1], b[1]), maxY = Math.max(a[1], b[1]);
  return maxX >= r.x && minX <= r.x + r.w && maxY >= r.y && minY <= r.y + r.h;
}

// ---- Runways and SafeTaxi -----------------------------------------------------------------------
// Draws an airport as its runways when they are big enough; returns true when it did.
export function drawRunways(ctx: Ctx, mc: MapCtx, a: Airport, regionRunways: TerrainRunway[], safeTaxi: boolean, lab: Labeler): boolean {
  const rws = runwaysOf(a, regionRunways);
  if (!rws.length) return false;
  let longestPx = 0;
  const scr = rws.map((r) => {
    const p = mc.toScreen(r.ends[0][0], r.ends[0][1]), q = mc.toScreen(r.ends[1][0], r.ends[1][1]);
    longestPx = Math.max(longestPx, Math.hypot(q[0] - p[0], q[1] - p[1]));
    return { r, p, q };
  });
  if (longestPx < 34) return false;
  const ftPx = mc.ppn / 6076;
  // Surfaces.
  for (const { r, p, q } of scr) {
    const dx = q[0] - p[0], dy = q[1] - p[1];
    const len = Math.hypot(dx, dy);
    const w = Math.max(safeTaxi ? 5 : 3.5, r.widthFt * ftPx);
    ctx.save();
    ctx.translate(p[0], p[1]);
    ctx.rotate(Math.atan2(dy, dx));
    ctx.fillStyle = safeTaxi ? (r.hard ? "#9ea3a8" : "#7a8a5a") : r.hard ? "#c6cacf" : "#8f9c70";
    ctx.strokeStyle = safeTaxi ? "#e8eaec" : "#000";
    ctx.lineWidth = 1;
    ctx.fillRect(0, -w / 2, len, w);
    ctx.strokeRect(0, -w / 2, len, w);
    if (safeTaxi && w > 10) {
      // Centreline dashes and threshold bars.
      ctx.strokeStyle = "#fff";
      ctx.lineWidth = Math.max(1, w * 0.04);
      ctx.setLineDash([w * 0.9, w * 0.7]);
      ctx.beginPath();
      ctx.moveTo(w * 1.6, 0);
      ctx.lineTo(len - w * 1.6, 0);
      ctx.stroke();
      ctx.setLineDash([]);
      ctx.fillStyle = "#fff";
      for (const end of [0, 1]) {
        const x0 = end ? len - w * 0.55 : w * 0.15;
        for (let k = -3; k <= 3; k++) if (k) ctx.fillRect(x0, (k * w) / 8.5 - w / 30, w * 0.4, w / 15);
      }
    }
    ctx.restore();
  }
  if (safeTaxi) drawHotSpots(ctx, mc, a.ident);
  // Runway numbers: in SafeTaxi, in boxes at each end; otherwise none.
  if (safeTaxi) {
    for (const { r, p, q } of scr) {
      for (const [end, at, other] of [[0, p, q], [1, q, p]] as const) {
        const id = r.ident[end];
        if (!id) continue;
        const dx = at[0] - other[0], dy = at[1] - other[1];
        const len = Math.hypot(dx, dy) || 1;
        const x = at[0] + (dx / len) * 16, y = at[1] + (dy / len) * 16;
        font(ctx, 12, 700);
        const w = ctx.measureText(id).width + 10;
        if (!lab.free(x - w / 2, y - 8, w, 16)) continue;
        lab.take(x - w / 2, y - 8, w, 16);
        ctx.beginPath();
        ctx.roundRect(x - w / 2, y - 8, w, 16, 7);
        // White tag, navy number and outline (SafeTaxi figure).
        ctx.fillStyle = "#f4f6f8";
        ctx.fill();
        ctx.strokeStyle = "#1d4f9e";
        ctx.lineWidth = 2;
        ctx.stroke();
        ctx.fillStyle = "#16346e";
        ctx.textAlign = "center";
        ctx.textBaseline = "middle";
        ctx.fillText(id, x, y + 0.5);
      }
    }
  }
  return true;
}

// ---- Airports, navaids, intersections, user waypoints ------------------------------------------
export function drawAviation(ctx: Ctx, mc: MapCtx, lab: Labeler, picks: Pickable[], regionRunways: TerrainRunway[], airwayFixes: Set<string>, planIdents: Set<string>) {
  const s = mc.sys;
  const st = setupOf(s.settings.mfdMap);
  // The IFR/VFR charts carry their own aviation data: only the VRPs are drawn over them (PG p152).
  const chartsOnly = mc.view.owner === "MFD_CHARTS";
  if (!mc.layers.aviation && !chartsOnly) return;
  const near = s.db.near(mc.view.center, mc.radiusNm + 2);
  const magVar = s.sensors.gps.magVar;
  const hl = mc.view.highlight;
  // Intersections (below the rest). Their names only come at close ranges: at 7.5 NM and above the
  // unit draws the bare triangles (Figures 5-10, 5-11, 5-16) [EST: names at 4 NM and below]. US VFR
  // waypoints (VPxxx) are visual reporting points, with their own symbol and range.
  const intLabels = mc.rangeNm <= (mc.pfd ? 2.5 : 4) + 1e-6;
  // The Weather Data Link page carries airports, navaids, airspace and land only: no intersections,
  // VRPs, user waypoints or airways (Figures 6-5, 6-18, 6-21).
  const wx = mc.view.owner === "MFD_WEATHER";
  const intOn = !wx && mc.declutter < 2 && st.on.int && mc.showAt(st.range.int);
  const vrpOn = !wx && mc.declutter < 2 && st.on.vrp && mc.showAt(st.range.vrp);
  for (const f of near.ints) {
    if (planIdents.has(f.id)) continue;
    const vfr = /^VP[A-Z]{3}$/.test(f.id);
    if (vfr) {
      if (!vrpOn) continue;
      drawPoint(ctx, mc, lab, picks, f, () => sym.vrp(ctx, ...mc.toScreen(f.lat, f.lon)), intLabels ? f.id : "", 11, "#fff", [f.id, "VRP"]);
      continue;
    }
    if (chartsOnly) continue;
    // Terminal-area fixes appear with their procedure, not on the plain map [EST].
    if (f.type === "T" && !airwayFixes.has(f.id)) continue;
    if (!intOn && (wx || !airwayFixes.has(f.id))) continue;
    drawPoint(ctx, mc, lab, picks, f, () => sym.intersection(ctx, ...mc.toScreen(f.lat, f.lon)), intLabels ? f.id : "", 11, "#fff", [f.id, "INTERSECTION"]);
  }
  if (chartsOnly) return;
  // NDBs.
  const ndbOn = mc.declutter < 2 && st.on.ndb && mc.showAt(st.range.ndb);
  for (const f of near.ndbs as Ndb[]) {
    if (!ndbOn && !airwayFixes.has(f.id)) continue;
    drawPoint(ctx, mc, lab, picks, f, () => sym.ndb(ctx, ...mc.toScreen(f.lat, f.lon)), f.id, 11, "#fff", [`${f.id} NDB`, f.name, `${f.freq.toFixed(0)} kHz`]);
  }
  // VORs, with the compass rose at small ranges.
  const vorOn = mc.declutter < 2 && st.on.vor && mc.showAt(st.range.vor);
  for (const f of near.vors as Vor[]) {
    if (!vorOn && !airwayFixes.has(f.id)) continue;
    // ILS-associated DMEs (class I...) are part of the approach, not map navaids [EST].
    if (((f as any).class ?? "").startsWith("I") && !planIdents.has(f.id)) continue;
    const [x, y] = mc.toScreen(f.lat, f.lon);
    if (!mc.inside(x, y, -6)) continue;
    if (st.on.vorRose && /VOR/.test(f.type) && mc.rangeNm <= 15 && !mc.pfd) sym.vorRose(ctx, x, y, mc.screenAngle(-(f.var ?? magVar)) + Math.PI / 2);
    drawPoint(ctx, mc, lab, picks, f, () => sym.vor(ctx, x, y, f.type), f.id, 11, "#fff", [`${f.id} ${f.type}`, f.name, `${f.freq.toFixed(2)} MHz`]);
  }
  // User waypoints.
  if (!wx && mc.declutter < 2 && st.on.userWpt && mc.showAt(st.range.userWpt)) {
    for (const f of near.users as UserWaypoint[]) drawPoint(ctx, mc, lab, picks, f, () => sym.userWpt(ctx, ...mc.toScreen(f.lat, f.lon)), f.id, 11, "#fff", [f.id, "USER WAYPOINT"]);
  }
  // Airports.
  if (mc.declutter >= 3) return;
  const safeTaxiRange = st.on.safeTaxi ? st.range.safeTaxi : 0;
  const list = (near.airports as Airport[]).slice().sort((a, b) => sizeRank(aptInfo(b).size) - sizeRank(aptInfo(a).size));
  for (const a of list) {
    // Private-use heliports (hospital and company pads) are not in the unit's database [EST].
    if (a.private && (a as any).type === "heliport" && !planIdents.has(a.ident)) continue;
    const info = aptInfo(a);
    const key = info.size === "large" ? "largeApt" : info.size === "medium" ? "mediumApt" : "smallApt";
    const forced = planIdents.has(a.ident) || (hl && hl.ident === a.ident);
    if (!forced && (!st.on[key] || !mc.showAt(st.range[key]))) continue;
    const [x, y] = mc.toScreen(a.lat, a.lon);
    if (!mc.inside(x, y, -30)) continue;
    const safe = mc.rangeNm <= safeTaxiRange + 1e-6 && mc.declutter < 3;
    const asRunways = drawRunways(ctx, mc, a, regionRunways, safe, lab);
    if (!asRunways) {
      info.style.rwyRot = mc.screenAngle(info.rwyTrue) + Math.PI / 2;
      sym.airport(ctx, x, y, info.style, !!hl && hl.ident === a.ident);
    }
    const label = a.ident;
    if (safe && asRunways) {
      // The airport identifier in a white box.
      font(ctx, 12, 700);
      const w = ctx.measureText(label).width + 8;
      if (lab.free(x - w / 2, y - 8, w, 16)) {
        lab.take(x - w / 2, y - 8, w, 16);
        ctx.fillStyle = "#fff";
        ctx.fillRect(x - w / 2, y - 8, w, 16);
        ctx.fillStyle = "#000";
        ctx.textAlign = "center";
        ctx.textBaseline = "middle";
        ctx.fillText(label, x, y + 0.5);
      }
    } else if (!planIdents.has(a.ident) && lab.place(ctx, label, x, y - 14, 12)) sym.mapLabel(ctx, label, x, y - 14, "#fff", 12);
    picks.push({ x, y, hit: () => ({ lines: [a.ident, a.name.toUpperCase()], distPx: 0, kind: "airport", ident: a.ident, x, y, enter: s.ext.showWaypoint ? () => s.ext.showWaypoint!(a) : undefined }) });
  }
}
function sizeRank(s: string) {
  return s === "large" ? 3 : s === "medium" ? 2 : 1;
}
function drawPoint(ctx: Ctx, mc: MapCtx, lab: Labeler, picks: Pickable[], f: Facility & { lat: number; lon: number }, draw: () => void, label: string, size: number, color: string, info: string[]) {
  const [x, y] = mc.toScreen(f.lat, f.lon);
  if (!mc.inside(x, y, -6)) return;
  draw();
  if (label && lab.place(ctx, label, x, y - 13, size)) sym.mapLabel(ctx, label, x, y - 13, color, size);
  const sys = mc.sys;
  const ident = info[0].split(" ")[0];
  picks.push({ x, y, hit: () => ({ lines: info, distPx: 0, kind: f.kind, ident, x, y, enter: sys.ext.showWaypoint && f.kind !== "user" ? () => sys.ext.showWaypoint!(f) : undefined }) });
}

// ---- Obstacles ----------------------------------------------------------------------------------
export function obstacleColor(topFt: number, ownAlt: number | null): string {
  if (ownAlt === null) return "#ffffff";
  const rel = topFt - ownAlt;
  return rel > -100 ? "#e5201e" : rel > -1000 ? "#e6cf1c" : "#ffffff";
}
export function drawObstacles(ctx: Ctx, mc: MapCtx, idx: ObstacleIndex, picks: Pickable[], maxRangeNm: number) {
  if (!mc.layers.obstacles || mc.declutter >= 2) return;
  if (mc.rangeNm > maxRangeNm + 1e-6) return;
  const own = mc.ownAltFt;
  const list = idx.within(mc.view.center.lat, mc.view.center.lon, mc.radiusNm + 1);
  for (const o of list) {
    if (o.heightFt < 200) continue;
    const [x, y] = mc.toScreen(o.lat, o.lon);
    if (!mc.inside(x, y, -8)) continue;
    const col = obstacleColor(o.topFt, own);
    sym.obstacle(ctx, x, y, o.heightFt >= 1000, o.lit, col, o.kind === 2);
    picks.push({ x, y: y - 6, hit: () => ({ lines: [`${o.topFt}FT MSL`, `${o.heightFt}FT AGL`], distPx: 0, kind: "obstacle", x, y }) });
  }
}

export { AirspaceDb };
