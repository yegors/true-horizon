// The NAV and COM frequency boxes across the top of both displays, and the PFD's COM station-name
// strip below the COM box. Geometry measured from the guide's native screenshots (1024 x 768):
//
//   NAV  x 0-252:   N/A/V + 1/2 | standby (tuning box) | arrow or ID | active | decoded ident
//   COM  x 772-1023: active | arrow or TX/RX/SQ | standby (tuning box) | 1/2 + C/O/M
//
// The NAV order is standby then active; the COM order is the reverse. The active NAV is green when
// its receiver drives the CDI; the active COM is green when its MIC key is selected (both green in
// split COM). The standby in the tuning box is white, the other grey; the box and the double arrow
// (cyan) are always on the same row. A failed radio's row is crossed out in red (PG p125).
import { Ctx, font, line, text } from "./draw";
import { Radios, fmtCom, fmtNav } from "../sys/radios";
import { P } from "../cns/palette";

// The boxes' bottom edge is the 1 px line at y 55 in the native figures (p114, p478).
export const TOP_H = 55.5;
export const NAV_BOX = { x: 0, w: 254 };
export const COM_BOX = { x: 770, w: 254 };

export interface BarState {
  radios: Radios;
  navSourceIndex: number | null; // 0 or 1 when NAV1/NAV2 is the CDI source (its active frequency green)
  navIdents: (string | null)[]; // decoded idents of the active NAV frequencies
  now: number;
  comReceive: boolean[];
}

// Text centres ("middle" baseline): digits span y 7-24 and 31-48 in the native figure (p114).
const ROW_Y = [19, 42.5];
const ROW_TOP = [2, 27];
const FREQ = 24; // px, the frequency digits
const COM_FREQ = 24; // same digit height as NAV in the native figure

function boxShape(ctx: Ctx, x0: number, x1: number, roundRight: boolean) {
  const r = 8;
  ctx.beginPath();
  if (roundRight) {
    ctx.moveTo(x0, 0);
    ctx.lineTo(x1, 0);
    ctx.lineTo(x1, TOP_H - r);
    ctx.quadraticCurveTo(x1, TOP_H, x1 - r, TOP_H);
    ctx.lineTo(x0, TOP_H);
  } else {
    ctx.moveTo(x1, 0);
    ctx.lineTo(x0, 0);
    ctx.lineTo(x0, TOP_H - r);
    ctx.quadraticCurveTo(x0, TOP_H, x0 + r, TOP_H);
    ctx.lineTo(x1, TOP_H);
  }
}
function drawBox(ctx: Ctx, x0: number, x1: number, roundRight: boolean) {
  const g = ctx.createLinearGradient(0, 0, 0, TOP_H);
  g.addColorStop(0, P.boxTop);
  g.addColorStop(1, "#262b2e");
  boxShape(ctx, x0, x1, roundRight);
  ctx.closePath();
  ctx.fillStyle = g;
  ctx.fill();
  boxShape(ctx, x0, x1, roundRight);
  ctx.strokeStyle = P.border;
  ctx.lineWidth = 1;
  ctx.stroke();
}
// Letters stacked down the box's edge: N/A/V or C/O/M.
function stacked(ctx: Ctx, letters: string, x: number) {
  // Native figure: 11 px capitals with tops at y 7, 22, 37.
  letters.split("").forEach((c, i) => text(ctx, c, x, 15 + i * 15, P.white, 15, "center", 700));
}
function tuneBox(ctx: Ctx, x0: number, x1: number, row: number) {
  ctx.strokeStyle = P.tuneBox;
  ctx.lineWidth = 1.5;
  ctx.strokeRect(x0 + 0.75, ROW_TOP[row] + 0.25, x1 - x0 - 1.5, 25);
}
function arrow(ctx: Ctx, x: number, y: number) {
  // A double-headed horizontal arrow, cyan.
  const w = 16;
  y -= 2.5; // the arrow sits on the digits' centre line, 3 px above the text's middle baseline
  ctx.strokeStyle = P.cyan;
  ctx.fillStyle = P.cyan;
  ctx.lineWidth = 2;
  line(ctx, x - w / 2 + 3, y, x + w / 2 - 3, y, P.cyan, 2);
  for (const d of [-1, 1]) {
    ctx.beginPath();
    ctx.moveTo(x + (d * w) / 2, y);
    ctx.lineTo(x + (d * w) / 2 - d * 5, y - 4.5);
    ctx.lineTo(x + (d * w) / 2 - d * 5, y + 4.5);
    ctx.closePath();
    ctx.fill();
  }
}
function crossOut(ctx: Ctx, x0: number, x1: number, row: number) {
  const y0 = ROW_TOP[row] + 1, y1 = ROW_TOP[row] + 24;
  line(ctx, x0, y0, x1, y1, P.red, 2);
  line(ctx, x0, y1, x1, y0, P.red, 2);
}

