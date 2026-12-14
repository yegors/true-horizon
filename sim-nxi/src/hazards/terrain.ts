// Terrain-SVT: forward-looking terrain avoidance (FLTA) for the DA40 NG's G1000 NXi with the SVT
// option. Cautions and warnings for reduced clearance and imminent impact, against terrain and
// obstacles, from GPS position and GPS (GSL) altitude; the system status (test, inhibit, not
// available, failed); the voices; and the hooks the displays read. There is no TAWS-B on this
// airframe: no premature descent, sink rate, closure rate, "don't sink", "Five Hundred" or "Pull Up".
//
// Hooks (sys.ext):
//   terrainSystem            TerrainSystem (map/types.ts): status(), alert(), inhibited(), setInhibit(),
//                            banner(), zoomTarget(); plus `failed` (set true to fail the system) and
//                            `impact` (the predicted impact point, for the painters).
//   terrainAnnunciation()    The PFD/MFD annunciation, null when quiet. Colours by text and level:
//                              "TERRAIN" warning  -> white text on red
//                              "TERRAIN" caution  -> black text on yellow
//                              "TER INH", "TER TEST" (advisory) -> white text on black, white border
//                              "TER N/A", "TER FAIL" (advisory) -> black text on amber
//                            Shown left of the selected altitude box (about x 532-618, y 59-79).
//   terrainAlertSince        performance.now() (ms) when the current alert started or escalated: the
//                            "TERRAIN" annunciation flashes for 5 s from then, then stays steady.
//   fltaShading()            While a caution or warning is active, for the SVT scene: shade terrain
//                            above `cautionAboveFt` (ft MSL) yellow and above `warningAboveFt` red,
//                            only within `area` (centre lat/lon and radius NM, around the predicted
//                            impact; the real unit shades only the threat area, not the whole view).
//                              caution: cautionAboveFt = GSL altitude - required clearance,
//                                       warningAboveFt = 99999 (no red)
//                              warning: cautionAboveFt = GSL altitude - required clearance,
//                                       warningAboveFt = GSL altitude - 100 (terrain at or above
//                                       the aircraft, as the relative terrain colours make red)
//                            null when there is no alert.
import type { App } from "../app";
import type { Sys } from "../sys/contracts";
import type { TerrainSystem } from "../map/types";
import { HAZ } from "./config";
import { addPainter } from "../map/renderer";
import { DEG, distance, destination, norm180 } from "../nav/geo";
import { terrainPopup, impactPainter, terrainAnnunciationPainter } from "./terPopup";

export type AlertKind = "RTC" | "ITI" | "ROC" | "IOI";
export interface FltaAlert {
  level: "warning" | "caution";
  obstacle: boolean;
  kind: AlertKind;
  lat: number; // the predicted impact or clearance violation
  lon: number;
  elevFt: number; // terrain or obstacle top there
  seconds: number; // time to it
}

// ---- Required clearance (PG Figure 6-67) --------------------------------------------------------
// Level flight: 0 ft at 0.5 NM from the runway, 175 ft at 2 NM, then rising linearly to 700 ft at
// 23 NM. Descending: 0 at 0.5 NM, 120 ft at 2 NM, 500 ft from about 17.3 NM.
export function requiredClearance(nmFromRunway: number, descending: boolean): number {
  const d = nmFromRunway;
  if (d <= 0.5) return 0;
  if (descending) {
    if (d <= 2) return ((d - 0.5) / 1.5) * 120;
    return Math.min(500, 120 + ((d - 2) / (17.3 - 2)) * 380);
  }
  if (d <= 2) return ((d - 0.5) / 1.5) * 175;
  return Math.min(700, 175 + ((d - 2) / (23 - 2)) * 525);
}

