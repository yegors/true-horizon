// Procedures: the Procedures window (PROC key: activate vectors-to-final / approach / missed approach,
// select approach / arrival / departure, with the Loaded box on the MFD), and the loading pages
// "PROC – Departure Loading", "PROC – Arrival Loading", "PROC – Approach Loading" (airport, procedure,
// runway, transition, the resulting sequence, "Load?" / "Activate?", the map previewing the selection).
// The PFD loads procedures through the same steps in its window.
import type { Sys } from "../sys/contracts";
import type { Airport, Approach, Procedure } from "../nav/navdb";
import { distance, norm360 } from "../nav/geo";
import { COL, Ctx, SIZE, line, measure, rect, roundRect, text } from "../gdu/draw";
import type { GduEvent } from "../gdu/events";
import type { Level } from "../gdu/softkeys";
import { Menu } from "../gdu/menu";
import type { MfdPage } from "../mfd/mfd";
import { MapPane } from "../pages/mappane";
import { airportSymbol, scrollbar, usage } from "../pages/ui";
import type { MapCtx, MapPainter } from "../map/types";
import type { Fms } from "./fms";
import { FplLeg, HEADING_LEGS, ProcBlock, approachName, availableApproaches, buildApproach, buildArrival, buildDeparture, compile, procRunways, isLocApproach, isRnav } from "./plan";
import { tempCompensated } from "../pfdx/alerter";
import { suffixOf } from "./list";
import { WptEntry } from "./entry";
import { Confirm, PopList, UI, box, btn, fmtCrs, fmtNm, footer, hlText, richText, vu } from "./ui";
import type { App } from "../app";

export type ProcKind = "DP" | "STAR" | "APR";

