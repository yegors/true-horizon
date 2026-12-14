// Simulated ADS-B In traffic as the GTX 345R hands it to the displays: the aircraft around Puget
// Sound flying real-ish routes (KSEA arrivals and departures, pattern work at KBFI, KRNT and KPAE,
// VFR transits, floatplanes, helicopters, jets overhead), vehicles on the airport when we are on the
// ground, and now and then an intruder engineered to converge with us. Each target reports about
// once a second with jitter, some drop out for a while (coast, then removal), and the CSA logic
// (look-ahead, vertical and horizontal thresholds) marks traffic advisories and proximity traffic.
import type { App } from "../app";
import type { Sys, TrafficTarget } from "../sys/contracts";
import type { TerrainRunway } from "../sim/core";
import { bearing, destination, distance, norm180, norm360, DEG } from "../nav/geo";

export interface Tgt extends TrafficTarget {
  vehicle?: boolean; // a ground vehicle, not an aircraft
  noDir?: boolean; // no directional information (TIS-B track not valid)
  coasting?: boolean; // data older than 6 s
  kind?: string; // "airliner" "ga" "heli" "float" "jet" "pattern" "vehicle" "taxi" "conflict"
  tis?: boolean; // a TIS-A report: the TIS symbols, the track to the nearest 45 degrees
  noBearing?: boolean; // TIS could not tell its bearing: a text line, not a symbol
  rangeNm?: number; // its distance (non-bearing reports)
}

// ---- A seeded random source (the same scenario gives the same traffic) ---------------------------
function mulberry(seed: number) {
  let a = seed >>> 0;
  return () => {
    a = (a + 0x6d2b79f5) >>> 0;
    let t = a;
    t = Math.imul(t ^ (t >>> 15), t | 1);
    t ^= t + Math.imul(t ^ (t >>> 7), t | 61);
    return ((t ^ (t >>> 14)) >>> 0) / 4294967296;
  };
}

interface Pt {
  lat: number;
  lon: number;
  alt: number; // ft MSL
  spd: number; // kt
  ground?: boolean;
}

// One aircraft or vehicle's truth.
interface Body {
  id: string;
  callsign: string;
  kind: string;
  lat: number;
  lon: number;
  alt: number; // MSL
  track: number;
  gs: number;
  vs: number;
  onGround: boolean;
  vehicle: boolean;
  noDir: boolean;
  // The path: a list of points flown in order; loop when `loop`.
  path: Pt[];
  leg: number; // index of the point being flown to
  loop: boolean;
  done: boolean;
  // Straight-line mover (the conflict): velocity, ends after `until`.
  until?: number;
  // ADS-B reporting.
  nextReport: number;
  dropUntil: number;
  rep: { lat: number; lon: number; alt: number; track: number; gs: number; vs: number; t: number } | null;
  // CSA state.
  taUntil: number;
  taSince: number;
  announced: boolean;
}

const AIRLINES = ["ASA", "QXE", "DAL", "SWA", "UAL", "AAL", "SKW", "FDX", "UPS", "JBU", "ACA", "WJA", "HAL"];
const GA_REG = () => "N";

export type AltMode = "NORMAL" | "ABOVE" | "BELOW" | "UNREST";
export type AdsbMode = "AIRB" | "SURF" | "TEST" | "OFF" | "N/A" | "FAIL";

export class TrafficSim {
  bodies: Body[] = [];
  targets: Tgt[] = [];
  rnd = mulberry(1);
  t = 0;
  // What the pilot sets.
  displayOn = true; // the ADS-B softkey (traffic display)
  altMode: AltMode = "NORMAL";
  failed = false;
  // Test.
  testUntil = 0;
  testStartedAt = -1;
  // Whole feed loss (instructor): no reports until this time.
  feedLostUntil = 0;
  lastFeedAt = 0;
  // The newest TA.
  taSince = 0; // ms (performance.now) when the newest TA started
  taCount = 0;
  zoomTarget: { lat: number; lon: number } | null = null;
  zoomUntil = 0;
  lastVoice = "";
  nextConflictAt = 180;
  pendingConflict: number | null = null; // a conflict asked for before the GPS has a fix
  private spawnAt: Record<string, number> = {};
  private serial = 0;
  // TIS-A (GTX 335R, PG pp. 322-328): traffic uplinked from US terminal Mode S radars, a report
  // every radar sweep (about 5 s), within 7 NM and 3500 ft, at most 8 targets; Standby on the ground,
  // Operating in the air (or as the pilot selects); "Traffic" when the TA count rises, "TIS Not
  // Available" when the service is lost (unless TNA Mute).
  tis = false;
  tisSel: "AUTO" | "STBY" | "OPER" = "AUTO";
  tnaMute = false;
  tisForceNoBearing = false; // test hook: every report without bearing
  tisDataFailedUntil = 0; // instructor: a failure in the TIS data stream (DATA FAILED)
  private tisWasAvail = false;
  private tisSweepAt = 0;
  private tisTaCount = 0;

  constructor(public app: App) {}

