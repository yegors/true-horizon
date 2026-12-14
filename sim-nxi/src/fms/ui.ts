// Drawing and small dialogs shared by the FMS pages and windows: number formats, the OK/CANCEL
// confirmation window, the pop-up selection list, and the message window.
import { Ctx, SIZE, measure, rect, roundRect, text, line } from "../gdu/draw";
import type { GduEvent } from "../gdu/events";
import { UI, box, scrollFirst, scrollbar } from "../pages/ui";

export { UI, box };

export function fmtCrs(deg: number | null | undefined): string {
  if (deg === null || deg === undefined || !isFinite(deg)) return "___°";
  const v = Math.round(((deg % 360) + 360) % 360) || 360;
  return `${String(v).padStart(3, "0")}°`;
}
export function fmtNm(nm: number | null | undefined): [string, string] {
  if (nm === null || nm === undefined || !isFinite(nm)) return ["____", "NM"];
  if (nm < 100) return [nm.toFixed(1), "NM"];
  return [String(Math.round(nm)), "NM"];
}
export function fmtFt(ft: number | null | undefined): [string, string] {
  if (ft === null || ft === undefined || !isFinite(ft)) return ["_____", "FT"];
  return [String(Math.round(ft)), "FT"];
}
export function fmtEte(s: number | null | undefined): string {
  if (s === null || s === undefined || !isFinite(s) || s < 0) return "__:__";
  const m = Math.floor(s / 60);
  if (m >= 60) return `${Math.floor(m / 60)}+${String(m % 60).padStart(2, "0")}`;
  return `${m}:${String(Math.floor(s % 60)).padStart(2, "0")}`;
}
// A value with its small unit, right-aligned at x.
export function vu(ctx: Ctx, v: string, u: string, x: number, y: number, color: string, size: number = SIZE.label, hl = false) {
  const us = Math.round(size * 0.72);
  const vw = measure(ctx, v, size), uw = u ? measure(ctx, u, us) : 0;
  const x0 = x - vw - uw;
  if (hl) rect(ctx, x0 - 2, y - size * 0.62, vw + uw + 4, size * 1.24, UI.cyan);
  text(ctx, v, x0, y, hl ? "#000" : color, size, "left");
  if (u) text(ctx, u, x0 + vw, y + size * 0.12, hl ? "#000" : color, us, "left");
  return vw + uw;
}
// Approach names set "GPS" / "RNP" after RNAV in small letters, as the unit does ("RNAVɢᴘs 17 LPV").
const RICH = /RNAV(GPS|RNP)/;
function richMeasure(ctx: Ctx, s: string, size: number) {
  const m = RICH.exec(s);
  if (!m) return measure(ctx, s, size);
  const small = Math.round(size * 0.7);
  return measure(ctx, s.slice(0, m.index + 4), size) + measure(ctx, m[1], small) + measure(ctx, s.slice(m.index + m[0].length), size);
}
export function richText(ctx: Ctx, s: string, x: number, y: number, color: string, size: number = SIZE.label, align: CanvasTextAlign = "left") {
  const m = RICH.exec(s);
  if (!m) {
    text(ctx, s, x, y, color, size, align);
    return measure(ctx, s, size);
  }
  const w = richMeasure(ctx, s, size);
  let cx = align === "left" ? x : align === "right" ? x - w : x - w / 2;
  const small = Math.round(size * 0.7);
  const a = s.slice(0, m.index + 4), c = s.slice(m.index + m[0].length);
  text(ctx, a, cx, y, color, size, "left");
  cx += measure(ctx, a, size);
  text(ctx, m[1], cx, y + size * 0.1, color, small, "left");
  cx += measure(ctx, m[1], small);
  text(ctx, c, cx, y, color, size, "left");
  return w;
}
// Text with the cyan cursor behind it.
export function hlText(ctx: Ctx, s: string, x: number, y: number, color: string, hl: boolean, size: number = SIZE.label, align: CanvasTextAlign = "left", minW = 0) {
  const w = Math.max(minW, richMeasure(ctx, s, size));
  if (hl) {
    const x0 = align === "left" ? x - 2 : align === "right" ? x - w - 2 : x - w / 2 - 2;
    rect(ctx, x0, y - size * 0.62, w + 4, size * 1.24, UI.cyan);
  }
  richText(ctx, s, x, y, hl ? "#000" : color, size, align);
  return w;
}
// A rounded button ("Activate?", "Load?").
export function btn(ctx: Ctx, label: string, x: number, y: number, hl: boolean, enabled = true, size: number = SIZE.label, align: "left" | "right" | "center" = "left") {
  const w = measure(ctx, label, size) + 14;
  const x0 = align === "left" ? x : align === "right" ? x - w : x - w / 2;
  roundRect(ctx, x0, y - 11, w, 22, 9, hl ? UI.cyan : undefined, enabled ? UI.freqEdge : UI.dim, 1);
  text(ctx, label, x0 + w / 2, y + 1, hl ? "#000" : enabled ? UI.value : UI.dim, size, "center");
  return w;
}

