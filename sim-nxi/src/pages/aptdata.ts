// What the airport pages show that the database holds in raw form: runways paired by their ends,
// surfaces and lighting in the unit's words, the frequency list in the unit's order, the state for
// the city line, fuel, and the directory text (Info 2) written from the data.
import type { Airport, Runway, Vor, Ndb } from "../nav/navdb";
import type { NavDb } from "../nav/navdb";
import { bearing, distance, norm360 } from "../nav/geo";
import { airportTowered, freqLabel, freqTag, titleCase, usage } from "./ui";
import { approaches, approachName } from "./proc";

export interface RunwayPair {
  name: string; // "14R-32L"
  a: Runway;
  b: Runway | null;
  length: number;
  width: number;
  surface: string; // "Hard Surface"
  lighting: string; // "Full Time", "PCL", "No Lights", "Unknown"
  pcl: number | null; // MHz
}

export function runwayPairs(apt: Airport): RunwayPair[] {
  const used = new Set<Runway>();
  const out: RunwayPair[] = [];
  const num = (id: string) => parseInt(id, 10);
  const side = (id: string) => id.replace(/^\d+/, "");
  const opp: Record<string, string> = { L: "R", R: "L", C: "C", "": "" };
  const sorted = [...apt.runways].sort((x, y) => num(x.id) - num(y.id) || x.id.localeCompare(y.id));
  for (const r of sorted) {
    if (used.has(r)) continue;
    used.add(r);
    const n = num(r.id);
    const rn = ((n + 18 - 1) % 36) + 1;
    const want = String(rn).padStart(2, "0") + (opp[side(r.id)] ?? "");
    const other = sorted.find((x) => !used.has(x) && x.id === want) ?? null;
    if (other) used.add(other);
    const lo = other && num(other.id) < n ? other : r;
    const hi = lo === r ? other : r;
    const length = Math.max(r.length ?? 0, other?.length ?? 0);
    const width = r.width ?? other?.width ?? 0;
    out.push({
      name: hi ? `${lo.id}-${hi.id}` : lo.id,
      a: lo,
      b: hi,
      length,
      width,
      surface: surfaceText(r.surface),
      ...lighting(apt, r),
    });
  }
  return out.sort((x, y) => y.length - x.length);
}

function surfaceText(s?: string): string {
  switch ((s ?? "").toUpperCase()) {
    case "HARD":
      return "Hard Surface";
    case "TURF":
      return "Turf Surface";
    case "GRAVEL":
      return "Gravel Surface";
    case "DIRT":
      return "Dirt Surface";
    case "WATER":
      return "Water Surface";
    case "SAND":
      return "Soft Surface";
    case "SEALED":
      return "Sealed Surface";
  }
  return "Unknown Surface";
}

function lighting(apt: Airport, r: Runway): { lighting: string; pcl: number | null } {
  if (r.lit === undefined) return { lighting: "Unknown", pcl: null };
  if (!r.lit) return { lighting: "No Lights", pcl: null };
  // Towered fields keep their lights on while the tower is open; at the rest the pilot clicks them
  // on with the CTAF [EST: the database's lighting type is not in the source data].
  const ctaf = apt.freqs.find((f) => f.type === "CTAF" || f.type === "UNICOM");
  if (airportTowered(apt)) return { lighting: ctaf ? "Part Time" : "Full Time", pcl: null };
  return { lighting: ctaf ? "PCL" : "Full Time", pcl: ctaf ? ctaf.mhz : null };
}

export interface FreqRow {
  label: string;
  tag: string;
  mhz: number;
  nav: boolean;
  detail: string;
}
const ORDER = ["ATIS", "ASOS", "AWOS", "CLEARANCE", "PRE-TAXI", "GROUND", "TOWER", "UNICOM", "MULTICOM", "APPROACH", "ARRIVAL", "DEPARTURE", "CLASS B", "CLASS C", "TERMINAL", "CENTER", "FSS", "OTHER", "ILS", "LOC"];
// The source data repeats some airports under a K-prefixed ident (OurAirports' GPS code) next to the
// CIFP entry with the FAA identifier: the copy is skipped in lists.
export function isShadow(db: NavDb, a: Airport): boolean {
  const faa = (a as any).faa as string | undefined;
  if (!faa || faa === a.ident) return false;
  const twin = db.airports.find((x) => x !== a && x.ident === faa);
  return !!twin && Math.abs(twin.lat - a.lat) < 0.02 && Math.abs(twin.lon - a.lon) < 0.03;
}

export function freqRows(db: NavDb, apt: Airport): FreqRow[] {
  const rows: FreqRow[] = apt.freqs
    .filter((f) => f.mhz >= 118 && f.mhz < 137)
    .map((f) => ({ label: freqLabel(f.type, f.name), tag: freqTag(f.type, f.name), mhz: f.mhz, nav: false, detail: f.name }));
  for (const r of apt.runways) {
    if (!r.ils) continue;
    const loc = db.localizerById(r.ils) ?? db.localizer(apt.ident, r.id);
    if (loc && !rows.some((x) => x.nav && x.mhz === loc.freq)) rows.push({ label: loc.type === "ILS" ? "ILS" : "LOC", tag: "", mhz: loc.freq, nav: true, detail: `${loc.id} RW${r.id}` });
  }
  const seen = new Set<string>();
  return rows
    .filter((r) => {
      const k = r.label + r.mhz;
      if (seen.has(k)) return false;
      seen.add(k);
      return true;
    })
    .sort((a, b) => rank(a.label) - rank(b.label));
}
function rank(l: string) {
  const i = ORDER.indexOf(l);
  return i < 0 ? 99 : i;
}

