// Radios, audio panel, engine indication (EIS), alerting (CAS), voices and tones, transponder.
//
// What this module puts where:
//  sys.audio, sys.alerts                the AudioEngine and the CAS (replacing app.ts's stubs)
//  mfd.eis                              the engine strip (MFD, and the PFD in reversionary mode)
//  EIS - Engine page                    the MFD's Engine softkey opens it
//  ext.pfdWindows.alerts / .adfdme      the PFD's Alerts and ADF/DME windows
//  pfd.drawAnnunciationWindow           the CAS annunciation window, right of the VSI
//  ext.tuneCom(mhz) / ext.tuneNav(mhz)  a frequency into the tuned COM/NAV's standby (the pages)
//  ext.comStationName / adfBearing / dmeReadout   what the PFD shows of the radios
//  ext.engine                           the engine indications and the fuel totaliser
import type { App } from "../app";
import type { Airport } from "../nav/navdb";
import { distance } from "../nav/geo";
import { AudioEngine } from "./audio";
import { CasAlerts, drawAnnunciationWindow, makeAlertsWindow } from "./alerts";
import { EngineData } from "./engine";
import { drawEisStrip } from "./eis";
import { makeEnginePage } from "./enginePage";
import { adfDmeWindow } from "./adfdme";
import { installPanel } from "./panel";
import { installSysMsgs } from "./sysmsgs";
import { comChannelMhz } from "../sys/radios";

const FREQ_NAMES: Record<string, string> = {
  TWR: "TOWER", GND: "GROUND", ATIS: "ATIS", CTAF: "CTAF", UNIC: "UNICOM", UNICOM: "UNICOM", APP: "APPROACH",
  DEP: "DEPARTURE", CLD: "CLEARANCE", CD: "CLEARANCE", "CLNC DEL": "CLEARANCE", AWOS: "AWOS", ASOS: "ASOS", FSS: "RADIO",
  "A/D": "APP/DEP", CNTR: "CENTER", CTR: "CENTER", RDO: "RADIO", MF: "MF", AFIS: "AFIS",
};

