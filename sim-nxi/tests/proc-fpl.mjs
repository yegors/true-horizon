// Flight plan sequencing into a loaded approach (PG p233: loaded with no arrival, the destination is
// repeated at the end of the enroute legs): KBFI -> KOLM, RNAV 17 loaded (not activated) via OLM,
// flown with the autopilot in NAV. The hold-in-lieu at BOSTO must become active only at its fix, be
// flown without the steering flipping side to side, and lead on to the final approach; an aircraft
// passing the plan's waypoints far off course must not sequence through them.
//
//   node sim-nxi/tests/proc-fpl.mjs http://127.0.0.1:8001/g1000nxi-sim/
import { launch } from "../tools/browser.mjs";

const base = process.argv[2] ?? "http://127.0.0.1:8001/g1000nxi-sim/";
const browser = await launch();
let page = null;
const errors = [];
const watch = (p) => p.on("pageerror", (e) => errors.push(e.stack ?? String(e)));
const failures = [];
const check = (name, ok, got) => { console.log(`${ok ? "ok  " : "FAIL"} ${name}${ok ? "" : ` (got ${JSON.stringify(got)})`}`); if (!ok) failures.push(name); };
const ev = (f, a) => page.evaluate(f, a);
const start = async () => {
  // A fresh page each time (reloading a page driven on the manual clock can hang).
  if (page) await page.context().close();
  page = await (await browser.newContext({ viewport: { width: 1800, height: 760 } })).newPage();
  watch(page);
  await page.goto(base + "?scenario=cruise-5500&utc=2026-12-10T20:00:00Z");
  await page.waitForFunction(() => window.nxi && window.nxi.state && window.nxiFms, null, { timeout: 60000, polling: 250 });
  await ev(() => {
    nxi.manualClock(true);
    nxi.advance(1);
    nxiFms.plan({ origin: "KBFI", dest: "KOLM" });
    nxiFms.approach("KOLM", "R17", "OLM", false);
    nxi.advance(1);
  });
};
// Flies for n seconds, sampling every second: the active leg, the distance to the BOSTO hold's fix,
// the FMS roll command and the bank.
const fly = (n) => ev((n) => {
  const out = [];
  const bosto = nxi.app.sys.fms.legs.find((l) => l.ident === "BOSTO")?.fix;
  const geo = (a, b) => { const R = 3440.065, p = Math.PI / 180; const dLat = (b.lat - a.lat) * p, dLon = (b.lon - a.lon) * p; const x = Math.sin(dLat / 2) ** 2 + Math.cos(a.lat * p) * Math.cos(b.lat * p) * Math.sin(dLon / 2) ** 2; return 2 * R * Math.asin(Math.sqrt(x)); };
  for (let i = 0; i < n; i++) {
    nxi.advance(1);
    const st = nxi.state();
    const g = nxi.app.sys.sensors.gps;
    out.push({ t: st.Time, leg: st.fms.activeLeg, bosto: bosto ? geo(g, bosto) : null, roll: st.guidance.rollSteering, bank: st.Bank, lat: st.afcs.lateralActive });
  }
  return out;
}, n);
// Roll command swinging from one side to the other (beyond ±20°) within a few seconds: an orbit.
const flips = (run) => {
  let n = 0;
  for (let i = 3; i < run.length; i++) if (Math.abs(run[i].roll) > 20 && Math.abs(run[i - 3].roll) > 20 && Math.sign(run[i].roll) !== Math.sign(run[i - 3].roll)) n++;
  return n;
};

// 1) On course with AP + NAV (heading to intercept, NAV armed).
await start();
await ev(() => {
  nxi.press("MFD", "AP"); nxi.advance(0.3);
  nxi.press("MFD", "AFCS_HDG"); nxi.turn("MFD", "HDG", 50); nxi.advance(0.3);
  nxi.press("MFD", "AFCS_NAV"); nxi.advance(0.3);
});
const run = await fly(2100);
const into = run.findIndex((s) => s.leg === "HF HOLD");
check("NAV captures the course", run.some((s) => s.lat === "GPS"), run.at(-1));
check("legs sequence in order KOLM, OLM, BOSTO, hold", ["TF KOLM", "IF OLM", "TF BOSTO", "HF HOLD"].every((l, i, a) => { const k = run.findIndex((s) => s.leg === l); return k >= 0 && (i === 0 || k > run.findIndex((s) => s.leg === a[i - 1])); }), [...new Set(run.map((s) => s.leg))]);
check("the hold-in-lieu becomes active only at BOSTO (within 1 NM)", into > 0 && run[into].bosto < 1, into > 0 ? run[into] : null);
const hold = run.filter((s) => s.leg === "HF HOLD");
check("in the hold the roll command never flips side to side", flips(hold) === 0, flips(hold));
check("the hold is left for the final approach (to OPOYU)", run.some((s) => s.leg === "TF OPOYU"), [...new Set(run.map((s) => s.leg))]);
check("no orbit anywhere on the way (no roll flips)", flips(run) === 0, flips(run));

// 2) Far off course: NAV only armed and never capturing (ROL), the aircraft passes abeam KOLM some 17 NM
// away, then heads back north-west in HDG, passing abeam OLM and BOSTO miles off the course.
await start();
await ev(() => { nxi.press("MFD", "AP"); nxi.advance(0.3); nxi.press("MFD", "AFCS_NAV"); nxi.advance(0.3); });
const out = await fly(1020);
await ev(() => { nxi.press("MFD", "AFCS_HDG"); nxi.turn("MFD", "HDG", 150); nxi.advance(0.3); });
const far = [...out, ...(await fly(900))];
check("far off course the plan does not run on into the hold", !far.some((s) => s.leg === "HF HOLD" && s.bosto > 3), far.find((s) => s.leg === "HF HOLD") ?? far.at(-1));
check("far off course the legs are not sequenced (BOSTO not active)", !far.some((s) => s.leg === "TF BOSTO"), [...new Set(far.map((s) => s.leg))]);

if (errors.length) failures.push(...errors);
await browser.close();
if (failures.length) {
  console.log(`${failures.length} failed`);
  process.exit(1);
}
console.log("All flight plan sequencing checks passed.");
