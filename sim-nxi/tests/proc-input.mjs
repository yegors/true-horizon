// The computer's own input on the panel: typing into the entry fields from the keyboard, and the
// mouse wheel on the knobs. Real key presses and wheel events through the page (not the scripting
// API), so the routing (the display last used, the flight keys a field takes) is what is tested.
//
//   node sim-nxi/tests/proc-input.mjs http://127.0.0.1:8001/g1000nxi-sim/
import { launch } from "../tools/browser.mjs";

const base = process.argv[2] ?? "http://127.0.0.1:8001/g1000nxi-sim/";
const browser = await launch();
const page = await browser.newPage({ viewport: { width: 1800, height: 760 } });
const errors = [];
page.on("pageerror", (e) => errors.push(e.stack ?? String(e)));
await page.goto(base + (base.includes("?") ? "&" : "?") + "utc=2026-12-10T20:00:00Z");
await page.waitForFunction(() => window.nxi, null, { timeout: 30000 });

const out = [];
const check = (name, ok, detail = "") => out.push({ name, ok: !!ok, detail: String(detail) });
const ev = (f, a) => page.evaluate(f, a);
const fresh = () =>
  ev(() => {
    const nxi = window.nxi, app = nxi.app;
    nxi.manualClock(true);
    nxi.scenario("cruise-5500");
    nxi.advance(3);
    app.pfd.closeWindow();
    app.mfd.modal = null;
  });
const gdu = (d) => page.locator(".gdu").nth(d === "PFD" ? 0 : 1);
// The pointer on a display's screen makes it the one typed into.
const hoverScreen = async (d) => {
  const b = await gdu(d).locator(".screen").boundingBox();
  await page.mouse.move(b.x + b.width / 2, b.y + b.height / 2);
};
const directIdent = (d) =>
  ev((d) => {
    const app = window.nxi.app;
    const w = d === "PFD" ? app.pfd.window : app.mfd.modal;
    const e = w?.direct?.entry;
    return e?.edit?.editing ? e.edit.shown() : null;
  }, d);
const activeIdent = () => ev(() => window.nxi.app.sys.fms.active?.ident ?? null);

// ---- Typing an identifier into the PFD's Direct-to window.
await fresh();
await hoverScreen("PFD");
await ev(() => window.nxi.press("PFD", "DIRECT"));
await page.keyboard.type("kolm");
check("PFD Direct-to: typed letters spell the identifier", (await directIdent("PFD")) === "KOLM", await directIdent("PFD"));
await page.keyboard.press("Backspace");
check("Backspace steps back a character", ((await directIdent("PFD")) ?? "").startsWith("KOL"), await directIdent("PFD"));
await page.keyboard.type("m");
await page.keyboard.press("Enter");
check("Enter is ENT: the cursor moves to Activate?", (await ev(() => window.nxi.app.pfd.window?.direct?.field)) === "activate", await ev(() => window.nxi.app.pfd.window?.direct?.field));
await page.keyboard.press("Enter");
check("Enter again activates direct to KOLM", (await activeIdent()) === "KOLM", await activeIdent());

// ---- The flight keys stay off while a field takes the letters (B is the brakes, C CWS).
await fresh();
await hoverScreen("PFD");
await ev(() => window.nxi.press("PFD", "DIRECT"));
await page.keyboard.down("KeyB");
await ev(() => window.nxi.advance(0.3));
const braking = await ev(() => window.nxi.keysHeld().includes("KeyB"));
await page.keyboard.up("KeyB");
check("B spells in a field, it does not brake", ((await directIdent("PFD")) ?? "").startsWith("B") && !braking, `${await directIdent("PFD")} brake=${braking}`);
await page.keyboard.press("Escape");
check("Escape is CLR: the edit is cancelled", (await directIdent("PFD")) === null, await directIdent("PFD"));

// ---- Letters fall through to the flight keys when no field takes them.
await fresh();
await hoverScreen("MFD");
const pausedBefore = await ev(() => window.nxi.app.paused);
await page.keyboard.press("KeyP");
const pausedAfter = await ev(() => window.nxi.app.paused);
check("With no field open, P still pauses", pausedAfter !== pausedBefore, `${pausedBefore} -> ${pausedAfter}`);
if (pausedAfter) await page.keyboard.press("KeyP");