// ---- The selection model (shared by the MFD pages and the PFD window) ---------------------------------
type SField = "airport" | "channel" | "proc" | "runway" | "trans" | "mins" | "minsFt" | "temp" | "load" | "activate";
type MinsSource = "OFF" | "BARO" | "TEMP COMP";
export class ProcSelect {
  airport: Airport | null = null;
  procIdx = -1;
  runway: string | null = null;
  trans: string | null = null;
  field: SField = "proc";
  list: PopList<string> | null = null;
  entry: WptEntry;
  // The MFD's Approach Loading page has the 'Approach Channel' field (PG p232): five digits, the small
  // knob sets the one under the cursor, the large knob moves the cursor, ENT looks the channel up.
  channelField = false;
  chan: { digits: number[]; pos: number } | null = null;
  // A channel that names no approach: the field shows it until the next edit. [EST]
  chanMiss: string | null = null;
  private cache: { key: string; block: ProcBlock | null } = { key: "", block: null };
  // Loading into a stored plan instead of the active one.
  applyTo: ((b: ProcBlock) => void) | null = null;
  // The Minimums box of the approach loading page: set with the approach, they go to the PFD's minimums.
  mins: { source: MinsSource; ft: number; tempC: number } = { source: "OFF", ft: 0, tempC: 0 };
  constructor(public sys: Sys, public fms: Fms, public kind: ProcKind, public onDone: (activated: boolean) => void) {
    this.entry = new WptEntry(sys, (f) => {
      if (f.kind === "airport") this.setAirport(f);
      this.field = "proc";
      this.openList();
    }, () => {}, ["airport"]);
  }
  reset(apt: Airport | null) {
    this.setAirport(apt);
    this.field = "proc";
    const r = this.sys.refs;
    this.mins = { source: r.minimumsSource, ft: r.minimumsFt || Math.round(((apt?.elev ?? 0) + 200) / 10) * 10, tempC: r.minimumsTempC };
  }
  // The procedure of this kind the plan already has at the airport: the page opens on it (its
  // procedure, runway and transition selected), as the unit shows what is loaded.
  selectLoaded() {
    const p = this.applyTo ? null : this.fms.fpl;
    const b = p ? (this.kind === "DP" ? p.departure : this.kind === "STAR" ? p.arrival : p.approach) : null;
    if (!b || !this.airport || b.airport.ident !== this.airport.ident) return;
    const i = this.procs().findIndex((x) => ("ident" in x ? x.ident : x.id) === b.procId || x === b.approach || x === b.procedure);
    if (i < 0) return;
    this.procIdx = i;
    this.runway = b.runway && this.runways().includes(b.runway) ? b.runway : null;
    this.trans = b.transition && this.transitions().includes(b.transition) ? b.transition : null;
  }
  setAirport(a: Airport | null) {
    this.airport = a;
    this.procIdx = -1;
    this.runway = null;
    this.trans = null;
    this.list = null;
    this.chan = null;
    this.chanMiss = null;
  }
  // The approach with an SBAS channel number, nearest first, and its airport.
  findChannel(n: number): { airport: Airport; approach: Approach } | null {
    const g = this.sys.sensors.gps;
    let best: { airport: Airport; approach: Approach; d: number } | null = null;
    for (const a of this.sys.db.airports) {
      for (const ap of a.approaches ?? []) {
        if (ap.sbas?.channel !== n) continue;
        const d = distance(g, a);
        if (!best || d < best.d) best = { airport: a, approach: ap, d };
      }
    }
    return best;
  }
  private acceptChannel() {
    const c = this.chan;
    if (!c) return;
    this.chan = null;
    const n = Number(c.digits.join(""));
    const hit = this.findChannel(n);
    if (!hit) {
      this.chanMiss = c.digits.join("");
      return;
    }
    this.setAirport(hit.airport);
    this.procIdx = this.procs().indexOf(hit.approach);
    if (this.procIdx < 0) return;
    // The airport and approach are selected: on to the transition.
    this.field = "trans";
    this.openList();
  }
  // What the Channel field shows.
  channelText(): string {
    if (this.chan) return this.chan.digits.join("");
    if (this.chanMiss) return this.chanMiss;
    const ap = this.proc() as Approach | null;
    return ap?.sbas?.channel ? String(ap.sbas.channel).padStart(5, "0") : "_____";
  }
  // Transitions read as the unit lists them: an approach transition that starts at an IAF says so ("HABUK iaf").
  private sfxCache = new Map<string, string>();
  transLabel(t: string | null): string | null {
    if (t === null) return null;
    if (t === "VECTORS") return "Vectors";
    const a = this.airport, p = this.proc();
    if (this.kind !== "APR" || !a || !p) return t;
    const key = `${a.ident}|${(p as Approach).ident}|${t}`;
    let s = this.sfxCache.get(key);
    if (s === undefined) {
      s = "";
      try {
        const b = buildApproach(this.sys.db, a, p as Approach, t);
        const first = b.legs.find((l) => l.fix);
        if (first && first.ident === t) s = suffixOf(first);
      } catch {
        s = "";
      }
      this.sfxCache.set(key, s);
    }
    return s ? `${t} ${s}` : t;
  }
  defaultAirport(): Airport | null {
    const p = this.fms.fpl;
    const a = this.kind === "DP" ? p.originAirport() : p.destAirport();
    if (a) return a;
    const g = this.sys.sensors.gps;
    const n = this.sys.db.nearest(this.sys.db.aptIndex, g, 1, 50);
    return n.length ? n[0].item : null;
  }
  procs(): (Procedure | Approach)[] {
    const a = this.airport;
    if (!a) return [];
    if (this.kind === "DP") return a.sids ?? [];
    if (this.kind === "STAR") return a.stars ?? [];
    return availableApproaches(a);
  }
  procLabel(p: Procedure | Approach): string {
    if ("ident" in p) return approachName(p).plain;
    return p.id;
  }
  proc(): Procedure | Approach | null {
    return this.procs()[this.procIdx] ?? null;
  }
  runways(): string[] {
    const p = this.proc();
    if (!p || this.kind === "APR" || !this.airport) return [];
    return procRunways(this.airport, p as Procedure);
  }
  transitions(): string[] {
    const p = this.proc();
    if (!p) return [];
    if (this.kind === "APR") return ["VECTORS", ...Object.keys((p as Approach).transitions)];
    const t = Object.keys((p as Procedure).enroute);
    return t;
  }
  fields(): SField[] {
    const f: SField[] = ["airport"];
    if (this.kind === "APR" && this.channelField) f.push("channel");
    f.push("proc");
    if (this.kind === "DP") f.push("runway", "trans");
    if (this.kind === "STAR") f.push("trans", "runway");
    if (this.kind === "APR") {
      f.push("trans");
      // Minimums and 'Activate?' belong to the active plan: a stored plan only loads (PG p200, p231).
      if (!this.applyTo) {
        f.push("mins");
        if (this.mins.source !== "OFF") f.push("minsFt");
        if (this.mins.source === "TEMP COMP") f.push("temp");
      }
    }
    f.push("load");
    if (this.kind === "APR" && !this.applyTo) f.push("activate");
    return f;
  }
  // The block the selection builds (cached by its key).
  block(): ProcBlock | null {
    const a = this.airport, p = this.proc();
    if (!a || !p) return null;
    const key = `${a.ident}|${this.kind}|${this.procIdx}|${this.runway}|${this.trans}`;
    if (this.cache.key === key) return this.cache.block;
    let b: ProcBlock | null = null;
    try {
      if (this.kind === "DP") b = buildDeparture(this.sys.db, a, p as Procedure, this.runway, this.trans);
      else if (this.kind === "STAR") b = buildArrival(this.sys.db, a, p as Procedure, this.trans, this.runway);
      else b = buildApproach(this.sys.db, a, p as Approach, this.trans);
      const s = this.sys;
      compile(b.legs, { gs: 120, alt: s.sensors.air.alt, magVar: (q) => s.sim.magVar(q.lat, q.lon), aircraft: null });
    } catch (e) {
      console.warn("procedure", e);
      b = null;
    }
    this.cache = { key, block: b };
    return b;
  }
  private listFor(f: SField): { items: string[]; cur: string | null; set: (v: string) => void; label?: (v: string) => string } | null {
    switch (f) {
      case "proc": {
        const ps = this.procs();
        return { items: ps.map((_, i) => String(i)), cur: this.procIdx >= 0 ? String(this.procIdx) : null, set: (v) => {
          if (Number(v) === this.procIdx) return;
          this.procIdx = Number(v);
          this.runway = null;
          this.trans = null;
        }, label: (v) => this.procLabel(ps[Number(v)]) };
      }
      case "runway":
        return { items: this.runways(), cur: this.runway, set: (v) => (this.runway = v) };
      case "trans":
        return { items: this.transitions(), cur: this.trans, set: (v) => (this.trans = v), label: (v) => this.transLabel(v) ?? v };
    }
    return null;
  }
  // The selection with the open list's highlighted choice applied: what the page previews while the
  // pilot scrolls the list (PG fig 5-79: the field, the sequence and the map follow the list).
  peek<T>(fn: () => T): T {
    if (!this.list) return fn();
    const v = this.list.items[this.list.index];
    const saved = { procIdx: this.procIdx, runway: this.runway, trans: this.trans };
    if (this.field === "proc" && Number(v) === this.procIdx) {
      // The selected procedure itself: previewed as selected.
    } else if (this.field === "proc") {
      this.procIdx = Number(v);
      this.runway = null;
      this.trans = null;
      // A departure previews from the plan's runway (or its first runway), an arrival on all runways.
      const rws = this.runways();
      if (this.kind === "DP" && rws.length) this.runway = rws.includes(this.planRunway() ?? "") ? this.planRunway() : rws[0];
    } else if (this.field === "runway") this.runway = v;
    else if (this.field === "trans") this.trans = v;
    try {
      return fn();
    } finally {
      Object.assign(this, saved);
    }
  }
  // The runway the flight plan already names at this procedure's airport.
  planRunway(): string | null {
    const p = this.fms.fpl;
    if (this.kind === "DP") return p.originAirport() === this.airport ? p.originRunway : null;
    return p.destAirport() === this.airport ? p.destRunway : null;
  }
  openList() {
    const L = this.listFor(this.field);
    if (!L) return;
    if (!L.items.length) {
      // No procedure of this kind at the airport: the cursor stays on the (empty) field. A runway or
      // transition the procedure does not need is skipped.
      if (this.field !== "proc") this.next();
      return;
    }
    // A single choice is taken without asking.
    if (L.items.length === 1) {
      L.set(L.items[0]);
      this.next();
      return;
    }
    const pr = this.field === "runway" ? this.planRunway() : null;
    const start = L.cur ? Math.max(0, L.items.indexOf(L.cur)) : pr && L.items.includes(pr) ? L.items.indexOf(pr) : this.field === "trans" && this.kind === "APR" ? Math.min(1, L.items.length - 1) : 0;
    this.list = new PopList(L.items, L.label ?? ((v) => v), (v) => {
      L.set(v);
      this.list = null;
      this.next();
    }, () => (this.list = null), start);
  }
  next() {
    const fs = this.fields();
    const i = fs.indexOf(this.field);
    this.field = fs[Math.min(fs.length - 1, i + 1)];
    if (this.field !== "load" && this.field !== "activate" && !this.isMinsField(this.field)) this.openList();
  }
  isMinsField(f: SField) {
    return f === "mins" || f === "minsFt" || f === "temp";
  }
  private spinMins(d: number) {
    const m = this.mins;
    if (this.field === "mins") {
      const order: MinsSource[] = ["OFF", "BARO", "TEMP COMP"];
      m.source = order[(order.indexOf(m.source) + (d > 0 ? 1 : 2)) % 3];
    } else if (this.field === "minsFt") m.ft = Math.max(0, Math.min(16000, m.ft + Math.sign(d) * 10));
    else if (this.field === "temp") m.tempC = Math.max(-59, Math.min(59, m.tempC + Math.sign(d)));
  }
  // The minimums set here become the PFD's (References window), with TEMP COMP's airport.
  private applyMins() {
    if (this.kind !== "APR" || this.applyTo) return;
    const r = this.sys.refs;
    const a = this.airport;
    r.minimumsSource = this.mins.source;
    if (this.mins.source !== "OFF") r.minimumsFt = this.mins.ft;
    if (this.mins.source === "TEMP COMP" && a) {
      r.minimumsTempC = this.mins.tempC;
      r.minimumsAirport = a.ident;
      r.minimumsAirportElevFt = a.elev ?? 0;
    }
  }
  load(activate: boolean) {
    const b = this.block();
    if (!b) return;
    // A copy, so the preview cache is not shared with the plan.
    this.cache.key = "";
    if (this.applyTo) {
      this.applyTo(b);
      this.onDone(false);
      return;
    }
    if (this.kind === "DP") this.fms.loadDeparture(b);
    else if (this.kind === "STAR") this.fms.loadArrival(b);
    else {
      this.applyMins();
      this.fms.loadApproach(b, activate);
    }
    this.onDone(activate);
  }
  handle(ev: GduEvent): boolean {
    if (this.list) return this.list.handle(ev);
    if (this.entry.busy) {
      if (this.entry.handle(ev)) return true;
    }
    if (this.chan) {
      const c = this.chan;
      if (ev.kind === "knob") {
        if (ev.knob === "FMS_INNER") c.digits[c.pos] = (c.digits[c.pos] + Math.sign(ev.delta) + 10) % 10;
        else if (ev.knob === "FMS_OUTER") c.pos = Math.max(0, Math.min(4, c.pos + Math.sign(ev.delta)));
        return ev.knob === "FMS_INNER" || ev.knob === "FMS_OUTER";
      }
      const k = ev.key as string;
      if (/^CHAR_[0-9]$/.test(k)) {
        c.digits[c.pos] = Number(k.slice(5));
        c.pos = Math.min(4, c.pos + 1);
        return true;
      }
      if (ev.key === "ENT") {
        this.acceptChannel();
        return true;
      }
      if (ev.key === "CLR") {
        this.chan = null;
        return true;
      }
      return false;
    }
    if (ev.kind === "knob") {
      if (ev.knob === "FMS_OUTER") {
        const fs = this.fields();
        const i = Math.max(0, Math.min(fs.length - 1, fs.indexOf(this.field) + Math.sign(ev.delta)));
        this.field = fs[i];
        return true;
      }
      if (ev.knob === "FMS_INNER") {
        if (this.field === "airport") {
          if (ev.delta < 0) this.entry.submenu();
          else this.entry.spell("");
          return true;
        }
        if (this.field === "channel") {
          // The first click starts the edit on the first digit (the shown channel, else zeros).
          const t = this.channelText();
          const digits = /^\d{5}$/.test(t) ? [...t].map(Number) : [0, 0, 0, 0, 0];
          this.chanMiss = null;
          this.chan = { digits, pos: 0 };
          return true;
        }
        if (this.isMinsField(this.field)) {
          this.spinMins(ev.delta);
          return true;
        }
        if (this.field !== "load" && this.field !== "activate") this.openList();
        return true;
      }
      return false;
    }
    if (ev.key === "ENT") {
      if (this.field === "load") this.load(false);
      else if (this.field === "activate") this.load(true);
      else if (this.field === "airport") {
        this.field = "proc";
        this.openList();
      } else if (this.field === "channel") {
        this.field = "proc";
        this.openList();
      } else if (this.isMinsField(this.field)) {
        // ENT moves on: from the source past the value and temperature it does not use, to Load?.
        this.next();
      } else this.openList();
      return true;
    }
    return false;
  }
}

