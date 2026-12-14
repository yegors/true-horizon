// The attitude indicator: horizon, pitch ladder, roll scale and pointer, slip/skid, the aircraft
// symbol and the single-cue flight director. With synthetic vision on, the sky and terrain are the
// SVT's (drawn underneath on the WebGL layer); here the horizon is then the zero-pitch line, with
// the horizon heading marks and the flight path marker, and the ladder is magnified.
import { COL, Ctx, line, outlined, poly, text } from "../gdu/draw";

export const ATT = {
  cx: 460, // the aircraft reference point
  cy: 285,
  pxPerDeg: 6.8, // without SVT
  pxPerDegSvt: 14.3, // with SVT terrain: +10 / -7.5 visible
  focal: 819, // the SVT camera (14.3 px/deg at the centre; 30 deg left, 35 deg right)
  rollRadius: 195,
};

// Native figures: with SVT the roll scale's radius is 6 px less (zero triangle y 75 vs 69; the
// same centre).
export function rollRadiusFor(svt: boolean) {
  return svt ? ATT.rollRadius - 6 : ATT.rollRadius;
}
// The radius the roll scale was last drawn with, for the overlays on it (ESP limit marks).
export const ROLL_NOW = { r: ATT.rollRadius, svt: false };

export const SKY_TOP = "#1860a8";
export const SKY_HORIZON = "#3c6db6"; // native figure p114: #1860ac down to 165 px above the horizon, then lighter
export const GROUND = "#654224";

export interface AttitudeView {
  valid: boolean;
  pitch: number;
  roll: number;
  slip: number; // g, + = ball right
  svt: boolean;
  fd?: { pitch: number; roll: number } | null; // command bars (attitude the FD asks for)
  unusual: boolean; // extreme attitude: the declutter
  headingMag: number;
  trackMag: number;
  showHorizonHeadings: boolean;
  // Flight path marker (SVT only): flight path angle (deg, + up) and drift (track - heading, deg).
  fpm?: { fpa: number; drift: number } | null;
  aligning?: boolean;
  dim?: boolean; // the attitude failed: dark field, dimmed scale and symbol
  // Covers the SVT overlay calls between the background and the ladder.
  afterBackground?: () => void;
}

const rad = (d: number) => (d * Math.PI) / 180;

export function pxPerDeg(svt: boolean) {
  return svt ? ATT.pxPerDegSvt : ATT.pxPerDeg;
}
// Pitch to screen pixels (up positive). Without SVT the native figures (p114, p120, p260) put the
// ladder lines 17 px apart per 2.5 deg out to 10 deg, then 18 px (20 deg at 140 px, not 136).
export function pitchPx(p: number, svt: boolean) {
  if (svt) return p * ATT.pxPerDegSvt;
  const a = Math.abs(p);
  return Math.sign(p) * (ATT.pxPerDeg * Math.min(a, 10) + 7.2 * Math.max(0, a - 10));
}

// The background and the horizon: sky and ground (or nothing, under SVT), the white horizon line
// across the whole screen.
export function drawAttitudeBackground(ctx: Ctx, v: AttitudeView) {
  const { cx, cy } = ATT;
  const k = pxPerDeg(v.svt);
  ctx.save();
  ctx.translate(cx, cy);
  ctx.rotate(rad(-v.roll));
  const hy = pitchPx(v.pitch, v.svt);
  if (!v.svt) {
    // Sky: lighter toward the horizon. Ground: flat brown.
    const g1 = ctx.createLinearGradient(0, hy - 165, 0, hy);
    g1.addColorStop(0, SKY_TOP);
    g1.addColorStop(1, SKY_HORIZON);
    ctx.fillStyle = g1;
    ctx.fillRect(-1600, hy - 2000, 3200, 2000);
    ctx.fillStyle = GROUND;
    ctx.fillRect(-1600, hy, 3200, 2000);
  }
  // The horizon (or zero-pitch) line, white, the full width of the screen.
  line(ctx, -1600, hy, 1600, hy, "#ffffff", 2);
  ctx.restore();
}

