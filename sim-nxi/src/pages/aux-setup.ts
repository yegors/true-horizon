// Aux - System Setup 1 and 2: crew profiles, date and time, display units, the BARO transition alert,
// airspace alerts, the arrival alert, the flight director format, the MFD data bar fields, GPS CDI
// scaling, COM channel spacing, the nearest airport filter (Setup 1); ESP and the voice (Setup 2).
// Every change is kept (settings.save) and applied where the system uses it.
import type { App } from "../app";
import type { Level } from "../gdu/softkeys";
import { putFile } from "../fms/sdcard";
import { Settings, type SystemSettings } from "../sys/settings";
import { Menu } from "../gdu/menu";
import { Confirm, Dialog, InfoPage, key } from "./base";
import { DIGITS, Field, NumberEdit, SlotEdit, drawNumberEdit, drawSlotEdit, numberField, optionField, secsToSlots, slotField, slotsToSecs } from "./fields";
import { Dropdown } from "./dropdown";
import { DATA_BAR_DEFAULT, DATA_BAR_OPTIONS } from "./databar";
import { Ctx, SIZE, line, rect, text } from "../gdu/draw";
import { UI, box, button, field, fmtClock, fmtDate, option, pageBackground, valueUnit, measure, wrapText } from "./ui";
import { IdentEdit } from "./ident";

type S = SystemSettings;
const NAV_ANGLE: [S["units"]["navAngle"], string, string][] = [["MAGNETIC", "Magnetic", "(°)"], ["TRUE", "True", "(°T)"]];
const DIST: [S["units"]["distance"], string, string][] = [["NM", "Nautical", "(NM,KT)"], ["KM", "Metric", "(KM,KPH)"]];
const ALT: [S["units"]["altitude"], string, string][] = [["FEET", "Feet", "(FT,FPM)"], ["METERS", "Meters", "(MT,MPM)"]];
const TEMP: [S["units"]["temp"], string, string][] = [["°C", "Celsius", "(°C)"], ["°F", "Fahrenheit", "(°F)"]];
const FUEL: [S["units"]["fuel"], string, string][] = [["GALLONS", "Gallons", "(GAL,GAL/HR)"], ["IMP GALS", "Imp Gallons", "(IG,IG/HR)"], ["KILOGRAMS", "Kilograms", "(KG,KG/HR)"], ["LITERS", "Liters", "(LT,LT/HR)"], ["POUNDS", "Pounds", "(LB,LB/HR)"]];
const POS: [S["units"]["position"], string, string][] = [["HDDD°MM'SS.S\"", "HDDD°MM'SS.S\"", ""], ["HDDD°MM.MM'", "HDDD°MM.MM'", ""], ["MGRS", "MGRS", ""], ["UTM/UPS", "UTM/UPS", ""]];
const TIME_FMT: [S["dateTimeFormat"], string][] = [["LOCAL 12hr", "Local 12hr"], ["LOCAL 24hr", "Local 24hr"], ["UTC", "UTC"]];
const SURF: [S["nearestAirport"]["runwaySurface"], string][] = [["ANY", "Any"], ["HARD ONLY", "Hard Only"], ["HARD/SOFT", "Hard/Soft"], ["WATER", "Water"]];
const CDI: S["gpsCdi"][] = ["AUTO", "2.0NM", "1.0NM", "0.3NM"];

const PROFILE_KEY = "nxi-sim-crew-profiles-v1";
const DEFAULT_PROFILE = "DEFAULT PROFILE";
const GARMIN_DEFAULTS = "Garmin Defaults"; // [EST] the label of the factory settings choice

export class SystemSetupPage extends InfoPage {
  setup: 1 | 2 = 1;
  // The selection lists (PG p32, p38, p39): the small knob shows the field's list, either knob moves in
  // it, ENT selects, CLR leaves the setting unchanged. On/Off and Enabled/Disabled switches step instead
  // (their ◂ ▸ arrows, Fig 1-12).
  private dd = new Map<string, Dropdown>();
  private ddAt = new Map<string, [number, number]>(); // where each list opens: the field's right edge and baseline
  private bufE = new NumberEdit(5, 0);
  private arrE = new NumberEdit(3, 1);
  private lenE = new NumberEdit(5, 0);
  private baroAltE = new NumberEdit(5, 0);
  private baroLvlE = new NumberEdit(3, 0);
  private offE = new SlotEdit([["+", "-"], ["0", "1"], DIGITS, ":", ["0", "1", "2", "3", "4", "5"], DIGITS]);
  constructor(app: App) {
    super(app, "Aux", "System Setup");
    this.fullWidth = false;
  }
  title() {
    return `Aux – System Setup ${this.setup}`;
  }
  get st(): S {
    return this.sys.settings.sys;
  }
  change(fn: () => void) {
    fn();
    applySettings(this.app);
    this.sys.settings.save();
    this.saveProfile();
  }
  // A list field: `labels` in the list, the setting's index now, and what choosing one does.
  private list(id: string, labels: () => string[], get: () => number, set: (i: number) => void, enabled?: () => boolean): Field {
    let d = this.dd.get(id);
    if (!d) this.dd.set(id, (d = new Dropdown(labels, get, set)));
    d.options = labels;
    d.get = get;
    d.set = set;
    return d.field(id, enabled);
  }
  private drawLists(ctx: Ctx) {
    for (const [id, d] of this.dd) {
      if (!d.open) continue;
      const at = this.ddAt.get(id);
      if (!at) continue;
      const opts = d.options();
      const w = Math.max(...opts.map((o) => measure(ctx, o, SIZE.label))) + 26;
      // Centred on the field, the selected line over the field's own line (PG Fig 1-15 profile list).
      const rh = SIZE.label + 5;
      d.draw(ctx, Math.min(at[0] - w + 8, 1020 - w), Math.max(60, at[1] - 4 - rh / 2 - Math.min(d.index, 4) * rh), w, 10);
    }
  }

