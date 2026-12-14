// The cursor of an MFD page: the FMS knob pushed shows it on the first field; the large knob moves it
// from field to field (or between characters while a text field is being edited); the small knob
// changes the value under it; ENT accepts and moves on; CLR undoes an edit or acts on the field.
import type { GduEvent } from "../gdu/events";

export interface Field {
  id: string;
  enabled?(): boolean;
  // Small knob. Returns false when the field has nothing to change (the knob is then ignored).
  inner?(d: number): boolean | void;
  // Large knob while the field is being edited (character to character). Return true when used.
  outer?(d: number): boolean;
  // ENT. Return true to keep the cursor here; false/undefined moves to the next field.
  ent?(): boolean | void;
  // CLR. Return true when used.
  clr?(): boolean;
  // A typed character (keyboard / scripting).
  char?(c: string): boolean;
  editing?(): boolean;
  // Leaving the field (cursor moved or removed) while editing: cancel the edit.
  cancel?(): void;
  // The cursor arrived on the field.
  focus?(): void;
}

export class Cursor {
  on = false;
  index = 0;
  // Whether the large knob moves through fields in a list that wraps (no: it stops at the ends).
  constructor(public fields: () => Field[], public onMove?: (f: Field | null) => void) {}

  current(): Field | null {
    if (!this.on) return null;
    const fs = this.fields();
    return fs[this.index] ?? null;
  }
  is(id: string): boolean {
    const c = this.current();
    return !!c && c.id === id;
  }
  isPrefix(prefix: string): boolean {
    const c = this.current();
    return !!c && c.id.startsWith(prefix);
  }
  private enabledIdx(): number[] {
    const fs = this.fields();
    const out: number[] = [];
    fs.forEach((f, i) => {
      if (!f.enabled || f.enabled()) out.push(i);
    });
    return out;
  }
  activate(id?: string) {
    const fs = this.fields();
    this.on = true;
    let i = id ? fs.findIndex((f) => f.id === id) : -1;
    if (i < 0) i = this.enabledIdx()[0] ?? 0;
    this.index = i;
    fs[i]?.focus?.();
    this.onMove?.(fs[i] ?? null);
  }
  deactivate() {
    const c = this.current();
    if (c?.editing?.()) c.cancel?.();
    this.on = false;
    this.onMove?.(null);
  }
  toggle() {
    if (this.on) this.deactivate();
    else this.activate();
  }
  move(d: number) {
    const idx = this.enabledIdx();
    if (!idx.length) return;
    const c = this.current();
    if (c?.editing?.()) c.cancel?.();
    let p = idx.indexOf(this.index);
    if (p < 0) p = 0;
    else p = Math.max(0, Math.min(idx.length - 1, p + d));
    this.index = idx[p];
    const f = this.fields()[this.index];
    f?.focus?.();
    this.onMove?.(f ?? null);
  }
  goto(id: string) {
    const i = this.fields().findIndex((f) => f.id === id);
    if (i >= 0) {
      this.on = true;
      this.index = i;
      this.fields()[i].focus?.();
      this.onMove?.(this.fields()[i]);
    }
  }
  // Clamp after the list of fields changed length.
  clamp() {
    const n = this.fields().length;
    if (this.index >= n) this.index = Math.max(0, n - 1);
  }

  // The FMS knob, ENT and CLR while the cursor is shown. Returns true when used.
  handle(ev: GduEvent): boolean {
    if (ev.kind === "key" && ev.key === "FMS_PUSH") {
      this.toggle();
      return true;
    }
    if (!this.on) return false;
    this.clamp();
    const f = this.current();
    if (ev.kind === "knob") {
      if (ev.knob === "FMS_OUTER") {
        if (f?.editing?.() && f.outer?.(ev.delta)) return true;
        this.move(Math.sign(ev.delta));
        return true;
      }
      if (ev.knob === "FMS_INNER") {
        f?.inner?.(ev.delta);
        return true;
      }
      return false;
    }
    if (ev.key === "ENT") {
      if (!f) return true;
      const stay = f.ent?.();
      if (!stay) this.move(1);
      return true;
    }
    if (ev.key === "CLR") {
      if (f?.clr?.()) return true;
      return false;
    }
    if ((ev.key as string).startsWith("CHAR_")) {
      const ch = (ev.key as string).slice(5);
      return !!f?.char?.(ch);
    }
    return false;
  }
}

