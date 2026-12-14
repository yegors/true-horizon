// The flight management system: the active flight plan, direct-to, OBS and SUSP, leg sequencing with turn
// anticipation, roll steering for the autopilot, the GPS flight phases and CDI scaling, the approach
// (activation, vectors to final, the missed approach, the GPS to LOC switch, the glidepath), VNAV, and
// the navigation messages.
import type { App } from "../app";
import type { FmsApi, FlightPlanView, GpsGuidance, GpsPhase, PlanLegView, Sys } from "../sys/contracts";
import type { Airport, Approach, Facility, Localizer } from "../nav/navdb";
import { facilityId } from "../nav/navdb";
import { LatLon, bearing, clamp, destination, distance, norm180, norm360, lerp, DEG } from "../nav/geo";
import { Pt, cumulative, curvatureAt, holdEntry, holdWithEntry, ll, polyLength, project, pt, racetrack, rayLine, turnBank, turnRadius, gcPoints } from "./geom";
import {
  FlightPlan, FplLeg, HoldSpec, ProcBlock, HEADING_LEGS, HOLD_LEGS, compile, legFromFacility, newLeg, serviceLevel, isLocApproach, isRnav, approachVpa,
} from "./plan";
import { Vnav } from "./vnav";
import { tempCompensated } from "../pfdx/alerter";

function emptyGuidance(): GpsGuidance {
  return {
    active: false, fromIdent: null, toIdent: null, to: null, dtk: 0, dis: 0, brg: 0, xtk: 0, toFrom: null, phase: "ENR",
    fullScaleNm: 2, obs: false, susp: false, directTo: false, rollSteering: 0, couplable: false, headingLeg: null,
    vnav: null, glidepath: null, approachActive: false, approachType: null, approachLocFrequency: null, approachVlocCourse: null,
    autoSlewToLoc: false, nextDtk: null, turnInSeconds: null, timeToTod: null, destination: null, destinationDis: 0, eteDest: 0,
  };
}

export interface DirectTo {
  ident: string;
  fix: LatLon;
  fac: Facility | null;
  leg: FplLeg; // the leg flown: a plan leg (in-plan) or a synthetic one (off-route)
  inPlan: boolean;
  start: LatLon;
  courseTrue: number | null;
  vnvAlt: number | null;
  vnvOffset: number;
  origPt?: string;
  approachActivation?: boolean; // the plan's activate approach (no D-> symbol)
}

// The system messages the FMS posts (PG Appendix A, word for word; [x] in the guide is a variable).
export const MSG = {
  // [EST] the guide prints "-[xxxx]": the brackets mark the variable, as in CHECK CRS's [LOC ID].
  arrival: (id: string) => `WPT ARRIVAL – Arriving at waypoint -${id}`,
  steep: "STEEP TURN – Steep turn ahead.",
  aprInactv: "APR INACTV – Approach is not active.",
  // PG p18 quotes it without a short title. [EST] posted as a system message.
  raimFaf: "RAIM not available from FAF to MAP",
  aprDwngrade: "APR DWNGRADE – Approach downgraded.",
  abortApr: "ABORT APR – Loss of GPS navigation. Abort approach.",
  slctFreq: "SLCT FREQ – Select appropriate frequency for approach.",
  slctNav: "SLCT NAV – Select NAV on CDI for approach.",
  checkCrs: (nav: string, id: string, crs: number) => `CHECK CRS – Database course for ${nav} / ${id} is ${String(Math.round(crs)).padStart(3, "0")}°.`,
  fplFull: "Flight plan is full. Remove unnecessary waypoints.",
  navLostSats: "GPS NAV LOST – Loss of GPS navigation. Insufficient satellites.",
  navLostPos: "GPS NAV LOST – Loss of GPS navigation. Position error.",
  navLostFail: "GPS NAV LOST – Loss of GPS navigation. GPS fail.",
  loi: "LOI – GPS integrity lost. Crosscheck with other NAVS.",
  lrgMagVar: "LRG MAG VAR – Verify all course angles.",
  nonWgs84: (id: string) => `NON WGS84 WPT – Do not use GPS for navigation to ${id}`,
  slctMag: "SLCT MAG – Select MAGNETIC NAV ANGLE display units.",
  slctNonMag: "SLCT NON-MAG – Select alternate NAV ANGLE display units.",
  fplTrunc: "FPL TRUNC – Flight plan has been truncated.",
  fplWptLock: "FPL WPT LOCK – Flight plan waypoint is locked.",
  lockedFpl: "LOCKED FPL – Cannot navigate locked flight plan.",
  ptkLeg: "PTK FAIL – Parallel track unavailable: invalid leg type.",
  ptkIaf: "PTK FAIL – Parallel track unavailable: past IAF.",
  ptkGeom: "PTK FAIL – Parallel track unavailable: bad geometry.",
};

// Parallel track: the offset and why it cannot be flown (the Parallel Track window's Status box).
export interface Ptk {
  dir: "L" | "R";
  nm: number;
}
export const PTK_STATUS = {
  approach: "Parallel Track Unavailable Approach Leg Active",
  geometry: "Parallel Track Unavailable Invalid Route Geometry",
  leg: "Parallel Track Unavailable Not Allowed for Active Leg",
};

export class Fms implements FmsApi {
  guidance: GpsGuidance = emptyGuidance();
  fpl = new FlightPlan();
  legs: FplLeg[] = [];
  version = 1;
  active: FplLeg | null = null;
  dto: DirectTo | null = null;
  obs = false;
  susp = false; // sequencing suspended (at the MAP, or in a hold)
  vtf = false;
  missedActive = false;
  vnav: Vnav;
  // Parallel track (null when off), and the original track it was offset from (for the map).
  ptk: Ptk | null = null;
  ptkOriginal: LatLon[] = [];
  // Temperature compensation of the loaded approach's altitudes (the temperature is the References
  // window's, refs.minimumsTempC: one temperature for the system).
  tempComp = false;
  // Guidance internals.
  private progress = 0; // NM along the active path
  private apts: Pt[] = [];
  private acum: number[] = [0];
  private seqS = 0;
  private holdCircuit = 0;
  private holdExit = false;
  private apVersion = -1;
  private compiledGs = 0;
  private lastXtkSide = 0;
  private dmeStartSide = 0;
  private radialStartSide = 0;
  private toFromFlipUntil = 0;
  private arrivalPosted = "";
  private slewLatched = false;
  private checkCrsLatched = false;
  private steepPosted = false;
  private aprInactvPosted = false;
  // RAIM is predicted unavailable for the final approach segment: the approach stays inactive.
  raimBlocked = false;
  private downgradeLatched = false;
  private lastLevel: string | null = null;
  private passedFafWithGp = false;
  private oceanicCheck = 0;
  private gpsLostLatched = false;
  lastPhase: GpsPhase = "ENR";
  // The hold leg whose circuit the progress is following (reset when a hold becomes active).
  private holdFollowed: FplLeg | null = null;
  private drSince = -1;
  private nearestAptNm = 0;
  private time = 0;
  // Status box annunciations.
  turnMsg: { text: string; until: number } | null = null;
  arrivalMsg = false;
  onChange: (() => void)[] = [];
  // Edits made on the PFD's Flight Plan window (the MFD page drops its own edit when they happen).
  pfdEdits = 0;

  constructor(public sys: Sys, public app: App) {
    this.vnav = new Vnav(this);
  }

  // A clean start (scenario change): the latches and the messages.
  reset() {
    this.obs = this.susp = this.vtf = this.missedActive = false;
    this.turnMsg = null;
    this.arrivalMsg = false;
    this.arrivalPosted = "";
    this.slewLatched = this.checkCrsLatched = this.steepPosted = this.aprInactvPosted = this.downgradeLatched = false;
    this.raimBlocked = false;
    this.lastLevel = null;
    this.passedFafWithGp = false;
    this.oceanicCheck = -100;
    this.gpsLostLatched = false;
    this.drSince = -1;
    this.ptk = null;
    this.tempComp = false;
    for (const id of ["fms-arrival", "fms-steep", "fms-aprinactv", "fms-raimfaf", "fms-dwngrade", "fms-slctfreq", "fms-slctnav", "fms-checkcrs", "vnv-unavail", "vnv-unable", "fpl-full", "fms-navlost", "fms-loi", "fms-abortapr", "fms-slctmag", "fms-slctnonmag", "fms-lrgmagvar", "fms-ptk"]) this.sys.alerts.clear(id);
    Object.assign(this.guidance, emptyGuidance());
  }

  // ---- Plan editing ------------------------------------------------------------------------------
  // Recomputes the legs and geometry after any change; keeps the active leg (by identity).
  changed(keepActive = true) {
    const gps = this.sys.sensors.gps;
    this.legs = this.fpl.legs();
    if (this.active && !this.legs.includes(this.active) && !(this.dto && !this.dto.inPlan && this.active === this.dto.leg)) {
      // The active leg's waypoint was removed: an off-route direct-to to it.
      const lost = this.active;
      this.active = null;
      if (keepActive && lost.fix) this.directToPoint(lost.ident, lost.fix, lost.fac, null);
    }
    if (this.dto?.inPlan && !this.legs.includes(this.dto.leg)) this.dto = null;
    this.recompile(gps.gs);
    this.version++;
    for (const f of this.onChange) f();
  }
  recompile(gs = this.sys.sensors.gps.gs) {
    this.compiledGs = Math.max(60, gs);
    this.applyPtk();
    const s = this.sys;
    const ctx = {
      gs: this.compiledGs,
      alt: s.sensors.air.alt,
      magVar: (p: LatLon) => s.sim.magVar(p.lat, p.lon),
      aircraft: s.sensors.gps.valid ? { lat: s.sensors.gps.lat, lon: s.sensors.gps.lon } : null,
    };
    compile(this.legs, ctx);
    if (this.dto && !this.dto.inPlan) compile([this.dto.leg], ctx);
    this.apVersion = -1;
  }