  // ---- Crew profiles: each keeps a copy of the settings (PG p33-36) --------------------------------------
  profiles(): string[] {
    const st = this.st;
    if (!st.crewProfiles || !st.crewProfiles.length) st.crewProfiles = [DEFAULT_PROFILE];
    if (!st.crewProfile) st.crewProfile = st.crewProfiles[0];
    return st.crewProfiles;
  }
  private store(): Record<string, Partial<S>> {
    try {
      return JSON.parse(localStorage.getItem(PROFILE_KEY) ?? "{}");
    } catch {
      return {};
    }
  }
  private keep(all: Record<string, Partial<S>>) {
    try {
      localStorage.setItem(PROFILE_KEY, JSON.stringify(all));
    } catch {
      /* not kept */
    }
  }
  private snapshot(): Partial<S> {
    const { crewProfile, crewProfiles, ...rest } = this.st;
    void crewProfile, crewProfiles;
    return JSON.parse(JSON.stringify(rest));
  }
  saveProfile() {
    const all = this.store();
    all[this.st.crewProfile ?? DEFAULT_PROFILE] = this.snapshot();
    this.keep(all);
  }
  activate(name: string) {
    this.saveProfile();
    const snap = this.store()[name];
    if (snap) Object.assign(this.st, JSON.parse(JSON.stringify(snap)));
    this.st.crewProfile = name;
    applySettings(this.app);
    this.sys.settings.save();
  }
  // A crew profile name: up to 16 characters, not starting with a blank, not already in use (PG p33).
  private validName(name: string, except?: string) {
    return !!name.trim() && !name.startsWith(" ") && name.length <= 16 && !this.profiles().some((p) => p === name.trim() && p !== except);
  }
  private nameEdit() {
    const e = new IdentEdit(this.sys, [], "text");
    e.maxLen = 16;
    return e;
  }
  // A text field of a window: the small knob starts spelling, the large knob moves along, ENT accepts.
  private textField(id: string, e: IdentEdit, get: () => string, set: (v: string) => boolean | void): Field {
    return {
      id,
      editing: () => e.editing,
      cancel: () => e.cancel(),
      inner: (d) => (e.editing ? e.spin(d) : (e.start(get()), (e.completion = "")), true),
      outer: (d) => (e.editing ? e.step(d) : false),
      char: (ch) => (e.editing || (e.start(""), (e.completion = "")), e.type(ch), true),
      ent: () => {
        if (!e.editing) return false;
        const v = (e.chars ?? []).join("").replace(/_/g, " ").trimEnd();
        if (set(v) === false) return true;
        e.cancel();
        return false;
      },
      clr: () => (e.editing ? (e.cancel(), true) : false),
    };
  }
  private close = () => (this.confirm = null);
  private dlgText(ctx: Ctx, d: Dialog, label: string, y: number) {
    text(ctx, label, d.x + 14, y, UI.label, SIZE.small, "left");
  }
  private dlgButtons(ctx: Ctx, d: Dialog, y: number, buttons: [string, string][]) {
    let tw = 0;
    for (const [, l] of buttons) tw += measure(ctx, l, SIZE.small) + 14 + 16;
    let x = d.x + d.w / 2 - (tw - 16) / 2;
    for (const [id, l] of buttons) x += button(ctx, l, x, y, d.is(id)) + 16;
  }

