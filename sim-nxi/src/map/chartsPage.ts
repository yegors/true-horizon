// Map – IFR/VFR Charts (PG pp. 152-155, 407; Figures 5-22 to 5-24): the FAA VFR and IFR enroute
// charts under the navigation overlays the guide lists (pointer, range, North Up, aircraft, wind,
// traffic, flight plan legs, track vector, runway extension, missed approach preview, flight plan
// intersections, VRPs, VNAV constraints, the selected altitude arc), always North Up, with the gray
// circle of uncertainty about the aircraft. The VFR, IFR Low and IFR High softkeys (or the page
// menu's Display items) pick the chart; the menu's Settings opens Chart Setup (Color Scheme Day /
// Auto / Night, with the Auto backlight threshold). Below 10 NM the VFR chart is the Terminal Area
// Chart where one covers. The range is the Navigation Map's: an invalid chart range shows 7.5 NM.
import type { App } from "../app";
import type { MapView } from "../sys/contracts";
import type { Level } from "../gdu/softkeys";
import type { GduEvent } from "../gdu/events";
import { COL, Ctx, SIZE, roundRect, text } from "../gdu/draw";
import { Menu } from "../gdu/menu";
import { MAP_RANGES_NM } from "../sys/settings";
import { MapPageBase } from "./page";
import { checklistKey, engineKey, NavMapPage } from "./navmap";
import type { MapLayers } from "./types";
import { chartTiles, ChartKind } from "./chartLayer";
import { isDark } from "../pages/charts";
import { UI, option, field } from "../pages/ui";

// The chart ranges: the map ranges from 1 to 150 NM. [EST: the guide counts 17 choices; the unit's map
// range list has 14 in that span, and the range is shared with the Navigation Map.]
export const CHART_RANGES = MAP_RANGES_NM.filter((r) => r >= 1 - 1e-6 && r <= 150 + 1e-6);
const DEFAULT_RANGE = 7.5;

export interface ChartSettings {
  chart: ChartKind;
  scheme: "Day" | "Auto" | "Night";
  autoPercent: number;
}
export function chartSettings(app: App): ChartSettings {
  const m = app.sys.settings.mfdMap as Record<string, unknown>;
  let c = m.ifrVfr as ChartSettings | undefined;
  if (!c || !c.chart) m.ifrVfr = c = { chart: "VFR", scheme: "Day", autoPercent: 15 };
  return c;
}

export class IfrVfrChartsPage extends MapPageBase {
  group = "Map" as const;
  name = "IFR/VFR Charts";
  setupOpen = false;
  setupCursor = 0;

  constructor(app: App, private nav: NavMapPage) {
    super(app);
  }
  cs() {
    return chartSettings(this.app);
  }
  override ranges() {
    return CHART_RANGES;
  }
  get rangeIndex() {
    const r = MAP_RANGES_NM[this.app.sys.settings.mfdMap.rangeIndex];
    const i = CHART_RANGES.findIndex((x) => Math.abs(x - r) < 1e-6);
    return i >= 0 ? i : CHART_RANGES.indexOf(DEFAULT_RANGE);
  }
  set rangeIndex(i: number) {
    const r = CHART_RANGES[Math.max(0, Math.min(CHART_RANGES.length - 1, i))];
    this.app.sys.settings.mfdMap.rangeIndex = MAP_RANGES_NM.indexOf(r);
    this.app.sys.settings.save();
  }
  override onManualRange() {
    this.nav.zoom.pilotChanged();
  }
  owner(): MapView["owner"] {
    return "MFD_CHARTS";
  }
  override orientation(): MapView["orientation"] {
    return "NORTH_UP";
  }
  night(): boolean {
    const c = this.cs();
    if (c.scheme === "Night") return true;
    if (c.scheme === "Day") return false;
    const b = this.app.sys.ext.mfdBacklightPercent as number | undefined;
    return b !== undefined ? b < c.autoPercent : isDark(this.app.sys);
  }
  override layers(): Partial<MapLayers> {
    return { chart: this.cs().chart, chartNight: this.night() };
  }
  select(k: ChartKind) {
    this.cs().chart = k;
    this.app.sys.settings.save();
  }

