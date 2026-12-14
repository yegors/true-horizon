// The airspeed tape, the altimeter tape, the vertical speed indicator, the vertical deviation scale
// (glideslope, glidepath, VNV) with the marker beacon lamp, and the minimums readout.
import { COL, Ctx, FONT, font, line, poly, rect, roundRect } from "../gdu/draw";

// Translucent dark panel of the tapes over the sky or the ground.
export const TAPE_BG = "rgba(6,12,34,0.34)";
// Without SVT the tapes have their own sky and ground: a deeper blue above the horizon and a greyed
// brown below, each a gradient, split along the horizon line (native figure p114: tape #0b4898 at the
// top to #025ead at the horizon over a #1860ac-#3e6db5 sky; #4f3e28 to #45392b over #654224 ground).
// The PFD sets this before drawing the tapes; null (SVT, or the attitude failed) uses TAPE_BG.
export const tapeHorizon: { v: { cx: number; cy: number; hy: number; roll: number; svt?: boolean } | null } = { v: null };
function fillTape(ctx: Ctx, fail: string | null) {
  const h = tapeHorizon.v;
  if (fail || !h) {
    ctx.fillStyle = fail ?? TAPE_BG;
    ctx.fill();
    return;
  }
  ctx.save();
  ctx.clip();
  ctx.translate(h.cx, h.cy);
  ctx.rotate((-h.roll * Math.PI) / 180);
  const sky = ctx.createLinearGradient(0, h.hy - 170, 0, h.hy);
  sky.addColorStop(0, "#0a4898");
  sky.addColorStop(1, "#025ead");
  ctx.fillStyle = sky;
  ctx.fillRect(-1600, h.hy - 2000, 3200, 2000);
  // With SVT (native figure p90) the same blue above the zero-pitch line, and below it a light
  // translucent grey through which the terrain shows.
  const gnd = ctx.createLinearGradient(0, h.hy, 0, h.hy + 170);
  gnd.addColorStop(0, h.svt ? "rgba(42,44,44,0.35)" : "#4f3e28");
  gnd.addColorStop(1, h.svt ? "rgba(42,44,44,0.35)" : "#45392b");
  ctx.fillStyle = gnd;
  ctx.fillRect(-1600, h.hy, 3200, 2000);
  ctx.restore();
}
const POINTER_BG = "#2a2e31"; // native figure p114: #262a2d-#343837

// Centred-on-cap-height text: Roboto's cap height is 0.711 em.
export function capText(ctx: Ctx, s: string, x: number, cy: number, color: string, size: number, align: CanvasTextAlign = "left", weight = 500) {
  font(ctx, size, weight);
  ctx.fillStyle = color;
  ctx.textAlign = align;
  ctx.textBaseline = "alphabetic";
  ctx.fillText(s, x, cy + size * 0.356);
}
// Value followed by its unit in small caps, aligned on a common baseline.
export function valueUnit(ctx: Ctx, parts: [string, string, number][], x: number, baseline: number, align: "left" | "right" | "center" = "left", weight = 500) {
  let w = 0;
  for (const [s, , size] of parts) {
    font(ctx, size, weight);
    w += ctx.measureText(s).width;
  }
  let at = align === "left" ? x : align === "right" ? x - w : x - w / 2;
  for (const [s, color, size] of parts) {
    font(ctx, size, weight);
    ctx.fillStyle = color;
    ctx.textAlign = "left";
    ctx.textBaseline = "alphabetic";
    ctx.fillText(s, at, baseline);
    at += ctx.measureText(s).width;
  }
  return w;
}

// A red (or amber) X across a failed field over a dark red-brown fill.
export function failX(ctx: Ctx, x: number, y: number, w: number, h: number, color: string = COL.red, fill = "rgba(80,30,20,0.85)") {
  if (fill) rect(ctx, x, y, w, h, fill);
  line(ctx, x + 2, y + 2, x + w - 2, y + h - 2, color, 2);
  line(ctx, x + w - 2, y + 2, x + 2, y + h - 2, color, 2);
}