  // Create Profile: the name, the settings it starts from, then Create / Create & Activate / Cancel.
  createProfile() {
    if (this.profiles().length >= 25) return;
    let name = "";
    let base = 1; // Garmin Defaults, DEFAULT PROFILE, then the other profiles
    const bases = () => [GARMIN_DEFAULTS, ...this.profiles()];
    const ne = this.nameEdit();
    const bd = new Dropdown(bases, () => base, (i) => (base = i));
    const make = (act: boolean) => {
      if (!this.validName(name)) {
        this.say("Create Profile", PROFILE_MSG.invalid);
        return;
      }
      const all = this.store();
      this.saveProfile();
      const from = bases()[base];
      all[name] = from === GARMIN_DEFAULTS ? factorySettings() : (this.store()[from] ?? this.snapshot());
      this.keep(all);
      this.st.crewProfiles = [...this.profiles(), name];
      this.confirm = null;
      if (act) this.activate(name);
      this.sys.settings.save();
    };
    const dlg: Dialog = new Dialog(
      "Create Profile",
      () => [
        this.textField("name", ne, () => name, (v) => (this.validName(v) ? ((name = v), undefined) : (this.say("Create Profile", PROFILE_MSG.invalid, () => (this.confirm = dlg)), false))),
        bd.field("base"),
        { id: "create", ent: () => (make(false), true) },
        { id: "createAct", ent: () => (make(true), true) },
        { id: "cancel", ent: () => (this.close(), true) },
      ],
      (ctx, d) => {
        this.dlgText(ctx, d, "Name", d.y + 44);
        if (ne.editing) ne.draw(ctx, d.x + 120, d.y + 44, SIZE.label, 16);
        else field(ctx, name || "________________", d.x + 120, d.y + 44, { color: UI.cyan, hl: d.is("name") });
        this.dlgText(ctx, d, "Settings", d.y + 72);
        field(ctx, bases()[base], d.x + 120, d.y + 72, { color: UI.cyan, hl: d.is("base") && !bd.open });
        this.dlgButtons(ctx, d, d.y + 108, [["create", "Create"], ["createAct", "Create & Activate"], ["cancel", "Cancel"]]);
        bd.draw(ctx, d.x + 116, d.y + 62, d.w - 130, 8);
      },
      this.close, 520, 250, 440, 128, "name",
    );
    this.confirm = dlg;
  }
  // Rename Profile / Delete Profile: the profile to change (not the default one), then the button.
  private pickable() {
    return this.profiles().filter((p) => p !== DEFAULT_PROFILE);
  }
  renameProfile() {
    const list = this.pickable();
    if (!list.length) return;
    let sel = Math.max(0, list.indexOf(this.st.crewProfile ?? ""));
    let name = "";
    const pd = new Dropdown(() => this.pickable(), () => sel, (i) => (sel = i));
    const ne = this.nameEdit();
    const go = () => {
      const old = this.pickable()[sel];
      if (!old || !this.validName(name, old)) return this.say("Rename Profile", PROFILE_MSG.invalid);
      const all = this.store();
      all[name] = all[old] ?? this.snapshot();
      delete all[old];
      this.keep(all);
      this.st.crewProfiles = this.profiles().map((p) => (p === old ? name : p));
      if (this.st.crewProfile === old) this.st.crewProfile = name;
      this.sys.settings.save();
      this.confirm = null;
    };
    const dlg: Dialog = new Dialog(
      "Rename Profile",
      () => [
        pd.field("profile"),
        this.textField("name", ne, () => this.pickable()[sel] ?? "", (v) => (this.validName(v, this.pickable()[sel]) ? ((name = v), undefined) : (this.say("Rename Profile", PROFILE_MSG.invalid, () => (this.confirm = dlg)), false))),
        { id: "rename", enabled: () => !!name, ent: () => (go(), true) },
        { id: "cancel", ent: () => (this.close(), true) },
      ],
      (ctx, d) => {
        this.dlgText(ctx, d, "Profile", d.y + 44);
        field(ctx, this.pickable()[sel] ?? "", d.x + 120, d.y + 44, { color: UI.cyan, hl: d.is("profile") && !pd.open });
        this.dlgText(ctx, d, "New Name", d.y + 72);
        if (ne.editing) ne.draw(ctx, d.x + 120, d.y + 72, SIZE.label, 16);
        else field(ctx, name || "________________", d.x + 120, d.y + 72, { color: UI.cyan, hl: d.is("name") });
        this.dlgButtons(ctx, d, d.y + 108, [["rename", "Rename"], ["cancel", "Cancel"]]);
        pd.draw(ctx, d.x + 116, d.y + 34, d.w - 130, 8);
      },
      this.close, 520, 250, 440, 128, "profile",
    );
    this.confirm = dlg;
  }
  deleteProfile() {
    const list = this.pickable();
    if (!list.length) return;
    let sel = Math.max(0, list.indexOf(this.st.crewProfile ?? ""));
    const pd = new Dropdown(() => this.pickable(), () => sel, (i) => (sel = i));
    const go = () => {
      const name = this.pickable()[sel];
      if (!name) return;
      const wasActive = this.st.crewProfile === name;
      this.st.crewProfiles = this.profiles().filter((p) => p !== name);
      const all = this.store();
      delete all[name];
      this.keep(all);
      this.confirm = null;
      if (wasActive) {
        // The default profile becomes active (its settings load).
        const snap = all[DEFAULT_PROFILE];
        if (snap) Object.assign(this.st, JSON.parse(JSON.stringify(snap)));
        this.st.crewProfile = DEFAULT_PROFILE;
        applySettings(this.app);
      }
      this.sys.settings.save();
    };
    this.confirm = new Dialog(
      "Delete Profile",
      () => [pd.field("profile"), { id: "delete", ent: () => (go(), true) }, { id: "cancel", ent: () => (this.close(), true) }],
      (ctx, d) => {
        this.dlgText(ctx, d, "Profile", d.y + 44);
        field(ctx, this.pickable()[sel] ?? "", d.x + 120, d.y + 44, { color: UI.cyan, hl: d.is("profile") && !pd.open });
        this.dlgButtons(ctx, d, d.y + 80, [["delete", "Delete"], ["cancel", "Cancel"]]);
        pd.draw(ctx, d.x + 116, d.y + 34, d.w - 130, 8);
      },
      this.close, 520, 250, 440, 100, "profile",
    );
  }