  // ---- Parallel track --------------------------------------------------------------------------------
  // The legs a parallel track covers: from the active leg while each is a track to a fix (TF, DF) outside
  // the approach with a leg after it, and the turns between them are 120 degrees or less.
  ptkRange(): { from: number; to: number; status: string | null; turnAt: number } {
    const ai = this.active ? this.legs.indexOf(this.active) : -1;
    const ok = (l: FplLeg) => (l.pt === "TF" || l.pt === "DF") && !!l.fix && !l.atk?.removed && (l.seg === "enroute" || l.seg === "departure" || l.seg === "arrival" || l.seg === "origin" || l.seg === "destination");
    if (ai < 0 || (this.dto && !this.dto.inPlan)) return { from: -1, to: -1, status: PTK_STATUS.leg, turnAt: -1 };
    const a = this.legs[ai];
    if (a.seg === "approach" || a.seg === "missed" || this.vtf) return { from: -1, to: -1, status: PTK_STATUS.approach, turnAt: -1 };
    if (!ok(a) || this.obs || !this.legs[ai + 1]) return { from: -1, to: -1, status: PTK_STATUS.leg, turnAt: -1 };
    let to = ai;
    let turnAt = -1;
    while (to + 1 < this.legs.length && ok(this.legs[to + 1])) {
      const p = this.legs[to - 1]?.fix ?? this.dto?.start ?? null, f = this.legs[to].fix!, n = this.legs[to + 1].fix!;
      if (p && Math.abs(norm180(bearing(f, n) - bearing(p, f))) > 120) {
        turnAt = to;
        break;
      }
      to++;
    }
    if (to === ai && turnAt === ai) return { from: -1, to: -1, status: PTK_STATUS.geometry, turnAt };
    return { from: ai, to, status: null, turnAt };
  }
  // Offsets the covered legs' fixes (ptkFix, the "-p" waypoints) and the active leg's start.
  private applyPtk() {
    for (const l of this.legs) {
      l.ptkFix = null;
      l.ptkStart = null;
    }
    this.ptkOriginal = [];
    const p = this.ptk;
    if (!p) return;
    const r = this.ptkRange();
    if (r.from < 0) return;
    const side = p.dir === "R" ? 90 : -90;
    const legs = this.legs;
    const a = legs[r.from];
    const start = a.dynStart ?? legs[r.from - 1]?.fix ?? null;
    if (!start || !a.fix) return;
    const t0 = bearing(start, a.fix);
    a.ptkStart = destination(start, t0 + side, p.nm);
    this.ptkOriginal.push(start);
    for (let i = r.from; i <= r.to; i++) {
      const l = legs[i];
      const prev = i === r.from ? start : legs[i - 1].fix!;
      const t1 = bearing(prev, l.fix!);
      const next = i < r.to ? legs[i + 1].fix : null;
      this.ptkOriginal.push(l.fix!);
      if (!next) {
        l.ptkFix = destination(l.fix!, t1 + side, p.nm);
        continue;
      }
      const t2 = bearing(l.fix!, next);
      const half = norm180(t2 - t1) / 2;
      l.ptkFix = destination(l.fix!, t1 + half + side, p.nm / Math.max(0.5, Math.cos(half * DEG)));
    }
  }
  activatePtk(p: Ptk | null) {
    this.ptk = p;
    this.sys.alerts.clear("fms-ptk");
    this.recompile();
    this.version++;
    this.apVersion = -1;
  }
  // The parallel track ends when the active leg leaves what it covers: with a message saying why.
  private checkPtk() {
    if (!this.ptk || !this.active) return;
    const r = this.ptkRange();
    if (r.from >= 0) return;
    const a = this.active;
    const msg = r.status === PTK_STATUS.approach ? MSG.ptkIaf : r.status === PTK_STATUS.geometry ? MSG.ptkGeom : MSG.ptkLeg;
    // Reaching the hold or the leg after the covered ones ends it quietly when the pilot asked for it.
    if (!(HOLD_LEGS.has(a.pt) && a.hold?.user)) this.sys.alerts.post("fms-ptk", msg, "message");
    this.ptk = null;
    this.recompile();
    this.version++;
  }

  // ---- Temperature compensation ------------------------------------------------------------------------
  // The compensated value of a loaded approach altitude (the ICAO cold-temperature correction from the
  // destination's elevation, as the minimums use), or null when compensation is off for it.
  compensated(l: FplLeg, ft: number): number | null {
    if (!this.tempComp) return null;
    const b = this.fpl.approach;
    if (!b || !b.legs.includes(l)) return null;
    const elev = b.airport.elev ?? 0;
    const v = tempCompensated(ft, elev, this.sys.refs.minimumsTempC);
    return v;
  }
  magVarAt(p: LatLon) {
    return this.sys.sim.magVar(p.lat, p.lon);
  }

  // The plan's waypoint count limit.
  canAdd(n = 1): boolean {
    if (this.fpl.count() + n > 100) {
      this.sys.alerts.post("fpl-full", MSG.fplFull, "message");
      return false;
    }
    return true;
  }

  insertEnroute(f: Facility, index: number) {
    if (!this.canAdd()) return null;
    const leg = legFromFacility(f, "enroute", this.magVarAt(f));
    this.fpl.enroute.splice(index, 0, leg);
    this.changed();
    // An empty plan's first waypoint becomes a direct-to... no: the G1000 activates the first leg once
    // there are two waypoints.
    this.autoActivate();
    return leg;
  }
  setOrigin(f: Facility | null, runway: string | null = null) {
    if (f) {
      const leg = legFromFacility(f, "origin", this.magVarAt(f));
      leg.pt = "IF";
      this.fpl.origin = leg;
    } else this.fpl.origin = null;
    this.fpl.originRunway = runway;
    this.changed();
    this.autoActivate();
  }
  setDestination(f: Facility | null, runway: string | null = null) {
    if (f) this.fpl.destination = legFromFacility(f, "destination", this.magVarAt(f));
    else this.fpl.destination = null;
    this.fpl.destRunway = runway;
    this.changed();
    this.autoActivate();
  }
  // Inserts into a procedure block before index (a user-modified procedure).
  insertInBlock(b: ProcBlock, f: Facility, index: number) {
    if (!this.canAdd()) return null;
    const leg = legFromFacility(f, b.legs[index]?.seg ?? (b.kind === "DP" ? "departure" : b.kind === "STAR" ? "arrival" : "approach"), this.magVarAt(f));
    leg.block = b;
    b.legs.splice(index, 0, leg);
    this.changed();
    return leg;
  }
  // With no leg active and two or more fixes, the first leg becomes active.
  autoActivate() {
    if (this.active || this.dto) return;
    const legs = this.legs.filter((l) => l.fix);
    if (legs.length < 2) return;
    // The leg after the first fix, whatever its type: a departure's first leg (a heading or an
    // intercept leg off the runway) is the active one on the ground, not the first fix after it.
    const next = this.legs[this.legs.indexOf(legs[0]) + 1];
    this.activateLeg(next && !HOLD_LEGS.has(next.pt) ? next : this.legs[this.legs.indexOf(legs[1])], false);
  }
  removeLeg(leg: FplLeg): boolean {
    if (leg.roles.includes("FAF") || leg.roles.includes("MAP")) return false;
    const where = this.fpl.locate(leg);
    if (!where) return false;
    if (where.owner === "origin") this.fpl.origin = null;
    else if (where.owner === "destination") this.fpl.destination = null;
    else where.list.splice(where.index, 1);
    this.changed();
    return true;
  }
  removeAirway(gid: number) {
    const legs = this.fpl.enroute.filter((l) => l.airway?.gid === gid);
    // The exit fix stays as a plain waypoint (as the G1000 removes the airway's legs).
    this.fpl.enroute = this.fpl.enroute.filter((l) => !(l.airway?.gid === gid));
    void legs;
    this.changed();
  }
  removeBlock(kind: "DP" | "STAR" | "APR") {
    if (kind === "DP") this.fpl.departure = null;
    if (kind === "STAR") this.fpl.arrival = null;
    if (kind === "APR") {
      this.fpl.approach = null;
      this.vtf = false;
      this.missedActive = false;
    }
    this.changed();
  }
  deletePlan() {
    this.fpl = new FlightPlan();
    this.active = null;
    if (this.dto?.inPlan) this.dto = null;
    this.obs = this.susp = this.vtf = this.missedActive = false;
    this.changed(false);
  }
  replacePlan(p: FlightPlan) {
    this.fpl = p;
    this.active = null;
    if (this.dto?.inPlan) this.dto = null;
    this.obs = this.susp = this.vtf = this.missedActive = false;
    this.changed(false);
    // Activation: the first leg (or the leg nearest the aircraft when airborne).
    const air = this.sys.sim.get("OnGround") < 0.5;
    if (air) this.resumeClosest();
    else this.autoActivate();
  }
  invertPlan() {
    const p = this.fpl;
    const legs = p.legs().filter((l) => l.fix && l.fac);
    const np = new FlightPlan();
    const facs = legs.map((l) => l.fac!).reverse();
    if (!facs.length) return;
    const first = facs[0], last = facs[facs.length - 1];
    if (first.kind === "airport") np.origin = Object.assign(legFromFacility(first, "origin", this.magVarAt(first)), { pt: "IF" });
    else np.enroute.push(legFromFacility(first, "enroute", this.magVarAt(first)));
    for (const f of facs.slice(1, -1)) {
      if (np.enroute.length && np.enroute[np.enroute.length - 1].fac === f) continue;
      np.enroute.push(legFromFacility(f, "enroute", this.magVarAt(f)));
    }
    if (facs.length > 1) {
      if (last.kind === "airport") np.destination = legFromFacility(last, "destination", this.magVarAt(last));
      else np.enroute.push(legFromFacility(last, "enroute", this.magVarAt(last)));
    }
    this.replacePlan(np);
  }

