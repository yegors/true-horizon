// WPT - User WPT Information: create, rename and delete user waypoints, defined by radial/distance
// from a reference, by two radials, or by latitude/longitude. They are kept in the browser (normal
// waypoints) or until the avionics are switched off (temporary ones). Capacity 1000.
import type { App } from "../app";
import type { Facility, UserWaypoint } from "../nav/navdb";
import { facilityId } from "../nav/navdb";
import type { Level } from "../gdu/softkeys";
import type { GduEvent } from "../gdu/events";
import { Menu } from "../gdu/menu";
import { Confirm, InfoPage, key, mapOptKey } from "./base";
import { Field, NumberEdit, drawNumberEdit, numberField, optionField } from "./fields";
import { IdentEdit, addRecent, identField } from "./ident";
import { MapPane } from "./mappane";
import { Ctx, SIZE, line, rect, text } from "../gdu/draw";
import { RIGHT, UI, box, button, checkbox, facilitySymbol, field, fmtLatPos, fmtLonPos, option, pageBackground, regionName, scrollFirst, scrollbar, userSymbol, valueUnit } from "./ui";
import { bearing, destination, distance, intersect, norm360 } from "../nav/geo";

const KEY = "nxi-sim-user-waypoints-v1";
// The reference a new waypoint is defined from: the nearest VOR (not a DME or a localizer's DME).
const isVor = (v: { type?: string }) => /VOR/.test(v.type ?? "");
const MAX = 1000;
type WType = "RAD/RAD" | "RAD/DIS" | "LAT/LON";
interface UserDef {
  type: WType;
  ref1?: string;
  rad1?: number;
  dis1?: number;
  ref2?: string;
  rad2?: number;
  autoComment?: boolean;
}
type UW = UserWaypoint & { def?: UserDef };

export function loadUsers(app: App) {
  try {
    const raw = localStorage.getItem(KEY);
    if (!raw) return;
    for (const u of JSON.parse(raw) as UW[]) if (!app.sys.db.find(u.id).some((f) => f.kind === "user")) app.sys.db.addUser({ ...u, kind: "user" });
  } catch {
    /* none kept */
  }
}
export function saveUsers(app: App) {
  try {
    localStorage.setItem(KEY, JSON.stringify(app.sys.db.users.filter((u) => !u.temporary)));
  } catch {
    /* not kept */
  }
}
// Temporary user waypoints go at power-down.
export function dropTemporary(app: App) {
  for (const u of [...app.sys.db.users]) if (u.temporary) app.sys.db.removeUser(u);
}

