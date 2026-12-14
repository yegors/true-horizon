// The NRST page group: the nearest airports (with runways, frequencies and approaches), intersections,
// NDBs, VORs, VRPs, user waypoints, frequencies (ARTCC, FSS, weather) and airspaces, each with a map
// centred on the aircraft and a dashed line to the selected item. Up to 25 items within 200 NM. ENT on
// a frequency loads it into standby.
import type { App } from "../app";
import type { Airport, Approach, Facility, Intersection, Ndb, Vor, UserWaypoint } from "../nav/navdb";
import { facilityId } from "../nav/navdb";
import type { Level } from "../gdu/softkeys";
import type { GduEvent } from "../gdu/events";
import type { MapView } from "../sys/contracts";
import { Menu } from "../gdu/menu";
import { InfoPage, key, mapOptKey, tune } from "./base";
import { Field } from "./fields";
import { MapPane, dashedLine } from "./mappane";
import { Ctx, SIZE, line, measure, rect, text } from "../gdu/draw";
import { drawPfdWindowFrame } from "../pfd/windows";
import { RIGHT, UI, airportSymbol, box, facilitySymbol, field, fmtAlt, fmtBearing, fmtDistance, fmtLatPos, fmtLonPos, freqBox, magVar, option, pageBackground, regionName, scrollFirst, scrollbar, titleCase, valueUnit, vorSymbol, airportHard, longestRunway } from "./ui";
import { cityLine, freqRows, isShadow, runwayPairs } from "./aptdata";
import { approaches, drawApproachName, serviceLevel } from "./proc";
import { bearing, destination, distance } from "../nav/geo";
import { placeCity, varText, vorClass } from "./wpt-navaids";
import { AirspaceDb, Airspace, AS_KIND_NAME, limitText } from "../map/airspace";
const isVor = (v: { type?: string }) => /VOR/.test(v.type ?? "");

// The NRST lists scroll with either FMS knob (PG p104/p162 "turn the FMS Knob to scroll through the
// list"): the small knob on a numbered list item (apt3, freq1, wx0...) moves to the neighbouring item of
// the same list and stops at its ends; the large knob keeps moving through every field on the page.
function listScroll(fs: Field[], cursor: InfoPage["cursor"]): Field[] {
  const ids = new Set(fs.map((f) => f.id));
  return fs.map((f) => {
    const m = /^([a-z]+)(\d+)$/.exec(f.id);
    if (!m || f.inner) return f;
    const [, pre, n] = m;
    return {
      ...f,
      inner: (d: number) => {
        const j = Number(n) + Math.sign(d);
        if (!ids.has(pre + j)) return false;
        cursor.goto(pre + j);
        return true;
      },
    };
  });
}

// ---- Nearest airports with the Aux - System Setup filter ----------------------------------------------
export function nearestAirports(app: App, count = 25) {
  const s = app.sys;
  const f = s.settings.sys.nearestAirport as { runwaySurface: string; minLengthFt: number };
  const ok = (a: Airport) => {
    if (a.type === "heliport" || a.type === "closed" || isShadow(s.db, a)) return false;
    const rws = a.runways.filter((r) => (r.length ?? 0) >= f.minLengthFt);
    if (!rws.length) return a.runways.length === 0 && f.minLengthFt === 0 && f.runwaySurface === "ANY";
    const surf = f.runwaySurface;
    if (surf === "ANY") return true;
    if (surf === "HARD ONLY") return rws.some((r) => (r.surface ?? "") === "HARD");
    if (surf === "WATER") return rws.some((r) => r.surface === "WATER");
    return rws.some((r) => r.surface !== "WATER");
  };
  return s.db.nearest(s.db.aptIndex, s.sensors.gps, count, 200, ok);
}

// A list that follows the aircraft, refreshed every second, keeping the selected item selected.
class NearestList<T> {
  items: { item: T; dist: number; brg: number }[] = [];
  sel: T | null = null;
  first = 0;
  private at = 0;
  constructor(private source: () => { item: T; dist: number; brg: number }[]) {}
  refresh(force = false) {
    const now = performance.now();
    if (!force && now - this.at < 1000) return;
    this.at = now;
    this.items = this.source();
    if (this.sel && !this.items.some((x) => x.item === this.sel)) {
      // The selected item stays until another is chosen.
      const old = this.sel as any;
      if (old && old.lat !== undefined) this.items.push({ item: this.sel, dist: distance(this.pos(), old), brg: bearing(this.pos(), old) });
    }
    if (!this.sel && this.items[0]) this.sel = this.items[0].item;
  }
  pos = () => ({ lat: 0, lon: 0 });
  index() {
    return Math.max(0, this.items.findIndex((x) => x.item === this.sel));
  }
  selected() {
    return this.items.find((x) => x.item === this.sel) ?? null;
  }
}

