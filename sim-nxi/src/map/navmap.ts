// Map – Navigation Map (PG Section 5, pp. 145-171): the moving map with its softkeys (Map Opt,
// Detail, Charts), the Map Opt and Inset levels, the page menu (Map Settings, Declutter, Measure
// Bearing/Distance, Clear Stormscope Lightning, Charts, Show/Hide VSD), the Map Settings window,
// auto zoom, the pointer, and the VSD inset.
import type { App } from "../app";
import type { MapView } from "../sys/contracts";
import type { Level, Softkey } from "../gdu/softkeys";
import type { GduEvent } from "../gdu/events";
import { Ctx } from "../gdu/draw";
import { Menu } from "../gdu/menu";
import { MAP_RANGES_NM } from "../sys/settings";
import { distance } from "../nav/geo";
import { MapPageBase, MAP_RECT } from "./page";
import { MapSetupWindow } from "./setupMenu";
import { setupOf } from "./setup";
import { effectiveOrientation, orientationOf, getRenderer } from "./renderer";
import { drawVsd, vsdTick, VSD_H } from "./vsd";
import { HAZ } from "../hazards/config";
import type { TerrainSystem } from "./types";

export const DETAIL_NAMES = ["All", "3", "2", "1"];

// Auto zoom and the hazard zoom, shared by the MFD map pages and the PFD maps: the range a map should
// show now, or null to leave it where the pilot put it.
export class AutoZoom {
  manualUntil = 0; // ms; Infinity = until the next event
  manual = false;
  lastWaypoint: string | null = null;
  lastTerrainSerial: unknown = null;
  lastTrafficTarget: unknown = null;
  wasOnGround = true;
  hazardUntil = 0;
  hazardIndex = -1;

  constructor(private app: App, private target: "MFD" | "PFD") {}

  pilotChanged() {
    const st = setupOf(this.app.sys.settings.mfdMap);
    this.manual = true;
    this.manualUntil = st.autoZoomTimeoutMin > 0 ? performance.now() + st.autoZoomTimeoutMin * 60000 : Infinity;
    this.hazardUntil = 0;
  }

  // Returns the index to show (and whether auto zoom set it), given the pilot's index.
  update(pilotIndex: number, ranges: number[]): { index: number; auto: boolean } {
    const s = this.app.sys;
    const now = performance.now();
    const m = s.settings.mfdMap;
    const st = setupOf(m);
    const g = s.fms.guidance;
    const gps = s.sensors.gps;
    // Events that end a manual override.
    const wp = g.active ? g.toIdent : null;
    if (wp !== this.lastWaypoint) {
      this.lastWaypoint = wp;
      this.manual = false;
    }
    const onGround = s.sim.get("OnGround") > 0.5;
    if (this.wasOnGround && !onGround) this.manual = false;
    this.wasOnGround = onGround;
    if (this.manual && now > this.manualUntil) this.manual = false;
    // A new terrain alert or traffic advisory: the smallest range that shows it.
    const ter = s.ext.terrainSystem as (TerrainSystem & { serial?: unknown }) | undefined;
    const terT = ter?.zoomTarget?.() ?? null;
    // Traffic zooms only a map that shows traffic (PG p134: "any map page capable of displaying
    // traffic advisory alerts"): the navigation map with its Traffic overlay on.
    const tfcT = (this.target === "MFD" ? !!m.traffic : true) ? s.ext.trafficZoomTarget ?? null : null;
    const fresh = (terT && ter!.serial !== this.lastTerrainSerial) || (tfcT && tfcT !== this.lastTrafficTarget);
    if (ter) this.lastTerrainSerial = ter.serial;
    this.lastTrafficTarget = tfcT;
    const target = terT ?? tfcT;
    // Only with auto zoom on for this display; never closer in than 2.5 NM [EST].
    const azOn = m.autoZoom === "ALL" || m.autoZoom === this.target;
    if (fresh && target && gps.valid && azOn) {
      const d = distance(gps, target);
      let i = ranges.findIndex((r) => r >= d * 1.2 && r >= 2.5 - 1e-6);
      if (i < 0) i = ranges.length - 1;
      this.hazardIndex = i;
      this.hazardUntil = now + 20000;
      this.manual = false;
    }
    if (azOn && now < this.hazardUntil && (terT || tfcT)) return { index: Math.max(this.hazardIndex, 0), auto: true };
    // Auto zoom to the active waypoint.
    if (!azOn || this.manual || !g.active || !gps.valid || gps.gs < 30) return { index: pilotIndex, auto: false };
    const minNm = st.autoZoomMinMin > 0 ? (gps.gs * st.autoZoomMinMin) / 60 : 1.5;
    const maxNm = st.autoZoomMaxMin > 0 ? (gps.gs * st.autoZoomMaxMin) / 60 : 1000;
    const want = Math.max(minNm, Math.min(maxNm, g.dis));
    // The waypoint fits when it is inside the map: about 1.8 ring ranges to the top edge.
    let i = ranges.findIndex((r) => r * 1.8 >= want);
    if (i < 0) i = ranges.length - 1;
    return { index: i, auto: true };
  }
}