  loadDeparture(b: ProcBlock) {
    this.fpl.departure = b;
    if (!this.fpl.origin || this.fpl.origin.fac !== b.airport) this.fpl.origin = Object.assign(legFromFacility(b.airport, "origin", b.airport.var ?? 0), { pt: "IF" });
    this.fpl.originRunway = b.runway && b.runway !== "ALL" ? b.runway : this.fpl.originRunway;
    // On the ground, before the plan's first leg was flown: the departure's first leg becomes active. [EST]
    const firstEnroute = this.active && this.fpl.enroute[0] === this.active;
    const onGround = this.sys.sim.get("OnGround") > 0.5;
    if (onGround && !this.dto && (firstEnroute || this.active?.seg === "departure")) this.active = null;
    this.changed();
    if (!this.active && !this.dto) {
      // Activating a departure: its first leg.
      const first = this.legs.find((l) => l.seg === "departure" && l !== this.legs[0]) ?? this.legs[1];
      if (first) this.activateLeg(first, false);
    }
  }
  loadArrival(b: ProcBlock) {
    this.fpl.arrival = b;
    this.fpl.destination = null;
    this.changed();
    this.autoActivate();
  }
  loadApproach(b: ProcBlock, activate: boolean) {
    const p = this.fpl;
    // With no arrival and the destination already entered, the destination moves to the end of the enroute
    // segment (the G1000 keeps it as a waypoint there).
    if (!p.arrival && p.destination && p.destination.fac) {
      const d = p.destination;
      const leg = legFromFacility(d.fac!, "enroute", this.magVarAt(d.fac!));
      p.enroute.push(leg);
      if (this.active === d) this.active = leg;
      p.destination = null;
    }
    p.destRunway = b.runway;
    const wasActiveInOld = this.active && p.approach?.legs.includes(this.active);
    p.approach = b;
    this.vtf = false;
    this.missedActive = false;
    this.slewLatched = false;
    this.checkCrsLatched = false;
    this.downgradeLatched = false;
    if (wasActiveInOld) this.active = null;
    this.changed(false);
    this.autotuneApproach();
    if (activate) this.activateApproach();
    else this.autoActivate();
  }

  // ---- Activation ----------------------------------------------------------------------------------
  activateLeg(leg: FplLeg, fromPresent: boolean) {
    if (this.dto && this.dto.inPlan) this.restoreDtoLeg();
    this.dto = null;
    this.obs = false;
    this.susp = false;
    for (const l of this.legs) l.dynStart = null;
    if (fromPresent && this.sys.sensors.gps.valid) leg.dynStart = { lat: this.sys.sensors.gps.lat, lon: this.sys.sensors.gps.lon };
    this.active = leg;
    this.missedActive = leg.seg === "missed";
    if (leg.seg !== "approach" && leg.seg !== "missed") this.vtf = false;
    this.recompile();
    this.version++;
    this.onActivated(leg);
  }
  private onActivated(leg: FplLeg) {
    this.progress = 0;
    this.holdCircuit = 0;
    this.holdExit = false;
    this.apVersion = -1;
    this.steepPosted = false;
    this.arrivalMsg = false;
    const gps = this.sys.sensors.gps;
    if (leg.pt === "DF" && gps.valid && !leg.dynStart) {
      leg.dynStart = { lat: gps.lat, lon: gps.lon };
      this.recompile();
      this.version++;
    }
    const p = { lat: gps.lat, lon: gps.lon };
    if (leg.navaid && leg.dist !== undefined) this.dmeStartSide = Math.sign(distance(p, leg.navaid) - leg.dist);
    if (leg.navaid && leg.theta !== undefined) this.radialStartSide = Math.sign(norm180(bearing(leg.navaid, p) - norm360(leg.theta + leg.varDeg)));
    this.lastXtkSide = 0;
    this.vnav.onLegChange();
  }
  activateApproach() {
    const b = this.fpl.approach;
    if (!b) return;
    const first = b.legs.find((l) => l.fix) ?? b.legs[0];
    if (!first) return;
    this.vtf = false;
    this.missedActive = false;
    this.directToLeg(first, null, true);
    this.autotuneApproach();
  }
  activateVtf() {
    const b = this.fpl.approach;
    if (!b) return;
    const faf = b.legs.find((l) => l.roles.includes("FAF"));
    if (!faf || !faf.fix) return;
    const gps = this.sys.sensors.gps;
    const crs = this.finalCourseTrue(b) ?? bearing(gps, faf.fix);
    const back = Math.max(10, distance(gps, faf.fix) + 2);
    this.activateLeg(faf, false);
    faf.dynStart = destination(faf.fix, crs + 180, back);
    this.vtf = true;
    this.recompile();
    this.version++;
    this.onActivated(faf);
    this.autotuneApproach();
    // ILS/LOC: the CDI goes to the localizer at once.
    if (b.approach && isLocApproach(b.approach)) this.slewToLoc(true);
  }
  activateMissed() {
    const b = this.fpl.approach;
    if (!b) return;
    const first = b.legs.find((l) => l.seg === "missed");
    if (!first) return;
    this.susp = false;
    // Fixless first legs (a climb on the runway heading) start where the aircraft is.
    this.activateLeg(first, !first.fix || first.pt === "DF");
    this.missedActive = true;
  }
  finalCourseTrue(b: ProcBlock): number | null {
    const faf = b.legs.findIndex((l) => l.roles.includes("FAF"));
    const map = b.legs.findIndex((l) => l.roles.includes("MAP"));
    if (faf >= 0 && map > faf && b.legs[faf].fix && b.legs[map].fix) return bearing(b.legs[faf].fix!, b.legs[map].fix!);
    const loc = this.approachLoc(b);
    if (loc) return loc.course_true ?? norm360((loc.course_mag ?? 0) + (b.airport.var ?? 0));
    return null;
  }

  // ---- Direct-to -----------------------------------------------------------------------------------
  directTo(target: Facility, course?: number) {
    const id = facilityId(target);
    const leg = this.findPlanLeg(id, target);
    if (leg) this.directToLeg(leg, course ?? null, false);
    else this.directToPoint(id, { lat: target.lat, lon: target.lon }, target, course ?? null);
  }
  findPlanLeg(id: string, near?: LatLon | null): FplLeg | null {
    const start = this.active ? Math.max(0, this.legs.indexOf(this.active) - 1) : 0;
    const order = [...this.legs.slice(start), ...this.legs.slice(0, start)];
    return order.find((l) => l.ident === id && l.fix && !HOLD_LEGS.has(l.pt) && (!near || distance(l.fix, near) < 1)) ?? null;
  }
  directToLeg(leg: FplLeg, courseMag: number | null, approachActivation: boolean, vnvAlt: number | null = null, vnvOffset = 0) {
    if (!leg.fix) return;
    this.ptk = null; // a direct-to ends a parallel track
    const gps = this.sys.sensors.gps;
    const here = { lat: gps.lat, lon: gps.lon };
    if (this.dto?.inPlan) this.restoreDtoLeg();
    for (const l of this.legs) l.dynStart = null;
    const courseTrue = courseMag !== null ? norm360(courseMag + this.magVarAt(leg.fix)) : null;
    const start = courseTrue !== null ? destination(leg.fix, courseTrue + 180, Math.max(1, distance(here, leg.fix))) : here;
    const origPt = leg.pt;
    if (!["TF", "IF", "DF", "CF"].includes(leg.pt)) leg.pt = "DF";
    if (leg.pt === "IF" || leg.pt === "CF") leg.pt = "DF";
    leg.dynStart = start;
    // VNV altitudes before the direct-to waypoint are removed.
    const idx = this.legs.indexOf(leg);
    for (let i = 0; i < idx; i++) {
      this.legs[i].userAlt = null;
      if (this.legs[i].seg !== "approach") this.legs[i].designated = false;
    }
    if (vnvAlt !== null) leg.userAlt = vnvAlt;
    this.dto = { ident: leg.ident, fix: leg.fix, fac: leg.fac, leg, inPlan: true, start, courseTrue, vnvAlt, vnvOffset, origPt, approachActivation };
    this.active = leg;
    this.obs = false;
    this.susp = false;
    this.missedActive = leg.seg === "missed";
    this.recompile();
    this.version++;
    this.onActivated(leg);
  }
  directToPoint(ident: string, fix: LatLon, fac: Facility | null, courseMag: number | null, vnvAlt: number | null = null, vnvOffset = 0, hold?: HoldSpec) {
    this.ptk = null;
    const gps = this.sys.sensors.gps;
    const here = { lat: gps.lat, lon: gps.lon };
    if (this.dto?.inPlan) this.restoreDtoLeg();
    for (const l of this.legs) l.dynStart = null;
    const courseTrue = courseMag !== null ? norm360(courseMag + this.magVarAt(fix)) : null;
    const start = courseTrue !== null ? destination(fix, courseTrue + 180, Math.max(1, distance(here, fix))) : here;
    const leg = newLeg({ pt: "DF", ident, fix, fac, seg: "enroute", varDeg: this.magVarAt(fix), dynStart: start });
    if (vnvAlt !== null) leg.userAlt = vnvAlt;
    this.dto = { ident, fix, fac, leg, inPlan: false, start, courseTrue, vnvAlt, vnvOffset };
    // The hold's entry follows from the course flown to the fix.
    if (hold) (this.dto as any).holdLeg = newLeg({ pt: hold.kind, ident: "HOLD", fix, fac, seg: "enroute", varDeg: this.magVarAt(fix), hold: { ...hold, entryTrk: hold.entryTrk ?? bearing(start, fix) }, courseMag: hold.inboundMag, turn: hold.turn });
    this.active = leg;
    this.obs = this.susp = false;
    this.missedActive = false;
    this.recompile();
    this.version++;
    this.onActivated(leg);
  }
  private restoreDtoLeg() {
    const d = this.dto;
    if (!d || !d.inPlan) return;
    d.leg.dynStart = null;
    if (d.origPt) d.leg.pt = d.origPt;
  }
  cancelDirectTo() {
    if (!this.dto) return;
    const wasIn = this.dto.inPlan;
    this.restoreDtoLeg();
    this.dto = null;
    this.active = null;
    this.recompile();
    this.version++;
    if (this.legs.length) this.resumeClosest();
    void wasIn;
  }
  // Activates the plan leg nearest the aircraft.
  resumeClosest() {
    const gps = this.sys.sensors.gps;
    const p = { lat: gps.lat, lon: gps.lon };
    let best: FplLeg | null = null, bestD = Infinity;
    for (let i = 1; i < this.legs.length; i++) {
      const l = this.legs[i];
      if (!l.fix || l.flown.length < 2 || HOLD_LEGS.has(l.pt)) continue;
      const pr = project(l.flown, l.cum, p, 0, l.cum[l.cum.length - 1]);
      if (pr.dist < bestD) {
        bestD = pr.dist;
        best = l;
      }
    }
    if (best) this.activateLeg(best, false);
    else this.autoActivate();
  }