abstract class NrstPage<T extends { lat: number; lon: number }> extends InfoPage {
  list: NearestList<T>;
  visibleRows = 5;
  constructor(app: App, name: string, source: () => { item: T; dist: number; brg: number }[], rangeNm = 10) {
    super(app, "NRST", name);
    this.list = new NearestList(source);
    this.list.pos = () => this.sys.sensors.gps;
    this.map = new MapPane(app.sys, "MFD_NRST", rangeNm);
  }
  override enter() {
    this.list.refresh(true);
  }
  listFields(prefix = "row"): Field[] {
    this.list.refresh();
    return this.list.items.map((x, i) => ({
      id: prefix + i,
      focus: () => (this.list.sel = x.item),
      ent: () => false,
    }));
  }
  selectedWaypoint(): Facility | null {
    return (this.list.sel as any) ?? null;
  }
  orientation(): MapView["orientation"] {
    const o = this.sys.settings.mfdMap.orientation;
    return o === "TRACK UP" ? "TRACK_UP" : o === "HDG UP" ? "HDG_UP" : "NORTH_UP";
  }
  drawMap(ctx: Ctx, now: number) {
    const pane = this.map!;
    const g = this.sys.sensors.gps;
    const sel = this.list.sel as any;
    const view = pane.view(g, sel ? { lat: sel.lat, lon: sel.lon, ident: facilityId(sel) } : null, this.orientation());
    pane.draw(ctx, view, now);
    if (sel && (g.valid || g.dr)) {
      const proj = pane.projector(view, now);
      const R = pane.rect;
      ctx.save();
      ctx.beginPath();
      ctx.rect(R.x, R.y, R.w, R.h);
      ctx.clip();
      dashedLine(ctx, proj(g.lat, g.lon), proj(sel.lat, sel.lon));
      ctx.restore();
    }
    line(ctx, 741, 55, 741, 738, "#4a5054", 2);
  }
  // The list box: arrow at the selected item, ident (cyan), symbol, bearing, distance.
  drawList(ctx: Ctx, title: string, x: number, y: number, w: number, h: number, rowsVisible: number, rowPrefix = "row") {
    box(ctx, x, y, w, h, title);
    const s = this.sys;
    const items = this.list.items;
    const c = this.cursor;
    if (!items.length) {
      text(ctx, "None Within 200nm", x + w / 2, y + 24, UI.value, SIZE.label, "center");
      return;
    }
    this.list.first = scrollFirst(this.list.index(), items.length, rowsVisible, this.list.first);
    items.slice(this.list.first, this.list.first + rowsVisible).forEach((it, k) => {
      const i = this.list.first + k;
      const yy = y + 20 + k * 22;
      if (it.item === this.list.sel) text(ctx, "➔", x + 8, yy, UI.value, SIZE.label, "left");
      field(ctx, facilityId(it.item as any), x + 30, yy, { color: UI.cyan, hl: c.is(rowPrefix + i) });
      facilitySymbol(ctx, it.item as any, x + 112, yy, 7);
      text(ctx, fmtBearing(s, it.brg, magVar(s)), x + 170, yy, UI.value, SIZE.label, "right");
      const [dv, du] = fmtDistance(s, it.dist);
      valueUnit(ctx, dv, du, x + w - 14, yy);
    });
    scrollbar(ctx, x + w - 7, y + 10, h - 20, items.length, rowsVisible, this.list.first);
  }
}

