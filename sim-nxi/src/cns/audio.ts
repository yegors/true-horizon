// What the pilot hears through the GMA 1347: the alert tones (CAS warning and caution, autopilot
// disconnect, altitude alert), the voices (speechSynthesis, a female English voice when the browser
// has one, queued by priority), and the receivers routed by the audio panel: Morse idents of the
// tuned VOR/LOC, DME and NDB when selected, the marker beacon tones, the COM's noise with the
// squelch open.
//
// Browsers start audio only after a user gesture: the context is made on the first click or key.
// The page's Sound button (and the M key) mutes and unmutes everything.
import type { AudioApi, Sys } from "../sys/contracts";
import { markerKeyed } from "../sys/nav";

type ToneKind = Parameters<AudioApi["tone"]>[0] | "ann-test";

// International Morse.
const MORSE: Record<string, string> = {
  A: ".-", B: "-...", C: "-.-.", D: "-..", E: ".", F: "..-.", G: "--.", H: "....", I: "..", J: ".---", K: "-.-", L: ".-..",
  M: "--", N: "-.", O: "---", P: ".--.", Q: "--.-", R: ".-.", S: "...", T: "-", U: "..-", V: "...-", W: ".--", X: "-..-",
  Y: "-.--", Z: "--..", "0": "-----", "1": ".----", "2": "..---", "3": "...--", "4": "....-", "5": ".....", "6": "-....",
  "7": "--...", "8": "---..", "9": "----.",
};
// On/off intervals (s) of an ident in Morse at about 7 words a minute, as navaids key it.
function morseIntervals(ident: string, dot = 0.13): [number, number][] {
  const out: [number, number][] = [];
  let t = 0;
  for (const ch of ident.toUpperCase()) {
    const code = MORSE[ch];
    if (!code) continue;
    for (const sym of code) {
      const len = sym === "." ? dot : 3 * dot;
      out.push([t, t + len]);
      t += len + dot;
    }
    t += 2 * dot; // letter gap (3 dots in all)
  }
  return out;
}

interface Channel {
  osc: OscillatorNode;
  gain: GainNode;
  key: string; // what is scheduled (ident + frequency); a change reschedules
  nextAt: number; // audio time the next cycle starts
  level: number;
}

interface Speech {
  phrase: string;
  priority: number;
}

export class AudioEngine implements AudioApi {
  enabled = true;
  voiceGender: "female" | "male" = "female";
  private ac: AudioContext | null = null;
  private master: GainNode | null = null;
  private alertBus: GainNode | null = null;
  private loops = new Map<string, { until: number; next: number; period: number; play: (t: number) => void }>();
  private chans = new Map<string, Channel>();
  private noise: { src: AudioBufferSourceNode; gain: GainNode } | null = null;
  private queue: Speech[] = [];
  private speaking: Speech | null = null;
  private voices: SpeechSynthesisVoice[] = [];

  constructor(private sys: Sys) {
    try {
      const v = localStorage.getItem("nxi-sim-sound");
      if (v !== null) this.enabled = v === "1";
    } catch {
      /* private mode */
    }
    const start = () => this.ensure();
    window.addEventListener("pointerdown", start, { capture: true });
    window.addEventListener("keydown", start, { capture: true });
    const btn = document.getElementById("btn-sound");
    if (btn) {
      btn.onclick = (e) => {
        e.stopPropagation();
        this.setEnabled(!this.enabled);
      };
      this.refreshButton();
    }
    window.addEventListener("keydown", (e) => {
      if ((e.target as HTMLElement)?.tagName === "INPUT" || (e.target as HTMLElement)?.tagName === "SELECT") return;
      if (e.code === "KeyM" && !e.ctrlKey && !e.metaKey && !e.altKey) this.setEnabled(!this.enabled);
    });
    if (typeof speechSynthesis !== "undefined") {
      const load = () => (this.voices = speechSynthesis.getVoices());
      load();
      speechSynthesis.onvoiceschanged = load;
    }
  }

  setEnabled(on: boolean) {
    this.enabled = on;
    try {
      localStorage.setItem("nxi-sim-sound", on ? "1" : "0");
    } catch {
      /* private mode */
    }
    if (on) this.ensure();
    if (this.master && this.ac) this.master.gain.setTargetAtTime(on ? 1 : 0, this.ac.currentTime, 0.02);
    if (!on && typeof speechSynthesis !== "undefined") {
      speechSynthesis.cancel();
      this.queue = [];
      this.speaking = null;
    }
    this.refreshButton();
  }
  private refreshButton() {
    const btn = document.getElementById("btn-sound");
    if (!btn) return;
    btn.classList.toggle("on", this.enabled);
    btn.textContent = this.enabled ? "Sound on" : "Sound off";
  }