  // ---- Import and export on the SD card in the MFD's top slot (shared with the flight plan files) ------
  // A message window with OK (ENT, CLR or FMS push closes it); `then` runs after.
  say(title: string, msg: string, then?: () => void) {
    this.confirm = new Confirm(title, msg, ["OK"], () => {
      this.confirm = null;
      then?.();
    }, 520, 300, 440);
  }
  // The Crew Profile Importing / Exporting window (Fig 1-15, 1-16): the Profile Name field over the
  // Import (Export) button, which has the cursor; the result in the window's lower part with OK.
  private fileWindow(title: string, names: () => string[], startSel: number, act: string, run: (name: string, done: (msg: string) => void, back: () => void) => void) {
    let sel = Math.max(0, startSel);
    let result: string | null = null;
    const nd = new Dropdown(names, () => sel, (i) => (sel = i));
    const dlg: Dialog = new Dialog(
      title,
      () =>
        result
          ? [{ id: "ok", ent: () => (this.close(), true), clr: () => (this.close(), true) }]
          : [nd.field("pname"), { id: "act", enabled: () => names().length > 0, ent: () => (run(names()[sel], (m) => ((result = m), (this.confirm = dlg), dlg.cursor.activate("ok")), () => (this.confirm = dlg)), true) }],
      (ctx, d) => {
        this.dlgText(ctx, d, "Profile Name", d.y + 38);
        field(ctx, names()[sel] ?? "", d.x + d.w / 2, d.y + 62, { align: "center", color: result ? UI.value : UI.cyan, hl: d.is("pname") && !nd.open });
        if (result) {
          line(ctx, d.x + 10, d.y + 100, d.x + d.w - 10, d.y + 100, UI.border, 1);
          wrapText(ctx, result, d.w - 60, SIZE.small).forEach((l, i) => text(ctx, l, d.x + d.w / 2, d.y + 124 + i * 20, UI.value, SIZE.small, "center"));
          button(ctx, "OK", d.x + d.w / 2 - 20, d.y + 176, d.is("ok"));
        } else {
          button(ctx, act, d.x + d.w / 2 - measure(ctx, act, SIZE.small) / 2 - 7, d.y + 90, d.is("act"));
          line(ctx, d.x + 10, d.y + 114, d.x + d.w - 10, d.y + 114, UI.border, 1);
        }
        const opts = names();
        const w = Math.max(80, ...opts.map((o) => measure(ctx, o, SIZE.label))) + 26;
        nd.draw(ctx, d.x + d.w / 2 - w / 2, d.y + 74, w, 8);
      },
      this.close, 540, 230, 360, 200, "act",
    );
    this.confirm = dlg;
  }
  importProfile() {
    const card = sdCard();
    if (!card.inserted) return;
    const files = () => sdCard().files.filter((f) => PROFILE_EXT.test(f.name));
    if (!files().length) return this.say("Crew Profile Importing", PROFILE_MSG.none);
    const names = () => files().map((f) => f.name.replace(PROFILE_EXT, "").toUpperCase());
    this.fileWindow("Crew Profile Importing", names, 0, "Import", (fname, done, back) => {
      const f = files().find((x) => x.name.replace(PROFILE_EXT, "").toUpperCase() === fname);
      let rec: { name?: string; settings?: Partial<S> } | null = null;
      try {
        rec = f ? JSON.parse(f.text) : null;
      } catch {
        rec = null;
      }
      const name = (rec?.name ?? fname).toUpperCase().slice(0, 16);
      if (!rec || !rec.settings || typeof rec.settings !== "object") return done(PROFILE_MSG.importFailed);
      if (!name.trim() || name.startsWith(" ")) return done(PROFILE_MSG.invalid);
      const exists = this.profiles().includes(name);
      if (!exists && this.profiles().length >= 25) return done(PROFILE_MSG.full);
      const doIt = () => {
        const all = this.store();
        this.saveProfile();
        all[name] = rec!.settings!;
        this.keep(all);
        if (!exists) this.st.crewProfiles = [...this.profiles(), name];
        // The imported profile becomes the active one (PG p34).
        const snap = all[name];
        Object.assign(this.st, JSON.parse(JSON.stringify(snap)));
        this.st.crewProfile = name;
        applySettings(this.app);
        this.sys.settings.save();
        done(PROFILE_MSG.imported);
      };
      if (exists) this.confirm = new Confirm("Crew Profile Importing", PROFILE_MSG.overwriteProfile, ["OK", "CANCEL"], (j) => (j === 0 ? doIt() : back()), 540, 300, 360);
      else doIt();
    });
  }
  exportProfile() {
    if (!sdCard().inserted) return;
    this.saveProfile();
    const names = () => this.profiles();
    this.fileWindow("Crew Profile Exporting", names, names().indexOf(this.st.crewProfile ?? DEFAULT_PROFILE), "Export", (name, done, back) => {
      // The file name: the profile's name [EST].
      const file = `${name.replace(/[^A-Z0-9 _-]/gi, "_")}.crp`;
      const doIt = () => {
        try {
          putFile(file, JSON.stringify({ name, settings: this.store()[name] ?? this.snapshot() }));
          done(PROFILE_MSG.exported);
        } catch {
          done(PROFILE_MSG.exportFailed);
        }
      };
      if (sdCard().files.some((f) => f.name.toUpperCase() === file.toUpperCase())) this.confirm = new Confirm("Crew Profile Exporting", PROFILE_MSG.overwriteFile, ["OK", "CANCEL"], (j) => (j === 0 ? doIt() : back()), 540, 300, 360);
      else doIt();
    });
  }

