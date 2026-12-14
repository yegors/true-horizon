// The softkey bar along the bottom of each display: twelve keys under twelve labels. A level is the
// set of twelve the display offers now; a key may open another level, toggle a setting (its
// indicator then shows green when on, grey when off), or show a value under its label.
import { COL, Ctx, SIZE, font, roundRect } from "./draw";

export interface Softkey {
  label: string;
  press?: () => void;
  // A toggle's state: true green, false grey; undefined has no indicator.
  on?: () => boolean | undefined;
  // A value shown under the label, e.g. the CDI source.
  value?: () => string | undefined;
  disabled?: () => boolean;
  // Drawn highlighted (white): the key is the one in use (e.g. a selected option among several).
  selected?: () => boolean;
  // Flashing (e.g. Alerts when a new alert is waiting): returns the colour to flash or undefined.
  flash?: () => string | undefined;
}
export type Level = (Softkey | null)[];

export const BAR_Y = 742;
export const BAR_H = 26;
export const KEY_W = 1024 / 12;

export class SoftkeyBar {
  stack: Level[] = [];
  root: Level = [];

  constructor(root: Level) {
    this.root = root;
  }
  get level(): Level {
    return this.stack.length ? this.stack[this.stack.length - 1] : this.root;
  }
  open(level: Level) {
    this.stack.push(level);
  }
  back() {
    this.stack.pop();
  }
  home() {
    this.stack = [];
  }
  replace(level: Level) {
    this.stack[this.stack.length ? this.stack.length - 1 : 0] = level;
    if (!this.stack.length) this.root = level;
  }
  press(i: number) {
    const k = this.level[i];
    if (!k || (k.disabled && k.disabled())) return;
    k.press?.();
  }

  draw(ctx: Ctx, now: number) {
    ctx.fillStyle = "#000";
    ctx.fillRect(0, BAR_Y - 2, 1024, 768 - BAR_Y + 2);
    const level = this.level;
    for (let i = 0; i < 12; i++) {
      const k = level[i];
      const x = i * KEY_W;
      if (!k) {
        roundRect(ctx, x + 2, BAR_Y, KEY_W - 4, BAR_H - 2, 2, "#141618");
        continue;
      }
      const disabled = k.disabled?.() ?? false;
      const selected = k.selected?.() ?? false;
      const flash = k.flash?.();
      const flashOn = flash && Math.floor(now / 500) % 2 === 0;
      const bg = flashOn ? flash! : selected ? "#d8dde2" : "#26292d";
      roundRect(ctx, x + 2, BAR_Y, KEY_W - 4, BAR_H - 2, 2, bg, "#3c4147", 1);
      const value = k.value?.();
      const fg = disabled ? "#6b7075" : flashOn || selected ? "#000" : COL.white;
      font(ctx, SIZE.small, 500);
      (ctx as any).fontStretch = "semi-condensed";
      ctx.fillStyle = fg;
      ctx.textAlign = "center";
      ctx.textBaseline = "middle";
      if (value !== undefined) {
        ctx.font = `500 13px Roboto`;
        ctx.fillText(k.label, x + KEY_W / 2, BAR_Y + 7);
        ctx.fillStyle = disabled ? "#6b7075" : selected ? "#004" : COL.cyan;
        ctx.fillText(value, x + KEY_W / 2, BAR_Y + 18);
      } else {
        ctx.fillText(k.label, x + KEY_W / 2, BAR_Y + 12);
      }
      const on = k.on?.();
      if (on !== undefined) {
        roundRect(ctx, x + KEY_W / 2 - 12, BAR_Y - 5, 24, 4, 1, on ? COL.green : "#5b6066");
      }
      (ctx as any).fontStretch = "normal";
    }
  }
}
