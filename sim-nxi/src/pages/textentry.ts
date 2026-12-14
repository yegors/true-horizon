// Free-text entry as the Satellite Phone pages do it (contact names, phone numbers, e-mail addresses,
// SMS text), with the same knob rules as every other name/identifier field of the unit (PG p34, p420,
// p430):
//   - a field that has the cursor but is not being edited shows a full-width cyan bar;
//   - the first click of the small FMS knob starts the edit with the cursor on the first character
//     (an empty field gets the first character of the set); each further click spells that character
//     (upper or lower case with Caps Lock);
//   - the large knob moves the character cursor; clockwise past the last character it opens a blank
//     position, and once more from a blank writes a space and moves on (so words can be separated);
//   - a typed character (keyboard, number or symbol softkey) is written at the cursor and the cursor
//     moves on; CLR erases the character under the cursor (on the blank after the text, the one
//     before it);
//   - ENT (handled by the page) accepts the whole field.
import { Ctx, measure, rect, text } from "../gdu/draw";
import { UI } from "./ui";

const UPPER = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789 .,?!@-'/:";
const LOWER = "abcdefghijklmnopqrstuvwxyz0123456789 .,?!@-'/:";
const DIGITS = "0123456789*#";

export class TextEntry {
  chars: string[] | null = null;
  pos = 0;
  caps = true;
  constructor(public max: number, public kind: "text" | "digits" | "upper" = "text") {}
  get editing() {
    return this.chars !== null;
  }
  // Starts an edit with the text kept. atEnd: the cursor on the blank after the text (the Phone Call
  // window's number field, where the keypad softkeys append), else on the first character.
  start(v: string, atEnd = false) {
    this.chars = [...v.slice(0, this.max)];
    this.pos = atEnd ? Math.min(this.chars.length, this.max - 1) : 0;
  }
  // The first click of the small knob on a field that is not being edited: the edit starts on the
  // first character, which stays as it is; an empty field gets the first character of the set.
  begin(v: string) {
    this.start(v, false);
    if (!this.chars!.length) this.chars!.push(this.set()[0]);
  }
  value(): string {
    return (this.chars ?? []).join("").replace(/\s+$/, "");
  }
  stop(): string {
    const v = this.value();
    this.chars = null;
    return v;
  }
  cancel() {
    this.chars = null;
  }
  private set(): string {
    if (this.kind === "digits") return DIGITS;
    if (this.kind === "upper") return UPPER;
    return this.caps ? UPPER : LOWER;
  }
  // The small knob: spells the character under the cursor. On the blank after the text the first
  // click clockwise gives the first character of the set, anticlockwise the last.
  spin(d: number) {
    if (!this.chars) return this.begin("");
    const set = this.set();
    const cur = this.chars[this.pos];
    let i = cur === undefined ? -1 : set.indexOf(cur);
    if (i < 0 && cur !== undefined) i = set.indexOf(this.caps ? cur.toUpperCase() : cur.toLowerCase());
    i = i < 0 ? (d > 0 ? 0 : set.length - 1) : (i + Math.sign(d) + set.length) % set.length;
    while (this.chars.length < this.pos) this.chars.push(" ");
    this.chars[this.pos] = set[i];
  }
  // The large knob: the character cursor. It stops at the first character and at the field's length.
  move(d: number) {
    if (!this.chars) return;
    if (d > 0) {
      if (this.pos >= this.max - 1) return;
      // From the blank after the text: the blank becomes a space and the cursor moves on.
      if (this.pos >= this.chars.length) {
        if (this.kind === "digits") return;
        this.chars.push(" ");
      }
      this.pos++;
    } else {
      // Leaving trailing blanks behind drops them.
      this.pos = Math.max(0, this.pos - 1);
      while (this.chars.length > this.pos + 1 && this.chars[this.chars.length - 1] === " ") this.chars.pop();
    }
  }
  type(c: string) {
    if (!this.chars) this.start("", true);
    if (this.kind === "digits" && !DIGITS.includes(c)) return;
    if (this.kind === "upper") c = c.toUpperCase();
    else if (this.kind === "text" && /[A-Za-z]/.test(c)) c = this.caps ? c.toUpperCase() : c.toLowerCase();
    if (this.pos >= this.max) return;
    while (this.chars!.length < this.pos) this.chars!.push(" ");
    this.chars![this.pos] = c;
    this.pos = Math.min(this.max - 1, this.pos + 1);
    if (this.chars!.length >= this.max) this.pos = Math.min(this.pos, this.max - 1);
  }
  erase() {
    if (!this.chars) return;
    if (this.pos < this.chars.length) this.chars.splice(this.pos, 1);
    else if (this.pos > 0) {
      this.pos--;
      this.chars.splice(this.pos, 1);
    }
  }
  length() {
    return this.value().length;
  }

