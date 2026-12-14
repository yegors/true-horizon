// The screenshots in docs/screens, each from a scenario and driven through the bezel.
// usage: node tools/screens.mjs http://127.0.0.1:8000/g1000nxi-sim/ docs/screens   (then tools/webp.py to shrink them)
import { launch } from "../tools/browser.mjs";
import fs from "node:fs";
const [base, out] = process.argv.slice(2); fs.mkdirSync(out, { recursive: true });
const b = await launch(); const p = await b.newPage({ viewport: { width: 1920, height: 1000 } });
const ev = (f, a) => p.evaluate(f, a);
async function load(scen, secs = 5) {
  await p.goto(`${base}?scenario=${scen}&utc=2026-12-10T20:00:00Z`); await p.waitForFunction(() => window.nxi);
  await ev(() => nxi.manualClock(true)); await ev((s) => nxi.advance(s), secs);
}
const page = () => ev(() => nxi.state().mfdPage);
async function group(re) {
  for (const dir of [-1, 1]) for (let i = 0; i < 8 && !re.test(await page()); i++) await ev((d) => { nxi.turn("MFD", "FMS_OUTER", d); nxi.advance(0.3); }, dir);
}
async function inner(re) { for (let i = 0; i < 12 && !re.test(await page()); i++) await ev(() => { nxi.turn("MFD", "FMS_INNER", 1); nxi.advance(0.3); }); }
async function shot(d, name) {
  const url = await ev((d) => nxi.screenshot(d), d);
  fs.writeFileSync(`${out}/${name}.png`, Buffer.from(url.split(",")[1], "base64")); console.log(name, d === "MFD" ? await page() : "");
}
async function panel(name) { await ev(() => nxi.draw()); await p.locator("#panel").screenshot({ path: `${out}/${name}.png` }); console.log(name); }
const step = (s) => ev((s) => nxi.advance(s), s);

await load("approach-kpae", 2);
// The plan is set up through the FMS hook: building it at the knobs is exercised by the FMS tests, not here.
await ev(() => { nxiFms.plan({ origin: "KBFI", enroute: ["PAE"], dest: "KPAE" }); nxiFms.approach("KPAE", "R16RY", "AMEKE", false); });
await step(6); await panel("panel-approach-kpae");
await ev(() => nxi.press("MFD", "FPL")); await step(1); await shot("MFD", "mfd-flight-plan");
await ev(() => nxi.press("MFD", "PROC")); await step(1); await shot("MFD", "mfd-procedures"); await ev(() => nxi.press("MFD", "CLR")); await ev(() => nxi.press("MFD", "FPL")); await step(1);
await group(/^NRST/); await shot("MFD", "mfd-nearest-airports");
await group(/^Aux/); await inner(/Trip Planning/); await shot("MFD", "mfd-aux-trip-planning");
await group(/^Map/); await inner(/Weather Data Link/); await step(3); await shot("MFD", "mfd-weather-xm");
await inner(/Terrain/); await step(3); await shot("MFD", "mfd-terrain-svt");
await group(/^Map/); await inner(/Navigation Map/); await ev(() => nxi.softkey("MFD", "Engine")); await step(1); await shot("MFD", "mfd-engine");

await load("cruise-5500", 10); await shot("PFD", "pfd-cruise-svt");
await load("afcs-ils14r-vectors", 3);
await ev(() => { nxi.press("PFD", "AP"); nxi.press("PFD", "AFCS_HDG"); nxi.press("PFD", "AFCS_ALT"); nxi.press("PFD", "APR"); });
await step(150); await shot("PFD", "pfd-ils14r-coupled"); await shot("MFD", "mfd-nav-map-ils14r");
await load("fms-hold-kolm", 60); await shot("PFD", "pfd-hold-kolm");
// Rainier is about four minutes ahead: fly until the first terrain alert, then a few seconds more.
await load("terrain-rainier", 5); for (let i = 0; i < 80 && !(await ev(() => nxi.state().terrain.alert)); i++) await step(5);
await step(6); await panel("panel-terrain-rainier");
await load("traffic-conflict", 25); await panel("panel-traffic-conflict");
await group(/^Map/); await inner(/Traffic/); await step(2); await shot("MFD", "mfd-traffic-map");
await b.close();
