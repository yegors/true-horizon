// Builds the systems and the two displays, runs the loop, and holds the stubs that the real
// modules replace as they register (ext.*). One `App` is the whole aircraft.
import { SimCore } from "./sim/core";
import { NavDb } from "./nav/navdb";
import { Sensors } from "./sys/sensors";
import { Radios } from "./sys/radios";
import { Refs } from "./sys/refs";
import { Settings } from "./sys/settings";
import { loadEquipment } from "./sys/equipment";
import { NavReceivers, CdiSource } from "./sys/nav";
import type { Sys, FmsApi, AfcsApi, AlertsApi, AudioApi, GpsGuidance, FlightPlanView, Alert, AlertLevel } from "./sys/contracts";
import type { GduEvent } from "./gdu/events";
import { Pfd } from "./pfd/pfd";
import { Mfd } from "./mfd/mfd";

export function emptyGuidance(): GpsGuidance {
  return {
    active: false, fromIdent: null, toIdent: null, to: null, dtk: 0, dis: 0, brg: 0, xtk: 0, toFrom: null, phase: "ENR",
    fullScaleNm: 2, obs: false, susp: false, directTo: false, rollSteering: 0, couplable: false, headingLeg: null,
    vnav: null, glidepath: null, approachActive: false, approachType: null, approachLocFrequency: null, approachVlocCourse: null,
    autoSlewToLoc: false, nextDtk: null, turnInSeconds: null, timeToTod: null, destination: null, destinationDis: 0, eteDest: 0,
  };
}

class StubFms implements FmsApi {
  guidance = emptyGuidance();
  private empty: FlightPlanView = { name: "", legs: [], activeIndex: -1, fromIndex: -1, approachLoaded: null, directTo: null, missedActive: false, version: 0 };
  plan() {
    return this.empty;
  }
  update() {}
  directTo() {}
  cancelDirectTo() {}
  toggleObs() {}
  activateMissed() {}
}
class StubAfcs implements AfcsApi {
  ann = { lateralActive: "", lateralArmed: "", verticalActive: "", verticalArmed: [], verticalRef: "", apState: "off" as const, lateralFlash: "none" as const, verticalFlash: "none" as const, apFlash: false, fdOn: false, cws: false, trimAnnunciation: null, maxSpeed: false };
  fdCommand = null;
  servos = { engaged: false, bank: 0, pitch: 0 };
  key() {}
  update() {}
}
export class SimpleAlerts implements AlertsApi {
  active: Alert[] = [];
  annunciations() {
    const order = { warning: 0, caution: 1, advisory: 2, message: 3 };
    return this.active.filter((a) => a.level !== "message").sort((a, b) => Number(a.ack) - Number(b.ack) || order[a.level] - order[b.level] || b.since - a.since);
  }
  messages() {
    return this.active.filter((a) => a.level === "message");
  }
  unacknowledged(): AlertLevel | null {
    for (const l of ["warning", "caution", "advisory", "message"] as AlertLevel[]) if (this.active.some((a) => a.level === l && !a.ack)) return l;
    return null;
  }
  acknowledge() {
    for (const a of this.active) a.ack = true;
  }
  update() {}
  post(id: string, text: string, level: AlertLevel) {
    const a = this.active.find((x) => x.id === id);
    if (a) {
      a.text = text;
      return;
    }
    this.active.push({ id, text, level, ack: false, since: performance.now() });
  }
  clear(id: string) {
    this.active = this.active.filter((a) => a.id !== id);
  }
}
class StubAudio implements AudioApi {
  enabled = true;
  tone() {}
  stopTone() {}
  say() {}
}

export class App {
  sys: Sys;
  pfd!: Pfd;
  mfd!: Mfd;
  // Modules that run every frame, in order, before the simulator steps (they read sensors and set controls).
  updaters: ((dt: number) => void)[] = [];
  // ... and after it (they read the new state).
  afterStep: ((dt: number) => void)[] = [];
  paused = false;
  timeScale = 1;
  simTime = 0;
  startUtc = Date.now();