// ---- Preview on the map ----------------------------------------------------------------------------------
let previewBlock: ProcBlock | null = null;
export const previewPainter: MapPainter = {
  draw(ctx: CanvasRenderingContext2D, mc: MapCtx, phase) {
    if (phase !== "over" || mc.view.owner !== "MFD_PROC" || !previewBlock) return;
    const b = previewBlock;
    ctx.save();
    ctx.lineCap = "round";
    ctx.lineJoin = "round";
    let prev: [number, number] | null = null;
    for (const l of b.legs) {
      if (l.seg === "missed") continue;
      const pts = l.flown.length >= 2 ? l.flown : l.path;
      if (pts.length >= 2) {
        ctx.beginPath();
        pts.forEach((p, i) => {
          const [x, y] = mc.toScreen(p[0], p[1]);
          if (i === 0) {
            if (prev) ctx.moveTo(prev[0], prev[1]), ctx.lineTo(x, y);
            else ctx.moveTo(x, y);
          } else ctx.lineTo(x, y);
        });
        ctx.strokeStyle = "#ffffff";
        ctx.lineWidth = 3;
        ctx.stroke();
        const e = pts[pts.length - 1];
        prev = mc.toScreen(e[0], e[1]);
      }
    }
    for (const l of b.legs) {
      if (l.seg === "missed" || !l.fix) continue;
      const [x, y] = mc.toScreen(l.fix.lat, l.fix.lon);
      ctx.fillStyle = "#ffffff";
      ctx.beginPath();
      ctx.arc(x, y, 3.5, 0, Math.PI * 2);
      ctx.fill();
      text(ctx, l.ident, x + 8, y - 10, "#000", SIZE.tiny, "left", 600);
      const w = ctx.measureText(l.ident).width;
      rect(ctx, x + 6, y - 18, w + 4, 16, "#ffffff");
      text(ctx, l.ident, x + 8, y - 10, "#000", SIZE.tiny, "left", 600);
    }
    ctx.restore();
  },
};
export function ensurePainter(sys: Sys) {
  const list = (sys.ext.mapPainters ??= []);
  if (!list.includes(previewPainter)) list.push(previewPainter);
}

