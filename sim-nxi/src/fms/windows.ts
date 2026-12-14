// The FPL page menu's windows: Create ATK Offset Waypoint, Parallel Track, Closest Point Of FPL and
// Temperature Compensation, and the text editor for the flight plan's comment. Each draws on the MFD
// (the right-hand window column, as Direct To) or in the PFD's lower-right window slot.
import type { Sys } from "../sys/contracts";
import type { Facility, UserWaypoint } from "../nav/navdb";
import { facilityId, facilityName } from "../nav/navdb";
import { bearing, destination, distance, norm360 } from "../nav/geo";
import { COL, Ctx, SIZE, measure, rect, roundRect, text } from "../gdu/draw";
import type { GduEvent } from "../gdu/events";
import { facilitySymbol } from "../pages/ui";
import type { Fms, Ptk } from "./fms";
import { PTK_STATUS } from "./fms";
import { FplLeg, HOLD_LEGS, newLeg } from "./plan";
import { cumulative, ll, pointAt, project } from "./geom";
import { WptEntry, cityOf } from "./entry";
import { UI, box, btn, fmtCrs, fmtNm, hlText, vu } from "./ui";
import { snowflake } from "./list";

export interface FmsWindow {
  handle(ev: GduEvent): boolean;
  draw(ctx: Ctx, now: number, display: "PFD" | "MFD"): void;
}

// The frame of a window: the MFD's right-hand column (as the Direct To window) or the PFD's slot.
function frame(ctx: Ctx, display: "PFD" | "MFD", title: string, h: number): { x: number; y: number; w: number; h: number } {
  const r = display === "MFD" ? { x: 732, y: 59, w: 289, h } : { x: 720, y: 712 - h, w: 302, h };
  roundRect(ctx, r.x, r.y, r.w, r.h, 6, "#262a2b", "#b8bec2", 2);
  if (display === "PFD") {
    roundRect(ctx, r.x + 3, r.y + 3, r.w - 6, 19, 5, "#33383a");
    text(ctx, title, r.x + r.w / 2, r.y + 12, COL.cyan, 16, "center");
  } else text(ctx, title, r.x + r.w / 2, r.y + 14, UI.value, SIZE.small, "center");
  return r;
}
function cancelFooter(ctx: Ctx, r: { x: number; y: number; w: number; h: number }) {
  text(ctx, 'Press "CLR" to cancel', r.x + r.w / 2, r.y + r.h - 18, UI.value, SIZE.label, "center");
}

// ---- Along track offset ------------------------------------------------------------------------------
// The offset's limits: within the leg before (negative) or after (positive) the waypoint, within the
// distance to go when the waypoint is active, never on a leg without a length or at or after the FAF.
export function atkLimits(fms: Fms, l: FplLeg): { min: number; max: number } | null {
  const legs = fms.legs;
  const i = legs.indexOf(l);
  if (i < 0 || !l.fix || HOLD_LEGS.has(l.pt) || l.atk) return null;
  const fafIdx = legs.findIndex((x) => x.roles.includes("FAF"));
  if (fafIdx >= 0 && i >= fafIdx && (l.seg === "approach" || l.seg === "missed")) return null;
  if (l.seg === "missed") return null;
  const usable = (x: FplLeg | undefined) => !!x && x.fix !== null && ["TF", "DF", "CF", "IF", "RF", "AF"].includes(x.pt) && (x.legDist ?? 0) > 1;
  let min = 0, max = 0;
  if (usable(l) && i > 0 && l.pt !== "IF") {
    let back = (l.legDist ?? 0) - 0.5;
    if (l === fms.active) back = Math.min(back, fms.guidance.dis - 0.5);
    min = -Math.floor(back);
  }
  const n = legs[i + 1];
  if (usable(n) && !(fafIdx >= 0 && i + 1 >= fafIdx && n.seg === "approach" && i + 1 > fafIdx)) max = Math.floor((n.legDist ?? 0) - 0.5);
  if (min > -1 && max < 1) return null;
  return { min: Math.max(-999, min), max: Math.min(999, max) };
}

