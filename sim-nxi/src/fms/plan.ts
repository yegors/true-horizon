// The flight plan: origin, departure, enroute waypoints and airways, arrival, approach (with its missed
// approach) and destination, as the G1000 keeps them, and the legs they make. Procedures come from the
// CIFP legs (ARINC 424 path terminators); compile() turns every leg into a path the map draws and the
// guidance flies, with the fly-by turns smoothed for a 15 degree bank.
import type { LatLon } from "../nav/geo";
import { bearing, destination, distance, norm360, norm180 } from "../nav/geo";
import type { Airport, Approach, Facility, Leg, NavDb, Procedure } from "../nav/navdb";
import { facilityId } from "../nav/navdb";
import { Pt, arcPoints, cumulative, flyByTurn, gcPoints, holdBank, holdEntry, holdWithEntry, ll, polyLength, pt, racetrack, rayDme, rayLine, slice, turnBank, turnRadius } from "./geom";

export type Segment = "origin" | "departure" | "enroute" | "arrival" | "approach" | "missed" | "destination";
export type AltKind = "AT" | "AT_OR_ABOVE" | "AT_OR_BELOW" | "BETWEEN";
export interface AltC {
  kind: AltKind;
  ft: number;
  ft2?: number;
}
export interface HoldSpec {
  inboundMag: number;
  turn: "L" | "R";
  legMin?: number;
  legNm?: number;
  efc?: string | null;
  kind: "HM" | "HA" | "HF";
  user?: boolean;
  // The track (true) the aircraft arrives at the fix on, when the leg before the hold does not tell it
  // (a hold at a direct-to waypoint or at present position): it picks the entry.
  entryTrk?: number;
}

let uidSeq = 1;
export interface FplLeg {
  uid: number;
  pt: string; // ARINC 424 path terminator (TF for pilot waypoints)
  ident: string;
  fix: LatLon | null;
  fac: Facility | null;
  seg: Segment;
  courseMag?: number;
  varDeg: number; // magnetic variation used for the leg's courses, east +
  turn?: "L" | "R";
  dist?: number;
  time?: number;
  navaid?: { id: string; lat: number; lon: number } | null;
  theta?: number;
  rho?: number;
  center?: LatLon | null;
  radius?: number;
  flyover: boolean;
  roles: string[];
  vpa?: number;
  dbAlt: AltC | null;
  // Pilot VNV altitude (ft) and whether the database altitude is designated (used for the path).
  userAlt: number | null;
  designated: boolean;
  altRemoved?: boolean;
  airway?: { gid: number; name: string; collapsed?: boolean };
  hold?: HoldSpec;
  // Where a direct-to or an activation from present position started this leg.
  dynStart?: LatLon | null;
  // OBS: the course the leg was left on (true).
  obsCourse?: number;
  // The block this leg belongs to (header text), for the views.
  block?: ProcBlock | null;
  // Parallel track: the offset fix ("-p") this leg is flown to, and where the active leg starts.
  ptkFix?: LatLon | null;
  ptkStart?: LatLon | null;
  // An along-track offset waypoint: the waypoint it is offset from, and by how much (NM, - before).
  atk?: { parent: string; nm: number; removed?: boolean };
  // A user waypoint the pilot loaded from the map (LD WPT) or a temporary one (MAPWPT).
  user?: boolean;
  // Not in the database (a stored or imported plan's waypoint it no longer has): drawn with a lock, not flown.
  locked?: boolean;
  // ---- computed by compile() ----
  start: LatLon | null;
  end: LatLon | null;
  path: Pt[]; // nominal
  flown: Pt[]; // with the turns: from the previous bisector to this leg's bisector
  cum: number[];
  dtkMag: number | null;
  legDist: number | null;
  exitTurn: import("./geom").Turn | null; // the turn onto the next leg
  entryTurn: import("./geom").Turn | null;
  estAltStart?: number;
}

export interface ProcBlock {
  kind: "DP" | "STAR" | "APR";
  airport: Airport;
  procId: string;
  runway: string | null; // "RW16R", "ALL"
  transition: string | null; // transition name, "VECTORS"
  header: string; // "Departure – KSEA-RW16L.BANGR9.ARRIE"
  legs: FplLeg[];
  approach?: Approach;
  procedure?: Procedure;
}

export function newLeg(p: Partial<FplLeg> & { pt: string; ident: string; seg: Segment }): FplLeg {
  return {
    uid: uidSeq++, fix: null, fac: null, varDeg: 0, flyover: false, roles: [], dbAlt: null, userAlt: null, designated: false,
    start: null, end: null, path: [], flown: [], cum: [0], dtkMag: null, legDist: null, exitTurn: null, entryTurn: null,
    ...p,
  };
}

