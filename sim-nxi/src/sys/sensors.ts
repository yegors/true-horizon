// The aircraft's sensors as the G1000's LRUs report them: the GRS (AHRS), the GDC (air data), the
// GPS receivers in the GIAs, and the GEA (engine). Each reads the simulator's truth and adds what the
// real unit adds: alignment time at power-on, lag, the altimeter setting, failure.
import { SimCore } from "../sim/core";
import { norm360, clamp } from "../nav/geo";

export interface AirData {
  valid: boolean;
  ias: number; // kt
  tas: number;
  iasTrend: number; // kt in 6 s
  altPressure: number; // ft, 29.92
  alt: number; // ft, indicated with the altimeter setting
  altTrend: number; // ft in 6 s
  vs: number; // ft/min
  oat: number; // deg C
  isaDev: number;
  densityAlt: number;
}
export interface Attitude {
  valid: boolean;
  aligning: boolean;
  pitch: number;
  roll: number;
  heading: number; // magnetic
  headingValid: boolean;
  turnRate: number; // deg/s, right positive
  slip: number; // g, ball right positive
  load: number;
}
export interface GpsFix {
  valid: boolean;
  lat: number;
  lon: number;
  altFt: number; // GPS altitude (geometric, MSL)
  gs: number;
  track: number; // true
  trackMag: number;
  magVar: number;
  sbas: boolean;
  dr: boolean; // dead reckoning
  acquiring: boolean;
  hfom: number; // m
  vfom: number;
  sats: number;
}

export interface SensorFailures {
  ahrs: boolean;
  adc: boolean;
  gps: boolean;
  magnetometer: boolean;
  pitot: boolean;
  static: boolean;
  sbas: boolean;
  oat: boolean; // the OAT probe (amber X over OAT)
  xpdr: boolean; // the transponder link (XPDR FAIL)
}

// Pressure altitude to indicated with a Kollsman setting (inHg).
export function indicatedAlt(pressureAltFt: number, baroInHg: number): number {
  // Static pressure at this pressure altitude, then the height in an atmosphere whose sea level is the setting.
  const p = 29.9213 * Math.pow(1 - 6.8755856e-6 * pressureAltFt, 5.2558797);
  return (1 - Math.pow(p / baroInHg, 0.190263)) * 145366.45;
}

export class Sensors {
  air: AirData = { valid: false, ias: 0, tas: 0, iasTrend: 0, altPressure: 0, alt: 0, altTrend: 0, vs: 0, oat: 15, isaDev: 0, densityAlt: 0 };
  att: Attitude = { valid: false, aligning: true, pitch: 0, roll: 0, heading: 0, headingValid: false, turnRate: 0, slip: 0, load: 1 };
  gps: GpsFix = { valid: false, lat: 0, lon: 0, altFt: 0, gs: 0, track: 0, trackMag: 0, magVar: 0, sbas: false, dr: false, acquiring: true, hfom: 99, vfom: 99, sats: 0 };
  fail: SensorFailures = { ahrs: false, adc: false, gps: false, magnetometer: false, pitot: false, static: false, sbas: false, oat: false, xpdr: false };
  baro = 29.92; // inHg
  baroStd = false;
  // Seconds since the system was powered: the AHRS aligns, the GPS acquires.
  poweredFor = 0;
  private iasHist: number[] = [];
  private altHist: number[] = [];
  private frozenIas = NaN;
  private frozenPress = NaN;
  private lastFix = { lat: 0, lon: 0 };
  drFor = 0;
  // Whether the flight phase lets the system dead-reckon (en route or oceanic); the app wires it to the FMS.
  drAllowed: () => boolean = () => true;
  // Dead reckoning keeps the course deviation for its first 20 minutes (PG p243).
  drDeviation(): boolean {
    return this.gps.dr && this.drFor < 20 * 60;
  }
  // Power-up: the air data computer is valid after its self test, the AHRS aligns, the GPS
  // receivers acquire. Times from the system's power-on (the PFD's splash takes the first 8 s). [EST]
  adcInitSeconds = 16;
  ahrsAlignSeconds = 40;
  gpsAcquireSeconds = 35;
  oatValid = true;
  onGround = true;

