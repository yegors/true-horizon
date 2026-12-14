// The SD card in the MFD's top slot, for importing and exporting flight plans, kept in the browser's
// localStorage. Files are Garmin flight plan files (.fpl, the FlightPlan/v1 XML other planning tools
// write): a waypoint table and a route. A plan exports without its procedures and airways (their fixes
// become plain waypoints), as the unit does.
import type { Sys } from "../sys/contracts";
import type { Facility, UserWaypoint } from "../nav/navdb";
import { facilityId } from "../nav/navdb";
import { distance } from "../nav/geo";
import type { FlightPlan } from "./plan";
import type { PlanRec } from "./catalog";

const KEY = "nxi.sdcard.v1";
const USER_MAX = 1000;
export interface SdFile {
  name: string;
  text: string;
}
interface Card {
  inserted: boolean;
  files: SdFile[];
  // The electronic checklist file (PG p442): absent from older saved cards, which carry a valid one.
  checklist?: ChecklistFile;
  // The bottom slot: a card with a database update (PG p459-461).
  dbCard?: boolean;
}
export type ChecklistFile = "valid" | "invalid" | "none";

// The messages of the import and export (PG Table 5-9), word for word.
export const SD_MSG = {
  imported: "Flight plan successfully imported.",
  userOnlyOk: "File contained user waypoints only.  User waypoints imported successfully.  No stored flight plan data was modified.",
  none: "No flight plan files found to import.",
  importFailed: "Flight plan import failed.",
  partial: "Flight plan partially imported.",
  userOnlyFail: "File contained user waypoints only.",
  truncated: "Too many points.  Flight plan truncated.",
  locked: "Some waypoints not loaded.  Waypoints locked.",
  userFull: "User waypoint database full.  Not all loaded.",
  renamed: "One or more user waypoints renamed.",
  exported: "Flight plan successfully exported.",
  exportFailed: "Flight plan export failed.",
};

function load(): Card {
  try {
    const raw = localStorage.getItem(KEY);
    if (raw) return JSON.parse(raw);
  } catch {
    /* a fresh card */
  }
  // A card as it comes from a planning tool: two plans and a file of user waypoints.
  const card: Card = {
    inserted: true,
    files: [
      { name: "KBFI-KPAE.fpl", text: fplXml("KBFI-KPAE", [
        { id: "KBFI", type: "AIRPORT", lat: 47.529972, lon: -122.301944 },
        { id: "SEA", type: "VOR", lat: 47.435372, lon: -122.309783 },
        { id: "PAE", type: "VOR", lat: 47.919845, lon: -122.277837 },
        { id: "KPAE", type: "AIRPORT", lat: 47.906303, lon: -122.281486 },
      ]) },
      { name: "KPAE-KOLM.fpl", text: fplXml("KPAE-KOLM", [
        { id: "KPAE", type: "AIRPORT", lat: 47.906303, lon: -122.281486 },
        { id: "SEA", type: "VOR", lat: 47.435372, lon: -122.309783 },
        { id: "OLM", type: "VOR", lat: 46.971531, lon: -122.902208 },
        { id: "KOLM", type: "AIRPORT", lat: 46.969409, lon: -122.902647 },
      ]) },
      { name: "PRACTICE AREA.fpl", text: fplXml("", [
        { id: "PRAC1", type: "USER WAYPOINT", lat: 47.65, lon: -122.05, comment: "PRACTICE NORTH" },
        { id: "PRAC2", type: "USER WAYPOINT", lat: 47.45, lon: -122.0, comment: "PRACTICE SOUTH" },
      ], false) },
    ],
  };
  save(card);
  return card;
}
function save(c: Card): boolean {
  try {
    localStorage.setItem(KEY, JSON.stringify(c));
    return true;
  } catch {
    return false;
  }
}
export function cardInserted(): boolean {
  return load().inserted;
}
export function files(): SdFile[] {
  const c = load();
  return c.inserted ? c.files.filter((f) => /\.fpl$/i.test(f.name)) : [];
}
// The checklist file the MFD finds on the top card: "none" without a card. (The MFD reads it at
// power-up; see pages/index.ts.)
export function checklistFile(): ChecklistFile {
  const c = load();
  return c.inserted ? c.checklist ?? "valid" : "none";
}
export function setChecklistFile(v: ChecklistFile) {
  const c = load();
  c.checklist = v;
  save(c);
}
// The database update card in the bottom slot.
export function dbCardInserted(): boolean {
  return !!load().dbCard;
}
export function setDbCard(v: boolean) {
  const c = load();
  c.dbCard = v;
  save(c);
}
// For tests and the instructor: put a file on the card, take the card out or put it back.
export function putFile(name: string, text: string) {
  const c = load();
  c.files = c.files.filter((f) => f.name !== name);
  c.files.push({ name, text });
  save(c);
}
// Any file on the card (the flight data logs, PG p415).
export function fileNames(): string[] {
  const c = load();
  return c.inserted ? c.files.map((f) => f.name) : [];
}
export function fileText(name: string): string | undefined {
  return load().files.find((f) => f.name === name)?.text;
}
export function removeFile(name: string) {
  const c = load();
  c.files = c.files.filter((f) => f.name !== name);
  save(c);
}
export function setInserted(v: boolean) {
  const c = load();
  c.inserted = v;
  save(c);
}

