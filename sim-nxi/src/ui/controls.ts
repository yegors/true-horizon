// The pilot's hands: yoke or stick, rudder pedals, power lever, flaps, trim and brakes, from the
// keyboard or from game controllers (Honeycomb Alpha and Bravo, Thrustmaster TCA sidestick and
// quadrant, or any HID joystick, mapped by profile and editable on the instructor station), plus the
// cockpit switch panel below the displays.
import type { App } from "../app";

export interface AxisMap {
  axis: number;
  invert?: boolean;
  // Lever axes report -1..1 over the travel; map to 0..1.
  lever?: boolean;
  deadzone?: number;
}
export interface Profile {
  name: string;
  match: RegExp;
  roll?: AxisMap;
  pitch?: AxisMap;
  rudder?: AxisMap;
  power?: AxisMap;
  toeLeft?: AxisMap;
  toeRight?: AxisMap;
  // Buttons by index -> action.
  buttons: Record<number, string>;
}

// Built-in profiles. Indices are those Chrome reports for each device on Windows and macOS; other
// devices fall back to "Generic joystick". All are editable in the instructor station.
export const PROFILES: Profile[] = [
  {
    name: "Honeycomb Alpha yoke",
    match: /alpha flight controls|294b-1900|honeycomb.*alpha/i,
    roll: { axis: 0, deadzone: 0.02 },
    pitch: { axis: 1, invert: true, deadzone: 0.02 },
    buttons: { 0: "AP_DISC", 1: "CWS", 2: "TRIM_DN", 3: "TRIM_UP", 4: "PTT", 5: "VIEW" },
  },
  {
    name: "Honeycomb Bravo throttle",
    match: /bravo throttle|294b-1901|honeycomb.*bravo/i,
    power: { axis: 0, lever: true, invert: true },
    buttons: { 0: "AFCS_HDG", 1: "AFCS_NAV", 2: "APR", 3: "BC", 4: "AFCS_ALT", 5: "VS", 6: "FLC", 7: "AP", 8: "INC", 9: "DEC", 14: "FLAPS_UP", 15: "FLAPS_DN", 33: "GA" },
  },
  {
    name: "Thrustmaster TCA sidestick",
    match: /tca sidestick|044f-0405|tca.*stick/i,
    roll: { axis: 0, deadzone: 0.03 },
    pitch: { axis: 1, invert: true, deadzone: 0.03 },
    rudder: { axis: 5, deadzone: 0.04 },
    buttons: { 0: "PTT", 1: "AP_DISC", 2: "CWS", 4: "TRIM_DN", 5: "TRIM_UP", 6: "BRAKES" },
  },
  {
    name: "Thrustmaster TCA quadrant",
    match: /tca q-eng|044f-0407|tca.*quadrant|tca.*q-eng/i,
    power: { axis: 0, lever: true, invert: true },
    buttons: { 0: "GA", 6: "FLAPS_UP", 7: "FLAPS_DN" },
  },
  {
    name: "Rudder pedals",
    match: /rudder|pedals|tfrp|t-rudder|crosswind/i,
    rudder: { axis: 2, deadzone: 0.04 },
    toeLeft: { axis: 0, lever: true },
    toeRight: { axis: 1, lever: true },
    buttons: {},
  },
  {
    name: "Generic joystick",
    match: /.*/,
    roll: { axis: 0, deadzone: 0.05 },
    pitch: { axis: 1, invert: true, deadzone: 0.05 },
    power: { axis: 2, lever: true, invert: true },
    rudder: { axis: 3, deadzone: 0.08 },
    buttons: { 0: "AP_DISC", 1: "CWS", 2: "TRIM_DN", 3: "TRIM_UP" },
  },
];

const read = (pad: Gamepad, m?: AxisMap): number | undefined => {
  if (!m || m.axis >= pad.axes.length) return undefined;
  let v = pad.axes[m.axis];
  if (m.invert) v = -v;
  if (m.lever) return (v + 1) / 2;
  const dz = m.deadzone ?? 0;
  return Math.abs(v) < dz ? 0 : (v - Math.sign(v) * dz) / (1 - dz);
};