export function legFromFacility(f: Facility, seg: Segment, varDeg: number): FplLeg {
  return newLeg({ pt: "TF", ident: facilityId(f), fix: { lat: f.lat, lon: f.lon }, fac: f, seg, varDeg });
}

// ---- Procedures ----------------------------------------------------------------------------------
const FIXLESS = new Set(["CA", "VA", "FA", "VM", "FM", "VI", "CI", "VD", "CD", "FD", "VR", "CR", "FC"]);
export const HEADING_LEGS = new Set(["VA", "VM", "VI", "VD", "VR"]);
export const HOLD_LEGS = new Set(["HM", "HA", "HF"]);

function altFrom(l: Leg): AltC | null {
  if (l.alt1 === undefined) return null;
  switch (l.alt_desc) {
    case "+": case "H": case "J": case "V":
      return { kind: "AT_OR_ABOVE", ft: l.alt1 };
    case "-": case "Y":
      return { kind: "AT_OR_BELOW", ft: l.alt1 };
    case "B":
      return l.alt2 !== undefined ? { kind: "BETWEEN", ft: l.alt1, ft2: l.alt2 } : { kind: "AT", ft: l.alt1 };
    default:
      return { kind: "AT", ft: l.alt1 };
  }
}

function legIdent(l: Leg): string {
  switch (l.pt) {
    case "CA": case "VA": case "FA":
      return l.alt1 !== undefined ? `${l.alt1}FT` : "ALT";
    case "VM": case "FM":
      return "MANSEQ";
    case "VI": case "CI":
      return "INTRCP"; // [EST]
    case "VD": case "CD": case "FD":
      return `${(l.navaid ?? "D").replace(/^I-?/, "I")}${l.dist !== undefined ? Math.round(l.dist) : ""}`.slice(0, 7); // [EST]
    case "VR": case "CR":
      return `${l.navaid ?? ""}${l.theta !== undefined ? String(Math.round(l.theta)).padStart(3, "0") : ""}`; // [EST]
    case "FC":
      return l.fix ? `${l.fix}` : "FIX";
    case "HM": case "HA": case "HF":
      return "HOLD";
  }
  return l.fix ?? "____";
}

export function navaidPos(db: NavDb, id: string | undefined, near: LatLon): { id: string; lat: number; lon: number } | null {
  if (!id) return null;
  const loc = db.ils.find((x) => x.id === id && distance(near, x) < 60);
  if (loc) return { id, lat: loc.lat, lon: loc.lon };
  const f = db.findOne(id, near);
  if (f && f.kind !== "airport") return { id, lat: f.lat, lon: f.lon };
  return null;
}

export function legFromCifp(db: NavDb, l: Leg, apt: Airport, seg: Segment): FplLeg {
  let fix: LatLon | null = l.lat !== undefined && l.lon !== undefined ? { lat: l.lat, lon: l.lon } : null;
  let fac: Facility | null = null;
  if (l.fix) {
    const f = db.findOne(l.fix, apt);
    if (f && distance(f, apt) < 150) {
      fac = f;
      if (!fix) fix = { lat: f.lat, lon: f.lon };
    }
    if (!fix && /^RW/.test(l.fix)) {
      const rw = apt.runways.find((r) => "RW" + r.id === l.fix);
      if (rw?.lat !== undefined) fix = { lat: rw.lat, lon: rw.lon! };
    }
  }
  const varDeg = apt.var ?? 0;
  const leg = newLeg({
    pt: l.pt,
    ident: legIdent(l),
    fix: FIXLESS.has(l.pt) && l.pt !== "FC" ? null : fix,
    fac,
    seg,
    courseMag: l.course !== undefined ? (l.course_true ? norm360(l.course - varDeg) : l.course) : undefined,
    varDeg,
    turn: l.turn,
    dist: l.dist,
    time: l.time,
    navaid: navaidPos(db, l.navaid, apt),
    theta: l.theta,
    rho: l.rho,
    center: l.center_lat !== undefined ? { lat: l.center_lat, lon: l.center_lon! } : null,
    radius: l.radius,
    flyover: !!l.flyover,
    roles: [...(l.roles ?? [])],
    vpa: l.vpa,
    dbAlt: altFrom(l),
  });
  // For FA/FC/FD/FM the fix is where the leg starts: keep it as the start reference.
  if (l.pt === "FA" || l.pt === "FD" || l.pt === "FM" || l.pt === "FC") (leg as any).fromFix = fix;
  if (HOLD_LEGS.has(l.pt)) {
    leg.hold = { inboundMag: leg.courseMag ?? 0, turn: l.turn ?? "R", legMin: l.time, legNm: l.dist, kind: l.pt as "HM" | "HA" | "HF" };
  }
  return leg;
}

