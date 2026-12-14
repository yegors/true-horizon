// System settings (AUX - System Setup) and the map settings of each display, kept in the browser
// between visits, as the system keeps them in its configuration memory.
export interface MapSettings {
  orientation: "NORTH UP" | "TRACK UP" | "HDG UP";
  autoNorthUpAboveNm: number | null; // switches to north up above this range
  autoZoom: "OFF" | "MFD" | "PFD" | "ALL";
  rangeIndex: number;
  declutter: 0 | 1 | 2 | 3; // 0 = all, 3 = least
  topo: boolean;
  topoScale: boolean;
  topoRangeNm: number;
  trackVector: boolean;
  trackVectorSeconds: number;
  windVector: boolean;
  fuelRing: boolean;
  fuelReserveMin: number;
  selAltArc: boolean;
  fieldOfView: boolean;
  airways: "OFF" | "LO ALT" | "HI ALT" | "ALL";
  terrain: "OFF" | "ABS" | "REL" | "TOPO";
  nexrad: boolean;
  lightning: boolean;
  metar: boolean;
  traffic: boolean;
  safeTaxi: boolean;
  // Map module: the rest of Map Setup (MENU > Map Settings), by group. Filled by mapSetupDefaults().
  setup?: MapSetup;
  [k: string]: unknown;
}

// Map Setup items the MapSettings fields above do not cover. `range` holds each range-limited
// item's maximum display range in NM; `on` each On/Off item. Keys are the map module's (map/setup.ts).
export interface MapSetup {
  on: Record<string, boolean>;
  range: Record<string, number>;
  autoZoomMaxMin: number;
  autoZoomMinMin: number;
  autoZoomTimeoutMin: number;
  vsd: boolean;
  vsdMode: "AUTO" | "FPL" | "TRK";
  trafficMode: "ALL" | "TA/PA" | "TA ONLY";
  nexradRegion: "US" | "CNDA";
}

// The 28 map ranges, 250 ft to 1000 NM (PG: "28 different map ranges ... from 250 feet to 1000 nm").
// The ones below half a mile are in feet.
const FT = 1 / 6076.115;
export const MAP_RANGES_NM = [
  250 * FT, 400 * FT, 500 * FT, 750 * FT, 1000 * FT, 1500 * FT, 2500 * FT,
  0.5, 0.75, 1, 1.5, 2.5, 4, 5, 7.5, 10, 15, 25, 40, 50, 75, 100, 150, 250, 400, 500, 750, 1000,
];
// The range label's number and unit: "250" "FT", "0.5" "NM", "10" "NM".
export function rangeParts(nm: number): [string, string] {
  if (nm < 0.45) return [String(Math.round(nm * 6076.115 / 50) * 50), "FT"];
  return [String(nm), "NM"];
}
export function rangeLabel(nm: number): string {
  const [v, u] = rangeParts(nm);
  return v + u;
}

export interface SystemSettings {
  dateTimeFormat: "LOCAL 12hr" | "LOCAL 24hr" | "UTC";
  timeOffsetMin: number;
  units: { navAngle: "MAGNETIC" | "TRUE"; distance: "NM" | "KM"; altitude: "FEET" | "METERS"; temp: "°C" | "°F"; fuel: "GALLONS" | "LITERS" | "IMP GALS" | "KILOGRAMS" | "POUNDS"; position: "HDDD°MM.MM'" | "HDDD°MM'SS.S\"" | "MGRS" | "UTM/UPS" };
  airspaceAlerts: { altitudeBufferFt: number; classB: boolean; classC: boolean; classD: boolean; restricted: boolean; moa: boolean; other: boolean };
  arrivalAlert: { on: boolean; nm: number };
  mfdDataBar: [string, string, string, string];
  gpsCdi: "AUTO" | "2.0NM" | "1.0NM" | "0.3NM";
  comSpacing: "25.0 KHZ" | "8.33 KHZ";
  nearestAirport: { runwaySurface: "ANY" | "HARD ONLY" | "HARD/SOFT" | "WATER"; minLengthFt: number };
  flightIdEntry: boolean;
  ownshipColor: string;
  baroTransitionAlt: number;
  baroTransitionLevel: number;
  baroTransitionAlerts: boolean;
  // Pages module (Aux - System Setup 1/2, GPS Status): the crew profile, the BARO transition alert's
  // two switches, the voice, ESP, and the SBAS providers in use.
  crewProfile?: string;
  crewProfiles?: string[];
  baroTransitionAltOn?: boolean;
  baroTransitionLevelOn?: boolean;
  voice?: "FEMALE" | "MALE";
  esp?: boolean;
  sbas?: { waas: boolean; egnos: boolean; msas: boolean };
}

const DEFAULT_MAP = (): MapSettings => ({
  orientation: "TRACK UP",
  autoNorthUpAboveNm: null,
  autoZoom: "OFF",
  rangeIndex: MAP_RANGES_NM.indexOf(10),
  declutter: 0,
  topo: true,
  topoScale: true,
  topoRangeNm: 1000,
  trackVector: false,
  trackVectorSeconds: 60,
  windVector: false,
  fuelRing: false,
  fuelReserveMin: 45,
  selAltArc: true,
  fieldOfView: false,
  airways: "OFF",
  terrain: "OFF",
  nexrad: false,
  lightning: false,
  metar: false,
  traffic: false,
  safeTaxi: true,
});

export class Settings {
  sys: SystemSettings = {
    dateTimeFormat: "UTC",
    timeOffsetMin: -480,
    units: { navAngle: "MAGNETIC", distance: "NM", altitude: "FEET", temp: "°C", fuel: "GALLONS", position: "HDDD°MM.MM'" },
    // Airspace alert messages are off for every class until the pilot turns them on (PG Figure 1-16).
    airspaceAlerts: { altitudeBufferFt: 200, classB: false, classC: false, classD: false, restricted: false, moa: false, other: false },
    arrivalAlert: { on: true, nm: 1.0 },
    mfdDataBar: ["GS", "DTK", "TRK", "ETE"],
    gpsCdi: "AUTO",
    comSpacing: "25.0 KHZ",
    nearestAirport: { runwaySurface: "HARD ONLY", minLengthFt: 3000 },
    flightIdEntry: false,
    ownshipColor: "#ffffff",
    baroTransitionAlt: 18000,
    baroTransitionLevel: 180,
    baroTransitionAlerts: true,
  };
  mfdMap: MapSettings = DEFAULT_MAP();
  pfdMap: MapSettings = { ...DEFAULT_MAP(), rangeIndex: MAP_RANGES_NM.indexOf(5) };
  private key = "nxi-sim-settings-v1";

  load() {
    try {
      const raw = localStorage.getItem(this.key);
      if (!raw) return;
      const s = JSON.parse(raw);
      Object.assign(this.sys, s.sys ?? {});
      Object.assign(this.mfdMap, s.mfdMap ?? {});
      Object.assign(this.pfdMap, s.pfdMap ?? {});
    } catch {
      /* first visit, or settings from an older version: keep the defaults */
    }
  }
  save() {
    try {
      localStorage.setItem(this.key, JSON.stringify({ sys: this.sys, mfdMap: this.mfdMap, pfdMap: this.pfdMap }));
    } catch {
      /* storage refused (private window): settings last until reload */
    }
  }
  reset() {
    localStorage.removeItem(this.key);
  }
}
