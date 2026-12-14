// The PFD navigation status box (top centre, row 1): the active leg with its leg symbol, or a
// flight plan annunciation, on the left; DIS and BRG to the active waypoint, or an annunciation, on
// the right.
//
// Leg symbols (magenta glyphs drawn in place of the arrow between the FROM and TO identifiers):
// active leg, direct-to, left/right procedure turn, left/right holding pattern, vector to final, and
// left/right DME arc / radius-to-fix.
import { COL, Ctx, font, line, roundRect } from "../gdu/draw";
import { capText, valueUnit } from "./tapes";

export type LegGlyph = "leg" | "direct" | "ptL" | "ptR" | "holdL" | "holdR" | "vtf" | "arcL" | "arcR";

// A run of text or a glyph, laid out left to right and centred in the field.
export type Part = { text: string; size: number; color: string } | { glyph: LegGlyph; color: string };

const GLYPH_W: Record<LegGlyph, number> = { leg: 24, direct: 34, ptL: 38, ptR: 38, holdL: 38, holdR: 38, vtf: 38, arcL: 32, arcR: 32 };
const GAP = 8;

function partWidth(ctx: Ctx, p: Part): number {
  if ("glyph" in p) return GLYPH_W[p.glyph] + 2 * GAP;
  font(ctx, p.size, 500);
  return ctx.measureText(p.text).width;
}

// Draws one glyph with its left edge at x, centred on cy.
export function drawGlyph(ctx: Ctx, g: LegGlyph, x: number, cy: number, c: string) {
  ctx.save();
  ctx.lineJoin = "round";
  ctx.lineCap = "round";
  const stroke = (w = 3) => {
    ctx.strokeStyle = c;
    ctx.lineWidth = w;
    ctx.stroke();
  };
  const head = (tx: number, ty: number, dx: number, dy: number, len = 9, half = 6) => {
    // A filled arrowhead at (tx,ty) pointing along (dx,dy).
    const n = Math.hypot(dx, dy) || 1;
    const ux = dx / n, uy = dy / n;
    ctx.beginPath();
    ctx.moveTo(tx, ty);
    ctx.lineTo(tx - ux * len - uy * half, ty - uy * len + ux * half);
    ctx.lineTo(tx - ux * len + uy * half, ty - uy * len - ux * half);
    ctx.closePath();
    ctx.fillStyle = c;
    ctx.fill();
  };
  switch (g) {
    case "leg": {
      // A filled arrow: native figure (p114) 24 px long, 4 px shaft, 12 px head.
      ctx.beginPath();
      ctx.moveTo(x, cy - 2);
      ctx.lineTo(x + 13, cy - 2);
      ctx.lineTo(x + 13, cy - 6);
      ctx.lineTo(x + 24, cy);
      ctx.lineTo(x + 13, cy + 6);
      ctx.lineTo(x + 13, cy + 2);
      ctx.lineTo(x, cy + 2);
      ctx.closePath();
      ctx.fillStyle = c;
      ctx.fill();
      break;
    }
    case "direct": {
      // An outlined "D" with a filled arrow through it.
      ctx.beginPath();
      ctx.moveTo(x + 3, cy - 10);
      ctx.lineTo(x + 12, cy - 10);
      ctx.arc(x + 12, cy, 10, -Math.PI / 2, Math.PI / 2);
      ctx.lineTo(x + 3, cy + 10);
      ctx.closePath();
      stroke(2.6);
      ctx.beginPath();
      ctx.moveTo(x, cy - 2.5);
      ctx.lineTo(x + 24, cy - 2.5);
      ctx.lineTo(x + 24, cy - 8);
      ctx.lineTo(x + 34, cy);
      ctx.lineTo(x + 24, cy + 8);
      ctx.lineTo(x + 24, cy + 2.5);
      ctx.lineTo(x, cy + 2.5);
      ctx.closePath();
      ctx.fillStyle = c;
      ctx.fill();
      break;
    }
    case "ptL":
    case "ptR": {
      // The outbound course line with a 45 degree excursion and a teardrop back (mirrored for left).
      const s = g === "ptR" ? 1 : -1;
      const ox = g === "ptR" ? x : x + 38;
      const X = (d: number) => ox + s * d;
      ctx.beginPath();
      ctx.moveTo(X(0), cy + 6);
      ctx.lineTo(X(24), cy + 6);
      stroke(2.4);
      ctx.beginPath();
      ctx.moveTo(X(20), cy + 6);
      ctx.lineTo(X(30), cy - 6);
      ctx.quadraticCurveTo(X(37), cy - 12, X(36), cy - 3);
      ctx.quadraticCurveTo(X(34), cy + 5, X(26), cy + 3);
      stroke(2.4);
      head(X(4), cy + 6, -s, 0, 7, 4.5);
      for (const d of [9, 14]) {
        ctx.beginPath();
        ctx.arc(X(d), cy + 6, 1.4, 0, Math.PI * 2);
        ctx.fillStyle = c;
        ctx.fill();
      }
      break;
    }
    case "holdL":
    case "holdR": {
      // A racetrack with the inbound leg marked by a tick on the fix end.
      ctx.beginPath();
      const r = 7;
      ctx.moveTo(x + 6 + r, cy - r);
      ctx.lineTo(x + 32 - r, cy - r);
      ctx.arc(x + 32 - r, cy, r, -Math.PI / 2, Math.PI / 2);
      ctx.lineTo(x + 6 + r, cy + r);
      ctx.arc(x + 6 + r, cy, r, Math.PI / 2, (3 * Math.PI) / 2);
      ctx.closePath();
      stroke(2.6);
      const ty = g === "holdR" ? cy + r : cy - r;
      line(ctx, x, ty, x + 38, ty, c, 2.6);
      break;
    }
    case "vtf": {
      font(ctx, 24, 700);
      ctx.fillStyle = c;
      ctx.textAlign = "left";
      ctx.textBaseline = "alphabetic";
      ctx.fillText("vtf", x, cy + 7);
      break;
    }
    case "arcL":
    case "arcR": {
      // A curved arrow, concave down; it bends right (arcR) or left (arcL).
      const r = 12;
      ctx.beginPath();
      if (g === "arcR") ctx.arc(x + 15, cy + 9, r, Math.PI * 1.05, Math.PI * 1.9);
      else ctx.arc(x + 17, cy + 9, r, Math.PI * 1.1, Math.PI * 1.95);
      stroke(4.5);
      if (g === "arcR") head(x + 30, cy + 8, 0.35, 1, 10, 7);
      else head(x + 2, cy + 8, -0.35, 1, 10, 7);
      break;
    }
  }
  ctx.restore();
}

