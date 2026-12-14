// The MFD's FPL group: "FPL – Active Flight Plan" (map, plan list narrow or wide, Active VNV Profile,
// Selected Waypoint Weather), "FPL – Flight Plan Catalog", "FPL – Stored Flight Plan" and
// "FPL – Select Airway".
import type { App } from "../app";
import type { Facility } from "../nav/navdb";
import { facilityId } from "../nav/navdb";
import { distance, norm360 } from "../nav/geo";
import { COL, Ctx, SIZE, rect, roundRect, text } from "../gdu/draw";
import type { GduEvent } from "../gdu/events";
import type { Level } from "../gdu/softkeys";
import { Menu } from "../gdu/menu";
import type { MfdPage } from "../mfd/mfd";
import { MapPane } from "../pages/mappane";
import { altUnit, scrollFirst, scrollbar, toAlt } from "../pages/ui";
import { routeSafeAlt } from "../pages/databar";
import type { Fms } from "./fms";
import { FlightPlan, FplLeg, HOLD_LEGS, ProcBlock, legFromFacility } from "./plan";
import { PlanHost, PlanList, compileStored } from "./list";
import { Confirm, UI, box, btn, fmtCrs, fmtEte, fmtNm, footer, hlText, notice, PopList, vu } from "./ui";
import { HoldWindow } from "./hold";
import { ClosestPointWindow, FmsWindow, PtkWindow, TempCompWindow, atkLimits, createAtk } from "./windows";
import { AirwaySelect, AirwaySpot } from "./airway";
import type { UserWaypoint } from "../nav/navdb";
import { saveUsers } from "../pages/wpt-user";
import * as sd from "./sdcard";
import { TextEdit } from "./windows";
import { MSG } from "./fms";
import * as catalog from "./catalog";
import type { ProcKind, ProcLoadPage } from "./proc";

export interface FplPages {
  active: ActiveFplPage;
  catalog: CatalogPage;
  stored: StoredFplPage;
  airway: SelectAirwayPage;
  proc: () => Record<ProcKind, ProcLoadPage>;
}

const NARROW = { x: 596, y: 63, w: 420, h: 439 };
const WIDE = { x: 160, y: 63, w: 856, h: 439 };

function activeHost(fms: Fms): PlanHost {
  return { fpl: () => fms.fpl, changed: () => fms.changed(), fms, isActive: true };
}

