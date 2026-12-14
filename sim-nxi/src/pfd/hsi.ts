// The horizontal situation indicator: the rotating compass card (360 format) or the 210 degree arc
// over a moving map (HSI Map), the heading bug, the course pointer with its deviation bar, the
// TO/FROM arrow, the bearing pointers, the turn-rate band, the current track, and the navigation
// source and GPS phase annunciations.
import { COL, Ctx, font, line, outlined, poly, rect, roundRect } from "../gdu/draw";
import { capText, valueUnit } from "./tapes";

export const HSI = { cx: 460, cy: 582, r: 146 };
// HSI Map: the arc's centre is the aircraft, low in the instrument.
export const HSI_ARC = { cx: 460, cy: 650, r: 205 };

export interface BearingPointer {
  source: string; // "NAV1", "NAV2", "GPS", "ADF"
  bearing: number; // magnetic, to the station
  ident: string; // ident, or the frequency until the ident is decoded
  dist: string | null; // "1.3" (NM), null: none
  valid: boolean; // false: NO DATA, pointer removed
  amber?: boolean; // DR: GPS pointers and distances amber
}

export interface HsiView {
  valid: boolean;
  heading: number; // magnetic
  headingValid: boolean;
  trueSuffix: boolean; // "T" after headings in true mode
  selectedHeading: number;
  track: number; // magnetic
  trackValid: boolean;
  trackAmber: boolean;
  turnRate: number; // deg/s
  course: number; // the course pointer (magnetic)
  courseColor: string; // magenta (GPS) or green (VOR/LOC)
  doubleLine: boolean; // NAV2
  source: string; // "GPS", "VOR1", "LOC1", "VOR2", "LOC2"
  phase?: string;
  phaseColor?: string;
  deviation: number; // dots (two each side), + = course to the right; NaN: no bar
  deviationAmber?: boolean;
  toFrom: "TO" | "FROM" | null;
  isLoc: boolean;
  xtk?: number | null; // NM beyond full scale (GPS)
  bearings: (BearingPointer | null)[];
  obs: boolean;
  susp: boolean;
  dr: boolean;
  headingLeg: boolean;
  arc: boolean; // HSI Map format
  // HSI Map: draws the map inside the arc (the caller sets up the clip).
  drawMap?: (clip: () => void) => void;
}

const rad = (d: number) => (d * Math.PI) / 180;
const DOT = 31.5; // px per dot on the 360 card (63 px full scale)

function fmtHdg(h: number, t: boolean) {
  const v = Math.round(((h % 360) + 360) % 360) || 360;
  return `${String(v).padStart(3, "0")}°${t ? "T" : ""}`;
}

// The heading box above the card and the lubber triangle under it.
function headingBox(ctx: Ctx, v: HsiView, cardTop: number) {
  roundRect(ctx, 418, 396, 84, 34, 2, "#000", "#e8e8e8", 1.2);
  if (v.headingValid && v.valid) {
    font(ctx, 31, 500);
    capText(ctx, fmtHdg(v.heading, v.trueSuffix), 462, 413, "#fff", 31, "center");
  } else {
    line(ctx, 419, 397, 501, 429, COL.red, 2);
    line(ctx, 501, 397, 419, 429, COL.red, 2);
  }
  poly(ctx, [460, cardTop + 1, 453, 430, 467, 430], "#fff");
}

// The turn-rate band above the card with its half- and standard-rate ticks and the magenta trend.
function turnRate(ctx: Ctx, v: HsiView, cx: number, cy: number, r: number) {
  ctx.save();
  ctx.translate(cx, cy);
  const r0 = r + 1, r1 = r + 13;
  ctx.beginPath();
  ctx.arc(0, 0, r1, rad(-90 - 26), rad(-90 + 26));
  ctx.arc(0, 0, r0, rad(-90 + 26), rad(-90 - 26), true);
  ctx.closePath();
  ctx.fillStyle = "rgba(150,140,140,0.55)";
  ctx.fill();
  for (const a of [-18, -9, 9, 18]) {
    const t = rad(a - 90);
    line(ctx, Math.cos(t) * (r1 - 6), Math.sin(t) * (r1 - 6), Math.cos(t) * (r1 + 1), Math.sin(t) * (r1 + 1), "#fff", 2);
  }
  if (v.headingValid && v.valid) {
    const six = Math.max(-24, Math.min(24, v.turnRate * 6));
    if (Math.abs(six) > 0.5) {
      const rr = r0 + 5;
      ctx.beginPath();
      const a0 = rad(-90), a1 = rad(six - 90);
      ctx.arc(0, 0, rr, Math.min(a0, a1), Math.max(a0, a1));
      ctx.strokeStyle = COL.magenta;
      ctx.lineWidth = 4;
      ctx.stroke();
      if (Math.abs(v.turnRate) > 4) {
        ctx.save();
        ctx.translate(Math.cos(a1) * rr, Math.sin(a1) * rr);
        ctx.rotate(a1 + Math.PI / 2);
        const s = six > 0 ? 1 : -1;
        poly(ctx, [0, -7, 0, 7, s * 11, 0], COL.magenta);
        ctx.restore();
      }
    }
  }
  ctx.restore();
}

