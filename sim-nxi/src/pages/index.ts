// MFD pages: WPT, NRST, Aux, checklists, charts, the power-up page, and the PFD Nearest Airports
// window. What this module puts in sys.ext for the others:
//   openCharts(ident?, procedure?)  WPT - Airport Information in its chart view (the Charts softkeys)
//   chartsFor(ident)                true when charts exist for the airport
//   openChecklist(emergency?)       the checklist page (MFD SK12)
//   nearestAirports(count?)         the nearest airports with the Aux - System Setup filter
//   airspaceAlerts()                the airspace alert list (inside / ahead / near)
//   flightTimerS                    Aux - Utility's flight timer, seconds (the FLT data bar field)
//   espEnabled, voice, baroTransitionAlert   Aux - System Setup 2 / 1 settings
//   createUserWaypoint(pos, name?)  a new user waypoint (the map pointer's "Create WPT")
//   pfdWindows.nrst                 the PFD Nearest Airports window
import type { App } from "../app";
import type { Airport } from "../nav/navdb";
import { AirportPage } from "./wpt-airport";
import { NavaidPage } from "./wpt-navaids";
import { UserWptPage, dropTemporary, loadUsers } from "./wpt-user";
import { NrstAirports, NrstAirspaces, NrstFrequencies, NrstSimple, airspaceAlerts, airspaceDb, nearestAirports, pfdNearestWindow } from "./nrst";
import { SystemSetupPage, applySettings } from "./aux-setup";
import { DatabasesPage, databases, GpsStatusPage, SystemStatusPage, TripPlanningPage, UtilityPage, UtilityState } from "./aux-pages";
import { XmPage, XmRadio } from "./xm";
import { ChecklistPage } from "./checklist";
import { PowerUpPage } from "./startup";
import { MvDbUpdate } from "./mvdb";
import { checklistFile, dbCardInserted } from "../fms/sdcard";
import { DbUpdate } from "./dbupdate";
import { charts } from "./charts";
import { Connext } from "./connext";
import { SatPhonePage } from "./phone";
import { PhonePopups } from "./phone-popups";
import { FlightDataLogger } from "../fms/datalog";