  // TIS service: inside a TIS-capable radar's coverage [EST: Seattle and Portland ASR-9 sites, 55 NM,
  // below 12,500 ft]. There is none in Canada.
  tisAvailable(o = this.own()): boolean {
    if (!this.tis || !o.gpsValid) return false;
    const sites = [{ lat: 47.45, lon: -122.31 }, { lat: 45.59, lon: -122.6 }];
    return o.msl < 12500 && sites.some((x) => distance(x, o) < 55);
  }
  tisOperating(o = this.own()): boolean {
    return this.tisSel === "OPER" || (this.tisSel === "AUTO" && !o.onGround);
  }
  // The TIS mode box (top right of the Traffic Map).
  tisMode(): "OPERATING" | "STANDBY" | "UNIT FAILED" | "DATA FAILED" | "NO DATA" {
    if (this.failed) return "UNIT FAILED";
    if (this.t < this.feedLostUntil) return "NO DATA";
    if (this.t < this.tisDataFailedUntil) return "DATA FAILED";
    return this.tisOperating() ? "OPERATING" : "STANDBY";
  }
  get sys(): Sys {
    return this.app.sys;
  }

  reset(seed = 1) {
    this.bodies = [];
    this.targets = [];
    this.rnd = mulberry(seed);
    this.t = 0;
    this.spawnAt = {};
    this.testUntil = 0;
    this.feedLostUntil = 0;
    this.lastFeedAt = 0;
    this.taCount = 0;
    this.zoomTarget = null;
    this.nextConflictAt = 150 + this.rnd() * 120;
    this.populate();
  }

  // ---- Own ship -------------------------------------------------------------------------------
  own() {
    const s = this.sys;
    const g = s.sensors.gps;
    const sim = s.sim;
    const lat = g.valid ? g.lat : sim.get("Latitude");
    const lon = g.valid ? g.lon : sim.get("Longitude");
    const pressAlt = s.sensors.air.valid ? s.sensors.air.altPressure : sim.get("PressureAltFt");
    return {
      lat,
      lon,
      alt: pressAlt,
      msl: sim.get("AltitudeFt"),
      track: g.valid && g.gs > 3 ? g.track : sim.get("HeadingTrue"),
      heading: s.sensors.att.headingValid ? s.sensors.att.heading + g.magVar : sim.get("HeadingTrue"),
      gs: g.valid ? g.gs : sim.get("GroundSpeedKt"),
      vs: s.sensors.air.vs,
      onGround: sim.get("OnGround") > 0.5,
      agl: sim.get("HeightFt"),
      gpsValid: g.valid,
    };
  }
  // MSL to the pressure altitude a transponder reports.
  pressureAlt(msl: number) {
    const hpa = this.sys.sim.control("WSeaLevelHpa") || 1013.25;
    return msl + (1013.25 - hpa) * 27.3;
  }

  // ---- Airports and runways ---------------------------------------------------------------------
  airport(id: string) {
    return this.sys.db.airports.find((a) => a.ident === id);
  }
  // A runway's two ends (the landing threshold first) from the terrain region's runway list, by the
  // ident of the landing end; falls back to the navigation database.
  runway(apt: string, ident: string): { a: { lat: number; lon: number }; b: { lat: number; lon: number }; elev: number; hdg: number } | null {
    const ap = this.airport(apt);
    if (!ap) return null;
    for (const r of this.sys.sim.runwayList) {
      for (const e of [0, 1] as const) {
        if (r.ident[e] !== ident) continue;
        const a = { lat: r.lat[e], lon: r.lon[e] }, b = { lat: r.lat[1 - e], lon: r.lon[1 - e] };
        if (distance(a, ap) > 4) continue;
        return { a, b, elev: r.elevFt[e], hdg: bearing(a, b) };
      }
    }
    const rw = ap.runways.find((r) => r.id === ident);
    if (!rw || rw.lat === undefined || rw.lon === undefined) return null;
    const hdg = rw.bearing_true ?? norm360((rw.bearing_mag ?? 0) + (ap.var ?? 15));
    const a = { lat: rw.lat, lon: rw.lon };
    return { a, b: destination(a, hdg, (rw.length ?? 4000) / 6076), elev: rw.elev ?? ap.elev ?? 0, hdg };
  }
  windFrom() {
    return this.sys.sim.control("WWindFrom") || 180;
  }
  // The runway in use of a pair, by the wind.
  inUse(apt: string, a: string, b: string) {
    const ra = this.runway(apt, a), rb = this.runway(apt, b);
    if (!ra) return rb;
    if (!rb) return ra;
    const w = this.windFrom();
    return Math.abs(norm180(ra.hdg - w)) <= Math.abs(norm180(rb.hdg - w)) ? ra : rb;
  }

  // ---- Making bodies ----------------------------------------------------------------------------
  private body(kind: string, callsign: string, path: Pt[], loop = false, opts: Partial<Body> = {}): Body {
    const p0 = path[0];
    const b: Body = {
      id: `T${++this.serial}`,
      callsign,
      kind,
      lat: p0.lat,
      lon: p0.lon,
      alt: p0.alt,
      track: path.length > 1 ? bearing(p0, path[1]) : 0,
      gs: p0.spd,
      vs: 0,
      onGround: !!p0.ground,
      vehicle: false,
      noDir: false,
      path,
      leg: 1,
      loop,
      done: false,
      nextReport: this.t + this.rnd(),
      dropUntil: 0,
      rep: null,
      taUntil: 0,
      taSince: 0,
      announced: false,
      ...opts,
    };
    this.bodies.push(b);
    return b;
  }
  airlineCall() {
    const al = AIRLINES[Math.floor(this.rnd() * AIRLINES.length)];
    return al + String(100 + Math.floor(this.rnd() * 2800));
  }
  gaCall() {
    const letters = "ABCDEFGHJKLMNPRSTUVWXYZ";
    const n = String(100 + Math.floor(this.rnd() * 899));
    const suf = letters[Math.floor(this.rnd() * letters.length)] + (this.rnd() < 0.6 ? letters[Math.floor(this.rnd() * letters.length)] : "");
    return GA_REG() + n + suf;
  }

