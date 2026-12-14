// The engine and airframe data as the GEA 71 and the ECUs report it to the displays: what each
// gauge shows, whether it is valid, the gauge markings (AFM 2.5, Rev 4), the fuel totaliser and the
// aircraft's total service time.
//
// The ECUs report load, RPM, fuel flow, oil, coolant and gearbox: with ENGINE MASTER off they are
// unpowered and those gauges are crossed out (amber X). The airframe sensors (fuel quantity and
// temperature, volts, amps) stay valid while the avionics are powered. [EST for the latter]
import type { Sys } from "../sys/contracts";
import { P } from "./palette";

export interface Band {
  from: number;
  to: number;
  color: string;
}
export interface GaugeDef {
  min: number;
  max: number;
  bands: Band[];
  // Coloured only to here (fuel quantity: the frame runs to 15, the bands to 14).
  coloredTo?: number;
}
const G = P.green, Y = P.yellow, R = P.red;
// Bands per AFM Rev 4 section 2.5; scales fitted to the guide's screenshots.
export const GAUGES = {
  load: { min: 0, max: 100, bands: [{ from: 0, to: 92, color: G }, { from: 92, to: 100, color: Y }] },
  rpm: { min: 0, max: 3000, bands: [{ from: 0, to: 2100, color: G }, { from: 2100, to: 2300, color: Y }, { from: 2300, to: 3000, color: R }] },
  oilPress: { min: 0, max: 6.8, bands: [{ from: 0, to: 0.9, color: R }, { from: 0.9, to: 2.5, color: Y }, { from: 2.5, to: 6.0, color: G }, { from: 6.0, to: 6.5, color: Y }, { from: 6.5, to: 6.8, color: R }] },
  oilTemp: { min: -40, max: 155, bands: [{ from: -40, to: -30, color: R }, { from: -30, to: 50, color: Y }, { from: 50, to: 135, color: G }, { from: 135, to: 140, color: Y }, { from: 140, to: 155, color: R }] },
  coolant: { min: -40, max: 140, bands: [{ from: -40, to: -30, color: R }, { from: -30, to: 60, color: Y }, { from: 60, to: 100, color: G }, { from: 100, to: 105, color: Y }, { from: 105, to: 140, color: R }] },
  gearbox: { min: -40, max: 155, bands: [{ from: -40, to: -30, color: R }, { from: -30, to: 35, color: Y }, { from: 35, to: 115, color: G }, { from: 115, to: 120, color: Y }, { from: 120, to: 155, color: R }] },
  // Fuel temperature: the AFM's -25/-20/55/60 limits. (The guide's screenshot shows the lower amber
  // band running to about +5 C; the AFM is followed here.) Scale fitted so 55 and 60 fall where the
  // screenshot has them.
  fuelTemp: { min: -40, max: 85, bands: [{ from: -40, to: -25, color: R }, { from: -25, to: -20, color: Y }, { from: -20, to: 55, color: G }, { from: 55, to: 60, color: Y }, { from: 60, to: 85, color: R }] },
  fuelQty: { min: 0, max: 15, coloredTo: 14, bands: [{ from: 0, to: 1, color: R }, { from: 1, to: 14, color: G }] },
  volts: { min: 23, max: 33, bands: [{ from: 23, to: 24.1, color: R }, { from: 24.1, to: 25, color: Y }, { from: 25, to: 30, color: G }, { from: 30, to: 32, color: Y }, { from: 32, to: 33, color: R }] },
  amps: { min: 0, max: 80, bands: [{ from: 0, to: 60, color: G }, { from: 60, to: 70, color: Y }, { from: 70, to: 80, color: R }] },
} satisfies Record<string, GaugeDef>;

// The level a value sits in: "normal" (green or uncoloured), "caution" (amber), "warning" (red).
export type Level = "normal" | "caution" | "warning";
export function levelOf(def: GaugeDef, v: number): Level {
  for (const b of def.bands) {
    const inside = v >= b.from && (v < b.to || (b.to === def.max && v <= b.to));
    if (inside) return b.color === R ? "warning" : b.color === Y ? "caution" : "normal";
  }
  if (v < def.min) return def.bands[0]?.color === R ? "warning" : def.bands[0]?.color === Y ? "caution" : "normal";
  if (v > def.max) {
    const last = def.bands[def.bands.length - 1];
    return last?.color === R ? "warning" : last?.color === Y ? "caution" : "normal";
  }
  return "normal";
}
export function levelColor(l: Level, normal: string = P.white): string {
  return l === "warning" ? P.red : l === "caution" ? P.yellow : normal;
}

export interface EngineReadings {
  ecuValid: boolean; // load, RPM, fuel flow, oil, coolant, gearbox
  airframeValid: boolean; // fuel quantity and temperature, volts, amps
  load: number; // %
  rpm: number;
  fuelFlow: number; // gal/h
  oilTemp: number;
  oilPress: number;
  coolant: number;
  gearbox: number;
  fuelTempL: number;
  fuelTempR: number;
  fuelQtyL: number; // indicated, gal (no more than 14)
  fuelQtyR: number;
  volts: number;
  amps: number;
}

const STORE = "nxi-sim-eis-v1";

