// The engine instruments' drawing: the round dials (Load, RPM, oil), the horizontal bars with their
// house-shaped pointers (single, or L above and R below), the vertical bars of the Engine page, and
// the amber X of an instrument whose data is invalid.
//
// Dials sweep 225 degrees, from -120 to +105 degrees clockwise from 12 o'clock (fitted to the
// guide's screenshots: every band edge falls within a degree).
import { Ctx, font, line, text } from "../gdu/draw";
import { GaugeDef, levelColor, levelOf } from "./engine";
import { P } from "./palette";

const DEG = Math.PI / 180;
const START = -120, SWEEP = 225;

export function frac(def: GaugeDef, v: number): number {
  return Math.max(0, Math.min(1, (v - def.min) / (def.max - def.min)));
}
// Canvas angle (radians, 0 = +x, clockwise) of a value on a dial.
function dialAngle(def: GaugeDef, v: number): number {
  return (START + SWEEP * frac(def, v) - 90) * DEG;
}
// Red values flash: the readout alternates with inverse video about once a second. [EST: the
// DA40 NG guide does not say; the NXi family flashes warnings]
export function flashOn(now: number): boolean {
  return Math.floor(now / 500) % 2 === 0;
}

export function amberX(ctx: Ctx, x0: number, y0: number, x1: number, y1: number, lw = 2) {
  line(ctx, x0, y0, x1, y1, P.yellow, lw);
  line(ctx, x0, y1, x1, y0, P.yellow, lw);
}

export interface DialSpec {
  cx: number;
  cy: number;
  rOut: number;
  width: number;
  label: string;
  labelY: number;
  labelSize: number;
  valueY: number;
  valueSize: number;
  minText: string;
  maxText: string;
  // Positions of the end numerals relative to the arc's ends.
  minAt: [number, number, CanvasTextAlign];
  maxAt: [number, number, CanvasTextAlign];
  endSize: number;
}