// ---- Active Flight Plan ---------------------------------------------------------------------------------
export class ActiveFplPage implements MfdPage {
  group = "FPL" as const;
  name = "Active Flight Plan";
  list: PlanList;
  map: MapPane;
  wide = false;
  cum = false;
  vnvCursor: "vs" | "fpa" | null = null;
  confirm: Confirm | null = null;
  hold: HoldWindow | null = null;
  win: FmsWindow | null = null;
  // The map pointer (joystick push): panning, and LD WPT to load a user waypoint there.
  pan = { active: false, x: 0, y: 0, center: null as { lat: number; lon: number } | null };
  private pfdEditsSeen = 0;
  constructor(public app: App, public fms: Fms, public pages: () => FplPages) {
    this.list = new PlanList(app.sys, activeHost(fms), { altColumn: true, rows: 10 });
    this.list.onLoadAirway = (spot, id) => this.openAirway(spot, id);
    this.map = new MapPane(app.sys, "MFD_FPL", 10);
  }
  // Going to the Select Airway page keeps the cursor for the return.
  keepCursor = false;
  cursorActive() {
    return this.list.cursor >= 0 || this.vnvCursor !== null || !!this.win || !!this.hold;
  }
  leave() {
    if (this.keepCursor) {
      this.keepCursor = false;
      this.list.cancelEdit();
      return;
    }
    this.list.cursorOff();
    this.vnvCursor = null;
    this.win = null;
    this.pan.active = false;
  }
  private openWin(w: FmsWindow) {
    this.win = w;
  }
  openAtk() {
    const l = this.list.selectedLeg();
    const lim = l ? atkLimits(this.fms, l) : null;
    if (!l || !lim) return;
    this.list.startAtk(l, lim, (nm) => createAtk(this.fms, l, nm));
  }
  // A new user waypoint at present position, on the User WPT Information page.
  newUserWpt() {
    const s = this.app.sys;
    const g = s.sensors.gps;
    (s.ext.createUserWaypoint as ((p: { lat: number; lon: number }) => void) | undefined)?.({ lat: g.lat, lon: g.lon });
  }
  // LD WPT: a user waypoint USRxxx at the map pointer, added to the active plan before the highlighted
  // row (or at the end of the enroute waypoints).
  loadWaypoint() {
    if (!this.pan.active) return;
    const s = this.app.sys;
    const view = this.mapView(performance.now());
    const r: any = s.ext.map;
    const mc = r?.ctxFor?.(view, performance.now());
    if (!mc) return;
    const p = mc.toLatLon(this.pan.x, this.pan.y);
    let n = 0;
    let id = "USR000";
    while (s.db.find(id).some((f) => f.kind === "user")) id = `USR${String(++n).padStart(3, "0")}`;
    const u: UserWaypoint = { kind: "user", id, lat: p.lat, lon: p.lon };
    s.db.addUser(u);
    saveUsers(this.app);
    const fpl = this.fms.fpl;
    const it = this.list.selected();
    let idx = fpl.enroute.length;
    if (it?.row?.leg && fpl.enroute.includes(it.row.leg)) idx = fpl.enroute.indexOf(it.row.leg);
    else if (it?.row?.kind === "header" && it.row.section === "enroute") idx = 0;
    const leg = this.fms.insertEnroute(u, idx);
    if (leg) leg.user = true;
    this.pan.active = false;
  }
  private handlePan(ev: GduEvent): boolean {
    let P = this.pan;
    const R = this.map.rect;
    if (ev.kind === "knob" && (ev.knob === "PAN_X" || ev.knob === "PAN_Y")) {
      if (!P.active) {
        this.startPan();
        P = this.pan;
      }
      P.x += ev.knob === "PAN_X" ? ev.delta * 12 : 0;
      P.y += ev.knob === "PAN_Y" ? -ev.delta * 12 : 0;
      // At the edge the map moves under the pointer.
      const m = 24;
      const ox = P.x < R.x + m ? P.x - (R.x + m) : P.x > R.x + R.w - m ? P.x - (R.x + R.w - m) : 0;
      const oy = P.y < R.y + m ? P.y - (R.y + m) : P.y > R.y + R.h - m ? P.y - (R.y + R.h - m) : 0;
      if (ox || oy) {
        const proj = this.map.projector(this.mapView(performance.now()), performance.now());
        const c = P.center!;
        const [cx, cy] = proj(c.lat, c.lon);
        const r: any = this.app.sys.ext.map;
        const mc = r?.ctxFor?.(this.mapView(performance.now()), performance.now());
        if (mc) P.center = mc.toLatLon(cx + ox, cy + oy);
        P.x -= ox;
        P.y -= oy;
      }
      return true;
    }
    if (ev.kind === "key" && ev.key === "RANGE_PUSH") {
      if (P.active) P.active = false;
      else this.startPan();
      return true;
    }
    if (P.active && ev.kind === "key" && ev.key === "CLR") {
      P.active = false;
      return true;
    }
    return false;
  }
  // Where the map pointer is (for D-> to a MAPWPT).
  pointerPosition(): { lat: number; lon: number } | null {
    if (!this.pan.active) return null;
    const v = this.mapView(performance.now());
    const r: any = this.app.sys.ext.map;
    return r?.ctxFor?.(v, performance.now())?.toLatLon(this.pan.x, this.pan.y) ?? null;
  }
  private startPan() {
    const v = this.mapView(performance.now());
    this.pan = { active: true, x: v.rect.x + v.rect.w / 2, y: v.rect.y + v.rect.h / 2, center: { ...v.center } };
  }
  private mapView(now: number) {
    void now;
    const s = this.app.sys;
    const g = s.sensors.gps;
    const sel = this.list.selectedLeg();
    const selFix = sel ? sel.ptkFix ?? sel.fix : null;
    const center = this.pan.active && this.pan.center ? this.pan.center : selFix ?? (g.valid || g.dr ? { lat: g.lat, lon: g.lon } : this.fms.legs.find((l) => l.fix)?.fix ?? { lat: 47.5, lon: -122.3 });
    const view = this.map.view(center, selFix && sel ? { lat: selFix.lat, lon: selFix.lon, ident: sel.ident } : null);
    view.anchor = { x: 0.5, y: 0.5 };
    if (this.pan.active) view.pointer = { x: this.pan.x, y: this.pan.y };
    return view;
  }
  selectedWaypoint(): Facility | null {
    const l = this.list.selectedLeg();
    return l?.fac ?? null;
  }
  // D-> from this page: the highlighted waypoint.
  softkeys(): Level {
    const s = this.app.sys;
    const f = this.fms;
    const out: Level = new Array(12).fill(null);
    out[2] = { label: "Map Opt", disabled: () => true };
    if (this.pan.active) out[3] = { label: "LD WPT", press: () => this.loadWaypoint() };
    else if (this.list.entry?.busy) out[3] = { label: "LD AIRWY", disabled: () => !this.airwayEntry(), press: () => this.openAirway() };
    else out[3] = { label: "New WPT", press: () => this.newUserWpt() };
    out[4] = { label: "View", press: () => this.app.mfd.softkeys.open(this.viewLevel()) };
    out[5] = { label: "VNV Prof", disabled: () => !this.vnvOk(), press: () => this.vnvProf() };
    out[6] = { label: f.vnav.enabled ? "Cncl VNV" : "ENBL VNV", press: () => (f.vnav.enabled = !f.vnav.enabled) };
    out[7] = { label: "VNV D→", disabled: () => !this.vnvDtoLeg(), press: () => this.vnvDto() };
    out[8] = { label: "ATK OFS", disabled: () => { const l = this.list.selectedLeg(); return !l || !atkLimits(f, l); }, press: () => this.openAtk() };
    out[9] = { label: "ACT Leg", disabled: () => !this.actLegOk(), press: () => this.actLeg() };
    // Charts: the airport selected in the plan, else the destination (PG p405).
    out[10] = { label: "Charts", disabled: () => !s.ext.openCharts, press: () => s.ext.openCharts?.() };
    void s;
    return out;
  }
  private viewLevel(): Level {
    const out: Level = new Array(12).fill(null);
    out[4] = { label: "Wide", selected: () => this.wide, press: () => (this.wide = true) };
    out[5] = { label: "Narrow", selected: () => !this.wide, press: () => (this.wide = false) };
    out[6] = { label: "Leg-Leg", selected: () => !this.cum, press: () => (this.cum = false) };
    out[7] = { label: "CUM", selected: () => this.cum, press: () => (this.cum = true) };
    out[11] = { label: "Back", press: () => this.app.mfd.softkeys.back() };
    return out;
  }
  // A VNV target to show (and edit) in the Active VNV Profile box: with none, its fields are dashed
  // and the VNV Prof softkey is greyed (PG Fig 5-68).
  private vnvOk(): boolean {
    const v = this.fms.vnav;
    return !!(v.enabled && v.wpt && v.targetAlt !== null);
  }
  private vnvProf() {
    if (!this.vnvOk()) return;
    this.list.cursorOff();
    this.vnvCursor = "vs";
  }
  vnvDtoLeg(): FplLeg | null {
    const l = this.list.selectedLeg();
    const v = this.fms.vnav;
    if (l && v.designatedAlt(l) !== null) return l;
    if (this.list.cursor < 0) return null;
    return this.fms.legs.find((x) => v.designatedAlt(x) !== null && this.fms.active && this.fms.legs.indexOf(x) >= this.fms.legs.indexOf(this.fms.active)) ?? null;
  }
  vnvDto() {
    const l = this.vnvDtoLeg();
    if (!l) return;
    const a = this.fms.vnav.designatedAlt(l);
    this.confirm = new Confirm(`Activate vertical Direct-to to:  ${a}FT at ${l.ident}?`, ["OK", "CANCEL"], (b) => {
      this.confirm = null;
      if (b === "OK") this.fms.vnav.verticalDirectTo(l);
    }, () => (this.confirm = null));
  }
  actLegOk() {
    const l = this.list.selectedLeg();
    return !!l && (!!l.fix || l.pt !== "IF") && this.fms.legs.indexOf(l) > 0;
  }
  actLeg() {
    const l = this.list.selectedLeg();
    if (!l || !this.actLegOk()) return;
    const prev = this.fms.legs[this.fms.legs.indexOf(l) - 1];
    this.confirm = new Confirm(`Activate ${prev ? prev.ident + " → " : ""}${l.ident}?`, ["Activate", "Cancel"], (b) => {
      this.confirm = null;
      if (b === "Activate") this.fms.activateLeg(l, false);
    }, () => (this.confirm = null));
  }
  // The entry point for Load Airway: the waypoint before the highlighted row.
  airwayEntry(): AirwaySpot | null {
    return this.list.airwaySpot();
  }
  openAirway(spot = this.airwayEntry(), id?: string) {
    if (!spot) return;
    this.list.cancelEdit();
    this.keepCursor = true;
    this.pages().airway.open(this, this.list, spot, id);
  }
  menu(): Menu | null {
    const f = this.fms;
    const p = f.fpl;
    const sel = this.list.selectedLeg();
    const items = [
      { label: "Activate Leg", enabled: this.actLegOk(), action: () => this.actLeg() },
      { label: "Load Airway", enabled: !!this.airwayEntry(), action: () => this.openAirway() },
      { label: p.enroute.some((l) => l.airway?.collapsed) ? "Expand Airways" : "Collapse Airways", enabled: p.enroute.some((l) => l.airway), action: () => {
        const collapse = p.enroute.some((l) => l.airway && !l.airway.collapsed);
        for (const l of p.enroute) if (l.airway) l.airway.collapsed = collapse;
        f.changed();
      } },
      { label: "Hold At Waypoint", enabled: !!sel?.fix && !HOLD_LEGS.has(sel.pt), action: () => {
        const l = sel!;
        this.hold = new HoldWindow(this.app.sys, l.ident, l.dtkMag ?? 360, (h) => {
          this.hold = null;
          if (h) f.insertHold(l, h);
        });
      } },
      { label: "Hold At Present Position", enabled: this.app.sys.sensors.gps.valid, action: () => {
        this.hold = new HoldWindow(this.app.sys, "P.POS", Math.round(this.app.sys.sensors.gps.trackMag), (h) => {
          this.hold = null;
          if (h) f.holdAtPresentPosition(h);
        }, "Activate?");
      } },
      { label: "Create ATK Offset Waypoint", enabled: !!sel && !!atkLimits(f, sel), action: () => this.openAtk() },
      { label: "VNV D→", enabled: !!this.vnvDtoLeg(), action: () => this.vnvDto() },
      { label: "Select VNV Profile Window", enabled: this.vnvOk(), action: () => this.vnvProf() },
      { label: f.vnav.enabled ? "Cancel VNV" : "Enable VNV", enabled: true, action: () => (f.vnav.enabled = !f.vnav.enabled) },
      { label: "Delete Flight Plan", enabled: !p.isEmpty(), action: () => {
        this.confirm = new Confirm("Delete all waypoints in flight plan?", ["OK", "CANCEL"], (b) => {
          this.confirm = null;
          if (b === "OK") f.deletePlan();
        }, () => (this.confirm = null));
      } },
      { label: "Store Flight Plan", enabled: !p.isEmpty(), action: () => {
        this.confirm = new Confirm("Store flight plan?", ["OK", "CANCEL"], (b) => {
          this.confirm = null;
          if (b !== "OK") return;
          const slots = catalog.load();
          const i = slots.findIndex((x) => !x);
          if (i < 0) return;
          slots[i] = catalog.toRec(p);
          catalog.save(slots);
        }, () => (this.confirm = null));
      } },
      { label: "Invert Flight Plan", enabled: !p.isEmpty(), action: () => {
        this.confirm = new Confirm("Invert active flight plan?", ["OK", "CANCEL"], (b) => {
          this.confirm = null;
          if (b === "OK") f.invertPlan();
        }, () => (this.confirm = null));
      } },
      // Offered with or without an approach (PG Fig 5-66: enabled with only a departure loaded).
      { label: "Temperature Compensation", enabled: true, action: () => this.openWin(new TempCompWindow(this.app.sys, f, () => (this.win = null))) },
      { label: "Create New User Waypoint", enabled: true, action: () => this.newUserWpt() },
    ];
    const rm = (b: ProcBlock | null, label: string) => {
      if (!b) return;
      items.push({ label, enabled: true, action: () => {
        this.confirm = new Confirm(`Remove ${b.header.replace(/^[A-Za-z]+ – /, "")} from flight plan?`, ["OK", "CANCEL"], (k) => {
          this.confirm = null;
          if (k === "OK") this.list.removeBlock(b);
        }, () => (this.confirm = null));
      } });
    };
    rm(p.departure, "Remove Departure");
    rm(p.arrival, "Remove Arrival");
    rm(p.approach, "Remove Approach");
    items.push(
      { label: "Parallel Track", enabled: !p.isEmpty(), action: () => this.openWin(new PtkWindow(f, () => (this.win = null))) },
      { label: "Closest Point Of FPL", enabled: f.legs.some((l) => l.path.length >= 2), action: () => this.openWin(new ClosestPointWindow(this.app.sys, f, () => (this.win = null), () => saveUsers(this.app))) },
    );
    if (this.pan.active) items.push({ label: "Load Waypoint", enabled: true, action: () => this.loadWaypoint() });
    const m = new Menu("Page Menu", items, 560, 70, 440);
    return m;
  }

