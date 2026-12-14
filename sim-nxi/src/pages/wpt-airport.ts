// WPT - Airport Information, with the views its softkeys choose: Info 1 (airport, runways,
// frequencies), Info 2 (the airport directory), DP / STAR / APR (procedure information with a map
// preview, loadable from the page menu), WX (METAR and TAF), and the charts (FliteCharts).
import type { App } from "../app";
import type { Airport, Approach, Facility, Procedure } from "../nav/navdb";
import type { GduEvent } from "../gdu/events";
import type { Level } from "../gdu/softkeys";
import type { MfdPage } from "../mfd/mfd";
import { Menu } from "../gdu/menu";
import { InfoPage, key, mapOptKey, tune, Confirm } from "./base";
import { Field, optionField } from "./fields";
import { IdentEdit, addRecent, identField } from "./ident";
import { MapPane } from "./mappane";
import { Dropdown } from "./dropdown";
import { ChartCat, ChartEntry, ChartSetup, ChartView, chartCat, charts } from "./charts";
import { isShadow, FreqRow, RunwayPair, cityLine, directory, freqRows, fuelText, runwayPairs, timeZone } from "./aptdata";
import { approaches, drawApproachName, approachName, procRunways, procTransitions, sequence, sequenceRows, ProcKind } from "./proc";
import { Ctx, SIZE, line, rect, roundRect, text } from "../gdu/draw";
import { measure, fmtDate,
  UI, RIGHT, box, field, freqBox, airportSymbol, fmtLatPos, fmtLonPos, fmtAlt, regionName, titleCase, usage, valueUnit, scrollFirst, scrollbar, wrapText, option, pageBackground, longestRunway,
} from "./ui";
import { distance } from "../nav/geo";
import { buildApproach, buildArrival, buildDeparture } from "../fms/plan";

type View = "info1" | "info2" | "dp" | "star" | "apr" | "wx" | "chart";
interface ProcSel {
  proc: number;
  rwy: number;
  trans: number;
}

export class AirportPage extends InfoPage {
  apt: Airport | null = null;
  view: View = "info1";
  info: 1 | 2 = 1;
  ident: IdentEdit;
  nameEdit: IdentEdit;
  cityEdit: IdentEdit;
  rwy = 0;
  freqFirst = 0;
  dirFirst = 0;
  wxFirst = 0;
  private lastDefault = "";
  sel: Record<ProcKind, ProcSel> = { DP: { proc: 0, rwy: 0, trans: 0 }, STAR: { proc: 0, rwy: 0, trans: 0 }, APR: { proc: 0, rwy: 0, trans: 0 } };
  ddProc: Dropdown;
  ddRwy: Dropdown;
  ddTrans: Dropdown;
  // Charts.
  chartSetup: ChartSetup = { fullScreen: false, scheme: "Day", autoPercent: 5 };
  chartView: ChartView;
  chartCatSel: ChartCat = "info";
  chartIdx: Record<ChartCat, number> = { info: 0, dp: 0, star: 0, apr: 0 };
  ddChart: Dropdown;
  goBack: MfdPage | null = null;
  chartSetupOpen = false;
  setupCursor = 0;

  constructor(app: App) {
    super(app, "WPT", "Airport Information");
    this.ident = new IdentEdit(app.sys, ["airport"]);
    this.nameEdit = new IdentEdit(app.sys, ["airport"], "name");
    this.cityEdit = new IdentEdit(app.sys, ["airport"], "city");
    this.map = new MapPane(app.sys, "MFD_WPT", 1);
    this.ddProc = new Dropdown(() => this.procNames(), () => this.cur().proc, (i) => this.setProc(i));
    this.ddRwy = new Dropdown(() => this.rwyNames(), () => this.cur().rwy, (i) => (this.cur().rwy = i));
    this.ddTrans = new Dropdown(() => this.transNames(), () => this.cur().trans, (i) => (this.cur().trans = i));
    this.chartView = new ChartView(app.sys, this.chartSetup);
    this.ddChart = new Dropdown(() => this.chartList().map((c) => c.name), () => this.chartIdx[this.chartCatSel], (i) => this.selectChart(this.chartCatSel, i));
    try {
      const raw = localStorage.getItem("nxi-sim-chart-setup");
      if (raw) Object.assign(this.chartSetup, JSON.parse(raw));
    } catch {
      /* defaults */
    }
  }

  title() {
    switch (this.view) {
      case "info2":
        return "WPT – Airport Directory";
      case "dp":
        return "WPT – Departure Information";
      case "star":
        return "WPT – Arrival Information";
      case "apr":
        return "WPT – Approach Information";
      case "wx":
        return "WPT – Weather Information";
    }
    return "WPT – Airport Information";
  }
  selectedWaypoint(): Facility | null {
    return this.apt;
  }

