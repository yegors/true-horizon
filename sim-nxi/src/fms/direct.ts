// The Direct To window (MFD on the right of the page, PFD in the lower-right window slot) and the
// Hold at window. Direct To (PG p181-185): the identifier, facility name and city fields (Spell'N'Find,
// or the waypoint submenu with the small knob anticlockwise on the identifier), VNV altitude (MSL/AGL
// at an airport) and along-track offset, bearing and distance, the course, "Activate?" and "Hold?".
// The large knob moves the cursor field to field in reading order; numbers are entered digit by digit
// (small knob spells, large knob moves between digits). ENT on a waypoint field goes to "Activate?";
// ENT on the altitude goes on to MSL/AGL (airports) and then the offset, ENT on the offset or the
// course goes to "Activate?". MENU: "Cancel Direct-To NAV" and "Clear Vertical Constraints".
import { HoldWindow } from "./hold";
import type { Sys } from "../sys/contracts";
import type { Facility } from "../nav/navdb";
import { facilityId, facilityName } from "../nav/navdb";
import { bearing, distance, norm360 } from "../nav/geo";
import { COL, Ctx, SIZE, line, rect, roundRect, text } from "../gdu/draw";
import type { GduEvent } from "../gdu/events";
import { Menu, drawMenu } from "../gdu/menu";
import { MapPane } from "../pages/mappane";
import { NumberEdit, drawNumberEdit } from "../pages/fields";
import { facilitySymbol } from "../pages/ui";
import type { Fms } from "./fms";
import type { FplLeg, HoldSpec } from "./plan";
import { HOLD_LEGS } from "./plan";
import { WptEntry, cityOf, drawDupsLine } from "./entry";
import { UI, box, btn, fmtCrs, hlText, vu } from "./ui";

type DField = "ident" | "name" | "city" | "alt" | "altRef" | "offset" | "course" | "activate" | "hold";

export class DirectWindow {
  field: DField = "ident";
  target: Facility | null;
  entry: WptEntry;
  alt: number | null = null;
  altRef: "MSL" | "AGL" = "MSL";
  offset = 0;
  course: number | null = null; // magnetic, set when the pilot edits it
  menu: Menu | null = null;
  hold: HoldWindow | null = null;
  map: MapPane;
  // Digit-by-digit edits of the number fields (null digits: not being edited).
  altE = new NumberEdit(5);
  offE = new NumberEdit(2);
  crsE = new NumberEdit(3);
  constructor(public sys: Sys, public fms: Fms, public display: "PFD" | "MFD", initial: Facility | null, public close: () => void) {
    this.target = initial;
    this.entry = new WptEntry(sys, (f) => {
      this.setTarget(f);
      this.field = "activate";
    }, () => {});
    this.map = new MapPane(sys, "MFD_WPT", 7.5);
    this.map.rect = { x: 742, y: 300, w: 270, h: 214 };
    this.loadVnv();
  }
  private setTarget(f: Facility) {
    if (f !== this.target) {
      this.target = f;
      this.course = null;
      this.alt = null;
      this.offset = 0;
      this.altRef = "MSL";
      this.loadVnv();
    }
  }
  // The VNV constraint already on the waypoint: the active direct-to's, or the flight plan's.
  private loadVnv() {
    const t = this.target;
    if (!t) return;
    const d = this.fms.dto;
    if (d && d.ident === facilityId(t) && distance(d.fix, t) < 1) {
      this.alt = d.vnvAlt ?? null;
      this.offset = d.vnvOffset ?? 0;
      // A course the pilot chose for the active direct-to stays shown.
      if (d.courseTrue !== null && d.courseTrue !== undefined) this.course = Math.round(norm360(d.courseTrue - this.sys.sim.magVar(t.lat, t.lon))) || 360;
      return;
    }
    const leg = this.fms.findPlanLeg(facilityId(t), t);
    if (leg?.userAlt) this.alt = leg.userAlt;
  }
  // The waypoint the window shows: while a field is spelled, what it names now; while the waypoint
  // submenu highlights one, that one; otherwise the chosen target.
  private shown(): Facility | null {
    const e = this.entry;
    if (e.editor) return e.current();
    if (e.sub && e.preview) return e.preview;
    return this.target;
  }
  private bearingMag(t: Facility | null = this.shown()): number | null {
    const g = this.sys.sensors.gps;
    if (!t || !(g.valid || g.dr)) return null;
    return norm360(bearing(g, t) - g.magVar);
  }
  private order(): DField[] {
    const wpt: DField[] = this.display === "MFD" ? ["ident", "name", "city"] : ["ident", "city", "name"];
    const ref: DField[] = this.target?.kind === "airport" && this.alt !== null ? ["altRef"] : [];
    return [...wpt, "alt", ...ref, "offset", "course", "activate", "hold"];
  }
  private numEdit(): NumberEdit | null {
    const e = this.field === "alt" ? this.altE : this.field === "offset" ? this.offE : this.field === "course" ? this.crsE : null;
    return e && e.digits ? e : null;
  }
  private cancelEdits() {
    this.altE.digits = this.offE.digits = this.crsE.digits = null;
  }
  activate(hold?: HoldSpec) {
    const f = this.fms;
    const t = this.target;
    if (!t) return;
    const id = facilityId(t);
    // An AGL altitude at an airport is flown as MSL above the field elevation.
    const alt = this.alt !== null && this.altRef === "AGL" && t.kind === "airport" ? this.alt + Math.round(t.elev ?? 0) : this.alt;
    const leg = f.findPlanLeg(id, t);
    if (leg) {
      if (hold) f.insertHold(leg, hold);
      f.directToLeg(leg, this.course, false, alt, this.offset);
    } else f.directToPoint(id, { lat: t.lat, lon: t.lon }, t, this.course, alt, this.offset, hold);
    this.close();
  }
  // ENT on a field that is not being edited.
  private next(): DField {
    switch (this.field) {
      case "alt":
        return this.target?.kind === "airport" && this.alt !== null ? "altRef" : "offset";
      case "altRef":
        return "offset";
      default:
        return "activate";
    }
  }

