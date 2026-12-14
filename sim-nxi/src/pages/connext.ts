// The GSR 56 Iridium transceiver as the displays see it: registration and signal, the satellite
// telephone (cockpit phone and the external Iridium phone, calls that dial, ring, connect, hold and
// end), the contact list, and SMS text messages (inbox, outbox, drafts, predefined messages) with
// delivery over the link. Everything on the far side is simulated: the network, the people who
// answer, and a dispatcher who texts (and now and then calls) the aircraft at plausible intervals,
// about the flight in progress.
//
// Kept in the browser across power cycles, as the unit keeps contacts and messages: the contacts,
// the messages, the predefined messages and the two alert settings.
import type { Sys } from "../sys/contracts";
import { facilityId } from "../nav/navdb";

export type PhoneState = "idle" | "ringing" | "dialtone" | "connected" | "busy" | "dialing" | "failed" | "unknown" | "disabled" | "datatx";
export interface Contact {
  name: string;
  phone: string;
  email: string;
}
export type SmsKind = "unread" | "read" | "draft" | "sending" | "sent" | "failed" | "predefined";
export interface Sms {
  id: number;
  kind: SmsKind;
  address: string; // From (received) or To
  title?: string; // predefined messages
  text: string;
  time: number; // UTC ms: received, sent, or saved
  tries?: number;
  sendAt?: number; // sim s when the link finishes sending
}
type Line = "none" | "calling" | "hold" | "connected";

const KEY = "nxi-sim-connext-v1";
export const MAX_CONTACTS = 250;
export const MAX_MESSAGES = 250;
export const SMS_MAX = 160;

// The simulated far side. [EST] made-up parties: 555 numbers are fictional.
const DISPATCH = "16045550188";
const FBO = "12065550142";
const PARTIES = [DISPATCH, FBO, "Dispatch@Hostname.com"];

interface Call {
  dir: "out" | "in";
  number: string;
  t: number; // seconds in the current phase
  phase: "setup" | "ringing" | "busy" | "failed" | "connected" | "ended";
  answerAfter: number; // outgoing: when the far side answers; incoming: when the caller gives up
  hangupAfter: number; // connected: when the far side hangs up
  busy: boolean;
}

export class Connext {
  enabled = true; // the transceiver (MENU > Disable Iridium Transmission)
  callAlerts = true;
  popups = true;
  contacts: Contact[] = [];
  msgs: Sms[] = [];
  nextId = 1;
  // Link.
  bootS = 0; // seconds the transceiver has been powered
  registered = false;
  signal = 0; // bars 0..5
  private signalTarget = 4;
  private signalT = 0;
  private fadeUntil = 0; // a satellite hand-off gap: no signal until then (sim s)
  private nextFade = 0;
  call: Call | null = null;
  hold = false;
  // Events the pages show.
  ringingSince: number | null = null; // performance.now() of an incoming call that is ringing
  missedCalls = 0;
  onNewSms: ((m: Sms) => void)[] = [];
  onIncomingCall: (() => void)[] = [];
  onCallEnded: (() => void)[] = [];
  // Scheduling of the far side.
  private nextSmsAt = 0; // sim s
  private nextCallAt = 0;
  private replies: { at: number; to: string; text: string }[] = [];
  private smsCount = 0;
  private dataUntil = 0;
  private lastSim = 0;
  levelOut = 0; // 0..1, the cockpit's outgoing voice level while connected (Volume Out bar)

  constructor(public sys: Sys) {
    this.load();
  }