  // ---- Which airport --------------------------------------------------------------------------------
  // After start-up, the airport the aircraft is at; with a flight plan, its destination; with several
  // airports in the plan, the one that is the active waypoint.
  defaultAirport(): Airport | null {
    const s = this.sys;
    const g = s.fms.guidance;
    if (g.toIdent) {
      const a = s.db.airport(g.toIdent);
      if (a && g.to && distance(a, g.to) < 2) return a;
    }
    if (g.destination && g.destination.kind === "airport") return g.destination;
    const p = s.sensors.gps;
    const near = s.db.nearest(s.db.aptIndex, p, 1, 5, (a: Airport) => a.type !== "heliport" && !isShadow(s.db, a));
    if (near[0]) return near[0].item;
    return null;
  }
  override enter() {
    const d = this.defaultAirport();
    const id = d?.ident ?? "";
    if (d && (id !== this.lastDefault || !this.apt)) this.setAirport(d);
    this.lastDefault = id;
    if (!this.apt) {
      const near = this.sys.db.nearest(this.sys.db.aptIndex, this.sys.sensors.gps, 1, 200, (x: Airport) => x.type !== "heliport" && !isShadow(this.sys.db, x));
      if (near[0]) this.setAirport(near[0].item);
    }
  }
  override leave() {
    super.leave();
    this.chartSetupOpen = false;
  }
  setAirport(a: Airport) {
    const changed = this.apt !== a;
    if (changed) {
      this.rwy = 0;
      this.freqFirst = 0;
      this.dirFirst = 0;
      this.wxFirst = 0;
      for (const k of ["DP", "STAR", "APR"] as ProcKind[]) this.sel[k] = { proc: 0, rwy: 0, trans: 0 };
      this.chartIdx = { info: 0, dp: 0, star: 0, apr: 0 };
    }
    this.apt = a;
    addRecent(a);
    const rw = longestRunway(a);
    this.map!.setRange(Math.max(0.5, ((rw?.length ?? 3000) / 6076) * 0.6));
    // A new airport in the chart view opens on its diagram, as the Charts softkey does (PG p405).
    if (this.view === "chart") this.selectChart(this.chartCatSel, changed && this.chartCatSel === "info" ? this.defaultInfoChart() : this.chartIdx[this.chartCatSel]);
    if (this.view === "dp" || this.view === "star" || this.view === "apr") this.fitPreview();
  }

  // ---- Procedures -------------------------------------------------------------------------------------
  kind(): ProcKind {
    return this.view === "dp" ? "DP" : this.view === "star" ? "STAR" : "APR";
  }
  cur(): ProcSel {
    return this.sel[this.kind()];
  }
  procs(): (Procedure | Approach)[] {
    if (!this.apt) return [];
    const k = this.kind();
    if (k === "APR") return approaches(this.apt);
    return (k === "DP" ? this.apt.sids : this.apt.stars) ?? [];
  }
  procNames(): string[] {
    return this.procs().map((p) => (this.kind() === "APR" ? approachName(p as Approach) : (p as Procedure).id));
  }
  proc(): Procedure | Approach | null {
    return this.procs()[this.cur().proc] ?? null;
  }
  rwyNames(): string[] {
    const p = this.proc();
    if (!p || !this.apt || this.kind() === "APR") return [];
    return procRunways(this.apt, p as Procedure);
  }
  transNames(): string[] {
    const p = this.proc();
    if (!p) return [];
    if (this.kind() === "APR") return ["Vectors", ...Object.keys((p as Approach).transitions)];
    const t = procTransitions(p as Procedure);
    return t.length ? t : [];
  }
  setProc(i: number) {
    const c = this.cur();
    c.proc = i;
    c.rwy = 0;
    c.trans = 0;
    this.fitPreview();
  }
  legs() {
    if (!this.apt) return [];
    const c = this.cur();
    return sequence(this.kind(), this.apt, { proc: this.proc(), runway: this.rwyNames()[c.rwy] ?? null, transition: this.transNames()[c.trans] ?? null });
  }
  previewCenter: { lat: number; lon: number } | null = null;
  // Frames the procedure: the map centred on the box around the airport and the legs' fixes.
  fitPreview() {
    if (!this.apt) return;
    const pts = [{ lat: this.apt.lat, lon: this.apt.lon }];
    for (const l of this.legs()) if (l.lat !== undefined && l.lon !== undefined) pts.push({ lat: l.lat, lon: l.lon });
    const la0 = Math.min(...pts.map((p) => p.lat)), la1 = Math.max(...pts.map((p) => p.lat));
    const lo0 = Math.min(...pts.map((p) => p.lon)), lo1 = Math.max(...pts.map((p) => p.lon));
    this.previewCenter = { lat: (la0 + la1) / 2, lon: (lo0 + lo1) / 2 };
    let far = 2;
    for (const p of pts) far = Math.max(far, distance(this.previewCenter, p));
    this.map!.setRange(far * 0.62);
  }
  loadProcedure(activate: boolean) {
    const s = this.sys;
    if (!this.apt) return;
    const p = this.proc();
    if (!p) return;
    const c = this.cur();
    const req = {
      kind: this.kind(),
      airport: this.apt.ident,
      id: this.kind() === "APR" ? (p as Approach).ident : (p as Procedure).id,
      runway: this.rwyNames()[c.rwy] ?? null,
      transition: this.transNames()[c.trans] ?? null,
      activate,
    };
    const load = s.ext.loadProcedure as ((r: typeof req) => boolean | void) | undefined;
    if (load) {
      load(req);
      return;
    }
    // Otherwise straight into the flight plan through the FMS's own block builders.
    const fms = s.ext.fms as any;
    if (!fms) return;
    if (req.kind === "DP") fms.loadDeparture(buildDeparture(s.db, this.apt, p as Procedure, req.runway, req.transition));
    else if (req.kind === "STAR") fms.loadArrival(buildArrival(s.db, this.apt, p as Procedure, req.transition, req.runway));
    else fms.loadApproach(buildApproach(s.db, this.apt, p as Approach, req.transition), activate);
  }