// A leg identifier as the plan lists it: an altitude-terminated leg ("2000FT") with its unit small,
// then the role suffix ("faf", "map"). Returns the width drawn.
export function drawLegIdent(ctx: Ctx, l: FplLeg, x: number, y: number, color: string, size: number): number {
  const m = /^(\d+)FT$/.exec(l.ident);
  let w: number;
  if (m) {
    const us = Math.round(size * 0.72);
    text(ctx, m[1], x, y, color, size);
    const nw = measure(ctx, m[1], size);
    text(ctx, "FT", x + nw, y + size * 0.12, color, us);
    w = nw + measure(ctx, "FT", us);
  } else {
    text(ctx, l.ident, x, y, color, size);
    w = measure(ctx, l.ident, size);
  }
  const sfx = suffixOf(l);
  if (sfx) {
    text(ctx, sfx, x + w + 4, y + 1, UI.value, size - 3);
    w += 4 + measure(ctx, sfx, size - 3);
  }
  return w;
}
// The Sequence box: ident, DTK (or "hdg nnn°" for a heading leg, PG p225) and the leg's distance.
export function drawSequence(ctx: Ctx, legs: FplLeg[], x: number, y: number, w: number, rows: number, size: number = SIZE.small) {
  legs.slice(0, rows).forEach((l, i) => {
    const yy = y + i * 21;
    drawLegIdent(ctx, l, x + 10, yy, UI.cyan, size);
    if (HEADING_LEGS.has(l.pt)) text(ctx, `hdg ${fmtCrs(l.courseMag ?? null)}`, x + 185, yy, UI.value, size, "right");
    else if (l.dtkMag !== null && (l.legDist ?? 0) > 0.05) text(ctx, fmtCrs(l.dtkMag), x + 185, yy, UI.value, size, "right");
    // A leg that ends where the pilot (MANSEQ) or ATC (a heading leg) ends it has no length to show.
    const open = l.pt === "VM" || l.pt === "FM" || (HEADING_LEGS.has(l.pt) && !/FT$/.test(l.ident));
    if ((l.legDist ?? 0) > 0.05 && !open) {
      const [v, u] = fmtNm(l.legDist);
      vu(ctx, v, u, x + w - 14, yy, UI.value, size);
    }
  });
  if (legs.length > rows) scrollbar(ctx, x + w - 8, y - 10, rows * 21, legs.length, rows, 0);
}

