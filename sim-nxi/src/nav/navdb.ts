// The navigation database: what sim-nxi/tools/navdb.py extracted from the FAA's CIFP and
// OurAirports for one region, with lookups by identifier and by place.
import { LatLon, distance, bearing } from "./geo";

export interface Leg {
  fix?: string;
  lat?: number;
  lon?: number;
  pt: string; // ARINC 424 path terminator: IF TF CF DF RF AF CA VA VM VI CI FA FM HM HA HF PI CD VD FC FD
  desc?: string;
  roles?: string[];
  flyover?: boolean;
  turn?: "L" | "R";
  navaid?: string;
  theta?: number;
  rho?: number;
  course?: number;
  course_true?: boolean;
  dist?: number;
  time?: number;
  alt_desc?: string; // "@", "+", "-", "B" (between), "G"/"H"/"I"/"J"/"V" (glide-path variants)
  alt1?: number;
  alt2?: number;
  speed?: number;
  speed_desc?: string;
  vpa?: number;
  center?: string;
  center_lat?: number;
  center_lon?: number;
  radius?: number;
  start_course?: number;
}
export interface Approach {
  ident: string;
  type: string;
  route_type: string;
  variant?: string | null;
  runway?: string | null;
  name: string;
  qual?: string | null;
  transitions: Record<string, Leg[]>;
  final: Leg[];
  missed: Leg[];
  // RNAV approaches: the levels of service the procedure authorises (CIFP continuation records):
  // { LPV: true, "LNAV/VNAV": true, LNAV: true } or LP.
  service?: Record<string, boolean>;
  // SBAS final approach segment (path point record): approach channel, reference path ident, glide path angle,
  // threshold crossing height (ft), course width at the threshold (m), and the level of service (LPV / LP).
  sbas?: { channel?: number; ref?: string; gpa?: number; tch?: number; width_m?: number; service?: string };
}
export interface Procedure {
  id: string;
  runway: Record<string, Leg[]>;
  common: Leg[];
  enroute: Record<string, Leg[]>;
  rnav?: boolean;
}
export interface Runway {
  id: string;
  lat?: number;
  lon?: number;
  elev?: number;
  length?: number;
  width?: number;
  bearing_mag?: number;
  bearing_true?: number;
  displaced?: number;
  tch?: number;
  ils?: string;
  surface?: string;
  lit?: boolean;
}
export interface Freq {
  type: string;
  name: string;
  mhz: number;
}
export interface MsaSector {
  from: number;
  to: number;
  alt: number;
}
export interface Msa {
  center: string;
  lat?: number;
  lon?: number;
  radius_nm?: number;
  sectors: MsaSector[];
}
export interface Airport extends LatLon {
  kind: "airport";
  ident: string;
  faa?: string;
  icao?: string | null;
  name: string;
  city?: string;
  type?: string; // OurAirports: large_airport, medium_airport, small_airport, heliport, seaplane_base
  elev?: number;
  var?: number;
  trans_alt?: number;
  private?: boolean;
  runways: Runway[];
  freqs: Freq[];
  msa?: Msa[];
  approaches?: Approach[];
  sids?: Procedure[];
  stars?: Procedure[];
}
export interface Vor extends LatLon {
  kind: "vor";
  id: string;
  name: string;
  freq: number;
  type: string; // VOR, VOR/DME, VORTAC, TACAN, DME
  class: string;
  var?: number;
  elev?: number;
  region?: string;
}
export interface Ndb extends LatLon {
  kind: "ndb";
  id: string;
  name: string;
  freq: number; // kHz
  class: string;
  region?: string;
}
export interface Localizer extends LatLon {
  kind: "ils";
  id: string;
  airport: string;
  runway: string;
  freq: number;
  type: "ILS" | "LOC";
  course_mag?: number;
  course_true?: number;
  width?: number;
  var?: number;
  gs_angle?: number;
  gs_lat?: number;
  gs_lon?: number;
  gs_elev?: number;
  tch?: number;
  category?: string;
}
export interface Intersection extends LatLon {
  kind: "int";
  id: string;
  region?: string;
  type: "E" | "T";
  airport?: string;
}
export interface UserWaypoint extends LatLon {
  kind: "user";
  id: string;
  comment?: string;
  temporary?: boolean;
}
export type Facility = Airport | Vor | Ndb | Intersection | UserWaypoint | Localizer;
export interface AirwayFix extends LatLon {
  id: string;
  level?: string;
  min?: number;
  max?: number;
  dir?: string;
  in?: number;
  out?: number;
}
export interface Airway {
  id: string;
  fixes: AirwayFix[];
}

