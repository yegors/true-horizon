// The pilot's guide CNS and EIS procedures (DA40 NG NXi PG sections 3 and 4), driven through the
// bezels and the audio panel's keys only: COM/NAV tuning, the transponder softkeys and FMS knob code
// entry, the ADF/DME window, the audio panel's keys (MIC, split COM, PLAY single and double press,
// MKR/MUTE states, MAN SQ and the PILOT/PASS knob), the Engine page fuel softkeys and COM spacing.
//
//   node sim-nxi/tests/proc-cns.mjs http://127.0.0.1:8001/g1000nxi-sim/
import { launch } from "../tools/browser.mjs";

const base = process.argv[2] ?? "http://127.0.0.1:8001/g1000nxi-sim/";
const browser = await launch();
const page = await browser.newPage({ viewport: { width: 1800, height: 1000 } });
const errors = [];
page.on("pageerror", (e) => errors.push(e.stack ?? String(e)));
await page.goto(base + (base.includes("?") ? "&" : "?") + "utc=2026-12-10T20:00:00Z&scenario=cruise-5500");
await page.waitForFunction(() => window.nxi && window.nxi.state, null, { timeout: 30000 });
await page.evaluate(() => {
  nxi.manualClock(true);
  nxi.advance(3);
  // The audio panel's keys and knob, pressed as the mouse does.
  window.gma = (k) => document.querySelector(`.gkey[title="${k}"]`).dispatchEvent(new MouseEvent("mousedown", { bubbles: true }));
  window.gmaPush = () => {
    const e = document.querySelector(".gma .knob"), b = e.getBoundingClientRect();
    e.dispatchEvent(new MouseEvent("mousedown", { bubbles: true, clientX: b.x + b.width / 2, clientY: b.y + b.height / 2 }));
  };
});

const failures = [];
const check = (name, ok, got) => {
  console.log(`${ok ? "ok  " : "FAIL"} ${name}${ok ? "" : ": " + JSON.stringify(got)}`);
  if (!ok) failures.push(name);
};
const ev = (fn, arg) => page.evaluate(fn, arg);
const press = (d, k) => ev(([d, k]) => nxi.press(d, k), [d, k]);
const turn = (d, k, n) => ev(([d, k, n]) => nxi.turn(d, k, n), [d, k, n]);
const sk = (d, l) => ev(([d, l]) => { nxi.draw(); nxi.softkey(d, l); }, [d, l]);
const adv = (s) => ev((s) => nxi.advance(s), s);
const radios = () => ev(() => nxi.app.sys.radios);
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));

// ---- COM and NAV manual tuning (PG p103, p108) ----------------------------------------------------
await turn("PFD", "COM_OUTER", 2);
await turn("PFD", "COM_INNER", 3);
let r = await radios();
check("COM: outer MHz, inner 25 kHz into the standby", Math.abs(r.com[0].standby - 123.975) < 1e-6, r.com[0].standby);
await press("PFD", "COM_SWAP");
r = await radios();
check("COM: transfer key swaps", Math.abs(r.com[0].active - 123.975) < 1e-6 && Math.abs(r.com[0].standby - 118.3) < 1e-6, r.com[0]);
await press("MFD", "COM_PUSH");
await turn("MFD", "COM_VOL", 5);
r = await radios();
check("COM: knob push moves the tuning box; the volume knob sets that radio", r.comTuned === 1 && r.com[1].volume === 60 && r.com[0].volume === 50, [r.comTuned, r.com[1].volume]);
await press("PFD", "COM_VOL_PUSH");
check("COM: VOL push turns the automatic squelch off", (await radios()).com[1].squelchOff === true, null);
await press("PFD", "COM_SWAP_HOLD");
r = await radios();
check("COM: transfer key held 2 s tunes 121.500 active", Math.abs(r.com[1].active - 121.5) < 1e-6, r.com[1]);
await press("PFD", "COM_PUSH");
await turn("PFD", "NAV_OUTER", 1);
await turn("PFD", "NAV_INNER", 1);
await press("PFD", "NAV_SWAP");
r = await radios();
check("NAV: outer MHz, inner 50 kHz, transfer", Math.abs(r.nav[0].active - 117.85) < 1e-6, r.nav[0]);
await press("PFD", "NAV_VOL_PUSH");
await press("PFD", "NAV_PUSH");
r = await radios();
check("NAV: VOL/ID push sets the ID of the tuned NAV; knob push moves the box", r.nav[0].ident && !r.nav[1].ident && r.navTuned === 1, [r.nav[0].ident, r.navTuned]);
await sk("PFD", "CDI");
r = await radios();
check("NAV: CDI to NAV1 puts the tuning box on NAV1 (PG p108)", r.navTuned === 0, r.navTuned);
await sk("PFD", "CDI");
await sk("PFD", "CDI");

