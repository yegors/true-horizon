// Map – Weather Data Link (XM / CNXT / FIS-B) (PG Section 6.1): the weather map with its own range (to
// 1000 NM) and orientation (north up by default), the product softkeys and the More WX levels with
// their exclusions, the age boxes, the Weather Legend window, the Weather Setup window, the page MENU
// (Connext Data Request, the sources, setup, legend, FIS-B on/off, Connext registration), and the
// Information window opened with ENT on a product under the pointer.
import type { App } from "../app";
import type { MapView } from "../sys/contracts";
import type { Level, Softkey } from "../gdu/softkeys";
import type { GduEvent } from "../gdu/events";
import { COL, Ctx, SIZE, line, rect, roundRect, text } from "../gdu/draw";
import { Menu } from "../gdu/menu";
import { MAP_RANGES_NM, rangeParts } from "../sys/settings";
import { MapPageBase, MAP_RECT } from "../map/page";
import { setupOf, rangeChoices } from "../map/setup";
import { engineKey, checklistKey } from "../map/navmap";
import { ALL_OFF_WX, type MapLayers } from "../map/types";
import { Cursor, type Field } from "../pages/fields";
import { Dropdown } from "../pages/dropdown";
import { HAZ } from "./config";
import type { WxProducts } from "./wxProducts";
import { legendSections, wdlRanges, WDL_RANGE_DEFAULT } from "./wxDraw";
import { ConnextRequestWindow, ConnextRegistrationWindow } from "./connext";
import { drawXmWeatherStatus } from "../pages/xm";

type Sfc = MapLayers["sfc"];
type Source = "XM" | "FISB" | "CNXT";
const RANGES = MAP_RANGES_NM.filter((r) => r >= 0.5 - 1e-9 && r <= 1000 + 1e-9);
const WIND_ALTS = [3000, 6000, 9000, 12000, 15000, 18000, 21000, 24000, 27000, 30000, 33000, 36000, 39000, 42000];
const ICE_ALTS = [1000, 3000, 6000, 9000, 12000, 15000, 18000, 21000, 24000, 27000, 30000];
const TURB_ALTS = [21000, 24000, 27000, 30000, 33000, 36000, 39000, 42000, 45000];
// The page's orientation choices; SYNC follows the Navigation Map's (Archer NXi PG p300).
const ORIENT: [string, string][] = [["NORTH_UP", "North up"], ["TRACK_UP", "Track up"], ["HDG_UP", "HDG up"], ["SYNC", "SYNC"]];
// The products each source's softkeys turn on (the Legend softkey needs one of them on).
const SOFTKEY_PRODUCTS: Record<Source, string[]> = {
  XM: ["nexrad", "echoTops", "cloudTops", "lightning", "cellMov", "sigAir", "metar", "cyclone", "sfc", "frzLvl", "winds", "icing", "turb", "aireps", "pireps", "county"],
  CNXT: ["nexrad", "irSat", "lightning", "sigAir", "metar", "winds", "pireps"],
  FISB: ["nexrad", "sigAir", "metar", "winds", "pireps"],
};
const isOn = (v: any) => v !== false && v !== null && v !== undefined && v !== "OFF";

export class WeatherPage extends MapPageBase {
  group = "Map" as const;
  name = "Weather Data Link (XM)";
  // The page group list names the page after the active source, as the title does (PG 6: "Weather
  // Data Link (XM)", "(CNXT)", "(FIS-B)"); `name` stays fixed for the page order and lookups.
  get listName(): string {
    return this.title().replace("Map – ", "");
  }
  // The source is system-wide: it is the products' (nav and PFD maps follow it too).
  get source(): Source {
    return this.products.source;
  }
  set source(v: Source) {
    this.products.source = v;
  }
  cnxtWin: ConnextRequestWindow | null = null;
  regWin: ConnextRegistrationWindow | null = null;
  private ri = Math.max(0, RANGES.indexOf(50));
  L: Record<string, any> = { ...ALL_OFF_WX, nexrad: true, tfr: true, nexradUs: true, nexradRgnl: false };
  // The altitude a product last showed, for its Weather Setup On (and the softkey level's Off).
  lastAlt: Record<string, number> = { winds: 0, icing: 12000, turb: 30000 };
  legendOpen = false;
  legendScroll = 0;
  setup: WxSetupWindow;