// The continuous position of a digit position (10^p) of an odometer reading `v`: the digit rolls
// only while every lower digit is at its last step.
function odometer(v: number, p: number, lowStep: number): number {
  const unit = Math.pow(10, p);
  const q = Math.floor(v / unit);
  const r = v - q * unit;
  const frac = Math.max(0, Math.min(1, (r - (unit - lowStep)) / lowStep));
  return q + frac;
}

// ---- Airspeed ----------------------------------------------------------------------------------
export const ASI = { x: 155, w: 86, top: 116, bottom: 452, center: 285, pxPerKt: 5.68, strip: 229 };

export interface AirspeedView {
  valid: boolean;
  ias: number;
  tas: number;
  tasValid: boolean;
  trend: number; // kt in 6 s
  vs0: number; // bottom of the white band
  vs1: number; // bottom of the green band
  vfe: number; // top of the white band
  vno: number; // start of the yellow band
  vne: number; // red line: barber pole above
  bugs: { letter: string; kt: number }[];
  selected?: number | null; // FLC reference: cyan bug and box above the tape
  overspeed: boolean;
  showTas: boolean;
}

export function drawAirspeed(ctx: Ctx, v: AirspeedView) {
  const { x, w, top, bottom, center, pxPerKt, strip } = ASI;
  const h = bottom - top;
  // The selected airspeed box above the tape in FLC.
  if (v.selected != null && v.valid) {
    roundRect(ctx, x, 85, w, 30, [6, 6, 0, 0] as any, "#1b1f22");
    bugShape(ctx, x + 6, 100, COL.cyan, 1);
    valueUnit(ctx, [[String(Math.round(v.selected)), COL.cyan, 24], ["KT", COL.cyan, 16]], x + w - 6, 109, "right");
  }
  ctx.save();
  ctx.beginPath();
  ctx.roundRect(x, top, w, h, [8, 0, 0, 8]);
  fillTape(ctx, v.valid ? null : "rgba(90,30,20,0.85)");
  ctx.clip();
  if (!v.valid) {
    // Failed: the tape dark, the ticks faint, the red X corner to corner.
    for (let y = top + 10; y < bottom; y += 28) line(ctx, strip - 12, y, strip, y, "rgba(255,255,255,0.18)", 2);
    ctx.restore();
    failX(ctx, x, top, w, h, COL.red, "");
  } else {
    const ias = Math.max(20, v.ias);
    const yOf = (kt: number) => center - (kt - ias) * pxPerKt;
    // The colour strip: red to the white band, white (full width) to the green, the narrow white
    // flap band beside the green, yellow from VNO, the red and white barber pole above VNE.
    const band = (a: number, b: number, color: string, bx: number, bw: number) => {
      const y1 = Math.max(top, yOf(b)), y2 = Math.min(bottom, yOf(a));
      if (y2 > y1) rect(ctx, bx, y1, bw, y2 - y1, color);
    };
    band(20, v.vs0, COL.red, strip + 1, 9);
    band(v.vs0, v.vs1, "#fff", strip + 1, 9);
    band(v.vs1, v.vno, "#18b818", strip + 1, 9);
    band(v.vs1, v.vfe, "#fff", strip + 1, 4);
    band(v.vno, v.vne, COL.yellow, strip + 1, 9);
    {
      const yv = yOf(v.vne);
      if (yv > top) {
        ctx.save();
        ctx.beginPath();
        ctx.rect(strip, top, 11, yv - top);
        ctx.clip();
        rect(ctx, strip, top, 11, yv - top, "#fff");
        for (let y = yv; y > top - 30; y -= 16) poly(ctx, [strip, y, strip + 11, y - 6, strip + 11, y - 14, strip, y - 8], COL.red);
        ctx.restore();
      }
    }
    // Graduations: a tick every 5 kt from 20, labels every 10.
    const lo = Math.max(20, Math.floor((ias - 34) / 5) * 5), hi = ias + 34;
    for (let kt = lo; kt <= hi; kt += 5) {
      const y = yOf(kt);
      const major = kt % 10 === 0;
      // Native figure p114: the ticks cross the colour strip (major x 220-238, minor 226-238).
      line(ctx, strip - (major ? 9 : 3), y, strip + 10, y, "#fff", 2);
      if (major) capText(ctx, String(kt), strip - 15, y, "#fff", 24, "right");
    }
    // Trend vector: magenta, from the pointer to the speed 6 s ahead.
    if (Math.abs(v.trend) >= 1) {
      const y2 = Math.max(top, Math.min(bottom, center - v.trend * pxPerKt));
      rect(ctx, strip + 11, Math.min(center, y2), 3, Math.abs(y2 - center), COL.magenta);
    }
    ctx.restore();
    // The selected airspeed bug (FLC) on the right edge.
    if (v.selected != null) {
      const y = Math.max(top, Math.min(bottom, yOf(v.selected)));
      bugShape(ctx, strip + 1, y, COL.cyan, -1);
    }
    // V-speed bugs: a cyan tab with its letter, outside the right edge of the tape.
    for (const b of v.bugs) {
      const y = yOf(b.kt);
      if (y < top + 4 || y > bottom - 4) continue;
      poly(ctx, [241, y, 246, y - 8, 262, y - 8, 262, y + 8, 246, y + 8], COL.cyan, "#000", 1);
      capText(ctx, b.letter, 254, y, "#000", 15, "center", 700);
    }
  }
  // The pointer: black box, white digits, last digit on a drum; red at or above VNE.
  // Failed: the red X alone, no pointer (Table 1-1).
  if (v.valid) drawSpeedPointer(ctx, v.ias, v.overspeed);
  // True airspeed below the tape.
  if (v.showTas) {
    roundRect(ctx, x, 455, w, 26, [0, 0, 6, 6] as any, "#2e2e2e");
    capText(ctx, "TAS", x + 1, 468, "#fff", 12);
    valueUnit(ctx, [[v.tasValid ? String(Math.round(v.tas)) : "---", "#fff", 21], ["KT", "#fff", 14]], x + w - 3, 475, "right", 400);
  }
}

