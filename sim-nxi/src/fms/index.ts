// Flight management: flight plans, procedures, guidance, VNAV, and its windows and pages.
//
// Hooks this module fills:
//   sys.fms                      the FMS (FmsApi), updated every frame
//   sys.ext.pfdWindows.fpl       the PFD Flight Plan window (FPL key on the PFD)
//   sys.ext.pfdWindows.direct    the PFD Direct To window (D-> key on the PFD)
//   sys.ext.pfdWindows.proc      the PFD Procedures window (PROC key on the PFD)
//   sys.ext.procKey("MFD")       the MFD's PROC key: the Procedures window on the MFD
//   sys.ext.navStatusText(now)   the right field of the PFD's navigation status box ("TOD within 1 minute")
//   sys.ext.navStatusLeft(now)   the left field's annunciation (turn advisories, "Arriving at waypoint")
//   sys.ext.fmsOpenDirect(d, f)  opens the Direct To window on a display with a waypoint
//   sys.ext.fmsOpenProc(kind, airport, approachIdent?)  a PROC loading page (NRST / WPT pages' APR softkeys)
//   sys.ext.stateExtras          adds `fms` to nxi.state()
//   sys.ext.directKey("MFD")     the MFD frame's D-> key: the Direct To window on the page's waypoint, or
//                                on a MAPWPT where the map pointer is
//   sys.ext.storedPlans()        the catalog's plans as FlightPlanViews by slot (Aux - Trip Planning)
//   sys.ext.loadProcedure(req)   loads a procedure the WPT pages selected
//   sys.ext.openProcLoading(kind, airport, id)  a PROC loading page on a procedure
import type { App } from "../app";
import type { Facility, Airport, UserWaypoint } from "../nav/navdb";
import { COL, Ctx, SIZE, roundRect, text } from "../gdu/draw";
import type { GduEvent } from "../gdu/events";
import { Menu, drawMenu } from "../gdu/menu";
import type { PfdWindow } from "../pfd/windows";
import { Fms } from "./fms";
import { HOLD_LEGS } from "./plan";
import { PlanList } from "./list";
import { DirectWindow, activeWaypointFacility } from "./direct";
import { HoldWindow } from "./hold";
import { AirwaySelect, drawAirwayWindow } from "./airway";
import { PfdProcLoad, ProcKind, ProcLoadPage, ProcMenu, ensurePainter } from "./proc";
import { ActiveFplPage, CatalogPage, FplPages, SelectAirwayPage, StoredFplPage } from "./pages";
import { Confirm, UI } from "./ui";
import { installTestHooks } from "./testhooks";
import { ClosestPointWindow, FmsWindow, PtkWindow, TempCompWindow, atkLimits, createAtk } from "./windows";
import * as catalog from "./catalog";
import { distance } from "../nav/geo";
const RETAIN_KEY = "nxi.fms.active.v1";
import { buildApproach, buildArrival, buildDeparture } from "./plan";
import { compileStored } from "./list";
import type { FlightPlanView } from "../sys/contracts";

