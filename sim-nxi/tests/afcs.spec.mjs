// Headless flight tests of the GFC 700 (src/afcs): the simulator flown by its autopilot through the
// scripting API, with the clock stopped and advanced in steps, and the results held to tolerances.
//
//   node sim-nxi/tests/afcs.spec.mjs [base-url] [only-test-name...]
//
// base-url defaults to http://127.0.0.1:8001/g1000nxi-sim/ (a build served by build.py --serve or
// python -m http.server). SHOTS=<dir> saves PFD captures of the status box's typical states there.
// Exits non-zero when a check fails.
import { launch } from "../tools/browser.mjs";
import fs from "fs";

const args = process.argv.slice(2);
const BASE = args[0] && args[0].startsWith("http") ? args.shift() : "http://127.0.0.1:8001/g1000nxi-sim/";
const ONLY = new Set(args);
const SHOTS = process.env.SHOTS || "";

const browser = await launch();
const page = await browser.newPage({ viewport: { width: 1800, height: 800 } });
const pageErrors = [];
page.on("pageerror", (e) => pageErrors.push(e.message));
// A fixed clock: the season and hour set the temperature, so the performance.
await page.goto(BASE + "?scenario=cruise-5500&utc=2026-12-10T20:00:00Z");
await page.waitForFunction(() => window.nxi, null, { timeout: 30000 });

// Helpers in the page: state samples, flying with sampling, keys.
await page.evaluate(() => {
  const nxi = window.nxi;
  nxi.manualClock(true);
  const S = nxi.app.sys;
  const T = (window.T = {});
  T.S = S;
  T.A = () => S.ext.afcs;
  T.st = () => {
    const A = S.ext.afcs;
    const rx = S.nav.rx[0];
    return {
      t: S.time.sim, alt: S.sensors.air.alt, vs: S.sim.get("VerticalFpm"), ias: S.sensors.air.ias, hdg: S.sensors.att.heading,
      bank: S.sensors.att.roll, pitch: S.sensors.att.pitch, agl: S.sim.get("HeightFt"), lat: A.lat, ver: A.ver, latArmed: A.latArmed,
      armed: A.armedSlots(), ap: A.apOn, fd: A.fdOn, dev: rx.deviation, gs: rx.gsDev, gsValid: rx.gsValid, xtk: S.fms.guidance.xtk,
      sel: S.refs.selectedAltitude, altRef: A.altRef, onGround: S.sim.get("OnGround"), crashed: S.sim.get("Crashed"),
    };
  };
  T.fly = (sec, every = 0.5, stop) => {
    const out = [];
    for (let t = 0; t < sec - 1e-6; t += every) {
      nxi.advance(every);
      const s = T.st();
      out.push(s);
      if (stop && stop(s)) break;
    }
    return out;
  };
  T.key = (k) => S.afcs.key(k);
  T.press = (k) => nxi.press("MFD", k);
  T.start = (name) => {
    // A scenario does not reset the CDI source; start each on GPS (the AFCS scenarios then pick
    // their NAV source themselves).
    S.cdi.set("GPS");
    nxi.scenario(name);
    nxi.controls(null);
    S.sim.set("WGusts", 0); // calm air: the checks measure the autopilot, not the turbulence
    T.shim();
    nxi.advance(1);
  };
  // The NAV receivers are the CNS module's; until it runs them, run them here.
  T.shim = () => {
    if (S.ext.__afcsNavShim !== undefined) return;
    S.ext.__afcsNavShim = false;
    // Count the calls to the receivers' update over a few frames.
    const upd = S.nav.update;
    let calls = 0;
    S.nav.update = function (...a) { calls++; return upd.apply(this, a); };
    nxi.advance(0.2);
    S.nav.update = upd;
    if (!calls) {
      S.ext.__afcsNavShim = true;
      nxi.app.updaters.unshift((dt) => S.nav.update(S.radios, { lat: S.sim.get("Latitude"), lon: S.sim.get("Longitude") }, S.sensors.air.alt, S.sensors.gps.magVar, S.refs.selectedCourse, dt, S.power.avionics));
    }
  };
});

const results = [];
function check(test, name, ok, detail) {
  results.push({ test, name, ok: ok === null ? null : !!ok, detail });
}
async function shot(name) {
  if (!SHOTS) return;
  fs.mkdirSync(SHOTS, { recursive: true });
  const url = await page.evaluate(() => window.nxi.screenshot("PFD"));
  fs.writeFileSync(`${SHOTS}/${name}.png`, Buffer.from(url.split(",")[1], "base64"));
}
const ev = (fn, ...a) => page.evaluate(fn, ...a);
const norm180 = (a) => ((((a + 180) % 360) + 360) % 360) - 180;
const max = (xs) => Math.max(...xs);
const min = (xs) => Math.min(...xs);
const f1 = (x) => (Math.round(x * 10) / 10).toString();
// A moving mean (n samples): the default scenario air has light gusts, which move the raw VS and IAS.
const smooth = (xs, n) => xs.map((_, i) => { const w = xs.slice(Math.max(0, i - n + 1), i + 1); return w.reduce((a, b) => a + b, 0) / w.length; }).slice(n - 1);

const tests = {};

// ---- Modes and keys ----------------------------------------------------------------------------
tests.keys = async () => {
  const r = await ev(() => {
    T.start("cruise-5500");
    const A = T.A(), S = T.S, out = {};
    T.press("FD");
    out.fd = [A.fdOn, A.lat, A.ver, A.armedSlots().slot1];
    T.press("FD");
    out.fdOff = A.fdOn;
    T.press("AP");
    out.ap = [A.apOn, A.fdOn, A.lat];
    T.press("FD"); // dead while engaged
    out.fdDead = A.fdOn;
    // PIT steps.
    if (A.ver === "ALT") T.press("AFCS_ALT"); // the key of the active mode: back to PIT
    const p0 = S.refs.selectedPitch;
    T.press("NOSE_UP");
    T.press("NOSE_UP");
    out.pit = [A.ver, S.refs.selectedPitch - p0];
    T.press("VS");
    const v0 = S.refs.selectedVs;
    T.press("NOSE_DN");
    out.vs = [A.ver, S.refs.selectedVs - v0];
    T.press("FLC");
    const k0 = S.refs.selectedIas;
    T.press("NOSE_UP");
    out.flc = [A.ver, S.refs.selectedIas - k0];
    T.press("FLC");
    out.flcOff = A.ver;
    // ALT SEL turned during ALTS: PIT, ALTS re-armed.
    T.press("VS");
    S.refs.selectedVs = 700;
    S.refs.selectedAltitude = 5700;
    T.fly(30, 0.5, (s) => s.ver === "ALTS");
    out.altsSeen = A.ver;
    S.refs.selectedAltitude = 6500;
    nxi.advance(0.1);
    out.altsTurn = [A.ver, A.armedSlots().slot1];
    // The disconnect.
    T.key("AP_DISC");
    out.disc = [A.apOn, A.disc && A.disc.kind, A.fdOn];
    T.key("AP_DISC");
    out.discAck = A.disc;
    // VS reference format.
    T.press("VS");
    S.refs.selectedVs = -700;
    out.ref = A.verticalRefText();
    return out;
  });
  check("keys", "FD on: ROL/PIT, ALTS armed", r.fd.join() === "true,ROL,PIT,ALTS", r.fd.join());
  check("keys", "FD off", r.fdOff === false);
  check("keys", "AP with FD off engages FD and AP", r.ap.join() === "true,true,ROL", r.ap.join());
  check("keys", "FD key dead with AP on", r.fdDead === true);
  check("keys", "NOSE UP x2 in PIT = +1.0°", r.pit[0] === "PIT" && Math.abs(r.pit[1] - 1) < 0.01, r.pit.join());
  check("keys", "NOSE DN in VS = -100 fpm", r.vs[0] === "VS" && r.vs[1] === -100, r.vs.join());
  check("keys", "NOSE UP in FLC = -1 kt", r.flc[0] === "FLC" && r.flc[1] === -1, r.flc.join());
  check("keys", "FLC again = PIT", r.flcOff === "PIT", r.flcOff);
  check("keys", "ALTS then ALT SEL turned = PIT with ALTS armed", r.altsSeen === "ALTS" && r.altsTurn.join() === "PIT,ALTS", `${r.altsSeen} → ${r.altsTurn.join()}`);
  check("keys", "AP DISC = manual disconnect, FD stays", r.disc.join() === "false,manual,true", r.disc.join());
  check("keys", "second AP DISC clears the flash", r.discAck === null);
  check("keys", "VS reference ↓700FPM", r.ref && r.ref.arrow === "↓" && r.ref.digits === "700" && r.ref.unit === "FPM", JSON.stringify(r.ref));
};

