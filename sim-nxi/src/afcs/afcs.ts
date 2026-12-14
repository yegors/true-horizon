// The GFC 700 as installed in the DA40 NG: a two-axis autopilot (pitch and roll servos, a pitch
// trim servo), its flight director, and ESP. No yaw damper, no BC or LVL key, no UP/DN wheel: the
// MFD bezel has AP, FD, HDG, NAV, APR, ALT, VNV, VS, FLC, NOSE UP and NOSE DN; the stick has AP DISC,
// CWS and the split AP TRIM switch; the power lever has GO AROUND.
//
// The flight director computes an attitude (pitch and bank); the autopilot's servos drive the
// aircraft to it (the core's servo section). Lateral and vertical modes are separate state machines;
// TO, GA and LVL put both into the same named mode.
import type { Sys, AfcsApi, AfcsAnnunciation } from "../sys/contracts";
import type { CdiSource, NavReceiver } from "../sys/nav";
import { clamp, norm180, norm360, distance, FT_PER_NM, DEG } from "../nav/geo";
import { Da40ng } from "../sys/aircraft";
import { Esp } from "./esp";

export type LatMode = "ROL" | "HDG" | "GPS" | "VOR" | "LOC" | "BC" | "VAPP" | "TO" | "GA" | "LVL";
export type VerMode = "PIT" | "ALT" | "ALTS" | "ALTV" | "VS" | "FLC" | "VPTH" | "GS" | "GP" | "TO" | "GA" | "LVL";
type NavKind = "GPS" | "VOR" | "LOC" | "BC" | "VAPP";
const NAV_MODES: LatMode[] = ["GPS", "VOR", "LOC", "BC", "VAPP"];

export interface Flash {
  kind: "change" | "lost" | "ack";
  text: string;
  since: number; // sim seconds: the flash starts in its "on" half at this moment
  until: number; // sim seconds; Infinity while waiting for an acknowledgement
}

// Every tunable figure in one place. [EST] unless marked.
export const GAINS = {
  rollLimit: 25, // deg: ROL, HDG, GPS, nav capture, approaches (PG tables; the PG's prose says 22)
  navTrackLimit: 10, // deg: VOR/LOC tracking (PG 367)
  stdRate: 3, // deg/s turn-rate cap (public Garmin guide)
  rollRate: 5, // deg/s commanded roll rate
  rollAccel: 6, // deg/s^2: the roll-in and roll-out are eased
  rollTau: 1.2, // s: roll attitude loop
  pitchRate: 2.5, // deg/s commanded pitch rate (3 in GA and overspeed)
  pitchAccel: 4, // deg/s^2
  pitchTau: 1.3, // s
  pitchMin: -15, // deg, FD pitch command limits (PG 358)
  pitchMax: 16,
  flcMin: 90, // kt, the FLC Airspeed Reference range (PG 361, Table 7-2)
  flcMax: 185,
  vsAccel: 150, // fpm/s: the vertical-speed command's slew, about 0.08 g
  hdgGain: 2.5, // deg bank per deg of heading error
  trackGain: 1.6, // deg bank per deg of track error (nav modes)
  altGain: 6, // fpm per ft (ALT hold)
  pathGain: 3.5, // fpm per ft of glideslope/glidepath deviation
  vnavGain: 2, // fpm per ft of VNAV path deviation
  captureTau: [10, 20], // s: the capture's exponential, longer when fast so it never pitches harder than vsAccel
  flcTau: 10, // s: the speed error's decay in FLC
  flcAccel: 1.1, // kt/s: the most FLC asks the speed to change by
  vne: Da40ng.vne,
};

const TO_GA_PITCH = 6; // deg (PG 371)

export class Afcs implements AfcsApi {
  ann: AfcsAnnunciation = {
    lateralActive: "", lateralArmed: "", verticalActive: "", verticalArmed: [], verticalRef: "", apState: "off",
    lateralFlash: "none", verticalFlash: "none", apFlash: false, fdOn: false, cws: false, trimAnnunciation: null, maxSpeed: false,
  };
  fdCommand: { pitch: number; roll: number } | null = null;
  servos = { engaged: false, bank: 0, pitch: 0 };

  // ---- State -----------------------------------------------------------------------------------
  fdOn = false;
  apOn = false;
  cws = false;
  lat: LatMode = "ROL";
  latSource: CdiSource = "GPS"; // the CDI source the active nav mode flies
  latArmed: NavKind | null = null;
  armedSource: CdiSource = "GPS";
  apr = false; // the nav mode (active or armed) is an approach mode
  ver: VerMode = "PIT";
  altsArmed = false;
  altvArmed = false;
  vpthArmed = false;
  gsArmed = false;
  gpArmed = false;
  // References.
  rollRef = 0;
  altRef = 0;
  captureTarget = 0; // ALTS/ALTV: the altitude being captured
  captureVs = 0;
  captureH = 0;
  vnavTarget = 0;
  // VNAV acknowledgement and non-path descents.
  vnavAcked = false;
  vnavAckFlashing = false;
  vnavAckSince = 0; // sim time the acknowledgement flash began (its phase)
  nonPathSince = -1; // sim time VS/FLC took over from VPTH; -1 = no inhibit
  nonPathBeyond = false;
  // Flashes.
  latFlash: Flash | null = null;
  verFlash: Flash | null = null;
  disc: { kind: "manual" | "auto"; since: number; until: number } | null = null;
  // Pre-flight test and failures.
  pft: "off" | "wait" | "run" | "pass" | "fail" = "pass";
  pftAt = 0;
  failures = { ptch: false, roll: false, afcs: false, ptrm: false };
  fdLost = false; // IAU #1 failed
  private lastVdev = NaN;
  mistrim: string | null = null;
  private mistrimLp = { pitch: 0, roll: 0, on: 0, off: 0 };
  maxSpd = false;
  maxSpdSince = 0; // sim time MAXSPD came up (its flash's phase)
  private flashWas = { maxSpd: false, ack: false };
  stallDisconnect = true; // the PG lists stall warning as a disconnect cause; confirm on the DA40 NG
  apDiscUntil = 0; // AP DISC "held" (interrupts ESP and trim): a press holds for a moment
  apDiscHeld = false; // AP DISC held down (AP_DISC_DOWN until AP_DISC_UP)
  // The split AP TRIM switch: the ARM half and the UP/DN half (+1 nose up, -1 nose down), with the
  // times each was pressed. MET runs only with both; either alone for more than 3 s is a stuck
  // switch: PTRM, and no MET until both are let go (PG 357).
  trimSw = { arm: false, dir: 0 as -1 | 0 | 1, armSince: -1, dirSince: -1 };
  ptrmStuck = false;
  metActive = false;
  afmLog: { t: number; text: string }[] = [];
  private afmFlags = new Set<string>();

  // ---- Control-law state -----------------------------------------------------------------------
  rollOut = 0;
  private rollRateOut = 0;
  pitchOut = 0;
  private pitchRateOut = 0;
  private vsCmdS = 0; // slewed vertical-speed command
  private vsInteg = 0;
  private alphaF = 0;
  private iasDot = 0;
  private lastIas = NaN;
  private hdgTurn = 0; // the commanded heading change, unwrapped (turn direction memory)
  bugClicks = 0; // degrees the HDG knob moved the bug since the last update, signed
  private lastBug = NaN;
  private lastHdg = NaN;
  private established = 0; // s with the nav deviation small (10 deg bank limit when tracking)
  private lastSelAlt = NaN;
  private lastSource: CdiSource = "GPS";
  private autoSlewAt = -100;
  manualCdiAt = -100; // sim time of the pilot's last CDI softkey press
  private lastGsDev = NaN;
  private lastGpDev = NaN;
  private lastStation: unknown = null;
  private lastPowered = false;
  private lastToFrom: string | null = null;
  private lastVtf = false;
  private airWas = true;
  private wasGround = true;
  lastFdTarget = { pitch: 0, roll: 0 };
  esp: Esp;

  constructor(private sys: Sys) {
    this.esp = new Esp(sys, this);
  }

  private get t() {
    return this.sys.time.sim;
  }

  // ---- Inputs ----------------------------------------------------------------------------------
  key(raw: string) {
    const k = raw === "AFCS_HDG" ? "HDG" : raw === "AFCS_NAV" ? "NAV" : raw === "AFCS_ALT" ? "ALT" : raw;
    const s = this.sys;
    // The stick and power-lever switches work whatever the AFCS's state.
    switch (k) {
      case "AP_DISC":
        return this.apDisc();
      case "AP_DISC_DOWN":
        this.apDisc();
        this.apDiscHeld = true;
        return;
      case "AP_DISC_UP":
        this.apDiscHeld = false;
        return;
      case "TRIM":
      case "TRIM_ARM":
        return this.trimArm();
      // The split AP TRIM switch, each half held: ARM (left half), and UP / DN (right half).
      case "TRIM_ARM_DOWN":
        return this.trimSwitch(true, this.trimSw.dir);
      case "TRIM_ARM_UP":
        return this.trimSwitch(false, this.trimSw.dir);
      case "TRIM_NOSE_UP":
        return this.trimSwitch(this.trimSw.arm, 1);
      case "TRIM_NOSE_DN":
        return this.trimSwitch(this.trimSw.arm, -1);
      case "TRIM_UPDN_OFF":
        return this.trimSwitch(this.trimSw.arm, 0);
      case "CWS":
        this.cwsDown();
        this.cwsUp();
        return;
      case "CWS_DOWN":
        return this.cwsDown();
      case "CWS_UP":
        return this.cwsUp();
      case "GA":
        return this.goAround();
    }
    if (!this.fdPowered()) return;
    if (!this.attValid()) return; // nothing engages without attitude
    if (this.fdLost) return; // IAU #1 failed: no flight director, no AP
    // A yellow loss flash stops when a mode key of its axis is pressed (PG 360), whether or not
    // the key can select its mode now.
    if (this.fdOn) {
      if ((k === "HDG" || k === "NAV" || k === "APR") && this.latFlash?.kind === "lost") this.latFlash = null;
      if ((k === "ALT" || k === "VS" || k === "FLC" || k === "VNV" || k === "APR") && this.verFlash?.kind === "lost") this.verFlash = null;
    }
    // The air-data modes need the air data (the ADC): without it their keys do nothing.
    if ((k === "ALT" || k === "VS" || k === "FLC" || k === "VNV") && !this.airValid()) return;
    switch (k) {
      case "AP":
        return this.apKey();
      case "FD":
        if (this.apOn) return; // the FD key does nothing while the AP is engaged (PG 356)
        if (this.fdOn) this.fdOff();
        else this.fdDefault();
        return;
      case "HDG":
        return this.hdgKey();
      case "NAV":
        return this.navKey(false);
      case "APR":
        return this.navKey(true);
      case "ALT":
        return this.altKey();
      case "VS":
        return this.vsKey();
      case "FLC":
        return this.flcKey();
      case "VNV":
        return this.vnvKey();
      case "NOSE_UP":
        return this.nose(1);
      case "NOSE_DN":
        return this.nose(-1);
      case "BC":
        return; // no BC key on this installation: the back course comes with NAV
    }
  }