// Joins the leg lists of procedure pieces: a piece that starts (IF) at the fix the previous one ended at
// does not repeat it.
function joinPieces(pieces: Leg[][]): Leg[] {
  const out: Leg[] = [];
  for (const p of pieces) {
    for (let i = 0; i < p.length; i++) {
      const l = p[i];
      const last = out[out.length - 1];
      if (i === 0 && last && l.pt === "IF" && l.fix && last.fix === l.fix) {
        // Keep the richer altitude and the roles.
        if (l.alt1 !== undefined && last.alt1 === undefined) Object.assign(last, { alt1: l.alt1, alt2: l.alt2, alt_desc: l.alt_desc });
        if (l.roles) last.roles = [...new Set([...(last.roles ?? []), ...l.roles])];
        continue;
      }
      out.push({ ...l });
    }
  }
  return out;
}

// Runway names a procedure's runway transition key covers: "RW16B" is 16L, 16C and 16R; "ALL" all.
export function runwaysOfKey(apt: Airport, key: string): string[] {
  const m = /^RW(\d\d)([LCRB]?)$/.exec(key);
  if (!m) return [key];
  if (m[2] === "B") return apt.runways.filter((r) => r.id.startsWith(m[1]) && /[LCR]$/.test(r.id)).map((r) => "RW" + r.id);
  return [key];
}
export function procRunways(apt: Airport, p: Procedure): string[] {
  const keys = Object.keys(p.runway);
  if (!keys.length) return ["ALL"];
  const out: string[] = [];
  for (const k of keys) for (const r of runwaysOfKey(apt, k)) if (!out.includes(r)) out.push(r);
  return out.sort();
}
function runwayLegs(apt: Airport, p: Procedure, runway: string | null): Leg[] {
  if (!runway || runway === "ALL") return [];
  for (const [k, legs] of Object.entries(p.runway)) if (runwaysOfKey(apt, k).includes(runway)) return legs;
  return [];
}

function runwayLeg(apt: Airport, runway: string, seg: Segment): FplLeg | null {
  const rw = apt.runways.find((r) => "RW" + r.id === runway);
  if (!rw || rw.lat === undefined) return null;
  return newLeg({ pt: "IF", ident: runway, fix: { lat: rw.lat, lon: rw.lon! }, seg, varDeg: apt.var ?? 0, flyover: true });
}

export function buildDeparture(db: NavDb, apt: Airport, p: Procedure, runway: string | null, trans: string | null): ProcBlock {
  const pieces = [runwayLegs(apt, p, runway), p.common, trans ? p.enroute[trans] ?? [] : []];
  const legs = joinPieces(pieces).map((l) => legFromCifp(db, l, apt, "departure"));
  const rwLeg = runway && runway !== "ALL" ? runwayLeg(apt, runway, "departure") : null;
  if (rwLeg && !(legs[0]?.ident === runway)) legs.unshift(rwLeg);
  const name = `${apt.ident}-${runway && runway !== "ALL" ? runway : "ALL"}.${p.id}${trans ? "." + trans : ""}`;
  const block: ProcBlock = { kind: "DP", airport: apt, procId: p.id, runway, transition: trans, header: `Departure – ${name}`, legs, procedure: p };
  for (const l of legs) l.block = block;
  return block;
}

export function buildArrival(db: NavDb, apt: Airport, p: Procedure, trans: string | null, runway: string | null): ProcBlock {
  const pieces = [trans ? p.enroute[trans] ?? [] : [], p.common, runwayLegs(apt, p, runway)];
  const legs = joinPieces(pieces).map((l) => legFromCifp(db, l, apt, "arrival"));
  // Arrival altitudes are auto-designated (PG Table 5-10 note).
  for (const l of legs) if (l.dbAlt) l.designated = true;
  const name = `${apt.ident}-${trans ? trans + "." : ""}${p.id}.${runway && runway !== "ALL" ? runway : "ALL"}`;
  const block: ProcBlock = { kind: "STAR", airport: apt, procId: p.id, runway, transition: trans, header: `Arrival – ${name}`, legs, procedure: p };
  for (const l of legs) l.block = block;
  return block;
}

