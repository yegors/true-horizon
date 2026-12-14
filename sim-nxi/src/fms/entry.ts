// Waypoint entry for the flight plan, the Direct-to window and the procedure airport fields: the
// Spell'N'Find identifier (small knob spells, large knob moves, the database completes), the facility
// name and city fields (same knobs, completed from the database's names), the waypoint submenu (small
// knob anticlockwise: Flight Plan / Nearest / Recent / User [/ Airway]), and the Duplicate Waypoints
// window when more than one facility has the identifier (PG p156-157, p182-183, p34).
import type { Sys } from "../sys/contracts";
import type { Facility } from "../nav/navdb";
import { facilityId, facilityName } from "../nav/navdb";
import { distance } from "../nav/geo";
import { Ctx, SIZE, text } from "../gdu/draw";
import type { GduEvent } from "../gdu/events";
import { IdentEdit, SubmenuAirways, WaypointSubmenu, addRecent } from "../pages/ident";
import { UI, box, facilitySymbol } from "../pages/ui";
import { PopList } from "./ui";

export const WPT_KINDS: Facility["kind"][] = ["airport", "vor", "ndb", "int", "user"];

export function cityOf(f: Facility): string {
  if (f.kind === "airport") return f.city ?? "";
  return (f as any).region ?? "";
}