  private attValid() {
    return this.sys.sensors.att.valid;
  }
  private airValid() {
    return this.sys.sensors.air.valid;
  }

  // The FD on in its default modes: ROL (per the roll-hold table) and PIT, ALTS armed.
  fdDefault() {
    this.fdOn = true;
    this.setLat("ROL", false);
    this.setVer("PIT");
    this.armAlts();
    this.airWas = this.airValid();
    this.syncOutputs();
  }
  fdOff() {
    this.fdOn = false;
    this.lat = "ROL";
    this.ver = "PIT";
    this.latArmed = null;
    this.apr = false;
    this.altsArmed = this.altvArmed = this.vpthArmed = this.gsArmed = this.gpArmed = false;
    this.latFlash = this.verFlash = null;
    this.maxSpd = false;
  }
  private ensureFd() {
    if (!this.fdOn) this.fdDefault();
  }
  private syncOutputs() {
    const att = this.sys.sensors.att;
    this.rollOut = att.roll;
    this.pitchOut = att.pitch;
    this.rollRateOut = this.pitchRateOut = 0;
    this.vsCmdS = this.sys.sim.get("VerticalFpm");
    this.vsInteg = 0;
  }

  private rollHoldRef(bank: number) {
    if (Math.abs(bank) < 6) return 0;
    return clamp(bank, -GAINS.rollLimit, GAINS.rollLimit);
  }

  private setLat(m: LatMode, wingsLevel: boolean) {
    this.lat = m;
    if (m === "ROL") this.rollRef = wingsLevel ? 0 : this.rollHoldRef(this.sys.sensors.att.roll);
    if (m === "HDG") this.hdgTurn = norm180(this.sys.refs.selectedHeading - this.sys.sensors.att.heading);
    if (!NAV_MODES.includes(m) && !this.latArmed) this.apr = false;
    this.established = 0;
    if (this.latFlash && this.latFlash.kind === "lost") this.latFlash = null;
  }
  private setVer(m: VerMode) {
    const s = this.sys;
    const prev = this.ver;
    this.ver = m;
    if (m === "PIT") s.refs.selectedPitch = clamp(s.sensors.att.pitch, GAINS.pitchMin, GAINS.pitchMax);
    if (m !== "ALTS" && m !== "ALTV" && this.verFlash?.kind === "change" && prev !== m) this.verFlash = null;
    if (this.verFlash && this.verFlash.kind === "lost") this.verFlash = null;
    this.vsInteg = 0;
  }
  private armAlts() {
    // ALTS arms with PIT, VS, FLC, TO/GA and VPTH; never with ALT, GS or GP.
    if (this.ver === "ALT" || this.ver === "GS" || this.ver === "GP" || this.ver === "LVL" || !this.airValid()) return;
    this.altsArmed = true;
  }
  private flashLat(kind: "change" | "lost", text: string) {
    this.latFlash = { kind, text, since: this.t, until: this.t + 10 };
  }
  private flashVer(kind: "change" | "lost", text: string) {
    this.verFlash = { kind, text, since: this.t, until: this.t + 10 };
  }

  // ---- Keys ------------------------------------------------------------------------------------
  engageInhibited(): boolean {
    const s = this.sys;
    const att = s.sensors.att;
    if (this.pft !== "pass" || !this.servoPowered()) return true;
    if (!att.valid || !s.sensors.air.valid) return true;
    if (this.failures.afcs || this.failures.ptch || this.failures.roll) return true;
    if (this.t < this.apDiscUntil || this.apDiscHeld) return true;
    if (Math.abs(att.roll) > 75 || Math.abs(att.pitch) > 50) return true;
    // A stall warning disconnects the AP (PG 385): it does not engage into one either (ESP's
    // Level mode waits for the warning to stop).
    if (this.stallDisconnect && s.sim.get("StallWarning") > 0.5) return true;
    return false;
  }
  private apKey() {
    if (this.apOn) {
      this.disconnect("manual");
      return;
    }
    if (this.engageInhibited()) return;
    this.ensureFd();
    // TO is a flight-director-only attitude reference for the rotation (PG 381): the autopilot
    // engages in the default PIT/ROL instead, on the ground (the pre-flight check) or after lift-off.
    // GA stays: after a go around the AP may be re-engaged and flies it (Archer NXi PG 7, same GFC 700
    // software). [EST] for TO in the air: no text, treated like the ground.
    if (this.ver === "TO" || this.lat === "TO") {
      this.setLat("ROL", false);
      this.setVer("PIT");
      this.armAlts();
    }
    this.engage();
  }
  engage() {
    this.apOn = true;
    this.disc = null;
    this.sys.audio.stopTone("ap-disconnect");
    this.syncOutputs();
    // On the ground it is engaged only for the pre-flight check; in the air note the AFM limits.
    this.afmFlags.clear();
    this.checkAfm(true);
  }
  disconnect(kind: "manual" | "auto") {
    if (!this.apOn) return;
    this.apOn = false;
    this.cws = false;
    if (kind === "manual") {
      this.disc = { kind, since: this.t, until: this.t + 5 };
      this.sys.audio.tone("ap-disconnect", 2);
    } else {
      this.disc = { kind, since: this.t, until: Infinity };
      this.sys.audio.tone("ap-disconnect", 3600);
    }
  }
  private apDisc() {
    // AP DISC: disconnects, and silences and clears a disconnect already annunciated. Held, it
    // interrupts the trim and ESP; during the pre-flight test it fails it (PG 386).
    this.apDiscUntil = this.t + 0.6;
    if (this.pft === "wait" || this.pft === "run") {
      this.pftFail();
      return;
    }
    if (this.apOn) {
      this.disconnect("manual");
      return;
    }
    if (this.disc) {
      this.disc = null;
      this.sys.audio.stopTone("ap-disconnect");
    }
  }
  private trimArm() {
    // AP TRIM (the ARM half): disconnects the AP; after a disconnect it silences the tone (and
    // acknowledges an automatic one).
    if (this.apOn) {
      this.disconnect("manual");
      return;
    }
    if (this.disc) {
      this.sys.audio.stopTone("ap-disconnect");
      if (this.disc.kind === "auto") this.disc = null;
    }
  }
  // The split AP TRIM switch: the ARM half and the UP/DN half, each as held now.
  trimSwitch(arm: boolean, dir: -1 | 0 | 1) {
    const sw = this.trimSw;
    if (arm && !sw.arm) {
      sw.armSince = this.t;
      this.trimArm(); // the ARM contact disconnects the AP and silences the disconnect tone
    }
    if (!arm) sw.armSince = -1;
    if (dir && dir !== sw.dir) sw.dirSince = this.t;
    if (!dir) sw.dirSince = -1;
    sw.arm = arm;
    sw.dir = dir;
  }
  // Whether manual electric trim can run: powered, the test passed, no AFCS or trim failure, no
  // stuck switch, AP DISC not held (AFM 4A preflight: holding AP DISC stops MET), the AP off.
  metAvailable(): boolean {
    const s = this.sys;
    if (!this.servoPowered() || this.pft !== "pass") return false;
    if (this.failures.afcs || this.failures.ptrm || this.ptrmStuck) return false;
    if (this.apDiscHeld || this.t < this.apDiscUntil) return false;
    return !this.apOn;
  }
  // MET's speed: slower when fast (PG 383); about 20 s end to end at 70 KIAS, 33 s at 150 [EST].
  private metRate(): number {
    const ias = Math.max(0, this.sys.sim.get("Ias"));
    return 0.1 * clamp(1.6 - ias / 150, 0.45, 1); // trim travel (of 2) per second
  }
  private updateTrim() {
    const s = this.sys;
    const sw = this.trimSw;
    // A failed trim servo (PTRM) or AFCS: no autotrim in the core either.
    s.sim.set("FTrimServo", this.failures.ptrm || this.failures.afcs ? 1 : 0);
    // One half alone for more than 3 s: a stuck switch. PTRM until both halves are let go.
    const alone = sw.arm !== (sw.dir !== 0);
    if (alone) {
      // Alone since it was pressed, or since the other half was let go.
      if (this.aloneSince < 0) this.aloneSince = this.t;
      if (this.t - this.aloneSince > 3) this.ptrmStuck = true;
    } else this.aloneSince = -1;
    if (!sw.arm && !sw.dir) this.ptrmStuck = false;
    // The switch's own MET (both halves), at the scheduled speed; the trim of the controls (the
    // stick's trim hat, the keyboard's trim keys: both halves together) is held to the same rules.
    const ok = this.metAvailable();
    this.metActive = ok && sw.arm && sw.dir !== 0;
    const scale = this.metRate() * 6; // the core's trim input moves 1/6 of the travel per second
    if (this.metActive) s.sim.set("CTrimRate", sw.dir * scale);
    else if (s.sim.control("CTrimRate") !== 0) {
      // MET unavailable: the keyboard's trim keys turn the manual trim wheel instead (a hand on the
      // wheel works whatever the electrics; at MET's low-speed rate [EST]); the stick's hat stops.
      const wheel = Math.sign(s.ext.trimWheel ?? 0);
      if (!ok) s.sim.set("CTrimRate", wheel && !this.apOn ? wheel * 0.1 * 6 : 0);
      else s.sim.set("CTrimRate", Math.sign(s.sim.control("CTrimRate")) * scale);
    }
  }
  private aloneSince = -1;

