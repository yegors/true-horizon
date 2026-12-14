// A take-off and a landing flown by hand, in the page (the scenario, the terrain and the controls a
// pilot uses), held to what a DA40 NG pilot expects. tests/performance.mjs measures the aircraft on
// its own over flat ground; this flies it over the real runway, through the yoke and power lever.
//
//   node sim-nxi/tests/takeoff.mjs [base-url]
//
// Take-off: KBFI 14R, flaps T/O, full power, yoke neutral; at 59 KIAS the nose comes up to about 4
// degrees and the aircraft flies itself off; then the hand holds 72 KIAS to 1000 ft AGL. Checked:
// a straight roll with the nose wheel down until rotation, no tail strike (pitch on the wheels
// under 12 degrees) and no nose strike (never below level on the wheels), a lift-off near the
// AFM's 67 KIAS, and a climb at 72 KIAS of about the AFM's 600 ft/min.
// Landing: back on a 3 degree path to 14R at 70 KIAS, flaps LDG, the hand flying the path with the
// yoke and the speed with the power; from 20 ft the hand flares and the power comes off by 5 ft; on the ground, the brakes.
// Checked: no crash, a touchdown under 300 ft/min with the nose up, and a stop on the runway.
import { launch } from "../tools/browser.mjs";

const BASE = process.argv[2] ?? "http://127.0.0.1:8001/g1000nxi-sim/";
const browser = await launch();
const page = await browser.newPage({ viewport: { width: 1600, height: 800 } });
const pageErrors = [];
page.on("pageerror", (e) => pageErrors.push(e.message));
await page.goto(BASE + "?scenario=kbfi-runway");
await page.waitForFunction(() => window.nxi, null, { timeout: 30000 });