export class AtkWindow implements FmsWindow {
  nm: number;
  constructor(public fms: Fms, public leg: FplLeg, public lim: { min: number; max: number }, public done: () => void) {
    this.nm = lim.min <= -1 ? -1 : 1;
  }
  handle(ev: GduEvent): boolean {
    if (ev.kind === "knob") {
      if (ev.knob === "FMS_INNER" || ev.knob === "FMS_OUTER") {
        const step = ev.knob === "FMS_OUTER" ? 10 : 1;
        let v = this.nm + Math.sign(ev.delta) * step;
        if (v === 0) v = Math.sign(ev.delta);
        this.nm = Math.max(this.lim.min, Math.min(this.lim.max, v));
        if (this.nm === 0) this.nm = this.lim.max >= 1 ? 1 : -1;
        return true;
      }
      return false;
    }
    if (ev.key === "ENT") {
      createAtk(this.fms, this.leg, this.nm);
      this.done();
      return true;
    }
    if (ev.key === "CLR" || ev.key === "FMS_PUSH") {
      this.done();
      return true;
    }
    return ev.key === "MENU";
  }
  draw(ctx: Ctx, _now: number, display: "PFD" | "MFD") {
    const r = frame(ctx, display, "Create ATK Offset Waypoint", 150);
    const x = r.x + 12;
    text(ctx, this.leg.ident, x, r.y + 52, UI.cyan, SIZE.label);
    text(ctx, "Offset", x, r.y + 84, UI.value, SIZE.small);
    vu(ctx, `${this.nm > 0 ? "+" : ""}${this.nm}`, "NM", r.x + r.w - 14, r.y + 84, UI.cyan, SIZE.label, true);
    text(ctx, `${this.lim.min}NM to +${this.lim.max}NM`, x, r.y + 112, UI.dim, SIZE.small);
    cancelFooter(ctx, r);
  }
}

// Inserts the offset waypoint beside its waypoint, on the plan's path.
export function createAtk(fms: Fms, l: FplLeg, nm: number): FplLeg | null {
  const legs = fms.legs;
  const i = legs.indexOf(l);
  if (i < 0 || !l.fix) return null;
  let p: { lat: number; lon: number } | null = null;
  if (nm < 0) {
    const path = l.path.length >= 2 ? l.path : null;
    if (path) {
      const cum = cumulative(path);
      p = pointAt(path, cum, cum[cum.length - 1] + nm).p;
    }
  } else {
    const n = legs[i + 1];
    const path = n && n.path.length >= 2 ? n.path : null;
    if (path) p = pointAt(path, cumulative(path), nm).p;
  }
  if (!p) return null;
  const where = fms.fpl.locate(l);
  if (!where) return null;
  const leg = newLeg({ pt: "TF", ident: l.ident, fix: p, fac: null, seg: l.seg === "origin" || l.seg === "destination" ? "enroute" : l.seg, varDeg: l.varDeg, atk: { parent: l.ident, nm } });
  leg.block = l.block;
  if (where.owner === "origin" || where.owner === "destination") {
    if (where.owner === "origin") fms.fpl.enroute.unshift(leg);
    else fms.fpl.enroute.push(leg);
  } else where.list.splice(where.index + (nm > 0 ? 1 : 0), 0, leg);
  fms.changed();
  return leg;
}