// ---- MFD loading pages ---------------------------------------------------------------------------------
const PAGE_NAME: Record<ProcKind, string> = { DP: "Departure Loading", STAR: "Arrival Loading", APR: "Approach Loading" };
export class ProcLoadPage implements MfdPage {
  group = "PROC" as const;
  hidden = true;
  name: string;
  sel: ProcSelect;
  map: MapPane;
  cursor = true;
  constructor(public app: App, public fms: Fms, public kind: ProcKind, private pages: () => Record<ProcKind, ProcLoadPage>) {
    this.name = PAGE_NAME[kind];
    this.sel = new ProcSelect(app.sys, fms, kind, (activated) => {
      previewBlock = null;
      void activated;
      if (this.sel.applyTo) {
        app.mfd.back();
        return;
      }
      const p = app.mfd.find("FPL", "Active Flight Plan");
      if (p) app.mfd.show(p);
    });
    this.map = new MapPane(app.sys, "MFD_PROC", 10);
    this.sel.channelField = kind === "APR";
  }
  title() {
    return `PROC – ${this.name}`;
  }
  open(airport: Airport | null, procIndex = -1, field: SField = "proc", applyTo: ((b: ProcBlock) => void) | null = null) {
    this.sel.applyTo = applyTo;
    this.sel.reset(airport ?? this.sel.defaultAirport());
    if (procIndex >= 0) this.sel.procIdx = procIndex;
    else this.sel.selectLoaded();
    this.sel.field = field;
    this.cursor = true;
    if (field !== "load") this.sel.openList();
    // Switching between the loading pages keeps "Go Back" pointing at the page before them.
    this.app.mfd.show(this, this.app.mfd.current.group !== "PROC");
  }
  cursorActive() {
    return this.cursor;
  }
  enter() {
    ensurePainter(this.app.sys);
  }
  leave() {
    previewBlock = null;
  }
  softkeys(): Level {
    const go = (k: ProcKind) => () => this.pages()[k].open(null);
    const out: Level = new Array(12).fill(null);
    out[4] = { label: "DP", press: go("DP"), selected: () => this.kind === "DP" };
    out[5] = { label: "STAR", press: go("STAR"), selected: () => this.kind === "STAR" };
    out[6] = { label: "APR", press: go("APR"), selected: () => this.kind === "APR" };
    out[10] = { label: "Go Back", press: () => this.app.mfd.back() };
    return out;
  }
  menu(): Menu | null {
    if (this.kind !== "APR") return null;
    return new Menu("Page Menu", [
      { label: "Load & Activate Approach", enabled: !!this.sel.block(), action: () => this.sel.load(true) },
      { label: "Load Approach", enabled: !!this.sel.block(), action: () => this.sel.load(false) },
    ]);
  }
  handle(ev: GduEvent): boolean {
    if (ev.kind === "key" && ev.key === "FMS_PUSH") {
      // The push leaves an open list (or a channel edit) with the cursor still on the field.
      if (this.sel.list) this.sel.list = null;
      else if (this.sel.chan) this.sel.chan = null;
      else if (this.sel.entry.busy) this.sel.entry.handle(ev);
      else this.cursor = !this.cursor;
      return true;
    }
    if (ev.kind === "knob" && ev.knob === "RANGE") {
      this.map.zoom(ev.delta);
      return true;
    }
    if (!this.cursor) return false;
    if (ev.kind === "key" && ev.key === "CLR" && !this.sel.list && !this.sel.entry.busy && !this.sel.chan) {
      this.app.mfd.back();
      return true;
    }
    return this.sel.handle(ev);
  }
  draw(ctx: Ctx, now: number) {
    const s = this.app.sys;
    rect(ctx, 151, 55, 873, 683, UI.bg);
    this.sel.peek(() => this.drawPanel(ctx, now));
    // Pop-up list under the field it belongs to: as narrow as its longest choice.
    const sel = this.sel;
    if (sel.list) {
      const x = 744, w = 275;
      const fy = (this.fieldYs[sel.field] ?? this.fieldYs.proc ?? 64) + 32;
      let lw = 0;
      for (const it of sel.list.items) lw = Math.max(lw, measure(ctx, sel.list.label(it), SIZE.label));
      lw = Math.min(w - 16, lw + 30);
      const rows = Math.max(1, Math.min(12, sel.list.items.length, Math.floor((738 - fy - 10) / (SIZE.label + 5))));
      sel.list.draw(ctx, x + 8, fy, lw, rows, SIZE.label);
    }
    sel.entry.drawLists(ctx, 744 - 290, 64, 280);
  }
  private fieldYs: Partial<Record<SField, number>> = {};
  private drawPanel(ctx: Ctx, now: number) {
    const s = this.app.sys;
    const b = this.sel.block();
    previewBlock = b;
    ensurePainter(s);
    // Map: centred on the procedure (or the airport).
    const a = this.sel.airport;
    let center = a ? { lat: a.lat, lon: a.lon } : s.sensors.gps;
    if (b) {
      const fixes = b.legs.filter((l) => l.fix && l.seg !== "missed").map((l) => l.fix!);
      if (fixes.length) {
        const lat = fixes.reduce((t, f) => t + f.lat, 0) / fixes.length;
        const lon = fixes.reduce((t, f) => t + f.lon, 0) / fixes.length;
        center = { lat, lon };
      }
    }
    this.map.rect = { x: 151, y: 55, w: 590, h: 683 };
    this.map.draw(ctx, this.map.view(center), now);
    // Right panel.
    const x = 744, w = 275;
    let y = 64;
    const sel = this.sel;
    const cur = this.cursor;
    box(ctx, x, y, w, 80, "Airport");
    if (sel.entry.edit.editing) sel.entry.drawIdent(ctx, x + 10, y + 18);
    else hlText(ctx, a ? a.ident : "____", x + 10, y + 18, UI.cyan, cur && sel.field === "airport", SIZE.label, "left", 60);
    if (a) {
      airportSymbol(ctx, a, x + 120, y + 18, 7);
      text(ctx, usage(a), x + 140, y + 18, UI.value, SIZE.small);
      text(ctx, a.name.slice(0, 30), x + 10, y + 42, UI.cyan, SIZE.small);
      text(ctx, (a.city ?? "").slice(0, 30), x + 10, y + 62, UI.cyan, SIZE.small);
    }
    y += 92;
    if (this.kind === "APR") {
      box(ctx, x, y, w, 40, "Approach Channel");
      const ap = sel.proc() as Approach | null;
      text(ctx, "Channel", x + 10, y + 20, UI.value, SIZE.small);
      const ct = sel.channelText();
      if (sel.chan) {
        // Editing: the digit under the cursor inverse.
        let cx = x + 80;
        sel.chan.digits.forEach((d, i) => {
          const ch = String(d);
          const cw = measure(ctx, ch, SIZE.label);
          if (i === sel.chan!.pos) rect(ctx, cx - 1, y + 20 - SIZE.label * 0.62, cw + 2, SIZE.label * 1.24, UI.cyan);
          text(ctx, ch, cx, y + 20, i === sel.chan!.pos ? "#000" : UI.cyan, SIZE.label);
          cx += cw;
        });
      } else hlText(ctx, ct, x + 80, y + 20, UI.cyan, cur && sel.field === "channel", SIZE.label);
      text(ctx, "ID", x + 160, y + 20, UI.value, SIZE.small);
      text(ctx, !sel.chan && !sel.chanMiss && ap?.sbas?.ref ? ap.sbas.ref : "____", x + 190, y + 20, UI.cyan, SIZE.label);
      y += 52;
    }
    const pname = this.kind === "DP" ? "Departure" : this.kind === "STAR" ? "Arrival" : "Approach";
    const procY = y;
    box(ctx, x, y, w, 40, pname);
    const p = sel.proc();
    // With its list open, the field shows the list's choice, highlighted across the box.
    const wide = (f: SField) => (sel.list && sel.field === f ? w - 24 : 0);
    hlText(ctx, p ? sel.procLabel(p) : "______", x + 10, y + 20, UI.cyan, cur && sel.field === "proc", SIZE.label, "left", wide("proc"));
    y += 52;
    const fieldBox = (f: SField, title: string, v: string | null) => {
      const yy = y;
      box(ctx, x, y, w, 40, title);
      hlText(ctx, v ?? "______", x + 10, y + 20, UI.cyan, cur && sel.field === f, SIZE.label, "left", wide(f));
      y += 52;
      return yy;
    };
    const ys: Partial<Record<SField, number>> = { proc: procY };
    for (const f of sel.fields()) {
      if (f === "runway") ys.runway = fieldBox("runway", "Runway", sel.runway);
      if (f === "trans") ys.trans = fieldBox("trans", "Transition", sel.transLabel(sel.trans));
    }
    if (this.kind === "APR" && !sel.applyTo) {
      const ap = p as Approach | null;
      ys.mins = y;
      box(ctx, x, y, w, 58, "Minimums");
      const m = sel.mins;
      const src = m.source === "OFF" ? "Off" : m.source;
      const onSrc = cur && sel.field === "mins" && !sel.list;
      // PG Fig 5-77: the source between cyan arrows.
      text(ctx, "◂", x + 8, y + 18, UI.cyan, SIZE.small);
      const sw = hlText(ctx, src, x + 20, y + 18, UI.cyan, onSrc, SIZE.label);
      text(ctx, "▸", x + 24 + sw, y + 18, UI.cyan, SIZE.small);
      if (m.source !== "OFF") vu(ctx, String(m.ft), "FT", x + w - 12, y + 18, UI.cyan, SIZE.label, cur && sel.field === "minsFt");
      else vu(ctx, "_____", "FT", x + w - 12, y + 18, UI.value, SIZE.label);
      const tl = `TEMP At ${a?.ident ?? "____"}`;
      text(ctx, tl, x + 8, y + 42, UI.value, SIZE.tiny);
      const tc = m.source === "TEMP COMP";
      const tw = ctx.measureText(tl).width;
      vu(ctx, tc ? `${m.tempC < 0 ? "−" : ""}${Math.abs(m.tempC)}` : "___", "°C", x + 30 + tw + 50, y + 42, tc ? UI.cyan : UI.value, SIZE.small, cur && sel.field === "temp");
      vu(ctx, tc && a ? String(tempCompensated(m.ft, a.elev ?? 0, m.tempC)) : "_____", "FT", x + w - 12, y + 42, UI.value, SIZE.small);
      y += 70;
    }
    if (this.kind === "APR") {
      // PG Fig 5-77: the box is there for every approach; dashes when it has no localizer.
      const ap = p as Approach | null;
      const loc = b && ap && isLocApproach(ap) ? this.fms.approachLoc(b) : null;
      box(ctx, x, y, w, 40, "Primary Frequency");
      text(ctx, loc ? loc.id : "______", x + 10, y + 20, UI.cyan, SIZE.label);
      if (loc) text(ctx, loc.freq.toFixed(2), x + w - 14, y + 20, UI.cyan, SIZE.label, "right");
      else {
        roundRect(ctx, x + w - 86, y + 9, 72, 22, 9, undefined, UI.freqEdge, 1);
        text(ctx, "___.__", x + w - 50, y + 20, UI.value, SIZE.label, "center");
      }
      y += 52;
    }
    // Sequence: the legs the selection makes, missed approach included (PG figs 5-72, 5-76).
    const notGps = this.kind === "APR" && !!p && !isRnav(p as Approach);
    const seqH = Math.max(60, 690 - y - 40 - (notGps ? 12 : 0));
    box(ctx, x, y, w, seqH, "Sequence");
    if (b) drawSequence(ctx, b.legs, x, y + 18, w, Math.floor((seqH - 14) / 21));
    y += seqH + 18 + (notGps ? 12 : 0);
    // An approach whose final course GPS may not fly (ILS, LOC, VOR...): GPS takes the aircraft to it,
    // the final is flown on the NAV receiver.
    if (notGps) text(ctx, "NOT APPROVED FOR GPS", x + w / 2, y - 21, UI.value, SIZE.small, "center");
    // PG Figs 5-73/5-77: "Load?" alone, centred; an approach for the active plan "Load? or Activate?".
    if (this.kind === "APR" && !sel.applyTo) {
      const lw = measure(ctx, "Load?", SIZE.label) + 14, aw = measure(ctx, "Activate?", SIZE.label) + 14, ow = measure(ctx, "or", SIZE.small) + 16;
      const x0 = x + (w - lw - ow - aw) / 2;
      btn(ctx, "Load?", x0, y, cur && sel.field === "load", !!b);
      text(ctx, "or", x0 + lw + ow / 2, y, UI.value, SIZE.small, "center");
      btn(ctx, "Activate?", x0 + lw + ow, y, cur && sel.field === "activate", !!b);
    } else btn(ctx, "Load?", x + w / 2, y, cur && sel.field === "load", !!b, SIZE.label, "center");
    this.fieldYs = ys;
  }
}

