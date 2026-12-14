// What the pilot selects for the flight: the bugs, the minimums, the timer, the V-speeds, and the
// unit and display options the PFD offers. Shared by both displays and the autopilot.
import { norm360 } from "../nav/geo";

export interface VSpeed {
  name: string; // as the References window lists them: GLIDE, Vr, Vx, Vy
  letter: string; // on the bug: G, R, X, Y
  kt: number;
  factory: number;
  on: boolean;
}

export type MinimumsSource = "OFF" | "BARO" | "TEMP COMP";
export type WindMode = "OFF" | "OPTN 1" | "OPTN 2" | "OPTN 3";
export type BearingSource = "OFF" | "NAV1" | "NAV2" | "GPS" | "ADF";
export type HsiFormat = "360" | "ARC";
export type PfdMapLayout = "OFF" | "INSET" | "HSI" | "TFC";

// DA40 NG AFM (Doc 6.01.15) speeds at the maximum take-off mass: rotation 67 (flaps T/O), best
// rate of climb 72, best glide 88. Vx is not tabulated in the AFM. [EST] 68.
export function factoryVspeeds(): VSpeed[] {
  return [
    { name: "GLIDE", letter: "G", kt: 88, factory: 88, on: false },
    { name: "Vr", letter: "R", kt: 67, factory: 67, on: false },
    { name: "Vx", letter: "X", kt: 68, factory: 68, on: false },
    { name: "Vy", letter: "Y", kt: 72, factory: 72, on: false },
  ];
}

// Settings the system keeps through a power cycle (the SVT softkeys, the PFD options).
const KEEP = "nxi-pfd-refs-v1";
const KEPT = ["svtTerrain", "svtPathways", "svtHdgLbl", "svtAptSign", "windMode", "bearing", "dmeWindow", "baroUnits", "altUnitsMeters", "mapLayout"] as const;

export class Refs {
  selectedAltitude = 5000;
  selectedHeading = 360;
  selectedCourse = [360, 360]; // NAV1, NAV2 (OBS on VOR/LOC); the GPS course comes from the flight plan or OBS
  gpsObsCourse = 360;
  selectedVs = 0; // fpm, autopilot reference
  selectedIas = 90; // kt, FLC reference
  selectedPitch = 0; // deg, PIT reference
  baroUnits: "IN" | "HPA" = "IN";
  // Minimums (References window): reset to OFF at every power-up.
  minimumsSource: MinimumsSource = "OFF";
  minimumsFt = 0;
  minimumsTempC = 0; // TEMP COMP: the airport temperature
  minimumsAirportElevFt = 0; // TEMP COMP: the destination's elevation (the correction is from there)
  minimumsAirport = ""; // TEMP COMP: the destination's ident
  vspeeds: VSpeed[] = factoryVspeeds();
  // The generic timer (Timer/References window): counts up or down.
  timerRunning = false;
  timerSeconds = 0;
  timerDown = false;
  timerStart = 0; // the value set for counting down
  timerStopped = false; // stopped after running: the window offers Reset?
  timerShown = false; // the TMR readout in the bottom bar once the timer has been used
  // PFD options.
  windMode: WindMode = "OFF";
  bearing: [BearingSource, BearingSource] = ["OFF", "OFF"];
  dmeWindow = false;
  hsiFormat: HsiFormat = "360";
  mapLayout: PfdMapLayout = "OFF";
  get insetMap() {
    return this.mapLayout === "INSET" || this.mapLayout === "TFC";
  }
  set insetMap(v: boolean) {
    this.mapLayout = v ? "INSET" : this.mapLayout === "HSI" ? "HSI" : "OFF";
  }
  get hsiMap() {
    return this.mapLayout === "HSI";
  }
  set hsiMap(v: boolean) {
    this.mapLayout = v ? "HSI" : this.mapLayout === "HSI" ? "OFF" : this.mapLayout;
  }
  // SVT (PFD Opt > SVT): Terrain is the master; the other three need it on.
  svtTerrain = true;
  svtPathways = true;
  svtHdgLbl = true;
  svtAptSign = true;
  get svt() {
    return this.svtTerrain;
  }
  set svt(v: boolean) {
    this.svtTerrain = v;
  }
  altUnitsMeters = false;
  tempUnits: "C" | "F" = "C";
  // Altitude alerting state (pfdx/alerter.ts runs it).
  altAlertState: "none" | "within1000" | "within200" | "captured" | "deviation" = "none";
  altAlertFlashUntil = 0;

