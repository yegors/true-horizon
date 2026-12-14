// The GIA 63Ws' COM and NAV radios, the GMA 1347 audio panel's selections, the ADF and DME, and the
// GTX transponder, as the pilot tunes and sets them. The behaviour over time (receiving, the stuck
// microphone, the transponder's replies and timers) is run by src/cns; this is the state and the
// tuning rules the knobs apply.
import { clamp } from "../nav/geo";

export interface ComRadio {
  active: number; // MHz
  standby: number;
  volume: number; // 0..100
  squelchOff: boolean; // automatic squelch disabled: "SQ", continuous noise
  receiving: boolean; // squelch open on a signal: "RX"
  transmitting: boolean; // PTT keyed on this radio: "TX"
  spacing833: boolean; // 8.33 kHz channel spacing (Aux - System Setup)
  failed: boolean; // the radio's data invalid: amber X over its row (failed, or its bus unpowered)
  fault: boolean; // the instructor's failure of this radio
  tuneFault: boolean; // the instructor's tuning failure: 121.500 tuned by itself, the knobs inert (PG p125)
  station: string | null; // facility name of the active frequency when the database knows it
}
export interface NavRadio {
  active: number;
  standby: number;
  volume: number;
  ident: boolean; // the ID key: the Morse ident audible
  failed: boolean;
  fault: boolean; // the instructor's failure of this receiver
  gsFailed?: boolean; // its glideslope receiver failed (G/S FAIL)
}

export type XpdrMode = "STBY" | "ON" | "ALT" | "GND" | "OFF";
export type AdfMode = "ANT" | "ADF" | "ADF/BFO" | "ANT/BFO";
export type DmeMode = "NAV1" | "NAV2" | "HOLD";
// MKR/MUTE has three states: selected (tones heard), muted for the marker being received, deselected.
export type MarkerAudio = "on" | "muted" | "off";

export class Radios {
  com: ComRadio[] = [
    { active: 118.3, standby: 121.9, volume: 50, squelchOff: false, receiving: false, transmitting: false, spacing833: false, failed: false, fault: false, tuneFault: false, station: null },
    { active: 127.75, standby: 120.1, volume: 50, squelchOff: false, receiving: false, transmitting: false, spacing833: false, failed: false, fault: false, tuneFault: false, station: null },
  ];
  nav: NavRadio[] = [
    { active: 110.9, standby: 116.8, volume: 50, ident: false, failed: false, fault: false },
    { active: 114.2, standby: 113.4, volume: 50, ident: false, failed: false, fault: false },
  ];
  // Which COM is tuned by the knobs (the cyan box), and which NAV.
  comTuned = 0;
  navTuned = 0;
  // Audio panel: which COM transmits (MIC) and which are heard.
  comMic = 0;
  comListen = [true, false];
  navListen = [false, false];
  dmeListen = false;
  adfListen = false;
  markerListen = true; // MKR/MUTE lamp: selected (on or muted)
  markerAudio: MarkerAudio = "on";
  markerHiSens = false;
  split = false; // COM 1/2
  speaker = true;
  tel = false;
  manualSquelch = false; // MAN SQ
  icsKnobSq = false; // with MAN SQ: the PILOT/PASS knob adjusts squelch (SQ lamp) rather than volume (VOL lamp)
  pilotIntercomIsolated = false; // PILOT
  copilotIsolated = false; // COPLT
  playing = false; // clearance recorder playback
  playBlock = 0; // the block playing: 0 the newest, 1 the one before...
  playTapAt = 0; // a PLAY press during play (ms): a second within 0.5 s steps back a block, else play stops
  ptt = false; // the pilot's push-to-talk held
  // The volume knob shows the volume for 2 s after a turn, in the turned radio's row (PG p103, p107).
  volumeShownUntil = { nav: [0, 0], com: [0, 0] }; // per radio (ms, performance.now)
  // ADF (KR 87 class receiver) and DME.
  adfActive = 1799.5; // kHz
  adfStandby = 190.0;
  adfMode: AdfMode = "ADF";
  adfVolume = 50;
  dmeMode: DmeMode = "NAV1";
  dmeHoldMhz: number | null = null; // the frequency held in HOLD
  // Transponder.
  xpdrCode = 1200;
  xpdrMode: XpdrMode = "ALT";
  xpdrEntry: string | null = null; // digits being entered with the softkeys
  xpdrPendingCode: number | null = null; // entered, live 5 s after the fourth digit
  identUntil = 0; // ms (performance.now): IDENT reply active
  replying = false; // the "R" indicator
  xpdrFailed = false;
  xpdrAirborne = false;
  flightId = "N140DA";
  vfrCode = 1200;
  codeBeforeVfr: number | null = null;
  xpdrAutoGround = true;

  // Frequencies the radios accept.
  static comMin = 118.0;
  static comMax = 136.99;
  static navMin = 108.0;
  static navMax = 117.95;
  static adfMin = 190.0;
  static adfMax = 1799.5;

