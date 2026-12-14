// What a map knows while it draws: its projection, its owner, and which layers it shows. The
// renderer (renderer.ts) builds one MapCtx per draw and hands it to every layer painter, including
// the hazard modules' (src/hazards/*), so all of them place things the same way.
import type { MapView, Sys } from "../sys/contracts";
import type { MapSettings } from "../sys/settings";

// The layers one map shows. The renderer fills them from the map settings of its display (MFD or
// PFD) and the owner page; MapView.layers overrides any of them.
export interface MapLayers {
  terrain: "OFF" | "TOPO" | "REL"; // basemap: black with water, topographic, or relative terrain
  aviation: boolean; // airports, navaids, intersections, airways, airspace (the terrain page can hide them)
  flightPlan: boolean;
  obstacles: boolean;
  traffic: boolean;
  // Data link weather.
  nexrad: boolean; // NEXRAD (SiriusXM, FIS-B) or PRECIP (Connext)
  irSat?: boolean; // Connext infrared satellite
  lightning: boolean;
  cellMov: boolean;
  metar: boolean;
  sigAir: boolean;
  tfr: boolean;
  echoTops: boolean;
  cloudTops: boolean;
  pireps: boolean;
  aireps: boolean;
  county: boolean;
  cyclone: boolean;
  sfc: "OFF" | "CURRENT" | "12 HR" | "24 HR" | "36 HR" | "48 HR";
  frzLvl: boolean;
  winds: number | null; // ft (0 = surface), null off
  icing: number | null; // ft, null off
  turb: number | null; // ft, null off
  // Map furniture.
  rangeRing: boolean;
  orientationLabel: boolean;
  northArrow: boolean;
  windVector: boolean;
  trackVector: boolean;
  fuelRing: boolean;
  selAltArc: boolean;
  topoScale: boolean;
  terrainLegend: boolean;
  statusIcons: boolean;
  aircraft: boolean;
  compassArc: boolean; // the heading arc around the aircraft in TRK/HDG up
  ageBoxes: boolean; // weather product age boxes (top right)
  // Map - IFR/VFR Charts: the chart drawn instead of the basemap, and its night colours.
  chart?: "VFR" | "IFR_LOW" | "IFR_HIGH";
  chartNight?: boolean;
  // false: no water over the terrain (the terrain page shows terrain without the basemap, PG p316).
  water?: boolean;
}

// The projection and context of one draw.
export interface MapCtx {
  sys: Sys;
  view: MapView;
  layers: MapLayers;
  now: number;
  pfd: boolean; // a PFD map: items drop two range steps earlier
  declutter: 0 | 1 | 2 | 3; // 0 = All, 3 = least (Detail 1)
  settings: MapSettings; // the settings this map follows (mfdMap or pfdMap)
  rangeNm: number; // the label's range: aircraft to ring
  ppn: number; // pixels per nautical mile
  upTrue: number; // true bearing pointing up the screen
  cx: number; // screen position of view.center
  cy: number;
  radiusNm: number; // centre to the farthest corner of the map, NM (what to fetch)
  rect: { x: number; y: number; w: number; h: number };
  toScreen(lat: number, lon: number): [number, number];
  toLatLon(x: number, y: number): { lat: number; lon: number };
  // NM east/north of the centre to screen, and the screen angle (radians, canvas convention) of a true bearing.
  screenAngle(trueDeg: number): number;
  inside(x: number, y: number, margin?: number): boolean;
  // True when a range-limited item with this maximum range (NM, from Map Setup) shows at this range.
  showAt(maxRangeNm: number): boolean;
  // Aircraft GPS altitude (ft MSL) for relative colours, null without a fix.
  ownAltFt: number | null;
}

export const ALL_OFF_WX = {
  irSat: false,
  nexrad: false, lightning: false, cellMov: false, metar: false, sigAir: false, tfr: false, echoTops: false, cloudTops: false,
  pireps: false, aireps: false, county: false, cyclone: false, sfc: "OFF" as const, frzLvl: false, winds: null, icing: null, turb: null,
};

// A thing under the map pointer, for the info box beside the pointer and ENT.
export interface PointerHit {
  lines: string[]; // the box beside the pointer
  distPx: number; // how close it is (smaller wins)
  kind: string; // "airport" "vor" "obstacle" "airspace" "metar" "tfr" "sigmet" "pirep" "cell" "traffic"...
  ident?: string;
  // ENT on it: open something (an information window), or null when nothing happens.
  enter?: () => void;
  // Highlight drawn at its position (e.g. a ring); optional.
  x?: number;
  y?: number;
}

// Painters registered by other modules (hazards): the renderer calls them in its layer order.
export interface MapPainter {
  // "under": rasters drawn over the basemap and under vector features (NEXRAD, echo tops...).
  // "over": symbols over everything but the aircraft and the furniture (lightning, METAR flags, traffic...).
  // "top": over the aircraft (traffic advisory symbols, terrain impact areas).
  draw(ctx: CanvasRenderingContext2D, mc: MapCtx, phase: "under" | "over" | "top"): void;
  pointer?(mc: MapCtx, x: number, y: number): PointerHit | null;
  // The weather product age boxes, stacked down from (right, top); returns the y below the last.
  // Called when mc.layers.ageBoxes.
  ageBoxes?(ctx: CanvasRenderingContext2D, mc: MapCtx, right: number, top: number): number;
  // A status icon in the strip at the map's lower right (right to left); returns the width used, 0 for none.
  statusIcon?(ctx: CanvasRenderingContext2D, mc: MapCtx, right: number, bottom: number): number;
  // Banners at the map's lower left, bottom up (e.g. "TA OFF SCALE"); returns the height used.
  banners?(ctx: CanvasRenderingContext2D, mc: MapCtx, left: number, bottom: number): number;
}

// The terrain alerting system (hazards/terrain.ts) as the maps and pages see it: sys.ext.terrainSystem.
export interface TerrainSystem {
  svt: boolean; // Terrain-SVT (alerts) rather than Terrain Proximity
  status(): "OK" | "TEST" | "INH" | "N/A" | "FAIL";
  inhibited(): boolean;
  setInhibit(on: boolean): void;
  alert(): { level: "warning" | "caution"; obstacle: boolean } | null;
  banner(): string | null; // "TERRAIN TEST", "NO GPS POSITION", "TERRAIN FAIL"... for the terrain page
  // Where the maps should zoom to show the threat (set while an alert is new), or null.
  zoomTarget(): { lat: number; lon: number } | null;
}
