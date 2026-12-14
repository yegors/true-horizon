// The AFCS Status Box: row 2 of the PFD's top-centre box (x 258-766, y 27-54). Three fields split
// by grey rules at x 381 and 497: lateral (armed small and white on the left, active large and
// green), the autopilot's status in the middle, and vertical (active, its reference, two armed
// slots). Positions and type sizes measured from the pilot's guide's 1:1 crops (PG 359-385).
//
// Also the AFCS's other marks on the PFD: MAXSPD in the airspeed reference box, and ESP's roll
// limit indicators on the roll scale.
import { COL, Ctx, font } from "../gdu/draw";
import type { Afcs } from "./afcs";

const X0 = 258, X1 = 766, Y0 = 27, Y1 = 54;
const SEP1 = 381.5, SEP2 = 497.5;
const BASE = 48.5; // text baseline
// Where things sit (left edges unless noted).
const LAT_ARMED_X = 263;
const LAT_ACTIVE_X = 318;
const AP_CX = 431.5;
const VER_ACTIVE_X = 502;
const REF_RIGHT = 640;
const SLOT1_X = 660;
const SLOT2_RIGHT = 760;
// Type: cap heights of about 17 (active), 14 (reference digits), 12 (armed) and 10 px (units).
const ACTIVE = 24, REF = 20, ARMED = 17, UNIT = 14;
const SQUEEZE = 0.9; // the display face is narrower than Roboto

const WHITE = "#ffffff";
const YELLOW = COL.yellow;
const RED = "#e8141c";

function w(ctx: Ctx, s: string, size: number, weight = 500) {
  font(ctx, size, weight);
  return ctx.measureText(s).width * SQUEEZE;
}
// Draws condensed text with its left edge at x on the baseline.
function put(ctx: Ctx, s: string, x: number, color: string, size: number, weight = 500) {
  font(ctx, size, weight);
  ctx.save();
  ctx.translate(x, BASE);
  ctx.scale(SQUEEZE, 1);
  ctx.fillStyle = color;
  ctx.textAlign = "left";
  ctx.textBaseline = "alphabetic";
  ctx.fillText(s, 0, 0);
  ctx.restore();
}
// A filled box behind a text, the height of the row's large type.
function box(ctx: Ctx, x: number, width: number, fill: string, stroke?: string) {
  ctx.beginPath();
  ctx.roundRect(Math.round(x - 3) + 0.5, 30.5, Math.round(width + 6), 21, 2);
  ctx.fillStyle = fill;
  ctx.fill();
  if (stroke) {
    ctx.strokeStyle = stroke;
    ctx.lineWidth = 1;
    ctx.stroke();
  }
}

export function flashPhase(simT: number, since = 0): boolean {
  // 1 Hz, half on [EST], each flash in its "on" half the moment it starts (a mode change, a
  // disconnect: the pilot sees it at once, never a blank half second first).
  const t = simT - since;
  return t < 0 || t % 1 < 0.5;
}

