// Map Setup (MENU > Map Settings): the items of each group, their defaults and maximum ranges
// (PG Tables 5-1 to 5-5, CRG pp. 171-174), and the defaults for the parts MapSettings does not hold.
import { MAP_RANGES_NM, MapSettings, MapSetup } from "../sys/settings";

export interface SetupItem {
  key: string;
  label: string;
  range?: { def: number; max: number }; // a range field (NM)
  onOff?: boolean; // an On/Off field (default in `onDef`)
  onDef?: boolean;
}

// Per group, in screen order. Map group rows that live in MapSettings itself are drawn by the menu
// (setupMenu.ts) and are not listed here.
export const GROUP_ITEMS: Record<string, SetupItem[]> = {
  // The data link products the navigation maps can show (Table 6-4): NEXRAD with Cell Movement riding
  // on it (PG p285), lightning, METARs; TFRs are in the Aviation group (PG p303).
  Weather: [
    { key: "wxNexrad", label: "NEXRAD Data", onOff: true, onDef: true, range: { def: 1000, max: 1000 } },
    { key: "wxCellMov", label: "Cell Movement", onOff: true, onDef: true },
    { key: "wxLightning", label: "XM Lightning", onOff: true, onDef: true, range: { def: 1000, max: 1000 } },
    { key: "wxMetar", label: "METAR", onOff: true, onDef: true, range: { def: 1000, max: 1000 } },
    { key: "stormscope", label: "Stormscope", onOff: true, onDef: false, range: { def: 200, max: 200 } },
  ],
  Traffic: [
    { key: "traffic", label: "Traffic", onOff: true, onDef: true, range: { def: 50, max: 250 } },
    { key: "trafficLabels", label: "Traffic Labels", onOff: true, onDef: true, range: { def: 50, max: 250 } },
  ],
  Aviation: [
    { key: "largeApt", label: "Large APT", onOff: true, onDef: true, range: { def: 100, max: 1000 } },
    { key: "mediumApt", label: "Medium APT", onOff: true, onDef: true, range: { def: 50, max: 400 } },
    { key: "smallApt", label: "Small APT", onOff: true, onDef: true, range: { def: 25, max: 150 } },
    { key: "safeTaxi", label: "Safe Taxi", onOff: true, onDef: true, range: { def: 1.5, max: 5 } },
    { key: "rwyExt", label: "Runway Extension", onOff: true, onDef: true, range: { def: 7.5, max: 150 } },
    { key: "missedApr", label: "Missed APR", onOff: true, onDef: true },
    { key: "int", label: "INT", onOff: true, onDef: true, range: { def: 25, max: 40 } },
    { key: "ndb", label: "NDB", onOff: true, onDef: true, range: { def: 25, max: 50 } },
    { key: "vor", label: "VOR", onOff: true, onDef: true, range: { def: 50, max: 250 } },
    { key: "vorRose", label: "VOR Compass Rose", onOff: true, onDef: true },
    { key: "vrp", label: "VRP", onOff: true, onDef: true, range: { def: 25, max: 1000 } },
    { key: "tfr", label: "TFR", onOff: true, onDef: true, range: { def: 250, max: 1000 } },
    { key: "vnav", label: "VNAV Constraints", onOff: true, onDef: true, range: { def: 1000, max: 1000 } },
    { key: "vnavAll", label: "Show All", onOff: true, onDef: false },
  ],
  Airspace: [
    { key: "smartAirspace", label: "Smart Airspace", onOff: true, onDef: false },
    { key: "airspaceLabels", label: "Airspace ALT LBL", onOff: true, onDef: true },
    { key: "classB", label: "Class B/TMA", onOff: true, onDef: true, range: { def: 50, max: 150 } },
    { key: "classC", label: "Class C/TCA", onOff: true, onDef: true, range: { def: 50, max: 100 } },
    { key: "classD", label: "Class D", onOff: true, onDef: true, range: { def: 10, max: 100 } },
    { key: "restricted", label: "Restricted", onOff: true, onDef: true, range: { def: 50, max: 100 } },
    { key: "moa", label: "MOA (Military)", onOff: true, onDef: true, range: { def: 50, max: 250 } },
    { key: "otherAirspace", label: "Other/ADIZ", onOff: true, onDef: true, range: { def: 50, max: 250 } },
  ],
  Airways: [
    { key: "lowAwy", label: "Low ALT Airways", onOff: true, onDef: true, range: { def: 50, max: 100 } },
    { key: "highAwy", label: "High ALT Airways", onOff: true, onDef: true, range: { def: 50, max: 100 } },
  ],
  Land: [
    { key: "latLon", label: "Lat/Lon", onOff: true, onDef: false, range: { def: 1, max: 1000 } },
    { key: "freeway", label: "Freeway", onOff: true, onDef: true, range: { def: 50, max: 400 } },
    { key: "natHwy", label: "National Highway", onOff: true, onDef: true, range: { def: 15, max: 150 } },
    { key: "localHwy", label: "Local Highway", onOff: true, onDef: true, range: { def: 2.5, max: 100 } },
    { key: "localRoad", label: "Local Road", onOff: true, onDef: true, range: { def: 4, max: 25 } },
    { key: "railroad", label: "Railroad", onOff: true, onDef: true, range: { def: 7.5, max: 25 } },
    { key: "largeCity", label: "Large City", onOff: true, onDef: true, range: { def: 100, max: 1000 } },
    { key: "mediumCity", label: "Medium City", onOff: true, onDef: true, range: { def: 50, max: 400 } },
    { key: "smallCity", label: "Small City", onOff: true, onDef: true, range: { def: 25, max: 100 } },
    { key: "state", label: "State/Province", onOff: true, onDef: true, range: { def: 400, max: 1000 } },
    { key: "river", label: "River/Lake", onOff: true, onDef: true, range: { def: 75, max: 100 } },
    { key: "userWpt", label: "User Waypoint", onOff: true, onDef: true, range: { def: 25, max: 40 } },
  ],
};
// VSD: the winds aloft components inside the profile (PG p295), on by default.
GROUP_ITEMS.VSD = [{ key: "vsdWinds", label: "Winds", onOff: true, onDef: true }];
export const GROUP_ORDER = ["Map", "Weather", "Traffic", "Aviation", "Airspace", "Airways", "Land", "VSD"];

