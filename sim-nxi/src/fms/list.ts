// The flight plan list with its cursor, shared by the MFD's Active and Stored Flight Plan pages and
// the PFD's Flight Plan window: headers and waypoint rows, the magenta active-leg bracket, DTK / DIS /
// ALT (and in the wide view FUEL / ETE / ETA / BRG), insertion with the small knob (before the
// highlighted row, after a header, appended on the dashes), CLR to remove, the ALT field's VNV
// altitudes and the along-track offset entered in the waypoint's row.
//
// The FMS knob on the list (PG p189-193, p203-206, p219-221):
//  - large knob: the cursor through every selectable item in list order: the comment (MFD), the
//    section headers that can be (Enroute, procedure and airway headers; not Origin / Destination),
//    each waypoint and, on the MFD's active plan, its ALT field, and the dashes after the enroute
//    waypoints; the list scrolls with it.
//  - small knob on a waypoint row, a header or the dashes: the Waypoint Information window to insert
//    before it (after the Enroute header): clockwise to spell, anticlockwise for the waypoint lists
//    (FPL / NRST / RECENT / USER / AIRWAY). On the comment: the comment edit. On ALT: the altitude edit.
//  - ENT accepts the window; the new waypoint goes in and the cursor stays on the row it was on.
//  - CLR on a waypoint, an airway or procedure header: "Remove ...?"; on an altitude, its removal.
import type { Sys } from "../sys/contracts";
import type { Airport, Facility } from "../nav/navdb";
import { facilityId } from "../nav/navdb";
import { bearing, norm360 } from "../nav/geo";
import { COL, Ctx, SIZE, line, measure, poly, rect, text } from "../gdu/draw";
import type { GduEvent } from "../gdu/events";
import { scrollFirst, scrollbar } from "../pages/ui";
import { WaypointSubmenu, addRecent } from "../pages/ident";
import { FlightPlan, FplLeg, HEADING_LEGS, HOLD_LEGS, ProcBlock, Row, compile, legFromFacility } from "./plan";
import type { Fms } from "./fms";
import { Confirm, PopList, UI, box, btn, fmtCrs, fmtEte, fmtNm, hlText, notice, richText, vu } from "./ui";
import { WptEntry } from "./entry";
import { TextEdit } from "./windows";
import { AirwaySpot, airwaySpot, airwaysAt } from "./airway";

// What the list edits: the active plan (through the FMS) or a stored one.
export interface PlanHost {
  fpl(): FlightPlan;
  changed(): void;
  fms: Fms;
  isActive: boolean;
}

export interface ListItem {
  kind: "comment" | "header" | "leg" | "blank";
  row: Row | null;
}

// Legs with no ALT field: holds, and legs that end where the pilot or a vector says (manual
// termination, heading or course to intercept). (PG Figs 5-51, 5-66: "MANSEQ" has none, "2000FT" has one)
const NO_ALT_FIELD = new Set([...HOLD_LEGS, "VM", "FM", "VI"]);
// Legs that end at an altitude: their ident is the altitude ("2000FT"), shown in a stored plan's ALT.
const ALT_LEGS = new Set(["CA", "VA", "FA"]);

export function suffixOf(l: FplLeg): string {
  if (l.roles.includes("FAF")) return "faf";
  if (l.roles.includes("MAP")) return "map";
  if (l.roles.includes("MAHP")) return "mahp";
  if (l.roles.includes("IAF")) return "iaf";
  return "";
}

export class PlanList {
  cursor = -1; // index into items(), -1 = cursor off
  onAlt = false; // the cursor is on the row's ALT field
  first = 0;
  entry: WptEntry | null = null;
  entryAt: ListItem | null = null;
  confirm: Confirm | null = null;
  runwayList: RunwayWindow | null = null;
  altEdit: AltEntry | null = null;
  atkEdit: AtkEntry | null = null;
  // The comment line being edited (the first row): small knob spells, large knob moves, ENT keeps.
  commentEdit: TextEdit | null = null;
  // Set by the page or window: opens the airway selection (LD AIRWY, Load Airway, the AIRWAY list).
  onLoadAirway: ((spot: AirwaySpot, airway?: string) => void) | null = null;
  // altColumn: the MFD's ALT column (on the active plan the cursor stops on each row's altitude);
  // comment: whether the comment line is a cursor stop (the MFD pages; the PFD window shows it as
  // its title line, outside the list, PG Fig 5-49).
  constructor(public sys: Sys, public host: PlanHost, public opts: { altColumn: boolean; rows: number; comment?: boolean }) {}

  // The rows the list shows: on the active plan, the airway holding the "To" or "Next" waypoint stays
  // expanded when the others are collapsed (PG p211).
  rows(): Row[] {
    const p = this.host.fpl();
    if (!this.host.isActive) return p.rows();
    const f = this.host.fms;
    const keep = new Set<number>();
    const ai = f.active ? f.legs.indexOf(f.active) : -1;
    for (const l of [f.legs[ai], f.legs[ai + 1]]) if (ai >= 0 && l?.airway) keep.add(l.airway.gid);
    return p.rows(keep);
  }
  items(rows: Row[] = this.rows()): ListItem[] {
    const out: ListItem[] = this.opts.comment === false ? [] : [{ kind: "comment", row: null }];
    for (const r of rows) if (r.selectable) out.push({ kind: r.kind, row: r });
    return out;
  }
  // Whether an item has an ALT field the cursor stops on: the active plan's legs on the MFD, except
  // holds and legs with no end point. Stored plans keep no altitudes (PG p217): no field there.
  altField(it: ListItem | null | undefined): boolean {
    const l = it?.kind === "leg" ? it.row?.leg : null;
    return !!l && this.opts.altColumn && this.host.isActive && !NO_ALT_FIELD.has(l.pt);
  }
  selected(): ListItem | null {
    if (this.cursor < 0) return null;
    return this.items()[this.cursor] ?? null;
  }
  selectedLeg(): FplLeg | null {
    return this.selected()?.row?.leg ?? null;
  }
  // The cursor on: on the active waypoint when there is one, else on the first item after the comment.
  cursorOn() {
    const its = this.items();
    const act = this.host.isActive ? this.host.fms.active : null;
    let i = act ? its.findIndex((it) => it.row?.leg === act) : -1;
    if (i < 0) i = Math.min(its.length - 1, this.opts.comment === false ? 0 : 1);
    this.cursor = i;
    this.onAlt = false;
  }
  cursorOff() {
    this.cursor = -1;
    this.onAlt = false;
    this.cancelEdit();
    this.confirm = null;
  }
  // Drops whatever is being entered (the FMS knob pushed, the page left).
  cancelEdit() {
    if (this.entry) this.entry.edit.cancel();
    this.entry = null;
    this.altEdit = null;
    this.atkEdit = null;
    this.commentEdit = null;
    this.runwayList = null;
  }
  get busy() {
    return !!(this.entry || this.confirm || this.runwayList || this.altEdit || this.commentEdit || this.atkEdit);
  }
  // Moves the cursor onto a leg (after an insertion, an airway load).
  cursorTo(leg: FplLeg | null, after = false) {
    const its = this.items();
    const i = leg ? its.findIndex((x) => x.row?.leg === leg) : -1;
    if (i < 0) return;
    this.cursor = after ? Math.min(its.length - 1, i + 1) : i;
    this.onAlt = false;
  }

