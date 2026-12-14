// A page menu (MENU key): a titled list of options; the FMS knobs move the cursor, ENT chooses, CLR or
// MENU closes. Greyed options are shown but cannot be chosen.
import { COL, Ctx, SIZE, line, rect, roundRect, text } from "./draw";
import type { GduEvent } from "./events";

export interface MenuItem {
  label: string;
  enabled?: boolean;
  action?: () => void;
  separator?: boolean;
}

export class Menu {
  index = 0;
  closed = false;
  constructor(public title: string, public items: MenuItem[], public x = 590, public y = 140, public w = 420) {
    this.index = items.findIndex((i) => !i.separator && i.enabled !== false);
    if (this.index < 0) this.index = 0;
  }
  handle(ev: GduEvent): boolean {
    if (ev.kind === "knob" && (ev.knob === "FMS_INNER" || ev.knob === "FMS_OUTER")) {
      // The cursor skips separators and greyed (unavailable) options; at the end of the list it stays.
      const n = this.items.length;
      const d = Math.sign(ev.delta);
      for (let i = this.index + d; i >= 0 && i < n; i += d) {
        if (!this.items[i].separator && this.items[i].enabled !== false) {
          this.index = i;
          break;
        }
      }
      return true;
    }
    if (ev.kind === "key" && ev.key === "ENT") {
      const it = this.items[this.index];
      if (it && it.enabled !== false && !it.separator) {
        this.closed = true;
        it.action?.();
      }
      return true;
    }
    return false;
  }
}

export function drawMenu(ctx: Ctx, m: Menu, now: number) {
  const rowH = 24;
  const h = 40 + m.items.length * rowH + 26;
  const y = m.y;
  roundRect(ctx, m.x, y, m.w, h, 6, "rgba(18,22,28,0.97)", "#8f9aa6", 2);
  text(ctx, m.title, m.x + m.w / 2, y + 16, "#fff", SIZE.label, "center", 500);
  line(ctx, m.x + 8, y + 30, m.x + m.w - 8, y + 30, "#56606a", 1);
  m.items.forEach((it, i) => {
    const iy = y + 38 + i * rowH;
    if (it.separator) {
      line(ctx, m.x + 12, iy + rowH / 2, m.x + m.w - 12, iy + rowH / 2, "#56606a", 1);
      return;
    }
    const enabled = it.enabled !== false;
    const sel = i === m.index;
    if (sel && Math.floor(now / 500) % 2 === 0 || sel) rect(ctx, m.x + 8, iy, m.w - 16, rowH - 2, COL.cyan);
    text(ctx, it.label, m.x + 18, iy + rowH / 2, sel ? "#000" : enabled ? "#fff" : "#6b7075", SIZE.label, "left", 500);
  });
  text(ctx, "Press the FMS CRSR knob to return to base page", m.x + m.w / 2, y + h - 13, "#fff", SIZE.tiny, "center", 400);
}
