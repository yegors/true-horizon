// The VHF navigation receivers (VOR, localizer, glideslope), the DME and ADF, the marker beacon
// receiver and the CDI: which station each hears, and what deviation it shows. The GPS side comes
// from the FMS.
//
// Reception: the station must be within its service range and in radio line of sight: the radio
// horizon from the height above the station, and no terrain between (sampled along the path once
// a second). The decoded ident appears once the Morse has been heard through, a few seconds after
// the station is first received.
import { LatLon, bearing, distance, norm180, norm360, FT_PER_NM, DEG } from "../nav/geo";
import { NavDb, Vor, Localizer, Ndb } from "../nav/navdb";
import { Radios } from "./radios";

export type CdiSource = "GPS" | "NAV1" | "NAV2";

export interface NavReceiver {
  tuned: Vor | Localizer | null; // the station heard (in range, on the active frequency)
  ident: string | null; // decoded ident once heard a few seconds
  isLoc: boolean;
  valid: boolean;
  radial: number; // magnetic, from the station (VOR)
  bearingTo: number; // magnetic, to the station
  deviation: number; // dots, + = course is to the right (fly right)
  toFrom: "TO" | "FROM" | null;
  dmeNm: number | null;
  gsValid: boolean;
  gsDev: number; // dots, + = glideslope above (fly up)
  locCourse: number | null; // magnetic, for a localizer
  heardFor: number;
  // The localizer receiver is tuned (a localizer frequency) even when nothing is heard: the CDI
  // shows LOC1/LOC2 by the frequency.
  locFrequency?: boolean;
  backCourse?: boolean; // the aircraft is on the localizer's back course side
  signal?: number; // 0..1, for the audio level
}

export interface MarkerState {
  kind: "O" | "M" | "I" | null;
  // True while the marker's keyed tone is on (dashes/dots): the annunciation is steady on the
  // G1000; this is for the audio and for anyone who wants to flash it.
  keyed?: boolean;
  since?: number; // s of simulated time the current marker has been received
}

export interface DmeState {
  source: "NAV1" | "NAV2" | "HOLD";
  mhz: number | null;
  valid: boolean; // locked on a station
  searching: boolean;
  nm: number | null; // slant range
  gsKt: number | null;
  ident: string | null;
  station: Vor | null;
}
export interface AdfState {
  khz: number;
  station: Ndb | null;
  valid: boolean; // a bearing is shown (ADF or ADF/BFO mode with a signal)
  relBearing: number; // degrees clockwise from the nose; 90 when parked (ANT)
  bearingMag: number; // magnetic bearing to the station
  ident: string | null;
  nm: number | null;
}

interface Marker extends LatLon {
  kind: "O" | "M" | "I";
  ident: string;
  elev: number;
}

// The service range we give each class of station, NM. [EST: receivers hear well beyond the
// standard service volumes; these are typical reception ranges]
function vorRange(v: Vor, altFt: number): number {
  const c = v.class?.[2] ?? "L";
  if (c === "T") return 40;
  if (c === "L") return altFt > 10000 ? 80 : 60;
  return altFt > 14500 ? 150 : 110;
}
function ndbRange(n: Ndb): number {
  const c = n.class ?? "";
  if (c.startsWith("H")) return 75;
  if (c.startsWith("M")) return 40;
  return 20;
}
function hash(s: string): number {
  let h = 2166136261;
  for (let i = 0; i < s.length; i++) h = Math.imul(h ^ s.charCodeAt(i), 16777619);
  return (h >>> 0) / 4294967295;
}

export class NavReceivers {
  rx: NavReceiver[] = [0, 1].map(() => ({
    tuned: null, ident: null, isLoc: false, valid: false, radial: 0, bearingTo: 0, deviation: NaN, toFrom: null,
    dmeNm: null, gsValid: false, gsDev: NaN, locCourse: null, heardFor: 0, locFrequency: false, backCourse: false, signal: 0,
  }));
  marker: MarkerState = { kind: null, keyed: false, since: 0 };
  dme: DmeState = { source: "NAV1", mhz: null, valid: false, searching: false, nm: null, gsKt: null, ident: null, station: null };
  adf: AdfState = { khz: 0, station: null, valid: false, relBearing: 90, bearingMag: 0, ident: null, nm: null };
  // Set by the owner before update(): the terrain (ft MSL) for line of sight, the true heading for
  // the ADF, the height of the ground under the aircraft for the markers.
  groundFt: ((lat: number, lon: number) => number) | null = null;
  headingTrue = 0;
  aglFt = 0;
  private markers: Marker[] = [];
  private losCache = new Map<string, { at: number; clear: boolean }>();
  private clock = 0;
  private dmeHeardFor = 0;
  private dmeLastNm: number | null = null;
  private dmeStation: Vor | null = null;
  private adfHeardFor = 0;