// An option field: the small knob steps through choices (it does not wrap, as the unit's lists stop).
export function optionField<T>(id: string, choices: () => T[], get: () => T, set: (v: T) => void, enabled?: () => boolean, wrap = false): Field {
  return {
    id,
    enabled,
    inner(d) {
      const cs = choices();
      let i = cs.indexOf(get());
      if (i < 0) i = 0;
      let j = i + Math.sign(d);
      if (wrap) j = (j + cs.length) % cs.length;
      else j = Math.max(0, Math.min(cs.length - 1, j));
      if (j !== i) set(cs[j]);
      return true;
    },
  };
}

// A numeric field edited digit by digit, as the unit does for altitudes, distances and speeds: the
// small knob starts the edit and changes the digit under the cursor; the large knob moves between
// digits; ENT accepts; CLR restores.
export class NumberEdit {
  digits: number[] | null = null;
  pos = 0;
  constructor(public width: number, public decimals = 0) {}
  start(v: number) {
    const n = Math.round(Math.abs(v) * 10 ** this.decimals);
    const s = String(n).padStart(this.width, "0").slice(-this.width);
    this.digits = [...s].map(Number);
    this.pos = 0;
  }
  value(): number {
    if (!this.digits) return 0;
    return Number(this.digits.join("")) / 10 ** this.decimals;
  }
  text(): string {
    if (!this.digits) return "";
    const s = this.digits.join("");
    return this.decimals ? s.slice(0, s.length - this.decimals) + "." + s.slice(s.length - this.decimals) : s;
  }
}

export function numberField(id: string, opts: { get: () => number | null; set: (v: number) => void; width: number; decimals?: number; min?: number; max?: number; enabled?: () => boolean }, edit = new NumberEdit(opts.width, opts.decimals ?? 0)): Field & { edit: NumberEdit } {
  const f: Field & { edit: NumberEdit } = {
    id,
    edit,
    enabled: opts.enabled,
    editing: () => edit.digits !== null,
    cancel: () => {
      edit.digits = null;
    },
    inner(d) {
      if (!edit.digits) {
        edit.start(opts.get() ?? 0);
        return true;
      }
      const i = edit.pos;
      edit.digits[i] = (edit.digits[i] + Math.sign(d) + 10) % 10;
      return true;
    },
    outer(d) {
      if (!edit.digits) return false;
      edit.pos = Math.max(0, Math.min(edit.digits.length - 1, edit.pos + Math.sign(d)));
      return true;
    },
    ent() {
      if (edit.digits) {
        let v = edit.value();
        if (opts.min !== undefined) v = Math.max(opts.min, v);
        if (opts.max !== undefined) v = Math.min(opts.max, v);
        opts.set(v);
        edit.digits = null;
      }
      return false;
    },
    clr() {
      if (edit.digits) {
        edit.digits = null;
        return true;
      }
      return false;
    },
    char(c) {
      if (!/^[0-9]$/.test(c)) return false;
      if (!edit.digits) edit.start(0);
      edit.digits![edit.pos] = Number(c);
      edit.pos = Math.min(edit.digits!.length - 1, edit.pos + 1);
      return true;
    },
  };
  return f;
}