// ---- NRST - Nearest Airports -----------------------------------------------------------------------
export class NrstAirports extends NrstPage<Airport> {
  rwy = 0;
  freqFirst = 0;
  aprFirst = 0;
  constructor(app: App) {
    super(app, "Nearest Airports", () => nearestAirports(app));
  }
  apt(): Airport | null {
    return this.list.sel;
  }
  fields(): Field[] {
    const fs: Field[] = this.listFields("apt").map((f) => ({ ...f, focus: () => (f.focus?.(), (this.rwy = 0), (this.freqFirst = 0), (this.aprFirst = 0)) }));
    const a = this.apt();
    if (!a) return listScroll(fs, this.cursor);
    const pairs = runwayPairs(a);
    fs.push({ id: "rwy", enabled: () => pairs.length > 1, inner: (d) => void (this.rwy = Math.max(0, Math.min(pairs.length - 1, this.rwy + Math.sign(d)))) });
    freqRows(this.sys.db, a).forEach((r, i) => fs.push({ id: "freq" + i, ent: () => void tune(this.sys, r.mhz, r.nav ? "nav" : "com") }));
    approaches(a).forEach((p, i) => fs.push({ id: "apr" + i, ent: () => ((this.loadApproach(p)), true) }));
    return listScroll(fs, this.cursor);
  }
  loadApproach(p: Approach) {
    const a = this.apt();
    if (!a) return;
    const open = this.sys.ext.openProcLoading as ((kind: "APR", airport: string, id: string) => void) | undefined;
    if (open) open("APR", a.ident, p.ident);
    else (this.sys.ext.fmsOpenProc as ((k: "APR", ap: Airport, id: string) => void) | undefined)?.("APR", a, p.ident);
  }
  highlightedApproach(): Approach | null {
    const a = this.apt();
    const c = this.cursor.current();
    if (!a || !c || !c.id.startsWith("apr")) return null;
    return approaches(a)[Number(c.id.slice(3))] ?? null;
  }
  softkeys(): Level {
    const goto = (prefix: string) => () => {
      const fs = this.fields();
      const f = fs.find((x) => x.id.startsWith(prefix) && (!x.enabled || x.enabled()));
      if (!f) return;
      if (prefix === "apt") this.cursor.goto("apt" + this.list.index());
      else this.cursor.goto(f.id);
    };
    const a = this.apt();
    return [
      null,
      null,
      mapOptKey(this.app),
      null,
      key("APT", goto("apt")),
      key("RNWY", goto("rwy"), { disabled: () => !a || runwayPairs(a).length < 2 }),
      key("FREQ", goto("freq"), { disabled: () => !a || !freqRows(this.sys.db, a).length }),
      key("APR", goto("apr"), { disabled: () => !a || !approaches(a).length }),
      null,
      key("LD APR", () => {
        const p = this.highlightedApproach();
        if (p) this.loadApproach(p);
      }, { disabled: () => !this.highlightedApproach() }),
      // An airport without charts opens the chart view on the "No Available Charts" banner (PG p404-405).
      key("Charts", () => this.sys.ext.openCharts?.(a?.ident), { disabled: () => !a || !this.sys.ext.openCharts }),
      null,
    ];
  }
  override menu(): Menu {
    const sk = this.softkeys();
    const press = (i: number) => () => sk[i]?.press?.();
    return new Menu("Page Menu", [
      { label: "Select Airport Window", action: press(4) },
      { label: "Select Runway Window", enabled: !sk[5]?.disabled?.(), action: press(5) },
      { label: "Select Frequency Window", enabled: !sk[6]?.disabled?.(), action: press(6) },
      { label: "Select Approach Window", enabled: !sk[7]?.disabled?.(), action: press(7) },
      { label: "Load Approach", enabled: !!this.highlightedApproach(), action: press(9) },
      { label: "Charts", enabled: !sk[10]?.disabled?.(), action: press(10) },
    ]);
  }
  draw(ctx: Ctx, now: number) {
    pageBackground(ctx);
    this.list.refresh();
    this.drawMap(ctx, now);
    const x = RIGHT.x, w = RIGHT.w, s = this.sys, c = this.cursor;
    this.drawList(ctx, "Nearest Airports", x, 69, w, 128, 5, "apt");
    const a = this.apt();
    box(ctx, x, 207, w, 56, "Information");
    box(ctx, x, 273, w, 70, "Runways");
    box(ctx, x, 353, w, 158, "Frequencies");
    box(ctx, x, 521, w, 213, "Approaches");
    if (!a) {
      this.drawOverlays(ctx);
      return;
    }
    text(ctx, titleCase(a.name), x + 10, 225, UI.value, SIZE.label, "left");
    text(ctx, cityLine(a), x + 10, 247, UI.value, SIZE.label, "left");
    const [ev, eu] = fmtAlt(s, a.elev ?? 0);
    valueUnit(ctx, ev, eu, x + w - 12, 247);
    const pairs = runwayPairs(a);
    const p = pairs[Math.min(this.rwy, pairs.length - 1)];
    if (p) {
      if (pairs.length > 1) option(ctx, p.name, x + 110, 291, c.is("rwy"), UI.value);
      else text(ctx, p.name, x + 20, 291, UI.value, SIZE.label, "left");
      const [lv, lu] = fmtAlt(s, p.length), [wv, wu] = fmtAlt(s, p.width);
      let cx = x + 26;
      cx += valueUnit(ctx, lv, lu, cx, 315, UI.value, SIZE.label, "left");
      text(ctx, "x", cx + 9, 315, UI.value, SIZE.label, "center");
      valueUnit(ctx, wv, wu, cx + 18, 315, UI.value, SIZE.label, "left");
      text(ctx, p.surface.replace(" Surface", ""), x + w - 12, 315, UI.value, SIZE.small, "right");
    }
    const rows = freqRows(s.db, a);
    const fvis = 6;
    const fi = c.isPrefix("freq") ? Number(c.current()!.id.slice(4)) : -1;
    if (fi >= 0) this.freqFirst = scrollFirst(fi, rows.length, fvis, this.freqFirst);
    rows.slice(this.freqFirst, this.freqFirst + fvis).forEach((r, k) => {
      const i = this.freqFirst + k;
      const yy = 373 + k * 22;
      text(ctx, r.label, x + 10, yy, UI.value, SIZE.label, "left");
      if (r.tag) text(ctx, r.tag, x + w - 96, yy + 1, UI.value, SIZE.tiny, "right");
      freqBox(ctx, r.nav ? r.mhz.toFixed(2) : r.mhz.toFixed(3), x + w - 16, yy, i === fi);
    });
    scrollbar(ctx, x + w - 7, 362, 140, rows.length, fvis, this.freqFirst);
    const aps = approaches(a);
    const avis = 8;
    const ai = c.isPrefix("apr") ? Number(c.current()!.id.slice(3)) : -1;
    if (ai >= 0) this.aprFirst = scrollFirst(ai, aps.length, avis, this.aprFirst);
    if (!aps.length) text(ctx, "None", x + 10, 541, UI.value, SIZE.label, "left");
    aps.slice(this.aprFirst, this.aprFirst + avis).forEach((ap, k) => {
      const i = this.aprFirst + k;
      const yy = 541 + k * 23;
      if (i === ai) rect(ctx, x + 6, yy - 10, w - 20, 21, UI.cyan);
      drawApproachName(ctx, ap, x + 10, yy, i === ai ? "#000" : UI.cyan, SIZE.small, `${a.ident}-`);
    });
    scrollbar(ctx, x + w - 7, 530, 196, aps.length, avis, this.aprFirst);
    void serviceLevel;
    this.drawOverlays(ctx);
  }
}