export class UserWptPage extends InfoPage {
  wpt: UW | null = null;
  edit: IdentEdit;
  ref1Edit: IdentEdit;
  ref2Edit: IdentEdit;
  hideList = false;
  listFirst = 0;
  renaming = false;
  defaultTemporary = false;
  // The map page this page was opened from (Go Back), and the position the map pointer captured for a
  // waypoint whose name is being entered (PG p174).
  goBack: import("../mfd/mfd").MfdPage | null = null;
  pendingAt: { lat: number; lon: number } | null = null;
  // A name entered after New (softkey or menu): ENT creates it at the aircraft's position without the
  // confirmation the plain cursor entry asks for (PG p173).
  creatingNew = false;
  private rad1 = new NumberEdit(4, 1);
  private dis1 = new NumberEdit(4, 1);
  private rad2 = new NumberEdit(4, 1);
  private latE = new NumberEdit(6, 2);
  private lonE = new NumberEdit(7, 2);
  constructor(app: App) {
    super(app, "WPT", "User WPT Information");
    this.edit = new IdentEdit(app.sys, ["user"]);
    this.ref1Edit = new IdentEdit(app.sys, ["airport", "vor", "ndb", "int", "user"]);
    this.ref2Edit = new IdentEdit(app.sys, ["airport", "vor", "ndb", "int", "user"]);
    this.map = new MapPane(app.sys, "MFD_WPT", 7.5);
  }
  selectedWaypoint() {
    return this.wpt;
  }
  override enter() {
    if (!this.wpt || !this.sys.db.users.includes(this.wpt)) this.wpt = (this.sys.db.users[0] as UW) ?? null;
  }
  users(): UW[] {
    return [...this.sys.db.users].sort((a, b) => a.id.localeCompare(b.id)) as UW[];
  }
  def(): UserDef {
    const w = this.wpt;
    if (!w) return { type: "RAD/DIS" };
    if (!w.def) w.def = { type: "LAT/LON", autoComment: true };
    return w.def;
  }
  // Moves the waypoint to what its definition says, and refreshes the automatic comment.
  recompute() {
    const w = this.wpt;
    if (!w) return;
    const d = this.def();
    const db = this.sys.db;
    const r1 = d.ref1 ? db.findOne(d.ref1, w) : undefined;
    const r2 = d.ref2 ? db.findOne(d.ref2, w) : undefined;
    const mv = (f: Facility | undefined) => (f && "var" in f && (f as any).var !== undefined ? (f as any).var : this.sys.sim.magVar(w.lat, w.lon));
    if (d.type === "RAD/DIS" && r1 && d.rad1 !== undefined && d.dis1 !== undefined) {
      const p = destination(r1, norm360(d.rad1 + mv(r1)), d.dis1);
      w.lat = p.lat;
      w.lon = p.lon;
    } else if (d.type === "RAD/RAD" && r1 && r2 && d.rad1 !== undefined && d.rad2 !== undefined) {
      const p = intersect(r1, norm360(d.rad1 + mv(r1)), r2, norm360(d.rad2 + mv(r2)));
      if (p) {
        w.lat = p.lat;
        w.lon = p.lon;
      }
    }
    // Keep the spatial index right: remove and add again.
    db.removeUser(w);
    db.addUser(w);
    if (d.autoComment !== false) w.comment = this.autoComment();
    saveUsers(this.app);
  }
  // "TOP220 / 115": the reference, radial and distance; LAT/LON gives the position.
  autoComment(): string {
    const w = this.wpt!;
    const ref = this.reference();
    if (!ref) return `${fmtLatPos(this.sys, w.lat)} ${fmtLonPos(this.sys, w.lon)}`;
    return `${ref.id}${String(Math.round(ref.rad) || 360).padStart(3, "0")} / ${Math.round(ref.dis)}`;
  }
  // The reference waypoint shown: the definition's, else the nearest VOR.
  reference(): { id: string; rad: number; dis: number; f: Facility } | null {
    const w = this.wpt;
    if (!w) return null;
    const d = this.def();
    let f: Facility | undefined;
    if (d.ref1) f = this.sys.db.findOne(d.ref1, w);
    if (!f) f = this.sys.db.nearest(this.sys.db.vorIndex, w, 1, 200, isVor)[0]?.item;
    if (!f) return null;
    const v = (f as any).var ?? this.sys.sim.magVar(f.lat, f.lon);
    return { id: facilityId(f), rad: norm360(bearing(f, w) - v), dis: distance(f, w), f };
  }

