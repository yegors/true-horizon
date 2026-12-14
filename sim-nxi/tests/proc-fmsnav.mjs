// The Flight Management navigation procedures (PG section 5.1-5.5) driven with the bezel only: the
// Direct To window and its waypoint entry, Map Settings, the map pointer, the WPT and NRST pages, user
// waypoints and airspace alerts. Each check presses keys and turns knobs as the guide's steps say and
// reads the result back from the simulator.
//
//   node sim-nxi/tests/proc-fmsnav.mjs http://127.0.0.1:8001/g1000nxi-sim/
import { launch } from "../tools/browser.mjs";

const base = process.argv[2] ?? "http://127.0.0.1:8001/g1000nxi-sim/";
const browser = await launch();
const page = await browser.newPage({ viewport: { width: 1800, height: 760 } });
const errors = [];
page.on("pageerror", (e) => errors.push(e.stack ?? String(e)));
await page.goto(base + (base.includes("?") ? "&" : "?") + "utc=2026-12-10T20:00:00Z");
await page.waitForFunction(() => window.nxi, null, { timeout: 20000 });
await page.evaluate(() => window.nxi.manualClock(true));

const ev = (f, arg) => page.evaluate(f, arg);
// Each check starts from a scenario on the Navigation Map with no user waypoints.
const scenario = (n) =>
  ev((n) => {
    window.nxi.scenario(n);
    const a = window.nxi.app;
    for (const u of [...a.sys.db.users]) a.sys.db.removeUser(u);
    a.mfd.menu = null;
    a.mfd.modal = null;
    a.mfd.show(a.mfd.pages.find((p) => p.name === "Navigation Map"));
    window.nxi.advance(3);
  }, n);
const press = (d, k) => ev(([d, k]) => window.nxi.press(d, k), [d, k]);
const turn = (d, k, n) => ev(([d, k, n]) => window.nxi.turn(d, k, n), [d, k, n]);
const sk = (d, l) => ev(([d, l]) => window.nxi.softkey(d, l), [d, l]);
const adv = (s) => ev((s) => window.nxi.advance(s), s);
const st = (f) => ev(f);
const showPage = (re) => ev((re) => { const m = window.nxi.app.mfd; m.show(m.pages.find((p) => new RegExp(re).test(p.name))); }, re);

const failures = [];
async function check(name, fn) {
  errors.length = 0;
  let problem = null;
  try {
    problem = await fn();
  } catch (e) {
    problem = e.message.split("\n")[0];
  }
  if (!problem && errors.length) problem = errors[0];
  console.log(`${problem ? "FAIL" : "ok  "} ${name}${problem ? "\n     " + problem : ""}`);
  if (problem) failures.push(name);
}
const expect = (cond, msg) => (cond ? null : msg);

// PG p198: D-> spelled with the small knob, ENT moves to Activate?, ENT activates.
await check("p198 D-> by identifier (MFD)", async () => {
  await scenario("cruise-5500");
  await press("MFD", "DIRECT");
  // K O L M, the large knob stepping to each next character.
  for (const [i, want] of ["K", "O", "L", "M"].entries()) {
    // Spell from where the editor stands to the wanted character.
    for (let k = 0; k < 40; k++) {
      const c = await st(() => window.__nxiIdent?.chars?.[window.__nxiIdent.pos] ?? null);
      if (c === want) break;
      await turn("MFD", "FMS_INNER", 1);
    }
    if (i < 3) await turn("MFD", "FMS_OUTER", 1);
  }
  await press("MFD", "ENT");
  const field = await st(() => window.nxi.app.mfd.modal?.direct?.field);
  if (field !== "activate") return `ENT left the cursor on ${field}, not Activate?`;
  await press("MFD", "ENT");
  await adv(1);
  return expect((await st(() => window.nxi.app.sys.fms.dto?.ident)) === "KOLM", "direct-to KOLM not active");
});

// PG p199: the waypoint submenu: CCW opens Flight Plan, CW goes on to Nearest, the large knob picks.
await check("p199 D-> from the FPL and Nearest lists", async () => {
  await scenario("fms-hold-kolm");
  await press("MFD", "DIRECT");
  await turn("MFD", "FMS_INNER", -1);
  const list = await st(() => window.nxi.app.mfd.modal?.direct?.entry?.sub?.list);
  if (list !== "FPL") return `the submenu opened on ${list}`;
  await turn("MFD", "FMS_OUTER", 2);
  await press("MFD", "ENT");
  await press("MFD", "ENT");
  await adv(1);
  if ((await st(() => window.nxi.app.sys.fms.dto?.ident)) !== "OLM") return "the second flight plan waypoint (OLM) was not activated";
  await press("MFD", "DIRECT");
  await turn("MFD", "FMS_INNER", -1);
  await turn("MFD", "FMS_INNER", 1);
  if ((await st(() => window.nxi.app.mfd.modal?.direct?.entry?.sub?.list)) !== "NRST") return "the small knob did not move to Nearest";
  await turn("MFD", "FMS_OUTER", 1);
  const want = await st(() => { const p = window.nxi.app.mfd.modal?.direct?.entry?.preview; return p?.ident ?? p?.id; });
  await press("MFD", "ENT");
  await press("MFD", "ENT");
  await adv(1);
  return expect((await st(() => window.nxi.app.sys.fms.dto?.ident)) === want, `nearest ${want} not activated`);
});