// ---- The file format ---------------------------------------------------------------------------------
interface XWpt {
  id: string;
  type: "AIRPORT" | "VOR" | "NDB" | "INT" | "USER WAYPOINT" | string;
  lat: number;
  lon: number;
  country?: string;
  comment?: string;
}
const esc = (s: string) => s.replace(/&/g, "&amp;").replace(/</g, "&lt;").replace(/>/g, "&gt;");
function fplXml(name: string, pts: XWpt[], route = true): string {
  const uniq: XWpt[] = [];
  for (const p of pts) if (!uniq.some((u) => u.id === p.id && u.type === p.type)) uniq.push(p);
  const wp = uniq.map((p) => `    <waypoint>\n      <identifier>${esc(p.id)}</identifier>\n      <type>${p.type}</type>\n      <country-code>${esc(p.country ?? "")}</country-code>\n      <lat>${p.lat.toFixed(6)}</lat>\n      <lon>${p.lon.toFixed(6)}</lon>\n      <comment>${esc(p.comment ?? "")}</comment>\n    </waypoint>`).join("\n");
  const rt = route ? `\n  <route>\n    <route-name>${esc(name)}</route-name>\n    <flight-plan-index>1</flight-plan-index>\n${pts.map((p) => `    <route-point>\n      <waypoint-identifier>${esc(p.id)}</waypoint-identifier>\n      <waypoint-type>${p.type}</waypoint-type>\n      <waypoint-country-code>${esc(p.country ?? "")}</waypoint-country-code>\n    </route-point>`).join("\n")}\n  </route>` : "";
  return `<?xml version="1.0" encoding="utf-8"?>\n<flight-plan xmlns="http://www8.garmin.com/xmlschemas/FlightPlan/v1">\n  <created>${new Date().toISOString().slice(0, 19)}Z</created>\n  <waypoint-table>\n${wp}\n  </waypoint-table>${rt}\n</flight-plan>\n`;
}
function typeOf(f: Facility): XWpt["type"] {
  switch (f.kind) {
    case "airport": return "AIRPORT";
    case "vor": return "VOR";
    case "ndb": return "NDB";
    case "user": return "USER WAYPOINT";
    default: return "INT";
  }
}

// ---- Export ---------------------------------------------------------------------------------------------
// The default file name: the plan's comment, made a file name.
export function defaultName(p: FlightPlan): string {
  return p.name().replace(/\s*\/\s*/g, "-").replace(/[^A-Z0-9 _-]/gi, "").slice(0, 20) || "FPL";
}
export function exportPlan(p: FlightPlan, name: string): boolean {
  if (!cardInserted()) return false;
  const pts: XWpt[] = [];
  const add = (f: Facility | null) => {
    if (!f || f.kind === "ils") return;
    const last = pts[pts.length - 1];
    if (last && last.id === facilityId(f)) return;
    pts.push({ id: facilityId(f), type: typeOf(f), lat: f.lat, lon: f.lon, country: (f as any).region ?? "", comment: f.kind === "user" ? f.comment ?? "" : "" });
  };
  // Origin, the enroute waypoints (airway fixes as plain waypoints), destination: no procedures.
  add(p.originAirport() ?? p.origin?.fac ?? null);
  for (const l of p.enroute) if (!l.atk) add(l.fac);
  add(p.destAirport() ?? p.destination?.fac ?? null);
  if (!pts.length) return false;
  const file = `${name.trim() || "FPL"}.fpl`;
  const c = load();
  c.files = c.files.filter((f) => f.name !== file);
  c.files.push({ name: file, text: fplXml(p.name(), pts) });
  return save(c);
}