export function facilityId(f: Facility): string {
  return f.kind === "airport" ? f.ident : f.id;
}
export function facilityName(f: Facility): string {
  switch (f.kind) {
    case "airport":
      return f.name;
    case "vor":
    case "ndb":
      return f.name;
    case "int":
      return f.id;
    case "user":
      return f.comment ?? "USER WAYPOINT";
    case "ils":
      return `${f.airport} RW${f.runway}`;
  }
}

// A grid of cells a tenth of a degree square, for "what is near here" without scanning everything.
class SpatialIndex<T extends LatLon> {
  private cells = new Map<string, T[]>();
  constructor(private items: T[], private size = 0.25) {
    for (const it of items) this.cellFor(it.lat, it.lon, true)!.push(it);
  }
  private key(i: number, j: number) {
    return i + "," + j;
  }
  private cellFor(lat: number, lon: number, make = false) {
    const k = this.key(Math.floor(lat / this.size), Math.floor(lon / this.size));
    let c = this.cells.get(k);
    if (!c && make) this.cells.set(k, (c = []));
    return c;
  }
  add(it: T) {
    this.items.push(it);
    this.cellFor(it.lat, it.lon, true)!.push(it);
  }
  remove(it: T) {
    const c = this.cellFor(it.lat, it.lon);
    if (c) {
      const i = c.indexOf(it);
      if (i >= 0) c.splice(i, 1);
    }
    const i = this.items.indexOf(it);
    if (i >= 0) this.items.splice(i, 1);
  }
  within(p: LatLon, nm: number): T[] {
    const dLat = nm / 60, dLon = nm / (60 * Math.max(0.2, Math.cos((p.lat * Math.PI) / 180)));
    const i0 = Math.floor((p.lat - dLat) / this.size), i1 = Math.floor((p.lat + dLat) / this.size);
    const j0 = Math.floor((p.lon - dLon) / this.size), j1 = Math.floor((p.lon + dLon) / this.size);
    const out: T[] = [];
    for (let i = i0; i <= i1; i++)
      for (let j = j0; j <= j1; j++) {
        const c = this.cells.get(this.key(i, j));
        if (c) for (const it of c) if (Math.abs(it.lat - p.lat) <= dLat && Math.abs(it.lon - p.lon) <= dLon) out.push(it);
      }
    return out;
  }
  all() {
    return this.items;
  }
}

export interface Nearest<T> {
  item: T;
  dist: number;
  brg: number; // true
}

export class NavDb {
  cycle = "";
  effective = "";
  airports: Airport[] = [];
  vors: Vor[] = [];
  ndbs: Ndb[] = [];
  ils: Localizer[] = [];
  ints: Intersection[] = [];
  users: UserWaypoint[] = [];
  airways: Airway[] = [];
  box: [number, number, number, number] = [0, 0, 0, 0];
  private byId = new Map<string, Facility[]>();
  aptIndex!: SpatialIndex<Airport>;
  vorIndex!: SpatialIndex<Vor>;
  ndbIndex!: SpatialIndex<Ndb>;
  intIndex!: SpatialIndex<Intersection>;
  userIndex!: SpatialIndex<UserWaypoint>;
  airwaysByFix = new Map<string, Airway[]>();
  sortedIds: string[] = [];