// ---- HDG turns -------------------------------------------------------------------------------------
tests.hdg = async () => {
  const r = await ev(() => {
    T.start("cruise-5500");
    const S = T.S;
    T.press("AP");
    if (T.A().ver !== "ALT") T.press("AFCS_ALT");
    const alt0 = T.A().altRef;
    const hdg0 = S.sensors.att.heading;
    S.refs.selectedHeading = Math.round((hdg0 + 90) % 360) || 360;
    T.press("AFCS_HDG");
    const right = T.fly(60, 0.25);
    const bug1 = S.refs.selectedHeading;
    // A 200° left turn dialled with the knob: the bug turns the aircraft the way it was turned.
    window.nxi.turn("MFD", "HDG", -200);
    const left = T.fly(90, 0.5);
    return { alt0, bug1, bug2: S.refs.selectedHeading, right, left };
  });
  const banks = r.right.map((s) => s.bank);
  let maxRate = 0;
  for (let i = 1; i < r.right.length; i++) maxRate = Math.max(maxRate, Math.abs(r.right[i].bank - r.right[i - 1].bank) / 0.25);
  const errs = r.right.map((s) => norm180(s.hdg - r.bug1));
  const over = max(errs);
  const final = errs[errs.length - 1];
  const altDev = max(r.right.map((s) => Math.abs(s.alt - r.alt0)));
  check("hdg", "standard-rate bank (16-21°)", max(banks) >= 16 && max(banks) <= 21.5, `max bank ${f1(max(banks))}°`);
  check("hdg", "roll rate ≤ 6°/s (smooth roll-in)", maxRate <= 6, `${f1(maxRate)}°/s`);
  check("hdg", "rolls out on the bug, overshoot ≤ 2°", over <= 2 && Math.abs(final) <= 1.5, `overshoot ${f1(over)}°, final ${f1(final)}°`);
  check("hdg", "altitude held ±40 ft in the turn", altDev <= 40, `${f1(altDev)} ft`);
  const firstBank = r.left.find((s) => Math.abs(s.bank) > 5);
  const finalL = norm180(r.left[r.left.length - 1].hdg - r.bug2);
  check("hdg", "bug turned 200° left: turns left", firstBank && firstBank.bank < 0, firstBank ? `bank ${f1(firstBank.bank)}` : "no turn");
  check("hdg", "...and rolls out on it", Math.abs(finalL) <= 2, `${f1(finalL)}°`);
};

// ---- VS climb and descent with ALTS capture ------------------------------------------------------
async function vsCase(name, dAlt, vs, power) {
  const r = await ev(({ dAlt, vs, power }) => {
    T.start("cruise-5500");
    const S = T.S;
    T.press("AP");
    nxi.controls({ power });
    const target = Math.round((S.sensors.air.alt + dAlt) / 100) * 100;
    S.refs.selectedAltitude = target;
    T.press("VS");
    S.refs.selectedVs = vs;
    const run = T.fly(400, 0.5, (s) => s.ver === "ALT" && s.t > 0 && Math.abs(s.vs) < 60 && Math.abs(s.alt - target) < 15);
    const after = T.fly(30, 0.5);
    return { target, run, after };
  }, { dAlt, vs, power });
  const all = [...r.run, ...r.after];
  const steady = r.run.filter((s, i) => i > 30 && s.ver === "VS");
  const vsErr = steady.length > 10 ? max(smooth(steady.map((s) => s.vs), 8).map((v) => Math.abs(v - vs))) : NaN;
  const sawAlts = all.some((s) => s.ver === "ALTS");
  const endAlt = all[all.length - 1];
  const over = dAlt > 0 ? max(all.map((s) => s.alt - r.target)) : max(all.map((s) => r.target - s.alt));
  check(name, `holds ${vs} fpm ±100 (4 s mean)`, vsErr <= 100, `max error ${Math.round(vsErr)} fpm`);
  check(name, "ALTS then ALT", sawAlts && endAlt.ver === "ALT", `${sawAlts ? "ALTS" : "-"} → ${endAlt.ver}`);
  check(name, "capture overshoot ≤ 20 ft", over <= 20, `${f1(over)} ft`);
  check(name, "on the altitude ±20 ft 30 s later", Math.abs(endAlt.alt - r.target) <= 20, `${f1(endAlt.alt - r.target)} ft`);
}
tests.vsClimb = () => vsCase("vsClimb", 1500, 700, 0.95);
tests.vsDescent = () => vsCase("vsDescent", -2000, -1000, 0.35);

// ---- FLC climb and descent -------------------------------------------------------------------------
async function flcCase(name, dAlt, ias, power) {
  const r = await ev(({ dAlt, ias, power }) => {
    T.start("cruise-5500");
    const S = T.S;
    T.press("AP");
    nxi.controls({ power });
    const target = Math.round((S.sensors.air.alt + dAlt) / 100) * 100;
    S.refs.selectedAltitude = target;
    T.press("FLC");
    S.refs.selectedIas = ias;
    const run = T.fly(600, 0.5, (s) => s.ver === "ALT" && Math.abs(s.vs) < 60 && Math.abs(s.alt - target) < 15);
    const after = T.fly(20, 0.5);
    return { target, run, after };
  }, { dAlt, ias, power });
  const all = [...r.run, ...r.after];
  const flc = r.run.filter((s) => s.ver === "FLC");
  const settled = flc.filter((s, i) => i > 90); // 45 s to settle on the new speed
  const spdErr = settled.length > 10 ? max(smooth(settled.map((s) => s.ias), 10).map((v) => Math.abs(v - ias))) : NaN;
  const endAlt = all[all.length - 1];
  const over = dAlt > 0 ? max(all.map((s) => s.alt - r.target)) : max(all.map((s) => r.target - s.alt));
  check(name, `holds ${ias} KIAS ±4 kt (5 s mean)`, spdErr <= 4, `max error ${f1(spdErr)} kt over ${settled.length / 2} s`);
  check(name, "reaches the Selected Altitude in ALT", endAlt.ver === "ALT" && Math.abs(endAlt.alt - r.target) <= 20, `${endAlt.ver} ${f1(endAlt.alt - r.target)} ft`);
  check(name, "capture overshoot ≤ 20 ft", over <= 20, `${f1(over)} ft`);
}
tests.flcClimb = () => flcCase("flcClimb", 2000, 90, 1);
tests.flcDescent = () => flcCase("flcDescent", -2500, 135, 0.25);

// ---- GPS direct-to -------------------------------------------------------------------------------
tests.gps = async () => {
  const r = await ev(() => {
    T.start("cruise-5500");
    const S = T.S;
    const olm = S.db.find("OLM").find((f) => f.kind === "vor") || S.db.find("OLM")[0];
    if (!olm || !S.fms.directTo) return { skip: "no OLM or no direct-to" };
    T.press("AP");
    if (T.A().ver !== "ALT") T.press("AFCS_ALT");
    S.fms.directTo(olm);
    nxi.advance(1);
    if (!S.fms.guidance.active) return { skip: "the FMS does not fly a direct-to yet" };
    // Off the course first: 50° away for 2.5 minutes (beyond the CDI's 2 NM full scale), then a 30°
    // intercept heading and NAV, armed until the GPS course captures.
    const dtkMag = S.fms.guidance.dtk;
    S.refs.selectedHeading = Math.round((dtkMag + 50 + 360) % 360) || 360;
    T.press("AFCS_HDG");
    T.fly(150, 1);
    S.refs.selectedHeading = Math.round((dtkMag - 30 + 360) % 360) || 360;
    T.fly(5, 1);
    T.press("AFCS_NAV");
    const armed = T.A().latArmed;
    const run = T.fly(480, 0.5);
    return { armed, run };
  });
  if (r.skip) return check("gps", "GPS direct-to", null, r.skip);
  const capI = r.run.findIndex((s) => s.lat === "GPS");
  const after = capI >= 0 ? r.run.slice(capI) : [];
  const side = Math.sign(r.run[0].xtk);
  const overshoot = after.length ? max(after.map((s) => -side * s.xtk)) : NaN;
  const tail = after.slice(-60);
  check("gps", "NAV arms GPS off course, captures it", r.armed === "GPS" && capI >= 0, `armed ${r.armed}, captured at ${capI >= 0 ? f1(r.run[capI].t) : "-"}`);
  check("gps", "no overshoot past the course (≤ 0.1 NM)", overshoot <= 0.1, `${f1(overshoot * 100) / 100} NM`);
  check("gps", "tracks within 0.05 NM", tail.length && max(tail.map((s) => Math.abs(s.xtk))) <= 0.05, tail.length ? `${f1(max(tail.map((s) => Math.abs(s.xtk))) * 1000)} mNM` : "-");
};

