// Loads every scenario in a headless browser, runs it for a while, and fails on any page error or on a
// state that cannot be right (an engine that stopped in cruise, a crash, a display that drew nothing).
// With --shots DIR it also saves both displays of each scenario.
//
//   node sim-nxi/tests/smoke.mjs http://127.0.0.1:8001/g1000nxi-sim/ [--shots DIR]
import { launch } from "../tools/browser.mjs";
import fs from "node:fs";
import path from "node:path";

const base = process.argv[2] ?? "http://127.0.0.1:8001/g1000nxi-sim/";
const shotsAt = process.argv.indexOf("--shots");
const shots = shotsAt > 0 ? process.argv[shotsAt + 1] : null;
if (shots) fs.mkdirSync(shots, { recursive: true });

const browser = await launch();
const failures = [];
const page = await browser.newPage({ viewport: { width: 1800, height: 760 } });
const errors = [];
page.on("pageerror", (e) => errors.push(e.stack ?? String(e)));
page.on("console", (m) => m.type() === "error" && errors.push(m.text()));
// A fixed clock: the season and hour set the temperature, so the performance.
await page.goto(base + (base.includes("?") ? "&" : "?") + "utc=2026-12-10T20:00:00Z");
await page.waitForFunction(() => window.nxi, null, { timeout: 20000 });
const names = await page.evaluate(() => window.nxi.scenarios());
await page.evaluate(() => window.nxi.manualClock(true));

for (const name of names) {
  errors.length = 0;
  const s = await page.evaluate((n) => {
    window.nxi.scenario(n);
    return window.nxi.advance(20);
  }, name);
  const problems = [...errors];
  if (s.Crashed) problems.push("crashed");
  if (!s.OnGround && !s.EngRunning && !name.includes("cold")) problems.push("the engine stopped in flight");
  if (!s.OnGround && Math.abs(s.AltitudeFt - s.selectedAltitude) > 1500 && s.selectedAltitude > 0 && name.startsWith("cruise"))
    problems.push(`cruise did not hold altitude: ${Math.round(s.AltitudeFt)} ft`);
  for (const d of ["PFD", "MFD"]) {
    const url = await page.evaluate((d) => window.nxi.screenshot(d), d);
    const png = Buffer.from(url.split(",")[1], "base64");
    // Cold and dark, the displays are meant to be off.
    if (png.length < 20000 && !name.includes("cold")) problems.push(`${d} looks empty (${png.length} bytes)`);
    if (shots) fs.writeFileSync(path.join(shots, `${name}-${d}.png`), png);
  }
  console.log(`${problems.length ? "FAIL" : "ok  "} ${name}: ${Math.round(s.AltitudeFt)} ft, ${Math.round(s.Ias)} KIAS, ${s.EngRunning ? "engine running" : "engine off"}${problems.length ? "\n     " + problems.join("\n     ") : ""}`);
  if (problems.length) failures.push(name);
}
await browser.close();
if (failures.length) {
  console.log(`${failures.length} of ${names.length} scenarios failed`);
  process.exit(1);
}
console.log(`All ${names.length} scenarios ran clean.`);