  constructor() {
    this.load();
  }
  load() {
    try {
      const raw = typeof localStorage !== "undefined" ? localStorage.getItem(KEEP) : null;
      if (!raw) return;
      const o = JSON.parse(raw);
      for (const k of KEPT) if (o[k] !== undefined) (this as any)[k] = o[k];
    } catch {
      /* nothing kept yet */
    }
  }
  save() {
    try {
      const o: Record<string, unknown> = {};
      for (const k of KEPT) o[k] = (this as any)[k];
      localStorage.setItem(KEEP, JSON.stringify(o));
    } catch {
      /* storage refused */
    }
  }
  // Power-up: the V-speeds return to their defaults with every bug off, the minimums go off, the
  // timer stops. The SVT softkeys and the other PFD options are kept.
  powerUpReset() {
    this.vspeeds = factoryVspeeds();
    this.minimumsSource = "OFF";
    this.minimumsFt = 0;
    this.timerRunning = false;
    this.timerSeconds = 0;
    this.timerDown = false;
    this.timerStopped = false;
    this.timerShown = false;
    this.altAlertState = "none";
    this.altAlertFlashUntil = 0;
  }

  bumpHeading(delta: number) {
    this.selectedHeading = norm360(this.selectedHeading - 1 + delta) + 1;
  }
  syncHeading(h: number) {
    this.selectedHeading = norm360(Math.round(h) - 1) + 1;
  }
  bumpAlt(delta: number) {
    this.selectedAltitude = Math.max(-1000, Math.min(50000, this.selectedAltitude + delta));
  }
  // The ALT knob (PG p51): the large knob 1,000 ft, the small 100 ft; with the metric readouts on,
  // 500 m and 50 m. A value off the step (the MDA, a metric value in feet) goes to the next step in
  // the turn's direction. A minimums altitude set in the References window is a stop on the way.
  stepAlt(clicks: number, large: boolean, stopFt: number | null) {
    const metric = this.altUnitsMeters;
    const k = metric ? 0.3048 : 1; // feet -> display units
    const step = metric ? (large ? 500 : 50) : large ? 1000 : 100;
    const fine = metric ? 50 : 100;
    const before = this.selectedAltitude;
    let v = before * k;
    const d = Math.sign(clicks);
    for (let i = 0; i < Math.abs(clicks); i++) {
      if (large) v = Math.round(v / fine) * fine + d * step;
      else {
        const onGrid = Math.abs(v / step - Math.round(v / step)) < 1e-6;
        v = onGrid ? Math.round(v / step) * step + d * step : (d > 0 ? Math.ceil(v / step) : Math.floor(v / step)) * step;
      }
    }
    let next = metric ? v / k : Math.round(v);
    if (stopFt !== null && Math.abs(before - stopFt) > 0.5 && (next - stopFt) * (before - stopFt) < 0) next = stopFt;
    this.selectedAltitude = Math.max(-1000, Math.min(50000, next));
  }
  vspeed(name: string) {
    return this.vspeeds.find((v) => v.name.toLowerCase() === name.toLowerCase());
  }
  tick(dt: number) {
    if (!this.timerRunning) return;
    if (this.timerDown) {
      this.timerSeconds -= dt;
      if (this.timerSeconds <= 0) {
        // Counting down past zero, the timer counts up again.
        this.timerSeconds = -this.timerSeconds;
        this.timerDown = false;
      }
    } else this.timerSeconds += dt;
  }
}