  constructor(app: App, public products: WxProducts) {
    super(app);
    this.setup = new WxSetupWindow(app, this);
    if (products.cnxt) {
      this.cnxtWin = new ConnextRequestWindow(products.cnxt, app);
      this.regWin = new ConnextRegistrationWindow(products.cnxt, app);
    }
  }

  title() {
    return `Map – Weather Data Link (${this.source === "XM" ? "XM" : this.source === "CNXT" ? "CNXT" : "FIS-B"})`;
  }
  enter() {
    // Unregistered, the Connext Registration window comes up by itself (PG p249, step 3).
    if (this.source === "CNXT" && this.products.cnxt && !this.products.cnxt.registered) this.regWin?.show();
  }
  private setSource(src: Source) {
    this.source = src;
    // Products the new source lacks go off; Connext's PRECIP takes NEXRAD's switch.
    if (src !== "XM") for (const k of ["echoTops", "cloudTops", "cellMov", "aireps", "county", "cyclone", "frzLvl"]) this.L[k] = false;
    if (src !== "XM") (this.L.sfc = "OFF"), (this.L.icing = null), (this.L.turb = null);
    if (src !== "CNXT") this.L.irSat = false;
    this.app.mfd.softkeys.home();
    this.enter();
  }
  override ranges() {
    return RANGES;
  }
  get rangeIndex() {
    return this.ri;
  }
  set rangeIndex(i: number) {
    this.ri = i;
  }
  owner(): MapView["owner"] {
    return "MFD_WEATHER";
  }
  override orientation(): MapView["orientation"] {
    const o = (setupOf(this.app.sys.settings.mfdMap) as any).wxOrientation ?? "NORTH_UP";
    if (o === "SYNC") {
      const n = this.app.sys.settings.mfdMap.orientation;
      return n === "TRACK UP" ? "TRACK_UP" : n === "HDG UP" ? "HDG_UP" : "NORTH_UP";
    }
    return o === "DTK_UP" ? "TRACK_UP" : (o as MapView["orientation"]);
  }
  override layers() {
    const out: Record<string, any> = { ...this.L, ageBoxes: true, statusIcons: false, windVector: false };
    if (this.source === "FISB" || this.source === "CNXT") {
      for (const k of ["echoTops", "cloudTops", "cellMov", "aireps", "county", "cyclone", "frzLvl"]) out[k] = false;
      if (this.source === "FISB") out.lightning = false;
      out.sfc = "OFF";
      out.icing = out.turb = null;
    }
    if (this.source === "FISB") out.nexrad = !!(this.L.nexradUs || this.L.nexradRgnl);
    if (this.source !== "CNXT") out.irSat = false;
    return out as Partial<MapLayers>;
  }
  // Whether a product the source's softkeys control is on (the Legend softkey's condition, PG p256).
  anyProduct(): boolean {
    const L = this.layers() as any;
    return SOFTKEY_PRODUCTS[this.source].some((k) => isOn(L[k]));
  }

  // ---- Exclusions ----
  set(k: string, v: any) {
    const L = this.L;
    L[k] = v;
    if (!isOn(v)) return;
    if (k === "winds" || k === "icing" || k === "turb") this.lastAlt[k] = v;
    // Radar shares the map with neither echo tops, icing nor turbulence; echo and cloud tops share
    // one colour scale (PG p268, p281-282).
    if (k === "nexrad") (L.echoTops = false), (L.icing = null), (L.turb = null);
    if (k === "echoTops") (L.nexrad = false), (L.cloudTops = false), (L.icing = null), (L.turb = null);
    if (k === "cloudTops") L.echoTops = false;
    if (k === "icing") (L.nexrad = false), (L.echoTops = false), (L.turb = null);
    if (k === "turb") (L.nexrad = false), (L.echoTops = false), (L.icing = null);
  }
  toggle(k: string) {
    this.set(k, !this.L[k]);
  }
  // FIS-B NEXRAD: each press of the softkey steps Off, US, RGNL, US/RGNL (PG p258, p273).
  private fisNexMode(): "Off" | "US" | "RGNL" | "US/RGNL" {
    const { nexradUs: u, nexradRgnl: r } = this.L;
    return u && r ? "US/RGNL" : u ? "US" : r ? "RGNL" : "Off";
  }
  private stepFisNex() {
    const m = this.fisNexMode();
    const next = { Off: [true, false], US: [false, true], RGNL: [true, true], "US/RGNL": [false, false] }[m];
    this.L.nexradUs = next[0];
    this.L.nexradRgnl = next[1];
  }