  update(sim: SimCore, dt: number, powered: boolean) {
    if (!powered) {
      this.poweredFor = 0;
      this.att.valid = this.air.valid = this.gps.valid = false;
      this.att.aligning = true;
      this.gps.acquiring = true;
      return;
    }
    this.poweredFor += dt;
    const s = sim;
    const magVar = s.get("MagVar");

    // Air data.
    const ad = this.air;
    ad.valid = !this.fail.adc && this.poweredFor >= this.adcInitSeconds;
    this.oatValid = ad.valid && !this.fail.oat;
    this.onGround = s.get("OnGround") > 0.5;
    if (this.fail.pitot) {
      if (isNaN(this.frozenIas)) this.frozenIas = s.get("Ias");
    } else this.frozenIas = NaN;
    if (this.fail.static) {
      if (isNaN(this.frozenPress)) this.frozenPress = s.get("PressureAltFt");
    } else this.frozenPress = NaN;
    const press = isNaN(this.frozenPress) ? s.get("PressureAltFt") : this.frozenPress;
    // A blocked pitot with a working static reads as an altimeter: the trapped pressure against the static.
    let ias = isNaN(this.frozenIas) ? s.get("Ias") : this.frozenIas;
    if (!isNaN(this.frozenIas)) ias = Math.max(0, this.frozenIas + (press - (this.blockedAt ?? press)) * 0.012);
    if (isNaN(this.frozenIas)) this.blockedAt = undefined;
    else if (this.blockedAt === undefined) this.blockedAt = press;
    ad.ias = ias < 20 ? ias : ias; // The tape shows nothing below 20 kt.
    ad.tas = s.get("Tas");
    ad.altPressure = press;
    ad.alt = this.baroStd ? press : indicatedAlt(press, this.baro);
    ad.oat = s.get("OatC");
    ad.isaDev = ad.oat - (15 - 1.98 * press / 1000);
    ad.densityAlt = s.get("DensityAltFt");
    // Vertical speed from the static, with the instrument's own lag (about 1 s).
    const vsTrue = this.fail.static ? 0 : s.get("VerticalFpm");
    ad.vs += (vsTrue - ad.vs) * Math.min(1, dt / 0.8);
    // Trends: where the speed and the altitude will be in 6 s at their rate now (smoothed over ~1.5 s).
    this.iasHist.push(ias);
    this.altHist.push(ad.alt);
    const keep = Math.max(2, Math.round(1.5 / Math.max(dt, 1e-3)));
    while (this.iasHist.length > keep) this.iasHist.shift();
    while (this.altHist.length > keep) this.altHist.shift();
    const span = (this.iasHist.length - 1) * dt;
    const iasRate = span > 0 ? (this.iasHist[this.iasHist.length - 1] - this.iasHist[0]) / span : 0;
    ad.iasTrend += (iasRate * 6 - ad.iasTrend) * Math.min(1, dt / 0.6);
    ad.altTrend = ad.vs / 10;

    // Attitude: the AHRS aligns for its first seconds on the ground, while the aircraft is still.
    const at = this.att;
    at.aligning = !this.fail.ahrs && this.poweredFor < this.ahrsAlignSeconds;
    // One AHRS, one ADC: without GPS the AHRS needs air data; losing both invalidates it.
    at.valid = !this.fail.ahrs && !at.aligning && !(this.fail.gps && this.fail.adc);
    at.pitch = s.get("Pitch");
    at.roll = s.get("Bank");
    // Without the magnetometer, heading stays valid on the ground but not in the air.
    at.headingValid = at.valid && !(this.fail.magnetometer && !this.onGround);
    at.heading = norm360(s.get("HeadingTrue") - magVar);
    at.turnRate = s.get("TurnRate") + s.get("YawRate") * 0 ;
    at.turnRate = clamp(s.get("YawRate"), -20, 20);
    at.slip = s.get("Slip");
    at.load = s.get("Load");

    // GPS.
    const g = this.gps;
    g.acquiring = this.poweredFor < this.gpsAcquireSeconds;
    const lat = s.get("Latitude"), lon = s.get("Longitude");
    g.magVar = magVar;
    if (this.fail.gps && !g.acquiring && !this.drAllowed()) {
      // Dead reckoning works only en route and oceanic (PG p243): elsewhere the position is simply lost.
      g.dr = false;
      g.valid = false;
      g.sats = 0;
      this.drFor = 0;
      return;
    }
    if (this.fail.gps && !g.acquiring) {
      // Dead reckoning from the last fix with heading and true airspeed (and the last known wind: none).
      if (g.valid || !g.dr) {
        g.dr = true;
        this.drFor = 0;
      }
      this.drFor += dt;
      g.valid = false;
      const trk = (at.heading + magVar) * Math.PI / 180;
      const nm = ad.tas * dt / 3600;
      this.lastFix.lat += nm * Math.cos(trk) / 60;
      this.lastFix.lon += nm * Math.sin(trk) / (60 * Math.cos(this.lastFix.lat * Math.PI / 180));
      g.lat = this.lastFix.lat;
      g.lon = this.lastFix.lon;
      g.gs = ad.tas;
      g.track = norm360(at.heading + magVar);
      g.trackMag = at.heading;
      g.sats = 0;
      return;
    }
    g.dr = false;
    g.valid = !g.acquiring && !this.fail.gps;
    g.sbas = g.valid && !this.fail.sbas && this.poweredFor > this.gpsAcquireSeconds + 20;
    g.lat = lat;
    g.lon = lon;
    this.lastFix = { lat, lon };
    g.altFt = s.get("AltitudeFt");
    g.gs = s.get("GroundSpeedKt");
    g.track = g.gs > 2 ? s.get("TrackTrue") : s.get("HeadingTrue");
    g.trackMag = norm360(g.track - magVar);
    g.hfom = g.sbas ? 1.8 : 6.5;
    g.vfom = g.sbas ? 2.6 : 11;
    g.sats = g.valid ? 11 : Math.min(11, Math.floor(this.poweredFor / 4));
  }
  private blockedAt?: number;
}