  // A rectangular left-hand pattern at 1000 ft AGL, looping with touch-and-goes. Phase 0-1 picks
  // where on the circuit it starts.
  private pattern(apt: string, a: string, b: string, phase: number, rightHand = false) {
    const rw = this.inUse(apt, a, b);
    if (!rw) return;
    const h = rw.hdg, side = rightHand ? 90 : -90;
    const tpa = rw.elev + 1000;
    const up = destination(rw.b, h, 0.6);
    const xw = destination(up, h + side, 0.9);
    const dwEnd = destination(destination(rw.a, h + 180, 1.0), h + side, 0.9);
    const base = destination(rw.a, h + 180, 1.0);
    const mid = destination(rw.a, h, distance(rw.a, rw.b) * 0.45);
    const pts: Pt[] = [
      { ...rw.a, alt: rw.elev + 5, spd: 65, ground: true },
      { ...mid, alt: rw.elev + 5, spd: 60, ground: true },
      { ...rw.b, alt: rw.elev + 350, spd: 75 },
      { ...up, alt: rw.elev + 650, spd: 80 },
      { ...xw, alt: tpa, spd: 90 },
      { ...destination(xw, h + 180, distance(rw.a, rw.b) * 0.5 + 0.6), alt: tpa, spd: 95 },
      { ...dwEnd, alt: tpa - 200, spd: 85 },
      { ...base, alt: rw.elev + 500, spd: 75 },
      { ...destination(rw.a, h + 180, 0.4), alt: rw.elev + 150, spd: 68 },
    ];
    const bd = this.body("pattern", this.gaCall(), pts, true);
    // Start part way round.
    const k = Math.floor(phase * pts.length) % pts.length;
    const from = pts[(k + pts.length - 1) % pts.length], to = pts[k];
    bd.lat = from.lat;
    bd.lon = from.lon;
    bd.alt = from.alt;
    bd.gs = from.spd;
    bd.onGround = !!from.ground;
    bd.leg = k;
    bd.track = bearing(from, to);
  }