  draw(ctx: Ctx, now: number) {
    this.drawMap(ctx, now);
    // TFR: no age box; "TFR N/A" under the orientation label when there is none (PG p302).
    const tfr = this.products.state("tfr");
    if (this.L.tfr && (tfr.compile === null || tfr.expired)) {
      roundRect(ctx, MAP_RECT.x + 4, MAP_RECT.y + 24, 62, 17, 3, "#000", "#8a9098", 1);
      text(ctx, "TFR N/A", MAP_RECT.x + 35, MAP_RECT.y + 33, "#fff", 12, "center", 600);
    }
    if (this.source === "XM") drawXmWeatherStatus(ctx, this.app, MAP_RECT);
    if (this.source === "CNXT") {
      this.cnxtWin?.draw(ctx);
      this.regWin?.draw(ctx);
    }
    if (this.legendOpen) this.drawLegend(ctx);
    this.setup.draw(ctx, now);
  }

  override handle(ev: GduEvent): boolean {
    const fmsKnob = ev.kind === "knob" && ev.knob.startsWith("FMS");
    if (this.regWin?.open) return this.regWin.handle(ev) || fmsKnob;
    if (this.cnxtWin?.open) return this.cnxtWin.handle(ev) || fmsKnob;
    if (this.setup.open) return this.setup.handle(ev) || fmsKnob;
    if (this.legendOpen) {
      // The FMS knob scrolls the legends; the Legend softkey, ENT, CLR or the FMS knob push removes
      // the window (PG p259).
      if (fmsKnob && ev.kind === "knob") {
        this.legendScroll = Math.max(0, Math.min(this.legendMax(), this.legendScroll + Math.sign(ev.delta) * 40));
        return true;
      }
      if (ev.kind === "key" && (ev.key === "ENT" || ev.key === "CLR" || ev.key === "FMS_PUSH")) {
        this.legendOpen = false;
        return true;
      }
    }
    return this.handleMap(ev);
  }
  override cursorActive() {
    return this.setup.open || this.legendOpen || !!this.cnxtWin?.open || !!this.regWin?.open;
  }
  override leave() {
    super.leave();
    if (this.setup.open) this.setup.close();
    this.legendOpen = false;
    if (this.cnxtWin) this.cnxtWin.open = false;
    if (this.regWin) this.regWin.open = false;
  }

  // ---- Legend window ----
  private legendH = 0;
  private legendMax() {
    return Math.max(0, this.legendH - 600);
  }
  drawLegend(ctx: Ctx) {
    const secs = legendSections(this.layers(), setupOf(this.app.sys.settings.mfdMap).nexradRegion, this.source);
    this.legendH = drawLegendWindow(ctx, secs, this.legendScroll);
  }

