// The common part of every MFD map page (Navigation Map, Traffic, Weather Data Link, Terrain): the
// range (joystick turn), the map pointer (joystick push, then deflection), the view the renderer
// draws, and the pointer's info boxes.
import type { App } from "../app";
import type { MapView } from "../sys/contracts";
import type { MfdPage, GroupName } from "../mfd/mfd";
import type { Level } from "../gdu/softkeys";
import type { GduEvent } from "../gdu/events";
import { Menu } from "../gdu/menu";
import { COL, Ctx, SIZE, rect, roundRect, runs, text, measure } from "../gdu/draw";
import { PAGE } from "../mfd/mfd";
import { MAP_RANGES_NM } from "../sys/settings";
import { bearing, distance, fmtLat, fmtLon } from "../nav/geo";
import type { MapLayers, PointerHit } from "./types";
import { getRenderer } from "./renderer";
import { AS_KIND_NAME, Airspace, AsKind, limitText } from "./airspace";

export const MAP_RECT = { x: PAGE.x, y: PAGE.y, w: PAGE.w, h: 738 - PAGE.y };

// The map pointer: a position on the map, moved by the joystick; when it reaches the edge the map
// pans under it. 60 s without movement removes it.
export class MapPointer {
  active = false;
  x = 0; // screen
  y = 0;
  pan: { lat: number; lon: number } | null = null; // the map centre while panning
  lastMove = 0;
  measuring = false;
  ref: { lat: number; lon: number } | null = null; // measure: the reference point
  hit: PointerHit | null = null;
}

export abstract class MapPageBase implements MfdPage {
  abstract group: GroupName;
  abstract name: string;
  pointer = new MapPointer();
  mapRect = { ...MAP_RECT };
  // Auto zoom drives this page's range; a joystick turn clears it until the next event.
  autoRange = false;

  constructor(public app: App) {}

  // The ranges this page allows, and the current index into them.
  ranges(): number[] {
    return MAP_RANGES_NM;
  }
  abstract get rangeIndex(): number;
  abstract set rangeIndex(i: number);
  rangeNm(): number {
    const r = this.ranges();
    return r[Math.max(0, Math.min(r.length - 1, this.rangeIndex))];
  }
  orientation(): MapView["orientation"] {
    return "NORTH_UP";
  }
  // Where the aircraft sits (fractions of the map rect).
  anchor(): { x: number; y: number } {
    const o = this.orientation();
    return o === "NORTH_UP" || this.pointer.active ? { x: 0.5, y: 0.5 } : { x: 0.5, y: 0.66 };
  }
  abstract owner(): MapView["owner"];
  layers(): Partial<MapLayers> {
    return {};
  }

  view(): MapView {
    const s = this.app.sys;
    const g = s.sensors.gps;
    const ac = g.valid || g.dr ? { lat: g.lat, lon: g.lon, trackTrue: g.track, headingTrue: s.sensors.att.heading + g.magVar } : null;
    const center = this.pointer.active && this.pointer.pan ? this.pointer.pan : ac ? { lat: ac.lat, lon: ac.lon } : { lat: s.sim.get("Latitude"), lon: s.sim.get("Longitude") };
    let orientation = this.orientation();
    if (this.pointer.active && orientation !== "NORTH_UP") orientation = orientation; // panning keeps the orientation
    return {
      center,
      aircraft: ac,
      orientation,
      rangeNm: this.rangeNm(),
      rect: this.mapRect,
      anchor: this.pointer.active && this.pointer.pan ? this.panAnchor() : this.anchor(),
      shape: "rect",
      owner: this.owner(),
      layers: this.layers(),
      autoRange: this.autoRange,
      pointer: this.pointer.active ? { x: this.pointer.x, y: this.pointer.y } : null,
    };
  }
  private panAnchor() {
    return this.anchor();
  }