// The cyan selected-value bug: a notched tab. dir 1: notch facing right (in a box); -1: notch left.
function bugShape(ctx: Ctx, x: number, y: number, color: string, dir: 1 | -1) {
  if (dir === 1) poly(ctx, [x, y - 8, x + 10, y - 8, x + 10, y + 8, x, y + 8, x + 5, y], color);
  else poly(ctx, [x, y - 13, x + 11, y - 13, x + 11, y + 13, x, y + 13, x, y + 5, x + 5, y, x, y - 5], color);
}

function drawSpeedPointer(ctx: Ctx, ias: number, red: boolean) {
  const cy = 285;
  const bg = red ? "#d01818" : POINTER_BG;
  // Body x 159-205 (y 265-305), drum 205-228 (y 250-320), tip at 241.
  const path = () => {
    ctx.beginPath();
    ctx.moveTo(164, 265);
    ctx.lineTo(205, 265);
    ctx.lineTo(205, 256);
    ctx.arcTo(205, 252, 209, 252, 4);
    ctx.lineTo(224, 252);
    ctx.arcTo(228, 252, 228, 256, 4);
    ctx.lineTo(228, 276);
    ctx.lineTo(240, 285);
    ctx.lineTo(228, 294);
    ctx.lineTo(228, 314);
    ctx.arcTo(228, 318, 224, 318, 4);
    ctx.lineTo(209, 318);
    ctx.arcTo(205, 318, 205, 314, 4);
    ctx.lineTo(205, 305);
    ctx.lineTo(164, 305);
    ctx.arcTo(159, 305, 159, 300, 5);
    ctx.lineTo(159, 270);
    ctx.arcTo(159, 265, 164, 265, 5);
    ctx.closePath();
  };
  path();
  ctx.fillStyle = bg;
  ctx.fill();
  ctx.strokeStyle = "#e8e8e8";
  ctx.lineWidth = 1.2;
  ctx.stroke();
  ctx.save();
  path();
  ctx.clip();
  // Native figure p114: digits 23 px tall, 14 px wide, centred at x 176 / 196 / 215; drum y 252-318.
  const size = 32, S = 30;
  if (isNaN(ias) || ias < 20) {
    capText(ctx, "---", 216, cy, "#fff", size, "right");
    ctx.restore();
    return;
  }
  // Units drum.
  ctx.save();
  ctx.beginPath();
  ctx.rect(205, 252, 23, 66);
  ctx.clip();
  const n0 = Math.floor(ias);
  for (let n = n0 - 2; n <= n0 + 3; n++) capText(ctx, String(((n % 10) + 10) % 10), 215, cy - (n - ias) * S, "#fff", size, "center");
  // The drum's shading top and bottom.
  const g = ctx.createLinearGradient(0, 252, 0, 318);
  g.addColorStop(0, bg);
  g.addColorStop(0.22, "rgba(0,0,0,0)");
  g.addColorStop(0.78, "rgba(0,0,0,0)");
  g.addColorStop(1, bg);
  ctx.fillStyle = g;
  ctx.fillRect(205, 252, 23, 66);
  ctx.restore();
  // Tens and hundreds roll as the units pass 9.
  ctx.save();
  ctx.beginPath();
  ctx.rect(159, 266, 46, 38);
  ctx.clip();
  const tens = odometer(ias, 1, 1), hund = odometer(ias, 2, 1);
  const digitAt = (pos: number, x: number, blankZero: boolean) => {
    const n0 = Math.floor(pos);
    for (const n of [n0, n0 + 1]) {
      const d = ((n % 10) + 10) % 10;
      const whole = Math.floor(n / 10);
      if (blankZero && d === 0 && whole === 0) continue;
      capText(ctx, String(d), x, cy - (n - pos) * 38, "#fff", size, "center");
    }
  };
  digitAt(tens, 196, ias < 10);
  digitAt(hund, 176, true);
  ctx.restore();
  ctx.restore();
}