// ---- Parallel track ------------------------------------------------------------------------------------
type PField = "dir" | "dist" | "go";
export class PtkWindow implements FmsWindow {
  field: PField;
  dir: "L" | "R" = "R";
  nm = 1;
  constructor(public fms: Fms, public done: () => void) {
    // Open on the cancel prompt when one is flown, else on the direction.
    if (fms.ptk) {
      this.dir = fms.ptk.dir;
      this.nm = fms.ptk.nm;
      this.field = "go";
    } else this.field = "dir";
  }
  // Whether the offset asked for can be flown, and if not, why.
  status(): string | null {
    if (this.fms.ptk) return null;
    const r = this.fms.ptkRange();
    return r.status;
  }
  handle(ev: GduEvent): boolean {
    if (ev.kind === "knob") {
      if (ev.knob === "FMS_OUTER") {
        if (this.fms.ptk) return true;
        const fs: PField[] = ["dir", "dist", "go"];
        this.field = fs[Math.max(0, Math.min(2, fs.indexOf(this.field) + Math.sign(ev.delta)))];
        return true;
      }
      if (ev.knob === "FMS_INNER") {
        if (this.fms.ptk) return true;
        if (this.field === "dir") this.dir = this.dir === "R" ? "L" : "R";
        else if (this.field === "dist") this.nm = Math.max(1, Math.min(99, this.nm + Math.sign(ev.delta)));
        return true;
      }
      return false;
    }
    if (ev.key === "ENT") {
      if (this.field === "dir") this.field = "dist";
      else if (this.field === "dist") this.field = "go";
      else if (this.fms.ptk) {
        this.fms.activatePtk(null);
        this.done();
      } else if (!this.status()) {
        this.fms.activatePtk({ dir: this.dir, nm: this.nm } as Ptk);
        this.done();
      }
      return true;
    }
    if (ev.key === "CLR" || ev.key === "FMS_PUSH") {
      this.done();
      return true;
    }
    return ev.key === "MENU";
  }
  draw(ctx: Ctx, _now: number, display: "PFD" | "MFD") {
    const r = frame(ctx, display, "Parallel Track", 300);
    const x = r.x + 12, w = r.w - 24;
    box(ctx, x, r.y + 34, w, 108, "Offset");
    text(ctx, "Direction", x + 8, r.y + 60, UI.value, SIZE.small);
    const dirTxt = this.dir === "R" ? "RIGHT" : "LEFT";
    const active = !!this.fms.ptk;
    const dw = measure(ctx, dirTxt, SIZE.label);
    const dx = x + w - 14;
    if (!active && this.field === "dir") text(ctx, "◂", dx - dw - 14, r.y + 60, COL.green, SIZE.small);
    hlText(ctx, dirTxt, dx, r.y + 60, COL.green, !active && this.field === "dir", SIZE.label, "right");
    text(ctx, "Distance", x + 8, r.y + 86, UI.value, SIZE.small);
    vu(ctx, String(this.nm), "NM", dx, r.y + 86, UI.cyan, SIZE.label, !active && this.field === "dist");
    const st = this.status();
    btn(ctx, active ? "Cancel Parallel Track?" : "Activate Parallel Track?", x + w / 2, r.y + 120, this.field === "go", active || !st, SIZE.label, "center");
    box(ctx, x, r.y + 160, w, 80, "Status");
    if (st) {
      const words = st.split(" ");
      const lines: string[] = [];
      let cur = "";
      for (const wd of words) {
        const t = cur ? cur + " " + wd : wd;
        if (measure(ctx, t, SIZE.small) > w - 20 && cur) {
          lines.push(cur);
          cur = wd;
        } else cur = t;
      }
      lines.push(cur);
      lines.slice(0, 3).forEach((l, i) => text(ctx, l, x + w / 2, r.y + 184 + i * 20, UI.value, SIZE.small, "center"));
    }
    cancelFooter(ctx, r);
  }
}