// ---- Transponder (PG p116-119) ----------------------------------------------------------------------
await sk("PFD", "XPDR");
await sk("PFD", "Standby");
check("XPDR: Standby", (await radios()).xpdrMode === "STBY", null);
await sk("PFD", "ALT");
await sk("PFD", "Code");
for (const d of ["4", "5"]) await sk("PFD", d);
await sk("PFD", "BKSP");
for (const d of ["6", "2", "1"]) await sk("PFD", d);
check("XPDR: code entry with BKSP, not live until 5 s", (await radios()).xpdrCode === 1200 && (await radios()).xpdrEntry === "4621", (await radios()).xpdrEntry);
await adv(5.5);
check("XPDR: the code goes live 5 s after the fourth digit", (await radios()).xpdrCode === 4621, (await radios()).xpdrCode);
await sk("PFD", "XPDR");
await sk("PFD", "VFR");
check("XPDR: VFR puts 1200", (await radios()).xpdrCode === 1200, null);
await sk("PFD", "VFR");
check("XPDR: VFR again restores the code", (await radios()).xpdrCode === 4621, null);
await sk("PFD", "Code");
await turn("PFD", "FMS_INNER", 1); // starts the entry at the present code: 46
await turn("PFD", "FMS_INNER", 3); // 51
await turn("PFD", "FMS_OUTER", 1);
await turn("PFD", "FMS_INNER", 5);
await press("PFD", "ENT");
check("XPDR: code entry with the FMS knob", (await radios()).xpdrCode === 5126, (await radios()).xpdrCode);
await sk("PFD", "Ident");
check("XPDR: Ident", await ev(() => nxi.state().cns.xpdr.ident), null);

// ---- ADF/DME window (PG p112-115) ------------------------------------------------------------------
await sk("PFD", "ADF/DME");
await turn("PFD", "FMS_INNER", 1); // starts the entry on the thousands
await turn("PFD", "FMS_INNER", 1); // 1
await turn("PFD", "FMS_OUTER", 1);
await turn("PFD", "FMS_INNER", 3); // 1490
await turn("PFD", "FMS_OUTER", 1);
await turn("PFD", "FMS_INNER", -4); // 1450
await press("PFD", "ENT");
check("ADF: standby entered digit by digit", (await radios()).adfStandby === 1450, (await radios()).adfStandby);
await press("PFD", "ENT");
check("ADF: ENT again transfers", (await radios()).adfActive === 1450, (await radios()).adfActive);
await turn("PFD", "FMS_INNER", 2);
await press("PFD", "CLR");
check("ADF: CLR during an entry restores the old standby", (await radios()).adfStandby === 1799.5, (await radios()).adfStandby);
await turn("PFD", "FMS_OUTER", 1);
await turn("PFD", "FMS_INNER", 1);
await turn("PFD", "FMS_OUTER", 1);
await turn("PFD", "FMS_INNER", -1);
r = await radios();
check("ADF: mode and volume (1 % a click)", r.adfMode === "ADF/BFO" && r.adfVolume === 49, [r.adfMode, r.adfVolume]);
await turn("PFD", "FMS_OUTER", 1);
await turn("PFD", "FMS_INNER", 1); // opens the list on NAV1
await turn("PFD", "FMS_INNER", 1);
await press("PFD", "FMS_PUSH");
check("DME: FMS push cancels the list", (await radios()).dmeMode === "NAV1", null);
await press("PFD", "FMS_PUSH");
await turn("PFD", "FMS_OUTER", 5);
await turn("PFD", "FMS_INNER", 1);
await turn("PFD", "FMS_INNER", 1);
await press("PFD", "ENT");
check("DME: the list and ENT select NAV2", (await radios()).dmeMode === "NAV2", (await radios()).dmeMode);
await sk("PFD", "ADF/DME");