export class NavMapPage extends MapPageBase {
  group = "Map" as const;
  name = "Navigation Map";
  setup: MapSetupWindow;
  zoom: AutoZoom;
  private shownIndex = -1;
  constructor(app: App) {
    super(app);
    this.setup = new MapSetupWindow(app);
    this.zoom = new AutoZoom(app, "MFD");
    // The VSD's selection, step by step (its "Loading..." and stale-data messages).
    app.updaters.push(() => vsdTick(app.sys, this.vsdOn() && app.mfd.current === this && !app.mfd.failed));
  }
  get rangeIndex() {
    return this.app.sys.settings.mfdMap.rangeIndex;
  }
  set rangeIndex(i: number) {
    // A joystick turn steps from what is shown (which auto zoom may have changed).
    this.app.sys.settings.mfdMap.rangeIndex = i;
    this.app.sys.settings.save();
  }
  override rangeNm(): number {
    const i = this.shownIndex >= 0 ? this.shownIndex : this.rangeIndex;
    return MAP_RANGES_NM[Math.max(0, Math.min(MAP_RANGES_NM.length - 1, i))];
  }
  override onManualRange() {
    this.zoom.pilotChanged();
  }
  override handleMap(ev: GduEvent): boolean {
    if (ev.kind === "knob" && ev.knob === "RANGE" && this.shownIndex >= 0 && this.shownIndex !== this.rangeIndex) {
      // Step from the range on screen.
      this.app.sys.settings.mfdMap.rangeIndex = this.shownIndex;
    }
    const used = super.handleMap(ev);
    // Several clicks before the next frame each step the range.
    if (used && ev.kind === "knob" && ev.knob === "RANGE") this.shownIndex = this.rangeIndex;
    return used;
  }
  owner(): MapView["owner"] {
    return "MFD";
  }
  override orientation(): MapView["orientation"] {
    return effectiveOrientation(this.app.sys, orientationOf(this.app.sys.settings.mfdMap), this.rangeNm());
  }
  vsdOn() {
    return setupOf(this.app.sys.settings.mfdMap).vsd;
  }

  draw(ctx: Ctx, now: number) {
    const s = this.app.sys;
    // Auto zoom picks the range shown unless the pilot has set one.
    const z = this.zoom.update(this.rangeIndex, MAP_RANGES_NM);
    this.shownIndex = this.pointer.active ? this.rangeIndex : z.index;
    this.autoRange = z.auto && !this.pointer.active && z.index !== -1;
    this.mapRect = this.vsdOn() ? { ...MAP_RECT, h: MAP_RECT.h - VSD_H } : { ...MAP_RECT };
    this.drawMap(ctx, now);
    if (this.vsdOn()) drawVsd(ctx, s, { x: MAP_RECT.x, y: MAP_RECT.y + MAP_RECT.h - VSD_H, w: MAP_RECT.w, h: VSD_H }, this.rangeNm(), getRenderer(s).obstacles.within(s.sensors.gps.lat, s.sensors.gps.lon, this.rangeNm() * 2 + 2));
    this.setup.draw(ctx, now);
  }

  override handle(ev: GduEvent): boolean {
    if (this.setup.open) return this.setup.handle(ev) || (ev.kind === "knob" && ev.knob.startsWith("FMS"));
    return this.handleMap(ev);
  }
  override cursorActive(): boolean {
    return this.setup.open;
  }
  override leave() {
    super.leave();
    this.setup.open = false;
  }

  // ---- Softkeys ---------------------------------------------------------------------------------
  softkeys(): Level {
    const s = this.app.sys;
    const m = s.settings.mfdMap;
    return [
      engineKey(this.app),
      null,
      { label: "Map Opt", press: () => this.app.mfd.softkeys.open(this.mapOptKeys()) },
      null,
      null,
      null,
      null,
      null,
      null,
      { label: "Detail", press: () => { m.declutter = ((m.declutter + 1) % 4) as 0 | 1 | 2 | 3; s.settings.save(); }, value: () => DETAIL_NAMES[m.declutter] },
      { label: "Charts", disabled: () => !s.ext.openCharts, press: () => s.ext.openCharts?.() },
      checklistKey(this.app),
    ];
  }