// Heading marks along the zero-pitch line (SVT HDG LBL): three digits every 30 degrees, placed in
// the SVT's perspective, not behind the tapes.
export function drawHorizonHeadings(ctx: Ctx, v: AttitudeView) {
  const { cx, cy, focal } = ATT;
  const k = pxPerDeg(true);
  ctx.save();
  // Not behind the airspeed and altitude tapes.
  ctx.beginPath();
  ctx.rect(0, 56, 1024, 684);
  ctx.rect(155, 85, 86, 396);
  ctx.rect(704, 85, 152, 396);
  ctx.clip("evenodd");
  ctx.translate(cx, cy);
  ctx.rotate(rad(-v.roll));
  const hy = v.pitch * k;
  for (let h = 0; h < 360; h += 30) {
    const d = ((h - v.headingMag + 540) % 360) - 180;
    if (d < -45 || d > 50) continue;
    const x = focal * Math.tan(rad(d));
    outlined(ctx, String(h).padStart(3, "0"), x, hy - 11, "#fff", 15, "center", 500);
  }
  ctx.restore();
}

// The flight path marker: where the aircraft is going (SVT only, ground speed above 30 kt).
export function drawFpm(ctx: Ctx, v: AttitudeView) {
  if (!v.fpm) return;
  const { cx, cy, focal } = ATT;
  ctx.save();
  ctx.translate(cx, cy);
  ctx.rotate(rad(-v.roll));
  // Relative to the horizon: the flight-path angle above it, the drift beside the nose.
  const x = focal * Math.tan(rad(Math.max(-40, Math.min(40, v.fpm.drift))));
  const y = (v.pitch - v.fpm.fpa) * ATT.pxPerDegSvt;
  ctx.translate(x, y);
  ctx.rotate(rad(v.roll));
  const draw = (color: string, w: number) => {
    ctx.strokeStyle = color;
    ctx.lineWidth = w;
    ctx.beginPath();
    // Native figure p90: a 24 px ring, side stubs to 28 px out, the top stub 25 px up; a 3 px
    // light green stroke with a dark edge.
    ctx.arc(0, 0, 11.5, 0, Math.PI * 2);
    ctx.moveTo(-11.5, 0);
    ctx.lineTo(-28, 0);
    ctx.moveTo(11.5, 0);
    ctx.lineTo(28, 0);
    ctx.moveTo(0, -11.5);
    ctx.lineTo(0, -25);
    ctx.stroke();
  };
  draw("rgba(0,0,0,0.75)", 5);
  draw("#3fd84a", 3);
  ctx.restore();
}

// The pitch ladder (clipped to its window around the aircraft symbol) and the red chevrons.
export function drawPitchLadder(ctx: Ctx, v: AttitudeView) {
  const { cx, cy } = ATT;
  const k = pxPerDeg(v.svt);
  ctx.save();
  ctx.beginPath();
  ctx.rect(cx - 135, 112, 270, 318);
  ctx.clip();
  ctx.translate(cx, cy);
  ctx.rotate(rad(-v.roll));
  const hy = pitchPx(v.pitch, v.svt);
  const white = v.dim ? "rgba(255,255,255,0.35)" : "#fff";
  const step = 2.5;
  for (let p = -90; p <= 90; p += step) {
    if (p === 0) continue;
    const y = hy - pitchPx(p, v.svt);
    if (y < -260 || y > 260) continue;
    let half: number, label = false;
    if (v.svt) {
      // Native figure p90: 10 deg lines x 407-512, 5 deg lines x 434-485, both labelled.
      if (p % 10 === 0) {
        half = 52.5;
        label = true;
      } else if (p % 5 === 0) {
        half = 25.5;
        label = true;
      } else half = 12;
    } else if (p % 10 === 0) {
      half = 58;
      label = true;
    } else if (p % 5 === 0) half = 23.5;
    else if (Math.abs(p) < 20) half = 12;
    else continue;
    line(ctx, -half, y, half, y, white, 2);
    // No half-cut numbers at the clip edges.
    if (label && y > -160 && y < 134) {
      const s = String(Math.abs(p));
      const off = v.svt ? 16 : 15;
      // Digits centred on the line (the middle baseline sits 2.5 px above the digits' centre).
      outlined(ctx, s, -half - off, y + 2.5, white, 21, "center", 500);
      outlined(ctx, s, half + off, y + 2.5, white, 21, "center", 500);
    }
  }
  // Red chevrons pointing back to the horizon: nose high from +50 degrees, nose low from -30, every 10.
  if (!v.dim) {
    for (let p = 51; p <= 91; p += 10) chevron(ctx, hy - pitchPx(p, v.svt), k, 1);
    for (let p = -31; p >= -91; p -= 10) chevron(ctx, hy - pitchPx(p, v.svt), k, -1);
  }
  ctx.restore();
}