  private cwsDown() {
    const s = this.sys;
    if (this.cws || !this.fdPowered() || !this.attValid() || this.fdLost) return;
    this.cws = true;
    if (!this.fdOn) this.fdDefault(); // CWS with the FD off turns it on in ROL/PIT (PG 358)
  }
  private cwsUp() {
    if (!this.cws) return;
    this.cws = false;
    const s = this.sys;
    const att = s.sensors.att, air = s.sensors.air;
    // New references where the modes take them (PG 362-380).
    switch (this.ver) {
      case "PIT":
        s.refs.selectedPitch = clamp(att.pitch, GAINS.pitchMin, GAINS.pitchMax);
        break;
      case "VS":
        s.refs.selectedVs = clamp(Math.round(air.vs / 100) * 100, -3000, 1500) || 0;
        break;
      case "FLC":
        s.refs.selectedIas = clamp(Math.round(air.ias), GAINS.flcMin, GAINS.flcMax);
        break;
      case "ALT":
        if (!this.altReachedInCws) this.altRef = Math.round(air.alt / 10) * 10;
        break;
      case "TO":
      case "GA":
      case "LVL":
        this.setVer("PIT");
        this.setLat("ROL", false);
        this.armAlts();
        break;
    }
    if (this.lat === "ROL") this.rollRef = this.rollHoldRef(att.roll);
    this.altReachedInCws = false;
    this.syncOutputs();
  }
  private altReachedInCws = false;

  private goAround() {
    const s = this.sys;
    if (!this.fdPowered() || !this.attValid() || this.fdLost) return;
    const onGround = s.sim.get("OnGround") > 0.5;
    if (this.apOn) this.disconnect("manual"); // no lift computer: GA disengages the AP (PG 357)
    this.fdOn = true;
    this.latArmed = null;
    this.apr = false;
    this.gsArmed = this.gpArmed = this.vpthArmed = this.altvArmed = false;
    const m = onGround ? "TO" : "GA";
    this.setLat(m, true);
    this.setVer(m);
    this.altsArmed = s.refs.selectedAltitude >= s.sensors.air.alt + 400;
    this.syncOutputs();
    if (!onGround) {
      // With an approach loaded the button also activates the missed approach, when the CDI is on
      // GPS, or on VOR/LOC with a valid frequency tuned (PG 357).
      const plan = s.fms.plan();
      const src = s.cdi.source;
      const rx = src === "GPS" ? null : s.nav.rx[src === "NAV1" ? 0 : 1];
      const sourceOk = src === "GPS" || (!!rx && !!rx.tuned && rx.valid);
      if (plan.approachLoaded && !plan.missedActive && sourceOk) {
        s.fms.activateMissed();
        // The missed approach is flown on GPS: the CDI goes back to GPS from the localizer or VOR
        // [EST: G1000 NXi behaviour, to confirm with the pilot].
        if (src !== "GPS" && s.fms.plan().missedActive) {
          s.cdi.set("GPS");
          this.lastSource = "GPS";
        }
      }
    }
  }

  private hdgKey() {
    this.ensureFd();
    if (this.lat === "HDG") {
      this.setLat("ROL", false);
      return;
    }
    if (NAV_MODES.includes(this.lat) && !(this.latArmed && this.apr)) {
      // HDG replaces an active nav mode; with an approach that was flying, its GS/GP goes too (an
      // active glideslope or glidepath to PIT, the pilot's own selection: no flash).
      if (this.apr) this.cancelVerticalApproach(true);
      this.apr = false;
    }
    // An armed approach (LOC and GS armed while GPS flew) stays armed: vectors to final.
    this.setLat("HDG", false);
  }

  // What NAV or APR would engage now from the CDI source, or null if the source is not usable.
  private navTarget(approach: boolean): { kind: NavKind; source: CdiSource; dots: number; gs: boolean; gp: boolean } | null {
    const s = this.sys;
    const src = s.cdi.source;
    const g = s.fms.guidance;
    if (src === "GPS") {
      // APR with an ILS loaded and its localizer tuned: LOC (and GS) armed, GPS flies until capture.
      if (approach && g.approachLocFrequency) {
        const i = s.radios.nav.findIndex((n) => Math.abs(n.active - (g.approachLocFrequency as number)) < 0.004);
        if (i >= 0) {
          const rx = s.nav.rx[i];
          return { kind: "LOC", source: i === 0 ? "NAV1" : "NAV2", dots: Infinity, gs: !!(rx.tuned && (rx.tuned as any).gs_lat !== undefined) || /ILS/.test(g.approachType ?? ""), gp: false };
        }
      }
      if (!g.active || !(s.sensors.gps.valid || s.sensors.gps.dr)) return null;
      if (approach && !g.approachType) return null; // no approach loaded: APR does nothing
      const dots = Math.abs(-g.xtk / Math.max(0.01, g.fullScaleNm)) * 2;
      const vertical = /LPV|L\/VNAV|LNAV\+V|LP\+V|RNAV|GPS/.test(g.approachType ?? "") && !/ILS|LOC|VOR|LDA|SDF|NDB/.test(g.approachType ?? "");
      return { kind: "GPS", source: "GPS", dots, gs: false, gp: approach && vertical && !/^LNAV$|LNAV(?!\+)|LP(?!\+|V)/.test(g.phase) };
    }
    const i = src === "NAV1" ? 0 : 1;
    const rx = s.nav.rx[i];
    if (!rx.tuned || !rx.valid) return null;
    const dots = Math.abs(rx.deviation);
    if (rx.isLoc) {
      const front = rx.locCourse ?? s.refs.selectedCourse[i];
      const reversed = Math.abs(norm180(s.sensors.att.heading - front)) > 105;
      if (reversed) return { kind: "BC", source: src, dots, gs: false, gp: false };
      return { kind: "LOC", source: src, dots, gs: approach && (rx.tuned as any).gs_lat !== undefined, gp: false };
    }
    return { kind: approach ? "VAPP" : "VOR", source: src, dots, gs: false, gp: false };
  }

  private navKey(approach: boolean) {
    const navActive = NAV_MODES.includes(this.lat);
    // The key of the active (or armed) mode cancels it.
    if (approach ? this.apr : (navActive || this.latArmed) && !this.apr) {
      if (approach) this.cancelVerticalApproach(true);
      if (this.latArmed) this.latArmed = null;
      else if (navActive) this.setLat("ROL", false);
      this.apr = false;
      return;
    }
    const tgt = this.navTarget(approach);
    if (!tgt) return; // the source is not valid: the key is ignored (and the FD stays off)
    this.ensureFd();
    if (!approach && this.apr) {
      // NAV while an approach mode is active or armed: the same nav mode without GS/GP.
      this.cancelVerticalApproach(true);
      this.apr = false;
      // VOR approach back to VOR navigation (its en-route sensitivity).
      if (this.lat === "VAPP") this.lat = "VOR";
      if (this.latArmed === "VAPP") this.latArmed = "VOR";
      if (navActive && this.latArmed === null) return;
    }
    if (approach && navActive && this.latSource === tgt.source && this.lat === (tgt.kind === "VAPP" ? "VOR" : tgt.kind)) {
      // APR over the same active nav mode converts it.
      this.apr = true;
      if (tgt.kind === "VAPP") this.lat = "VAPP";
      this.armApproachVertical(tgt);
      return;
    }
    this.apr = approach;
    if (tgt.dots < 1 && this.sys.cdi.source === tgt.source) {
      this.latArmed = null;
      this.lat = tgt.kind;
      this.latSource = tgt.source;
      this.established = 0;
      if (this.latFlash?.kind === "lost") this.latFlash = null;
    } else {
      this.latArmed = tgt.kind;
      this.armedSource = tgt.source;
    }
    if (approach) this.armApproachVertical(tgt);
  }
  private armApproachVertical(tgt: { gs: boolean; gp: boolean }) {
    if (tgt.gs && this.ver !== "GS") this.gsArmed = true;
    if (tgt.gp && this.ver !== "GP") this.gpArmed = true;
  }
  // Cancels GS/GP armed, and drops an active GS/GP to PIT.
  private cancelVerticalApproach(dropActive: boolean) {
    this.gsArmed = this.gpArmed = false;
    if (dropActive && (this.ver === "GS" || this.ver === "GP")) {
      this.setVer("PIT");
      this.armAlts();
    }
  }

