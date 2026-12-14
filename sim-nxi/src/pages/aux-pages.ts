// The Aux pages other than System Setup: Trip Planning, Utility, GPS Status, XM Radio, System Status
// and Databases.
import type { App } from "../app";
import type { Sys } from "../sys/contracts";
import type { Level } from "../gdu/softkeys";
import type { GduEvent } from "../gdu/events";
import type { Facility } from "../nav/navdb";
import { facilityId } from "../nav/navdb";
import { Menu, type MenuItem } from "../gdu/menu";
import { InfoPage, key, mapOptKey } from "./base";
import { DATE_DMY, Field, HHHMMSS, HHMM, HHMMSS, NumberEdit, SlotEdit, dateToSlots, drawNumberEdit, drawSlotEdit, numberField, optionField, secsToSlots, slotField, slotsToDate, slotsToSecs } from "./fields";
import { waypointField } from "./wptfield";
import { WptEntry } from "../fms/entry";
import { Dropdown } from "./dropdown";
import { IdentEdit, identField } from "./ident";
import { MapPane, dashedLine } from "./mappane";
import { Ctx, SIZE, line, measure, rect, text, roundRect, poly } from "../gdu/draw";
import { UI, box, button, checkbox, field, fmtAlt, fmtClock, fmtDate, fmtDistance, fmtDur, fmtLatPos, fmtLonPos, fuelUnit, option, pageBackground, scrollFirst, scrollbar, speedUnit, toFuel, toSpeed, toTemp, tempUnit, valueUnit, magVar, fmtBearing, localOffsetMin } from "./ui";
import { fuelOnBoard, gridMora } from "./databar";
import { sunTimes, charts } from "./charts";
import { cardInserted } from "../fms/sdcard";
import { bearing, distance, norm360, pad, DEG } from "../nav/geo";

const lab = (ctx: Ctx, s: string, x: number, y: number) => text(ctx, s, x, y, UI.label, SIZE.small, "left");
const DASH = "___";

// ================================================================================================
// Aux - Trip Planning
// ================================================================================================
interface TripInputs {
  dep: Date;
  gs: number;
  ff: number; // gal/h
  fob: number; // gal
  cas: number;
  alt: number;
  baro: number;
  tat: number; // °C
}
type Pt = { lat: number; lon: number; ident: string };