  handle(ev: GduEvent): boolean {
    if (this.confirm) return this.confirm.handle(ev);
    if (this.hold) return this.hold.handle(ev);
    if (this.win) return this.win.handle(ev);
    if (ev.kind === "knob" && ev.knob === "RANGE") {
      this.map.zoom(ev.delta);
      return true;
    }
    if (this.handlePan(ev)) return true;
    if (this.vnvCursor) return this.handleVnv(ev);
    if (ev.kind === "key" && ev.key === "FMS_PUSH") {
      // The cursor on or off; an entry in progress is dropped with it.
      if (this.list.cursor >= 0) this.list.cursorOff();
      else this.list.cursorOn();
      return true;
    }
    return this.list.handle(ev);
  }
  private handleVnv(ev: GduEvent): boolean {
    const v = this.fms.vnav;
    if (ev.kind === "knob") {
      if (ev.knob === "FMS_OUTER") this.vnvCursor = this.vnvCursor === "vs" ? "fpa" : "vs";
      if (ev.knob === "FMS_INNER") {
        const d = Math.sign(ev.delta);
        if (this.vnvCursor === "fpa") v.fpa = Math.max(0.1, Math.min(6, Math.round((v.fpa + d * 0.1) * 10) / 10));
        else {
          const cur = v.vsTarget() ?? -500;
          v.setVsTarget(Math.max(-2500, Math.min(-100, Math.round(cur / 50) * 50 - d * 50)));
        }
      }
      return true;
    }
    if (ev.key === "FMS_PUSH" || ev.key === "CLR" || ev.key === "ENT") {
      if (ev.key === "ENT" && this.vnvCursor === "vs") {
        this.vnvCursor = "fpa";
        return true;
      }
      this.vnvCursor = null;
      return true;
    }
    return false;
  }

