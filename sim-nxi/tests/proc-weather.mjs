// Data link weather procedures (PG Section 6.1), driven through the bezel only: the Weather Data Link
// page's softkey levels, Weather Setup, the source change, Connext registration and a data request,
// the Navigation Map's weather legend and the PFD's WX LGND key. Fails on a page error or a step
// whose result is not what the guide describes.
//
//   node sim-nxi/tests/proc-weather.mjs http://127.0.0.1:8001/g1000nxi-sim/
import { launch } from "../tools/browser.mjs";

const base = process.argv[2] ?? "http://127.0.0.1:8001/g1000nxi-sim/";
const browser = await launch();
const page = await browser.newPage({ viewport: { width: 1800, height: 760 } });
const errors = [];
page.on("pageerror", (e) => errors.push(e.stack ?? String(e)));
page.on("console", (m) => m.type() === "error" && errors.push(m.text()));
await page.goto(base + (base.includes("?") ? "&" : "?") + "utc=2026-12-10T20:00:00Z");
await page.waitForFunction(() => window.nxi, null, { timeout: 20000 });
await page.evaluate(() => window.nxi.manualClock(true));

const failures = [];
const ev = (fn, arg) => page.evaluate(fn, arg);
const press = (d, k) => ev(([d, k]) => window.nxi.press(d, k), [d, k]);
const turn = (d, k, n) => ev(([d, k, n]) => window.nxi.turn(d, k, n), [d, k, n]);
const sk = (d, l) => ev(([d, l]) => window.nxi.softkey(d, l), [d, l]);
const keys = (d) => ev((d) => window.nxi.softkeys(d).map((k) => (k ? k.label ?? k : "")), d);
const adv = (s) => ev((s) => window.nxi.advance(s), s);
const cx = () => ev(() => window.nxi.state().connext);
const title = () => ev(() => window.nxi.app.mfd.current.title());
function check(name, ok, detail = "") {
  console.log(`${ok ? "ok  " : "FAIL"} ${name}${ok ? "" : " " + detail}`);
  if (!ok) failures.push(name);
}
const same = (a, b) => JSON.stringify(a) === JSON.stringify(b);

await ev(() => window.nxi.scenario("cruise-5500"));
await adv(2);
// The Weather Data Link page: the Map group's fourth page (PG p255).
await turn("MFD", "FMS_INNER", 3);
await adv(1);
check("WDL page (XM)", (await title()) === "Map – Weather Data Link (XM)", await title());
const lbl = (k) => (typeof k === "string" ? k : k?.label ?? "");
const k1 = (await keys("MFD")).map(lbl);
check("XM softkeys (PG p256)", same(k1, ["Engine", "", "NEXRAD", "Echo Top", "CLD Top", "XM LTNG", "Cell MOV", "SIG/AIR", "METAR", "Legend", "More WX", "Checklist"]), JSON.stringify(k1));
await sk("MFD", "More WX");
const k2 = (await keys("MFD")).map(lbl);
check("More WX level (Figure 6-52)", same(k2, ["", "Cyclone", "SFC", "FRZ LVL", "Wind", "ICNG", "TURB", "AIREPS", "PIREPS", "County", "Back", ""]), JSON.stringify(k2));
await sk("MFD", "SFC");
const k3 = (await keys("MFD")).map(lbl);
check("SFC level (Figure 6-37)", same(k3, ["", "", "Off", "Current", "12 HR", "24 HR", "36 HR", "48 HR", "", "Legend", "Back", ""]), JSON.stringify(k3));
await sk("MFD", "Back");
await sk("MFD", "Back");