export class TripPlanningPage extends InfoPage {
  auto = true;
  mode: "FPL" | "WPT" = "FPL";
  fpl = 0;
  leg: number | null = null; // null = REM / CUM, else leg index (1-based as shown)
  manual: TripInputs;
  fromE: IdentEdit;
  toE: IdentEdit;
  from: Facility | null = null;
  to: Facility | null = null;
  private edits: Record<string, NumberEdit> = {};
  constructor(app: App) {
    super(app, "Aux", "Trip Planning");
    this.map = new MapPane(app.sys, "MFD_FPL", 50);
    this.map.rect = { x: 181, y: 100, w: 259, h: 285 };
    this.fromE = new IdentEdit(app.sys, ["airport", "vor", "ndb", "int", "user"]);
    this.toE = new IdentEdit(app.sys, ["airport", "vor", "ndb", "int", "user"]);
    this.manual = this.sensorInputs();
    this.fullWidth = false;
  }
  sensorInputs(): TripInputs {
    const s = this.sys;
    const a = s.sensors.air;
    const g = s.sensors.gps;
    return {
      dep: new Date(s.time.utc.getTime()),
      gs: g.valid ? g.gs : 0,
      ff: Math.max(0, s.sim.get("FuelFlow")),
      fob: fuelOnBoard(s),
      cas: a.valid ? a.ias : g.gs,
      alt: a.valid ? a.alt : g.altFt,
      baro: s.sensors.baro,
      tat: a.oat + (a.tas * a.tas) / 87000, // ram rise [EST]
    };
  }
  inputs(): TripInputs {
    return this.auto ? this.sensorInputs() : this.manual;
  }
  storedPlans(): any[] {
    const f = this.sys.ext.storedPlans as (() => any[]) | undefined;
    return f ? f() : [];
  }
  // The plan's waypoints with a position (leg NN runs from waypoint NN-1 to waypoint NN), and which
  // of them the active leg goes to.
  private planWpts(): { wps: Pt[]; activeWp: number } | null {
    const s = this.sys;
    const plan = this.fpl === 0 ? s.fms.plan() : this.storedPlans()[this.fpl - 1];
    if (!plan) return null;
    const wps: Pt[] = [];
    let activeWp = -1;
    (plan.legs as any[]).forEach((l, i) => {
      if (l.lat === null || l.lon === null) return;
      if (this.fpl === 0 && i >= plan.activeIndex && plan.activeIndex >= 0 && activeWp < 0) activeWp = wps.length;
      wps.push({ lat: l.lat, lon: l.lon, ident: l.ident });
    });
    return { wps, activeWp };
  }
  // The points the selection runs through (PG p240): a stored plan from its start (CUM) or leg NN's
  // ends; the active plan from present position to its end (REM) or to the end of leg NN, nothing
  // when leg NN has been flown. `ends` are the waypoints the page names (PG Fig 5-82).
  selection(): { pts: Pt[]; fromPresent: boolean; single: boolean; legs: number; ends: [string, string] | null; leg: [Pt, Pt] | null } {
    const s = this.sys;
    const g = s.sensors.gps;
    const here: Pt = { lat: g.lat, lon: g.lon, ident: "P.POS" };
    const none = { pts: [], fromPresent: false, single: false, legs: 0, ends: null, leg: null };
    if (this.mode === "WPT") {
      if (!this.from || !this.to) return { ...none, single: true, legs: 1 };
      const a = this.pt(this.from), b = this.pt(this.to);
      return { pts: [a, b], fromPresent: false, single: true, legs: 1, ends: [a.ident, b.ident], leg: [a, b] };
    }
    const pw = this.planWpts();
    if (!pw || pw.wps.length < 1) return none;
    const { wps, activeWp } = pw;
    const n = wps.length;
    if (this.leg !== null && this.leg > n - 1) this.leg = null;
    const leg: [Pt, Pt] | null = this.leg !== null ? [wps[this.leg - 1], wps[this.leg]] : null;
    const ends: [string, string] = leg ? [leg[0].ident, leg[1].ident] : [wps[0].ident, wps[n - 1].ident];
    if (this.fpl === 0 && activeWp >= 0 && g.valid) {
      // From present position to the end (REM) or to the end of leg NN.
      if (this.leg !== null && this.leg < activeWp) return { pts: [], fromPresent: true, single: true, legs: n, ends, leg };
      const last = this.leg ?? n - 1;
      return { pts: [here, ...wps.slice(activeWp, last + 1)], fromPresent: true, single: this.leg !== null, legs: n, ends, leg };
    }
    if (this.leg === null) return { pts: wps, fromPresent: false, single: false, legs: n, ends, leg };
    return { pts: [...leg!], fromPresent: false, single: true, legs: n, ends, leg };
  }
  pt(f: Facility): Pt {
    return { lat: f.lat, lon: f.lon, ident: facilityId(f) };
  }
  override enter() {
    if (!this.from || !this.to) {
      const p = this.sys.fms.plan();
      const a = p.legs[p.fromIndex], b = p.legs[p.activeIndex];
      const find = (id: string | undefined, near: any) => (id ? this.sys.db.findOne(id, near) ?? null : null);
      if (b) {
        this.to = find(b.ident, b);
        this.from = a ? find(a.ident, a) : null;
      }
    }
  }
  fields(): Field[] {
    const fs: Field[] = [];
    const near = () => this.sys.sensors.gps;
    if (this.mode === "FPL") {
      // 00 is the active plan, then the catalog's used slots (an empty slot has nothing to plan).
      const plans = () => [0, ...this.storedPlans().map((p, i) => (p ? i + 1 : -1)).filter((i) => i > 0)];
      fs.push(optionField("fpl", plans, () => this.fpl, (v) => ((this.fpl = v), (this.leg = null))));
      const sel = this.selection();
      fs.push(optionField("leg", () => [null, ...Array.from({ length: Math.max(0, sel.legs - 1) }, (_, i) => i + 1)], () => this.leg, (v) => (this.leg = v)));
    } else {
      fs.push(identField("from", this.fromE, { current: () => (this.from ? facilityId(this.from) : ""), pick: (f) => (this.from = f), near }));
      fs.push(identField("to", this.toE, { current: () => (this.to ? facilityId(this.to) : ""), pick: (f) => (this.to = f), near }));
    }
    if (!this.auto) {
      const m = this.manual;
      const num = (id: string, get: () => number, set: (v: number) => void, width: number, decimals = 0) =>
        numberField(id, { get, set, width, decimals }, (this.edits[id] ??= new NumberEdit(width, decimals)));
      // The departure time is entered as the clock shows it (UTC or local, per the time format).
      const off = localOffsetMin(this.sys);
      fs.push(num("dep", () => {
        const t = new Date(m.dep.getTime() + off * 60000);
        return t.getUTCHours() * 100 + t.getUTCMinutes();
      }, (v) => {
        const mins = Math.min(23, Math.floor(v / 100)) * 60 + Math.min(59, v % 100) - off;
        const d = new Date(m.dep);
        d.setUTCHours(0, 0, 0, 0);
        m.dep = new Date(d.getTime() + (((mins % 1440) + 1440) % 1440) * 60000);
      }, 4));
      fs.push(num("gs", () => m.gs, (v) => (m.gs = v), 3));
      fs.push(num("ff", () => m.ff, (v) => (m.ff = v), 4, 1));
      fs.push(num("fob", () => m.fob, (v) => (m.fob = v), 3));
      fs.push(num("cas", () => m.cas, (v) => (m.cas = v), 3));
      fs.push(num("alt", () => m.alt, (v) => (m.alt = v), 5));
      fs.push(num("baro", () => m.baro, (v) => (m.baro = v), 4, 2));
      fs.push(this.tatField());
    }
    return fs;
  }
  // Total air temperature: a sign then two digits (it is often below zero).
  tatEdit: { chars: string[]; pos: number } | null = null;
  private tatField(): Field {
    const m = this.manual;
    const start = () => {
      const v = Math.round(m.tat);
      this.tatEdit = { chars: [v < 0 ? "-" : "+", ...String(Math.min(99, Math.abs(v))).padStart(2, "0")], pos: 0 };
    };
    return {
      id: "tat",
      editing: () => this.tatEdit !== null,
      cancel: () => (this.tatEdit = null),
      inner: (d) => {
        if (!this.tatEdit) {
          start();
          return true;
        }
        const e = this.tatEdit;
        if (e.pos === 0) e.chars[0] = e.chars[0] === "-" ? "+" : "-";
        else e.chars[e.pos] = String((Number(e.chars[e.pos]) + Math.sign(d) + 10) % 10);
        return true;
      },
      outer: (d) => {
        if (!this.tatEdit) return false;
        this.tatEdit.pos = Math.max(0, Math.min(2, this.tatEdit.pos + Math.sign(d)));
        return true;
      },
      ent: () => {
        const e = this.tatEdit;
        if (e) m.tat = (e.chars[0] === "-" ? -1 : 1) * Number(e.chars[1] + e.chars[2]);
        this.tatEdit = null;
        return false;
      },
      clr: () => {
        if (!this.tatEdit) return false;
        this.tatEdit = null;
        return true;
      },
      char: (c) => {
        if (!this.tatEdit) start();
        const e = this.tatEdit!;
        if (c === "-" || c === "+") e.chars[0] = c;
        else if (/^[0-9]$/.test(c)) {
          if (e.pos === 0) e.pos = 1;
          e.chars[e.pos] = c;
          e.pos = Math.min(2, e.pos + 1);
        } else return false;
        return true;
      },
    };
  }
  softkeys(): Level {
    return [
      null,
      null,
      mapOptKey(this.app),
      null,
      key("Auto", () => this.setAuto(true), { on: () => this.auto }),
      key("Manual", () => this.setAuto(false), { on: () => !this.auto }),
      null,
      key("FPL", () => this.setMode("FPL"), { on: () => this.mode === "FPL" }),
      key("WPTs", () => this.setMode("WPT"), { on: () => this.mode === "WPT" }),
      null,
      null,
      null,
    ];
  }
  // Manual: the inputs start from the sensors' values and the cursor can reach them (PG p242); Auto:
  // a cursor left on an input goes back to the plan selection.
  setAuto(v: boolean) {
    if (!v && this.auto) this.manual = this.sensorInputs();
    const onInput = this.cursor.on && !["fpl", "leg", "from", "to"].includes(this.cursor.current()?.id ?? "");
    this.auto = v;
    if (v && onInput) this.cursor.goto(this.mode === "FPL" ? "fpl" : "from");
    this.cursor.clamp();
  }
  // WPTs: the cursor goes to the first waypoint field, under the FPL field (PG p242).
  setMode(m: "FPL" | "WPT") {
    const was = this.mode;
    this.mode = m;
    if (m === "WPT") {
      this.enter();
      this.cursor.goto("from");
    } else if (was !== m && this.cursor.on) this.cursor.goto("fpl");
  }
  override menu(): Menu {
    return new Menu("Page Menu", [
      { label: "Auto Mode", action: () => this.setAuto(true) },
      { label: "Manual Mode", action: () => this.setAuto(false) },
      { label: "Flight Plan Mode", action: () => this.setMode("FPL") },
      { label: "Waypoints Mode", action: () => this.setMode("WPT") },
      {
        label: "Set WPT to Present Position",
        enabled: this.mode === "WPT",
        // The waypoint field under the cursor (the first one otherwise) becomes present position, and
        // the cursor goes on to the second field.
        action: () => {
          const g = this.sys.sensors.gps;
          const p = { kind: "user", id: "P.POS", lat: g.lat, lon: g.lon } as any;
          if (this.cursor.is("to")) this.to = p;
          else {
            this.from = p;
            this.cursor.goto("to");
          }
        },
      },
    ]);
  }
  stats() {
    const s = this.sys;
    const inp = this.inputs();
    const sel = this.selection();
    let dist = 0;
    for (let i = 1; i < sel.pts.length; i++) dist += distance(sel.pts[i - 1], sel.pts[i]);
    const ok = sel.pts.length >= 2;
    const ete = ok && inp.gs > 1 ? (dist / inp.gs) * 3600 : null;
    // ETA (PG p240): the active plan from now; waypoints and stored plans from the departure time.
    const start = this.mode === "FPL" && this.fpl === 0 ? s.time.utc : inp.dep;
    const eta = ete !== null ? new Date(start.getTime() + ete * 1000) : null;
    let esa: number | null = null;
    for (let i = 1; i < sel.pts.length; i++) {
      const a = sel.pts[i - 1], b = sel.pts[i];
      const n = Math.max(1, Math.ceil(distance(a, b) / 10));
      for (let k = 0; k <= n; k++) {
        const m = gridMora(s, a.lat + ((b.lat - a.lat) * k) / n, a.lon + ((b.lon - a.lon) * k) / n);
        if (m !== null && (esa === null || m > esa)) esa = m;
      }
    }
    const dest = sel.pts[sel.pts.length - 1];
    const sun = dest ? sunTimes(eta ?? s.time.utc, dest.lat, dest.lon) : { rise: null, set: null };
    // DTK: the selected leg's own track, dashed for more than one leg (or a leg already flown).
    const dtk = sel.single && ok && sel.leg ? norm360(bearing(sel.leg[0], sel.leg[1]) - s.sim.magVar(sel.leg[0].lat, sel.leg[0].lon)) : null;
    const endurance = inp.ff > 0.1 ? (inp.fob / inp.ff) * 3600 : null;
    const req = ete !== null ? (ete / 3600) * inp.ff : null;
    // Density altitude and TAS from the inputs.
    const pAlt = inp.alt + (29.92 - inp.baro) * 1000;
    const oat = inp.tat - (inp.cas * inp.cas) / 87000;
    const isa = 15 - (2 * pAlt) / 1000;
    const da = this.auto && !s.sensors.air.valid ? null : pAlt + 120 * (oat - isa);
    const sigma = Math.pow(1 - (6.8756e-6 * (da ?? 0)), 4.2559);
    const tas = da === null ? null : inp.cas / Math.sqrt(Math.max(0.2, sigma));
    return { sel, dist: ok ? dist : null, ete, eta, esa, sun, dtk, endurance, req, inp, da, tas };
  }
  draw(ctx: Ctx, now: number) {
    pageBackground(ctx);
    const s = this.sys;
    const c = this.cursor;
    const st = this.stats();
    const inp = st.inp;
    box(ctx, 178, 69, 819, 324, "Input Data");
    // The mini map with the selection.
    const pane = this.map!;
    const pts = st.sel.pts;
    const center = pts.length ? { lat: (Math.min(...pts.map((p) => p.lat)) + Math.max(...pts.map((p) => p.lat))) / 2, lon: (Math.min(...pts.map((p) => p.lon)) + Math.max(...pts.map((p) => p.lon))) / 2 } : s.sensors.gps;
    if (pts.length >= 2) {
      const span = Math.max(...pts.map((p) => distance(center, p)));
      pane.setRange(span * 1.3 + 1);
    }
    roundRect(ctx, 181, 85, 259, 300, 4, "#000", UI.border, 1);
    const view = pane.view(center, null, "NORTH_UP");
    pane.draw(ctx, view, now);
    const proj = pane.projector(view, now);
    ctx.save();
    ctx.beginPath();
    ctx.rect(pane.rect.x, pane.rect.y, pane.rect.w, pane.rect.h);
    ctx.clip();
    for (let i = 1; i < pts.length; i++) {
      const a = proj(pts[i - 1].lat, pts[i - 1].lon), b = proj(pts[i].lat, pts[i].lon);
      if (st.sel.fromPresent && i === 1) dashedLine(ctx, a, b);
      else line(ctx, a[0], a[1], b[0], b[1], UI.magenta, 3);
    }
    ctx.restore();
    const L = 460, M = 620, R = 980;
    text(ctx, "Page Mode", 760, 86, UI.label, SIZE.small, "right");
    text(ctx, "–", 774, 86, UI.label, SIZE.small, "center");
    text(ctx, this.auto ? "Automatic" : "Manual", 786, 86, UI.value, SIZE.label, "left");
    // The selected segment (PG Figs 5-82/5-83): FPL and LEG over the segment's two waypoints, which sit
    // in their own frame. In waypoint mode FPL and LEG are greyed and the waypoints are the fields.
    roundRect(ctx, 451, 96, 250, 50, 3, null as any, UI.border, 1);
    roundRect(ctx, 455, 122, 242, 22, 2, null as any, UI.border, 1);
    const legTxt = this.leg === null ? (this.fpl === 0 ? "REM" : "CUM") : pad(this.leg, 2);
    if (this.mode === "FPL") {
      lab(ctx, "FPL", L, 110);
      field(ctx, pad(this.fpl, 2), L + 34, 110, { color: UI.cyan, hl: c.is("fpl") });
      lab(ctx, "LEG", L + 82, 110);
      field(ctx, legTxt, L + 118, 110, { color: UI.cyan, hl: c.is("leg") });
      const ends = st.sel.ends;
      text(ctx, ends?.[0] ?? "____", L, 134, UI.value, SIZE.label, "left");
      text(ctx, "→", L + 130, 134, UI.value, SIZE.label, "center");
      text(ctx, ends?.[1] ?? "____", L + 230, 134, UI.value, SIZE.label, "right");
    } else {
      text(ctx, "FPL", L, 110, UI.dim, SIZE.small, "left");
      text(ctx, pad(this.fpl, 2), L + 34, 110, UI.dim, SIZE.label, "left");
      text(ctx, "LEG", L + 82, 110, UI.dim, SIZE.small, "left");
      text(ctx, legTxt, L + 118, 110, UI.dim, SIZE.label, "left");
      if (this.fromE.editing) this.fromE.draw(ctx, L, 134);
      else field(ctx, this.from ? facilityId(this.from) : "_____", L, 134, { color: UI.cyan, hl: c.is("from"), minW: 90 });
      text(ctx, "→", L + 130, 134, UI.value, SIZE.label, "center");
      if (this.toE.editing) this.toE.draw(ctx, L + 160, 134);
      else field(ctx, this.to ? facilityId(this.to) : "_____", L + 230, 134, { color: UI.cyan, hl: c.is("to"), align: "right", minW: 60 });
    }
    roundRect(ctx, 451, 152, 250, 100, 3, null as any, UI.border, 1);
    roundRect(ctx, 708, 96, 280, 156, 3, null as any, UI.border, 1);
    void M;
    const col = this.auto ? UI.value : UI.cyan;
    const val = (id: string, v: string, u: string, xr: number, y: number) => {
      const e = this.edits[id];
      if (e && e.digits) drawNumberEdit(ctx, e, xr, y, SIZE.label, u);
      else valueUnit(ctx, v, u, xr, y, col, SIZE.label, "right", c.is(id));
    };
    const [dt, du] = fmtClock(s, inp.dep, false);
    lab(ctx, "Departure Time", L, 168);
    val("dep", dt, du, 690, 168);
    lab(ctx, "Ground Speed", L, 188);
    val("gs", Math.round(toSpeed(s, inp.gs)).toString(), speedUnit(s), 690, 188);
    lab(ctx, "Fuel Flow", L, 208);
    val("ff", toFuel(s, inp.ff).toFixed(1), fuelUnit(s) + "/HR", 690, 208);
    lab(ctx, "Fuel on Board", L, 228);
    val("fob", Math.round(toFuel(s, inp.fob)).toString(), fuelUnit(s), 690, 228);
    const RL = 718;
    lab(ctx, "Calibrated Airspeed", RL, 110);
    val("cas", inp.cas > 20 ? Math.round(toSpeed(s, inp.cas)).toString() : DASH, speedUnit(s), 978, 110);
    lab(ctx, "Indicated Altitude", RL, 130);
    const [av, au] = fmtAlt(s, inp.alt);
    val("alt", av, au, 978, 130);
    lab(ctx, "Barometric Pressure", RL, 150);
    val("baro", inp.baro.toFixed(2), "IN", 978, 150);
    lab(ctx, "Total Air Temperature", RL, 170);
    if (this.tatEdit) {
      // Sign and two digits, the one under the cursor inverse.
      const e = this.tatEdit;
      const us = Math.round(SIZE.label * 0.72);
      let x = 978 - measure(ctx, "°C", us) - measure(ctx, e.chars.join(""), SIZE.label);
      e.chars.forEach((ch, i) => {
        const w = measure(ctx, ch, SIZE.label);
        if (i === e.pos) rect(ctx, x - 1, 170 - SIZE.label * 0.62, w + 2, SIZE.label * 1.24, UI.cyan);
        text(ctx, ch, x, 170, i === e.pos ? "#000" : UI.cyan, SIZE.label, "left");
        x += w;
      });
      text(ctx, "°C", x, 170 + SIZE.label * 0.12, UI.cyan, us, "left");
    } else val("tat", Math.round(toTemp(s, inp.tat)).toString(), tempUnit(s), 978, 170);
    void R;
    // Stats.
    const row = (bx: number, i: number, label: string, v: string, u: string) => {
      lab(ctx, label, bx + 10, 438 + i * 26);
      valueUnit(ctx, v, u, bx + 250, 438 + i * 26);
    };
    box(ctx, 178, 413, 262, 288, "Trip Stats");
    const clk = (d: Date | null) => (d ? fmtClock(s, d, false) : ["__:__", ""]);
    row(178, 0, "Desired Track", st.dtk === null ? "___" : pad(Math.round(st.dtk) || 360, 3), "°");
    const [dv, dU] = fmtDistance(s, st.dist);
    row(178, 1, "Distance", dv, dU);
    row(178, 2, "ETE", fmtDur(st.ete), "");
    const [ev, eu] = clk(st.eta);
    row(178, 3, "ETA", ev, eu);
    const [sv, su] = fmtAlt(s, st.esa);
    row(178, 4, "ESA", sv, su);
    const [rv, ru] = clk(st.sun.rise);
    row(178, 5, "Sunrise", rv, ru);
    const [ssv, ssu] = clk(st.sun.set);
    row(178, 6, "Sunset", ssv, ssu);
    box(ctx, 458, 413, 262, 288, "Fuel Stats");
    const fu = fuelUnit(s);
    const ok = inp.ff > 0.1;
    row(458, 0, "Efficiency", ok && inp.gs > 1 ? (inp.gs / toFuel(s, inp.ff)).toFixed(3) : "__.___", `${s.settings.sys.units.distance}/${fu}`);
    row(458, 1, "Total Endurance", fmtDur(st.endurance), "");
    row(458, 2, "Remaining Fuel", st.req !== null ? Math.round(toFuel(s, inp.fob - st.req)).toString() : DASH, fu);
    row(458, 3, "Remaining Endurance", st.endurance !== null && st.ete !== null ? fmtDur(st.endurance - st.ete) : "__:__", "");
    row(458, 4, "Fuel Required", st.req !== null ? toFuel(s, st.req).toFixed(1) : DASH, fu);
    const [tr, tu] = fmtDistance(s, st.endurance !== null && inp.gs > 1 ? (st.endurance / 3600) * inp.gs : null);
    row(458, 5, "Total Range", tr, tu);
    box(ctx, 740, 413, 257, 288, "Other Stats");
    const [dav, dau] = fmtAlt(s, st.da === null ? null : Math.round(st.da / 10) * 10);
    lab(ctx, "Density Altitude", 750, 438);
    valueUnit(ctx, dav, dau, 985, 438);
    lab(ctx, "True Airspeed", 750, 464);
    valueUnit(ctx, st.tas === null || inp.cas < 20 ? DASH : Math.round(toSpeed(s, st.tas)).toString(), speedUnit(s), 985, 464);
    this.drawOverlays(ctx);
  }
}