export function install(app: App) {
  const s = app.sys;
  const fms = new Fms(s, app);
  s.fms = fms;
  s.ext.fms = fms;
  app.updaters.push((dt) => fms.update(dt));

  // ---- MFD pages ----------------------------------------------------------------------------------
  let procPages: Record<ProcKind, ProcLoadPage>;
  const pages: FplPages = {} as FplPages;
  pages.active = new ActiveFplPage(app, fms, () => pages);
  pages.catalog = new CatalogPage(app, fms, () => pages);
  pages.stored = new StoredFplPage(app, fms, () => pages);
  pages.airway = new SelectAirwayPage(app, fms);
  procPages = {
    DP: new ProcLoadPage(app, fms, "DP", () => procPages),
    STAR: new ProcLoadPage(app, fms, "STAR", () => procPages),
    APR: new ProcLoadPage(app, fms, "APR", () => procPages),
  };
  pages.proc = () => procPages;
  for (const p of [pages.active, pages.catalog, pages.stored, pages.airway, procPages.DP, procPages.STAR, procPages.APR]) app.mfd.register(p);
  ensurePainter(s);
  // Parallel track: the original route stays on the map, thin and grey, beside the offset one. [EST] style
  (s.ext.mapPainters ??= []).push({
    draw(ctx: CanvasRenderingContext2D, mc: any, phase: "under" | "over" | "top") {
      if (phase !== "under" || !fms.ptk || fms.ptkOriginal.length < 2) return;
      ctx.save();
      ctx.strokeStyle = "#a0a0a0";
      ctx.lineWidth = 2;
      ctx.setLineDash([8, 6]);
      ctx.beginPath();
      fms.ptkOriginal.forEach((q, i) => {
        const [x, y] = mc.toScreen(q.lat, q.lon);
        if (i) ctx.lineTo(x, y);
        else ctx.moveTo(x, y);
      });
      ctx.stroke();
      ctx.restore();
    },
  });

  // ---- MFD windows: Direct To and Procedures (modal) ------------------------------------------------
  const openMfdDirect = (f?: Facility | null) => {
    const target = f ?? app.mfd.current.selectedWaypoint?.() ?? activeWaypointFacility(s, fms);
    const w = new DirectWindow(s, fms, "MFD", target ?? null, () => {
      if (app.mfd.modal === modal) app.mfd.modal = null;
    });
    const modal = { draw: (ctx: Ctx, now: number) => w.draw(ctx, now), handle: (ev: GduEvent) => w.handle(ev), softkeys: () => [], direct: w };
    app.mfd.modal = modal;
  };
  const openMfdProc = () => {
    if ((app.mfd.modal as any)?.procMenu) {
      app.mfd.modal = null;
      return;
    }
    const m = new ProcMenu(s, fms, "MFD", (k) => procPages[k].open(null), () => {
      if (app.mfd.modal === modal) app.mfd.modal = null;
    });
    const modal = { procMenu: true, draw: (ctx: Ctx) => m.draw(ctx), handle: (ev: GduEvent) => m.handle(ev) };
    app.mfd.modal = modal;
  };
  // D-> on the MFD: the frame sends it here. A map pointer that rests on open ground makes a MAPWPT
  // (a temporary user waypoint) there; on a facility, that facility. (PG p184)
  s.ext.directKey = (d: "PFD" | "MFD") => {
    if (d === "PFD") {
      app.pfd.openWindow("direct");
      return;
    }
    const cur: any = app.mfd.current;
    let target: Facility | null = null;
    const ptr = cur?.pointer?.active ? cur.pointer : cur?.pan?.active ? cur.pan : null;
    if (ptr) {
      const hit = ptr.hit as { ident?: string; kind?: string; x?: number; y?: number } | null | undefined;
      let at: { lat: number; lon: number } | null = null;
      try {
        at = typeof cur.pointerLatLon === "function" ? cur.pointerLatLon() : cur.pointerPosition?.() ?? null;
      } catch {
        at = null;
      }
      if (hit?.ident && at) target = s.db.findOne(hit.ident, at) ?? null;
      if (!target && at) target = mapWaypoint(at);
    }
    openMfdDirect(target ?? undefined);
  };
  const mapWaypoint = (at: { lat: number; lon: number }): Facility => {
    for (const u of s.db.users.filter((x) => x.id === "MAPWPT")) s.db.removeUser(u);
    const u: UserWaypoint = { kind: "user", id: "MAPWPT", lat: at.lat, lon: at.lon, temporary: true };
    s.db.addUser(u);
    return u;
  };
  s.ext.procKey = (d: "PFD" | "MFD") => {
    if (d === "MFD") openMfdProc();
    else app.pfd.toggleWindow("proc");
  };
  s.ext.fmsOpenDirect = (d: "PFD" | "MFD", f: Facility | null) => {
    if (d === "MFD") openMfdDirect(f);
    else {
      pfdDirectTarget = f;
      app.pfd.openWindow("direct");
    }
  };
  s.ext.fmsOpenProc = (kind: ProcKind, airport: Airport | null, approachIdent?: string) => {
    const pg = procPages[kind];
    let idx = -1;
    if (approachIdent && airport) {
      pg.sel.reset(airport);
      idx = pg.sel.procs().findIndex((p) => ("ident" in p ? p.ident : p.id) === approachIdent);
    }
    pg.open(airport, idx, idx >= 0 ? "trans" : "proc");
  };

  s.ext.openProcLoading = (kind: ProcKind, airport: string, id?: string) => {
    const a = s.db.airport(airport) ?? null;
    (s.ext.fmsOpenProc as (k: ProcKind, a: Airport | null, id?: string) => void)(kind, a, id);
  };
  // A procedure chosen on the WPT - Airport Information page's DP / STAR / APR views, into the active plan.
  s.ext.loadProcedure = (r: { kind: ProcKind; airport: string; id: string; runway: string | null; transition: string | null; activate?: boolean }) => {
    const a = s.db.airport(r.airport);
    if (!a) return false;
    if (r.kind === "APR") {
      const ap = a.approaches?.find((x) => x.ident === r.id);
      if (!ap) return false;
      fms.loadApproach(buildApproach(s.db, a, ap, r.transition && r.transition !== "Vectors" ? r.transition : r.transition === "Vectors" ? "VECTORS" : null), !!r.activate);
      return true;
    }
    const list = r.kind === "DP" ? a.sids : a.stars;
    const p = list?.find((x) => x.id === r.id);
    if (!p) return false;
    if (r.kind === "DP") fms.loadDeparture(buildDeparture(s.db, a, p, r.runway, r.transition));
    else fms.loadArrival(buildArrival(s.db, a, p, r.transition, r.runway));
    return true;
  };
  // The stored plans for Aux - Trip Planning: index = slot - 1 (null for an empty slot), up to the last used.
  let storedKey = "";
  let storedViews: (FlightPlanView | null)[] = [];
  s.ext.storedPlans = () => {
    const slots = catalog.load();
    const key = JSON.stringify(slots);
    if (key === storedKey) return storedViews;
    storedKey = key;
    let last = -1;
    slots.forEach((r, i) => r && (last = i));
    storedViews = slots.slice(0, last + 1).map((r) => {
      if (!r) return null;
      const p = catalog.fromRec(s, r);
      compileStored(s, p);
      const legs = p.legs();
      return {
        name: p.name(),
        legs: legs.map((l) => ({ ident: l.ident, lat: l.fix?.lat ?? l.end?.lat ?? null, lon: l.fix?.lon ?? l.end?.lon ?? null, kind: l.pt, dtk: l.dtkMag, dis: l.legDist, cumDis: null, procedure: l.block?.header ?? null, isMissed: l.seg === "missed", isFaf: l.roles.includes("FAF"), isMap: l.roles.includes("MAP"), isHold: HOLD_LEGS.has(l.pt), flyover: l.flyover })),
        activeIndex: -1,
        fromIndex: -1,
        approachLoaded: p.approach ? p.approach.header.replace(/^Approach – /, "") : null,
        directTo: null,
        missedActive: false,
        version: 1,
      } as FlightPlanView;
    });
    return storedViews;
  };

  // ---- PFD windows ------------------------------------------------------------------------------------
  let pfdDirectTarget: Facility | null = null;
  s.ext.pfdWindows.direct = (pfd: any): PfdWindow => {
    const prev = pfd.window as any;
    const sel: Facility | null = pfdDirectTarget ?? prev?.selectedWaypoint?.() ?? activeWaypointFacility(s, fms);
    pfdDirectTarget = null;
    const w = new DirectWindow(s, fms, "PFD", sel, () => {
      if (pfd.window === win) pfd.closeWindow();
    });
    const win: PfdWindow & { direct: DirectWindow } = { id: "direct", draw: (ctx, now) => w.draw(ctx, now), handle: (ev) => w.handle(ev) || (ev.kind === "knob" && (ev.knob === "FMS_INNER" || ev.knob === "FMS_OUTER")), cursor: true, direct: w };
    return win;
  };
  s.ext.pfdWindows.proc = (pfd: any): PfdWindow => {
    const win: PfdWindow & { inner: { draw(ctx: Ctx): void; handle(ev: GduEvent): boolean } } = {
      id: "proc",
      cursor: true,
      inner: null as any,
      draw: (ctx) => win.inner.draw(ctx),
      handle: (ev) => win.inner.handle(ev),
    };
    const close = () => {
      if (pfd.window === win) pfd.closeWindow();
    };
    const m = new ProcMenu(s, fms, "PFD", (k) => {
      // The selection continues in the same window slot.
      const l = new PfdProcLoad(s, fms, k, close);
      win.inner = l;
      pfd.window = win;
    }, close);
    win.inner = m;
    return win;
  };
  s.ext.pfdWindows.fpl = (pfd: any): PfdWindow => new PfdFplWindow(app, fms, () => {
    if (pfd.window?.id === "fpl") pfd.closeWindow();
  });

  // ---- PFD navigation status box ---------------------------------------------------------------------------
  s.ext.navStatusText = () => fms.statusRight();
  s.ext.navStatusLeft = (now: number) => fms.statusLeft(now);
  const pfd: any = app.pfd;
  if (pfd && typeof pfd.drawNavStatus === "function") {
    const orig = pfd.drawNavStatus.bind(pfd);
    pfd.drawNavStatus = (ctx: Ctx, now: number) => {
      orig(ctx, now);
      // Until the PFD draws ext.navStatusLeft itself: paint the left field over its leg text.
      if (s.ext.pfdDrawsNavStatusLeft) return;
      const m = fms.statusLeft(now);
      const vtf = fms.vtf && fms.guidance.active && fms.active && !fms.missedActive;
      const hold = fms.active && HOLD_LEGS.has(fms.active.pt) && fms.guidance.active;
      if (!m && !vtf && !hold) return;
      roundRect(ctx, 261, 1, 276, 25, 3, "#2b363b");
      if (m) {
        if (!m.flash || Math.floor(now / 500) % 2 === 0) text(ctx, m.text, 399, 14, "#ffffff", SIZE.label, "center", 500);
      } else if (vtf) {
        text(ctx, `vtf  ⟶  ${fms.guidance.toIdent ?? ""}`, 399, 14, COL.magenta, SIZE.large, "center");
      } else if (hold) {
        text(ctx, `${fms.active!.turn === "L" ? "⟲" : "⟳"} HOLD`, 399, 14, COL.magenta, SIZE.large, "center");
      }
    };
  }

  // ---- State and scenarios ------------------------------------------------------------------------------
  const prevExtras = s.ext.stateExtras;
  s.ext.stateExtras = () => ({ ...(prevExtras ? prevExtras() : {}), ...fms.state() });
  const prevScenario = s.ext.onScenario;
  s.ext.onScenario = () => {
    prevScenario?.();
    fms.deletePlan();
    fms.dto = null;
    fms.active = null;
    fms.vnav.enabled = true;
    fms.vnav.vdto = null;
    fms.reset();
    // Power-up from cold: the last active plan comes back if the aircraft is on the ground at its origin
    // and it was last changed within 12 hours. (PG p186)
    try {
      const saved = JSON.parse(localStorage.getItem(RETAIN_KEY) ?? "null") as { at: number; rec: catalog.PlanRec } | null;
      const g = { lat: s.sim.get("Latitude"), lon: s.sim.get("Longitude") };
      const o = saved?.rec.origin;
      if (saved && o && s.power.bootedAt < 0 && s.sim.get("OnGround") > 0.5 && Date.now() - saved.at < 12 * 3600e3 && distance(g, o) < 3) {
        fms.replacePlan(catalog.fromRec(s, saved.rec));
      }
    } catch {
      /* nothing kept */
    }
  };
  // Keep the active plan for the next power-up.
  let keptVersion = -1;
  fms.onChange.push(() => {
    if (fms.version === keptVersion) return;
    keptVersion = fms.version;
    try {
      if (fms.fpl.isEmpty()) localStorage.removeItem(RETAIN_KEY);
      else localStorage.setItem(RETAIN_KEY, JSON.stringify({ at: Date.now(), rec: catalog.toRec(fms.fpl) }));
    } catch {
      /* storage blocked */
    }
  });
  // A plan for a scenario (called after the scenario has placed the aircraft): a destination, an approach
  // (activated or not) and the leg to make active, by its ident and segment, from the present position.
  s.ext.fmsSetup = (o: { origin?: string; enroute?: string[]; dest?: string; approach?: [string, string, string | null]; activate?: boolean; missed?: boolean; leg?: { ident: string; pt?: string; seg?: string } }) => {
    const api = (window as any).nxiFms;
    api.plan({ origin: o.origin, enroute: o.enroute, dest: o.dest });
    if (o.approach) api.approach(o.approach[0], o.approach[1], o.approach[2], !!o.activate);
    if (o.missed) fms.activateMissed();
    if (o.leg) {
      const l = fms.legs.find((x) => x.ident === o.leg!.ident && (!o.leg!.pt || x.pt === o.leg!.pt) && (!o.leg!.seg || x.seg === o.leg!.seg));
      if (l) {
        fms.activateLeg(l, false);
        if (l.seg === "missed") fms.missedActive = true;
      }
    }
  };
  installTestHooks(app, fms, pages, procPages);
}