// Weather Setup: MENU > Weather Setup; Group list opens with the small knob, ENT moves on (PG p261).
await press("MFD", "MENU");
await turn("MFD", "FMS_INNER", 1);
await press("MFD", "ENT");
const setup = await ev(() => { const s = window.nxi.app.mfd.current.setup; return [s.open, s.cursor.on, s.cursor.index]; });
check("Weather Setup opens on Group", same(setup, [true, true, 0]), JSON.stringify(setup));
await turn("MFD", "FMS_INNER", 1);
await turn("MFD", "FMS_INNER", 1);
await press("MFD", "ENT");
check("Group list selects Product Group 2", (await ev(() => window.nxi.app.mfd.current.setup.group)) === 1);
await press("MFD", "FMS_PUSH");
check("FMS push removes Weather Setup", !(await ev(() => window.nxi.app.mfd.current.setup.open)));

// Source change: MENU > Display Connext Weather (PG p255).
await ev(() => (window.nxi.app.sys.ext.connextWx.registered = false));
await press("MFD", "MENU");
await press("MFD", "ENT");
await adv(1);
check("source Connext", (await title()) === "Map – Weather Data Link (CNXT)", await title());
check("Registration window up when not registered (PG p249)", await ev(() => window.nxi.app.mfd.current.regWin.open));
// Access code: small knob starts and spells, large knob moves, ENT accepts, ENT registers.
await turn("MFD", "FMS_INNER", 1);
for (let i = 0; i < 4; i++) {
  await turn("MFD", "FMS_INNER", 2);
  await turn("MFD", "FMS_OUTER", 1);
}
await press("MFD", "ENT");
await press("MFD", "ENT");
await adv(10);
check("Connext registered", (await cx()).registered === true);
await press("MFD", "FMS_PUSH");
await adv(0.2);
const kc = (await keys("MFD")).map(lbl);
check("CNXT softkeys (Figure 6-30)", same(kc, ["Engine", "", "PRECIP", "", "IR SAT", "DL LTNG", "", "SIG/AIR", "METAR", "Legend", "More WX", "Checklist"]), JSON.stringify(kc));
// MENU > Connext Data Request: opens on Send Request; ENT sends (PG p264-265).
await press("MFD", "MENU");
await press("MFD", "ENT");
check("Data Request on Send", await ev(() => window.nxi.app.mfd.current.cnxtWin.cursor.is("send")));
await press("MFD", "ENT");
await adv(3);
check("request under way", (await cx()).phase !== "idle", (await cx()).phase);
await adv(300);
// The link drops a request now and then (PG p305: Request Failed - Try Again); either ending is right.
{
  const c = await cx();
  check("request delivered", c.delivered != null || c.status.includes("Request Failed - Try Again"), JSON.stringify(c.status));
}
await press("MFD", "FMS_PUSH");
// Back to XM.
await press("MFD", "MENU");
await turn("MFD", "FMS_INNER", 1);
await press("MFD", "ENT");
await adv(1);
check("source XM again", (await title()) === "Map – Weather Data Link (XM)", await title());

// Navigation Map: Map Opt > NEXRAD, Legend (PG p262-263).
// A text message may have come in meanwhile (Connext SMS): put it aside.
if ((await keys("MFD")).map(lbl).includes("Ignore")) await sk("MFD", "Ignore");
await turn("MFD", "FMS_INNER", -3);
await adv(1);
await press("MFD", "FMS_PUSH");
await adv(0.2);
await sk("MFD", "Map Opt");
await sk("MFD", "NEXRAD");
await sk("MFD", "Legend");
check("nav map legend open", await ev(() => window.nxi.app.sys.ext.weatherLegendOpen()));
await press("MFD", "FMS_PUSH");
check("nav map legend closed", !(await ev(() => window.nxi.app.sys.ext.weatherLegendOpen())));

// PFD: Map/HSI > Layout > WX LGND (PG p251).
await sk("PFD", "Map/HSI");
await sk("PFD", "Layout");
await adv(0.2);
const kp = (await keys("PFD")).map(lbl);
check("PFD Layout level has WX LGND", kp[4] === "WX LGND", JSON.stringify(kp));

check("no page errors", errors.length === 0, errors.join("\n"));
await browser.close();
if (failures.length) {
  console.log(`${failures.length} weather checks failed`);
  process.exit(1);
}
console.log("All weather procedure checks passed.");