// ---- Altitude ----------------------------------------------------------------------------------
export const ALT = { x: 704, w: 104, top: 117, bottom: 452, center: 285, pxPerFt: 0.57 };

export type SelAltStyle = "normal" | "inverse" | "cyanBlack" | "amber";
export interface AltitudeView {
  valid: boolean;
  alt: number;
  trend: number; // ft in 6 s
  selected: number;
  selStyle: SelAltStyle;
  selFlash: boolean; // flashing now (the 5 s after a stage change)
  showSelected: boolean;
  baro: number; // inHg
  baroUnits: "IN" | "HPA";
  std: boolean;
  baroFlash: boolean; // transition alert
  showBaro: boolean;
  minimums?: { ft: number; color: string } | null; // the bug on the tape
  meters: boolean;
}

export function drawAltitude(ctx: Ctx, v: AltitudeView, now: number) {
  const { x, w, top, bottom, center, pxPerFt } = ALT;
  const h = bottom - top;
  const blinkOn = Math.floor(now / 500) % 2 === 0;
  // Selected altitude box above the tape.
  if (v.showSelected) {
    // Native figure p114: a dark blue-grey box with a thin light edge; the digits all one size.
    let fg: string = COL.cyan, bg = "#1e2c3c";
    if (v.selStyle === "inverse") {
      fg = "#000";
      bg = COL.cyan;
    } else if (v.selStyle === "amber") fg = COL.yellow;
    // Flashing: the inverse box alternates with the normal one; the others blink the digits.
    if (v.selFlash && !blinkOn) {
      if (v.selStyle === "inverse") {
        fg = COL.cyan;
        bg = "#1e2c3c";
      } else fg = "";
    }
    roundRect(ctx, x, 85, w, 31, [0, 8, 0, 0] as any, bg);
    roundRect(ctx, x + 0.5, 85.5, w - 1, 30, [0, 8, 0, 0] as any, undefined, "rgba(150,165,185,0.55)", 1);
    bugShape(ctx, x + 6, 100, v.selStyle === "inverse" && bg === COL.cyan ? "#000" : v.selStyle === "amber" ? COL.yellow : COL.cyan, 1);
    if (fg) {
      font(ctx, 25, 500, true);
      ctx.fillStyle = fg;
      ctx.textAlign = "right";
      ctx.textBaseline = "alphabetic";
      ctx.fillText(String(Math.round(v.selected)), x + w - 11, 110);
      (ctx as any).fontStretch = "normal";
    }
  }
  ctx.save();
  ctx.beginPath();
  ctx.rect(x, top, w, h);
  fillTape(ctx, v.valid ? null : "rgba(90,30,20,0.85)");
  ctx.clip();
  if (!v.valid) {
    for (let y = top + 8; y < bottom; y += 11) line(ctx, x + 1, y, x + 8, y, "rgba(255,255,255,0.18)", 2);
    ctx.restore();
    failX(ctx, x, top, w, h, COL.red, "");
  } else {
    const yOf = (ft: number) => center - (ft - v.alt) * pxPerFt;
    const lo = Math.floor((v.alt - 340) / 20) * 20, hi = v.alt + 340;
    for (let ft = lo; ft <= hi; ft += 20) {
      const y = yOf(ft);
      if (ft % 500 === 0) rect(ctx, x + 1, y - 2, 24, 4, "#fff");
      else if (ft % 100 === 0) line(ctx, x + 1, y, x + 17, y, "#fff", 2);
      else line(ctx, x + 1, y, x + 9, y, "#fff", 2);
      if (ft % 100 === 0) altDigits(ctx, ft, x + w - 8, y + 8, "#fff", 25, 20);
    }
    // Trend vector, inside the tick column.
    if (Math.abs(v.trend) >= 20) {
      const y2 = Math.max(top, Math.min(bottom, center - v.trend * pxPerFt));
      rect(ctx, x + 1, Math.min(center, y2), 3, Math.abs(y2 - center), COL.magenta);
    }
    ctx.restore();
    // Minimums bug: an open bracket beside the tick column.
    if (v.minimums) {
      const y = yOf(v.minimums.ft);
      if (y > top - 15 && y < bottom + 15) {
        ctx.save();
        ctx.beginPath();
        ctx.rect(x, top, w, h);
        ctx.clip();
        poly(ctx, [x + 26, y - 17, x + 26, y - 8, x + 18, y, x + 26, y + 8, x + 26, y + 17], undefined, "rgba(0,0,0,0.7)", 4, false);
        poly(ctx, [x + 26, y - 17, x + 26, y - 8, x + 18, y, x + 26, y + 8, x + 26, y + 17], undefined, v.minimums.color, 2, false);
        ctx.restore();
      }
    }
    // Selected altitude bug on the left edge; parks half visible at the tape's ends.
    if (v.showSelected) {
      const y = Math.max(top, Math.min(bottom, yOf(v.selected)));
      ctx.save();
      ctx.beginPath();
      ctx.rect(x, top, w, h);
      ctx.clip();
      poly(ctx, [x, y - 15, x + 12, y - 15, x + 12, y + 15, x, y + 15, x, y + 5, x + 6, y, x, y - 5], COL.cyan);
      ctx.restore();
    }
  }
  if (v.valid) drawAltPointer(ctx, v.alt);
  // Metric overlay: current altitude in metres above the pointer, selected under the selected box.
  if (v.meters && v.valid) {
    roundRect(ctx, 742, 232, 66, 22, 3, "#1b1f22", "#c8c8c8", 1);
    valueUnit(ctx, [[String(Math.round(v.alt * 0.3048)), "#fff", 19], ["M", "#fff", 14]], 804, 250, "right");
    if (v.showSelected) {
      roundRect(ctx, 742, 116, 66, 22, 0, "#1b1f22");
      valueUnit(ctx, [[String(Math.round(v.selected * 0.3048)), COL.cyan, 19], ["M", COL.cyan, 14]], 804, 134, "right");
    }
  }
  // Barometric setting box below.
  if (v.showBaro) {
    roundRect(ctx, x, 455, w, 26, [0, 0, 6, 6] as any, "#2e2e2e");
    if (!v.baroFlash || blinkOn) {
      if (v.std) valueUnit(ctx, [["STD BARO", COL.cyan, 20]], x + w / 2, 475, "center");
      else if (v.baroUnits === "IN") valueUnit(ctx, [[v.baro.toFixed(2), COL.cyan, 21], ["IN", COL.cyan, 15]], x + w / 2, 475, "center");
      else valueUnit(ctx, [[String(Math.round(v.baro * 33.8639)), COL.cyan, 21], ["HPA", COL.cyan, 15]], x + w / 2, 475, "center");
    }
  }
}

