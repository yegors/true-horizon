// Identifier entry with Spell'N'Find: the small knob starts editing on the first character and
// scrolls it through A-Z and 0-9; the large knob moves to the next character; as each character is
// chosen the rest fills with the first database identifier that starts with what has been spelled.
// ENT accepts the identifier shown; CLR restores the previous one. The small knob turned
// anticlockwise on a field not being edited opens the waypoint submenu (FPL / NRST / RECENT / USER).
import type { Sys } from "../sys/contracts";
import type { Facility } from "../nav/navdb";
import { facilityId } from "../nav/navdb";
import { distance } from "../nav/geo";
import type { Field } from "./fields";
import { Ctx, SIZE, line, measure, poly, rect, roundRect, text } from "../gdu/draw";
import { UI, field as fieldText, scrollFirst, scrollbar } from "./ui";
import type { GduEvent } from "../gdu/events";

export const CHARSET = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";

// The recently viewed waypoints, newest first (the RECENT list), shared by every page.
export const recent: Facility[] = [];
export function addRecent(f: Facility) {
  const i = recent.indexOf(f);
  if (i >= 0) recent.splice(i, 1);
  recent.unshift(f);
  if (recent.length > 20) recent.length = 20;
}

export class IdentEdit {
  chars: string[] | null = null;
  pos = 0;
  completion = "";
  maxLen = 6;
  tag: unknown = null; // which field of a page the edit belongs to
  constructor(public sys: Sys, public kinds: Facility["kind"][], public mode: "ident" | "name" | "city" | "text" = "ident") {
    if (mode !== "ident") this.maxLen = 20;
  }
  get editing() {
    return this.chars !== null;
  }
  start(current: string) {
    const cur = (current || "").toUpperCase();
    (globalThis as any).__nxiIdent = this; // read-only, for scripted tests that spell with the knob
    if (this.mode === "text") {
      // Free text (profile names, messages): the whole text is kept, the cursor on its first character.
      this.chars = cur ? [...cur.slice(0, this.maxLen)] : ["A"];
      this.pos = 0;
      this.typedAny = false;
      this.completion = "";
      return;
    }
    this.chars = [cur[0] && cur[0] !== "_" ? cur[0] : "A"];
    this.pos = 0;
    this.typedAny = false;
    // The identifier shown stays until a character changes.
    if (cur && !cur.startsWith("_")) this.completion = cur;
    else this.complete();
  }
  prefix() {
    return (this.chars ?? []).slice(0, this.pos + 1).join("").trimEnd();
  }
  // What the field shows: the spelled characters, then the completion's remainder.
  shown(): string {
    if (!this.chars) return "";
    return this.completion || this.chars.join("");
  }
  complete() {
    if (this.mode === "text") {
      this.completion = "";
      return;
    }
    const p = this.prefix();
    if (this.mode === "ident") {
      const c = this.sys.db.completions(p, this.kinds)[0];
      this.completion = c ?? "";
    } else {
      const names = this.nameMatches(p);
      this.completion = names[0] ?? "";
    }
  }
  nameMatches(p: string): string[] {
    const out = new Set<string>();
    const P = p.toUpperCase();
    const db = this.sys.db;
    const k = this.kinds;
    if (k.includes("airport"))
      for (const a of db.airports) {
        const v = (this.mode === "name" ? a.name : a.city ?? "").toUpperCase();
        if (v.startsWith(P)) out.add(v);
      }
    // VOR and NDB names (they have no city in the database).
    if (this.mode === "name") {
      if (k.includes("vor")) for (const v of db.vors) if (v.name.toUpperCase().startsWith(P)) out.add(v.name.toUpperCase());
      if (k.includes("ndb")) for (const n of db.ndbs) if (n.name.toUpperCase().startsWith(P)) out.add(n.name.toUpperCase());
    }
    return [...out].sort();
  }
  spin(d: number) {
    if (!this.chars) return;
    const c = this.chars[this.pos] ?? "A";
    const set = this.mode === "ident" ? CHARSET : " " + CHARSET + "-/.";
    let i = set.indexOf(c);
    if (i < 0) i = 0;
    i = (i + Math.sign(d) + set.length) % set.length;
    this.chars[this.pos] = set[i];
    if (this.mode !== "text") this.chars = this.chars.slice(0, this.pos + 1);
    this.complete();
  }
  // The large knob: the next character starts as the completion's character there.
  step(d: number): boolean {
    if (!this.chars) return false;
    if (this.mode === "text") {
      this.pos = Math.max(0, Math.min(this.maxLen - 1, this.pos + Math.sign(d)));
      while (this.chars.length <= this.pos) this.chars.push(" ");
      return true;
    }
    if (d > 0) {
      if (this.pos >= this.maxLen - 1) return true;
      const full = this.completion || this.chars.join("");
      this.pos++;
      this.chars = this.chars.slice(0, this.pos);
      this.chars.push(full[this.pos] ?? "_");
      if (this.chars[this.pos] === "_") this.chars[this.pos] = this.mode === "ident" ? "A" : " ";
    } else {
      if (this.pos === 0) return true;
      this.pos--;
      this.chars = this.chars.slice(0, this.pos + 1);
    }
    this.complete();
    return true;
  }
  type(c: string) {
    if (this.mode === "text" && this.chars) {
      if (this.typedAny) this.pos = Math.min(this.maxLen - 1, this.pos + 1);
      while (this.chars.length <= this.pos) this.chars.push(" ");
      if (!this.typedAny) this.chars = this.chars.slice(0, this.pos + 1);
      this.chars[this.pos] = c;
      this.typedAny = true;
      return;
    }
    if (!this.chars) {
      this.chars = [c];
      this.pos = 0;
    } else if (this.typedAny) {
      this.pos = Math.min(this.maxLen - 1, this.pos + 1);
      this.chars = this.chars.slice(0, this.pos);
      this.chars.push(c);
    } else {
      this.chars = this.chars.slice(0, this.pos);
      this.chars.push(c);
    }
    this.typedAny = true;
    this.complete();
  }
  typedAny = false;
  accept(): string | null {
    if (!this.chars) return null;
    const v = this.completion || "";
    this.chars = null;
    this.typedAny = false;
    return v || null;
  }
  cancel() {
    this.chars = null;
    this.typedAny = false;
  }