  // ---- Softkeys ----
  private tog(label: string, k: string, disabled?: () => boolean): Softkey {
    return { label, press: () => this.toggle(k), on: () => !!this.L[k], disabled };
  }
  // Available when at least one product of the source is on (PG p256-258).
  private legendKey(): Softkey {
    return {
      label: "Legend",
      disabled: () => !this.anyProduct(),
      press: () => {
        this.legendOpen = !this.legendOpen;
        this.legendScroll = 0;
      },
      selected: () => this.legendOpen,
    };
  }
  private back(): Softkey {
    return { label: "Back", press: () => this.app.mfd.softkeys.back() };
  }
  private windKey(): Softkey {
    return { label: "Wind", press: () => this.app.mfd.softkeys.open(this.altKeys("winds", [0, ...WIND_ALTS], 6, true)), value: () => this.altValue("winds") };
  }
  softkeys(): Level {
    if (this.cnxtWin?.open || this.regWin?.open) return new Array(12).fill(null);
    const more = (lv: () => Level): Softkey => ({ label: "More WX", press: () => this.app.mfd.softkeys.open(lv()) });
    // Connext (Figure 6-30): PRECIP SK3, IR SAT SK5, DL LTNG SK6, SIG/AIR SK8, METAR SK9.
    if (this.source === "CNXT")
      return [engineKey(this.app), null, this.tog("PRECIP", "nexrad"), null, this.tog("IR SAT", "irSat"), this.tog("DL LTNG", "lightning"), null, this.tog("SIG/AIR", "sigAir"), this.tog("METAR", "metar"), this.legendKey(), more(() => this.cnxtMoreKeys()), checklistKey(this.app)];
    if (this.source === "FISB") {
      const nex: Softkey = { label: "NEXRAD", value: () => { const m = this.fisNexMode(); return m === "Off" ? undefined : m; }, on: () => this.fisNexMode() !== "Off", press: () => this.stepFisNex() };
      return [engineKey(this.app), null, nex, null, null, null, null, this.tog("SIG/AIR", "sigAir"), this.tog("METAR", "metar"), this.legendKey(), more(() => this.fisMoreKeys()), checklistKey(this.app)];
    }
    return [
      engineKey(this.app),
      null,
      this.tog("NEXRAD", "nexrad"),
      this.tog("Echo Top", "echoTops"),
      this.tog("CLD Top", "cloudTops"),
      this.tog("XM LTNG", "lightning"),
      this.tog("Cell MOV", "cellMov"),
      this.tog("SIG/AIR", "sigAir"),
      this.tog("METAR", "metar"),
      this.legendKey(),
      more(() => this.moreKeys()),
      checklistKey(this.app),
    ];
  }
  private cnxtMoreKeys(): Level {
    return [null, null, null, null, this.windKey(), null, null, null, this.tog("PIREPS", "pireps"), null, this.back(), null];
  }
  private fisMoreKeys(): Level {
    return [null, null, null, null, this.windKey(), null, null, null, this.tog("PIREPS", "pireps"), null, this.back(), null];
  }
  private altValue(k: string) {
    const v = this.L[k];
    return v === null || v === undefined ? "Off" : v === 0 ? "SFC" : String(v);
  }
  moreKeys(): Level {
    const sfcVal = () => ({ OFF: "Off", CURRENT: "Current", "12 HR": "12 HR", "24 HR": "24 HR", "36 HR": "36 HR", "48 HR": "48 HR" })[this.L.sfc as Sfc];
    // Figure 6-52: Cyclone SK2 ... County SK10, Back SK11.
    return [
      null,
      this.tog("Cyclone", "cyclone"),
      { label: "SFC", press: () => this.app.mfd.softkeys.open(this.sfcKeys()), value: sfcVal },
      this.tog("FRZ LVL", "frzLvl"),
      this.windKey(),
      { label: "ICNG", press: () => this.app.mfd.softkeys.open(this.altKeys("icing", ICE_ALTS, 6, true)), value: () => this.altValue("icing") },
      { label: "TURB", press: () => this.app.mfd.softkeys.open(this.altKeys("turb", TURB_ALTS, 6, true)), value: () => this.altValue("turb") },
      this.tog("AIREPS", "aireps"),
      this.tog("PIREPS", "pireps"),
      this.tog("County", "county"),
      this.back(),
      null,
    ];
  }
  // Figure 6-37: Off SK3, Current SK4, 12-48 HR SK5-SK8, Legend SK10, Back SK11.
  private sfcKeys(): Level {
    const opt = (label: string, v: Sfc): Softkey => ({ label, press: () => this.set("sfc", v), on: () => this.L.sfc === v });
    return [null, null, opt("Off", "OFF"), opt("Current", "CURRENT"), opt("12 HR", "12 HR"), opt("24 HR", "24 HR"), opt("36 HR", "36 HR"), opt("48 HR", "48 HR"), null, this.legendKey(), this.back(), null];
  }
  // Altitude choices (PG pp. 256-257, Figure 6-41): Prev SK1, Off SK2, six altitudes SK3-SK8, Next SK9,
  // Legend SK10, Back SK11.
  private altKeys(k: string, alts: number[], per: number, withOff: boolean, page = 0): Level {
    const pages = Math.ceil(alts.length / per);
    const out: Level = new Array(12).fill(null);
    const bar = this.app.mfd.softkeys;
    if (page > 0) out[0] = { label: "Prev", press: () => bar.replace(this.altKeys(k, alts, per, withOff, page - 1)) };
    if (withOff) out[1] = { label: "Off", press: () => this.set(k, null), on: () => this.L[k] === null || this.L[k] === undefined };
    alts.slice(page * per, page * per + per).forEach((a, i) => {
      out[2 + i] = { label: a === 0 ? "SFC" : String(a), press: () => this.set(k, a), on: () => this.L[k] === a };
    });
    if (page < pages - 1) out[8] = { label: "Next", press: () => bar.replace(this.altKeys(k, alts, per, withOff, page + 1)) };
    out[9] = this.legendKey();
    out[10] = this.back();
    return out;
  }