  // ---- Airways ------------------------------------------------------------------------------------
  // The airway entry for the highlighted row: the waypoint before it, when airways pass through it.
  airwaySpot(): AirwaySpot | null {
    const it = this.selected();
    const p = this.host.fpl();
    if (!it?.row) return null;
    const r = it.row;
    let idx: number, hint: FplLeg | null = null;
    if (r.kind === "blank" && r.section === "enroute") idx = p.enroute.length;
    else if (r.kind === "leg" && r.leg && p.enroute.includes(r.leg)) {
      idx = p.enroute.indexOf(r.leg);
      hint = r.leg;
    } else if (r.kind === "header" && r.section === "airway") idx = p.enroute.findIndex((l) => l.airway?.gid === r.gid);
    else return null;
    if (idx < 0) return null;
    return airwaySpot(this.sys, p, idx, hint);
  }
  // After an airway is loaded: the cursor on the row after it, still on (PG p194 step 7).
  airwayLoaded(last: FplLeg) {
    this.host.changed();
    if (this.host.isActive) this.host.fms.autoActivate();
    this.entry = null;
    this.cursorTo(last, true);
  }

  private handleComment(ev: GduEvent): boolean {
    const e = this.commentEdit!;
    if (ev.kind === "knob") {
      if (ev.knob === "FMS_INNER") e.spin(ev.delta);
      else if (ev.knob === "FMS_OUTER") e.step(ev.delta);
      return ev.knob === "FMS_INNER" || ev.knob === "FMS_OUTER";
    }
    const k = ev.key as string;
    if (/^CHAR_([A-Z0-9]|SPC)$/.test(k)) {
      e.type(k.slice(5));
      return true;
    }
    if (ev.key === "ENT") {
      const v = e.value().trim();
      const p = this.host.fpl();
      p.comment = v && v !== p.defaultComment() ? v : null;
      this.commentEdit = null;
      this.host.changed();
      return true;
    }
    if (ev.key === "CLR" || ev.key === "FMS_PUSH") {
      this.commentEdit = null;
      return true;
    }
    return true;
  }

  // ---- Events --------------------------------------------------------------------------------------
  handle(ev: GduEvent): boolean {
    if (this.confirm) return this.confirm.handle(ev);
    if (this.runwayList) return this.runwayList.handle(ev);
    // The FMS knob pushed during an entry: left to the page (the cursor goes off, the entry with it).
    if (ev.kind === "key" && ev.key === "FMS_PUSH" && (this.entry || this.altEdit || this.atkEdit || this.commentEdit)) return false;
    if (this.entry) {
      if (this.entry.handle(ev)) return true;
      if (!this.entry.busy) {
        this.entry = null;
        return ev.kind === "knob";
      }
    }
    if (this.atkEdit) return this.handleAtk(ev);
    if (this.altEdit) return this.handleAltEdit(ev);
    if (this.commentEdit) return this.handleComment(ev);
    if (this.cursor < 0) return false;
    const its = this.items();
    if (this.cursor >= its.length) this.cursor = its.length - 1;
    const it = its[this.cursor];
    if (!it) return false;
    if (ev.kind === "knob") {
      if (ev.knob === "FMS_OUTER") {
        this.move(Math.sign(ev.delta));
        return true;
      }
      if (ev.knob === "FMS_INNER") {
        if (it.kind === "comment") {
          this.commentEdit = new TextEdit(this.host.fpl().name(), 20);
          return true;
        }
        if (this.onAlt && it.row?.leg) {
          this.startAltEdit(it.row.leg);
          return true;
        }
        this.startEntry(it, ev.delta);
        return true;
      }
      return false;
    }
    const k = ev.key as string;
    if (k.startsWith("CHAR_") && /^CHAR_[A-Z0-9]$/.test(k)) {
      if (this.onAlt && it.row?.leg) {
        if (!/^CHAR_[0-9]$/.test(k)) return true;
        this.startAltEdit(it.row.leg);
        this.altEdit!.typeDigit(k.slice(5));
        return true;
      }
      if (it.kind === "comment") {
        this.commentEdit = new TextEdit("", 20);
        this.commentEdit.type(k.slice(5));
        return true;
      }
      this.startEntry(it, 1);
      if (this.entry) this.entry.edit.type(k.slice(5));
      return true;
    }
    if (ev.key === "CLR") {
      this.clr(it);
      return true;
    }
    if (ev.key === "ENT") return true;
    return false;
  }
  move(d: number) {
    const its = this.items();
    const it = its[this.cursor];
    if (d > 0) {
      if (this.altField(it) && !this.onAlt) this.onAlt = true;
      else if (this.cursor < its.length - 1) {
        this.cursor++;
        this.onAlt = false;
      }
    } else if (d < 0) {
      if (this.onAlt) this.onAlt = false;
      else if (this.cursor > 0) {
        this.cursor--;
        this.onAlt = this.altField(its[this.cursor]);
      }
    }
  }