export function drawAfcsStatus(ctx: Ctx, afcs: Afcs, simT: number, powered: boolean) {
  ctx.save();
  // The row's ground: the box's dark slate, with the two field rules.
  const g = ctx.createLinearGradient(0, Y0, 0, Y1);
  g.addColorStop(0, "#2e3843");
  g.addColorStop(1, "#353c42");
  ctx.fillStyle = g;
  ctx.fillRect(X0 + 1, Y0, X1 - X0 - 2, Y1 - Y0 - 1);
  const rule = ctx.createLinearGradient(0, Y0, 0, Y1);
  rule.addColorStop(0, "#b8bec6");
  rule.addColorStop(1, "#767a80");
  ctx.fillStyle = rule;
  ctx.fillRect(Math.floor(SEP1), Y0, 1, Y1 - Y0 - 1);
  ctx.fillRect(Math.floor(SEP2), Y0, 1, Y1 - Y0 - 1);
  if (!powered) {
    ctx.restore();
    return;
  }
  const green = COL.green;

  // ---- Lateral -------------------------------------------------------------------------------
  if (afcs.fdOn) {
    const armed = afcs.latArmedText();
    if (armed) put(ctx, armed, LAT_ARMED_X, WHITE, ARMED);
    const lf = afcs.latFlash;
    const on = !!lf && flashPhase(simT, lf.since);
    if (lf && lf.kind === "lost") {
      // The lost mode's name, black on yellow, flashing; the field is otherwise empty meanwhile.
      if (on) {
        box(ctx, LAT_ACTIVE_X, w(ctx, lf.text, ACTIVE), YELLOW);
        put(ctx, lf.text, LAT_ACTIVE_X, "#000", ACTIVE);
      }
    } else {
      const txt = afcs.lat;
      if (lf && lf.kind === "change" && on) {
        box(ctx, LAT_ACTIVE_X, w(ctx, txt, ACTIVE), green);
        put(ctx, txt, LAT_ACTIVE_X, "#000", ACTIVE);
      } else put(ctx, txt, LAT_ACTIVE_X, green, ACTIVE);
    }
  }

  // ---- Centre: the autopilot's status and the AFCS alerts ----------------------------------
  drawCentre(ctx, afcs, simT);

  // ---- Vertical ------------------------------------------------------------------------------
  if (afcs.fdOn) {
    const vf = afcs.verFlash;
    const on = !!vf && flashPhase(simT, vf.since);
    if (vf && vf.kind === "lost") {
      if (on) {
        box(ctx, VER_ACTIVE_X, w(ctx, vf.text, ACTIVE), YELLOW);
        put(ctx, vf.text, VER_ACTIVE_X, "#000", ACTIVE);
      }
    } else {
      const txt = afcs.ver;
      if (vf && vf.kind === "change" && on) {
        box(ctx, VER_ACTIVE_X, w(ctx, txt, ACTIVE), green);
        put(ctx, txt, VER_ACTIVE_X, "#000", ACTIVE);
      } else put(ctx, txt, VER_ACTIVE_X, green, ACTIVE);
      const ref = afcs.verticalRefText();
      if (ref) {
        const dw = w(ctx, ref.arrow + ref.digits, REF), uw = w(ctx, ref.unit, UNIT);
        const x = REF_RIGHT - dw - uw;
        put(ctx, ref.arrow + ref.digits, x, green, REF);
        put(ctx, ref.unit, x + dw, green, UNIT);
      }
    }
    const slots = afcs.armedSlots();
    const ack = afcs.vnavAckFlashing && flashPhase(simT, afcs.vnavAckSince);
    if (slots.slot1) {
      if (ack && slots.vpthSlot === 1) {
        box(ctx, SLOT1_X, w(ctx, slots.slot1, ARMED), WHITE);
        put(ctx, slots.slot1, SLOT1_X, "#000", ARMED);
      } else put(ctx, slots.slot1, SLOT1_X, WHITE, ARMED);
    }
    if (slots.slot2) {
      const sw = w(ctx, slots.slot2, ARMED);
      if (ack && slots.vpthSlot === 2) {
        box(ctx, SLOT2_RIGHT - sw, sw, WHITE);
        put(ctx, slots.slot2, SLOT2_RIGHT - sw, "#000", ARMED);
      } else put(ctx, slots.slot2, SLOT2_RIGHT - sw, WHITE, ARMED);
    }
  }
  ctx.restore();
}

function centred(ctx: Ctx, s: string, color: string, size: number, weight = 500) {
  put(ctx, s, AP_CX - w(ctx, s, size, weight) / 2, color, size, weight);
}
// A boxed alert tag in the centre field (Table 7-6): about 46 x 21 px.
function tag(ctx: Ctx, s: string, fill: string, textColor: string, stroke?: string) {
  const tw = w(ctx, s, 22);
  const bw = Math.max(46, tw + 8);
  ctx.beginPath();
  ctx.rect(Math.round(AP_CX - bw / 2) + 0.5, 30.5, Math.round(bw), 21);
  ctx.fillStyle = fill;
  ctx.fill();
  if (stroke) {
    ctx.strokeStyle = stroke;
    ctx.lineWidth = 1;
    ctx.stroke();
  }
  put(ctx, s, AP_CX - tw / 2, textColor, 22);
}