// A formatted entry edited character by character (times "HH:MM:SS", offsets "+HH:MM", dates
// "DD-MMM-YY"): each editable slot has its own set of characters (or tokens, such as month names), the
// separators are fixed. The same rules as every data field (PG p6): the first click of the small knob
// starts the edit with the first slot highlighted, the small knob then changes the slot, the large knob
// moves to the next or previous slot, ENT accepts the whole entry, CLR restores it.
export type Slot = string | string[]; // a fixed separator, or the choices of an editable slot
export const DIGITS = ["0", "1", "2", "3", "4", "5", "6", "7", "8", "9"];
export const MONTHS = ["JAN", "FEB", "MAR", "APR", "MAY", "JUN", "JUL", "AUG", "SEP", "OCT", "NOV", "DEC"];
export class SlotEdit {
  vals: string[] | null = null; // one value per editable slot
  pos = 0;
  constructor(public slots: Slot[]) {}
  editable(): string[][] {
    return this.slots.filter((s): s is string[] => Array.isArray(s));
  }
  get editing() {
    return this.vals !== null;
  }
  start(vals: string[]) {
    const ed = this.editable();
    this.vals = ed.map((set, i) => (set.includes(vals[i]) ? vals[i] : set[0]));
    this.pos = 0;
  }
  spin(d: number) {
    if (!this.vals) return;
    const set = this.editable()[this.pos];
    const i = set.indexOf(this.vals[this.pos]);
    this.vals[this.pos] = set[(i + Math.sign(d) + set.length) % set.length];
  }
  step(d: number) {
    if (!this.vals) return;
    this.pos = Math.max(0, Math.min(this.vals.length - 1, this.pos + Math.sign(d)));
  }
  // A typed character (keyboard): sets the slot when it is one of its choices, then moves on.
  type(c: string): boolean {
    if (!this.vals) return false;
    const set = this.editable()[this.pos];
    const v = set.find((x) => x === c || x.startsWith(c));
    if (!v) return false;
    this.vals[this.pos] = v;
    this.step(1);
    return true;
  }
  // The entry as shown: [text, editable slot index or -1] per slot.
  parts(): [string, number][] {
    let k = 0;
    return this.slots.map((s) => (Array.isArray(s) ? [this.vals ? this.vals[k] : "", k++] : [s, -1]));
  }
  cancel() {
    this.vals = null;
  }
}

// A slot-edited field: `get` gives the slots' values now, `set` takes the accepted ones (return false to
// refuse an impossible entry: the edit then stays open).
export function slotField(id: string, edit: SlotEdit, opts: { get: () => string[]; set: (vals: string[]) => boolean | void; enabled?: () => boolean; stay?: boolean }): Field & { edit: SlotEdit } {
  return {
    id,
    edit,
    enabled: opts.enabled,
    editing: () => edit.editing,
    cancel: () => edit.cancel(),
    inner(d) {
      if (!edit.editing) {
        edit.start(opts.get());
        return true;
      }
      edit.spin(d);
      return true;
    },
    outer(d) {
      if (!edit.editing) return false;
      edit.step(d);
      return true;
    },
    ent() {
      if (edit.editing) {
        if (opts.set([...edit.vals!]) === false) return true;
        edit.cancel();
      }
      return !!opts.stay;
    },
    clr() {
      if (edit.editing) {
        edit.cancel();
        return true;
      }
      return false;
    },
    char(c) {
      if (!edit.editing) edit.start(opts.get());
      return edit.type(c);
    },
  };
}

// Draws a slot-edited entry right-aligned at xRight: the slot under the cursor inverse cyan, the others cyan.
export function drawSlotEdit(ctx: Ctx, e: SlotEdit, xRight: number, y: number, size: number, unit = "") {
  const parts = e.parts();
  const us = Math.round(size * 0.72);
  const total = parts.reduce((w, [s]) => w + measure(ctx, s, size), 0) + (unit ? measure(ctx, unit, us) : 0);
  let x = xRight - total;
  for (const [s, k] of parts) {
    const w = measure(ctx, s, size);
    if (k >= 0 && k === e.pos) {
      rect(ctx, x - 1, y - size * 0.62, w + 2, size * 1.24, "#5ff4f6");
      text(ctx, s, x, y, "#000", size, "left");
    } else text(ctx, s, x, y, "#5ff4f6", size, "left");
    x += w;
  }
  if (unit) text(ctx, unit, x, y + size * 0.12, "#5ff4f6", us, "left");
}