  toggleObs() {
    if (this.susp) {
      // SUSP: at the MAP it goes on to the missed approach; in a hold it leaves at the fix.
      if (this.active && HOLD_LEGS.has(this.active.pt)) {
        this.holdExit = true;
        this.susp = false;
        return;
      }
      this.susp = false;
      const i = this.active ? this.legs.indexOf(this.active) : -1;
      const next = this.legs[i + 1];
      if (next && next.seg === "missed") this.activateMissed();
      return;
    }
    if (!this.active) return;
    this.obs = !this.obs;
    const r = this.sys.refs;
    if (this.obs) {
      r.gpsObsCourse = Math.round(this.guidance.dtk) || 360;
    } else if (this.active.fix) {
      // Back to sequencing on the course that was set.
      this.active.obsCourse = norm360(r.gpsObsCourse + this.magVarAt(this.active.fix));
      this.active.dynStart = destination(this.active.fix, this.active.obsCourse + 180, Math.max(1, distance(this.sys.sensors.gps, this.active.fix)));
      this.recompile();
      this.version++;
      this.apVersion = -1;
    }
  }

  // Holds -----------------------------------------------------------------------------------------
  insertHold(after: FplLeg, h: HoldSpec) {
    const where = this.fpl.locate(after);
    if (!where || !after.fix) return;
    const leg = newLeg({ pt: h.kind, ident: "HOLD", fix: after.fix, fac: after.fac, seg: after.seg, varDeg: this.magVarAt(after.fix), hold: { ...h, user: true }, courseMag: h.inboundMag, turn: h.turn });
    leg.block = after.block;
    if (where.owner === "origin" || where.owner === "destination") {
      this.fpl.enroute.push(leg);
    } else where.list.splice(where.index + 1, 0, leg);
    this.changed();
  }
  holdAtPresentPosition(h: HoldSpec) {
    const gps = this.sys.sensors.gps;
    const fix = { lat: gps.lat, lon: gps.lon };
    // Entered from the track the aircraft is on now.
    this.directToPoint("P.POS", fix, null, null, null, 0, { ...h, entryTrk: gps.track });
    // Fly the hold at once from here.
    const hl = (this.dto as any).holdLeg as FplLeg;
    this.dto!.leg = hl;
    this.active = hl;
    this.recompile();
    this.version++;
    this.onActivated(hl);
  }

  // ---- LOC approaches ------------------------------------------------------------------------------
  approachLoc(b: ProcBlock | null = this.fpl.approach): Localizer | null {
    if (!b?.approach || !isLocApproach(b.approach)) return null;
    const a = b.approach;
    const nav = a.final.map((l) => l.navaid).find((n) => n && /^I/.test(n));
    const db = this.sys.db;
    return (a.runway ? db.localizer(b.airport.ident, a.runway) ?? null : null) ?? (nav ? db.ils.find((l) => l.id === nav && l.airport === b.airport.ident) ?? null : null);
  }
  autotuneApproach() {
    const loc = this.approachLoc();
    if (!loc) return;
    const s = this.sys;
    const r = s.radios;
    const f = loc.freq;
    const same = (a: number) => Math.abs(a - f) < 0.001;
    if (s.cdi.source === "GPS") {
      const n = r.nav[0];
      if (same(n.active)) return;
      if (same(n.standby)) r.swapNav(0);
      else {
        n.standby = n.active;
        n.active = f;
      }
      s.refs.selectedCourse[0] = Math.round(loc.course_mag ?? norm360((loc.course_true ?? 0) - (loc.var ?? 0))) || 360;
    } else {
      const i = s.cdi.source === "NAV1" ? 0 : 1;
      if (!same(r.nav[i].active)) r.nav[i].standby = f;
    }
  }
  private slewToLoc(force: boolean) {
    const loc = this.approachLoc();
    if (!loc) return;
    const s = this.sys;
    const i = Math.abs(s.radios.nav[0].active - loc.freq) < 0.001 ? 0 : Math.abs(s.radios.nav[1].active - loc.freq) < 0.001 ? 1 : -1;
    if (i < 0 && !force) return;
    const k = i < 0 ? 0 : i;
    s.cdi.set(k === 0 ? "NAV1" : "NAV2");
    s.refs.selectedCourse[k] = Math.round(loc.course_mag ?? norm360((loc.course_true ?? 0) - (loc.var ?? 0))) || 360;
    this.slewLatched = true;
  }

  // ---- The view for the map and the PFD -------------------------------------------------------------
  private viewCache: FlightPlanView | null = null;
  private viewVersion = -1;
  plan(): FlightPlanView {
    return this.planView();
  }
  planView(): FlightPlanView {
    if (this.viewCache && this.viewVersion === this.version) return this.viewCache;
    const legs = this.legs;
    const ai = this.active ? legs.indexOf(this.active) : -1;
    const view: PlanLegView[] = legs.map((l) => ({
      // Parallel track waypoints carry "-p"; an along-track offset is labelled with its offset ("+5").
      ident: l.atk ? `${l.atk.nm > 0 ? "+" : ""}${l.atk.nm}` : l.ident + (l.ptkFix ? "-p" : ""),
      lat: (l.ptkFix ?? l.fix) ? (l.ptkFix ?? l.fix)!.lat : l.end ? l.end.lat : null,
      lon: (l.ptkFix ?? l.fix) ? (l.ptkFix ?? l.fix)!.lon : l.end ? l.end.lon : null,
      kind: l.pt,
      label: HEADING_LEGS.has(l.pt) ? `hdg ${String(Math.round(l.courseMag ?? 0)).padStart(3, "0")}°` : undefined,
      dtk: l.dtkMag,
      dis: l.legDist,
      cumDis: null,
      altitude: this.vnav.altView(l),
      procedure: l.block ? l.block.header : l.airway ? `Airway – ${l.airway.name}` : null,
      isMissed: l.seg === "missed",
      isFaf: l.roles.includes("FAF"),
      isMap: l.roles.includes("MAP"),
      isHold: HOLD_LEGS.has(l.pt),
      flyover: l.flyover,
      path: l.flown.length >= 2 ? l.flown.map((p) => [p[0], p[1]] as [number, number]) : undefined,
    }));
    let cum = this.guidance.active ? this.guidance.dis : 0;
    if (ai >= 0) {
      view[ai].cumDis = cum;
      for (let i = ai + 1; i < legs.length; i++) {
        cum += legs[i].legDist ?? 0;
        view[i].cumDis = cum;
      }
    }
    const offRoute = this.dto && !this.dto.inPlan ? this.dto : null;
    this.viewCache = {
      name: this.fpl.name(),
      legs: view,
      activeIndex: ai,
      fromIndex: ai > 0 && !this.dto ? ai - 1 : -1,
      approachLoaded: this.fpl.approach ? this.fpl.approach.header.replace(/^Approach – /, "") : null,
      directTo: offRoute ? { ident: offRoute.ident, lat: offRoute.fix.lat, lon: offRoute.fix.lon, fromLat: offRoute.start.lat, fromLon: offRoute.start.lon } : null,
      missedActive: this.missedActive,
      version: this.version,
    };
    (this.viewCache as any).dtoPath = offRoute ? offRoute.leg.flown : null;
    (this.viewCache as any).vtf = this.vtf;
    (this.viewCache as any).ptkOriginal = this.ptk ? this.ptkOriginal.map((p) => [p.lat, p.lon]) : null;
    this.viewVersion = this.version;
    return this.viewCache;
  }