// ---- VOR intercept --------------------------------------------------------------------------------
tests.vor = async () => {
  const r = await ev(() => {
    T.start("afcs-vor-sea");
    const S = T.S;
    T.press("AP");
    if (T.A().ver !== "ALT") T.press("AFCS_ALT");
    S.refs.syncHeading(S.sensors.att.heading);
    T.press("AFCS_HDG");
    nxi.advance(2);
    T.press("AFCS_NAV");
    const armed = T.A().latArmed;
    const run = T.fly(420, 0.5);
    return { armed, run, valid: S.nav.rx[0].valid };
  });
  const capI = r.run.findIndex((s) => s.lat === "VOR");
  const after = capI >= 0 ? r.run.slice(capI) : [];
  const side = capI > 0 ? Math.sign(r.run[capI - 1].dev) : 1; // the side it comes from: + = left of course
  const over = after.length ? max(after.map((s) => -side * s.dev)) : NaN;
  const tail = after.slice(-120);
  check("vor", "NAV arms VOR (1 dot or more), captures", r.armed === "VOR" && capI >= 0, `armed ${r.armed}, captured ${capI >= 0 ? "at " + f1(r.run[capI].t) + " s" : "never"} (rx valid ${r.valid})`);
  check("vor", "no overshoot (≤ 0.25 dot)", over <= 0.25, `${f1(over * 100) / 100} dot`);
  check("vor", "tracks within 0.25 dot", tail.length > 60 && max(tail.map((s) => Math.abs(s.dev))) <= 0.25, tail.length ? `${f1(max(tail.map((s) => Math.abs(s.dev))) * 100) / 100} dot` : "-");
  check("vor", "tracking bank ≤ 10° once established", tail.length && max(tail.map((s) => Math.abs(s.bank))) <= 10.5, tail.length ? `${f1(max(tail.map((s) => Math.abs(s.bank))))}°` : "-");
};

// ---- KBFI ILS 14R, coupled ----------------------------------------------------------------------
tests.ils = async () => {
  const r = await ev(() => {
    T.start("afcs-ils14r-vectors");
    const S = T.S;
    T.press("AP");
    if (T.A().ver !== "ALT") T.press("AFCS_ALT");
    S.refs.syncHeading(S.sensors.att.heading);
    T.press("AFCS_HDG");
    nxi.advance(3);
    T.press("APR");
    const armed = [T.A().latArmed, T.A().armedSlots().slot2];
    let powerSet = false;
    const run = T.fly(900, 0.5, (s) => {
      if (s.ver === "GS" && !powerSet) {
        powerSet = true;
        nxi.controls({ power: 0.33 });
      }
      return s.agl < 200 || s.crashed > 0.5 || s.onGround > 0.5;
    });
    const lastFlight = T.st();
    T.key("AP_DISC");
    nxi.advance(0.2);
    return { armed, run, end: lastFlight, disc: T.A().disc };
  });
  const locI = r.run.findIndex((s) => s.lat === "LOC");
  const gsI = r.run.findIndex((s) => s.ver === "GS");
  const after = locI >= 0 ? r.run.slice(locI) : [];
  const side = locI > 0 ? Math.sign(r.run[locI - 1].dev) : 1;
  const overLoc = after.length ? max(after.map((s) => -side * s.dev)) : NaN;
  const est = r.run.filter((s, i) => gsI >= 0 && i > gsI + 20 && s.agl >= 200);
  const below1000 = est.filter((s) => s.agl < 1000);
  check("ils", "APR arms LOC and GS", r.armed[0] === "LOC" && r.armed[1] === "GS", r.armed.join(" "));
  check("ils", "LOC captures", locI >= 0, locI >= 0 ? `at ${f1(r.run[locI].t)} s` : "never");
  check("ils", "LOC capture without overshoot (≤ 0.3 dot)", overLoc <= 0.3, `${f1(overLoc * 100) / 100} dot`);
  check("ils", "GS captures", gsI >= 0, gsI >= 0 ? `at ${f1(r.run[gsI].t)} s, ${Math.round(r.run[gsI].alt)} ft` : "never");
  check("ils", "LOC within 0.3 dot to 200 ft AGL", est.length && max(est.map((s) => Math.abs(s.dev))) <= 0.3, est.length ? `${f1(max(est.map((s) => Math.abs(s.dev))) * 100) / 100} dot` : "-");
  check("ils", "GS within 0.5 dot below 1000 ft AGL", below1000.length && max(below1000.map((s) => Math.abs(s.gs))) <= 0.5, below1000.length ? `${f1(max(below1000.map((s) => Math.abs(s.gs))) * 100) / 100} dot` : "-");
  check("ils", "reaches 200 ft AGL coupled", r.end.agl <= 210 && r.end.ap && r.end.crashed < 0.5, `${Math.round(r.end.agl)} ft AGL, AP ${r.end.ap}`);
  check("ils", "AP DISC at minimums: yellow AP", r.disc && r.disc.kind === "manual", JSON.stringify(r.disc));
};

// ---- Disconnects, CWS, GA, reversion ----------------------------------------------------------------
tests.failures = async () => {
  const r = await ev(() => {
    T.start("cruise-5500");
    const S = T.S, A = T.A(), out = {};
    T.press("AP");
    S.sensors.fail.ahrs = true;
    nxi.advance(0.5);
    out.ahrs = [A.apOn, A.fdOn, A.disc && A.disc.kind];
    S.sensors.fail.ahrs = false;
    nxi.advance(0.5);
    T.key("TRIM_ARM");
    out.ack = A.disc;
    // CWS: hand-fly to a new pitch, release: new PIT reference. (A new start: the AHRS realigns.)
    T.start("cruise-5500");
    S.refs.selectedAltitude = 9000; // away from the Selected Altitude, PIT stays PIT
    T.press("AP");
    if (A.ver === "ALT") T.press("AFCS_ALT");
    T.key("CWS_DOWN");
    out.cws = [A.cws, A.servos.engaged];
    nxi.controls({ elevator: 0.15 });
    nxi.advance(1.5);
    nxi.controls({ elevator: 0 });
    nxi.advance(0.3);
    const p = S.sensors.att.pitch;
    T.key("CWS_UP");
    nxi.advance(0.1);
    out.cwsRef = [S.refs.selectedPitch, p, A.servos.engaged];
    nxi.controls(null);
    // GA in the air.
    S.refs.selectedAltitude = S.sensors.air.alt + 1000;
    T.key("GA");
    out.ga = [A.apOn, A.lat, A.ver, A.armedSlots().slot1, A.disc && A.disc.kind];
    // GPS lost while in GPS NAV: ROL and the yellow flash.
    T.start("cruise-5500");
    T.press("AP");
    const sea = S.db.find("SEA")[0];
    if (sea && S.fms.directTo) {
      S.fms.directTo(sea);
      nxi.advance(1);
      T.press("AFCS_NAV");
      nxi.advance(20);
      out.gpsBefore = S.fms.guidance.active ? A.lat : null;
      S.fms.cancelDirectTo(); // the GPS course goes away
      nxi.advance(1);
      out.gpsAfter = [A.lat, A.latFlash && A.latFlash.kind, A.latFlash && A.latFlash.text];
    }
    return out;
  });
  check("failures", "AHRS fails: auto disconnect, FD off", r.ahrs.join() === "false,false,auto", r.ahrs.join());
  check("failures", "AP TRIM ARM acknowledges", r.ack === null, JSON.stringify(r.ack));
  check("failures", "CWS releases the servos", r.cws.join() === "true,false", r.cws.join());
  check("failures", "CWS release takes the new pitch", Math.abs(r.cwsRef[0] - r.cwsRef[1]) < 0.6 && r.cwsRef[2], r.cwsRef.map((x) => (typeof x === "number" ? f1(x) : x)).join());
  check("failures", "GA: AP off, GA/GA, ALTS armed", r.ga.join() === "false,GA,GA,ALTS,manual", r.ga.join());
  if (r.gpsBefore) check("failures", "GPS course lost: ROL, GPS flashing yellow", r.gpsBefore === "GPS" && r.gpsAfter.join() === "ROL,lost,GPS", `${r.gpsBefore} → ${r.gpsAfter.join(" ")}`);
};

// ---- ESP --------------------------------------------------------------------------------------------
tests.esp = async () => {
  const r = await ev(() => {
    T.start("cruise-5500");
    const S = T.S, A = T.A(), out = {};
    // Roll into a steep bank and hold it there with the stick: ESP pushes back, and after 10 s of
    // 20 the autopilot comes on in LVL.
    nxi.controls({ aileron: 0.5, power: 1 });
    T.fly(3, 0.25, (s) => s.bank > 50);
    nxi.controls({ aileron: 0.07, elevator: -0.08, power: 1 });
    nxi.advance(1);
    out.engaged = [A.esp.rollSide, f(A.esp.ail), S.ext.espRollIndicators && S.ext.espRollIndicators()];
    const run = T.fly(14, 0.5, (s) => s.ap);
    out.lvl = [A.apOn, A.lat, A.ver];
    nxi.controls(null);
    const lv = T.fly(20, 0.5);
    out.level = lv[lv.length - 1].bank;
    out.maxBankHeld = Math.max(...run.map((s) => s.bank));
    return out;
    function f(x) { return Math.round(x * 100) / 100; }
  });
  check("esp", "engages past 45° (indicator moves to 30)", r.engaged[0] === 1 && r.engaged[1] < 0 && r.engaged[2] && r.engaged[2].right === 30, JSON.stringify(r.engaged));
  check("esp", "10 s of 20 engaged: AP in LVL/LVL", r.lvl.join() === "true,LVL,LVL", r.lvl.join());
  check("esp", "LVL rolls the wings level", Math.abs(r.level) < 3, `${f1(r.level)}°`);
};