export function install(app: App) {
  const s = app.sys;
  const mfd = app.mfd;
  loadUsers(app);
  charts.load();
  void airspaceDb(app);

  // WPT.
  const apt = new AirportPage(app);
  mfd.register(apt);
  mfd.register(new NavaidPage(app, "int"));
  mfd.register(new NavaidPage(app, "ndb"));
  mfd.register(new NavaidPage(app, "vor"));
  mfd.register(new NavaidPage(app, "vrp"));
  const user = new UserWptPage(app);
  mfd.register(user);
  // NRST.
  mfd.register(new NrstAirports(app));
  mfd.register(new NrstSimple(app, "int"));
  mfd.register(new NrstSimple(app, "ndb"));
  mfd.register(new NrstSimple(app, "vor"));
  mfd.register(new NrstSimple(app, "vrp"));
  mfd.register(new NrstSimple(app, "user"));
  mfd.register(new NrstFrequencies(app));
  mfd.register(new NrstAirspaces(app));
  // Aux.
  const util = new UtilityState();
  mfd.register(new TripPlanningPage(app));
  mfd.register(new UtilityPage(app, util));
  mfd.register(new GpsStatusPage(app));
  mfd.register(new SystemSetupPage(app));
  // XM Radio / XM Information (GDL 69A SXM).
  let xm: XmRadio | null = null;
  if (s.equipment.siriusXm) {
    const radio = (xm = new XmRadio(app));
    mfd.register(new XmPage(app, radio));
    s.ext.xmRadio = radio;
    app.updaters.push((dt) => radio.update(dt));
  }
  // Satellite Phone (GSR 56 Iridium): Telephone and Text Messaging.
  let connext: Connext | null = null;
  let phonePopups: PhonePopups | null = null;
  if (s.equipment.connext) {
    const cx = (connext = new Connext(s));
    const phone = new SatPhonePage(app, cx);
    mfd.register(phone);
    const pp = (phonePopups = new PhonePopups(app, cx, phone));
    mfd.popups.push(pp);
    mfd.titleIcons = (ctx, x, y, now) => pp.drawTitleIcons(ctx, x, y, now);
    s.ext.connext = cx;
    app.updaters.push((dt) => {
      cx.update(dt);
      pp.update();
    });
  }
  mfd.register(new SystemStatusPage(app));
  const dbPage = new DatabasesPage(app);
  mfd.register(dbPage);
  // Database updates from the card in the MFD's bottom slot (instructor: SD cards).
  const dbu = new DbUpdate(app, dbPage.activate);
  dbPage.upd = dbu;
  app.updaters.push((dt) => dbu.update(dt));
  s.ext.dbCardChanged = (inserted: boolean) => {
    if (inserted && s.power.mfdReady && s.power.on) dbu.start();
    if (!inserted) dbu.abort(true);
  };
  // Checklists (hidden page).
  const ckl = new ChecklistPage(app);
  mfd.register(ckl);
  // The checklist file is read from the top SD card as the MFD powers up (PG p442): an invalid file or
  // none ("Checklist File: Invalid" / "N/A" on the power-up page) leaves the Checklist softkey off.
  let cklFile = checklistFile();
  s.ext.checklistFile = () => cklFile;
  s.ext.checklistAvailable = () => cklFile === "valid";
  mfd.openChecklist = () => ckl.open();
  mfd.checklistAvailable = () => cklFile === "valid";
  ckl.available = () => cklFile === "valid";
  s.ext.openChecklist = (emergency?: boolean) => {
    if (cklFile === "valid") ckl.open(!!emergency);
  };

  // Power-up page.
  const pu = new PowerUpPage(app);
  mfd.startup = pu;
  // The GRS1 magnetic variation database prompt, after the power-up page (instructor: ext.grsMvDbOld).
  const mvdb = new MvDbUpdate(app);
  const ack = pu.ack.bind(pu);
  pu.ack = () => {
    ack();
    mvdb.check();
  };
  app.updaters.push((dt) => mvdb.update(dt));
  // Flight data logging to the top card (PG p415).
  const dataLog = new FlightDataLogger(app);
  (s.ext as { dataLog?: FlightDataLogger }).dataLog = dataLog;
  app.updaters.push((dt) => dataLog.update(dt));

  // Charts and other hooks.
  s.ext.chartsFor = (ident: string) => charts.has(ident);
  s.ext.openCharts = (ident?: string, procedure?: string) => {
    const from = mfd.current;
    let a: Airport | null | undefined = ident ? s.db.airport(ident) : null;
    if (!a) a = (from as any)?.selectedWaypoint?.()?.kind === "airport" ? (from as any).selectedWaypoint() : null;
    mfd.show(apt);
    if (a) apt.setAirport(a);
    apt.goBack = from !== apt ? from : null;
    const cat = procedure ? (/^(I|R|H|L|V|N|S|Q|B|P|X|J|D)/.test(procedure) && a?.approaches?.some((p) => p.ident === procedure) ? "apr" : a?.sids?.some((p) => p.id === procedure) ? "dp" : "star") : "info";
    apt.showChart(cat as any, procedure);
  };
  s.ext.nearestAirports = (count = 25) => nearestAirports(app, count);
  s.ext.airspaceAlerts = () => airspaceAlerts(app);
  // The map pointer's ENT on open ground (PG p174): the User WPT page with the position captured and
  // the name to enter; Go Back returns to the map.
  s.ext.createUserWaypoint = (pos: { lat: number; lon: number }, name?: string) => {
    const from = mfd.current;
    (s.ext.wptRoundTrip as ((p: unknown, f: unknown) => void) | undefined)?.(user, from);
    mfd.show(user);
    user.goBack = from !== user ? from : null;
    user.startFromMap(pos, name);
    mfd.softkeys.home();
  };
  s.ext.pfdWindows.nrst = () => pfdNearestWindow(app) as any;
  applySettings(app);

  // Flight timer, trip statistics, scheduler; the power-up resets.
  let prevAv: boolean | null = null;
  let prevOn: boolean | null = null;
  let prevReady: boolean | null = null;
  app.updaters.push((dt) => {
    util.update(s, dt);
    s.ext.flightTimerS = util.flightS;
    const av = !!(s.power.mainBus ?? s.power.avionics), on = !!s.power.on; // the MFD's bus (cns)
    if (prevAv === false && av) {
      pu.acked = false;
      cklFile = checklistFile();
    }
    if (prevOn === true && !on) {
      dropTemporary(app);
      ckl.powerDown();
    }
    // The MFD up with the bottom card in: the update starts; the power gone: it stops.
    const ready = !!s.power.mfdReady && av;
    if (prevReady === false && ready && dbCardInserted()) dbu.start();
    if (prevReady && !ready) dbu.abort(false);
    prevReady = ready;
    if (prevOn === false && on) {
      // The standby databases marked (cyan arrows) become active.
      const now = s.time.utc.getTime();
      dbu.powerUp(databases(s).filter((d) => dbPage.arrowed(d, now)).map((d) => d.name));
      util.powerUp();
      s.ext.espEnabled = s.settings.sys.esp !== false; // ESP comes on at each power-up [PG]
    }
    prevAv = av;
    prevOn = on;
  });
  const prevScenario = s.ext.onScenario;
  s.ext.onScenario = () => {
    prevScenario?.();
    prevAv = prevOn = prevReady = null;
    dbu.reset();
    if (dbCardInserted() && s.sensors.poweredFor >= 999) dbu.start(); // warm start with the card in
    // Cold scenarios show the power-up page once the MFD has booted; warm ones start past it.
    pu.acked = s.sensors.poweredFor >= 999;
    cklFile = checklistFile();
    util.powerUp();
    util.odometer = util.trip = util.tripS = util.maxGs = 0;
    util.airborne = false;
    ckl.powerDown();
    applySettings(app);
    if (xm) xm.bootS = s.sensors.poweredFor >= 999 ? 999 : 0;
    if (connext) {
      connext.reset();
      if (s.sensors.poweredFor >= 999) connext.warmStart();
      if (phonePopups) phonePopups.smsPending = phonePopups.viewing = null;
    }
  };
  const prevExtras = s.ext.stateExtras;
  s.ext.stateExtras = () => ({
    ...(prevExtras ? prevExtras() : {}),
    pages: {
      mfdPage: `${mfd.current.group}/${mfd.current.name}`,
      powerUpPage: pu.active(),
      mvDb: mvdb.phase === "idle" ? null : { phase: mvdb.phase, progress: Math.round(mvdb.progress) },
      flightTimerS: Math.round(util.flightS),
      users: s.db.users.length,
      checklist: `${ckl.g}/${ckl.l}`,
      charts: charts.state,
      wptAirport: apt.apt?.ident ?? null,
      wptView: apt.view,
      phone: connext ? { cockpit: connext.cockpit(), external: connext.external(), bars: connext.bars(), registered: connext.registered, unread: connext.unread(), messages: connext.stored().length, contacts: connext.contacts.length, popup: phonePopups?.active() ?? false } : null,
    },
  });
}