  // ---- Insertion ---------------------------------------------------------------------------------
  private startEntry(it: ListItem, d: number) {
    if (it.kind === "comment") return;
    const r = it.row!;
    // Procedure headers take no waypoint (the procedure is changed through PROC).
    if (r.kind === "header" && r.section !== "enroute" && r.section !== "airway") return;
    this.entryAt = it;
    const origin = r.section === "origin", dest = r.section === "destination";
    const e = new WptEntry(this.sys, (f) => this.insert(f), () => (this.entry = null), origin || dest ? ["airport"] : undefined);
    this.entry = e;
    if (d < 0) {
      // The waypoint lists, with AIRWAY when an airway passes through the waypoint before this row.
      const spot = origin || dest ? null : this.airwaySpot();
      const ids = spot && this.onLoadAirway ? spot.airways.map((a) => a.id) : [];
      e.sub = new WaypointSubmenu(this.sys, e.kinds, (f) => {
        addRecent(f);
        e.sub = null;
        this.insert(f);
      }, () => (e.sub = null), {
        airways: ids.length
          ? {
              labels: () => ids,
              pick: (i) => {
                e.sub = null;
                this.entry = null;
                if (spot && this.onLoadAirway && ids[i]) this.onLoadAirway(spot, ids[i]);
              },
            }
          : undefined,
      });
    } else e.spell("");
  }
  private insert(f: Facility) {
    const it = this.entryAt;
    this.entry = null;
    if (!it?.row) return;
    const p = this.host.fpl();
    const r = it.row;
    const vari = this.sys.sim.magVar(f.lat, f.lon);
    const replacing = (r.section === "origin" && !!p.origin) || (r.section === "destination" && !!p.destination);
    if (p.count() >= 100 && !replacing) {
      this.confirm = notice("Flight plan is full. Remove unnecessary waypoints.", () => (this.confirm = null));
      return;
    }
    if (r.section === "origin" || r.section === "destination") {
      if (f.kind !== "airport") return;
      const leg = legFromFacility(f, r.section, vari);
      if (r.section === "origin") {
        leg.pt = "IF";
        p.origin = leg;
        p.originRunway = null;
      } else {
        p.destination = leg;
        p.destRunway = null;
      }
      this.host.changed();
      if (this.host.isActive) this.host.fms.autoActivate();
      this.cursorTo(leg);
      this.askRunway(f as Airport, r.section);
      return;
    }
    const leg = legFromFacility(f, "enroute", vari);
    if (r.section === "enroute" || r.section === "airway") {
      let idx: number;
      if (r.kind === "header" && r.section === "enroute") idx = 0;
      else if (r.kind === "blank") idx = p.enroute.length;
      else if (r.kind === "header" && r.section === "airway") idx = p.enroute.findIndex((l) => l.airway?.gid === r.gid);
      else idx = p.enroute.indexOf(r.leg!);
      if (idx < 0) idx = p.enroute.length;
      // Inserting inside an airway breaks it into plain waypoints from that point.
      const before = p.enroute[idx];
      if (before?.airway && p.enroute[idx - 1]?.airway?.gid === before.airway.gid) {
        for (const l of p.enroute) if (l.airway?.gid === before.airway.gid) l.airway = undefined as any;
      }
      p.enroute.splice(idx, 0, leg);
    } else if (r.block && r.leg) {
      // A user-modified procedure.
      leg.seg = r.leg.seg;
      leg.block = r.block;
      r.block.legs.splice(r.block.legs.indexOf(r.leg), 0, leg);
    } else return;
    this.host.changed();
    if (this.host.isActive) this.host.fms.autoActivate();
    // The cursor stays on the row it was on (now after the new waypoint); on the Enroute header, it
    // moves past the new waypoint (the next one goes in after it).
    this.cursorTo(leg, true);
  }
  private askRunway(a: Airport, which: "origin" | "destination") {
    const rw = a.runways.map((r) => "RW" + r.id);
    if (!rw.length) return;
    const p0 = this.host.fpl();
    const cur = which === "origin" ? p0.originRunway : p0.destRunway;
    this.runwayList = new RunwayWindow(rw, cur ?? null, (s) => {
      const p = this.host.fpl();
      if (which === "origin") p.originRunway = s;
      else p.destRunway = s;
      this.runwayList = null;
      this.host.changed();
    }, () => (this.runwayList = null));
  }

  // ---- Removal -----------------------------------------------------------------------------------
  private clr(it: ListItem) {
    const p = this.host.fpl();
    if (this.onAlt && it.row?.leg) {
      this.clrAlt(it.row.leg);
      return;
    }
    const r = it.row;
    if (!r) return;
    const done = () => (this.confirm = null);
    const invalid = () => (this.confirm = notice("Invalid flight plan modification", done));
    if (r.kind === "header") {
      if (r.section === "airway" && r.gid !== undefined) {
        const name = r.text.replace(/^Airway – /, "").replace(/ \(collapsed\)$/, "");
        this.confirm = new Confirm(`Remove ${name} from flight plan?`, ["OK", "CANCEL"], (b) => {
          done();
          if (b !== "OK") return;
          // The airway's waypoints go; the entry (before it) stays.
          p.enroute = p.enroute.filter((l) => l.airway?.gid !== r.gid);
          this.host.changed();
          this.clampCursor();
        }, done);
      } else if (r.block) {
        const b = r.block;
        const name = b.header.replace(/^[A-Za-z]+ – /, "");
        this.confirm = new Confirm(`Remove ${name} from flight plan?`, ["OK", "CANCEL"], (k) => {
          done();
          if (k !== "OK") return;
          this.removeBlock(b);
        }, done);
      }
      return;
    }
    if (r.kind !== "leg" || !r.leg) return;
    const l = r.leg;
    if (l.roles.includes("FAF") || l.roles.includes("MAP")) {
      invalid();
      return;
    }
    const q = HOLD_LEGS.has(l.pt) ? "Remove Holding Pattern?" : `Remove ${l.ident}${l.atk ? (l.atk.nm > 0 ? "+" : "") + l.atk.nm + "NM" : ""}?`;
    this.confirm = new Confirm(q, ["OK", "CANCEL"], (b) => {
      done();
      if (b !== "OK") return;
      const where = p.locate(l);
      if (!where) return;
      if (where.owner === "origin") {
        p.origin = null;
        p.originRunway = null;
      } else if (where.owner === "destination") {
        p.destination = null;
        p.destRunway = null;
      } else {
        where.list.splice(where.index, 1);
        // An airway left with no waypoints, or a waypoint taken out of its middle: plain waypoints.
        if (l.airway) {
          const rest = p.enroute.filter((x) => x.airway?.gid === l.airway!.gid);
          if (where.owner === "enroute" && where.index < p.enroute.length && p.enroute[where.index]?.airway?.gid === l.airway.gid && where.index > 0 && p.enroute[where.index - 1]?.airway?.gid === l.airway.gid) {
            for (const x of rest) x.airway = undefined as any;
          }
        }
      }
      this.host.changed();
      this.clampCursor();
    }, done);
  }
  private clampCursor() {
    const n = this.items().length;
    if (this.cursor >= n) this.cursor = n - 1;
    if (!this.altField(this.items()[this.cursor])) this.onAlt = false;
  }
  removeBlock(b: ProcBlock) {
    const p = this.host.fpl();
    if (p.departure === b) p.departure = null;
    if (p.arrival === b) p.arrival = null;
    if (p.approach === b) {
      p.approach = null;
      if (this.host.isActive) {
        this.host.fms.vtf = false;
        this.host.fms.missedActive = false;
      }
    }
    this.host.changed();
    this.clampCursor();
  }