// ---- Power-up test --------------------------------------------------------------------------------
tests.pft = async () => {
  const r = await ev(() => {
    T.start("kbfi-cold");
    const S = T.S, A = T.A(), seq = [];
    S.sim.set("SBattery", 1);
    S.sim.set("SAvionics", 1);
    for (let i = 0; i < 80; i++) {
      nxi.advance(1);
      if (seq[seq.length - 1] !== A.pft) seq.push(A.pft);
    }
    return seq;
  });
  check("pft", "AFCS (red) → PFT → pass", r.join(",").includes("wait,run,pass"), r.join(" → "));
};

// ---- A scenario starts clean ------------------------------------------------------------------------
tests.scenario = async () => {
  const r = await ev(() => {
    const S = T.S, A = T.A(), out = {};
    nxi.scenario("afcs-ils14r-vectors"); // CDI on LOC1
    nxi.advance(1);
    T.press("AP");
    T.press("APR");
    S.ext.espEnabled = true;
    nxi.advance(1);
    out.before = [S.cdi.source, A.apOn, A.latArmed];
    nxi.scenario("cruise-5500");
    out.after = [S.cdi.source, A.fdOn, A.apOn, A.latArmed, A.disc, A.pft, A.armedSlots().slot1, A.armedSlots().slot2];
    nxi.advance(1);
    out.after1 = [A.fdOn, A.apOn, A.pft, A.mistrim, A.maxSpd];
    return out;
  });
  check("scenario", "a scenario on LOC1 with the AP and APR", r.before.join() === "NAV1,true,LOC", r.before.join());
  check("scenario", "the next scenario: CDI on GPS, FD and AP off, nothing armed", r.after.join() === "GPS,false,false,,,pass,,", r.after.join());
  check("scenario", "...and stays so (no PFT rerun on a warm start)", r.after1.join() === "false,false,pass,,false", r.after1.join());
};

// ---- The split AP TRIM switch, PTRM, AP DISC and MET ------------------------------------------------
tests.trim = async () => {
  const r = await ev(() => {
    T.start("cruise-5500");
    const S = T.S, A = T.A(), out = {};
    const trim = () => S.sim.get("Trim");
    let t0 = trim();
    T.key("TRIM_ARM_DOWN");
    nxi.advance(2.5);
    out.arm25 = [A.ptrmStuck, Math.abs(trim() - t0) < 1e-4];
    nxi.advance(1);
    out.arm35 = A.ptrmStuck;
    T.key("TRIM_NOSE_UP");
    t0 = trim();
    nxi.advance(2);
    out.stuckBoth = [A.metActive, Math.abs(trim() - t0) < 1e-4];
    T.key("TRIM_ARM_UP");
    nxi.advance(1);
    out.dirAlone = A.ptrmStuck; // the UP/DN half still held: still stuck
    T.key("TRIM_UPDN_OFF");
    nxi.advance(0.1);
    out.released = A.ptrmStuck;
    T.key("TRIM_ARM_DOWN");
    T.key("TRIM_NOSE_UP");
    t0 = trim();
    nxi.advance(2);
    out.met = trim() - t0; // + = nose up
    T.key("TRIM_NOSE_DN");
    t0 = trim();
    nxi.advance(2);
    out.metDn = trim() - t0;
    T.key("TRIM_ARM_UP");
    T.key("TRIM_UPDN_OFF");
    // AFM 4A preflight: AP DISC held stops MET.
    T.key("AP_DISC_DOWN");
    T.key("TRIM_ARM_DOWN");
    T.key("TRIM_NOSE_DN");
    t0 = trim();
    nxi.advance(2);
    out.discHeld = Math.abs(trim() - t0);
    T.key("AP_DISC_UP");
    T.key("TRIM_ARM_UP");
    T.key("TRIM_UPDN_OFF");
    nxi.advance(0.5);
    // The ARM half with the AP engaged: a manual disconnect; again: the tone silenced.
    T.press("AP");
    nxi.advance(0.5);
    T.key("TRIM_ARM_DOWN");
    out.armAp = [A.apOn, A.disc && A.disc.kind];
    T.key("TRIM_ARM_UP");
    return out;
  });
  check("trim", "ARM half alone 2.5 s: no PTRM, no trim", r.arm25.join() === "false,true", r.arm25.join());
  check("trim", "ARM half alone > 3 s: PTRM", r.arm35 === true);
  check("trim", "PTRM: no MET until both halves are let go", r.stuckBoth.join() === "false,true", r.stuckBoth.join());
  check("trim", "UP/DN half alone: still PTRM", r.dirAlone === true);
  check("trim", "both let go: PTRM clears", r.released === false);
  check("trim", "both halves: MET nose up, ~20-35 s end to end", r.met > 0.08 && r.met < 0.21, `${(r.met / 2 * 100).toFixed(1)} % of travel per s`);
  check("trim", "...and nose down", r.metDn < -0.08, r.metDn.toFixed(3));
  check("trim", "AP DISC held: MET does not run (AFM preflight)", r.discHeld < 1e-4, r.discHeld.toFixed(4));
  check("trim", "ARM with the AP engaged: manual disconnect", r.armAp.join() === "false,manual", r.armAp.join());
};

// ---- Go around: the missed approach and the CDI ---------------------------------------------------------
tests.goAround = async () => {
  const r = await ev(() => {
    T.start("kbfi-ils14r");
    const S = T.S, A = T.A(), out = {};
    window.nxiFms.approach("KBFI", "I14R", "VECTORS", true);
    nxi.advance(2);
    S.cdi.set("NAV1");
    nxi.advance(1);
    T.press("AP");
    nxi.advance(1);
    out.before = [S.fms.plan().approachLoaded, S.cdi.source, S.nav.rx[0].valid];
    T.key("GA");
    nxi.advance(0.5);
    out.after = [A.lat, A.ver, A.apOn, A.disc && A.disc.kind, S.fms.plan().missedActive, S.cdi.source];
    return out;
  });
  check("goAround", "ILS loaded, CDI on LOC1, AP on", !!r.before[0] && r.before[1] === "NAV1" && r.before[2], r.before.join());
  check("goAround", "GA: GA/GA, AP off (manual), missed approach active, CDI on GPS", r.after.join() === "GA,GA,false,manual,true,GPS", r.after.join());
};

