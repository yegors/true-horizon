// The PFD's pop-up windows in the lower right (Nearest airports, Timer/References, Flight plan,
// Alerts, Direct-to and the procedure windows). Each is a small object the PFD draws and hands its
// FMS-knob events to.
import type { Ctx } from "../gdu/draw";
import type { GduEvent } from "../gdu/events";
import { COL, font, line } from "../gdu/draw";

export interface PfdWindow {
  id: string;
  draw(ctx: Ctx, now: number): void;
  // True when the window used the event (the FMS knobs, ENT, CLR, MENU).
  handle(ev: GduEvent): boolean;
  // Optional: the window has a cursor on (the FMS knob pushed); used for the knob routing.
  cursor?: boolean;
  // Optional: called when the window closes (CLR, its softkey, another window replacing it).
  close?(): void;
}

// The window's frame on the PFD: the lower-right slot, above the bottom bar (x 720-1022, y 490-712).
export const PFD_WIN = { x: 720, y: 490, w: 302, h: 222 };
// The content area below the title band.
export const PFD_WIN_BODY = { x: 724, y: 512, w: 294, h: 196 };

// Draws the standard window frame: a dark rounded panel with a light border and the cyan title
// centred on a slightly lighter band. Returns the body rectangle.
export function drawPfdWindowFrame(ctx: Ctx, title: string, r = PFD_WIN) {
  // Native figures p114/p120: the panel #2f302b fading to #262a2d at the bottom, a light grey
  // border, no title band: the title over a 1 px white rule at y 513.
  ctx.beginPath();
  ctx.roundRect(r.x + 1, r.y + 1, r.w - 2, r.h - 2, 7);
  const g = ctx.createLinearGradient(0, r.y, 0, r.y + r.h);
  g.addColorStop(0, "#2f302b");
  g.addColorStop(0.5, "#2b2f2e");
  g.addColorStop(1, "#262a2d");
  ctx.fillStyle = g;
  ctx.fill();
  ctx.strokeStyle = "#a4aaac";
  ctx.lineWidth = 2;
  ctx.stroke();
  line(ctx, r.x + 2, r.y + 23.5, r.x + r.w - 2, r.y + 23.5, "#ffffff", 1);
  font(ctx, 16, 500);
  ctx.fillStyle = COL.cyan;
  ctx.textAlign = "center";
  ctx.textBaseline = "alphabetic";
  ctx.fillText(title, r.x + r.w / 2, r.y + 18);
  return { x: r.x + 4, y: r.y + 24, w: r.w - 8, h: r.h - 28 };
}
