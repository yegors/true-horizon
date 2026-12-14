// WPT - Intersection, NDB, VOR and VRP Information: the waypoint's map on the left and its boxes on
// the right. The identifier field takes Spell'N'Find entry; the VOR frequency tunes NAV standby.
import type { App } from "../app";
import type { Facility, Intersection, Ndb, Vor, Airport } from "../nav/navdb";
import type { Level } from "../gdu/softkeys";
import { InfoPage, mapOptKey, tune } from "./base";
import { Field } from "./fields";
import { IdentEdit, addRecent, identField } from "./ident";
import { MapPane } from "./mappane";
import { Ctx, SIZE, line, text } from "../gdu/draw";
import { RIGHT, UI, box, facilitySymbol, field, fmtBearing, fmtDistance, fmtLatPos, fmtLonPos, freqBox, pageBackground, regionName, titleCase, valueUnit, vorSymbol, airportSymbol, magVar } from "./ui";
import { bearing, distance, norm360 } from "../nav/geo";
import { stateOf } from "./aptdata";
const isVor = (v: { type?: string }) => /VOR/.test(v.type ?? "");

type Kind = "int" | "ndb" | "vor" | "vrp";
const TITLES: Record<Kind, string> = { int: "Intersection Information", ndb: "NDB Information", vor: "VOR Information", vrp: "VRP Information" };

export function vorClass(v: Vor): string {
  const c = (v.class ?? "").toUpperCase();
  const k = c[2];
  return k === "H" ? "High Altitude" : k === "L" ? "Low Altitude" : k === "T" ? "Terminal" : "Unknown";
}
export function vorTypeText(v: Vor): string {
  return v.type.replace("VOR/DME", "VOR-DME");
}
export function varText(v: number | undefined): string {
  const x = v ?? 15;
  return `${Math.round(Math.abs(x))}°${x >= 0 ? "E" : "W"}`;
}
export function placeCity(name: string, p: { lat: number; lon: number }): string {
  return `${titleCase(name)} ${stateOf({ ...p, ident: "", name: "", runways: [], freqs: [], kind: "airport" } as Airport)}`;
}