// The state (or province) for the city line, from where the airport is (the source data has no state).
export function stateOf(apt: Airport): string {
  const { lat, lon } = apt;
  if (/^CY|^C[A-Z0-9]{3}$/.test(apt.ident) && !/^K/.test(apt.ident)) return "BC";
  if (lat > 49.0) return "BC";
  if (lon > -117.04) return "ID";
  // The Washington-Oregon line: the Columbia River west of 119°W, the 46th parallel east of it.
  if (lon >= -119.0) return lat >= 46.0 ? "WA" : "OR";
  const river: [number, number][] = [[-124.1, 46.26], [-123.4, 46.2], [-122.9, 46.08], [-122.77, 45.65], [-122.25, 45.55], [-121.2, 45.61], [-120.6, 45.75], [-119.95, 45.83], [-119.0, 46.0]];
  for (let i = 0; i < river.length - 1; i++) {
    const [x0, y0] = river[i], [x1, y1] = river[i + 1];
    if (lon >= x0 && lon <= x1) {
      const y = y0 + ((y1 - y0) * (lon - x0)) / (x1 - x0);
      return lat >= y ? "WA" : "OR";
    }
  }
  return lat >= 46 ? "WA" : "OR";
}
export function cityLine(apt: Airport): string {
  return `${titleCase(apt.city ?? "")} ${stateOf(apt)}`.trim();
}

// Fuel sold [EST: from the airport's size, the source data does not list fuel].
export function fuelText(apt: Airport): string {
  if (apt.type === "large_airport" || apt.type === "medium_airport") return "AVGAS, JET A";
  if (apt.private || apt.type === "heliport" || apt.type === "seaplane_base") return "";
  return apt.runways.some((r) => (r.surface ?? "") === "HARD" && (r.length ?? 0) >= 3000) ? "AVGAS" : "";
}

export function timeZone(_apt: Airport): string {
  return "UTC-8";
}

// The directory page (Info 2), as sections of [heading, text], written from the database.
export function directory(db: NavDb, apt: Airport): [string, string][] {
  const out: [string, string][] = [];
  const towered = airportTowered(apt);
  const pairs = runwayPairs(apt);
  out.push(["Airport", `${apt.faa ?? apt.ident}, ${titleCase(apt.name)}, ${cityLine(apt)}. ${usage(apt)} use.`]);
  out.push(["Attendance", towered ? "Attended while the tower is open; unattended at night." : "Unattended; ask at the FBO for service."]);
  const tpa = Math.round(((apt.elev ?? 0) + 1000) / 10) * 10;
  out.push(["Pattern Altitudes", `Light aircraft ${tpa} MSL; heavy aircraft ${tpa + 500} MSL.`]);
  if (pairs.length) {
    out.push([
      "Runways",
      pairs.map((p) => `${p.name.replace("-", "/")} ${p.length} x ${p.width}, ${p.surface.replace(" Surface", "").toLowerCase()}${p.lighting === "No Lights" ? ", unlit" : ", lighted"}.`).join("\n"),
    ]);
  }
  const lights = pairs.some((p) => p.lighting === "PCL") ? pairs.find((p) => p.pcl)!.pcl : null;
  out.push(["Facility Lighting", lights ? `Runway lights pilot controlled on ${lights.toFixed(3)}: 3 clicks low, 5 medium, 7 high.` : towered ? "Runway lights on while the tower operates; at other times pilot controlled on the CTAF." : "See runway lighting."]);
  out.push(["Beacon", towered || apt.type !== "small_airport" ? "White-green, sunset to sunrise." : "None listed."]);
  const wx = apt.freqs.filter((f) => /ATIS|ASOS|AWOS/.test(f.type));
  if (wx.length) out.push(["Weather", wx.map((f) => `${f.type.replace("-3P", "")} ${f.mhz.toFixed(3)}`).join("\n")]);
  out.push(["Location", `Magnetic variation ${Math.round(Math.abs(apt.var ?? 15))}°${(apt.var ?? 15) >= 0 ? "E" : "W"}. Sectional: Seattle.`]);
  const comm = apt.freqs.filter((f) => !/ATIS|ASOS|AWOS/.test(f.type));
  if (comm.length) out.push(["Frequencies", comm.map((f) => `${titleCase(f.name || f.type)} ${f.mhz.toFixed(3)}`).join("\n")]);
  const navs: string[] = [];
  const near: (Vor | Ndb)[] = [...db.vorIndex.within(apt, 40), ...db.ndbIndex.within(apt, 25)];
  near
    .map((n) => ({ n, d: distance(n, apt) }))
    .sort((a, b) => a.d - b.d)
    .slice(0, 4)
    .forEach(({ n, d }) => {
      const rad = Math.round(norm360(bearing(n, apt) - ((n as any).var ?? 15)));
      navs.push(`${n.kind === "vor" ? n.type : "NDB"} ${n.id} ${n.kind === "vor" ? n.freq.toFixed(2) : n.freq.toFixed(0)}, ${String(rad).padStart(3, "0")}° ${d.toFixed(1)} NM`);
    });
  if (navs.length) out.push(["NAVAIDs", navs.join("\n")]);
  const ap = approaches(apt);
  if (ap.length) out.push(["Instrument Approaches", ap.map((p) => approachName(p)).join("\n")]);
  if (apt.freqs.some((f) => f.type === "APPROACH")) {
    const f = apt.freqs.find((x) => x.type === "APPROACH")!;
    out.push(["Approach", `${titleCase(f.name)} ${f.mhz.toFixed(3)}`]);
  }
  out.push(["FSS", "Seattle Radio, 1-800-WX-BRIEF."]);
  out.push(["Services", towered ? "Fuel, maintenance, tie-downs, rental cars." : "Tie-downs."]);
  return out;
}