  // ---- Charts -----------------------------------------------------------------------------------------
  allCharts(): ChartEntry[] {
    return this.apt ? charts.charts(this.apt.ident) : [];
  }
  chartList(cat: ChartCat = this.chartCatSel): ChartEntry[] {
    return this.allCharts().filter((c) => chartCat(c.code) === cat);
  }
  selectChart(cat: ChartCat, i: number) {
    this.chartCatSel = cat;
    const list = this.chartList(cat);
    this.chartIdx[cat] = Math.max(0, Math.min(list.length - 1, i));
    this.chartView.set(list[this.chartIdx[cat]] ?? null);
  }
  // The airport diagram, else the takeoff/alternate minimums (PG p405).
  defaultInfoChart(): number {
    const list = this.chartList("info");
    const apd = list.findIndex((c) => c.code === "APD");
    const min = list.findIndex((c) => c.code === "MIN");
    return apd >= 0 ? apd : min >= 0 ? min : 0;
  }
  // Opens the chart view on this airport: the airport diagram, or a given chart (by procedure ident).
  showChart(cat: ChartCat = "info", procedure?: string): void {
    this.view = "chart";
    this.cursor.deactivate();
    const list = this.chartList(cat);
    let i = 0;
    if (cat === "info") {
      i = this.defaultInfoChart();
      if (!list.length && this.chartList("apr").length) return this.showChart("apr");
    } else if (procedure) {
      const j = list.findIndex((c) => c.procedure === procedure);
      if (j >= 0) i = j;
    }
    this.selectChart(cat, i);
  }
  saveChartSetup() {
    try {
      localStorage.setItem("nxi-sim-chart-setup", JSON.stringify(this.chartSetup));
    } catch {
      /* not kept */
    }
  }
  chartRect() {
    return this.chartSetup.fullScreen ? { x: 151, y: 55, w: 873, h: 683 } : { x: 151, y: 55, w: 590, h: 683 };
  }

  // ---- Cursor fields ----------------------------------------------------------------------------------
  fields(): Field[] {
    const near = () => this.sys.sensors.gps;
    const pick = (f: Facility) => {
      if (f.kind === "airport") this.setAirport(f);
    };
    const fs: Field[] = [
      identField("ident", this.ident, { current: () => this.apt?.ident ?? "", pick, near, submenu: () => this.openSubmenu(["airport"], pick) }),
    ];
    switch (this.view) {
      case "info1": {
        fs.push(identField("name", this.nameEdit, { current: () => this.apt?.name ?? "", pick, near }));
        fs.push(identField("city", this.cityEdit, { current: () => this.apt?.city ?? "", pick, near }));
        const pairs = this.apt ? runwayPairs(this.apt) : [];
        fs.push(optionField("rwy", () => pairs.map((_, i) => i), () => this.rwy, (v) => (this.rwy = v), () => pairs.length > 1));
        const p = pairs[this.rwy];
        if (p?.pcl) fs.push({ id: "pcl", ent: () => void tune(this.sys, p.pcl!, "com") });
        const rows = this.apt ? freqRows(this.sys.db, this.apt) : [];
        rows.forEach((r, i) => fs.push({ id: "freq" + i, ent: () => void tune(this.sys, r.mhz, r.nav ? "nav" : "com") }));
        break;
      }
      case "info2":
        fs.push({
          id: "dir",
          inner: (d) => void (this.dirFirst = Math.max(0, this.dirFirst + Math.sign(d))),
          outer: (d) => ((this.dirFirst = Math.max(0, this.dirFirst + Math.sign(d) * 3)), true),
          editing: () => true,
        });
        break;
      case "dp":
        fs.push(this.ddProc.field("proc", undefined, () => this.fitPreview()), this.ddRwy.field("rwy", () => this.rwyNames().length > 0), this.ddTrans.field("trans", () => this.transNames().length > 0, () => this.fitPreview()));
        break;
      case "star":
        fs.push(this.ddProc.field("proc", undefined, () => this.fitPreview()), this.ddTrans.field("trans", () => this.transNames().length > 0, () => this.fitPreview()), this.ddRwy.field("rwy", () => this.rwyNames().length > 0));
        break;
      case "apr":
        fs.push(this.ddProc.field("proc", undefined, () => this.fitPreview()), this.ddTrans.field("trans", () => this.transNames().length > 0, () => this.fitPreview()));
        break;
      case "wx":
        fs.push({
          id: "wx",
          inner: (d) => void (this.wxFirst = Math.max(0, this.wxFirst + Math.sign(d))),
          outer: (d) => ((this.wxFirst = Math.max(0, this.wxFirst + Math.sign(d))), true),
          editing: () => true,
        });
        break;
      case "chart":
        fs.push(this.ddChart.field("chart", () => this.chartList().length > 0));
        break;
    }
    return fs;
  }

  // ---- Keys -------------------------------------------------------------------------------------------
  override pageKey(ev: GduEvent): boolean {
    if (this.chartSetupOpen) return this.setupKey(ev);
    if (this.view === "chart") {
      if (ev.kind === "knob" && ev.knob === "RANGE") {
        this.chartView.zoomBy(ev.delta);
        return true;
      }
      if (ev.kind === "knob" && ev.knob === "PAN_X") {
        this.chartView.pan(ev.delta, 0);
        return true;
      }
      if (ev.kind === "knob" && ev.knob === "PAN_Y") {
        this.chartView.pan(0, -ev.delta);
        return true;
      }
      if (ev.kind === "key" && ev.key === "RANGE_PUSH") {
        this.chartView.cx = 0.5;
        this.chartView.cy = 0.5;
        return true;
      }
    }
    // ENT on a frequency tunes it and moves to the next (the cursor's ENT does both).
    return false;
  }
  setupKey(ev: GduEvent): boolean {
    const cs = this.chartSetup;
    if (ev.kind === "knob" && ev.knob === "FMS_OUTER") {
      this.setupCursor = Math.max(0, Math.min(cs.scheme === "Auto" ? 2 : 1, this.setupCursor + Math.sign(ev.delta)));
      return true;
    }
    if (ev.kind === "knob" && ev.knob === "FMS_INNER") {
      if (this.setupCursor === 0) cs.fullScreen = ev.delta > 0 ? false : true;
      else if (this.setupCursor === 1) {
        const o: ChartSetup["scheme"][] = ["Day", "Auto", "Night"];
        cs.scheme = o[Math.max(0, Math.min(2, o.indexOf(cs.scheme) + Math.sign(ev.delta)))];
      } else cs.autoPercent = Math.max(0, Math.min(100, Math.round((cs.autoPercent + ev.delta) * 100) / 100));
      this.saveChartSetup();
      return true;
    }
    if (ev.kind === "key" && (ev.key === "FMS_PUSH" || ev.key === "CLR" || ev.key === "ENT")) {
      this.chartSetupOpen = false;
      return true;
    }
    return ev.kind === "knob" ? false : !ev.key.startsWith("SK");
  }