export class WptEntry {
  edit: IdentEdit;
  // The facility name and city fields of the Direct To / Waypoint Information windows.
  nameEdit: IdentEdit;
  cityEdit: IdentEdit;
  sub: WaypointSubmenu | null = null;
  dupes: PopList<Facility> | null = null;
  // The waypoint the submenu's cursor is on: the window shows it as if entered (PG p34 step 5c).
  preview: Facility | null = null;
  // The flight plan page's Airway list for the submenu (only while inserting after a waypoint on airways).
  airways: SubmenuAirways | null = null;
  constructor(public sys: Sys, public onPick: (f: Facility) => void, public onCancel: () => void, public kinds: Facility["kind"][] = WPT_KINDS) {
    this.edit = new IdentEdit(sys, kinds);
    this.nameEdit = new IdentEdit(sys, kinds, "name");
    this.cityEdit = new IdentEdit(sys, kinds, "city");
  }
  // The field being spelled, if any.
  get editor(): IdentEdit | null {
    return this.edit.editing ? this.edit : this.nameEdit.editing ? this.nameEdit : this.cityEdit.editing ? this.cityEdit : null;
  }
  get busy() {
    return !!this.editor || !!this.sub || !!this.dupes;
  }
  // The small knob clockwise on the identifier: the edit starts on the identifier shown (its first
  // character under the cursor, unchanged by this first click).
  spell(initial = "", firstDelta = 0) {
    this.preview = null;
    this.edit.start(initial);
    if (firstDelta && !initial) this.edit.spin(0);
  }
  // The small knob on the facility name or city field.
  spellText(which: "name" | "city", initial = "") {
    this.preview = null;
    (which === "name" ? this.nameEdit : this.cityEdit).start(initial);
  }
  // The small knob anticlockwise on the identifier.
  submenu() {
    this.preview = null;
    this.sub = new WaypointSubmenu(this.sys, this.kinds, (f) => this.pick(f), () => {
      this.sub = null;
      this.preview = null;
    }, { airways: this.airways ?? undefined, onHighlight: (f) => (this.preview = f) });
  }
  // The facility the spelled field names now (for the window's name and city lines), or the one the
  // submenu highlights.
  current(): Facility | null {
    const e = this.editor;
    if (!e) return this.preview;
    const id = e.shown();
    if (!id) return null;
    if (e === this.edit) return this.nearestOf(id);
    return this.byText(e.mode as "name" | "city", id)[0] ?? null;
  }
  // True while the identifier being spelled names more than one facility: the window's bottom line
  // reads "Press "ENT" for dups" and ENT opens the Duplicate Waypoints window (PG p157).
  hasDups(): boolean {
    if (!this.edit.editing || this.dupes || this.sub) return false;
    const id = this.edit.shown();
    if (!id) return false;
    if (id !== this.dupId) {
      this.dupId = id;
      this.dupN = this.sys.db.find(id).filter((f) => this.kinds.includes(f.kind)).length;
    }
    return this.dupN > 1;
  }
  private dupId = "";
  private dupN = 0;
  private nearestOf(id: string): Facility | null {
    const list = this.sys.db.find(id).filter((f) => this.kinds.includes(f.kind));
    if (!list.length) return null;
    const p = this.sys.sensors.gps;
    return list.sort((a, b) => distance(p, a) - distance(p, b))[0];
  }
  // Facilities whose name (or city) is this text, nearest first.
  private byText(mode: "name" | "city", s: string): Facility[] {
    const up = s.toUpperCase();
    const db = this.sys.db;
    const out: Facility[] = [];
    const k = this.kinds;
    if (k.includes("airport")) for (const a of db.airports) if ((mode === "name" ? a.name : a.city ?? "").toUpperCase() === up) out.push(a);
    if (mode === "name") {
      if (k.includes("vor")) for (const v of db.vors) if (v.name.toUpperCase() === up) out.push(v);
      if (k.includes("ndb")) for (const n of db.ndbs) if (n.name.toUpperCase() === up) out.push(n);
    }
    const p = this.sys.sensors.gps;
    return out.sort((a, b) => distance(p, a) - distance(p, b));
  }
  private pick(f: Facility) {
    addRecent(f);
    this.sub = null;
    this.dupes = null;
    this.preview = null;
    this.onPick(f);
  }
  accept() {
    const e = this.editor;
    if (e && e !== this.edit) {
      const s = e.accept();
      const f = s ? this.byText(e.mode as "name" | "city", s)[0] : undefined;
      if (f) this.pick(f);
      else this.onCancel();
      return;
    }
    const id = this.edit.accept();
    if (!id) {
      this.onCancel();
      return;
    }
    const list = this.sys.db.find(id).filter((f) => this.kinds.includes(f.kind));
    if (!list.length) {
      this.onCancel();
      return;
    }
    if (list.length > 1) {
      const p = this.sys.sensors.gps;
      list.sort((a, b) => distance(p, a) - distance(p, b));
      this.dupes = new PopList(list, (f) => `${facilityId(f).padEnd(6)}  ${f.kind === "airport" ? "APT" : f.kind === "int" ? "INT" : f.kind.toUpperCase()}  ${cityOf(f) || facilityName(f)}`, (f) => this.pick(f), () => {
        this.dupes = null;
        this.onCancel();
      });
      return;
    }
    this.pick(list[0]);
  }
  // Events while spelling or in a list. Returns true when used.
  handle(ev: GduEvent): boolean {
    if (this.dupes) return this.dupes.handle(ev);
    if (this.sub) return this.sub.handle(ev);
    const e = this.editor;
    if (!e) return false;
    if (ev.kind === "knob") {
      if (ev.knob === "FMS_INNER") {
        e.spin(ev.delta);
        return true;
      }
      if (ev.knob === "FMS_OUTER") return e.step(ev.delta);
      return false;
    }
    if (ev.key === "ENT") {
      this.accept();
      return true;
    }
    if (ev.key === "CLR") {
      e.cancel();
      this.onCancel();
      return true;
    }
    if (ev.key === "FMS_PUSH") {
      e.cancel();
      this.onCancel();
      return false;
    }
    const k = ev.key as string;
    if (k.startsWith("CHAR_")) {
      const c = k.slice(5);
      if (c === "BKSP") e.step(-1);
      else if (/^[A-Z0-9]$/.test(c)) e.type(c);
      return true;
    }
    return false;
  }
  // The identifier as the field shows it while spelling.
  drawIdent(ctx: Ctx, x: number, y: number, size: number = SIZE.label) {
    this.edit.draw(ctx, x, y, size, 6);
  }
  // The "Waypoint Information" window used for flight plan insertion: ident, symbol, city, name.
  drawWindow(ctx: Ctx, x: number, y: number, w = 300) {
    const dups = this.hasDups();
    const h = dups ? 122 : 96;
    box(ctx, x, y, w, h, "Waypoint Information", "#1d2124");
    if (dups) drawDupsLine(ctx, x + w / 2, y + h - 16);
    const f = this.current();
    if (this.edit.editing) this.drawIdent(ctx, x + 12, y + 26);
    else if (f) text(ctx, facilityId(f), x + 12, y + 26, UI.cyan, SIZE.label);
    if (f) {
      facilitySymbol(ctx, f, x + 120, y + 26, 7);
      if (this.cityEdit.editing) this.cityEdit.draw(ctx, x + 136, y + 26, SIZE.small, 1);
      else text(ctx, cityOf(f), x + 136, y + 26, UI.value, SIZE.small);
      if (this.nameEdit.editing) this.nameEdit.draw(ctx, x + 12, y + 52, SIZE.small, 1);
      else text(ctx, facilityName(f), x + 12, y + 52, UI.value, SIZE.small);
    } else text(ctx, "______", x + 12, y + 52, UI.dim, SIZE.small);
    this.drawLists(ctx, x, y + h + 4, w);
  }
  drawLists(ctx: Ctx, x: number, y: number, w = 300) {
    // The submenu sits at the right of the room offered, beside the window it belongs to.
    if (this.sub) this.sub.draw(ctx, x + w - Math.min(w, 150), y, w);
    if (this.dupes) {
      box(ctx, x, y, w, 36 + Math.min(8, this.dupes.items.length) * 22, "Duplicate Waypoints", "#1d2124");
      this.dupes.draw(ctx, x + 6, y + 14, w - 12, 8, SIZE.small);
    }
  }
}

// The duplicate identifier prompt on a waypoint window's bottom line (PG Fig 5-26).
export function drawDupsLine(ctx: Ctx, cx: number, y: number, size: number = SIZE.small) {
  text(ctx, 'Press "ENT" for dups', cx, y, UI.value, size, "center");
}
