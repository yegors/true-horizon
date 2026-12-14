// System Overview procedures (pilot's guide Section 1 and Appendices A/B), run through the bezel: the
// MFD page groups and the FMS knobs, System Setup (lists, time offset, crew profiles, import/export),
// GPS Status (RAIM prediction, SBAS), System Status, Utility (generic timer, scheduler), the PFD Setup
// Menu, "No Options", the alert softkey annunciations and the database update. Fails on any page error
// or on a step whose result is not what the guide describes.
//
//   node sim-nxi/tests/proc-system.mjs http://127.0.0.1:8001/g1000nxi-sim/
import { launch } from "../tools/browser.mjs";

const base = process.argv[2] ?? "http://127.0.0.1:8001/g1000nxi-sim/";
const browser = await launch();
const page = await browser.newPage({ viewport: { width: 1800, height: 760 } });
const errors = [];
page.on("pageerror", (e) => errors.push(e.stack ?? String(e)));
page.on("console", (m) => m.type() === "error" && errors.push(m.text()));
await page.goto(base + (base.includes("?") ? "&" : "?") + "utc=2026-12-10T20:00:00Z");
await page.waitForFunction(() => window.nxi, null, { timeout: 20000 });
// A clean card and settings for every run.
await page.evaluate(() => {
  for (const k of Object.keys(localStorage)) if (k.startsWith("nxi")) localStorage.removeItem(k);
});
await page.reload();
await page.waitForFunction(() => window.nxi, null, { timeout: 20000 });
await page.evaluate(() => window.nxi.manualClock(true));

const failures = [];
const ev = (fn, arg) => page.evaluate(fn, arg);
const press = (d, k) => ev(([d, k]) => (window.nxi.press(d, k), window.nxi.advance(0.05)), [d, k]);
const turn = (d, k, n) => ev(([d, k, n]) => (window.nxi.turn(d, k, n), window.nxi.advance(0.05)), [d, k, n]);
const sk = (d, l) => ev(([d, l]) => (window.nxi.advance(0.1), window.nxi.softkey(d, l), window.nxi.advance(0.1)), [d, l]);
const keys = (d) => ev((d) => window.nxi.softkeys(d), d);
const mfd = (fn) => ev(`(${fn})(nxi.app.mfd)`);
const sys = (fn) => ev(`(${fn})(nxi.app.sys)`);
const cur = () => mfd((m) => m.current.cursor?.on ? m.current.cursor.current()?.id ?? null : null);
const title = () => mfd((m) => `${m.current.group} – ${m.current.name}`);
async function check(name, fn) {
  errors.length = 0;
  let problem = null;
  try {
    problem = await fn();
  } catch (e) {
    problem = String(e.message ?? e).split("\n")[0];
  }
  if (!problem && errors.length) problem = errors[0].split("\n")[0];
  console.log(`${problem ? "FAIL" : "ok  "} ${name}${problem ? "\n     " + problem : ""}`);
  if (problem) failures.push(name);
}
const expect = (what, got, want) => (JSON.stringify(got) === JSON.stringify(want) ? null : `${what}: got ${JSON.stringify(got)}, want ${JSON.stringify(want)}`);
async function toPage(group, name) {
  await ev(([g, n]) => {
    const m = nxi.app.mfd;
    m.show(m.find(g, n), false);
    nxi.advance(0.1);
  }, [group, name]);
}

await ev(() => (window.nxi.scenario("kbfi-runway"), window.nxi.advance(3)));

// PG p6, p27: with no cursor the large knob changes group, the small knob the page; MENU / CLR.
await check("p27 page groups: large knob groups, small knob pages", async () => {
  await toPage("Map", "Navigation Map");
  await turn("MFD", "FMS_OUTER", 2);
  const g = await mfd((m) => m.current.group);
  await turn("MFD", "FMS_INNER", 1);
  const t = await title();
  await turn("MFD", "FMS_OUTER", 9);
  const end = await mfd((m) => m.current.group);
  return expect("group after 2 clicks", g, "Aux") ?? expect("page", t, "Aux – Utility") ?? expect("last group", end, "CHKLIST");
});
await check("p26 MENU then CLR / FMS push close the page menu", async () => {
  await toPage("Aux", "Utility");
  await press("MFD", "MENU");
  const open = await mfd((m) => !!m.menu);
  await press("MFD", "CLR");
  const a = await mfd((m) => !!m.menu);
  await press("MFD", "MENU");
  await press("MFD", "FMS_PUSH");
  const b = await mfd((m) => !!m.menu);
  return expect("menu open/after CLR/after push", [open, a, b], [true, false, false]);
});