  handle(ev: GduEvent): boolean {
    if (this.hold) return this.hold.handle(ev);
    if (this.menu) {
      if (this.menu.handle(ev)) {
        if (this.menu.closed) this.menu = null;
        return true;
      }
      if (ev.kind === "key" && (ev.key === "MENU" || ev.key === "CLR" || ev.key === "FMS_PUSH")) this.menu = null;
      return true;
    }
    if (this.entry.busy) {
      if (this.entry.handle(ev)) return true;
    }
    // A number being entered: small knob spells the digit, large knob moves, ENT accepts, CLR restores.
    const ne = this.numEdit();
    if (ne) {
      if (ev.kind === "knob") {
        if (ev.knob === "FMS_INNER") ne.digits![ne.pos] = (ne.digits![ne.pos] + Math.sign(ev.delta) + 10) % 10;
        else if (ev.knob === "FMS_OUTER") ne.pos = Math.max(0, Math.min(ne.digits!.length - 1, ne.pos + Math.sign(ev.delta)));
        else return false;
        return true;
      }
      const k = ev.key as string;
      if (k.startsWith("CHAR_") && /^[0-9]$/.test(k.slice(5))) {
        ne.digits![ne.pos] = Number(k.slice(5));
        ne.pos = Math.min(ne.digits!.length - 1, ne.pos + 1);
        return true;
      }
      if (ev.key === "ENT") {
        const v = ne.value();
        ne.digits = null;
        if (this.field === "alt") this.alt = Math.min(99999, v);
        else if (this.field === "offset") this.offset = Math.min(99, v);
        else if (this.field === "course") this.course = v === 0 ? 360 : Math.min(360, v);
        this.field = this.next();
        return true;
      }
      if (ev.key === "CLR") {
        ne.digits = null;
        return true;
      }
      if (ev.key === "FMS_PUSH") {
        this.close();
        return true;
      }
    }
    if (ev.kind === "knob") {
      if (ev.knob === "FMS_OUTER") {
        const order = this.order();
        let i = order.indexOf(this.field) + Math.sign(ev.delta);
        i = Math.max(0, Math.min(order.length - 1, i));
        this.field = order[i];
        return true;
      }
      if (ev.knob === "FMS_INNER") {
        const d = Math.sign(ev.delta);
        const t = this.target;
        switch (this.field) {
          case "ident":
            if (d < 0) this.entry.submenu();
            else this.entry.spell(t ? facilityId(t) : "");
            return true;
          case "name":
            this.entry.spellText("name", t ? facilityName(t) : "");
            return true;
          case "city":
            this.entry.spellText("city", t?.kind === "airport" ? t.city ?? "" : "");
            return true;
          case "alt":
            this.altE.start(this.alt ?? 0);
            return true;
          case "altRef":
            this.altRef = this.altRef === "MSL" ? "AGL" : "MSL";
            return true;
          case "offset":
            this.offE.start(this.offset);
            return true;
          case "course":
            this.crsE.start(Math.round(this.course ?? this.bearingMag() ?? 0));
            return true;
        }
        return true;
      }
      return false;
    }
    const k = ev.key as string;
    if (k.startsWith("CHAR_")) {
      const c = k.slice(5);
      if (this.field === "ident" && /^[A-Z0-9]$/.test(c)) {
        // A typed character starts a new identifier.
        this.entry.preview = null;
        this.entry.edit.cancel();
        this.entry.edit.type(c);
        return true;
      }
      const ed = this.field === "alt" ? this.altE : this.field === "offset" ? this.offE : this.field === "course" ? this.crsE : null;
      if (ed && /^[0-9]$/.test(c)) {
        ed.start(0);
        ed.digits![0] = Number(c);
        ed.pos = Math.min(ed.digits!.length - 1, 1);
        return true;
      }
      return true;
    }
    switch (ev.key) {
      case "ENT":
        if (this.field === "activate") this.activate();
        else if (this.field === "hold") this.openHold();
        else this.field = this.next();
        return true;
      case "CLR":
        if (this.field === "alt" && this.alt !== null) {
          this.alt = null;
          return true;
        }
        if (this.field === "course" && this.course !== null) {
          this.course = null;
          return true;
        }
        this.close();
        return true;
      case "MENU":
        this.menu = new Menu("Page Menu", [
          { label: "Cancel Direct-To NAV", enabled: !!this.fms.dto, action: () => {
            this.fms.cancelDirectTo();
            this.close();
          } },
          { label: "Clear Vertical Constraints", enabled: this.alt !== null || !!this.fms.dto?.vnvAlt, action: () => {
            this.alt = null;
            this.offset = 0;
            if (this.fms.dto) {
              this.fms.dto.leg.userAlt = null;
              this.fms.dto.vnvAlt = null;
              this.fms.changed();
            }
          } },
        ], this.display === "MFD" ? 590 : 600, this.display === "MFD" ? 140 : 380, this.display === "MFD" ? 420 : 300);
        this.menu.index = this.fms.dto ? 0 : 1;
        return true;
      case "DIRECT":
        this.close();
        return true;
      case "FMS_PUSH":
        // The FMS push removes the cursor, and with it the window (PFD and MFD alike).
        this.cancelEdits();
        this.close();
        return true;
    }
    return false;
  }
  private openHold() {
    const t = this.target;
    if (!t) return;
    const crs = this.course ?? this.bearingMag(t) ?? 0;
    this.hold = new HoldWindow(this.sys, facilityId(t), crs, (h) => {
      this.hold = null;
      if (h) this.activate(h);
    }, "Activate?");
  }