// One chevron: tip at y (pointing toward the horizon), 8.5 degrees tall at the non-SVT scale.
function chevron(ctx: Ctx, tipY: number, k: number, dir: 1 | -1) {
  if (tipY < -400 || tipY > 400) return;
  const h = Math.min(58, 8.5 * k) * dir; // nose high: the V opens upward (points down to the horizon)
  const w = 39, arm = 15;
  const top = tipY - h;
  poly(ctx, [-w, top, -w + arm * 1.3, top, 0, tipY - h * 0.34, w - arm * 1.3, top, w, top, arm * 0.55, tipY, -arm * 0.55, tipY], "#e8452a", "#7a1a10", 1.2);
}

export function drawRollScale(ctx: Ctx, v: AttitudeView) {
  const { cx, cy } = ATT;
  const r = rollRadiusFor(v.svt);
  ROLL_NOW.r = r;
  ROLL_NOW.svt = v.svt; // and the pitch scale in use (the overlays on the ladder: ESP's pitch limit indicator)
  const white = v.dim ? "rgba(255,255,255,0.4)" : "#fff";
  ctx.save();
  ctx.translate(cx, cy);
  // The arc and its marks are fixed to the screen.
  ctx.strokeStyle = white;
  ctx.lineWidth = 2;
  ctx.beginPath();
  ctx.arc(0, 0, r, rad(-150), rad(-30));
  ctx.stroke();
  for (const a of [-60, -45, -30, -20, -10, 10, 20, 30, 45, 60]) {
    const t = rad(a - 90);
    const long = Math.abs(a) === 30 || Math.abs(a) === 60;
    const len = long ? 22 : 11;
    line(ctx, Math.cos(t) * r, Math.sin(t) * r, Math.cos(t) * (r + len), Math.sin(t) * (r + len), white, 2);
  }
  // Zero: a fixed white triangle above the arc, pointing down.
  poly(ctx, [0, -r - 3, -11, -r - 20, 11, -r - 20], white);
  if (v.valid) {
    // The roll pointer and the slip/skid bar under it turn with the bank (sky pointer).
    ctx.rotate(rad(-Math.max(-180, Math.min(180, v.roll))));
    poly(ctx, [0, -r + 4, -10, -r + 21, 10, -r + 21], "#fff", "rgba(0,0,0,0.5)", 1);
    const off = Math.max(-40, Math.min(40, (v.slip / 0.1) * 24));
    poly(ctx, [-12 + off, -r + 25, 12 + off, -r + 25, 15 + off, -r + 31, -15 + off, -r + 31], "#fff", "rgba(0,0,0,0.5)", 1);
  }
  ctx.restore();
}

// The single-cue command bars: a magenta V a little larger than the aircraft symbol, behind it, at
// the commanded pitch and bank relative to the aircraft.
export function drawFlightDirector(ctx: Ctx, v: AttitudeView) {
  if (!v.fd || v.unusual || !v.valid) return;
  const { cx, cy } = ATT;
  const k = pxPerDeg(v.svt);
  const dPitch = Math.max(-25, Math.min(25, v.fd.pitch - v.pitch));
  const dRoll = Math.max(-45, Math.min(45, v.fd.roll - v.roll));
  ctx.save();
  ctx.translate(cx, cy - dPitch * k);
  ctx.rotate(rad(dRoll));
  // Two wedges meeting at the apex, upper faces lighter.
  poly(ctx, [0, 0, -128, 34, -122, 40, 0, 12], "#e040e0", "#200020", 1.2);
  poly(ctx, [0, 0, 128, 34, 122, 40, 0, 12], "#b030b0", "#200020", 1.2);
  ctx.restore();
}