  // ---- Joystick ---------------------------------------------------------------------------------
  // Returns true when used. Pages call this first from handle().
  handleMap(ev: GduEvent): boolean {
    const p = this.pointer;
    // The airspace Information window: CLR or ENT removes it (PG p137 step 4).
    if (this.airspaceInfo) {
      if (ev.kind === "key" && (ev.key === "CLR" || ev.key === "ENT" || ev.key === "FMS_PUSH")) {
        this.airspaceInfo = null;
        return true;
      }
      if (ev.kind === "knob" && (ev.knob === "FMS_INNER" || ev.knob === "FMS_OUTER")) {
        this.airspaceInfoFirst = Math.max(0, Math.min(this.airspaceInfo.length - 1, this.airspaceInfoFirst + Math.sign(ev.delta)));
        return true;
      }
    }
    if (ev.kind === "knob") {
      if (ev.knob === "RANGE") {
        const n = this.ranges().length;
        this.rangeIndex = Math.max(0, Math.min(n - 1, this.rangeIndex + ev.delta));
        this.autoRange = false;
        this.onManualRange();
        return true;
      }
      if (ev.knob === "PAN_X" || ev.knob === "PAN_Y") {
        if (!p.active) this.startPointer();
        this.movePointer(ev.knob === "PAN_X" ? ev.delta * 12 : 0, ev.knob === "PAN_Y" ? -ev.delta * 12 : 0);
        return true;
      }
      return false;
    }
    if (ev.key === "RANGE_PUSH") {
      if (p.active) this.stopPointer();
      else this.startPointer();
      return true;
    }
    if (p.active && ev.key === "CLR") {
      this.stopPointer();
      return true;
    }
    if (p.active && ev.key === "ENT") {
      if (p.measuring) {
        p.ref = this.pointerLatLon();
        return true;
      }
      if (p.hit?.enter) {
        p.hit.enter();
        return true;
      }
      return this.onPointerEnter();
    }
    return false;
  }
  onManualRange() {}
  // ENT with the pointer on no waypoint (PG p137, p174): inside an airspace, a menu offering "Review
  // Airspaces" (highlighted) or "Create User Waypoint"; elsewhere a new user waypoint at the pointer,
  // on the WPT - User WPT Information page.
  airspaceInfo: Airspace[] | null = null;
  airspaceInfoFirst = 0;
  onPointerEnter(): boolean {
    const s = this.app.sys;
    const ll = this.pointerLatLon();
    const create = () => (s.ext.createUserWaypoint as ((p: { lat: number; lon: number }) => void) | undefined)?.(ll);
    const spaces = this.pointer.hit?.kind === "airspace" ? getRenderer(s).airspacesAt(this.owner(), ll.lat, ll.lon) : [];
    if (spaces.length) {
      const x = Math.max(this.mapRect.x + 4, Math.min(this.pointer.x + 16, this.mapRect.x + this.mapRect.w - 264));
      const y = Math.max(this.mapRect.y + 40, Math.min(this.pointer.y + 16, this.mapRect.y + this.mapRect.h - 120));
      this.app.mfd.menu = new Menu("Options", [
        { label: "Review Airspaces", action: () => {
          this.airspaceInfo = spaces;
          this.airspaceInfoFirst = 0;
        } },
        { label: "Create User Waypoint", action: create },
      ], x, y, 260);
      return true;
    }
    create();
    return true;
  }
  // The airspace Information window: each airspace under the pointer with its class, limits, agency
  // and frequency; the FMS knob steps through them when there are several.
  drawAirspaceInfo(ctx: Ctx) {
    const list = this.airspaceInfo;
    if (!list || !list.length) return;
    const a = list[Math.min(this.airspaceInfoFirst, list.length - 1)];
    const w = 300, h = 168;
    const x = this.mapRect.x + this.mapRect.w - w - 8, y = this.mapRect.y + 40;
    roundRect(ctx, x, y, w, h, 6, "rgba(18,22,28,0.97)", "#8f9aa6", 2);
    text(ctx, "Information", x + w / 2, y + 14, "#fff", SIZE.small, "center", 500);
    const cls = a.kind <= AsKind.ClassD ? `CLASS ${"BCD"[a.kind]}` : AS_KIND_NAME[a.kind];
    const name = a.kind <= AsKind.ClassD ? a.name : `${a.ident}${a.name && a.name !== a.ident ? " " + a.name : ""}`;
    const rows: [string, string][] = [
      ["Name", name.toUpperCase().slice(0, 24)],
      ["Type", cls],
      ["Ceiling", limitText(a, true)],
      ["Floor", limitText(a, false)],
      ["Agency", (a.detail || "").toUpperCase().slice(0, 24) || "____"],
      ["Frequency", a.khz ? (a.khz / 1000).toFixed(3) : "___.___"],
    ];
    rows.forEach(([k, v], i) => {
      const yy = y + 38 + i * 20;
      text(ctx, k, x + 10, yy, "#fff", SIZE.small, "left");
      text(ctx, v, x + w - 10, yy, COL.cyan, SIZE.small, "right");
    });
    if (list.length > 1) text(ctx, `${this.airspaceInfoFirst + 1} of ${list.length}`, x + w / 2, y + h - 10, "#fff", SIZE.tiny, "center");
  }

