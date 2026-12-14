// The switch panel itself is built in ui/controls.ts to the DA40 NG's layout (AFM 7.4). What the cns
// module adds: the switches' positions after a scenario has placed the aircraft (the lights, the ESS
// BUS, the VOTER and the fuel pumps, which the scenarios do not set).
import type { App } from "../app";

export function installPanel(app: App) {
  const s = app.sys;
  const sim = s.sim;
  const prevScenario = s.ext.onScenario;
  s.ext.onScenario = () => {
    prevScenario?.();
    const master = sim.control("SBattery") > 0.5;
    const ground = sim.get("OnGround") > 0.5;
    const running = sim.get("EngRunning") > 0.5;
    for (const [id, v] of [
      ["SEssentialBus", 0], ["SVoter", 0], ["SEcuTest", 0], ["SFuelPump", 0], ["SStart", 0], ["SDoorOpen", 0], ["SEmergency", 0],
      // Strobes and position lights on whenever the engine runs (AFM 4A.5.3: strobes before start);
      // landing and taxi lights on the runway, landing light off in the cruise.
      ["SStrobes", master && running ? 1 : 0], ["SPositionLights", master && running ? 1 : 0],
      ["SLandingLight", master && running && ground ? 1 : 0], ["STaxiLight", master && running && ground ? 1 : 0],
    ] as [string, number][]) sim.set(id as any, v);
    // There is no alternator switch: the alternator is always connected.
    sim.set("SAlternator" as any, 1);
  };
}
