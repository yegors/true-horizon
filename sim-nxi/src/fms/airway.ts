// Loading an airway into a flight plan (PG p194-195): the entry waypoint (the one before the highlighted
// row), the airway list (low altitude airways first, then "all" altitude ones, then high), the exit list
// (every fix of the airway, the entry greyed), and "Load?". Shared by the MFD's "FPL – Select Airway"
// page and the PFD's Select Airway window, for the active plan and for stored plans. The system
// anticipates the airway and the exit from the plan: when the highlighted waypoint lies on an airway
// through the entry, that airway and that exit come up first, and loading replaces the waypoint by
// the airway's exit.
import type { Sys } from "../sys/contracts";
import type { Airway, Facility } from "../nav/navdb";
import { bearing, distance, norm360 } from "../nav/geo";
import { COL, Ctx, SIZE, roundRect, text } from "../gdu/draw";
import type { GduEvent } from "../gdu/events";
import { FlightPlan, FplLeg, legFromFacility } from "./plan";
import { PopList, UI, btn, fmtCrs, fmtNm, hlText, notice, Confirm, vu } from "./ui";

export type AField = "airway" | "exit" | "load";

// Where an airway can go in a plan: the waypoint before the highlighted row (the entry), the enroute
// index the airway's legs go in at, and the airways through the entry. The highlighted waypoint itself
// (when it is one) is the hint for the exit.
export interface AirwaySpot {
  entry: FplLeg;
  index: number;
  airways: Airway[];
  hint: FplLeg | null;
}

export function airwaysAt(sys: Sys, l: FplLeg): Airway[] {
  if (!l.fix) return [];
  return (sys.db.airwaysByFix.get(l.ident) ?? []).filter((a) => a.fixes.some((x) => x.id === l.ident && distance(x, l.fix!) < 2));
}

export function airwaySpot(sys: Sys, p: FlightPlan, index: number, hint: FplLeg | null): AirwaySpot | null {
  if (index < 0 || index > p.enroute.length) return null;
  const before = index > 0 ? p.enroute[index - 1] : p.departure ? p.departure.legs.filter((l) => l.fix).slice(-1)[0] : p.origin;
  if (!before?.fix) return null;
  const aws = airwaysAt(sys, before).sort((a, b) => rank(a) - rank(b) || a.id.localeCompare(b.id, undefined, { numeric: true }));
  if (!aws.length) return null;
  return { entry: before, index, airways: aws, hint };
}

const rank = (a: Airway) => (/^[VT]/.test(a.id) ? 0 : /^[JQ]/.test(a.id) ? 2 : 1);