// Compass graduations around a circle of radius r centred at (0,0), rotated for the heading.
function graduations(ctx: Ctx, v: HsiView, r: number, fromDeg = -180, toDeg = 180) {
  const rot = (deg: number) => rad(deg - v.heading - 90);
  for (let d = 0; d < 360; d += 5) {
    const rel = ((d - v.heading + 540) % 360) - 180;
    if (rel < fromDeg || rel > toDeg) continue;
    const t = rot(d);
    const len = d % 10 === 0 ? 14 : 8;
    line(ctx, Math.cos(t) * r, Math.sin(t) * r, Math.cos(t) * (r - len), Math.sin(t) * (r - len), "#fff", 2);
    if (d % 30 === 0) {
      const cardinal = d % 90 === 0;
      const label = d === 0 ? "N" : d === 90 ? "E" : d === 180 ? "S" : d === 270 ? "W" : String(d / 10);
      ctx.save();
      ctx.translate(Math.cos(t) * (r - (cardinal ? 31 : 29)), Math.sin(t) * (r - (cardinal ? 31 : 29)));
      ctx.rotate(t + Math.PI / 2);
      capText(ctx, label, 0, 0, "#fff", cardinal ? 26 : 22, "center", cardinal ? 600 : 500);
      ctx.restore();
    }
  }
}

function headingBug(ctx: Ctx, v: HsiView, cx: number, cy: number, r: number) {
  const t = rad(v.selectedHeading - v.heading - 90);
  ctx.save();
  ctx.translate(cx + Math.cos(t) * r, cy + Math.sin(t) * r);
  ctx.rotate(t + Math.PI / 2);
  poly(ctx, [-11, -2, -4, -2, 0, 4, 4, -2, 11, -2, 11, 9, -11, 9], COL.cyan, "#000", 1);
  ctx.restore();
}

function trackDiamond(ctx: Ctx, v: HsiView, cx: number, cy: number, r: number) {
  if (!v.trackValid) return;
  const t = rad(v.track - v.heading - 90);
  ctx.save();
  ctx.translate(cx + Math.cos(t) * (r - 5), cy + Math.sin(t) * (r - 5));
  ctx.rotate(t + Math.PI / 2);
  poly(ctx, [0, -6, 5, 0, 0, 6, -5, 0], v.trackAmber ? COL.yellow : COL.magenta, "#000", 1);
  ctx.restore();
}

function aircraft(ctx: Ctx, x: number, y: number, scale = 1) {
  ctx.save();
  ctx.translate(x, y);
  ctx.scale(scale, scale);
  poly(ctx, [0, -17, 2.5, -14, 2.5, -5, 17, 1, 17, 5, 2.5, 2, 2.5, 10, 7, 14, 7, 16, 0, 15, -7, 16, -7, 14, -2.5, 10, -2.5, 2, -17, 5, -17, 1, -2.5, -5, -2.5, -14], "#fff", "#000", 1);
  ctx.restore();
}

// Bearing pointers: cyan, single line (1) and double line (2), outside the ring of radius 80.
function bearingPointers(ctx: Ctx, v: HsiView, cx: number, cy: number, r: number, ring: boolean) {
  const any = v.bearings.some((b) => b && b.valid);
  if (ring && v.bearings.some((b) => b)) {
    ctx.beginPath();
    ctx.arc(cx, cy, 80, 0, Math.PI * 2);
    ctx.strokeStyle = "#fff";
    ctx.lineWidth = 1.5;
    ctx.stroke();
  }
  if (!any) return;
  v.bearings.forEach((b, i) => {
    if (!b || !b.valid) return;
    const c = b.amber ? COL.yellow : COL.cyan;
    ctx.save();
    ctx.translate(cx, cy);
    ctx.rotate(rad(b.bearing - v.heading));
    const head = -r + 8, inner = -84;
    if (i === 0) {
      line(ctx, 0, head, 0, inner, c, 2);
      poly(ctx, [-10, head + 14, 0, head, 10, head + 14], undefined, c, 2, false);
      line(ctx, 0, -head, 0, -inner, c, 2);
      poly(ctx, [-8, -head - 2, 0, -head - 12, 8, -head - 2], undefined, c, 2, false);
    } else {
      for (const o of [-3.5, 3.5]) {
        line(ctx, o, head + 13, o, inner, c, 2);
        line(ctx, o, -head, o, -inner, c, 2);
      }
      poly(ctx, [-11, head + 15, 0, head, 11, head + 15], undefined, c, 2, false);
      poly(ctx, [-9, -head - 2, 0, -head - 12, 9, -head - 2], undefined, c, 2, false);
    }
    ctx.restore();
  });
}