  // One line: the characters, the one under the cursor inverse. Returns the width drawn.
  drawLine(ctx: Ctx, x: number, y: number, size: number, color: string = UI.cyan, minW = 0, align: "left" | "right" = "left") {
    const chars = this.chars ?? [];
    const shown = [...chars];
    if (this.pos >= shown.length) shown.push(" ");
    const widths = shown.map((c) => Math.max(c === " " ? size * 0.42 : measure(ctx, c, size), 1));
    const total = Math.max(minW, widths.reduce((a, b) => a + b, 0));
    let cx = align === "right" ? x - widths.reduce((a, b) => a + b, 0) : x;
    shown.forEach((c, i) => {
      const w = widths[i];
      if (i === this.pos) {
        rect(ctx, cx - 0.5, y - size * 0.62, Math.max(w, size * 0.55) + 1, size * 1.24, UI.cyan);
        text(ctx, c, cx, y, "#000", size, "left");
      } else text(ctx, c, cx, y, color, size, "left");
      cx += w;
    });
    return total;
  }

  // Wrapped text in a box of width w, with the cursor.
  drawWrapped(ctx: Ctx, x: number, y: number, w: number, lineH: number, size: number, color: string = UI.cyan) {
    const s = (this.chars ?? []).join("") + (this.pos >= (this.chars ?? []).length ? " " : "");
    const lines = wrapIndices(ctx, s, w, size);
    lines.forEach(([a, b], li) => {
      let cx = x;
      const yy = y + li * lineH;
      for (let i = a; i < b; i++) {
        const c = s[i];
        const cw = c === " " ? size * 0.3 : measure(ctx, c, size);
        if (i === this.pos) {
          rect(ctx, cx - 0.5, yy - size * 0.62, Math.max(cw, size * 0.55) + 1, size * 1.24, UI.cyan);
          text(ctx, c, cx, yy, "#000", size, "left");
        } else text(ctx, c, cx, yy, color, size, "left");
        cx += cw;
      }
    });
  }
}

// Word-wrapped lines as [start, end) indices into s.
export function wrapIndices(ctx: Ctx, s: string, w: number, size: number): [number, number][] {
  const out: [number, number][] = [];
  let start = 0;
  while (start < s.length) {
    let end = start;
    let lastBreak = -1;
    let width = 0;
    while (end < s.length) {
      const c = s[end];
      const cw = c === " " ? size * 0.3 : measure(ctx, c, size);
      if (width + cw > w && end > start) break;
      width += cw;
      if (c === " ") lastBreak = end;
      end++;
    }
    if (end < s.length && lastBreak > start) end = lastBreak + 1;
    out.push([start, end]);
    start = end;
  }
  if (!out.length) out.push([0, 0]);
  return out;
}

export function wrapPlain(ctx: Ctx, s: string, w: number, size: number): string[] {
  return wrapIndices(ctx, s, w, size).map(([a, b]) => s.slice(a, b).trimEnd());
}
