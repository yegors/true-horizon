// The softkey label row as the NXi draws it (y 741-767): twelve dark key faces, mixed-case white
// labels, a short green (on) or grey (off) annunciator bar under a toggle's label, the option value
// in cyan after the label, dimmed labels for disabled keys, and inverse video (white key, black
// label) for a selected key such as Alerts while alerts remain.
import { COL, Ctx, font } from "../gdu/draw";
import type { SoftkeyBar } from "../gdu/softkeys";

export const SK_Y = 741;
export const SK_H = 27;
export const SK_W = 1024 / 12;

export function drawSoftkeyRow(ctx: Ctx, bar: SoftkeyBar, now: number, dimAll?: (i: number) => boolean) {
  // Native figure p114: the key faces start at y 738 (a light top edge, a bevel fading down to
  // #282c2f by y 757, a faint light left edge); labels regular weight, caps y 746-757.
  ctx.fillStyle = "#2a2f32";
  ctx.fillRect(0, SK_Y - 3, 1024, 768 - SK_Y + 3);
  const level = bar.level;
  const blinkOn = Math.floor(now / 500) % 2 === 0;
  for (let i = 0; i < 12; i++) {
    const k = level[i];
    const x = Math.round(i * SK_W) + 1;
    const w = Math.round((i + 1) * SK_W) - x - 1;
    const disabled = !!k && ((k.disabled?.() ?? false) || (dimAll?.(i) ?? false));
    const selected = !!k && !disabled && (k.selected?.() ?? false);
    const flash = k && !disabled ? k.flash?.() : undefined;
    let face = "#2b2f32", fg = "#fff";
    if (flash) {
      if (blinkOn) {
        face = flash;
        fg = flash === COL.red ? "#fff" : "#000";
      } else if (selected) {
        face = "#dde5e7";
        fg = "#000";
      }
    } else if (selected) {
      face = "#dde5e7";
      fg = "#000";
    }
    if (disabled) fg = "#666b6e";
    const top = SK_Y - 3;
    const g = ctx.createLinearGradient(0, top, 0, 768);
    if (face === "#2b2f32") {
      g.addColorStop(0, "#777c7f");
      g.addColorStop(1 / 30, "#4b5053");
      g.addColorStop(3 / 30, "#3d4245");
      g.addColorStop(13 / 30, "#2b3033");
      g.addColorStop(19 / 30, "#282c2f");
      g.addColorStop(1, "#282c2f");
    } else {
      g.addColorStop(0, face);
      g.addColorStop(1, face);
    }
    ctx.beginPath();
    ctx.roundRect(x, top, w, 768 - top, [5, 5, 0, 0]);
    ctx.fillStyle = g;
    ctx.fill();
    if (face === "#2b2f32") {
      const e = ctx.createLinearGradient(0, top, 0, 768);
      e.addColorStop(0, "rgba(120,126,130,0.9)");
      e.addColorStop(0.7, "rgba(120,126,130,0)");
      ctx.fillStyle = e;
      ctx.fillRect(x, top + 4, 1, 768 - top - 4);
    }
    if (!k) continue;
    const value = k.value?.();
    font(ctx, 17, 400, true);
    ctx.textBaseline = "alphabetic";
    ctx.textAlign = "left";
    const cx = x + w / 2 + 1.5; // native figure: labels sit 1-3 px right of the key centre
    const baseY = SK_Y + 17;
    if (value !== undefined && value !== "") {
      // "Detail All": the name in white, the value in cyan, on one line.
      let lw = ctx.measureText(k.label + " ").width;
      let vw = ctx.measureText(value).width;
      let size = 17;
      if (lw + vw > w - 6) {
        size = 15;
        font(ctx, size, 400, true);
        lw = ctx.measureText(k.label + " ").width;
        vw = ctx.measureText(value).width;
      }
      const x0 = cx - (lw + vw) / 2;
      ctx.fillStyle = fg;
      ctx.fillText(k.label + " ", x0, baseY);
      ctx.fillStyle = disabled ? fg : selected ? "#006070" : COL.cyan;
      ctx.fillText(value, x0 + lw, baseY);
    } else {
      let size = 17;
      while (size > 13 && ctx.measureText(k.label).width > w - 6) {
        size--;
        font(ctx, size, 400, true);
      }
      ctx.fillStyle = fg;
      ctx.textAlign = "center";
      ctx.fillText(k.label, cx, baseY);
    }
    const on = k.on?.();
    if (on !== undefined) {
      ctx.fillStyle = disabled ? "#3c4043" : on ? "#35d04a" : "#707477";
      ctx.fillRect(cx - 16, 765, 32, 3);
    }
  }
  (ctx as any).fontStretch = "normal";
}