  // ---- ALT field ---------------------------------------------------------------------------------
  // CLR on an altitude (PG p220-221): a pilot's altitude asks to remove it (or revert to the published
  // one); a designated published one is un-designated (white, a reference); a published reference asks
  // to remove it; a calculated one over a published altitude asks to edit it or revert to that.
  private clrAlt(l: FplLeg) {
    const done = () => (this.confirm = null);
    const pub = l.dbAlt ? `${l.dbAlt.ft}FT` : null;
    if (l.userAlt !== null) {
      this.confirm = new Confirm(pub ? `Remove or Revert to published VNV altitude of ${pub}?` : "Remove VNV altitude?", pub ? ["REMOVE", "REVERT", "CANCEL"] : ["OK", "CANCEL"], (b) => {
        done();
        if (b === "CANCEL") return;
        l.userAlt = null;
        if (b === "REVERT") {
          l.designated = true;
          l.altRemoved = false;
        } else {
          l.designated = false;
          if (l.dbAlt) l.altRemoved = true;
        }
        this.host.changed();
      }, done);
      return;
    }
    const v = this.host.fms.vnav.altView(l);
    if (l.designated && l.dbAlt && !l.altRemoved) {
      l.designated = false;
      this.host.changed();
    } else if (l.dbAlt && l.altRemoved && v?.predicted) {
      this.confirm = new Confirm(`Edit or Revert to published VNV altitude of ${pub}?`, ["EDIT", "REVERT", "CANCEL"], (b) => {
        done();
        if (b === "EDIT") this.startAltEdit(l);
        else if (b === "REVERT") {
          l.altRemoved = false;
          l.designated = true;
          this.host.changed();
        }
      }, done);
    } else if (l.dbAlt && !l.altRemoved) {
      this.confirm = new Confirm("Remove VNV altitude?", ["OK", "CANCEL"], (b) => {
        done();
        if (b === "OK") {
          l.altRemoved = true;
          l.designated = false;
          this.host.changed();
        }
      }, done);
    }
  }
  private startAltEdit(l: FplLeg) {
    const v = this.host.fms.vnav;
    const cur = l.userAlt ?? (l.dbAlt && !l.altRemoved ? l.dbAlt.ft : null) ?? v.predicted.get(l) ?? null;
    this.altEdit = new AltEntry(l, cur, l.fac?.kind === "airport" ? (l.fac as Airport).elev ?? 0 : null);
  }
  private handleAltEdit(ev: GduEvent): boolean {
    const a = this.altEdit!;
    const r = a.handle(ev);
    if (r === "cancel") {
      this.altEdit = null;
      return true;
    }
    if (r === "accept") {
      const l = a.leg;
      const v = a.valueMsl();
      this.altEdit = null;
      if (v === null) return true;
      // The published altitude accepted as it is: designated (cyan); anything else is the pilot's.
      if (l.dbAlt && v === l.dbAlt.ft && l.userAlt === null && !l.altRemoved) {
        l.designated = true;
      } else {
        l.userAlt = v;
        l.designated = true;
      }
      this.host.changed();
    }
    return true;
  }

  // ---- Along-track offset (ATK OFS / Create ATK Offset Waypoint) ------------------------------------
  // The offset is entered in the waypoint's row, after its identifier: the sign, then up to three digits
  // (PG p207); ENT creates the offset waypoint.
  startAtk(leg: FplLeg, lim: { min: number; max: number }, create: (nm: number) => void) {
    this.cancelEdit();
    this.cursorTo(leg);
    this.atkEdit = new AtkEntry(leg, lim, create);
  }
  private handleAtk(ev: GduEvent): boolean {
    const a = this.atkEdit!;
    const r = a.handle(ev);
    if (r === "cancel") this.atkEdit = null;
    else if (r === "accept") {
      this.atkEdit = null;
      const nm = a.value();
      if (nm !== null) a.create(nm);
      else this.confirm = notice("Invalid ATK offset distance", () => (this.confirm = null)); // [EST] wording
    }
    return true;
  }