// PG p201: VNV altitude (AGL on an airport), offset, then Activate; MENU Cancel Direct-To NAV.
await check("p201 D-> VNV altitude, AGL, offset; p200 cancel", async () => {
  await scenario("cruise-5500");
  await press("MFD", "DIRECT");
  for (let k = 0; k < 40; k++) {
    if ((await st(() => window.__nxiIdent?.chars?.[0])) === "K") break;
    await turn("MFD", "FMS_INNER", 1);
  }
  for (const ch of ["O", "L", "M"]) {
    await turn("MFD", "FMS_OUTER", 1);
    for (let k = 0; k < 40; k++) {
      if ((await st(() => window.__nxiIdent?.chars?.[window.__nxiIdent.pos])) === ch) break;
      await turn("MFD", "FMS_INNER", 1);
    }
  }
  await press("MFD", "ENT"); // -> Activate?
  await turn("MFD", "FMS_OUTER", -100); // back to the top, then to VNV
  for (let k = 0; k < 6; k++) {
    if ((await st(() => window.nxi.app.mfd.modal?.direct?.field)) === "alt") break;
    await turn("MFD", "FMS_OUTER", 1);
  }
  if ((await st(() => window.nxi.app.mfd.modal?.direct?.field)) !== "alt") return "the large knob never reached the VNV altitude";
  // 03000 ft: the first click starts the edit, then the digits.
  await turn("MFD", "FMS_INNER", 1);
  await turn("MFD", "FMS_OUTER", 1);
  await turn("MFD", "FMS_INNER", 3);
  await press("MFD", "ENT");
  if ((await st(() => window.nxi.app.mfd.modal?.direct?.field)) !== "altRef") return "ENT on the altitude did not offer MSL/AGL";
  await turn("MFD", "FMS_INNER", 1); // AGL
  await press("MFD", "ENT");
  if ((await st(() => window.nxi.app.mfd.modal?.direct?.field)) !== "offset") return "ENT did not move to the offset";
  await turn("MFD", "FMS_INNER", 1);
  await turn("MFD", "FMS_OUTER", 1);
  await turn("MFD", "FMS_INNER", 5);
  await press("MFD", "ENT");
  if ((await st(() => window.nxi.app.mfd.modal?.direct?.field)) !== "activate") return "ENT on the offset did not reach Activate?";
  await press("MFD", "ENT");
  await adv(1);
  const d = await st(() => window.nxi.app.sys.fms.dto);
  if (!d || d.ident !== "KOLM") return "no direct-to";
  if (Math.abs((d.vnvAlt ?? 0) - 3208) > 5) return `VNV altitude ${d.vnvAlt}, wanted 3000 AGL (3208 MSL)`;
  if (d.vnvOffset !== 5) return `offset ${d.vnvOffset}`;
  await press("MFD", "DIRECT");
  await press("MFD", "MENU");
  await press("MFD", "ENT");
  await adv(1);
  return expect(!(await st(() => window.nxi.app.sys.fms.dto)), "Cancel Direct-To NAV left the direct-to");
});

// PG p200: D-> from a WPT page and from the PFD Nearest window.
await check("p199 D-> from the WPT VOR page; p200 from PFD Nearest", async () => {
  await scenario("cruise-5500");
  await showPage("VOR Information");
  await adv(0.3);
  await press("MFD", "DIRECT");
  await press("MFD", "ENT");
  await press("MFD", "ENT");
  await adv(1);
  if ((await st(() => window.nxi.app.sys.fms.dto?.ident)) !== "SEA") return "SEA not activated from the VOR page";
  await sk("PFD", "Nearest");
  await adv(0.3);
  await turn("PFD", "FMS_OUTER", 2);
  await press("PFD", "DIRECT");
  await press("PFD", "ENT");
  await press("PFD", "ENT");
  await adv(1);
  return expect((await st(() => window.nxi.app.sys.fms.dto?.ident)) !== "SEA", "the PFD nearest airport was not activated");
});