  // KSEA: arrivals down a final for the runway in use, fed from three directions; departures out.
  private kseaFlow() {
    const south = Math.abs(norm180(this.windFrom() - 180)) < 100;
    const land = this.runway("KSEA", south ? "16C" : "34C") ?? this.runway("KSEA", south ? "16L" : "34R");
    const dep = this.runway("KSEA", south ? "16L" : "34R") ?? land;
    return { land, dep, south };
  }
  private spawnArrival() {
    const { land } = this.kseaFlow();
    if (!land) return;
    const h = land.hdg;
    const thr = land.a;
    const f12 = destination(thr, h + 180, 12);
    const f6 = destination(thr, h + 180, 6);
    // Feeder: from 40 NM out on one of three bearings around the final.
    const feeders = [-70, 0, 75];
    const off = feeders[Math.floor(this.rnd() * feeders.length)];
    const origin = destination(thr, h + 180 + off, 42);
    const mid = destination(thr, h + 180 + off * 0.55, 22);
    const path: Pt[] = [
      { ...origin, alt: 11000 + Math.round(this.rnd() * 3) * 1000, spd: 280 },
      { ...mid, alt: 7000, spd: 230 },
      { ...f12, alt: 4000, spd: 180 },
      { ...f6, alt: 2000, spd: 150 },
      { ...destination(thr, h + 180, 1.5), alt: land.elev + 480, spd: 140 },
      { ...thr, alt: land.elev + 50, spd: 135 },
      { ...destination(thr, h, 0.6), alt: land.elev + 2, spd: 60, ground: true },
    ];
    this.body("airliner", this.airlineCall(), path);
  }
  private spawnDeparture() {
    const { dep } = this.kseaFlow();
    if (!dep) return;
    const h = dep.hdg;
    const exits = [-60, -20, 25, 70, 180];
    const ex = exits[Math.floor(this.rnd() * exits.length)];
    const p1 = destination(dep.b, h, 4);
    const out = norm360(h + ex);
    const p2 = destination(p1, out, 10);
    const p3 = destination(p2, out, 40);
    const path: Pt[] = [
      { ...destination(dep.a, h, distance(dep.a, dep.b) * 0.55), alt: dep.elev + 2, spd: 150, ground: true },
      { ...dep.b, alt: dep.elev + 900, spd: 170 },
      { ...p1, alt: 3000, spd: 200 },
      { ...p2, alt: 8000, spd: 250 },
      { ...p3, alt: 17000 + Math.round(this.rnd() * 4) * 1000, spd: 300 },
    ];
    this.body("airliner", this.airlineCall(), path);
  }
  private spawnTransit() {
    const fields = ["KTIW", "KPWT", "KOLM", "KAWO", "S50", "KPLU", "KSHN", "0S9", "KFHR", "KBVS", "KPAE", "KRNT", "KBFI", "KHQM", "KCLS", "S43", "W10"];
    const pick = () => this.airport(fields[Math.floor(this.rnd() * fields.length)]);
    const a = pick(), b = pick();
    if (!a || !b || a === b || distance(a, b) < 15) return;
    const brgMag = norm360(bearing(a, b) - 15.5);
    // VFR hemispheric altitudes: east odd thousands + 500, west even + 500.
    const cruise = brgMag < 180 ? (this.rnd() < 0.5 ? 3500 : 5500) : this.rnd() < 0.5 ? 4500 : 6500;
    const d = distance(a, b);
    const top = destination(a, bearing(a, b), Math.min(d * 0.3, 8));
    const tod = destination(b, bearing(b, a), Math.min(d * 0.3, 8));
    const path: Pt[] = [
      { lat: a.lat, lon: a.lon, alt: (a.elev ?? 0) + 800, spd: 95 },
      { ...top, alt: cruise, spd: 120 },
      { ...tod, alt: cruise, spd: 125 },
      { lat: b.lat, lon: b.lon, alt: (b.elev ?? 0) + 1000, spd: 100 },
    ];
    const bd = this.body("ga", this.gaCall(), path);
    bd.noDir = this.rnd() < 0.12; // [EST] a TIS-B target without a valid track now and then
  }
  // GA somewhere near us, wherever we are, so there is always something to see.
  private spawnLocal() {
    const o = this.own();
    const brg = this.rnd() * 360;
    const start = destination(o, brg, 14 + this.rnd() * 10);
    const across = norm360(brg + 180 + (this.rnd() - 0.5) * 120);
    const end = destination(start, across, 45);
    const alt = Math.max(1500, Math.round((o.msl + (this.rnd() - 0.5) * 6000) / 500) * 500);
    this.body("ga", this.gaCall(), [
      { ...start, alt, spd: 105 + this.rnd() * 40 },
      { ...end, alt: alt + (this.rnd() < 0.3 ? (this.rnd() - 0.5) * 3000 : 0), spd: 115 },
    ]);
  }
  private spawnFloat() {
    const lakeUnion = { lat: 47.6285, lon: -122.3375 }, kenmore = { lat: 47.7548, lon: -122.2593 };
    const fridayHarbor = { lat: 48.5368, lon: -123.0122 }, roche = { lat: 48.6106, lon: -123.1557 }, renton = { lat: 47.4935, lon: -122.2135 };
    const routes = [
      [lakeUnion, { lat: 47.92, lon: -122.48 }, fridayHarbor],
      [fridayHarbor, { lat: 47.95, lon: -122.5 }, lakeUnion],
      [kenmore, { lat: 48.1, lon: -122.55 }, roche],
      [lakeUnion, { lat: 47.56, lon: -122.27 }, renton],
    ];
    const r = routes[Math.floor(this.rnd() * routes.length)];
    const path: Pt[] = r.map((p, i) => ({ ...p, alt: i === 0 || i === r.length - 1 ? 200 : 1500, spd: i === 0 ? 80 : 115 }));
    this.body("float", this.gaCall(), path);
  }
  private spawnHelis() {
    // A news helicopter orbiting downtown, and a medevac between hospitals.
    const dt = { lat: 47.6062, lon: -122.3321 };
    const orbit: Pt[] = [];
    for (let k = 0; k < 12; k++) orbit.push({ ...destination(dt, k * 30, 0.7), alt: 1300, spd: 60 });
    this.body("heli", "N" + (400 + Math.floor(this.rnd() * 500)) + "TV", orbit, true);
    const harborview = { lat: 47.6044, lon: -122.3238 }, tacoma = { lat: 47.2565, lon: -122.4547 }, everett = { lat: 47.9807, lon: -122.2002 };
    const to = this.rnd() < 0.5 ? tacoma : everett;
    this.body("heli", "LIFE" + (1 + Math.floor(this.rnd() * 9)), [
      { ...harborview, alt: 800, spd: 90 },
      { ...destination(harborview, bearing(harborview, to), 3), alt: 1500, spd: 125 },
      { ...to, alt: 1200, spd: 125 },
      { ...harborview, alt: 1500, spd: 125 },
    ], true);
  }
  private spawnJet() {
    const lanes = [
      [{ lat: 49.2, lon: -121.2 }, { lat: 45.3, lon: -123.6 }],
      [{ lat: 45.4, lon: -120.6 }, { lat: 48.9, lon: -124.6 }],
      [{ lat: 47.3, lon: -119.0 }, { lat: 47.8, lon: -126.0 }],
      [{ lat: 48.4, lon: -125.5 }, { lat: 46.4, lon: -118.8 }],
    ];
    const l = lanes[Math.floor(this.rnd() * lanes.length)];
    const [a, b] = this.rnd() < 0.5 ? l : [l[1], l[0]];
    const eastbound = norm360(bearing(a, b) - 15.5) < 180;
    const fl = (eastbound ? [310, 330, 350, 370] : [300, 320, 340, 360])[Math.floor(this.rnd() * 4)] * 100;
    this.body("jet", this.airlineCall(), [
      { ...a, alt: fl, spd: 440 + this.rnd() * 50 },
      { ...b, alt: fl, spd: 460 },
    ]);
  }
  // Vehicles and taxiing aircraft at the airport we are at.
  private spawnGround() {
    const o = this.own();
    let best: { r: TerrainRunway; d: number } | null = null;
    for (const r of this.sys.sim.runwayList) {
      const d = distance(o, { lat: (r.lat[0] + r.lat[1]) / 2, lon: (r.lon[0] + r.lon[1]) / 2 });
      if (!best || d < best.d) best = { r, d };
    }
    if (!best || best.d > 3) return;
    const r = best.r;
    const a = { lat: r.lat[0], lon: r.lon[0] }, b = { lat: r.lat[1], lon: r.lon[1] };
    const h = bearing(a, b), len = distance(a, b);
    const elev = r.elevFt[0];
    const side = this.rnd() < 0.5 ? 90 : -90;
    // A taxiway parallel to the runway, 600 ft off; vehicles 350 ft off on a service road. [EST]
    const twA = destination(a, h + side, 600 / 6076), twB = destination(b, h + side, 600 / 6076);
    this.body("taxi", this.gaCall(), [
      { ...destination(twA, h, len * 0.15), alt: elev, spd: 14, ground: true },
      { ...destination(twA, h, len * 0.85), alt: elev, spd: 14, ground: true },
    ], true);
    for (let k = 0; k < 2; k++) {
      const off = (k ? -1 : 1) * side;
      const va = destination(a, h + off, 380 / 6076), vb = destination(b, h + off, 380 / 6076);
      const f0 = 0.1 + this.rnd() * 0.3, f1 = 0.6 + this.rnd() * 0.3;
      const bd = this.body("vehicle", ["OPS", "FIRE", "TUG", "FUEL"][Math.floor(this.rnd() * 4)] + (k + 1), [
        { ...destination(va, h, len * f0), alt: elev, spd: 18, ground: true },
        { ...destination(vb, h + 180, len * (1 - f1)), alt: elev, spd: 18, ground: true },
      ], true);
      bd.vehicle = true;
      bd.noDir = k === 1; // [EST] one without directional information
    }
  }