  // ---- Guidance --------------------------------------------------------------------------------------
  private buildActivePath() {
    const l = this.active!;
    let pts: Pt[];
    if (HOLD_LEGS.has(l.pt) && l.hold) {
      pts = this.holdCircuit === 0 ? l.flown : ((l as any).circuit as Pt[]) ?? l.flown;
      if (this.holdCircuit === 0 && pts.length < 2) pts = (l as any).circuit ?? pts;
    } else pts = l.flown;
    // Course legs end by altitude, distance or intercept: the line runs on beyond its estimate.
    if (["CA", "FA", "CI", "CD", "CR", "FM", "FD"].includes(l.pt) && pts.length >= 2) {
      const a = ll(pts[pts.length - 2]), b = ll(pts[pts.length - 1]);
      pts = [...pts, pt(destination(b, bearing(a, b), 40))];
    }
    this.seqS = polyLength(pts);
    // Look ahead onto the next leg, for the turn and the curvature feed-forward.
    const next = this.nextLeg();
    if (next && next.flown.length >= 2 && !HOLD_LEGS.has(l.pt) && l.exitTurn) pts = [...pts, ...next.flown.slice(1)];
    this.apts = pts;
    this.acum = cumulative(pts);
    this.apVersion = this.version;
  }
  nextLeg(): FplLeg | null {
    if (!this.active) return null;
    if (this.dto && !this.dto.inPlan) return null;
    const i = this.legs.indexOf(this.active);
    return i >= 0 ? this.legs[i + 1] ?? null : null;
  }
  prevLeg(): FplLeg | null {
    if (!this.active || this.dto) return null;
    const i = this.legs.indexOf(this.active);
    return i > 0 ? this.legs[i - 1] : null;
  }

  update(dt: number) {
    this.time += dt;
    const s = this.sys;
    const g = this.guidance;
    const gps = s.sensors.gps;
    this.gpsMessages();
    // Dead reckoning is flown only en route and oceanic; elsewhere the GPS position is simply lost.
    const drOk = gps.dr && (this.lastPhase === "ENR" || this.lastPhase === "OCN");
    s.ext.fmsDrNav = drOk; // the PFD shows DR (and amber GPS data) only while it is flown
    const posValid = gps.valid || drOk;
    // Turn radii follow the ground speed.
    if (this.legs.length && Math.abs(Math.max(60, gps.gs) - this.compiledGs) > 10) {
      this.recompile(gps.gs);
      this.version++;
    }
    if (!this.active || !posValid) {
      this.raimBlocked = false;
      this.raimMessages();
      Object.assign(g, emptyGuidance());
      // With the position lost on a plan, the phase stays the one it was in (TERM stays TERM); with
      // no plan, en route or oceanic from the distance to the nearest airport.
      g.phase = this.active && !posValid ? this.lastPhase : this.phaseOnly();
      g.fullScaleNm = this.cdiScale(g.phase, null);
      g.destination = this.fpl.destAirport();
      this.vnav.update(dt);
      return;
    }
    this.checkPtk();
    const l = this.active;
    if (this.apVersion !== this.version) {
      this.buildActivePath();
      if (!HOLD_LEGS.has(l.pt)) {
        const pr = project(this.apts, this.acum, gps, -Infinity, this.seqS);
        this.progress = pr.s;
        this.holdFollowed = null;
      } else if (this.holdFollowed !== l) {
        // Into a hold: followed from its fix (the start of the entry).
        this.holdFollowed = l;
        this.progress = project(this.apts, this.acum, gps, -Infinity, 1).s;
      }
    }
    const here = { lat: gps.lat, lon: gps.lon };
    const gsKt = Math.max(gps.gs, 1);
    const headingLeg = HEADING_LEGS.has(l.pt);
    // A hold's racetrack runs back alongside itself: a wide search window would let the projection hop
    // between the inbound and outbound sides (the steering then flips ±25° and the aircraft orbits), so
    // a hold is followed along its own circuit from where it was, a little at a time.
    const isHold = HOLD_LEGS.has(l.pt);
    let pr = isHold ? project(this.apts, this.acum, here, this.progress - 0.3, this.progress + 1.2) : project(this.apts, this.acum, here, this.progress - 1.5, this.progress + 4);
    if (!isHold && pr.dist > 3) pr = project(this.apts, this.acum, here);
    this.progress = Math.max(this.progress - (isHold ? 0.1 : 0.5), pr.s);

    // ---- OBS: a course through the active waypoint.
    let dtkTrue: number, xtk: number, toFrom: "TO" | "FROM" | null;
    const fix = l.ptkFix ?? l.fix ?? l.end;
    const magVar = gps.magVar;
    if (this.obs && fix) {
      const crs = norm360(s.refs.gpsObsCourse + magVar);
      const a = destination(fix, crs + 180, 50), b = destination(fix, crs, 50);
      const op = project([pt(a), pt(fix), pt(b)], cumulative([pt(a), pt(fix), pt(b)]), here);
      dtkTrue = crs;
      xtk = op.xtk;
      toFrom = op.s < 50 ? "TO" : "FROM";
    } else {
      dtkTrue = pr.trk;
      xtk = pr.xtk;
      toFrom = pr.s < this.seqS - 0.01 ? "TO" : "FROM";
      if (headingLeg) xtk = 0;
    }

    // ---- Sequencing.
    // A hold keeps circling while suspended (SUSP only stops it sequencing out of the hold).
    if (!this.obs && (!this.susp || HOLD_LEGS.has(l.pt))) this.checkSequence(l, pr, here);
    if (this.active !== l) {
      // Sequenced this frame: the TO/FROM flag flips for a moment at the bisector.
      this.toFromFlipUntil = this.time + 1.2;
      this.update(0);
      return;
    }
    if (this.time < this.toFromFlipUntil) toFrom = "FROM";

    // At the MAP: sequencing suspends, the HSI shows SUSP and the course carries on.
    if (l.roles.includes("MAP") && !this.missedActive && pr.s >= this.seqS - 0.01 && !this.susp && this.legs[this.legs.indexOf(l) + 1]?.seg === "missed") {
      this.susp = true;
    }
    if (this.susp && l.roles.includes("MAP")) toFrom = "FROM";

    // ---- Outputs.
    const next = this.nextLeg();
    const disNm = fix ? distance(here, fix) : Math.max(0, this.seqS - pr.s);
    const brgTrue = fix ? bearing(here, fix) : dtkTrue;
    // In the turn onto the next leg the course pointer already shows the next DTK.
    let dtkMag = norm360(dtkTrue - magVar);
    const exitStart = this.seqS - (l.exitTurn ? l.exitTurn.mid : 0);
    if (!this.obs && l.exitTurn && next && pr.s >= exitStart && next.dtkMag !== null) dtkMag = next.dtkMag;
    else if (!this.obs && l.entryTurn && pr.s < l.entryTurn.mid && l.dtkMag !== null) dtkMag = l.dtkMag;
    if (headingLeg) dtkMag = l.courseMag ?? dtkMag;
    if (this.obs) dtkMag = s.refs.gpsObsCourse;

    g.active = true;
    const prev = this.prevLeg();
    g.fromIdent = this.dto ? null : prev ? prev.ident + (prev.ptkFix ? "-p" : "") : null;
    g.toIdent = l.ident + (l.ptkFix ? "-p" : "");
    g.to = fix ? { lat: fix.lat, lon: fix.lon } : null;
    g.dtk = dtkMag;
    g.dis = disNm;
    g.brg = norm360(brgTrue - magVar);
    g.xtk = xtk;
    g.toFrom = toFrom;
    g.obs = this.obs;
    g.susp = this.susp;
    g.directTo = !!this.dto && !this.dto.approachActivation;
    g.headingLeg = headingLeg ? l.courseMag ?? null : null;

    // ---- Roll steering.
    g.rollSteering = this.rollSteering(l, pr, gsKt, xtk);
    g.couplable = !(this.vtf && this.fpl.approach?.approach && isLocApproach(this.fpl.approach.approach));

    // ---- Turn anticipation messages.
    g.nextDtk = null;
    g.turnInSeconds = null;
    this.turnMsg = null;
    if (next && !this.obs && !this.susp && !HOLD_LEGS.has(l.pt)) {
      const turnStart = l.exitTurn ? this.seqS - l.exitTurn.mid : this.seqS;
      const toTurn = l.fix ? (turnStart - pr.s) : Infinity;
      let nd = HEADING_LEGS.has(next.pt) ? next.courseMag ?? null : next.dtkMag;
      // Into a hold: the first course of its entry (outbound; a teardrop's 30° off it). [EST]
      if (HOLD_LEGS.has(next.pt) && next.hold) {
        const out = norm360(next.hold.inboundMag + 180);
        const e = (next as any).entry as string | undefined;
        nd = e === "TEARDROP" ? norm360(out + (next.hold.turn === "R" ? -30 : 30)) : out;
      }
      if (nd !== null && isFinite(toTurn)) {
        const secs = (toTurn / gsKt) * 3600;
        g.nextDtk = nd;
        if (secs <= 10.5 && secs > -2) {
          g.turnInSeconds = Math.max(0, secs);
          const delta = norm180(nd - dtkMag);
          const n = Math.min(10, Math.max(0, Math.ceil(secs - 0.05)));
          const when = n <= 0 ? "now" : `in ${n} second${n === 1 ? "" : "s"}`;
          const val = `${String(Math.round(norm360(nd)) || 360).padStart(3, "0")}°`;
          let text: string;
          if (HEADING_LEGS.has(next.pt)) text = `Next HDG ${val} ${when}`;
          else if (Math.abs(delta) >= 45) text = `Turn ${delta > 0 ? "right" : "left"} to ${val} ${when}`; // [EST] which form
          else text = `Next DTK ${val} ${when}`;
          if (Math.abs(delta) >= 3 || HEADING_LEGS.has(next.pt)) this.turnMsg = { text, until: this.time + 0.5 };
        }
        // A turn that needs a steep bank: 15 s ahead.
        if (l.exitTurn && !this.steepPosted && secs < 15 && secs > 0) {
          const needBank = Math.atan((gsKt * 1.68781) ** 2 / (32.174 * l.exitTurn.r * 6076.115)) / DEG;
          if (needBank > 30) {
            s.alerts.post("fms-steep", MSG.steep, "message");
            this.steepPosted = true;
          }
        }
      }
    }

    // ---- Phase and CDI scale.
    this.raimBlocked = false;
    const phase = this.phase(l, here);
    this.lastPhase = phase.phase;
    g.phase = phase.phase;
    g.fullScaleNm = phase.scale;

    // ---- Approach.
    this.approachGuidance(here, gsKt);
    this.raimMessages();

    // ---- Destination.
    const dest = this.fpl.destAirport();
    g.destination = dest;
    g.destinationDis = this.distanceToDestination(disNm);
    g.eteDest = (g.destinationDis / gsKt) * 3600;
    this.arrivalAlert(g.destinationDis, gsKt);

    // ---- VNAV.
    this.vnav.update(dt);
    g.vnav = this.vnav.guidance;
    g.timeToTod = this.vnav.guidance?.todInSeconds ?? null;
  }