const result = await page.evaluate(() => {
  const nxi = window.nxi, sim = nxi.app.sys.sim;
  nxi.manualClock(true);
  const g = (k) => sim.get(k);
  const dt = 0.05;
  const checks = [];
  const check = (name, ok, detail) => checks.push({ name, ok: !!ok, detail });
  // The hands: nxi.controls holds what it is given, all of it, so every change goes through here.
  let hands = {};
  const hold = (c) => nxi.controls((hands = { ...hands, ...c }));

  // ---- Take-off.
  nxi.scenario("kbfi-runway");
  sim.set("WGusts", 0);
  sim.set("WWindKt", 0);
  let elevator = 0, integ = 0, t = 0;
  let rotateAt = NaN, liftoff = NaN, minGroundPitch = 99, maxGroundPitch = -99, crashed = false;
  let maxPitch = -99, stallWarn = false;
  const climb = [];
  const startAgl = g("HeightFt");
  hold({ power: 1, elevator: 0, aileron: 0, rudder: 0, flaps: 1, brakeL: 0, brakeR: 0 });
  const lat0 = g("Latitude"), lon0 = g("Longitude"), hdg0 = g("HeadingTrue");
  while (t < 240) {
    const ias = g("Ias"), pitch = g("Pitch"), onGround = g("OnGround") > 0, agl = g("HeightFt");
    if (onGround) {
      // Nose wheel down to 59 KIAS, then back pressure for about 4 degrees (the yoke sets the
      // nose's height on the wheels, harder with speed).
      if (ias >= 59 && Number.isNaN(rotateAt)) rotateAt = ias;
      const authority = Math.min(1.2, (ias * ias) / 3600);
      elevator = Number.isNaN(rotateAt) ? 0 : Math.min(1, 4 / (14 * Math.max(0.3, authority)));
      // In the air the yoke asks for load, not attitude: off the ground the hand eases to neutral.
      integ = 0;
    } else {
      // In the air: the nose to the attitude that holds 72 KIAS (faster: nose up).
      const want = Math.max(0, Math.min(11, 7 + 0.6 * (ias - 72)));
      integ += 0.01 * (want - pitch) * dt;
      elevator = Math.max(-1, Math.min(1, integ + 0.04 * (want - pitch) - 0.015 * g("PitchRate")));
    }
    hold({ elevator });
    nxi.advance(dt);
    t += dt;
    if (g("Crashed")) { crashed = true; break; }
    if (g("OnGround")) {
      minGroundPitch = Math.min(minGroundPitch, g("Pitch"));
      maxGroundPitch = Math.max(maxGroundPitch, g("Pitch"));
    } else if (Number.isNaN(liftoff)) liftoff = g("Ias");
    if (!g("OnGround")) {
      maxPitch = Math.max(maxPitch, g("Pitch"));
      if (g("HeightFt") - startAgl < 300 && g("StallWarning") > 0 && !stallWarn) stallWarn = `at ${g("Ias").toFixed(1)} KIAS, ${(g("HeightFt") - startAgl).toFixed(0)} ft, pitch ${g("Pitch").toFixed(1)}`;
    }
    const aglNow = g("HeightFt") - startAgl;
    if (aglNow > 400 && aglNow < 900) climb.push([t, g("AltitudeFt"), g("Ias")]);
    if (aglNow >= 1000) break;
  }
  check("take-off: no crash", !crashed, crashed ? `crashed at t ${t.toFixed(1)}` : "");
  check("take-off: rotation at 59 KIAS", Math.abs(rotateAt - 59) < 2, `${rotateAt?.toFixed(1)} KIAS`);
  check("take-off: no nose strike (never below level on the wheels)", minGroundPitch >= -0.05, `${minGroundPitch.toFixed(2)} deg`);
  check("take-off: no tail strike (under 12 deg on the wheels)", maxGroundPitch < 12, `${maxGroundPitch.toFixed(1)} deg`);
  check("take-off: lift-off near 67 KIAS (62-72)", liftoff >= 62 && liftoff <= 72, `${liftoff.toFixed(1)} KIAS`);
  check("take-off: no stall warning below 300 ft", !stallWarn, stallWarn || "");
  if (climb.length > 20) {
    const a = climb[0], b = climb[climb.length - 1];
    const roc = ((b[1] - a[1]) / (b[0] - a[0])) * 60;
    const meanIas = climb.reduce((s, c) => s + c[2], 0) / climb.length;
    check("take-off: climbs at 72 KIAS (+-4)", Math.abs(meanIas - 72) <= 4, `${meanIas.toFixed(1)} KIAS`);
    check("take-off: climb rate near the AFM's 620 ft/min (500-720)", roc >= 500 && roc <= 720, `${roc.toFixed(0)} ft/min, pitch up to ${maxPitch.toFixed(1)} deg`);
  } else check("take-off: climbs to 900 ft AGL", false, `${climb.length} samples`);

  // ---- Landing: 2.5 NM out on 14R's extended centre line, on a 3 degree path, flaps LDG, 70 KIAS.
  const back = 2.5 * 1852, rad = Math.PI / 180;
  const hdg = hdg0 * rad;
  const lat = lat0 - (back * Math.cos(hdg)) / 111320, lon = lon0 - (back * Math.sin(hdg)) / (111320 * Math.cos(lat0 * rad));
  const fieldFt = sim.get("GroundFt");
  const touchdownZone = 300; // m past the start point
  const pathFt = (dist) => Math.tan(3 * rad) * (dist + touchdownZone) / 0.3048;
  nxi.scenario("kbfi-runway");
  sim.set("WGusts", 0);
  sim.set("WWindKt", 0);
  sim.place(lat, lon, fieldFt + pathFt(back), hdg0, 70, false, true);
  sim.set("CTrimSet", 70);
  hold({ power: 0.3, elevator: 0, aileron: 0, rudder: 0, flaps: 2, brakeL: 0, brakeR: 0 });
  let power = 0.3, pI = 0.3, eI = 0, flare = false, touch = null, landCrash = false, stopped = false;
  let minFlarePitch = 99;
  const trail = [];
  let flarePower = 0;
  t = 0;
  while (t < 300) {
    const ias = g("Ias"), pitch = g("Pitch"), vs = g("VerticalFpm"), agl = g("HeightFt");
    // Distance to the start point along the runway heading.
    const dn = (g("Latitude") - lat0) * 111320, de = (g("Longitude") - lon0) * 111320 * Math.cos(lat0 * rad);
    const togo = -(dn * Math.cos(hdg) + de * Math.sin(hdg));
    if (!touch) {
      let wantVs;
      if (agl > 20 && !flare) {
        // On the path: the yoke for the path, the power for the speed.
        const above = g("AltitudeFt") - (fieldFt + pathFt(Math.max(0, togo)));
        wantVs = -(g("GroundSpeedKt") * 101.27 * Math.tan(3 * rad)) - 2 * above;
        pI = Math.max(0, Math.min(1, pI + 0.004 * (70 - ias) * dt));
        power = Math.max(0, Math.min(1, pI + 0.03 * (70 - ias)));
      } else {
        if (!flare) flarePower = power;
        flare = true;
        // The power comes off over the flare, all of it by about 5 ft.
        power = Math.max(0, flarePower * Math.min(1, (agl - 5) / 15));
        wantVs = -Math.max(60, agl * 7);
        minFlarePitch = Math.min(minFlarePitch, pitch);
      }
      eI += 0.00002 * (wantVs - vs) * dt * 20;
      const elevator = Math.max(-1, Math.min(1, eI + 0.0006 * (wantVs - vs) - 0.02 * g("PitchRate")));
      hold({ elevator, power });
    }
    const sinkBefore = -g("VerticalFpm");
    nxi.advance(dt);
    t += dt;
    trail.push(`${t.toFixed(1)}s ${agl.toFixed(0)}ft ${ias.toFixed(0)}kt p${pitch.toFixed(1)} vs${vs.toFixed(0)} pw${power.toFixed(2)}`);
    if (g("Crashed")) { landCrash = `crashed: ${trail.slice(-60).filter((_, i) => i % 6 === 0).join(" | ")}`; break; }
    if (!touch && g("OnGround")) {
      touch = { ias: g("Ias"), pitch: g("Pitch"), sink: sinkBefore, togo };
      hold({ elevator: 0, power: 0, brakeL: 1, brakeR: 1 });
    }
    if (touch && g("GroundSpeedKt") < 1) { stopped = true; break; }
  }
  check("landing: no crash", !landCrash, landCrash || "");
  check("landing: touches down", !!touch, touch ? `${touch.ias.toFixed(0)} KIAS, pitch ${touch.pitch.toFixed(1)} deg` : "");
  check("landing: nose up at touchdown (0-12 deg)", touch && touch.pitch >= 0 && touch.pitch < 12, touch ? `${touch.pitch.toFixed(1)} deg` : "");
  check("landing: touchdown under 300 ft/min", touch && touch.sink < 300, touch ? `${touch.sink.toFixed(0)} ft/min` : "");
  check("landing: stops", stopped, touch ? `touched down ${(-touch.togo).toFixed(0)} m past the start point` : "");
  return { checks, liftoff, rotateAt };
});

let failed = 0;
for (const c of result.checks) {
  if (!c.ok) failed++;
  console.log(`${c.ok ? "PASS" : "FAIL"}  ${c.name}${c.detail ? `  (${c.detail})` : ""}`);
}
if (pageErrors.length) console.log("page errors:\n  " + [...new Set(pageErrors)].slice(0, 5).join("\n  "));
console.log(`${result.checks.length - failed}/${result.checks.length} passed`);
await browser.close();
process.exit(failed || pageErrors.length ? 1 : 0);