  create(name: string, at?: { lat: number; lon: number }) {
    const db = this.sys.db;
    if (db.users.length >= MAX) {
      this.confirm = new Confirm("User Waypoint", "User waypoint database full.", ["OK"], () => (this.confirm = null));
      return;
    }
    const p = at ?? this.sys.sensors.gps;
    const u: UW = { kind: "user", id: name.slice(0, 6), lat: p.lat, lon: p.lon, temporary: this.defaultTemporary, def: { type: "RAD/DIS", autoComment: true } };
    db.addUser(u);
    this.wpt = u;
    const ref = db.nearest(db.vorIndex, u, 1, 200, isVor)[0];
    if (ref) {
      u.def!.ref1 = ref.item.id;
      const v = ref.item.var ?? 15;
      u.def!.rad1 = Math.round(norm360(bearing(ref.item, u) - v) * 10) / 10;
      u.def!.dis1 = Math.round(distance(ref.item, u) * 10) / 10;
    } else u.def!.type = "LAT/LON";
    u.comment = this.autoComment();
    addRecent(u);
    saveUsers(this.app);
    this.cursor.goto("type");
  }
  // Called by the map (pointer + ENT, "Create User Waypoint"): the pointer's position, a default name.
  createAt(pos: { lat: number; lon: number }, name?: string) {
    let n = (name ?? "USR").slice(0, 6).toUpperCase();
    let i = 0;
    while (this.sys.db.find(n).some((f) => f.kind === "user")) n = `USR${String(++i).padStart(3, "0")}`;
    this.create(n, pos);
  }
  // From a map page: the name field is being edited with a default name; ENT creates the waypoint at
  // the captured position and highlights the Waypoint Type field (PG p174 steps 2-4).
  startFromMap(pos: { lat: number; lon: number }, name?: string) {
    let n = (name ?? "USR000").slice(0, 6).toUpperCase();
    let i = 0;
    while (this.sys.db.find(n).some((f) => f.kind === "user")) n = `USR${String(++i).padStart(3, "0")}`;
    this.pendingAt = pos;
    this.renaming = false;
    this.cursor.activate("ident");
    this.edit.start(n);
    this.edit.completion = n;
    this.edit.typedAny = false;
  }
  remove(w: UW) {
    this.sys.db.removeUser(w);
    if (this.wpt === w) this.wpt = (this.users()[0] as UW) ?? null;
    saveUsers(this.app);
  }