  startPointer(measure = false) {
    const p = this.pointer;
    const v = this.view();
    p.active = true;
    p.measuring = measure;
    p.pan = { ...v.center };
    const r = v.rect;
    p.x = r.x + r.w * v.anchor.x;
    p.y = r.y + r.h * v.anchor.y;
    p.lastMove = performance.now();
    p.ref = measure ? { ...v.center } : null;
  }
  stopPointer() {
    const p = this.pointer;
    p.active = false;
    p.measuring = false;
    p.pan = null;
    p.hit = null;
    p.ref = null;
    this.airspaceInfo = null;
  }
  pointerLatLon(): { lat: number; lon: number } {
    const mc = getRenderer(this.app.sys).ctxFor(this.view(), performance.now());
    return mc.toLatLon(this.pointer.x, this.pointer.y);
  }
  movePointer(dx: number, dy: number) {
    const p = this.pointer;
    p.lastMove = performance.now();
    const r = this.mapRect;
    const m = 24;
    let nx = p.x + dx, ny = p.y + dy;
    // At the edge the map moves instead of the pointer.
    let px = 0, py = 0;
    if (nx < r.x + m) (px = nx - (r.x + m)), (nx = r.x + m);
    if (nx > r.x + r.w - m) (px = nx - (r.x + r.w - m)), (nx = r.x + r.w - m);
    if (ny < r.y + m) (py = ny - (r.y + m)), (ny = r.y + m);
    if (ny > r.y + r.h - m) (py = ny - (r.y + r.h - m)), (ny = r.y + r.h - m);
    p.x = nx;
    p.y = ny;
    if (px || py) {
      const v = this.view();
      const mc = getRenderer(this.app.sys).ctxFor(v, performance.now());
      p.pan = mc.toLatLon(mc.cx + px, mc.cy + py);
    }
  }

  // ---- Drawing ----------------------------------------------------------------------------------
  drawMap(ctx: Ctx, now: number) {
    const p = this.pointer;
    if (p.active && now - p.lastMove > 60000) this.stopPointer();
    const r = getRenderer(this.app.sys);
    const v = this.view();
    r.draw(ctx, v, now);
    if (p.active) {
      const mc = r.ctxFor(v, now);
      p.hit = p.measuring ? null : r.pick(v, p.x, p.y, now);
      this.drawPointer(ctx, now, mc.toLatLon(p.x, p.y));
      if (p.measuring && p.ref) {
        const [rx, ry] = mc.toScreen(p.ref.lat, p.ref.lon);
        ctx.save();
        ctx.setLineDash([4, 4]);
        ctx.strokeStyle = "#fff";
        ctx.lineWidth = 2;
        ctx.beginPath();
        ctx.moveTo(rx, ry);
        ctx.lineTo(p.x, p.y);
        ctx.stroke();
        ctx.restore();
      }
    }
    this.drawAirspaceInfo(ctx);
  }