  // ---- Drawing -----------------------------------------------------------------------------------
  // The rows of the list in a box: idents from x0, value columns right-aligned at cols.
  draw(ctx: Ctx, now: number, g: { x: number; y: number; w: number; rowH: number; rows: number; size: number; cols: { key: "DTK" | "DIS" | "CUM" | "ALT" | "ETE" | "ETA" | "FUEL" | "BRG"; x: number }[]; headerY: number; commentY: number; commentX: number; commentAlign?: CanvasTextAlign }) {
    void now;
    const s = this.sys;
    const p = this.host.fpl();
    const f = this.host.fms;
    const rows = this.rows();
    const its = this.items(rows);
    // Comment.
    const comHl = this.opts.comment !== false && this.cursor === 0 && !this.commentEdit;
    if (this.commentEdit) this.commentEdit.draw(ctx, g.commentX, g.commentY, g.size + 1);
    else hlText(ctx, p.name(), g.commentX, g.commentY, UI.cyan, comHl, g.size + 1, g.commentAlign ?? "left");
    // Column headers.
    // PG Fig 5-48: the headers sit over the numbers, not the units (DTK 3 px, DIS 12 px, ALT 20 px in
    // from the column's right edge).
    const hdrIn: Record<string, number> = { DTK: 3, DIS: 12, CUM: 12, ALT: 20, FUEL: 14 };
    for (const c of g.cols) text(ctx, c.key === "FUEL" ? "FUEL REM" : c.key, c.x - (hdrIn[c.key] ?? 0), g.headerY, UI.value, SIZE.small, "right");
    // All rows (selectable and not) in display order.
    const listRows = rows;
    const sel = this.cursor >= 0 ? its[this.cursor] : null;
    const curRow = sel?.row ?? null;
    let ci = curRow ? listRows.indexOf(curRow) : -1;
    if (ci < 0 && this.host.isActive && f.active) ci = listRows.findIndex((r) => r.leg === f.active);
    // Keep the active leg's FROM row visible when the cursor is off.
    let want = ci;
    if (this.cursor < 0 && ci > 0) want = Math.max(0, ci - 2);
    if (this.cursor < 0) this.first = Math.max(0, Math.min(want, Math.max(0, listRows.length - g.rows)));
    else {
      this.first = scrollFirst(ci, listRows.length, g.rows, this.first);
      // On the last item, the rows after it (the Destination header) come into view.
      if (this.cursor === its.length - 1) this.first = Math.max(this.first, Math.max(0, listRows.length - g.rows));
      if (this.cursor === 0 && this.opts.comment !== false) this.first = 0;
    }
    const vis = listRows.slice(this.first, this.first + g.rows);
    const active = this.host.isActive ? f.active : null;
    const legs = this.host.isActive ? f.legs : p.legs();
    const ai = active ? legs.indexOf(active) : -1;
    const fromLeg = ai > 0 && !f.dto ? legs[ai - 1] : null;
    const gps = s.sensors.gps;
    // Cumulative distances and times from the aircraft (active) or the plan start (stored).
    const cum = new Map<FplLeg, number>();
    let acc = 0;
    if (this.host.isActive && active) {
      acc = f.guidance.dis;
      cum.set(active, acc);
      for (let i = ai + 1; i < legs.length; i++) {
        acc += legs[i].legDist ?? 0;
        cum.set(legs[i], acc);
      }
    } else if (!this.host.isActive) {
      for (const l of legs) {
        acc += l.legDist ?? 0;
        cum.set(l, acc);
      }
    }
    // A collapsed airway's exit row stands for the hidden legs too: their distances add up.
    const collapsedDist = new Map<FplLeg, number>();
    for (const r of listRows) {
      const l = r.leg;
      if (!l?.airway || !(l.airway.collapsed) || r.kind !== "leg") continue;
      const grp = p.enroute.filter((x) => x.airway?.gid === l.airway!.gid);
      if (grp.length > 1 && grp[grp.length - 1] === l && !listRows.some((q) => q.leg === grp[0])) collapsedDist.set(l, grp.reduce((t, x) => t + (x.legDist ?? 0), 0));
    }
    const gs = Math.max(gps.gs, 1);
    const fuelGal = s.sim.get("FuelLeft") + s.sim.get("FuelRight") + s.sim.get("FuelAuxLeft") + s.sim.get("FuelAuxRight");
    const ff = s.sim.get("FuelFlow") || 5.5;
    let yActive = -1, yFrom = -1;
    vis.forEach((r, k) => {
      const y = g.y + k * g.rowH;
      const isCur = curRow === r && !this.onAlt && !this.atkEdit;
      if (r.kind === "header") {
        // PG Figs 5-48/5-65: every section header 5 px in from the list edge.
        hlText(ctx, fmtHeader(r.text), g.x + 5, y, UI.cyan, isCur, g.size);
        return;
      }
      if (r.kind === "blank") {
        if (this.entry && this.entryAt?.row && sameRow(this.entryAt.row, r)) this.entry.drawIdent(ctx, g.x + 14, y, g.size);
        else hlText(ctx, "______", g.x + 14, y, UI.cyan, isCur, g.size);
        return;
      }
      const l = r.leg!;
      const li = legs.indexOf(l);
      const isAct = l === active;
      if (isAct) yActive = y;
      if (l === fromLeg) yFrom = y;
      // Behind the active leg: dashed values (PG Figs 5-48, 5-49, 5-65). With no start (the plan's
      // first point, after a manually sequenced leg): nothing.
      const behind = this.host.isActive && ai >= 0 && li >= 0 && li < ai;
      const noStart = !l.start && !isAct && !(this.host.isActive && f.dto?.leg === l);
      const ident = l.ident + (l.ptkFix && this.host.isActive ? "-p" : "");
      const sfx = suffixOf(l);
      const identColor = isAct ? COL.magenta : UI.cyan;
      if (this.entry && this.entryAt?.row && sameRow(this.entryAt.row, r)) {
        // The new waypoint is spelled in the row's place (the window shows the rest).
        this.entry.drawIdent(ctx, g.x + 14, y, g.size);
      } else {
        // Waypoints of an airway sit 10 px further in than the plan's other waypoints (Figs 5-48, 5-65).
        const ix = g.x + 14 + (l.airway ? 10 : 0);
        // The cursor on the active waypoint is magenta (PG Figs 5-49, 5-65).
        // An altitude leg's ident ("1400FT"): the number full size, FT small (Figs 5-51, 5-78).
        const altId = ALT_LEGS.has(l.pt) ? /^(\d+)FT$/.exec(ident) : null;
        let w = hlRow(ctx, altId ? altId[1] : ident, ix, y, identColor, isCur, g.size, isAct ? COL.magenta : UI.cyan) + (ix - g.x - 14);
        if (altId) {
          const us = Math.round(g.size * 0.72);
          text(ctx, "FT", ix + w - (ix - g.x - 14) + 1, y + g.size * 0.12, identColor, us, "left");
          w += measure(ctx, "FT", us) + 1;
        }
        let tx = g.x + 18 + w;
        if (sfx) {
          text(ctx, sfx, tx, y + 2, isAct && !isCur ? COL.magenta : UI.value, g.size - 4);
          tx += measure(ctx, sfx, g.size - 4) + 4;
        }
        // A locked waypoint (not in the database): a padlock before the ident. [EST] drawing
        if (l.locked) {
          ctx.save();
          ctx.strokeStyle = UI.value;
          ctx.fillStyle = UI.value;
          ctx.lineWidth = 1.3;
          ctx.fillRect(g.x + 1, y - 2, 10, 8);
          ctx.beginPath();
          ctx.arc(g.x + 6, y - 3, 3.5, Math.PI, 0);
          ctx.stroke();
          ctx.restore();
        }
        // An along-track offset: the distance from its waypoint after the ident ("TOP +5NM").
        if (this.atkEdit && this.atkEdit.leg === l) this.atkEdit.draw(ctx, tx + 2, y + 2, g.size - 2);
        else if (l.atk) {
          const v = `${l.atk.nm > 0 ? "+" : ""}${l.atk.nm}`;
          const c = isAct && !isCur ? COL.magenta : UI.value;
          const vw = measure(ctx, v, g.size - 4);
          text(ctx, v, tx + 2, y + 2, c, g.size - 4);
          text(ctx, "NM", tx + 2 + vw, y + 3, c, Math.round((g.size - 4) * 0.72));
        }
      }
      const vc = isAct ? COL.magenta : UI.value;
      const coll = collapsedDist.get(l);
      for (const c of g.cols) {
        switch (c.key) {
          case "DTK": {
            if (noStart) break;
            if (HEADING_LEGS.has(l.pt)) text(ctx, `hdg ${behind ? "___°" : fmtCrs(l.courseMag ?? null)}`, c.x, y, vc, g.size, "right");
            else if (r.section === "origin" && !l.legDist) break;
            else text(ctx, !behind && coll === undefined && l.dtkMag !== null && (l.legDist ?? 0) > 0.01 ? fmtCrs(l.dtkMag) : "___°", c.x, y, vc, g.size, "right");
            break;
          }
          case "DIS":
          case "CUM": {
            if (noStart || (r.section === "origin" && !l.legDist) || l.pt === "VM" || l.pt === "FM") break;
            let v: number | null | undefined = c.key === "CUM" ? cum.get(l) ?? null : isAct && this.host.isActive ? f.guidance.dis : coll ?? l.legDist;
            if (behind) v = null;
            const [a, u] = fmtNm(v !== null && v !== undefined && (v > 0.01 || isAct) ? v : null);
            vu(ctx, a, u, c.x, y, vc, g.size);
            break;
          }
          case "ETE": {
            if (noStart) break;
            const d = isAct && this.host.isActive ? f.guidance.dis : coll ?? l.legDist;
            text(ctx, d && !behind ? fmtEte((d / gs) * 3600) : "__:__", c.x, y, vc, g.size, "right");
            break;
          }
          case "ETA": {
            if (noStart) break;
            const d = cum.get(l);
            if (d === undefined || !this.host.isActive || !active || behind) text(ctx, "__:__", c.x, y, vc, g.size, "right");
            else {
              const t = new Date(s.time.utc.getTime() + (d / gs) * 3600e3);
              text(ctx, `${String(t.getUTCHours()).padStart(2, "0")}:${String(t.getUTCMinutes()).padStart(2, "0")}`, c.x, y, vc, g.size, "right");
            }
            break;
          }
          case "FUEL": {
            if (noStart) break;
            const d = cum.get(l);
            if (d === undefined || !this.host.isActive || !active || behind) vu(ctx, "___._", "GL", c.x, y, vc, g.size);
            else vu(ctx, Math.max(0, fuelGal - (d / gs) * ff).toFixed(1), "GL", c.x, y, vc, g.size);
            break;
          }
          case "BRG": {
            if (noStart) break;
            const q = l.ptkFix ?? l.fix;
            if (!q || behind || !gps.valid || !this.host.isActive) text(ctx, "___°", c.x, y, vc, g.size, "right");
            else text(ctx, fmtCrs(norm360(bearing(gps, q) - gps.magVar)), c.x, y, vc, g.size, "right");
            break;
          }
          case "ALT": {
            const hlAlt = curRow === r && this.onAlt;
            if (this.altEdit && this.altEdit.leg === l) {
              this.altEdit.draw(ctx, c.x, y, g.size);
              break;
            }
            if (HOLD_LEGS.has(l.pt) || NO_ALT_FIELD.has(l.pt)) break;
            if (!this.host.isActive) {
              // A stored plan keeps no constraints: only a leg ending at an altitude shows it (Fig 5-51).
              if (ALT_LEGS.has(l.pt) && l.dbAlt) vu(ctx, String(l.dbAlt.ft), "FT", c.x, y, UI.value, g.size);
              break;
            }
            if (noStart && !hlAlt) break;
            this.drawAlt(ctx, l, c.x, y, g.size, hlAlt);
            break;
          }
        }
      }
    });
    // The active-leg bracket in the left margin: from the FROM row down to the TO row, arrowhead in.
    if (yActive >= 0) {
      const bx = g.x - 8;
      ctx.save();
      ctx.strokeStyle = COL.magenta;
      ctx.lineWidth = 3;
      if (f.dto && this.host.isActive) {
        text(ctx, "D", bx - 6, yActive, COL.magenta, g.size - 2, "center", 700);
      } else {
        const y0 = yFrom >= 0 ? yFrom : yActive - g.rowH;
        ctx.beginPath();
        ctx.moveTo(bx + 4, Math.max(g.y - g.rowH / 2, y0));
        ctx.lineTo(bx - 2, Math.max(g.y - g.rowH / 2, y0));
        ctx.lineTo(bx - 2, yActive);
        ctx.lineTo(bx + 4, yActive);
        ctx.stroke();
        poly(ctx, [bx + 3, yActive - 5, bx + 10, yActive, bx + 3, yActive + 5], COL.magenta);
      }
      ctx.restore();
    }
    scrollbar(ctx, g.x + g.w - 8, g.y - g.rowH / 2, g.rows * g.rowH, listRows.length, g.rows, this.first);
  }
  // An altitude in the ALT column: cyan when designated (with a pencil mark when the pilot's), white
  // with restriction bars when a database reference, white plain when predicted, struck when invalid.
  drawAlt(ctx: Ctx, l: FplLeg, xr: number, y: number, size: number, hl: boolean) {
    const v = this.host.fms.vnav.altView(l);
    if (!v) {
      vu(ctx, "_____", "FT", xr, y, UI.value, size, hl);
      return;
    }
    const designated = v.designated;
    const col = designated ? UI.cyan : UI.value;
    // Temperature compensated: slanted, with a snowflake after the unit.
    const tc = !!(v as any).tempComp;
    const shift = (v.pilot ? 10 : 0) + (tc ? 14 : 0);
    if (tc) {
      ctx.save();
      ctx.translate(xr - shift, y);
      ctx.transform(1, 0, -0.2, 1, 0, 0);
      ctx.translate(-(xr - shift), -y);
    }
    const w = vu(ctx, String(v.ft), "FT", xr - shift, y, col, size, hl);
    if (tc) {
      ctx.restore();
      snowflake(ctx, xr - 6, y, 6, hl ? "#000" : col);
    }
    const x0 = xr - shift - w;
    if (v.pilot) {
      // Pencil.
      ctx.save();
      ctx.strokeStyle = UI.cyan;
      ctx.lineWidth = 1.5;
      ctx.beginPath();
      ctx.moveTo(xr - 7, y + 5);
      ctx.lineTo(xr, y - 4);
      ctx.stroke();
      ctx.restore();
    }
    if (!designated && !(v as any).predicted) {
      const above = v.kind === "AT" || v.kind === "AT_OR_BELOW" || v.kind === "BETWEEN";
      const below = v.kind === "AT" || v.kind === "AT_OR_ABOVE" || v.kind === "BETWEEN";
      const vw = measure(ctx, String(v.ft), size);
      if (above) line(ctx, x0, y - size * 0.55, x0 + vw, y - size * 0.55, hl ? "#000" : UI.value, 1.5);
      if (below) line(ctx, x0, y + size * 0.55, x0 + vw, y + size * 0.55, hl ? "#000" : UI.value, 1.5);
    }
    if (v.invalid) line(ctx, x0, y, x0 + w, y, hl ? "#000" : UI.cyan, 1.5);
  }
  // The pop-ups over the list: the waypoint window, dupes, runway list, confirmations.
  drawOverlays(ctx: Ctx, at: { x: number; y: number; w: number }, centre: { x: number; y: number }) {
    if (this.entry) this.entry.drawWindow(ctx, at.x, at.y, at.w);
    if (this.runwayList) this.runwayList.draw(ctx, at.x, at.y, at.w);
    if (this.confirm) this.confirm.draw(ctx, centre.x, centre.y);
  }
}