  override handle(ev: GduEvent): boolean {
    // ENT on a frequency: tune, then the cursor moves to the next frequency (Cursor does the move).
    return super.handle(ev);
  }

  setView(v: View) {
    this.cursor.deactivate();
    this.ddProc.open = this.ddRwy.open = this.ddTrans.open = this.ddChart.open = false;
    this.view = v;
    if (v === "dp" || v === "star" || v === "apr") this.fitPreview();
    else if (this.apt) this.map!.setRange(Math.max(0.5, ((longestRunway(this.apt)?.length ?? 3000) / 6076) * 0.6));
  }

  softkeys(): Level {
    const sk = this.app.mfd.softkeys;
    const hasCharts = () => this.allCharts().length > 0;
    if (this.view === "chart") {
      // A chart selection box under the cursor, or Chart Setup open: all twelve softkeys blank (PG p397, p401).
      if (this.chartBlankKeys()) return [];
      const goBack = this.goBack;
      return [
        null,
        null,
        key("CHRT Opt", () => sk.open(this.chartOptLevel())),
        // Chart: back to the page's map (PG p404-405: CHRT Opt, Chart, Info, DP, STAR, APR, WX, Go Back).
        key("Chart", () => this.setView(this.info === 2 ? "info2" : "info1"), { on: () => true }),
        key("Info", () => this.showChart("info"), { value: () => String(this.info), on: () => this.chartCatSel === "info" }),
        key("DP", () => this.showChart("dp"), { on: () => this.chartCatSel === "dp" }),
        key("STAR", () => this.showChart("star"), { on: () => this.chartCatSel === "star" }),
        key("APR", () => this.showChart("apr"), { on: () => this.chartCatSel === "apr" }),
        key("WX", () => this.setView("wx")),
        // FliteCharts carry no NOTAMs: always subdued.
        key("NOTAM", undefined, { disabled: () => true }),
        goBack ? key("Go Back", () => this.doGoBack()) : null,
        null,
      ];
    }
    const v = this.view;
    const onIf = (x: boolean) => () => (x ? true : undefined);
    return [
      null,
      null,
      mapOptKey(this.app),
      key("Chart", () => this.showChart("info"), { disabled: () => !hasCharts() }),
      key("Info", () => {
        if (v === "info1") this.info = 2;
        else if (v === "info2") this.info = 1;
        this.setView(this.info === 2 ? "info2" : "info1");
      }, { value: () => String(this.info), on: onIf(v === "info1" || v === "info2") }),
      key("DP", () => this.setView("dp"), { on: onIf(v === "dp") }),
      key("STAR", () => this.setView("star"), { on: onIf(v === "star") }),
      key("APR", () => this.setView("apr"), { on: onIf(v === "apr") }),
      key("WX", () => this.setView("wx"), { on: onIf(v === "wx") }),
      v === "wx" && this.goBack ? key("Go Back", () => this.doGoBack()) : null,
      v !== "wx" && this.goBack ? key("Go Back", () => this.doGoBack()) : null,
      null,
    ];
  }
  chartOptLevel(): Level {
    const sk = this.app.mfd.softkeys;
    const R = () => this.chartRect();
    // FliteCharts: All, Fit WDTH, Full SCN, Back (PG p404-406). Back to the chart level after 45 s (the bar's own timeout).
    return [
      null,
      null,
      key("All", () => this.chartView.all()),
      null,
      null,
      null,
      null,
      key("Fit WDTH", () => this.chartView.fitWidthNow(R().w, R().h), { disabled: () => this.chartView.zoom <= 1 && !this.chartView.fitWidth && this.chartView.fitsWidth(R().w, R().h) }),
      key("Full SCN", () => {
        this.chartSetup.fullScreen = !this.chartSetup.fullScreen;
        this.saveChartSetup();
      }, { on: () => this.chartSetup.fullScreen }),
      null,
      key("Back", () => sk.back()),
      null,
    ];
  }
  chartBlankKeys() {
    return this.view === "chart" && (this.chartSetupOpen || (this.cursor.on && (this.cursor.is("chart") || this.ddChart.open)));
  }
  noFrameKeys() {
    return this.chartBlankKeys();
  }
  departureAirport(): Airport | null {
    const legs = this.sys.fms.plan().legs;
    const first = legs[0];
    return first ? this.sys.db.airport(first.ident) ?? null : null;
  }
  doGoBack() {
    const p = this.goBack;
    this.goBack = null;
    this.view = this.info === 2 ? "info2" : "info1";
    if (p) this.app.mfd.show(p);
  }

