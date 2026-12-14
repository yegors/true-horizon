// ESP (Electronic Stability and Protection): with the autopilot off and above 200 ft AGL, the
// autopilot's servos push the stick back towards the normal envelope (PG 437-441):
//   roll   engages past 45 deg of bank (the limit indicator on that side moves in to 30), pushes
//          harder up to 75, lets go below 30 or beyond 75;
//   pitch  engages past +17 / -15 deg, full force from +20 / -18, lets go inside +15 / -13 or
//          beyond 50 deg;
//   speed  above Vne a nose-up push until back under it;
//   AOA    near the stall warning a nose-down push, the Pitch Limit Indicator on the ladder marking
//          the pitch where it engages (PG 441).
// Engaged for more than 10 s of any 20 s, it engages the autopilot in LVL ("Engaging Autopilot").
//
// The simulator has no force-feedback stick: the push is added to the pilot's aileron and elevator
// (a keyboard or a stick then needs that much more to hold the attitude), as the clutch-limited
// servo adds its force to the pilot's on the aircraft's controls.
import type { Sys } from "../sys/contracts";
import type { Afcs } from "./afcs";
import { clamp } from "../nav/geo";
import { Da40ng } from "../sys/aircraft";

// Largest push, as a share of full control travel [EST]. The core's aileron asks for a roll rate
// and its elevator for a load factor, so these are a few deg/s of roll and a few tenths of a g.
const ROLL_PUSH = 0.16;
const PITCH_PUSH = 0.1;
const SPEED_PUSH = 0.08;
// Angle of attack protection (PG 441), on the core's angle of attack as a share of the stall's
// (AlphaShare; its stall warning comes on at 0.77). The PG places the engagement a fixed pitch
// margin (4 deg) under the stall warning's pitch; on this flight model the warning already sounds in
// a 72 kt climb, so the engagement is placed between the warning and the stall instead, and the
// indicator comes into view 4 deg before it [EST: APPROX, see the conformance log].
const AOA_STALL_DEG = 15; // the core's stall angle of attack (deg), to turn shares into pitch
const AOA_ENGAGE = 0.85;
const AOA_RELEASE = 0.8;
const AOA_PUSH = 0.1;
const PLI_SHOW_DEG = 4;

export class Esp {
  rollSide = 0; // -1 left wing down engaged, +1 right, 0 not
  pitchSide = 0; // +1 nose high engaged, -1 nose low
  speed = false;
  aoa = false;
  pliPitch: number | null = null; // the Pitch Limit Indicator's pitch (deg), when shown
  ail = 0;
  ele = 0;
  private ring: boolean[] = [];
  private sampleAcc = 0;
  private lastEnabled = true;

  constructor(private sys: Sys, private afcs: Afcs) {}

  // Installed (sys.equipment) and turned on (Aux - System Setup 2, "Stability & Protection").
  get installed(): boolean {
    return this.sys.equipment?.esp !== false;
  }
  get enabled(): boolean {
    return this.installed && this.sys.ext.espEnabled !== false;
  }

  // ESP can work now: enabled, the AP off, attitude good, flying above 200 ft.
  available(): boolean {
    const s = this.sys;
    if (!this.enabled || !this.afcs.servoPowered() || this.afcs.pft !== "pass") return false;
    if (this.afcs.failures.afcs || this.afcs.failures.ptch || this.afcs.failures.roll) return false;
    if (!s.sensors.att.valid || this.afcs.apOn) return false;
    if (s.sim.get("OnGround") > 0.5 || s.sim.get("HeightFt") < 200) return false;
    return true;
  }
  interrupted(): boolean {
    // AP DISC or CWS held interrupt it; it resumes on release if still past the limits.
    return this.afcs.cws || this.afcs.apDiscHeld || this.sys.time.sim < this.afcs.apDiscUntil;
  }

  reset() {
    this.rollSide = this.pitchSide = 0;
    this.speed = false;
    this.aoa = false;
    this.pliPitch = null;
    this.ail = this.ele = 0;
    this.ring = [];
  }

