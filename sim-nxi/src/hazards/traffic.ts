// ADS-B traffic (GTX 345R): the simulated targets (tfcSim.ts), their symbols on every map that shows
// traffic (tfcDraw.ts), the MFD Traffic Map page (tfcPage.ts), and the hooks the PFD uses: the
// TRAFFIC annunciation, the traffic-only inset, and whether a TA wants the inset shown.
import type { App } from "../app";
import type { MfdPage } from "../mfd/mfd";
import { addPainter } from "../map/renderer";
import { TrafficSim } from "./tfcSim";
import { drawTrafficInset, makePainter } from "./tfcDraw";
import { TrafficPage } from "./tfcPage";
import { HAZ } from "./config";
import { installAdsbStatus } from "./adsbStatus";

export function installTraffic(app: App): { page: MfdPage | null; status: MfdPage | null } {
  const s = app.sys;
  const sim = new TrafficSim(app);
  sim.tis = HAZ.traffic === "tis"; // a GTX 335R: TIS-A instead of ADS-B In
  sim.reset(1);
  s.ext.trafficSim = sim;
  addPainter(s, makePainter(sim));

  app.afterStep.push((dt) => {
    // The GTX 345R is on the essential bus (XPDR breaker, AFM 7.4 panel) and its traffic reaches the
    // PFD through GIA 1, also on it: ADS-B traffic survives ESSENTIAL BUS ON and AVIONIC MASTER OFF.
    if (!s.power.on) {
      s.traffic = [];
      return;
    }
    sim.update(dt);
    s.traffic = sim.targets;
    s.ext.trafficZoomTarget = sim.zoomTarget;
  });

  // The PFD's TRAFFIC annunciation (black on yellow; it flashes for 5 s from trafficTaSince).
  // Also during the system test (PG p346: the test puts 'TRAFFIC' on the PFD).
  s.ext.trafficAnnunciation = () => (!sim.failed && ((sim.displayOn && sim.taCount > 0) || (!sim.tis && sim.testing())) ? { text: "TRAFFIC", level: "caution" as const } : null);
  Object.defineProperty(s.ext, "trafficTaSince", { get: () => sim.taSince, configurable: true, enumerable: true });
  s.ext.trafficInsetWanted = () => sim.displayOn && !sim.failed && sim.taCount > 0;
  s.ext.drawTrafficMap = (ctx, rect, now) => drawTrafficInset(ctx, sim, rect, now);
  // Scenario and instructor hooks.
  s.ext.trafficForceConflict = (inS = 40) => (sim.pendingConflict = inS);
  s.ext.trafficDataLoss = (seconds = 20) => (sim.feedLostUntil = sim.t + seconds);
  // TIS: data arriving from the transponder but failing its checks (DATA FAILED, PG Table 6-15).
  s.ext.trafficDataFault = (seconds = 20) => (sim.tisDataFailedUntil = sim.t + seconds);
  s.ext.trafficFail = (on: boolean) => {
    sim.failed = on;
    // The system messages (XPDR1 ADS-B TRFC, TRAFFIC FAIL...) are posted by cns/sysmsgs.ts.
  };

  const prevScenario = s.ext.onScenario;
  s.ext.onScenario = () => {
    prevScenario?.();
    // A seed from where the scenario starts, so each scenario has its own traffic.
    const seed = Math.round(Math.abs(s.sim.get("Latitude") * 1000 + s.sim.get("Longitude") * 77)) || 1;
    sim.reset(seed);
    sim.nextConflictAt = 150 + (seed % 120);
  };
  const prevState = s.ext.stateExtras;
  s.ext.stateExtras = () => ({
    ...(prevState?.() ?? {}),
    traffic: {
      mode: sim.tis ? `TIS ${sim.tisMode()}${sim.tisAvailable() ? "" : " UNAVAILABLE"}` : sim.mode(),
      altMode: sim.altMode,
      targets: sim.targets.length,
      shown: sim.shown().length,
      tas: sim.targets.filter((t) => t.threat === "ta").map((t) => `${t.callsign} ${t.relAltFt}ft`),
      pas: sim.targets.filter((t) => t.threat === "proximate").length,
      lastVoice: sim.lastVoice,
    },
  });

  return { page: new TrafficPage(app, sim), status: installAdsbStatus(app, sim) };
}