// ---- PFD Flight Plan window ------------------------------------------------------------------------------
class PfdFplWindow implements PfdWindow {
  id = "fpl";
  cursor = true;
  list: PlanList;
  menu: Menu | null = null;
  confirm: Confirm | null = null;
  hold: HoldWindow | null = null;
  win: FmsWindow | null = null;
  // The Select Airway window, in the list's place (LD AIRWY on the PFD: Load Airway, the AIRWAY list).
  airway: AirwaySelect | null = null;
  constructor(public app: App, public fms: Fms, public dismiss: () => void) {
    this.list = new PlanList(app.sys, { fpl: () => fms.fpl, changed: () => {
      fms.pfdEdits++;
      fms.changed();
    }, fms, isActive: true }, { altColumn: false, rows: 6, comment: false });
    this.list.onLoadAirway = (spot, id) => this.openAirway(spot, id);
    // The cursor is on as soon as the window opens.
    this.list.cursorOn();
  }
  selectedWaypoint(): Facility | null {
    return this.list.selectedLeg()?.fac ?? null;
  }
  openAirway(spot = this.list.airwaySpot(), id?: string) {
    if (!spot) return;
    this.list.cancelEdit();
    this.airway = new AirwaySelect(this.app.sys, spot, () => this.fms.fpl, (last) => {
      this.airway = null;
      this.list.airwayLoaded(last);
    }, () => (this.airway = null), id);
  }
  handle(ev: GduEvent): boolean {
    if (this.airway) {
      this.airway.handle(ev);
      return true;
    }
    if (this.hold) return this.hold.handle(ev);
    if (this.win) return this.win.handle(ev) || ev.kind === "knob";
    if (this.confirm) return this.confirm.handle(ev);
    if (this.menu) {
      if (this.menu.handle(ev)) {
        if (this.menu.closed) this.menu = null;
        return true;
      }
      if (ev.kind === "key" && (ev.key === "MENU" || ev.key === "CLR" || ev.key === "FMS_PUSH")) this.menu = null;
      return true;
    }
    if (ev.kind === "key" && ev.key === "MENU") {
      this.menu = this.makeMenu();
      return true;
    }
    if (ev.kind === "key" && ev.key === "FMS_PUSH") {
      // An entry in progress is dropped (the window stays); else the window closes.
      if (this.list.busy && !this.list.confirm) this.list.cancelEdit();
      else if (!this.list.busy) this.dismiss();
      else return this.list.handle(ev);
      return true;
    }
    if (ev.kind === "key" && ev.key === "CLR" && !this.list.busy && this.list.cursor <= 0) return false;
    if (this.list.handle(ev)) return true;
    return ev.kind === "knob" && (ev.knob === "FMS_INNER" || ev.knob === "FMS_OUTER");
  }
  private makeMenu(): Menu {
    const f = this.fms;
    const p = f.fpl;
    const l = this.list.selectedLeg();
    const ask = (q: string, run: () => void) => {
      this.confirm = new Confirm(q, ["OK", "CANCEL"], (b) => {
        this.confirm = null;
        if (b === "OK") run();
      }, () => (this.confirm = null));
    };
    const close = () => (this.win = null);
    const s = this.app.sys;
    const vnvLeg = l && f.vnav.designatedAlt(l) !== null ? l : null;
    const items = [
      { label: "Activate Leg", enabled: !!l && f.legs.indexOf(l) > 0, action: () => {
        const prev = f.legs[f.legs.indexOf(l!) - 1];
        this.confirm = new Confirm(`Activate ${prev ? prev.ident + " → " : ""}${l!.ident}?`, ["Activate", "Cancel"], (b) => {
          this.confirm = null;
          if (b === "Activate") f.activateLeg(l!, false);
        }, () => (this.confirm = null));
      } },
      { label: "Load Airway", enabled: !!this.list.airwaySpot(), action: () => this.openAirway() },
      { label: p.enroute.some((x) => x.airway?.collapsed) ? "Expand Airways" : "Collapse Airways", enabled: p.enroute.some((x) => x.airway), action: () => {
        const collapse = p.enroute.some((x) => x.airway && !x.airway.collapsed);
        for (const x of p.enroute) if (x.airway) x.airway.collapsed = collapse;
        f.changed();
      } },
      { label: "Hold At Waypoint", enabled: !!l?.fix && !HOLD_LEGS.has(l.pt), action: () => {
        this.hold = new HoldWindow(this.app.sys, l!.ident, l!.dtkMag ?? 360, (h) => {
          this.hold = null;
          if (h) f.insertHold(l!, h);
        });
      } },
      { label: "Hold At Present Position", enabled: s.sensors.gps.valid, action: () => {
        this.hold = new HoldWindow(s, "P.POS", Math.round(s.sensors.gps.trackMag), (h) => {
          this.hold = null;
          if (h) f.holdAtPresentPosition(h);
        }, "Activate?");
      } },
      { label: "Create ATK Offset Waypoint", enabled: !!l && !!atkLimits(f, l), action: () => this.list.startAtk(l!, atkLimits(f, l!)!, (nm) => createAtk(f, l!, nm)) },
      { label: "VNV D→", enabled: !!vnvLeg, action: () => ask(`Activate vertical Direct-to to:  ${f.vnav.designatedAlt(vnvLeg!)}FT at ${vnvLeg!.ident}?`, () => f.vnav.verticalDirectTo(vnvLeg!)) },
      { label: f.vnav.enabled ? "Cancel VNV" : "Enable VNV", enabled: true, action: () => (f.vnav.enabled = !f.vnav.enabled) },
      { label: "Delete Flight Plan", enabled: !p.isEmpty(), action: () => ask("Delete all waypoints in flight plan?", () => f.deletePlan()) },
      { label: "Store Flight Plan", enabled: !p.isEmpty(), action: () => ask("Store flight plan?", () => {
        const slots = catalog.load();
        const i = slots.findIndex((x) => !x);
        if (i >= 0) {
          slots[i] = catalog.toRec(p);
          catalog.save(slots);
        }
      }) },
      { label: "Invert Flight Plan", enabled: !p.isEmpty(), action: () => ask("Invert active flight plan?", () => f.invertPlan()) },
      { label: "Temperature Compensation", enabled: true, action: () => (this.win = new TempCompWindow(s, f, close)) },
    ];
    for (const [b, lab] of [[p.departure, "Remove Departure"], [p.arrival, "Remove Arrival"], [p.approach, "Remove Approach"]] as const)
      if (b) items.push({ label: lab, enabled: true, action: () => ask(`Remove ${b.header.replace(/^[A-Za-z]+ – /, "")} from flight plan?`, () => this.list.removeBlock(b)) });
    items.push(
      { label: "Parallel Track", enabled: !p.isEmpty(), action: () => (this.win = new PtkWindow(f, close)) },
      { label: "Closest Point Of FPL", enabled: f.legs.some((x) => x.path.length >= 2), action: () => (this.win = new ClosestPointWindow(s, f, close, () => {})) },
    );
    return new Menu("Page Menu", items, 470, 300, 300);
  }
  draw(ctx: Ctx, now: number) {
    const x = 720, w = 302, h = 260, y = 712 - h;
    roundRect(ctx, x + 1, y + 1, w - 2, h - 2, 7, "#292d2c", "#b8bec2", 2);
    roundRect(ctx, x + 3, y + 3, w - 6, 19, 5, "#33383a");
    text(ctx, "Flight Plan", x + w / 2, y + 12, COL.cyan, 16, "center");
    this.list.draw(ctx, now, { x: x + 14, y: y + 86, w: w - 8, rowH: 29, rows: 6, size: SIZE.body, cols: [{ key: "DTK", x: x + 200 }, { key: "DIS", x: x + 290 }], headerY: y + 62, commentY: y + 38, commentX: x + 60 });
    // The Waypoint Information window (and its lists) to the left, high enough for the lists to fit.
    this.list.drawOverlays(ctx, { x: x - 304, y: Math.min(y - 60, 712 - 370), w: 300 }, { x: x - 170, y: y + 60 });
    if (this.hold) this.hold.draw(ctx, now, "PFD");
    if (this.win) this.win.draw(ctx, now, "PFD");
    if (this.confirm) this.confirm.draw(ctx, x - 170, y + 60);
    if (this.airway) drawAirwayWindow(ctx, this.airway);
    if (this.menu) drawMenu(ctx, this.menu, now);
    void UI;
  }
}