export class AirwaySelect {
  airways: Airway[];
  airway: Airway | null = null;
  exitIdx = -1;
  field: AField = "airway";
  list: PopList<string> | null = null;
  confirm: Confirm | null = null;
  constructor(public sys: Sys, public spot: AirwaySpot, public plan: () => FlightPlan, public onLoaded: (last: FplLeg) => void, public onClose: () => void, preselect?: string) {
    this.airways = [...spot.airways].sort((a, b) => rank(a) - rank(b) || a.id.localeCompare(b.id, undefined, { numeric: true }));
    // Anticipation: the airway through both the entry and the highlighted waypoint, and that exit.
    const h = spot.hint;
    if (preselect) this.airway = this.airways.find((a) => a.id === preselect) ?? null;
    if (h?.fix) {
      for (const a of this.airway ? [this.airway] : this.airways) {
        const i = a.fixes.findIndex((x) => x.id === h.ident && distance(x, h.fix!) < 2);
        if (i >= 0 && i !== this.entryIdx(a)) {
          this.airway = a;
          this.exitIdx = i;
          break;
        }
      }
    }
    if (preselect && this.airway) {
      this.field = "exit";
      this.openList();
    } else this.openList();
  }
  entryIdx(a: Airway) {
    const e = this.spot.entry;
    return a.fixes.findIndex((x) => x.id === e.ident && distance(x, e.fix!) < 2);
  }
  // The legs the selection adds: from after the entry fix to the exit, along the airway.
  seqTo(a: Airway | null, exitIdx: number): Airway["fixes"] {
    if (!a || exitIdx < 0) return [];
    const ei = this.entryIdx(a);
    if (ei < 0 || ei === exitIdx) return [];
    return ei < exitIdx ? a.fixes.slice(ei + 1, exitIdx + 1) : a.fixes.slice(exitIdx, ei).reverse();
  }
  seq() {
    return this.seqTo(this.airway, this.exitIdx);
  }
  // What the page previews: the airway and exit under the list's cursor while a list is open.
  shown(): { airway: Airway | null; exitIdx: number } {
    let airway = this.airway, exitIdx = this.exitIdx;
    if (this.list && this.field === "airway") {
      airway = this.airways.find((a) => a.id === this.list!.items[this.list!.index]) ?? airway;
      if (airway !== this.airway) exitIdx = -1;
    } else if (this.list && this.field === "exit") exitIdx = Number(this.list.items[this.list.index]);
    // With no exit yet, the next fix along the airway. [EST]
    if (airway && exitIdx < 0) {
      const ei = this.entryIdx(airway);
      exitIdx = ei >= 0 && ei + 1 < airway.fixes.length ? ei + 1 : ei - 1;
    }
    return { airway, exitIdx };
  }
  openList() {
    if (this.field === "airway") {
      this.list = new PopList(this.airways.map((a) => a.id), (s) => s, (id) => {
        const a = this.airways.find((x) => x.id === id) ?? null;
        if (a !== this.airway) this.exitIdx = -1;
        this.airway = a;
        this.list = null;
        this.field = "exit";
        this.openList();
      }, () => (this.list = null), Math.max(0, this.airway ? this.airways.indexOf(this.airway) : 0));
    } else if (this.field === "exit" && this.airway) {
      const a = this.airway;
      const ei = this.entryIdx(a);
      // Every fix of the airway, the entry fix greyed and skipped (PG Fig 5-53).
      const items = a.fixes.map((_, i) => String(i));
      const start = this.exitIdx >= 0 ? this.exitIdx : ei + 1 < a.fixes.length ? ei + 1 : Math.max(0, ei - 1);
      const list = new PopList(items, (i) => a.fixes[Number(i)].id, (i) => {
        if (Number(i) === ei) return;
        this.exitIdx = Number(i);
        this.list = null;
        this.field = "load";
      }, () => (this.list = null), start);
      list.disabled = (i) => Number(i) === ei;
      this.list = list;
    }
  }
  load() {
    const a = this.airway;
    const sq = this.seq();
    if (!a || !sq.length) return;
    const p = this.plan();
    const db = this.sys.db;
    // The highlighted waypoint, when it is the exit, is replaced by the airway's exit.
    const h = this.spot.hint;
    const last = sq[sq.length - 1];
    const replaces = !!h?.fix && h.ident === last.id && distance(h.fix, last) < 2 && p.enroute[this.spot.index] === h;
    if (p.count() + sq.length - (replaces ? 1 : 0) > 100) {
      this.confirm = notice("Flight plan is full. Remove unnecessary waypoints.", () => (this.confirm = null));
      return;
    }
    const gid = p.airwayGid++;
    const legs: FplLeg[] = [];
    for (const f of sq) {
      const fac = db.findOne(f.id, f) ?? null;
      const mv = this.sys.sim.magVar(f.lat, f.lon);
      const leg = fac ? legFromFacility(fac, "enroute", mv) : legFromFacility({ kind: "int", id: f.id, lat: f.lat, lon: f.lon, type: "E" } as Facility, "enroute", mv);
      leg.airway = { gid, name: a.id, collapsed: false };
      legs.push(leg);
    }
    // Loading an airway expands the others for review (PG p211).
    for (const l of p.enroute) if (l.airway) l.airway.collapsed = false;
    p.enroute.splice(this.spot.index, replaces ? 1 : 0, ...legs);
    this.onLoaded(legs[legs.length - 1]);
  }
  handle(ev: GduEvent): boolean {
    if (this.confirm) return this.confirm.handle(ev);
    if (this.list) {
      if (ev.kind === "key" && ev.key === "FMS_PUSH") {
        this.list = null;
        return true;
      }
      return this.list.handle(ev);
    }
    if (ev.kind === "knob") {
      if (ev.knob === "FMS_OUTER") {
        const fs: AField[] = ["airway", "exit", "load"];
        this.field = fs[Math.max(0, Math.min(2, fs.indexOf(this.field) + Math.sign(ev.delta)))];
        return true;
      }
      if (ev.knob === "FMS_INNER") {
        if (this.field !== "load") this.openList();
        return true;
      }
      return false;
    }
    if (ev.key === "ENT") {
      if (this.field === "load") this.load();
      else this.openList();
      return true;
    }
    if (ev.key === "CLR" || ev.key === "FMS_PUSH") {
      this.onClose();
      return true;
    }
    return ev.key === "MENU";
  }
  // The leg the airway adds, for the Sequence box: the exit, the course from the entry, the distance along.
  sequenceLine(pv = this.shown()): { id: string; crs: number; nm: number } | null {
    const e = this.spot.entry;
    const sq = this.seqTo(pv.airway, pv.exitIdx);
    if (!e.fix || !sq.length) return null;
    let along = 0, prev: { lat: number; lon: number } = e.fix;
    for (const f of sq) {
      along += distance(prev, f);
      prev = f;
    }
    return { id: sq[sq.length - 1].id, crs: norm360(bearing(e.fix, sq[0]) - this.sys.sim.magVar(e.fix.lat, e.fix.lon)), nm: along };
  }
}