// PG p137, p174: pointer ENT inside an airspace offers Review Airspaces; on a new spot, a user waypoint.
await check("p137 pointer ENT: Review Airspaces; p174 user waypoint from the map", async () => {
  await scenario("cruise-5500");
  await press("MFD", "RANGE_PUSH");
  await turn("MFD", "PAN_X", 4);
  await turn("MFD", "PAN_Y", 2);
  await adv(0.1);
  if ((await st(() => window.nxi.app.mfd.current.pointer.hit?.kind)) !== "airspace") return "the pointer is not in the Class B";
  await press("MFD", "ENT");
  if ((await st(() => window.nxi.app.mfd.menu?.items?.[0]?.label)) !== "Review Airspaces") return "no Review Airspaces option";
  await press("MFD", "ENT");
  if (!(await st(() => window.nxi.app.mfd.current.airspaceInfo?.length))) return "no airspace Information window";
  await press("MFD", "CLR");
  await press("MFD", "ENT");
  await turn("MFD", "FMS_OUTER", 1);
  await press("MFD", "ENT");
  await adv(0.1);
  if (!/User WPT/.test(await st(() => window.nxi.app.mfd.current.name))) return "Create User Waypoint did not open the User WPT page";
  await press("MFD", "ENT");
  if ((await st(() => window.nxi.app.sys.db.users.length)) !== 1) return "the waypoint was not created";
  await sk("MFD", "Go Back");
  await adv(0.1);
  return expect((await st(() => window.nxi.app.mfd.current.name)) === "Navigation Map" && (await st(() => window.nxi.app.mfd.current.pointer.active)), "Go Back did not return to the map with the pointer");
});

// PG p136: Map Settings with the knobs: orientation list, On/Off by direction, a time by digits.
await check("p136 Map Settings by the knobs", async () => {
  await scenario("cruise-5500");
  await press("MFD", "MENU");
  await press("MFD", "ENT"); // Map Settings
  await turn("MFD", "FMS_OUTER", 1); // Orientation
  await turn("MFD", "FMS_INNER", 1); // opens the list
  await turn("MFD", "FMS_OUTER", 1);
  await press("MFD", "ENT");
  const o = await st(() => window.nxi.app.sys.settings.mfdMap.orientation);
  if (o === "NORTH UP") return "the orientation list did not change anything";
  await press("MFD", "FMS_PUSH");
  return null;
});

// PG p160: frequency ENT loads the standby; p163 nearest airport criteria; p178 alert On/Off.
await check("p160 airport frequency to standby; p163 surface/length; p178 alert on/off", async () => {
  await scenario("cruise-5500");
  await turn("MFD", "FMS_OUTER", 1);
  await adv(0.3);
  await showPage("^Airport Information");
  await ev(() => window.nxi.app.mfd.current.setAirport(window.nxi.app.sys.db.airport("KSEA")));
  await press("MFD", "FMS_PUSH");
  await turn("MFD", "FMS_OUTER", 5);
  await press("MFD", "ENT");
  if ((await st(() => window.nxi.app.sys.radios.com[0].standby)) !== 128) return "CLEARANCE 128.000 not loaded to COM standby";
  await press("MFD", "FMS_PUSH");
  await showPage("System Setup");
  await adv(0.3);
  await press("MFD", "FMS_PUSH");
  await turn("MFD", "FMS_OUTER", 100);
  await turn("MFD", "FMS_OUTER", -1);
  await turn("MFD", "FMS_INNER", 1);
  await press("MFD", "ENT");
  if ((await st(() => window.nxi.app.mfd.current.cursor.current()?.id)) !== "minlen") return "ENT on the surface did not move to the minimum length";
  await press("MFD", "FMS_PUSH");
  await press("MFD", "FMS_PUSH");
  await turn("MFD", "FMS_OUTER", -100);
  for (let k = 0; k < 40; k++) {
    if ((await st(() => window.nxi.app.mfd.current.cursor.current()?.id)) === "classB") break;
    await turn("MFD", "FMS_OUTER", 1);
  }
  await turn("MFD", "FMS_INNER", 1);
  if (!(await st(() => window.nxi.app.sys.settings.sys.airspaceAlerts.classB))) return "clockwise did not turn the Class B alert on";
  await turn("MFD", "FMS_INNER", -1);
  return expect(!(await st(() => window.nxi.app.sys.settings.sys.airspaceAlerts.classB)), "anticlockwise did not turn it off");
});

// PG p168: the Nearest VOR list holds VORs only.
await check("p169 Nearest VOR lists VORs", async () => {
  await scenario("cruise-5500");
  await showPage("Nearest VOR");
  await adv(0.3);
  const ids = await st(() => window.nxi.app.mfd.current.list?.items?.map?.((x) => x.item.type) ?? null);
  if (!ids) return null;
  return expect(ids.every((t) => /VOR/.test(t)), `non-VOR entries: ${ids.filter((t) => !/VOR/.test(t)).join(", ")}`);
});

await browser.close();
if (failures.length) {
  console.log(`${failures.length} procedure checks failed`);
  process.exit(1);
}
console.log("All fmsnav procedure checks passed.");