// A modal-ish dialog: a message and two or three buttons, the first highlighted. ENT picks, CLR
// cancels, the knobs move between the buttons.
export class Confirm {
  index = 0;
  constructor(public message: string, public buttons: string[], public onPick: (label: string) => void, public onCancel: () => void = () => {}) {}
  handle(ev: GduEvent): boolean {
    if (ev.kind === "knob" && (ev.knob === "FMS_INNER" || ev.knob === "FMS_OUTER")) {
      this.index = Math.max(0, Math.min(this.buttons.length - 1, this.index + Math.sign(ev.delta)));
      return true;
    }
    if (ev.kind === "key" && ev.key === "ENT") {
      this.onPick(this.buttons[this.index]);
      return true;
    }
    if (ev.kind === "key" && (ev.key === "CLR" || ev.key === "FMS_PUSH")) {
      this.onCancel();
      return true;
    }
    return ev.kind === "knob" || (ev.kind === "key" && ev.key === "MENU");
  }
  draw(ctx: Ctx, cx: number, cy: number, w = 330) {
    const lines = wrap(ctx, this.message, w - 24, SIZE.label);
    const h = 30 + lines.length * 22 + 40;
    const x = cx - w / 2, y = cy - h / 2;
    roundRect(ctx, x, y, w, h, 6, "#1d2124", "#b8bec2", 2);
    lines.forEach((l, i) => text(ctx, l, cx, y + 24 + i * 22, UI.value, SIZE.label, "center"));
    const by = y + h - 24;
    const n = this.buttons.length;
    this.buttons.forEach((b, i) => btn(ctx, b, x + (w * (i + 1)) / (n + 1), by, i === this.index, true, SIZE.label, "center"));
  }
}

// A message window with a single OK (dismissed with ENT or CLR).
export function notice(message: string, done: () => void) {
  return new Confirm(message, ["OK"], done, done);
}

export function wrap(ctx: Ctx, s: string, width: number, size: number): string[] {
  const out: string[] = [];
  for (const para of s.split("\n")) {
    let cur = "";
    for (const w of para.split(" ")) {
      const t = cur ? cur + " " + w : w;
      if (measure(ctx, t, size) > width && cur) {
        out.push(cur);
        cur = w;
      } else cur = t;
    }
    out.push(cur);
  }
  return out;
}

// A pop-up list over a field (procedures, runways, transitions): the small or large knob moves, ENT
// picks, CLR closes.
export class PopList<T> {
  index = 0;
  first = 0;
  // Items shown greyed and skipped by the cursor (an airway's entry fix in its exit list).
  disabled: ((t: T) => boolean) | null = null;
  constructor(public items: T[], public label: (t: T) => string, public onPick: (t: T, i: number) => void, public onClose: () => void, start = 0) {
    this.index = Math.max(0, Math.min(items.length - 1, start));
  }
  handle(ev: GduEvent): boolean {
    if (ev.kind === "knob" && (ev.knob === "FMS_INNER" || ev.knob === "FMS_OUTER")) {
      const d = Math.sign(ev.delta);
      let i = Math.max(0, Math.min(this.items.length - 1, this.index + d));
      if (this.disabled?.(this.items[i])) {
        const j = i + d;
        if (j >= 0 && j < this.items.length) i = j;
        else i = this.index;
      }
      this.index = i;
      return true;
    }
    if (ev.kind === "key" && ev.key === "ENT") {
      const t = this.items[this.index];
      if (t !== undefined) this.onPick(t, this.index);
      return true;
    }
    if (ev.kind === "key" && (ev.key === "CLR" || ev.key === "FMS_PUSH")) {
      this.onClose();
      return true;
    }
    return ev.kind === "knob";
  }
  draw(ctx: Ctx, x: number, y: number, w: number, rows = 10, size: number = SIZE.label) {
    const n = Math.min(rows, this.items.length);
    const rh = size + 5;
    const h = Math.max(1, n) * rh + 8;
    roundRect(ctx, x, y, w, h, 4, "#0d1012", "#dfe4e6", 1.5);
    this.first = scrollFirst(this.index, this.items.length, rows, this.first);
    if (!this.items.length) text(ctx, "None", x + 10, y + 4 + rh / 2, UI.dim, size);
    this.items.slice(this.first, this.first + rows).forEach((t, k) => {
      const i = this.first + k;
      const yy = y + 4 + k * rh + rh / 2;
      if (i === this.index) rect(ctx, x + 3, yy - rh / 2 + 1, w - 12, rh - 1, UI.cyan);
      richText(ctx, this.label(t), x + 8, yy, i === this.index ? "#000" : this.disabled?.(t) ? UI.dim : UI.value, size);
    });
    scrollbar(ctx, x + w - 7, y + 4, n * rh, this.items.length, rows, this.first);
  }
}

// The "Press the "FPL" key to view the previous page" footer.
export function footer(ctx: Ctx, s: string, cx: number, y: number) {
  // PG Fig 5-48: 17 px regular (the FPL page's footer spans x 632-981).
  text(ctx, s, cx, y - 2, UI.value, 17, "center", 400);
}
export function hsep(ctx: Ctx, x: number, y: number, w: number) {
  line(ctx, x, y, x + w, y, "#56606a", 1);
}