// PG p32: Time Format list, Time Offset entry.
await check("p32 time format list and time offset", async () => {
  await toPage("Aux", "System Setup");
  await sys((s) => (s.settings.sys.timeOffsetMin = 0));
  await press("MFD", "FMS_PUSH");
  const first = await cur();
  await turn("MFD", "FMS_OUTER", 2); // Create, then Time Format (Delete and Rename are grey with no profiles)
  const tf = await cur();
  await turn("MFD", "FMS_INNER", 1); // opens the list
  const open = await mfd((m) => m.current.dd.get("timefmt").open);
  await turn("MFD", "FMS_INNER", -2); // Local 12hr
  await press("MFD", "ENT");
  const fmt = await sys((s) => s.settings.sys.dateTimeFormat);
  const on = await cur();
  await turn("MFD", "FMS_INNER", 1); // starts the offset edit at the sign
  await turn("MFD", "FMS_INNER", 1); // "+" to "-"
  await turn("MFD", "FMS_OUTER", 2); // the hours' units
  await turn("MFD", "FMS_INNER", 7);
  await press("MFD", "ENT");
  const off = await sys((s) => s.settings.sys.timeOffsetMin);
  await press("MFD", "FMS_PUSH");
  return expect("first field", first, "profile") ?? expect("field", tf, "timefmt") ?? expect("list open", open, true) ?? expect("format", fmt, "LOCAL 12hr") ?? expect("ENT moves on", on, "offset") ?? expect("offset", off, -420);
});
await check("p38 display units: list, CLR leaves the setting", async () => {
  await press("MFD", "FMS_PUSH");
  await ev(() => nxi.app.mfd.current.cursor.goto("temp"));
  await turn("MFD", "FMS_INNER", 1);
  await turn("MFD", "FMS_INNER", 1);
  await press("MFD", "CLR");
  const a = await sys((s) => s.settings.sys.units.temp);
  await turn("MFD", "FMS_INNER", 1);
  await turn("MFD", "FMS_INNER", 1);
  await press("MFD", "ENT");
  const b = await sys((s) => s.settings.sys.units.temp);
  await press("MFD", "FMS_PUSH");
  return expect("after CLR", a, "°C") ?? expect("after ENT", b, "°F");
});