// ================================================================================================
// Aux - Utility: timers, trip statistics, the data logger, the scheduler.
// ================================================================================================
interface Sched {
  msg: string;
  type: "One Time" | "Periodic" | "Event";
  secs: number; // the period / one-time delay
  remaining: number | null;
  posted: boolean;
  at?: number | null; // an event's date and time (UTC ms)
}
export class UtilityState {
  genericUp = true;
  // The generic timer's Start? / Stop? / Reset? button (PG p40).
  genericState: "Start?" | "Stop?" | "Reset?" = "Start?";
  genericS = 0;
  genericInit = 0; // the time a countdown starts from
  genericCountingUp = true; // a countdown past zero counts up
  genericStart = 0;
  flightMode: "Pwr-On" | "In-Air" = "Pwr-On";
  flightS = 0;
  depMode: "Pwr-On" | "In-Air" = "Pwr-On";
  depTime: Date | null = null;
  odometer = 0;
  trip = 0;
  tripS = 0;
  maxGs = 0;
  airborne = false;
  sched: Sched[] = Array.from({ length: 10 }, () => ({ msg: "", type: "One Time" as const, secs: 0, remaining: null, posted: false, at: null }));
  get genericRunning() {
    return this.genericState === "Stop?";
  }
  // ENT on the button: start, stop, reset (a countdown back to its starting time, a count-up to zero).
  genericButton() {
    if (this.genericState === "Start?") {
      if (!this.genericUp && this.genericS > 0) this.genericInit = this.genericS;
      this.genericCountingUp = this.genericUp || this.genericS <= 0;
      this.genericState = "Stop?";
    } else if (this.genericState === "Stop?") this.genericState = "Reset?";
    else {
      this.genericS = this.genericCountingUp ? 0 : this.genericInit;
      this.genericCountingUp = this.genericUp;
      this.genericState = "Start?";
    }
  }
  update(s: Sys, dt: number) {
    const g = s.sensors.gps;
    const onGround = s.sim.get("OnGround") > 0.5;
    if (!onGround && g.gs > 30) this.airborne = true;
    if (!s.power.on) return;
    if (this.genericRunning) {
      if (this.genericCountingUp) this.genericS += dt;
      else {
        this.genericS -= dt;
        // At zero the countdown turns into a count up, with the TIMER EXPIRD message (PG p39, p460).
        if (this.genericS <= 0) {
          this.genericS = -this.genericS;
          this.genericCountingUp = true;
          s.alerts.post("TIMER EXPIRD", "TIMER EXPIRD – Timer has expired.", "message");
        }
      }
    }
    const flying = this.flightMode === "Pwr-On" || !onGround;
    if (flying) this.flightS += dt;
    if (!this.depTime && (this.depMode === "Pwr-On" || !onGround)) this.depTime = new Date(s.time.utc.getTime());
    if (g.valid && g.gs > 1) {
      const d = (g.gs * dt) / 3600;
      this.odometer += d;
      this.trip += d;
      this.tripS += dt;
      this.maxGs = Math.max(this.maxGs, g.gs);
    }
    const now = s.time.utc.getTime();
    this.sched.forEach((e, i) => {
      if (!e.msg) return;
      const post = () => s.alerts.post(`SCHEDULER ${i + 1}`, `SCHEDULER ${i + 1} – ${e.msg}.`, "message");
      if (e.type === "Event") {
        if (e.at && !e.posted && now >= e.at) ((e.posted = true), post());
        return;
      }
      if (e.remaining === null) return;
      e.remaining -= dt;
      if (e.remaining <= 0) {
        post();
        e.remaining = e.type === "Periodic" ? e.secs : null;
      }
    });
  }
  powerUp() {
    this.flightS = 0;
    this.depTime = null;
    this.genericState = "Start?";
    this.genericS = 0;
    // Messages stay; their timers start again (PG p41).
    for (const e of this.sched) if (e.msg && e.secs > 0 && e.type !== "Event") e.remaining = e.secs;
  }
}
const SCHED_TYPES: Sched["type"][] = ["Event", "One Time", "Periodic"];
export class UtilityPage extends InfoPage {
  private msgEdit: IdentEdit;
  private gtimeE = new SlotEdit(HHMMSS);
  private timeE = new SlotEdit(HHHMMSS);
  private dateE = new SlotEdit(DATE_DMY);
  private evTimeE = new SlotEdit(HHMM);
  private dd = new Map<string, Dropdown>();
  private ddAt = new Map<string, [number, number]>();
  // A message cleared with CLR, waiting for ENT to delete it (a second CLR restores it; PG p42).
  private clearing: number | null = null;
  first = 0;
  constructor(app: App, public st: UtilityState) {
    super(app, "Aux", "Utility");
    this.msgEdit = new IdentEdit(app.sys, [], "text");
    this.msgEdit.maxLen = 20;
    this.fullWidth = false;
  }
  override leave() {
    super.leave();
    this.clearing = null;
  }
  private list<T extends string>(id: string, opts: T[], get: () => T, set: (v: T) => void): Field {
    let d = this.dd.get(id);
    if (!d) this.dd.set(id, (d = new Dropdown(() => opts, () => 0, () => {})));
    d.get = () => opts.indexOf(get());
    d.set = (i) => set(opts[i]);
    return d.field(id);
  }
  private offsetMin() {
    const st = this.sys.settings.sys;
    return st.dateTimeFormat === "UTC" ? 0 : st.timeOffsetMin;
  }
  fields(): Field[] {
    const u = this.st;
    const fs: Field[] = [
      // Up/Dn, then ENT moves on to Start? (PG p40 step 3).
      this.list("gdir", ["Up", "Dn"], () => (u.genericUp ? "Up" : "Dn"), (v) => {
        u.genericUp = v === "Up";
        u.genericCountingUp = u.genericUp;
      }),
      { id: "gstart", ent: () => (u.genericButton(), true) },
      slotField("gtime", this.gtimeE, {
        enabled: () => u.genericState === "Start?",
        get: () => secsToSlots(u.genericS, 2),
        set: (v) => {
          u.genericS = slotsToSecs(v, 2);
          u.genericInit = u.genericS;
        },
      }),
      this.list("fmode", ["Pwr-On", "In-Air"] as const as unknown as ("Pwr-On" | "In-Air")[], () => u.flightMode, (v) => (u.flightMode = v)),
      this.list("dmode", ["Pwr-On", "In-Air"] as const as unknown as ("Pwr-On" | "In-Air")[], () => u.depMode, (v) => (u.depMode = v)),
    ];
    u.sched.forEach((e, i) => {
      const mine = () => this.msgEdit.editing && this.msgEdit.tag === i;
      fs.push({
        id: "msg" + i,
        editing: () => mine() || this.clearing === i,
        cancel: () => (this.msgEdit.cancel(), (this.clearing = null)),
        inner: (d) => {
          if (this.clearing === i) this.clearing = null;
          if (!mine()) {
            this.msgEdit.start(e.msg || "");
            if (!e.msg) this.msgEdit.spin(d);
            this.msgEdit.completion = "";
            this.msgEdit.tag = i;
            return true;
          }
          this.msgEdit.spin(d);
          return true;
        },
        outer: (d) => (mine() ? this.msgEdit.step(d) : false),
        char: (ch) => {
          if (!mine()) {
            this.msgEdit.start("");
            this.msgEdit.tag = i;
          }
          this.msgEdit.type(ch);
          return true;
        },
        // ENT accepts the text (the cursor stays: ENT again moves on, PG p41 step 5); after CLR it
        // confirms the deletion.
        ent: () => {
          if (this.clearing === i) {
            Object.assign(e, { msg: "", remaining: null, posted: false, secs: 0, at: null, type: "One Time" });
            this.clearing = null;
            return true;
          }
          if (mine()) {
            e.msg = (this.msgEdit.chars ?? []).join("").replace(/_/g, " ").trim();
            this.msgEdit.cancel();
            if (e.type !== "Event") e.remaining = e.secs > 0 ? e.secs : null;
            e.posted = false;
            return true;
          }
          return false;
        },
        clr: () => {
          if (mine()) return this.msgEdit.cancel(), true;
          if (this.clearing === i) return (this.clearing = null), true;
          if (e.msg) return (this.clearing = i), true;
          return false;
        },
      });
      fs.push(this.list("type" + i, SCHED_TYPES, () => e.type, (v) => {
        e.type = v;
        e.posted = false;
        e.remaining = v !== "Event" && e.msg && e.secs > 0 ? e.secs : null;
      }));
      if (e.type === "Event") {
        const base = () => new Date((e.at ?? this.sys.time.utc.getTime()) + this.offsetMin() * 60000);
        fs.push(slotField("date" + i, this.dateE, {
          get: () => dateToSlots(base()),
          set: (v) => {
            const d = slotsToDate(v, base());
            if (!d) return false;
            e.at = d.getTime() - this.offsetMin() * 60000;
            e.posted = false;
          },
        }));
        fs.push(slotField("etime" + i, this.evTimeE, {
          get: () => {
            const b = base();
            return secsToSlots(b.getUTCHours() * 3600 + b.getUTCMinutes() * 60, 2, false);
          },
          set: (v) => {
            const secs = slotsToSecs(v, 2, false);
            if (secs >= 86400) return false;
            const b = base();
            b.setUTCHours(0, 0, 0, 0);
            e.at = b.getTime() + secs * 1000 - this.offsetMin() * 60000;
            e.posted = false;
          },
        }));
      } else
        fs.push(slotField("time" + i, this.timeE, {
          get: () => secsToSlots(e.secs, 3),
          set: (v) => {
            e.secs = slotsToSecs(v, 3);
            e.remaining = e.secs > 0 && e.msg ? e.secs : null;
          },
        }));
    });
    return fs;
  }
  softkeys(): Level {
    return [null, null, null, null, null, null, null, null, null, null, null, null];
  }
  override menu(): Menu {
    const u = this.st;
    return new Menu("Page Menu", [
      { label: "Reset Flight Timer", action: () => (u.flightS = 0) },
      { label: "Reset Departure Time", action: () => (u.depTime = new Date(this.sys.time.utc.getTime())) },
      { label: "Reset Trip ODOM/AVG GS", action: () => ((u.trip = 0), (u.tripS = 0)) },
      { label: "Reset Odometer", action: () => (u.odometer = 0) },
      { label: "Reset Maximum Speed", action: () => (u.maxGs = 0) },
      { label: "Reset All", action: () => Object.assign(u, { flightS: 0, depTime: new Date(this.sys.time.utc.getTime()), trip: 0, tripS: 0, odometer: 0, maxGs: 0 }) },
    ]);
  }
  draw(ctx: Ctx, _now: number) {
    pageBackground(ctx);
    const s = this.sys, u = this.st, c = this.cursor;
    this.ddAt.clear();
    const hl = (id: string) => c.is(id) && !this.dd.get(id)?.open;
    const hms = (t: number) => `${pad(Math.floor(t / 3600), 2)}:${pad(Math.floor((t % 3600) / 60), 2)}:${pad(Math.floor(t % 60), 2)}`;
    const LX = 176, LW = 450, LR = LX + LW - 12;
    const sel = (v: string, x: number, y: number, id: string) => {
      field(ctx, v, x, y, { color: UI.cyan, hl: hl(id), align: "right" });
      this.ddAt.set(id, [x, y]);
    };
    box(ctx, LX, 72, LW, 104, "Timers");
    lab(ctx, "Generic", LX + 12, 96);
    sel(u.genericUp ? "Up" : "Dn", LX + 210, 96, "gdir");
    button(ctx, u.genericState, LX + 224, 96, c.is("gstart"));
    if (this.gtimeE.editing) drawSlotEdit(ctx, this.gtimeE, LR, 96, SIZE.label);
    else field(ctx, hms(u.genericS), LR, 96, { align: "right", color: UI.cyan, hl: c.is("gtime") });
    lab(ctx, "Flight", LX + 12, 124);
    sel(u.flightMode, LX + 210, 124, "fmode");
    text(ctx, u.flightS > 0 ? hms(u.flightS) : "__:__:__", LR, 124, UI.value, SIZE.label, "right");
    lab(ctx, "Departure Time", LX + 12, 152);
    sel(u.depMode, LX + 210, 152, "dmode");
    const [dv, du] = u.depTime ? fmtClock(s, u.depTime, false) : ["__:__", ""];
    valueUnit(ctx, dv, du, LR, 152);
    box(ctx, LX, 196, LW, 120, "Trip Statistics");
    const rows: [string, string, string][] = [
      ["Odometer", ...fmtDistance(s, u.odometer)] as any,
      ["Trip Odometer", ...fmtDistance(s, u.trip)] as any,
      ["Trip Average GS", u.tripS > 10 ? toSpeed(s, u.trip / (u.tripS / 3600)).toFixed(1) : "___._", speedUnit(s)],
      ["Maximum GS", u.maxGs > 0 ? toSpeed(s, u.maxGs).toFixed(1) : "___._", speedUnit(s)],
    ];
    rows.forEach(([l, v, un], i) => {
      lab(ctx, l, LX + 12, 220 + i * 26);
      valueUnit(ctx, v, un, LR, 220 + i * 26);
    });
    box(ctx, LX, 336, LW, 44, "Flight Data Logger");
    lab(ctx, "Status", LX + 12, 360);
    // The logger writes to the SD card in the MFD's top slot (shared with the flight plan files).
    const log = (s.ext as { dataLog?: { status(): string } }).dataLog;
    text(ctx, log ? log.status() : !cardInserted() ? "NO CARD" : "", LR, 360, UI.value, SIZE.label, "right");
    // Scheduler.
    const SX = 646, SW = 351, SR = SX + SW - 16;
    box(ctx, SX, 72, SW, 650, "Scheduler");
    const ci = c.current()?.id.match(/\d+$/)?.[0];
    const vis = 6;
    if (ci !== undefined && /^(msg|type|time|date|etime)/.test(c.current()!.id)) this.first = scrollFirst(Number(ci), u.sched.length, vis, this.first);
    const hhh = (t: number) => `${pad(Math.floor(t / 3600), 3)}:${pad(Math.floor((t % 3600) / 60), 2)}:${pad(Math.floor(t % 60), 2)}`;
    u.sched.slice(this.first, this.first + vis).forEach((e, k) => {
      const i = this.first + k;
      const y = 96 + k * 104;
      lab(ctx, "Message", SX + 10, y);
      if (this.msgEdit.editing && this.msgEdit.tag === i) this.msgEdit.draw(ctx, SX + 100, y);
      else {
        const m = this.clearing === i ? "" : e.msg;
        field(ctx, m || "____________________", SX + 100, y, { color: UI.cyan, hl: c.is("msg" + i), size: m ? SIZE.label : SIZE.small });
      }
      lab(ctx, "Type", SX + 10, y + 24);
      sel(e.type, SR, y + 24, "type" + i);
      if (e.type === "Event") {
        const at = e.at ? new Date(e.at + this.offsetMin() * 60000) : null;
        lab(ctx, "Date", SX + 10, y + 48);
        if (this.dateE.editing && c.is("date" + i)) drawSlotEdit(ctx, this.dateE, SR, y + 48, SIZE.label);
        else field(ctx, at ? fmtDate(new Date(e.at!), this.offsetMin()) : "__-___-__", SR, y + 48, { align: "right", color: UI.cyan, hl: c.is("date" + i) });
        lab(ctx, "Time", SX + 10, y + 72);
        const [tv, tu] = e.at ? fmtClock(s, new Date(e.at), false) : ["__:__", ""];
        if (this.evTimeE.editing && c.is("etime" + i)) drawSlotEdit(ctx, this.evTimeE, SR, y + 72, SIZE.label, tu);
        else valueUnit(ctx, tv, tu, SR, y + 72, UI.cyan, SIZE.label, "right", c.is("etime" + i));
      } else {
        lab(ctx, "Time", SX + 10, y + 48);
        if (this.timeE.editing && c.is("time" + i)) drawSlotEdit(ctx, this.timeE, SR, y + 48, SIZE.label);
        else field(ctx, e.secs ? hhh(e.secs) : "___:__:__", SR, y + 48, { align: "right", color: UI.cyan, hl: c.is("time" + i) });
        lab(ctx, "Remaining", SX + 10, y + 72);
        const r = e.remaining;
        text(ctx, r !== null && e.msg ? hhh(Math.max(0, r)) : "___:__:__", SR, y + 72, UI.value, SIZE.label, "right");
      }
      if (k < vis - 1) line(ctx, SX + 8, y + 88, SR + 6, y + 88, UI.border, 1);
    });
    scrollbar(ctx, SX + SW - 8, 84, 626, u.sched.length, vis, this.first);
    for (const [id, d] of this.dd) {
      const at = this.ddAt.get(id);
      if (!d.open || !at) continue;
      const w = Math.max(...d.options().map((o) => measure(ctx, o, SIZE.label))) + 26;
      d.draw(ctx, at[0] - w + 8, at[1] - 12, w, 6);
    }
    this.drawOverlays(ctx);
  }
}
// ================================================================================================
// Aux - GPS Status: a simulated constellation (GPS orbits from simple elements, WAAS GEOs).
// ================================================================================================
interface Sat {
  prn: number;
  az: number;
  el: number;
  snr: number; // 0..1
  state: "search" | "found" | "data" | "used" | "excluded";
  diff: boolean;
}
const GPS_PERIOD_S = 43082;
const SBAS_GEO: { prn: number; lon: number; sys: "WAAS" | "EGNOS" | "MSAS" }[] = [
  // [EST] slots near the real ones
  { prn: 131, lon: -117, sys: "WAAS" },
  { prn: 133, lon: -129, sys: "WAAS" },
  { prn: 135, lon: -125.5, sys: "WAAS" },
  { prn: 138, lon: -107.3, sys: "WAAS" },
  { prn: 123, lon: 31.5, sys: "EGNOS" },
  { prn: 136, lon: 5, sys: "EGNOS" },
  { prn: 137, lon: 140, sys: "MSAS" },
];
function topo(lat: number, lon: number, ecef: [number, number, number]): { az: number; el: number } {
  const R = 6371;
  const la = lat * DEG, lo = lon * DEG;
  const ox = R * Math.cos(la) * Math.cos(lo), oy = R * Math.cos(la) * Math.sin(lo), oz = R * Math.sin(la);
  const dx = ecef[0] - ox, dy = ecef[1] - oy, dz = ecef[2] - oz;
  const e = -Math.sin(lo) * dx + Math.cos(lo) * dy;
  const n = -Math.sin(la) * Math.cos(lo) * dx - Math.sin(la) * Math.sin(lo) * dy + Math.cos(la) * dz;
  const u = Math.cos(la) * Math.cos(lo) * dx + Math.cos(la) * Math.sin(lo) * dy + Math.sin(la) * dz;
  return { az: norm360(Math.atan2(e, n) / DEG), el: Math.atan2(u, Math.hypot(e, n)) / DEG };
}
export function constellation(s: Sys, rx: 1 | 2 = 1): Sat[] {
  const g = s.sensors.gps;
  const t = s.time.utc.getTime() / 1000;
  const earthRot = ((t % 86164) / 86164) * 360;
  const out: Sat[] = [];
  const lat = g.lat || 47.5, lon = g.lon || -122.3;
  const sbasSel = s.settings.sys.sbas ?? { waas: true, egnos: true, msas: true };
  const up = s.sensors.poweredFor;
  for (let prn = 1; prn <= 31; prn++) {
    const plane = (prn - 1) % 6, slot = Math.floor((prn - 1) / 6);
    const raan = (plane * 60 - earthRot) * DEG;
    const m = ((slot * 72 + plane * 17 + (t / GPS_PERIOD_S) * 360) % 360) * DEG;
    const inc = 55 * DEG, r = 26560;
    const xo = r * Math.cos(m), yo = r * Math.sin(m);
    const x = xo * Math.cos(raan) - yo * Math.cos(inc) * Math.sin(raan);
    const y = xo * Math.sin(raan) + yo * Math.cos(inc) * Math.cos(raan);
    const z = yo * Math.sin(inc);
    const p = topo(lat, lon, [x, y, z]);
    if (p.el < 0) continue;
    out.push({ prn, az: p.az, el: p.el, snr: 0, state: "search", diff: false });
  }
  for (const geo of SBAS_GEO) {
    const key = geo.sys.toLowerCase() as "waas" | "egnos" | "msas";
    if (!sbasSel[key]) continue;
    const lo = geo.lon * DEG;
    const p = topo(lat, lon, [42164 * Math.cos(lo), 42164 * Math.sin(lo), 0]);
    if (p.el < 0) continue;
    out.push({ prn: geo.prn, az: p.az, el: p.el, snr: 0, state: "search", diff: false });
  }
  // Acquisition: tracked within a few seconds, data after ~30 s, in use with a fix.
  const failed = s.sensors.fail.gps;
  out.sort((a, b) => b.el - a.el);
  let used = 0;
  for (const sat of out) {
    const k = (sat.prn * 7919) % 13;
    const noise = 0.05 * Math.sin(t * 0.7 + sat.prn * rx) + (rx === 2 ? 0.03 * Math.cos(sat.prn * 1.7) : 0); // each receiver its own antenna
    sat.snr = failed ? 0 : Math.max(0.1, Math.min(0.97, 0.3 + 0.6 * Math.sin(Math.max(1, sat.el) * DEG) + noise + 0.08 * Math.sin(sat.prn * 2.3)));
    if (failed || up < 3 + k * 0.4) sat.state = "search";
    else if (up < 18 + k * 1.5) sat.state = "found";
    else if (sat.prn > 100) sat.state = g.sbas ? "used" : "data";
    else if (g.valid && sat.el > 5 && used < 12) {
      sat.state = "used";
      used++;
    } else sat.state = "data";
    sat.diff = g.sbas && sat.state === "used";
    if (sat.state === "search") sat.snr = 0;
    else if (sat.state === "found") sat.snr *= 0.5;
  }
  return out;
}