  // GPS integrity and navigation loss, and the navigation-angle reminders.
  private gpsMessages() {
    const s = this.sys;
    const gps = s.sensors.gps;
    const lost = !gps.valid && !gps.acquiring && s.power.avionics;
    if (lost && !this.gpsLostLatched) {
      this.gpsLostLatched = true;
      this.drSince = this.time;
      // Why the solution went: the instructor's cause when given, else too few satellites. [EST]
      const why = (s.sensors.fail as any).gpsCause as string | undefined;
      s.alerts.post("fms-loi", MSG.loi, "message");
      s.alerts.post("fms-navlost", why === "fail" ? MSG.navLostFail : why === "position" ? MSG.navLostPos : MSG.navLostSats, "message");
      // On an active approach: abort it.
      const a = this.active;
      if (a && this.fpl.approach && (a.seg === "approach" || this.vtf)) s.alerts.post("fms-abortapr", MSG.abortApr, "message");
    }
    if (!lost && this.gpsLostLatched) {
      this.gpsLostLatched = false;
      this.drSince = -1;
      for (const id of ["fms-loi", "fms-navlost", "fms-abortapr"]) s.alerts.clear(id);
    }
    // Magnetic variation is unreliable near the poles: course angles off, true reference wanted. [EST] 73 N.
    const polar = Math.abs(gps.lat) > 73;
    if (polar && gps.valid) s.alerts.post("fms-lrgmagvar", MSG.lrgMagVar, "message");
    else s.alerts.clear("fms-lrgmagvar");
    const units = s.settings.sys.units.navAngle;
    if (polar && units === "MAGNETIC") s.alerts.post("fms-slctnonmag", MSG.slctNonMag, "message");
    else s.alerts.clear("fms-slctnonmag");
    // An approach is flown on magnetic courses: TRUE selected while one is active asks for MAGNETIC.
    const onApproach = !!this.active && !!this.fpl.approach && (this.active.seg === "approach" || this.vtf);
    if (onApproach && units === "TRUE" && !polar) s.alerts.post("fms-slctmag", MSG.slctMag, "message");
    else s.alerts.clear("fms-slctmag");
  }
  // Seconds in dead reckoning (the CDI is removed after 20 minutes), -1 when not.
  drSeconds(): number {
    return this.drSince < 0 ? -1 : this.time - this.drSince;
  }

  private rollSteering(l: FplLeg, pr: { s: number; xtk: number; trk: number }, gsKt: number, xtk: number): number {
    const s = this.sys;
    const gps = s.sensors.gps;
    const track = gps.gs > 30 ? gps.track : norm360(s.sensors.att.heading + gps.magVar);
    if (HEADING_LEGS.has(l.pt)) {
      const want = norm360((l.courseMag ?? 0) + gps.magVar);
      let err = norm180(want - norm360(s.sensors.att.heading + gps.magVar));
      if (l.turn && Math.abs(err) > 20) err = l.turn === "R" ? norm360(err) : -norm360(-err);
      return clamp(err * 1.2, -25, 25);
    }
    const v = gsKt;
    let desired = pr.trk;
    if (this.obs && l.fix) desired = norm360(s.refs.gpsObsCourse + gps.magVar);
    const lk = Math.max(0.5, (v / 120) * 0.9);
    const corr = clamp((-Math.atan2(xtk, lk) / DEG) * 1.0, -45, 45);
    desired = norm360(desired + corr);
    const err = norm180(desired - track);
    // Feed-forward of the path's curvature, a little ahead for the roll-in.
    const kappa = this.obs ? 0 : curvatureAt(this.apts, this.acum, pr.s + (v / 3600) * 4, 0.4);
    const ff = Math.atan(((v * 1.68781) ** 2 * kappa) / (32.174 * 6076.115)) / DEG;
    return clamp(err * 1.4 + ff, -25, 25);
  }

  private checkSequence(l: FplLeg, pr: { s: number; xtk: number; trk: number }, here: LatLon) {
    const s = this.sys;
    const alt = s.sensors.air.alt;
    const next = this.nextLeg();
    const seq = () => this.sequence();
    switch (l.pt) {
      case "CA":
      case "VA":
      case "FA":
        if (l.dbAlt ? alt >= l.dbAlt.ft - 30 : pr.s >= this.seqS) seq();
        return;
      case "VM":
      case "FM":
        return; // manual termination
      case "VI":
      case "CI": {
        if (!next || !next.fix) return;
        const nc = next.courseMag !== undefined ? norm360(next.courseMag + next.varDeg) : next.path.length >= 2 ? bearing(ll(next.path[0]), ll(next.path[1])) : null;
        if (nc === null) return;
        const gps = s.sensors.gps;
        // Already on the next course (a heading nearly parallel to it never meets it): sequence there. [EST]
        const offCourse = Math.abs(Math.sin((norm180(bearing(next.fix, here) - nc)) * DEG) * distance(here, next.fix));
        if (offCourse < 0.15) {
          seq();
          return;
        }
        const ip = rayLine(here, gps.track, next.fix, nc, 30);
        if (!ip) return;
        const ang = Math.abs(norm180(gps.track - nc));
        const lead = turnRadius(Math.max(gps.gs, 80), 20) * Math.tan((Math.min(ang, 120) * DEG) / 2);
        if (distance(here, ip) <= lead + 0.05) seq();
        return;
      }
      case "VD":
      case "CD":
      case "FD":
        if (l.navaid && l.dist !== undefined) {
          const side = Math.sign(distance(here, l.navaid) - l.dist);
          if (side !== this.dmeStartSide || side === 0) seq();
        } else if (pr.s >= this.seqS) seq();
        return;
      case "VR":
      case "CR":
        if (l.navaid && l.theta !== undefined) {
          const side = Math.sign(norm180(bearing(l.navaid, here) - norm360(l.theta + l.varDeg)));
          if (side !== this.radialStartSide) seq();
        } else if (pr.s >= this.seqS) seq();
        return;
      case "HM":
      case "HA":
      case "HF": {
        const total = this.seqS;
        // Entered the hold: SUSP on the HSI until the pilot exits it (manual termination).
        if (l.pt === "HM" && pr.s > 0.3 && !this.holdExit) this.susp = true;
        if (pr.s >= total - 0.02) {
          const exit = l.pt === "HF" || (l.pt === "HA" && l.dbAlt && alt >= l.dbAlt.ft - 50) || this.holdExit;
          if (exit) {
            this.susp = false;
            seq();
          } else {
            this.holdCircuit++;
            this.apts = (l as any).circuit ?? this.apts;
            this.acum = cumulative(this.apts);
            this.seqS = this.acum[this.acum.length - 1];
            this.progress = 0;
          }
        }
        return;
      }
    }
    // Path legs: at the bisector of the turn (the end of the flown path), and only near the leg: an
    // aircraft far off the course passing abeam the waypoint does not sequence it (it would run on
    // through the plan, into a hold-in-lieu miles from its fix). [EST] the distance: twice the CDI's
    // full scale, at least 2 NM.
    const near = Math.abs(pr.xtk) <= Math.max(2, 2 * (this.guidance.fullScaleNm || 1));
    if (l.flown.length < 2) {
      // A single point (the first fix): passes when abeam.
      if (l.fix && next) seq();
      return;
    }
    if (pr.s >= this.seqS - 0.005 && near) seq();
  }

  private sequence() {
    const l = this.active!;
    if (this.dto && !this.dto.inPlan) {
      const hold = (this.dto as any).holdLeg as FplLeg | undefined;
      if (hold && l !== hold) {
        this.dto.leg = hold;
        this.active = hold;
        this.recompile();
        this.version++;
        this.onActivated(hold);
      }
      // An off-route direct-to stays on its waypoint (FROM) after passing it.
      return;
    }
    const i = this.legs.indexOf(l);
    const next = this.legs[i + 1];
    if (!next) return; // the last waypoint: stays active, FROM
    if (l.roles.includes("MAP") && next.seg === "missed" && !this.missedActive) {
      this.susp = true;
      return;
    }
    if (this.dto?.inPlan) {
      this.dto = null;
    }
    // Legs after a fixless leg start from the aircraft.
    const fromHere = !l.fix && !next.dynStart && (next.pt === "DF" || next.pt === "TF" || next.pt === "IF");
    if (fromHere || next.pt === "DF") {
      next.dynStart = { lat: this.sys.sensors.gps.lat, lon: this.sys.sensors.gps.lon };
    }
    l.dynStart = l.dynStart ?? null;
    this.active = next;
    if (next.seg === "missed") this.missedActive = true;
    this.recompile();
    this.version++;
    this.onActivated(next);
  }