// ---- VNAV: VPTH arm, acknowledgement, capture, ALTV, ALT -------------------------------------------------
async function vnavSetup(ackAt) {
  return ev((ackAt) => {
    T.start("cruise-5500");
    const S = T.S, A = T.A(), out = { log: [] };
    const said = [];
    const say0 = S.audio.say;
    S.audio.say = function (t) { said.push(t); return say0.apply(this, arguments); };
    const F = window.nxiFms;
    F.plan({ enroute: ["OLM", "UBG"] });
    F.direct("OLM");
    nxi.advance(1);
    F.fms.legs.find((l) => l.ident === "OLM").userAlt = 3000;
    F.fms.changed();
    nxi.advance(1);
    const v = () => S.fms.guidance.vnav;
    if (!v()) return { skip: "no VNV profile" };
    T.press("AP");
    nxi.advance(0.5);
    if (A.ver !== "ALT") T.press("AFCS_ALT");
    T.press("AFCS_NAV");
    S.refs.selectedAltitude = 2000;
    for (let i = 0; i < 400 && v() && v().todInSeconds > 420; i++) nxi.advance(2);
    // ALT holds the indicated altitude captured at engagement. The scenario's geometric
    // altitude differs from it with pressure and temperature.
    out.held = A.altRef;
    T.press("VNV");
    out.armed = [A.armedSlots().slot1, A.vnavAcked];
    for (let i = 0; i < 600 && v() && v().todInSeconds > 65; i++) nxi.advance(1);
    out.flash65 = A.vnavAckFlashing;
    nxi.advance(8);
    out.flash57 = [A.vnavAckFlashing, A.ann.verticalFlash, S.ext.navStatusText ? S.ext.navStatusText(0) : null, said.includes("Vertical track")];
    if (ackAt === "vnv") T.press("VNV");
    if (ackAt === "sel") S.refs.selectedAltitude = 1900;
    nxi.advance(0.5);
    out.acked = [A.vnavAcked, A.vnavAckFlashing, A.ver];
    S.audio.say = say0;
    const seen = [];
    for (let i = 0; i < 400; i++) {
      nxi.advance(1);
      const k = `${A.ver}:${A.armedSlots().slot1 || "-"}/${A.armedSlots().slot2 || "-"}`;
      if (seen[seen.length - 1] !== k) seen.push(k);
      if (A.ver === "ALT" && seen.length > 2) break;
      if (!ackAt && i > 90) break;
    }
    out.seq = seen;
    out.end = [A.ver, A.altRef, Math.round(S.sensors.air.alt)];
    return out;
  }, ackAt);
}
tests.vnav = async () => {
  const r = await vnavSetup("vnv");
  if (r.skip) return check("vnav", "VNV profile", null, r.skip);
  check("vnav", "VNV in ALT > 5 min out: VPTH armed, not acknowledged", r.armed.join() === "VPTH,false", r.armed.join());
  check("vnav", "no flash before the last minute", r.flash65 === false);
  check("vnav", "1 min before: VPTH flashes inverse white, TOD within 1 minute, \"Vertical track\"", r.flash57.join() === "true,ack,TOD within 1 minute,true", r.flash57.join());
  check("vnav", "VNV acknowledges: the flash stops", r.acked.join() === "true,false,ALT", r.acked.join());
  check("vnav", "ALT → VPTH (ALTV armed) → ALTV (ALT, VPTH armed) → ALT", r.seq.join(" ").includes("VPTH:ALTV/-") && r.seq.join(" ").includes("ALTV:ALT/VPTH") && r.end[0] === "ALT", r.seq.join(" "));
  check("vnav", "levels at the VNV target ±50 ft", Math.abs(r.end[2] - 3000) <= 50 && r.end[1] === 3000, r.end.join());
  const r2 = await vnavSetup("sel");
  if (!r2.skip) check("vnav", "turning ALT SEL acknowledges", r2.acked.join() === "true,false,ALT" && r2.seq.join(" ").includes("VPTH:ALTV/-"), `${r2.acked.join()} ${r2.seq.join(" ")}`);
  const r3 = await vnavSetup(null);
  if (!r3.skip) check("vnav", "not acknowledged: no descent, VPTH stays armed",
    r3.seq.every((k) => k.startsWith("ALT:") && k.includes("VPTH")) &&
    r3.end[1] === r3.held && Math.abs(r3.end[2] - r3.held) < 60,
    `${r3.seq.join(" ")} held=${r3.held} final=${r3.end.join()}`);
};

// ---- VNAV down a STAR: never under an at-or-above constraint, levels between descents ------------------
// The FMS auditor's flight (DEVYN2 via TUNNL into KPAE): VPTH once flew on through LUSRN's 10,100 ft
// AT-OR-ABOVE into the terrain; a VNV press 58 s before TOD once disarmed VPTH.
tests.vnavStar = async () => {
  const r = await ev(() => {
    T.start("cruise-5500");
    const S = T.S, A = T.A(), out = { viol: [], seq: [] };
    S.sim.place(47.99, -121.05, 11500, 270, 115, false, true);
    S.refs.selectedAltitude = 11500;
    nxi.advance(2);
    const F = window.nxiFms;
    F.plan({ dest: "KPAE" });
    F.arrival("KPAE", "DEVYN2", "TUNNL", "RW16R");
    F.direct("TUNNL");
    nxi.advance(1);
    for (const k of ["AP", "AFCS_NAV", "AFCS_ALT"]) { T.press(k); nxi.advance(0.3); }
    S.refs.selectedAltitude = 2000;
    T.press("VNV");
    nxi.advance(0.3);
    out.armed = A.armedSlots().slot1;
    const floors = {};
    for (const l of F.legs()) if (l.alt && /^AT$|AT_OR_ABOVE/.test(l.alt.kind)) floors[l.ident] = l.alt.ft;
    let pressed = false, lowest = 99999;
    for (let t = 0; t < 1800; t += 2) {
      nxi.advance(2);
      const v = S.fms.guidance.vnav;
      const act = F.legs().find((l) => l.active);
      // The pilot's VNV press inside the last minute: an acknowledgement, never a cancel.
      if (!pressed && v && v.todInSeconds !== null && v.todInSeconds <= 58 && A.ver === "ALT" && A.vpthArmed) {
        pressed = true;
        T.press("VNV");
        out.afterAck = [A.vpthArmed, A.vnavAcked, A.ver];
      }
      const alt = S.sensors.air.alt;
      if (act && floors[act.ident] !== undefined && alt < floors[act.ident] - 50) out.viol.push(`${act.ident} ${Math.round(alt)} < ${floors[act.ident]}`);
      const k = `${act ? act.ident : "-"}:${A.ver}`;
      if (out.seq[out.seq.length - 1] !== k) out.seq.push(k);
      lowest = Math.min(lowest, alt);
      if (S.sim.get("Crashed") > 0.5 || (act && /STILA|LIFTR/.test(act.ident))) break;
    }
    out.crashed = S.sim.get("Crashed") > 0.5;
    out.lowest = Math.round(lowest);
    out.end = [Math.round(S.sensors.air.alt), A.ver];
    return out;
  });
  check("vnavStar", "VNV arms VPTH at 11,500 ft", r.armed === "VPTH", r.armed);
  check("vnavStar", "VNV pressed 58 s before TOD acknowledges (VPTH stays armed)", !!r.afterAck && r.afterAck.join() === "true,true,ALT", JSON.stringify(r.afterAck));
  check("vnavStar", "never below an AT / AT-OR-ABOVE constraint before its waypoint", r.viol.length === 0, r.viol.slice(0, 3).join("; ") || `lowest ${r.lowest} ft`);
  check("vnavStar", "no terrain contact, descends down the STAR", !r.crashed && r.seq.some((k) => k.endsWith("VPTH")), `${r.seq.join(" ")} → ${r.end.join(" ")}`);
};

// ---- VS reference with NOSE UP / NOSE DN ----------------------------------------------------------------
tests.vsRef = async () => {
  const r = await ev(() => {
    T.start("cruise-5500");
    const S = T.S, A = T.A();
    S.refs.selectedAltitude = 9000;
    T.press("AP");
    T.press("VS");
    const v0 = S.refs.selectedVs;
    for (let i = 0; i < 8; i++) { T.press("NOSE_UP"); nxi.advance(0.25); }
    nxi.advance(0.5);
    return { v0, ref: S.refs.selectedVs, ver: A.ver, ann: A.ann.verticalRef };
  });
  check("vsRef", "VS: 8 × NOSE UP = +800 fpm on the reference", r.ver === "VS" && r.ref - r.v0 === 800, `${r.v0} → ${r.ref} (${r.ver})`);
  check("vsRef", "...and the status box shows it", r.ann === `↑${r.ref}FPM`, r.ann);
};

// ---- Mistrim: the pilot overpowers the pitch servo ------------------------------------------------------
tests.mistrim = async () => {
  const r = await ev(() => {
    const S = T.S, A = T.A(), out = {};
    const run = (elevator, fail) => {
      T.start("cruise-5500");
      S.ext.afcsFailures = fail ? { ptrm: true } : {};
      T.press("AP");
      nxi.advance(0.5);
      if (A.ver !== "ALT") T.press("AFCS_ALT");
      nxi.controls({ elevator }); // pushing: the servo holds nose up against it
      let t = 0;
      for (; t < 60 && !A.mistrim; t += 0.5) nxi.advance(0.5);
      const on = [A.mistrim, t, A.apOn];
      nxi.controls(null);
      S.ext.afcsFailures = {};
      for (t = 0; t < 60 && A.mistrim; t += 0.5) nxi.advance(0.5);
      return { on, off: [A.mistrim, t] };
    };
    // A hard push: autotrim runs nose up against it to the stop, then the servo holds the force.
    out.push = run(-1, false);
    // The trim servo failed (PTRM): no autotrim, so a moderate push is held by the servo alone.
    out.ptrm = run(-0.6, true);
    return out;
  });
  check("mistrim", "hard push against the AP: ↑ELE once the trim is at its stop", r.push.on[0] === "↑ELE" && r.push.on[1] >= 8, r.push.on.join(" at "));
  check("mistrim", "released: ↑ELE clears", r.push.off[0] === null, r.push.off.join(" after "));
  check("mistrim", "trim servo failed: a moderate push gives ↑ELE after ~10 s", r.ptrm.on[0] === "↑ELE" && r.ptrm.on[1] >= 8 && r.ptrm.on[1] <= 20, r.ptrm.on.join(" at "));
};