// The course pointer, the CDI dots and bar and the TO/FROM arrow (360 format).
function coursePointer(ctx: Ctx, v: HsiView, cx: number, cy: number) {
  const c = v.courseColor;
  ctx.save();
  ctx.translate(cx, cy);
  ctx.rotate(rad(v.course - v.heading));
  for (const d of [-2, -1, 1, 2]) {
    ctx.beginPath();
    ctx.arc(d * DOT, 0, 4, 0, Math.PI * 2);
    ctx.strokeStyle = "#fff";
    ctx.lineWidth = 1.5;
    ctx.stroke();
  }
  const seg = (x: number, y1: number, y2: number, color: string) => {
    if (v.doubleLine) {
      // NAV2: a hollow tube, the course colour outlining a dark core.
      ctx.beginPath();
      ctx.roundRect(x - 4.5, y1, 9, y2 - y1, 2);
      ctx.fillStyle = "rgba(20,20,20,0.45)";
      ctx.fill();
      ctx.strokeStyle = "rgba(0,0,0,0.6)";
      ctx.lineWidth = 4.4;
      ctx.stroke();
      ctx.strokeStyle = color;
      ctx.lineWidth = 2.4;
      ctx.stroke();
    } else {
      rect(ctx, x - 3.5, y1, 7, y2 - y1, color);
      ctx.strokeStyle = "rgba(0,0,0,0.6)";
      ctx.lineWidth = 1;
      ctx.strokeRect(x - 3.5, y1, 7, y2 - y1);
    }
  };
  // Head: arrow at r 120 with its shaft down to the deviation bar's gap.
  if (v.doubleLine) {
    seg(0, -104, -62, c);
    poly(ctx, [0, -126, -12, -102, 12, -102], "rgba(20,20,20,0.6)", "rgba(0,0,0,0.6)", 4.4);
    poly(ctx, [0, -126, -12, -102, 12, -102], undefined, c, 2.4);
  } else {
    poly(ctx, [0, -124, -12, -101, 12, -101], c, "rgba(0,0,0,0.6)", 1);
    seg(0, -101, -62, c);
  }
  seg(0, 62, 124, c);
  // The deviation bar: moves across the dots, absent when the deviation is invalid.
  if (!isNaN(v.deviation)) {
    const dx = Math.max(-2.2, Math.min(2.2, v.deviation)) * DOT;
    seg(dx, -56, 56, v.deviationAmber ? COL.yellow : c);
  }
  // TO/FROM: a small triangle on the course line.
  if (v.toFrom) {
    const y = v.toFrom === "TO" ? -70 : 70;
    const dir = v.toFrom === "TO" ? -1 : 1;
    ctx.save();
    ctx.translate(0, 0);
    poly(ctx, [0, y + dir * 13, -10, y, 10, y], c, "rgba(0,0,0,0.6)", 1);
    ctx.restore();
  }
  ctx.restore();
}

// Labels around the aircraft symbol.
function centreLabels(ctx: Ctx, v: HsiView, cx: number, cy: number) {
  outlined(ctx, v.source, cx - 42, cy - 35, v.courseColor, 21, "center", 500);
  if (v.phase) outlined(ctx, v.phase, cx + 44, cy - 35, v.phaseColor ?? COL.magenta, 21, "center", 500);
  if (v.susp) outlined(ctx, "SUSP", cx + 44, cy + 40, COL.magenta, 21, "center", 500);
  else if (v.obs) outlined(ctx, "OBS", cx + 44, cy + 40, COL.magenta, 21, "center", 500);
  if (v.dr) outlined(ctx, "DR", cx - 38, cy + 60, COL.yellow, 21, "center", 500);
  if (v.xtk != null) {
    const a = Math.abs(v.xtk);
    outlined(ctx, `XTK ${a < 10 ? a.toFixed(2) : a < 100 ? a.toFixed(1) : a.toFixed(0)}NM`, cx, cy + 92, COL.magenta, 18, "center", 500);
  } else if (v.headingLeg) outlined(ctx, "HDG LEG", cx, cy + 92, COL.magenta, 18, "center", 500);
}