  static fromJson(d: any): NavDb {
    const db = new NavDb();
    db.cycle = d.cycle;
    db.effective = d.effective;
    db.box = d.box;
    // The file's "kind" is OurAirports' type (small_airport...); it becomes `type`, and kind is "airport".
    db.airports = d.airports.map((a: any) => ({ runways: [], freqs: [], ...a, type: a.type ?? a.kind, kind: "airport" }));
    db.vors = d.vors.map((v: any) => ({ kind: "vor", ...v }));
    db.ndbs = d.ndbs.map((v: any) => ({ kind: "ndb", ...v }));
    db.ils = d.ils.map((v: any) => ({ kind: "ils", ...v }));
    db.ints = d.waypoints.map((v: any) => ({ kind: "int", type: v.kind, ...v, kind_: undefined }));
    for (const i of db.ints) (i as any).kind = "int";
    db.airways = d.airways;
    for (const list of [db.airports, db.vors, db.ndbs, db.ints] as Facility[][])
      for (const f of list) db.addId(f);
    db.aptIndex = new SpatialIndex(db.airports.filter((a) => a.lat !== undefined));
    db.vorIndex = new SpatialIndex(db.vors);
    db.ndbIndex = new SpatialIndex(db.ndbs);
    db.intIndex = new SpatialIndex(db.ints.filter((i) => i.type === "E"));
    db.userIndex = new SpatialIndex<UserWaypoint>([]);
    for (const aw of db.airways)
      for (const f of aw.fixes) {
        const l = db.airwaysByFix.get(f.id) ?? [];
        if (!l.includes(aw)) l.push(aw);
        db.airwaysByFix.set(f.id, l);
      }
    db.sortIds();
    return db;
  }
  private addId(f: Facility) {
    const id = facilityId(f);
    const l = this.byId.get(id);
    if (l) l.push(f);
    else this.byId.set(id, [f]);
    // Airports also answer to their FAA code (S43, W10...).
    if (f.kind === "airport" && f.faa && f.faa !== f.ident && !/^K[A-Z]{3}$/.test(f.ident)) {
      const l2 = this.byId.get(f.faa) ?? [];
      l2.push(f);
      this.byId.set(f.faa, l2);
    }
  }
  private sortIds() {
    // In the unit's character order (the small knob's): letters before digits, so "OL" completes
    // to OLM before OL02.
    this.sortedIds = [...this.byId.keys()].sort((a, b) => (knobKey(a) < knobKey(b) ? -1 : knobKey(a) > knobKey(b) ? 1 : 0));
  }

  // Every facility with this identifier, airports first, then VORs, NDBs, intersections, users;
  // terminal waypoints only when nothing else has the name.
  find(id: string): Facility[] {
    const l = (this.byId.get(id.toUpperCase()) ?? []).filter((f) => f.kind !== "ils");
    const order = { airport: 0, vor: 1, ndb: 2, user: 3, int: 4, ils: 5 } as const;
    const nonTerminal = l.filter((f) => !(f.kind === "int" && f.type === "T"));
    const out = nonTerminal.length ? nonTerminal : l;
    // One per identical position (terminal fixes repeat per airport).
    const seen = new Set<string>();
    return out
      .filter((f) => {
        const k = f.kind + f.lat.toFixed(4) + f.lon.toFixed(4);
        if (seen.has(k)) return false;
        seen.add(k);
        return true;
      })
      .sort((a, b) => order[a.kind] - order[b.kind]);
  }
  findOne(id: string, near?: LatLon, kind?: Facility["kind"]): Facility | undefined {
    let l = this.find(id);
    if (kind) l = l.filter((f) => f.kind === kind);
    if (!l.length) return undefined;
    if (near && l.length > 1) l = [...l].sort((a, b) => distance(near, a) - distance(near, b));
    return l[0];
  }
  airport(id: string): Airport | undefined {
    return this.find(id).find((f) => f.kind === "airport") as Airport | undefined;
  }
  // Identifiers that start with a prefix, for the G1000's spell-as-you-type, in order. Filtered by
  // kind when given.
  completions(prefix: string, kinds?: Facility["kind"][]): string[] {
    prefix = prefix.toUpperCase();
    let lo = 0, hi = this.sortedIds.length;
    while (lo < hi) {
      const mid = (lo + hi) >> 1;
      if (knobKey(this.sortedIds[mid]) < knobKey(prefix)) lo = mid + 1;
      else hi = mid;
    }
    const out: string[] = [];
    for (let i = lo; i < this.sortedIds.length && this.sortedIds[i].startsWith(prefix); i++) {
      const id = this.sortedIds[i];
      if (kinds && !this.find(id).some((f) => kinds.includes(f.kind))) continue;
      out.push(id);
    }
    return out;
  }
  // The first identifier at or after `prefix` in alphabetical order, of the kinds asked for.
  nextId(prefix: string, kinds?: Facility["kind"][]): string | undefined {
    return this.completions(prefix, kinds)[0];
  }
  allIdsOf(kinds: Facility["kind"][]): string[] {
    return this.sortedIds.filter((id) => this.find(id).some((f) => kinds.includes(f.kind)));
  }