function drawCentre(ctx: Ctx, afcs: Afcs, simT: number) {
  // Priority [EST]: disconnect flash, failures, the pre-flight test, mistrim, CWS, AP.
  const d = afcs.disc;
  if (d && !afcs.apOn) {
    const on = flashPhase(simT, d.since);
    if (d.kind === "manual") {
      if (on) centred(ctx, "AP", YELLOW, ACTIVE);
    } else {
      // Red and white: white on red, then red on white.
      const tw = w(ctx, "AP", ACTIVE);
      if (on) {
        box(ctx, AP_CX - tw / 2, tw, RED);
        centred(ctx, "AP", WHITE, ACTIVE);
      } else {
        box(ctx, AP_CX - tw / 2, tw, WHITE);
        centred(ctx, "AP", RED, ACTIVE);
      }
    }
    return;
  }
  const f = afcs.failures;
  const fail = f.ptch ? "PTCH" : f.roll ? "ROLL" : f.afcs ? "AFCS" : f.ptrm || afcs.ptrmStuck ? "PTRM" : null;
  if (fail) return tag(ctx, fail, RED, WHITE);
  // Waiting for the test, or the servos and GIA 2 unpowered (the avionic bus shed): the system
  // failure, AP and MET unavailable (Table 7-6; AFM 4A: red AFCS until the test passes).
  if (afcs.pft === "wait" || afcs.pft === "off") return tag(ctx, "AFCS", RED, WHITE);
  // The test running: black on a white box, as Table 7-6 draws it (AFM: "a white boxed PFT").
  if (afcs.pft === "run") return tag(ctx, "PFT", WHITE, "#000");
  if (afcs.pft === "fail") return tag(ctx, "PFT", RED, WHITE);
  if (afcs.mistrim && afcs.apOn) return tag(ctx, afcs.mistrim, YELLOW, "#000");
  if (afcs.cws && afcs.apOn) return centred(ctx, "CWS", WHITE, ACTIVE);
  if (afcs.apOn) return centred(ctx, "AP", COL.green, ACTIVE);
}

// MAXSPD in the airspeed reference box above the tape, flashing yellow (PG 387): drawn over the
// box, which shows it instead of the FLC reference. Fig 7-32 shows both halves of the flash:
// black on a yellow box, then yellow on the box's dark ground.
export function drawMaxSpd(ctx: Ctx, afcs: Afcs, simT: number, opts: { asiX: number; asiW: number }) {
  if (!afcs.maxSpd || !afcs.fdOn) return;
  ctx.save();
  // The box the PFD draws above the tape for the FLC reference (x, y 85, w, 30, top corners round).
  const x = opts.asiX, y = 85, bw = opts.asiW, bh = 30;
  const inverse = flashPhase(simT, afcs.maxSpdSince);
  ctx.beginPath();
  ctx.roundRect(x, y, bw, bh, [6, 6, 0, 0]);
  ctx.fillStyle = "#1b1f22";
  ctx.fill();
  if (inverse) {
    ctx.beginPath();
    ctx.roundRect(x + 3, y + 3, bw - 6, bh - 5, 3);
    ctx.fillStyle = COL.yellow;
    ctx.fill();
  }
  font(ctx, 21, 500);
  ctx.translate(x + bw / 2, y + bh / 2 + 1);
  ctx.scale(0.86, 1);
  ctx.fillStyle = inverse ? "#000" : COL.yellow;
  ctx.textAlign = "center";
  ctx.textBaseline = "middle";
  ctx.fillText("MAXSPD", 0, 0);
  ctx.restore();
}