// ---- Closest point of the flight plan --------------------------------------------------------------------
// The point of the active plan's path nearest a reference waypoint: its bearing and distance from the
// reference; ENT creates a user waypoint there, named from the reference.
export function closestPoint(fms: Fms, ref: { lat: number; lon: number }): { p: { lat: number; lon: number }; dist: number; brg: number } | null {
  let best: { p: { lat: number; lon: number }; dist: number } | null = null;
  for (const l of fms.legs) {
    const pts = l.flown.length >= 2 ? l.flown : l.path;
    if (pts.length < 2 || l.seg === "missed") continue;
    const cum = cumulative(pts);
    const pr = project(pts, cum, ref, 0, cum[cum.length - 1]);
    const at = pointAt(pts, cum, Math.max(0, Math.min(cum[cum.length - 1], pr.s))).p;
    const d = distance(ref, at);
    if (!best || d < best.dist) best = { p: at, dist: d };
  }
  if (!best) return null;
  return { ...best, brg: bearing(ref, best.p) };
}
export class ClosestPointWindow implements FmsWindow {
  entry: WptEntry;
  ref: Facility | null = null;
  constructor(public sys: Sys, public fms: Fms, public done: () => void, public created: (u: UserWaypoint) => void) {
    this.entry = new WptEntry(sys, (f) => (this.ref = f), () => {});
    this.entry.spell("");
  }
  result() {
    return this.ref ? closestPoint(this.fms, this.ref) : null;
  }
  handle(ev: GduEvent): boolean {
    if (this.entry.busy && this.entry.handle(ev)) return true;
    if (ev.kind === "knob") {
      if (ev.knob === "FMS_INNER") {
        if (ev.delta < 0) this.entry.submenu();
        else this.entry.spell("");
        return true;
      }
      return ev.knob === "FMS_OUTER";
    }
    if (ev.key === "ENT") {
      const r = this.result();
      if (r && this.ref) {
        const db = this.sys.db;
        const base = facilityId(this.ref).slice(0, 4);
        let n = 1;
        let id = `${base}${String(n).padStart(2, "0")}`;
        while (db.find(id).some((f) => f.kind === "user")) id = `${base}${String(++n).padStart(2, "0")}`;
        const u: UserWaypoint = { kind: "user", id, lat: r.p.lat, lon: r.p.lon, comment: `${facilityId(this.ref)} ${fmtCrs(norm360(r.brg - this.sys.sim.magVar(this.ref.lat, this.ref.lon)))} ${r.dist.toFixed(1)}NM` };
        db.addUser(u);
        this.created(u);
      }
      this.done();
      return true;
    }
    if (ev.key === "CLR" || ev.key === "FMS_PUSH") {
      this.done();
      return true;
    }
    return ev.key === "MENU";
  }
  draw(ctx: Ctx, _now: number, display: "PFD" | "MFD") {
    const r = frame(ctx, display, "Closest Point Of FPL", 220);
    const x = r.x + 12, w = r.w - 24;
    box(ctx, x, r.y + 34, w, 84, "From");
    const cur = this.entry.edit.editing ? this.entry.current() : this.ref;
    if (this.entry.edit.editing) this.entry.drawIdent(ctx, x + 10, r.y + 58, SIZE.label);
    else hlText(ctx, this.ref ? facilityId(this.ref) : "______", x + 10, r.y + 58, UI.cyan, true, SIZE.label);
    if (cur) {
      facilitySymbol(ctx, cur, x + 120, r.y + 58, 7);
      text(ctx, (cityOf(cur) || "").slice(0, 16), x + 134, r.y + 58, UI.value, SIZE.small);
      text(ctx, facilityName(cur).slice(0, 26), x + 10, r.y + 86, UI.value, SIZE.small);
    }
    const res = this.result();
    const brgMag = res && this.ref ? norm360(res.brg - this.sys.sim.magVar(this.ref.lat, this.ref.lon)) : null;
    text(ctx, "BRG", x + 8, r.y + 142, UI.value, SIZE.small);
    text(ctx, fmtCrs(brgMag), x + 48, r.y + 142, UI.value, SIZE.label);
    text(ctx, "DIS", x + 136, r.y + 142, UI.value, SIZE.small);
    const [v, u] = fmtNm(res ? res.dist : null);
    vu(ctx, v, u, x + w - 6, r.y + 142, UI.value);
    cancelFooter(ctx, r);
    this.entry.drawLists(ctx, r.x - 290, r.y + 40, 280);
  }
}