export function drawDial(ctx: Ctx, d: DialSpec, def: GaugeDef, value: number, valueText: string, valid: boolean, now: number) {
  const { cx, cy, rOut, width } = d;
  const rIn = rOut - width;
  const rMid = rOut - width / 2;
  ctx.save();
  ctx.lineCap = "butt";
  for (const b of def.bands) {
    ctx.beginPath();
    ctx.arc(cx, cy, rMid, dialAngle(def, b.from), dialAngle(def, b.to));
    ctx.strokeStyle = b.color;
    ctx.lineWidth = width;
    ctx.stroke();
  }
  // The outer edge, white, and the scale's ticks across the ring.
  ctx.beginPath();
  ctx.arc(cx, cy, rOut + 0.5, dialAngle(def, def.min), dialAngle(def, def.max));
  ctx.strokeStyle = "#f2f2f2";
  ctx.lineWidth = 1;
  ctx.stroke();
  for (let i = 1; i < 5; i++) {
    const a = (START + (SWEEP * i) / 5 - 90) * DEG;
    line(ctx, cx + Math.cos(a) * (rIn + 1), cy + Math.sin(a) * (rIn + 1), cx + Math.cos(a) * (rOut + 1), cy + Math.sin(a) * (rOut + 1), "#ffffff", 1.5);
  }
  for (const v of [def.min, def.max]) {
    const a = dialAngle(def, v);
    const ex = cx + Math.cos(a) * (rOut + 1), ey = cy + Math.sin(a) * (rOut + 1);
    line(ctx, cx + Math.cos(a) * (rIn - 1), cy + Math.sin(a) * (rIn - 1), ex, ey, "#ffffff", 1.5);
  }
  // End numerals.
  const a0 = dialAngle(def, def.min), a1 = dialAngle(def, def.max);
  const p0 = [cx + Math.cos(a0) * rOut, cy + Math.sin(a0) * rOut], p1 = [cx + Math.cos(a1) * rOut, cy + Math.sin(a1) * rOut];
  text(ctx, d.minText, p0[0] + d.minAt[0], p0[1] + d.minAt[1], P.white, d.endSize, d.minAt[2], 500);
  text(ctx, d.maxText, p1[0] + d.maxAt[0], p1[1] + d.maxAt[1], P.white, d.endSize, d.maxAt[2], 500);

  // The hub.
  const hubR = Math.max(7, rOut * 0.135);
  const hg = ctx.createRadialGradient(cx - hubR * 0.3, cy - hubR * 0.3, 1, cx, cy, hubR);
  hg.addColorStop(0, "#4d5154");
  hg.addColorStop(1, "#2b2e30");
  ctx.beginPath();
  ctx.arc(cx, cy, hubR, 0, 2 * Math.PI);
  ctx.fillStyle = hg;
  ctx.fill();

  const lvl = levelOf(def, value);
  const color = levelColor(lvl);
  if (valid) {
    // The needle: a shaft from the hub to a white kite that overlaps the ring.
    const a = dialAngle(def, Math.max(def.min, Math.min(def.max, value)));
    const ux = Math.cos(a), uy = Math.sin(a), nx = -uy, ny = ux;
    const kBack = rIn - rOut * 0.27, kMid = rIn - rOut * 0.13, kTip = rIn + width * 0.4, kw = rOut * 0.085;
    const pointer = lvl === "normal" ? "#ffffff" : color;
    line(ctx, cx + ux * hubR * 0.6, cy + uy * hubR * 0.6, cx + ux * (kBack + 1), cy + uy * (kBack + 1), pointer, Math.max(1.6, rOut * 0.03));
    ctx.beginPath();
    ctx.moveTo(cx + ux * kBack, cy + uy * kBack);
    ctx.lineTo(cx + ux * kMid + nx * kw, cy + uy * kMid + ny * kw);
    ctx.lineTo(cx + ux * kTip, cy + uy * kTip);
    ctx.lineTo(cx + ux * kMid - nx * kw, cy + uy * kMid - ny * kw);
    ctx.closePath();
    ctx.fillStyle = pointer;
    ctx.fill();
    // Shade one half of the kite for its bevel.
    ctx.beginPath();
    ctx.moveTo(cx + ux * kBack, cy + uy * kBack);
    ctx.lineTo(cx + ux * kMid - nx * kw, cy + uy * kMid - ny * kw);
    ctx.lineTo(cx + ux * kTip, cy + uy * kTip);
    ctx.closePath();
    ctx.fillStyle = "rgba(0,0,0,0.18)";
    ctx.fill();
  }
  // Label and value. In an amber band both turn amber; in the red band red, and the value flashes.
  const labelColor = valid ? levelColor(lvl) : P.white;
  text(ctx, d.label, cx, d.labelY, labelColor, d.labelSize, "center", 400); // native p105: regular weight (500 put 25-40% more ink)
  if (valid) readout(ctx, valueText, cx, d.valueY, d.valueSize, lvl, now, "center");
  ctx.restore();
  if (!valid) amberX(ctx, cx - rOut - 4, cy - rOut - 4, cx + rOut + 6, d.valueY + d.valueSize * 0.5, 2);
}

// A digital value in its level's colour; a red value flashes in inverse video.
export function readout(ctx: Ctx, s: string, x: number, y: number, size: number, lvl: "normal" | "caution" | "warning", now: number, align: CanvasTextAlign = "right", normal: string = P.white) {
  if (lvl === "warning" && flashOn(now)) {
    font(ctx, size, 500);
    const w = ctx.measureText(s).width;
    const x0 = align === "center" ? x - w / 2 : align === "right" ? x - w : x;
    ctx.fillStyle = P.red;
    ctx.fillRect(x0 - 3, y - size * 0.52, w + 6, size * 1.04);
    text(ctx, s, x, y, P.white, size, align, 500);
    return;
  }
  text(ctx, s, x, y, levelColor(lvl, normal), size, align, 500);
}

// ---- Horizontal bars ----------------------------------------------------------------------------
export interface HBarSpec {
  x: number; // left end of the coloured band
  w: number;
  y: number; // top of the band
  h: number;
  capUp: number; // how far the end marks rise above the band
  capDown: number;
}