// An altitude as the tape writes it: thousands and hundreds large, the last two digits smaller.
function altDigits(ctx: Ctx, ft: number, right: number, baseline: number, color: string, big: number, small: number) {
  if (isNaN(ft)) {
    valueUnit(ctx, [["-----", color, small]], right, baseline, "right");
    return;
  }
  const r = Math.round(ft);
  const neg = r < 0;
  const a = Math.abs(r);
  const hi = Math.floor(a / 100);
  const lo = String(a % 100).padStart(2, "0");
  const bigS = (neg ? "-" : "") + (hi > 0 ? String(hi) : neg ? "" : "");
  valueUnit(ctx, [[bigS, color, big], [hi > 0 || neg ? lo : String(a % 100 === 0 ? "0" : a % 100), color, small]], right, baseline, "right");
}

function drawAltPointer(ctx: Ctx, alt: number) {
  const cy = 285;
  const path = () => {
    ctx.beginPath();
    ctx.moveTo(706, 285);
    ctx.lineTo(716, 276);
    ctx.lineTo(716, 268);
    ctx.arcTo(716, 264, 720, 264, 4);
    ctx.lineTo(770, 264);
    ctx.lineTo(770, 255);
    ctx.arcTo(770, 251, 774, 251, 4);
    ctx.lineTo(801, 251);
    ctx.arcTo(805, 251, 805, 255, 4);
    ctx.lineTo(805, 314);
    ctx.arcTo(805, 318, 801, 318, 4);
    ctx.lineTo(774, 318);
    ctx.arcTo(770, 318, 770, 314, 4);
    ctx.lineTo(770, 305);
    ctx.lineTo(720, 305);
    ctx.arcTo(716, 305, 716, 301, 4);
    ctx.lineTo(716, 294);
    ctx.closePath();
  };
  path();
  ctx.fillStyle = POINTER_BG;
  ctx.fill();
  ctx.strokeStyle = "#e8e8e8";
  ctx.lineWidth = 1.2;
  ctx.stroke();
  ctx.save();
  path();
  ctx.clip();
  if (isNaN(alt)) {
    capText(ctx, "-----", 760, cy, "#fff", 30, "center");
    ctx.restore();
    return;
  }
  const neg = alt < 0;
  const a = Math.abs(alt);
  // The last two digits: a drum in 20 ft steps.
  ctx.save();
  ctx.beginPath();
  ctx.rect(770, 251, 35, 67);
  ctx.clip();
  const u = a / 20, S = 24;
  const n0 = Math.floor(u);
  for (let n = n0 - 2; n <= n0 + 3; n++) {
    const val = ((((n % 5) + 5) % 5) * 20);
    capText(ctx, String(val).padStart(2, "0"), 801, cy - (n - u) * S * (neg ? -1 : 1), "#fff", 24, "right");
  }
  const g = ctx.createLinearGradient(0, 251, 0, 318);
  g.addColorStop(0, POINTER_BG);
  g.addColorStop(0.2, "rgba(0,0,0,0)");
  g.addColorStop(0.8, "rgba(0,0,0,0)");
  g.addColorStop(1, POINTER_BG);
  ctx.fillStyle = g;
  ctx.fillRect(770, 251, 35, 67);
  ctx.restore();
  // Hundreds, thousands, ten thousands roll in the last 20 ft.
  ctx.save();
  ctx.beginPath();
  ctx.rect(716, 265, 54, 40);
  ctx.clip();
  const size = 32; // native figure p114: 24 px digits at x 722-769
  font(ctx, size, 500);
  const dw = ctx.measureText("0").width;
  const digit = (pos: number, x: number, minWhole: number) => {
    const n0 = Math.floor(pos);
    for (const n of [n0, n0 + 1]) {
      if (n < minWhole) continue;
      capText(ctx, String(((n % 10) + 10) % 10), x, cy - (n - pos) * 36 * (neg ? -1 : 1), "#fff", size, "center");
    }
  };
  const h1 = odometer(a, 2, 20), h2 = odometer(a, 3, 20), h3 = odometer(a, 4, 20);
  const xr = 771 - dw / 2;
  digit(h1, xr, 0);
  digit(h2, xr - dw, a >= 900 ? 1 : 99);
  digit(h3, xr - 2 * dw, a >= 9900 ? 1 : 99);
  if (neg) capText(ctx, "-", xr - dw * (a >= 1000 ? 2 : 1) - 2, cy, "#fff", size, "center");
  ctx.restore();
  ctx.restore();
}