// PG p33-36: crew profiles.
await check("p33 create a profile and activate it", async () => {
  await press("MFD", "FMS_PUSH");
  await turn("MFD", "FMS_OUTER", 1); // Create
  await press("MFD", "ENT");
  const t = await mfd((m) => m.current.confirm?.title);
  await turn("MFD", "FMS_INNER", 2); // "B"
  await turn("MFD", "FMS_OUTER", 1);
  await turn("MFD", "FMS_INNER", 15); // "O"
  await turn("MFD", "FMS_OUTER", 1);
  await turn("MFD", "FMS_INNER", 2); // "B"
  await press("MFD", "ENT"); // name accepted, on to Settings
  await press("MFD", "ENT"); // Settings kept, on to Create
  await turn("MFD", "FMS_OUTER", 1); // Create & Activate
  await press("MFD", "ENT");
  const p = await sys((s) => [s.settings.sys.crewProfile, s.settings.sys.crewProfiles]);
  await press("MFD", "FMS_PUSH");
  return expect("window", t, "Create Profile") ?? expect("profiles", p, ["BOB", ["DEFAULT PROFILE", "BOB"]]);
});
await check("p34 import a profile from the card (overwrite prompt, result, activates)", async () => {
  await sk("MFD", "Import");
  const t = await mfd((m) => m.current.confirm?.title);
  const btn = await mfd((m) => m.current.confirm?.cursor?.current()?.id);
  await press("MFD", "ENT");
  const msg = await mfd((m) => m.current.confirm?.is?.("ok"));
  await press("MFD", "ENT");
  const p = await sys((s) => s.settings.sys.crewProfile);
  // Again: the profile exists, so OK / CANCEL; CANCEL returns to the window.
  await sk("MFD", "Import");
  await press("MFD", "ENT");
  const ow = await mfd((m) => m.current.confirm?.msg ?? m.current.confirm?.message ?? m.current.confirm?.title);
  await turn("MFD", "FMS_INNER", 1);
  await press("MFD", "ENT");
  const back = await mfd((m) => m.current.confirm?.title);
  await press("MFD", "CLR");
  return expect("window", t, "Crew Profile Importing") ?? expect("cursor on", btn, "act") ?? expect("result with OK", msg, true) ?? expect("active", p, "BILLS PROFILE") ?? expect("overwrite prompt", typeof ow === "string", true) ?? expect("after CANCEL", back, "Crew Profile Importing");
});
await check("p35 export a profile to the card", async () => {
  await sk("MFD", "Export");
  await press("MFD", "ENT");
  await press("MFD", "ENT");
  const f = await ev(() => JSON.parse(localStorage.getItem("nxi.sdcard.v1")).files.map((x) => x.name));
  return expect("file written", f.some((n) => /\.crp$/i.test(n) && /BILLS PROFILE/.test(n)), true);
});
await check("p33 delete the active profile: the default becomes active", async () => {
  await press("MFD", "FMS_PUSH");
  await ev(() => nxi.app.mfd.current.cursor.goto("delete"));
  await press("MFD", "ENT");
  await turn("MFD", "FMS_INNER", 1);
  await press("MFD", "ENT"); // the active one is selected: BILLS PROFILE
  await press("MFD", "ENT"); // Delete
  const p = await sys((s) => [s.settings.sys.crewProfile, s.settings.sys.crewProfiles.includes("BILLS PROFILE")]);
  await press("MFD", "FMS_PUSH");
  return expect("after delete", p, ["DEFAULT PROFILE", false]);
});
await check("p30 Defaults asks before restoring", async () => {
  await sk("MFD", "Defaults");
  const t = await mfd((m) => m.current.confirm?.title);
  await press("MFD", "ENT");
  const u = await sys((s) => s.settings.sys.units.temp);
  return expect("prompt", t, "Defaults") ?? expect("temp unit restored", u, "°C");
});

// PG p18-20: GPS Status.
await check("p18 GPS Status softkeys and RAIM prediction at a waypoint", async () => {
  await toPage("Aux", "GPS Status");
  const k = await keys("MFD");
  await press("MFD", "FMS_PUSH");
  const first = await cur();
  await turn("MFD", "FMS_INNER", 1); // Waypoint Information window
  const win = await mfd((m) => m.current.entry.busy);
  for (const c of "KSEA") await press("MFD", "CHAR_" + c);
  await press("MFD", "ENT");
  const w = await mfd((m) => [m.current.raimWpt?.ident, m.current.cursor.current().id]);
  await press("MFD", "ENT"); // time kept
  await press("MFD", "ENT"); // date kept
  const c = await cur();
  await press("MFD", "ENT");
  const comp = await mfd((m) => m.current.raimState);
  await ev(() => nxi.advance(4));
  const done = await mfd((m) => m.current.raimState);
  await press("MFD", "FMS_PUSH");
  return expect("softkeys", k.slice(3, 8), ["GPS1", "GPS2", "", "RAIM", "SBAS"]) ?? expect("first field", first, "rwpt") ?? expect("window", win, true) ?? expect("waypoint", w, ["KSEA", "arvTime"]) ?? expect("on compute", c, "compute") ?? expect("computing", comp, "computing") ?? expect("done", done, "done");
});
await check("p19 RAIM at present position from the Page Menu", async () => {
  await press("MFD", "FMS_PUSH");
  await press("MFD", "MENU");
  const items = await mfd((m) => m.menu.items.map((i) => i.label));
  await turn("MFD", "FMS_INNER", 2);
  await press("MFD", "ENT");
  await press("MFD", "ENT");
  const p = await mfd((m) => [!!m.current.raimPpos, m.current.cursor.current().id]);
  await press("MFD", "FMS_PUSH");
  return expect("menu", items.includes("Set WPT to Present Position"), true) ?? expect("ppos", p, [true, "arvTime"]);
});
await check("p20 SBAS: unchecking WAAS disables SBAS", async () => {
  await sk("MFD", "SBAS");
  await press("MFD", "FMS_PUSH");
  await turn("MFD", "FMS_OUTER", 2);
  await press("MFD", "ENT");
  const w = await sys((s) => s.settings.sys.sbas.waas);
  await press("MFD", "ENT");
  const w2 = await sys((s) => s.settings.sys.sbas.waas);
  await press("MFD", "FMS_PUSH");
  await sk("MFD", "RAIM");
  return expect("waas off/on", [w, w2], [false, true]);
});