  override menu(): Menu | null {
    const items: { label: string; enabled?: boolean; action?: () => void }[] = [];
    const s = this.sys;
    const dest = s.fms.guidance.destination;
    const dep = this.departureAirport();
    const chart = this.view === "chart";
    items.push({ label: "View Departure Airport", enabled: !!dep, action: () => dep && this.setAirport(dep) });
    items.push({ label: "View Destination Airport", enabled: !!dest && dest.kind === "airport", action: () => dest && dest.kind === "airport" && this.setAirport(dest) });
    items.push({ label: "Show Directory Page", action: () => ((this.info = 2), this.setView("info2")) });
    items.push({ label: "Show Departure Page", action: () => (chart ? this.showChart("dp") : this.setView("dp")) });
    items.push({ label: "Show Arrival Page", action: () => (chart ? this.showChart("star") : this.setView("star")) });
    if (!chart) items.push({ label: "Show Approach Page", action: () => this.setView("apr") });
    items.push({ label: "Show Weather Page", action: () => this.setView("wx") });
    // FliteCharts have no NOTAMs.
    items.push({ label: "View NOTAMs", enabled: false });
    if (this.view === "dp") items.push({ label: "Load Departure", enabled: !!this.proc() && !!s.ext.loadProcedure, action: () => this.loadProcedure(false) });
    if (this.view === "star") items.push({ label: "Load Arrival", enabled: !!this.proc() && !!s.ext.loadProcedure, action: () => this.loadProcedure(false) });
    if (this.view === "apr") {
      items.push({ label: "Load Approach", enabled: !!this.proc() && !!s.ext.loadProcedure, action: () => this.loadProcedure(false) });
      items.push({ label: "Activate Approach", enabled: !!this.proc() && !!s.ext.loadProcedure, action: () => this.loadProcedure(true) });
    }
    if (chart) {
      items.push({ label: "Chart Mode Off", action: () => this.setView(this.info === 2 ? "info2" : "info1") });
      items.push({ label: "Chart Setup", action: () => ((this.chartSetupOpen = true), (this.setupCursor = 0)) });
      items.push({ label: "Go Back To Previous Page", enabled: !!this.goBack, action: () => this.doGoBack() });
    } else items.push({ label: "Charts", enabled: this.allCharts().length > 0, action: () => this.showChart("info") });
    const m = new Menu("Page Menu", items);
    // The cursor opens on Chart Setup in the chart view (Fig 8-13). [EST]
    if (chart) m.index = items.findIndex((i) => i.label === "Chart Setup");
    return m;
  }

  // ---- Drawing ----------------------------------------------------------------------------------------
  draw(ctx: Ctx, now: number) {
    pageBackground(ctx);
    const a = this.apt;
    if (this.view === "chart") {
      this.drawChartView(ctx, now);
      this.drawOverlays(ctx);
      return;
    }
    const pane = this.map!;
    pane.rect = this.view === "info2" ? { x: 151, y: 170, w: 436, h: 568 } : { x: 151, y: 55, w: 590, h: 683 };
    if (a) {
      const proc = this.view === "dp" || this.view === "star" || this.view === "apr";
      const view = pane.view(proc && this.previewCenter ? this.previewCenter : a, { lat: a.lat, lon: a.lon, ident: a.ident });
      pane.draw(ctx, view, now);
      if (this.view === "dp" || this.view === "star" || this.view === "apr") this.drawPreview(ctx, pane.projector(view, now));
    } else rect(ctx, pane.rect.x, pane.rect.y, pane.rect.w, pane.rect.h, "#000");
    line(ctx, pane.rect.x + pane.rect.w, 55, pane.rect.x + pane.rect.w, 738, "#4a5054", 2);
    switch (this.view) {
      case "info1":
        this.drawAirportBox(ctx, RIGHT.x, 69, RIGHT.w, 223, true);
        this.drawRunways(ctx, RIGHT.x, 304, RIGHT.w, 141);
        this.drawFreqs(ctx, RIGHT.x, 459, RIGHT.w, 276);
        break;
      case "info2":
        this.drawAirportBox(ctx, 156, 64, 426, 96, false);
        this.drawDirectory(ctx, 591, 64, 428, 670);
        break;
      case "dp":
      case "star":
      case "apr":
        this.drawProcBoxes(ctx);
        break;
      case "wx":
        this.drawAirportBox(ctx, RIGHT.x, 69, RIGHT.w, 92, false);
        this.drawWeather(ctx, RIGHT.x, 175, RIGHT.w, 560);
        break;
    }
    this.drawOverlays(ctx);
  }

  drawAirportBox(ctx: Ctx, x: number, y: number, w: number, h: number, full: boolean) {
    box(ctx, x, y, w, h, "Airport");
    const a = this.apt;
    const c = this.cursor;
    const L = x + 10, Rr = x + w - 10;
    if (!a) {
      field(ctx, "_____", L, y + 20, { color: UI.cyan, hl: c.is("ident") });
      return;
    }
    if (this.ident.editing) this.ident.draw(ctx, L, y + 20);
    else field(ctx, a.ident, L, y + 20, { color: UI.cyan, hl: c.is("ident") });
    airportSymbol(ctx, a, L + 110, y + 20, 7);
    text(ctx, usage(a), L + 128, y + 20, UI.value, SIZE.label, "left");
    if (this.nameEdit.editing) this.nameEdit.draw(ctx, L, y + 41, SIZE.label, 1);
    else field(ctx, titleCase(a.name), L, y + 41, { color: UI.cyan, hl: c.is("name") });
    if (this.cityEdit.editing) this.cityEdit.draw(ctx, L, y + 62, SIZE.label, 1);
    else field(ctx, cityLine(a), L, y + 62, { color: UI.cyan, hl: c.is("city") });
    if (!full) return;
    text(ctx, regionName((a as any).region, a.lat, a.lon), L, y + 86, UI.value, SIZE.label, "left");
    const [ev, eu] = fmtAlt(this.sys, a.elev ?? 0);
    valueUnit(ctx, ev, eu, Rr, y + 86);
    text(ctx, fmtLatPos(this.sys, a.lat), L, y + 107, UI.value, SIZE.label, "left");
    text(ctx, fuelText(a), Rr, y + 107, UI.value, SIZE.label, "right");
    text(ctx, fmtLonPos(this.sys, a.lon), L, y + 128, UI.value, SIZE.label, "left");
    text(ctx, timeZone(a), L, y + 149, UI.value, SIZE.label, "left");
  }