  private ensure() {
    if (!this.enabled) return;
    if (!this.ac) {
      const AC = (window as any).AudioContext || (window as any).webkitAudioContext;
      if (!AC) return;
      this.ac = new AC() as AudioContext;
      this.master = this.ac.createGain();
      this.master.gain.value = 1;
      this.master.connect(this.ac.destination);
      this.alertBus = this.ac.createGain();
      this.alertBus.gain.value = 0.5;
      this.alertBus.connect(this.master);
    }
    if (this.ac.state === "suspended") void this.ac.resume();
  }
  get ready(): boolean {
    return !!this.ac && this.ac.state === "running" && this.enabled;
  }

  // ---- Tones ------------------------------------------------------------------------------------
  // A struck chime: a sine with a quieter inharmonic partial, decaying.
  private chime(t: number, f: number, dur: number, level = 0.5) {
    const ac = this.ac!;
    for (const [mult, share] of [[1, 1], [2.76, 0.18], [5.4, 0.05]] as const) {
      const o = ac.createOscillator();
      const g = ac.createGain();
      o.type = "sine";
      o.frequency.value = f * mult;
      g.gain.setValueAtTime(0, t);
      g.gain.linearRampToValueAtTime(level * share, t + 0.006);
      g.gain.exponentialRampToValueAtTime(0.0005, t + dur);
      o.connect(g).connect(this.alertBus!);
      o.start(t);
      o.stop(t + dur + 0.05);
    }
  }
  private beep(t: number, f: number, dur: number, level = 0.3, type: OscillatorType = "sine") {
    const ac = this.ac!;
    const o = ac.createOscillator();
    const g = ac.createGain();
    o.type = type;
    o.frequency.value = f;
    g.gain.setValueAtTime(0, t);
    g.gain.linearRampToValueAtTime(level, t + 0.008);
    g.gain.setValueAtTime(level, t + dur - 0.015);
    g.gain.linearRampToValueAtTime(0, t + dur);
    o.connect(g).connect(this.alertBus!);
    o.start(t);
    o.stop(t + dur + 0.02);
  }

  // The sound of each tone, once, starting at audio time t; returns its repeat period.
  private voiceOf(kind: string): { play: (t: number) => void; period: number; defaultS: number } | null {
    switch (kind) {
      case "warning":
        // CAS warning: a high-low chime, repeating until acknowledged. [EST: the sound itself]
        return { play: (t) => { this.chime(t, 1046, 0.45, 0.55); this.chime(t + 0.28, 784, 0.6, 0.55); }, period: 1.1, defaultS: Infinity };
      case "caution":
        // CAS caution: a single aural tone (PG p446): one struck chime, not repeated.
        return { play: (t) => this.chime(t, 880, 0.9, 0.5), period: 2, defaultS: 0 };
      case "ap-disconnect":
        // Autopilot disconnect: a falling two-tone, about half a second, repeated.
        return { play: (t) => { this.beep(t, 1480, 0.17, 0.22, "triangle"); this.beep(t + 0.17, 1110, 0.17, 0.22, "triangle"); this.beep(t + 0.34, 830, 0.16, 0.22, "triangle"); }, period: 0.55, defaultS: 2 };
      case "alt-alert":
        // Altitude alert: a short rising tone pair. [EST]
        return { play: (t) => { this.beep(t, 990, 0.16, 0.25); this.beep(t + 0.2, 1320, 0.32, 0.25); }, period: 1, defaultS: 0 };
      case "click":
        return { play: (t) => this.beep(t, 2200, 0.012, 0.15, "square"), period: 1, defaultS: 0 };
      // The annunciation test (Aux - System Status, ANN Test; "chime" is what the page asks for): the
      // warning tone, then the caution tone. [EST: the real test tone]
      case "chime":
      case "ann-test":
        return { play: (t) => { this.chime(t, 1046, 0.45, 0.55); this.chime(t + 0.28, 784, 0.6, 0.55); this.chime(t + 1.2, 880, 0.9, 0.5); }, period: 3, defaultS: 0 };
    }
    return null;
  }

  tone(kind: ToneKind | string, durationS?: number): void {
    if (kind === "minimums") return this.say("Minimums. Minimums.", 7);
    if (kind === "traffic") return this.say("Traffic! Traffic!", 8);
    this.ensure();
    const v = this.voiceOf(kind);
    if (!v || !this.ac) return;
    const now = this.ac.currentTime;
    const dur = durationS === undefined ? v.defaultS : durationS <= 0 ? Infinity : durationS;
    const existing = this.loops.get(kind);
    if (existing && dur > 0) {
      existing.until = now + dur;
      return;
    }
    if (!this.ready) return;
    v.play(now + 0.02);
    if (dur > v.period * 0.9) this.loops.set(kind, { until: now + dur, next: now + 0.02 + v.period, period: v.period, play: v.play });
  }
  stopTone(kind: string): void {
    this.loops.delete(kind);
  }