// ---- Intersections, NDB, VOR, VRP, User --------------------------------------------------------------
export class NrstSimple extends NrstPage<Facility> {
  constructor(app: App, public kind: "int" | "ndb" | "vor" | "vrp" | "user") {
    super(
      app,
      { int: "Nearest Intersections", ndb: "Nearest NDB", vor: "Nearest VOR", vrp: "Nearest VRP", user: "Nearest User WPTS" }[kind],
      () => {
        const s = app.sys;
        const p = s.sensors.gps;
        if (kind === "vrp") return [];
        const idx = kind === "int" ? s.db.intIndex : kind === "ndb" ? s.db.ndbIndex : kind === "vor" ? s.db.vorIndex : s.db.userIndex;
        // The VOR list holds VORs (VOR, VOR-DME, VORTAC), not the stand-alone DMEs of localizers (PG p168).
        return s.db.nearest(idx as any, p, 25, 200, kind === "vor" ? (isVor as any) : undefined) as any;
      },
      kind === "int" ? 5 : 15,
    );
  }
  fields(): Field[] {
    const fs = this.listFields();
    const f = this.list.sel;
    if (f && (this.kind === "vor" || this.kind === "ndb")) {
      fs.push({ id: "freq", enabled: () => this.kind === "vor", ent: () => void (this.kind === "vor" && tune(this.sys, (f as Vor).freq, "nav")) });
    }
    return listScroll(fs, this.cursor);
  }
  softkeys(): Level {
    const k: Level = [null, null, mapOptKey(this.app), null, null, null, null, null, null, null, null, null];
    if (this.kind === "vor") {
      k[4] = key("VOR", () => this.cursor.goto("row" + this.list.index()));
      k[5] = key("FREQ", () => this.cursor.goto("freq"), { disabled: () => !this.list.sel });
    }
    return k;
  }
  override menu(): Menu | null {
    if (this.kind !== "vor") return null;
    return new Menu("Page Menu", [
      { label: "Select VOR Window", action: () => this.cursor.goto("row" + this.list.index()) },
      { label: "Select Frequency Window", enabled: !!this.list.sel, action: () => this.cursor.goto("freq") },
    ]);
  }
  draw(ctx: Ctx, now: number) {
    pageBackground(ctx);
    this.list.refresh();
    this.drawMap(ctx, now);
    const x = RIGHT.x, w = RIGHT.w, s = this.sys, L = x + 10, R = x + w - 12;
    const title = { int: "Nearest INT", ndb: "Nearest NDB", vor: "Nearest VOR", vrp: "Nearest VRP", user: "Nearest User" }[this.kind];
    const rows = 12;
    const lh = 20 + rows * 22;
    this.drawList(ctx, title, x, 69, w, lh, rows);
    const f = this.list.sel;
    let y = 69 + lh + 14;
    switch (this.kind) {
      case "int": {
        box(ctx, x, y, w, 58, "Information");
        if (f) {
          text(ctx, fmtLatPos(s, f.lat), L, y + 18, UI.value, SIZE.label, "left");
          text(ctx, fmtLonPos(s, f.lon), L, y + 40, UI.value, SIZE.label, "left");
        }
        y += 72;
        box(ctx, x, y, w, 66, "Reference VOR");
        if (f) {
          const nv = s.db.nearest(s.db.vorIndex, f, 1, 200, isVor)[0];
          if (nv) {
            const v = nv.item;
            text(ctx, v.id, L, y + 20, UI.cyan, SIZE.label, "left");
            vorSymbol(ctx, v.type, L + 62, y + 20, 7);
            text(ctx, v.freq.toFixed(2), R, y + 20, UI.value, SIZE.label, "right");
            text(ctx, fmtBearing(s, bearing(v, f), v.var ?? magVar(s)), L + 60, y + 44, UI.value, SIZE.label, "right");
            const [dv, du] = fmtDistance(s, nv.dist);
            valueUnit(ctx, dv, du, R, y + 44);
          }
        }
        break;
      }
      case "ndb": {
        const n = f as Ndb | null;
        box(ctx, x, y, w, 102, "Information");
        if (n) {
          text(ctx, titleCase(n.name), L, y + 18, UI.value, SIZE.label, "left");
          text(ctx, placeCity(n.name, n), L, y + 40, UI.value, SIZE.label, "left");
          text(ctx, fmtLatPos(s, n.lat), L, y + 62, UI.value, SIZE.label, "left");
          text(ctx, fmtLonPos(s, n.lon), L, y + 84, UI.value, SIZE.label, "left");
        }
        y += 116;
        box(ctx, x, y, w, 40, "Frequency");
        if (n) text(ctx, n.freq.toFixed(1), L, y + 20, UI.value, SIZE.label, "left");
        break;
      }
      case "vor": {
        const v = f as Vor | null;
        box(ctx, x, y, w, 102, "Information");
        if (v) {
          text(ctx, titleCase(v.name), L, y + 18, UI.value, SIZE.label, "left");
          text(ctx, vorClass(v), L, y + 40, UI.value, SIZE.label, "left");
          text(ctx, varText(v.var), R, y + 40, UI.value, SIZE.label, "right");
          text(ctx, fmtLatPos(s, v.lat), L, y + 62, UI.value, SIZE.label, "left");
          text(ctx, fmtLonPos(s, v.lon), L, y + 84, UI.value, SIZE.label, "left");
        }
        y += 116;
        box(ctx, x, y, w, 40, "Frequency");
        if (v) freqBox(ctx, v.freq.toFixed(2), L + 66, y + 20, this.cursor.is("freq"));
        void placeCity;
        break;
      }
      case "vrp":
        box(ctx, x, y, w, 80, "Information");
        break;
      case "user": {
        const u = f as UserWaypoint | null;
        box(ctx, x, y, w, 80, "Information");
        if (u) {
          text(ctx, u.comment ?? "", L, y + 18, UI.value, SIZE.label, "left");
          text(ctx, fmtLatPos(s, u.lat), L, y + 40, UI.value, SIZE.label, "left");
          text(ctx, fmtLonPos(s, u.lon), L, y + 62, UI.value, SIZE.label, "left");
        }
        y += 94;
        box(ctx, x, y, w, 44, "Reference");
        if (u) {
          const nv = s.db.nearest(s.db.vorIndex, u, 1, 200, isVor)[0];
          if (nv) {
            text(ctx, nv.item.id, L, y + 22, UI.cyan, SIZE.label, "left");
            text(ctx, fmtBearing(s, bearing(nv.item, u), nv.item.var ?? magVar(s)), L + 120, y + 22, UI.value, SIZE.label, "right");
            const [dv, du] = fmtDistance(s, nv.dist);
            valueUnit(ctx, dv, du, R, y + 22);
          }
        }
        break;
      }
    }
    void regionName;
    void airportSymbol;
    this.drawOverlays(ctx);
  }
}