// Text with the cursor behind it, in the given colour (magenta on the active waypoint).
function hlRow(ctx: Ctx, s: string, x: number, y: number, color: string, hl: boolean, size: number, bg: string) {
  const w = measure(ctx, s, size);
  if (hl) rect(ctx, x - 2, y - size * 0.62, w + 4, size * 1.24, bg);
  richText(ctx, s, x, y, hl ? "#000" : color, size, "left");
  return w;
}

// ---- The altitude field's entry --------------------------------------------------------------------
// Five digits in feet, the first highlighted: the small knob spells the highlighted digit, the large knob
// moves along; turning the first digit past 9 (or back past 0) changes to a flight level ("FL" and three
// digits). ENT accepts; at an airport a second step asks MSL or AGL (PG p220).
export class AltEntry {
  chars: string[];
  pos = 0;
  fl = false;
  unitStage = false;
  agl = false;
  private typed = false;
  constructor(public leg: FplLeg, current: number | null, public airportElev: number | null) {
    const v = current === null ? 0 : Math.max(0, Math.min(99999, Math.round(current / 100) * 100));
    this.chars = String(v).padStart(5, "0").split("");
  }
  value(): number | null {
    const n = Number(this.chars.filter((c) => /\d/.test(c)).join(""));
    if (!isFinite(n)) return null;
    const ft = this.fl ? n * 100 : Math.round(n / 100) * 100;
    return ft > 0 ? ft : null;
  }
  valueMsl(): number | null {
    const v = this.value();
    if (v === null) return null;
    return this.agl && this.airportElev !== null ? Math.round((v + this.airportElev) / 100) * 100 : v;
  }
  typeDigit(c: string) {
    if (!this.typed) {
      this.chars = this.fl ? ["FL", "0", "0", "0"] : ["0", "0", "0", "0", "0"];
      this.pos = this.fl ? 1 : 0;
      this.typed = true;
    } else this.pos = Math.min(this.chars.length - 1, this.pos + 1);
    if (this.chars[this.pos] === "FL") this.pos = 1;
    this.chars[this.pos] = c;
  }
  handle(ev: GduEvent): "accept" | "cancel" | null {
    if (ev.kind === "knob") {
      const d = Math.sign(ev.delta);
      if (this.unitStage) {
        if (ev.knob === "FMS_INNER") this.agl = !this.agl;
        return null;
      }
      if (ev.knob === "FMS_OUTER") this.pos = Math.max(0, Math.min(this.chars.length - 1, this.pos + d));
      else if (ev.knob === "FMS_INNER") this.spin(d);
      return null;
    }
    const k = ev.key as string;
    if (/^CHAR_[0-9]$/.test(k) && !this.unitStage) {
      this.typeDigit(k.slice(5));
      return null;
    }
    if (ev.key === "ENT") {
      if (this.airportElev !== null && !this.unitStage && !this.fl) {
        this.unitStage = true;
        return null;
      }
      return "accept";
    }
    if (ev.key === "CLR" || ev.key === "FMS_PUSH") return "cancel";
    return null;
  }
  private spin(d: number) {
    const c = this.chars[this.pos];
    if (this.pos === 0) {
      if (this.fl) {
        // Back to feet: the digit on the side turned to.
        this.fl = false;
        this.chars = [d > 0 ? "0" : "9", "0", "0", "0", "0"];
        return;
      }
      const n = Number(c) + d;
      if (n > 9 || n < 0) {
        this.fl = true;
        this.chars = ["FL", "0", "0", "0"];
        return;
      }
      this.chars[0] = String(n);
      return;
    }
    this.chars[this.pos] = String((Number(c) + d + 10) % 10);
  }
  // Right-aligned at xr, as the ALT column's values.
  draw(ctx: Ctx, xr: number, y: number, size: number) {
    const us = Math.round(size * 0.72);
    const unitTxt = this.fl ? "" : "FT";
    const opt = this.unitStage ? (this.agl ? "AGL" : "MSL") : "";
    const optW = opt ? measure(ctx, opt, us) + 8 : 0;
    const cw = this.chars.map((c) => measure(ctx, c, size));
    const total = cw.reduce((a, b) => a + b, 0) + (unitTxt ? measure(ctx, unitTxt, us) : 0) + optW;
    let x = xr - total;
    this.chars.forEach((c, i) => {
      const hl = i === this.pos && !this.unitStage;
      if (hl) rect(ctx, x - 1, y - size * 0.62, cw[i] + 2, size * 1.24, UI.cyan);
      text(ctx, c, x, y, hl ? "#000" : UI.cyan, size, "left");
      x += cw[i];
    });
    if (unitTxt) {
      text(ctx, unitTxt, x, y + size * 0.12, UI.cyan, us, "left");
      x += measure(ctx, unitTxt, us);
    }
    if (opt) {
      rect(ctx, x + 3, y - us * 0.7, optW - 2, us * 1.4, UI.cyan);
      text(ctx, opt, x + 6, y, "#000", us, "left");
    }
  }
}