  // ---- Phase and CDI scale ---------------------------------------------------------------------------
  private phaseOnly(): GpsPhase {
    return this.nearestAptNm > 200 ? "OCN" : "ENR";
  }
  approachLevel(): string | null {
    const b = this.fpl.approach;
    if (!b?.approach) return null;
    return serviceLevel(b.approach, this.sys.sensors.gps.sbas);
  }
  // Distance flown along the plan to the FAF (NM, negative past it), when an approach is active.
  private toFaf(here: LatLon): number | null {
    const b = this.fpl.approach;
    if (!b || !this.active) return null;
    const fi = this.legs.findIndex((l) => l.roles.includes("FAF"));
    if (fi < 0) return null;
    const ai = this.legs.indexOf(this.active);
    if (ai > fi) return -1;
    let d = this.active.fix ? distance(here, this.active.fix) : 0;
    for (let i = ai + 1; i <= fi; i++) d += this.legs[i].legDist ?? 0;
    return d;
  }
  private phase(l: FplLeg, here: LatLon): { phase: GpsPhase; scale: number } {
    const s = this.sys;
    // Oceanic check: every 10 s, the nearest airport.
    if (this.time - this.oceanicCheck > 10) {
      this.oceanicCheck = this.time;
      const n = s.db.nearest(s.db.aptIndex, here, 1, 400);
      this.nearestAptNm = n.length ? n[0].dist : 999;
    }
    const sel = s.settings.sys.gpsCdi;
    const selNm = sel === "AUTO" ? null : parseFloat(sel);
    const b = this.fpl.approach;
    const ai = this.legs.indexOf(l);
    // Missed approach.
    if (this.missedActive && l.seg === "missed") {
      const missed = this.legs.filter((x) => x.seg === "missed");
      const k = missed.indexOf(l);
      const okTypes = ["CA", "CD", "CF", "CI", "CR", "DF", "FA", "FC", "FD", "FM", "IF", "TF"];
      let mapr = true;
      for (let i = 0; i < k; i++) if (!["CA", "FA"].includes(missed[i].pt)) mapr = false;
      if (!okTypes.includes(l.pt)) mapr = false;
      if (mapr) return { phase: "MAPR", scale: 0.3 };
      return { phase: "TERM", scale: 1.0 };
    }
    // Approach.
    const appActive = b && (l.seg === "approach" || this.vtf);
    if (appActive && b?.approach) {
      const toFaf = this.toFaf(here);
      const level = isRnav(b.approach) ? this.approachLevel() : null;
      const faf = this.legs.find((x) => x.roles.includes("FAF"));
      const map = this.legs.find((x) => x.roles.includes("MAP"));
      let aligned = true;
      if (faf && l === faf && faf.fix) {
        const fc = this.finalCourseTrue(b);
        const trk = s.sensors.gps.track;
        if (fc !== null && (Math.abs(norm180(trk - fc)) > 45 || Math.abs(norm180(bearing(here, faf.fix) - fc)) > 45)) aligned = false;
      }
      // Without SBAS the receiver checks RAIM for the final segment as the approach would become
      // active (2 NM before the FAF); predicted unavailable, the approach is not activated (PG p18).
      const gpsFinal = toFaf !== null && toFaf <= 2 && aligned && (level || !isLocApproach(b.approach));
      if (gpsFinal && this.raimFinalUnavailable()) this.raimBlocked = true;
      else if (gpsFinal) {
        const ph = (level ?? "LNAV") as GpsPhase;
        // Angular scale after the FAF, from 1.0 at 2 NM before it.
        const thr = map?.fix ?? null;
        const dThr = thr ? distance(here, thr) : 0;
        const ang = this.angularScale(b.approach, dThr);
        if (toFaf > 0) {
          const atFaf = faf?.fix && thr ? this.angularScale(b.approach, distance(faf.fix, thr)) : 0.3;
          return { phase: ph, scale: lerp(atFaf, 1.0, clamp(toFaf / 2, 0, 1)) };
        }
        return { phase: ph, scale: ang };
      }
    }
    // Departure.
    const dep = this.fpl.originAirport();
    const dest = this.fpl.destAirport();
    if (l.seg === "departure" && this.fpl.departure) {
      const depLegs = this.fpl.departure.legs;
      const k = depLegs.indexOf(l);
      const okTypes = ["CA", "CD", "CF", "CI", "CR", "DF", "FA", "FC", "FD", "FM", "IF", "TF"];
      let dprt = true;
      for (let i = 1; i < k; i++) if (!["CA", "FA"].includes(depLegs[i].pt)) dprt = false;
      if (!okTypes.includes(l.pt)) dprt = false;
      const rw = depLegs[0];
      if (rw && rw.fix && l.fix && /^RW/.test(rw.ident) && dprt) {
        const rwyCrs = norm360((this.fpl.departure.airport.runways.find((r) => "RW" + r.id === rw.ident)?.bearing_mag ?? 0) + rw.varDeg);
        if (l.path.length >= 2 && Math.abs(norm180(bearing(ll(l.path[0]), ll(l.path[1])) - rwyCrs)) > 30 && k > 1) dprt = false;
      }
      if (dprt) return this.withSel({ phase: "DPRT", scale: 0.3 }, selNm);
    }
    let scale = 2.0;
    let phase: GpsPhase = this.nearestAptNm > 200 && !b ? "OCN" : "ENR";
    if (phase === "OCN") scale = 4.0;
    const depDist = dep ? distance(here, dep) : Infinity;
    const destDist = dest ? this.guidance.destinationDis || distance(here, dest) : Infinity;
    const inDeparture = l.seg === "departure" || l.seg === "origin";
    if (dep && depDist < 31 && (inDeparture || depDist < 30)) {
      if (depDist <= 30) {
        phase = "TERM";
        scale = 1.0;
      } else {
        phase = "ENR";
        scale = lerp(1.0, 2.0, depDist - 30);
      }
    }
    const inArrival = l.seg === "arrival" || l.seg === "approach";
    if (dest && (destDist < 31 || inArrival)) {
      if (destDist <= 30 || inArrival) {
        phase = "TERM";
        scale = 1.0;
      } else {
        phase = "TERM";
        scale = Math.min(scale, lerp(1.0, 2.0, destDist - 30));
      }
    }
    return this.withSel({ phase, scale }, selNm);
  }
  private withSel(p: { phase: GpsPhase; scale: number }, selNm: number | null) {
    if (selNm !== null && selNm < p.scale) return { phase: p.phase, scale: selNm };
    return p;
  }
  // The angular course width: full scale at the threshold (350 ft) widening toward the FAF, capped at
  // 0.3 NM (LNAV) or the database width (SBAS).
  private angularScale(a: Approach, dThrNm: number): number {
    const ft = (x: number) => x / 6076.115;
    if (a.sbas?.width_m) {
      const w = a.sbas.width_m / 0.3048;
      const garp = ft(11000); // [EST] threshold to the GARP: runway length plus 305 m
      return clamp(ft(w) * ((dThrNm + garp) / garp), ft(w), 0.3);
    }
    return clamp(ft(350) + dThrNm * Math.tan(2.0 * DEG), ft(350), 0.3); // [EST] splay
  }
  cdiScale(phase: GpsPhase, _l: FplLeg | null): number {
    switch (phase) {
      case "DPRT": case "MAPR": return 0.3;
      case "TERM": return 1.0;
      case "OCN": return 4.0;
      default: return 2.0;
    }
  }