  constructor(public sim: SimCore, db: NavDb) {
    const settings = new Settings();
    settings.load();
    const self = this;
    const cdi = {
      source: "GPS" as CdiSource,
      set(s: CdiSource) {
        this.source = s;
        // The NAV tuning box follows the CDI.
        if (s !== "GPS") self.sys.radios.navTuned = s === "NAV1" ? 0 : 1;
      },
      cycle() {
        this.set(this.source === "GPS" ? "NAV1" : this.source === "NAV1" ? "NAV2" : "GPS");
      },
    };
    this.sys = {
      sim,
      equipment: loadEquipment(),
      db,
      sensors: new Sensors(),
      radios: new Radios(),
      refs: new Refs(),
      settings,
      nav: new NavReceivers(db),
      fms: new StubFms(),
      afcs: new StubAfcs(),
      alerts: new SimpleAlerts(),
      audio: new StubAudio(),
      cdi,
      power: { on: true, avionics: true, bootedAt: 0, mfdReady: true, pfdReady: true },
      time: { utc: new Date(), sim: 0 },
      traffic: [],
      ext: { pfdWindows: {} },
      dispatch: (target, ev) => this.send(target, ev),
    };
  }

  mount(pfdHost: HTMLElement, mfdHost: HTMLElement) {
    this.pfd = new Pfd(this.sys, "PFD", pfdHost);
    this.mfd = new Mfd(this.sys, "MFD", mfdHost);
  }

  // Bezel and keyboard events. Knobs that exist once in the aircraft (HDG, CRS, BARO, ALT, AFCS keys)
  // act on the system wherever they are; the rest go to the display they belong to.
  // True when a display (or a global handler) used the event.
  send(target: "PFD" | "MFD" | "BOTH", ev: GduEvent): boolean {
    if (this.global(ev)) return true;
    let used = false;
    if (target === "PFD" || target === "BOTH") used = this.pfd.event(ev) || used;
    if (target === "MFD" || target === "BOTH") used = this.mfd.event(ev) || used;
    return used;
  }
  // Global handlers registered by modules (radios, AFCS keys, bugs). Return true when used.
  globals: ((ev: GduEvent) => boolean)[] = [];
  private global(ev: GduEvent): boolean {
    for (const g of this.globals) if (g(ev)) return true;
    return false;
  }

  // One frame: the pilot's inputs are already in the sim's controls.
  frame(dtReal: number) {
    const dt = this.paused ? 0 : Math.min(0.1, dtReal) * this.timeScale;
    const s = this.sys;
    this.simTime += dt;
    s.time.sim = this.simTime;
    s.time.utc = new Date(this.startUtc + this.simTime * 1000);
    // The buses (AFM 7.10 schematic and circuit-breaker panel). ELECTRIC MASTER: the essential bus
    // (PFD, GIA 1 = COM1 and GPS/NAV1, AHRS, ADC, GEA, XPDR, standby horizon, flaps, pitot heat,
    // landing light). The main bus (MFD, AV/CDU fan, strobe, position, taxi and instrument lights,
    // transfer pump, starter) hangs off the battery bus through the power relay, which the ESSENTIAL
    // BUS switch opens. The avionic bus (GIA 2 = COM2 and GPS/NAV2, the GMA audio panel, the
    // autopilot servos, the data links) is fed from the main bus through the AV. BUS breaker and the
    // avionic master relay, so ESSENTIAL BUS ON sheds it too. pfdx/power.ts runs the boot from these.
    const powered = s.sim.control("SBattery") > 0.5 && s.sim.get("BusVolts") > 18;
    s.power.on = powered;
    s.power.mainBus = powered && s.sim.control("SEssentialBus") < 0.5;
    s.power.avionics = s.power.mainBus && s.sim.control("SAvionics") > 0.5;
    s.power.avionicBus = s.power.avionics;
    s.power.pfdOn = powered;
    if (dt > 0) {
      // Dead reckoning only in the en route and oceanic phases (PG p243): the FMS knows the phase.
      s.sensors.drAllowed = () => ["ENR", "OCN"].includes((s.fms as any).lastPhase ?? s.fms.guidance.phase);
      s.sensors.update(s.sim, dt, s.power.on);
      for (const u of this.updaters) u(dt);
      s.refs.tick(dt);
      // The autopilot drives the servos.
      s.sim.set("CServos", s.afcs.servos.engaged);
      s.sim.set("CServoBank", s.afcs.servos.bank);
      s.sim.set("CServoPitch", s.afcs.servos.pitch);
      // Sub-stepped for large time scales.
      let left = dt;
      while (left > 1e-6) {
        const h = Math.min(0.1, left);
        s.sim.step(h);
        left -= h;
      }
      for (const u of this.afterStep) u(dt);
    }
  }

  draw(now: number) {
    this.pfd.draw(now);
    this.mfd.draw(now);
  }
}
