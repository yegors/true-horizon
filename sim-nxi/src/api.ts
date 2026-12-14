// window.nxi: the scripting API, for flying the simulator from a test or from an agent driving the page
// (Playwright). Everything here goes through the same paths as the bezel and the controls.
//
//   nxi.scenario("kbfi-ils14r")          start a scenario
//   nxi.press("MFD", "DIRECT")           a key on a bezel (KeyId in gdu/events.ts), or "SK1".."SK12"
//   nxi.turn("MFD", "FMS_INNER", 3)       a knob, clicks (+ clockwise)
//   nxi.softkey("PFD", "CDI")             the softkey whose label is shown now
//   nxi.controls({elevator:.2, power:1})  the pilot's hands (held until changed); null releases to the keyboard
//   nxi.state()                           the aircraft and avionics state, flat
//   nxi.advance(30)                       runs 30 s of simulated time as fast as possible, then draws
//   nxi.manualClock(true)                 stops the real-time loop (advance() then drives time)
//   nxi.screenshot("PFD")                 a PNG data URL of one display
//   (load the page with ?utc=2026-12-10T19:00:00Z to fix the clock: date, hour, season, weather)
import type { App } from "./app";
import type { Controls } from "./ui/controls";
import type { Instructor } from "./ui/instructor";
import type { KeyId, KnobId } from "./gdu/events";
import { scenarios } from "./scenarios";

export function installApi(app: App, controls: Controls, instructor: Instructor) {
  let held: Partial<Record<"aileron" | "elevator" | "rudder" | "power" | "flaps" | "brakeL" | "brakeR", number>> | null = null;
  const origPoll = controls.poll.bind(controls);
  controls.poll = (dt: number) => {
    origPoll(dt);
    if (held) {
      const sim = app.sys.sim;
      if (held.aileron !== undefined) sim.set("CAileron", held.aileron);
      if (held.elevator !== undefined) sim.set("CElevator", held.elevator);
      if (held.rudder !== undefined) sim.set("CRudder", held.rudder);
      if (held.power !== undefined) {
        controls.power = held.power;
        sim.set("CPowerLever", held.power);
      }
      if (held.flaps !== undefined) {
        controls.flaps = held.flaps;
        sim.set("CFlapSwitch", held.flaps);
      }
      if (held.brakeL !== undefined) sim.set("CBrakeLeft", held.brakeL);
      if (held.brakeR !== undefined) sim.set("CBrakeRight", held.brakeR);
    }
  };
  const api = {
    app,
    scenarios: () => Object.keys(scenarios),
    scenario(name: string) {
      const s = scenarios[name];
      if (!s) throw new Error(`no scenario ${name}: ${Object.keys(scenarios).join(", ")}`);
      s.apply(app, controls);
    },
    press(display: "PFD" | "MFD", key: KeyId) {
      app.send(display, { kind: "key", key });
    },
    turn(display: "PFD" | "MFD", knob: KnobId, clicks: number) {
      const d = Math.sign(clicks);
      for (let i = 0; i < Math.abs(clicks); i++) app.send(display, { kind: "knob", knob, delta: d });
    },
    softkey(display: "PFD" | "MFD", label: string) {
      const g = display === "PFD" ? app.pfd : app.mfd;
      const level = g.softkeys.level;
      const i = level.findIndex((k) => k && k.label.toLowerCase() === label.toLowerCase());
      if (i < 0) throw new Error(`${display} has no softkey "${label}" now: ${level.map((k) => k?.label ?? "-").join(" | ")}`);
      app.send(display, { kind: "key", key: `SK${i + 1}` as KeyId });
    },
    softkeys(display: "PFD" | "MFD") {
      const g = display === "PFD" ? app.pfd : app.mfd;
      return g.softkeys.level.map((k) => k?.label ?? "");
    },
    // Types an identifier into the field under the cursor: the small knob spells, the large moves on.
    async type(display: "PFD" | "MFD", ident: string) {
      for (const ch of ident.toUpperCase()) {
        app.send(display, { kind: "key", key: ("CHAR_" + ch) as KeyId });
      }
    },
    // The flight keys held on the keyboard now (KeyB, ArrowUp...), for the input tests.
    keysHeld() {
      return [...((controls as any).keys as Set<string>)];
    },
    controls(c: typeof held) {
      held = c;
    },
    state() {
      const s = app.sys;
      const g = s.fms.guidance;
      return {
        ...s.sim.snapshot(),
        altIndicated: s.sensors.air.alt,
        baro: s.sensors.baro,
        headingMag: s.sensors.att.heading,
        selectedAltitude: s.refs.selectedAltitude,
        selectedHeading: s.refs.selectedHeading,
        cdi: s.cdi.source,
        afcs: { ...s.afcs.ann },
        fd: s.afcs.fdCommand,
        guidance: { ...g, vnav: g.vnav ? { ...g.vnav } : null, glidepath: g.glidepath ? { ...g.glidepath } : null, destination: g.destination ? ((g.destination as any).ident ?? (g.destination as any).id) : null },
        alerts: s.alerts.active.map((a) => `${a.level}:${a.text}`),
        mfdPage: `${app.mfd.current.group} – ${app.mfd.current.name}`,
        pfdWindow: app.pfd.window?.id ?? null,
        nav: s.radios.nav.map((n) => ({ active: n.active, standby: n.standby })),
        com: s.radios.com.map((n) => ({ active: n.active, standby: n.standby })),
        rx: s.nav.rx.map((r) => ({ ident: r.ident, dev: r.deviation, gs: r.gsDev, valid: r.valid })),
        ...(s.ext.stateExtras ? s.ext.stateExtras() : {}),
      };
    },
    manualClock(on: boolean) {
      (window as any).__manualClock = on;
    },
    advance(seconds: number, step = 1 / 30) {
      let t = 0;
      while (t < seconds - 1e-9) {
        const h = Math.min(step, seconds - t);
        controls.poll(h);
        app.frame(h);
        t += h;
      }
      app.draw(performance.now());
      return api.state();
    },
    draw() {
      app.draw(performance.now());
    },
    screenshot(display: "PFD" | "MFD") {
      const g = display === "PFD" ? app.pfd : app.mfd;
      app.draw(performance.now());
      const c = document.createElement("canvas");
      c.width = 1024;
      c.height = 768;
      const x = c.getContext("2d")!;
      if (g.gl.style.visibility !== "hidden") x.drawImage(g.gl, 0, 0);
      x.drawImage(g.canvas, 0, 0);
      return c.toDataURL("image/png");
    },
    instructor,
    pause(on = true) {
      app.paused = on;
    },
  };
  (window as any).nxi = api;
}