// ---- Audio panel (PG p100-101, p121-123) ----------------------------------------------------------
await page.evaluate(() => gma("COM2"));
await page.evaluate(() => gma("COM2 MIC"));
r = await radios();
check("GMA: COM2 MIC selects COM2 to transmit and hear; COM1 no longer heard", r.comMic === 1 && r.comListen[1] && !r.comListen[0] && r.comTuned === 1, [r.comMic, r.comListen]);
await page.evaluate(() => gma("COM2"));
check("GMA: the MIC radio's receiver cannot be deselected", (await radios()).comListen[1], null);
await page.evaluate(() => gma("COM 1/2"));
r = await radios();
check("GMA: split COM, pilot on COM1, both heard", r.split && r.comMic === 0 && r.comListen[0] && r.comListen[1], null);
await page.evaluate(() => gma("COM 1/2"));
r = await radios();
check("GMA: split off restores COM2 MIC", !r.split && r.comMic === 1, [r.split, r.comMic]);
await page.evaluate(() => gma("COM1 MIC"));
await page.evaluate(() => gma("PLAY"));
check("GMA: PLAY plays the newest block", (await radios()).playing, null);
await page.evaluate(() => { gma("PLAY"); gma("PLAY"); });
r = await radios();
check("GMA: PLAY twice within 0.5 s plays the block before", r.playing && r.playBlock === 1, [r.playing, r.playBlock]);
await page.evaluate(() => gma("PLAY"));
await sleep(650);
await adv(0.1);
check("GMA: a single PLAY press during play stops it", !(await radios()).playing, null);
await page.evaluate(() => gma("PLAY"));
await page.evaluate(() => gma("MKR MUTE"));
r = await radios();
check("GMA: MKR/MUTE stops play, marker audio unchanged", !r.playing && r.markerAudio === "on", [r.playing, r.markerAudio]);
await page.evaluate(() => { nxi.app.sys.nav.marker.kind = "O"; gma("MKR MUTE"); });
check("GMA: MKR/MUTE during a marker mutes it", (await radios()).markerAudio === "muted", null);
await page.evaluate(() => { nxi.app.sys.nav.marker.kind = "O"; gma("MKR MUTE"); });
check("GMA: MKR/MUTE again while muted deselects", (await radios()).markerAudio === "off", null);
await page.evaluate(() => { nxi.app.sys.nav.marker.kind = null; gma("MKR MUTE"); });
check("GMA: MKR/MUTE with no marker selects", (await radios()).markerAudio === "on", null);
await page.evaluate(() => gmaPush());
check("GMA: PILOT/PASS push does nothing with automatic squelch", !(await radios()).icsKnobSq, null);
await page.evaluate(() => { gma("MAN SQ"); gmaPush(); });
check("GMA: with MAN SQ the push selects squelch", (await radios()).icsKnobSq, null);
await page.evaluate(() => gma("MAN SQ"));
check("GMA: MAN SQ off returns the knob to volume", !(await radios()).icsKnobSq, null);

// ---- Engine page (PG p92-94) ---------------------------------------------------------------------
await sk("MFD", "Engine");
await sk("MFD", "DEC Fuel");
await sk("MFD", "DEC Fuel");
let t = await ev(() => nxi.state().cns.engine.totaliser);
check("EIS: DEC Fuel takes 1 gal a press", t.remain === 26, t);
await sk("MFD", "RST Fuel");
t = await ev(() => nxi.state().cns.engine.totaliser);
check("EIS: RST Fuel fills the totaliser and zeroes the used", t.remain === 28 && t.used === 0, t);
await sk("MFD", "Engine");
check("EIS: Engine again leaves the page", !(await ev(() => nxi.state().mfdPage)).startsWith("EIS"), null);

await browser.close();
if (errors.length) {
  console.log("page errors:\n" + errors.join("\n"));
  failures.push("page errors");
}
if (failures.length) {
  console.log(`${failures.length} CNS checks failed`);
  process.exit(1);
}
console.log("All CNS procedure checks passed.");
