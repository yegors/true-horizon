// The controls that act on the system rather than on one display: the NAV and COM knobs and swap
// keys (either bezel tunes the same radios), the heading, course, baro and altitude knobs, and the
// audio panel.
import type { App } from "../app";
import type { GduEvent } from "../gdu/events";
import { norm360 } from "../nav/geo";
import { bearing } from "../nav/geo";
import type { Radios } from "./radios";

export function installGlobals(app: App) {
  const s = app.sys;
  const r = s.radios;
  // A COM whose row is crossed out, or whose tuning failed (stuck on 121.500), does not tune.
  const comTunable = () => !r.com[r.comTuned].failed && !r.com[r.comTuned].tuneFault;
  app.globals.push((ev: GduEvent) => {
    // The knobs are on the display bezels and the references live in the PFD and GIA 1 (essential
    // bus): they work on the essential bus alone; a radio whose GIA has no power is crossed out and
    // does not tune (cns), and the AFCS keys check their own power.
    if (!s.power.on) return false;
    const now = performance.now();
    if (ev.kind === "knob") {
      switch (ev.knob) {
        // NAV and COM: either bezel tunes the radio with the tuning box. A failed radio (its row
        // crossed out) does not tune.
        case "NAV_OUTER": if (!r.nav[r.navTuned].failed) r.tuneNavMhz(ev.delta); return true;
        case "NAV_INNER": if (!r.nav[r.navTuned].failed) r.tuneNavKhz(ev.delta); return true;
        case "COM_OUTER": if (comTunable()) r.tuneComMhz(ev.delta); return true;
        case "COM_INNER": if (comTunable()) r.tuneComKhz(ev.delta); return true;
        // Volume: 0-100 %, shown in the standby field for 2 s. [EST: 2 % a detent]
        case "NAV_VOL": {
          const n = r.nav[r.navTuned];
          n.volume = Math.max(0, Math.min(100, n.volume + ev.delta * 2));
          r.volumeShownUntil.nav[r.navTuned] = now + 2000;
          return true;
        }
        case "COM_VOL": {
          const c = r.com[r.comTuned];
          c.volume = Math.max(0, Math.min(100, c.volume + ev.delta * 2));
          r.volumeShownUntil.com[r.comTuned] = now + 2000;
          return true;
        }
        case "HDG":
          s.refs.bumpHeading(ev.delta);
          s.ext.hdgShownUntil = now + 3000;
          return true;
        case "CRS": {
          if (s.cdi.source === "GPS") {
            if (s.fms.guidance.obs) s.refs.gpsObsCourse = norm360(s.refs.gpsObsCourse - 1 + ev.delta) + 1;
          } else {
            const i = s.cdi.source === "NAV1" ? 0 : 1;
            s.refs.selectedCourse[i] = norm360(s.refs.selectedCourse[i] - 1 + ev.delta) + 1;
          }
          s.ext.crsShownUntil = now + 3000;
          return true;
        }
        case "BARO": {
          s.sensors.baroStd = false;
          if (s.refs.baroUnits === "IN") s.sensors.baro = Math.round((s.sensors.baro + ev.delta * 0.01) * 100) / 100;
          else s.sensors.baro = Math.round(s.sensors.baro * 33.8639 + ev.delta) / 33.8639;
          s.sensors.baro = Math.max(27, Math.min(31.5, s.sensors.baro));
          return true;
        }
        case "ALT_OUTER":
        case "ALT_INNER":
          // PG p51: 1,000/100 ft (500/50 m in metric); the minimums altitude is a stop.
          s.refs.stepAlt(ev.delta, ev.knob === "ALT_OUTER", app.pfd.status.minimums?.ft ?? null);
          s.ext.onSelectedAltitudeChange?.();
          return true;
      }
      return false;
    }
    switch (ev.key) {
      case "NAV_SWAP": if (!r.nav[r.navTuned].failed) r.swapNav(); return true;
      case "COM_SWAP": if (comTunable()) r.swapCom(); return true;
      case "COM_SWAP_HOLD": if (comTunable()) r.emergency(); return true;
      case "NAV_PUSH": r.navTuned = 1 - r.navTuned; return true;
      case "COM_PUSH": r.comTuned = 1 - r.comTuned; return true;
      // Push VOL/ID: the Morse ident audio of the NAV with the tuning box. Push VOL/SQ: the COM's
      // automatic squelch off ("SQ") and on.
      case "NAV_VOL_PUSH": r.nav[r.navTuned].ident = !r.nav[r.navTuned].ident; return true;
      case "COM_VOL_PUSH": r.com[r.comTuned].squelchOff = !r.com[r.comTuned].squelchOff; return true;
      case "HDG_PUSH":
        s.refs.syncHeading(s.sensors.att.heading);
        s.ext.hdgShownUntil = now + 3000;
        return true;
      case "CRS_PUSH": {
        // Centre the CDI: the course to the station or the active waypoint.
        if (s.cdi.source === "GPS") {
          const g = s.fms.guidance;
          if (g.obs && g.to) s.refs.gpsObsCourse = norm360(bearing(s.sensors.gps, g.to) - s.sensors.gps.magVar);
        } else {
          const i = s.cdi.source === "NAV1" ? 0 : 1;
          const rx = s.nav.rx[i];
          if (rx.tuned && !rx.isLoc) s.refs.selectedCourse[i] = Math.round(rx.bearingTo) || 360;
        }
        s.ext.crsShownUntil = now + 3000;
        return true;
      }
      case "ALT_PUSH":
        // The PFD's BARO knob pushed: standard pressure.
        s.sensors.baroStd = true;
        return true;
      case "AP": case "FD": case "AFCS_HDG": case "AFCS_ALT": case "AFCS_NAV": case "VNV": case "APR": case "BC": case "VS": case "FLC": case "NOSE_UP": case "NOSE_DN":
        s.afcs.key(ev.key);
        return true;
    }
    return false;
  });
}