export function drawHsi(ctx: Ctx, v: HsiView) {
  if (v.arc) return drawHsiArc(ctx, v);
  const { cx, cy, r } = HSI;
  // The card: a dark translucent disc.
  // Native p260/p114: the outer 4 px are a lighter ring (about half the inner opacity).
  ctx.beginPath();
  ctx.arc(cx, cy, r + 1, 0, Math.PI * 2);
  ctx.fillStyle = "rgba(60,62,64,0.25)";
  ctx.fill();
  ctx.beginPath();
  ctx.arc(cx, cy, r - 3.5, 0, Math.PI * 2);
  ctx.fillStyle = "rgba(60,62,64,0.3333)";
  ctx.fill();
  turnRate(ctx, v, cx, cy, r);
  // Fixed marks outside the card.
  // The lower pair would fall in the bottom bar, where the native figures show none.
  for (const a of [45, 315]) {
    const t = rad(a - 90);
    line(ctx, Math.cos(t) * (r + 6) + cx, Math.sin(t) * (r + 6) + cy, Math.cos(t) * (r + 18) + cx, Math.sin(t) * (r + 18) + cy, "#fff", 2.5);
  }
  rect(ctx, cx - r - 15, cy - 1.5, 14, 3, "#fff");
  rect(ctx, cx + r + 1, cy - 1.5, 14, 3, "#fff");
  headingBox(ctx, v, cy - r);
  if (!v.valid || !v.headingValid) {
    aircraft(ctx, cx, cy);
    return;
  }
  ctx.save();
  ctx.translate(cx, cy);
  graduations(ctx, v, r);
  ctx.restore();
  bearingPointers(ctx, v, cx, cy, r, true);
  coursePointer(ctx, v, cx, cy);
  headingBug(ctx, v, cx, cy, r);
  trackDiamond(ctx, v, cx, cy, r);
  aircraft(ctx, cx, cy);
  centreLabels(ctx, v, cx, cy);
}

// HSI Map: a 210 degree compass arc with the map inside it, the deviation scale in a strip above.
function drawHsiArc(ctx: Ctx, v: HsiView) {
  const { cx, cy, r } = HSI_ARC;
  const clip = () => {
    ctx.beginPath();
    ctx.arc(cx, cy, r, rad(-90 - 105), rad(-90 + 105));
    ctx.lineTo(cx + Math.cos(rad(15)) * r, 686);
    ctx.lineTo(cx - Math.cos(rad(15)) * r, 686);
    ctx.closePath();
  };
  ctx.save();
  clip();
  ctx.fillStyle = "rgba(20,22,24,0.85)";
  ctx.fill();
  ctx.clip();
  v.drawMap?.(clip);
  ctx.restore();
  turnRate(ctx, v, cx, cy, r);
  headingBox(ctx, v, cy - r);
  if (!v.valid || !v.headingValid) {
    aircraft(ctx, cx, cy);
    return;
  }
  ctx.save();
  ctx.translate(cx, cy);
  graduations(ctx, v, r, -105, 105);
  ctx.restore();
  bearingPointers(ctx, v, cx, cy, r, false);
  headingBug(ctx, v, cx, cy, r);
  trackDiamond(ctx, v, cx, cy, r);
  aircraft(ctx, cx, cy, 0.9);
  // The lateral deviation strip above the heading box: source, scale, phase.
  const y = 377;
  roundRect(ctx, 286, y - 14, 66, 28, 3, "#1b1f22");
  capText(ctx, v.source, 319, y, v.courseColor, 21, "center");
  roundRect(ctx, 356, y - 14, 208, 28, 3, "#1b1f22", "#5a6066", 1);
  for (const d of [-2, -1, 1, 2]) {
    ctx.beginPath();
    ctx.arc(cx + d * 40, y, 3.5, 0, Math.PI * 2);
    ctx.strokeStyle = "#fff";
    ctx.lineWidth = 1.5;
    ctx.stroke();
  }
  if (!isNaN(v.deviation)) {
    // The deviation and TO/FROM in one symbol: an arrowhead (GPS, VOR) or a diamond (LOC).
    const x = cx - Math.max(-2.2, Math.min(2.2, v.deviation)) * -40;
    const c = v.deviationAmber ? COL.yellow : v.courseColor;
    if (v.isLoc) poly(ctx, [x, y - 11, x + 8, y, x, y + 11, x - 8, y], c, "#000", 1);
    else if (v.toFrom === "FROM") poly(ctx, [x - 10, y - 9, x + 10, y - 9, x, y + 11], c, "#000", 1);
    else if (v.toFrom === "TO") poly(ctx, [x - 10, y + 9, x + 10, y + 9, x, y - 11], c, "#000", 1);
  }
  if (v.phase) {
    roundRect(ctx, 568, y - 14, 84, 28, 3, "#1b1f22");
    capText(ctx, v.phase, 610, y, v.phaseColor ?? COL.magenta, 21, "center");
  }
  if (v.dr) outlined(ctx, "DR", cx - 40, cy - 30, COL.yellow, 21, "center", 500);
  if (v.susp) outlined(ctx, "SUSP", cx + 44, cy - 30, COL.magenta, 21, "center", 500);
  else if (v.obs) outlined(ctx, "OBS", cx + 44, cy - 30, COL.magenta, 21, "center", 500);
}