// ---- IAU failures ---------------------------------------------------------------------------------------
tests.iau = async () => {
  const r = await ev(() => {
    T.start("cruise-5500");
    const S = T.S, A = T.A(), out = {};
    T.press("AP");
    S.ext.afcsFailures = { iau2: true };
    nxi.advance(0.5);
    out.iau2 = [A.apOn, A.disc && A.disc.kind, A.fdOn, A.failures.afcs];
    T.press("AP");
    out.iau2Engage = A.apOn;
    T.key("AP_DISC");
    S.ext.afcsFailures = { iau1: true };
    nxi.advance(0.5);
    T.press("FD");
    out.iau1 = [A.fdOn, A.fdCommand];
    S.ext.afcsFailures = {};
    nxi.advance(0.5);
    return out;
  });
  check("iau", "IAU #2 fails: AP off (automatic), FD stays, red AFCS", r.iau2.join() === "false,auto,true,true", r.iau2.join());
  check("iau", "...and the AP will not engage", r.iau2Engage === false);
  check("iau", "IAU #1 fails: no flight director", r.iau1[0] === false && r.iau1[1] === null, JSON.stringify(r.iau1));
};

// ---- MAXSPD is drawn over the airspeed reference box -----------------------------------------------------
tests.maxspd = async () => {
  const r = await ev(async () => {
    T.start("cruise-5500");
    const S = T.S, A = T.A();
    T.press("AP");
    T.press("VS");
    S.refs.selectedVs = -1500;
    S.refs.selectedAltitude = 1000;
    nxi.controls({ power: 1 });
    for (let i = 0; i < 150 && !A.maxSpd; i++) nxi.advance(1);
    const on = A.maxSpd;
    if (S.time.sim % 1 >= 0.5) nxi.advance(1 - (S.time.sim % 1) + 0.05);
    const url = nxi.screenshot("PFD");
    const yellow = await new Promise((res) => {
      const im = new Image();
      im.onload = () => {
        const c = document.createElement("canvas");
        c.width = 1024;
        c.height = 768;
        const g = c.getContext("2d");
        g.drawImage(im, 0, 0);
        const d = g.getImageData(155, 85, 86, 30).data;
        let n = 0;
        for (let i = 0; i < d.length; i += 4) if (d[i] > 190 && d[i + 1] > 160 && d[i + 2] < 90) n++;
        res(n);
      };
      im.src = url;
    });
    nxi.controls(null);
    return { on, yellow, ias: S.sensors.air.ias };
  });
  check("maxspd", "VS dive at full power: overspeed protection", r.on === true, `IAS ${Math.round(r.ias)}`);
  check("maxspd", "MAXSPD drawn in yellow above the airspeed tape", r.yellow > 60, `${r.yellow} yellow px`);
};

// ---- ESP inhibits ---------------------------------------------------------------------------------------
tests.espInhibit = async () => {
  const r = await ev(() => {
    T.start("cruise-5500");
    const S = T.S, A = T.A(), out = {};
    out.idle = JSON.stringify(A.esp.indicators());
    T.press("AP");
    nxi.advance(0.2);
    out.ap = A.esp.indicators();
    T.press("AP");
    nxi.advance(0.2);
    S.ext.espEnabled = false;
    nxi.advance(0.2);
    out.off = [A.esp.indicators(), A.esp.available()];
    S.ext.espEnabled = true;
    nxi.advance(0.2);
    T.start("kbfi-runway");
    out.ground = A.esp.available();
    return out;
  });
  check("espInhibit", "AP off, above 200 ft: indicators at ±45°", r.idle === '{"left":45,"right":45}', r.idle);
  check("espInhibit", "AP engaged: no ESP, no indicators", r.ap === null);
  check("espInhibit", "ESP disabled (Aux): no ESP", r.off.join() === ",false", JSON.stringify(r.off));
  check("espInhibit", "on the ground: no ESP", r.ground === false);
};

// ---- AP engagement in TO and GA (PG 381, 384; Archer NXi PG: AP re-engagement after GA allowed) ----------
tests.toga = async () => {
  const r = await ev(() => {
    const A = T.A(), S = T.S, out = {};
    T.start("kbfi-runway");
    T.key("GA");
    out.to = [A.lat, A.ver, A.fdOn];
    T.press("AP");
    nxi.advance(0.5);
    out.toAp = [A.apOn, A.lat, A.ver, A.armedSlots().slot1];
    T.key("AP_DISC");
    T.key("AP_DISC");
    T.start("cruise-5500");
    S.refs.selectedAltitude = Math.round((S.sensors.air.alt + 1000) / 100) * 100;
    T.press("AP");
    T.key("GA");
    out.ga = [A.apOn, A.lat, A.ver];
    T.key("AP_DISC"); // silences the disconnect; the AP key a second later
    nxi.advance(1);
    T.press("AP");
    nxi.advance(0.5);
    out.gaAp = [A.apOn, A.lat, A.ver];
    return out;
  });
  check("toga", "GA on the ground: TO/TO", r.to.join() === "TO,TO,true", r.to.join());
  check("toga", "AP engaged in TO: ROL/PIT, ALTS armed", r.toAp.join() === "true,ROL,PIT,ALTS", r.toAp.join());
  check("toga", "GA in the air: AP off, GA/GA", r.ga.join() === "false,GA,GA", r.ga.join());
  check("toga", "AP re-engaged after GA keeps GA", r.gaAp.join() === "true,GA,GA", r.gaAp.join());
};

// ---- The avionic bus shed (ESSENTIAL BUS ON): servos and GIA 2 lost, FD on GIA 1 (PG 355, Table 7-6) ------
tests.essBus = async () => {
  const r = await ev(async () => {
    T.start("cruise-5500");
    const S = T.S, A = T.A(), out = {};
    const tones = [];
    const tone = S.audio.tone;
    S.audio.tone = function (k, d) { tones.push([k, d]); return tone.call(this, k, d); };
    // Red pixels in the status box's centre field, on the flash's "on" phase.
    const red = async () => {
      if (S.time.sim % 1 >= 0.5) nxi.advance(1 - (S.time.sim % 1) + 0.05);
      const url = nxi.screenshot("PFD");
      return await new Promise((res) => {
        const im = new Image();
        im.onload = () => {
          const c = document.createElement("canvas");
          c.width = 1024;
          c.height = 768;
          const g = c.getContext("2d");
          g.drawImage(im, 0, 0);
          const d = g.getImageData(395, 28, 75, 25).data;
          let n = 0;
          for (let i = 0; i < d.length; i += 4) if (d[i] > 190 && d[i + 1] < 70 && d[i + 2] < 70) n++;
          res(n);
        };
        im.src = url;
      });
    };
    T.press("AP");
    if (A.ver !== "ALT") T.press("AFCS_ALT");
    out.before = [A.apOn, A.fdOn, A.lat, A.ver];
    S.sim.set("SEssentialBus", 1);
    nxi.advance(0.5);
    out.shed = [S.power.on, S.power.avionics, A.apOn, A.disc && A.disc.kind, A.fdOn, A.lat, A.ver, A.pft];
    out.tone = tones.some(([k, d]) => k === "ap-disconnect" && d >= 60);
    out.fdBars = !!A.fdCommand;
    T.key("AP_DISC"); // acknowledges the disconnect
    nxi.advance(0.5);
    out.ack = [A.disc, A.fdOn];
    out.redAfcs = await red();
    out.inhibited = A.engageInhibited();
    out.met = A.metAvailable();
    out.servos = A.servos.engaged;
    S.sim.set("SEssentialBus", 0);
    for (let i = 0; i < 20 && A.pft !== "pass"; i++) nxi.advance(1);
    out.back = [A.pft, A.fdOn];
    out.redBack = await red();
    S.audio.tone = tone;
    return out;
  });
  check("essBus", "before: AP on, ROL/ALT", r.before.join() === "true,true,ROL,ALT", r.before.join());
  check("essBus", "ESS BUS ON: essential bus up, avionic bus shed; AP auto-disconnect; FD stays in ROL/ALT", r.shed.join() === "true,false,false,auto,true,ROL,ALT,off", r.shed.join());
  check("essBus", "the continuous disconnect tone", r.tone === true);
  check("essBus", "FD command bars still computed (GIA 1)", r.fdBars === true);
  check("essBus", "AP DISC acknowledges; FD stays", r.ack.join() === ",true", JSON.stringify(r.ack));
  check("essBus", "red AFCS in the status box", r.redAfcs > 40, `${r.redAfcs} red px`);
  check("essBus", "AP cannot engage, no MET, servos released", r.inhibited === true && r.met === false && r.servos === false);
  check("essBus", "ESS BUS OFF: the test runs again and passes, FD kept", r.back.join() === "pass,true", r.back.join());
  check("essBus", "...and the red AFCS clears", r.redBack < 5, `${r.redBack} red px`);
};