  nearest<T extends LatLon>(index: SpatialIndex<T>, p: LatLon, count: number, maxNm = 200, filter?: (t: T) => boolean): Nearest<T>[] {
    let r = 20;
    let found: Nearest<T>[] = [];
    while (r <= maxNm * 2) {
      found = index
        .within(p, r)
        .filter((t) => !filter || filter(t))
        .map((t) => ({ item: t, dist: distance(p, t), brg: bearing(p, t) }))
        .filter((n) => n.dist <= maxNm)
        .sort((a, b) => a.dist - b.dist);
      if (found.length >= count || r >= maxNm) break;
      r *= 2;
    }
    return found.slice(0, count);
  }
  near(p: LatLon, nm: number) {
    return {
      airports: this.aptIndex.within(p, nm),
      vors: this.vorIndex.within(p, nm),
      ndbs: this.ndbIndex.within(p, nm),
      ints: this.intIndex.within(p, nm),
      users: this.userIndex.within(p, nm),
    };
  }
  localizer(airport: string, runway: string): Localizer | undefined {
    return this.ils.find((l) => l.airport === airport && l.runway === runway);
  }
  localizerById(id: string): Localizer | undefined {
    return this.ils.find((l) => l.id === id);
  }
  // Navaids tuned by frequency: what a receiver hears on it (the nearest in range).
  onFrequency(mhz: number, p: LatLon): (Vor | Localizer)[] {
    const f = Math.round(mhz * 100);
    const list: (Vor | Localizer)[] = [];
    for (const v of this.vors) if (Math.round(v.freq * 100) === f) list.push(v);
    for (const l of this.ils) if (Math.round(l.freq * 100) === f) list.push(l);
    return list.sort((a, b) => distance(p, a) - distance(p, b));
  }
  addUser(w: UserWaypoint) {
    this.users.push(w);
    this.userIndex.add(w);
    this.addId(w);
    this.sortIds();
  }
  removeUser(w: UserWaypoint) {
    this.users = this.users.filter((u) => u !== w);
    this.userIndex.remove(w);
    const l = this.byId.get(w.id);
    if (l) {
      const i = l.indexOf(w);
      if (i >= 0) l.splice(i, 1);
      if (!l.length) this.byId.delete(w.id);
    }
    this.sortIds();
  }
}

export async function loadNavDb(url: string): Promise<NavDb> {
  const res = await fetch(url);
  const raw = new Uint8Array(await res.arrayBuffer());
  const json = await inflateText(raw);
  return NavDb.fromJson(JSON.parse(json));
}

export async function inflate(raw: Uint8Array): Promise<Uint8Array> {
  if (raw[0] !== 0x1f || raw[1] !== 0x8b) return raw;
  const stream = new Blob([raw as BlobPart]).stream().pipeThrough(new DecompressionStream("gzip"));
  return new Uint8Array(await new Response(stream).arrayBuffer());
}
export async function inflateText(raw: Uint8Array): Promise<string> {
  return new TextDecoder().decode(await inflate(raw));
}

// A key that sorts identifiers in the order the FMS knob spells them: A-Z, then 0-9 (digits are
// mapped above the capital letters).
function knobKey(id: string): string {
  return id.replace(/[0-9]/g, (d) => String.fromCharCode(0x61 + d.charCodeAt(0) - 0x30));
}