  // ---- MENU ----
  // Figures 6-5, 6-7, 6-16: Connext Data Request (Connext shown), the other installed sources
  // (Connext, FIS-B, XM), Weather Setup, Weather Legend, Enable/Disable FIS-B Weather (FIS-B shown),
  // Register With Connext (Connext shown, not registered).
  override menu(): Menu {
    const close = () => (this.app.mfd.menu = null);
    const c = this.products.cnxt;
    const ext = this.app.sys.ext as any;
    const items: { label: string; enabled?: boolean; action?: () => void }[] = [];
    if (this.source === "CNXT" && c) items.push({ label: "Connext Data Request", enabled: !!this.cnxtWin && c.registered, action: () => { this.cnxtWin?.show(); close(); this.app.mfd.softkeys.home(); } });
    if (c && this.source !== "CNXT") items.push({ label: "Display Connext Weather", action: () => { this.setSource("CNXT"); close(); } });
    if (HAZ.fisb && this.source !== "FISB") items.push({ label: "Display FIS-B Weather", action: () => { this.setSource("FISB"); close(); } });
    if (HAZ.xm && this.source !== "XM") items.push({ label: "Display XM Weather", action: () => { this.setSource("XM"); close(); } });
    items.push({ label: "Weather Setup", action: () => { this.setup.show(); close(); } });
    items.push({ label: "Weather Legend", action: () => { this.legendOpen = true; this.legendScroll = 0; close(); } });
    if (this.source === "FISB") {
      const on = ext.fisbEnabled !== false;
      items.push({ label: on ? "Disable FIS-B Weather" : "Enable FIS-B Weather", action: () => { ext.fisbEnabled = !on; close(); } });
    }
    if (this.source === "CNXT" && c && !c.registered) items.push({ label: "Register With Connext", action: () => { this.regWin?.show(); close(); this.app.mfd.softkeys.home(); } });
    return new Menu("Page Menu", items);
  }
}

// The weather legends window (the Weather Data Link page and the Navigation Map): one section per
// product on, scrolled with the FMS knob. Returns the sections' height.
export function drawLegendWindow(ctx: Ctx, secs: ReturnType<typeof legendSections>, scroll: number): number {
  const x = 744, y = 60, w = 276, h = 672;
  roundRect(ctx, x, y, w, h, 6, "rgba(22,26,32,0.97)", "#8f9aa6", 2);
  text(ctx, "Weather Legend", x + w / 2, y + 14, "#fff", SIZE.small, "center", 500);
  const total = secs.reduce((a, s) => a + s.h + 8, 0);
  ctx.save();
  ctx.beginPath();
  ctx.rect(x + 4, y + 28, w - 8, h - 60);
  ctx.clip();
  let yy = y + 30 - scroll;
  for (const s of secs) {
    if (yy + s.h > y && yy < y + h) s.draw(ctx, x + 4, yy, w - 16);
    yy += s.h + 8;
  }
  if (!secs.length) text(ctx, "No Products Selected", x + w / 2, y + 60, "#fff", 14, "center");
  ctx.restore();
  if (total > h - 60) {
    const sx = x + w - 10, sy = y + 30, sh = h - 64;
    rect(ctx, sx, sy, 5, sh, "#2a3038");
    const th = Math.max(20, (sh * (h - 60)) / total);
    rect(ctx, sx, sy + ((sh - th) * scroll) / Math.max(1, total - 600), 5, th, "#c0c6cc");
  }
  line(ctx, x + 8, y + h - 26, x + w - 8, y + h - 26, "#56606a", 1);
  text(ctx, "Press the FMS CRSR knob to return to base page", x + w / 2, y + h - 13, "#fff", 11, "center", 400);
  return total;
}