  private leaveVpth() {
    // Another vertical key in VPTH: VPTH goes back to armed (PG 372).
    if (this.ver === "VPTH") {
      this.vpthArmed = true;
      this.vnavAcked = true;
      this.nonPathSince = this.t;
      this.nonPathBeyond = false;
    }
  }
  private altKey() {
    const s = this.sys;
    this.ensureFd();
    if (this.ver === "ALT") {
      this.setVer("PIT");
      this.armAlts();
      return;
    }
    this.leaveVpth();
    if (this.ver === "GS" || this.ver === "GP") this.gsArmed = this.gpArmed = false;
    this.altRef = Math.round(s.sensors.air.alt / 10) * 10;
    this.setVer("ALT");
    this.altsArmed = this.altvArmed = false;
  }
  private vsKey() {
    const s = this.sys;
    this.ensureFd();
    if (this.ver === "VS") {
      this.setVer("PIT");
      this.armAlts();
      return;
    }
    this.leaveVpth();
    if (this.ver === "GS" || this.ver === "GP") this.gsArmed = this.gpArmed = false;
    s.refs.selectedVs = clamp(Math.round(s.sensors.air.vs / 100) * 100, -3000, 1500) || 0; // never -0
    this.setVer("VS");
    this.armAlts();
    this.vsCmdS = s.sim.get("VerticalFpm");
  }
  private flcKey() {
    const s = this.sys;
    this.ensureFd();
    if (this.ver === "FLC") {
      this.setVer("PIT");
      this.armAlts();
      return;
    }
    this.leaveVpth();
    if (this.ver === "GS" || this.ver === "GP") this.gsArmed = this.gpArmed = false;
    s.refs.selectedIas = clamp(Math.round(s.sensors.air.ias), GAINS.flcMin, GAINS.flcMax);
    this.setVer("FLC");
    this.armAlts();
    this.vsCmdS = s.sim.get("VerticalFpm");
  }
  vnavAvailable(): boolean {
    const s = this.sys;
    return s.cdi.source === "GPS" && !!s.fms.guidance.vnav && s.fms.guidance.active && !s.sensors.gps.dr;
  }
  private vnvKey() {
    const s = this.sys;
    const v = s.fms.guidance.vnav;
    if (!this.vnavAvailable()) return;
    this.ensureFd();
    if (this.ver === "VPTH") {
      // The key deselects its active mode (PG 356): PIT with ALTS armed, VNV flight control off.
      this.setVer("PIT");
      this.armAlts();
      this.vpthArmed = this.altvArmed = false;
      return;
    }
    // Within 5 min of the path (or on it already): a press in ALT acknowledges the descent (PG 373).
    const todSoon = !!v && (v.pathActive || (v.todInSeconds !== null && v.todInSeconds <= 300));
    if (this.vpthArmed) {
      // After a non-path descent (VS/FLC/PIT taken over), VPTH stays armed but will not recapture
      // at once; pressing VNV twice (off, then on again: a fresh arm) allows it (PG 375).
      // In ALT within 5 min of the path a press is the descent's acknowledgement, never a cancel:
      // the pilot answering the flashing VPTH (or confirming again) must not lose the descent.
      if (this.ver === "ALT" && todSoon) {
        this.vnavAcked = true;
        this.vnavAckFlashing = false;
        return;
      }
      this.vpthArmed = false;
      this.altvArmed = false;
      return;
    }
    this.vpthArmed = true;
    this.vnavAcked = this.ver !== "ALT" || !!todSoon;
    this.nonPathSince = -1;
    this.armVnavCapture();
  }
  // Which altitude capture goes with VPTH: ALTV for the VNV target when it comes first in the
  // descent, otherwise ALTS for the Selected Altitude.
  private armVnavCapture() {
    const s = this.sys;
    const v = s.fms.guidance.vnav;
    if (this.ver === "ALT" || this.ver === "GS" || this.ver === "GP") {
      this.altvArmed = false;
      return;
    }
    if (v && v.targetAlt > s.refs.selectedAltitude + 1 && (this.vpthArmed || this.ver === "VPTH")) {
      this.altvArmed = true;
    } else {
      this.altvArmed = false;
      this.altsArmed = true;
    }
  }
  private nose(dir: 1 | -1) {
    const s = this.sys;
    if (!this.fdOn) return;
    switch (this.ver) {
      case "PIT":
        s.refs.selectedPitch = clamp(s.refs.selectedPitch + 0.5 * dir, GAINS.pitchMin, GAINS.pitchMax);
        break;
      case "VS":
        s.refs.selectedVs = clamp(s.refs.selectedVs + 100 * dir, -3000, 1500);
        break;
      case "FLC":
        // Nose up is slower.
        s.refs.selectedIas = clamp(s.refs.selectedIas - dir, GAINS.flcMin, GAINS.flcMax);
        break;
      case "TO":
      case "GA":
        this.setVer("PIT");
        s.refs.selectedPitch = clamp(s.sensors.att.pitch + 0.5 * dir, GAINS.pitchMin, GAINS.pitchMax);
        if (this.lat === "TO" || this.lat === "GA") this.setLat("ROL", false);
        this.armAlts();
        break;
    }
  }

  // ESP's Level mode: the AP engages in LVL/LVL.
  engageLevel() {
    this.fdOn = true;
    this.latArmed = null;
    this.apr = false;
    this.gsArmed = this.gpArmed = this.vpthArmed = this.altvArmed = this.altsArmed = false;
    this.setLat("LVL", true);
    this.setVer("LVL");
    this.engage();
    this.sys.audio.say("Engaging Autopilot");
  }

  // ---- Power, the pre-flight test, failures ------------------------------------------------------
  private pftFail() {
    this.pft = "fail";
    this.sys.audio.tone("ap-disconnect", 1);
  }
  resetForScenario() {
    const s = this.sys;
    this.fdOff();
    this.apOn = false;
    this.cws = false;
    this.disc = null;
    s.audio.stopTone("ap-disconnect");
    // A warm start is already powered and tested; a cold one runs the test at power-up.
    const warm = s.sensors.poweredFor >= 100;
    this.pft = warm ? "pass" : "wait";
    this.pftAt = this.t;
    this.lastPowered = warm ? true : this.servoPowered();
    this.mistrim = null;
    this.mistrimLp = { pitch: 0, roll: 0, on: 0, off: 0 };
    this.maxSpd = false;
    this.lat = "ROL";
    this.ver = "PIT";
    this.latSource = this.armedSource = "GPS";
    this.rollRef = this.altRef = this.captureTarget = this.captureVs = this.captureH = this.vnavTarget = 0;
    this.vnavAcked = this.vnavAckFlashing = false;
    this.nonPathSince = -1;
    this.nonPathBeyond = false;
    this.altReachedInCws = false;
    this.apDiscUntil = 0;
    this.apDiscHeld = false;
    this.trimSw = { arm: false, dir: 0, armSince: -1, dirSince: -1 };
    this.ptrmStuck = false;
    this.metActive = false;
    s.refs.selectedPitch = 0;
    s.refs.selectedVs = 0;
    s.refs.selectedIas = clamp(Math.round(s.sensors.air.ias || 100), GAINS.flcMin, GAINS.flcMax);
    // The filters and the memories that compare one frame with the last.
    this.hdgTurn = 0;
    this.bugClicks = 0;
    this.lastBug = this.lastHdg = this.lastIas = NaN;
    this.iasDot = 0;
    this.alphaF = 0;
    this.established = 0;
    this.lastGsDev = this.lastGpDev = NaN;
    this.lastStation = null;
    this.lastToFrom = null;
    this.autoSlewAt = this.manualCdiAt = -100;
    this.lastSelAlt = s.refs.selectedAltitude;
    this.lastSource = s.cdi.source;
    this.wasGround = s.sim.get("OnGround") > 0.5;
    this.afmLog = [];
    this.afmFlags.clear();
    this.esp.reset();
    this.syncOutputs();
    this.lastFdTarget = { pitch: this.pitchOut, roll: this.rollOut };
    this.fillAnnunciation();
  }

  // The power of the two halves (AFM 7.10 breaker panel; PG 355). The flight director runs in GIA 1
  // (IAU #1) on the essential bus, with the PFD; the servos (AUTOPILOT breaker) and GIA 2 are on the
  // avionic bus, which AVIONIC MASTER OFF or ESSENTIAL BUS ON (it is fed from the main bus) sheds.
  fdPowered(): boolean {
    return this.sys.power.on;
  }
  servoPowered(): boolean {
    // The AUTOPILOT circuit breaker pulled (PG 388 step 4; the instructor station) takes them too.
    return this.sys.power.avionics && !this.sys.ext.apBreakerPulled;
  }

  private updatePower(dt: number) {
    const s = this.sys;
    const on = this.servoPowered();
    if (on && !this.lastPowered) {
      this.pft = "wait";
      this.pftAt = this.t;
    }
    if (!this.fdPowered()) {
      // GIA 1 and the PFD dark: nothing left to show or hear.
      if (this.fdOn) this.fdOff();
      this.apOn = false;
      this.cws = false;
      this.disc = null;
      s.audio.stopTone("ap-disconnect");
      if (this.pft !== "wait") this.pft = "off";
    } else if (!on && this.lastPowered) {
      // The servos and GIA 2 lost with GIA 1 still up: the system failure (Table 7-6: red AFCS,
      // the AP and MET unavailable, the FD still available). An engaged AP drops as an automatic
      // disconnect: the red/white AP flashing and the tone until AP DISC. The FD keeps its modes.
      if (this.apOn) this.disconnect("auto");
      this.pft = "off";
    }
    this.lastPowered = on;
    if (!on) return;
    // The servos are tested once the AHRS and air data are valid: red AFCS until then, then PFT for
    // a few seconds, then the disconnect tone once (AFM 4A).
    if (this.pft === "wait" && s.sensors.att.valid && s.sensors.air.valid) {
      this.pft = "run";
      this.pftAt = this.t;
    }
    if (this.pft === "run" && this.t - this.pftAt > 6) {
      this.pft = "pass";
      s.audio.tone("ap-disconnect", 1);
    }
    void dt;
  }

  // Auto disconnects and FD loss.
  private updateMonitors() {
    const s = this.sys;
    const f = (s.ext.afcsFailures ?? {}) as Partial<typeof this.failures> & { iau1?: boolean; iau2?: boolean };
    // An IAU (GIA 63W) failure takes the AP and MET (the system failure, red AFCS); IAU #1 also runs
    // the flight director, so its failure takes the FD too (PG 355).
    this.failures = { ptch: !!f.ptch, roll: !!f.roll, afcs: !!f.afcs || !!f.iau1 || !!f.iau2, ptrm: !!f.ptrm };
    this.fdLost = !!f.iau1;
    if (this.fdLost) {
      if (this.apOn) this.disconnect("auto");
      if (this.fdOn) this.fdOff();
    }
    if (!this.attValid()) {
      // No attitude: the FD is removed and the AP disengages (PG 360).
      if (this.apOn) this.disconnect("auto");
      if (this.fdOn) this.fdOff();
      return;
    }
    if (this.apOn) {
      if (this.failures.afcs || this.failures.ptch || this.failures.roll) this.disconnect("auto");
      else if (!this.airValid()) this.disconnect("auto");
      else if (this.stallDisconnect && s.sim.get("StallWarning") > 0.5) this.disconnect("auto");
      else if (this.pft !== "pass") this.disconnect("auto");
    }
  }

  // ---- The update ------------------------------------------------------------------------------
  update(dt: number) {
    if (dt <= 0) return;
    const s = this.sys;
    this.updatePower(dt);
    this.updateFilters(dt);
    if (this.fdPowered()) {
      this.updateMonitors();
      this.watchSelections();
      if (this.fdOn) {
        this.checkNavValidity();
        this.updateCaptures(dt);
      }
      if (this.fdOn) this.computeCommands(dt);
    }
    this.updateTrim();
    this.updateFlashes();
    // Every flash starts in its "on" half the moment it begins.
    if (this.maxSpd && !this.flashWas.maxSpd) this.maxSpdSince = this.t;
    if (this.vnavAckFlashing && !this.flashWas.ack) this.vnavAckSince = this.t;
    this.flashWas = { maxSpd: this.maxSpd, ack: this.vnavAckFlashing };
    this.esp.update(dt);
    this.updateMistrim(dt);
    if (this.apOn) this.checkAfm(false);
    // Outputs.
    const engaged = this.apOn && !this.cws && this.servoPowered();
    this.servos.engaged = engaged;
    this.servos.bank = this.rollOut;
    this.servos.pitch = this.pitchOut;
    this.fdCommand = this.fdOn && s.sensors.att.valid ? { pitch: this.pitchOut, roll: this.rollOut } : null;
    this.wasGround = s.sim.get("OnGround") > 0.5;
    this.fillAnnunciation();
  }