// ---- Import ---------------------------------------------------------------------------------------------
export interface ImportResult {
  messages: string[];
  rec: PlanRec | null; // the stored plan to keep (null: nothing to store)
}
export function importFile(sys: Sys, file: SdFile): ImportResult {
  let doc: Document;
  try {
    doc = new DOMParser().parseFromString(file.text, "application/xml");
    if (doc.getElementsByTagName("parsererror").length || !doc.getElementsByTagName("flight-plan").length) throw new Error("not a flight plan");
  } catch {
    return { messages: [SD_MSG.importFailed], rec: null };
  }
  const txt = (el: Element, tag: string) => el.getElementsByTagName(tag)[0]?.textContent?.trim() ?? "";
  const table = new Map<string, XWpt>();
  let bad = 0;
  for (const w of Array.from(doc.getElementsByTagName("waypoint"))) {
    const id = txt(w, "identifier").toUpperCase(), type = txt(w, "type").toUpperCase();
    const lat = Number(txt(w, "lat")), lon = Number(txt(w, "lon"));
    if (!id || !isFinite(lat) || !isFinite(lon) || Math.abs(lat) > 90 || Math.abs(lon) > 180) {
      bad++;
      continue;
    }
    table.set(`${id}|${type}`, { id, type, lat, lon, comment: txt(w, "comment").toUpperCase(), country: txt(w, "country-code") });
  }
  const route = Array.from(doc.getElementsByTagName("route-point")).map((r) => ({ id: txt(r, "waypoint-identifier").toUpperCase(), type: txt(r, "waypoint-type").toUpperCase() }));
  const db = sys.db;
  const msgs = new Set<string>();
  let renamed = false, full = false, userFailed = false;
  // User waypoints: kept, renamed when the name is taken at another place.
  const userIds = new Map<string, string>();
  const addUser = (w: XWpt): string | null => {
    const same = db.find(w.id).filter((f) => f.kind === "user");
    if (same.some((u) => distance(u, w) < 0.01)) return w.id;
    if (db.users.length >= USER_MAX) {
      full = true;
      return null;
    }
    let id = w.id.slice(0, 6);
    if (same.length) {
      renamed = true;
      let n = 1;
      const base = w.id.slice(0, 5);
      while (db.find(id).some((f) => f.kind === "user")) id = `${base}${n++}`.slice(0, 6);
    }
    const u: UserWaypoint = { kind: "user", id, lat: w.lat, lon: w.lon, comment: w.comment || undefined };
    db.addUser(u);
    return id;
  };
  for (const w of table.values()) {
    if (w.type !== "USER WAYPOINT") continue;
    const id = addUser(w);
    if (id) userIds.set(w.id, id);
    else userFailed = true;
  }
  if (!route.length) {
    if (!table.size) return { messages: [SD_MSG.importFailed], rec: null };
    return { messages: [userFailed || bad ? SD_MSG.userOnlyFail : SD_MSG.userOnlyOk, ...(full ? [SD_MSG.userFull] : []), ...(renamed ? [SD_MSG.renamed] : [])], rec: null };
  }
  // The route: each point from the database (nearest the file's position), user waypoints as kept.
  let locked = false, truncated = false;
  const pts: { id: string; lat: number; lon: number; locked?: boolean }[] = [];
  for (const r of route) {
    if (pts.length >= 100) {
      truncated = true;
      break;
    }
    const w = table.get(`${r.id}|${r.type}`);
    if (!w) {
      bad++;
      continue;
    }
    if (r.type === "USER WAYPOINT") {
      const id = userIds.get(r.id);
      if (id) pts.push({ id, lat: w.lat, lon: w.lon });
      else {
        pts.push({ id: r.id, lat: w.lat, lon: w.lon, locked: true });
        locked = true;
      }
      continue;
    }
    const kind = r.type === "AIRPORT" ? "airport" : r.type === "VOR" ? "vor" : r.type === "NDB" ? "ndb" : "int";
    const f = db.find(r.id).filter((x) => x.kind === kind).sort((a, b) => distance(a, w) - distance(b, w))[0];
    if (f && distance(f, w) < 5) pts.push({ id: facilityId(f), lat: f.lat, lon: f.lon });
    else {
      pts.push({ id: r.id, lat: w.lat, lon: w.lon, locked: true });
      locked = true;
    }
  }
  if (!pts.length) return { messages: [SD_MSG.importFailed], rec: null };
  // Airports at the ends become origin and destination.
  const isApt = (p: { id: string; lat: number; lon: number; locked?: boolean }) => !p.locked && db.find(p.id).some((f) => f.kind === "airport" && distance(f, p) < 0.1);
  const first = pts[0], last = pts[pts.length - 1];
  const rec: PlanRec = {
    comment: null,
    origin: pts.length > 1 && isApt(first) ? first : null,
    originRunway: null,
    dep: null,
    enroute: [],
    arr: null,
    app: null,
    dest: pts.length > 1 && isApt(last) ? last : null,
    destRunway: null,
  };
  rec.enroute = pts.slice(rec.origin ? 1 : 0, rec.dest ? -1 : undefined) as any;
  if (bad) msgs.add(SD_MSG.partial);
  if (truncated) msgs.add(SD_MSG.truncated);
  if (locked) msgs.add(SD_MSG.locked);
  if (full) msgs.add(SD_MSG.userFull);
  if (renamed) msgs.add(SD_MSG.renamed);
  if (!msgs.size || (msgs.size === 1 && renamed)) msgs.add(SD_MSG.imported);
  return { messages: [...msgs], rec };
}