export function drawNavBox(ctx: Ctx, s: BarState) {
  const r = s.radios;
  drawBox(ctx, 0, 250.5, true); // right edge x 250 (native)
  stacked(ctx, "NAV", 6);
  const now = performance.now();
  for (let i = 0; i < 2; i++) {
    const y = ROW_Y[i];
    const n = r.nav[i];
    text(ctx, String(i + 1), 18.5, y - 2, P.white, 16, "center", 500);
    if (n.failed) {
      crossOut(ctx, 26, 250, i);
      continue;
    }
    const tuned = r.navTuned === i;
    const volume = tuned && now < r.volumeShownUntil.nav[i];
    if (volume) {
      // "VOL 42%" in place of the standby frequency and the arrow.
      text(ctx, "VOL", 30, y + 1, P.white, 15, "left", 500);
      text(ctx, `${Math.round(n.volume)}%`, 66, y, P.cyan, 21, "left", 500);
    } else {
      if (tuned) tuneBox(ctx, 28, 103, i);
      text(ctx, fmtNav(n.standby), 65, y, tuned ? P.white : P.grey, FREQ, "center", 500);
      if (n.ident) text(ctx, "ID", 113, y + 1, P.white, 14, "center", 500);
      else if (tuned) arrow(ctx, 113, y);
    }
    const green = s.navSourceIndex === i;
    text(ctx, fmtNav(n.active), 161, y, green ? P.green : P.white, FREQ, "center", 500);
    const ident = s.navIdents[i];
    if (ident) drawNavIdent(ctx, ident, fmtNav(n.active), y, green ? P.green : P.white);
  }
}

// The decoded ident, right-aligned at the box edge beside the active frequency (PG Fig 4-8 "TOP",
// Fig 7-22 "IPVL": the same size whatever its length, about 13 px clear of the digits). Roboto is
// wider than the unit's font, so a 4-letter localizer ident ("IOLM", "IWMW") would run into the
// last digit: it is narrowed to the room left, never less than 6 px from the frequency.
function drawNavIdent(ctx: Ctx, ident: string, active: string, y: number, color: string) {
  const RIGHT = 247, SIZE = 21;
  font(ctx, FREQ, 500);
  const freqRight = 161 + ctx.measureText(active).width / 2;
  const room = RIGHT - (freqRight + 6);
  font(ctx, SIZE, 500);
  if (ctx.measureText(ident).width <= room) return text(ctx, ident, RIGHT, y + 1, color, SIZE, "right", 500);
  font(ctx, SIZE, 500, true);
  const w = ctx.measureText(ident).width;
  ctx.save();
  ctx.translate(RIGHT, y + 1);
  ctx.scale(Math.min(1, room / w), 1);
  ctx.fillStyle = color;
  ctx.textAlign = "right";
  ctx.textBaseline = "middle";
  ctx.fillText(ident, 0, 0);
  ctx.restore();
  font(ctx, SIZE, 500);
}

export function drawComBox(ctx: Ctx, s: BarState) {
  const r = s.radios;
  drawBox(ctx, 773.5, 1024.5, false); // left edge x 773 (native)
  stacked(ctx, "COM", 1016);
  const now = performance.now();
  for (let i = 0; i < 2; i++) {
    const y = ROW_Y[i];
    const c = r.com[i];
    text(ctx, String(i + 1), 1004.5, y - 2, P.white, 16, "center", 500);
    if (c.failed) {
      crossOut(ctx, 776, 996, i);
      continue;
    }
    const tuned = r.comTuned === i;
    const green = r.split || r.comMic === i;
    text(ctx, fmtCom(c.active, c.spacing833), 837, y, green ? P.green : P.white, COM_FREQ, "center", 500);
    const volume = tuned && now < r.volumeShownUntil.com[i];
    // Between the fields: TX, RX, SQ, or the transfer arrow on the tuning box's row (not while the
    // volume shows there: PG Fig 4-3 item 8).
    const receiving = c.receiving || !!s.comReceive[i];
    if (c.transmitting) text(ctx, "TX", 892, y + 1, P.white, 14, "center", 500);
    else if (receiving) text(ctx, "RX", 892, y + 1, P.white, 14, "center", 500);
    else if (c.squelchOff) text(ctx, "SQ", 892, y + 1, P.white, 14, "center", 500);
    else if (tuned && !volume) arrow(ctx, 892, y);
    if (volume) {
      // "35% VOL" in place of the standby frequency, ending at the box's right field edge.
      font(ctx, 15, 500);
      const vw = ctx.measureText("VOL").width;
      text(ctx, "VOL", 994, y + 1, P.white, 15, "right", 500);
      text(ctx, `${Math.round(c.volume)}%`, 990 - vw, y, P.cyan, 21, "right", 500);
    } else {
      if (tuned) tuneBox(ctx, 905, 994, i);
      text(ctx, fmtCom(c.standby, c.spacing833), 949, y, tuned ? P.white : P.grey, COM_FREQ, "center", 500);
    }
  }
}

// The PFD's station-name strip under the COM box (x 773-1022, y 57-82): the facility the active
// transmit frequency belongs to, in green, when the database knows it.
export function drawComStation(ctx: Ctx, radios: Radios) {
  const c = radios.com[radios.comMic];
  if (!c || c.failed || !c.station) return;
  ctx.beginPath();
  ctx.roundRect(773, 57, 249, 25, 5);
  ctx.fillStyle = "rgba(38,43,46,0.94)";
  ctx.fill();
  ctx.strokeStyle = "#4b5258";
  ctx.lineWidth = 1;
  ctx.stroke();
  text(ctx, c.station.toUpperCase(), 897, 70, P.green, 19, "center", 600);
}

export function drawFrame(ctx: Ctx) {
  // The thin separator lines of the screen furniture are drawn by each part; nothing else.
  void ctx;
}

export function runsCenter(ctx: Ctx, parts: [string, string, number][], x: number, y: number) {
  // Kept for callers of the earlier helper.
  let w = 0;
  for (const [t, , size] of parts) {
    font(ctx, size, 500);
    w += ctx.measureText(t).width;
  }
  let at = x - w / 2;
  for (const [t, color, size] of parts) {
    text(ctx, t, at, y, color, size, "left", 500);
    font(ctx, size, 500);
    at += ctx.measureText(t).width;
  }
}