// ---- Nearest Frequencies --------------------------------------------------------------------------------
interface FreqItem {
  name: string;
  mhz: number;
  lat: number;
  lon: number;
  tag: string;
}
export class NrstFrequencies extends InfoPage {
  first: Record<string, number> = { artcc: 0, fss: 0, wx: 0 };
  private cache: { at: number; artcc: FreqItem[]; fss: FreqItem[]; wx: FreqItem[] } | null = null;
  constructor(app: App) {
    super(app, "NRST", "Nearest Frequencies");
    this.map = new MapPane(app.sys, "MFD_NRST", 25);
  }
  lists() {
    const now = performance.now();
    if (this.cache && now - this.cache.at < 2000) return this.cache;
    const s = this.sys;
    const p = s.sensors.gps;
    const near = s.db.nearest(s.db.aptIndex, p, 600, 200);
    const artcc: FreqItem[] = [], fss: FreqItem[] = [], wx: FreqItem[] = [];
    const seen = new Set<string>();
    for (const { item: a } of near) {
      for (const f of a.freqs) {
        if (f.mhz < 118 || f.mhz >= 137) continue;
        const k = f.type + f.mhz;
        if (seen.has(k)) continue;
        if (f.type === "CENTER") {
          seen.add(k);
          artcc.push({ name: titleCase(f.name.replace(/\s*CNTR|\s*CENTER/i, "")) || "Seattle", mhz: f.mhz, lat: a.lat, lon: a.lon, tag: "" });
        } else if (f.type === "RDO" || f.type === "FSS") {
          seen.add(k);
          fss.push({ name: titleCase(f.name.replace(/\s*RDO/i, "")) || "Seattle", mhz: f.mhz, lat: a.lat, lon: a.lon, tag: /122\.2/.test(f.mhz.toFixed(1)) ? "" : "RX" });
        } else if (/ASOS|AWOS|ATIS/.test(f.type)) {
          seen.add(k);
          wx.push({ name: a.ident, mhz: f.mhz, lat: a.lat, lon: a.lon, tag: f.type.replace("-3P", "").replace("D-", "") });
        }
      }
    }
    const by = (l: FreqItem[]) => l.sort((x, y) => distance(p, x) - distance(p, y)).slice(0, 25);
    this.cache = { at: now, artcc: by(artcc), fss: by(fss), wx: by(wx) };
    return this.cache;
  }
  fields(): Field[] {
    const l = this.lists();
    const fs: Field[] = [];
    l.artcc.forEach((f, i) => fs.push({ id: "artcc" + i, ent: () => void tune(this.sys, f.mhz, "com") }));
    l.fss.forEach((f, i) => fs.push({ id: "fss" + i, ent: () => void tune(this.sys, f.mhz, "com") }));
    l.wx.forEach((f, i) => fs.push({ id: "wx" + i, ent: () => void tune(this.sys, f.mhz, "com") }));
    return listScroll(fs, this.cursor);
  }
  softkeys(): Level {
    const l = this.lists();
    return [
      null,
      null,
      mapOptKey(this.app),
      null,
      key("ARTCC", () => this.cursor.goto("artcc0"), { disabled: () => !l.artcc.length }),
      key("FSS", () => this.cursor.goto("fss0"), { disabled: () => !l.fss.length }),
      key("WX", () => this.cursor.goto("wx0"), { disabled: () => !l.wx.length }),
      null,
      null,
      null,
      null,
      null,
    ];
  }
  override menu(): Menu {
    return new Menu("Page Menu", [
      { label: "Select ARTCC Window", action: () => this.cursor.goto("artcc0") },
      { label: "Select FSS Window", action: () => this.cursor.goto("fss0") },
      { label: "Select WX Window", action: () => this.cursor.goto("wx0") },
    ]);
  }
  draw(ctx: Ctx, now: number) {
    pageBackground(ctx);
    const s = this.sys, g = s.sensors.gps;
    const pane = this.map!;
    pane.draw(ctx, pane.view(g, null), now);
    line(ctx, 741, 55, 741, 738, "#4a5054", 2);
    const l = this.lists();
    const x = RIGHT.x, w = RIGHT.w, c = this.cursor;
    const section = (title: string, id: string, items: FreqItem[], y: number, rows: number, withBrg: boolean) => {
      const rowH = withBrg ? 44 : 22;
      const h = 14 + rows * rowH;
      box(ctx, x, y, w, h, title);
      const ci = c.isPrefix(id) ? Number(c.current()!.id.slice(id.length)) : -1;
      if (ci >= 0) this.first[id] = scrollFirst(ci, items.length, rows, this.first[id]);
      if (!items.length) text(ctx, "None Within 200nm", x + w / 2, y + 20, UI.value, SIZE.label, "center");
      items.slice(this.first[id], this.first[id] + rows).forEach((f, k) => {
        const i = this.first[id] + k;
        const yy = y + 18 + k * rowH;
        text(ctx, f.name, x + 10, yy, UI.cyan, SIZE.label, "left");
        if (withBrg) {
          text(ctx, fmtBearing(s, bearing(g, f), magVar(s)), x + 70, yy + 22, UI.value, SIZE.label, "right");
          const [dv, du] = fmtDistance(s, distance(g, f));
          valueUnit(ctx, dv, du, x + 150, yy + 22);
          freqBox(ctx, f.mhz.toFixed(3), x + w - 14, yy + 22, i === ci);
        } else {
          if (f.tag) text(ctx, f.tag, x + 120, yy, UI.value, SIZE.small, "left");
          freqBox(ctx, f.mhz.toFixed(3), x + w - 14, yy, i === ci);
        }
      });
      scrollbar(ctx, x + w - 7, y + 8, h - 16, items.length, rows, this.first[id]);
      return y + h + 14;
    };
    let y = section("ARTCC", "artcc", l.artcc, 69, 3, true);
    y = section("FSS", "fss", l.fss, y, 4, false);
    section("Weather", "wx", l.wx, y, Math.floor((734 - y - 14) / 22), false);
    this.drawOverlays(ctx);
  }
}