export function install(app: App) {
  const s = app.sys;
  const r = s.radios;
  const sim = s.sim;
  const eng = new EngineData(s);
  const audio = new AudioEngine(s);
  const alerts = new CasAlerts(app, eng);
  s.audio = audio;
  s.alerts = alerts;
  (s.ext as any).engine = eng;

  // ---- EIS -------------------------------------------------------------------------------------
  app.mfd.eis = { draw: (ctx, now) => drawEisStrip(ctx, eng, now) };
  const enginePage = makeEnginePage(app, eng);
  app.mfd.register(enginePage);

  // ---- PFD windows and the annunciation window ---------------------------------------------------
  s.ext.pfdWindows ??= {};
  s.ext.pfdWindows.alerts = makeAlertsWindow(alerts);
  s.ext.pfdWindows.adfdme = () => adfDmeWindow(app);
  app.pfd.drawAnnunciationWindow = (ctx, now) => {
    if (!(s.power.pfdOn ?? s.power.avionics)) return;
    drawAnnunciationWindow(ctx, alerts, now);
  };

  // ---- Hooks for the pages and the PFD ---------------------------------------------------------
  s.ext.tuneCom = (mhz: number) => r.setStandbyCom(comChannelMhz(mhz));
  s.ext.tuneNav = (mhz: number) => r.setStandbyNav(mhz);
  s.ext.comStationName = () => {
    const c = r.com[r.comMic];
    return c && !c.failed && s.power.on ? c.station : null;
  };
  s.ext.adfBearing = () => {
    const a = s.nav.adf;
    return a.valid ? a.relBearing : null;
  };
  s.ext.dmeReadout = () => {
    const d = s.nav.dme;
    const mhz = d.mhz ?? (r.dmeMode === "HOLD" ? r.dmeHoldMhz ?? 0 : r.nav[r.dmeMode === "NAV2" ? 1 : 0].active);
    return { mode: r.dmeMode, freq: mhz.toFixed(2), nm: d.valid ? d.nm : null };
  };
  const prevExtras = s.ext.stateExtras;
  s.ext.stateExtras = () => ({
    ...(prevExtras ? prevExtras() : {}),
    cns: {
      engine: { ...eng.r, totaliser: { remain: +eng.remain.toFixed(2), used: +eng.used.toFixed(2) } },
      alerts: alerts.active.map((a) => ({ id: a.id, level: a.level, ack: a.ack })),
      xpdr: { code: r.xpdrCode, mode: r.xpdrMode, entry: r.xpdrEntry, ident: performance.now() < r.identUntil, replying: r.replying, airborne: r.xpdrAirborne },
      dme: { mode: r.dmeMode, valid: s.nav.dme.valid, nm: s.nav.dme.nm, ident: s.nav.dme.ident },
      adf: { active: r.adfActive, valid: s.nav.adf.valid, rel: s.nav.adf.relBearing, ident: s.nav.adf.ident },
      marker: s.nav.marker.kind,
      gma: { comMic: r.comMic, comListen: r.comListen, navListen: r.navListen, markerAudio: r.markerAudio },
    },
  });
  const prevScenario = s.ext.onScenario;
  s.ext.onScenario = () => {
    prevScenario?.();
    eng.setFromTanks();
    alerts.scenarioStart();
    r.xpdrEntry = null;
    r.xpdrPendingCode = null;
  };

  // ---- Every frame -----------------------------------------------------------------------------
  let stationAt = 0;
  const stationFor = [NaN, NaN];
  let wasPowered = s.power.on;
  let stuckFor = 0;
  let playFor = 0;
  let lastBlock = -1;
  let saved: { comMic: number; comListen: boolean[]; navListen: boolean[]; speaker: boolean; split: boolean } | null = null;
  let replyAt = 0;
  const lookupStation = (mhz: number): string | null => {
    const pos = { lat: sim.get("Latitude"), lon: sim.get("Longitude") };
    let best: { name: string; d: number } | null = null;
    for (const a of s.db.aptIndex?.within(pos, 40) ?? ([] as Airport[])) {
      for (const f of a.freqs ?? []) {
        if (Math.abs(f.mhz - mhz) > 0.004) continue;
        const d = distance(pos, a);
        if (best && best.d <= d) continue;
        const kind = FREQ_NAMES[(f.type ?? "").toUpperCase()] ?? (f.type ?? "").toUpperCase();
        best = { name: `${a.icao || a.ident} ${kind}`.trim(), d };
      }
    }
    return best?.name ?? null;
  };
  app.updaters.push((dt) => {
    // The COM spacing follows Aux - System Setup.
    r.setSpacing833(s.settings.sys.comSpacing === "8.33 KHZ");
    // The NAV, DME and ADF receivers and the marker beacon receiver.
    const nav = s.nav;
    nav.groundFt = (lat, lon) => sim.groundFt(lat, lon);
    nav.headingTrue = sim.get("HeadingTrue");
    nav.aglFt = sim.get("HeightFt");
    const pos = { lat: sim.get("Latitude"), lon: sim.get("Longitude") };
    nav.update(r, pos, sim.get("AltitudeFt"), sim.get("MagVar"), s.refs.selectedCourse, dt, s.power.on);
    // The station names of the COM frequencies, every 2 s (as the airplane moves), and at once when
    // an active frequency changes (a transfer).
    stationAt -= dt;
    const changed = r.com.some((c, i) => c.active !== stationFor[i]);
    if (stationAt <= 0 || changed) {
      stationAt = 2;
      r.com.forEach((c, i) => {
        c.station = lookupStation(c.active);
        stationFor[i] = c.active;
      });
    }
    // The audio panel is on the avionic bus (AUDIO breaker): a key-light test when it gets power
    // (PG p121: all annunciators about 2 s). [EST: 2 s]
    const gmaPowered = !!s.power.avionics;
    if (gmaPowered && !wasPowered) {
      s.ext.gmaLampTestUntil = performance.now() + 2000;
      // The speaker and the intercom are always selected at power-up (PG p121): the speaker on, no
      // crew isolation. Everything else comes back as it was.
      r.speaker = true;
      r.pilotIntercomIsolated = false;
      r.copilotIsolated = false;
    }
    // The clearance recorder (PG p123): PLAY plays the newest block of received COM audio, its lamp
    // lit while it plays. The simulator has no ATC voices to record, so a block is the silence of the
    // last reception: about 4 s. [EST] A single PLAY press during play stops it once the half second
    // for a second press has passed; a COM signal on the MIC radio halts it; power off clears it.
    if (r.playing && r.playBlock !== lastBlock) playFor = 0; // a new block starts
    if (r.playing) {
      playFor += dt;
      const tapExpired = r.playTapAt > 0 && performance.now() - r.playTapAt > 500;
      const rx = r.com[r.comMic]?.receiving;
      if (playFor > 4 || !gmaPowered || tapExpired || rx) {
        r.playing = false;
        r.playTapAt = 0;
      }
    } else playFor = 0;
    lastBlock = r.playing ? r.playBlock : -1;
    wasPowered = gmaPowered;
    // The radios' data: COM 1 and GPS/NAV 1 are on the essential bus, COM 2 and GPS/NAV 2 (GIA 2) on
    // the avionic bus; a radio the instructor failed is crossed out (red X) too. A COM tuning failure
    // tunes the emergency frequency, 121.500, in that radio by itself and the knobs no longer tune it
    // (PG p125); the frequencies stay shown.
    for (let i = 0; i < 2; i++) {
      const bus = i === 0 ? s.power.on : s.power.avionics;
      const c = r.com[i], n = r.nav[i];
      if ((c.fault || c.tuneFault) && !c.failed && bus) c.active = 121.5;
      c.failed = c.fault || !bus;
      n.failed = n.fault || !bus;
    }
    // The audio panel failed or unpowered: fail-safe, the pilot's headset and microphone straight to
    // COM 1, no speaker (PG p125). The selections come back with the panel.
    const failSafe = s.power.on && (!!s.ext.gmaFailed || !gmaPowered);
    if (failSafe && !saved) {
      saved = { comMic: r.comMic, comListen: [...r.comListen], navListen: [...r.navListen], speaker: r.speaker, split: r.split };
      r.comMic = 0;
      r.comListen = [true, false];
      r.navListen = [false, false];
      r.speaker = false;
      r.split = false;
    } else if (!failSafe && saved) {
      Object.assign(r, saved);
      // The speaker is always selected when the panel powers up (PG p121).
      r.speaker = true;
      saved = null;
    }
    // A stuck microphone key (the pilot's PTT): the MIC COM transmits; after 35 s its transmitter
    // times out and "COMn PTT" shows (sysmsgs).
    const stuck = !!s.ext.stuckMic;
    stuckFor = stuck ? stuckFor + dt : 0;
    s.ext.stuckMicFor = stuckFor;
    for (let i = 0; i < 2; i++) r.com[i].transmitting = (stuck || r.ptt) && i === r.comMic && (!stuck || stuckFor < 35) && s.power.on && !r.com[i].failed;
  });

  app.afterStep.push((dt) => {
    eng.update(dt);
    alerts.update(dt);
    audio.update(dt);
    // The transponder: airborne from the squat switch; replies to interrogations (the "R") come
    // every few seconds when airborne and not in standby. [EST: the interrogation rate]
    const t = s.time.sim;
    r.xpdrAirborne = sim.get("OnGround") < 0.5;
    const live = s.power.on && !r.xpdrFailed && !s.sensors.fail.xpdr && (r.xpdrMode === "ON" || r.xpdrMode === "ALT");
    if (!live || !r.xpdrAirborne) r.replying = false;
    else if (t >= replyAt) {
      r.replying = !r.replying;
      replyAt = t + (r.replying ? 0.4 : 1 + Math.random() * 5);
    }
  });

  installPanel(app);
  installSysMsgs(app);
}