// ---- The along-track offset's entry ------------------------------------------------------------------
// "+" or "−" then three digits, the sign highlighted first; the small knob spells, the large knob moves.
export class AtkEntry {
  chars = ["+", "_", "_", "_"];
  pos = 0;
  private typed = false;
  constructor(public leg: FplLeg, public lim: { min: number; max: number }, public create: (nm: number) => void) {
    if (lim.max < 1) this.chars[0] = "−";
  }
  value(): number | null {
    const digits = this.chars.slice(1).filter((c) => /\d/.test(c)).join("");
    if (!digits) return null;
    const n = Number(digits) * (this.chars[0] === "−" ? -1 : 1);
    if (n === 0 || n < this.lim.min || n > this.lim.max) return null;
    return n;
  }
  handle(ev: GduEvent): "accept" | "cancel" | null {
    if (ev.kind === "knob") {
      const d = Math.sign(ev.delta);
      if (ev.knob === "FMS_OUTER") this.pos = Math.max(0, Math.min(3, this.pos + d));
      else if (ev.knob === "FMS_INNER") {
        if (this.pos === 0) this.chars[0] = this.chars[0] === "+" ? "−" : "+";
        else {
          const c = this.chars[this.pos];
          const n = c === "_" ? (d > 0 ? 0 : 9) : (Number(c) + d + 10) % 10;
          this.chars[this.pos] = String(n);
        }
      }
      return null;
    }
    const k = ev.key as string;
    if (/^CHAR_[0-9]$/.test(k)) {
      if (!this.typed) {
        this.chars = [this.chars[0], "_", "_", "_"];
        this.pos = 0;
        this.typed = true;
      }
      this.pos = Math.min(3, this.pos + 1);
      this.chars[this.pos] = k.slice(5);
      return null;
    }
    if (ev.key === "ENT") return "accept";
    if (ev.key === "CLR" || ev.key === "FMS_PUSH") return "cancel";
    return null;
  }
  draw(ctx: Ctx, x: number, y: number, size: number) {
    for (let i = 0; i < 4; i++) {
      const c = this.chars[i];
      const w = Math.max(measure(ctx, c, size), size * 0.55);
      if (i === this.pos) rect(ctx, x - 1, y - size * 0.62, w + 2, size * 1.24, UI.cyan);
      text(ctx, c, x, y, i === this.pos ? "#000" : UI.cyan, size, "left");
      x += w;
    }
    text(ctx, "NM", x, y + 1, UI.cyan, Math.round(size * 0.72), "left");
  }
}