  draw(ctx: Ctx, now: number) {
    this.drawMap(ctx, now);
    const t = chartTiles();
    if (t.failed) {
      const r = this.mapRect;
      const s = "CHART DATA NOT AVAILABLE"; // [EST] no IFR/VFR chart database on the card
      const w = s.length * 10 + 24;
      roundRect(ctx, r.x + r.w / 2 - w / 2, r.y + r.h / 2 - 14, w, 28, 3, "#000", "#9aa0a6", 1);
      text(ctx, s, r.x + r.w / 2, r.y + r.h / 2 + 1, COL.yellow, 17, "center", 600);
    }
    if (this.setupOpen) this.drawSetup(ctx);
  }

  // Chart Setup: Color Scheme, and with Auto the backlight threshold. [EST] window layout after the
  // airport chart page's Chart Setup (Fig 8-13), without its Full Screen and source rows.
  drawSetup(ctx: Ctx) {
    const c = this.cs();
    const x = 650, y = 330, w = 330, h = 150;
    roundRect(ctx, x, y, w, h, 6, "#3a3f44", "#9aa4ad", 2);
    text(ctx, "Chart Setup", x + w / 2, y + 18, "#fff", 18, "center", 500);
    roundRect(ctx, x + 12, y + 38, w - 24, 36, 4, "#1b1f23");
    text(ctx, "Color Scheme", x + 20, y + 56, UI.value, SIZE.label, "left", 500);
    option(ctx, c.scheme, x + 200, y + 56, this.setupCursor === 0, UI.value);
    if (c.scheme === "Auto") field(ctx, `${c.autoPercent.toFixed(2)}%`, x + w - 20, y + 56, { align: "right", color: UI.cyan, hl: this.setupCursor === 1 });
    text(ctx, "Press the FMS CRSR knob", x + w / 2, y + h - 46, "#fff", 18, "center", 400);
    text(ctx, "to return to base page", x + w / 2, y + h - 22, "#fff", 18, "center", 400);
  }
  setupKey(ev: GduEvent): boolean {
    const c = this.cs();
    if (ev.kind === "knob" && ev.knob === "FMS_OUTER") {
      this.setupCursor = Math.max(0, Math.min(c.scheme === "Auto" ? 1 : 0, this.setupCursor + Math.sign(ev.delta)));
      return true;
    }
    if (ev.kind === "knob" && ev.knob === "FMS_INNER") {
      if (this.setupCursor === 0) {
        const o: ChartSettings["scheme"][] = ["Day", "Auto", "Night"];
        c.scheme = o[Math.max(0, Math.min(2, o.indexOf(c.scheme) + Math.sign(ev.delta)))];
        if (c.scheme !== "Auto") this.setupCursor = 0;
      } else c.autoPercent = Math.max(0, Math.min(100, Math.round((c.autoPercent + ev.delta) * 100) / 100));
      this.app.sys.settings.save();
      return true;
    }
    if (ev.kind === "key" && (ev.key === "FMS_PUSH" || ev.key === "CLR" || ev.key === "ENT")) {
      this.setupOpen = false;
      return true;
    }
    return ev.kind === "knob" ? ev.knob.startsWith("FMS") : !ev.key.startsWith("SK") && ev.key !== "MENU";
  }

  override handle(ev: GduEvent): boolean {
    if (this.setupOpen) return this.setupKey(ev);
    return this.handleMap(ev);
  }
  override cursorActive(): boolean {
    return this.setupOpen;
  }
  override leave() {
    super.leave();
    this.setupOpen = false;
  }

  softkeys(): Level {
    const c = () => this.cs().chart;
    return [
      engineKey(this.app),
      null,
      { label: "Map Opt", press: () => this.app.mfd.softkeys.open(this.nav.mapOptKeys()) },
      null,
      { label: "VFR", on: () => c() === "VFR", press: () => this.select("VFR") },
      { label: "IFR Low", on: () => c() === "IFR_LOW", press: () => this.select("IFR_LOW") },
      { label: "IFR High", on: () => c() === "IFR_HIGH", press: () => this.select("IFR_HIGH") },
      null,
      null,
      null,
      null,
      checklistKey(this.app),
    ];
  }

  override menu(): Menu | null {
    return new Menu(
      "Page Menu",
      [
        { label: "Settings", action: () => ((this.setupOpen = true), (this.setupCursor = 0)) },
        { label: "Display VFR", action: () => this.select("VFR") },
        { label: "Display IFR Low", action: () => this.select("IFR_LOW") },
        { label: "Display IFR High", action: () => this.select("IFR_HIGH") },
      ],
      662,
      65,
      358,
    );
  }
}