  private updateFilters(dt: number) {
    const s = this.sys;
    const ias = s.sim.get("Ias");
    if (!isNaN(this.lastIas)) {
      const raw = (ias - this.lastIas) / dt;
      this.iasDot += (clamp(raw, -10, 10) - this.iasDot) * Math.min(1, dt / 1.2);
    }
    this.lastIas = ias;
    const alpha = s.sim.get("Pitch") - this.gammaDeg();
    this.alphaF += (alpha - this.alphaF) * Math.min(1, dt / 0.8);
  }
  private gammaDeg(): number {
    const s = this.sys;
    const v = Math.max(20, s.sim.get("Tas")) * 101.27; // fpm
    return Math.atan2(s.sim.get("VerticalFpm"), v) / DEG;
  }

  // The Selected Altitude, the CDI source and the heading bug, watched for the modes they affect.
  private watchSelections() {
    const s = this.sys;
    const sa = s.refs.selectedAltitude;
    if (!isNaN(this.lastSelAlt) && sa !== this.lastSelAlt) {
      // Turning ALT SEL while ALTS is capturing drops to PIT with ALTS armed for the new value; in
      // ALT nothing changes (PG 363-364). It also acknowledges a VNAV descent (PG 373).
      if (this.ver === "ALTS") {
        this.setVer("PIT");
        this.altsArmed = true;
      }
      if (this.vpthArmed && this.ver === "ALT") {
        const v = s.fms.guidance.vnav;
        if (v && (v.pathActive || (v.todInSeconds !== null && v.todInSeconds <= 300))) this.vnavAcked = true;
      }
      if (this.vpthArmed || this.ver === "VPTH") this.armVnavCapture();
    }
    this.lastSelAlt = sa;
    // Vectors-to-final activated while the approach mode itself is flying: ROL, wings level (PG 379).
    const vtf = !!(s.fms.plan() as { vtf?: boolean }).vtf;
    if (vtf && !this.lastVtf && this.fdOn && this.apr && !this.latArmed && NAV_MODES.includes(this.lat)) {
      this.flashLat("lost", this.lat);
      this.revertLat();
    }
    this.lastVtf = vtf;
    // The FMS asks for the GPS -> LOC switch on an ILS: make it if the localizer is tuned.
    const g = s.fms.guidance;
    if (g.autoSlewToLoc) {
      this.autoSlewAt = this.t;
      if (s.cdi.source === "GPS" && g.approachLocFrequency) {
        const i = s.radios.nav.findIndex((n) => Math.abs(n.active - (g.approachLocFrequency as number)) < 0.004);
        if (i >= 0 && s.nav.rx[i].valid && s.nav.rx[i].isLoc) s.cdi.set(i === 0 ? "NAV1" : "NAV2");
      }
    }
    const src = s.cdi.source;
    if (src !== this.lastSource) {
      // The pilot's CDI softkey is a manual change; the FMS's switch to the localizer is automatic.
      const automatic = this.t - this.manualCdiAt > 0.5 && this.lastSource === "GPS" && src !== "GPS";
      if (automatic) {
        // GPS steering continues until the LOC captures; LOC is armed if APR was not pressed (PG 369).
        if (this.fdOn && !this.latArmed && this.lat === "GPS") {
          this.latArmed = "LOC";
          this.armedSource = src;
          this.apr = false;
        } else if (this.fdOn && this.latArmed === "GPS") {
          // GPS only armed (HDG or ROL intercepting): it could never capture on the localizer's CDI;
          // the armed mode follows the switch to LOC. [EST]
          this.latArmed = "LOC";
          this.armedSource = src;
        }
      } else if (this.fdOn) {
        // A manual source change reverts an active nav mode to ROL, wings level.
        if (NAV_MODES.includes(this.lat) && this.latSource !== src) {
          this.flashLat("lost", this.lat === "VAPP" ? "VAPP" : this.lat);
          this.revertLat();
        }
        if (this.latArmed && this.armedSource !== src && !(this.latArmed === "LOC" && this.lastSource === "GPS")) {
          this.latArmed = null;
          if (!NAV_MODES.includes(this.lat)) this.cancelVerticalApproach(false);
        }
      }
    }
    this.lastSource = src;
  }

  private revertLat() {
    this.lat = "ROL";
    this.rollRef = 0; // after a reversion ROL always rolls wings level (PG 367)
    if (!this.latArmed) {
      this.apr = false;
      this.gsArmed = this.gpArmed = false;
    }
    this.established = 0;
  }
  private revertVer(lost: string) {
    this.ver = "PIT";
    this.sys.refs.selectedPitch = clamp(this.sys.sensors.att.pitch, GAINS.pitchMin, GAINS.pitchMax);
    this.flashVer("lost", lost);
    this.armAlts();
  }

  // A display going reversionary drops an active VPTH to PIT (not on a vertical direct-to), VPTH and
  // its capture re-armed for a recapture (PG 374).
  displayReverted(verticalDirectTo: boolean) {
    if (!this.fdOn || this.ver !== "VPTH" || verticalDirectTo) return;
    this.revertVer("VPTH");
    this.vpthArmed = true;
    this.vnavAcked = true;
    this.armVnavCapture();
  }

  private rxFor(src: CdiSource): NavReceiver | null {
    return src === "GPS" ? null : this.sys.nav.rx[src === "NAV1" ? 0 : 1];
  }

  // Loss of the data a mode needs: lateral to ROL wings level, vertical to PIT, the lost mode's
  // name flashing black on yellow (PG 360).
  private checkNavValidity() {
    const s = this.sys;
    const g = s.fms.guidance;
    const gpsOk = (s.sensors.gps.valid || s.sensors.gps.dr) && g.active;
    if (this.lat === "GPS") {
      const ok = gpsOk && (g.couplable || g.headingLeg !== null);
      // An ILS flown in GPS NAV past the FAF after the CDI has switched to the LOC: ROL (PG 379).
      let fafTrap = false;
      if (ok && s.cdi.source !== "GPS" && this.latArmed === "LOC") {
        const plan = s.fms.plan();
        const from = plan.legs[plan.fromIndex];
        if (from && from.isFaf) fafTrap = true;
      }
      if (!ok || fafTrap) {
        this.flashLat("lost", "GPS");
        this.revertLat();
      }
    } else if (this.lat === "VOR" || this.lat === "VAPP" || this.lat === "LOC" || this.lat === "BC") {
      const rx = this.rxFor(this.latSource);
      const wantLoc = this.lat === "LOC" || this.lat === "BC";
      const ok = !!rx && !!rx.tuned && rx.valid && rx.isLoc === wantLoc;
      if (ok && rx!.tuned !== this.lastStation && this.lastStation && (this.lat === "VOR" || this.lat === "VAPP")) {
        // Another VOR tuned: ROL, VOR re-armed (PG 369).
        const kind = this.lat;
        this.revertLat();
        this.latArmed = kind;
        this.armedSource = this.latSource;
        this.lastStation = rx!.tuned;
        return;
      }
      if (!ok) {
        this.flashLat("lost", this.lat);
        this.revertLat();
      } else this.lastStation = rx!.tuned;
    }
    if (this.latArmed === "GPS" && !gpsOk) this.latArmed = null;
    // Vertical.
    const air = s.sensors.air.valid;
    if (!air && ["ALT", "ALTS", "ALTV", "VS", "FLC", "VPTH"].includes(this.ver)) this.revertVer(this.ver);
    // No altitude capture without the altitude: ALTS (and ALTV) drop with the air data and come back
    // with it in PIT.
    if (!air) this.altsArmed = this.altvArmed = false;
    else if (!this.airWas && this.ver === "PIT") this.armAlts();
    this.airWas = air;
    if (this.ver === "GS") {
      const rx = this.rxFor(this.latSource);
      if (!rx || !rx.gsValid || !rx.isLoc || this.lat !== "LOC") this.revertVer("GS");
    } else if (this.ver === "GP") {
      if (!g.glidepath || !g.glidepath.valid || !gpsOk || this.lat !== "GPS") this.revertVer("GP");
    } else if (this.ver === "VPTH") {
      if (!this.vnavAvailable()) {
        // End of the VNAV profile: ALT at the last target; otherwise a loss of the path.
        const lastTarget = this.vnavTarget;
        if (Math.abs(s.sensors.air.alt - lastTarget) < 150 && lastTarget > 0) {
          this.altRef = Math.round(lastTarget / 10) * 10;
          this.setVer("ALT");
          this.vpthArmed = this.altvArmed = this.altsArmed = false;
        } else {
          this.revertVer("VPTH");
        }
      } else if (s.fms.guidance.vnav) {
        // Off the path by more than 200 ft in an overspeed, or a jump of more than 200 ft in the
        // deviation (a flight plan edit) that leaves it beyond 200 ft: PIT, VPTH re-armed (PG 374).
        const vdev = s.fms.guidance.vnav.vdevFt;
        const jump = !isNaN(this.lastVdev) && Math.abs(vdev - this.lastVdev) > 200 && Math.abs(vdev) > 200;
        if ((Math.abs(vdev) > 200 && this.maxSpd) || jump) {
          this.revertVer("VPTH");
          this.vpthArmed = true;
          this.vnavAcked = true;
          this.armVnavCapture();
        }
      }
    }
    this.lastVdev = this.ver === "VPTH" && s.fms.guidance.vnav ? s.fms.guidance.vnav.vdevFt : NaN;
    if ((this.vpthArmed || this.altvArmed) && !this.vnavAvailable() && this.ver !== "VPTH" && this.ver !== "ALTV") {
      this.vpthArmed = false;
      this.altvArmed = false;
      this.vnavAckFlashing = false;
    }
  }

