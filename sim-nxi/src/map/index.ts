// Maps and hazards: the map renderer, the MFD Map group pages, traffic, weather, terrain alerting.
import type { App } from "../app";
import { getRenderer } from "./renderer";
import { setupOf } from "./setup";
import { NavMapPage } from "./navmap";
import { IfrVfrChartsPage } from "./chartsPage";
import { TerrainPage } from "./terrainPage";
import { installWeather } from "../hazards/weather";
import { installTraffic } from "../hazards/traffic";
import { installTerrain } from "../hazards/terrain";
import { installShowWaypoint } from "./waypoint";
import { installAirspaceAlerts } from "./airspaceAlerts";
import { configureHazards } from "../hazards/config";

export function install(app: App) {
  const s = app.sys;
  configureHazards(s.equipment);
  s.ext.mapPainters ??= [];
  s.ext.map = getRenderer(s);
  // First run (no saved Map Setup yet): the MFD map takes the unit's Map Settings defaults.
  const m = s.settings.mfdMap;
  // Settings saved by an older build (rev < 2) took wrong defaults (airways on): they start again.
  if (!m.setup || m.setupRev !== 2) {
    Object.assign(m, { orientation: "NORTH UP", topo: true, terrain: "OFF", topoScale: false, trackVector: true, windVector: true, fuelRing: true, selAltArc: true, autoZoom: "ALL", airways: "OFF", declutter: 0, autoNorthUpAboveNm: null, topoRangeNm: 1000, fieldOfView: false, trackVectorSeconds: 60, fuelReserveMin: 45, setupRev: 2 });
    m.setup = undefined;
    setupOf(m);
    // The PFD maps start from the same defaults.
    Object.assign(s.settings.pfdMap, { topo: true, terrain: "OFF", airways: "OFF", declutter: 0 });
    // ... and the airspace alert classes, which that build had on.
    s.settings.sys.airspaceAlerts = { altitudeBufferFt: 200, classB: false, classC: false, classD: false, restricted: false, moa: false, other: false };
    s.settings.save();
  }
  // The NEXRAD Region starts at the unit's default, US: only the region selected is shown and the other
  // is shaded as no coverage (PG p269-270), and the simulated area is the US Pacific Northwest. A
  // pilot flying north of 49 selects CNDA in Weather Setup.
  if ((m as any).nexradRegionSet) {
    setupOf(m).nexradRegion = "US";
    delete (m as any).nexradRegionSet;
    s.settings.save();
  }
  // Orientation is set on the Navigation Map only; every other map follows it (PG p131).
  app.updaters.push(() => {
    s.settings.pfdMap.orientation = s.settings.mfdMap.orientation;
  });
  installShowWaypoint(app);
  installAirspaceAlerts(app);
  installTerrain(app);
  const wx = installWeather(app);
  const tfc = installTraffic(app);
  // The Map group, in the order the small FMS knob steps through it.
  const nav = new NavMapPage(app);
  app.mfd.register(nav);
  app.mfd.register(new IfrVfrChartsPage(app, nav));
  if (tfc.page) app.mfd.register(tfc.page);
  if (tfc.status) app.mfd.register(tfc.status);
  if (wx.page) app.mfd.register(wx.page);
  app.mfd.register(new TerrainPage(app));
}