  draw(ctx: Ctx, now: number) {
    const s = this.app.sys;
    rect(ctx, 151, 55, 873, 683, UI.bg);
    // Map behind (the wide view covers most of it).
    this.map.rect = { x: 151, y: 55, w: 440, h: 683 };
    const sel = this.list.selectedLeg();
    const view = this.mapView(now);
    this.map.draw(ctx, view, now);
    // The map pointer (as on the map pages): a white arrow, tip at the point.
    if (this.pan.active) {
      ctx.save();
      ctx.translate(this.pan.x, this.pan.y);
      ctx.beginPath();
      ctx.moveTo(0, 0);
      ctx.lineTo(0, 17);
      ctx.lineTo(4.5, 13);
      ctx.lineTo(8, 20);
      ctx.lineTo(11, 18.5);
      ctx.lineTo(7.5, 11.5);
      ctx.lineTo(13, 11.5);
      ctx.closePath();
      ctx.fillStyle = "#fff";
      ctx.strokeStyle = "#000";
      ctx.lineWidth = 2;
      ctx.stroke();
      ctx.fill();
      ctx.restore();
    }
    // The PFD changed the plan while this page was editing it: the edit is dropped. (PG p193)
    if (this.fms.pfdEdits !== this.pfdEditsSeen) {
      if (this.list.busy && !this.confirm) {
        this.list.cancelEdit();
        this.confirm = notice("Flight Plan Modified By Other User", () => (this.confirm = null));
      }
      this.pfdEditsSeen = this.fms.pfdEdits;
    }
    const B = this.wide ? WIDE : NARROW;
    box(ctx, B.x, B.y, B.w, B.h, "Active Flight Plan");
    const dis = this.cum ? "CUM" : "DIS";
    const cols = this.wide
      ? // The wide view adds fuel remaining, ETE, ETA and the bearing to each waypoint (PG p210). [EST] columns
        [{ key: "DTK" as const, x: B.x + 330 }, { key: dis as "DIS", x: B.x + 425 }, { key: "ALT" as const, x: B.x + 525 }, { key: "FUEL" as const, x: B.x + 630 }, { key: "ETE" as const, x: B.x + 705 }, { key: "ETA" as const, x: B.x + 775 }, { key: "BRG" as const, x: B.x + 840 }]
      : [{ key: "DTK" as const, x: B.x + 220 }, { key: dis as "DIS", x: B.x + 295 }, { key: "ALT" as const, x: B.x + 388 }]; // PG Fig 5-48 (scaled): value right edges 816/892/983
    this.list.draw(ctx, now, { x: B.x + 18, y: B.y + 108, w: B.w - 6, rowH: 34, rows: 10, size: SIZE.label, cols, headerY: B.y + 71.5, commentY: B.y + 31.5, commentX: B.x + 54 });
    // Active VNV Profile.
    this.drawVnv(ctx);
    // Selected Waypoint Weather.
    box(ctx, 596, 627, 420, 78, "Selected Waypoint Weather"); // Fig 5-48: y 627-705
    const wx = s.ext.weather;
    const apt = sel?.fac?.kind === "airport" ? sel.fac.ident : null;
    if (wx && apt) {
      const m = wx.metar(apt);
      if (m) {
        const lines = m.raw.match(/.{1,52}(\s|$)/g) ?? [m.raw];
        lines.slice(0, 3).forEach((l, i) => text(ctx, l.trim(), 606, 648 + i * 18, UI.value, SIZE.tiny));
      }
    }
    footer(ctx, 'Press the "FPL" key to view the previous page', 806, 727);
    this.list.drawOverlays(ctx, { x: 290, y: 140, w: 300 }, { x: 806, y: 330 });
    if (this.hold) this.hold.draw(ctx, now, "MFD");
    if (this.win) this.win.draw(ctx, now, "MFD");
    if (this.confirm) this.confirm.draw(ctx, 806, 330);
  }
  private drawVnv(ctx: Ctx) {
    const v = this.fms.vnav;
    // PG Fig 5-48 (scaled 0.633): the box top (title line) at y 512, 98 px tall, rows at +28.5/+57/+87.5.
    const x = 596, y = 512, w = 420;
    box(ctx, x, y, w, 98, "Active VNV Profile");
    const ok = this.vnvOk();
    if (!ok) this.vnvCursor = null;
    const r1 = y + 28.5, r2 = y + 57, r3 = y + 87.5;
    text(ctx, "WPT", x + 8, r1, UI.value, SIZE.small);
    text(ctx, ok ? v.wpt!.ident : "__________", x + 66, r1, ok ? UI.cyan : UI.value, SIZE.label);
    vu(ctx, ok ? String(v.targetAlt) : "_____", "FT", x + 291, r1, ok ? UI.cyan : UI.value);
    const before = ok && (v.todSec ?? 0) > 0;
    text(ctx, before || !ok ? "TOD" : "BOD", x + 300, r1, UI.value, SIZE.small);
    text(ctx, ok ? fmtEte(before ? v.todSec : v.bodSec) : "__:__", x + 400, r1, UI.value, SIZE.label, "right");
    text(ctx, "VS TGT", x + 8, r2, UI.value, SIZE.small);
    const vst = ok ? v.vsTarget() : null;
    vu(ctx, vst !== null ? String(Math.round(vst / 10) * 10) : "_____", "FPM", x + 179, r2, vst !== null ? UI.cyan : UI.value, SIZE.label, this.vnvCursor === "vs");
    text(ctx, "FPA", x + 236, r2, UI.value, SIZE.small);
    hlText(ctx, ok ? `−${v.fpa.toFixed(1)}°` : "____°", x + 385, r2, ok ? UI.cyan : UI.value, this.vnvCursor === "fpa", SIZE.label, "right");
    text(ctx, "VS REQ", x + 8, r3, UI.value, SIZE.small);
    vu(ctx, ok && v.vsReq !== null ? String(Math.round(v.vsReq / 10) * 10) : "_____", "FPM", x + 179, r3, UI.value);
    text(ctx, "V DEV", x + 236, r3, UI.value, SIZE.small);
    vu(ctx, ok && v.vdev !== null ? String(Math.round(v.vdev)) : "_____", "FT", x + 396, r3, UI.value); // PG Fig 5-48 columns
  }
}