export class GpsStatusPage extends InfoPage {
  gps: 1 | 2 = 1;
  view: "RAIM" | "SBAS" = "RAIM";
  // RAIM prediction (PG p18-19): a waypoint (or the present position), an arrival time and date.
  raimWpt: Facility | null = null;
  raimPpos: { lat: number; lon: number } | null = null;
  pendingPpos = false; // "Set WPT to Present Position" chosen, waiting for ENT
  entry: WptEntry;
  raimState: "idle" | "computing" | "done" = "idle";
  raimAt = 0;
  raimArv: Date | null = null;
  private timeE = new SlotEdit(HHMM);
  private dateE = new SlotEdit(DATE_DMY);
  private setFailSbas = false;
  constructor(app: App) {
    super(app, "Aux", "GPS Status");
    this.entry = new WptEntry(app.sys, (f) => {
      this.raimWpt = f;
      this.raimPpos = null;
      this.pendingPpos = false;
      this.raimState = "idle";
    }, () => {});
    this.fullWidth = false;
  }
  override leave() {
    super.leave();
    this.pendingPpos = false;
  }
  // Any change to the waypoint, time or date asks for a new computation ("Compute RAIM?").
  private changed() {
    this.raimState = "idle";
  }
  fields(): Field[] {
    const s = this.sys;
    const fs: Field[] = [];
    if (this.view === "RAIM") {
      const wf = waypointField("rwpt", this.entry, { current: () => (this.raimWpt ? facilityId(this.raimWpt) : "") });
      fs.push({
        ...wf,
        // After "Set WPT to Present Position", ENT accepts it (PG p19 step 6).
        ent: () => {
          if (this.pendingPpos) {
            const g = s.sensors.gps;
            this.raimPpos = { lat: g.lat, lon: g.lon };
            this.raimWpt = null;
            this.pendingPpos = false;
            this.changed();
            return false;
          }
          return wf.ent!();
        },
        clr: () => (this.pendingPpos ? ((this.pendingPpos = false), true) : wf.clr!()),
        cancel: () => ((this.pendingPpos = false), wf.cancel!()),
        editing: () => this.pendingPpos || wf.editing!(),
      });
      fs.push(slotField("arvTime", this.timeE, {
        get: () => {
          const d = this.local(this.arv());
          return secsToSlots(d.getUTCHours() * 3600 + d.getUTCMinutes() * 60, 2, false);
        },
        set: (v) => {
          const secs = slotsToSecs(v, 2, false);
          if (secs >= 24 * 3600) return false;
          // The time entered is in the system time format (local or UTC).
          const off = this.offsetMin();
          const loc = this.local(this.arv());
          loc.setUTCHours(0, 0, 0, 0);
          this.raimArv = new Date(loc.getTime() + secs * 1000 - off * 60000);
          this.changed();
        },
      }));
      fs.push(slotField("arvDate", this.dateE, {
        get: () => dateToSlots(this.local(this.arv())),
        set: (v) => {
          const off = this.offsetMin();
          const d = slotsToDate(v, this.local(this.arv()));
          if (!d) return false;
          this.raimArv = new Date(d.getTime() - off * 60000);
          this.changed();
        },
      }));
      fs.push({
        id: "compute",
        ent: () => {
          if (this.raimState === "idle") {
            this.raimState = "computing";
            this.raimAt = this.sys.time.sim;
          }
          return true;
        },
      });
    } else {
      for (const k of ["egnos", "msas", "waas"] as const)
        fs.push({
          id: "sbas-" + k,
          ent: () => {
            const st = s.settings.sys;
            st.sbas = { ...(st.sbas ?? { waas: true, egnos: true, msas: true }) };
            st.sbas[k] = !st.sbas[k];
            s.settings.save();
            // In this region only WAAS is in view: without it there are no corrections.
            if (!st.sbas.waas && !s.sensors.fail.sbas) ((s.sensors.fail.sbas = true), (this.setFailSbas = true));
            else if (st.sbas.waas && this.setFailSbas) ((s.sensors.fail.sbas = false), (this.setFailSbas = false));
            return true;
          },
        });
    }
    return fs;
  }
  private offsetMin() {
    const st = this.sys.settings.sys;
    return st.dateTimeFormat === "UTC" ? 0 : st.timeOffsetMin;
  }
  // A UTC instant shifted to the system time zone (read with the getUTC* methods).
  private local(d: Date) {
    return new Date(d.getTime() + this.offsetMin() * 60000);
  }
  raimPoint(): { lat: number; lon: number } | null {
    return this.raimPpos ?? this.raimWpt;
  }
  arv(): Date {
    if (this.raimArv) return this.raimArv;
    const g = this.sys.sensors.gps;
    const w = this.raimPoint();
    const ete = w && g.gs > 30 ? (distance(g, w) / g.gs) * 3600 : 0;
    return new Date(this.sys.time.utc.getTime() + ete * 1000);
  }
  setView(v: "RAIM" | "SBAS") {
    this.view = v;
    this.cursor.deactivate();
  }
  // Softkeys as Figure 1-8 places them: GPS1 (SK4), GPS2, then RAIM (SK7) and SBAS.
  softkeys(): Level {
    return [
      null,
      null,
      null,
      key("GPS1", () => (this.gps = 1), { on: () => this.gps === 1 }),
      key("GPS2", () => (this.gps = 2), { on: () => this.gps === 2 }),
      null,
      key("RAIM", () => this.setView("RAIM"), { on: () => this.view === "RAIM" }),
      key("SBAS", () => this.setView("SBAS"), { on: () => this.view === "SBAS" }),
      null,
      null,
      null,
      null,
    ];
  }
  // The Page Menu: the receiver not shown (PG p17), and with the RAIM waypoint field under the cursor,
  // "Set WPT to Present Position" (PG p19). [EST: the receiver items' wording]
  override menu(): Menu {
    const items: MenuItem[] = [
      { label: "Select GPS1", enabled: this.gps !== 1, action: () => (this.gps = 1) },
      { label: "Select GPS2", enabled: this.gps !== 2, action: () => (this.gps = 2) },
    ];
    if (this.view === "RAIM")
      items.push({
        label: "Set WPT to Present Position",
        enabled: this.cursor.is("rwpt"),
        action: () => {
          this.entry.edit.cancel();
          this.entry.sub = null;
          this.pendingPpos = true;
          this.cursor.goto("rwpt");
        },
      });
    return new Menu("Page Menu", items);
  }
  draw(ctx: Ctx, _now: number) {
    pageBackground(ctx);
    const s = this.sys, g = s.sensors.gps, c = this.cursor;
    const sats = constellation(s, this.gps);
    // Constellation: always north up (PG p16), the label a fixed tag.
    box(ctx, 160, 72, 244, 248, "Constellation");
    button(ctx, "North Up", 318, 94, false);
    const cx = 282, cy = 206, R = 100;
    ctx.strokeStyle = "#fff";
    ctx.lineWidth = 1.2;
    for (const r of [R, R / 2]) {
      ctx.beginPath();
      ctx.arc(cx, cy, r, 0, Math.PI * 2);
      ctx.stroke();
    }
    ctx.beginPath();
    ctx.arc(cx, cy, 6, 0, Math.PI * 2);
    ctx.stroke();
    const rot = 0;
    for (const sat of sats) {
      const rr = R * (1 - sat.el / 90);
      const a = (sat.az - rot) * DEG;
      const x = cx + rr * Math.sin(a), y = cy - rr * Math.cos(a);
      const lbl = pad(sat.prn, 3);
      const fill = sat.state === "used" ? UI.green : sat.state === "data" ? UI.cyan : null;
      if (sat.state === "search") continue;
      ctx.beginPath();
      ctx.ellipse(x, y, 15, 8, 0, 0, Math.PI * 2);
      if (fill && sat.state === "used") {
        ctx.fillStyle = fill;
        ctx.fill();
      } else {
        ctx.fillStyle = "#000";
        ctx.fill();
        ctx.strokeStyle = sat.state === "data" ? UI.cyan : "#fff";
        ctx.stroke();
      }
      text(ctx, lbl, x, y, sat.state === "used" ? "#000" : "#fff", 11, "center", 600);
    }
    // Satellite Status.
    box(ctx, 420, 72, 270, 248, "Satellite Status");
    const L = 430, RR = 678;
    const epu = g.valid ? Math.max(0.01, g.hfom / 1852) : null;
    const used = sats.filter((x) => x.state === "used" && x.prn < 100).length;
    const hdop = g.valid ? Math.max(0.6, 3.2 - used * 0.22) : null; // [EST]
    const rows: [string, string, string][] = [
      ["EPU", epu === null ? "__.__" : epu.toFixed(2), "NM"],
      ["HDOP", hdop === null ? "__._" : hdop.toFixed(1), ""],
      ["HFOM", g.valid ? fmtAlt(s, g.hfom / 0.3048)[0] : "___", fmtAlt(s, 0)[1]],
      ["VFOM", g.valid ? fmtAlt(s, g.vfom / 0.3048)[0] : "___", fmtAlt(s, 0)[1]],
    ];
    rows.forEach(([l, v, u], i) => {
      lab(ctx, l, L, 96 + i * 22);
      valueUnit(ctx, v, u, RR, 96 + i * 22);
    });
    line(ctx, L, 186, RR, 186, UI.border, 1);
    lab(ctx, "Position", L, 202);
    text(ctx, g.valid || g.dr ? fmtLatPos(s, g.lat) : "_ __°__.__'", RR, 202, UI.value, SIZE.label, "right");
    text(ctx, g.valid || g.dr ? fmtLonPos(s, g.lon) : "_____°__.__'", RR, 222, UI.value, SIZE.label, "right");
    lab(ctx, "Time", L, 246);
    const [tv, tu] = g.valid ? fmtClock(s, s.time.utc) : ["__:__:__", ""];
    valueUnit(ctx, tv, tu, RR, 246);
    lab(ctx, "ALT GSL", L, 268);
    const [av, au] = fmtAlt(s, g.valid ? Math.round(g.altFt) : null);
    valueUnit(ctx, av, au, RR, 268);
    lab(ctx, "Ground Speed", L, 290);
    valueUnit(ctx, g.valid ? toSpeed(s, g.gs).toFixed(1) : "___._", speedUnit(s), RR, 290);
    lab(ctx, "Track", L, 312);
    text(ctx, g.valid && g.gs > 2 ? fmtBearing(s, g.track, magVar(s)) : "___°", RR, 312, UI.value, SIZE.label, "right");
    // GPS Status.
    const GX = 706, GW = 291, GR = GX + GW - 12;
    box(ctx, GX, 72, GW, 100, "GPS Status");
    lab(ctx, "Active GPS", GX + 10, 96);
    // The receiver the system navigates with: GPS1 unless it has failed. [EST]
    text(ctx, s.sensors.fail.gps ? "----" : "GPS1", GR, 96, UI.value, SIZE.label, "right");
    lab(ctx, "GPS Solution", GX + 10, 130);
    const sol = s.sensors.fail.gps ? "NO SOLUTION" : g.acquiring ? "ACQUIRING" : g.valid ? (g.sbas ? "3D DIFF NAV" : "3D NAV") : g.dr ? "NO SOLUTION" : "ACQUIRING";
    text(ctx, sol, GR, 130, UI.value, SIZE.label, "right");
    lab(ctx, "SBAS", GX + 10, 154);
    const sbasSel = s.settings.sys.sbas ?? { waas: true, egnos: true, msas: true };
    const sbasTxt = !sbasSel.waas ? "Disabled" : g.sbas ? "Active" : "Inactive";
    text(ctx, sbasTxt, GR, 154, UI.value, SIZE.label, "right");
    if (this.view === "RAIM") {
      box(ctx, GX, 186, GW, 134, "RAIM Prediction");
      lab(ctx, "Waypoint", GX + 10, 208);
      const wtxt = this.pendingPpos || (this.raimPpos && !this.entry.busy) ? "P.POS" : this.raimWpt ? facilityId(this.raimWpt) : "_____";
      if (this.entry.edit.editing) this.entry.drawIdent(ctx, GR - 80, 208);
      else field(ctx, wtxt, GR, 208, { align: "right", color: UI.cyan, hl: c.is("rwpt") });
      lab(ctx, "ARV Time", GX + 10, 232);
      const [atv, atu] = fmtClock(s, this.arv(), false);
      if (this.timeE.editing) drawSlotEdit(ctx, this.timeE, GR, 232, SIZE.label, atu);
      else valueUnit(ctx, atv, atu, GR, 232, UI.cyan, SIZE.label, "right", c.is("arvTime"));
      lab(ctx, "ARV Date", GX + 10, 256);
      if (this.dateE.editing) drawSlotEdit(ctx, this.dateE, GR, 256, SIZE.label);
      else field(ctx, fmtDate(this.arv(), this.offsetMin()), GR, 256, { align: "right", color: UI.cyan, hl: c.is("arvDate") });
      // The computation takes a few seconds (simulated time).
      if (this.raimState === "computing" && s.time.sim - this.raimAt > 3) this.raimState = "done";
      // The instructor's RAIM outage covers the destination area (30 NM [EST]), or everywhere without one.
      const dest = s.fms.plan().legs.length ? (s.fms.guidance.destination as any) : null;
      const pt = this.raimPoint();
      const outage = !!s.ext.raimFinalUnavailable && (!pt || !dest || distance(pt, dest) <= 30);
      const label = this.raimState === "idle" ? "Compute RAIM?" : this.raimState === "computing" ? "Computing Availability" : !outage && (used >= 5 || !g.valid) ? "RAIM Available" : "RAIM not Available";
      if (this.raimState === "idle") button(ctx, label, GX + GW / 2 - measure(ctx, label, SIZE.label) / 2 - 7, 290, c.is("compute"), true, SIZE.label);
      else field(ctx, label, GX + GW / 2, 290, { align: "center", hl: c.is("compute") });
      // The Waypoint Information window, left of the box, while the waypoint is being entered.
      if (this.entry.busy) this.entry.drawWindow(ctx, GX - 310, 186, 300);
    } else {
      box(ctx, GX, 186, GW, 110, "SBAS Selection");
      (["egnos", "msas", "waas"] as const).forEach((k, i) => {
        const y = 212 + i * 26;
        checkbox(ctx, GX + 14, y, !!sbasSel[k]);
        field(ctx, k.toUpperCase(), GX + 36, y, { color: UI.cyan, hl: c.is("sbas-" + k) });
      });
    }
    // Signal strength.
    box(ctx, 160, 336, 837, 322, "GPS Signal Strength");
    const shown = [...sats].sort((a, b) => a.prn - b.prn).slice(0, 16);
    const bx0 = 180, bw = 50, by = 616, bh = 250;
    for (let i = 1; i <= 4; i++) line(ctx, 172, by - (bh * i) / 4, 985, by - (bh * i) / 4, "#7a858c", 1);
    shown.forEach((sat, i) => {
      const x = bx0 + i * 50.5;
      const h = Math.max(6, sat.snr * bh);
      if (sat.state !== "search") {
        if (sat.state === "used") rect(ctx, x, by - h, bw - 12, h, UI.green);
        else if (sat.state === "data") rect(ctx, x, by - h, bw - 12, h, UI.cyan);
        else ctx.strokeStyle = "#fff", ctx.lineWidth = 1.2, ctx.strokeRect(x + 0.5, by - h + 0.5, bw - 13, h - 1);
        if (sat.diff) text(ctx, "D", x + (bw - 12) / 2, by - 12, "#000", SIZE.label, "center", 700);
      }
      text(ctx, pad(sat.prn, 3), x + (bw - 12) / 2, by + 20, UI.value, SIZE.small, "center");
    });
    void poly;
    this.drawOverlays(ctx);
  }
}