// ---- Runways and obstacles, indexed by place ----------------------------------------------------
interface Rwy {
  lat1: number; lon1: number; lat2: number; lon2: number;
  elev: number; // ft, the lower end
}
interface Obs {
  lat: number; lon: number; topFt: number; heightFt: number; lit: boolean; kind: number;
}
class Grid<T extends { lat: number; lon: number }> {
  private cells = new Map<number, T[]>();
  constructor(items: T[], private size = 0.1) {
    for (const it of items) {
      const k = this.key(Math.floor(it.lat / size), Math.floor(it.lon / size));
      let c = this.cells.get(k);
      if (!c) this.cells.set(k, (c = []));
      c.push(it);
    }
  }
  private key(i: number, j: number) {
    return (i + 1000) * 10000 + (j + 2000);
  }
  near(lat: number, lon: number, nm: number, out: T[] = []): T[] {
    const dLat = nm / 60, dLon = nm / (60 * Math.max(0.2, Math.cos(lat * DEG)));
    const i0 = Math.floor((lat - dLat) / this.size), i1 = Math.floor((lat + dLat) / this.size);
    const j0 = Math.floor((lon - dLon) / this.size), j1 = Math.floor((lon + dLon) / this.size);
    for (let i = i0; i <= i1; i++)
      for (let j = j0; j <= j1; j++) {
        const c = this.cells.get(this.key(i, j));
        if (c) for (const it of c) out.push(it);
      }
    return out;
  }
}

// Distance (NM) from a point to a runway's centreline segment, and whether the point is abeam it
// (between the ends), with the cross-track distance.
function runwayGeom(r: Rwy, lat: number, lon: number): { dist: number; abeam: boolean; xtk: number } {
  const c = Math.cos(lat * DEG);
  const ax = (r.lon1 - lon) * 60 * c, ay = (r.lat1 - lat) * 60;
  const bx = (r.lon2 - lon) * 60 * c, by = (r.lat2 - lat) * 60;
  const dx = bx - ax, dy = by - ay;
  const len2 = dx * dx + dy * dy || 1e-9;
  const t = -(ax * dx + ay * dy) / len2;
  const tc = Math.max(0, Math.min(1, t));
  const px = ax + dx * tc, py = ay + dy * tc;
  const xtk = Math.abs(ax * dy - ay * dx) / Math.sqrt(len2);
  return { dist: Math.hypot(px, py), abeam: t >= 0 && t <= 1, xtk };
}

// ---- The system ---------------------------------------------------------------------------------
const TEST_SECONDS = 10; // [EST] the power-up self-test
const EVAL_PERIOD = 0.25; // s between FLTA evaluations (4 Hz)
const CAUTION_LOOK = 60; // s [EST] standard FLTA look-ahead for a caution
const WARNING_LOOK = 30; // s [EST] ... and for a warning
const REPEAT_S = 9; // [EST] voice repeat while the condition lasts
const CLEAR_HOLD_S = 3; // [EST] an alert stays this long after its condition goes (no flicker)

export class TerrainSvt implements TerrainSystem {
  svt = HAZ.terrainSvt;
  failed = false; // set true to fail the system (TER FAIL)
  private inhibit = false;
  private testUntil = -1; // sim seconds; -1 none
  private testPassedSaid = true;
  private avionicsWas = false;
  private naSaid = false;
  private failSaid = false;
  private sinceEval = 0;
  private lastTrack: number | null = null;
  private turnRate = 0; // deg/s, smoothed from the GPS track
  cur: FltaAlert | null = null; // the alert being annunciated
  private pendingLevel: 0 | 1 | 2 = 0;
  private pendingCount = 0;
  private clearSince = -1;
  private lastVoice = -1e9;
  serial = 0; // changes with each new alert or escalation
  since = 0; // performance.now() of the last onset/escalation
  // Numbers for nxi.state().
  dbg = { nearestRunwayNm: NaN, requiredFt: 0, autoInhibit: false, minMarginFt: NaN, candidate: "" as string };
  private rwys: Rwy[] = [];
  private rwyGrid: Grid<Rwy & { lat: number; lon: number }> | null = null;
  private obsGrid: Grid<Obs> | null = null;
  private built = false;
  private obsCount = -1;
  private rwyCount = -1;

  constructor(private sys: Sys) {}