export function drawAircraftSymbol(ctx: Ctx, dim = false) {
  const { cx, cy } = ATT;
  const yellow = dim ? "rgba(252,222,42,0.45)" : "#fcde2a";
  const shade = dim ? "rgba(160,130,20,0.45)" : "#a68a12";
  const edge = "rgba(0,0,0,0.85)";
  ctx.save();
  ctx.translate(cx, cy);
  // The single-cue delta (native figure p114): each wing a thin triangle from the nose, flat along
  // its bottom (y +30, x 72-114 out); the outer face yellow, the inner face darker.
  for (const s of [-1, 1]) {
    poly(ctx, [0, 0, s * 114, 28, s * 112, 30, s * 72, 30], undefined, edge, 2);
    poly(ctx, [0, 0, s * 114, 28, s * 112, 30, s * 95, 30], yellow);
    poly(ctx, [0, 0, s * 95, 30, s * 72, 30], shade);
  }
  // The horizon reference bars either side, rounded ends.
  for (const s of [-1, 1]) {
    ctx.beginPath();
    ctx.roundRect(s < 0 ? -210 : 164, -4, 46, 8, 4);
    ctx.fillStyle = yellow;
    ctx.fill();
    ctx.strokeStyle = edge;
    ctx.lineWidth = 1;
    ctx.stroke();
    line(ctx, s < 0 ? -207 : 167, 2, s < 0 ? -167 : 207, 2, shade, 2);
  }
  ctx.restore();
}

// The unusual-attitude band on SVT: a band of sky at the top or ground at the bottom so the
// direction of the horizon stays obvious when the terrain or sky fills the screen.
export function drawSvtAttitudeBand(ctx: Ctx, v: AttitudeView) {
  if (!v.svt) return;
  const k = pxPerDeg(true);
  // Where the horizon is, along the screen's vertical through the reference point.
  const hy = ATT.cy + (v.pitch * k) / Math.max(0.2, Math.cos(rad(v.roll)));
  const inverted = Math.abs(v.roll) > 90;
  const horizonAbove = hy < 56 !== inverted; // the screen is all ground
  const horizonBelow = hy > 740 !== inverted; // all sky
  // A solid band about 40 px deep: sky under the top bars, ground above the bottom bar (PG fig 2-48).
  if (horizonAbove) {
    ctx.fillStyle = "#3d6fb4";
    ctx.fillRect(0, 56, 1024, 40);
  } else if (horizonBelow) {
    ctx.fillStyle = GROUND;
    ctx.fillRect(0, 646, 1024, 40);
  }
}

// The whole attitude indicator over its background.
export function drawAttitude(ctx: Ctx, v: AttitudeView) {
  if (v.valid) {
    drawAttitudeBackground(ctx, v);
    v.afterBackground?.();
    // The heading marks and the flight path marker stay above the HSI; the marker stays through
    // the unusual-attitude declutter (PG fig 2-48 shows it).
    ctx.save();
    ctx.beginPath();
    ctx.rect(0, 56, 1024, 396);
    ctx.clip();
    if (v.svt && v.showHorizonHeadings) drawHorizonHeadings(ctx, v);
    if (v.svt) drawFpm(ctx, v);
    ctx.restore();
    if (v.svt && v.unusual) drawSvtAttitudeBand(ctx, v);
    drawPitchLadder(ctx, v);
  }
  drawRollScale(ctx, v);
  drawFlightDirector(ctx, v);
  drawAircraftSymbol(ctx, !v.valid);
}

// Attitude failed or aligning: dark field, the red X or the alignment message.
export function drawAttitudeFlag(ctx: Ctx, aligning: boolean, onGround: boolean) {
  if (aligning) {
    ctx.fillStyle = "#1c2024";
    ctx.fillRect(0, 56, 1024, 684);
    drawRollScale(ctx, { valid: false, pitch: 0, roll: 0, slip: 0, svt: false, unusual: false, headingMag: 0, trackMag: 0, showHorizonHeadings: false });
    drawAircraftSymbol(ctx);
    text(ctx, onGround ? "AHRS ALIGN: Remain Stationary" : "AHRS ALIGN: Keep Wings Level", ATT.cx, ATT.cy - 30, "#fff", 20, "center", 500);
    return;
  }
  ctx.fillStyle = "#4a2016";
  ctx.fillRect(0, 56, 1024, 684);
  drawRollScale(ctx, { valid: false, pitch: 0, roll: 0, slip: 0, svt: false, unusual: false, headingMag: 0, trackMag: 0, showHorizonHeadings: false, dim: true });
  drawAircraftSymbol(ctx, true);
  // The large red X over the attitude area.
  line(ctx, 250, 70, 670, 470, COL.red, 2);
  line(ctx, 670, 70, 250, 470, COL.red, 2);
}