// ---- Flight Plan Catalog ----------------------------------------------------------------------------------
export class CatalogPage implements MfdPage {
  group = "FPL" as const;
  name = "Flight Plan Catalog";
  index = 0;
  first = 0;
  cursor = false;
  confirm: Confirm | null = null;
  map: MapPane;
  private slots: (catalog.PlanRec | null)[] = catalog.load();
  private preview: { i: number; plan: FlightPlan | null } = { i: -1, plan: null };
  // The SD card's file list (Import) and the file name being written (Export).
  files: PopList<sd.SdFile> | null = null;
  fileName: TextEdit | null = null;
  private notices: string[] = [];
  constructor(public app: App, public fms: Fms, public pages: () => FplPages) {
    this.map = new MapPane(app.sys, "MFD_FPL", 50);
  }
  enter() {
    this.slots = catalog.load();
    this.preview.i = -1;
    // A stored plan with a waypoint the database does not have.
    if (this.slots.some((r) => r?.enroute.some((w) => (w as any).locked))) this.app.sys.alerts.post("fms-fplwptlock", MSG.fplWptLock, "message");
    else this.app.sys.alerts.clear("fms-fplwptlock");
  }
  // Messages shown one after another, each with OK.
  private say(msgs: string[]) {
    this.notices.push(...msgs);
    const next = () => {
      const m = this.notices.shift();
      this.confirm = m ? notice(m, next) : null;
    };
    if (!this.confirm) next();
  }
  importPlan() {
    const list = sd.files();
    if (!list.length) {
      this.say([sd.SD_MSG.none]);
      return;
    }
    this.files = new PopList(list, (f) => f.name.replace(/\.fpl$/i, ""), (f) => {
      this.files = null;
      const go = () => {
        const r = sd.importFile(this.app.sys, f);
        saveUsers(this.app);
        if (r.rec) {
          this.slots[this.index] = r.rec;
          catalog.save(this.slots);
          this.preview.i = -1;
          if (r.messages.includes(sd.SD_MSG.truncated)) this.app.sys.alerts.post("fms-fpltrunc", MSG.fplTrunc, "message");
          if (r.rec.enroute.some((w) => (w as any).locked)) this.app.sys.alerts.post("fms-fplwptlock", MSG.fplWptLock, "message");
        }
        this.say(r.messages);
      };
      // A user-waypoint file does not touch the slot; a plan onto a used slot asks first.
      if (this.rec() && /<route-point>/.test(f.text)) this.ask("Overwrite existing flight plan?", go);
      else go();
    }, () => (this.files = null));
  }
  exportPlan() {
    const p = this.planOf(this.index);
    if (!p) return;
    this.fileName = new TextEdit(sd.defaultName(p), 20);
  }
  private finishExport() {
    const p = this.planOf(this.index);
    const name = this.fileName!.value().trim();
    this.fileName = null;
    if (!p) return;
    this.say([sd.exportPlan(p, name) ? sd.SD_MSG.exported : sd.SD_MSG.exportFailed]);
  }
  cursorActive() {
    return this.cursor;
  }
  private rec() {
    return this.slots[this.index];
  }
  private planOf(i: number): FlightPlan | null {
    if (this.preview.i === i) return this.preview.plan;
    const r = this.slots[i];
    const p = r ? catalog.fromRec(this.app.sys, r) : null;
    if (p) compileStored(this.app.sys, p);
    this.preview = { i, plan: p };
    return p;
  }
  private ask(q: string, run: () => void) {
    this.confirm = new Confirm(q, ["OK", "CANCEL"], (b) => {
      this.confirm = null;
      if (b === "OK") run();
    }, () => (this.confirm = null));
  }
  activate(invert = false) {
    const p = this.planOf(this.index);
    if (!p) return;
    if (p.enroute.some((l) => l.locked)) {
      this.app.sys.alerts.post("fms-lockedfpl", MSG.lockedFpl, "message");
      return;
    }
    this.ask(invert ? "Invert and activate stored flight plan?" : "Activate stored flight plan?", () => {
      const np = catalog.fromRec(this.app.sys, this.rec()!);
      this.fms.replacePlan(np);
      if (invert) this.fms.invertPlan();
      const a = this.app.mfd.find("FPL", "Active Flight Plan");
      if (a) this.app.mfd.show(a);
    });
  }
  copy() {
    const r = this.rec();
    const free = this.slots.findIndex((x) => !x);
    if (!r || free < 0) return;
    this.ask(`Copy to flight plan ${String(free + 1).padStart(2, "0")}?`, () => {
      this.slots[free] = JSON.parse(JSON.stringify(r));
      catalog.save(this.slots);
    });
  }
  del() {
    if (!this.rec()) return;
    this.ask(`Delete flight plan ${String(this.index + 1).padStart(2, "0")}?`, () => {
      this.slots[this.index] = null;
      catalog.save(this.slots);
      this.preview.i = -1;
    });
  }
  edit(create = false) {
    if (create) {
      const free = this.slots.findIndex((x) => !x);
      if (free < 0) return;
      this.index = free;
    }
    this.pages().stored.open(this.index, () => {
      this.slots = catalog.load();
      this.preview.i = -1;
    });
  }
  softkeys(): Level {
    const has = () => !!this.rec();
    const out: Level = new Array(12).fill(null);
    out[2] = { label: "Map Opt", disabled: () => true };
    out[3] = { label: "New", press: () => this.edit(true) };
    out[4] = { label: "Activate", disabled: () => !has(), press: () => this.activate() };
    out[5] = { label: "Invert", disabled: () => !has(), press: () => this.activate(true) };
    out[6] = { label: "Edit", disabled: () => !has(), press: () => this.edit() };
    out[7] = { label: "Copy", disabled: () => !has(), press: () => this.copy() };
    out[8] = { label: "Delete", disabled: () => !has(), press: () => this.del() };
    out[9] = { label: "Import", disabled: () => !sd.cardInserted(), press: () => this.importPlan() };
    out[10] = { label: "Export", disabled: () => !has() || !sd.cardInserted(), press: () => this.exportPlan() };
    return out;
  }
  menu(): Menu {
    const has = !!this.rec();
    return new Menu("Page Menu", [
      { label: "Create New Flight Plan", action: () => this.edit(true) },
      { label: "Activate Flight Plan", enabled: has, action: () => this.activate() },
      { label: "Invert & Activate FPL?", enabled: has, action: () => this.activate(true) },
      { label: "Edit Flight Plan", enabled: has, action: () => this.edit() },
      { label: "Copy Flight Plan", enabled: has, action: () => this.copy() },
      { label: "Delete Flight Plan", enabled: has, action: () => this.del() },
      { label: "Delete All", enabled: this.slots.some((x) => x) && this.app.sys.sim.get("OnGround") > 0.5, action: () => this.ask("Delete all flight plans?", () => {
        this.slots = this.slots.map(() => null);
        catalog.save(this.slots);
      }) },
      { label: "Import Flight Plan", enabled: sd.cardInserted(), action: () => this.importPlan() },
      { label: "Export Flight Plan", enabled: has && sd.cardInserted(), action: () => this.exportPlan() },
    ]);
  }
  handle(ev: GduEvent): boolean {
    if (this.confirm) return this.confirm.handle(ev);
    if (this.files) return this.files.handle(ev);
    if (this.fileName) {
      const e = this.fileName;
      if (ev.kind === "knob") {
        if (ev.knob === "FMS_INNER") e.spin(ev.delta);
        else if (ev.knob === "FMS_OUTER") e.step(ev.delta);
        return true;
      }
      if (ev.key === "ENT") this.finishExport();
      else if (ev.key === "CLR" || ev.key === "FMS_PUSH") this.fileName = null;
      else if (/^CHAR_/.test(ev.key as string)) e.type((ev.key as string).slice(5));
      return true;
    }
    if (ev.kind === "knob" && ev.knob === "RANGE") {
      this.map.zoom(ev.delta);
      return true;
    }
    if (ev.kind === "key" && ev.key === "FMS_PUSH") {
      this.cursor = !this.cursor;
      return true;
    }
    if (!this.cursor) return false;
    if (ev.kind === "knob" && (ev.knob === "FMS_INNER" || ev.knob === "FMS_OUTER")) {
      this.index = Math.max(0, Math.min(catalog.SLOTS - 1, this.index + Math.sign(ev.delta)));
      return true;
    }
    if (ev.kind === "key" && ev.key === "ENT") {
      // A stored plan: the choice of activating (ENT again, PG p202 step 3) or editing it (the large
      // knob to EDIT, then ENT). [EST] the choice window's look. An empty slot: a new plan there.
      if (this.rec()) {
        this.confirm = new Confirm("", ["ACTIVATE", "EDIT"], (b) => {
          this.confirm = null;
          if (b === "ACTIVATE") this.activate();
          else if (b === "EDIT") this.edit();
        }, () => (this.confirm = null));
      } else this.edit(true);
      return true;
    }
    if (ev.kind === "key" && ev.key === "CLR") {
      this.del();
      return true;
    }
    return false;
  }
  draw(ctx: Ctx, now: number) {
    const s = this.app.sys;
    rect(ctx, 151, 55, 873, 683, UI.bg);
    const p = this.planOf(this.index);
    this.map.rect = { x: 151, y: 55, w: 440, h: 683 };
    const fixes = p ? p.legs().filter((l) => l.fix).map((l) => l.fix!) : [];
    const center = fixes.length ? { lat: fixes.reduce((t, f) => t + f.lat, 0) / fixes.length, lon: fixes.reduce((t, f) => t + f.lon, 0) / fixes.length } : s.sensors.gps;
    const view = this.map.view(center);
    this.map.draw(ctx, view, now);
    // The stored plan's route in white over the map.
    if (p && fixes.length > 1) drawRoute(ctx, this.map, view, now, p.legs());
    const x = 596, w = 420;
    const used = this.slots.filter((x) => x).length;
    box(ctx, x, 70, w, 54, "Flight Plan Catalog");
    text(ctx, "Used", x + 12, 97, UI.value, SIZE.small);
    text(ctx, String(used), x + 70, 97, UI.value, SIZE.label);
    text(ctx, "Empty", x + 220, 97, UI.value, SIZE.small);
    text(ctx, String(catalog.SLOTS - used), x + 290, 97, UI.value, SIZE.label);
    box(ctx, x, 142, w, 381, "Flight Plan List");
    const rows = 12;
    this.first = scrollFirst(this.index, catalog.SLOTS, rows, this.first);
    for (let k = 0; k < rows; k++) {
      const i = this.first + k;
      const y = 166 + k * 29.5;
      text(ctx, String(i + 1), x + 46, y, UI.value, SIZE.label, "right");
      hlText(ctx, catalog.recName(this.slots[i]), x + 62, y, UI.cyan, this.cursor && i === this.index, SIZE.label);
    }
    scrollbar(ctx, x + w - 10, 150, 365, catalog.SLOTS, rows, this.first);
    box(ctx, x, 541, w, 140, "Flight Plan Info");
    const labels = ["Departure", "Destination", "Total Distance", "Enroute Safe Altitude"];
    labels.forEach((l, i) => text(ctx, l, x + 12, 566 + i * 30, UI.value, SIZE.small));
    if (p) {
      const legs = p.legs();
      const first = p.originAirport()?.ident ?? legs[0]?.ident ?? "";
      const last = p.destAirport()?.ident ?? legs[legs.length - 1]?.ident ?? "";
      text(ctx, first, x + w - 14, 566, UI.value, SIZE.label, "right");
      text(ctx, last, x + w - 14, 596, UI.value, SIZE.label, "right");
      const tot = legs.reduce((t, l) => t + (l.seg === "missed" ? 0 : l.legDist ?? 0), 0);
      const [v, u] = fmtNm(tot);
      vu(ctx, v, u, x + w - 14, 626, UI.value);
      const esa = routeSafeAlt(s, legs.filter((l) => l.fix && l.seg !== "missed").map((l) => l.fix!));
      if (esa === null) vu(ctx, "_____", altUnit(s), x + w - 14, 656, UI.value);
      else vu(ctx, String(Math.round(toAlt(s, esa))), altUnit(s), x + w - 14, 656, UI.value);
    }
    footer(ctx, 'Press the "FPL" key to view the previous page', 806, 727);
    // Import: the card's flight plan files. Export: the file name to write.
    if (this.files || this.fileName) {
      roundRect(ctx, 616, 160, 380, this.files ? 330 : 140, 6, "#262a2b", "#b8bec2", 2);
      text(ctx, this.files ? "Import Flight Plan" : "Export Flight Plan", 806, 176, UI.value, SIZE.small, "center");
      if (this.files) {
        text(ctx, `Into flight plan ${String(this.index + 1).padStart(2, "0")}`, 632, 204, UI.value, SIZE.small);
        this.files.draw(ctx, 632, 220, 348, 9);
      } else {
        text(ctx, "File Name", 632, 210, UI.value, SIZE.small);
        this.fileName!.draw(ctx, 632, 240, SIZE.label);
        text(ctx, ".fpl", 940, 240, UI.value, SIZE.small);
        text(ctx, 'Press "ENT" to export', 806, 278, UI.value, SIZE.small, "center");
      }
    }
    if (this.confirm) this.confirm.draw(ctx, 806, 330);
  }
}