export function buildApproach(db: NavDb, apt: Airport, a: Approach, trans: string | null): ProcBlock {
  const tr = trans && trans !== "VECTORS" ? a.transitions[trans] ?? [] : [];
  // A transition that ends in a procedure turn joins the final at the FAF: the PI leg ends established
  // inbound, so the final's fixes before the FAF (outside the turn) are not flown. [EST]
  let fin = a.final;
  if (tr.length && tr[tr.length - 1].pt === "PI") {
    const faf = fin.findIndex((l) => (l.roles ?? []).includes("FAF"));
    if (faf > 0) fin = fin.slice(faf);
  }
  const main = joinPieces([tr, fin]);
  const legs = main.map((l) => legFromCifp(db, l, apt, "approach"));
  const missed = joinPieces([[...a.final.slice(-1)], a.missed]).slice(1).map((l) => legFromCifp(db, l, apt, "missed"));
  // The missed approach holding fix: the fix the hold is at, or the last fix.
  const holdIdx = missed.findIndex((l) => HOLD_LEGS.has(l.pt));
  const mahp = holdIdx > 0 ? missed[holdIdx - 1] : [...missed].reverse().find((l) => l.fix);
  if (mahp && mahp.fix) mahp.roles.push("MAHP");
  if (holdIdx === 0 && missed[0]) missed[0].roles.push("MAHP");
  // Database altitudes of an approach before the FAF are designated.
  const fafIdx = legs.findIndex((l) => l.roles.includes("FAF"));
  legs.forEach((l, i) => {
    if (l.dbAlt && (fafIdx < 0 || i < fafIdx)) l.designated = true;
  });
  const all = [...legs, ...missed];
  const name = `${apt.ident}-${approachName(a).plain}`;
  const block: ProcBlock = { kind: "APR", airport: apt, procId: a.ident, runway: a.runway ? "RW" + a.runway : null, transition: trans, header: `Approach – ${name}`, legs: all, approach: a };
  for (const l of all) l.block = block;
  return block;
}

// ---- Approach names and levels of service --------------------------------------------------------
export function isRnav(a: Approach): boolean {
  return /RNAV|GPS/.test(a.type) && !/RNP/.test(a.type);
}
export function approachVpa(a: Approach): number | null {
  for (const l of a.final) if (l.vpa) return Math.abs(l.vpa);
  return null;
}
// The best level the database offers, as the procedure list names it.
export function bestService(a: Approach): string | null {
  if (!isRnav(a)) return null;
  const s = a.service ?? { LNAV: true };
  const vpa = approachVpa(a);
  if (s.LPV) return "LPV";
  if (s.LP) return vpa ? "LP +V" : "LP";
  if (s["LNAV/VNAV"]) return "LNAV/VNAV";
  return vpa ? "LNAV+V" : "LNAV";
}
// The level flown now: SBAS needed for anything but LNAV.
export function serviceLevel(a: Approach, sbas: boolean): "LPV" | "LP" | "LP+V" | "L/VNAV" | "LNAV+V" | "LNAV" | null {
  if (!isRnav(a)) return null;
  const s = a.service ?? { LNAV: true };
  const vpa = approachVpa(a);
  if (sbas && s.LPV) return "LPV";
  if (sbas && s.LP) return vpa ? "LP+V" : "LP";
  if (sbas && s["LNAV/VNAV"]) return "L/VNAV";
  if (sbas && vpa) return "LNAV+V";
  return "LNAV";
}
export function isLocApproach(a: Approach): boolean {
  return /^(ILS|LOC|LDA|SDF|IGS)/.test(a.type);
}
// "RNAVGPS Y 16R LPV" (GPS drawn small), "ILS 14R", "VOR-A".
export function approachName(a: Approach): { plain: string } {
  let t = a.type;
  if (/RNAV \(GPS\)|^GPS$/.test(t)) t = "RNAVGPS";
  else if (/RNAV \(RNP\)/.test(t)) t = "RNAVRNP";
  t = t.replace(/ \(.*\)/, "");
  let s: string;
  if (!a.runway) s = `${t}${a.variant ? "-" + a.variant : ""}`;
  else s = `${t}${a.variant ? " " + a.variant : ""} ${a.runway}`;
  const svc = bestService(a);
  if (svc) s += " " + svc;
  return { plain: s };
}
export function availableApproaches(apt: Airport): Approach[] {
  const order = (a: Approach) => (/^ILS/.test(a.type) ? 0 : /^LOC/.test(a.type) ? 1 : isRnav(a) ? 2 : 3);
  return (apt.approaches ?? [])
    .filter((a) => !/RNP/.test(a.type) && a.route_type !== "H")
    .sort((a, b) => order(a) - order(b) || (a.runway ?? "").localeCompare(b.runway ?? "") || (a.variant ?? "").localeCompare(b.variant ?? ""));
}

// ---- The plan --------------------------------------------------------------------------------------
export interface Row {
  kind: "header" | "leg" | "blank";
  text: string; // header text, or the ident
  leg?: FplLeg;
  section: "origin" | "departure" | "enroute" | "airway" | "arrival" | "approach" | "destination";
  block?: ProcBlock | null;
  gid?: number; // airway group
  selectable: boolean;
  indent: number;
}