  // ---- Armed -> active ---------------------------------------------------------------------------
  private updateCaptures(dt: number) {
    const s = this.sys;
    const g = s.fms.guidance;
    const air = s.sensors.air;
    const vsNow = s.sim.get("VerticalFpm");
    // Lateral capture.
    if (this.latArmed) {
      const cap = this.lateralCaptureReady(this.latArmed, this.armedSource);
      if (cap) {
        const kind = this.latArmed;
        this.lat = kind;
        this.latSource = this.armedSource;
        this.latArmed = null;
        this.established = 0;
        this.flashLat("change", kind);
      }
    }
    // Established on a VOR/LOC: tracking bank limit after 10 s within half a dot.
    if (this.lat === "VOR" || this.lat === "VAPP" || this.lat === "LOC" || this.lat === "BC") {
      const rx = this.rxFor(this.latSource);
      if (rx && Math.abs(rx.deviation) < 0.5) this.established += dt;
      else if (rx && Math.abs(rx.deviation) > 1.2) this.established = 0;
    }

    // GS / GP capture.
    if (this.gsArmed && this.lat === "LOC" && this.apr) {
      const rx = this.rxFor(this.latSource);
      if (rx && rx.gsValid && rx.isLoc) {
        const d = rx.gsDev; // + fly up (aircraft below)
        const crossed = !isNaN(this.lastGsDev) && Math.sign(this.lastGsDev) !== Math.sign(d);
        if (Math.abs(d) < 0.2 || crossed) {
          this.leaveVpth();
          this.vpthArmed = false;
          this.ver = "GS";
          this.gsArmed = false;
          this.altsArmed = this.altvArmed = false;
          this.flashVer("change", "GS");
          this.vsInteg = 0;
        }
        this.lastGsDev = d;
      }
    } else this.lastGsDev = NaN;
    if (this.gpArmed && this.lat === "GPS" && this.apr && g.glidepath && g.glidepath.valid && !g.susp) {
      const plan = s.fms.plan();
      const faf = plan.legs.findIndex((l) => l.isFaf);
      const pastFaf = faf >= 0 ? plan.activeIndex >= faf : g.approachActive;
      const d = g.glidepath.dots;
      const crossed = !isNaN(this.lastGpDev) && Math.sign(this.lastGpDev) !== Math.sign(d);
      if (pastFaf && (Math.abs(d) < 0.2 || crossed) && Math.abs(-g.xtk / Math.max(0.01, g.fullScaleNm)) < 1) {
        this.vpthArmed = false;
        this.ver = "GP";
        this.gpArmed = false;
        this.altsArmed = this.altvArmed = false;
        this.flashVer("change", "GP");
        this.vsInteg = 0;
      }
      this.lastGpDev = d;
    } else this.lastGpDev = NaN;

    // VNAV.
    const v = g.vnav;
    if (this.vpthArmed && this.vnavAvailable() && v) {
      const todIn = v.todInSeconds;
      const needAck = this.ver === "ALT";
      // Acknowledgement flash from a minute before the path (PG 373).
      this.vnavAckFlashing = needAck && !this.vnavAcked && todIn !== null && todIn <= 60;
      const saBelow = s.refs.selectedAltitude <= air.alt - 75;
      let inhibit = false;
      if (this.nonPathSince >= 0) {
        if (Math.abs(v.vdevFt) > 250) this.nonPathBeyond = true;
        inhibit = !(this.t - this.nonPathSince >= 10 && this.nonPathBeyond && Math.abs(v.vdevFt) < 200);
        if (!inhibit) this.nonPathSince = -1;
      }
      const reached = (v.pathActive || (todIn !== null && todIn <= 1)) && v.vdevFt > -40 && v.vdevFt < 300;
      const okMode = ["ALT", "PIT", "VS", "FLC", "ALTS"].includes(this.ver);
      if (reached && saBelow && !inhibit && okMode && (!needAck || this.vnavAcked)) {
        this.vpthArmed = false;
        this.vnavAckFlashing = false;
        this.ver = "VPTH";
        this.vnavTarget = v.targetAlt;
        this.flashVer("change", "VPTH");
        this.armVnavCapture();
        this.vsCmdS = vsNow;
      }
    } else this.vnavAckFlashing = false;
    if (this.ver === "VPTH" && v) {
      if (!v.pathActive && v.todInSeconds !== null && v.todInSeconds > 2 && Math.abs(v.targetAlt - this.vnavTarget) > 1) {
        // The FMS has moved on to the next vertical waypoint, whose descent has not begun: a level
        // segment. VPTH never descends ahead of its path: ALT at the altitude reached (the last
        // target), VPTH re-armed for the next descent (PG 372, 375).
        const reached = Math.abs(air.alt - this.vnavTarget) < 150 && this.vnavTarget > 0 ? this.vnavTarget : air.alt;
        this.altRef = Math.round(reached / 10) * 10;
        this.ver = "ALT";
        this.flashVer("change", "ALT");
        this.altsArmed = this.altvArmed = false;
        this.vpthArmed = true;
        this.vnavAcked = true;
        this.vnavTarget = v.targetAlt;
      } else if (v.targetAlt !== this.vnavTarget) {
        this.vnavTarget = v.targetAlt;
        this.armVnavCapture();
      }
    }

    // Altitude capture: ALTS and ALTV.
    const target = this.altvArmed && v ? v.targetAlt : s.refs.selectedAltitude;
    const armed = this.altvArmed ? "ALTV" : this.altsArmed ? "ALTS" : null;
    if (armed && ["PIT", "VS", "FLC", "TO", "GA", "VPTH"].includes(this.ver)) {
      const err = target - air.alt;
      const toward = vsNow * err > 0;
      const lead = Math.max(50, (Math.abs(vsNow) * this.captureTau(vsNow)) / 60);
      if (toward && Math.abs(err) <= lead) {
        if (this.ver === "VPTH") {
          // VPTH goes back to armed for the next descent: after ALTV for the next leg (PG 375); after
          // ALTS (the Selected Altitude stopped the descent) ready to go on once it is lowered [EST].
          this.vpthArmed = true;
          this.vnavAcked = false;
        }
        this.ver = armed;
        this.captureTarget = target;
        this.captureVs = this.vsCmdS = vsNow;
        this.captureH = err;
        this.altRef = target;
        if (armed === "ALTV") this.altvArmed = false;
        else this.altsArmed = false;
        this.verFlash = { kind: "change", text: armed, since: this.t, until: this.t + 10 };
        if (this.cws) this.altReachedInCws = true;
      }
    }
    if (this.ver === "ALTS" || this.ver === "ALTV") {
      // The FMS sequencing past the waypoint being captured (its next target is lower) is not a
      // change of the target: the capture goes on to the altitude it was capturing, then ALT with
      // VPTH re-armed. [EST: told apart by the new target lying below, close to the capture]
      const sequenced = !!v && v.targetAlt < this.captureTarget - 1 && Math.abs(air.alt - this.captureTarget) < 300;
      if (this.ver === "ALTV" && v && !sequenced && Math.abs(v.targetAlt - this.captureTarget) > 1) {
        // The VNV target changed while capturing it: PIT with VPTH and its capture armed (PG 376).
        this.setVer("PIT");
        this.vpthArmed = true;
        this.vnavAcked = true;
        this.armVnavCapture();
      } else if (Math.abs(this.captureTarget - air.alt) < 50) {
        const wasV = this.ver === "ALTV";
        this.altRef = Math.round(this.captureTarget);
        this.ver = "ALT";
        this.flashVer("change", "ALT");
        if (this.cws) this.altReachedInCws = true;
        if (wasV) {
          this.vpthArmed = true;
          this.vnavAcked = true;
        }
      }
    }
  }

  // The altitude capture's time constant: about 10 s, longer from a steep climb or descent.
  private captureTau(vs: number): number {
    return clamp(Math.abs(vs) / GAINS.vsAccel, GAINS.captureTau[0], GAINS.captureTau[1]);
  }

  // Whether an armed lateral mode would roll out on its course if it captured now (sec. 14.4).
  private lateralCaptureReady(kind: NavKind, src: CdiSource): boolean {
    const s = this.sys;
    if (s.cdi.source !== src) return false;
    const tas = Math.max(50, s.sensors.air.tas || s.sim.get("Tas"));
    const trk = s.sensors.gps.valid ? s.sensors.gps.trackMag : s.sensors.att.heading;
    const v = tas * 0.5144;
    const radiusNm = (v * v) / (9.81 * Math.tan(15 * DEG)) / 1852;
    let xtkNm: number, course: number, dots: number;
    if (kind === "GPS") {
      const g = s.fms.guidance;
      if (!g.active) return false;
      xtkNm = Math.abs(g.xtk);
      course = g.dtk; // magnetic
      dots = Math.abs(g.xtk / Math.max(0.01, g.fullScaleNm)) * 2;
      // Within the CDI's scale the FMS's roll steering flies the intercept itself (after a
      // direct-to, NAV turns the aircraft onto the course at once). [EST]
      if (dots < 2 && g.rollSteering !== undefined) return true;
    } else {
      const rx = this.rxFor(src);
      if (!rx || !rx.valid || !rx.tuned) return false;
      if ((kind === "LOC" || kind === "BC") !== rx.isLoc) return false;
      const i = src === "NAV1" ? 0 : 1;
      dots = Math.abs(rx.deviation);
      if (dots >= 2.4) return false;
      const geo = this.navGeometry(kind, rx, i);
      xtkNm = Math.abs(geo.xtkLeftNm);
      course = geo.course;
      // The localizer is not captured more than 105 deg off its course (PG 379).
      if (kind === "LOC" && Math.abs(norm180(s.sensors.att.heading - course)) > 105) return false;
    }
    const intercept = Math.min(90, Math.abs(norm180(trk - course)));
    const lead = radiusNm * (1 - Math.cos(intercept * DEG)) + (v * 2 * Math.sin(intercept * DEG)) / 1852;
    return xtkNm <= Math.max(lead, 0.02) || (dots < 0.5 && intercept < 20);
  }

  // The geometry of a VOR or localizer course: the course flown and the cross-track distance to
  // the left of it (positive when the course lies to the right).
  private navGeometry(kind: NavKind, rx: NavReceiver, i: number): { course: number; xtkLeftNm: number; distNm: number } {
    const s = this.sys;
    const pos = { lat: s.sim.get("Latitude"), lon: s.sim.get("Longitude") };
    const st = rx.tuned as any;
    const distNm = st ? distance(pos, st) : 10;
    let degPerDot: number, course: number;
    if (rx.isLoc) {
      degPerDot = (st?.width ?? 5) / 4;
      course = rx.locCourse ?? s.refs.selectedCourse[i];
    } else {
      degPerDot = 5;
      course = s.refs.selectedCourse[i];
    }
    // A radial or localizer course is referenced to the station's own declination; the track is
    // magnetic at the aircraft. Put the course in the aircraft's frame (SEA's 20° E against about 15.5°
    // here: without it the tracking stands off the radial).
    if (st && typeof st.var === "number" && s.sensors.gps.valid) course = norm360(course + st.var - s.sensors.gps.magVar);
    let dots = rx.deviation;
    if (kind === "BC") {
      course = norm360(course + 180);
      dots = -dots;
    }
    const xtkLeftNm = Math.max(0.05, distNm) * Math.sin(clamp(dots, -2.5, 2.5) * degPerDot * DEG);
    return { course, xtkLeftNm, distNm };
  }