  fields(): Field[] {
    const st = this.st;
    const c = (fn: () => void) => this.change(fn);
    const sw = <T>(id: string, choices: T[], get: () => T, set: (v: T) => void, enabled?: () => boolean) => optionField(id, () => choices, get, (v) => c(() => set(v)), enabled);
    const pick = <T>(id: string, list: [T, string, ...unknown[]][], get: () => T, set: (v: T) => void) =>
      this.list(id, () => list.map((x) => x[1]), () => Math.max(0, list.findIndex((x) => x[0] === get())), (i) => c(() => set(list[i][0])));
    const fs: Field[] = [
      this.list("profile", () => this.profiles(), () => this.profiles().indexOf(st.crewProfile ?? DEFAULT_PROFILE), (i) => this.activate(this.profiles()[i])),
      { id: "create", enabled: () => this.profiles().length < 25, ent: () => (this.createProfile(), true) },
      { id: "delete", enabled: () => this.pickable().length > 0, ent: () => (this.deleteProfile(), true) },
      { id: "rename", enabled: () => this.pickable().length > 0, ent: () => (this.renameProfile(), true) },
    ];
    if (this.setup === 2) {
      fs.push(sw("esp", [false, true], () => st.esp !== false, (v) => (st.esp = v)));
      fs.push(pick("voice", [["FEMALE", "Female"], ["MALE", "Male"]] as ["FEMALE" | "MALE", string][], () => st.voice ?? "FEMALE", (v) => (st.voice = v)));
      return fs;
    }
    fs.push(pick("timefmt", TIME_FMT, () => st.dateTimeFormat, (v) => (st.dateTimeFormat = v)));
    // The local time offset, ±HH:MM (PG p32).
    fs.push(
      slotField("offset", this.offE, {
        enabled: () => st.dateTimeFormat !== "UTC",
        get: () => {
          const o = Math.abs(st.timeOffsetMin);
          return [st.timeOffsetMin < 0 ? "-" : "+", ...secsToSlots(o * 60, 2, false)];
        },
        set: (v) => {
          const m = slotsToSecs(v.slice(1), 2, false) / 60;
          if (m > 14 * 60) return false;
          c(() => (st.timeOffsetMin = v[0] === "-" ? -m : m));
        },
      }),
    );
    fs.push(pick("navangle", NAV_ANGLE, () => st.units.navAngle, (v) => (st.units.navAngle = v)));
    fs.push(pick("dist", DIST, () => st.units.distance, (v) => (st.units.distance = v)));
    fs.push(pick("alt", ALT, () => st.units.altitude, (v) => (st.units.altitude = v)));
    fs.push(pick("temp", TEMP, () => st.units.temp, (v) => (st.units.temp = v)));
    fs.push(pick("fuel", FUEL, () => st.units.fuel, (v) => (st.units.fuel = v)));
    fs.push(pick("pos", POS, () => st.units.position, (v) => (st.units.position = v)));
    fs.push(sw("baroAltOn", [false, true], () => st.baroTransitionAltOn !== false, (v) => (st.baroTransitionAltOn = v)));
    fs.push(numberField("baroAlt", { get: () => st.baroTransitionAlt, set: (v) => c(() => (st.baroTransitionAlt = Math.round(v / 100) * 100)), width: 5, min: 1000, max: 18000 }, this.baroAltE));
    fs.push(sw("baroLvlOn", [false, true], () => st.baroTransitionLevelOn !== false, (v) => (st.baroTransitionLevelOn = v)));
    fs.push(numberField("baroLvl", { get: () => st.baroTransitionLevel, set: (v) => c(() => (st.baroTransitionLevel = v)), width: 3, min: 10, max: 600 }, this.baroLvlE));
    fs.push(numberField("buffer", { get: () => st.airspaceAlerts.altitudeBufferFt, set: (v) => c(() => (st.airspaceAlerts.altitudeBufferFt = Math.round(v / 10) * 10)), width: 5, max: 10000 }, this.bufE));
    for (const k of ["classB", "classC", "classD", "restricted", "moa", "other"] as const) fs.push(sw(k, [false, true], () => st.airspaceAlerts[k], (v) => (st.airspaceAlerts[k] = v)));
    // Arrival alert: clockwise On, anticlockwise Off (PG p38).
    fs.push(sw("arrOn", [false, true], () => st.arrivalAlert.on, (v) => (st.arrivalAlert.on = v)));
    fs.push(numberField("arrNm", { get: () => st.arrivalAlert.nm, set: (v) => c(() => (st.arrivalAlert.nm = v)), width: 3, decimals: 1, max: 99.9 }, this.arrE));
    for (let i = 0; i < 4; i++) fs.push(this.list("bar" + i, () => DATA_BAR_OPTIONS, () => DATA_BAR_OPTIONS.indexOf(st.mfdDataBar[i]), (j) => c(() => (st.mfdDataBar[i] = DATA_BAR_OPTIONS[j]))));
    fs.push(pick("cdi", CDI.map((x) => [x, x === "AUTO" ? "Auto" : x] as [S["gpsCdi"], string]), () => st.gpsCdi, (v) => (st.gpsCdi = v)));
    fs.push(pick("spacing", [["25.0 KHZ", "25.0 kHz"], ["8.33 KHZ", "8.33 kHz"]] as [S["comSpacing"], string][], () => st.comSpacing, (v) => (st.comSpacing = v)));
    fs.push(pick("surface", SURF, () => st.nearestAirport.runwaySurface, (v) => (st.nearestAirport.runwaySurface = v)));
    fs.push(numberField("minlen", { get: () => st.nearestAirport.minLengthFt, set: (v) => c(() => (st.nearestAirport.minLengthFt = Math.round(v / 100) * 100)), width: 5, max: 25000 }, this.lenE));
    return fs;
  }