  // ---- Approach: annunciations, glidepath, LOC ---------------------------------------------------------
  private approachGuidance(here: LatLon, gsKt: number) {
    const s = this.sys;
    const g = this.guidance;
    const b = this.fpl.approach;
    g.approachActive = false;
    g.approachType = null;
    g.approachLocFrequency = null;
    g.approachVlocCourse = null;
    g.autoSlewToLoc = false;
    g.glidepath = null;
    if (!b?.approach) {
      s.alerts.clear("fms-aprinactv");
      return;
    }
    const a = b.approach;
    const l = this.active!;
    const active = l.seg === "approach" || this.vtf || l.seg === "missed";
    g.approachActive = active && l.seg !== "missed" && !this.raimBlocked;
    const level = this.approachLevel();
    g.approachType = isRnav(a) ? `RNAV ${level}` : a.type.replace(/ \(.*\)/, "");
    // Loaded but not active, nearing the destination: remind.
    if (!active && this.guidance.destinationDis > 0 && this.guidance.destinationDis < 10 && !this.aprInactvPosted) {
      s.alerts.post("fms-aprinactv", MSG.aprInactv, "message");
      this.aprInactvPosted = true;
    }
    if (active && !this.raimBlocked) {
      s.alerts.clear("fms-aprinactv");
      this.aprInactvPosted = false;
    }
    // ILS / LOC.
    const loc = this.approachLoc(b);
    if (loc) {
      g.approachLocFrequency = loc.freq;
      g.approachVlocCourse = loc.course_mag ?? norm360((loc.course_true ?? 0) - (loc.var ?? 0));
      const fafIdx = this.legs.findIndex((x) => x.roles.includes("FAF"));
      const faf = this.legs[fafIdx];
      // The localizer's frequency in a receiver that hears a localizer (two runways may share it).
      const tuned = s.nav.rx.findIndex((r, i) => r.isLoc && r.valid && Math.abs(s.radios.nav[i].active - loc.freq) < 0.001);
      const toward = faf?.fix ? Math.abs(norm180(bearing(here, faf.fix) - s.sensors.gps.track)) < 90 : false;
      const cond = active && faf && l === faf && faf.fix && distance(here, faf.fix) < 15 && toward && tuned >= 0 && Math.abs(g.xtk) < 1.2 * g.fullScaleNm;
      if (cond || (this.vtf && tuned >= 0)) {
        g.autoSlewToLoc = true;
        if (!this.slewLatched && s.cdi.source === "GPS") this.slewToLoc(false);
      }
      // Messages: the frequency not tuned, the CDI left on GPS, the course set wrong.
      if (active && faf && l === faf && faf.fix && distance(here, faf.fix) < 15) {
        const freqTuned = s.radios.nav.some((n) => Math.abs(n.active - loc.freq) < 0.001);
        if (!freqTuned) s.alerts.post("fms-slctfreq", MSG.slctFreq, "message");
        else s.alerts.clear("fms-slctfreq");
      }
      const past = fafIdx >= 0 && this.legs.indexOf(l) > fafIdx && l.seg === "approach";
      if (past && s.cdi.source === "GPS") s.alerts.post("fms-slctnav", MSG.slctNav, "message");
      else s.alerts.clear("fms-slctnav");
      if (s.cdi.source !== "GPS") {
        const i = s.cdi.source === "NAV1" ? 0 : 1;
        const rx = s.nav.rx[i];
        if (rx.isLoc && Math.abs(s.radios.nav[i].active - loc.freq) < 0.001 && Math.abs(norm180(s.refs.selectedCourse[i] - g.approachVlocCourse!)) > 10) {
          if (!this.checkCrsLatched) s.alerts.post("fms-checkcrs", MSG.checkCrs(`LOC${i + 1}`, loc.id, g.approachVlocCourse!), "message");
          this.checkCrsLatched = true;
        } else {
          this.checkCrsLatched = false;
          s.alerts.clear("fms-checkcrs");
        }
      }
      return;
    }
    // RNAV glidepath.
    if (!isRnav(a)) return;
    const fafIdx = this.legs.findIndex((x) => x.roles.includes("FAF"));
    const mapLeg = this.legs.find((x) => x.roles.includes("MAP"));
    const ai = this.legs.indexOf(l);
    const vertical = level === "LPV" || level === "LP+V" || level === "L/VNAV" || level === "LNAV+V";
    const pastFaf = fafIdx >= 0 && ai > fafIdx && l.seg === "approach";
    // Losing SBAS past the FAF: downgraded.
    if (this.lastLevel && this.lastLevel !== level && pastFaf && level === "LNAV" && !this.downgradeLatched) {
      s.alerts.post("fms-dwngrade", MSG.aprDwngrade, "message");
      this.downgradeLatched = true;
    }
    this.lastLevel = level;
    const rnavVert = (a.service?.LPV || a.service?.["LNAV/VNAV"] || a.service?.LP || approachVpa(a)) && active;
    if (!rnavVert || fafIdx < 0 || ai < fafIdx || !mapLeg?.fix || l.seg === "missed") {
      this.passedFafWithGp = false;
      return;
    }
    const gpa = a.sbas?.gpa ?? approachVpa(a) ?? 3;
    const rw = b.airport.runways.find((r) => "RW" + r.id === mapLeg.ident);
    const thrElev = rw?.elev ?? b.airport.elev ?? 0;
    const tch = a.sbas?.tch ?? rw?.tch ?? 50;
    const fc = this.finalCourseTrue(b) ?? bearing(here, mapLeg.fix);
    // Distance to the threshold along the final course.
    const dx = distance(here, mapLeg.fix) * Math.cos((norm180(bearing(here, mapLeg.fix) - fc)) * DEG);
    const dFt = Math.max(0, dx) * 6076.115;
    const pathAlt = thrElev + tch + dFt * Math.tan(gpa * DEG);
    const dev = s.sensors.air.alt - pathAlt;
    const lower = level === "LPV" ? 49 : 148;
    const fs = clamp(dFt * Math.tan(0.25 * gpa * DEG), lower, 492);
    if (vertical) {
      g.glidepath = { devFt: dev, dots: clamp((-dev / fs) * 2, -2.5, 2.5), valid: true, kind: "GP", angle: gpa };
      // PG p55: on an LNAV/VNAV approach past the FAF, the ±75 ft deviation limit lines (in dots).
      if (level === "L/VNAV" && pastFaf) g.glidepath.limitDots = (75 / fs) * 2;
      if (pastFaf) this.passedFafWithGp = true;
    } else if (this.passedFafWithGp) {
      // "NO GP": the diamond is replaced, the guidance flagged.
      g.glidepath = { devFt: dev, dots: 0, valid: false, kind: "GP", angle: gpa };
    }
    void gsKt;
  }

  // RAIM predicted unavailable from the FAF to the MAP: the instructor's satellite-geometry outage
  // (ext.raimFinalUnavailable), which matters only while SBAS gives no integrity.
  raimFinalUnavailable(): boolean {
    const gps = this.sys.sensors.gps;
    return !!this.sys.ext.raimFinalUnavailable && gps.valid && !gps.sbas;
  }
  // "Approach is not active" and "RAIM not available from FAF to MAP" while the approach is held
  // inactive, with the HSI's GPS LOI (Archer PG App. D); cleared once RAIM or SBAS is back or the
  // approach is no longer flown.
  private raimMessages() {
    const s = this.sys;
    s.ext.raimLoi = this.raimBlocked;
    if (this.raimBlocked) {
      s.alerts.post("fms-raimfaf", MSG.raimFaf, "message");
      s.alerts.post("fms-aprinactv", MSG.aprInactv, "message");
      this.aprInactvPosted = true;
    } else s.alerts.clear("fms-raimfaf");
  }

  private distanceToDestination(disToActive: number): number {
    const dest = this.fpl.destAirport();
    if (!dest || !this.active) return 0;
    if (this.dto && !this.dto.inPlan) return distance(this.sys.sensors.gps, dest);
    let d = disToActive;
    const ai = this.legs.indexOf(this.active);
    for (let i = ai + 1; i < this.legs.length; i++) {
      const l = this.legs[i];
      if (l.seg === "missed") break;
      d += l.legDist ?? 0;
    }
    return d;
  }

  private arrivalAlert(destDis: number, gsKt: number) {
    const s = this.sys;
    const aa = s.settings.sys.arrivalAlert;
    const dest = this.fpl.destAirport();
    const target = this.dto && !this.dto.inPlan ? this.dto.ident : dest ? dest.ident : null;
    const d = this.dto && !this.dto.inPlan ? this.guidance.dis : destDis;
    // No arrival alert while flying the missed approach.
    if (!target || !this.active || this.active.seg === "missed") {
      this.arrivalMsg = false;
      return;
    }
    const near = aa.on ? d <= aa.nm : (d / gsKt) * 3600 <= 10;
    this.arrivalMsg = near && d > 0.05;
    if (near && aa.on && this.arrivalPosted !== target) {
      s.alerts.post("fms-arrival", MSG.arrival(target), "message");
      this.arrivalPosted = target;
    }
    if (!near && d > aa.nm + 1) {
      if (this.arrivalPosted === target) s.alerts.clear("fms-arrival");
      this.arrivalPosted = "";
    }
  }


  // ---- State for nxi.state() -------------------------------------------------------------------------
  state() {
    const g = this.guidance;
    const ai = this.active ? this.legs.indexOf(this.active) : -1;
    return {
      fms: {
        plan: this.fpl.name(),
        legs: this.legs.map((l) => l.ident),
        activeIndex: ai,
        activeLeg: this.active ? `${this.active.pt} ${this.active.ident}` : null,
        directTo: this.dto ? this.dto.ident : null,
        obs: this.obs,
        susp: this.susp,
        vtf: this.vtf,
        missed: this.missedActive,
        phase: g.phase,
        fullScale: Math.round(g.fullScaleNm * 1000) / 1000,
        xtk: Math.round(g.xtk * 1000) / 1000,
        dtk: Math.round(g.dtk),
        dis: Math.round(g.dis * 100) / 100,
        roll: Math.round(g.rollSteering * 10) / 10,
        approach: this.fpl.approach?.header ?? null,
        level: this.approachLevel(),
        gp: g.glidepath ? { dev: Math.round(g.glidepath.devFt), dots: Math.round(g.glidepath.dots * 100) / 100, valid: g.glidepath.valid } : null,
        vnav: this.vnav.stateSummary(),
        status: this.statusLeft(performance.now()),
        statusRight: this.statusRight(),
        ptk: this.ptk ? `${this.ptk.dir}${this.ptk.nm}` : null,
        tempComp: this.tempComp,
        hold: this.active && HOLD_LEGS.has(this.active.pt) ? { entry: (this.active as any).entry ?? null, circuit: this.holdCircuit, exit: this.holdExit } : null,
        bank: Math.round(turnBank(Math.max(60, this.compiledGs)) * 10) / 10,
      },
    };
  }

  // ---- The PFD navigation status box ------------------------------------------------------------------
  statusLeft(now: number): { text: string; flash: boolean; kind: "msg" | "leg" } | null {
    void now;
    if (this.turnMsg) return { text: this.turnMsg.text, flash: true, kind: "msg" };
    // Arrival Alert on: "Arrival at waypoint" from the set distance; off: "Arriving at waypoint" about
    // ten seconds out (PG p38).
    if (this.arrivalMsg) return { text: this.sys.settings.sys.arrivalAlert.on ? "Arrival at waypoint" : "Arriving at waypoint", flash: false, kind: "msg" };
    return null;
  }
  statusRight(): string | null {
    const v = this.vnav.guidance;
    if (v && v.todInSeconds !== null && v.todInSeconds > 0 && v.todInSeconds <= 60) return "TOD within 1 minute";
    return null;
  }
}