// ---- Pilot's guide conformance (pass 2): each key press and its annunciation, as PG 355-389 and
// 437-441 describe them. Pixels are read off the PFD capture where the look is the point.
await page.evaluate(() => {
  // Pixels in a box of the PFD capture that pass a colour test.
  T.px = (x, y, w, h, pred) => new Promise((res) => {
    const im = new Image();
    im.onload = () => {
      const c = document.createElement("canvas");
      c.width = 1024;
      c.height = 768;
      const g = c.getContext("2d");
      g.drawImage(im, 0, 0);
      const d = g.getImageData(x, y, w, h).data;
      let n = 0;
      for (let i = 0; i < d.length; i += 4) if (pred(d[i], d[i + 1], d[i + 2])) n++;
      res(n);
    };
    im.src = nxi.screenshot("PFD");
  });
  T.yellow = (r, g, b) => r > 190 && g > 160 && b < 90;
  T.cyan = (r, g, b) => r < 120 && g > 180 && b > 180;
});

// The manual disconnect's yellow AP is lit the moment the AP lets go, flashes at 1 Hz, and is gone
// after 5 s (PG 385); a mode change's flash also starts lit.
tests.flashTiming = async () => {
  const r = await ev(async () => {
    T.start("cruise-5500");
    const S = T.S, A = T.A(), out = {};
    T.press("AP");
    nxi.advance(1.3);
    T.press("AP"); // manual disconnect
    const centre = () => T.px(390, 30, 85, 22, T.yellow);
    nxi.advance(0.05);
    out.at0 = await centre();
    nxi.advance(0.5);
    out.at05 = await centre();
    nxi.advance(0.5);
    out.at1 = await centre();
    nxi.advance(4.1);
    out.at51 = [await centre(), A.disc];
    // VS climb into ALTS: the green ALTS box is lit at the transition.
    S.refs.selectedAltitude = 5800;
    T.press("AP");
    T.press("VS");
    S.refs.selectedVs = 700;
    for (let i = 0; i < 600 && A.ver !== "ALTS"; i++) nxi.advance(0.1);
    out.alts = [A.ver, A.verFlash && Math.abs(A.verFlash.since - S.time.sim) < 0.11, await T.px(500, 30, 70, 22, (r, g, b) => g > 180 && r < 120 && b < 120)];
    return out;
  });
  check("flashTiming", "manual disconnect: yellow AP lit at once", r.at0 > 30, `${r.at0} px`);
  check("flashTiming", "...dark half a second later, lit again at 1 s", r.at05 < 5 && r.at1 > 30, `${r.at05} / ${r.at1} px`);
  check("flashTiming", "...gone after 5 s", r.at51[0] < 5 && r.at51[1] === null, `${r.at51[0]} px`);
  check("flashTiming", "ALTS capture: the green box lit at the transition", r.alts[0] === "ALTS" && r.alts[1] && r.alts[2] > 600, r.alts.join());
};

// Reference ranges (Table 7-2): FLC 90-185 kt, VS -3000..+1500 fpm, PIT -15..+16 deg; the VS
// reference shown above the VSI in cyan (Fig 7-8).
tests.refRanges = async () => {
  const r = await ev(async () => {
    T.start("cruise-5500");
    const S = T.S, A = T.A(), out = {};
    S.refs.selectedAltitude = 9000;
    T.press("AP");
    T.press("FLC");
    for (let i = 0; i < 60; i++) T.press("NOSE_UP");
    const lo = S.refs.selectedIas;
    for (let i = 0; i < 120; i++) T.press("NOSE_DN");
    out.flc = [lo, S.refs.selectedIas];
    T.press("VS");
    for (let i = 0; i < 40; i++) T.press("NOSE_DN");
    const vlo = S.refs.selectedVs;
    for (let i = 0; i < 60; i++) T.press("NOSE_UP");
    out.vs = [vlo, S.refs.selectedVs];
    T.press("NOSE_DN");
    T.press("NOSE_DN");
    nxi.advance(0.1);
    out.vsBox = await T.px(812, 87, 58, 22, T.cyan);
    T.press("VS"); // back to PIT
    for (let i = 0; i < 60; i++) T.press("NOSE_UP");
    out.pit = [A.ver, S.refs.selectedPitch];
    nxi.advance(0.1);
    out.noBox = await T.px(812, 87, 58, 22, T.cyan);
    return out;
  });
  check("refRanges", "FLC reference 90..185 kt", r.flc.join() === "90,185", r.flc.join());
  check("refRanges", "VS reference -3000..+1500 fpm", r.vs.join() === "-3000,1500", r.vs.join());
  check("refRanges", "PIT reference up to +16°", r.pit[0] === "PIT" && r.pit[1] === 16, r.pit.join());
  check("refRanges", "VS reference shown above the VSI in VS, not in PIT", r.vsBox > 20 && r.noBox < 5, `${r.vsBox} / ${r.noBox} cyan px`);
};

// A loss flash (yellow) stops when a key of its axis is pressed (PG 360); without air data the
// air-data keys do nothing and ALTS is not armed.
tests.lossFlash = async () => {
  const r = await ev(() => {
    T.start("cruise-5500");
    const S = T.S, A = T.A(), out = {};
    S.refs.selectedAltitude = 9000; // away from the Selected Altitude: no ALTS capture
    T.press("AP");
    T.press("VS");
    nxi.advance(0.5);
    S.sensors.fail.adc = true;
    nxi.advance(1);
    out.lost = [A.apOn, A.disc && A.disc.kind, A.ver, A.verFlash && A.verFlash.kind, A.verFlash && A.verFlash.text, A.armedSlots().slot1];
    T.press("VS");
    out.afterKey = [A.ver, A.verFlash];
    T.press("AFCS_ALT");
    out.altDead = A.ver;
    S.sensors.fail.adc = false;
    nxi.advance(1);
    out.back = [A.ver, A.armedSlots().slot1];
    return out;
  });
  check("lossFlash", "ADC lost in VS: auto disconnect, PIT, VS flashing yellow, no ALTS", r.lost.join() === "false,auto,PIT,lost,VS,", r.lost.join());
  check("lossFlash", "VS key stops the flash (VS can't engage)", r.afterKey[0] === "PIT" && r.afterKey[1] === null, JSON.stringify(r.afterKey));
  check("lossFlash", "ALT key without air data: nothing", r.altDead === "PIT");
  check("lossFlash", "air data back: ALTS armed again in PIT", r.back.join() === "PIT,ALTS", r.back.join());
};

// A suspected AP malfunction (PG 388): AUTOPILOT breaker pulled: automatic disconnect, red AFCS, the
// AP key dead, FD kept; reset, the PFT runs again.
tests.apBreaker = async () => {
  const r = await ev(() => {
    T.start("cruise-5500");
    const S = T.S, A = T.A(), out = {};
    T.press("AP");
    S.ext.apBreakerPulled = true;
    nxi.advance(0.5);
    out.pulled = [A.apOn, A.disc && A.disc.kind, A.fdOn, A.pft];
    T.key("AP_DISC");
    T.press("AP");
    out.dead = A.apOn;
    S.ext.apBreakerPulled = false;
    const seq = [];
    for (let i = 0; i < 20; i++) { nxi.advance(1); if (seq[seq.length - 1] !== A.pft) seq.push(A.pft); }
    T.press("AP");
    out.back = [seq.join(","), A.apOn];
    return out;
  });
  check("apBreaker", "breaker pulled: auto disconnect, FD kept, AFCS failed", r.pulled.join() === "false,auto,true,off", r.pulled.join());
  check("apBreaker", "AP key dead without the servos", r.dead === false);
  check("apBreaker", "breaker reset: PFT again, AP engages", r.back[0].includes("run,pass") && r.back[1] === true, r.back.join(" "));
};

// Approach transitions: HDG for vectors keeps an armed LOC/GS; vectors-to-final with a GPS approach
// mode flying reverts to ROL (PG 379); NAV over VAPP goes back to VOR.
tests.aprTransitions = async () => {
  const r = await ev(() => {
    const S = T.S, A = T.A(), out = {};
    T.start("afcs-rnav17-kolm");
    T.press("AP");
    T.press("AFCS_ALT");
    T.press("APR");
    nxi.advance(0.5);
    out.gpsApr = [A.lat, A.apr, A.armedSlots().slot2];
    window.nxiFms.vtf();
    nxi.advance(0.3);
    out.vtf = [A.lat, A.latFlash && A.latFlash.kind, A.latFlash && A.latFlash.text, A.rollRef];
    // ILS on GPS: APR with the localizer tuned arms LOC and GS while GPS flies; HDG keeps them.
    T.start("afcs-vor-sea");
    T.press("AP");
    T.press("AFCS_ALT");
    T.press("AFCS_NAV");
    for (let i = 0; i < 400 && A.lat !== "VOR"; i++) nxi.advance(1);
    T.press("APR");
    out.vapp = A.lat;
    T.press("AFCS_NAV");
    out.vor = [A.lat, A.apr];
    T.start("afcs-ils14r-vectors");
    T.press("AP");
    T.press("AFCS_ALT");
    T.press("AFCS_HDG");
    T.press("APR");
    T.press("AFCS_HDG"); // HDG pressed again: ROL; LOC and GS stay armed
    out.ils = [A.lat, A.latArmed, A.armedSlots().slot2];
    return out;
  });
  check("aprTransitions", "GPS approach: APR arms GP", r.gpsApr.join() === "GPS,true,GP", r.gpsApr.join());
  check("aprTransitions", "VTF activated in GPS approach mode: ROL wings level, GPS flashing", r.vtf.join() === "ROL,lost,GPS,0", r.vtf.join());
  check("aprTransitions", "APR on a captured VOR: VAPP; NAV: back to VOR", r.vapp === "VAPP" && r.vor.join() === "VOR,false", `${r.vapp} ${r.vor.join()}`);
  check("aprTransitions", "LOC and GS armed stay armed through HDG / ROL", r.ils.join() === "ROL,LOC,GS", r.ils.join());
};