  // With the cursor in the COM Configuration box the softkeys are blank (PG p106), Engine and
  // Checklist included.
  noFrameKeys() {
    return this.cursor.is("spacing");
  }
  softkeys(): Level {
    if (this.cursor.is("spacing")) return Array(12).fill(null);
    const noCard = () => !sdCard().inserted;
    return [
      null,
      null,
      null,
      null,
      key("Setup 1", () => this.setSetup(1), { on: () => this.setup === 1 }),
      key("Setup 2", () => this.setSetup(2), { on: () => this.setup === 2 }),
      key("Import", () => this.importProfile(), { disabled: noCard }),
      key("Export", () => this.exportProfile(), { disabled: noCard }),
      key("Defaults", () => this.askDefaults()),
      null,
      null,
      null,
    ];
  }
  setSetup(n: 1 | 2) {
    this.cursor.deactivate();
    this.setup = n;
  }
  // "Restore Setup X Page Defaults?" with OK highlighted (PG p30).
  askDefaults() {
    this.cursor.deactivate();
    this.confirm = new Confirm("Defaults", `Restore Setup ${this.setup} Page Defaults?`, ["OK", "Cancel"], (i) => {
      this.confirm = null;
      if (i === 0) this.change(() => restoreDefaults(this.st, this.setup));
    });
  }
  override menu(): Menu {
    const card = sdCard().inserted;
    return new Menu("Page Menu", [
      { label: "Restore Page Defaults", action: () => this.askDefaults() },
      { label: "Import Crew Profile", enabled: card, action: () => this.importProfile() },
      { label: "Export Crew Profile", enabled: card, action: () => this.exportProfile() },
    ]);
  }

