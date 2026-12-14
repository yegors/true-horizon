// The PFD procedures of the pilot's guide, Section 2 (Flight Instruments), driven through the bezel
// the way a pilot does them: softkeys, the FMS knob, ENT, CLR, the ALT and CRS knobs. Each check
// names the guide page it holds the simulator to.
//
//   node sim-nxi/tests/proc-pfd.mjs http://127.0.0.1:8001/g1000nxi-sim/
import { launch } from "../tools/browser.mjs";

const base = process.argv[2] ?? "http://127.0.0.1:8001/g1000nxi-sim/";
const browser = await launch();
const page = await browser.newPage({ viewport: { width: 1800, height: 760 } });
const errors = [];
page.on("pageerror", (e) => errors.push(e.stack ?? String(e)));
await page.goto(base + (base.includes("?") ? "&" : "?") + "utc=2026-12-10T20:00:00Z");
await page.waitForFunction(() => window.nxi, null, { timeout: 30000 });

const checks = await page.evaluate(() => {
  const nxi = window.nxi, app = nxi.app, r = app.sys.refs, set = app.sys.settings;
  const out = [];
  const check = (name, ok, detail = "") => out.push({ name, ok: !!ok, detail: String(detail) });
  const press = (k) => nxi.press("PFD", k);
  const turn = (k, n) => nxi.turn("PFD", k, n);
  const sk = (l) => nxi.softkey("PFD", l);
  const win = () => app.pfd.window?.id ?? null;
  const fresh = () => {
    nxi.manualClock(true);
    nxi.scenario("cruise-5500");
    nxi.advance(3);
    app.pfd.closeWindow();
    app.pfd.softkeys.home();
    // A scenario keeps the timer and the references: start each procedure from rest.
    Object.assign(r, { timerRunning: false, timerStopped: false, timerSeconds: 0, timerStart: 0, timerDown: false });
  };

  // ---- References window: the timer (PG p50).
  fresh();
  sk("Tmr/Ref");
  check("p50 Tmr/Ref opens the References window", win() === "tmr", win());
  const t0 = r.timerSeconds;
  turn("FMS_INNER", 1);
  check("p50 the first small-knob click only starts the edit", r.timerSeconds === t0, r.timerSeconds);
  // 00:00:00 -> 00:05:00: the large knob to the minutes digit, the small knob spells it.
  turn("FMS_OUTER", 3);
  turn("FMS_INNER", 5);
  press("ENT");
  check("p50 ENT accepts the edited time", r.timerSeconds === 300, r.timerSeconds);
  // The cursor is on Up/Dn: the small knob opens the list, Dn, ENT selects and moves to Start?.
  turn("FMS_INNER", 1);
  turn("FMS_INNER", 1);
  press("ENT");
  check("p50 Up/Dn list does not start the timer", !r.timerRunning);
  press("ENT");
  check("p50 Start? starts the timer counting down", r.timerRunning && r.timerDown, `${r.timerRunning} ${r.timerDown}`);
  nxi.advance(10);
  check("p50 the timer counts down", r.timerSeconds < 300 && r.timerSeconds > 280, r.timerSeconds);
  press("ENT");
  check("p50 Stop? stops it", !r.timerRunning && r.timerStopped);
  press("ENT");
  check("p50 Reset? returns to the time set", r.timerSeconds === 300 && !r.timerStopped, r.timerSeconds);
  press("FMS_PUSH");
  check("FMS push closes the References window", win() === null, win());

  // A count-up timer that never ran offers Start?, not Reset?.
  fresh();
  sk("Tmr/Ref");
  turn("FMS_OUTER", 2);
  press("ENT");
  check("p50 a fresh timer's button starts it", r.timerRunning);
  press("CLR");
  check("CLR with nothing to cancel closes the window", win() === null, win());

  // ---- Vspeed bugs (PG p49).
  fresh();
  sk("Tmr/Ref");
  turn("FMS_OUTER", 3); // GLIDE speed
  const g0 = r.vspeeds[0].kt;
  turn("FMS_INNER", 2);
  check("p49 the small knob steps a Vspeed by 1 kt", r.vspeeds[0].kt === g0 + 2, r.vspeeds[0].kt);
  turn("FMS_OUTER", 1);
  turn("FMS_INNER", 1);
  check("p49 On/Off clockwise turns the bug on", r.vspeeds[0].on);
  turn("FMS_INNER", 1);
  check("p49 a second clockwise click leaves it on", r.vspeeds[0].on);
  turn("FMS_INNER", -1);
  check("p49 anticlockwise turns it off", !r.vspeeds[0].on);
  // The large knob stops at the ends: far past the last field and back lands on the timer again.
  turn("FMS_OUTER", 50);
  turn("FMS_OUTER", -50);
  turn("FMS_INNER", 1);
  turn("FMS_INNER", 1);
  press("ENT");
  check("the large knob stops at the first field", r.timerSeconds === 36000, r.timerSeconds);
  // Group: MENU > All References On.
  app.pfd.closeWindow();
  sk("Tmr/Ref");
  press("MENU");
  press("ENT");
  check("p49 MENU > All References On", r.vspeeds.every((v) => v.on));
  press("MENU");
  turn("FMS_INNER", 2);
  press("ENT");
  check("p49 MENU > Restore Defaults", r.vspeeds.every((v) => v.kt === v.factory && !v.on), r.vspeeds.map((v) => v.kt + (v.on ? "*" : "")).join(" "));

  // ---- Minimums (PG p72).
  fresh();
  sk("Tmr/Ref");
  turn("FMS_OUTER", 11);
  turn("FMS_INNER", -3);
  check("p72 MINS stops at OFF", r.minimumsSource === "OFF", r.minimumsSource);
  turn("FMS_INNER", 5);
  check("p72 MINS stops at TEMP COMP", r.minimumsSource === "TEMP COMP", r.minimumsSource);
  turn("FMS_INNER", -1);
  press("ENT");
  turn("FMS_INNER", 120);
  check("p72 the minimums altitude steps 10 ft", r.minimumsFt === 1200, r.minimumsFt);
  app.pfd.closeWindow();
  nxi.advance(0.5);
  check("p71 BARO MIN box shown within 2500 ft", app.pfd.status.minimums?.label === "BARO", JSON.stringify(app.pfd.status.minimums));

  // ---- Selected altitude (PG p51): feet, metric, and the minimums detent.
  fresh();
  r.selectedAltitude = 5500;
  turn("ALT_OUTER", 1);
  check("p51 ALT large knob: 1000 ft", r.selectedAltitude === 6500, r.selectedAltitude);
  turn("ALT_INNER", -1);
  check("p51 ALT small knob: 100 ft", r.selectedAltitude === 6400, r.selectedAltitude);
  sk("PFD Opt");
  sk("ALT Units");
  sk("Meters");
  check("p52 ALT Units > Meters", r.altUnitsMeters);
  turn("ALT_INNER", 1);
  const m1 = r.selectedAltitude * 0.3048;
  check("p51 metric small knob lands on 50 m", Math.abs(m1 - Math.round(m1 / 50) * 50) < 0.5, m1.toFixed(1));
  turn("ALT_OUTER", 1);
  const m2 = r.selectedAltitude * 0.3048;
  check("p51 metric large knob: 500 m", Math.abs(m2 - m1 - 500) < 0.5, (m2 - m1).toFixed(1));
  r.altUnitsMeters = false;
  r.minimumsSource = "BARO";
  r.minimumsFt = 1250;
  r.selectedAltitude = 1300;
  nxi.advance(0.5);
  turn("ALT_INNER", -1);
  check("p51 the ALT knob stops on the MDA", r.selectedAltitude === 1250, r.selectedAltitude);
  turn("ALT_INNER", -1);
  check("p51 and goes on past it", r.selectedAltitude === 1200, r.selectedAltitude);

  // ---- Baro (PG p52-53).
  fresh();
  sk("PFD Opt");
  sk("STD Baro");
  check("p52 STD Baro", app.sys.sensors.baroStd === true, app.sys.sensors.baroStd);
  sk("PFD Opt");
  sk("ALT Units");
  sk("HPA");
  check("p53 ALT Units > HPA", r.baroUnits === "HPA", r.baroUnits);

  // ---- Bearing pointers, DME, wind (PG p60, p68).
  fresh();
  sk("PFD Opt");
  sk("Bearing 1");
  check("p60 Bearing 1 first press: NAV1", r.bearing[0] === "NAV1", r.bearing[0]);
  sk("Bearing 1");
  sk("Bearing 1");
  sk("Bearing 1");
  check("p60 Bearing 1 cycles back to off", r.bearing[0] === "OFF", r.bearing[0]);
  sk("DME");
  check("p60 DME window", r.dmeWindow);
  sk("Wind");
  sk("Option 2");
  check("p68 Wind Option 2", r.windMode !== "OFF", r.windMode);

  // ---- CDI source cycling and OBS (PG p61, p65).
  fresh();
  const src = () => JSON.stringify(app.sys.cdi.source ?? app.sys.cdi);
  const s0 = JSON.stringify(src());
  sk("CDI");
  nxi.advance(0.5);
  check("p61 CDI changes the navigation source", JSON.stringify(src()) !== s0, `${s0} -> ${JSON.stringify(src())}`);

  // ---- Navigation angle true (PG p58).
  fresh();
  set.sys.units.navAngle = "TRUE";
  nxi.advance(0.5);
  const tr = app.pfd.toDisplayAngle()(100), mv = app.sys.sensors.gps.magVar;
  nxi.screenshot("PFD");
  check("p58 TRUE: magnetic angles shown true (+ variation)", Math.abs(((tr - 100 - mv + 540) % 360) - 180) < 0.01, `${tr} var ${mv}`);
  set.sys.units.navAngle = "MAGNETIC";

  // ---- Unusual attitude declutter (PG p87-88).
  fresh();
  sk("PFD Opt");
  app.pfd.status.unusual = true;
  app.pfd.softkeys.home();
  const disabled = [1, 2, 3, 4, 9, 10].every((i) => app.pfd.unusualDisabled(i));
  check("p87 declutter disables Map/HSI, TFC Map, PFD Opt, OBS, Tmr/Ref, Nearest", disabled);
  check("p87 CDI stays available", !app.pfd.unusualDisabled(5));
  return out;
});

let failed = 0;
for (const c of checks) {
  if (!c.ok) failed++;
  console.log(`${c.ok ? "ok  " : "FAIL"} ${c.name}${c.ok || !c.detail ? "" : ` (${c.detail})`}`);
}
for (const e of errors) console.log("PAGE ERROR " + e);
await browser.close();
if (failed || errors.length) {
  console.log(`${failed} of ${checks.length} checks failed${errors.length ? `, ${errors.length} page errors` : ""}`);
  process.exit(1);
}
console.log(`All ${checks.length} PFD procedure checks passed.`);