// ---- Vertical speed ----------------------------------------------------------------------------
export const VSI = { x: 808, right: 856, top: 133, bottom: 437, center: 285, pxPer1000: 67.5 };

export interface VsiView {
  valid: boolean;
  vs: number;
  selected?: number | null; // VS mode reference
  required?: number | null; // RVSI (VNV), magenta chevron
}
export function drawVsi(ctx: Ctx, v: VsiView) {
  const { x, right, top, bottom, center, pxPer1000 } = VSI;
  // The scale panel, indented around the altimeter pointer row.
  const panel = () => {
    ctx.beginPath();
    ctx.moveTo(x, top);
    ctx.lineTo(right - 6, top);
    ctx.arcTo(right, top, right, top + 6, 6);
    ctx.lineTo(right, 255);
    ctx.lineTo(840, 272);
    ctx.lineTo(840, 298);
    ctx.lineTo(right, 315);
    ctx.lineTo(right, bottom - 6);
    ctx.arcTo(right, bottom, right - 6, bottom, 6);
    ctx.lineTo(x, bottom);
    ctx.closePath();
  };
  panel();
  fillTape(ctx, v.valid ? null : "rgba(80,70,20,0.8)");
  if (!v.valid) {
    failX(ctx, x, top, right - x, bottom - top, COL.yellow, "");
    return;
  }
  const yOf = (fpm: number) => center - (Math.max(-2000, Math.min(2000, fpm)) / 1000) * pxPer1000;
  for (let f = -2000; f <= 2000; f += 500) {
    if (f === 0) continue;
    const y = yOf(f);
    const major = f % 1000 === 0;
    line(ctx, x + 6, y, x + (major ? 20 : 14), y, "#fff", 2);
    if (major) capText(ctx, String(Math.abs(f / 1000)), x + 32, y, "#fff", 21, "center");
  }
  if (v.selected != null) {
    const y = yOf(v.selected);
    poly(ctx, [x + 1, y - 11, x + 10, y - 11, x + 10, y + 11, x + 1, y + 11, x + 1, y + 4, x + 6, y, x + 1, y - 4], COL.cyan);
  }
  if (v.required != null) {
    const y = yOf(v.required);
    poly(ctx, [x + 2, y - 9, x + 16, y, x + 2, y + 9, x + 7, y], COL.magenta, "#000", 1);
  }
  // The pointer: a black pentagon pointing left with the rate in it from 100 fpm.
  const y = yOf(v.vs);
  poly(ctx, [x, y, x + 14, y - 11, x + 69, y - 11, x + 69, y + 11, x + 14, y + 11], POINTER_BG, "#e8e8e8", 1.2);
  if (Math.abs(v.vs) >= 100) {
    const r = Math.round(v.vs / 50) * 50;
    capText(ctx, String(r), x + 66, y, "#fff", 19, "right");
  }
}

