// Trip Planning (PG p239-242) and dead reckoning (PG p243-244), driven through the bezel where the
// guide's procedure does it: the FPL/LEG fields with the knobs, WPTs mode with Set WPT to Present
// Position, Manual entry with ENT moving on; DR only en route, its CDI for 20 minutes.
//
//   node sim-nxi/tests/proc-trip.mjs http://127.0.0.1:8001/g1000nxi-sim/
import { launch } from "../tools/browser.mjs";

const base = process.argv[2] ?? "http://127.0.0.1:8001/g1000nxi-sim/";
const browser = await launch();
const page = await browser.newPage({ viewport: { width: 1800, height: 760 } });
const errors = [];
page.on("pageerror", (e) => errors.push(e.stack ?? String(e)));
await page.goto(base + "?scenario=cruise-5500&utc=2026-12-10T20:00:00Z");
await page.waitForFunction(() => window.nxi && window.nxi.state, null, { timeout: 60000 });
await page.evaluate(() => { nxi.manualClock(true); nxi.advance(3); });
const failures = [];
const check = (name, ok, got) => { console.log(`${ok ? "ok  " : "FAIL"} ${name}${ok ? "" : ` (got ${JSON.stringify(got)})`}`); if (!ok) failures.push(name); };
const ev = (f, a) => page.evaluate(f, a);

const trip = () => ev(() => { const p = nxi.app.mfd.current; const st = p.stats(); return { fpl: p.fpl, leg: p.leg, mode: p.mode, auto: p.auto, cur: p.cursor.current()?.id ?? null, ends: st.sel.ends, dtk: st.dtk === null ? null : Math.round(st.dtk), dist: st.dist, from: p.from?.id ?? p.from?.ident ?? null, to: p.to ? (p.to.ident ?? p.to.id) : null, tat: p.manual.tat }; });

await ev(() => { nxiFms.plan({ origin: "KBFI", enroute: ["OLM"], dest: "KOLM" }); nxi.advance(2); nxi.app.mfd.show(nxi.app.mfd.find("Aux", "Trip Planning")); nxi.advance(0.5); });
let t = await trip();
check("FPL 00 REM shows the plan's first and last waypoints", t.fpl === 0 && t.leg === null && t.ends?.[0] === "KBFI" && t.ends?.[1] === "KOLM", t);
check("REM: DTK dashed", t.dtk === null, t);
await ev(() => { nxi.press("MFD", "FMS_PUSH"); nxi.turn("MFD", "FMS_OUTER", 1); nxi.turn("MFD", "FMS_INNER", 1); nxi.advance(0.2); });
t = await trip();
check("small knob on LEG selects leg 01 with its ends and DTK", t.leg === 1 && t.ends?.[0] === "KBFI" && t.ends?.[1] === "OLM" && t.dtk !== null, t);
await ev(() => { nxi.softkey("MFD", "WPTs"); nxi.advance(0.2); });
t = await trip();
check("WPTs puts the cursor on the first waypoint", t.mode === "WPT" && t.cur === "from", t);
await ev(() => { nxi.press("MFD", "MENU"); nxiFms.menuPick("Set WPT to Present Position"); nxi.advance(0.2); });
t = await trip();
check("Set WPT to Present Position fills the first field, cursor to the second", t.from === "P.POS" && t.cur === "to", t);
await ev(() => { nxi.softkey("MFD", "FPL"); nxi.softkey("MFD", "Manual"); nxi.advance(0.2); });
await ev(() => { nxi.turn("MFD", "FMS_OUTER", 2); nxi.advance(0.1); });
t = await trip();
check("Manual: the large knob reaches Departure Time", !t.auto && t.cur === "dep", t);
await ev(() => { nxi.turn("MFD", "FMS_INNER", 1); nxi.press("MFD", "ENT"); nxi.advance(0.1); });
t = await trip();
check("ENT moves on to Ground Speed", t.cur === "gs", t);
await ev(() => { nxi.turn("MFD", "FMS_OUTER", 6); nxi.turn("MFD", "FMS_INNER", 1); nxi.turn("MFD", "FMS_OUTER", 2); nxi.turn("MFD", "FMS_INNER", 1); nxi.press("MFD", "ENT"); nxi.advance(0.1); });
t = await trip();
// cruise-5500's TAT is a few degrees below zero: the sign stays, the units digit goes up by one.
check("TAT takes a sign and digits", Number.isInteger(t.tat) && t.tat < 0, t);

// Dead reckoning.
await ev(() => { nxiFms.plan({ origin: "KPDX", enroute: ["SEA"], dest: "KGEG" }); nxiFms.direct("SEA"); nxi.advance(5); nxi.app.sys.sensors.fail.gps = true; nxi.advance(4); });
let d = await ev(() => ({ dr: nxi.app.sys.sensors.gps.dr, dev: nxi.app.sys.sensors.drDeviation(), phase: nxi.app.sys.fms.guidance.phase }));
check("en route: GPS loss is dead reckoning with deviation", d.dr && d.dev && d.phase === "ENR", d);
await ev(() => nxi.advance(1205, 0.1));
d = await ev(() => ({ dr: nxi.app.sys.sensors.gps.dr, dev: nxi.app.sys.sensors.drDeviation() }));
check("after 20 minutes of DR the deviation goes", d.dr && !d.dev, d);
await ev(() => { nxi.app.sys.sensors.fail.gps = false; nxi.advance(3); nxiFms.plan({ origin: "KBFI", enroute: ["OLM"], dest: "KOLM" }); nxi.advance(5); nxi.app.sys.sensors.fail.gps = true; nxi.advance(4); });
d = await ev(() => ({ dr: nxi.app.sys.sensors.gps.dr, valid: nxi.app.sys.sensors.gps.valid, phase: nxi.app.sys.fms.lastPhase }));
check("terminal: GPS loss is no position, not DR", !d.dr && !d.valid, d);

if (errors.length) failures.push(...errors);
await browser.close();
if (failures.length) {
  console.log(`${failures.length} failed`);
  process.exit(1);
}
console.log("All trip planning / DR checks passed.");