  constructor(private db: NavDb) {
    // Marker beacons. The FAA's CIFP does not carry them; an NDB that is a locator outer marker
    // (class "?O??") stands at an outer marker, as WATON does on the Paine Field ILS 16R.
    for (const n of db.ndbs ?? []) if ((n.class ?? "")[1] === "O") this.markers.push({ kind: "O", ident: n.id, lat: n.lat, lon: n.lon, elev: 0 });
  }

  // Line of sight from the aircraft to a station: the radio horizon (4/3 earth), and the terrain
  // between, sampled every so often and remembered for a second.
  private lineOfSight(pos: LatLon, altFt: number, st: LatLon & { elev?: number; id?: string }, dNm: number): boolean {
    const stElev = (st.elev ?? 0) + 30; // antenna
    const horizon = 1.23 * (Math.sqrt(Math.max(0, altFt - (st.elev ?? 0))) + Math.sqrt(30));
    if (dNm > horizon) return false;
    if (!this.groundFt || dNm < 2) return true;
    const key = `${st.id ?? ""}${st.lat.toFixed(3)}`;
    const c = this.losCache.get(key);
    if (c && this.clock - c.at < 1) return c.clear;
    let clear = true;
    const n = Math.min(24, Math.max(6, Math.round(dNm / 2)));
    for (let k = 1; k < n; k++) {
      const t = k / n;
      const lat = pos.lat + (st.lat - pos.lat) * t, lon = pos.lon + (st.lon - pos.lon) * t;
      const d1 = dNm * t, d2 = dNm * (1 - t);
      const lineFt = altFt + (stElev - altFt) * t - 0.663 * d1 * d2; // the ray, less the earth's bulge
      if (this.groundFt(lat, lon) > lineFt) {
        clear = false;
        break;
      }
    }
    this.losCache.set(key, { at: this.clock, clear });
    if (this.losCache.size > 64) this.losCache.clear();
    return clear;
  }

  update(radios: Radios, pos: LatLon, altFt: number, magVar: number, courses: number[], dt: number, powered: boolean) {
    this.clock += dt;
    for (let i = 0; i < 2; i++) this.updateNav(i, radios, pos, altFt, magVar, courses[i], dt, powered);
    this.updateDme(radios, pos, altFt, dt, powered);
    this.updateAdf(radios, pos, altFt, magVar, dt, powered);
    this.updateMarkers(radios, pos, altFt, dt, powered);
  }