  fields(): Field[] {
    const near = () => this.sys.sensors.gps;
    const w = this.wpt;
    const d = this.def();
    const fs: Field[] = [];
    const identF = identField("ident", this.edit, {
      current: () => (this.renaming ? w?.id ?? "" : w?.id ?? ""),
      pick: (f) => {
        if (f.kind === "user") {
          this.wpt = f as UW;
          addRecent(f);
        }
      },
      near,
    });
    // A name that is not a user waypoint asks to create it (or, while renaming, to rename).
    const ent0 = identF.ent!;
    identF.ent = () => {
      if (!this.edit.editing) return false;
      const typed = (this.edit.chars ?? []).join("").replace(/_/g, "").trim();
      const shown = this.edit.completion || typed;
      const name = (this.edit.typedAny || !this.edit.completion ? typed : shown).slice(0, 6);
      const existing = this.sys.db.find(name).find((f) => f.kind === "user");
      if (this.pendingAt) {
        const at = this.pendingAt;
        this.pendingAt = null;
        this.edit.cancel();
        if (!name) return true;
        if (existing) {
          this.confirm = new Confirm("User Waypoint", `User waypoint ${name} already exists.`, ["OK"], () => (this.confirm = null));
          return true;
        }
        this.create(name, at);
        return true;
      }
      if (this.creatingNew && !this.renaming) {
        this.creatingNew = false;
        if (name && !existing) {
          this.edit.cancel();
          this.create(name);
          return true;
        }
      }
      if (this.renaming && w) {
        this.edit.cancel();
        this.renaming = false;
        if (!name || existing) return true;
        this.confirm = new Confirm("Rename", `Do you want to rename the user waypoint ${w.id} to ${name}?`, ["YES", "NO"], (i) => {
          this.confirm = null;
          if (i === 0) {
            this.sys.db.removeUser(w);
            w.id = name;
            this.sys.db.addUser(w);
            saveUsers(this.app);
          }
        });
        return true;
      }
      if (existing || !name) return ent0();
      this.edit.cancel();
      this.confirm = new Confirm("User Waypoint", `Are you sure you want to create the new User Waypoint ${name}?`, ["YES", "NO"], (i) => {
        this.confirm = null;
        if (i === 0) this.create(name);
      });
      return true;
    };
    const cancel0 = identF.cancel!;
    identF.cancel = () => {
      this.pendingAt = null;
      this.creatingNew = false;
      cancel0();
    };
    const clr0 = identF.clr!;
    identF.clr = () => {
      this.pendingAt = null;
      this.creatingNew = false;
      return clr0();
    };
    // Typing over the blank field: any letters, not only existing idents.
    identF.inner = (dd) => {
      if (!this.edit.editing) {
        this.edit.start(w?.id ?? "");
        return true;
      }
      this.edit.spin(dd);
      return true;
    };
    fs.push(identF);
    if (!w) return fs;
    fs.push({ id: "temp", ent: () => ((w.temporary = !w.temporary), saveUsers(this.app), true) });
    fs.push(optionField<WType>("type", () => ["RAD/RAD", "RAD/DIS", "LAT/LON"], () => d.type, (v) => {
      d.type = v;
      if (v !== "LAT/LON" && !d.ref1) {
        const r = this.reference();
        if (r) {
          d.ref1 = r.id;
          d.rad1 = Math.round(r.rad * 10) / 10;
          d.dis1 = Math.round(r.dis * 10) / 10;
        }
      }
      if (v === "RAD/RAD" && !d.ref2) {
        const vs = this.sys.db.nearest(this.sys.db.vorIndex, w, 3, 200, isVor);
        const second = vs.find((x) => x.item.id !== d.ref1);
        if (second) {
          d.ref2 = second.item.id;
          d.rad2 = Math.round(norm360(bearing(second.item, w) - (second.item.var ?? 15)) * 10) / 10;
        }
      }
      this.recompute();
    }));
    fs.push({
      id: "comment",
      inner: () => {
        d.autoComment = !d.autoComment;
        if (d.autoComment) w.comment = this.autoComment();
        return true;
      },
    });
    if (d.type !== "LAT/LON") {
      fs.push(identField("ref1", this.ref1Edit, { current: () => d.ref1 ?? "", pick: (f) => ((d.ref1 = facilityId(f)), this.recompute()), near }));
      fs.push(numberField("rad1", { get: () => d.rad1 ?? 0, set: (v) => ((d.rad1 = norm360(v)), this.recompute()), width: 4, decimals: 1, max: 360 }, this.rad1));
      if (d.type === "RAD/DIS") fs.push(numberField("dis1", { get: () => d.dis1 ?? 0, set: (v) => ((d.dis1 = v), this.recompute()), width: 4, decimals: 1, max: 999.9 }, this.dis1));
      else {
        fs.push(identField("ref2", this.ref2Edit, { current: () => d.ref2 ?? "", pick: (f) => ((d.ref2 = facilityId(f)), this.recompute()), near }));
        fs.push(numberField("rad2", { get: () => d.rad2 ?? 0, set: (v) => ((d.rad2 = norm360(v)), this.recompute()), width: 4, decimals: 1, max: 360 }, this.rad2));
      }
    } else {
      // Latitude DDMM.mm north, longitude DDDMM.mm west.
      const toDm = (deg: number) => Math.floor(Math.abs(deg)) * 100 + (Math.abs(deg) % 1) * 60;
      const fromDm = (v: number) => Math.floor(v / 100) + (v % 100) / 60;
      fs.push(numberField("lat", { get: () => toDm(w.lat), set: (v) => ((w.lat = Math.sign(w.lat || 1) * fromDm(v)), this.recompute()), width: 6, decimals: 2 }, this.latE));
      fs.push(numberField("lon", { get: () => toDm(w.lon), set: (v) => ((w.lon = Math.sign(w.lon || -1) * fromDm(v)), this.recompute()), width: 7, decimals: 2 }, this.lonE));
    }
    if (!this.hideList) {
      this.users().forEach((u, i) => fs.push({ id: "list" + i, ent: () => ((this.wpt = u), true), clr: () => (this.askDelete(u), true) }));
    }
    return fs;
  }
  askDelete(u: UW) {
    this.confirm = new Confirm("Delete", `Do you want to delete the user waypoint ${u.id}?`, ["YES", "NO"], (i) => {
      this.confirm = null;
      if (i === 0) this.remove(u);
    });
  }
  softkeys(): Level {
    return [
      null,
      null,
      mapOptKey(this.app),
      null,
      key("New", () => this.startNew()),
      null,
      null,
      key("Delete", () => this.wpt && this.askDelete(this.wpt), { disabled: () => !this.wpt }),
      key("Rename", () => this.startRename(), { disabled: () => !this.wpt }),
      key(this.hideList ? "Show LST" : "Hide LST", () => (this.hideList = !this.hideList)),
      null,
      null,
    ];
  }
  startNew() {
    this.cursor.activate("ident");
    this.edit.start("A");
    this.edit.completion = "";
    this.edit.typedAny = false;
    this.renaming = false;
    this.creatingNew = true;
  }
  startRename() {
    if (!this.wpt) return;
    this.cursor.activate("ident");
    this.edit.start(this.wpt.id);
    this.renaming = true;
  }
  override menu(): Menu {
    const onGround = this.sys.sim.get("OnGround") > 0.5;
    return new Menu("Page Menu", [
      { label: "Create New User Waypoint", action: () => this.startNew() },
      { label: "Rename User Waypoint", enabled: !!this.wpt, action: () => this.startRename() },
      { label: "Delete User Waypoint", enabled: !!this.wpt, action: () => this.wpt && this.askDelete(this.wpt) },
      {
        label: "Delete All User Waypoints",
        enabled: onGround && this.sys.db.users.length > 0,
        action: () =>
          (this.confirm = new Confirm("Delete", "Do you want to delete all user waypoints?", ["YES", "NO"], (i) => {
            this.confirm = null;
            if (i === 0) {
              for (const u of [...this.sys.db.users]) this.sys.db.removeUser(u);
              this.wpt = null;
              saveUsers(this.app);
            }
          })),
      },
      {
        label: "Use Present Position",
        enabled: !!this.wpt,
        action: () => {
          if (!this.wpt) return;
          const g = this.sys.sensors.gps;
          this.wpt.lat = g.lat;
          this.wpt.lon = g.lon;
          this.def().type = "LAT/LON";
          this.recompute();
        },
      },
      { label: "Auto Comment", enabled: !!this.wpt, action: () => this.wpt && ((this.def().autoComment = true), (this.wpt.comment = this.autoComment())) },
      {
        label: "Waypoint Setup",
        action: () => {
          const m = new Menu("Waypoint Setup", [
            { label: "Normal", action: () => (this.defaultTemporary = false) },
            { label: "Temporary", action: () => (this.defaultTemporary = true) },
          ]);
          m.index = this.defaultTemporary ? 1 : 0;
          this.app.mfd.menu = m;
        },
      },
    ]);
  }
  override pageKey(ev: GduEvent): boolean {
    // CLR on the identifier (not editing) asks to delete the waypoint.
    if (ev.kind === "key" && ev.key === "CLR" && this.cursor.is("ident") && !this.edit.editing && this.wpt) {
      this.askDelete(this.wpt);
      return true;
    }
    return false;
  }