// ================================================================================================
// Database cycles shared by System Status, Databases and the power-up page.
// ================================================================================================
export interface DbInfo {
  name: string;
  region: string;
  cycle: string;
  effective: Date | null;
  expires: Date | null;
  standbyCycle?: string;
  standbyEffective?: Date | null;
  copyright?: string;
  version?: string;
  icon: "nav" | "land" | "terrain" | "obstacle" | "taxi" | "apdir" | "charts";
}
export function databases(s: Sys): DbInfo[] {
  const eff = s.db.effective ? new Date(s.db.effective + "T09:01:00Z") : null;
  const navExp = eff ? new Date(eff.getTime() + 28 * 86400e3) : null;
  const cyc = s.db.cycle || "----";
  const yy = cyc.slice(0, 2);
  const ci = charts.index;
  const chEff = ci?.effective ? new Date(ci.effective) : eff;
  const chExp = ci?.expires ? new Date(ci.expires) : navExp;
  const prev = (d: Date | null, days: number) => (d ? new Date(d.getTime() - days * 86400e3) : null);
  const prevCycle = (c: string) => {
    const n = Number(c.slice(2));
    return n > 1 ? `${c.slice(0, 2)}${pad(n - 1, 2)}` : `${pad(Number(c.slice(0, 2)) - 1, 2)}13`;
  };
  const list: DbInfo[] = [
    { name: "Navigation", region: "US", cycle: cyc, effective: eff, expires: navExp, standbyCycle: prevCycle(cyc), standbyEffective: prev(eff, 28), copyright: "FAA CIFP", icon: "nav" },
    { name: "Basemap Land", region: "WORLDWIDE", cycle: `${yy}M1`, effective: null, expires: null, standbyCycle: `${yy}M1`, version: "5.12", icon: "land" },
    { name: "Terrain", region: "WORLDWIDE", cycle: `${yy}T1`, effective: null, expires: null, standbyCycle: `${yy}T1`, icon: "terrain" },
    { name: "Obstacle", region: "US", cycle: `${yy}B6`, effective: prev(eff, 0), expires: eff ? new Date(eff.getTime() + 56 * 86400e3) : null, standbyCycle: `${yy}B5`, standbyEffective: prev(eff, 56), icon: "obstacle" },
    { name: "SafeTaxi", region: "US", cycle: `${yy}S6`, effective: eff, expires: eff ? new Date(eff.getTime() + 56 * 86400e3) : null, standbyCycle: `${yy}S5`, standbyEffective: prev(eff, 56), icon: "taxi" },
    { name: "Airport Directory", region: "US", cycle: `${yy}D6`, effective: eff, expires: eff ? new Date(eff.getTime() + 56 * 86400e3) : null, standbyCycle: `${yy}D5`, standbyEffective: prev(eff, 56), icon: "apdir" },
    { name: "FliteCharts", region: "US", cycle: ci?.cycle ?? cyc, effective: chEff, expires: chExp, standbyCycle: prevCycle(ci?.cycle ?? cyc), standbyEffective: prev(chEff, 28), icon: "charts" },
    // The IFR/VFR Charts database (the Map - IFR/VFR Charts page), listed on the power-up page (PG p8).
    // [EST: its cycle naming and 56-day period]
    { name: "IFR/VFR Charts", region: "US", cycle: `${yy}V6`, effective: eff, expires: eff ? new Date(eff.getTime() + 56 * 86400e3) : null, standbyCycle: `${yy}V5`, standbyEffective: prev(eff, 56), icon: "charts" },
  ];
  // Cycles changed by a database update from the bottom SD card (pages/dbupdate.ts).
  const over = s.ext.dbOverrides as Record<string, Partial<DbInfo>> | undefined;
  return over ? list.map((d) => ({ ...d, ...(over[d.name] ?? {}) })) : list;
}
export function dbIcon(ctx: Ctx, kind: DbInfo["icon"], x: number, y: number) {
  ctx.save();
  switch (kind) {
    case "nav":
      ctx.fillStyle = UI.magenta;
      ctx.beginPath();
      ctx.arc(x, y, 10, 0, Math.PI * 2);
      ctx.fill();
      line(ctx, x - 7, y + 7, x + 7, y - 7, "#fff", 2);
      break;
    case "land":
      roundRect(ctx, x - 10, y - 10, 20, 20, 4, "#2a62b8", "#fff", 1.5);
      rect(ctx, x - 10, y - 10, 20, 6, "#c33");
      break;
    case "terrain":
      poly(ctx, [x - 11, y + 9, x - 2, y - 10, x + 11, y + 9], "#c98a2a");
      poly(ctx, [x - 6, y - 1, x - 2, y - 10, x + 3, y - 1], "#e33");
      break;
    case "obstacle":
      line(ctx, x, y - 10, x, y + 10, "#ccc", 1.5);
      line(ctx, x, y - 10, x - 8, y + 10, "#ccc", 1.5);
      line(ctx, x, y - 10, x + 8, y + 10, "#ccc", 1.5);
      break;
    case "taxi":
      rect(ctx, x - 11, y - 9, 22, 18, "#f2c21b");
      text(ctx, "A→", x, y, "#000", 11, "center", 700);
      break;
    case "apdir":
      poly(ctx, [x - 10, y, x, y - 10, x + 10, y, x, y + 10], "#5aa0d8");
      break;
    case "charts":
      rect(ctx, x - 9, y - 10, 18, 20, "#fff");
      rect(ctx, x - 9, y - 10, 4, 20, "#3a9a4a");
      break;
  }
  ctx.restore();
}