  // ---- Commands --------------------------------------------------------------------------------
  private bankLimit(): number {
    const tas = Math.max(40, this.sys.sim.get("Tas")) * 0.5144;
    const stdRate = Math.atan((tas * GAINS.stdRate * DEG) / 9.81) / DEG;
    let lim = Math.min(GAINS.rollLimit, stdRate);
    const tracking = (this.lat === "VOR" || this.lat === "VAPP" || this.lat === "LOC" || this.lat === "BC") && this.established > 10;
    if (tracking) lim = Math.min(lim, GAINS.navTrackLimit);
    return lim;
  }

  private headingBank(target: number): number {
    const att = this.sys.sensors.att;
    return clamp(GAINS.hdgGain * norm180(target - att.heading), -this.bankLimit(), this.bankLimit());
  }

  // The bank toward a course: an intercept angle from the cross-track, then the bank that turns the
  // track onto it.
  private courseBank(course: number, xtkLeftNm: number, kxDegPerNm: number, maxIntercept = 45): number {
    const s = this.sys;
    const trk = s.sensors.gps.valid ? s.sensors.gps.trackMag : s.sensors.att.heading;
    const intercept = clamp(kxDegPerNm * xtkLeftNm, -maxIntercept, maxIntercept);
    const desired = course + intercept;
    const lim = this.bankLimit();
    return clamp(GAINS.trackGain * norm180(desired - trk), -lim, lim);
  }

  private lateralTarget(dt: number): number {
    const s = this.sys;
    const att = s.sensors.att;
    const g = s.fms.guidance;
    // The heading bug's turn direction: the bug turns the aircraft the way the knob moved it, even
    // past 180 degrees; more than 330 degrees at once reverses (PG 368).
    const bug = s.refs.selectedHeading;
    if (this.lat === "HDG" && !isNaN(this.lastBug)) {
      // The knob's clicks, as turned (several in a frame can add to more than 180 degrees).
      const moved = this.bugClicks !== 0 ? this.bugClicks : norm180(bug - this.lastBug);
      this.hdgTurn += moved - norm180(att.heading - this.lastHdg);
      if (Math.abs(this.hdgTurn) > 330) this.hdgTurn = norm180(this.hdgTurn);
      if (Math.abs(this.hdgTurn) <= 180) this.hdgTurn = norm180(bug - att.heading);
    } else this.hdgTurn = norm180(bug - att.heading);
    this.lastBug = bug;
    this.lastHdg = att.heading;
    this.bugClicks = 0;
    void dt;
    switch (this.lat) {
      case "ROL":
        return this.rollRef;
      case "HDG": {
        const lim = this.bankLimit();
        return clamp(GAINS.hdgGain * this.hdgTurn, -lim, lim);
      }
      case "GPS": {
        if (g.headingLeg !== null && g.headingLeg !== undefined && !g.couplable) return this.headingBank(g.headingLeg);
        const lim = this.bankLimit();
        if (typeof g.rollSteering === "number" && isFinite(g.rollSteering) && s.ext.fmsRollSteering !== false) {
          return clamp(g.rollSteering, -lim, lim);
        }
        // No roll steering from the FMS: fly the leg from its desired track and cross-track.
        const kx = g.phase === "ENR" || g.phase === "OCN" ? 40 : g.phase === "TERM" || g.phase === "DPRT" ? 70 : 110;
        return this.courseBank(g.dtk, -g.xtk, kx);
      }
      case "VOR":
      case "VAPP":
      case "LOC":
      case "BC": {
        const i = this.latSource === "NAV1" ? 0 : 1;
        const rx = s.nav.rx[i];
        if (!rx.tuned) return 0;
        const geo = this.navGeometry(this.lat, rx, i);
        if (this.lat === "VOR" || this.lat === "VAPP") {
          // Over the station the deviation is meaningless: hold the course (the cone of confusion).
          const cone = geo.distNm < Math.max(0.6, (s.sensors.air.alt / 6076) * 1.2);
          if (rx.toFrom !== this.lastToFrom) this.lastToFrom = rx.toFrom;
          if (cone) return this.courseBank(geo.course, 0, 0);
          return this.courseBank(geo.course, geo.xtkLeftNm, this.lat === "VAPP" ? 110 : 60);
        }
        return this.courseBank(geo.course, geo.xtkLeftNm, 110, 40);
      }
      case "TO":
      case "GA":
      case "LVL":
        return 0;
    }
    return 0;
  }

  // The vertical command: a pitch attitude, or a vertical speed the path loop turns into one.
  private verticalTarget(): { pitch?: number; vs?: number } {
    const s = this.sys;
    const air = s.sensors.air;
    const g = s.fms.guidance;
    const gsKt = s.sensors.gps.valid ? s.sensors.gps.gs : s.sim.get("Tas");
    switch (this.ver) {
      case "PIT":
        return { pitch: s.refs.selectedPitch };
      case "TO":
      case "GA":
        return { pitch: TO_GA_PITCH };
      case "LVL":
        return { vs: 0 };
      case "ALT":
        return { vs: clamp(GAINS.altGain * (this.altRef - air.alt), -800, 800) };
      case "ALTS":
      case "ALTV": {
        // An exponential onto the target from the vertical speed at capture (tau ~12 s at 1000 fpm).
        const err = this.captureTarget - air.alt;
        const h0 = Math.max(50, Math.abs(this.captureH));
        const v0 = Math.max(150, Math.abs(this.captureVs));
        let vs = (v0 * err) / h0;
        // Close in, never weaker than the altitude hold that follows.
        if (Math.abs(vs) < Math.abs(err) * GAINS.altGain) vs = err * GAINS.altGain;
        return { vs: clamp(vs, -v0 - 100, v0 + 100) };
      }
      case "VS":
        return { vs: s.refs.selectedVs };
      case "FLC":
        return { vs: this.flcVs(s.refs.selectedIas, true) };
      case "VPTH": {
        const v = g.vnav;
        if (!v) return { vs: 0 };
        const nominal = -gsKt * 101.27 * Math.tan(Math.max(0, v.fpa) * DEG);
        const corr = clamp(-GAINS.vnavGain * v.vdevFt, -500, 500);
        // Never below the active VNV target (an at-or-above constraint is a floor): close on it
        // no faster than the altitude hold would.
        const floor = -GAINS.altGain * Math.max(0, air.alt - v.targetAlt);
        return { vs: Math.min(0, Math.max(nominal + corr, floor)) };
      }
      case "GS": {
        const rx = this.rxFor(this.latSource);
        if (!rx || !rx.tuned) return { vs: 0 };
        const st = rx.tuned as any;
        const pos = { lat: s.sim.get("Latitude"), lon: s.sim.get("Longitude") };
        const dFt = Math.max(300, distance(pos, { lat: st.gs_lat ?? st.lat, lon: st.gs_lon ?? st.lon }) * FT_PER_NM);
        const belowFt = dFt * Math.tan(rx.gsDev * 0.35 * DEG);
        const angle = st.gs_angle ?? 3;
        const nominal = -gsKt * 101.27 * Math.tan(angle * DEG);
        return { vs: nominal + clamp(GAINS.pathGain * belowFt, -700, 700) };
      }
      case "GP": {
        const gp = g.glidepath;
        if (!gp) return { vs: 0 };
        const nominal = -gsKt * 101.27 * Math.tan((gp.angle || 3) * DEG);
        return { vs: nominal + clamp(-GAINS.pathGain * gp.devFt, -700, 700) };
      }
    }
    return { pitch: s.sensors.att.pitch };
  }

  // FLC: the vertical speed that brings the speed to its reference, from the speed error and the
  // acceleration. It never climbs or descends away from the Selected Altitude (PG 366).
  private flcVs(ref: number, towardSelected: boolean): number {
    const s = this.sys;
    const ias = s.sim.get("Ias");
    const vsNow = s.sim.get("VerticalFpm");
    const tasMs = Math.max(25, s.sim.get("Tas") * 0.5144);
    const e = ias - ref;
    const want = clamp(-e / GAINS.flcTau, -GAINS.flcAccel, GAINS.flcAccel); // kt/s
    const dGamma = clamp(((this.iasDot - want) * 0.5144) / 9.81, -0.08, 0.08); // rad
    let vs = vsNow + dGamma * tasMs * 196.85; // m/s -> fpm
    if (towardSelected) {
      const sa = s.refs.selectedAltitude, alt = s.sensors.air.alt;
      if (sa > alt + 20) vs = Math.max(0, vs);
      else if (sa < alt - 20) vs = Math.min(0, vs);
      else vs = GAINS.altGain * (sa - alt);
    }
    return clamp(vs, -3000, 2000);
  }