  // Draws the field: spelled characters cyan, the one under the cursor inverse, the completion white.
  draw(ctx: Ctx, x: number, y: number, size: number = SIZE.label, minLen = 6) {
    if (!this.chars) return;
    const shown = this.shown().padEnd(Math.max(minLen, this.pos + 1), "_");
    let cx = x;
    for (let i = 0; i < shown.length; i++) {
      const ch = i < this.chars.length ? this.chars[i] : shown[i];
      const w = Math.max(measure(ctx, ch === " " ? "_" : ch, size), size * 0.55);
      if (i === this.pos) {
        rect(ctx, cx - 1, y - size * 0.62, w + 2, size * 1.24, UI.cyan);
        text(ctx, ch, cx + w / 2, y, "#000", size, "center");
      } else text(ctx, ch, cx + w / 2, y, i < this.pos ? UI.cyan : UI.value, size, "center");
      cx += w;
    }
  }
}

// The identifier field of a WPT page as a Field: accepts with ENT, calling `pick` with the facility.
export function identField(id: string, edit: IdentEdit, opts: { current: () => string; pick: (f: Facility) => void; submenu?: () => void; dupes?: (list: Facility[]) => void; near: () => { lat: number; lon: number } }): Field {
  return {
    id,
    editing: () => edit.editing,
    cancel: () => edit.cancel(),
    inner(d) {
      if (!edit.editing) {
        if (d < 0 && opts.submenu) {
          opts.submenu();
          return true;
        }
        edit.start(opts.current());
        return true;
      }
      edit.spin(d);
      return true;
    },
    outer(d) {
      return edit.step(d);
    },
    ent() {
      if (!edit.editing) return false;
      const ident = edit.accept();
      if (!ident) return true;
      const sys = edit.sys;
      if (edit.mode === "ident") {
        const list = sys.db.find(ident).filter((f) => edit.kinds.includes(f.kind));
        if (!list.length) return true;
        if (list.length > 1 && opts.dupes) {
          opts.dupes(list);
          return true;
        }
        const near = opts.near();
        list.sort((a, b) => distance(near, a) - distance(near, b));
        opts.pick(list[0]);
      } else {
        const up = ident.toUpperCase();
        const near = opts.near();
        const apts = sys.db.airports.filter((a) => (edit.mode === "name" ? a.name : a.city ?? "").toUpperCase() === up).sort((a, b) => distance(near, a) - distance(near, b));
        if (apts[0]) opts.pick(apts[0]);
      }
      return false;
    },
    clr() {
      if (edit.editing) {
        edit.cancel();
        return true;
      }
      return false;
    },
    char(c) {
      if (c === "BKSP") {
        if (edit.editing) edit.step(-1);
        return true;
      }
      if (!/^[A-Z0-9 ]$/.test(c)) return false;
      edit.type(c);
      return true;
    },
  };
}