  // ---- Drawing ----------------------------------------------------------------------------------------
  draw(ctx: Ctx, _now: number) {
    pageBackground(ctx);
    const st = this.st;
    const c = this.cursor;
    const g = this.sys;
    const LH = 29;
    this.ddAt.clear();
    const hl = (id: string) => c.is(id) && !this.dd.get(id)?.open;
    // Crew Profile.
    box(ctx, 171, 72, 833, 106, "Crew Profile");
    const lab = (s: string, x: number, y: number) => text(ctx, s, x, y, UI.label, SIZE.small, "left");
    lab("Active", 183, 96);
    field(ctx, st.crewProfile ?? DEFAULT_PROFILE, 560, 96, { align: "right", color: UI.cyan, hl: hl("profile") });
    this.ddAt.set("profile", [560, 96]);
    lab("Used", 183, 124);
    text(ctx, String(this.profiles().length - 1), 560, 124, UI.value, SIZE.label, "right");
    lab("Available", 183, 152);
    text(ctx, String(25 - this.profiles().length + 1), 560, 152, UI.value, SIZE.label, "right");
    line(ctx, 580, 84, 580, 166, UI.border, 1);
    let bx = 620;
    bx += button(ctx, "Create", bx, 124, c.is("create"), this.profiles().length < 25) + 18;
    bx += button(ctx, "Delete", bx, 124, c.is("delete"), this.pickable().length > 0) + 18;
    button(ctx, "Rename", bx, 124, c.is("rename"), this.pickable().length > 0);

    const onOff = (v: boolean) => (v ? "On" : "Off");
    // List fields: cyan text, the cursor's highlight; where its list opens.
    const sel = (v: string, xr: number, y: number, id: string) => {
      field(ctx, v, xr, y, { align: "right", color: UI.cyan, hl: hl(id) });
      this.ddAt.set(id, [xr, y]);
    };
    if (this.setup === 2) {
      box(ctx, 171, 200, 262, 46, "Stability & Protection");
      lab("Status", 183, 224);
      option(ctx, st.esp !== false ? "Enabled" : "Disabled", 420, 224, c.is("esp"));
      box(ctx, 171, 266, 262, 46, "Audio");
      lab("Voice", 183, 290);
      sel((st.voice ?? "FEMALE") === "FEMALE" ? "Female" : "Male", 420, 290, "voice");
      this.drawLists(ctx);
      this.drawOverlays(ctx);
      return;
    }
    // Left column.
    const LX = 171, LW = 262, LR = LX + LW - 12;
    box(ctx, LX, 200, LW, 4 * LH + 14, "Date / Time");
    const utc = g.time.utc;
    lab("Date", LX + 12, 222);
    text(ctx, fmtDate(utc, st.dateTimeFormat === "UTC" ? 0 : st.timeOffsetMin), LR, 222, UI.value, SIZE.label, "right");
    lab("Time", LX + 12, 222 + LH);
    const [tv, tu] = fmtClock(g, utc);
    valueUnit(ctx, tv, tu, LR, 222 + LH);
    lab("Time Format", LX + 12, 222 + 2 * LH);
    sel(TIME_FMT.find((x) => x[0] === st.dateTimeFormat)![1], LR, 222 + 2 * LH, "timefmt");
    lab("Time Offset", LX + 12, 222 + 3 * LH);
    const off = st.timeOffsetMin;
    const offS = st.dateTimeFormat === "UTC" ? "--:--" : `${off < 0 ? "-" : "+"}${String(Math.floor(Math.abs(off) / 60)).padStart(2, "0")}:${String(Math.abs(off) % 60).padStart(2, "0")}`;
    if (this.offE.editing) drawSlotEdit(ctx, this.offE, LR, 222 + 3 * LH, SIZE.label);
    else field(ctx, offS, LR, 222 + 3 * LH, { align: "right", color: st.dateTimeFormat === "UTC" ? UI.value : UI.cyan, hl: c.is("offset") });
    let y = 200 + 4 * LH + 14 + 20;
    box(ctx, LX, y, LW, 8 * LH + 14, "Display Units");
    const unitRow = (label: string, id: string | null, main: string, small: string, row: number) => {
      const yy = y + 22 + row * LH;
      lab(label, LX + 12, yy);
      const sw = small ? measure(ctx, small, 11) : 0;
      if (id) this.ddAt.set(id, [LR, yy]);
      if (id && hl(id)) {
        const w = measure(ctx, main, SIZE.label) + sw;
        rect(ctx, LR - w - 2, yy - SIZE.label * 0.62, w + 4, SIZE.label * 1.24, UI.cyan);
        text(ctx, small, LR, yy + 2, "#000", 11, "right");
        text(ctx, main, LR - sw, yy, "#000", SIZE.label, "right");
        return;
      }
      text(ctx, small, LR, yy + 2, id ? UI.cyan : UI.value, 11, "right");
      text(ctx, main, LR - sw, yy, id ? UI.cyan : UI.value, SIZE.label, "right");
    };
    const u = st.units;
    const of = <T>(list: [T, string, string][], v: T) => list.find((x) => x[0] === v) ?? list[0];
    let p = of(NAV_ANGLE, u.navAngle);
    unitRow("NAV Angle", "navangle", p[1], p[2], 0);
    const mv = g.sensors.gps.magVar;
    unitRow("MAG VAR", null, `${Math.round(Math.abs(mv))}°${mv >= 0 ? "E" : "W"}`, "", 1);
    p = of(DIST, u.distance) as any;
    unitRow("DIS, SPD", "dist", p[1], p[2], 2);
    p = of(ALT, u.altitude) as any;
    unitRow("ALT, VS", "alt", p[1], p[2], 3);
    p = of(TEMP, u.temp) as any;
    unitRow("Temperature", "temp", p[1], p[2], 4);
    p = of(FUEL, u.fuel) as any;
    unitRow("Fuel", "fuel", p[1], p[2], 5);
    unitRow("Weight", null, "Pounds", "(LB)", 6);
    p = of(POS, u.position) as any;
    unitRow("Position", "pos", p[1], "", 7);
    y += 8 * LH + 14 + 20;
    box(ctx, LX, y, LW, 2 * LH + 14, "BARO Transition Alert");
    option(ctx, onOff(st.baroTransitionAltOn !== false), LX + 48, y + 22, c.is("baroAltOn"), UI.cyan);
    lab("Altitude", LX + 62, y + 22);
    if (this.baroAltE.digits) drawNumberEdit(ctx, this.baroAltE, LR, y + 22, SIZE.label, "FT");
    else valueUnit(ctx, String(st.baroTransitionAlt), "FT", LR, y + 22, UI.cyan, SIZE.label, "right", c.is("baroAlt"));
    option(ctx, onOff(st.baroTransitionLevelOn !== false), LX + 48, y + 22 + LH, c.is("baroLvlOn"), UI.cyan);
    lab("Level", LX + 62, y + 22 + LH);
    if (this.baroLvlE.digits) drawNumberEdit(ctx, this.baroLvlE, LR, y + 22 + LH, SIZE.label);
    else field(ctx, `FL${st.baroTransitionLevel}`, LR, y + 22 + LH, { align: "right", color: UI.cyan, hl: c.is("baroLvl") });

    // Middle column.
    const MX = 446, MW = 274, MR = MX + MW - 12;
    box(ctx, MX, 200, MW, 7 * LH + 14, "Airspace Alerts");
    lab("Altitude Buffer", MX + 12, 222);
    if (this.bufE.digits) drawNumberEdit(ctx, this.bufE, MR, 222, SIZE.label, "FT");
    else valueUnit(ctx, String(st.airspaceAlerts.altitudeBufferFt), "FT", MR, 222, UI.cyan, SIZE.label, "right", c.is("buffer"));
    const classes: [keyof S["airspaceAlerts"], string][] = [["classB", "CLASS B/TMA"], ["classC", "CLASS C/TCA"], ["classD", "CLASS D"], ["restricted", "RESTRICTED"], ["moa", "MOA (MILITARY)"], ["other", "OTHER/ADIZ"]];
    classes.forEach(([k, label], i) => {
      lab(label, MX + 12, 222 + (i + 1) * LH);
      option(ctx, onOff(!!st.airspaceAlerts[k]), MR, 222 + (i + 1) * LH, c.is(k));
    });
    y = 200 + 7 * LH + 14 + 20;
    box(ctx, MX, y, MW, LH + 14, "Arrival Alert");
    option(ctx, onOff(st.arrivalAlert.on), MX + 48, y + 22, c.is("arrOn"));
    lab("Distance", MX + 62, y + 22);
    if (this.arrE.digits) drawNumberEdit(ctx, this.arrE, MR, y + 22, SIZE.label, "NM");
    else valueUnit(ctx, st.arrivalAlert.nm.toFixed(1), "NM", MR, y + 22, UI.cyan, SIZE.label, "right", c.is("arrNm"));
    y += LH + 14 + 20;
    box(ctx, MX, y, MW, LH + 14, "Flight Director");
    lab("Format Active", MX + 12, y + 22);
    text(ctx, "Single Cue", MR, y + 22, UI.value, SIZE.label, "right");

    // Right column.
    const RX = 734, RW = 270, RR = RX + RW - 12;
    box(ctx, RX, 200, RW, 4 * LH + 14, "MFD Data Bar Fields");
    for (let i = 0; i < 4; i++) {
      lab(`Field ${i + 1}`, RX + 12, 222 + i * LH);
      field(ctx, st.mfdDataBar[i], RR, 222 + i * LH, { align: "right", color: UI.cyan, hl: hl("bar" + i), minW: 40 });
      this.ddAt.set("bar" + i, [RR, 222 + i * LH]);
    }
    y = 200 + 4 * LH + 14 + 20;
    box(ctx, RX, y, RW, 2 * LH + 14, "GPS CDI");
    lab("Format Allowed", RX + 12, y + 22);
    sel(st.gpsCdi === "AUTO" ? "Auto" : st.gpsCdi, RR, y + 22, "cdi");
    lab("System CDI", RX + 12, y + 22 + LH);
    const fsn = g.fms.guidance.fullScaleNm;
    valueUnit(ctx, (fsn ?? 2).toFixed(2), "NM", RR, y + 22 + LH);
    y += 2 * LH + 14 + 20;
    box(ctx, RX, y, RW, LH + 14, "COM Configuration");
    lab("Channel Spacing", RX + 12, y + 22);
    sel(st.comSpacing === "25.0 KHZ" ? "25.0 kHz" : "8.33 kHz", RR, y + 22, "spacing");
    y += LH + 14 + 20;
    box(ctx, RX, y, RW, 2 * LH + 14, "Nearest Airport");
    lab("Runway Surface", RX + 12, y + 22);
    sel(SURF.find((x) => x[0] === st.nearestAirport.runwaySurface)?.[1] ?? "Any", RR, y + 22, "surface");
    lab("Minimum Length", RX + 12, y + 22 + LH);
    if (this.lenE.digits) drawNumberEdit(ctx, this.lenE, RR, y + 22 + LH, SIZE.label, "FT");
    else valueUnit(ctx, String(st.nearestAirport.minLengthFt), "FT", RR, y + 22 + LH, UI.cyan, SIZE.label, "right", c.is("minlen"));
    this.drawLists(ctx);
    this.drawOverlays(ctx);
  }
}