// ---- Stored Flight Plan -------------------------------------------------------------------------------------
export class StoredFplPage implements MfdPage {
  group = "FPL" as const;
  name = "Stored Flight Plan";
  hidden = true;
  slot = 0;
  plan = new FlightPlan();
  list: PlanList;
  map: MapPane;
  confirm: Confirm | null = null;
  private onClose: () => void = () => {};
  constructor(public app: App, public fms: Fms, public pages: () => FplPages) {
    const host: PlanHost = { fpl: () => this.plan, changed: () => this.changed(), fms, isActive: false };
    this.list = new PlanList(app.sys, host, { altColumn: true, rows: 14 });
    this.list.onLoadAirway = (spot, id) => this.openAirway(spot, id);
    this.map = new MapPane(app.sys, "MFD_FPL", 50);
  }
  keepCursor = false;
  leave() {
    if (this.keepCursor) {
      this.keepCursor = false;
      this.list.cancelEdit();
    }
  }
  openAirway(spot = this.list.airwaySpot(), id?: string) {
    if (!spot) return;
    this.list.cancelEdit();
    this.keepCursor = true;
    this.pages().airway.open(this, this.list, spot, id);
  }
  // A new user waypoint at present position, on the User WPT Information page.
  private newUserWpt() {
    const g = this.app.sys.sensors.gps;
    (this.app.sys.ext.createUserWaypoint as ((p: { lat: number; lon: number }) => void) | undefined)?.({ lat: g.lat, lon: g.lon });
  }
  open(slot: number, onClose: () => void) {
    this.slot = slot;
    const r = catalog.load()[slot];
    this.plan = r ? catalog.fromRec(this.app.sys, r) : new FlightPlan();
    compileStored(this.app.sys, this.plan);
    this.onClose = onClose;
    this.list.cursorOn();
    this.app.mfd.show(this);
  }
  changed() {
    compileStored(this.app.sys, this.plan);
    const slots = catalog.load();
    slots[this.slot] = this.plan.isEmpty() ? null : catalog.toRec(this.plan);
    catalog.save(slots);
  }
  title() {
    return "FPL – Stored Flight Plan";
  }
  cursorActive() {
    return this.list.cursor >= 0;
  }
  private loadProc(k: ProcKind) {
    const pages = this.pages().proc();
    const apt = k === "DP" ? this.plan.originAirport() : this.plan.destAirport();
    pages[k].open(apt, -1, "proc", (b) => {
      if (k === "DP") this.plan.departure = b;
      else if (k === "STAR") this.plan.arrival = b;
      else this.plan.approach = b;
      this.changed();
    });
  }
  private activate() {
    this.confirm = new Confirm("Activate stored flight plan?", ["OK", "CANCEL"], (b) => {
      this.confirm = null;
      if (b !== "OK") return;
      const r = catalog.load()[this.slot];
      if (r) this.fms.replacePlan(catalog.fromRec(this.app.sys, r));
      const a = this.app.mfd.find("FPL", "Active Flight Plan");
      if (a) this.app.mfd.show(a);
    }, () => (this.confirm = null));
  }
  softkeys(): Level {
    const out: Level = new Array(12).fill(null);
    out[2] = { label: "Map Opt", disabled: () => true };
    // With the Waypoint Information window up, LD AIRWY in New WPT's place (PG p194 step 4).
    if (this.list.entry?.busy) out[3] = { label: "LD AIRWY", disabled: () => !this.list.airwaySpot(), press: () => this.openAirway() };
    else out[3] = { label: "New WPT", press: () => this.newUserWpt() };
    out[5] = { label: "LD DP", press: () => this.loadProc("DP") };
    out[6] = { label: "LD STAR", press: () => this.loadProc("STAR") };
    out[7] = { label: "LD APR", press: () => this.loadProc("APR") };
    out[9] = { label: "Activate", disabled: () => this.plan.isEmpty(), press: () => this.activate() };
    return out;
  }
  menu(): Menu {
    const p = this.plan;
    const items = [
      { label: "Load Airway", enabled: !!this.list.airwaySpot(), action: () => this.openAirway() },
      { label: p.enroute.some((l) => l.airway?.collapsed) ? "Expand Airways" : "Collapse Airways", enabled: p.enroute.some((l) => l.airway), action: () => {
        const collapse = p.enroute.some((l) => l.airway && !l.airway.collapsed);
        for (const l of p.enroute) if (l.airway) l.airway.collapsed = collapse;
        this.changed();
      } },
      { label: "Load Departure", action: () => this.loadProc("DP") },
      { label: "Load Arrival", action: () => this.loadProc("STAR") },
      { label: "Load Approach", action: () => this.loadProc("APR") },
      { label: "Activate", enabled: !p.isEmpty(), action: () => this.activate() },
    ];
    // Each asks first, as from the header with CLR (PG p205).
    for (const [b, l] of [[p.departure, "Remove Departure"], [p.arrival, "Remove Arrival"], [p.approach, "Remove Approach"]] as [ProcBlock | null, string][])
      if (b) items.push({ label: l, action: () => {
        this.confirm = new Confirm(`Remove ${b.header.replace(/^[A-Za-z]+ – /, "")} from flight plan?`, ["OK", "CANCEL"], (k) => {
          this.confirm = null;
          if (k === "OK") this.list.removeBlock(b);
        }, () => (this.confirm = null));
      } });
    return new Menu("Page Menu", items);
  }
  handle(ev: GduEvent): boolean {
    if (this.confirm) return this.confirm.handle(ev);
    if (ev.kind === "knob" && ev.knob === "RANGE") {
      this.map.zoom(ev.delta);
      return true;
    }
    // The push with an entry in progress drops the entry; else it leaves to the catalog (PG p201).
    if (ev.kind === "key" && ev.key === "FMS_PUSH" && this.list.busy && !this.list.confirm) {
      this.list.cancelEdit();
      return true;
    }
    if (ev.kind === "key" && ev.key === "FMS_PUSH" && !this.list.busy) {
      // FMS push leaves back to the catalog.
      this.list.cursorOff();
      this.onClose();
      const c = this.app.mfd.find("FPL", "Flight Plan Catalog");
      if (c) this.app.mfd.show(c);
      return true;
    }
    return this.list.handle(ev);
  }
  draw(ctx: Ctx, now: number) {
    rect(ctx, 151, 55, 873, 683, UI.bg);
    this.map.rect = { x: 151, y: 55, w: 440, h: 683 };
    const fixes = this.plan.legs().filter((l) => l.fix).map((l) => l.fix!);
    // Centred on the highlighted waypoint, else on the plan; the stored route drawn over it (Fig 5-51).
    const selFix = this.list.selectedLeg()?.fix ?? null;
    const center = selFix ?? (fixes.length ? { lat: fixes.reduce((t, f) => t + f.lat, 0) / fixes.length, lon: fixes.reduce((t, f) => t + f.lon, 0) / fixes.length } : this.app.sys.sensors.gps);
    const view = this.map.view(center);
    this.map.draw(ctx, view, now);
    drawRoute(ctx, this.map, view, now, this.plan.legs());
    const B = { x: 596, y: 63, w: 420, h: 640 };
    box(ctx, B.x, B.y, B.w, B.h, "Stored Flight Plan");
    text(ctx, String(this.slot + 1), B.x + 30, B.y + 28, UI.value, SIZE.label, "right");
    this.list.draw(ctx, now, { x: B.x + 18, y: B.y + 108, w: B.w - 6, rowH: 34, rows: 15, size: SIZE.label, cols: [{ key: "DTK", x: B.x + 220 }, { key: "DIS", x: B.x + 295 }, { key: "ALT", x: B.x + 388 }], headerY: B.y + 71.5, commentY: B.y + 31.5, commentX: B.x + 54 });
    footer(ctx, 'Press the "FPL" key to view the previous page', 806, 727);
    this.list.drawOverlays(ctx, { x: 290, y: 140, w: 300 }, { x: 806, y: 330 });
    if (this.confirm) this.confirm.draw(ctx, 806, 330);
  }
}