  // ---- Voices -----------------------------------------------------------------------------------
  // Higher priority speaks first and interrupts a lower one. The same phrase is not queued twice.
  say(phrase: string, priority = 5): void {
    if (!this.enabled || typeof speechSynthesis === "undefined") return;
    if (this.speaking?.phrase === phrase || this.queue.some((q) => q.phrase === phrase)) return;
    const item = { phrase, priority };
    if (this.speaking && priority > this.speaking.priority) {
      this.queue.unshift(this.speaking);
      this.speaking = null;
      speechSynthesis.cancel();
    }
    this.queue.push(item);
    this.queue.sort((a, b) => b.priority - a.priority);
    this.pump();
  }
  // Drops a phrase still waiting its turn (one a higher alert has interrupted and queued again).
  unsay(phrase: string): void {
    this.queue = this.queue.filter((q) => q.phrase !== phrase);
  }
  private pickVoice(): SpeechSynthesisVoice | null {
    const en = this.voices.filter((v) => /^en(-|_|$)/i.test(v.lang));
    const female = /samantha|karen|serena|victoria|moira|tessa|fiona|allison|ava|susan|zira|hazel|female|google us english|google uk english female|libby|sonia|jenny|aria/i;
    const male = /daniel|alex|fred|tom|david|mark|george|ryan|guy|male|google uk english male|arthur|oliver/i;
    const want = this.voiceGender === "female" ? female : male;
    const avoid = this.voiceGender === "female" ? /\bmale\b|daniel|alex|fred|david|mark|george|guy|arthur|oliver/i : female;
    return en.find((v) => want.test(v.name) && !avoid.test(v.name) && /^en-US/i.test(v.lang)) ?? en.find((v) => want.test(v.name) && !avoid.test(v.name)) ?? en[0] ?? null;
  }
  private pump() {
    if (this.speaking || !this.queue.length || typeof speechSynthesis === "undefined") return;
    const item = this.queue.shift()!;
    this.speaking = item;
    const u = new SpeechSynthesisUtterance(item.phrase);
    const v = this.pickVoice();
    if (v) u.voice = v;
    u.lang = v?.lang ?? "en-US";
    u.rate = 1.08;
    u.pitch = this.voiceGender === "female" ? 1.05 : 0.95;
    u.volume = 1;
    const done = () => {
      if (this.speaking === item) this.speaking = null;
      this.pump();
    };
    u.onend = done;
    u.onerror = done;
    speechSynthesis.speak(u);
    // Some browsers never fire onend for a cancelled utterance.
    window.setTimeout(() => {
      if (this.speaking === item && !speechSynthesis.speaking) done();
    }, 6000);
  }

  // ---- Receivers through the audio panel --------------------------------------------------------
  private channel(id: string, freq: number, type: OscillatorType = "sine"): Channel {
    let c = this.chans.get(id);
    if (!c) {
      const ac = this.ac!;
      const osc = ac.createOscillator();
      osc.type = type;
      osc.frequency.value = freq;
      const gain = ac.createGain();
      gain.gain.value = 0;
      osc.connect(gain).connect(this.master!);
      osc.start();
      c = { osc, gain, key: "", nextAt: 0, level: 0 };
      this.chans.set(id, c);
    }
    c.osc.frequency.value = freq;
    return c;
  }
  private silence(id: string) {
    const c = this.chans.get(id);
    if (!c || !this.ac) return;
    if (c.key !== "") {
      c.gain.gain.cancelScheduledValues(this.ac.currentTime);
      c.gain.gain.setTargetAtTime(0, this.ac.currentTime, 0.01);
      c.key = "";
    }
  }
  // A Morse ident repeating every `period` s at `level`, on a channel.
  private ident(id: string, ident: string, freq: number, level: number, period: number, offset: number) {
    const ac = this.ac!;
    const c = this.channel(id, freq);
    const key = `${ident}@${freq}`;
    const now = ac.currentTime;
    if (c.key !== key) {
      c.gain.gain.cancelScheduledValues(now);
      c.gain.gain.setValueAtTime(0, now);
      c.key = key;
      // Each station keys on its own cycle: the first ident comes partway through it.
      c.nextAt = now + 0.3 + (offset % 1) * period * 0.6;
    }
    c.level = level;
    if (c.nextAt < now + 0.25) {
      const t0 = Math.max(c.nextAt, now + 0.02);
      for (const [a, b] of morseIntervals(ident)) {
        c.gain.gain.setValueAtTime(0, t0 + a);
        c.gain.gain.linearRampToValueAtTime(level, t0 + a + 0.004);
        c.gain.gain.setValueAtTime(level, t0 + b - 0.004);
        c.gain.gain.linearRampToValueAtTime(0, t0 + b);
      }
      c.nextAt = t0 + period;
    }
  }