export class FlightPlan {
  comment: string | null = null; // pilot comment, else "ORIG / DEST"
  origin: FplLeg | null = null;
  originRunway: string | null = null;
  departure: ProcBlock | null = null;
  enroute: FplLeg[] = [];
  arrival: ProcBlock | null = null;
  approach: ProcBlock | null = null;
  destination: FplLeg | null = null;
  destRunway: string | null = null;
  airwayGid = 1;

  originAirport(): Airport | null {
    if (this.departure) return this.departure.airport;
    return this.origin?.fac?.kind === "airport" ? (this.origin.fac as Airport) : null;
  }
  destAirport(): Airport | null {
    if (this.approach) return this.approach.airport;
    if (this.arrival) return this.arrival.airport;
    if (this.destination?.fac?.kind === "airport") return this.destination.fac as Airport;
    return null;
  }
  // The flattened legs, in flying order.
  legs(): FplLeg[] {
    const out: FplLeg[] = [];
    if (this.departure) out.push(...this.departure.legs);
    else if (this.origin) out.push(this.origin);
    out.push(...this.enroute);
    if (this.arrival) out.push(...this.arrival.legs);
    if (this.approach) out.push(...this.approach.legs);
    if (!this.arrival && !this.approach && this.destination) out.push(this.destination);
    return out;
  }
  isEmpty() {
    return this.legs().length === 0;
  }
  defaultComment(): string {
    const o = this.originAirport()?.ident ?? (this.legs()[0]?.ident ?? "______");
    const all = this.legs();
    const d = this.destAirport()?.ident ?? (all.length > 1 ? all[all.length - 1].ident : "______");
    return `${o} / ${d}`;
  }
  name(): string {
    return this.comment ?? this.defaultComment();
  }
  count(): number {
    return this.legs().length;
  }

  // The list rows. keepOpen: airways shown expanded even when collapsed (the active plan's airway with the
  // "To" or "Next" waypoint, PG p211).
  rows(keepOpen?: Set<number>): Row[] {
    const rows: Row[] = [];
    const legRows = (legs: FplLeg[], section: Row["section"], block: ProcBlock | null) => {
      let gid = -1;
      for (const l of legs) {
        const collapsed = !!l.airway?.collapsed && !keepOpen?.has(l.airway.gid);
        if (l.airway && l.airway.gid !== gid) {
          gid = l.airway.gid;
          const grp = legs.filter((x) => x.airway?.gid === gid);
          const exit = grp[grp.length - 1].ident;
          rows.push({ kind: "header", text: `Airway – ${l.airway.name}.${exit}${collapsed ? " (collapsed)" : ""}`, section: "airway", gid, selectable: true, indent: 0 });
        } else if (!l.airway) gid = -1;
        if (collapsed && l !== legs.filter((x) => x.airway?.gid === l.airway!.gid).slice(-1)[0]) continue;
        rows.push({ kind: "leg", text: l.ident, leg: l, section, block, selectable: true, indent: 1 });
      }
    };
    if (this.departure) {
      rows.push({ kind: "header", text: this.departure.header, section: "departure", block: this.departure, selectable: true, indent: 0 });
      legRows(this.departure.legs, "departure", this.departure);
    } else {
      const a = this.origin?.fac?.kind === "airport" ? this.origin.ident : null;
      rows.push({ kind: "header", text: a ? `Origin – ${a}${this.originRunway ? " – " + this.originRunway : ""}` : "Origin", section: "origin", selectable: false, indent: 0 });
      if (this.origin) rows.push({ kind: "leg", text: this.origin.ident, leg: this.origin, section: "origin", selectable: true, indent: 1 });
      else rows.push({ kind: "blank", text: "", section: "origin", selectable: true, indent: 1 });
    }
    rows.push({ kind: "header", text: "Enroute", section: "enroute", selectable: true, indent: 0 });
    legRows(this.enroute, "enroute", null);
    rows.push({ kind: "blank", text: "", section: "enroute", selectable: true, indent: 1 });
    if (this.arrival) {
      rows.push({ kind: "header", text: this.arrival.header, section: "arrival", block: this.arrival, selectable: true, indent: 0 });
      legRows(this.arrival.legs, "arrival", this.arrival);
    }
    if (this.approach) {
      rows.push({ kind: "header", text: this.approach.header, section: "approach", block: this.approach, selectable: true, indent: 0 });
      legRows(this.approach.legs, "approach", this.approach);
    }
    if (this.arrival || this.approach) {
      const apt = this.destAirport()?.ident ?? "____";
      const rw = this.approach?.runway ?? (this.arrival?.runway && this.arrival.runway !== "ALL" ? this.arrival.runway : null) ?? this.destRunway;
      rows.push({ kind: "header", text: `Destination – ${apt} – ${rw ?? "RW__"}`, section: "destination", selectable: false, indent: 0 });
    } else {
      const d = this.destination;
      rows.push({ kind: "header", text: d ? `Destination – ${d.ident}${this.destRunway ? " – " + this.destRunway : ""}` : "Destination", section: "destination", selectable: false, indent: 0 });
      if (d) rows.push({ kind: "leg", text: d.ident, leg: d, section: "destination", selectable: true, indent: 1 });
      else rows.push({ kind: "blank", text: "", section: "destination", selectable: true, indent: 1 });
    }
    return rows;
  }