  private build() {
    const sim = this.sys.sim;
    this.built = true;
    this.obsCount = sim.obstacleList.length;
    this.rwyCount = sim.runwayList.length;
    const list: (Rwy & { lat: number; lon: number })[] = [];
    for (const r of sim.runwayList) {
      list.push({ lat1: r.lat[0], lon1: r.lon[0], lat2: r.lat[1], lon2: r.lon[1], elev: Math.min(r.elevFt[0], r.elevFt[1]), lat: (r.lat[0] + r.lat[1]) / 2, lon: (r.lon[0] + r.lon[1]) / 2 });
    }
    // Beyond the terrain region's runway list, the navigation database's runways (thresholds only).
    if (!list.length)
      for (const a of this.sys.db.airports)
        for (const r of a.runways) {
          if (r.lat === undefined || r.lon === undefined) continue;
          const brg = r.bearing_true ?? (r.bearing_mag ?? 0) + (a.var ?? 15);
          const end = destination({ lat: r.lat, lon: r.lon }, brg, (r.length ?? 3000) / 6076.115);
          list.push({ lat1: r.lat, lon1: r.lon, lat2: end.lat, lon2: end.lon, elev: r.elev ?? a.elev ?? 0, lat: r.lat, lon: r.lon });
        }
    this.rwys = list;
    this.rwyGrid = new Grid(list, 0.25);
    this.obsGrid = new Grid(sim.obstacleList.map((o) => ({ ...o })), 0.05);
  }

  // ---- TerrainSystem ----
  status(): "OK" | "TEST" | "INH" | "N/A" | "FAIL" {
    const s = this.sys;
    if (this.failed || !s.sim.hasTerrain) return "FAIL";
    if (this.testUntil >= 0 && s.time.sim < this.testUntil) return "TEST";
    if (!this.positionOk()) return "N/A";
    if (this.inhibit) return "INH";
    return "OK";
  }
  inhibited() {
    return this.inhibit;
  }
  setInhibit(on: boolean) {
    this.inhibit = on;
    if (on) this.clearAlert();
  }
  alert() {
    return this.cur ? { level: this.cur.level, obstacle: this.cur.obstacle } : null;
  }
  banner(): string | null {
    const st = this.status();
    if (st === "TEST") return "TERRAIN TEST";
    if (st === "FAIL") return this.sys.sim.hasTerrain ? "TERRAIN FAIL" : "TERRAIN DATABASE FAILURE";
    if (st === "N/A" && !this.sys.sensors.gps.valid) return "NO GPS POSITION";
    return null;
  }
  zoomTarget(): { lat: number; lon: number } | null {
    // The maps re-range to show the threat while the alert lasts; `serial` tells them it is new.
    return this.cur ? { lat: this.cur.lat, lon: this.cur.lon } : null;
  }

  private positionOk() {
    const g = this.sys.sensors.gps;
    return g.valid && !g.dr && Math.abs(g.lat) < 89;
  }
  private say(p: string, prio: number) {
    this.sys.audio.say(p, prio);
  }
  private clearAlert() {
    this.cur = null;
    this.pendingLevel = 0;
    this.pendingCount = 0;
    this.clearSince = -1;
  }

  // After a scenario has placed the aircraft: already running means no power-up test.
  reset() {
    this.clearAlert();
    this.lastTrack = null;
    this.turnRate = 0;
    const p = this.sys.power;
    this.avionicsWas = p.avionics;
    this.naSaid = false;
    if (p.bootedAt === -1 || !p.avionics) {
      // Cold: the test runs when the avionics come on.
      this.testUntil = -1;
      this.avionicsWas = false;
    } else {
      this.testUntil = -1;
      this.testPassedSaid = true;
    }
  }