// The selected heading (left) and course (right) readouts above the HSI.
export function drawHdgReadout(ctx: Ctx, hdg: number, trueSfx: boolean, arc: boolean) {
  const x = arc ? 250 : 272, y = arc ? 400 : 425;
  roundRect(ctx, x, y, 103, 25, 4, "#1b1f22");
  capText(ctx, "HDG", x + 6, y + 12.5, "#fff", 17);
  capText(ctx, fmtHdg(hdg, trueSfx), x + 98, y + 12.5, COL.cyan, 23, "right");
}
export function drawCrsReadout(ctx: Ctx, label: "CRS" | "DTK", crs: number, color: string, trueSfx: boolean) {
  const x = 548, y = 425;
  roundRect(ctx, x, y, 103, 25, 4, "#1b1f22");
  capText(ctx, label, x + 6, y + 12.5, "#fff", 17);
  capText(ctx, fmtHdg(crs, trueSfx), x + 98, y + 12.5, color, 23, "right");
}

// The bearing information windows in the bottom bar: BRG1 left of the HSI, BRG2 right.
export function drawBearingInfo(ctx: Ctx, b: BearingPointer | null, side: 0 | 1) {
  if (!b) return;
  const col = b.amber ? COL.yellow : "#c890f0";
  const x0 = side === 0 ? 248 : 500, x1 = side === 0 ? 420 : 672;
  // The bar's background is the PFD's (the compass card overlaps it); only the text here.
  // Line 1: distance; line 2: bearing, ident, source and pointer icon.
  if (!b.valid) {
    capText(ctx, "NO DATA", side === 0 ? x1 - 8 : x0 + 8, 727, "#fff", 18, side === 0 ? "right" : "left");
    const icon = side === 0 ? `${b.source}←` : `⇨${b.source}`;
    capText(ctx, icon, side === 0 ? x0 + 12 : x1 - 28, 727, COL.cyan, 16, side === 0 ? "left" : "right");
    return;
  }
  // Native figure (p120): the distance ends x 347 (BRG1) / starts x 573 (BRG2); line 2 runs from
  // x 260 (BRG1) / ends x 644 (BRG2); baselines y 707 and 733.
  if (b.dist) valueUnit(ctx, [[b.dist, col, 21], ["NM", col, 15]], side === 0 ? 347 : 573, 707, side === 0 ? "right" : "left");
  const brg = `${String(Math.round(b.bearing) % 360 || 360).padStart(3, "0")}°`;
  if (side === 0) {
    valueUnit(ctx, [[brg, col, 21], [" " + b.ident, "#fff", 21], [" " + b.source, COL.cyan, 16], ["←", COL.cyan, 16]], x0 + 12, 733, "left");
  } else {
    valueUnit(ctx, [["⇨", COL.cyan, 16], [b.source + " ", COL.cyan, 16], [b.ident + " ", "#fff", 21], [brg, col, 21]], x1 - 28, 733, "right");
  }
}

// The DME window above BRG1.
export function drawDmeWindow(ctx: Ctx, mode: string, freq: string, dist: string | null, arc = false) {
  // Native figure p114: box x 245-314, y 601-681, #383934; text left edge x 248. With the HSI Map
  // the box moves left, beside the arc (Archer PG p77), clear of the map's range label.
  const x = arc ? 170 : 245;
  roundRect(ctx, x, 601, 70, 81, 4, "#383934");
  capText(ctx, "DME", x + 2, 611, "#fff", 16, "left", 400);
  capText(ctx, mode, x + 2, 630, COL.cyan, 16);
  capText(ctx, freq, x + 2, 651, COL.cyan, 21);
  // PG p60: an invalid distance reads "-.--NM".
  valueUnit(ctx, [[dist ?? "-.--", "#fff", 21], ["NM", "#fff", 15]], x + 2, 677, "left");
}
