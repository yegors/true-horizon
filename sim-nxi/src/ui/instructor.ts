// The instructor station: a drawer on the right to start scenarios, set the weather, pause and speed
// up time, fail systems, and map game controllers. It sets the simulator; the avionics only see the
// consequences.
import type { App } from "../app";
import type { Controls } from "./controls";
import { scenarios } from "../scenarios";
import { type Equipment, DEFAULT_EQUIPMENT, saveEquipment } from "../sys/equipment";
import { type ChecklistFile, checklistFile, setChecklistFile, dbCardInserted, setDbCard, cardInserted, setInserted } from "../fms/sdcard";

export class Instructor {
  el: HTMLElement;
  private vals = new Map<string, HTMLElement>();
  constructor(private app: App, private controls: Controls) {
    this.el = document.getElementById("instructor")!;
    const btn = document.getElementById("btn-instructor")!;
    btn.onclick = () => this.toggle();
    window.addEventListener("keydown", (e) => {
      if ((e.target as HTMLElement)?.tagName === "INPUT") return;
      if (e.code === "KeyI" && !e.ctrlKey && !e.metaKey) this.toggle();
      if (e.key === "?") this.help();
    });
    document.getElementById("btn-help")!.onclick = () => this.help();
    this.build();
  }
  toggle() {
    this.el.hidden = !this.el.hidden;
    document.getElementById("btn-instructor")!.classList.toggle("on", !this.el.hidden);
    (window as any).__fit?.();
  }
  help() {
    const h = document.getElementById("help")!;
    h.hidden = !h.hidden;
    h.onclick = () => (h.hidden = true);
    h.innerHTML = `
<h3>Flying</h3><table>
<tr><td><kbd>↑</kbd> <kbd>↓</kbd></td><td>Push / pull the yoke</td></tr>
<tr><td><kbd>←</kbd> <kbd>→</kbd></td><td>Roll</td></tr>
<tr><td><kbd>Z</kbd> <kbd>X</kbd></td><td>Rudder</td></tr>
<tr><td><kbd>F1</kbd>–<kbd>F4</kbd>, <kbd>PgUp</kbd> <kbd>PgDn</kbd></td><td>Power lever: idle, less, more, full</td></tr>
<tr><td><kbd>F5</kbd>–<kbd>F8</kbd></td><td>Flaps: up, up a step, down a step, landing</td></tr>
<tr><td><kbd>Home</kbd> <kbd>End</kbd></td><td>Trim nose down / nose up: the AP TRIM switch, both halves (the manual trim wheel when electric trim can't run)</td></tr>
<tr><td><kbd>T</kbd> (hold), <kbd>Shift</kbd>+<kbd>Home</kbd> <kbd>End</kbd></td><td>AP TRIM switch one half at a time: ARM, and DN / UP</td></tr>
<tr><td><kbd>B</kbd>, <kbd>Shift</kbd>+<kbd>P</kbd></td><td>Brakes, parking brake</td></tr>
<tr><td><kbd>F9</kbd> (hold), <kbd>F10</kbd></td><td>AP DISC (held: no electric trim or ESP), GO AROUND</td></tr>
<tr><td><kbd>C</kbd> (hold)</td><td>CWS</td></tr>
<tr><td><kbd>P</kbd></td><td>Pause</td></tr>
</table>
<h3>The panel</h3><table>
<tr><td>Knobs</td><td>Mouse wheel over the knob (every notch is a detent), drag around it, or click its left or right half. Dual knobs: the outer ring is the outer knob (Shift+wheel turns it from anywhere on the knob). Click the centre to push.</td></tr>
<tr><td>Typing</td><td>Letters, digits and space spell into the field being edited (Direct-to, flight plan, waypoint pages and the rest), on the display the pointer was last on. <kbd>Enter</kbd> is ENT, <kbd>Esc</kbd> is CLR, <kbd>Backspace</kbd> steps back. While a field takes a letter it does not reach the flight keys.</td></tr>
<tr><td>Keys, softkeys</td><td>Click. Hold COM ⇆ 2 s for 121.5; hold CLR for the default map.</td></tr>
<tr><td>RANGE</td><td>Wheel to zoom, click to pan, drag to move the pointer.</td></tr>
<tr><td><kbd>I</kbd> <kbd>V</kbd> <kbd>?</kbd></td><td>Instructor station, view (both / PFD / MFD), this help</td></tr>
</table>
<h3>Game controllers</h3><p>Honeycomb Alpha and Bravo, Thrustmaster TCA sidestick and quadrant, rudder pedals and generic joysticks are recognised when they are moved; the instructor station shows which profile each uses.</p>`;
  }