  private updateNav(i: number, radios: Radios, pos: LatLon, altFt: number, magVar: number, course: number, dt: number, powered: boolean) {
    const r = this.rx[i];
    const mhz = radios.nav[i].active;
    // 108.10-111.95 with an odd tenth: localizer channels.
    const tenth = Math.round(mhz * 10) % 10;
    r.locFrequency = mhz < 112 && tenth % 2 === 1;
    const ok = powered && !radios.nav[i].failed;
    const all = ok ? this.db.onFrequency(mhz, pos) : [];
    // An ILS DME (TACAN class "I...", listed with the VORs under the localizer's ident) is not a bearing
    // station: it only gives the localizer its distance.
    const isIlsDme = (c: Vor | Localizer) => c.kind !== "ils" && /^I/.test(((c as Vor) as any).class ?? "");
    const candidates = all.filter((c) => !isIlsDme(c));
    let heard: Vor | Localizer | null = null;
    // Localizers that share a frequency (the two ends of one runway: KBFI I-BFI 14R and I-CHJ 32L on
    // 110.90) are interlocked so that only one transmits, the one for the runway in use. The receiver
    // hears the one whose front course the aircraft is on, else the nearest one in range.
    let heardScore = Infinity;
    for (const c of candidates) {
      const d = distance(pos, c);
      const isLoc = c.kind === "ils";
      let range: number;
      if (isLoc) {
        // Front or back course: 27 NM within 10 degrees of the course, 17 NM within 35.
        const loc = c as Localizer;
        const crsTrue = loc.course_true ?? norm360((loc.course_mag ?? 0) + (loc.var ?? magVar));
        const off = Math.abs(norm180(bearing(c, pos) - norm360(crsTrue + 180)));
        const offBack = Math.abs(norm180(bearing(c, pos) - crsTrue));
        const a = Math.min(off, offBack);
        range = a <= 10 ? 27 : a <= 35 ? 17 : 6;
      } else range = vorRange(c as Vor, altFt);
      if (d <= range && this.lineOfSight(pos, altFt, c as any, d)) {
        let score = d;
        if (isLoc) {
          const loc = c as Localizer;
          const crsTrue = loc.course_true ?? norm360((loc.course_mag ?? 0) + (loc.var ?? magVar));
          const offFront = Math.abs(norm180(bearing(c, pos) - norm360(crsTrue + 180)));
          score = offFront <= 35 ? offFront : 1000 + d;
        }
        if (score < heardScore) {
          heard = c;
          heardScore = score;
        }
        if (!isLoc) break;
      }
    }
    if (heard !== r.tuned) {
      r.tuned = heard;
      r.heardFor = 0;
      r.ident = null;
    }
    r.isLoc = !!heard && heard.kind === "ils";
    if (!heard) {
      r.valid = false;
      r.deviation = NaN;
      r.toFrom = null;
      r.gsValid = false;
      r.gsDev = NaN;
      r.dmeNm = null;
      r.locCourse = null;
      r.signal = 0;
      r.backCourse = false;
      return;
    }
    r.heardFor += dt;
    const dNm = distance(pos, heard);
    r.signal = Math.max(0.15, Math.min(1, 1.2 - dNm / 60));
    // The ident decodes once the Morse has been heard through: 4-10 s depending where the station
    // is in its cycle when first heard.
    const decodeAfter = 4 + 6 * hash(heard.id);
    if (r.heardFor > decodeAfter) r.ident = heard.id;
    const brgTrue = bearing(pos, heard);
    const stationVar = (heard as any).var ?? magVar;
    r.bearingTo = norm360(brgTrue - stationVar);
    r.radial = norm360(r.bearingTo + 180);
    r.dmeNm = null;
    if (heard.kind === "vor" && /DME|VORTAC|TACAN/.test((heard as Vor).type)) r.dmeNm = Math.hypot(dNm, (altFt - ((heard as any).elev ?? 0)) / FT_PER_NM);
    if (heard.kind === "ils") {
      const dme = all.find((c) => isIlsDme(c) && c.id === heard!.id);
      if (dme) r.dmeNm = Math.hypot(distance(pos, dme), (altFt - ((dme as any).elev ?? 0)) / FT_PER_NM);
    }
    if (r.isLoc) {
      const loc = heard as Localizer;
      const crs = loc.course_mag ?? norm360((loc.course_true ?? 0) - stationVar);
      r.locCourse = crs;
      // Angular deviation from the localizer centreline at the antenna (the far end of the runway).
      // Full scale (two dots) is half the course width, about 2.5 degrees.
      const fromLoc = norm360(bearing(heard, pos) - stationVar); // the aircraft's bearing from the antenna
      const back = norm360(crs + 180);
      // + when the aircraft is left of the approach course, seen inbound: the antenna looks outbound,
      // so clockwise from the reciprocal is the inbound pilot's left.
      let ang = norm180(fromLoc - back);
      const frontSide = Math.abs(ang) < 90;
      if (!frontSide) ang = -norm180(fromLoc - crs);
      r.backCourse = !frontSide;
      const halfWidth = (loc.width ?? 5) / 2;
      const inbound = norm180(course - crs);
      // The CDI reads correctly when the selected course is the front course.
      // Left of course: the course is to the right, a + deviation (fly right).
      let dev = (ang / halfWidth) * 2;
      if (Math.abs(inbound) > 90) dev = -dev;
      r.deviation = Math.max(-2.5, Math.min(2.5, dev));
      r.toFrom = null;
      r.valid = Math.abs(ang) < 35 || dNm < 10;
      // Glideslope: 0.7 degrees either side is full scale (two dots); received within 10 NM and
      // 8 degrees of the course.
      if (loc.gs_lat !== undefined && loc.gs_lon !== undefined && frontSide) {
        const gsPos = { lat: loc.gs_lat, lon: loc.gs_lon! };
        const dGs = distance(pos, gsPos) * FT_PER_NM;
        const h = altFt - (loc.gs_elev ?? 0);
        const angle = Math.atan2(h, dGs) / DEG;
        const gsAngle = loc.gs_angle ?? 3;
        r.gsDev = Math.max(-2.5, Math.min(2.5, ((gsAngle - angle) / 0.7) * 2));
        r.gsValid = dNm < 12 && Math.abs(norm180(bearing(gsPos, pos) - stationVar - back)) < 10 && !radios.nav[i].failed && !radios.nav[i].gsFailed;
      } else {
        r.gsValid = false;
        r.gsDev = NaN;
      }
    } else {
      r.locCourse = null;
      r.gsValid = false;
      r.gsDev = NaN;
      r.backCourse = false;
      // VOR: the deviation of the radial from the selected course, 10 degrees full scale (two dots),
      // TO/FROM, the flag in the ambiguity abeam the station and in the cone over it.
      let diff = norm180(r.radial - course);
      let toFrom: "TO" | "FROM" = "FROM";
      if (Math.abs(diff) > 90) {
        toFrom = "TO";
        diff = norm180(r.radial - norm360(course + 180));
      }
      const abeam = Math.abs(Math.abs(norm180(r.radial - course)) - 90) < 2.5;
      const cone = dNm < Math.max(0.3, ((altFt - ((heard as any).elev ?? 0)) / FT_PER_NM) * 0.8);
      r.toFrom = abeam || cone ? null : toFrom;
      let dev = (diff / 10) * 2;
      if (toFrom === "TO") dev = -dev;
      r.deviation = Math.max(-2.5, Math.min(2.5, -dev));
      r.valid = !cone;
    }
  }