// ---- The Procedures window (options) -----------------------------------------------------------------
type Opt = { label: string; enabled: () => boolean; run: () => void };
export class ProcMenu {
  index = 0;
  opts: Opt[];
  // Reactivating the approach being flown, before the MAP, asks first (PG p478).
  confirm: Confirm | null = null;
  constructor(public sys: Sys, public fms: Fms, public display: "PFD" | "MFD", select: (k: ProcKind) => void, public close: () => void) {
    const f = fms;
    const apr = () => f.fpl.approach;
    this.opts = [
      { label: "Activate Vector-to-Final", enabled: () => !!apr()?.legs.some((l) => l.roles.includes("FAF")), run: () => f.activateVtf() },
      { label: "Activate Approach", enabled: () => !!apr(), run: () => f.activateApproach() },
      { label: "Activate Missed Approach", enabled: () => !!apr() && !!f.active && (f.active.seg === "approach" || f.vtf) && apr()!.legs.some((l) => l.seg === "missed"), run: () => f.activateMissed() },
      { label: "Select Approach", enabled: () => true, run: () => select("APR") },
      { label: "Select Arrival", enabled: () => true, run: () => select("STAR") },
      { label: "Select Departure", enabled: () => true, run: () => select("DP") },
    ];
    // Default: Activate Approach when one is loaded but not active, else Select Approach.
    const a = apr();
    const activeOnIt = a && f.active && a.legs.includes(f.active);
    this.index = a && !activeOnIt ? 1 : 3;
  }
  handle(ev: GduEvent): boolean {
    if (ev.kind === "knob" && (ev.knob === "FMS_INNER" || ev.knob === "FMS_OUTER")) {
      const n = this.opts.length;
      let i = this.index;
      for (let k = 0; k < n; k++) {
        i = Math.max(0, Math.min(n - 1, i + Math.sign(ev.delta)));
        if (this.opts[i].enabled()) break;
      }
      if (this.opts[i].enabled()) this.index = i;
      return true;
    }
    if (this.confirm) return this.confirm.handle(ev) || ev.kind === "key";
    if (ev.kind === "key") {
      if (ev.key === "ENT") {
        const o = this.opts[this.index];
        if (o.enabled() && o.label === "Activate Approach" && this.flyingApproach()) {
          this.confirm = new Confirm("Are you sure you want to discontinue the current approach?", ["OK", "CANCEL"], (b) => {
            this.confirm = null;
            if (b === "OK") {
              this.close();
              o.run();
            }
          }, () => (this.confirm = null));
          return true;
        }
        if (o.enabled()) {
          this.close();
          o.run();
        }
        return true;
      }
      if (ev.key === "CLR" || ev.key === "PROC" || ev.key === "FMS_PUSH") {
        this.close();
        return true;
      }
    }
    return ev.kind === "knob" && (ev.knob === "FMS_INNER" || ev.knob === "FMS_OUTER");
  }
  // The approach is active and its MAP not yet passed (not in the missed approach, not suspended there).
  private flyingApproach(): boolean {
    const f = this.fms;
    const a = f.active;
    return !!a && !!f.fpl.approach && (a.seg === "approach" || f.vtf) && !f.missedActive && !f.susp;
  }
  draw(ctx: Ctx) {
    this.drawMenu(ctx);
    if (this.confirm) {
      if (this.display === "MFD") this.confirm.draw(ctx, 854, 330, 320);
      else this.confirm.draw(ctx, 871, 601, 296);
    }
  }
  private drawMenu(ctx: Ctx) {
    if (this.display === "MFD") {
      // PG Fig 5-76 (scaled 0.549): a grey window x 684-1024, y 56-725 with a light edge; dark
      // "Options" and "Loaded" boxes inset 18 px; options at a 29.5 px pitch; label/value pairs every
      // 60 px.
      const x = 684, y = 56, w = 341, h = 669;
      roundRect(ctx, x + 1, y + 1, w - 2, h - 2, 6, "#474b4e", "#a9adb0", 2);
      text(ctx, "Procedures", x + w / 2, y + 19, UI.value, SIZE.label, "center");
      box(ctx, x + 18, y + 32, 304, 202, "Options", "#262a2d", 15);
      this.opts.forEach((o, i) => hlText(ctx, o.label, x + 25, y + 66 + i * 29.5, o.enabled() ? UI.value : UI.dim, i === this.index, SIZE.label));
      box(ctx, x + 18, y + 247, 304, 206, "Loaded", "#262a2d", 15);
      const p = this.fms.fpl;
      const name = (b: ProcBlock | null) => (b ? b.header.replace(/^[A-Za-z]+ – /, "") : "____");
      const rows: [string, string][] = [["Approach:", name(p.approach)], ["Arrival:", name(p.arrival)], ["Departure:", name(p.departure)]];
      rows.forEach(([l, v], i) => {
        text(ctx, l, x + 25, y + 281 + i * 60, UI.value, SIZE.small);
        richText(ctx, v.slice(0, 30), x + 25, y + 309 + i * 60, UI.value, SIZE.label);
      });
      footer(ctx, 'Press the "PROC" key to', x + w / 2, y + 611);
      footer(ctx, "view the previous page", x + w / 2, y + 635);
    } else {
      const x = 720, y = 490, w = 302, h = 222;
      roundRect(ctx, x + 1, y + 1, w - 2, h - 2, 7, "#292d2c", "#b8bec2", 2);
      roundRect(ctx, x + 3, y + 3, w - 6, 19, 5, "#33383a");
      text(ctx, "Procedures", x + w / 2, y + 12, COL.cyan, 16, "center");
      line(ctx, x + 3, y + 22, x + w - 3, y + 22, "#8a9094", 1);
      this.opts.forEach((o, i) => hlText(ctx, o.label, x + 14, y + 40 + i * 31, o.enabled() ? UI.value : UI.dim, i === this.index, SIZE.body));
    }
  }
}