  private noiseSource(level: number) {
    const ac = this.ac!;
    if (!this.noise) {
      const buf = ac.createBuffer(1, ac.sampleRate * 2, ac.sampleRate);
      const d = buf.getChannelData(0);
      for (let i = 0; i < d.length; i++) d[i] = Math.random() * 2 - 1;
      const src = ac.createBufferSource();
      src.buffer = buf;
      src.loop = true;
      const bp = ac.createBiquadFilter();
      bp.type = "bandpass";
      bp.frequency.value = 1400;
      bp.Q.value = 0.6;
      const gain = ac.createGain();
      gain.gain.value = 0;
      src.connect(bp).connect(gain).connect(this.master!);
      src.start();
      this.noise = { src, gain };
    }
    this.noise.gain.gain.setTargetAtTime(level, ac.currentTime, 0.05);
  }

  update(dt: number) {
    void dt;
    if (!this.ac || !this.ready) return;
    const now = this.ac.currentTime;
    // Repeating tones.
    for (const [kind, l] of this.loops) {
      if (now >= l.until) {
        this.loops.delete(kind);
        continue;
      }
      if (now + 0.05 >= l.next) {
        l.play(Math.max(l.next, now + 0.01));
        l.next += l.period;
      }
    }
    const s = this.sys;
    const r = s.radios;
    const panelOk = s.power.on && !s.ext.gmaFailed;
    // NAV idents: the receiver selected on the panel, with ID on, and a station heard.
    for (let i = 0; i < 2; i++) {
      const rx = s.nav.rx[i];
      const n = r.nav[i];
      const on = panelOk && r.navListen[i] && n.ident && !!rx.tuned && !n.failed;
      if (on) this.ident(`nav${i}`, rx.tuned!.id, 1020, 0.16 * (n.volume / 100) * (rx.signal ?? 1), rx.isLoc ? 8 : 7.5, hash(rx.tuned!.id));
      else this.silence(`nav${i}`);
    }
    // DME ident: 1350 Hz, every 30 s.
    const dme = s.nav.dme;
    if (panelOk && r.dmeListen && dme?.valid && dme.station) this.ident("dme", dme.station.id, 1350, 0.12, 30, hash(dme.station.id + "d"));
    else this.silence("dme");
    // ADF: the NDB's keyed ident; with BFO a steady heterodyne tone as well.
    const adf = s.nav.adf;
    if (panelOk && r.adfListen && adf?.station) {
      const lvl = 0.14 * (r.adfVolume / 100);
      if (r.adfMode === "ADF/BFO" || r.adfMode === "ANT/BFO") {
        const c = this.channel("adf", 1000, "sine");
        c.key = "bfo";
        c.gain.gain.setTargetAtTime(lvl * 0.7, now, 0.03);
      } else this.ident("adf", adf.station.id, 1020, lvl, 10, hash(adf.station.id));
    } else this.silence("adf");
    // Marker beacons: outer 400 Hz dashes, middle 1300 Hz dot-dash, inner 3000 Hz dots.
    const mk = s.nav.marker;
    if (panelOk && mk.kind && r.markerAudio === "on") {
      const freq = mk.kind === "O" ? 400 : mk.kind === "M" ? 1300 : 3000;
      const c = this.channel("mkr", freq);
      c.key = mk.kind;
      // Schedule the keying a little ahead from the receiver's own clock.
      const since = mk.since ?? 0;
      c.gain.gain.cancelScheduledValues(now);
      const steps = 12;
      for (let k = 0; k <= steps; k++) {
        const t = since + (k * 0.25) / steps;
        c.gain.gain.setValueAtTime(markerKeyed(mk.kind, t) ? 0.13 : 0, now + (k * 0.25) / steps);
      }
    } else this.silence("mkr");
    // A COM with its squelch off is heard as noise, at its volume, when selected on the panel.
    let noise = 0;
    for (let i = 0; i < 2; i++) {
      const c = r.com[i];
      const heard = panelOk ? r.comListen[i] || r.comMic === i : i === 0;
      if (heard && c.squelchOff && !c.failed) noise = Math.max(noise, 0.06 * (c.volume / 100));
    }
    if (noise > 0 || this.noise) this.noiseSource(noise);
  }
}

function hash(s: string): number {
  let h = 2166136261;
  for (let i = 0; i < s.length; i++) h = Math.imul(h ^ s.charCodeAt(i), 16777619);
  return (h >>> 0) / 4294967295;
}