// ---- The GMA 1347 audio panel ------------------------------------------------------------------
// The pilot's selections before split COM, restored when it ends.
let splitSaved: { comMic: number; comListen: boolean[] } | null = null;
function endSplit(r: Radios) {
  r.split = false;
  if (splitSaved) {
    r.comMic = splitSaved.comMic;
    r.comListen = [...splitSaved.comListen];
    r.comListen[r.comMic] = true;
  }
  splitSaved = null;
}
// Keys as the bezel names them. Every key has a lamp above it, lit when selected. With the panel
// failed, the pilot's headset and microphone are wired to COM1 and the keys do nothing.
export function audioPanel(app: App, key: string) {
  const s = app.sys;
  const r = s.radios;
  if (key === "DISPLAY BACKUP") {
    // Reversionary mode on both displays (a failed display's survivor is already reversionary).
    const on = !app.pfd.reversionary;
    app.pfd.reversionary = app.mfd.reversionary = on;
    return;
  }
  // Unpowered (AVIONIC MASTER off) or failed: the keys do nothing.
  if (!s.power.on || !s.power.avionics || s.ext.gmaFailed) return;
  switch (key) {
    // Transmit: one MIC at a time. The MIC's receiver is selected with it; the other COM's receiver
    // is not (PG p100: it "can be added" with its COM key), so the receiver that came with the old
    // MIC goes off. The COM tuning box moves to the MIC radio. [EST: the box following the MIC]
    // In split COM a MIC key ends the split. [EST]
    case "COM1 MIC":
    case "COM2 MIC": {
      const i = key === "COM1 MIC" ? 0 : 1;
      if (r.split) endSplit(r);
      if (r.comMic !== i) r.comListen[r.comMic] = false;
      r.comMic = i;
      r.comListen[i] = true;
      r.comTuned = i;
      break;
    }
    // Receive-only monitoring of the other COM. The MIC radio is always heard (its receiver came
    // with the MIC key); in split COM both are, each to its own crew seat.
    case "COM1":
    case "COM2": {
      const i = key === "COM1" ? 0 : 1;
      if (r.split || r.comMic === i) r.comListen[i] = true;
      else r.comListen[i] = !r.comListen[i];
      break;
    }
    // Split COM (PG p123): the pilot transmits on COM1 and the copilot on COM2, both active
    // frequencies green, both MIC lamps lit. Pressing it again ends the split: the pilot's
    // selections as they were before.
    case "COM 1/2":
      if (r.split) endSplit(r);
      else {
        splitSaved = { comMic: r.comMic, comListen: [...r.comListen] };
        r.split = true;
        r.comMic = 0;
        r.comListen = [true, true];
      }
      break;
    case "TEL": r.tel = !r.tel; break;
    case "SPKR": r.speaker = !r.speaker; break;
    // MKR/MUTE: selected -> (while a marker is heard) muted for this marker -> deselected; or
    // selected <-> deselected when no marker is heard. It also stops the clearance recorder.
    case "MKR MUTE":
      if (r.playing) {
        r.playing = false;
        r.playTapAt = 0;
        break;
      }
      if (r.markerAudio === "on") r.markerAudio = s.nav.marker.kind ? "muted" : "off";
      else if (r.markerAudio === "muted") r.markerAudio = "off";
      else r.markerAudio = "on";
      r.markerListen = r.markerAudio !== "off";
      break;
    case "HI SENS": r.markerHiSens = !r.markerHiSens; break;
    case "NAV1": r.navListen[0] = !r.navListen[0]; break;
    case "NAV2": r.navListen[1] = !r.navListen[1]; break;
    case "DME": r.dmeListen = !r.dmeListen; break;
    case "ADF": r.adfListen = !r.adfListen; break;
    case "MAN SQ":
      r.manualSquelch = !r.manualSquelch;
      if (!r.manualSquelch) r.icsKnobSq = false;
      break;
    case "PLAY":
      // The clearance recorder (PG p123): PLAY plays the newest block. During play, one press stops
      // it; two presses within half a second play the block before (each further pair steps back
      // once more). The single press waits out the half second (cns/index.ts ends the play).
      if (!r.playing) {
        r.playing = true;
        r.playBlock = 0;
        r.playTapAt = 0;
        s.ext.clearancePlayback?.(0);
      } else if (r.playTapAt && performance.now() - r.playTapAt <= 500) {
        r.playBlock++;
        r.playTapAt = 0;
        s.ext.clearancePlayback?.(r.playBlock);
      } else r.playTapAt = performance.now();
      break;
    case "PILOT": r.pilotIntercomIsolated = !r.pilotIntercomIsolated; break;
    case "COPLT": r.copilotIsolated = !r.copilotIsolated; break;
    default:
      // The PILOT/PASS knob turned: the pilot's (inner) or the copilot's and passengers' (outer)
      // intercom volume, or their squelch when MAN SQ is on and SQ is lit.
      if (key.startsWith("ICS ")) {
        const [, who, d] = key.split(" ");
        const field = r.icsKnobSq ? (who === "PILOT" ? "icsSqPilot" : "icsSqPass") : who === "PILOT" ? "icsVolPilot" : "icsVolPass";
        (r as any)[field] = Math.max(0, Math.min(100, ((r as any)[field] ?? 50) + Number(d) * 4));
      }
      break;
    case "PILOT PASS PUSH":
      if (r.manualSquelch) r.icsKnobSq = !r.icsKnobSq;
      break;
    // COM3, PA and AUX are not installed in the DA40 NG.
  }
}

