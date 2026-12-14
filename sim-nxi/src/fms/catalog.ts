// The flight plan catalog: 99 stored plans kept in the browser's localStorage. Plans are stored by
// identifiers (with positions to pick among duplicates) and procedure names, and rebuilt from the
// database when loaded. Altitude constraints are not stored (as on the unit).
import type { Sys } from "../sys/contracts";
import type { Airport, Facility } from "../nav/navdb";
import { facilityId } from "../nav/navdb";
import { FlightPlan, FplLeg, ProcBlock, buildApproach, buildArrival, buildDeparture, legFromFacility } from "./plan";

const KEY = "nxi.fms.catalog.v1";
export const SLOTS = 99;

interface WptRec { id: string; lat: number; lon: number; aw?: string; gid?: number; locked?: boolean }
interface ProcRec { apt: string; id: string; runway: string | null; trans: string | null }
export interface PlanRec {
  comment: string | null;
  origin: WptRec | null;
  originRunway: string | null;
  dep: ProcRec | null;
  enroute: WptRec[];
  arr: ProcRec | null;
  app: ProcRec | null;
  dest: WptRec | null;
  destRunway: string | null;
}

export function load(): (PlanRec | null)[] {
  try {
    const raw = localStorage.getItem(KEY);
    const a = raw ? JSON.parse(raw) : [];
    const out: (PlanRec | null)[] = [];
    for (let i = 0; i < SLOTS; i++) out.push(a[i] ?? null);
    return out;
  } catch {
    return new Array(SLOTS).fill(null);
  }
}
export function save(slots: (PlanRec | null)[]) {
  try {
    localStorage.setItem(KEY, JSON.stringify(slots));
  } catch {
    /* storage full or blocked: the catalog lasts the session */
  }
}

function wpt(l: FplLeg | null): WptRec | null {
  if (!l || !l.fac) return null;
  return { id: facilityId(l.fac), lat: l.fac.lat, lon: l.fac.lon };
}
function proc(b: ProcBlock | null): ProcRec | null {
  if (!b) return null;
  return { apt: b.airport.ident, id: b.procId, runway: b.runway, trans: b.transition };
}
export function toRec(p: FlightPlan): PlanRec {
  return {
    comment: p.comment,
    origin: wpt(p.origin),
    originRunway: p.originRunway,
    dep: proc(p.departure),
    enroute: p.enroute.filter((l) => l.fac && !l.atk).map((l) => ({ ...wpt(l)!, aw: l.airway?.name, gid: l.airway?.gid, ...(l.locked ? { locked: true } : {}) })),
    arr: proc(p.arrival),
    app: proc(p.approach),
    dest: wpt(p.destination),
    destRunway: p.destRunway,
  };
}

function fac(sys: Sys, r: WptRec | null): Facility | null {
  if (!r) return null;
  return sys.db.findOne(r.id, { lat: r.lat, lon: r.lon }) ?? null;
}
export function fromRec(sys: Sys, r: PlanRec): FlightPlan {
  const p = new FlightPlan();
  const mv = (f: Facility) => sys.sim.magVar(f.lat, f.lon);
  p.comment = r.comment;
  const o = fac(sys, r.origin);
  if (o) p.origin = Object.assign(legFromFacility(o, "origin", mv(o)), { pt: "IF" });
  p.originRunway = r.originRunway;
  for (const w of r.enroute) {
    const f = fac(sys, w);
    // A waypoint the database no longer has (or an import could not match) stays in the plan, locked.
    if (!f) {
      const lk = legFromFacility({ kind: "user", id: w.id, lat: w.lat, lon: w.lon } as Facility, "enroute", sys.sim.magVar(w.lat, w.lon));
      lk.locked = true;
      p.enroute.push(lk);
      continue;
    }
    const l = legFromFacility(f, "enroute", mv(f));
    if (w.aw && w.gid !== undefined) {
      l.airway = { gid: w.gid, name: w.aw, collapsed: false };
      p.airwayGid = Math.max(p.airwayGid, w.gid + 1);
    }
    p.enroute.push(l);
  }
  const d = fac(sys, r.dest);
  if (d) p.destination = legFromFacility(d, "destination", mv(d));
  p.destRunway = r.destRunway;
  const apt = (id: string) => sys.db.airport(id) as Airport | undefined;
  if (r.dep) {
    const a = apt(r.dep.apt);
    const sid = a?.sids?.find((x) => x.id === r.dep!.id);
    if (a && sid) p.departure = buildDeparture(sys.db, a, sid, r.dep.runway, r.dep.trans);
  }
  if (r.arr) {
    const a = apt(r.arr.apt);
    const star = a?.stars?.find((x) => x.id === r.arr!.id);
    if (a && star) p.arrival = buildArrival(sys.db, a, star, r.arr.trans, r.arr.runway);
  }
  if (r.app) {
    const a = apt(r.app.apt);
    const ap = a?.approaches?.find((x) => x.ident === r.app!.id);
    if (a && ap) p.approach = buildApproach(sys.db, a, ap, r.app.trans);
  }
  return p;
}

export function recName(r: PlanRec | null): string {
  if (!r) return "______ / ______";
  if (r.comment) return r.comment;
  const o = r.dep?.apt ?? r.origin?.id ?? r.enroute[0]?.id ?? "______";
  const d = r.app?.apt ?? r.arr?.apt ?? r.dest?.id ?? r.enroute[r.enroute.length - 1]?.id ?? "______";
  return `${o} / ${d}`;
}