// Lays out the parts centred at cx on the row centred at cy.
export function drawParts(ctx: Ctx, parts: Part[], cx: number, cy: number, maxW: number) {
  let w = 0;
  for (const p of parts) w += partWidth(ctx, p);
  const k = w > maxW ? maxW / w : 1;
  ctx.save();
  ctx.translate(cx, cy);
  ctx.scale(k, 1);
  let at = -w / 2;
  for (const p of parts) {
    const pw = partWidth(ctx, p);
    if ("glyph" in p) drawGlyph(ctx, p.glyph, at + GAP, 0, p.color);
    else {
      font(ctx, p.size, 500);
      ctx.fillStyle = p.color;
      ctx.textAlign = "left";
      ctx.textBaseline = "alphabetic";
      ctx.fillText(p.text, at, p.size * 0.356);
    }
    at += pw;
  }
  ctx.restore();
}

// The right field: DIS and BRG (values magenta, amber in DR; dashes with no active waypoint), or an
// annunciation in black on a white box.
export function drawDisBrg(ctx: Ctx, valid: boolean, dis: number, brg: number, amber: boolean, trueSfx: boolean, msg: string | null) {
  const vc = amber ? COL.yellow : COL.magenta;
  if (msg) {
    roundRect(ctx, 541, 3, 222, 22, 3, "#fff");
    capText(ctx, msg, 652, 14, "#000", 17, "center", 500);
    return;
  }
  // Native figure (p114): labels regular weight, values 14 px digits with baseline y 20, NM ends x 640, BRG ends x 749.
  capText(ctx, "DIS", 543, 14, "#fff", 15, "left", 400);
  if (valid) {
    const d = dis < 100 ? dis.toFixed(1) : String(Math.round(dis));
    valueUnit(ctx, [[d, vc, 20], ["NM", vc, 14]], 641, 21, "right");
  } else valueUnit(ctx, [["__._", COL.magenta, 20], ["NM", COL.magenta, 14]], 641, 21, "right");
  capText(ctx, "BRG", 667, 14, "#fff", 15, "left", 400);
  const b = `${String(Math.round(brg) % 360 || 360).padStart(3, "0")}°${trueSfx ? "T" : ""}`;
  valueUnit(ctx, [[valid ? b : "___°", valid ? vc : COL.magenta, 20]], 751, 21, "right");
}