  private updateDme(radios: Radios, pos: LatLon, altFt: number, dt: number, powered: boolean) {
    const d = this.dme;
    d.source = radios.dmeMode;
    if (radios.dmeMode !== "HOLD") radios.dmeHoldMhz = radios.nav[radios.dmeMode === "NAV1" ? 0 : 1].active;
    const mhz = radios.dmeMode === "HOLD" ? radios.dmeHoldMhz : radios.nav[radios.dmeMode === "NAV1" ? 0 : 1].active;
    d.mhz = mhz;
    let st: Vor | null = null;
    if (powered && mhz) {
      for (const c of this.db.onFrequency(mhz, pos)) {
        if (c.kind !== "vor" || !/DME|VORTAC|TACAN/.test(c.type)) continue;
        const loc = { lat: (c as any).dme_lat ?? c.lat, lon: (c as any).dme_lon ?? c.lon, elev: c.elev, id: c.id + "D" };
        const dn = distance(pos, loc);
        if (dn <= Math.min(199, vorRange(c, altFt) * 1.2) && this.lineOfSight(pos, altFt, loc, dn)) {
          st = c;
          break;
        }
      }
    }
    if (st !== this.dmeStation) {
      this.dmeStation = st;
      this.dmeHeardFor = 0;
      this.dmeLastNm = null;
      d.gsKt = null;
    }
    d.station = st;
    if (!st) {
      d.valid = false;
      d.searching = powered && mhz !== null;
      d.nm = null;
      d.ident = null;
      return;
    }
    this.dmeHeardFor += dt;
    // The interrogator searches, then locks (1-2 s); the ident comes every 30 s.
    d.searching = this.dmeHeardFor < 1.5;
    d.valid = !d.searching;
    const dn = distance(pos, { lat: (st as any).dme_lat ?? st.lat, lon: (st as any).dme_lon ?? st.lon });
    const nm = Math.hypot(dn, (altFt - (st.elev ?? 0)) / FT_PER_NM);
    if (this.dmeLastNm !== null && dt > 0) {
      const gs = Math.abs(this.dmeLastNm - nm) / (dt / 3600);
      d.gsKt = d.gsKt === null ? gs : d.gsKt + (gs - d.gsKt) * Math.min(1, dt / 3);
    }
    this.dmeLastNm = nm;
    d.nm = d.valid ? nm : null;
    d.ident = this.dmeHeardFor > 6 + 20 * hash(st.id + "dme") ? st.id : null;
  }