  update(dt: number) {
    const s = this.sys;
    // The message when the pilot turns it off on Aux - System Setup 2.
    if (this.installed && this.enabled !== this.lastEnabled) {
      if (!this.enabled) s.alerts.post("esp-off", "ESP OFF – ESP selected off.", "message");
      else s.alerts.clear("esp-off");
      this.lastEnabled = this.enabled;
    }
    this.ail = this.ele = 0;
    if (!this.available()) {
      this.reset();
      return;
    }
    const att = s.sensors.att;
    const roll = att.roll, pitch = att.pitch;
    // Roll.
    const ab = Math.abs(roll);
    if (ab > 75) this.rollSide = 0;
    else if (!this.rollSide && ab >= 45) this.rollSide = Math.sign(roll);
    else if (this.rollSide && ab < 30) this.rollSide = 0;
    // Pitch.
    if (Math.abs(pitch) > 50) this.pitchSide = 0;
    else if (!this.pitchSide && pitch >= 17) this.pitchSide = 1;
    else if (!this.pitchSide && pitch <= -15) this.pitchSide = -1;
    else if (this.pitchSide === 1 && pitch < 15) this.pitchSide = 0;
    else if (this.pitchSide === -1 && pitch > -13) this.pitchSide = 0;
    // Speed (no IAS, no speed protection: "ESP DEGRADE").
    const ias = s.sensors.air.ias;
    if (s.sensors.air.valid && ias > Da40ng.vne) this.speed = true;
    else if (!s.sensors.air.valid || ias < Da40ng.vne - 1) this.speed = false;

    // Angle of attack: the pitch at which the protection engages, from the angle of attack's margin
    // (one degree of pitch is one of angle of attack at the moment; banked, only cos(bank) of it).
    const share = s.sim.get("AlphaShare");
    const c = Math.max(0.26, Math.abs(Math.cos((roll * Math.PI) / 180)));
    const limit = pitch + (AOA_ENGAGE - share) * AOA_STALL_DEG * c;
    if (share >= AOA_ENGAGE) this.aoa = true;
    else if (share < AOA_RELEASE) this.aoa = false;
    this.pliPitch = this.aoa || limit - pitch <= PLI_SHOW_DEG ? limit : null;

    const engaged = !!this.rollSide || !!this.pitchSide || this.speed || this.aoa;
    if (!this.interrupted()) {
      if (this.rollSide) this.ail = -this.rollSide * ROLL_PUSH * clamp((ab - 30) / 45, 0, 1);
      if (this.pitchSide === 1) this.ele -= PITCH_PUSH * clamp((pitch - 15) / 5, 0, 1);
      if (this.pitchSide === -1) this.ele += PITCH_PUSH * clamp((-pitch - 13) / 5, 0, 1);
      if (this.speed) this.ele += SPEED_PUSH * clamp((ias - Da40ng.vne + 2) / 10, 0, 1);
      if (this.aoa) this.ele -= AOA_PUSH * clamp((share - AOA_RELEASE) / (AOA_ENGAGE - AOA_RELEASE), 0.3, 1);
      const sim = s.sim;
      if (this.ail) sim.set("CAileron", clamp(sim.control("CAileron") + this.ail, -1, 1));
      if (this.ele) sim.set("CElevator", clamp(sim.control("CElevator") + this.ele, -1, 1));
    }
    // Ten seconds engaged out of any twenty: the autopilot takes over in LVL.
    this.sampleAcc += dt;
    while (this.sampleAcc >= 0.1) {
      this.sampleAcc -= 0.1;
      this.ring.push(engaged && !this.interrupted());
      if (this.ring.length > 200) this.ring.shift();
    }
    if (this.ring.filter(Boolean).length > 100 && !this.afcs.engageInhibited()) {
      this.ring = [];
      this.afcs.engageLevel();
      this.reset();
    }
  }

  // The roll limit indicators on the roll scale: where each side's sits (45, or 30 once engaged on
  // that side), or null when ESP is not available.
  indicators(): { left: number; right: number } | null {
    if (!this.available()) return null;
    return { left: this.rollSide === -1 ? 30 : 45, right: this.rollSide === 1 ? 30 : 45 };
  }

  state() {
    return { enabled: this.enabled, available: this.available(), rollSide: this.rollSide, pitchSide: this.pitchSide, speed: this.speed, aoa: this.aoa, pli: this.pliPitch, ail: this.ail, ele: this.ele, engagedTenths: this.ring.filter(Boolean).length };
  }
}