  // An intruder set up to meet us: it aims at where we will be in `inS` seconds, a few hundred feet
  // from our altitude, from a random clock position.
  conflict(inS = 75) {
    const o = this.own();
    if (!o.gpsValid) return;
    const tgtPt = destination(o, o.track, (o.gs * inS) / 3600);
    const left = this.rnd() < 0.5;
    const cross = norm360(o.track + (left ? 1 : -1) * (60 + this.rnd() * 80));
    const spd = 110 + this.rnd() * 60;
    // Miss by a little (horizontal) so CSA alerts.
    const aim = destination(tgtPt, cross + 90, (this.rnd() - 0.5) * 0.25);
    const start = destination(aim, cross + 180, (spd * inS) / 3600);
    const dAlt = (this.rnd() < 0.5 ? -1 : 1) * (200 + this.rnd() * 500);
    const startMsl = o.msl + dAlt + (this.rnd() - 0.5) * 400;
    const endMsl = o.msl + o.vs * (inS / 60) + (this.rnd() - 0.5) * 300;
    const far = destination(aim, cross, (spd * 120) / 3600);
    const bd = this.body("conflict", this.gaCall(), [
      { ...start, alt: startMsl, spd },
      { ...aim, alt: endMsl, spd },
      { ...far, alt: endMsl, spd },
    ]);
    bd.until = this.t + inS + 150;
  }

  private every(key: string, min: number, max: number, fn: () => void) {
    if (this.spawnAt[key] === undefined) this.spawnAt[key] = this.t + this.rnd() * min;
    if (this.t >= this.spawnAt[key]) {
      fn();
      this.spawnAt[key] = this.t + min + this.rnd() * (max - min);
    }
  }
  // The steady population: what is already in the air when a scenario starts.
  populate() {
    this.pattern("KBFI", "14L", "32R", this.rnd());
    this.pattern("KRNT", "16", "34", this.rnd());
    this.pattern("KPAE", "16R", "34L", this.rnd());
    this.pattern("KPAE", "16R", "34L", this.rnd());
    this.spawnHelis();
    // Arrivals already strung along the final, departures already out.
    for (let k = 0; k < 4; k++) this.spawnArrival();
    this.bodies.filter((b) => b.kind === "airliner").forEach((b, i) => this.advance(b, 120 + i * 140));
    for (let k = 0; k < 2; k++) {
      this.spawnDeparture();
      this.advance(this.bodies[this.bodies.length - 1], 60 + k * 150);
    }
    for (let k = 0; k < 4; k++) {
      this.spawnTransit();
      const b = this.bodies[this.bodies.length - 1];
      if (b) this.advance(b, this.rnd() * 600);
    }
    this.spawnFloat();
    this.spawnJet();
    this.spawnJet();
    this.spawnLocal();
    this.spawnLocal();
    if (this.own().onGround) this.spawnGround();
  }
  private advance(b: Body, seconds: number) {
    for (let s = 0; s < seconds && !b.done; s += 2) this.move(b, 2);
  }

  // ---- Motion -------------------------------------------------------------------------------------
  private move(b: Body, dt: number) {
    if (b.done) return;
    if (b.leg >= b.path.length) {
      if (b.loop) b.leg = 0;
      else {
        b.done = true;
        return;
      }
    }
    const to = b.path[b.leg];
    const from = b.path[(b.leg + b.path.length - 1) % b.path.length];
    const d = distance(b, to);
    // Speed eases toward the target point's; altitude follows the distance left on the leg.
    b.gs += (to.spd - b.gs) * Math.min(1, dt / 20);
    const step = (b.gs * dt) / 3600;
    const want = bearing(b, to);
    // Turn at standard rate (airliners and GA alike), quicker on the ground.
    const rate = b.onGround ? 30 : b.kind === "heli" ? 6 : 3;
    const diff = norm180(want - b.track);
    b.track = norm360(b.track + Math.max(-rate * dt, Math.min(rate * dt, diff)));
    const legLen = Math.max(0.01, distance(from, to));
    const frac = Math.max(0, Math.min(1, 1 - (d - step) / legLen));
    const newAlt = from.alt + (to.alt - from.alt) * frac;
    b.vs = ((newAlt - b.alt) / dt) * 60;
    b.alt = newAlt;
    const p = destination(b, b.track, step);
    b.lat = p.lat;
    b.lon = p.lon;
    b.onGround = (!!from.ground && !!to.ground) || (!!to.ground && b.alt - to.alt < 15) || (!!from.ground && b.alt - from.alt < 15);
    if (b.onGround) b.vs = 0;
    if (d < Math.max(step * 1.5, b.onGround ? 0.02 : 0.15) || (Math.abs(diff) > 100 && d < 1.2)) b.leg++;
    if (b.until !== undefined && this.t > b.until) b.done = true;
  }

