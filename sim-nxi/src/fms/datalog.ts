// Flight data logging (PG p415-416): with a card in the MFD's top slot, a new .csv file is started
// at each power-up, named log_YYMMDD_HHMMSS_<nearest airport>.csv (local date and time), and one row
// is written every second while the MFD is on. The Aux - Utility page shows the status.
// The card lives in localStorage, so rows are buffered and written in batches, and the oldest logs
// are dropped to keep the card's store small. [EST: the card size]
import type { App } from "../app";
import { cardInserted, putFile, removeFile, fileNames, fileText } from "./sdcard";

const FLUSH_S = 30;
const MAX_LOG_CHARS = 1_500_000; // all the logs on the card together

const COLUMNS = [
  "Local Date", "Local Time", "UTC Offset", "Latitude", "Longitude", "Mag Var", "Active WPT", "Active WPT Dis (nm)", "Active WPT Brg",
  "Baro Alt (ft)", "Altimeter (inHg)", "GPS Alt (ft)", "OAT (C)", "IAS (kt)", "TAS (kt)", "Gnd Speed (kt)", "Vertical Speed (fpm)",
  "Pitch (deg)", "Roll (deg)", "Heading (deg mag)", "Gnd Trk (deg mag)", "Lat Accel (g)", "Normal Accel (g)",
  "HSI Source", "CDI Deflection", "GPS Fix", "COM1 (MHz)", "COM2 (MHz)", "NAV1 (MHz)", "NAV2 (MHz)",
  "AFCS On", "AFCS Roll Mode", "AFCS Pitch Mode", "Roll Cmd (deg)", "Pitch Cmd (deg)",
  "Engine Speed (rpm)", "Power (%)", "Fuel Flow (gph)", "Oil Temp", "Oil Press", "Left Fuel Qty (gal)", "Right Fuel Qty (gal)", "Volts", "Amps",
];

const p2 = (n: number) => String(n).padStart(2, "0");

export class FlightDataLogger {
  file: string | null = null;
  private rows: string[] = [];
  private acc = 0;
  private sinceFlush = 0;
  private wasOn = false;

  constructor(private app: App) {}

  // The status the Aux - Utility page shows.
  status(): "NO CARD" | "LOGGING DATA" | "" {
    if (!cardInserted()) return "NO CARD";
    return this.file ? "LOGGING DATA" : "";
  }

  private local() {
    const s = this.app.sys;
    const off = s.settings.sys.timeOffsetMin ?? 0;
    const t = new Date(s.time.utc.getTime() + off * 60000);
    return { t, off };
  }

  private start() {
    const s = this.app.sys;
    const { t } = this.local();
    const near = (s.ext.nearestAirports?.(1) as { item?: { ident?: string } }[] | undefined)?.[0]?.item?.ident ?? "";
    const yy = p2(t.getUTCFullYear() % 100), mo = p2(t.getUTCMonth() + 1), dd = p2(t.getUTCDate());
    this.file = `log_${yy}${mo}${dd}_${p2(t.getUTCHours())}${p2(t.getUTCMinutes())}${p2(t.getUTCSeconds())}_${near}.csv`;
    this.rows = [];
    this.acc = 0;
    this.sinceFlush = 0;
    this.trim(COLUMNS.join(",").length);
    putFile(this.file, COLUMNS.join(",") + "\n");
  }