// Common slot layouts.
export const HHMM: Slot[] = [["0", "1", "2"], DIGITS, ":", ["0", "1", "2", "3", "4", "5"], DIGITS];
export const HHMMSS: Slot[] = [DIGITS, DIGITS, ":", ["0", "1", "2", "3", "4", "5"], DIGITS, ":", ["0", "1", "2", "3", "4", "5"], DIGITS];
export const HHHMMSS: Slot[] = [DIGITS, DIGITS, DIGITS, ":", ["0", "1", "2", "3", "4", "5"], DIGITS, ":", ["0", "1", "2", "3", "4", "5"], DIGITS];
export const DATE_DMY: Slot[] = [["0", "1", "2", "3"], DIGITS, "-", MONTHS, "-", DIGITS, DIGITS];
// Seconds <-> "HH:MM:SS" style slot values (hours as many digits as the layout has).
export function secsToSlots(secs: number, hourDigits: number, withSeconds = true): string[] {
  const s = Math.max(0, Math.round(secs));
  const h = String(Math.floor(s / 3600)).padStart(hourDigits, "0").slice(-hourDigits);
  const m = String(Math.floor((s % 3600) / 60)).padStart(2, "0");
  const ss = String(s % 60).padStart(2, "0");
  return [...h, ...m, ...(withSeconds ? [...ss] : [])];
}
export function slotsToSecs(v: string[], hourDigits: number, withSeconds = true): number {
  const n = (a: string[]) => Number(a.join(""));
  const h = n(v.slice(0, hourDigits)), m = n(v.slice(hourDigits, hourDigits + 2));
  const s = withSeconds ? n(v.slice(hourDigits + 2, hourDigits + 4)) : 0;
  return h * 3600 + Math.min(59, m) * 60 + Math.min(59, s);
}
// A UTC date <-> "DD-MMM-YY" slot values.
export function dateToSlots(d: Date): string[] {
  const dd = String(d.getUTCDate()).padStart(2, "0");
  const yy = String(d.getUTCFullYear() % 100).padStart(2, "0");
  return [dd[0], dd[1], MONTHS[d.getUTCMonth()], yy[0], yy[1]];
}
export function slotsToDate(v: string[], keepTimeOf: Date): Date | null {
  const day = Number(v[0] + v[1]), mon = MONTHS.indexOf(v[2]), yr = 2000 + Number(v[3] + v[4]);
  const d = new Date(keepTimeOf);
  d.setUTCFullYear(yr, mon, day);
  if (day < 1 || d.getUTCMonth() !== mon) return null; // 31-FEB and the like
  return d;
}

// Draws a number field: while editing, the digits with the one under the cursor highlighted.
import type { Ctx } from "../gdu/draw";
import { measure, rect, text } from "../gdu/draw";
export function drawNumberEdit(ctx: Ctx, e: NumberEdit, xRight: number, y: number, size: number, unit = "") {
  const s = e.text();
  const us = Math.round(size * 0.72);
  const uw = unit ? measure(ctx, unit, us) : 0;
  let x = xRight - uw - measure(ctx, s, size);
  let di = 0;
  for (const ch of s) {
    const w = measure(ctx, ch, size);
    const isDigit = ch !== ".";
    if (isDigit && di === e.pos) {
      rect(ctx, x - 1, y - size * 0.62, w + 2, size * 1.24, "#5ff4f6");
      text(ctx, ch, x, y, "#000", size, "left");
    } else text(ctx, ch, x, y, "#5ff4f6", size, "left");
    if (isDigit) di++;
    x += w;
  }
  if (unit) text(ctx, unit, x, y + size * 0.12, "#5ff4f6", us, "left");
}