  update(dt: number) {
    const s = this.sys;
    // (Re)index when the region's lists arrive or change (another source may add obstacles).
    if (s.sim.hasTerrain && (!this.built || s.sim.obstacleList.length !== this.obsCount || s.sim.runwayList.length !== this.rwyCount)) this.build();
    const now = s.time.sim;
    // Power-up test: it runs once the displays are up, so the pilot sees TER TEST (PG p320).
    if (!s.power.avionics || !(s.power.pfdReady ?? true)) {
      this.avionicsWas = false;
      this.clearAlert();
      return;
    }
    if (!this.avionicsWas) {
      this.avionicsWas = true;
      this.testUntil = now + TEST_SECONDS;
      this.testPassedSaid = false;
      this.inhibit = false; // [EST] inhibit does not survive a power cycle
    }
    const st = this.status();
    if (!this.testPassedSaid && this.testUntil >= 0 && now >= this.testUntil) {
      this.testPassedSaid = true;
      if (!this.failed && s.sim.hasTerrain) this.say("Terrain System Test OK", 4);
    }
    // Failure and availability voices.
    if (st === "FAIL") {
      if (!this.failSaid && (this.testUntil < 0 || now >= this.testUntil)) {
        this.failSaid = true;
        this.say("Terrain System Failure", 5);
      }
    } else this.failSaid = false;
    const airborne = s.sim.get("OnGround") < 0.5;
    if (st === "N/A") {
      // [EST] only said in the air: on the ramp the GPS is still acquiring.
      if (!this.naSaid && airborne) {
        this.naSaid = true;
        this.say("Terrain System Not Available", 5);
      }
    } else if (this.naSaid && st !== "TEST") {
      this.naSaid = false;
      if (st !== "FAIL") this.say("Terrain System Available", 5);
    }
    if (st !== "OK") {
      this.clearAlert();
      return;
    }
    // Turn rate from the GPS track, for a curved projection.
    const g = s.sensors.gps;
    if (this.lastTrack !== null && dt > 0) {
      const r = norm180(g.track - this.lastTrack) / dt;
      this.turnRate += (Math.max(-6, Math.min(6, r)) - this.turnRate) * Math.min(1, dt / 1.5);
    }
    this.lastTrack = g.track;
    this.sinceEval += dt;
    if (this.sinceEval < EVAL_PERIOD) return;
    const step = this.sinceEval;
    this.sinceEval = 0;
    this.evaluate(airborne, step);
  }

  private nearestRunway(lat: number, lon: number): { r: Rwy | null; dist: number; abeam: boolean; xtk: number } {
    let best: Rwy | null = null, bd = Infinity, ab = false, bx = Infinity;
    const near = this.rwyGrid ? this.rwyGrid.near(lat, lon, 30) : [];
    for (const r of near.length ? near : this.rwys) {
      const gm = runwayGeom(r, lat, lon);
      if (gm.dist < bd) (bd = gm.dist), (best = r), (ab = gm.abeam), (bx = gm.xtk);
    }
    return { r: best, dist: bd, abeam: ab, xtk: bx };
  }