  private section(title: string) {
    const h = document.createElement("h2");
    h.textContent = title;
    this.el.appendChild(h);
  }
  private build() {
    const app = this.app;
    const sim = app.sys.sim;
    this.section("Start");
    const row = document.createElement("div");
    row.className = "row";
    for (const [id, sc] of Object.entries(scenarios)) {
      const b = document.createElement("button");
      b.textContent = sc.name;
      b.title = sc.description;
      b.onclick = () => sc.apply(app, this.controls);
      row.appendChild(b);
    }
    this.el.appendChild(row);

    this.section("Time");
    const t = document.createElement("div");
    t.className = "row";
    for (const [label, fn] of [
      ["Pause", () => (app.paused = !app.paused)],
      ["×1", () => (app.timeScale = 1)],
      ["×2", () => (app.timeScale = 2)],
      ["×4", () => (app.timeScale = 4)],
      ["×8", () => (app.timeScale = 8)],
    ] as [string, () => void][]) {
      const b = document.createElement("button");
      b.textContent = label;
      b.onclick = fn;
      t.appendChild(b);
    }
    this.el.appendChild(t);

    this.section("Weather");
    const slider = (label: string, id: any, min: number, max: number, step: number, fmt: (v: number) => string) => {
      const l = document.createElement("label");
      const v = document.createElement("span");
      v.className = "val";
      const inp = document.createElement("input");
      inp.type = "range";
      inp.min = String(min);
      inp.max = String(max);
      inp.step = String(step);
      inp.value = String(sim.control(id));
      inp.oninput = () => {
        sim.set(id, Number(inp.value));
        v.textContent = fmt(Number(inp.value));
      };
      v.textContent = fmt(sim.control(id));
      l.append(label, inp, v);
      this.el.appendChild(l);
    };
    slider("Wind from", "WWindFrom", 0, 360, 5, (v) => `${Math.round(v)}°T`);
    slider("Wind speed", "WWindKt", 0, 60, 1, (v) => `${Math.round(v)} kt`);
    slider("Turbulence", "WGusts", 0, 4, 0.1, (v) => (v < 0.3 ? "none" : v < 1 ? "light" : v < 2.5 ? "moderate" : "severe"));
    slider("ISA deviation", "WIsaDev", -30, 30, 1, (v) => `${v > 0 ? "+" : ""}${v} °C`);
    slider("Sea-level pressure", "WSeaLevelHpa", 960, 1050, 0.5, (v) => `${v.toFixed(1)} hPa · ${(v / 33.8639).toFixed(2)} inHg`);

    // What this airplane has installed. The displays are built for it at start-up, so a change
    // restarts the page.
    this.section("Equipment");
    const eq = app.sys.equipment;
    const apply = (patch: Partial<Equipment>) => {
      saveEquipment({ ...eq, ...patch });
      location.reload();
    };
    const choice = (label: string, value: string, options: string[], set: (v: string) => void) => {
      const l = document.createElement("label");
      const sel = document.createElement("select");
      for (const o of options) sel.add(new Option(o, o, false, o === value));
      sel.onchange = () => set(sel.value);
      l.append(label, sel);
      this.el.appendChild(l);
    };
    choice("Transponder", eq.transponder, ["GTX 345R", "GTX 335R"], (v) => apply({ transponder: v as Equipment["transponder"] }));
    choice("Registered in", eq.region === "CA" ? "Canada" : "United States", ["Canada", "United States"], (v) => apply({ region: v === "Canada" ? "CA" : "US" }));
    const opts: [string, keyof Equipment][] = [
      ["SiriusXM (GDL 69A)", "siriusXm"], ["FIS-B (US, needs the 345R)", "fisB"], ["Synthetic vision", "svt"],
      ["GFC 700 autopilot", "afcs"], ["ESP (needs the GFC 700)", "esp"], ["Connext / Iridium (GSR 56)", "connext"],
    ];
    for (const [label, key] of opts) {
      const d = document.createElement("label");
      d.className = "fail";
      const c = document.createElement("input");
      c.type = "checkbox";
      c.checked = !!eq[key];
      c.onchange = () => apply({ [key]: c.checked } as Partial<Equipment>);
      d.append(c, label);
      this.el.appendChild(d);
    }
    const reset = document.createElement("button");
    reset.textContent = "Default: DA40 NG, Canada";
    reset.onclick = () => apply(DEFAULT_EQUIPMENT);
    this.el.appendChild(reset);

    // Failures, grouped by system. Each sets the simulator or the failed unit; the avionics show
    // only the consequences (flags, crossed-out fields, CAS alerts and system messages).
    this.section("Failures");
    const r = app.sys.radios;
    const ext = app.sys.ext;
    const f = app.sys.sensors.fail;
    const cnsF = () => (ext.cnsFaults ??= { gdl69: false, gsr56: false, adsbTraffic: false, gs1: false, gs2: false });
    type Fail = [string, () => boolean, (on: boolean) => void];
    const core = (label: string, id: string): Fail => [label, () => sim.control(id as any) > 0.5, (on) => sim.set(id as any, on)];
    const groups: [string, Fail[]][] = [
      ["Flight instruments", [
        ["AHRS", () => f.ahrs, (on) => (f.ahrs = on)],
        ["Air data computer", () => f.adc, (on) => (f.adc = on)],
        ["Magnetometer", () => f.magnetometer, (on) => (f.magnetometer = on)],
        ["Pitot blocked", () => f.pitot, (on) => (f.pitot = on)],
        ["Static blocked", () => f.static, (on) => (f.static = on)],
        core("Pitot heat", "FPitotHeat"),
      ]],
      ["Navigation", [
        ["GPS (both receivers)", () => f.gps, (on) => (f.gps = on)],
        ["SBAS (WAAS)", () => f.sbas, (on) => (f.sbas = on)],
        // Not a failure of the units: a satellite-geometry outage over the destination. Without SBAS,
        // RAIM is predicted unavailable from the FAF to the MAP and the approach does not go active.
        ["RAIM outage on final (no SBAS)", () => !!ext.raimFinalUnavailable, (on) => (ext.raimFinalUnavailable = on)],
        ["Glideslope 1", () => cnsF().gs1, (on) => (cnsF().gs1 = on)],
        ["Glideslope 2", () => cnsF().gs2, (on) => (cnsF().gs2 = on)],
        // Terrain-SVT: TER FAIL, "Terrain System Failure" (PG Table 6-12).
        ...(eq.svt ? [["Terrain-SVT system", () => !!(ext.terrainSystem as any)?.failed, (on: boolean) => { const t = ext.terrainSystem as any; if (t) t.failed = on; }] as Fail] : []),
      ]],
      ["Displays", [
        ["PFD screen", () => app.pfd.failed, (on) => (app.pfd.failed = on)],
        ["MFD screen", () => app.mfd.failed, (on) => (app.mfd.failed = on)],
        // Not a failure: the GRS1 holds an older magnetic variation model; the MFD offers the update after the next power-up page.
        ["GRS1 Mag Var DB out of date", () => !!ext.grsMvDbOld, (on) => (ext.grsMvDbOld = on)],
        // The VSD profile stops updating: after 2 s "VSD Data Old"; deselecting the VSD clears it.
        ["VSD data stops updating", () => !!ext.vsdStall, (on) => (ext.vsdStall = on)],
      ]],
      ["Radios and audio", [
        ["COM1", () => r.com[0].fault, (on) => (r.com[0].fault = on)],
        ["COM2", () => r.com[1].fault, (on) => (r.com[1].fault = on)],
        ["COM1 tuning (stuck on 121.500)", () => r.com[0].tuneFault, (on) => (r.com[0].tuneFault = on)],
        ["COM2 tuning (stuck on 121.500)", () => r.com[1].tuneFault, (on) => (r.com[1].tuneFault = on)],
        ["NAV1", () => r.nav[0].fault, (on) => (r.nav[0].fault = on)],
        ["NAV2", () => r.nav[1].fault, (on) => (r.nav[1].fault = on)],
        ["Transponder (XPDR1)", () => r.xpdrFailed, (on) => { r.xpdrFailed = on; f.xpdr = on; }],
        ["Audio panel (GMA1)", () => !!ext.gmaFailed, (on) => (ext.gmaFailed = on)],
        ["Stuck microphone (PTT)", () => !!ext.stuckMic, (on) => (ext.stuckMic = on)],
        ...(eq.transponder === "GTX 345R" ? [["ADS-B In traffic", () => cnsF().adsbTraffic, (on: boolean) => (cnsF().adsbTraffic = on)] as Fail] : []),
        ...(eq.siriusXm ? [["SiriusXM receiver (GDL 69A)", () => cnsF().gdl69, (on: boolean) => (cnsF().gdl69 = on)] as Fail] : []),
        // The receiver's status messages (PG p444 Table 8-5): antenna, signal, encryption update, subscription.
        ...(eq.siriusXm ? ([["SiriusXM antenna (CHECK ANTENNA)", "CHECK ANTENNA"], ["SiriusXM no signal", "NO SIGNAL"], ["SiriusXM updating encryption", "UPDATING"], ["SiriusXM not activated", "ACTIVATION REQUIRED"]] as const).map(([label, st]) =>
          [label, () => (ext.xmRadio as any)?.service === st, (on: boolean) => ext.xmRadio && ((ext.xmRadio as any).service = on ? st : "OK")] as Fail) : []),
        ...(eq.connext ? [["Iridium transceiver (GSR 56)", () => cnsF().gsr56, (on: boolean) => (cnsF().gsr56 = on)] as Fail] : []),
      ]],
      ...(eq.afcs ? [["Autopilot (GFC 700)", (() => {
        const af = (k: "ptch" | "roll" | "afcs" | "ptrm" | "iau1" | "iau2", label: string): Fail =>
          [label, () => !!ext.afcsFailures?.[k], (on) => (ext.afcsFailures = { ...(ext.afcsFailures ?? {}), [k]: on })];
        return [af("ptch", "Pitch servo (PTCH)"), af("roll", "Roll servo (ROLL)"), af("ptrm", "Pitch trim servo (PTRM)"),
          af("afcs", "Autopilot computer (AFCS)"), af("iau1", "GIA 1 AFCS channel (AFCS, no FD)"), af("iau2", "GIA 2 AFCS channel (AFCS)"),
          // Not a failure: the pilot pulling the AUTOPILOT breaker (PG 388, suspected AP malfunction).
          ["AUTOPILOT circuit breaker pulled", () => !!ext.apBreakerPulled, (on) => (ext.apBreakerPulled = on)] as Fail];
      })()] as [string, Fail[]]] : []),
      ["Engine", [
        core("Engine (stops)", "FEngine"), core("ECU A", "FEcuA"), core("ECU B", "FEcuB"), core("Oil leak", "FOilLeak"),
        core("Coolant leak", "FCoolantLeak"), core("Gearbox overheat", "FGearboxHot"), core("Fuel pressure", "FFuelPressure"),
        core("Starter stays engaged", "FStarter"),
        ...([["oil", "Oil temperature high"], ["fuelL", "Left fuel temperature high"], ["fuelR", "Right fuel temperature high"]] as const).map(
          ([k, label]): Fail => [label, () => !!ext.engHigh?.[k], (on) => (ext.engHigh = { ...(ext.engHigh ?? {}), [k]: on })],
        ),
      ]],
      ["Fuel", [core("Fuel leak, left", "FFuelLeakLeft"), core("Fuel leak, right", "FFuelLeakRight"), core("Transfer pump", "FTransferPump")]],
      ["Electrics", [core("Alternator", "FAlternator"), core("Alternator overcurrent", "FAltnAmps")]],
      ["Airframe", [core("Canopy or door unlatched", "SDoorOpen")]],
    ];
    const boxes: [HTMLInputElement, () => boolean][] = [];
    for (const [title, list] of groups) {
      const h = document.createElement("div");
      h.className = "note";
      h.textContent = title;
      this.el.appendChild(h);
      const grid = document.createElement("div");
      grid.className = "grid";
      for (const [label, get, set] of list) {
        const d = document.createElement("label");
        d.className = "fail";
        d.style.justifyContent = "flex-start";
        const c = document.createElement("input");
        c.type = "checkbox";
        c.checked = get();
        c.onchange = () => set(c.checked);
        d.append(c, label);
        grid.appendChild(d);
        boxes.push([c, get]);
      }
      this.el.appendChild(grid);
    }
    this.failBoxes = boxes;

    // Any system message of the guide, for the ones nothing in the simulator produces (software
    // mismatches, configuration errors, fans, temperatures...).
    const cat = (ext.sysMsgCatalogue ?? []) as { id: string; group: string; text: string }[];
    if (cat.length) {
      const h = document.createElement("div");
      h.className = "note";
      h.textContent = "System messages";
      this.el.appendChild(h);
      const row = document.createElement("div");
      row.className = "row";
      const sel = document.createElement("select");
      sel.style.width = "100%";
      let og: HTMLOptGroupElement | null = null;
      for (const m of cat) {
        if (!og || og.label !== m.group) {
          og = document.createElement("optgroup");
          og.label = m.group;
          sel.appendChild(og);
        }
        og.appendChild(new Option(m.text.replace(/\s+[–-]\s*.*$/, "") + " – " + m.text.replace(/^.*?\s+[–-]\s*/, "").slice(0, 40), m.id));
      }
      const inj = () => ext.sysMsgInject as Set<string>;
      const show = document.createElement("button");
      show.textContent = "Show";
      show.onclick = () => inj().add(sel.value);
      const clear = document.createElement("button");
      clear.textContent = "Clear";
      clear.onclick = () => inj().delete(sel.value);
      const all = document.createElement("button");
      all.textContent = "Clear all";
      all.onclick = () => inj().clear();
      row.append(sel, show, clear, all);
      this.el.appendChild(row);
    }

    // The SD cards: the checklist file on the top card (read at the MFD's power-up) and a database
    // update card in the bottom slot (copied and synchronized as it goes in, PG p459-461).
    this.section("SD cards");
    {
      const l = document.createElement("label");
      const sel = document.createElement("select");
      const now = checklistFile();
      for (const [v, t] of [["valid", "Valid"], ["invalid", "Invalid"], ["none", "None"]]) sel.add(new Option(t, v, false, v === now));
      sel.onchange = () => setChecklistFile(sel.value as ChecklistFile);
      l.append("Top card: checklist file (next power-up)", sel);
      this.el.appendChild(l);
      const d = document.createElement("label");
      d.className = "fail";
      d.style.justifyContent = "flex-start";
      const c = document.createElement("input");
      c.type = "checkbox";
      c.checked = dbCardInserted();
      c.onchange = () => {
        setDbCard(c.checked);
        ext.dbCardChanged?.(c.checked);
      };
      d.append(c, "Bottom card: database update inserted");
      this.el.appendChild(d);
      // The top card itself (flight plans, checklists, the flight data log: NO CARD without it, PG p415).
      const t = document.createElement("label");
      t.className = "fail";
      t.style.justifyContent = "flex-start";
      const tc = document.createElement("input");
      tc.type = "checkbox";
      tc.checked = cardInserted();
      tc.onchange = () => setInserted(tc.checked);
      t.append(tc, "Top card inserted");
      this.el.appendChild(t);
    }

    this.section("Aircraft");
    for (const [label, key] of [["Position", "pos"], ["Altitude / height", "alt"], ["IAS / TAS / GS", "spd"], ["Engine", "eng"], ["Fuel L / R", "fuel"], ["Controllers", "pads"]]) {
      const l = document.createElement("label");
      const v = document.createElement("span");
      v.className = "val";
      l.append(label, v);
      this.el.appendChild(l);
      this.vals.set(key, v);
    }
    const fuelRow = document.createElement("div");
    fuelRow.className = "row";
    for (const [label, l, r] of [["Full", 14, 14], ["Half", 7, 7], ["Low", 2.5, 2.5]] as [string, number, number][]) {
      const b = document.createElement("button");
      b.textContent = `Fuel ${label}`;
      b.onclick = () => sim.setFuel(l, r, 0, 0);
      fuelRow.appendChild(b);
    }
    this.el.appendChild(fuelRow);
    const note = document.createElement("p");
    note.className = "note";
    note.textContent = "The aircraft is True Horizon's FlightModel (the same code the True Horizon panel flies) with the DA40 NG's controls and systems around it, over the same terrain.";
    this.el.appendChild(note);
  }
  private nextRefresh = 0;
  private failBoxes: [HTMLInputElement, () => boolean][] = [];
  refresh() {
    if (this.el.hidden) return;
    const now = performance.now();
    if (now < this.nextRefresh) return;
    this.nextRefresh = now + 250;
    // The failure boxes follow the state (a scenario or the scripting API may have changed it).
    for (const [c, get] of this.failBoxes) if (document.activeElement !== c) c.checked = get();
    const s = this.app.sys.sim.snapshot();
    const set = (k: string, t: string) => {
      const e = this.vals.get(k);
      if (e) e.textContent = t;
    };
    set("pos", `${s.Latitude.toFixed(4)}, ${s.Longitude.toFixed(4)}`);
    set("alt", `${Math.round(s.AltitudeFt)} ft / ${Math.round(s.HeightFt)} AGL`);
    set("spd", `${Math.round(s.Ias)} / ${Math.round(s.Tas)} / ${Math.round(s.GroundSpeedKt)} kt`);
    set("eng", `${s.EngRunning ? "run" : "off"} ${Math.round(s.EngLoad)}% ${Math.round(s.EngRpm)} rpm ${s.FuelFlow.toFixed(1)} gph`);
    set("fuel", `${s.FuelLeft.toFixed(1)} / ${s.FuelRight.toFixed(1)} gal`);
    const pads = [...this.controls.padProfiles.entries()].map(([id, p]) => `${p.name} (${id.slice(0, 24)})`);
    set("pads", pads.length ? pads.join("; ") : "none (move one to wake it)");
  }
}