export class EngineData {
  r: EngineReadings = {
    ecuValid: false, airframeValid: false, load: 0, rpm: 0, fuelFlow: 0, oilTemp: 0, oilPress: 0, coolant: 0, gearbox: 0,
    fuelTempL: 0, fuelTempR: 0, fuelQtyL: 0, fuelQtyR: 0, volts: 0, amps: 0,
  };
  // The fuel totaliser: set by the pilot, then counts the fuel flow down. It never reads the tanks.
  remain = 28;
  used = 0;
  serviceHours = 1842.6;
  private ecuOnFor = 0;
  private ecuOffFor = 99;
  private sloshL = 0;
  private sloshR = 0;
  private saveAt = 0;

  constructor(private sys: Sys) {
    try {
      const d = JSON.parse(localStorage.getItem(STORE) ?? "null");
      if (d) {
        this.remain = d.remain ?? this.remain;
        this.used = d.used ?? this.used;
        this.serviceHours = d.hours ?? this.serviceHours;
      }
    } catch {
      /* first visit */
    }
  }
  // Usable fuel when full (both tanks): 28 standard, 39 long range.
  capacity(): number {
    return 2 * (this.sys.sim.get("TankCapacity") || 14);
  }
  resetTotaliser() {
    this.remain = this.capacity();
    this.used = 0;
    this.save();
  }
  adjust(gal: number) {
    this.remain = Math.max(0, Math.min(this.capacity(), Math.round((this.remain + gal) * 10) / 10));
    this.save();
  }
  // On a new scenario the totaliser is set to what is on board, as a pilot would after fuelling.
  setFromTanks() {
    const s = this.sys.sim;
    this.remain = Math.round((s.get("FuelLeft") + s.get("FuelRight") + s.get("FuelAuxLeft") + s.get("FuelAuxRight")) * 10) / 10;
    this.used = 0;
    this.save();
  }
  private save() {
    try {
      localStorage.setItem(STORE, JSON.stringify({ remain: this.remain, used: this.used, hours: this.serviceHours }));
    } catch {
      /* private mode */
    }
  }
  // Endurance at the present fuel flow, hours; null with no flow.
  endurance(): number | null {
    const ff = this.r.ecuValid ? this.r.fuelFlow : 0;
    return ff > 0.3 ? this.remain / ff : null;
  }

  update(dt: number) {
    const s = this.sys;
    const sim = s.sim;
    // The GEA 71 and GIA 1 are on the essential bus (ENG INST breaker): the engine data needs only the
    // ELECTRIC MASTER.
    const powered = s.power.on;
    // The ECU data: valid about 1.5 s after the ECUs power up; after ENGINE MASTER OFF the data
    // stays a few seconds (RPM running down, OIL PRES and ALTN FAIL back) before the X. [EST]
    const ecu = sim.get("EcuPowered") > 0.5;
    if (ecu) {
      this.ecuOnFor += dt;
      this.ecuOffFor = 0;
    } else {
      this.ecuOffFor += dt;
      this.ecuOnFor = 0;
    }
    const r = this.r;
    r.ecuValid = powered && ((ecu && this.ecuOnFor > 1.5) || (!ecu && this.ecuOffFor < 4 && r.ecuValid));
    r.airframeValid = powered;
    r.load = Math.max(0, sim.get("EngLoad"));
    r.rpm = Math.max(0, sim.get("EngRpm"));
    r.fuelFlow = Math.max(0, sim.get("FuelFlow"));
    r.oilTemp = sim.get("OilTemp");
    r.oilPress = Math.max(0, sim.get("OilPress"));
    r.coolant = sim.get("Coolant");
    r.gearbox = sim.get("Gearbox");
    r.fuelTempL = sim.get("FuelTemp");
    r.fuelTempR = sim.get("FuelTempR");
    // The instructor's high readings (a hot day's fuel, a failing oil cooler) for the temperature
    // warnings the flight model does not reach by itself (Appendix A: L/R FUEL TEMP, OIL TEMP).
    const hot = (s.ext.engHigh ?? {}) as { fuelL?: boolean; fuelR?: boolean; oil?: boolean };
    if (hot.fuelL) r.fuelTempL = Math.max(r.fuelTempL, 64);
    if (hot.fuelR) r.fuelTempR = Math.max(r.fuelTempR, 64);
    if (hot.oil) r.oilTemp = Math.max(r.oilTemp, 145);
    // Capacitance probes calibrated level: a sideslip or a taxi turn moves the fuel and the reading.
    const slip = sim.get("Slip");
    const turning = sim.get("OnGround") > 0.5 ? sim.get("YawRate") * Math.min(1, sim.get("GroundSpeedKt") / 15) * 0.01 : 0;
    const k = Math.min(1, dt / 2.5);
    this.sloshL += (-(slip + turning) * 5 - this.sloshL) * k;
    this.sloshR += ((slip + turning) * 5 - this.sloshR) * k;
    const qL = sim.get("FuelLeft"), qR = sim.get("FuelRight");
    r.fuelQtyL = Math.max(0, Math.min(14, qL + (qL > 0.3 ? this.sloshL : 0)));
    r.fuelQtyR = Math.max(0, Math.min(14, qR + (qR > 0.3 ? this.sloshR : 0)));
    r.volts = sim.get("BusVolts");
    r.amps = sim.get("AltAmps");
    // The totaliser counts the fuel flow the ECU reports.
    if (r.ecuValid && r.fuelFlow > 0 && dt > 0) {
      const burn = (r.fuelFlow * dt) / 3600;
      this.remain = Math.max(0, this.remain - burn);
      this.used += burn;
    }
    // Total service: flight time.
    if (powered && sim.get("OnGround") < 0.5) this.serviceHours += dt / 3600;
    this.saveAt += dt;
    if (this.saveAt > 10) {
      this.saveAt = 0;
      this.save();
    }
  }
}