  // ---- The frame ----------------------------------------------------------------------------------
  update(dt: number) {
    if (dt <= 0) return;
    const now = performance.now();
    this.t += dt;
    const o = this.own();
    // Keep the population going.
    this.every("arr", 90, 170, () => this.spawnArrival());
    this.every("dep", 100, 200, () => this.spawnDeparture());
    this.every("transit", 150, 300, () => this.spawnTransit());
    this.every("float", 400, 900, () => this.spawnFloat());
    this.every("jet", 240, 480, () => this.spawnJet());
    this.every("local", 60, 120, () => {
      const near = this.bodies.filter((b) => b.kind === "ga" && !b.done && distance(b, o) < 20).length;
      if (near < 2) this.spawnLocal();
    });
    // Ground traffic while we are on an airport.
    const groundAround = this.bodies.some((b) => (b.kind === "vehicle" || b.kind === "taxi") && distance(b, o) < 3);
    if (o.onGround && !groundAround) this.spawnGround();
    // The engineered conflict, every few minutes once airborne and clear of the ground.
    if (!o.onGround && o.agl > 1000 && o.gs > 50 && this.t > this.nextConflictAt) {
      this.conflict(70 + this.rnd() * 40);
      this.nextConflictAt = this.t + 200 + this.rnd() * 220;
    }
    if (this.pendingConflict !== null && o.gpsValid && o.gs > 30) {
      this.conflict(this.pendingConflict);
      this.pendingConflict = null;
    }
    for (const b of this.bodies) this.move(b, dt);
    this.bodies = this.bodies.filter((b) => !b.done && distance(b, o) < 80);
    if (this.bodies.length > 60) this.bodies.splice(0, this.bodies.length - 60);

    if (this.tis) return this.updateTis(o);
    // ADS-B reports: about 1 Hz with jitter; dropouts of 6-15 s now and then.
    const feedUp = this.t >= this.feedLostUntil && !this.failed;
    if (feedUp) this.lastFeedAt = this.t;
    for (const b of this.bodies) {
      if (this.t >= b.dropUntil && this.rnd() < 0.0025 * dt && b.kind !== "conflict") b.dropUntil = this.t + 6 + this.rnd() * 9;
      if (feedUp && this.t >= b.nextReport && this.t >= b.dropUntil) {
        b.rep = { lat: b.lat, lon: b.lon, alt: b.alt, track: b.track, gs: b.gs, vs: b.vs, t: this.t };
        b.nextReport = this.t + 0.8 + this.rnd() * 0.4;
      }
    }
    this.buildTargets(o, now);
  }