// PG p11-13: System Status.
await check("p13 System Status softkeys and annunciator test", async () => {
  await toPage("Aux", "System Status");
  const k = await keys("MFD");
  await press("MFD", "MENU");
  const items = await mfd((m) => m.menu.items.map((i) => i.label));
  await press("MFD", "CLR");
  return expect("softkeys", [k[3], k[4], k[5], k[8]], ["LRU", "ARFRM", "MFD1 DB", "ANN Test"]) ?? expect("menu", items.includes("Enable Annunciator Test Mode"), true);
});

// PG p40-42: Utility.
await check("p40 generic timer: Dn, HH:MM:SS, Start?/Stop?/Reset?", async () => {
  await toPage("Aux", "Utility");
  await press("MFD", "FMS_PUSH");
  await turn("MFD", "FMS_INNER", 1);
  await turn("MFD", "FMS_INNER", 1);
  await press("MFD", "ENT"); // Dn, on to Start?
  const a = await mfd((m) => [m.current.st.genericUp, m.current.cursor.current().id]);
  await turn("MFD", "FMS_OUTER", 1); // the time
  await turn("MFD", "FMS_INNER", 1);
  await turn("MFD", "FMS_OUTER", 4); // seconds' tens
  await turn("MFD", "FMS_INNER", 1); // 00:00:10
  await press("MFD", "ENT");
  const t = await mfd((m) => m.current.st.genericS);
  await turn("MFD", "FMS_OUTER", -2); // Start?
  await press("MFD", "ENT");
  await ev(() => nxi.advance(4));
  const run = await mfd((m) => [m.current.st.genericState, Math.round(m.current.st.genericS)]);
  await ev(() => nxi.advance(8));
  const up = await mfd((m) => m.current.st.genericCountingUp);
  const msg = await keys("PFD");
  await press("MFD", "ENT"); // Stop?
  await press("MFD", "ENT"); // Reset?
  const r = await mfd((m) => [m.current.st.genericState, m.current.st.genericS]);
  await press("MFD", "FMS_PUSH");
  return expect("Dn", a, [false, "gstart"]) ?? expect("time", t, 10) ?? expect("running", run, ["Stop?", 6]) ?? expect("past zero counts up", up, true) ?? expect("TIMER EXPIRD", msg[11], "Message") ?? expect("reset", r, ["Start?", 0]);
});
await check("p41-42 scheduler: enter, periodic timer, delete with CLR/ENT", async () => {
  await press("MFD", "FMS_PUSH");
  await ev(() => nxi.app.mfd.current.cursor.goto("msg0"));
  for (const c of "OIL") await press("MFD", "CHAR_" + c);
  await press("MFD", "ENT");
  const m = await mfd((m) => [m.current.st.sched[0].msg, m.current.cursor.current().id]);
  await press("MFD", "ENT"); // on to Type
  await turn("MFD", "FMS_INNER", 1);
  await turn("MFD", "FMS_INNER", 1); // Periodic
  await press("MFD", "ENT");
  await turn("MFD", "FMS_INNER", 1);
  await turn("MFD", "FMS_OUTER", 4);
  await turn("MFD", "FMS_INNER", 1); // 000:01:00
  await press("MFD", "ENT");
  const e = await mfd((m) => [m.current.st.sched[0].type, m.current.st.sched[0].secs]);
  await ev(() => nxi.advance(61));
  const k = await keys("PFD");
  await ev(() => nxi.app.mfd.current.cursor.goto("msg0"));
  await press("MFD", "CLR");
  await press("MFD", "CLR");
  const kept = await mfd((m) => m.current.st.sched[0].msg);
  await press("MFD", "CLR");
  await press("MFD", "ENT");
  const gone = await mfd((m) => m.current.st.sched[0].msg);
  await press("MFD", "FMS_PUSH");
  return expect("message", m, ["OIL", "msg0"]) ?? expect("periodic", e, ["Periodic", 60]) ?? expect("SCHEDULER message", k[11], "Message") ?? expect("second CLR restores", kept, "OIL") ?? expect("ENT deletes", gone, "");
});