// ================================================================================================
// Aux - System Status
// ================================================================================================
const LRUS: [string, string, string][] = [
  // name, serial, version [EST: made-up serials, plausible versions]
  ["COM1", "1HQ004151", "8.07"],
  ["COM2", "1HQ004152", "8.07"],
  ["GDC1", "6Z0011873", "4.01"],
  ["GDL69", "1Y2004417", "4.10"],
  ["GEA1", "4L4021964", "4.10"],
  ["GIA1", "1HQ004151", "8.07"],
  ["GIA2", "1HQ004152", "8.07"],
  ["GMA1", "1V7019925", "6.01"],
  ["GMU1", "1MM001844", "2.02"],
  ["GPS1", "0000001", "6.00"],
  ["GPS2", "0000002", "6.00"],
  ["GRS1", "1EJ013520", "2.30"],
  ["GSR1", "2KJ000318", "2.70"],
  ["GSA PTCH", "5W0018440", "2.20"],
  ["GSA PTCH CTL", "5W0018440", "2.20"],
  ["GSA PTRM", "5W0018441", "2.20"],
  ["GSA PTRM CTL", "5W0018441", "2.20"],
  ["GSA ROLL", "5W0018442", "2.20"],
  ["GSA ROLL CTL", "5W0018442", "2.20"],
  ["GTX1", "3RW102297", "2.12"],
  ["MFD1", "4A9024488", "21.90"],
  ["NAV1", "1HQ004151", "8.07"],
  ["NAV2", "1HQ004152", "8.07"],
  ["PFD1", "4A9024489", "21.90"],
];
export class SystemStatusPage extends InfoPage {
  dbOf: "MFD1" | "PFD1" = "MFD1";
  focus: "LRU" | "ARFRM" | "DB" = "LRU";
  lruFirst = 0;
  dbFirst = 0;
  constructor(app: App) {
    super(app, "Aux", "System Status");
    this.fullWidth = false;
  }
  lruOk(name: string): boolean {
    const s = this.sys;
    const f = s.sensors.fail;
    const af = (s.ext.afcsFailures ?? {}) as any;
    // Essential bus LRUs, plus the MFD on the main bus; the rest (GIA2, GMA1...) on the avionic bus (cns).
    if (!s.power.avionics && !/PFD1|MFD1|GIA1|GDC1|GRS1|GMU1|GEA1|GPS1|COM1|NAV1|GTX1/.test(name)) return false;
    switch (name) {
      case "GDC1":
        return !f.adc;
      case "GRS1":
        return !f.ahrs;
      case "GMU1":
        return !f.magnetometer;
      case "GPS1":
      case "GPS2":
        return !f.gps;
      case "GTX1":
        return !f.xpdr;
      case "GMA1":
        return !s.ext.gmaFailed;
      case "MFD1":
        return !this.app.mfd.failed && s.power.mainBus !== false;
      case "GDL69":
        return !(s.ext.cnsFaults as any)?.gdl69;
      case "GSR1":
        return !(s.ext.cnsFaults as any)?.gsr56;
      case "COM1":
      case "COM2":
        return !s.radios.com[name === "COM1" ? 0 : 1].failed;
      case "NAV1":
      case "NAV2":
        return !s.radios.nav[name === "NAV1" ? 0 : 1].failed;
    }
    if (name.startsWith("GSA PTCH")) return !af.ptch && !af.afcs;
    if (name.startsWith("GSA ROLL")) return !af.roll && !af.afcs;
    if (name.startsWith("GSA PTRM")) return !af.ptrm && !af.afcs;
    return true;
  }
  lrus() {
    const e = this.sys.equipment;
    return LRUS.filter(([n]) => (n !== "GDL69" || e.siriusXm) && (n !== "GSR1" || e.connext) && (!n.startsWith("GSA") || e.afcs));
  }
  // Either FMS knob scrolls the LRU and database lists (PG p409).
  override handle(ev: GduEvent): boolean {
    if (this.cursor.on && ev.kind === "knob" && ev.knob === "FMS_INNER") return super.handle({ ...ev, knob: "FMS_OUTER" });
    return super.handle(ev);
  }
  fields(): Field[] {
    if (this.focus === "LRU") return this.lrus().map((_, i) => ({ id: "lru" + i }));
    if (this.focus === "DB") return databases(this.sys).map((_, i) => ({ id: "db" + i }));
    return [];
  }
  softkeys(): Level {
    return [
      null,
      null,
      null,
      key("LRU", () => ((this.focus = "LRU"), this.cursor.activate("lru0")), { on: () => this.focus === "LRU" && this.cursor.on }),
      key("ARFRM", () => ((this.focus = "ARFRM"), this.cursor.deactivate()), { on: () => this.focus === "ARFRM" }),
      key(this.dbOf === "MFD1" ? "MFD1 DB" : "PFD1 DB", () => {
        if (this.focus === "DB") this.dbOf = this.dbOf === "MFD1" ? "PFD1" : "MFD1";
        this.focus = "DB";
        this.cursor.activate("db0");
      }, { on: () => this.focus === "DB" }),
      null,
      null,
      key("ANN Test", () => this.annTest()),
      null,
      null,
      null,
    ];
  }
  // The Page Menu: "Select LRU Window" puts the cursor in the LRU Information box, as the LRU softkey
  // does (PG p11). The Airframe and database entries mirror the other softkeys [EST].
  override menu(): Menu {
    return new Menu("Page Menu", [
      { label: "Select LRU Window", action: () => ((this.focus = "LRU"), this.cursor.activate("lru0")) },
      { label: "Select Airframe Window", action: () => ((this.focus = "ARFRM"), this.cursor.deactivate()) },
      { label: `Select ${this.dbOf} DB Window`, action: () => ((this.focus = "DB"), this.cursor.activate("db0")) },
      { label: "Enable Annunciator Test Mode", action: () => this.annTest() },
    ]);
  }
  // The annunciation test tone (PG p446; ANN Test sits at SK9 in Fig 1-6).
  annTest() {
    this.sys.audio.tone("chime", 1.5);
  }
  draw(ctx: Ctx, _now: number) {
    pageBackground(ctx);
    const s = this.sys, c = this.cursor;
    const LX = 176, LW = 470;
    box(ctx, LX, 72, LW, 652, "LRU Information");
    text(ctx, "Status", LX + 150, 94, UI.label, SIZE.small, "center");
    text(ctx, "Serial Number", LX + 200, 94, UI.label, SIZE.small, "left");
    text(ctx, "Version", LX + LW - 24, 94, UI.label, SIZE.small, "right");
    const vis = 23;
    const ci = c.isPrefix("lru") ? Number(c.current()!.id.slice(3)) : -1;
    const LRUS = this.lrus();
    if (ci >= 0) this.lruFirst = scrollFirst(ci, LRUS.length, vis, this.lruFirst);
    LRUS.slice(this.lruFirst, this.lruFirst + vis).forEach(([n, ser, ver], k) => {
      const i = this.lruFirst + k;
      const y = 120 + k * 26;
      field(ctx, n, LX + 12, y, { hl: i === ci, size: SIZE.small });
      const ok = this.lruOk(n);
      if (ok) text(ctx, "✓", LX + 150, y, UI.green, SIZE.label, "center", 700);
      else text(ctx, "✗", LX + 150, y, "#ff2a1a", SIZE.label, "center", 700);
      text(ctx, ok ? ser : "----------", LX + 200, y, UI.value, SIZE.label, "left");
      text(ctx, ok ? ver : "-----", LX + LW - 24, y, UI.value, SIZE.label, "right");
    });
    scrollbar(ctx, LX + LW - 8, 104, 600, LRUS.length, vis, this.lruFirst);
    const RX = 664, RW = 333, RR = RX + RW - 14;
    box(ctx, RX, 72, RW, 172, "Airframe");
    const af: [string, string][] = [
      ["Airframe", "Diamond DA40NG"],
      ["SYS Software Version", "2421.00"], // [EST]
      ["Configuration ID", "5C3A90E1"], // [EST]
      ["CRG Part Number", "190-02258-00"],
      ["System ID", "000000001"],
      ["Checklist", ({ invalid: "Invalid", none: "N/A" } as Record<string, string>)[s.ext.checklistFile?.() ?? ""] ?? "Available"], // [EST]
    ];
    af.forEach(([l, v], i) => {
      lab(ctx, l, RX + 10, 96 + i * 26);
      text(ctx, v, RR, 96 + i * 26, UI.value, SIZE.label, "right");
    });
    box(ctx, RX, 262, RW, 462, `${this.dbOf} Database`);
    const dbs = databases(s);
    const di = c.isPrefix("db") ? Number(c.current()!.id.slice(2)) : -1;
    if (di >= 0) this.dbFirst = Math.max(0, Math.min(dbs.length - 3, di - 1));
    let y = 286;
    const now = s.time.utc.getTime();
    for (const d of dbs.slice(this.dbFirst)) {
      if (y > 700) break;
      text(ctx, `${d.name} – INTERNAL`, RX + 10, y, di >= 0 && dbs[di] === d ? UI.cyan : UI.value, SIZE.small, "left");
      y += 24;
      const rows: [string, string, string?][] = [["Region", d.region]];
      if (d.effective) {
        const exp = d.expires && d.expires.getTime() < now;
        rows.push(["Cycle", d.cycle], ["Effective", fmtDateLong(d.effective).replace(/-(\d\d)(\d\d)$/, "-$2")], ["Expires", d.expires ? fmtDate(d.expires) : "----", exp ? UI.amber : UI.cyan]);
      } else rows.push(["Version", d.version ?? d.cycle]);
      for (const [l, v, col] of rows) {
        if (y > 712) break;
        lab(ctx, l, RX + 34, y);
        text(ctx, v, RR, y, col ?? UI.cyan, SIZE.label, "right");
        y += 22;
      }
      y += 4;
    }
    scrollbar(ctx, RX + RW - 8, 274, 440, dbs.length, 3, this.dbFirst);
    this.drawOverlays(ctx);
  }
}
function fmtDateLong(d: Date) {
  return fmtDate(d);
}