// The Vertical Speed Reference readout above the VSI (Fig 7-8): cyan digits in a dark box at the
// top of the vertical speed scale, beside the Selected Altitude box (where the VNV target altitude
// goes in a VNAV descent).
export function drawVsReference(ctx: Ctx, fpm: number) {
  ctx.save();
  ctx.beginPath();
  ctx.roundRect(810, 85, 62, 26, [0, 6, 6, 0]);
  ctx.fillStyle = "#1b1f22";
  ctx.fill();
  font(ctx, 20, 500);
  ctx.fillStyle = COL.cyan;
  ctx.textAlign = "right";
  ctx.textBaseline = "alphabetic";
  ctx.fillText(String(Math.round(fpm)), 866, 105);
  ctx.restore();
}

// ESP's roll limit indicators: a pair of short parallel white bars across the roll scale's arc at
// each limit (45 deg, or 30 on the side where ESP is engaged), PG 438. Drawn in the roll scale's
// frame: fixed to the screen, or turning with the horizon when the PFD's scale does (rollScaleTurns).
export function drawEspTicks(ctx: Ctx, afcs: Afcs, opts: { attCx: number; attCy: number; rollRadius: number; roll: number; scaleTurns: boolean }) {
  const ticks = afcs.esp.indicators();
  if (!ticks) return;
  ctx.save();
  ctx.translate(opts.attCx, opts.attCy);
  if (opts.scaleTurns) ctx.rotate((-opts.roll * Math.PI) / 180);
  const r = opts.rollRadius;
  for (const [side, at] of [[-1, ticks.left], [1, ticks.right]] as const) {
    const a = ((side * at - 90) * Math.PI) / 180;
    ctx.save();
    ctx.rotate(a + Math.PI / 2);
    ctx.translate(0, -r);
    for (const [color, width] of [["rgba(0,0,0,0.6)", 4], [WHITE, 2]] as const) {
      ctx.strokeStyle = color;
      ctx.lineWidth = width;
      for (const dx of [-3, 3]) {
        ctx.beginPath();
        ctx.moveTo(dx, -11);
        ctx.lineTo(dx, 11);
        ctx.stroke();
      }
    }
    ctx.restore();
  }
  ctx.restore();
}

// ESP's Pitch Limit Indicator (Fig 8-46): a white shallow inverted V with short teeth standing on
// it and taller legs at its ends, centred on the pitch ladder at the pitch where the angle of attack
// protection engages; it moves with the ladder (pitch and roll). Drawn in the ladder's own frame and
// clip; `pitchPx` is the ladder's degrees-to-pixels (the scale differs with SVT).
export function drawPitchLimit(ctx: Ctx, opts: { attCx: number; attCy: number; pitch: number; roll: number; limit: number; pitchPx: (deg: number) => number }) {
  ctx.save();
  ctx.beginPath();
  ctx.rect(opts.attCx - 135, 112, 270, 318); // the ladder's window
  ctx.clip();
  ctx.translate(opts.attCx, opts.attCy);
  ctx.rotate((-opts.roll * Math.PI) / 180);
  ctx.translate(0, opts.pitchPx(opts.pitch) - opts.pitchPx(opts.limit));
  // Measured from the figure at the PFD's ladder scale: 88 px wide, the apex 4 px above the ends.
  const half = 44, rise = 4;
  const base = (x: number) => -rise * (1 - Math.abs(x) / half);
  const path = () => {
    ctx.beginPath();
    ctx.moveTo(-half, -12);
    ctx.lineTo(-half, base(-half));
    ctx.lineTo(0, base(0));
    ctx.lineTo(half, base(half));
    ctx.lineTo(half, -12);
    for (let x = -30; x <= 30; x += 10) {
      const b = base(x);
      ctx.moveTo(x, b);
      ctx.lineTo(x, b - (x === 0 ? 9 : 7));
    }
  };
  ctx.lineCap = "butt";
  ctx.lineJoin = "miter";
  path();
  ctx.strokeStyle = "rgba(0,0,0,0.55)";
  ctx.lineWidth = 4;
  ctx.stroke();
  path();
  ctx.strokeStyle = WHITE;
  ctx.lineWidth = 2;
  ctx.stroke();
  ctx.restore();
}