  mapOptKeys(): Level {
    const s = this.app.sys;
    const m = s.settings.mfdMap;
    const save = () => s.settings.save();
    const terLabel = () => (m.terrain === "REL" ? "REL" : m.topo ? "Topo" : "Off");
    const awy = ["ALL", "LO ALT", "HI ALT", "OFF"] as const;
    const awyLabel = { ALL: "On", "LO ALT": "LO", "HI ALT": "HI", OFF: "Off" } as const;
    const back: Softkey = { label: "Back", press: () => this.app.mfd.softkeys.back() };
    // Labels follow the weather source shown (the WDL page's MENU): XM, FIS-B or Connext.
    const src = (s.ext as any).wxProducts?.source ?? "XM";
    const xm = src === "XM";
    return [
      null,
      { label: "Traffic", press: () => { m.traffic = !m.traffic; save(); }, on: () => m.traffic },
      { label: "Inset", press: () => this.app.mfd.softkeys.open(this.insetKeys()) },
      {
        label: "TER",
        value: terLabel,
        press: () => {
          // Off -> Topo -> REL -> Off. Relative terrain and NEXRAD do not share the map.
          if (m.terrain === "REL") {
            m.terrain = "OFF";
            m.topo = false;
          } else if (m.topo) {
            m.terrain = "REL";
            m.nexrad = false;
          } else {
            m.terrain = "TOPO";
            m.topo = true;
          }
          save();
        },
      },
      { label: "AWY", value: () => awyLabel[m.airways], press: () => { m.airways = awy[(awy.indexOf(m.airways) + 1) % 4]; save(); } },
      // Not fitted to this airplane: the key is blank.
      !HAZ.stormscope ? null : { label: "STRMSCP", disabled: () => !HAZ.stormscope, on: () => (HAZ.stormscope ? !!setupOf(m).on.stormscope : undefined), press: () => { const st = setupOf(m); st.on.stormscope = !st.on.stormscope; save(); } },
      {
        label: src === "CNXT" ? "PRECIP" : "NEXRAD",
        on: () => m.nexrad,
        press: () => {
          m.nexrad = !m.nexrad;
          if (m.nexrad && m.terrain === "REL") {
            m.terrain = "TOPO";
            m.topo = true;
          }
          save();
        },
      },
      { label: xm ? "XM LTNG" : "DL LTNG", on: () => m.lightning, press: () => { m.lightning = !m.lightning; save(); } },
      { label: "METAR", on: () => m.metar, press: () => { m.metar = !m.metar; save(); } },
      // The weather legends window (weather module); subdued with no weather product on (PG p262).
      { label: "Legend", disabled: () => !s.ext.openWeatherLegend || !(m.nexrad || m.lightning || m.metar), selected: () => !!s.ext.weatherLegendOpen?.(), press: () => s.ext.openWeatherLegend?.() },
      back,
      checklistKey(this.app),
    ];
  }

  insetKeys(): Level {
    const s = this.app.sys;
    const st = () => setupOf(s.settings.mfdMap);
    const modes = ["AUTO", "FPL", "TRK"] as const;
    const modeLabel = { AUTO: "Auto", FPL: "FPL", TRK: "TRK" } as const;
    return [
      null,
      { label: "Off", press: () => { st().vsd = false; s.settings.save(); }, selected: () => !st().vsd },
      { label: "VSD", press: () => { st().vsd = true; s.settings.save(); }, on: () => st().vsd },
      null,
      { label: "VSD", value: () => modeLabel[st().vsdMode], disabled: () => !st().vsd, press: () => { st().vsdMode = modes[(modes.indexOf(st().vsdMode) + 1) % 3]; s.settings.save(); } },
      null,
      null,
      null,
      null,
      null,
      null,
      { label: "Back", press: () => this.app.mfd.softkeys.back() },
    ];
  }

  // ---- Page menu --------------------------------------------------------------------------------
  override menu(): Menu | null {
    const s = this.app.sys;
    const m = s.settings.mfdMap;
    const st = setupOf(m);
    const measuring = this.pointer.active && this.pointer.measuring;
    const menu = new Menu(
      "Page Menu",
      [
        { label: "Map Settings", action: () => this.setup.show() },
        { label: `Declutter (Current Detail ${DETAIL_NAMES[m.declutter]})`, action: () => { m.declutter = ((m.declutter + 1) % 4) as 0 | 1 | 2 | 3; s.settings.save(); } },
        { label: measuring ? "Stop Measuring" : "Measure Bearing/Distance", action: () => (measuring ? this.stopPointer() : this.startPointer(true)) },
        ...(HAZ.stormscope ? [{ label: "Clear Stormscope® Lightning" }] : []),
        { label: "Charts", enabled: !!s.ext.openCharts, action: () => s.ext.openCharts?.() },
        { label: st.vsd ? "Hide VSD" : "Show VSD", action: () => { st.vsd = !st.vsd; s.settings.save(); } },
      ],
      662,
      65,
      358,
    );
    return menu;
  }
}

// SK1 on the MFD map pages: the engine page, when the engine module has registered one.
export function engineKey(app: App): Softkey {
  return {
    label: "Engine",
    press: () => {
      const s = app.sys;
      if (s.ext.openEnginePage) return s.ext.openEnginePage();
      const p = app.mfd.groupPages("EIS")[0];
      if (p) app.mfd.show(p);
    },
  };
}
// SK12: the checklist, subdued without a checklist file.
export function checklistKey(app: App): Softkey {
  return { label: "Checklist", disabled: () => !app.sys.ext.openChecklist || app.sys.ext.checklistAvailable?.() === false, press: () => app.sys.ext.openChecklist?.() };
}