// ---- PFD procedure loading (in the PFD window slot) ---------------------------------------------------
export class PfdProcLoad {
  sel: ProcSelect;
  constructor(public sys: Sys, public fms: Fms, kind: ProcKind, public close: () => void) {
    this.sel = new ProcSelect(sys, fms, kind, () => close());
    this.sel.reset(this.sel.defaultAirport());
    this.sel.selectLoaded();
    this.sel.openList();
  }
  handle(ev: GduEvent): boolean {
    if (ev.kind === "key" && (ev.key === "CLR" || ev.key === "FMS_PUSH") && !this.sel.list && !this.sel.entry.busy) {
      this.close();
      return true;
    }
    if (ev.kind === "key" && ev.key === "PROC") {
      this.close();
      return true;
    }
    return this.sel.handle(ev) || ev.kind === "knob";
  }
  draw(ctx: Ctx) {
    const sel = this.sel;
    const x = 720, w = 302, h = sel.kind === "APR" ? 330 : 300, y = 712 - h;
    roundRect(ctx, x + 1, y + 1, w - 2, h - 2, 7, "#292d2c", "#b8bec2", 2);
    roundRect(ctx, x + 3, y + 3, w - 6, 19, 5, "#33383a");
    const t = sel.kind === "DP" ? "Departure Selection" : sel.kind === "STAR" ? "Arrival Selection" : "Approach Selection";
    text(ctx, t, x + w / 2, y + 12, COL.cyan, 16, "center");
    let yy = y + 40;
    const a = sel.airport;
    text(ctx, "Airport", x + 10, yy, UI.value, SIZE.small);
    if (sel.entry.edit.editing) sel.entry.drawIdent(ctx, x + 110, yy);
    else hlText(ctx, a ? a.ident : "____", x + 110, yy, UI.cyan, sel.field === "airport", SIZE.label);
    yy += 28;
    const p = sel.proc();
    const ys: Partial<Record<SField, number>> = {};
    ys.proc = yy;
    text(ctx, sel.kind === "APR" ? "Approach" : sel.kind === "DP" ? "Departure" : "Arrival", x + 10, yy, UI.value, SIZE.small);
    hlText(ctx, p ? sel.procLabel(p) : "______", x + 110, yy, UI.cyan, sel.field === "proc" && !sel.list, SIZE.label);
    yy += 28;
    for (const f of sel.fields()) {
      if (f === "runway" || f === "trans") {
        ys[f] = yy;
        text(ctx, f === "runway" ? "Runway" : "Transition", x + 10, yy, UI.value, SIZE.small);
        const v = f === "runway" ? sel.runway : sel.transLabel(sel.trans);
        hlText(ctx, v ?? "______", x + 110, yy, UI.cyan, sel.field === f && !sel.list, SIZE.label);
        yy += 28;
      }
      if (f === "mins") {
        const m = sel.mins;
        text(ctx, "Minimums", x + 10, yy, UI.value, SIZE.small);
        hlText(ctx, m.source === "OFF" ? "Off" : m.source, x + 110, yy, UI.cyan, sel.field === "mins", SIZE.label);
        if (m.source !== "OFF") vu(ctx, String(m.ft), "FT", x + w - 10, yy, UI.cyan, SIZE.label, sel.field === "minsFt");
        yy += 28;
        if (m.source === "TEMP COMP") {
          text(ctx, `TEMP At ${a?.ident ?? ""}`, x + 10, yy, UI.value, SIZE.small);
          vu(ctx, `${m.tempC < 0 ? "−" : ""}${Math.abs(m.tempC)}`, "°C", x + w - 10, yy, UI.cyan, SIZE.label, sel.field === "temp");
          yy += 28;
        }
      }
    }
    const b = sel.block();
    if (b) {
      const legs = b.legs.filter((l) => l.seg !== "missed" && l.fix).slice(0, 4);
      text(ctx, legs.map((l) => l.ident).join(" ") + (b.legs.length > 4 ? " …" : ""), x + 10, yy, UI.value, SIZE.small);
    }
    btn(ctx, "Load?", x + 14, y + h - 22, sel.field === "load", !!b);
    if (sel.kind === "APR") btn(ctx, "Activate?", x + w - 14, y + h - 22, sel.field === "activate", !!b, SIZE.label, "right");
    if (sel.list) sel.list.draw(ctx, x + 100, Math.min((ys[sel.field] ?? yy) + 12, 712 - 8 * 22 - 10), w - 104, 8, SIZE.label);
    sel.entry.drawLists(ctx, x - 284, y, 276);
  }
}

export { distance, norm360 };