export class Controls {
  aileron = 0;
  elevator = 0;
  rudder = 0;
  power = 0.8;
  flaps = 0;
  trimRate = 0;
  brakeL = 0;
  brakeR = 0;
  parking = false;
  // Keyboard holds.
  private keys = new Set<string>();
  private padButtons = new Map<string, boolean[]>();
  padProfiles = new Map<string, Profile>();
  hasYoke = false;
  hasThrottle = false;
  hasRudder = false;
  switchEls = new Map<string, HTMLElement>();
  lamps = new Map<string, HTMLElement>();

  constructor(private app: App, panel: HTMLElement, top: number, width: number) {
    window.addEventListener("keydown", (e) => this.key(e, true));
    window.addEventListener("keyup", (e) => this.key(e, false));
    window.addEventListener("blur", () => this.keys.clear());
    this.buildSwitches(panel, top, width);
  }

  private key(e: KeyboardEvent, down: boolean) {
    if ((e.target as HTMLElement)?.tagName === "INPUT" || (e.target as HTMLElement)?.tagName === "SELECT") return;
    const k = e.code;
    const afcs = this.app.sys.afcs;
    // The split AP TRIM switch one half at a time: T holds the ARM half, Shift+Home/End the UP/DN
    // half alone (Home/End alone press both halves together, as a thumb on the switch does).
    if (k === "KeyT" && !e.repeat) {
      afcs.key(down ? "TRIM_ARM_DOWN" : "TRIM_ARM_UP");
      e.preventDefault();
      return;
    }
    if ((k === "Home" || k === "End") && (down ? e.shiftKey : this.trimHalf === k)) {
      e.preventDefault();
      if (e.repeat) return;
      this.trimHalf = down ? k : null;
      afcs.key(down ? (k === "End" ? "TRIM_NOSE_UP" : "TRIM_NOSE_DN") : "TRIM_UPDN_OFF");
      return;
    }
    // AP DISC is held: it also stops manual electric trim and ESP while down.
    if (k === "F9") {
      e.preventDefault();
      if (!e.repeat) afcs.key(down ? "AP_DISC_DOWN" : "AP_DISC_UP");
      return;
    }
    const flightKeys =["ArrowUp", "ArrowDown", "ArrowLeft", "ArrowRight", "KeyZ", "KeyX", "Home", "End", "KeyB", "Numpad7", "Numpad1", "Comma", "Period"];
    if (flightKeys.includes(k)) {
      e.preventDefault();
      if (down) this.keys.add(k);
      else this.keys.delete(k);
      return;
    }
    // CWS is held: the servos let go while the key is down.
    if (k === "KeyC" && !e.repeat) {
      this.app.sys.afcs.key(down ? "CWS_DOWN" : "CWS_UP");
      e.preventDefault();
      return;
    }
    if (!down) return;
    const sim = this.app.sys.sim;
    switch (k) {
      case "F1": this.power = 0; break;
      case "F2": this.power = Math.max(0, this.power - 0.05); break;
      case "F3": this.power = Math.min(1, this.power + 0.05); break;
      case "F4": this.power = 1; break;
      case "PageUp": this.power = Math.min(1, this.power + 0.05); break;
      case "PageDown": this.power = Math.max(0, this.power - 0.05); break;
      case "F5": this.flaps = 0; break;
      case "F6": this.flaps = Math.max(0, this.flaps - 1); break;
      case "F7": this.flaps = Math.min(2, this.flaps + 1); break;
      case "F8": this.flaps = 2; break;
      case "F10": this.app.sys.afcs.key("GA"); break;
      case "KeyP":
        if (e.shiftKey) this.parking = !this.parking;
        else this.app.paused = !this.app.paused;
        break;
      default:
        return;
    }
    e.preventDefault();
    void sim;
  }