  drawRunways(ctx: Ctx, x: number, y: number, w: number, h: number) {
    box(ctx, x, y, w, h, "Runways");
    if (!this.apt) return;
    const pairs = runwayPairs(this.apt);
    const p: RunwayPair | undefined = pairs[Math.min(this.rwy, pairs.length - 1)];
    if (!p) {
      text(ctx, "No Runways", x + 14, y + 22, UI.value, SIZE.label, "left");
      return;
    }
    const L = x + 14;
    if (pairs.length > 1) option(ctx, p.name, L + 100, y + 22, this.cursor.is("rwy"), UI.value);
    else text(ctx, p.name, L + 8, y + 22, UI.value, SIZE.label, "left");
    const [lv, lu] = fmtAlt(this.sys, p.length);
    const [wv, wu] = fmtAlt(this.sys, p.width);
    let cx = L + 20;
    cx += valueUnit(ctx, lv, lu, cx, y + 45, UI.value, SIZE.label, "left");
    text(ctx, "x", cx + 10, y + 45, UI.value, SIZE.label, "center");
    valueUnit(ctx, wv, wu, cx + 20, y + 45, UI.value, SIZE.label, "left");
    text(ctx, p.surface, L + 20, y + 67, UI.value, SIZE.label, "left");
    if (p.lighting === "PCL" && p.pcl) {
      text(ctx, "Lights", L + 20, y + 89, UI.value, SIZE.label, "left");
      freqBox(ctx, p.pcl.toFixed(3), x + w - 12, y + 89, this.cursor.is("pcl"));
    } else text(ctx, p.lighting === "Full Time" ? "Lights Full Time" : p.lighting === "Part Time" ? "Lights Part Time" : p.lighting, L + 20, y + 89, UI.value, SIZE.label, "left");
  }

  drawFreqs(ctx: Ctx, x: number, y: number, w: number, h: number) {
    box(ctx, x, y, w, h, "Frequencies");
    if (!this.apt) return;
    const rows: FreqRow[] = freqRows(this.sys.db, this.apt);
    const visible = Math.floor((h - 16) / 21);
    const ci = this.cursor.isPrefix("freq") ? Number(this.cursor.current()!.id.slice(4)) : -1;
    if (ci >= 0) this.freqFirst = scrollFirst(ci, rows.length, visible, this.freqFirst);
    rows.slice(this.freqFirst, this.freqFirst + visible).forEach((r, k) => {
      const i = this.freqFirst + k;
      const yy = y + 20 + k * 21;
      text(ctx, r.label, x + 12, yy, UI.value, SIZE.label, "left");
      if (r.tag) text(ctx, r.tag, x + w - 92, yy + 1, UI.value, SIZE.tiny, "right");
      freqBox(ctx, r.nav ? r.mhz.toFixed(2) : r.mhz.toFixed(3), x + w - 16, yy, i === ci);
    });
    if (!rows.length) text(ctx, "None", x + 12, y + 20, UI.value, SIZE.label, "left");
    scrollbar(ctx, x + w - 8, y + 10, h - 20, rows.length, visible, this.freqFirst);
  }

  drawDirectory(ctx: Ctx, x: number, y: number, w: number, h: number) {
    box(ctx, x, y, w, h, "Airport Directory");
    if (!this.apt) return;
    const lines: [string, string, number][] = [];
    for (const [head, body] of directory(this.sys.db, this.apt)) {
      lines.push([head + ":", "#fff", 0]);
      for (const l of wrapText(ctx, body, w - 60, SIZE.small)) lines.push([l, "#fff", 1]);
      lines.push(["", "#fff", 0]);
    }
    const visible = Math.floor((h - 20) / 19);
    this.dirFirst = Math.min(this.dirFirst, Math.max(0, lines.length - visible));
    if (this.cursor.is("dir")) rect(ctx, x + 4, y + 8, 3, h - 16, UI.cyan);
    lines.slice(this.dirFirst, this.dirFirst + visible).forEach(([s, c, indent], k) => text(ctx, s, x + 12 + indent * 20, y + 20 + k * 19, c, SIZE.small, "left"));
    scrollbar(ctx, x + w - 8, y + 12, h - 24, lines.length, visible, this.dirFirst);
  }

  drawProcBoxes(ctx: Ctx) {
    const x = RIGHT.x, w = RIGHT.w;
    const k = this.kind();
    const c = this.cursor;
    this.drawAirportBox(ctx, x, 64, w, 76, false);
    const title = k === "DP" ? "Departure" : k === "STAR" ? "Arrival" : "Approach";
    let y = 154;
    box(ctx, x, y, w, 36, title);
    const p = this.proc();
    if (p) {
      if (c.is("proc")) {
        rect(ctx, x + 6, y + 9, w - 12, 20, UI.cyan);
      }
      const col = c.is("proc") ? "#000" : UI.cyan;
      if (k === "APR") drawApproachName(ctx, p as Approach, x + 10, y + 19, col, SIZE.label);
      else text(ctx, (p as Procedure).id, x + 10, y + 19, col, SIZE.label, "left");
    } else text(ctx, `No ${title}s`, x + 10, y + 19, UI.value, SIZE.label, "left");
    y += 50;
    const order: ("rwy" | "trans")[] = k === "DP" ? ["rwy", "trans"] : k === "STAR" ? ["trans", "rwy"] : ["trans"];
    const ddY: Record<string, number> = {};
    for (const f of order) {
      const names = f === "rwy" ? this.rwyNames() : this.transNames();
      const idx = f === "rwy" ? this.cur().rwy : this.cur().trans;
      box(ctx, x, y, w, 36, f === "rwy" ? "Runway" : "Transition");
      const v = names[idx] ?? (names.length ? names[0] : "____");
      field(ctx, v, x + 10, y + 19, { color: UI.cyan, hl: c.is(f), minW: w - 24 });
      ddY[f] = y + 30;
      y += 50;
    }
    // Sequence.
    const h = 734 - y;
    box(ctx, x, y, w, h, "Sequence");
    const rows = sequenceRows(this.legs(), this.apt?.var ?? 15);
    const vis = Math.floor((h - 14) / 21);
    rows.slice(0, vis).forEach((r, i) => {
      const yy = y + 18 + i * 21;
      text(ctx, r.ident, x + 10, yy, UI.cyan, SIZE.label, "left");
      text(ctx, r.dtk, x + 180, yy, UI.value, SIZE.label, "right");
      if (r.dis) valueUnit(ctx, r.dis, "NM", x + w - 12, yy);
    });
    // Open lists over the boxes below them.
    this.ddProc.draw(ctx, x + 4, 184, w - 8, 12);
    if (ddY.rwy) this.ddRwy.draw(ctx, x + 4, ddY.rwy, w - 8, 10);
    if (ddY.trans) this.ddTrans.draw(ctx, x + 4, ddY.trans, w - 8, 10);
  }