  private buildTargets(o: ReturnType<TrafficSim["own"]>, now: number) {
    const out: Tgt[] = [];
    const cos = Math.cos(o.lat * DEG);
    const ov = { x: Math.sin(o.track * DEG) * o.gs, y: Math.cos(o.track * DEG) * o.gs }; // kt east/north
    const lowAlt = o.agl < 500 || o.onGround;
    let taNow = 0;
    let newest: Body | null = null;
    const g = this.sys.fms.guidance;
    const csa = this.csaParams(o.alt, o.agl, g.active ? g.phase : "");
    for (const b of this.bodies) {
      const r = b.rep;
      if (!r) continue;
      const age = this.t - r.t;
      if (age > 12) continue; // removed
      const d = distance(o, r);
      if (d > 40) continue;
      const pa = this.pressureAlt(r.alt);
      const rel = pa - o.alt;
      const onGround = b.onGround || (b.vehicle ?? false);
      let threat: Tgt["threat"] = "other";
      // CSA: closest approach within the look-ahead, inside the protected volume. [EST] thresholds.
      if (!onGround && !o.onGround && this.displayOn && o.gpsValid) {
        const px = (r.lon - o.lon) * 60 * cos, py = (r.lat - o.lat) * 60;
        const vx = Math.sin(r.track * DEG) * r.gs - ov.x, vy = Math.cos(r.track * DEG) * r.gs - ov.y; // kt
        const v2 = vx * vx + vy * vy;
        let tc = v2 > 1 ? -((px * vx + py * vy) / v2) * 3600 : 0; // s
        tc = Math.max(0, tc);
        const cx = px + (vx * tc) / 3600, cy = py + (vy * tc) / 3600;
        const dcpa = Math.hypot(cx, cy);
        const relVs = r.vs - o.vs;
        const vAtCpa = rel + (relVs * tc) / 60;
        const minV = Math.min(Math.abs(rel), Math.abs(vAtCpa), Math.sign(rel) !== Math.sign(vAtCpa) ? 0 : Infinity);
        const inVol = d < csa.hz && Math.abs(rel) < csa.vt;
        const predicted = tc < csa.tau && dcpa < csa.hz && minV < csa.vt;
        if (inVol || predicted) {
          if (b.taUntil < this.t) {
            b.taSince = now;
            b.announced = false;
          }
          b.taUntil = this.t + 8; // held at least 8 s
        }
        if (b.taUntil >= this.t) threat = "ta";
        else if (d <= 6 && Math.abs(rel) <= 1200) threat = "proximate";
      }
      if (threat === "ta") {
        taNow++;
        if (!newest || b.taSince > newest.taSince) newest = b;
        if (!b.announced) {
          b.announced = true;
          this.taSince = now;
          this.zoomTarget = { lat: r.lat, lon: r.lon };
          this.zoomUntil = now + 10000;
          if (!lowAlt) this.voice(o, r, rel, d);
        }
      }
      out.push({
        id: b.id,
        lat: r.lat,
        lon: r.lon,
        altFt: Math.round(pa),
        relAltFt: Math.round(rel),
        trackTrue: r.track,
        gs: Math.round(r.gs),
        vsFpm: Math.round(r.vs),
        threat,
        ageS: age,
        callsign: b.callsign,
        onGround,
        vehicle: b.vehicle,
        noDir: b.noDir || r.gs < 2,
        coasting: age > 6,
        kind: b.kind,
      });
    }
    if (newest && this.zoomTarget && now < this.zoomUntil) this.zoomTarget = { lat: newest.rep!.lat, lon: newest.rep!.lon };
    if (now >= this.zoomUntil) this.zoomTarget = null;
    this.taCount = taNow;
    this.targets = out;
  }
  private updateTis(o: ReturnType<TrafficSim["own"]>) {
    const avail = this.tisAvailable(o) && this.tisOperating(o) && !this.failed;
    if (this.tisOperating(o) && this.tisWasAvail && !avail && !this.failed && !this.tnaMute) this.say("TIS Not Available");
    this.tisWasAvail = avail;
    const feedUp = avail && this.t >= this.feedLostUntil && this.t >= this.tisDataFailedUntil;
    // One uplink per radar sweep: the closest 8 aircraft within 7 NM and 3500 ft.
    if (feedUp && this.t >= this.tisSweepAt) {
      this.tisSweepAt = this.t + 4.8;
      this.lastFeedAt = this.t;
      const near = this.bodies
        .filter((b) => !b.onGround && !b.vehicle && distance(o, b) <= 7 && Math.abs(this.pressureAlt(b.alt) - o.alt) <= 3500)
        .sort((a, b) => distance(o, a) - distance(o, b))
        .slice(0, 8);
      for (const b of this.bodies) if (!near.includes(b)) b.rep = b.rep && this.t - b.rep.t < 12 ? b.rep : null;
      for (const b of near) b.rep = { lat: b.lat, lon: b.lon, alt: b.alt, track: b.track, gs: b.gs, vs: b.vs, t: this.t };
    }
    const now = performance.now();
    const out: Tgt[] = [];
    let tas = 0;
    const cos = Math.cos(o.lat * DEG);
    const ov = { x: Math.sin(o.track * DEG) * o.gs, y: Math.cos(o.track * DEG) * o.gs };
    if (this.tisOperating(o) && !this.failed)
      for (const b of this.bodies) {
        const r = b.rep;
        if (!r) continue;
        const age = this.t - r.t;
        if (age > 12) continue; // removed
        const d = distance(o, r);
        const rel = this.pressureAlt(r.alt) - o.alt;
        // TA: within 0.5 NM and 500 ft, or closing to that within 34 s. [AIM 4-5-6]
        const px = (r.lon - o.lon) * 60 * cos, py = (r.lat - o.lat) * 60;
        const vx = Math.sin(r.track * DEG) * r.gs - ov.x, vy = Math.cos(r.track * DEG) * r.gs - ov.y;
        const v2 = vx * vx + vy * vy;
        const tc = v2 > 1 ? Math.max(0, -((px * vx + py * vy) / v2) * 3600) : 0;
        const dcpa = Math.hypot(px + (vx * tc) / 3600, py + (vy * tc) / 3600);
        const ta = Math.abs(rel) <= 500 && (d <= 0.5 || (tc <= 34 && dcpa <= 0.5));
        if (ta) tas++;
        // Now and then the radar cannot give a target's bearing: TIS reports its range only.
        // [EST: about one target in ten, for a minute and a half at a time]
        let hsh = Math.floor(this.t / 90) * 2654435761;
        for (const ch of String(b.id)) hsh = Math.imul(hsh ^ ch.charCodeAt(0), 16777619);
        const noBearing = this.tisForceNoBearing || ((hsh >>> 0) % 10) === 0;
        // The track to the nearest 45 degrees.
        const trk45 = norm360(Math.round(r.track / 45) * 45);
        out.push({ tis: true, noBearing, rangeNm: Math.round(d * 10) / 10, id: b.id, lat: r.lat, lon: r.lon, altFt: Math.round(this.pressureAlt(r.alt)), relAltFt: Math.round(rel), gs: Math.round(r.gs), vsFpm: Math.round(r.vs), threat: ta ? "ta" : "other", ageS: age, callsign: undefined as any, onGround: false, vehicle: false, noDir: r.gs < 2, coasting: age > 6, kind: b.kind, trackTrue: trk45 });
      }
    // "Traffic" once each time the number of TAs goes up.
    if (tas > this.tisTaCount) {
      this.taSince = now;
      this.say("Traffic");
    }
    this.tisTaCount = tas;
    this.taCount = tas;
    this.targets = out;
    this.zoomTarget = null;
  }