// PG p43: PFD Setup Menu.
await check("p43 PFD Setup Menu: arrowhead direction, Manual then intensity", async () => {
  await press("PFD", "MENU");
  const w = await ev(() => nxi.app.pfd.window?.id);
  await turn("PFD", "FMS_OUTER", -1); // PFD Display label
  await turn("PFD", "FMS_INNER", -1); // against the arrowhead: stays Display
  await turn("PFD", "FMS_INNER", 1); // PFD Key
  await turn("PFD", "FMS_OUTER", 1);
  await turn("PFD", "FMS_INNER", 1); // Manual
  await press("PFD", "ENT");
  await turn("PFD", "FMS_INNER", -10);
  const lvl = await ev(() => nxi.app.sys.ext.keyBacklight.PFD);
  await press("PFD", "MENU");
  const closed = await ev(() => nxi.app.pfd.window?.id ?? null);
  return expect("opens", w, "menu") ?? expect("key level", Math.round(lvl * 100), 30) ?? expect("MENU closes", closed, null);
});
await check("p26 No Options over the PFD Nearest window", async () => {
  await sk("PFD", "Nearest");
  await press("PFD", "MENU");
  const n = await ev(() => nxi.app.pfd.noOptions?.items.length);
  await press("PFD", "CLR");
  const w = await ev(() => [nxi.app.pfd.window?.id, !!nxi.app.pfd.noOptions]);
  await press("PFD", "CLR");
  return expect("No Options", n, 0) ?? expect("window kept", w, ["nrst", false]);
});

// Appendix A: warning softkey annunciation, acknowledgement, Alerts inverse.
await check("p446 warning: flashing Warning softkey, then Alerts", async () => {
  // Acknowledge and close what the earlier checks left (TIMER EXPIRD, SCHEDULER 1).
  await press("PFD", "SK12");
  await press("PFD", "SK12");
  await ev(() => (nxi.app.sys.ext.engHigh = { oil: true }, nxi.advance(2)));
  const k1 = (await keys("PFD"))[11];
  await sk("PFD", "Warning");
  const w = await ev(() => nxi.app.pfd.window?.id);
  const k2 = (await keys("PFD"))[11];
  await sk("PFD", "Alerts");
  await ev(() => (nxi.app.sys.ext.engHigh = {}, nxi.advance(2)));
  return expect("annunciation", k1, "Warning") ?? expect("window", w, "alerts") ?? expect("label after", k2, "Alerts");
});

// Appendix B: database update from the bottom card.
await check("p461 database update: sync, arrows, active after a power cycle", async () => {
  await ev(() => {
    const c = JSON.parse(localStorage.getItem("nxi.sdcard.v1") || "{}");
    c.dbCard = true;
    localStorage.setItem("nxi.sdcard.v1", JSON.stringify(c));
    nxi.app.sys.ext.dbCardChanged?.(true);
    nxi.advance(100);
  });
  await toPage("Aux", "Databases");
  const phase = await mfd((m) => m.current.upd.phase);
  // The synchronized standby databases are marked to become active (the cyan arrows).
  const before = await ev(() => nxi.app.mfd.current.activate.size);
  // Card out, power off and on, acknowledge the power-up page.
  await ev(() => {
    const c = JSON.parse(localStorage.getItem("nxi.sdcard.v1") || "{}");
    c.dbCard = false;
    localStorage.setItem("nxi.sdcard.v1", JSON.stringify(c));
    nxi.app.sys.ext.dbCardChanged?.(false);
    nxi.app.sys.sim.set("SBattery", 0);
    nxi.advance(5);
    nxi.app.sys.sim.set("SBattery", 1);
    nxi.advance(20);
  });
  const pu = await ev(() => nxi.app.mfd.startup?.active?.() ?? false);
  await press("MFD", "ENT");
  const nav = await ev(() => Object.keys(nxi.app.sys.ext.dbOverrides ?? {}).length);
  return expect("sync", phase, "done") ?? expect("arrowed", before > 0, true) ?? expect("power-up page", pu, true) ?? expect("databases switched", nav > 0, true);
});

await browser.close();
if (failures.length) {
  console.log(`${failures.length} system procedure check(s) failed`);
  process.exit(1);
}
console.log("All system procedure checks passed.");