// ---- The MFD's Direct-to window, typed into with the pointer on the MFD.
await fresh();
await hoverScreen("MFD");
await ev(() => window.nxi.press("MFD", "DIRECT"));
await page.keyboard.type("KSEA");
check("MFD Direct-to: typed letters spell the identifier", (await directIdent("MFD")) === "KSEA", await directIdent("MFD"));
await page.keyboard.press("Enter");
await page.keyboard.press("Enter");
check("MFD: Enter, Enter activates direct to KSEA", (await activeIdent()) === "KSEA", await activeIdent());

// ---- Typing goes to the display whose field is open, wherever the pointer is.
await fresh();
await hoverScreen("MFD");
await ev(() => window.nxi.press("PFD", "DIRECT"));
await page.keyboard.type("KPAE");
check("Pointer on the MFD, PFD window open: the PFD's field takes the letters", (await directIdent("PFD")) === "KPAE", await directIdent("PFD"));

// ---- The mouse wheel on the FMS knob.
await fresh();
const knob = gdu("MFD").locator('[data-knob="FMS_OUTER"]');
const kb = await knob.boundingBox();
const cx = kb.x + kb.width / 2, cy = kb.y + kb.height / 2;
const page0 = await ev(() => window.nxi.state().mfdPage);
// The inner knob (the middle, outside the push area), one slow notch of a Mac mouse: a few pixels.
const innerR = (kb.width / (1 + 0.22 * 2) / 2) * 0.45;
await page.mouse.move(cx + innerR, cy);
await page.mouse.wheel(0, 4);
await page.waitForTimeout(250);
const page1 = await ev(() => window.nxi.state().mfdPage);
check("A slow 4 px wheel notch on the small knob turns it one detent (next page)", page1 !== page0, `${page0} -> ${page1}`);
await page.waitForTimeout(250);
await page.mouse.wheel(0, -4);
await page.waitForTimeout(250);
check("A notch the other way turns it back", (await ev(() => window.nxi.state().mfdPage)) === page0, await ev(() => window.nxi.state().mfdPage));
// A fast spin of a notched wheel (line-sized deltas 40 ms apart): one detent per notch.
await page.waitForTimeout(250);
const count = await ev(() => {
  let n = 0;
  const app = window.nxi.app, send = app.send.bind(app);
  app.send = (t, e) => {
    if (e.kind === "knob" && e.knob === "FMS_INNER") n++;
    return send(t, e);
  };
  window.__wheelCount = () => n;
  return 0;
});
for (let i = 0; i < 3; i++) {
  await page.mouse.wheel(0, 100);
  await page.waitForTimeout(40);
}
check("Three quick notches turn three detents", (await ev(() => window.__wheelCount())) === 3, await ev(() => window.__wheelCount()));
// A trackpad swipe: 20 events of 6 px, 16 ms apart (120 px): a handful of detents, not 20.
await page.waitForTimeout(300);
const n0 = await ev(() => window.__wheelCount());
for (let i = 0; i < 20; i++) {
  await page.mouse.wheel(0, 6);
  await page.waitForTimeout(16);
}
const swipe = (await ev(() => window.__wheelCount())) - n0;
check("A 120 px trackpad swipe turns a few detents", swipe >= 2 && swipe <= 6, swipe);
// The outer ring with the pointer on its edge.
await page.waitForTimeout(300);
await ev(() => {
  window.nxi.app.send = Object.getPrototypeOf(window.nxi.app).send.bind(window.nxi.app);
});
const groupBefore = await ev(() => window.nxi.app.mfd.current.group);
await page.mouse.move(cx + kb.width / 2 - 3, cy);
await page.mouse.wheel(0, 4);
await page.waitForTimeout(250);
check("A wheel notch on the outer ring turns the large knob (next page group)", (await ev(() => window.nxi.app.mfd.current.group)) !== groupBefore, `${groupBefore} -> ${await ev(() => window.nxi.app.mfd.current.group)}`);
void count;

await browser.close();
let failed = 0;
for (const c of out) {
  if (!c.ok) failed++;
  console.log(`${c.ok ? "PASS" : "FAIL"} ${c.name}${c.ok ? "" : "  [" + c.detail + "]"}`);
}
if (errors.length) {
  failed++;
  console.log("Page errors:\n" + errors.join("\n"));
}
console.log(failed ? `${failed} input check(s) failed.` : `All ${out.length} input checks passed.`);
process.exit(failed ? 1 : 0);
