// Where a session starts. Each puts the aircraft somewhere in the terrain region (Puget Sound) with
// its systems in a state; the same list drives the instructor station and the scripting API, so an
// A/B session can start both avionics from the same place.
import type { App } from "./app";
import type { Controls } from "./ui/controls";

export interface Scenario {
  name: string;
  description: string;
  apply(app: App, controls: Controls): void;
}

function setup(app: App, controls: Controls, opts: { lat: number; lon: number; ft?: number; hdgTrue: number; kias?: number; ground?: boolean; running?: boolean; cold?: boolean; baro?: number; flaps?: number; selAlt?: number; fuel?: [number, number]; com1?: [number, number] }) {
  const s = app.sys;
  const sim = s.sim;
  const running = opts.running ?? true;
  for (const sw of ["SBattery", "SAlternator", "SAvionics", "SEngineMaster"] as const) sim.set(sw, !opts.cold);
  sim.set("SFuelSelector", 1);
  sim.set("SPitotHeat", !opts.ground);
  sim.set("STransferPump", false);
  sim.setFuel(opts.fuel?.[0] ?? 14, opts.fuel?.[1] ?? 14, 0, 0);
  sim.resetFuelUsed();
  sim.place(opts.lat, opts.lon, opts.ft ?? 0, opts.hdgTrue, opts.kias ?? 0, !!opts.ground, running && !opts.cold);
  controls.flaps = opts.flaps ?? 0;
  controls.power = opts.ground ? 0 : sim.leverAfterPlace();
  controls.parking = !!opts.ground && !!opts.cold;
  // COM1 as the pilot left it for this airport (active, standby); Boeing Field's tower and ground otherwise.
  const [com1, com1Sb] = opts.com1 ?? [118.3, 121.9];
  s.radios.com[0].active = com1;
  s.radios.com[0].standby = com1Sb;
  s.sensors.baro = opts.baro ?? 29.92;
  s.sensors.baroStd = false;
  // Already powered and aligned unless starting cold.
  s.sensors.poweredFor = opts.cold ? 0 : 1000;
  s.power.bootedAt = opts.cold ? -1 : -100;
  s.refs.selectedAltitude = opts.selAlt ?? Math.max(3000, Math.round(((opts.ft ?? 0) + 500) / 100) * 100);
  s.refs.syncHeading(((opts.hdgTrue - sim.magVar(opts.lat, opts.lon)) % 360 + 360) % 360);
  s.ext.onScenario?.();
}