// ---- Waypoint submenu (small knob anticlockwise on a waypoint field) --------------------------------
// PG p182-183, Fig 5-47: a narrow window titled with the list's name between two arrows ("Flight Plan",
// "Nearest", "Recent", "User", and "Airway" while inserting into a flight plan), identifiers only, seven
// rows and a scroll bar. It opens on the flight plan list (empty without a flight plan) with the cursor
// on the title; the small knob moves between the lists, the large knob moves into the list and through
// it, and the waypoint highlighted fills the identifier field and the window's name/city lines (PG p34
// step 5c). ENT takes it, CLR (or the FMS push) removes the submenu.
export type SubmenuList = "FPL" | "NRST" | "RECENT" | "USER" | "AIRWAY";
const SUB_TITLE: Record<SubmenuList, string> = { FPL: "Flight Plan", NRST: "Nearest", RECENT: "Recent", USER: "User", AIRWAY: "Airway" };
// The Airway list (flight plan insertion only): the airways through the waypoint before the insertion
// point; picking one hands over to the airway selection. Supplied by the flight plan page.
export interface SubmenuAirways {
  labels(): string[];
  pick(i: number): void;
}
export class WaypointSubmenu {
  list: SubmenuList = "FPL";
  // -1: the cursor is on the list's title (nothing highlighted yet).
  index = -1;
  first = 0;
  // Called with the waypoint the large knob highlights (null when none): the field previews it.
  onHighlight: ((f: Facility | null) => void) | null = null;
  airways: SubmenuAirways | null = null;
  private cache: { list: SubmenuList; t: number; items: Facility[] } | null = null;
  constructor(public sys: Sys, public kinds: Facility["kind"][], public onPick: (f: Facility) => void, public onClose: () => void, opts: { airways?: SubmenuAirways; onHighlight?: (f: Facility | null) => void } = {}) {
    this.airways = opts.airways ?? null;
    this.onHighlight = opts.onHighlight ?? null;
  }
  lists(): SubmenuList[] {
    const l: SubmenuList[] = ["FPL", "NRST", "RECENT", "USER"];
    if (this.airways) l.push("AIRWAY");
    return l;
  }
  items(l: SubmenuList = this.list): Facility[] {
    // The nearest list sorts many facilities: computed at most once a second per list.
    const now = performance.now();
    if (this.cache && this.cache.list === l && now - this.cache.t < 1000) return this.cache.items;
    const items = this.compute(l);
    this.cache = { list: l, t: now, items };
    return items;
  }
  private compute(l: SubmenuList): Facility[] {
    const s = this.sys;
    const p = s.sensors.gps;
    const want = (f: Facility) => this.kinds.includes(f.kind);
    switch (l) {
      case "FPL": {
        const plan = s.fms.plan();
        const out: Facility[] = [];
        for (const leg of plan.legs) {
          if (leg.lat === null || leg.lon === null) continue;
          const f = s.db.findOne(leg.ident, { lat: leg.lat, lon: leg.lon });
          if (f && want(f) && !out.includes(f)) out.push(f);
        }
        return out;
      }
      case "NRST": {
        // The nearest airports (Fig 5-47); a field that takes no airport lists its own kinds.
        const kinds = this.kinds.includes("airport") ? (["airport"] as Facility["kind"][]) : this.kinds;
        let out: { f: Facility; d: number }[] = [];
        for (let r = 25; r <= 200; r *= 2) {
          out = [];
          const near = s.db.near(p, r);
          for (const l2 of [near.airports, near.vors, near.ndbs, near.ints, near.users] as Facility[][]) for (const f of l2) if (kinds.includes(f.kind)) out.push({ f, d: distance(p, f) });
          out = out.filter((x) => x.d <= 200);
          if (out.length >= 25) break;
        }
        return out.sort((a, b) => a.d - b.d).slice(0, 25).map((x) => x.f);
      }
      case "RECENT":
        return recent.filter(want);
      case "USER":
        return s.db.users.filter(want).sort((a, b) => facilityId(a).localeCompare(facilityId(b)));
      case "AIRWAY":
        return [];
    }
  }
  private count(): number {
    return this.list === "AIRWAY" ? this.airways?.labels().length ?? 0 : this.items().length;
  }
  labels(): string[] {
    return this.list === "AIRWAY" ? this.airways?.labels() ?? [] : this.items().map(facilityId);
  }
  // The waypoint the cursor is on, if any.
  highlighted(): Facility | null {
    if (this.index < 0 || this.list === "AIRWAY") return null;
    return this.items()[this.index] ?? null;
  }
  handle(ev: GduEvent): boolean {
    const lists = this.lists();
    if (ev.kind === "knob" && ev.knob === "FMS_INNER") {
      let i = lists.indexOf(this.list);
      i = Math.max(0, Math.min(lists.length - 1, i + Math.sign(ev.delta)));
      if (lists[i] !== this.list) {
        this.list = lists[i];
        this.index = -1;
        this.first = 0;
        this.onHighlight?.(null);
      }
      return true;
    }
    if (ev.kind === "knob" && ev.knob === "FMS_OUTER") {
      const n = this.count();
      this.index = Math.max(-1, Math.min(n - 1, this.index + Math.sign(ev.delta)));
      this.onHighlight?.(this.highlighted());
      return true;
    }
    if (ev.kind === "key" && ev.key === "ENT") {
      if (this.list === "AIRWAY" && this.index >= 0 && this.airways) {
        const i = this.index;
        this.onClose();
        this.airways.pick(i);
        return true;
      }
      const f = this.highlighted();
      if (f) this.onPick(f);
      this.onClose();
      return true;
    }
    if (ev.kind === "key" && (ev.key === "CLR" || ev.key === "FMS_PUSH")) {
      this.onHighlight?.(null);
      this.onClose();
      return true;
    }
    return ev.kind === "knob" && (ev.knob === "FMS_INNER" || ev.knob === "FMS_OUTER");
  }
  // Drawn with its top-left at (x, y); `w` is the room the caller offers (the window is narrower).
  draw(ctx: Ctx, x: number, y: number, w = 150) {
    const rows = 7, rh = 24;
    const W = Math.min(w, 150), H = 40 + rows * rh + 10;
    roundRect(ctx, x + 1, y + 1, W - 2, H - 2, 7, "#1f2326", "#a9adb0", 2.5);
    // Title between the arrows: green where another list lies that way, grey at the ends.
    const lists = this.lists();
    const li = lists.indexOf(this.list);
    const title = SUB_TITLE[this.list];
    const cx = x + W / 2, ty = y + 18;
    const tw = measure(ctx, title, SIZE.small);
    if (this.index < 0) rect(ctx, cx - tw / 2 - 3, ty - 11, tw + 6, 22, "#8fd8d2");
    text(ctx, title, cx, ty, this.index < 0 ? "#000" : UI.value, SIZE.small, "center");
    const ax = tw / 2 + 6;
    poly(ctx, [cx - ax, ty - 6, cx - ax, ty + 6, cx - ax - 7, ty], li > 0 ? "#3fbf3f" : "#5a6064");
    poly(ctx, [cx + ax, ty - 6, cx + ax, ty + 6, cx + ax + 7, ty], li < lists.length - 1 ? "#3fbf3f" : "#5a6064");
    line(ctx, x + 10, y + 33, x + W - 10, y + 33, "#a9adb0", 1);
    const labels = this.labels();
    this.first = this.index < 0 ? Math.min(this.first, Math.max(0, labels.length - rows)) : scrollFirst(this.index, labels.length, rows, this.first);
    labels.slice(this.first, this.first + rows).forEach((id, k) => {
      const i = this.first + k;
      const yy = y + 50 + k * rh;
      fieldText(ctx, id, x + 12, yy, { color: UI.value, hl: i === this.index });
    });
    scrollbar(ctx, x + W - 12, y + 40, rows * rh, labels.length, rows, this.first);
  }
}