  // One FLTA pass: the worst condition along the projected path in the next minute.
  private evaluate(airborne: boolean, step: number) {
    const s = this.sys;
    const g = s.sensors.gps;
    const sim = s.sim;
    const alt = g.altFt;
    const gs = g.gs;
    const vs = s.sensors.air.valid ? s.sensors.air.vs : sim.get("VerticalFpm");
    const descending = vs < -500; // [EST] which clearance curve applies
    const here = this.nearestRunway(g.lat, g.lon);
    const rwyElev = here.r?.elev ?? 0;
    // Automatic inhibit: close to a runway and low, or over/along a runway (approach or departure).
    const hgtAboveRwy = alt - rwyElev;
    const autoInhibit = !airborne || gs < 30 || (here.dist < 0.5 && hgtAboveRwy < 200) || (here.abeam && here.xtk < 0.3 && hgtAboveRwy < 700); // [EST] last term: "between the runway ends"
    this.dbg.nearestRunwayNm = here.dist;
    this.dbg.autoInhibit = autoInhibit;
    this.dbg.requiredFt = Math.round(requiredClearance(here.dist, descending));
    let cand: FltaAlert | null = null;
    let minMargin = Infinity;
    if (!autoInhibit) {
      const consider = (a: FltaAlert) => {
        if (!cand) return void (cand = a);
        // Warnings first; then a predicted impact over a reduced clearance; then the nearest in time.
        const rank = (x: FltaAlert) => (x.level === "warning" ? 4 : 0) + (x.kind === "ITI" || x.kind === "IOI" ? 2 : 0);
        if (rank(a) > rank(cand) || (rank(a) === rank(cand) && a.seconds < cand.seconds)) cand = a;
      };
      const obsSeen = new Set<Obs>();
      const obsNear: Obs[] = [];
      const dtS = 2;
      let track = g.track;
      let pos = { lat: g.lat, lon: g.lon };
      for (let t = 0; t <= CAUTION_LOOK + 1e-6; t += dtS) {
        if (t > 0) {
          // Curve the path with the current turn, up to 90 degrees.
          const turned = Math.abs(this.turnRate * t) < 90;
          if (turned) track += this.turnRate * dtS;
          pos = destination(pos, track, (gs * dtS) / 3600);
        }
        const projAlt = alt + (vs * t) / 60;
        const dRwy = t === 0 ? here.dist : this.nearestRunway(pos.lat, pos.lon).dist;
        const rc = requiredClearance(dRwy, descending);
        // The swath widens ahead: 0.1 NM plus 5 degrees each side. [EST]
        const half = 0.1 + ((gs * t) / 3600) * Math.tan(5 * DEG);
        for (const side of [0, -1, 1]) {
          const p = side ? destination(pos, track + 90 * side, half) : pos;
          let ter = sim.groundFt(p.lat, p.lon);
          if (ter < 0) ter = 0;
          // The runway and its surroundings at field elevation are where the aircraft lands. [EST]
          if (dRwy < 1 && ter < rwyElev + 300) continue;
          const margin = projAlt - ter;
          if (margin < minMargin) minMargin = margin;
          if (margin <= 0) {
            if (t <= WARNING_LOOK) consider({ level: "warning", obstacle: false, kind: "ITI", lat: p.lat, lon: p.lon, elevFt: ter, seconds: t });
            else consider({ level: "caution", obstacle: false, kind: "ITI", lat: p.lat, lon: p.lon, elevFt: ter, seconds: t });
          } else if (margin < rc) {
            // Reduced clearance: a warning only when well inside the required clearance. [EST]
            if (t <= WARNING_LOOK && margin < rc * 0.5) consider({ level: "warning", obstacle: false, kind: "RTC", lat: p.lat, lon: p.lon, elevFt: ter, seconds: t });
            else consider({ level: "caution", obstacle: false, kind: "RTC", lat: p.lat, lon: p.lon, elevFt: ter, seconds: t });
          }
        }
        // Obstacles within the swath.
        if (this.obsGrid && t % 4 === 0) {
          obsNear.length = 0;
          this.obsGrid.near(pos.lat, pos.lon, half + (gs * 4) / 3600 + 0.1, obsNear);
          for (const o of obsNear) {
            if (obsSeen.has(o) || o.heightFt < 200) continue;
            const d = distance(pos, o);
            if (d > half + (gs * 2) / 3600) continue;
            obsSeen.add(o);
            const tO = Math.max(0, (distance({ lat: g.lat, lon: g.lon }, o) / Math.max(gs, 1)) * 3600);
            if (tO > CAUTION_LOOK) continue;
            const pa = alt + (vs * tO) / 60;
            const m = pa - o.topFt;
            const rcO = requiredClearance(this.nearestRunway(o.lat, o.lon).dist, descending);
            if (m <= 0) consider({ level: tO <= WARNING_LOOK ? "warning" : "caution", obstacle: true, kind: "IOI", lat: o.lat, lon: o.lon, elevFt: o.topFt, seconds: tO });
            else if (m < rcO) consider({ level: tO <= WARNING_LOOK && m < rcO * 0.5 ? "warning" : "caution", obstacle: true, kind: "ROC", lat: o.lat, lon: o.lon, elevFt: o.topFt, seconds: tO });
          }
        }
      }
    }
    this.dbg.minMarginFt = isFinite(minMargin) ? Math.round(minMargin) : NaN;
    const c = cand as FltaAlert | null;
    this.dbg.candidate = c ? `${c.level} ${c.kind} ${c.seconds}s` : "";
    this.apply(c, step);
  }