  // ---- persistence ---------------------------------------------------------------------------------
  load() {
    try {
      const raw = localStorage.getItem(KEY);
      if (raw) {
        const d = JSON.parse(raw);
        this.contacts = d.contacts ?? [];
        this.msgs = d.msgs ?? [];
        this.callAlerts = d.callAlerts ?? true;
        this.popups = d.popups ?? true;
        this.enabled = d.enabled ?? true;
        this.nextId = Math.max(1, ...this.msgs.map((m) => m.id + 1));
        // A message that was being sent when the power went is sent again.
        for (const m of this.msgs) if (m.kind === "sending") m.sendAt = undefined;
        return;
      }
    } catch {
      /* start fresh */
    }
    this.seed();
  }
  save() {
    try {
      localStorage.setItem(KEY, JSON.stringify({ contacts: this.contacts, msgs: this.msgs, callAlerts: this.callAlerts, popups: this.popups, enabled: this.enabled }));
    } catch {
      /* not kept */
    }
  }
  // What the airplane's unit holds the first time: a few contacts, yesterday's messages, and the
  // predefined messages a crew sets up. [EST] made-up content.
  private seed() {
    this.contacts = [
      { name: "DISPATCH", phone: DISPATCH, email: "Dispatch@Hostname.com" },
      { name: "FBO", phone: FBO, email: "" },
      { name: "MAINTENANCE", phone: "16045550107", email: "" },
    ];
    const day = 86400e3;
    const t0 = Date.now() - day;
    this.msgs = [];
    const add = (m: Omit<Sms, "id">) => this.msgs.push({ id: this.nextId++, ...m });
    add({ kind: "read", address: DISPATCH, text: "Aircraft is fuelled and on the ramp. Have a good flight.", time: t0 - 3600e3 });
    add({ kind: "sent", address: DISPATCH, text: "Thanks, departing in 20 min.", time: t0 - 3500e3 });
    add({ kind: "read", address: "Dispatch@Hostname.com", text: "Landed safe? Let us know when you are tied down.", time: t0 - 900e3 });
    add({ kind: "predefined", address: "", title: "ARRIVAL", text: "WILL BE LANDING IN ABOUT 30 MIN.", time: t0 - 5 * day });
    add({ kind: "predefined", address: "", title: "DEPARTED", text: "OFF THE GROUND, WILL SEND ETA LATER.", time: t0 - 5 * day });
    add({ kind: "predefined", address: "", title: "ON GROUND", text: "ON THE GROUND, ALL GOOD.", time: t0 - 5 * day });
  }

  // ---- the lists -------------------------------------------------------------------------------------
  unread() {
    return this.msgs.filter((m) => m.kind === "unread").length;
  }
  stored() {
    return this.msgs.filter((m) => m.kind !== "predefined");
  }
  predefined() {
    return this.msgs.filter((m) => m.kind === "predefined");
  }
  remove(m: Sms) {
    this.msgs = this.msgs.filter((x) => x !== m);
    this.save();
  }
  markRead(m: Sms) {
    if (m.kind === "unread") m.kind = "read";
    this.save();
  }
  // Queue a message: it leaves through the link when there is signal.
  send(to: string, text: string, existing?: Sms) {
    const m = existing ?? { id: this.nextId++, kind: "sending" as SmsKind, address: to, text, time: this.now() };
    m.kind = "sending";
    m.address = to;
    m.text = text;
    m.time = this.now();
    m.tries = 0;
    m.sendAt = undefined;
    if (!existing) this.msgs.push(m);
    this.trim();
    this.save();
    // The dispatcher answers what is sent to it.
    if (PARTIES.includes(to) || /dispatch/i.test(to)) this.replies.push({ at: this.sys.time.sim + 60 + Math.random() * 120, to, text: replyTo(text) });
    return m;
  }
  saveDraft(to: string, text: string, existing?: Sms) {
    const m = existing ?? { id: this.nextId++, kind: "draft" as SmsKind, address: to, text, time: this.now() };
    m.kind = "draft";
    m.address = to;
    m.text = text;
    m.time = this.now();
    if (!existing) this.msgs.push(m);
    this.trim();
    this.save();
    return m;
  }
  savePredefined(title: string, text: string, existing?: Sms) {
    const m = existing ?? { id: this.nextId++, kind: "predefined" as SmsKind, address: "", title, text, time: this.now() };
    m.title = title;
    m.text = text;
    if (!existing) this.msgs.push(m);
    this.save();
    return m;
  }
  private trim() {
    // The oldest read messages make room past 250. [EST]
    while (this.stored().length > MAX_MESSAGES) {
      const old = this.stored().filter((m) => m.kind === "read" || m.kind === "sent").sort((a, b) => a.time - b.time)[0];
      if (!old) break;
      this.msgs = this.msgs.filter((x) => x !== old);
    }
  }
  now() {
    return this.sys.time.utc.getTime();
  }