// The lamps. For 2 s after power-up every lamp lights (the panel's test); a stuck microphone's MIC
// lamp flashes; in split COM the keyed MIC's lamp flashes.
export function audioLights(app: App): Record<string, boolean> {
  const s = app.sys;
  const r = s.radios;
  const now = performance.now();
  const off = !s.power.on || !s.power.avionics || s.ext.gmaFailed;
  if (!off && now < (s.ext.gmaLampTestUntil ?? 0)) {
    const all: Record<string, boolean> = {};
    for (const k of ["COM1 MIC", "COM1", "COM2 MIC", "COM2", "COM3 MIC", "COM3", "COM 1/2", "TEL", "PA", "SPKR", "MKR MUTE", "HI SENS", "DME", "NAV1", "ADF", "NAV2", "AUX", "MAN SQ", "PLAY", "PILOT", "COPLT", "VOL", "SQ"]) all[k] = true;
    return all;
  }
  if (off) return {};
  const flash = Math.floor(now / 400) % 2 === 0;
  const stuck = !!s.ext.stuckMic;
  const micLamp = (i: number) => {
    if (stuck && r.comMic === i) return flash;
    if (r.split && r.ptt && r.comMic === i) return flash;
    return r.comMic === i;
  };
  return {
    "COM1 MIC": micLamp(0), "COM2 MIC": r.split ? true : micLamp(1),
    COM1: r.comListen[0], COM2: r.comListen[1], "COM 1/2": r.split, TEL: r.tel,
    SPKR: r.speaker, "MKR MUTE": r.markerAudio !== "off", "HI SENS": r.markerHiSens,
    DME: r.dmeListen, NAV1: r.navListen[0], ADF: r.adfListen, NAV2: r.navListen[1],
    "MAN SQ": r.manualSquelch, PLAY: r.playing, PILOT: r.pilotIntercomIsolated, COPLT: r.copilotIsolated,
    VOL: !r.icsKnobSq, SQ: r.manualSquelch && r.icsKnobSq,
  };
}