// The temperature compensation mark: a six-armed snowflake.
export function snowflake(ctx: Ctx, cx: number, cy: number, r: number, color: string) {
  ctx.save();
  ctx.strokeStyle = color;
  ctx.lineWidth = 1.4;
  ctx.beginPath();
  for (let k = 0; k < 6; k++) {
    const a = (k * Math.PI) / 3;
    const ex = cx + Math.cos(a) * r, ey = cy + Math.sin(a) * r;
    ctx.moveTo(cx, cy);
    ctx.lineTo(ex, ey);
    // The barbs.
    const bx = cx + Math.cos(a) * r * 0.6, by = cy + Math.sin(a) * r * 0.6;
    for (const d of [-0.7, 0.7]) {
      ctx.moveTo(bx, by);
      ctx.lineTo(bx + Math.cos(a + d) * r * 0.35, by + Math.sin(a + d) * r * 0.35);
    }
  }
  ctx.stroke();
  ctx.restore();
}

function sameRow(a: Row, b: Row) {
  return a.kind === b.kind && a.section === b.section && a.leg === b.leg && a.text === b.text && a.gid === b.gid;
}

// Header text with "GPS" in RNAV approach names drawn as is (the unit uses small caps).
function fmtHeader(s: string) {
  return s.replace("RNAV (GPS)", "RNAVGPS");
}

// For a stored plan: compile its legs for the distances and tracks.
export function compileStored(sys: Sys, p: FlightPlan) {
  compile(p.legs(), { gs: 120, alt: sys.sensors.air.alt, magVar: (q) => sys.sim.magVar(q.lat, q.lon), aircraft: null });
}

export { facilityId, airwaysAt };
export { rect };

// The 'Set Runway' window (PG 189): the Runway field highlighted; the small knob opens the runway
// list, ENT takes the runway and moves the cursor to the button, ENT again adds the airport/runway
// to the plan. CLR (or the FMS push) leaves the airport without a runway.
export class RunwayWindow {
  list: PopList<string> | null = null;
  onButton = false;
  value: string | null;
  constructor(public runways: string[], current: string | null, public onPick: (rw: string | null) => void, public onClose: () => void) {
    this.value = current && runways.includes(current) ? current : null;
  }
  handle(ev: GduEvent): boolean {
    if (this.list) {
      if (ev.kind === "key" && (ev.key === "CLR" || ev.key === "FMS_PUSH")) {
        this.list = null;
        return true;
      }
      return this.list.handle(ev);
    }
    if (ev.kind === "knob" && ev.knob === "FMS_INNER" && !this.onButton) {
      const at = Math.max(0, this.value ? this.runways.indexOf(this.value) : 0);
      this.list = new PopList(this.runways, (s) => s, (s) => {
        this.value = s;
        this.list = null;
        this.onButton = true;
      }, () => (this.list = null), at);
      return true;
    }
    if (ev.kind === "knob" && ev.knob === "FMS_OUTER") {
      this.onButton = ev.delta > 0;
      return true;
    }
    if (ev.kind === "key" && ev.key === "ENT") {
      if (this.onButton) this.onPick(this.value);
      else this.onButton = true;
      return true;
    }
    if (ev.kind === "key" && (ev.key === "CLR" || ev.key === "FMS_PUSH")) {
      this.onClose();
      return true;
    }
    return ev.kind === "knob";
  }
  draw(ctx: Ctx, x: number, y: number, w: number) {
    w = Math.min(w, 300);
    const h = 92;
    box(ctx, x, y, w, h, "Set Runway", "#1d2124");
    text(ctx, "Runway", x + 14, y + 30, UI.value, SIZE.label);
    hlText(ctx, this.value ?? "_____", x + 110, y + 30, UI.cyan, !this.onButton && !this.list, SIZE.label, "left", 70);
    btn(ctx, "Add Runway?", x + w / 2, y + 66, this.onButton, true, SIZE.label, "center"); // [EST] the button's label
    if (this.list) this.list.draw(ctx, x + 104, y + 44, 110, 8);
  }
}