  // ---- Drawing -----------------------------------------------------------------------------------
  draw(ctx: Ctx, now: number) {
    if (this.display === "MFD") this.drawMfd(ctx, now);
    else this.drawPfd(ctx, now);
    if (this.menu) drawMenu(ctx, this.menu, now);
  }
  // The identifier, name and city fields: spelled (with the cursor character), highlighted, or plain.
  private identLine(ctx: Ctx, x: number, y: number, size: number) {
    const e = this.entry;
    const cur = this.shown();
    if (e.edit.editing) e.drawIdent(ctx, x, y, size);
    else hlText(ctx, cur ? facilityId(cur) : "______", x, y, UI.cyan, this.field === "ident" && !e.busy, size, "left", size * 4.6);
    return cur;
  }
  private textField(ctx: Ctx, which: "name" | "city", s: string, x: number, y: number, size: number, maxLen: number) {
    const e = which === "name" ? this.entry.nameEdit : this.entry.cityEdit;
    if (e.editing) e.draw(ctx, x, y, size, 1);
    else hlText(ctx, s.slice(0, maxLen) || (this.field === which ? " " : ""), x, y, UI.cyan, this.field === which && !this.entry.busy, size, "left", this.field === which ? size * 3 : 0);
  }
  private altText(ctx: Ctx, xRight: number, y: number) {
    if (this.altE.digits) {
      drawNumberEdit(ctx, this.altE, xRight, y, SIZE.label, "FT");
      return;
    }
    const [av, au] = this.alt === null ? ["_____", "FT"] : [String(this.alt), "FT"];
    vu(ctx, av, au, xRight, y, UI.cyan, SIZE.label, this.field === "alt");
  }
  private altRefText(ctx: Ctx, x: number, y: number) {
    if (this.target?.kind !== "airport" || this.alt === null) return;
    hlText(ctx, this.altRef, x, y, UI.cyan, this.field === "altRef", SIZE.small);
  }
  private offsetText(ctx: Ctx, xRight: number, y: number) {
    if (this.offE.digits) {
      drawNumberEdit(ctx, this.offE, xRight, y, SIZE.label, "NM");
      return;
    }
    vu(ctx, `+${this.offset}`, "NM", xRight, y, UI.cyan, SIZE.label, this.field === "offset");
  }
  private courseText(ctx: Ctx, x: number, y: number, brg: number | null, align: "left" | "center") {
    if (this.crsE.digits) {
      const w = 48;
      drawNumberEdit(ctx, this.crsE, align === "center" ? x + w / 2 - 8 : x + w - 8, y, SIZE.label, "°");
      return;
    }
    hlText(ctx, fmtCrs(this.course ?? brg), x, y, UI.cyan, this.field === "course", SIZE.label, align);
  }
  private drawMfd(ctx: Ctx, now: number) {
    // PG Fig 5-45 (scaled 0.652): a grey window y 59-736 with dark boxes at y 94-210 (ident), 220-273
    // (VNV), 289-520 (map), 528-584 (location), 597-649 (course); 15 px box titles.
    const x = 732, y = 59, w = 289, h = 677;
    roundRect(ctx, x + 1, y + 1, w - 2, h - 2, 6, "#474b4e", "#a9adb0", 2);
    text(ctx, "Direct To", x + w / 2, y + 19, UI.value, SIZE.small, "center");
    // Ident, facility, city.
    box(ctx, x + 10, y + 35, w - 20, 116, "Ident, Facility, City", UI.boxFill, 15);
    const cur = this.identLine(ctx, x + 22, y + 69, SIZE.label);
    if (cur) {
      facilitySymbol(ctx, cur, x + 128, y + 69, 7);
      text(ctx, (cur as any).region ?? "", x + 142, y + 69, UI.value, SIZE.small);
    }
    this.textField(ctx, "name", cur ? facilityName(cur) : "", x + 22, y + 98.5, SIZE.label, 22);
    this.textField(ctx, "city", cur?.kind === "airport" ? cityOf(cur) : "", x + 22, y + 128, SIZE.label, 22);
    // VNV.
    box(ctx, x + 10, y + 161, w - 20, 53, "VNV", UI.boxFill, 15);
    this.altText(ctx, x + 130, y + 199);
    this.altRefText(ctx, x + 136, y + 199);
    this.offsetText(ctx, x + w - 24, y + 199);
    // Map.
    box(ctx, x + 6, y + 230, w - 12, 231, "Map", UI.boxFill, 15);
    if (cur) {
      const view = this.map.view(cur, { lat: cur.lat, lon: cur.lon, ident: facilityId(cur) });
      this.map.draw(ctx, view, now);
    }
    // Location.
    box(ctx, x + 10, y + 469, w - 20, 56, "Location", UI.boxFill, 15);
    const g = this.sys.sensors.gps;
    const brg = this.bearingMag(cur);
    text(ctx, "BRG", x + 22, y + 501, UI.value, SIZE.small);
    text(ctx, fmtCrs(brg), x + 56, y + 501, UI.value, SIZE.label);
    text(ctx, "DIS", x + 140, y + 501, UI.value, SIZE.small);
    const d = cur && (g.valid || g.dr) ? distance(g, cur) : null;
    vu(ctx, d === null ? "___" : d < 100 ? d.toFixed(1) : String(Math.round(d)), "NM", x + w - 24, y + 501, UI.value, SIZE.label);
    // Course.
    box(ctx, x + 10, y + 538, 110, 52, "Course", UI.boxFill, 15);
    this.courseText(ctx, x + 65, y + 569, brg, "center");
    // While a duplicated identifier is spelled the bottom line asks for ENT instead of the buttons. [EST]
    if (this.entry.hasDups()) drawDupsLine(ctx, x + w / 2, y + 630, SIZE.label);
    else {
      btn(ctx, "Activate?", x + 14, y + 630, this.field === "activate", !!this.target);
      btn(ctx, "Hold?", x + w - 14, y + 630, this.field === "hold", !!this.target, SIZE.label, "right");
    }
    this.entry.drawLists(ctx, x - 290, y + 40, 280);
    if (this.hold) this.hold.draw(ctx, now, "MFD");
  }
  private drawPfd(ctx: Ctx, now: number) {
    const x = 720, y = 490, w = 302, h = 222;
    roundRect(ctx, x + 1, y + 1, w - 2, h - 2, 7, "#292d2c", "#b8bec2", 2);
    roundRect(ctx, x + 3, y + 3, w - 6, 19, 5, "#33383a");
    text(ctx, "Direct To", x + w / 2, y + 12, COL.cyan, 16, "center");
    const cur = this.identLine(ctx, x + 10, y + 36, SIZE.body);
    if (cur) facilitySymbol(ctx, cur, x + 124, y + 36, 7);
    this.textField(ctx, "city", cur?.kind === "airport" ? cityOf(cur) : "", x + 138, y + 36, SIZE.label, 16);
    this.textField(ctx, "name", cur ? facilityName(cur) : "", x + 10, y + 62, SIZE.label, 26);
    line(ctx, x + 6, y + 84, x + w - 6, y + 84, "#8a9094", 1);
    text(ctx, "ALT", x + 10, y + 104, UI.value, SIZE.small);
    this.altText(ctx, x + 140, y + 104);
    this.altRefText(ctx, x + 112, y + 90);
    text(ctx, "Offset", x + 160, y + 104, UI.value, SIZE.small);
    this.offsetText(ctx, x + w - 10, y + 104);
    const g = this.sys.sensors.gps;
    const brg = this.bearingMag(cur);
    text(ctx, "BRG", x + 10, y + 132, UI.value, SIZE.small);
    text(ctx, fmtCrs(brg), x + 46, y + 132, UI.value, SIZE.label);
    text(ctx, "DIS", x + 160, y + 132, UI.value, SIZE.small);
    const d = cur && (g.valid || g.dr) ? distance(g, cur) : null;
    vu(ctx, d === null ? "___" : d < 100 ? d.toFixed(1) : String(Math.round(d)), "NM", x + w - 10, y + 132, UI.value, SIZE.label);
    text(ctx, "CRS", x + 10, y + 162, UI.value, SIZE.small);
    this.courseText(ctx, x + 46, y + 162, brg, "left");
    if (this.entry.hasDups()) drawDupsLine(ctx, x + w / 2, y + 196, SIZE.label);
    else {
      btn(ctx, "Activate?", x + 10, y + 196, this.field === "activate", !!this.target);
      btn(ctx, "Hold?", x + w - 10, y + 196, this.field === "hold", !!this.target, SIZE.label, "right");
    }
    this.entry.drawLists(ctx, x - 284, y - 40, 276);
    if (this.hold) this.hold.draw(ctx, now, "PFD");
  }
}

// The waypoint the D-> window opens on when nothing more specific is selected: the active one.
export function activeWaypointFacility(sys: Sys, fms: Fms): Facility | null {
  const l: FplLeg | null = fms.active;
  if (!l) return null;
  if (l.fac) return l.fac;
  if (HOLD_LEGS.has(l.pt) && l.fix) return null;
  if (l.fix) return sys.db.findOne(l.ident, l.fix) ?? null;
  return null;
}