// ---- Nearest Airspaces -----------------------------------------------------------------------------------
export type AirspaceStatus = "INSIDE" | "AHEAD" | "AHEAD < 2NM" | "WITHIN 2NM" | "";
export interface AirspaceAlertItem {
  a: Airspace;
  status: AirspaceStatus;
  inSeconds: number | null;
}
const ownAirspace = new AirspaceDb();
let ownLoading = false;
export function airspaceDb(app: App): AirspaceDb {
  const ext = app.sys.ext.airspaceDb as AirspaceDb | undefined;
  if (ext && ext.ready) return ext;
  if (!ownLoading) {
    ownLoading = true;
    void ownAirspace.load("data/airspace.bin");
  }
  return ownAirspace;
}
function edgeDistanceNm(a: Airspace, p: { lat: number; lon: number }): number {
  let best = Infinity;
  const cos = Math.cos((p.lat * Math.PI) / 180);
  for (const r of a.rings) {
    const n = r.length / 2;
    for (let i = 0, j = n - 1; i < n; j = i++) {
      const ax = (r[j * 2 + 1] - p.lon) * 60 * cos, ay = (r[j * 2] - p.lat) * 60;
      const bx = (r[i * 2 + 1] - p.lon) * 60 * cos, by = (r[i * 2] - p.lat) * 60;
      const dx = bx - ax, dy = by - ay;
      const t = Math.max(0, Math.min(1, -(ax * dx + ay * dy) / Math.max(1e-9, dx * dx + dy * dy)));
      best = Math.min(best, Math.hypot(ax + t * dx, ay + t * dy));
    }
  }
  return best;
}
// Airspace alert state for the aircraft (PG §5 Airspace Alerts): inside, ahead within 10 minutes,
// near (within 2 NM). Vertical relevance uses the altitude buffer.
export function airspaceAlerts(app: App): AirspaceAlertItem[] {
  const s = app.sys;
  const g = s.sensors.gps;
  if (!g.valid && !g.dr) return [];
  const db = airspaceDb(app);
  const buf = s.settings.sys.airspaceAlerts.altitudeBufferFt;
  const alt = s.sensors.air.valid ? s.sensors.air.alt : g.altFt;
  const out: AirspaceAlertItem[] = [];
  const ahead = [] as { lat: number; lon: number; t: number }[];
  for (let t = 15; t <= 600; t += 15) ahead.push({ ...destination(g, g.track, (g.gs * t) / 3600), t });
  for (const a of db.list) {
    if (a.north < g.lat - 0.6 || a.south > g.lat + 0.6 || a.west > g.lon + 0.9 || a.east < g.lon - 0.9) continue;
    const floor = a.flags & 1 ? a.floorFt + (s.sim.get("GroundFt") || 0) : a.floorFt;
    const ceil = a.flags & 4 ? 1e6 : a.flags & 2 ? a.ceilingFt + (s.sim.get("GroundFt") || 0) : a.ceilingFt;
    if (alt < floor - buf || alt > ceil + buf) continue;
    let status: AirspaceStatus = "";
    let inSeconds: number | null = null;
    if (AirspaceDb.contains(a, g.lat, g.lon)) status = "INSIDE";
    else {
      const d = edgeDistanceNm(a, g);
      if (g.gs > 30) {
        const hit = ahead.find((p) => AirspaceDb.contains(a, p.lat, p.lon));
        if (hit) {
          inSeconds = hit.t;
          status = d < 2 ? "AHEAD < 2NM" : "AHEAD";
        }
      }
      if (!status && d < 2) status = "WITHIN 2NM";
    }
    if (status) out.push({ a, status, inSeconds });
  }
  const rank: Record<string, number> = { INSIDE: 0, "AHEAD < 2NM": 1, AHEAD: 2, "WITHIN 2NM": 3 };
  return out.sort((x, y) => rank[x.status] - rank[y.status] || (x.inSeconds ?? 0) - (y.inSeconds ?? 0));
}