  draw(ctx: Ctx, now: number) {
    pageBackground(ctx);
    const s = this.sys;
    const pane = this.map!;
    const w = this.wpt;
    const view = pane.view(w ?? s.sensors.gps, w ? { lat: w.lat, lon: w.lon, ident: w.id } : null);
    pane.draw(ctx, view, now);
    line(ctx, 741, 55, 741, 738, "#4a5054", 2);
    const x = RIGHT.x, W = RIGHT.w, L = x + 10, R = x + W - 12;
    const c = this.cursor;
    const d = this.def();
    // User Waypoint.
    box(ctx, x, 69, W, 88, "User Waypoint");
    if (this.edit.editing) this.edit.draw(ctx, L, 91);
    else field(ctx, w ? w.id : "______", L, 91, { color: UI.cyan, hl: c.is("ident") });
    if (w) {
      userSymbol(ctx, L + 100, 91, 6);
      button(ctx, "Temporary", L, 114, c.is("temp"));
      checkbox(ctx, R - 14, 114, !!w.temporary);
      text(ctx, "Waypoint Type", L, 137, UI.label, SIZE.small, "left");
      option(ctx, d.type, R, 137, c.is("type"));
    }
    // Comment.
    box(ctx, x, 171, W, 44, "Comment");
    if (w) field(ctx, w.comment ?? "", L, 193, { color: UI.cyan, hl: c.is("comment") });
    // Reference Waypoints.
    let y = 229;
    if (d.type === "LAT/LON" && w) {
      box(ctx, x, y, W, 66, "Information");
      text(ctx, regionName(undefined, w.lat, w.lon), L, y + 20, UI.value, SIZE.label, "left");
      if (this.latE.digits) drawNumberEdit(ctx, this.latE, R, y + 42, SIZE.label);
      else field(ctx, fmtLatPos(s, w.lat), R, y + 42, { align: "right", color: UI.cyan, hl: c.is("lat") });
      y += 76;
      if (this.lonE.digits) drawNumberEdit(ctx, this.lonE, R, y - 12, SIZE.label);
      else field(ctx, fmtLonPos(s, w.lon), R, y - 12, { align: "right", color: UI.cyan, hl: c.is("lon") });
      y += 8;
    } else {
      const h = d.type === "RAD/RAD" ? 88 : 66;
      box(ctx, x, y, W, h, "Reference Waypoints");
      text(ctx, "RAD", x + 160, y + 16, UI.label, SIZE.small, "right");
      if (d.type === "RAD/DIS") text(ctx, "DIS", R, y + 16, UI.label, SIZE.small, "right");
      const row = (n: number, refE: IdentEdit, ref: string | undefined, rad: number | undefined, radE: NumberEdit, yy: number, idRef: string, idRad: string) => {
        text(ctx, String(n), L, yy, UI.value, SIZE.small, "left");
        if (refE.editing) refE.draw(ctx, L + 16, yy);
        else field(ctx, ref ?? "_____", L + 16, yy, { color: UI.cyan, hl: c.is(idRef) });
        if (radE.digits) drawNumberEdit(ctx, radE, x + 168, yy, SIZE.label, "°");
        else field(ctx, rad !== undefined ? `${rad.toFixed(1)}°` : "___._°", x + 168, yy, { align: "right", color: UI.cyan, hl: c.is(idRad) });
      };
      if (w) {
        row(1, this.ref1Edit, d.ref1, d.rad1, this.rad1, y + 38, "ref1", "rad1");
        if (d.type === "RAD/DIS") {
          if (this.dis1.digits) drawNumberEdit(ctx, this.dis1, R, y + 38, SIZE.label, "NM");
          else if (c.is("dis1")) valueUnit(ctx, (d.dis1 ?? 0).toFixed(1), "NM", R, y + 38, UI.cyan, SIZE.label, "right", true);
          else valueUnit(ctx, (d.dis1 ?? 0).toFixed(1), "NM", R, y + 38, UI.cyan);
        } else row(2, this.ref2Edit, d.ref2, d.rad2, this.rad2, y + 62, "ref2", "rad2");
      }
      y += h + 14;
    }
    // User Waypoint List.
    const used = s.db.users.length;
    if (!this.hideList) {
      const lh = 734 - 50 - y;
      box(ctx, x, y, W, lh, "User Waypoint List");
      const list = this.users();
      const vis = Math.floor((lh - 14) / 21);
      const ci = c.isPrefix("list") ? Number(c.current()!.id.slice(4)) : -1;
      if (ci >= 0) this.listFirst = scrollFirst(ci, list.length, vis, this.listFirst);
      list.slice(this.listFirst, this.listFirst + vis).forEach((u, k) => {
        const i = this.listFirst + k;
        const yy = y + 20 + k * 21;
        field(ctx, u.id, L, yy, { color: UI.cyan, hl: i === ci });
        userSymbol(ctx, L + 82, yy, 5);
        text(ctx, (u.comment ?? "").slice(0, 16), L + 92, yy, UI.value, SIZE.small, "left");
      });
      scrollbar(ctx, x + W - 8, y + 10, lh - 20, list.length, vis, this.listFirst);
    }
    box(ctx, x, 698, W, 36);
    text(ctx, "Used Waypoints", L, 716, UI.label, SIZE.small, "left");
    valueUnit(ctx, `${used}`, ` / ${MAX}`, R, 716, UI.value, SIZE.label);
    void rect;
    void facilitySymbol;
    this.drawOverlays(ctx);
  }
}