  // Where a leg lives: its list and index.
  locate(leg: FplLeg): { list: FplLeg[]; index: number; owner: "origin" | "enroute" | "destination" | ProcBlock } | null {
    if (leg === this.origin) return { list: [leg], index: 0, owner: "origin" };
    if (leg === this.destination) return { list: [leg], index: 0, owner: "destination" };
    let i = this.enroute.indexOf(leg);
    if (i >= 0) return { list: this.enroute, index: i, owner: "enroute" };
    for (const b of [this.departure, this.arrival, this.approach]) {
      if (!b) continue;
      i = b.legs.indexOf(leg);
      if (i >= 0) return { list: b.legs, index: i, owner: b };
    }
    return null;
  }

  clone(): FlightPlan {
    const p = new FlightPlan();
    Object.assign(p, this);
    p.enroute = this.enroute.map((l) => ({ ...l }));
    return p;
  }
}

// ---- Geometry ---------------------------------------------------------------------------------------
export interface CompileContext {
  gs: number; // kt, for the turn radii
  alt: number; // ft, the aircraft now (for climbs from present position)
  magVar(p: LatLon): number;
  aircraft: LatLon | null;
}

const CLIMB_FT_PER_NM = 500; // [EST] DA40 NG at Vy
const MANSEQ_NM = 4;

function trueOf(leg: FplLeg, mag: number) {
  return norm360(mag + leg.varDeg);
}