const ALL_ITEMS = Object.values(GROUP_ITEMS).flat();
export function itemDef(key: string): SetupItem | undefined {
  return ALL_ITEMS.find((i) => i.key === key);
}

export function setupDefaults(): MapSetup {
  const on: Record<string, boolean> = { obstacle: false };
  const range: Record<string, number> = { obstacle: 10, topo: 1000, northUpAbove: 1000 };
  for (const it of ALL_ITEMS) {
    if (it.onOff) on[it.key] = it.onDef ?? true;
    if (it.range) range[it.key] = it.range.def;
  }
  return { on, range, autoZoomMaxMin: 30, autoZoomMinMin: 5, autoZoomTimeoutMin: 0, vsd: false, vsdMode: "AUTO", trafficMode: "ALL", nexradRegion: "US" };
}

// The map settings' setup block, created or completed with the defaults (settings saved by an older
// version lack it, or lack newer keys).
export function setupOf(m: MapSettings): MapSetup {
  const d = setupDefaults();
  if (!m.setup) m.setup = d;
  const s = m.setup;
  for (const k of Object.keys(d.on)) if (s.on[k] === undefined) s.on[k] = d.on[k];
  for (const k of Object.keys(d.range)) if (s.range[k] === undefined) s.range[k] = d.range[k];
  for (const k of ["autoZoomMaxMin", "autoZoomMinMin", "autoZoomTimeoutMin", "vsd", "vsdMode", "trafficMode", "nexradRegion"] as const)
    if ((s as any)[k] === undefined) (s as any)[k] = (d as any)[k];
  return s;
}

// The ranges a range field may be set to: every map range up to the item's maximum, from 1 NM
// (smaller only for the items whose default is below a mile).
export function rangeChoices(max: number, min = 0.5): number[] {
  return MAP_RANGES_NM.filter((r) => r >= min - 1e-9 && r <= max + 1e-9);
}