// ---- Temperature compensation ----------------------------------------------------------------------------
export class TempCompWindow implements FmsWindow {
  field: "temp" | "go" = "temp";
  // The window opens on the temperature: ENT moves to 'Activate Compensation?' (or, with compensation on,
  // 'Cancel Compensation?') and ENT again does it (PG p237-238).
  constructor(public sys: Sys, public fms: Fms, public done: () => void) {}
  faf(): FplLeg | null {
    const b = this.fms.fpl.approach;
    return b?.legs.find((l) => l.roles.includes("FAF") && l.dbAlt) ?? null;
  }
  handle(ev: GduEvent): boolean {
    const r = this.sys.refs;
    if (ev.kind === "knob") {
      if (ev.knob === "FMS_INNER" && this.field === "temp") r.minimumsTempC = Math.max(-59, Math.min(59, r.minimumsTempC + Math.sign(ev.delta)));
      if (ev.knob === "FMS_OUTER") this.field = Math.sign(ev.delta) > 0 ? "go" : "temp";
      return ev.knob === "FMS_INNER" || ev.knob === "FMS_OUTER";
    }
    if (ev.key === "ENT") {
      if (this.field === "temp") this.field = "go";
      else {
        this.fms.tempComp = !this.fms.tempComp;
        // The destination the minimums' compensation is reckoned from (one temperature for the system).
        const apt = this.fms.fpl.approach?.airport;
        if (apt) {
          r.minimumsAirport = apt.ident;
          r.minimumsAirportElevFt = apt.elev ?? 0;
        }
        this.fms.changed();
        this.done();
      }
      return true;
    }
    if (ev.key === "CLR" || ev.key === "FMS_PUSH") {
      this.done();
      return true;
    }
    return ev.key === "MENU";
  }
  draw(ctx: Ctx, _now: number, display: "PFD" | "MFD") {
    const R = display === "MFD" ? { x: 712, y: 200, w: 300, h: 230 } : { x: 720, y: 482, w: 302, h: 230 };
    roundRect(ctx, R.x, R.y, R.w, R.h, 6, "#262a2b", "#b8bec2", 2);
    text(ctx, "Temperature Compensation", R.x + R.w / 2, R.y + 18, UI.value, SIZE.small, "center");
    const x = R.x + 14, w = R.w - 28;
    roundRect(ctx, x, R.y + 36, w, 140, 6, "#1d2124", "#56606a", 1);
    const b = this.fms.fpl.approach;
    const apt = b?.airport.ident ?? "____";
    const t = this.sys.refs.minimumsTempC;
    const lw = measure(ctx, "Temperature at ", SIZE.small);
    text(ctx, "Temperature at ", x + 8, R.y + 58, UI.value, SIZE.small);
    text(ctx, apt, x + 8 + lw, R.y + 58, UI.value, SIZE.label);
    vu(ctx, `${t < 0 ? "−" : ""}${Math.abs(t)}`, "°C", x + w - 10, R.y + 58, UI.cyan, SIZE.label, this.field === "temp");
    const faf = this.faf();
    if (faf && faf.dbAlt) {
      text(ctx, faf.ident, x + 8, R.y + 86, UI.value, SIZE.label);
      text(ctx, "faf", x + 90, R.y + 88, UI.value, SIZE.small);
      vu(ctx, String(faf.dbAlt.ft), "FT", x + w - 10, R.y + 86, UI.value);
      text(ctx, "Compensated ALT", x + 8, R.y + 114, UI.value, SIZE.small);
      const elev = b!.airport.elev ?? 0;
      const c = tempCompensatedFor(faf.dbAlt.ft, elev, t);
      vu(ctx, String(c), "FT", x + w - 26, R.y + 114, UI.value);
      snowflake(ctx, x + w - 14, R.y + 114, 6, UI.value);
    } else {
      text(ctx, "No approach loaded", x + w / 2, R.y + 100, UI.dim, SIZE.small, "center");
    }
    btn(ctx, this.fms.tempComp ? "Cancel Compensation?" : "Activate Compensation?", x + w / 2, R.y + 152, this.field === "go", !!faf, SIZE.label, "center");
    text(ctx, 'Press "CLR" to cancel', R.x + R.w / 2, R.y + R.h - 26, UI.value, SIZE.label, "center");
  }
}
import { tempCompensated as tempCompensatedFor } from "../pfdx/alerter";

// ---- Text entry (the flight plan comment) -----------------------------------------------------------------
// The small knob turns the character under the cursor, the large knob moves along; ENT accepts.
const CHARS = " ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789/-.";
export class TextEdit {
  chars: string[];
  at = 0;
  constructor(initial: string, public max = 20) {
    this.chars = initial.toUpperCase().slice(0, max).split("");
    if (!this.chars.length) this.chars = [" "];
    this.at = 0;
  }
  value() {
    return this.chars.join("").replace(/\s+$/, "");
  }
  // The first change clears what lies after the cursor: a new entry replaces the old text. [EST]
  private fresh = true;
  private touch() {
    if (!this.fresh) return;
    this.fresh = false;
    this.chars = this.chars.slice(0, this.at + 1);
  }
  spin(d: number) {
    this.touch();
    const c = this.chars[this.at] ?? " ";
    let i = CHARS.indexOf(c);
    if (i < 0) i = 0;
    this.chars[this.at] = CHARS[(i + Math.sign(d) + CHARS.length) % CHARS.length];
  }
  step(d: number) {
    this.at = Math.max(0, Math.min(this.max - 1, this.at + Math.sign(d)));
    while (this.chars.length <= this.at) this.chars.push(" ");
  }
  type(c: string) {
    this.touch();
    this.chars[this.at] = c === "SPC" ? " " : c;
    this.step(1);
  }
  draw(ctx: Ctx, x: number, y: number, size: number) {
    let cx = x;
    this.chars.forEach((c, i) => {
      const w = Math.max(measure(ctx, c === " " ? "_" : c, size), size * 0.5);
      if (i === this.at) rect(ctx, cx - 1, y - size * 0.62, w + 2, size * 1.24, UI.cyan);
      text(ctx, c, cx, y, i === this.at ? "#000" : UI.cyan, size);
      cx += w + 1;
    });
  }
}

export { destination, ll };
