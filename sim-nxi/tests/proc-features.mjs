// The Additional Features procedures of the pilot's guide (PG Section 8), driven through the bezel:
// text entry with the FMS knobs (contacts, SMS), the checklist ENT flow, the XM Radio channel cursor,
// the chart softkeys and their 45 s revert, Charts from the FPL and NRST pages, and the flight data log.
//
//   node sim-nxi/tests/proc-features.mjs http://127.0.0.1:8001/g1000nxi-sim/
import { launch } from "../tools/browser.mjs";

const base = process.argv[2] ?? "http://127.0.0.1:8001/g1000nxi-sim/";
const browser = await launch();
const page = await browser.newPage({ viewport: { width: 1800, height: 760 } });
const errors = [];
page.on("pageerror", (e) => errors.push(e.stack ?? String(e)));
await page.goto(base + (base.includes("?") ? "&" : "?") + "scenario=kbfi-runway&utc=2026-12-10T20:00:00Z");
await page.waitForFunction(() => window.nxi && window.nxi.state, null, { timeout: 30000 });
await page.evaluate(() => {
  window.nxi.manualClock(true);
  window.nxi.advance(3);
});

const failures = [];
const check = (name, ok, detail = "") => {
  console.log(`${ok ? "ok  " : "FAIL"} ${name}${ok ? "" : "  " + detail}`);
  if (!ok) failures.push(name);
};
// Bezel steps; the softkeys follow the page at each draw.
const press = (k) => page.evaluate((k) => (nxi.press("MFD", k), nxi.draw()), k);
const turn = (k, n) => page.evaluate(([k, n]) => (nxi.turn("MFD", k, n), nxi.draw()), [k, n]);
const sk = (l) => page.evaluate((l) => (nxi.softkey("MFD", l), nxi.draw()), l);
const keys = () => page.evaluate(() => nxi.softkeys("MFD"));
const ev = (f, a) => page.evaluate(f, a);
const show = (name) => ev((n) => {
  const m = nxi.app.mfd;
  m.show(m.pages.find((p) => p.name === n));
  m.groupWindowUntil = 0;
  nxi.draw();
}, name);
const cur = () => ev(() => nxi.app.mfd.current.name);

// ---- Contacts: a new contact spelled with the knobs (PG p420, Fig 8-25) ----
await show("Satellite Phone");
await ev(() => nxi.app.mfd.current.setView("phone"));
await press("FMS_PUSH");
const nContacts = await ev(() => nxi.app.sys.ext.connext.contacts.length);
await turn("FMS_INNER", nContacts); // to New Entry
await press("ENT");
let st = await ev(() => { const e = nxi.app.mfd.current.edit; return e && { field: e.field }; });
check("contact: ENT on New Entry opens the Name field", st && st.field === 0, JSON.stringify(st));
// Small knob: A, spin to C; large knob right; small knob: A, B.
await turn("FMS_INNER", 1);
await turn("FMS_INNER", 2);
await turn("FMS_OUTER", 1);
await turn("FMS_INNER", 1);
await turn("FMS_INNER", 1);
await press("ENT"); // to Phone Number
await press("CHAR_6");
await press("CHAR_0");
await press("CHAR_4");
await press("ENT"); // to Email
await press("ENT"); // to Save
st = await ev(() => { const p = nxi.app.mfd.current; return p.edit && { field: p.edit.field, name: p.editValue(0), phone: p.editValue(1) }; });
check("contact: knobs spell the name, ENT steps to Save", st && st.name === "CB" && st.phone === "604" && st.field === 3, JSON.stringify(st));
await press("ENT");
const saved = await ev(() => nxi.app.sys.ext.connext.contacts.map((c) => c.name + ":" + c.phone));
check("contact: Save adds it", saved.includes("CB:604"), JSON.stringify(saved));

// ---- SMS: the draft window, To and Message with the knobs and keys (PG p429-430, Fig 8-35) ----
await ev(() => nxi.app.mfd.current.setView("sms"));
await press("FMS_PUSH");
await press("FMS_PUSH");
await sk("New");
st = await ev(() => { const p = nxi.app.mfd.current; return p.draft && { focus: p.draft.focus }; });
check("sms: New opens the draft in To", st && st.focus === "to", JSON.stringify(st));
await sk("Numbers");
for (const d of ["6", "0", "4"]) await sk(d);
await sk("Back");
await press("ENT");
st = await ev(() => { const p = nxi.app.mfd.current; return { focus: p.draft.focus, to: p.dv(p.draft, "to") }; });
check("sms: number softkeys fill To, ENT moves to Message", st.focus === "msg" && st.to === "604", JSON.stringify(st));
// "HI": small knob H (A + 7), large knob right, small knob I (A + 8).
await turn("FMS_INNER", 1);
await turn("FMS_INNER", 7);
await turn("FMS_OUTER", 1);
await turn("FMS_INNER", 9);
st = await ev(() => { const p = nxi.app.mfd.current; return p.dv(p.draft, "msg"); });
check("sms: the small knob spells, the large knob moves", st === "HI", JSON.stringify(st));
await press("ENT");
const k1 = await keys();
check("sms: Send, Delete, Save, Cancel, Numbers, Symbols, Predefined, Caps Lock", k1[3] === "Send" && k1[5] === "Save" && k1[6] === "Cancel" && k1[8] === "Numbers" && k1[10] === "Predefined" && k1[11] === "Caps Lock", JSON.stringify(k1));
await sk("Send");
const out = await ev(() => nxi.app.sys.ext.connext.msgs.filter((m) => m.address === "604").map((m) => m.text));
check("sms: Send puts it in the outbox", out.includes("HI"), JSON.stringify(out));