// ---- Select Airway ---------------------------------------------------------------------------------------------
// "FPL – Select Airway" (PG Figs 5-52 / 5-53): the map previews the airway, the right column has the
// Entry, Airway, Exit and Sequence boxes and "Load?". Opened from the Active or a Stored Flight Plan
// page; CLR or the FMS push goes back to it, Load? inserts the airway there.
export class SelectAirwayPage implements MfdPage {
  group = "FPL" as const;
  name = "Select Airway";
  hidden = true;
  sel: AirwaySelect | null = null;
  private from: MfdPage | null = null;
  map: MapPane;
  constructor(public app: App, public fms: Fms) {
    this.map = new MapPane(app.sys, "MFD_FPL", 50);
  }
  title() {
    return "FPL – Select Airway";
  }
  cursorActive() {
    return true;
  }
  open(from: MfdPage, list: PlanList, spot: AirwaySpot, preselect?: string) {
    this.from = from;
    const back = () => {
      if (this.from) this.app.mfd.show(this.from, false);
    };
    this.sel = new AirwaySelect(this.app.sys, spot, () => list.host.fpl(), (last) => {
      back();
      list.airwayLoaded(last);
    }, back, preselect);
    this.app.mfd.show(this);
  }
  softkeys(): Level {
    return [];
  }
  handle(ev: GduEvent): boolean {
    if (ev.kind === "knob" && ev.knob === "RANGE") {
      this.map.zoom(ev.delta);
      return true;
    }
    if (!this.sel) return false;
    return this.sel.handle(ev);
  }
  draw(ctx: Ctx, now: number) {
    rect(ctx, 151, 55, 873, 683, UI.bg);
    this.map.rect = { x: 151, y: 55, w: 590, h: 683 };
    const a = this.sel;
    const e = a?.spot.entry ?? null;
    const view = this.map.view(e?.fix ?? this.app.sys.sensors.gps);
    this.map.draw(ctx, view, now);
    if (!a) return;
    const pv = a.shown();
    const sq = a.seqTo(pv.airway, pv.exitIdx);
    if (e?.fix && pv.airway) {
      const proj = this.map.projector(view, now);
      ctx.save();
      ctx.beginPath();
      ctx.rect(151, 55, 590, 683);
      ctx.clip();
      ctx.strokeStyle = "#ffffff";
      ctx.lineWidth = 3;
      ctx.beginPath();
      [e.fix, ...sq].forEach((q, i) => {
        const [x, y] = proj(q.lat, q.lon);
        if (i) ctx.lineTo(x, y);
        else ctx.moveTo(x, y);
      });
      ctx.stroke();
      ctx.restore();
    }
    const x = 744, w = 275;
    box(ctx, x, 64, w, 44, "Entry");
    text(ctx, e?.ident ?? "____", x + 12, 86, UI.cyan, SIZE.label);
    box(ctx, x, 122, w, 44, "Airway");
    // The field under an open list shows the list's choice, highlighted (PG fig 5-52/5-53).
    const awShown = a.field === "airway" && a.list ? a.list.items[a.list.index] : a.airway?.id;
    hlText(ctx, awShown ?? "______", x + 12, 144, UI.cyan, a.field === "airway", SIZE.label, "left", a.list && a.field === "airway" ? w - 28 : 0);
    box(ctx, x, 180, w, 44, "Exit");
    const exShown = a.field === "exit" && a.list ? pv.airway?.fixes[pv.exitIdx]?.id : a.airway && a.exitIdx >= 0 ? a.airway.fixes[a.exitIdx].id : undefined;
    hlText(ctx, exShown ?? "______", x + 12, 202, UI.cyan, a.field === "exit", SIZE.label, "left", a.list && a.field === "exit" ? w - 28 : 0);
    box(ctx, x, 238, w, 400, "Sequence");
    // The leg the airway adds: its exit, the course from the entry and the distance along it.
    const sl = a.sequenceLine(pv);
    if (sl) {
      text(ctx, sl.id, x + 12, 262, UI.cyan, SIZE.label);
      text(ctx, fmtCrs(sl.crs), x + 160, 262, UI.value, SIZE.label, "right");
      const [v, u] = fmtNm(sl.nm);
      vu(ctx, v, u, x + w - 12, 262, UI.value, SIZE.label);
    }
    btn(ctx, "Load?", x + w / 2, 670, a.field === "load", a.seq().length > 0, SIZE.label, "center");
    if (a.list) a.list.draw(ctx, x + 12, a.field === "airway" ? 158 : 216, 92, 16);
    if (a.confirm) a.confirm.draw(ctx, 806, 330);
  }
}

// A plan's route in white over a map pane (the catalog's and the stored plan's preview).
function drawRoute(ctx: Ctx, map: MapPane, view: ReturnType<MapPane["view"]>, now: number, legs: FplLeg[]) {
  const proj = map.projector(view, now);
  const R = map.rect;
  ctx.save();
  ctx.beginPath();
  ctx.rect(R.x, R.y, R.w, R.h);
  ctx.clip();
  ctx.strokeStyle = "#ffffff";
  ctx.lineWidth = 3;
  ctx.beginPath();
  for (const l of legs) {
    const pts = l.flown.length >= 2 ? l.flown : l.fix ? [[l.fix.lat, l.fix.lon]] : [];
    for (const q of pts) {
      const [x, y] = proj(q[0], q[1]);
      ctx.lineTo(x, y);
    }
  }
  ctx.stroke();
  ctx.restore();
}
export { COL };