  private row(): string {
    const s = this.app.sys;
    const sen = s.sensors;
    const g = s.fms.guidance;
    const { t, off } = this.local();
    const eng = (s.ext as { engine?: { r: Record<string, number | boolean> } }).engine?.r;
    const ann = s.afcs.ann;
    const r = s.radios;
    const f = (v: number | undefined, d = 1) => (v === undefined || !isFinite(v) ? "" : v.toFixed(d));
    const sign = off < 0 ? "-" : "+";
    const cdi = (s.ext as { cdiDeflection?: number }).cdiDeflection;
    return [
      `${t.getUTCFullYear()}-${p2(t.getUTCMonth() + 1)}-${p2(t.getUTCDate())}`,
      `${p2(t.getUTCHours())}:${p2(t.getUTCMinutes())}:${p2(t.getUTCSeconds())}`,
      `${sign}${p2(Math.floor(Math.abs(off) / 60))}:${p2(Math.abs(off) % 60)}`,
      sen.gps.valid ? sen.gps.lat.toFixed(6) : "",
      sen.gps.valid ? sen.gps.lon.toFixed(6) : "",
      f(sen.gps.magVar),
      g.active ? g.toIdent ?? "" : "",
      g.active ? f(g.dis, 2) : "",
      g.active ? f(g.brg, 0) : "",
      sen.air.valid ? f(sen.air.alt, 0) : "",
      f((sen as unknown as { baro?: number }).baro, 2),
      sen.gps.valid ? f(sen.gps.altFt, 0) : "",
      f(sen.air.oat, 1),
      sen.air.valid ? f(sen.air.ias, 1) : "",
      sen.air.valid ? f(sen.air.tas, 1) : "",
      sen.gps.valid ? f(sen.gps.gs, 1) : "",
      sen.air.valid ? f(sen.air.vs, 0) : "",
      sen.att.valid ? f(sen.att.pitch, 2) : "",
      sen.att.valid ? f(sen.att.roll, 2) : "",
      sen.att.headingValid ? f(sen.att.heading, 1) : "",
      sen.gps.valid ? f(sen.gps.trackMag, 1) : "",
      f(sen.att.slip, 3),
      f(sen.att.load, 3),
      s.cdi.source,
      f(cdi, 2),
      !sen.gps.valid ? "NoFix" : sen.gps.sbas ? "3DDiff" : "3D",
      f(r.com[0]?.active, 3),
      f(r.com[1]?.active, 3),
      f(r.nav[0]?.active, 2),
      f(r.nav[1]?.active, 2),
      ann.apState === "on" || ann.fdOn ? "1" : "0",
      ann.lateralActive,
      ann.verticalActive,
      s.afcs.fdCommand ? f(s.afcs.fdCommand.roll, 2) : "",
      s.afcs.fdCommand ? f(s.afcs.fdCommand.pitch, 2) : "",
      eng?.ecuValid ? f(eng.rpm as number, 0) : "",
      eng?.ecuValid ? f(eng.load as number, 0) : "",
      eng?.ecuValid ? f(eng.fuelFlow as number, 2) : "",
      eng?.ecuValid ? f(eng.oilTemp as number, 0) : "",
      eng?.ecuValid ? f(eng.oilPress as number, 1) : "",
      eng?.airframeValid ? f(eng.fuelQtyL as number, 1) : "",
      eng?.airframeValid ? f(eng.fuelQtyR as number, 1) : "",
      eng?.airframeValid ? f(eng.volts as number, 1) : "",
      eng?.airframeValid ? f(eng.amps as number, 1) : "",
    ].join(",");
  }

  // Oldest logs go first when the card's store would pass its size.
  private trim(adding: number) {
    const logs = fileNames().filter((n) => /^log_.*\.csv$/.test(n)).sort();
    let total = logs.reduce((a, n) => a + (fileText(n)?.length ?? 0), 0) + adding;
    for (const n of logs) {
      if (total <= MAX_LOG_CHARS || n === this.file) break;
      total -= fileText(n)?.length ?? 0;
      removeFile(n);
    }
    return total <= MAX_LOG_CHARS;
  }

  flush() {
    if (!this.file || !this.rows.length) return;
    const add = this.rows.join("\n") + "\n";
    this.rows = [];
    if (!cardInserted()) return;
    if (!this.trim(add.length)) return; // the card is full: the file stops growing
    putFile(this.file, (fileText(this.file) ?? COLUMNS.join(",") + "\n") + add);
  }

  update(dt: number) {
    const s = this.app.sys;
    const on = !!s.power.mfdReady && !!(s.power.mainBus ?? s.power.avionics);
    if (on && !this.wasOn && cardInserted()) this.start();
    if (!on && this.wasOn) {
      this.flush();
      this.file = null;
    }
    this.wasOn = on;
    if (!on || !this.file) return;
    if (!cardInserted()) {
      // The card pulled: logging stops until the next power-up with a card.
      this.rows = [];
      this.file = null;
      return;
    }
    this.acc += dt;
    while (this.acc >= 1) {
      this.acc -= 1;
      this.rows.push(this.row());
    }
    this.sinceFlush += dt;
    if (this.sinceFlush >= FLUSH_S) {
      this.sinceFlush = 0;
      this.flush();
    }
  }
}