  // The selected procedure on the map: white lines between its fixes with their names.
  drawPreview(ctx: Ctx, proj: (lat: number, lon: number) => [number, number]) {
    const legs = this.legs().filter((l) => l.lat !== undefined && l.lon !== undefined);
    if (!legs.length) return;
    const R = this.map!.rect;
    ctx.save();
    ctx.beginPath();
    ctx.rect(R.x, R.y, R.w, R.h);
    ctx.clip();
    ctx.strokeStyle = "#fff";
    ctx.lineWidth = 3;
    ctx.beginPath();
    legs.forEach((l, i) => {
      const [px, py] = proj(l.lat!, l.lon!);
      if (i === 0) ctx.moveTo(px, py);
      else ctx.lineTo(px, py);
    });
    ctx.stroke();
    for (const l of legs) {
      const [px, py] = proj(l.lat!, l.lon!);
      ctx.beginPath();
      ctx.arc(px, py, 3.5, 0, Math.PI * 2);
      ctx.fillStyle = "#fff";
      ctx.fill();
      if (l.fix) {
        const tw = ctx.measureText(l.fix).width;
        rect(ctx, px + 6, py - 17, tw + 10, 16, "#000", "#fff", 1);
        text(ctx, l.fix, px + 11, py - 9, "#fff", SIZE.tiny, "left", 600);
      }
    }
    ctx.restore();
  }

  drawWeather(ctx: Ctx, x: number, y: number, w: number, h: number) {
    const wx = this.sys.ext.weather;
    const a = this.apt;
    const m = a && wx ? wx.metar(a.ident) : null;
    const t = a && wx ? wx.taf(a.ident) : null;
    // METAR box: decoded fields then the original text; TAF box below.
    const mh = 300;
    box(ctx, x, y, w, mh, "METAR");
    const lines: [string, string][] = [];
    if (!wx) lines.push(["Weather data link unavailable", ""]);
    else if (!m) lines.push(["No METAR available", ""]);
    else {
      for (const [k, v] of decodeMetar(m.raw, m.ageMin)) {
        // A value too long for the line goes under its label.
        if (measure(ctx, v, SIZE.small) > w - 130) {
          lines.push([k, ""]);
          for (const l of wrapText(ctx, v, w - 40, SIZE.small)) lines.push(["   " + l, ""]);
        } else lines.push([k, v]);
      }
      lines.push(["", ""]);
      lines.push(["ORIGINAL TEXT", ""]);
      for (const l of wrapText(ctx, m.raw, w - 24, SIZE.small)) lines.push([" " + l, ""]);
    }
    const vis = Math.floor((mh - 16) / 18);
    const first = Math.min(this.wxFirst, Math.max(0, lines.length - vis));
    lines.slice(first, first + vis).forEach(([k, v], i) => {
      const yy = y + 18 + i * 18;
      if (v) {
        text(ctx, k, x + 10, yy, UI.label, SIZE.tiny, "left");
        text(ctx, v, x + w - 12, yy, UI.value, SIZE.small, "right");
      } else text(ctx, k, x + 10, yy, k.startsWith(" ") ? UI.value : UI.label, SIZE.small, "left");
    });
    if (this.cursor.is("wx")) rect(ctx, x + 2, y + 8, 3, mh - 16, UI.cyan);
    scrollbar(ctx, x + w - 7, y + 10, mh - 20, lines.length, vis, first);
    const ty = y + mh + 14;
    const th = 734 - ty;
    box(ctx, x, ty, w, th, "TAF");
    const tl: string[] = [];
    if (t) for (const seg of t.raw.split(/(?=\bFM\d{6}|\bBECMG|\bTEMPO)/)) tl.push(...wrapText(ctx, seg.trim(), w - 24, SIZE.small));
    else tl.push(wx ? "No TAF available" : "");
    const extra = Math.max(0, this.wxFirst - Math.max(0, lines.length - vis));
    const tvis = Math.floor((th - 16) / 18);
    tl.slice(extra, extra + tvis).forEach((l, i) => text(ctx, l, x + 10, ty + 18 + i * 18, UI.value, SIZE.small, "left"));
  }