// ---- Weather Setup (MENU > Weather Setup, PG p260-261, Figure 6-17) ---------------------------------
// The Group field and the group's rows: each product's On/Off (the same switch as its softkey) and the
// largest map range it shows at on this page, the NEXRAD Region, the orientation. The small FMS knob
// opens a field's list of options and scrolls it, ENT selects the option and moves on, the large knob
// moves from field to field; MENU offers the defaults; the FMS knob push or CLR closes the window.
interface SetupRow {
  label: string;
  indent?: boolean;
  fields: { id: string; dd: Dropdown }[];
}
const RANGE_CHOICES = rangeChoices(1000, 1);
const rangeLabel = (nm: number) => rangeParts(nm).join("");

export class WxSetupWindow {
  open = false;
  group = 0;
  cursor: Cursor;
  private dds = new Map<string, Dropdown>();
  constructor(private app: App, private page: WeatherPage) {
    this.cursor = new Cursor(() => this.fields());
  }
  private st() {
    return setupOf(this.app.sys.settings.mfdMap) as any;
  }
  groups(): string[] {
    const s = this.page.source;
    // Product Group 2 is for SiriusXM and Connext only (PG p261); SiriusXM's orientation is in a Map
    // group (Archer NXi PG p300).
    return s === "XM" ? ["Product Group 1", "Product Group 2", "Map"] : s === "CNXT" ? ["Product Group 1", "Product Group 2"] : ["Product Group 1"];
  }
  show() {
    this.open = true;
    this.group = Math.min(this.group, this.groups().length - 1);
    this.cursor.activate("group");
  }
  close() {
    for (const d of this.dds.values()) d.open = false;
    this.open = false;
    this.cursor.deactivate();
    this.app.sys.settings.save();
  }
  // A Dropdown per field id, made once (it keeps its list position while open).
  private dd(id: string, options: () => string[], get: () => number, set: (i: number) => void): Dropdown {
    let d = this.dds.get(id);
    if (!d) this.dds.set(id, (d = new Dropdown(options, get, set)));
    d.options = options;
    d.get = get;
    d.set = set;
    return d;
  }
  // The product rows: label, the page layer, and how On switches it on.
  private prodRow(label: string, key: string, on?: () => any, indent = false): SetupRow {
    const p = this.page;
    const r = wdlRanges(this.app.sys as any);
    const onDd = this.dd(`${key}.on`, () => ["On", "Off"], () => (isOn(p.layers()[key as keyof MapLayers] ?? p.L[key]) ? 0 : 1), (i) => {
      if (i === 0) p.set(key, on ? on() : true);
      else p.set(key, key === "sfc" ? "OFF" : key === "winds" || key === "icing" || key === "turb" ? null : false);
    });
    const rangeDd = this.dd(`${key}.rng`, () => RANGE_CHOICES.map(rangeLabel), () => Math.max(0, RANGE_CHOICES.findIndex((x) => x >= (r[key] ?? WDL_RANGE_DEFAULT) - 1e-6)), (i) => (r[key] = RANGE_CHOICES[i]));
    return { label, indent, fields: [{ id: `${key}.on`, dd: onDd }, { id: `${key}.rng`, dd: rangeDd }] };
  }
  private choiceRow(label: string, id: string, opts: string[], get: () => number, set: (i: number) => void): SetupRow {
    return { label, fields: [{ id, dd: this.dd(id, () => opts, get, set) }] };
  }
  rows(): SetupRow[] {
    const p = this.page, st = this.st();
    const g = this.groups()[this.group];
    const orient = () => this.choiceRow("Orientation", "orient", ORIENT.map((o) => o[1]), () => Math.max(0, ORIENT.findIndex((o) => o[0] === (st.wxOrientation ?? "NORTH_UP"))), (i) => (st.wxOrientation = ORIENT[i][0]));
    const alt = (k: string) => () => p.lastAlt[k];
    if (p.source === "XM") {
      if (g === "Product Group 1")
        return [
          this.prodRow("NEXRAD", "nexrad"), this.prodRow("Echo Tops", "echoTops"), this.prodRow("Cloud Tops", "cloudTops"), this.prodRow("XM Lightning", "lightning"),
          this.prodRow("Cell Movement", "cellMov"), this.prodRow("SIGMET / AIRMET", "sigAir"), this.prodRow("METAR", "metar"),
          this.choiceRow("NEXRAD Region", "region", ["US", "CNDA"], () => (st.nexradRegion === "CNDA" ? 1 : 0), (i) => (st.nexradRegion = i ? "CNDA" : "US")),
        ];
      if (g === "Product Group 2")
        return [
          this.prodRow("SFC / City", "sfc", () => "CURRENT"), this.prodRow("Freezing Level", "frzLvl"), this.prodRow("Winds Aloft", "winds", alt("winds")), this.prodRow("County", "county"),
          this.prodRow("Cyclone", "cyclone"), this.prodRow("Icing", "icing", alt("icing")), this.prodRow("Turbulence", "turb", alt("turb")), this.prodRow("AIREPS", "aireps"),
          this.prodRow("PIREPS", "pireps"), this.prodRow("TFR", "tfr"),
        ];
      return [orient()];
    }
    if (p.source === "CNXT") {
      if (g === "Product Group 1")
        return [this.prodRow("PRECIP", "nexrad"), this.prodRow("IR SAT", "irSat"), this.prodRow("DL Lightning", "lightning"), this.prodRow("SIGMET / AIRMET", "sigAir"), this.prodRow("METAR", "metar"), orient()];
      return [this.prodRow("Winds Aloft", "winds", alt("winds")), this.prodRow("PIREPS", "pireps"), this.prodRow("TFR", "tfr")];
    }
    // FIS-B (Figure 6-17).
    return [
      this.prodRow("NEXRAD", "nexradUs"), this.prodRow("Regional", "nexradRgnl"), this.prodRow("SIGMET / AIRMET", "sigAir"), this.prodRow("METAR", "metar"),
      this.prodRow("Winds Aloft", "winds", alt("winds")), this.prodRow("PIREPS", "pireps"), this.prodRow("TFR", "tfr"), orient(),
    ];
  }
  fields(): Field[] {
    const gdd = this.dd("group", () => this.groups(), () => this.group, (i) => (this.group = i));
    const out: Field[] = [gdd.field("group")];
    for (const r of this.rows()) for (const f of r.fields) out.push(f.dd.field(f.id, undefined, () => this.app.sys.settings.save()));
    return out;
  }
  private openDd(): Dropdown | null {
    for (const d of this.dds.values()) if (d.open) return d;
    return null;
  }
  handle(ev: GduEvent): boolean {
    if (!this.open) return false;
    if (ev.kind === "key" && ev.key === "MENU" && !this.openDd()) {
      // The window's menu: the defaults, for the product under the cursor or for all (PG p261). [EST wording]
      const close = () => (this.app.mfd.menu = null);
      this.app.mfd.menu = new Menu("Page Menu", [
        { label: "Restore Selected Default", action: () => { this.restore(this.cursor.current()?.id ?? ""); close(); } },
        { label: "Restore All Defaults", action: () => { this.restore(null); close(); } },
      ]);
      return true;
    }
    if (ev.kind === "key" && (ev.key === "FMS_PUSH" || ev.key === "CLR")) {
      // An open list closes first; then the window.
      const d = this.openDd();
      if (d) d.open = false;
      else this.close();
      return true;
    }
    if (ev.kind === "key" && ev.key === "ENT" && this.cursor.is("group") && !this.openDd()) {
      this.cursor.move(1);
      return true;
    }
    if (this.cursor.handle(ev)) return true;
    return ev.kind === "key" && ev.key === "ENT";
  }
  // The defaults: products as at power-up (NEXRAD and TFR on), every range 1000 NM, region US, north up.
  private restore(id: string | null) {
    const p = this.page, st = this.st();
    const r = wdlRanges(this.app.sys as any);
    const one = (key: string) => {
      if (key === "region") st.nexradRegion = "US";
      else if (key === "orient") delete st.wxOrientation;
      else if (key !== "group") {
        const def = (ALL_OFF_WX as any)[key];
        p.L[key] = key === "nexrad" || key === "tfr" || key === "nexradUs" ? true : def === undefined ? false : def;
        delete r[key];
      }
    };
    if (id === null) {
      for (const f of this.fields()) one(f.id.split(".")[0]);
    } else one(id.split(".")[0]);
    this.app.sys.settings.save();
  }
  draw(ctx: Ctx, now: number) {
    void now;
    if (!this.open) return;
    const x = 725, y = 60, w = 287, h = 675, rowH = 21;
    const rows = this.rows();
    roundRect(ctx, x, y, w, h, 6, "rgba(52,58,66,0.98)", "#8f9aa6", 2);
    text(ctx, "WEATHER SETUP", x + w / 2, y + 14, "#fff", SIZE.small, "center", 500);
    // The Group box, its title on the frame at the left.
    roundRect(ctx, x + 10, y + 36, w - 20, 30, 5, "#1c2026", "#7c8792", 1);
    rect(ctx, x + 18, y + 30, 46, 12, "rgba(52,58,66,1)");
    text(ctx, "Group", x + 22, y + 36, "#fff", 12, "left", 500);
    const sel = (id: string) => this.cursor.is(id);
    const val = (id: string, v: string, right: number, yy: number) => {
      const isRange = /\d(NM|FT)$/.test(v);
      const num = isRange ? v.slice(0, -2) : v, unit = isRange ? v.slice(-2) : "";
      const tw = num.length * 7.6 + (unit ? 15 : 0) + 4;
      if (sel(id)) rect(ctx, right - tw - 1, yy - 9, tw + 3, 18, COL.cyan);
      const c = sel(id) ? "#000" : COL.cyan;
      if (unit) {
        text(ctx, num, right - 15, yy, c, 14, "right", 500);
        text(ctx, unit, right, yy + 2, c, 9, "right", 500);
      } else text(ctx, v, right, yy, c, 14, "right", 500);
    };
    const g = this.groups()[this.group];
    const gw = g.length * 7.8 + 6;
    if (sel("group")) rect(ctx, x + 16, y + 44, gw, 18, COL.cyan);
    text(ctx, g, x + 19, y + 54, sel("group") ? "#000" : COL.cyan, 14, "left", 500);
    // The rows: label, On/Off, range (Figure 6-17).
    rows.forEach((r, i) => {
      const ry = y + 90 + i * rowH;
      text(ctx, r.label, x + (r.indent ? 28 : 16), ry, "#fff", 12, "left", 500);
      r.fields.forEach((f, j) => {
        const two = r.fields.length === 2;
        const right = two && j === 0 ? x + 182 : x + w - 18;
        const opts = f.dd.options();
        val(f.id, opts[f.dd.get()] ?? "", right, ry);
      });
    });
    line(ctx, x + 10, y + h - 64, x + w - 10, y + h - 64, "#5a646e", 1);
    text(ctx, "Press the FMS CRSR knob to", x + w / 2, y + h - 42, "#fff", 13, "center", 500);
    text(ctx, "return to base page", x + w / 2, y + h - 23, "#fff", 13, "center", 500);
    // An open list over its field.
    if (this.cursor.on) {
      const idx = this.cursor.index;
      if (idx === 0) this.dds.get("group")?.draw(ctx, x + 14, y + 60, 160, 6, 14);
      else {
        let k = 1;
        rows.forEach((r, i) => r.fields.forEach((f, j) => {
          if (k++ === idx && f.dd.open) {
            const two = r.fields.length === 2;
            f.dd.draw(ctx, two && j === 0 ? x + 122 : x + w - 110, y + 100 + i * rowH, two && j === 0 ? 70 : 100, 10, 14);
          }
        }));
      }
    }
  }
}