export class NavaidPage extends InfoPage {
  wpt: Facility | null = null;
  edit: IdentEdit;
  constructor(app: App, public kind: Kind) {
    super(app, "WPT", TITLES[kind]);
    const kinds: Facility["kind"][] = kind === "vrp" ? [] : [kind];
    this.edit = new IdentEdit(app.sys, kinds);
    this.map = new MapPane(app.sys, "MFD_WPT", kind === "int" ? 7.5 : 15);
  }
  selectedWaypoint() {
    return this.wpt;
  }
  override enter() {
    if (this.wpt || this.kind === "vrp") return;
    // The nearest of its kind until the pilot picks one.
    const s = this.sys;
    const p = s.sensors.gps;
    const idx = this.kind === "vor" ? s.db.vorIndex : this.kind === "ndb" ? s.db.ndbIndex : s.db.intIndex;
    const n = s.db.nearest(idx as any, p, 8, 200, this.kind === "vor" ? (isVor as any) : undefined) as { item: any }[];
    const pick = n[0];
    if (pick) this.wpt = pick.item as Facility;
  }
  set(f: Facility) {
    this.wpt = f;
    addRecent(f);
  }
  fields(): Field[] {
    const kinds: Facility["kind"][] = this.kind === "vrp" ? [] : [this.kind];
    const fs: Field[] = [
      identField("ident", this.edit, {
        current: () => (this.wpt ? (this.wpt as any).id : ""),
        pick: (f) => this.set(f),
        near: () => this.sys.sensors.gps,
        submenu: () => this.openSubmenu(kinds, (f) => this.set(f)),
      }),
    ];
    if (this.kind === "vor" && this.wpt) fs.push({ id: "freq", ent: () => void tune(this.sys, (this.wpt as Vor).freq, "nav") });
    return fs;
  }
  softkeys(): Level {
    return [null, null, mapOptKey(this.app), null, null, null, null, null, null, null, null, null];
  }
  draw(ctx: Ctx, now: number) {
    pageBackground(ctx);
    const s = this.sys;
    const pane = this.map!;
    const w = this.wpt;
    const center = w ?? s.sensors.gps;
    const view = pane.view(center, w ? { lat: w.lat, lon: w.lon, ident: (w as any).id } : null);
    pane.draw(ctx, view, now);
    line(ctx, 741, 55, 741, 738, "#4a5054", 2);
    const x = RIGHT.x, W = RIGHT.w, L = x + 10, R = x + W - 12;
    const c = this.cursor;
    const identText = (y: number) => {
      if (this.edit.editing) this.edit.draw(ctx, L, y);
      else field(ctx, w ? (w as any).id : "_____", L, y, { color: UI.cyan, hl: c.is("ident") });
    };
    const p = s.sensors.gps;
    const mv = magVar(s);
    switch (this.kind) {
      case "int": {
        const it = w as Intersection | null;
        box(ctx, x, 69, W, 44, "Intersection");
        identText(91);
        if (it) facilitySymbol(ctx, it, L + 100, 91, 7);
        box(ctx, x, 127, W, 88, "Information");
        if (it) {
          text(ctx, regionName(it.region, it.lat, it.lon), L, 149, UI.value, SIZE.label, "left");
          text(ctx, fmtLatPos(s, it.lat), L, 172, UI.value, SIZE.label, "left");
          text(ctx, fmtLonPos(s, it.lon), L, 194, UI.value, SIZE.label, "left");
        }
        box(ctx, x, 229, W, 66, "Nearest VOR");
        if (it) {
          const nv = s.db.nearest(s.db.vorIndex, it, 1, 200, isVor)[0];
          if (nv) {
            const v = nv.item;
            text(ctx, v.id, L, 251, UI.cyan, SIZE.label, "left");
            vorSymbol(ctx, v.type, L + 70, 251, 7);
            const rad = norm360(bearing(v, it) - (v.var ?? mv));
            text(ctx, `${String(Math.round(rad) || 360).padStart(3, "0")}°`, L + 40, 275, UI.value, SIZE.label, "left");
            const [dv, du] = fmtDistance(s, nv.dist);
            valueUnit(ctx, dv, du, R, 275);
          }
        }
        break;
      }
      case "ndb": {
        const n = w as Ndb | null;
        box(ctx, x, 69, W, 88, "NDB");
        identText(91);
        if (n) {
          facilitySymbol(ctx, n, L + 100, 91, 7);
          text(ctx, titleCase(n.name), L, 114, UI.value, SIZE.label, "left");
          text(ctx, placeCity(n.name, n), L, 136, UI.value, SIZE.label, "left");
        }
        box(ctx, x, 171, W, 110, "Information");
        if (n) {
          text(ctx, /LOM|LMM/.test(n.name) ? "Compass Locator" : "NDB", L, 193, UI.value, SIZE.label, "left");
          text(ctx, regionName(n.region, n.lat, n.lon), L, 215, UI.value, SIZE.label, "left");
          text(ctx, fmtLatPos(s, n.lat), L, 238, UI.value, SIZE.label, "left");
          text(ctx, fmtLonPos(s, n.lon), L, 260, UI.value, SIZE.label, "left");
        }
        box(ctx, x, 295, W, 44, "Frequency");
        if (n) text(ctx, n.freq.toFixed(1), L, 317, UI.value, SIZE.label, "left");
        this.nearestAirport(ctx, x, 353, W, n);
        break;
      }
      case "vor": {
        const v = w as Vor | null;
        box(ctx, x, 69, W, 88, "VOR");
        identText(91);
        if (v) {
          vorSymbol(ctx, v.type, L + 100, 91, 7);
          text(ctx, vorTypeText(v), R, 91, UI.value, SIZE.label, "right");
          text(ctx, titleCase(v.name), L, 114, UI.cyan, SIZE.label, "left");
          text(ctx, placeCity(v.name, v), L, 136, UI.cyan, SIZE.label, "left");
        }
        box(ctx, x, 171, W, 110, "Information");
        if (v) {
          text(ctx, vorClass(v), L, 193, UI.value, SIZE.label, "left");
          text(ctx, varText(v.var), R, 193, UI.value, SIZE.label, "right");
          text(ctx, regionName(v.region, v.lat, v.lon), L, 215, UI.value, SIZE.label, "left");
          text(ctx, fmtLatPos(s, v.lat), L, 238, UI.value, SIZE.label, "left");
          text(ctx, fmtLonPos(s, v.lon), L, 260, UI.value, SIZE.label, "left");
        }
        box(ctx, x, 295, W, 44, "Frequency");
        if (v) freqBox(ctx, v.freq.toFixed(2), L + 66, 317, c.is("freq"));
        this.nearestAirport(ctx, x, 353, W, v);
        break;
      }
      case "vrp": {
        box(ctx, x, 69, W, 66, "VRP");
        identText(91);
        box(ctx, x, 149, W, 110, "Information");
        text(ctx, "No VRP Database", L, 171, UI.dim, SIZE.label, "left");
        break;
      }
    }
    void p;
    this.drawOverlays(ctx);
  }
  nearestAirport(ctx: Ctx, x: number, y: number, W: number, f: Facility | null) {
    box(ctx, x, y, W, 66, "Nearest Airport");
    if (!f) return;
    const s = this.sys;
    const n = s.db.nearest(s.db.aptIndex, f, 1, 200)[0];
    if (!n) return;
    const a = n.item as Airport;
    text(ctx, a.ident, x + 10, y + 22, UI.value, SIZE.label, "left");
    airportSymbol(ctx, a, x + 96, y + 22, 7);
    text(ctx, fmtBearing(s, bearing(f, a), magVar(s)), x + 70, y + 46, UI.value, SIZE.label, "right");
    const [dv, du] = fmtDistance(s, distance(f, a));
    valueUnit(ctx, dv, du, x + 170, y + 46);
  }
}