// The PFD's Select Airway window (in the lower right window slot, where the Flight Plan window is):
// Entry, Airway, Exit, the sequence line and "Load?". [EST] layout, from the MFD page's boxes.
export function drawAirwayWindow(ctx: Ctx, a: AirwaySelect) {
  const x = 720, w = 302, h = 260, y = 712 - h;
  roundRect(ctx, x + 1, y + 1, w - 2, h - 2, 7, "#292d2c", "#b8bec2", 2);
  roundRect(ctx, x + 3, y + 3, w - 6, 19, 5, "#33383a");
  text(ctx, "Select Airway", x + w / 2, y + 12, COL.cyan, 16, "center");
  const lx = x + 12, vx = x + 100;
  text(ctx, "Entry", lx, y + 44, UI.value, SIZE.small);
  text(ctx, a.spot.entry.ident, vx, y + 44, UI.cyan, SIZE.label);
  text(ctx, "Airway", lx, y + 76, UI.value, SIZE.small);
  const awShown = a.field === "airway" && a.list ? a.list.items[a.list.index] : a.airway?.id;
  hlText(ctx, awShown ?? "______", vx, y + 76, UI.cyan, a.field === "airway", SIZE.label, "left", 90);
  text(ctx, "Exit", lx, y + 108, UI.value, SIZE.small);
  const pv = a.shown();
  const exShown = a.field === "exit" && a.list ? pv.airway?.fixes[pv.exitIdx]?.id : a.airway && a.exitIdx >= 0 ? a.airway.fixes[a.exitIdx].id : undefined;
  hlText(ctx, exShown ?? "______", vx, y + 108, UI.cyan, a.field === "exit", SIZE.label, "left", 90);
  const sl = a.sequenceLine(pv);
  if (sl) {
    text(ctx, sl.id, lx + 8, y + 150, UI.cyan, SIZE.label);
    text(ctx, fmtCrs(sl.crs), x + 190, y + 150, UI.value, SIZE.label, "right");
    const [v, u] = fmtNm(sl.nm);
    vu(ctx, v, u, x + w - 14, y + 150, UI.value, SIZE.label);
  }
  btn(ctx, "Load?", x + w / 2, y + h - 30, a.field === "load", a.seq().length > 0, SIZE.label, "center");
  // The open list to the left of the window, over the attitude.
  if (a.list) a.list.draw(ctx, x - 130, y + 4, 120, 10);
  if (a.confirm) a.confirm.draw(ctx, x - 170, y + 60);
}
