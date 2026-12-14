// Pieces the PFD's windows share: option fields with their arrowheads, the cursor highlight, and
// the Page Menu drawn inside the lower-right slot.
import { COL, Ctx, fillDashed, font, line, poly } from "../../gdu/draw";
import type { GduEvent } from "../../gdu/events";
import { PFD_WIN } from "../../pfd/windows";

export function txt(ctx: Ctx, s: string, x: number, cy: number, color: string, size = 19, align: CanvasTextAlign = "left", weight = 500) {
  font(ctx, size, weight);
  ctx.fillStyle = color;
  ctx.textAlign = align;
  ctx.textBaseline = "alphabetic";
  fillDashed(ctx, s, x, cy + size * 0.356);
  return ctx.measureText(s).width;
}
export function width(ctx: Ctx, s: string, size = 19, weight = 500) {
  font(ctx, size, weight);
  return ctx.measureText(s).width;
}

// A value with its unit in small caps, right-aligned at x. With `cursor`, drawn black on cyan.
export function valueField(ctx: Ctx, value: string, unit: string, right: number, cy: number, color: string, cursor: boolean, size = 21) {
  const wv = width(ctx, value, size), wu = unit ? width(ctx, unit, size * 0.72) : 0;
  const x0 = right - wv - wu;
  if (cursor) {
    ctx.fillStyle = COL.cyan;
    ctx.fillRect(x0 - 3, cy - 11, wv + wu + 6, 22);
  }
  txt(ctx, value, x0, cy, cursor ? "#000" : color, size);
  if (unit) txt(ctx, unit, x0 + wv, cy + 2, cursor ? "#000" : color, size * 0.72);
}

// An option field "◂On▸": the text between two small arrowheads; the arrowheads show the small
// knob changes it. With `cursor`, the text is black on cyan.
// `sides` limits the arrowheads to the directions the value can still go (the list's ends);
// `arrowColor` colours them apart from the text (the References window: cyan text, green arrows).
export function optionField(ctx: Ctx, value: string, cx: number, cy: number, color: string, cursor: boolean, size = 19, sides: "both" | "left" | "right" = "both", arrowColor?: string) {
  const w = width(ctx, value, size);
  const x0 = cx - w / 2;
  if (cursor) {
    ctx.fillStyle = COL.cyan;
    ctx.fillRect(x0 - 3, cy - 11, w + 6, 22);
  }
  txt(ctx, value, x0, cy, cursor ? "#000" : color, size);
  const ac = cursor ? COL.cyan : arrowColor ?? color;
  // PG p65 (References window): both arrows are always drawn; the one with no option that way is
  // dark grey.
  const dim = "#4b5053";
  poly(ctx, [x0 - 6, cy - 6, x0 - 6, cy + 6, x0 - 12, cy], sides !== "right" ? ac : dim);
  poly(ctx, [x0 + w + 6, cy - 6, x0 + w + 6, cy + 6, x0 + w + 12, cy], sides !== "left" ? ac : dim);
}

// The scroll bar at the right edge of a list longer than its window.
export function scrollBar(ctx: Ctx, x: number, y: number, h: number, first: number, shown: number, total: number) {
  if (total <= shown) return;
  ctx.fillStyle = "#4a5052";
  ctx.fillRect(x, y, 4, h);
  const th = Math.max(12, (h * shown) / total);
  const ty = y + ((h - th) * first) / Math.max(1, total - shown);
  ctx.fillStyle = "#c8ccce";
  ctx.fillRect(x, ty, 4, th);
}

// The Page Menu as the PFD shows it over a window: "Page Menu", an "Options" group and the list;
// the selected option black on cyan. The FMS knob moves, ENT chooses, MENU/CLR/FMS push close.
export class PageMenu {
  index = 0;
  constructor(public items: { label: string; action?: () => void; enabled?: boolean }[]) {
    this.index = Math.max(0, items.findIndex((i) => i.enabled !== false));
  }
  // Returns "close" when the menu should go away, true when it used the event.
  handle(ev: GduEvent): boolean | "close" {
    if (ev.kind === "knob" && (ev.knob === "FMS_INNER" || ev.knob === "FMS_OUTER")) {
      if (this.items.length) this.index = Math.max(0, Math.min(this.items.length - 1, this.index + Math.sign(ev.delta)));
      return true;
    }
    if (ev.kind === "key") {
      if (ev.key === "ENT") {
        const it = this.items[this.index];
        if (it && it.enabled !== false) it.action?.();
        return "close";
      }
      if (ev.key === "CLR" || ev.key === "MENU" || ev.key === "FMS_PUSH") return "close";
    }
    return false;
  }
  draw(ctx: Ctx) {
    const r = PFD_WIN;
    ctx.beginPath();
    ctx.roundRect(r.x + 1, r.y + 1, r.w - 2, r.h - 2, 7);
    ctx.fillStyle = "#2b3032";
    ctx.fill();
    ctx.strokeStyle = "#d0d4d6";
    ctx.lineWidth = 3;
    ctx.stroke();
    txt(ctx, "Page Menu", r.x + r.w / 2, r.y + 26, "#e8e8e8", 19, "center");
    const gx = r.x + 16, gy = r.y + 50, gw = r.w - 32;
    const gh = Math.max(40, 14 + this.items.length * 30);
    ctx.beginPath();
    ctx.roundRect(gx, gy, gw, gh, 6);
    ctx.strokeStyle = "#9aa0a4";
    ctx.lineWidth = 1.5;
    ctx.stroke();
    ctx.fillStyle = "#2b3032";
    ctx.fillRect(gx + 10, gy - 9, width(ctx, "Options", 17) + 8, 16);
    txt(ctx, "Options", gx + 14, gy, "#fff", 17);
    if (!this.items.length) txt(ctx, "No Options", gx + 10, gy + 22, "#fff", 19);
    this.items.forEach((it, i) => {
      const y = gy + 22 + i * 30;
      const sel = i === this.index;
      if (sel) {
        ctx.fillStyle = COL.cyan;
        ctx.fillRect(gx + 6, y - 13, gw - 12, 26);
      }
      txt(ctx, it.label, gx + 10, y, sel ? "#000" : it.enabled === false ? "#777" : "#fff", 20);
    });
    line(ctx, 0, 0, 0, 0, "#000");
  }
}