export class NrstAirspaces extends InfoPage {
  sel = 0;
  first = 0;
  freqFirst = 0;
  private items: AirspaceAlertItem[] = [];
  private at = 0;
  constructor(app: App) {
    super(app, "NRST", "Nearest Airspaces");
    this.map = new MapPane(app.sys, "MFD_NRST", 15);
  }
  refresh() {
    const now = performance.now();
    if (now - this.at < 1000) return;
    this.at = now;
    const prev = this.items[this.sel]?.a;
    this.items = airspaceAlerts(this.app);
    const j = prev ? this.items.findIndex((x) => x.a === prev) : -1;
    this.sel = j >= 0 ? j : Math.min(this.sel, Math.max(0, this.items.length - 1));
  }
  freqs() {
    const it = this.items[this.sel];
    if (!it) return [];
    const apt = it.a.airport ? this.sys.db.airport(it.a.airport.length === 3 ? "K" + it.a.airport : it.a.airport) : undefined;
    return apt ? freqRows(this.sys.db, apt).filter((r) => !r.nav) : [];
  }
  fields(): Field[] {
    this.refresh();
    const fs: Field[] = this.items.map((_, i) => ({ id: "as" + i, focus: () => (this.sel = i) }));
    this.freqs().forEach((r, i) => fs.push({ id: "freq" + i, ent: () => void tune(this.sys, r.mhz, "com") }));
    return listScroll(fs, this.cursor);
  }
  softkeys(): Level {
    return [
      null,
      null,
      mapOptKey(this.app),
      null,
      null,
      null,
      key("Alerts", () => this.items.length && this.cursor.goto("as" + this.sel), { disabled: () => !this.items.length }),
      key("FREQ", () => this.cursor.goto("freq0"), { disabled: () => !this.freqs().length }),
      null,
      null,
      null,
      null,
    ];
  }
  override menu(): Menu {
    return new Menu("Page Menu", [
      { label: "Select Alerts Window", enabled: this.items.length > 0, action: () => this.cursor.goto("as" + this.sel) },
      { label: "Select Frequency Window", enabled: this.freqs().length > 0, action: () => this.cursor.goto("freq0") },
    ]);
  }
  draw(ctx: Ctx, now: number) {
    pageBackground(ctx);
    this.refresh();
    const s = this.sys, g = s.sensors.gps;
    const pane = this.map!;
    const it = this.items[this.sel];
    const view = pane.view(g, it ? { lat: it.a.labelLat, lon: it.a.labelLon, ident: it.a.name } : null);
    pane.draw(ctx, view, now);
    line(ctx, 741, 55, 741, 738, "#4a5054", 2);
    const x = RIGHT.x, w = RIGHT.w, c = this.cursor, L = x + 10, R = x + w - 12;
    const rows = 5;
    box(ctx, x, 69, w, 20 + rows * 42, "Airspace Alerts");
    if (!this.items.length) text(ctx, "No Airspace Alerts", x + w / 2, 92, UI.value, SIZE.label, "center");
    this.first = scrollFirst(this.sel, this.items.length, rows, this.first);
    this.items.slice(this.first, this.first + rows).forEach((x2, k) => {
      const i = this.first + k;
      const yy = 89 + k * 42;
      text(ctx, String(i + 1), L, yy, UI.cyan, SIZE.label, "left");
      field(ctx, x2.a.name.toUpperCase().slice(0, 20), L + 22, yy, { color: UI.value, hl: c.is("as" + i) });
      text(ctx, x2.status, L + 22, yy + 21, x2.status === "INSIDE" ? UI.value : UI.value, SIZE.small, "left");
      const t = x2.inSeconds;
      const ts = t === null ? "__:__:__" : `00:${String(Math.floor(t / 60)).padStart(2, "0")}:${String(t % 60).padStart(2, "0")}`;
      text(ctx, x2.status.startsWith("AHEAD") ? ts : "__:__:__", R, yy + 21, UI.value, SIZE.small, "right");
    });
    scrollbar(ctx, x + w - 7, 79, rows * 42, this.items.length, rows, this.first);
    let y = 69 + 20 + rows * 42 + 14;
    box(ctx, x, y, w, 58, "Airspace, Agency");
    if (it) {
      text(ctx, kindShort(it.a), L, y + 18, UI.value, SIZE.label, "left");
      text(ctx, agency(this.app, it.a), L, y + 40, UI.value, SIZE.label, "left");
    }
    y += 72;
    box(ctx, x, y, w, 58, "Vertical Limits");
    if (it) {
      const lim = (ceil: boolean) => limitText(it.a, ceil).replace(" MSL", " msl").replace(" AGL", " agl").replace("FT ", "FT");
      text(ctx, lim(true), L, y + 18, UI.value, SIZE.label, "left");
      text(ctx, lim(false), L, y + 40, UI.value, SIZE.label, "left");
      line(ctx, L, y + 29, L + 130, y + 29, UI.border, 1);
    }
    y += 72;
    const fh = 734 - y;
    box(ctx, x, y, w, fh, "Frequencies");
    const fr = this.freqs();
    if (it && it.a.airport) text(ctx, it.a.airport.length === 3 ? "K" + it.a.airport : it.a.airport, L, y + 18, UI.value, SIZE.label, "left");
    const fvis = Math.floor((fh - 40) / 22);
    const fi = c.isPrefix("freq") ? Number(c.current()!.id.slice(4)) : -1;
    if (fi >= 0) this.freqFirst = scrollFirst(fi, fr.length, fvis, this.freqFirst);
    fr.slice(this.freqFirst, this.freqFirst + fvis).forEach((r, k) => {
      const i = this.freqFirst + k;
      const yy = y + 40 + k * 22;
      text(ctx, r.label, L, yy, UI.value, SIZE.label, "left");
      if (r.tag) text(ctx, r.tag, x + w - 96, yy + 1, UI.value, SIZE.tiny, "right");
      freqBox(ctx, r.mhz.toFixed(3), x + w - 16, yy, i === fi);
    });
    this.drawOverlays(ctx);
    void fmtLatPos;
    void fmtLonPos;
    void longestRunway;
    void airportHard;
  }
}
function kindShort(a: Airspace): string {
  const k = AS_KIND_NAME[a.kind] ?? "OTHER";
  return k.replace("CLASS ", "CL ").replace("RESTRICTED", "RESTRICTED").replace("WARNING", "WARNING");
}
function agency(app: App, a: Airspace): string {
  if (a.airport) {
    const apt = app.sys.db.airport(a.airport.length === 3 ? "K" + a.airport : a.airport);
    const f = apt?.freqs.find((x) => x.type === "APPROACH") ?? apt?.freqs.find((x) => x.type === "TOWER");
    if (apt && f) {
      // "SEATTLE APP": the facility's own name when the source gives one, else the city.
      const named = /[A-Z]{3,}/.test(f.name.replace(/APP|DEP|TWR|TRML|\//g, "").trim());
      const who = named ? f.name.replace(/\s*(APP\/DEP|APP|DEP|TWR).*$/, "").trim() : (apt.city ?? apt.name).toUpperCase();
      return `${who} ${f.type === "APPROACH" ? "APP" : "TWR"}`.slice(0, 22);
    }
  }
  return (a.detail || a.name).slice(0, 22);
}

// ---- PFD Nearest Airports window ----------------------------------------------------------------------
export const PFD_NRST = { x: 720, y: 490, w: 302, h: 222 };
export function pfdNearestWindow(app: App) {
  const s = app.sys;
  let items = nearestAirports(app);
  let at = performance.now();
  let row = 0; // 2 per airport: ident, frequency
  let first = 0;
  let info: Airport | null = null; // the Airport Information window
  const comOf = (a: Airport) => {
    const order = ["TOWER", "CTAF", "UNICOM", "MF", "ATF"];
    for (const t of order) {
      const f = a.freqs.find((x) => x.type === t);
      if (f) return { name: t === "CTAF" ? (/UNICOM/.test(f.name) ? "UNICOM" : "MULTICOM") : t === "MF" || t === "ATF" ? "MULTICOM" : t, mhz: f.mhz };
    }
    return null;
  };
  const bestApr = (a: Airport) => {
    const ap = approaches(a);
    if (ap.some((p) => p.type === "ILS")) return "ILS";
    if (ap.some((p) => /RNAV|GPS/.test(p.type))) return "RNA";
    if (ap.some((p) => /LOC|LDA|SDF/.test(p.type))) return "LOC";
    if (ap.some((p) => /VOR/.test(p.type))) return "VOR";
    if (ap.some((p) => /NDB/.test(p.type))) return "NDB";
    return "";
  };
  return {
    id: "nrst",
    // D-> with the window open: the airport highlighted (PG p184), or the one whose information shows.
    selectedWaypoint: (): Airport | null => info ?? items[row >> 1]?.item ?? null,
    draw(ctx: Ctx) {
      const now = performance.now();
      if (now - at > 2000) {
        const sel = items[row >> 1]?.item;
        items = nearestAirports(app);
        const j = sel ? items.findIndex((x) => x.item === sel) : -1;
        if (j >= 0) row = j * 2 + (row & 1);
        at = now;
      }
      const W = PFD_NRST;
      if (info) {
        const a = info;
        drawPfdWindowFrame(ctx, "Airport Information", W);
        text(ctx, a.ident, W.x + 10, W.y + 42, UI.value, SIZE.body, "left");
        airportSymbol(ctx, a, W.x + 82, W.y + 42, 7);
        text(ctx, cityLine(a), W.x + W.w - 10, W.y + 42, UI.value, SIZE.small, "right");
        text(ctx, titleCase(a.name), W.x + 10, W.y + 68, UI.value, SIZE.label, "left");
        const [ev, eu] = fmtAlt(s, a.elev ?? 0);
        text(ctx, a.private ? "Private" : "Public", W.x + 10, W.y + 94, UI.value, SIZE.label, "left");
        text(ctx, "UTC-8", W.x + 120, W.y + 94, UI.value, SIZE.label, "left");
        valueUnit(ctx, ev, eu, W.x + W.w - 10, W.y + 94);
        text(ctx, regionName((a as any).region, a.lat, a.lon), W.x + 10, W.y + 120, UI.value, SIZE.label, "left");
        text(ctx, fmtLatPos(s, a.lat), W.x + 10, W.y + 146, UI.value, SIZE.label, "left");
        text(ctx, fmtLonPos(s, a.lon), W.x + 10, W.y + 170, UI.value, SIZE.label, "left");
        const bw = 60;
        rect(ctx, W.x + W.w / 2 - bw / 2, W.y + 186, bw, 22, UI.cyan);
        text(ctx, "BACK", W.x + W.w / 2, W.y + 197, "#000", SIZE.label, "center");
        return;
      }
      drawPfdWindowFrame(ctx, "Nearest Airports", W);
      if (!items.length) {
        text(ctx, "None Within 200nm", W.x + W.w / 2, W.y + 60, UI.value, SIZE.label, "center");
        return;
      }
      const sel = row >> 1;
      first = scrollFirst(sel, items.length, 3, first);
      items.slice(first, first + 3).forEach((it, k) => {
        const i = first + k;
        const a = it.item;
        // Geometry from the native figure (PG p120): 63 px per airport, separators at y 576 / 639,
        // the bearing ends x 873, distance x 937, approach and runway length x 998, frequency x 890.
        const y0 = W.y + 26 + k * 63;
        if (k > 0) line(ctx, W.x + 4, y0 - 2.5, W.x + W.w - 12, y0 - 2.5, "#56606a", 1);
        field(ctx, a.ident, W.x + 8, y0 + 13, { color: UI.cyan, size: SIZE.body, hl: row === i * 2, minW: 56 });
        airportSymbol(ctx, a, W.x + 85, y0 + 13, 9);
        text(ctx, fmtBearing(s, it.brg, magVar(s)), W.x + 155, y0 + 13, UI.value, SIZE.body, "right");
        const [dv, du] = fmtDistance(s, it.dist);
        valueUnit(ctx, dv, du, W.x + 219, y0 + 13, UI.value, SIZE.body);
        text(ctx, bestApr(a), W.x + W.w - 23, y0 + 13, UI.value, SIZE.body, "right");
        const com = comOf(a);
        if (com) {
          text(ctx, com.name, W.x + 8, y0 + 43, UI.value, 16, "left", 400);
          field(ctx, com.mhz.toFixed(3), W.x + 172, y0 + 43, { color: UI.cyan, size: 20, align: "right", hl: row === i * 2 + 1 });
        }
        const rw = longestRunway(a);
        if (rw) {
          text(ctx, "RWY", W.x + 180, y0 + 44, UI.value, 17, "left", 400);
          const [lv, lu] = fmtAlt(s, rw.length ?? 0);
          // A 5-digit length ("11901FT") must not run into "RWY": the next size down that fits.
          const room = W.w - 23 - (180 + measure(ctx, "RWY", 17, 400) + 4);
          let sz: number = SIZE.body;
          while (sz > 15 && measure(ctx, lv, sz) + measure(ctx, lu, Math.round(sz * 0.72)) > room) sz--;
          valueUnit(ctx, lv, lu, W.x + W.w - 23, y0 + 43, UI.value, sz);
        }
      });
      scrollbar(ctx, W.x + W.w - 8, W.y + 26, W.h - 32, items.length, 3, first);
    },
    handle(ev: GduEvent): boolean {
      if (info) {
        if (ev.kind === "key" && (ev.key === "ENT" || ev.key === "CLR")) {
          info = null;
          row = Math.min(items.length - 1, (row >> 1) + 1) * 2;
          return true;
        }
        if (ev.kind === "knob" && (ev.knob === "FMS_INNER" || ev.knob === "FMS_OUTER")) return true;
        return ev.kind === "key" && ev.key === "FMS_PUSH";
      }
      if (ev.kind === "knob" && (ev.knob === "FMS_OUTER" || ev.knob === "FMS_INNER")) {
        const hasCom = (i: number) => !!items[i] && !!comOf(items[i].item);
        let r = row + Math.sign(ev.delta);
        if (r >= 0 && r % 2 === 1 && !hasCom(r >> 1)) r += Math.sign(ev.delta);
        row = Math.max(0, Math.min(items.length * 2 - 1, r));
        if (row % 2 === 1 && !hasCom(row >> 1)) row--;
        return true;
      }
      if (ev.kind === "key" && ev.key === "ENT") {
        const it = items[row >> 1];
        if (!it) return true;
        if (row % 2 === 0) info = it.item;
        else {
          const com = comOf(it.item);
          if (com) tune(s, com.mhz, "com");
        }
        return true;
      }
      if (ev.kind === "key" && ev.key === "FMS_PUSH") return true;
      // MENU: the PFD shows its Page Menu with "No Options" over the window (PG Fig 1-10).
      return false;
    },
  };
}