  poll(dt: number) {
    const k = this.keys;
    // Keyboard: the yoke moves while the key is held and recentres when let go.
    const toward = (v: number, target: number, rate: number) => (Math.abs(target - v) < rate * dt ? target : v + Math.sign(target - v) * rate * dt);
    const pitchKey = (k.has("ArrowDown") ? 1 : 0) - (k.has("ArrowUp") ? 1 : 0);
    const rollKey = (k.has("ArrowRight") ? 1 : 0) - (k.has("ArrowLeft") ? 1 : 0);
    const rudKey = (k.has("KeyX") || k.has("Period") ? 1 : 0) - (k.has("KeyZ") || k.has("Comma") ? 1 : 0);
    let ail = toward(this.kbAil, rollKey * 0.6, rollKey ? 1.5 : 3);
    let ele = toward(this.kbEle, pitchKey * 0.5, pitchKey ? 1.2 : 2.5);
    let rud = toward(this.kbRud, rudKey * 0.8, rudKey ? 2 : 4);
    this.kbAil = ail;
    this.kbEle = ele;
    this.kbRud = rud;
    let trim = (k.has("End") || k.has("Numpad1") ? 1 : 0) - (k.has("Home") || k.has("Numpad7") ? 1 : 0);
    // The keyboard's trim: manual electric trim when it can run, else the manual trim wheel.
    this.app.sys.ext.trimWheel = trim;
    let brake = k.has("KeyB") ? 1 : 0;
    let bL = brake, bR = brake;

    // Game controllers.
    this.hasYoke = this.hasThrottle = this.hasRudder = false;
    const pads = navigator.getGamepads ? navigator.getGamepads() : [];
    for (const pad of pads) {
      if (!pad || !pad.connected) continue;
      let prof = this.padProfiles.get(pad.id);
      if (!prof) {
        prof = PROFILES.find((p) => p.match.test(pad.id))!;
        this.padProfiles.set(pad.id, prof);
      }
      const r = read(pad, prof.roll), p = read(pad, prof.pitch), ru = read(pad, prof.rudder), pw = read(pad, prof.power);
      if (r !== undefined && p !== undefined) {
        this.hasYoke = true;
        ail = r;
        ele = p;
      }
      if (ru !== undefined) {
        this.hasRudder = true;
        rud = ru;
      }
      if (pw !== undefined) {
        this.hasThrottle = true;
        this.power = Math.max(0, Math.min(1, pw));
      }
      const tl = read(pad, prof.toeLeft), tr = read(pad, prof.toeRight);
      if (tl !== undefined) bL = Math.max(bL, tl);
      if (tr !== undefined) bR = Math.max(bR, tr);
      // Buttons: edges for actions, levels for holds.
      const prev = this.padButtons.get(pad.id) ?? [];
      pad.buttons.forEach((b, i) => {
        const action = prof!.buttons[i];
        if (!action) return;
        const was = prev[i] ?? false;
        // + is nose up (slower trim speed in the core), as End on the keyboard.
        if (action === "TRIM_UP" && b.pressed) trim = 1;
        else if (action === "TRIM_DN" && b.pressed) trim = -1;
        else if (action === "BRAKES" && b.pressed) bL = bR = 1;
        else if (action === "PTT" && b.pressed !== was) this.app.sys.radios.ptt = b.pressed; // held
        else if (action === "CWS" && b.pressed !== was) this.app.sys.afcs.key(b.pressed ? "CWS_DOWN" : "CWS_UP"); // held
        // AP DISC is held too: down, it stops MET and interrupts ESP (PG 357, 437, 388).
        else if (action === "AP_DISC" && b.pressed !== was) this.app.sys.afcs.key(b.pressed ? "AP_DISC_DOWN" : "AP_DISC_UP");
        else if (b.pressed && !was) this.button(action);
      });
      this.padButtons.set(pad.id, pad.buttons.map((b) => b.pressed));
    }
    this.aileron = ail;
    this.elevator = ele;
    this.rudder = rud;
    this.trimRate = trim;
    this.brakeL = bL;
    this.brakeR = bR;
    // To the simulator. Electric trim on the stick interrupts the autopilot (AP disconnect).
    const sim = this.app.sys.sim;
    sim.set("CAileron", this.aileron);
    sim.set("CElevator", this.elevator);
    sim.set("CRudder", this.rudder);
    sim.set("CPowerLever", this.power);
    sim.set("CFlapSwitch", this.flaps);
    sim.set("CTrimRate", this.app.sys.afcs.servos.engaged ? 0 : this.trimRate);
    if (this.trimRate !== 0 && this.app.sys.afcs.servos.engaged) this.app.sys.afcs.key("TRIM");
    sim.set("CBrakeLeft", this.brakeL);
    sim.set("CBrakeRight", this.brakeR);
    sim.set("CParkingBrake", this.parking);
    // A strong hand on the yoke with the autopilot engaged: the pilot overpowers the servos
    // (the GFC 700 has no force disconnect, but the simulator lets the pilot fly).
    this.refreshSwitches();
  }
  private kbAil = 0;
  private trimHalf: string | null = null; // Home or End held with Shift: the UP/DN half alone
  private kbEle = 0;
  private kbRud = 0;