export const scenarios: Record<string, Scenario> = {
  "kbfi-runway": {
    name: "KBFI runway 14R, ready for take-off",
    description: "Boeing Field, lined up on 14R, engine running, avionics up.",
    apply: (app, c) => setup(app, c, { lat: 47.5375, lon: -122.3070, hdgTrue: 150.5, ground: true, selAlt: 3000, flaps: 1 }),
  },
  "kbfi-cold": {
    name: "KBFI ramp, cold and dark",
    description: "Everything off: battery, avionics master, engine master, then glow and start.",
    apply: (app, c) => setup(app, c, { lat: 47.5300, lon: -122.3010, hdgTrue: 330, ground: true, cold: true, running: false }),
  },
  "kpae-cold": {
    name: "KPAE ramp, cold and dark",
    description: "Paine Field west ramp, everything off: electric master, power-up page, engine master, glow, start, ECU test, avionics.",
    apply: (app, c) => setup(app, c, { lat: 47.9062, lon: -122.2895, hdgTrue: 90, ground: true, cold: true, running: false, selAlt: 4500, com1: [128.65, 121.8] }),
  },
  "kpae-runway": {
    name: "KPAE runway 34L, ready for take-off",
    description: "Paine Field, lined up on 34L, engine running, avionics up, flaps T/O: a VFR departure for the San Juan Islands.",
    apply: (app, c) => setup(app, c, { lat: 47.8970, lon: -122.2853, hdgTrue: 359.0, ground: true, selAlt: 4500, flaps: 1, com1: [132.95, 121.8] }),
  },
  "cruise-5500": {
    name: "Cruise 5,500 ft south of Seattle",
    description: "Level at 5,500 ft, 125 KIAS, heading 180, over Tacoma.",
    apply: (app, c) => setup(app, c, { lat: 47.35, lon: -122.35, ft: 5500, hdgTrue: 196, kias: 125, selAlt: 5500, baro: 29.92 }),
  },
  "approach-kpae": {
    name: "Inbound to KPAE, 3,000 ft",
    description: "North of Seattle at 3,000 ft heading for Paine Field.",
    apply: (app, c) => setup(app, c, { lat: 47.72, lon: -122.25, ft: 3000, hdgTrue: 340, kias: 110, selAlt: 3000 }),
  },
  "rainier": {
    name: "Toward Mount Rainier, 9,500 ft",
    description: "Heading for the mountain at 9,500 ft: terrain on the SVT and the map.",
    apply: (app, c) => setup(app, c, { lat: 47.10, lon: -122.05, ft: 9500, hdgTrue: 125, kias: 115, selAlt: 9500 }),
  },
  "terrain-rainier": {
    name: "Terrain alert: Mount Rainier's flank, 6,000 ft",
    description: "Level at 6,000 ft, 12 NM west-northwest of Mount Rainier and heading at it: a terrain caution, then a warning.",
    apply: (app, c) => setup(app, c, { lat: 46.921, lon: -122.035, ft: 6000, hdgTrue: 110, kias: 120, selAlt: 6000 }),
  },
  "kbfi-ils14r": {
    name: "KBFI ILS 14R, 12 NM out",
    description: "Northwest of Boeing Field at 3,000 ft on a 120 heading to intercept the ILS 14R.",
    apply: (app, c) => setup(app, c, { lat: 47.67, lon: -122.47, ft: 3000, hdgTrue: 135, kias: 110, selAlt: 2000 }),
  },
  "afcs-ils14r-vectors": {
    name: "AFCS: vectors to the KBFI ILS 14R",
    description: "13 NM northwest of Boeing Field at 2,000 ft, heading 105 for a 30° intercept of the 14R localizer, NAV1 on I-BFI 110.90, CDI on LOC1, course 135. Engage the AP in HDG and ALT, then press APR.",
    apply: (app, c) => {
      setup(app, c, { lat: 47.71201, lon: -122.50751, ft: 2000, hdgTrue: 120, kias: 105, selAlt: 2000 });
      const s = app.sys;
      s.radios.nav[0].active = 110.9;
      s.refs.selectedCourse[0] = 135;
      s.cdi.set("NAV1");
    },
  },
  "afcs-vor-sea": {
    name: "AFCS: intercept the SEA VOR 180 radial inbound",
    description: "18 NM southwest of Seattle VORTAC at 4,000 ft heading 030, NAV1 on SEA 116.80, CDI on VOR1, course 360: NAV arms VOR and captures it.",
    apply: (app, c) => {
      setup(app, c, { lat: 47.18951, lon: -122.56265, ft: 4000, hdgTrue: 49, kias: 120, selAlt: 4000 });
      const s = app.sys;
      s.radios.nav[0].active = 116.8;
      s.refs.selectedCourse[0] = 360;
      s.cdi.set("NAV1");
    },
  },
  "fms-hold-kolm": {
    name: "FMS: missed approach hold at CETRA (KOLM ILS 17)",
    description: "On the KOLM ILS 17 missed approach at 5,500 ft, 6 NM north of CETRA on the 176 course: the published hold (inbound 356) needs a teardrop or parallel entry. Engage the AP in NAV and ALT.",
    apply: (app, c) => {
      setup(app, c, { lat: 46.828, lon: -122.967, ft: 5500, hdgTrue: 191, kias: 110, selAlt: 5500 });
      (app.sys.ext.fmsSetup as ((o: object) => void) | undefined)?.({ dest: "KOLM", approach: ["KOLM", "I17", "OLM"], activate: true, leg: { ident: "CETRA", pt: "CF", seg: "missed" } });
    },
  },
  "fms-pt-kolm": {
    name: "FMS: procedure turn, KOLM ILS 17 via OLM",
    description: "2 NM north of OLM VORTAC at 3,300 ft on the leg to OPOYU, where the procedure turn (outbound 311, right turn) begins in about 3 minutes. Engage the AP in NAV and ALT.",
    apply: (app, c) => {
      setup(app, c, { lat: 47.004, lon: -122.893, ft: 3300, hdgTrue: 11, kias: 110, selAlt: 2900 });
      (app.sys.ext.fmsSetup as ((o: object) => void) | undefined)?.({ dest: "KOLM", approach: ["KOLM", "I17", "OLM"], activate: true, leg: { ident: "OPOYU", pt: "TF", seg: "approach" } });
    },
  },
  "afcs-rnav17-kolm": {
    name: "AFCS: KOLM RNAV (GPS) 17, 2 NM to OPOYU",
    description: "On the RNAV 17 final approach course at 2,400 ft, 2 NM before the FAF (OPOYU), heading 176, GPS on the CDI. Engage the AP in NAV and ALT, then press APR: GPS approach and GP armed; the glidepath captures past the FAF.",
    apply: (app, c) => {
      setup(app, c, { lat: 47.1193, lon: -122.8605, ft: 2400, hdgTrue: 191, kias: 100, selAlt: 2400 });
      (app.sys.ext.fmsSetup as ((o: object) => void) | undefined)?.({ dest: "KOLM", approach: ["KOLM", "R17", "CARRO"], activate: true, leg: { ident: "OPOYU", pt: "TF", seg: "approach" } });
    },
  },
  "fms-arc-kolm": {
    name: "FMS: DME arc, KOLM S35 via MCKEN",
    description: "5 NM east of MCKEN at 4,200 ft heading west, direct MCKEN, where the 15.3 NM arc of OLM begins (right turn to the 176 radial). Engage the AP in NAV and ALT.",
    apply: (app, c) => {
      setup(app, c, { lat: 46.8677, lon: -122.4408, ft: 4200, hdgTrue: 270, kias: 110, selAlt: 4200 });
      (app.sys.ext.fmsSetup as ((o: object) => void) | undefined)?.({ dest: "KOLM", approach: ["KOLM", "S35", "MCKEN"], activate: true });
    },
  },
  "traffic-conflict": {
    name: "Traffic conflict, 4,500 ft over the Sound",
    description: "Cruising north over Puget Sound at 4,500 ft; an intruder converges and becomes a traffic advisory in about 30 s.",
    apply: (app, c) => {
      setup(app, c, { lat: 47.45, lon: -122.42, ft: 4500, hdgTrue: 350, kias: 120, selAlt: 4500 });
      app.sys.ext.trafficForceConflict?.(45);
    },
  },
};