export function drawHBarScale(ctx: Ctx, b: HBarSpec, def: GaugeDef) {
  const to = def.coloredTo ?? def.max;
  for (const band of def.bands) {
    const x0 = b.x + frac(def, band.from) * b.w, x1 = b.x + frac(def, Math.min(band.to, to)) * b.w;
    ctx.fillStyle = band.color;
    ctx.fillRect(x0, b.y, x1 - x0, b.h);
  }
  // The white base line and the end marks.
  ctx.fillStyle = "#ffffff";
  ctx.fillRect(b.x - 1, b.y + b.h, b.w + 2, 1);
  ctx.fillRect(b.x - 1, b.y - b.capUp, 1, b.h + b.capUp + b.capDown + 1);
  ctx.fillRect(b.x + b.w, b.y - b.capUp, 1, b.h + b.capUp + b.capDown + 1);
}

// A "house" pointer pointing down at the band from above (or up from below), white or in its
// level's colour, with a letter (L, R) when it is one of two.
export function barPointer(ctx: Ctx, x: number, tipY: number, dir: "down" | "up", w: number, bodyH: number, tipH: number, color: string, letter?: string) {
  const s = dir === "down" ? -1 : 1; // body is above (down-pointing) or below
  const yTip = tipY, yShoulder = tipY + s * tipH, yTop = tipY + s * (tipH + bodyH);
  ctx.beginPath();
  ctx.moveTo(x, yTip);
  ctx.lineTo(x + w / 2, yShoulder);
  ctx.lineTo(x + w / 2, yTop);
  ctx.lineTo(x - w / 2, yTop);
  ctx.lineTo(x - w / 2, yShoulder);
  ctx.closePath();
  ctx.fillStyle = color;
  ctx.fill();
  if (letter) {
    text(ctx, letter, x, (yShoulder + yTop) / 2 + 0.5, "#000000", Math.round(bodyH * 0.95), "center", 700);
  } else {
    // The bevel: the left half a little darker, the right edge lit.
    ctx.beginPath();
    ctx.moveTo(x, yTip);
    ctx.lineTo(x - w / 2, yShoulder);
    ctx.lineTo(x - w / 2, yTop);
    ctx.lineTo(x - w * 0.15, yTop);
    ctx.lineTo(x - w * 0.15, yShoulder);
    ctx.closePath();
    ctx.fillStyle = "rgba(0,0,0,0.22)";
    ctx.fill();
  }
}

export function pointerColor(def: GaugeDef, v: number): string {
  return levelColor(levelOf(def, v));
}

// ---- Vertical bars (Engine page: coolant, gearbox) ---------------------------------------------
export interface VBarSpec {
  x: number;
  y: number; // top
  w: number;
  h: number;
}
export function drawVBar(ctx: Ctx, b: VBarSpec, def: GaugeDef, value: number, valid: boolean) {
  for (const band of def.bands) {
    const y0 = b.y + b.h - frac(def, band.to) * b.h, y1 = b.y + b.h - frac(def, band.from) * b.h;
    ctx.fillStyle = band.color;
    ctx.fillRect(b.x, y0, b.w, y1 - y0);
  }
  // White frame lines either side and the end marks.
  ctx.fillStyle = "#ffffff";
  ctx.fillRect(b.x - 2, b.y - 1, 1, b.h + 2);
  ctx.fillRect(b.x + b.w + 1, b.y - 1, 1, b.h + 2);
  ctx.fillRect(b.x - 4, b.y - 1, b.w + 8, 1);
  ctx.fillRect(b.x - 4, b.y + b.h, b.w + 8, 1);
  if (valid) {
    // A white triangle on the left pointing right at the value.
    const vy = b.y + b.h - frac(def, value) * b.h;
    const c = pointerColor(def, value);
    ctx.beginPath();
    ctx.moveTo(b.x + 3, vy);
    ctx.lineTo(b.x - 20, vy - 7);
    ctx.lineTo(b.x - 20, vy + 7);
    ctx.closePath();
    ctx.fillStyle = c;
    ctx.fill();
    ctx.beginPath();
    ctx.moveTo(b.x + 3, vy);
    ctx.lineTo(b.x - 20, vy + 7);
    ctx.lineTo(b.x - 20, vy + 1);
    ctx.closePath();
    ctx.fillStyle = "rgba(0,0,0,0.2)";
    ctx.fill();
  }
}