// NAV pressed 17 NM off the course: GPS armed, ROL (PG 369); a HDG intercept then crosses the ILS
// final, where the FMS switches the CDI to the localizer: the armed GPS becomes armed LOC, which
// captures and tracks (it used to stay GPS armed on a CDI it could never capture).
tests.gpsArmedToLoc = async () => {
  const r = await ev(() => {
    T.start("cruise-5500");
    const S = T.S, A = T.A(), out = {};
    const F = window.nxiFms;
    F.plan({ dest: "KOLM" });
    F.approach("KOLM", "I17", "OLM", false);
    nxi.advance(1);
    T.press("AP");
    T.press("AFCS_NAV");
    out.armed = [A.lat, A.latArmed, Math.round(Math.abs(S.fms.guidance.xtk))];
    S.refs.selectedHeading = 221;
    T.press("AFCS_HDG");
    for (let i = 0; i < 700 && A.lat !== "LOC"; i++) nxi.advance(2);
    out.cap = [A.lat, S.cdi.source, Math.round(S.time.sim)];
    nxi.advance(120);
    out.track = [A.lat, +Math.abs(S.nav.rx[0].deviation).toFixed(2)];
    return out;
  });
  check("gpsArmedToLoc", "NAV 17 NM off course: GPS armed, ROL", r.armed[0] === "ROL" && r.armed[1] === "GPS" && r.armed[2] >= 15, r.armed.join());
  check("gpsArmedToLoc", "HDG intercept across the ILS final: LOC captured on NAV1", r.cap[0] === "LOC" && r.cap[1] === "NAV1", r.cap.join());
  check("gpsArmedToLoc", "...and tracked (under 0.2 dot)", r.track[0] === "LOC" && r.track[1] < 0.2, r.track.join());
};

// ESP's angle of attack protection (PG 441): slowing at idle with the nose held up, the Pitch Limit
// Indicator comes into view, ESP pushes the nose down once the nose reaches it, and the AP does not
// engage (Level mode) into the stall warning.
tests.espAoa = async () => {
  const r = await ev(async () => {
    T.start("cruise-5500");
    const S = T.S, A = T.A(), out = { pliAt: null, aoaAt: null, lvlDuringWarn: false };
    const g = (k) => S.sim.get(k);
    for (let i = 0; i < 240; i++) {
      // About 4° nose up by hand, then pulled to 9° once the PLI shows.
      const e = Math.max(-0.6, Math.min(0.6, ((out.pliAt ? 9 : 4) - g("Pitch")) * 0.08));
      nxi.controls({ power: 0.05, elevator: e });
      nxi.advance(0.5);
      const st = A.esp.state();
      if (st.pli !== null && out.pliAt === null) {
        out.pliAt = { ias: Math.round(g("Ias")), above: +(st.pli - S.sensors.att.pitch).toFixed(1) };
      }
      if (st.aoa && out.aoaAt === null) out.aoaAt = { ias: Math.round(g("Ias")), ele: st.ele, warn: g("StallWarning") };
      if (A.apOn && g("StallWarning") > 0.5) out.lvlDuringWarn = true;
      if (out.aoaAt && A.apOn) break;
    }
    nxi.controls(null);
    return out;
  });
  check("espAoa", "Pitch Limit Indicator in view, within 4° above the nose", !!r.pliAt && r.pliAt.above <= 4.05 && r.pliAt.above > 0, JSON.stringify(r.pliAt));
  check("espAoa", "ESP pushes the nose down at the PLI", !!r.aoaAt && r.aoaAt.ele < 0, JSON.stringify(r.aoaAt));
  check("espAoa", "no AP engagement during the stall warning", r.lvlDuringWarn === false);
};

// ---- Status box captures --------------------------------------------------------------------------
tests.shots = async () => {
  if (!SHOTS) return;
  const steps = [
    ["cruise-5500", ["AP"], "rol-ap-pit-alts"],
    ["cruise-5500", ["AP", "AFCS_HDG", "AFCS_ALT"], "hdg-ap-alt"],
    ["cruise-5500", ["AP", "VS", "UP7", "SEL+1500"], "rol-ap-vs-up-alts"],
    ["cruise-5500", ["AP", "FLC", "SEL+2000"], "rol-ap-flc-alts"],
    ["cruise-5500", ["FD", "CWS_DOWN"], "fd-only"],
    ["cruise-5500", ["AP", "CWS_DOWN"], "cws"],
    ["cruise-5500", ["AP", "DISC"], "ap-disc-manual"],
    ["cruise-5500", ["AP", "AHRSFAIL"], "ap-disc-auto"],
    ["cruise-5500", ["AP", "SEL+1000", "GA"], "ga-ga-alts"],
    ["kbfi-runway", ["GA"], "to-to"],
    ["afcs-ils14r-vectors", ["AP", "AFCS_ALT", "SYNC", "AFCS_HDG", "APR"], "loc-armed-hdg-alt-gs"],
    ["afcs-vor-sea", ["AP", "AFCS_ALT", "SYNC", "AFCS_HDG", "AFCS_NAV"], "vor-armed-hdg"],
    ["cruise-5500", ["FD", "TRIM_ARM_DOWN", "WAIT4"], "ptrm-esp-indicators"],
    ["cruise-5500", ["AP", "VS", "VS-1500", "SEL1000", "POWER", "WAIT60"], "vs-maxspd"],
  ];
  for (const [scen, keys, name] of steps) {
    await ev(({ scen, keys }) => {
      T.key("CWS_UP"); // the last capture's CWS, still held
      T.key("TRIM_ARM_UP");
      nxi.controls(null);
      T.start(scen);
      const S = T.S;
      for (const k of keys) {
        if (k === "UP7") for (let i = 0; i < 7; i++) T.press("NOSE_UP");
        else if (k.startsWith("SEL+")) S.refs.selectedAltitude = Math.round((S.sensors.air.alt + Number(k.slice(4))) / 100) * 100;
        else if (k === "SYNC") S.refs.syncHeading(S.sensors.att.heading);
        else if (k === "DISC") T.key("AP_DISC");
        else if (k === "AHRSFAIL") { S.sensors.fail.ahrs = true; nxi.advance(0.3); S.sensors.fail.ahrs = false; }
        else if (["GA", "CWS_DOWN", "TRIM_ARM_DOWN"].includes(k)) T.key(k);
        else if (k.startsWith("WAIT")) nxi.advance(Number(k.slice(4)));
        else if (k === "VS-1500") S.refs.selectedVs = -1500;
        else if (k === "SEL1000") S.refs.selectedAltitude = 1000;
        else if (k === "POWER") nxi.controls({ power: 1 });
        else T.press(k);
        nxi.advance(0.4);
      }
      // Land on the flash's "on" phase.
      if (S.time.sim % 1 >= 0.5) nxi.advance(1 - (S.time.sim % 1) + 0.05);
    }, { scen, keys });
    await shot(name);
  }
};

for (const [name, fn] of Object.entries(tests)) {
  if (ONLY.size && !ONLY.has(name)) continue;
  const t0 = Date.now();
  try {
    await fn();
  } catch (e) {
    check(name, "ran", false, e.message.split("\n")[0]);
  }
  process.stderr.write(`${name}: ${((Date.now() - t0) / 1000).toFixed(1)} s\n`);
}
const shim = await ev(() => window.T.S.ext.__afcsNavShim);
await browser.close();

let failed = 0;
const skipped = results.filter((r) => r.ok === null).length;
for (const r of results) {
  if (r.ok === false) failed++;
  console.log(`${r.ok === null ? "SKIP" : r.ok ? "PASS" : "FAIL"}  ${r.test.padEnd(11)} ${r.name}${r.detail !== undefined ? `  (${r.detail})` : ""}`);
}
if (shim) console.log("note: the NAV receivers were run by the test (no module runs them yet)");
if (pageErrors.length) console.log("page errors:\n  " + [...new Set(pageErrors)].slice(0, 5).join("\n  "));
console.log(`${results.length - failed - skipped}/${results.length - skipped} passed${skipped ? `, ${skipped} skipped` : ""}`);
process.exit(failed ? 1 : 0);