  swapCom(i = this.comTuned) {
    const c = this.com[i];
    [c.active, c.standby] = [c.standby, c.active];
  }
  swapNav(i = this.navTuned) {
    const n = this.nav[i];
    [n.active, n.standby] = [n.standby, n.active];
  }
  // Outer knob: MHz, wrapping within the band (136 -> 118); the kHz stay.
  tuneComMhz(delta: number, i = this.comTuned) {
    const c = this.com[i];
    const khz = comKhz(c.standby);
    let mhz = Math.floor(c.standby + 1e-6) + delta;
    if (mhz > 136) mhz = 118 + (mhz - 137);
    if (mhz < 118) mhz = 136 - (117 - mhz);
    c.standby = mhz + khz / 1000;
  }
  // Inner knob: the next 25 kHz channel, or the next 8.33 kHz channel name, wrapping within the MHz
  // without carrying into it. [EST: the guide gives the ranges only]
  tuneComKhz(delta: number, i = this.comTuned) {
    const c = this.com[i];
    const mhz = Math.floor(c.standby + 1e-6);
    const channels = c.spacing833 ? COM_833 : COM_25;
    const khz = comKhz(c.standby);
    let idx = channels.indexOf(khz);
    if (idx < 0) idx = Math.max(0, channels.findIndex((k) => k >= khz));
    idx = (((idx + delta) % channels.length) + channels.length) % channels.length;
    c.standby = mhz + channels[idx] / 1000;
  }
  tuneNavMhz(delta: number, i = this.navTuned) {
    const n = this.nav[i];
    const khz = Math.round((n.standby - Math.floor(n.standby + 1e-6)) * 100);
    let mhz = Math.floor(n.standby + 1e-6) + delta;
    if (mhz > 117) mhz = 108 + (mhz - 118);
    if (mhz < 108) mhz = 117 - (107 - mhz);
    n.standby = mhz + khz / 100;
  }
  tuneNavKhz(delta: number, i = this.navTuned) {
    const n = this.nav[i];
    const mhz = Math.floor(n.standby + 1e-6);
    let k = Math.round(((n.standby - mhz) * 100) / 5);
    k = (((k + delta) % 20) + 20) % 20;
    n.standby = mhz + (k * 5) / 100;
  }
  setStandbyCom(mhz: number, i = this.comTuned) {
    this.com[i].standby = clamp(mhz, Radios.comMin, Radios.comMax);
  }
  setStandbyNav(mhz: number, i = this.navTuned) {
    this.nav[i].standby = clamp(mhz, Radios.navMin, Radios.navMax);
  }
  // Holding the COM transfer key two seconds puts 121.500 in the active field of the radio with the
  // tuning box; what was active goes to standby. [EST: which radio, and the standby]
  emergency(i = this.comTuned) {
    const c = this.com[i];
    if (Math.abs(c.active - 121.5) > 1e-6) c.standby = c.active;
    c.active = 121.5;
  }
  // Channel spacing changed on Aux - System Setup: standby frequencies that are 8.33 kHz channel
  // names go to the nearest 25 kHz channel when 25 kHz spacing is chosen.
  setSpacing833(on: boolean) {
    for (const c of this.com) {
      if (c.spacing833 === on) continue;
      c.spacing833 = on;
      if (!on) {
        const mhz = Math.floor(c.standby + 1e-6);
        const k = comKhz(c.standby);
        c.standby = mhz + (Math.floor(k / 25) * 25) / 1000;
      }
    }
  }
}

// The kHz of a COM frequency, as dialled (0..995).
export function comKhz(mhz: number): number {
  return Math.round((mhz - Math.floor(mhz + 1e-6)) * 1000);
}
// 25 kHz channels within a MHz, in kHz.
const COM_25 = Array.from({ length: 40 }, (_, i) => i * 25);
// 8.33 kHz channel names within a MHz (ICAO naming): in each 25 kHz block the 25 kHz name itself,
// then the three 8.33 kHz channels named +5, +10, +15: .000 .005 .010 .015 .025 .030 ... .990.
const COM_833: number[] = [];
for (let b = 0; b < 1000; b += 25) for (const o of [0, 5, 10, 15]) COM_833.push(b + o);

// The frequency a COM channel name stands for, MHz (8.33 names stand for 8.33 kHz steps).
export function comChannelMhz(mhz: number): number {
  const base = Math.floor(mhz + 1e-6);
  const k = comKhz(mhz);
  const block = Math.floor(k / 25) * 25;
  const step = (k - block) / 5; // 0: the 25 kHz name; 1..3: the 8.33 kHz channels from the block's start
  return base + (block + (step === 0 ? 0 : ((step - 1) * 25) / 3)) / 1000;
}

export function fmtCom(mhz: number, spacing833 = false): string {
  void spacing833;
  return mhz.toFixed(3);
}
export function fmtNav(mhz: number): string {
  return mhz.toFixed(2);
}
export function fmtAdf(khz: number): string {
  return khz.toFixed(1);
}