  // ---- telephone ----------------------------------------------------------------------------------------
  // The cockpit (internal) phone and the Iridium (external) phone, and the line between them.
  cockpit(): PhoneState {
    const c = this.call;
    if (!this.powered()) return "unknown";
    if (!c) return "idle";
    if (c.dir === "in" && c.phase === "ringing") return "ringing";
    if (c.phase === "connected") return this.hold ? "dialtone" : "connected";
    if (c.phase === "failed" || c.phase === "busy") return "dialtone";
    return "dialing";
  }
  failed() {
    return !!(this.sys.ext.cnsFaults as any)?.gsr56 || !!this.sys.ext.iridiumFailed;
  }
  external(): PhoneState {
    if (this.powered() && this.failed()) return "failed";
    if (!this.powered() || !this.registered) return this.powered() && this.bootS > 2 ? "unknown" : "unknown";
    if (!this.enabled) return "disabled";
    const c = this.call;
    if (!c) return this.sys.time.sim < this.dataUntil ? "datatx" : "idle";
    switch (c.phase) {
      case "setup":
        return "dialing";
      case "ringing":
        return "ringing";
      case "busy":
        return "busy";
      case "failed":
        return "failed";
      case "connected":
        return "connected";
    }
    return "idle";
  }
  line(): Line {
    const c = this.call;
    if (!c || !this.powered()) return "none";
    if (c.phase === "connected") return this.hold ? "hold" : "connected";
    if (c.phase === "setup" || c.phase === "ringing") return "calling";
    return "none";
  }
  powered() {
    return !!this.sys.power.avionics;
  }
  canCall() {
    return this.powered() && this.registered && this.enabled && !this.call;
  }
  dial(number: string) {
    if (!this.canCall() || !number) return false;
    const n = number.replace(/[^0-9*#]/g, "");
    this.call = { dir: "out", number: n, t: 0, phase: "setup", answerAfter: 6 + Math.random() * 9, hangupAfter: 120 + Math.random() * 240, busy: Math.random() < 0.12 || n.length < 7 };
    this.hold = false;
    return true;
  }
  answer() {
    const c = this.call;
    if (!c || c.dir !== "in" || c.phase !== "ringing") return false;
    c.phase = "connected";
    c.t = 0;
    this.ringingSince = null;
    return true;
  }
  ignore() {
    // The pop-up goes; the call keeps ringing on the Telephone page until the caller gives up.
    return true;
  }
  toggleHold() {
    if (this.call?.phase === "connected") this.hold = !this.hold;
  }
  hangup() {
    if (!this.call) return;
    this.end();
  }
  private end() {
    this.call = null;
    this.hold = false;
    this.ringingSince = null;
    this.levelOut = 0;
    for (const f of this.onCallEnded) f();
  }
  incoming(number = DISPATCH) {
    if (!this.powered() || !this.registered || !this.enabled || this.call) return false;
    this.call = { dir: "in", number, t: 0, phase: "ringing", answerAfter: 35, hangupAfter: 60 + Math.random() * 120, busy: false };
    this.ringingSince = performance.now();
    for (const f of this.onIncomingCall) f();
    return true;
  }
  dtmf(_d: string) {
    // Tones go down the line; nothing to show.
  }
  contactFor(number: string): Contact | undefined {
    return this.contacts.find((c) => c.phone && c.phone === number) ?? this.contacts.find((c) => c.email && c.email.toLowerCase() === number.toLowerCase());
  }

  // ---- the simulation ------------------------------------------------------------------------------------
  update(dt: number) {
    const s = this.sys;
    const sim = s.time.sim;
    if (sim < this.lastSim - 1) this.reset(); // a new scenario
    this.lastSim = sim;
    if (!this.powered()) {
      this.bootS = 0;
      this.registered = false;
      this.signal = 0;
      if (this.call) this.end();
      return;
    }
    this.bootS += dt;
    if (this.failed()) {
      this.registered = false;
      this.signal = 0;
      this.bootS = 0;
      if (this.call) this.end();
      return;
    }
    // Registration with the network: about 20-40 s after power-up, with some signal.
    if (!this.registered) {
      this.signal = this.bootS > 8 ? Math.min(3, Math.floor((this.bootS - 8) / 4)) : 0;
      if (this.bootS > 26) {
        this.registered = true;
        this.signal = 3;
        this.nextFade = sim + 600 + Math.random() * 900;
        if (!this.nextSmsAt || this.nextSmsAt < sim) this.nextSmsAt = sim + 240 + Math.random() * 240;
        if (!this.nextCallAt || this.nextCallAt < sim) this.nextCallAt = sim + 1200 + Math.random() * 900;
      }
      return;
    }
    // Signal: a slow random walk between 2 and 5 bars, with satellite hand-off gaps now and then; the
    // fuselage shades the antenna in steep banks. [EST]
    this.signalT -= dt;
    if (this.signalT <= 0) {
      this.signalT = 8 + Math.random() * 14;
      this.signalTarget = 2 + Math.floor(Math.random() * 4);
    }
    if (sim > this.nextFade) {
      this.fadeUntil = sim + 15 + Math.random() * 30;
      this.nextFade = sim + 600 + Math.random() * 1200;
    }
    const bank = Math.abs(s.sensors.att?.roll ?? 0);
    let target = sim < this.fadeUntil ? 0 : this.signalTarget;
    if (bank > 45) target = Math.min(target, 1);
    if (this.signal < target) this.signal = Math.min(target, this.signal + dt * 0.5);
    else this.signal = Math.max(target, this.signal - dt * 1.5);
    const bars = this.bars();

    // The call in progress.
    const c = this.call;
    if (c) {
      c.t += dt;
      if (!this.enabled) this.end();
      else if (c.dir === "out") {
        if (c.phase === "setup") {
          if (bars === 0 && c.t > 4) (c.phase = "failed"), (c.t = 0);
          else if (c.t > 3 + Math.random() * 0.1) (c.phase = c.busy ? "busy" : "ringing"), (c.t = 0);
        } else if (c.phase === "ringing" && c.t > c.answerAfter) (c.phase = "connected"), (c.t = 0);
        else if ((c.phase === "busy" || c.phase === "failed") && c.t > 6) this.end();
      } else if (c.phase === "ringing" && c.t > c.answerAfter) {
        this.missedCalls++;
        this.end();
      }
      if (this.call && c.phase === "connected") {
        if (bars === 0 && sim < this.fadeUntil && c.t > 2) (c.phase = "failed"), (c.t = 0);
        else if (c.t > c.hangupAfter) this.end();
        // The cockpit's voice on the line: bursts of speech when not on hold.
        this.levelOut = this.hold ? 0 : Math.max(0, Math.min(1, 0.35 + 0.45 * Math.sin(sim * 2.1) * Math.sin(sim * 0.37) + 0.15 * Math.random()));
      } else this.levelOut = 0;
    }

    // Messages leaving through the link.
    for (const m of this.msgs) {
      if (m.kind !== "sending") continue;
      if (m.sendAt === undefined) m.sendAt = sim + 6 + Math.random() * 14;
      if (sim >= m.sendAt) {
        if (bars >= 1 && this.enabled) {
          m.kind = "sent";
          m.time = this.now();
          this.dataUntil = sim + 2;
          this.save();
        } else {
          m.tries = (m.tries ?? 0) + 1;
          m.sendAt = sim + 20;
          if (m.tries >= 6) {
            m.kind = "failed";
            this.save();
          }
        }
      } else if (bars >= 1) this.dataUntil = Math.max(this.dataUntil, sim + 0.5);
    }

    // The far side.
    if (!this.enabled) return;
    for (const r of [...this.replies]) {
      if (sim >= r.at && bars >= 1) {
        this.replies = this.replies.filter((x) => x !== r);
        this.receive(r.to, r.text);
      }
    }
    if (sim >= this.nextSmsAt && bars >= 1) {
      this.nextSmsAt = sim + 720 + Math.random() * 900;
      const [from, text] = this.dispatcherMessage();
      this.receive(from, text);
    }
    if (sim >= this.nextCallAt && !this.call && bars >= 2) {
      this.nextCallAt = sim + 2400 + Math.random() * 1800;
      this.incoming(Math.random() < 0.7 ? DISPATCH : FBO);
    }
  }
  bars() {
    return Math.round(this.signal);
  }
  receive(from: string, text: string) {
    const m: Sms = { id: this.nextId++, kind: "unread", address: from, text: text.slice(0, SMS_MAX), time: this.now() };
    this.msgs.push(m);
    this.trim();
    this.save();
    for (const f of this.onNewSms) f(m);
    return m;
  }
  reset() {
    this.call = null;
    this.hold = false;
    this.ringingSince = null;
    this.registered = false;
    this.bootS = 0;
    this.replies = [];
    this.nextSmsAt = 0;
    this.nextCallAt = 0;
    this.fadeUntil = 0;
    this.lastSim = 0;
  }
  // Warm scenarios start with the transceiver already registered.
  warmStart() {
    this.bootS = 999;
    this.registered = true;
    this.signal = 4;
    const sim = this.sys.time.sim;
    this.nextFade = sim + 600 + Math.random() * 900;
    this.nextSmsAt = sim + 180 + Math.random() * 240;
    this.nextCallAt = sim + 1500 + Math.random() * 900;
  }

  // What the dispatcher says, about this flight. [EST] made-up content, plausible for a training or
  // charter operation's flight following.
  private dispatcherMessage(): [string, string] {
    const s = this.sys;
    const g = s.fms.guidance;
    const dest = g.destination ? facilityId(g.destination) : null;
    const n = this.smsCount++;
    const eta = g.eteDest > 0 && isFinite(g.eteDest) ? new Date(s.time.utc.getTime() + g.eteDest * 1000) : null;
    const hhmm = eta ? `${String(eta.getUTCHours()).padStart(2, "0")}${String(eta.getUTCMinutes()).padStart(2, "0")}Z` : null;
    let wx: string | null = null;
    if (dest) {
      const m = s.ext.weather?.metar(dest);
      if (m) wx = m.raw.replace(/^(METAR|SPECI)\s+/, "").split(" RMK")[0];
    }
    const pool: [string, string][] = [];
    if (dest && wx) pool.push([DISPATCH, `Latest ${dest}: ${wx}`.slice(0, SMS_MAX)]);
    if (dest) pool.push([DISPATCH, `Flight following: we have you ${s.sensors.onGround ? "on the ground" : "airborne"}. What is your ETA ${dest}?`]);
    if (dest && hhmm) pool.push([FBO, `Fuel truck will meet you at the ramp, we show you arriving ${dest} about ${hhmm}. Full tanks?`]);
    pool.push([DISPATCH, "Your next pax called, they will be 15 min late. No rush."]);
    pool.push(["Dispatch@Hostname.com", "Reminder: hobbs and fuel slip in the binder after the flight please."]);
    pool.push([FBO, "Hangar door is open, tug is out front. Call on Unicom when 10 out."]);
    if (dest) pool.push([DISPATCH, `New NOTAM for ${dest}: twy lights u/s until further notice. Rest unchanged.`]);
    return pool[n % pool.length];
  }
}

// The dispatcher's answer to what the crew sent. [EST]
function replyTo(text: string): string {
  const t = text.toUpperCase();
  if (/ETA|LANDING|ARRIV|MIN/.test(t)) return "Copy, thanks. Will let the ramp know.";
  if (/ON THE GROUND|LANDED|ON GROUND|TIED/.test(t)) return "Great, thanks for the update.";
  if (/CALL/.test(t)) return "Will call you in a few minutes.";
  if (/FUEL/.test(t)) return "Copy fuel, truck is booked.";
  return "Roger, got it.";
}