// ---- Checklists: ENT checks and moves on, the last item to Go To Next Checklist? (PG p442) ----
await show("Navigation Map");
await sk("Checklist");
check("checklist: the Checklist softkey opens the page", (await cur()) === "Checklist");
st = await ev(() => { const c = nxi.app.mfd.current; return { sel: c.sel }; });
await press("ENT");
let st2 = await ev(() => { const c = nxi.app.mfd.current; return { sel: c.sel }; });
check("checklist: ENT checks the item and selects the next", st2.sel > st.sel, JSON.stringify([st, st2]));
await press("CLR");
await turn("FMS_INNER", -1);
await press("CLR");
st2 = await ev(() => { const c = nxi.app.mfd.current; const k = `${c.g}/${c.l}`; return [...(c.checked.get(k) ?? [])].length; });
check("checklist: CLR unchecks", st2 === 0, JSON.stringify(st2));
for (let i = 0; i < 60; i++) {
  const done = await ev(() => { const c = nxi.app.mfd.current; return c.sel >= c.rows().length; });
  if (done) break;
  await press("ENT");
}
const nextHl = await ev(() => { const c = nxi.app.mfd.current; const l = c.l; return { sel: c.sel, l }; });
await press("ENT");
const after = await ev(() => nxi.app.mfd.current.l);
check("checklist: ENT on Go To Next Checklist? opens the next", after === nextHl.l + 1, JSON.stringify([nextHl, after]));
await sk("EMER");
check("checklist: EMER opens the emergency group", await ev(() => nxi.app.mfd.current.inEmergency()));
await sk("Exit");
check("checklist: Exit returns to the page last viewed", (await cur()) === "Navigation Map", await cur());

// ---- XM Radio: FMS push puts the cursor on the active channel (PG p413) ----
await show("XM Radio");
await ev(() => { const p = nxi.app.mfd.current; if (p.info) p.info = false; });
await press("FMS_PUSH");
st = await ev(() => { const p = nxi.app.mfd.current; return { cursor: p.cursor, sel: p.sel, ch: nxi.app.sys.ext.xmRadio.ch, list: p.channels?.().map((c) => c.n) }; });
check("xm: the cursor opens on the active channel", st.cursor && (!st.list || st.list[st.sel] === st.ch), JSON.stringify({ ...st, list: undefined }));
await turn("FMS_OUTER", 1);
await press("ENT");
const ch2 = await ev(() => nxi.app.sys.ext.xmRadio.ch);
check("xm: large knob then ENT tunes the next channel", ch2 !== st.ch, `${st.ch} -> ${ch2}`);
await press("FMS_PUSH");

// ---- Charts (PG p404-406) ----
await show("Active Flight Plan");
await sk("Charts");
check("charts: Charts from the FPL page opens Airport Information", (await cur()) === "Airport Information");
let k = await keys();
check("charts: CHRT Opt, Chart, Info, DP, STAR, APR, WX, NOTAM, Go Back", JSON.stringify(k.slice(2, 11)) === JSON.stringify(["CHRT Opt", "Chart", "Info", "DP", "STAR", "APR", "WX", "NOTAM", "Go Back"]), JSON.stringify(k));
await sk("CHRT Opt");
k = await keys();
check("charts: All, Fit WDTH, Full SCN, Back", k[2] === "All" && k[7] === "Fit WDTH" && k[8] === "Full SCN" && k[10] === "Back", JSON.stringify(k));
await ev(() => { nxi.app.mfd.lastSoftkeyAt -= 46000; nxi.draw(); nxi.draw(); });
k = await keys();
check("charts: 45 s without a softkey reverts to the chart keys", k[2] === "CHRT Opt", JSON.stringify(k));
await sk("Go Back");
check("charts: Go Back returns to the FPL page", (await cur()) === "Active Flight Plan", await cur());
await ev(() => (nxi.app.sys.ext.openCharts("S36"), nxi.draw()));
const none = await ev(() => nxi.app.mfd.current.chartView.chart);
check("charts: an airport without charts has none (No Available Charts)", none === null, JSON.stringify(none));
await sk("Go Back");

// ---- Flight data logging (PG p415-416) ----
await ev(() => nxi.advance(40));
const log = await ev(() => {
  const l = nxi.app.sys.ext.dataLog;
  const card = JSON.parse(localStorage.getItem("nxi.sdcard.v1"));
  const f = card.files.find((x) => x.name === l.file);
  return { file: l.file, status: l.status(), rows: f ? f.text.trim().split("\n").length - 1 : 0 };
});
check("logging: log_YYMMDD_HHMMSS_<apt>.csv on the card", /^log_\d{6}_\d{6}_[A-Z0-9]*\.csv$/.test(log.file ?? "") && log.rows >= 20, JSON.stringify(log));
check("logging: Utility status LOGGING DATA", log.status === "LOGGING DATA", log.status);

check("no page errors", errors.length === 0, errors.join("\n"));
await browser.close();
if (failures.length) {
  console.log(`${failures.length} checks failed`);
  process.exit(1);
}
console.log("All Additional Features checks passed.");