  private computeCommands(dt: number) {
    const s = this.sys;
    const att = s.sensors.att;
    const ias = s.sim.get("Ias");
    // Lateral.
    let rollTarget = this.lateralTarget(dt);
    // Vertical.
    const vt = this.verticalTarget();
    const tasFpm = Math.max(40, s.sim.get("Tas")) * 101.27;
    let pitchTarget: number;
    let pathMode = false;
    if (vt.vs !== undefined) {
      pathMode = true;
      const accel = GAINS.vsAccel * (this.ver === "GS" || this.ver === "GP" ? 1.2 : 1);
      this.vsCmdS += clamp(vt.vs - this.vsCmdS, -accel * dt, accel * dt);
      const vsErr = this.vsCmdS - s.sim.get("VerticalFpm");
      if (this.ver !== "FLC") this.vsInteg = clamp(this.vsInteg + vsErr * dt * 0.15, -300, 300);
      const gammaCmd = Math.atan2(this.vsCmdS + this.vsInteg, tasFpm) / DEG;
      pitchTarget = gammaCmd + this.alphaF;
    } else {
      pitchTarget = vt.pitch!;
      this.vsCmdS = s.sim.get("VerticalFpm");
    }
    // Overspeed protection: PIT, VS, FLC, VPTH, ALTS, ALTV (PG 387). The pitch is held at what keeps
    // the speed just under Vne, and MAXSPD flashes.
    const protectedMode = ["PIT", "VS", "FLC", "VPTH", "ALTS", "ALTV"].includes(this.ver);
    const vmax = GAINS.vne - 2;
    if (protectedMode && s.sensors.air.valid) {
      const projected = ias + s.sensors.air.iasTrend;
      const protVs = this.flcVs(vmax, false);
      const protPitch = Math.atan2(protVs, tasFpm) / DEG + this.alphaF;
      if (!this.maxSpd && projected >= vmax && pitchTarget < protPitch) this.maxSpd = true;
      if (this.maxSpd) {
        if (ias < GAINS.vne - 5 && pitchTarget >= protPitch - 0.3) this.maxSpd = false;
        else pitchTarget = Math.max(pitchTarget, protPitch);
      }
    } else this.maxSpd = false;
    void pathMode;
    pitchTarget = clamp(pitchTarget, GAINS.pitchMin, GAINS.pitchMax);
    // CWS: the FD follows the aircraft (pitch except on a glidepath; roll in ROL).
    if (this.cws) {
      if (!["GS", "GP"].includes(this.ver)) pitchTarget = att.pitch;
      if (this.lat === "ROL") rollTarget = att.roll;
    }
    this.lastFdTarget = { pitch: pitchTarget, roll: rollTarget };
    // Shape: rate- and acceleration-limited towards the targets, so the servos ease in and out.
    const fast = this.ver === "GA" || this.ver === "TO" || this.maxSpd;
    const pr = fast ? 3 : GAINS.pitchRate;
    const wantP = clamp((pitchTarget - this.pitchOut) / GAINS.pitchTau, -pr, pr);
    this.pitchRateOut += clamp(wantP - this.pitchRateOut, -GAINS.pitchAccel * dt, GAINS.pitchAccel * dt);
    this.pitchOut += this.pitchRateOut * dt;
    const wantR = clamp((rollTarget - this.rollOut) / GAINS.rollTau, -GAINS.rollRate, GAINS.rollRate);
    this.rollRateOut += clamp(wantR - this.rollRateOut, -GAINS.rollAccel * dt, GAINS.rollAccel * dt);
    this.rollOut += this.rollRateOut * dt;
    if (this.cws) {
      this.pitchOut = ["GS", "GP"].includes(this.ver) ? this.pitchOut : att.pitch;
      if (this.lat === "ROL") this.rollOut = att.roll;
      this.pitchRateOut = this.rollRateOut = 0;
    }
  }

  // ---- Flashes, mistrim, the AFM's limits ----------------------------------------------------------
  private updateFlashes() {
    const t = this.t;
    if (this.latFlash && t >= this.latFlash.until) this.latFlash = null;
    if (this.verFlash && t >= this.verFlash.until) this.verFlash = null;
    // ALTS/ALTV flash "up to 10 s": it stops when ALT takes over.
    if (this.verFlash && this.verFlash.kind === "change" && this.verFlash.text !== this.ver) this.verFlash = null;
    if (this.latFlash && this.latFlash.kind === "change" && this.latFlash.text !== this.lat) this.latFlash = null;
    if (this.disc && t >= this.disc.until) this.disc = null;
  }

  private updateMistrim(dt: number) {
    const s = this.sys;
    const lp = this.mistrimLp;
    if (!this.apOn || this.cws) {
      lp.pitch = lp.roll = 0;
      lp.on = lp.off = 0;
      this.mistrim = null;
      return;
    }
    const k = Math.min(1, dt / 5);
    lp.pitch += (s.sim.get("ServoEffortPitch") - lp.pitch) * k;
    lp.roll += (s.sim.get("ServoEffortRoll") - lp.roll) * k;
    // Sustained effort over half the clutch's force (0.3 of elevator or aileron travel in the
    // core) for 10 s posts the mistrim; under 30 % for 3 s clears it [EST].
    const clutchHalf = 0.15;
    const worst = Math.abs(lp.pitch) >= Math.abs(lp.roll) ? "pitch" : "roll";
    const mag = Math.abs(worst === "pitch" ? lp.pitch : lp.roll);
    if (mag > clutchHalf) {
      lp.on += dt;
      lp.off = 0;
    } else if (mag < clutchHalf * 0.6) {
      lp.off += dt;
      lp.on = 0;
    }
    if (lp.on > 10) {
      if (worst === "pitch") this.mistrim = lp.pitch > 0 ? "↑ELE" : "↓ELE";
      else this.mistrim = lp.roll > 0 ? "AIL→" : "←AIL";
    }
    if (lp.off > 3) this.mistrim = null;
  }

  // The AFM's autopilot limitations are not enforced by the system; note any exceedance for the
  // A/B evaluation (AFM: 70-165 KIAS, 800 ft AGL, 200 ft AGL on an approach, off for take-off and landing).
  private checkAfm(atEngage: boolean) {
    const s = this.sys;
    if (s.sim.get("OnGround") > 0.5) return;
    const ias = s.sensors.air.ias;
    const agl = s.sim.get("HeightFt");
    const onApproach = this.ver === "GS" || this.ver === "GP" || this.apr;
    const note = (id: string, text: string) => {
      if (this.afmFlags.has(id)) return;
      this.afmFlags.add(id);
      this.afmLog.push({ t: Math.round(this.t), text: (atEngage ? "engaged " : "") + text });
      if (this.afmLog.length > 50) this.afmLog.shift();
    };
    if (ias < 70) note("slow", `AP below 70 KIAS (${Math.round(ias)})`);
    if (ias > 165) note("fast", `AP above 165 KIAS (${Math.round(ias)})`);
    if (onApproach ? agl < 200 : agl < 800) note(onApproach ? "low-apr" : "low", `AP below ${onApproach ? 200 : 800} ft AGL (${Math.round(agl)})`);
    if (s.sensors.fail.static) note("altstatic", "AP with the static source failed");
  }

  // ---- The annunciation everyone else reads --------------------------------------------------------
  armedSlots(): { slot1: string | null; slot2: string | null; vpthSlot: 1 | 2 | 0 } {
    const cap = this.altvArmed ? "ALTV" : this.altsArmed ? "ALTS" : null;
    const appr = this.gsArmed ? "GS" : this.gpArmed ? "GP" : null;
    const vpth = this.vpthArmed;
    if (this.ver === "ALTS" || this.ver === "ALTV") return { slot1: "ALT", slot2: vpth ? "VPTH" : appr, vpthSlot: vpth ? 2 : 0 };
    if (cap) return { slot1: cap, slot2: vpth && appr ? `${appr}/V` : vpth ? "VPTH" : appr, vpthSlot: vpth ? 2 : 0 };
    if (vpth) return { slot1: "VPTH", slot2: appr, vpthSlot: 1 };
    return { slot1: null, slot2: appr, vpthSlot: 0 };
  }

  verticalRefText(): { digits: string; unit: string; arrow: string } | null {
    const s = this.sys;
    switch (this.ver) {
      case "ALT":
        return { digits: String(Math.round(this.altRef)), unit: "FT", arrow: "" };
      case "ALTS":
      case "ALTV":
        return { digits: String(Math.round(this.captureTarget)), unit: "FT", arrow: "" };
      case "VS": {
        const v = s.refs.selectedVs;
        return { digits: String(Math.abs(v)), unit: "FPM", arrow: v > 0 ? "↑" : v < 0 ? "↓" : "" };
      }
      case "FLC":
        return { digits: String(Math.round(s.refs.selectedIas)), unit: "KT", arrow: "" };
    }
    return null;
  }

  latArmedText(): string {
    if (!this.latArmed) return "";
    return this.latArmed;
  }

  private fillAnnunciation() {
    const a = this.ann;
    const on = this.fdOn && this.fdPowered();
    a.fdOn = on;
    a.lateralActive = on ? this.lat : "";
    a.lateralArmed = on ? this.latArmedText() : "";
    a.verticalActive = on ? this.ver : "";
    const slots = this.armedSlots();
    a.verticalArmed = on ? [slots.slot1, slots.slot2].filter((x): x is string => !!x) : [];
    const ref = this.verticalRefText();
    a.verticalRef = on && ref ? `${ref.arrow}${ref.digits}${ref.unit}` : "";
    a.lateralFlash = this.latFlash ? (this.latFlash.kind === "lost" ? "lost" : "change") : "none";
    a.verticalFlash = this.verFlash ? (this.verFlash.kind === "lost" ? "lost" : "change") : this.vnavAckFlashing ? "ack" : "none";
    a.apState = this.pft === "run" ? "pft" : this.pft === "fail" ? "pft-fail" : this.apOn ? "on" : this.disc ? (this.disc.kind === "manual" ? "disconnect-manual" : "disconnect-auto") : "off";
    a.apFlash = !!this.disc;
    a.cws = this.cws;
    a.trimAnnunciation = this.mistrim;
    a.maxSpeed = this.maxSpd;
  }

  state(): Record<string, unknown> {
    return {
      fdOn: this.fdOn,
      apOn: this.apOn,
      cws: this.cws,
      lat: this.lat,
      latArmed: this.latArmed,
      latSource: this.latSource,
      apr: this.apr,
      ver: this.ver,
      armed: this.armedSlots(),
      altRef: this.altRef,
      captureTarget: this.captureTarget,
      selectedVs: this.sys.refs.selectedVs,
      selectedIas: this.sys.refs.selectedIas,
      selectedPitch: this.sys.refs.selectedPitch,
      rollRef: this.rollRef,
      fdPitch: this.pitchOut,
      fdRoll: this.rollOut,
      targetPitch: this.lastFdTarget.pitch,
      targetRoll: this.lastFdTarget.roll,
      pft: this.pft,
      disc: this.disc ? this.disc.kind : null,
      latFlash: this.latFlash,
      verFlash: this.verFlash,
      vnavAcked: this.vnavAcked,
      vnavAckFlashing: this.vnavAckFlashing,
      mistrim: this.mistrim,
      maxSpd: this.maxSpd,
      esp: this.esp.state(),
      afmLog: this.afmLog,
    };
  }
}