// The settings a new profile gets from "Garmin Defaults": the page defaults of both setup pages.
function factorySettings(): Partial<SystemSettings> {
  const st = JSON.parse(JSON.stringify(new Settings().sys)) as S;
  restoreDefaults(st, 1);
  restoreDefaults(st, 2);
  const { crewProfile, crewProfiles, ...rest } = st;
  void crewProfile, crewProfiles;
  return rest;
}

export function restoreDefaults(st: S, page: 1 | 2) {
  if (page === 2) {
    st.esp = true;
    st.voice = "FEMALE";
    return;
  }
  st.dateTimeFormat = "UTC";
  st.timeOffsetMin = 0;
  st.units = { navAngle: "MAGNETIC", distance: "NM", altitude: "FEET", temp: "°C", fuel: "GALLONS", position: "HDDD°MM.MM'" };
  st.baroTransitionAltOn = true;
  st.baroTransitionLevelOn = true;
  st.baroTransitionAlt = 18000;
  st.baroTransitionLevel = 180;
  st.airspaceAlerts = { altitudeBufferFt: 200, classB: false, classC: false, classD: false, restricted: false, moa: false, other: false };
  st.arrivalAlert = { on: true, nm: 1.0 };
  st.mfdDataBar = [...DATA_BAR_DEFAULT];
  st.gpsCdi = "AUTO";
  st.comSpacing = "25.0 KHZ";
  st.nearestAirport = { runwaySurface: "HARD ONLY", minLengthFt: 3000 };
}

// Puts the settings into effect where the systems read them directly.
export function applySettings(app: App) {
  const s = app.sys;
  const st = s.settings.sys;
  const is833 = st.comSpacing === "8.33 KHZ";
  for (const c of s.radios.com) c.spacing833 = is833;
  s.ext.espEnabled = st.esp !== false;
  s.ext.voice = st.voice ?? "FEMALE";
  s.ext.baroTransitionAlert = { altitudeOn: st.baroTransitionAltOn !== false, altitudeFt: st.baroTransitionAlt, levelOn: st.baroTransitionLevelOn !== false, level: st.baroTransitionLevel };
  st.baroTransitionAlerts = st.baroTransitionAltOn !== false || st.baroTransitionLevelOn !== false;
}

// The crew profile file messages (PG System Setup), and the card's file list.
const PROFILE_MSG = {
  none: "No pilot profile plan files found to import.",
  invalid: "Profile name invalid. Enter a different profile name.",
  full: "All available pilot profiles in use. Delete a profile before importing another.",
  importFailed: "Pilot profile import failed.",
  imported: "Crew profile import succeeded.",
  exportFailed: "Pilot profile export failed.",
  exported: "Crew profile export succeeded.",
  overwriteProfile: "Overwrite existing profile?",
  overwriteFile: "Overwrite existing file?",
};
const PROFILE_EXT = /\.crp$/i; // [EST] the profile file extension
function sdCard(): { inserted: boolean; files: { name: string; text: string }[] } {
  seedProfiles();
  try {
    const c = JSON.parse(localStorage.getItem("nxi.sdcard.v1") ?? "null");
    if (c && Array.isArray(c.files)) return { inserted: c.inserted !== false, files: c.files };
  } catch {
    /* no card */
  }
  return { inserted: true, files: [] };
}
// The card as it comes carries two crew profiles exported from another airplane (as in Fig 1-15), once.
function seedProfiles() {
  const flag = "nxi.sdcard.profiles-seeded";
  try {
    if (localStorage.getItem(flag)) return;
    localStorage.setItem(flag, "1");
  } catch {
    return;
  }
  const f = factorySettings();
  putFile("BILLS PROFILE.crp", JSON.stringify({ name: "BILLS PROFILE", settings: { ...f, dateTimeFormat: "LOCAL 24hr", timeOffsetMin: -300 } }));
  putFile("SAMS PROFILE.crp", JSON.stringify({ name: "SAMS PROFILE", settings: { ...f, units: { ...f.units!, altitude: "FEET", temp: "°F" } } }));
}