  private updateAdf(radios: Radios, pos: LatLon, altFt: number, magVar: number, dt: number, powered: boolean) {
    const a = this.adf;
    a.khz = radios.adfActive;
    let st: Ndb | null = null;
    if (powered) {
      for (const n of this.db.ndbs ?? []) {
        if (Math.abs(n.freq - radios.adfActive) > 0.25) continue;
        const dn = distance(pos, n);
        // Low and medium frequencies follow the ground: no line-of-sight limit, only range.
        if (dn <= ndbRange(n) && (!st || dn < distance(pos, st))) st = n;
      }
    }
    if (st !== a.station) this.adfHeardFor = 0;
    a.station = st;
    this.adfHeardFor += dt;
    a.nm = st ? distance(pos, st) : null;
    const pointing = radios.adfMode === "ADF" || radios.adfMode === "ADF/BFO";
    a.valid = !!st && pointing && this.adfHeardFor > 1;
    a.ident = st && this.adfHeardFor > 8 ? st.id : null;
    if (a.valid && st) {
      const brgTrue = bearing(pos, st);
      a.bearingMag = norm360(brgTrue - magVar);
      // The needle swings to the bearing with the receiver's damping.
      const target = norm360(brgTrue - this.headingTrue);
      a.relBearing = norm360(a.relBearing + norm180(target - a.relBearing) * Math.min(1, dt / 0.8));
    } else {
      // ANT mode, or no signal: the pointer parks at 90 degrees.
      a.relBearing = norm360(a.relBearing + norm180(90 - a.relBearing) * Math.min(1, dt / 1.5));
    }
    void altFt;
  }

  private updateMarkers(radios: Radios, pos: LatLon, altFt: number, dt: number, powered: boolean) {
    let kind: Marker["kind"] | null = null;
    if (powered) {
      for (const m of this.markers) {
        const agl = Math.max(0, altFt - (this.groundFt ? this.groundFt(m.lat, m.lon) : m.elev));
        if (agl > 6000) continue;
        const dFt = distance(pos, m) * FT_PER_NM;
        // The fan marker's beam: about as wide along the course as the height (an OM lasts ~12 s at
        // 120 kt from 1,000 ft), wider across it; wider again with HI SENS. [EST]
        const k = radios.markerHiSens ? 1.6 : 1.0;
        if (dFt <= Math.max(500, agl * k)) {
          kind = m.kind;
          break;
        }
      }
    }
    const mk = this.marker;
    if (kind !== mk.kind) {
      mk.kind = kind;
      mk.since = 0;
      // A muted marker un-mutes at the next one.
      if (kind && radios.markerAudio === "muted") radios.markerAudio = "on";
    }
    mk.since = (mk.since ?? 0) + dt;
    mk.keyed = !!kind && markerKeyed(kind, mk.since);
  }
}

// The marker keying (ICAO Annex 10): outer 400 Hz, two dashes a second; middle 1300 Hz, alternate
// dots and dashes; inner 3000 Hz, six dots a second.
export function markerKeyed(kind: "O" | "M" | "I", t: number): boolean {
  if (kind === "O") return t % 0.5 < 0.375;
  if (kind === "I") return t % (1 / 6) < 1 / 12;
  // Middle: dot (0.1 s), gap, dash (0.3 s), gap: about 95 pairs a minute.
  const p = t % 0.63;
  return p < 0.1 || (p > 0.2 && p < 0.5);
}

// The GPS deviation scale in dots from cross-track and the full-scale (two-dot) value.
export function gpsDots(xtkNm: number, fullScaleNm: number): number {
  return Math.max(-2.5, Math.min(2.5, (-xtkNm / fullScaleNm) * 2));
}