// ================================================================================================
// Aux - Databases
// ================================================================================================
export class DatabasesPage extends InfoPage {
  first = 0;
  // Standby databases selected to become active at the next avionics restart (the cyan arrows).
  activate = new Set<string>();
  details: DbInfo | null = null;
  // The bottom-card update in progress (pages/dbupdate.ts).
  upd: { status(): { update: string | null; sync: string | null } } | null = null;
  constructor(app: App) {
    super(app, "Aux", "Databases");
    this.fullWidth = false;
  }
  fields(): Field[] {
    // The small knob also steps from title to title (PG p462 step 16b), as the large knob does.
    return databases(this.sys).map((_, i) => ({ id: "db" + i, inner: (d: number) => (this.cursor.move(Math.sign(d)), true) }));
  }
  selected(): DbInfo | null {
    const c = this.cursor;
    if (!c.on || !c.isPrefix("db")) return null;
    return databases(this.sys)[Number(c.current()!.id.slice(2))] ?? null;
  }
  // A standby that can be activated: one with its own (verified) cycle different from the active one.
  canActivate(d: DbInfo) {
    return !!d.standbyCycle && d.standbyCycle !== d.cycle;
  }
  // Expired active databases switch to a valid standby by themselves (PG p459).
  arrowed(d: DbInfo, now: number) {
    if (this.activate.has(d.name)) return true;
    const sbEff = d.standbyEffective?.getTime() ?? 0;
    return !!d.expires && d.expires.getTime() < now && this.canActivate(d) && sbEff > (d.effective?.getTime() ?? 0);
  }
  softkeys(): Level {
    if (this.details) return Array(12).fill(null);
    return [null, null, null, null, null, null, key("Details", () => (this.details = this.selected()), { disabled: () => !this.selected() }), null, null, null, null, null];
  }
  noFrameKeys() {
    return !!this.details;
  }
  override handle(ev: GduEvent): boolean {
    if (this.details) {
      if (ev.kind === "key" && (ev.key === "ENT" || ev.key === "FMS_PUSH" || ev.key === "CLR")) this.details = null;
      return ev.kind === "key" || ev.knob === "FMS_INNER" || ev.knob === "FMS_OUTER";
    }
    if (ev.kind === "key" && ev.key === "ENT") {
      const d = this.selected();
      if (d && this.canActivate(d)) {
        if (this.activate.has(d.name)) this.activate.delete(d.name);
        else this.activate.add(d.name);
        return true;
      }
    }
    return super.handle(ev);
  }
  override leave() {
    super.leave();
    this.details = null;
  }
  draw(ctx: Ctx, _now: number) {
    pageBackground(ctx);
    const s = this.sys, c = this.cursor;
    box(ctx, 176, 80, 821, 104, "Status");
    const now = s.time.utc.getTime();
    const dbs = databases(s);
    const anyExpired = dbs.some((d) => d.expires && d.expires.getTime() < now);
    lab(ctx, "Databases", 186, 104);
    text(ctx, anyExpired ? "Expired Databases" : "OK", 342, 104, anyExpired ? UI.amber : UI.value, SIZE.label, "left");
    lab(ctx, "Database Update", 186, 134);
    const pending = dbs.some((d) => this.activate.has(d.name));
    const up = this.upd?.status();
    text(ctx, up?.update ?? (pending ? "Restart avionics to activate selected standby databases" : "No update in progress"), 342, 134, UI.value, SIZE.label, "left");
    // While a card update runs and after it: "Sync Status" (PG p461; the row's place is our own [EST]).
    if (up?.sync) {
      lab(ctx, "Sync Status", 186, 164);
      text(ctx, up.sync, 342, 164, UI.value, SIZE.label, "left");
    }
    box(ctx, 176, 208, 821, 494, "System Databases");
    text(ctx, "Standby (Effective)", 587, 232, UI.label, SIZE.label, "center");
    text(ctx, "Active (Expires)", 868, 232, UI.label, SIZE.label, "center");
    const ci = c.isPrefix("db") ? Number(c.current()!.id.slice(2)) : -1;
    const vis = 8;
    if (ci >= 0) this.first = scrollFirst(ci, dbs.length, vis, this.first);
    dbs.slice(this.first, this.first + vis).forEach((d, k) => {
      const i = this.first + k;
      const y = 262 + k * 55;
      dbIcon(ctx, d.icon, 203, y + 4);
      // p478 native: regular weight, slightly letter-spaced, cap height 12 px with its top 2-3 px under
      // the cycle's.
      ctx.save();
      (ctx as any).letterSpacing = "0.6px";
      field(ctx, d.name, 229, y + 1.5, { hl: i === ci, color: UI.label, size: 16, weight: 400 });
      ctx.restore();
      const early = d.standbyEffective && d.standbyEffective.getTime() > now;
      text(ctx, d.standbyCycle ?? d.cycle, 587, y - 4, UI.value, SIZE.body, "center");
      if (d.standbyEffective) text(ctx, fmtDate(d.standbyEffective), 587, y + 18, early ? UI.amber : UI.value, SIZE.small, "center");
      if (this.arrowed(d, now)) dbArrow(ctx, 728, y + 7);
      const exp = d.expires && d.expires.getTime() < now;
      text(ctx, d.cycle, 868, y - 4, exp ? UI.amber : UI.value, SIZE.body, "center");
      if (d.expires) text(ctx, fmtDate(d.expires), 868, y + 18, exp ? UI.amber : UI.value, SIZE.small, "center");
      line(ctx, 186, y + 32, 987, y + 32, UI.border, 1);
    });
    scrollbar(ctx, 990, 248, 430, dbs.length, vis, this.first);
    this.drawOverlays(ctx);
    if (this.details) this.drawDetails(ctx, this.details);
  }
  // Database Details: the database on each display (content not shown in the guide) [EST].
  drawDetails(ctx: Ctx, d: DbInfo) {
    const x = 330, y = 250, w = 520, h = 250;
    box(ctx, x, y, w, h, `${d.name} Database Details`, "rgba(30,34,38,0.98)");
    const cols = [x + 150, x + 300, x + 430];
    text(ctx, "Unit", x + 24, y + 34, UI.label, SIZE.label, "left");
    text(ctx, "Region", cols[0], y + 34, UI.label, SIZE.label, "center");
    text(ctx, "Standby", cols[1], y + 34, UI.label, SIZE.label, "center");
    text(ctx, "Active", cols[2], y + 34, UI.label, SIZE.label, "center");
    ["PFD1", "MFD1"].forEach((u, i) => {
      const ry = y + 70 + i * 50;
      text(ctx, u, x + 24, ry, UI.value, SIZE.label, "left");
      text(ctx, d.region, cols[0], ry, UI.value, SIZE.small, "center");
      text(ctx, d.standbyCycle ?? "----", cols[1], ry, UI.value, SIZE.label, "center");
      text(ctx, d.cycle, cols[2], ry, UI.value, SIZE.label, "center");
      if (d.standbyEffective) text(ctx, fmtDate(d.standbyEffective), cols[1], ry + 20, UI.value, SIZE.tiny, "center");
      if (d.expires) text(ctx, fmtDate(d.expires), cols[2], ry + 20, UI.value, SIZE.tiny, "center");
    });
    if (d.copyright) text(ctx, d.copyright, x + 24, y + 186, UI.label, SIZE.small, "left");
    text(ctx, "Press ENT or the FMS CRSR knob to close", x + w / 2, y + h - 18, UI.value, SIZE.small, "center");
  }
}
// The cyan double-headed arrow: this standby becomes active at the next restart.
function dbArrow(ctx: Ctx, x: number, y: number) {
  ctx.save();
  ctx.strokeStyle = ctx.fillStyle = UI.cyan;
  ctx.lineWidth = 2;
  ctx.beginPath();
  ctx.moveTo(x - 14, y);
  ctx.lineTo(x + 14, y);
  ctx.stroke();
  for (const sd of [-1, 1]) {
    ctx.beginPath();
    ctx.moveTo(x + sd * 18, y);
    ctx.lineTo(x + sd * 10, y - 6);
    ctx.lineTo(x + sd * 10, y + 6);
    ctx.closePath();
    ctx.fill();
  }
  ctx.restore();
}