  drawChartView(ctx: Ctx, now: number) {
    const R = this.chartRect();
    this.chartView.draw(ctx, R, now);
    if (!this.chartSetup.fullScreen) {
      const x = RIGHT.x, w = RIGHT.w;
      line(ctx, 742, 55, 742, 738, "#4a5054", 2);
      this.drawAirportBox(ctx, x, 69, w, 76, false);
      const title = { info: "Info", dp: "Departure", star: "Arrival", apr: "Approach" }[this.chartCatSel];
      box(ctx, x, 160, w, 40, title);
      const c = this.chartView.chart;
      field(ctx, c ? c.name : "____", x + 10, 181, { color: UI.cyan, hl: this.cursor.is("chart"), size: SIZE.small, minW: w - 24 });
      box(ctx, x, 214, w, 40, "Source");
      text(ctx, "FliteCharts", x + 10, 235, UI.value, SIZE.label, "left");
      const idx = charts.index;
      if (idx) {
        box(ctx, x, 268, w, 62, "Chart Data");
        text(ctx, `Cycle ${idx.cycle}`, x + 10, 289, UI.value, SIZE.small, "left");
        const ex = idx.expires ? new Date(idx.expires) : null;
        text(ctx, `Expires ${ex && !isNaN(ex.getTime()) ? fmtDate(ex) : "----"}`, x + 10, 310, ex && ex.getTime() < this.sys.time.utc.getTime() ? UI.amber : UI.value, SIZE.small, "left");
      }
      this.ddChart.draw(ctx, x + 2, 196, w - 4, 16, SIZE.small);
    } else {
      // Full screen: a one-line header across the top of the chart.
      const c = this.chartView.chart;
      rect(ctx, 151, 55, 873, 24, "#1d2125");
      text(ctx, `Airport ${this.apt?.ident ?? ""}   ${c ? c.name : ""}   Source FliteCharts`, 160, 67, UI.value, SIZE.small, "left");
      if (this.cursor.on) this.ddChart.draw(ctx, 600, 80, 400, 16, SIZE.small);
    }
    if (this.chartSetupOpen) this.drawChartSetup(ctx);
  }
  drawChartSetup(ctx: Ctx) {
    // The Chart Setup window (PG Fig 8-13): Full Screen, Color Scheme (with the Auto crossover %),
    // the Preferred Charts Source (only FliteCharts is loaded, so there is no choice), the footer.
    const cs = this.chartSetup;
    const x = 650, y = 300, w = 330, h = 232;
    roundRect(ctx, x, y, w, h, 6, "#3a3f44", "#9aa4ad", 2);
    text(ctx, "Chart Setup", x + w / 2, y + 18, "#fff", 18, "center", 500);
    rect(ctx, x + 12, y + 38, w - 24, 64, "#1b1f23");
    text(ctx, "Full Screen", x + 14, y + 56, UI.value, SIZE.label, "left", 500);
    option(ctx, cs.fullScreen ? "On" : "Off", x + 170, y + 56, this.setupCursor === 0, UI.value);
    text(ctx, "Color Scheme", x + 14, y + 84, UI.value, SIZE.label, "left", 500);
    const schemeW = measure(ctx, "Night", SIZE.label) + 30;
    option(ctx, cs.scheme, x + 112 + schemeW, y + 84, this.setupCursor === 1, UI.value);
    if (cs.scheme === "Auto") field(ctx, `${cs.autoPercent.toFixed(2)}%`, x + w - 16, y + 84, { align: "right", color: UI.cyan, hl: this.setupCursor === 2 });
    box(ctx, x + 12, y + 114, w - 24, 44, "Preferred Charts Source", "#1b1f23");
    text(ctx, "FliteCharts", x + 22, y + 140, UI.cyan, SIZE.body, "left", 500);
    text(ctx, "Press the FMS CRSR knob", x + w / 2, y + h - 46, "#fff", 18, "center", 400);
    text(ctx, "to return to base page", x + w / 2, y + h - 22, "#fff", 18, "center", 400);
  }
}

// METAR decoded into the Weather Information page's labelled fields.
export function decodeMetar(raw: string, ageMin: number): [string, string][] {
  const out: [string, string][] = [];
  const tok = raw.trim().split(/\s+/);
  const time = tok.find((t) => /^\d{6}Z$/.test(t));
  if (time) out.push(["TIME", `${time.slice(0, 2)}/${time.slice(2, 4)}:${time.slice(4, 6)} UTC`]);
  out.push(["AGE", `${String(Math.floor(ageMin / 60)).padStart(2, "0")}:${String(Math.floor(ageMin % 60)).padStart(2, "0")}`]);
  const wind = tok.find((t) => /^(\d{3}|VRB)\d{2,3}(G\d{2,3})?KT$/.test(t));
  if (wind) {
    out.push(["WIND DIRECTION", wind.startsWith("VRB") ? "Variable" : `${wind.slice(0, 3)}°`]);
    const m = /(\d{2,3})(G(\d{2,3}))?KT$/.exec(wind)!;
    out.push(["WIND SPEED", Number(m[1]) === 0 ? "Calm" : `${Number(m[1])}KT`]);
    if (m[3]) out.push(["WIND GUSTS", `${Number(m[3])}KT`]);
  }
  const vis = tok.find((t) => /^(M?\d+\/\d+|\d+)SM$/.test(t));
  if (vis) out.push(["VISIBILITY", vis.replace("SM", " SM")]);
  const clouds = tok.filter((t) => /^(FEW|SCT|BKN|OVC|VV)\d{3}/.test(t) || t === "CLR" || t === "SKC");
  const names: Record<string, string> = { FEW: "Few", SCT: "Scattered", BKN: "Broken", OVC: "Overcast", VV: "Vert Vis" };
  if (clouds.length) out.push(["CLOUDS", clouds.map((c) => (c === "CLR" || c === "SKC" ? "Clear" : `${names[c.replace(/\d.*/, "")]} ${Number(c.replace(/^\D+/, "").slice(0, 3)) * 100}FT`)).join(", ")]);
  const td = tok.find((t) => /^M?\d{2}\/M?\d{2}$/.test(t));
  if (td) {
    const [tt, dd] = td.split("/").map((x) => (x.startsWith("M") ? -Number(x.slice(1)) : Number(x)));
    out.push(["TEMPERATURE", `${tt}°C`]);
    out.push(["DEW POINT", `${dd}°C`]);
  }
  const alt = tok.find((t) => /^A\d{4}$/.test(t));
  if (alt) out.push(["ALTIMETER", `${(Number(alt.slice(1)) / 100).toFixed(2)} IN`]);
  const rmk = raw.indexOf(" RMK ");
  if (rmk >= 0) out.push(["REMARKS", raw.slice(rmk + 5, rmk + 30)]);
  void Confirm;
  return out;
}