  button(action: string) {
    const s = this.app.sys;
    switch (action) {
      case "AP_DISC": case "CWS": case "GA": case "TRIM":
        s.afcs.key(action);
        break;
      case "FLAPS_UP": this.flaps = Math.max(0, this.flaps - 1); break;
      case "FLAPS_DN": this.flaps = Math.min(2, this.flaps + 1); break;
      case "AP": case "FD": case "AFCS_HDG": case "AFCS_NAV": case "APR": case "BC": case "AFCS_ALT": case "VS": case "FLC": case "VNV": case "NOSE_UP": case "NOSE_DN":
        s.afcs.key(action);
        break;
      case "INC": this.app.send("MFD", { kind: "knob", knob: "ALT_INNER", delta: 1 }); break;
      case "DEC": this.app.send("MFD", { kind: "knob", knob: "ALT_INNER", delta: -1 }); break;
    }
  }

  // ---- The switch panel -----------------------------------------------------------------------
  // The DA40 NG's (AFM 7.4), laid out left to right as the switches sit in the airplane: the ENGINE
  // group left of the PFD (VOTER, ECU TEST, ENGINE MASTER, FUEL PUMPS), the LIGHTS row above the PFD
  // (LANDING, TAXI, POSITION, STROBE), ESS BUS and AVIONIC MASTER under the PFD, the ELECTRIC MASTER
  // key (OFF / ON / START, spring-loaded back from START), FUEL TRANSFER and PITOT HEAT under the MFD,
  // the flap selector right of them; then the centre console: power lever, fuel valve, parking brake.
  // There is no alternator switch on this airplane: the alternator comes online by itself.
  private swRefresh: (() => void)[] = [];
  private buildSwitches(panel: HTMLElement, top: number, width: number) {
    const sim = () => this.app.sys.sim;
    const on = (id: string) => sim().control(id as any) > 0.5;
    const set = (id: string, v: number | boolean) => sim().set(id as any, Number(v));
    const div = (cls: string, parent: HTMLElement, html = "") => {
      const d = document.createElement("div");
      d.className = cls;
      if (html) d.innerHTML = html;
      parent.appendChild(d);
      return d;
    };
    const box = div("switches", panel);
    Object.assign(box.style, { left: `${width / 2 - 760}px`, top: `${top + 8}px`, width: "1520px" });
    const group = (title: string, note = "") => {
      const g = div("swgrp", box, title ? `<div class="cap">${title}</div>` : "");
      const row = div("swrow", g);
      if (note) div("note", g, note);
      return row;
    };
    // A two-position toggle (up = ON). `guard`: the red guarded switch.
    const toggle = (row: HTMLElement, id: string, label: string, opts: { red?: boolean; up?: string; down?: string; title?: string } = {}) => {
      const sw = div("sw" + (opts.red ? " red" : ""), row, `<div class="pos"><span>${opts.up ?? "ON"}</span><span>${opts.down ?? "OFF"}</span></div><div class="lever"></div><div class="name">${label}</div>`);
      sw.title = opts.title ?? label.replace(/<br>/g, " ");
      sw.onclick = () => set(id, !on(id));
      this.switchEls.set(id, sw);
      this.swRefresh.push(() => sw.classList.toggle("on", on(id)));
      return sw;
    };
    // A three-position toggle: positions top, centre, bottom; a click on the upper or lower half
    // moves it one step that way.
    const three = (row: HTMLElement, label: string, names: [string, string, string], get: () => number, put: (pos: number) => void, title: string) => {
      const sw = div("sw sw3", row, `<div class="pos3"><span>${names[0]}</span><span>${names[1]}</span><span>${names[2]}</span></div><div class="lever"></div><div class="name">${label}</div>`);
      sw.title = title;
      sw.onclick = (e) => {
        const r = (sw.querySelector(".lever") as HTMLElement).getBoundingClientRect();
        const up = e.clientY < r.top + r.height / 2;
        put(Math.max(0, Math.min(2, get() + (up ? -1 : 1))));
      };
      this.swRefresh.push(() => {
        const p = get();
        sw.classList.toggle("p0", p === 0);
        sw.classList.toggle("p1", p === 1);
        sw.classList.toggle("p2", p === 2);
      });
      return sw;
    };
    // A momentary push button, held while the pointer is down.
    const hold = (el: HTMLElement, fn: (down: boolean) => void) => {
      el.onpointerdown = (e) => {
        e.preventDefault();
        el.setPointerCapture?.(e.pointerId);
        fn(true);
      };
      el.onpointerup = el.onpointercancel = () => fn(false);
    };

    // ENGINE: VOTER (ECU A / AUTO / ECU B), ECU TEST, ENGINE MASTER (guarded), FUEL PUMPS.
    const eng = group("ENGINE");
    // SVoter: 0 AUTO, 1 ECU A, 2 ECU B; the lever: top ECU A, centre AUTO, bottom ECU B.
    const voterPos = () => [1, 0, 2][Math.round(sim().control("SVoter" as any))] ?? 1;
    three(eng, "VOTER", ["ECU A", "AUTO", "ECU B"], voterPos, (p) => set("SVoter", [1, 0, 2][p]), "ECU VOTER: ECU A / AUTO / ECU B");
    const ecu = div("pushbtn", eng, `<div class="cap"></div><div class="name">ECU<br>TEST</div>`);
    ecu.title = "ECU TEST: hold on the ground at idle";
    hold(ecu.querySelector(".cap") as HTMLElement, (d) => {
      set("SEcuTest", d);
      ecu.classList.toggle("on", d);
    });
    toggle(eng, "SEngineMaster", "MASTER", { red: true, title: "ENGINE MASTER (guarded)" });
    toggle(eng, "SFuelPump", "FUEL<br>PUMPS", { title: "Fuel pumps (ECU backup pump)" });

    // LIGHTS.
    const lights = group("LIGHTS");
    toggle(lights, "SLandingLight", "LANDING");
    toggle(lights, "STaxiLight", "TAXI");
    toggle(lights, "SPositionLights", "POSITION");
    toggle(lights, "SStrobes", "STROBE");

    // Under the PFD: ESS BUS (not for normal operation) and AVIONIC MASTER.
    const bus = group("", "EssBus not for<br>normal operation");
    toggle(bus, "SEssentialBus", "ESS<br>BUS", { title: "ESSENTIAL BUS: ON only after an alternator failure" });
    toggle(bus, "SAvionics", "AVIONIC<br>MASTER");

    // Under the MFD: the ELECTRIC MASTER key (OFF / ON / START), FUEL TRANSFER, PITOT HEAT.
    const elec = group("");
    const key = div("keysw", elec, `<div class="face"><span class="l off">OFF</span><span class="l on">ON</span><span class="l start">START</span><div class="slot"></div></div><div class="name">ELECTRIC<br>MASTER</div>`);
    key.title = "ELECTRIC MASTER key: click OFF or ON; hold START to crank (it springs back to ON)";
    const face = key.querySelector(".face") as HTMLElement;
    let starting = false;
    face.onpointerdown = (e) => {
      e.preventDefault();
      const r = face.getBoundingClientRect();
      const x = (e.clientX - r.left) / r.width;
      if (x < 0.36) {
        set("SBattery", 0);
        set("SStart", 0);
      } else if (x < 0.64 || !on("SBattery")) {
        set("SBattery", 1);
      } else {
        // START: only from ON; held while the pointer is down.
        starting = true;
        face.setPointerCapture?.(e.pointerId);
        set("SStart", 1);
      }
    };
    face.onpointerup = face.onpointercancel = () => {
      if (starting) set("SStart", 0);
      starting = false;
    };
    this.switchEls.set("SBattery", key);
    this.swRefresh.push(() => {
      const st = on("SStart") ? "start" : on("SBattery") ? "on" : "off";
      key.dataset.pos = st;
    });
    toggle(elec, "STransferPump", "FUEL<br>TRANSFER");
    toggle(elec, "SPitotHeat", "PITOT<br>HEAT");
    // FLAPS: UP, T/O, LDG.
    const fl = group("");
    three(fl, "FLAPS", ["UP", "T/O", "LDG"], () => this.flaps, (p) => (this.flaps = p), "Flap selector: UP / T/O / LDG");

    // The centre console.
    const con = group("");
    const pl = div("sel", con, `<input id="sw-power" type="range" min="0" max="100" style="width:110px"><div class="name">POWER <span id="sw-power-v"></span></div>`);
    const pin = pl.querySelector("input") as HTMLInputElement;
    pin.oninput = () => (this.power = Number(pin.value) / 100);
    this.powerIn = pin;
    this.powerV = pl.querySelector("#sw-power-v") as HTMLElement;
    const fuel = div("sel", con, `<select id="sw-fuel"><option value="1">NORMAL</option><option value="2">EMERGENCY</option><option value="0">OFF</option></select><div class="name">FUEL VALVE</div>`);
    const fs = fuel.querySelector("select") as HTMLSelectElement;
    fs.onchange = () => set("SFuelSelector", Number(fs.value));
    this.fuelSel = fs;
    const pb = div("sel", con, `<label class="park"><input id="sw-park" type="checkbox"> PARKING BRAKE</label><div class="name">trim <span id="sw-trim"></span></div>`);
    const pk = pb.querySelector("input") as HTMLInputElement;
    pk.onchange = () => (this.parking = pk.checked);
    this.parkIn = pk;
    this.trimV = pb.querySelector("#sw-trim") as HTMLElement;
  }
  private powerIn?: HTMLInputElement;
  private powerV?: HTMLElement;
  private fuelSel?: HTMLSelectElement;
  private parkIn?: HTMLInputElement;
  private trimV?: HTMLElement;
  private refreshAt = 0;
  refreshSwitches() {
    const now = performance.now();
    if (now < this.refreshAt) return;
    this.refreshAt = now + 100;
    const sim = this.app.sys.sim;
    for (const f of this.swRefresh) f();
    if (this.powerIn && document.activeElement !== this.powerIn) this.powerIn.value = String(Math.round(this.power * 100));
    if (this.powerV) this.powerV.textContent = `${Math.round(this.power * 100)}%`;
    if (this.fuelSel && document.activeElement !== this.fuelSel) this.fuelSel.value = String(sim.control("SFuelSelector"));
    if (this.parkIn) this.parkIn.checked = this.parking;
    if (this.trimV) this.trimV.textContent = `${Math.round(sim.get("TrimSpeed"))} kt`;
  }
}