  // CSA sensitivity (PG Table 6-23): level 4 in the approach phase, 5 in the terminal phase or
  // within 2350 ft of the terrain, then by own altitude: 6 up to 5000 ft, 7 to 10,000, 8 to 20,000,
  // 9 to 42,000, 10 above. Look-ahead time (s), vertical threshold (ft), protected radius (NM).
  csaParams(altFt: number, hatFt: number = Infinity, phase = "") {
    if (/^(LNAV|L\/VNAV|LPV|LP|MAPR)/.test(phase)) return { tau: 20, vt: 850, hz: 0.2 };
    if (phase === "TERM" || phase === "DPRT" || hatFt <= 2350) return { tau: 25, vt: 850, hz: 0.2 };
    if (altFt <= 5000) return { tau: 30, vt: 850, hz: 0.35 };
    if (altFt <= 10000) return { tau: 40, vt: 850, hz: 0.55 };
    if (altFt <= 20000) return { tau: 45, vt: 850, hz: 0.8 };
    if (altFt <= 42000) return { tau: 48, vt: 850, hz: 1.1 };
    return { tau: 48, vt: 1200, hz: 1.1 };
  }
  // Nothing heard from the transponder's ADS-B In for a while (NO DATA / NO TRFC DATA). [EST 6 s]
  noData() {
    return this.sys.power.on && !this.failed && this.t - this.lastFeedAt > 6;
  }

  // "Traffic! Two o'clock, high, three miles."
  private voice(o: ReturnType<TrafficSim["own"]>, r: { lat: number; lon: number }, rel: number, d: number) {
    const words = ["Twelve", "One", "Two", "Three", "Four", "Five", "Six", "Seven", "Eight", "Nine", "Ten", "Eleven", "Twelve"];
    const relBrg = norm360(bearing(o, r) - o.heading);
    const clock = words[Math.round(relBrg / 30) % 12] + " o'clock";
    const alt = Math.abs(rel) <= 200 ? "same altitude" : rel > 0 ? "high" : "low";
    const nm = Math.round(d);
    const num = ["zero", "one", "two", "three", "four", "five", "six", "seven", "eight", "nine", "ten"];
    const dist = d < 1 ? "less than one mile" : nm > 10 ? "more than ten miles" : nm === 1 ? "one mile" : `${num[nm]} miles`;
    this.say(`Traffic! ${clock}, ${alt}, ${dist}`);
  }
  say(p: string) {
    this.lastVoice = p;
    this.sys.audio.say(p, 2);
  }

  // ---- Test and modes -------------------------------------------------------------------------------
  startTest() {
    if (this.testing()) return;
    this.testUntil = this.t + 10; // [EST] about 10 s
    this.taSince = performance.now(); // the PFD's TRAFFIC flashes as for a TA
  }
  testing() {
    // The pass is the pattern plus one voice at the end of the test (PG p346): "Traffic System Test".
    if (this.testUntil && this.t >= this.testUntil) {
      this.testUntil = 0;
      this.say("Traffic System Test");
    }
    return this.testUntil > 0;
  }
  // The application in use (PG 4.9): SURF within 5 NM of an airport and below 1500 ft above it.
  mode(): AdsbMode {
    if (this.failed) return "FAIL";
    if (this.tis) {
      // TIS in the ADS-B vocabulary the shared drawing uses: Standby crosses the icon out.
      if (!this.tisOperating()) return "OFF";
      if (this.t < this.feedLostUntil || this.t < this.tisDataFailedUntil) return "FAIL"; // TRFC FAIL, icon crossed
      return this.tisAvailable() ? "AIRB" : "N/A";
    }
    if (this.testing()) return "TEST";
    if (!this.displayOn) return "OFF";
    if (this.noData()) return "FAIL"; // NO DATA (PG Table 6-27)
    const o = this.own();
    if (!o.gpsValid) return "N/A";
    return this.surface(o) ? "SURF" : "AIRB";
  }
  private surfCache = { t: -1, v: false };
  surface(o = this.own()) {
    if (Math.abs(this.surfCache.t - this.t) < 1) return this.surfCache.v;
    let v = o.onGround;
    if (!v) {
      const near = this.sys.db.nearest(this.sys.db.aptIndex, o, 1, 5);
      if (near.length) v = o.msl - (near[0].item.elev ?? 0) < 1500;
    }
    this.surfCache = { t: this.t, v };
    return v;
  }
  // The altitude window of the ALT Mode filter (TAs always show).
  altWindow(): [number, number] {
    switch (this.altMode) {
      case "ABOVE":
        return [-2700, 9000];
      case "BELOW":
        return [-9000, 2700];
      case "UNREST":
        return [-9900, 9900];
      default:
        return [-2700, 2700];
    }
  }
  // The targets a display shows now: ALT Mode filtered, ground traffic only in SURF or on the ground.
  shown(): Tgt[] {
    if (!this.displayOn || this.failed) return [];
    if (this.tis) {
      const [lo, hi] = this.altWindow();
      return this.targets.filter((t) => t.threat === "ta" || (t.relAltFt >= lo && t.relAltFt <= hi));
    }
    const [lo, hi] = this.altWindow();
    const surf = this.surface();
    return this.targets.filter((t) => {
      if (t.onGround) return surf;
      if (t.threat === "ta") return true;
      return t.relAltFt >= lo && t.relAltFt <= hi;
    });
  }
  // The test pattern (PG 6-?: one TA, one PA, one other), relative to own ship. [EST positions from the figure]
  testPattern(): { relBrg: number; nm: number; rel: number; track: number; vs: number; threat: Tgt["threat"] }[] {
    return [
      { relBrg: 270, nm: 5.5, rel: -200, track: 90, vs: 600, threat: "ta" },
      { relBrg: 317, nm: 9, rel: 1000, track: 250, vs: 0, threat: "proximate" },
      { relBrg: 43, nm: 10, rel: -1000, track: 180, vs: -600, threat: "other" },
    ];
  }
}