// Builds each leg's nominal path and the flown path with fly-by turns.
export function compile(legs: FplLeg[], ctx: CompileContext) {
  let prevEnd: LatLon | null = null;
  let prevTrk: number | null = null;
  let estAlt = ctx.alt;
  let afterManual = false;
  for (let i = 0; i < legs.length; i++) {
    const l = legs[i];
    const next = legs[i + 1];
    l.exitTurn = l.entryTurn = null;
    l.estAltStart = estAlt;
    const from: LatLon | null = l.ptkStart ?? l.dynStart ?? (afterManual ? null : prevEnd);
    const to: LatLon | null = l.ptkFix ?? l.fix;
    let path: Pt[] = [];
    const crsTrue = l.courseMag !== undefined ? trueOf(l, l.courseMag) : null;
    const fromFix: LatLon | null = (l as any).fromFix ?? null;
    switch (l.pt) {
      case "IF":
      case "TF":
      case "DF":
        if (to) path = from && distance(from, to) > 0.02 ? gcPoints(from, to) : [pt(to)];
        break;
      case "CF": {
        if (!l.fix) break;
        const crs = l.obsCourse ?? crsTrue ?? (from ? bearing(from, l.fix) : 0);
        if (l.dynStart) path = gcPoints(l.dynStart, l.fix);
        else if (from) {
          const d = distance(from, l.fix);
          const onLine = Math.abs(norm180(bearing(from, l.fix) - crs)) * d * 0.01745 < 0.3 || d < 0.1;
          path = onLine ? gcPoints(from, l.fix) : [pt(destination(l.fix, crs + 180, Math.max(l.dist ?? 0, Math.min(d, 15), 2))), pt(l.fix)];
        } else path = [pt(destination(l.fix, crs + 180, Math.max(l.dist ?? 5, 2))), pt(l.fix)];
        break;
      }
      case "CA":
      case "VA":
      case "FA": {
        const s = (l.pt === "FA" ? fromFix : null) ?? from ?? fromFix;
        if (!s) break;
        const crs = l.pt === "VA" ? norm360((l.courseMag ?? 0) + l.varDeg) : crsTrue ?? 0;
        const target = l.dbAlt?.ft ?? estAlt + 1000;
        const nm = Math.max(0.5, Math.min(15, (target - estAlt) / CLIMB_FT_PER_NM));
        path = [pt(s), pt(destination(s, crs, nm))];
        estAlt = Math.max(estAlt, target);
        break;
      }
      case "VM":
      case "FM": {
        const s = (l.pt === "FM" ? fromFix : null) ?? from ?? fromFix;
        if (!s) break;
        const crs = crsTrue ?? 0;
        path = [pt(s), pt(destination(s, crs, MANSEQ_NM))];
        break;
      }
      case "VI":
      case "CI": {
        const s = from;
        if (!s) break;
        const crs = crsTrue ?? 0;
        let end: LatLon | null = null;
        if (next && next.fix) {
          const nc = next.courseMag !== undefined ? trueOf(next, next.courseMag) : null;
          if (nc !== null) end = rayLine(s, crs, next.fix, nc, 40);
        }
        path = [pt(s), pt(end ?? destination(s, crs, 3))];
        break;
      }
      case "VD":
      case "CD":
      case "FD": {
        const s = (l.pt === "FD" ? fromFix : null) ?? from;
        if (!s) break;
        const crs = crsTrue ?? 0;
        const e = l.navaid && l.dist !== undefined ? rayDme(s, crs, l.navaid, l.dist, 40) : null;
        path = [pt(s), pt(e ?? destination(s, crs, 3))];
        break;
      }
      case "VR":
      case "CR": {
        const s = from;
        if (!s) break;
        const crs = crsTrue ?? 0;
        const radialTrue = l.theta !== undefined ? norm360(l.theta + l.varDeg) : null;
        const e = l.navaid && radialTrue !== null ? rayLine(s, crs, l.navaid, radialTrue, 40) : null;
        path = [pt(s), pt(e ?? destination(s, crs, 3))];
        break;
      }
      case "FC": {
        const s = fromFix ?? from;
        if (!s) break;
        const crs = crsTrue ?? 0;
        path = [pt(s), pt(destination(s, crs, l.dist ?? 3))];
        break;
      }
      case "AF": {
        if (!l.fix || !l.navaid) {
          if (l.fix) path = from ? gcPoints(from, l.fix) : [pt(l.fix)];
          break;
        }
        const r = l.rho ?? distance(l.navaid, l.fix);
        const b0 = from ? bearing(l.navaid, from) : norm360((l.courseMag ?? 0) + l.varDeg);
        const b1 = bearing(l.navaid, l.fix);
        path = arcPoints(l.navaid, r, b0, b1, l.turn ?? "R", 3);
        break;
      }
      case "RF": {
        if (!l.fix) break;
        if (!l.center || !from) {
          path = from ? gcPoints(from, l.fix) : [pt(l.fix)];
          break;
        }
        const r = l.radius ?? distance(l.center, l.fix);
        path = arcPoints(l.center, r, bearing(l.center, from), bearing(l.center, l.fix), l.turn ?? "R", 3);
        break;
      }
      case "PI": {
        const f = l.fix ?? from;
        if (!f) break;
        const ptCrs = crsTrue ?? 0;
        const outbound = norm360(ptCrs + (l.turn === "L" ? -45 : 45));
        const inbound = norm360(outbound + 180);
        const r = turnRadius(Math.max(ctx.gs, 60), turnBank(ctx.gs));
        const a = destination(f, outbound, Math.min(3, (l.dist ?? 10) / 3));
        const b = destination(a, ptCrs, 1.7);
        const side = l.turn === "L" ? -90 : 90;
        const c = destination(b, ptCrs + side, r);
        const back = norm360(ptCrs + 180);
        const arc = arcPoints(c, r, bearing(c, b), norm360(back - side), l.turn ?? "R", 6);
        const arcEnd = ll(arc[arc.length - 1]);
        const join = rayLine(arcEnd, back, f, inbound, 20) ?? destination(arcEnd, back, 1);
        path = [...(from && distance(from, f) > 0.05 ? [pt(from)] : []), pt(f), pt(a), pt(b), ...arc.slice(1), pt(join)];
        break;
      }
      case "HM":
      case "HA":
      case "HF": {
        const f = l.fix ?? from;
        if (!f || !l.hold) break;
        const inb = trueOf(l, l.hold.inboundMag);
        const r = turnRadius(Math.max(ctx.gs, 60), holdBank(ctx.gs));
        const legNm = l.hold.legNm ?? ((l.hold.legMin ?? 1) * Math.max(ctx.gs, 60)) / 60;
        const tr = l.hold.entryTrk ?? prevTrk ?? inb;
        (l as any).entry = holdEntry(tr, inb, l.hold.turn);
        path = holdWithEntry(f, inb, l.hold.turn, legNm, r, holdEntry(tr, inb, l.hold.turn));
        (l as any).circuit = racetrack(f, inb, l.hold.turn, legNm, r);
        if (from && distance(from, f) > 0.05) path = [...gcPoints(from, f), ...path.slice(1)];
        break;
      }
      default:
        if (l.fix) path = from ? gcPoints(from, l.fix) : [pt(l.fix)];
    }
    if (!path.length && l.fix) path = [pt(l.fix)];
    l.path = path;
    l.start = path.length ? ll(path[0]) : null;
    l.end = HOLD_LEGS.has(l.pt) ? l.fix : path.length ? ll(path[path.length - 1]) : null;
    if (path.length >= 2) {
      const p0 = ll(path[0]), p1 = ll(path[1]);
      const at = HOLD_LEGS.has(l.pt) && l.hold ? trueOf(l, l.hold.inboundMag) : l.pt === "PI" ? norm360((crsTrue ?? 0)) : bearing(p0, p1);
      l.dtkMag = norm360(at - (l.pt === "TF" || l.pt === "DF" || l.pt === "IF" ? ctx.magVar(p0) : l.varDeg));
      if ((l.pt === "TF" || l.pt === "DF") && l.seg === "enroute") l.dtkMag = norm360(at - ctx.magVar(p0));
      l.legDist = HOLD_LEGS.has(l.pt) && l.hold ? (l.hold.legNm ?? ((l.hold.legMin ?? 1) * Math.max(ctx.gs, 60)) / 60) : polyLength(path);
      const pe = ll(path[path.length - 2]), pf = ll(path[path.length - 1]);
      prevTrk = distance(pe, pf) > 0.01 ? bearing(pe, pf) : prevTrk;
      if (HOLD_LEGS.has(l.pt) && l.hold) prevTrk = trueOf(l, l.hold.inboundMag);
    } else {
      l.dtkMag = HEADING_LEGS.has(l.pt) && l.courseMag !== undefined ? l.courseMag : null;
      l.legDist = null;
    }
    if (l.pt === "VA" || l.pt === "VM" || l.pt === "VI" || l.pt === "VD" || l.pt === "VR") l.dtkMag = l.courseMag ?? l.dtkMag;
    if (l.dbAlt && !HEADING_LEGS.has(l.pt)) estAlt = l.dbAlt.ft;
    afterManual = l.pt === "VM" || l.pt === "FM";
    prevEnd = l.end ?? prevEnd;
  }
  // Fly-by turns at the fixes between two legs that are paths, sized for the bank at this ground speed.
  const r = turnRadius(Math.max(ctx.gs, 60), turnBank(ctx.gs));
  for (let i = 0; i < legs.length - 1; i++) {
    const a = legs[i], b = legs[i + 1];
    const aFix = a.ptkFix ?? a.fix;
    if (!aFix || a.flyover || a.path.length < 2 || b.path.length < 2) continue;
    if (HEADING_LEGS.has(b.pt) || HOLD_LEGS.has(b.pt) || HOLD_LEGS.has(a.pt) || b.pt === "PI" || ["CA", "FA", "FM", "VM", "CI", "CD", "CR", "FC", "FD"].includes(b.pt)) continue;
    if (b.dynStart || b.ptkStart) continue;
    const bStart = ll(b.path[0]);
    if (distance(bStart, aFix) > 0.05) continue;
    const ap = a.path, bp = b.path;
    const t1 = bearing(ll(ap[ap.length - 2]), ll(ap[ap.length - 1]));
    const t2 = bearing(ll(bp[0]), ll(bp[1]));
    const lenA = polyLength(ap), lenB = polyLength(bp);
    const maxD = Math.min(lenA * (a.entryTurn ? 0.45 : 0.9), lenB * 0.45);
    const t = flyByTurn(aFix, t1, t2, r, maxD);
    if (!t) continue;
    a.exitTurn = t;
    b.entryTurn = t;
  }
  // The flown paths: each leg from the bisector of its entry turn to the bisector of its exit turn.
  for (const l of legs) {
    let pts = l.path;
    if (pts.length >= 2) {
      const cum = cumulative(pts);
      const total = cum[cum.length - 1];
      const s0 = l.entryTurn ? l.entryTurn.d : 0;
      const s1 = l.exitTurn ? total - l.exitTurn.d : total;
      let body = slice(pts, cum, s0, Math.max(s0, s1));
      if (l.entryTurn) {
        const arc = l.entryTurn.arc, ac = cumulative(arc);
        body = [...slice(arc, ac, l.entryTurn.mid, ac[ac.length - 1]), ...body.slice(1)];
      }
      if (l.exitTurn) {
        const arc = l.exitTurn.arc, ac = cumulative(arc);
        body = [...body, ...slice(arc, ac, 0, l.exitTurn.mid).slice(1)];
      }
      pts = body;
    }
    l.flown = pts;
    l.cum = cumulative(pts);
  }
}