  // The pointer arrow, the info box at the top left (DIS BRG / ELEV and the position), and the box
  // describing what is under it.
  drawPointer(ctx: Ctx, now: number, ll: { lat: number; lon: number }) {
    const s = this.app.sys;
    const p = this.pointer;
    // What is under it.
    if (p.hit) drawHitBox(ctx, p.hit, p.x, p.y, this.mapRect);
    // The arrow: white with a black outline, tip at the point; it flashes while still.
    ctx.save();
    ctx.translate(p.x, p.y);
    ctx.beginPath();
    ctx.moveTo(0, 0);
    ctx.lineTo(0, 17);
    ctx.lineTo(4.5, 13);
    ctx.lineTo(8, 20);
    ctx.lineTo(11, 18.5);
    ctx.lineTo(7.5, 11.5);
    ctx.lineTo(13, 11.5);
    ctx.closePath();
    ctx.fillStyle = "#fff";
    ctx.strokeStyle = "#000";
    ctx.lineWidth = 2;
    ctx.stroke();
    ctx.fill();
    if (p.measuring) {
      roundRect(ctx, -4, 22, 52, 16, 2, "#000", "#fff", 1);
      text(ctx, "SEL REF", 22, 30, "#fff", 11, "center", 500);
    }
    ctx.restore();
    // Info box.
    const from = p.measuring && p.ref ? p.ref : s.sensors.gps.valid ? { lat: s.sensors.gps.lat, lon: s.sensors.gps.lon } : null;
    // Top left, right of the north arrow's column, where the orientation label was (Figure 5-10).
    const x = this.mapRect.x + 62, y = this.mapRect.y + 1, w = 288, h = 35;
    rect(ctx, x, y, w, h, "#000", "#9aa0a6", 1);
    const dis = from ? distance(from, ll) : NaN;
    const brg = from ? bearing(from, ll) - s.sensors.gps.magVar : NaN;
    const disTxt = isFinite(dis) ? (dis < 10 ? dis.toFixed(1) : dis < 1000 ? dis.toFixed(0) : Math.round(dis).toString()) : "___";
    const brgTxt = isFinite(brg) ? String(Math.round(((brg % 360) + 360) % 360) || 360).padStart(3, "0") + "°" : "___°";
    const elev = s.sim.hasTerrain ? Math.round(s.sim.groundFt(ll.lat, ll.lon)) : 0;
    text(ctx, "DIS", x + 5, y + 9, "#fff", 12, "left");
    runs(ctx, [[disTxt, COL.cyan, 13], ["NM", COL.cyan, 10]], x + 92, y + 14, "right");
    text(ctx, "BRG", x + 98, y + 9, "#fff", 12, "left");
    text(ctx, brgTxt, x + 166, y + 9, COL.cyan, 13, "right");
    text(ctx, "ELEV", x + 5, y + 25, "#fff", 12, "left");
    runs(ctx, [[String(Math.max(0, elev)), COL.cyan, 13], ["FT", COL.cyan, 10]], x + 92, y + 30, "right");
    text(ctx, fmtLat(ll.lat), x + w - 6, y + 9, COL.cyan, 13, "right");
    text(ctx, fmtLon(ll.lon), x + w - 6, y + 25, COL.cyan, 13, "right");
  }

  abstract softkeys(): Level;
  abstract draw(ctx: Ctx, now: number): void;
  handle(ev: GduEvent): boolean {
    return this.handleMap(ev);
  }
  menu?(): Menu | null;
  cursorActive(): boolean {
    return false;
  }
  // Set when ENT on the pointer opens a WPT information page: coming back (Go Back, CLR, ENT) shows
  // the map still panned with the pointer on that waypoint (PG p137 step 3).
  keepPointer = false;
  leave() {
    if (this.keepPointer) {
      this.keepPointer = false;
      this.pointer.lastMove = performance.now();
      return;
    }
    this.stopPointer();
  }
}

// The box beside the pointer describing what is under it: white text on black with a white border.
export function drawHitBox(ctx: Ctx, hit: PointerHit, px: number, py: number, r: { x: number; y: number; w: number; h: number }) {
  const lines = hit.lines.slice(0, 6);
  const size = 13;
  let w = 0;
  for (const l of lines) w = Math.max(w, measure(ctx, l, size, 600));
  w += 12;
  const h = lines.length * 15 + 6;
  let x = px + 14, y = py - h - 4;
  if (x + w > r.x + r.w - 2) x = px - w - 8;
  if (y < r.y + 40) y = py + 22;
  roundRect(ctx, x, y, w, h, 3, "#000", "#fff", 1.5);
  lines.forEach((l, i) => text(ctx, l, x + 6, y + 11 + i * 15, "#fff", size, "left", 600));
}

// A box with the cyan label as the map draws its orientation and status labels.
export function labelBox(ctx: Ctx, s: string, x: number, y: number, color: string = COL.cyan, size = 12) {
  const w = measure(ctx, s, size, 600) + 10;
  roundRect(ctx, x, y, w, 16, 3, "#000", color, 1);
  text(ctx, s, x + w / 2, y + 8.5, color, size, "center", 600);
  return w;
}

export function sizeOk(): void {
  void SIZE;
}