  // Hysteresis: an alert starts after two passes in a row, escalates at once, and goes only after
  // its condition has been gone a few seconds.
  private apply(c: FltaAlert | null, step: number) {
    const lvl = (a: FltaAlert | null) => (a ? (a.level === "warning" ? 2 : 1) : 0) as 0 | 1 | 2;
    const want = lvl(c), have = lvl(this.cur);
    const now = this.sys.time.sim;
    if (want > have) {
      if (this.pendingLevel === want) this.pendingCount++;
      else (this.pendingLevel = want), (this.pendingCount = 1);
      if (this.pendingCount >= 2 || have > 0) {
        const kindChanged = !this.cur || this.cur.obstacle !== c!.obstacle;
        this.cur = c;
        this.serial++;
        this.since = performance.now();
        this.clearSince = -1;
        this.pendingCount = 0;
        void kindChanged;
        this.voice();
      }
      return;
    }
    this.pendingCount = 0;
    if (want === 0 && have > 0) {
      if (this.clearSince < 0) this.clearSince = now;
      if (now - this.clearSince >= CLEAR_HOLD_S) this.clearAlert();
      return;
    }
    if (want > 0 && want < have) {
      // Down from warning to caution, after the hold.
      if (this.clearSince < 0) this.clearSince = now;
      if (now - this.clearSince >= CLEAR_HOLD_S) {
        this.cur = c;
        this.clearSince = -1;
      }
      return;
    }
    this.clearSince = -1;
    if (c && this.cur) {
      // Same level: follow the threat (position, type).
      const obstacleBefore = this.cur.obstacle;
      this.cur = c;
      if (c.obstacle !== obstacleBefore) this.voice();
      else if (now - this.lastVoice >= REPEAT_S) this.voice();
    }
    void step;
  }
  private voice() {
    const c = this.cur;
    if (!c) return;
    this.lastVoice = this.sys.time.sim;
    const what = c.obstacle ? "Obstacle, Obstacle" : "Terrain, Terrain";
    this.say(`${c.level === "warning" ? "Warning" : "Caution"}; ${what}`, c.level === "warning" ? 9 : 8);
    // A caution the warning cut short is not spoken again after it.
    if (c.level === "warning") for (const w of ["Terrain, Terrain", "Obstacle, Obstacle"]) this.sys.audio.unsay?.(`Caution; ${w}`);
  }

  // The PFD/MFD annunciation.
  annunciation(): { text: string; level: "warning" | "caution" | "advisory" } | null {
    if (this.cur) return { text: "TERRAIN", level: this.cur.level };
    switch (this.status()) {
      case "FAIL":
        return { text: "TER FAIL", level: "advisory" };
      case "N/A":
        return { text: "TER N/A", level: "advisory" };
      case "TEST":
        return { text: "TER TEST", level: "advisory" };
      case "INH":
        return { text: "TER INH", level: "advisory" };
    }
    return null;
  }
  shading() {
    const c = this.cur;
    if (!c) return null;
    const g = this.sys.sensors.gps;
    const rc = requiredClearance(this.nearestRunway(c.lat, c.lon).dist, false);
    return {
      cautionAboveFt: g.altFt - Math.max(100, rc),
      warningAboveFt: c.level === "warning" ? g.altFt - 100 : 99999,
      area: { lat: c.lat, lon: c.lon, radiusNm: Math.max(0.6, (g.gs * 30) / 3600) }, // [EST]
    };
  }
}

export function installTerrain(app: App): void {
  const s = app.sys;
  const t = new TerrainSvt(s);
  s.ext.terrainSystem = t;
  s.ext.terrainAnnunciation = () => (t.svt ? t.annunciation() : null);
  Object.defineProperty(s.ext, "terrainAlertSince", { get: () => (t.cur ? t.since : 0), configurable: true, enumerable: true });
  s.ext.fltaShading = () => (t.svt ? t.shading() : null);
  app.afterStep.push((dt) => {
    if (t.svt) t.update(dt);
  });
  const prevScenario = s.ext.onScenario;
  s.ext.onScenario = () => {
    prevScenario?.();
    t.reset();
  };
  const prev = s.ext.stateExtras;
  s.ext.stateExtras = () => ({
    ...(prev?.() ?? {}),
    terrain: {
      status: t.status(),
      inhibited: t.inhibited(),
      alert: t.cur ? { level: t.cur.level, kind: t.cur.kind, obstacle: t.cur.obstacle, seconds: t.cur.seconds, lat: +t.cur.lat.toFixed(4), lon: +t.cur.lon.toFixed(4), elevFt: Math.round(t.cur.elevFt) } : null,
      annunciation: t.annunciation()?.text ?? null,
      banner: t.banner(),
      serial: t.serial,
      ...t.dbg,
    },
  });
  if (t.svt) {
    app.mfd.popups.push(terrainPopup(app, t));
    addPainter(s, impactPainter(t));
    addPainter(s, terrainAnnunciationPainter(t));
  }
}
