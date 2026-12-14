// A selection field that opens a list window (procedures, runways, transitions, charts): the small
// knob opens the list, either knob moves in it, ENT chooses, CLR closes it unchanged.
import type { Field } from "./fields";
import { Ctx, SIZE, measure, rect, roundRect, text } from "../gdu/draw";
import { UI, scrollFirst, scrollbar } from "./ui";

export class Dropdown {
  open = false;
  index = 0;
  first = 0;
  constructor(public options: () => string[], public get: () => number, public set: (i: number) => void) {}
  field(id: string, enabled?: () => boolean, onEnt?: () => void): Field {
    return {
      id,
      enabled,
      editing: () => this.open,
      cancel: () => (this.open = false),
      inner: (d) => {
        if (!this.options().length) return true;
        if (!this.open) {
          this.open = true;
          this.index = Math.max(0, this.get());
          return true;
        }
        this.index = Math.max(0, Math.min(this.options().length - 1, this.index + Math.sign(d)));
        return true;
      },
      outer: (d) => {
        if (!this.open) return false;
        this.index = Math.max(0, Math.min(this.options().length - 1, this.index + Math.sign(d)));
        return true;
      },
      ent: () => {
        if (this.open) {
          this.open = false;
          this.set(this.index);
        }
        onEnt?.();
        return false;
      },
      clr: () => {
        if (this.open) {
          this.open = false;
          return true;
        }
        return false;
      },
    };
  }
  // The list window below (or over) the field.
  draw(ctx: Ctx, x: number, y: number, w: number, rows = 10, size: number = SIZE.label) {
    if (!this.open) return;
    const opts = this.options();
    const n = Math.min(rows, opts.length);
    const rh = size + 5;
    const h = n * rh + 8;
    if (y + h > 734) y = 734 - h;
    roundRect(ctx, x, y, w, h, 4, "#1a1d20", UI.border, 1.5);
    this.first = scrollFirst(this.index, opts.length, n, this.first);
    for (let k = 0; k < n; k++) {
      const i = this.first + k;
      const yy = y + 4 + k * rh + rh / 2;
      const sel = i === this.index;
      const s = opts[i];
      if (sel) rect(ctx, x + 4, yy - rh / 2 + 1, Math.min(w - 14, measure(ctx, s, size) + 8), rh - 2, UI.cyan);
      text(ctx, s, x + 8, yy, sel ? "#000" : UI.value, size, "left");
    }
    scrollbar(ctx, x + w - 7, y + 4, n * rh, opts.length, n, this.first);
  }
}