// ---- Vertical deviation (glideslope, glidepath, VNV), marker beacon -----------------------------
export interface VdiView {
  kind: "GS" | "GP" | "VNV" | "PREVIEW";
  dots: number; // + = aircraft below the path (fly up): the indicator above centre
  valid: boolean; // false: "NO GS" / "NO GP"
  color: string;
  amber?: boolean; // excessive deviation
  limitLinesDots?: number | null; // LNAV/VNAV ±75 ft lines
}
export const VDI = { x: 680, w: 23, top: 157, bottom: 413, center: 285, dot: 27 };

export function drawVdi(ctx: Ctx, v: VdiView) {
  const { x, w, top, bottom, center, dot } = VDI;
  rect(ctx, x, top, w, bottom - top, "rgba(6,12,34,0.40)");
  const label = v.kind === "VNV" ? "V" : "G";
  capText(ctx, label, x + w / 2, top + 12, v.kind === "GS" ? COL.green : v.kind === "PREVIEW" ? "#fff" : COL.magenta, 18, "center", 500);
  for (const d of [-2, -1, 1, 2]) {
    ctx.beginPath();
    ctx.arc(x + w / 2, center + d * dot, 3.5, 0, Math.PI * 2);
    ctx.strokeStyle = "#fff";
    ctx.lineWidth = 1.5;
    ctx.stroke();
  }
  if (v.limitLinesDots != null) {
    // PG p55 Fig 2-11: vertical lines along the left edge over the excessive-deviation areas,
    // from the ±75 ft limit out to the end of the scale (the window between them is acceptable).
    const lim = Math.min(2.4, Math.max(0.1, v.limitLinesDots)) * dot;
    const end = 2.5 * dot;
    for (const s of [-1, 1]) line(ctx, x + 2, center + s * lim, x + 2, center + s * end, v.amber ? COL.yellow : "#fff", 2.5);
  }
  if (!v.valid) {
    ctx.save();
    ctx.translate(x + w / 2, center);
    capText(ctx, v.kind === "GS" ? "NO" : "NO", 0, -14, v.color, 13, "center", 600);
    capText(ctx, v.kind === "GS" ? "GS" : "GP", 0, 4, v.color, 13, "center", 600);
    ctx.restore();
    return;
  }
  const y = center - Math.max(-2.4, Math.min(2.4, v.dots)) * dot;
  const cx = x + w / 2;
  const c = v.amber ? COL.yellow : v.color;
  if (v.kind === "VNV") poly(ctx, [cx - 9, y - 10, cx + 9, y, cx - 9, y + 10, cx - 3, y], c, "#000", 1);
  else if (v.kind === "PREVIEW") poly(ctx, [cx, y - 10, cx + 8, y, cx, y + 10, cx - 8, y], undefined, "#fff", 1.5);
  else poly(ctx, [cx, y - 10, cx + 8, y, cx, y + 10, cx - 8, y], c, "#000", 1);
}

// Marker beacon lamp at the top of the deviation column: O cyan, M amber, I white.
export function drawMarker(ctx: Ctx, kind: "O" | "M" | "I") {
  const fill = kind === "O" ? COL.cyan : kind === "M" ? COL.yellow : "#fff";
  roundRect(ctx, 678, 128, 26, 26, 4, fill, "#000", 1);
  capText(ctx, kind, 691, 141, "#000", 20, "center", 700);
}

// Minimums readout left of the baro box: BARO MIN or COMP MIN and the altitude.
export function drawMinimumsBox(ctx: Ctx, label: "BARO" | "COMP", ft: number, color: string) {
  roundRect(ctx, 590, 455, 110, 26, 5, "#1b1f22");
  font(ctx, 12, 500);
  ctx.fillStyle = "#fff";
  ctx.textAlign = "left";
  ctx.textBaseline = "alphabetic";
  ctx.fillText(label, 596, 466);
  ctx.font = `500 16px ${FONT}`;
  ctx.fillText("MIN", 596, 479);
  valueUnit(ctx, [[String(Math.round(ft)), color, 21], ["FT", color, 15]], 696, 477, "right");
}
