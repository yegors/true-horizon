// The Satellite Phone symbols (PG Table 8-3 and 8-4), drawn in original canvas paths: the cockpit
// phone, the Iridium phone, their states, the connection lines, the signal bars, the text message
// type symbols, and the ringing phone and envelope that sit beside the MFD page title.
import { Ctx, line, rect, roundRect } from "../gdu/draw";
import type { PhoneState, SmsKind } from "./connext";

export const PH = {
  blue: "#58b8f0",
  green: "#52d64a",
  orange: "#ff8a1c",
  white: "#e8eef0",
  grey: "#9aa3a8",
  dim: "#5f676c",
};

function circle(ctx: Ctx, x: number, y: number, r: number, stroke: string, w = 2, fill?: string) {
  ctx.beginPath();
  ctx.arc(x, y, r, 0, Math.PI * 2);
  if (fill) {
    ctx.fillStyle = fill;
    ctx.fill();
  }
  ctx.strokeStyle = stroke;
  ctx.lineWidth = w;
  ctx.stroke();
}
function waves(ctx: Ctx, x: number, y: number, r: number, color: string) {
  ctx.strokeStyle = color;
  ctx.lineWidth = 2.2;
  for (const k of [0, 1]) {
    const rr = r + 5 + k * 5;
    ctx.beginPath();
    ctx.arc(x, y, rr, Math.PI * 0.72, Math.PI * 1.28);
    ctx.stroke();
    ctx.beginPath();
    ctx.arc(x, y, rr, -Math.PI * 0.28, Math.PI * 0.28);
    ctx.stroke();
  }
}
function hourglass(ctx: Ctx, x: number, y: number, color: string) {
  ctx.fillStyle = color;
  ctx.beginPath();
  ctx.moveTo(x - 4, y - 6);
  ctx.lineTo(x + 4, y - 6);
  ctx.lineTo(x, y);
  ctx.lineTo(x + 4, y + 6);
  ctx.lineTo(x - 4, y + 6);
  ctx.lineTo(x, y);
  ctx.closePath();
  ctx.fill();
}
function cross(ctx: Ctx, x: number, y: number, r: number) {
  line(ctx, x - r, y - r, x + r, y + r, PH.orange, 3);
  line(ctx, x - r, y + r, x + r, y - r, PH.orange, 3);
}

// A handset (receiver): two ear/mouth pieces joined by a curved grip, rotated by `rot` radians.
function handset(ctx: Ctx, x: number, y: number, s: number, rot: number, color: string) {
  ctx.save();
  ctx.translate(x, y);
  ctx.rotate(rot);
  ctx.fillStyle = color;
  ctx.beginPath();
  ctx.moveTo(-s * 0.55, -s * 0.9);
  ctx.quadraticCurveTo(-s * 1.05, 0, -s * 0.55, s * 0.9);
  ctx.lineTo(-s * 0.2, s * 0.95);
  ctx.lineTo(-s * 0.05, s * 0.55);
  ctx.lineTo(-s * 0.35, s * 0.42);
  ctx.quadraticCurveTo(-s * 0.55, 0, -s * 0.35, -s * 0.42);
  ctx.lineTo(-s * 0.05, -s * 0.55);
  ctx.lineTo(-s * 0.2, -s * 0.95);
  ctx.closePath();
  ctx.fill();
  ctx.restore();
}

// The desk telephone (idle cockpit phone).
function deskPhone(ctx: Ctx, x: number, y: number, color: string) {
  ctx.fillStyle = color;
  // Handset across the top.
  ctx.beginPath();
  ctx.moveTo(x - 15, y - 6);
  ctx.quadraticCurveTo(x - 15, y - 14, x - 6, y - 13);
  ctx.lineTo(x + 6, y - 13);
  ctx.quadraticCurveTo(x + 15, y - 14, x + 15, y - 6);
  ctx.lineTo(x + 9, y - 5);
  ctx.lineTo(x + 7, y - 9);
  ctx.lineTo(x - 7, y - 9);
  ctx.lineTo(x - 9, y - 5);
  ctx.closePath();
  ctx.fill();
  // Body.
  ctx.beginPath();
  ctx.moveTo(x - 7, y - 6);
  ctx.lineTo(x + 7, y - 6);
  ctx.lineTo(x + 13, y + 9);
  ctx.lineTo(x - 13, y + 9);
  ctx.closePath();
  ctx.fill();
  // Dial keys.
  for (let r = 0; r < 3; r++) for (let c = 0; c < 3; c++) rect(ctx, x - 5 + c * 3.6, y - 2 + r * 3.4, 2.2, 2.2, "#3a4246");
}

// The Iridium handset: a satellite with two solar panels.
function satellite(ctx: Ctx, x: number, y: number, panel: string, body: string) {
  for (const sx of [-1, 1]) {
    const px = x + sx * 11 - 6;
    rect(ctx, px, y - 8, 12, 16, panel);
    for (let i = 1; i < 3; i++) line(ctx, px + i * 4, y - 8, px + i * 4, y + 8, "#1c2a36", 1);
    line(ctx, px, y, px + 12, y, "#1c2a36", 1);
  }
  roundRect(ctx, x - 4.5, y - 7, 9, 14, 2, body);
  line(ctx, x, y - 12, x, y - 7, body, 2);
  rect(ctx, x - 2, y + 7, 4, 3, body);
}

export function drawCockpitPhone(ctx: Ctx, x: number, y: number, st: PhoneState) {
  switch (st) {
    case "idle":
      deskPhone(ctx, x, y, PH.white);
      break;
    case "ringing":
      deskPhone(ctx, x, y, PH.white);
      waves(ctx, x, y, 14, PH.blue);
      break;
    case "connected":
    case "dialing":
      handset(ctx, x, y, 13, -0.5, PH.green);
      if (st === "connected") {
        line(ctx, x + 9, y - 10, x + 13, y - 14, PH.green, 2);
        line(ctx, x + 11, y - 6, x + 16, y - 8, PH.green, 2);
      }
      break;
    case "dialtone":
      handset(ctx, x, y, 13, -0.5, "#c8ead0");
      break;
    case "busy":
      circle(ctx, x, y, 15, PH.blue, 2.4);
      handset(ctx, x, y, 10, -0.5, PH.blue);
      hourglass(ctx, x + 16, y - 14, PH.blue);
      break;
    case "failed":
      circle(ctx, x, y, 15, PH.orange, 2.4);
      handset(ctx, x, y, 10, -0.5, PH.orange);
      break;
    default:
      circle(ctx, x, y, 15, PH.white, 2.4);
      handset(ctx, x, y, 10, -0.5, PH.white);
      cross(ctx, x, y, 15);
  }
}

export function drawIridiumPhone(ctx: Ctx, x: number, y: number, st: PhoneState) {
  switch (st) {
    case "idle":
      satellite(ctx, x, y, PH.blue, PH.white);
      break;
    case "ringing":
      satellite(ctx, x, y, PH.blue, PH.white);
      waves(ctx, x, y, 17, PH.blue);
      break;
    case "connected":
      satellite(ctx, x, y, PH.green, PH.green);
      line(ctx, x - 26, y, x - 19, y, PH.green, 2);
      line(ctx, x + 19, y, x + 26, y, PH.green, 2);
      break;
    case "dialing":
      satellite(ctx, x, y, PH.green, PH.green);
      break;
    case "busy":
      circle(ctx, x, y, 18, PH.blue, 2.4);
      satellite(ctx, x, y, PH.blue, PH.blue);
      hourglass(ctx, x + 19, y - 16, PH.blue);
      break;
    case "failed":
      circle(ctx, x, y, 18, PH.orange, 2.4);
      satellite(ctx, x, y, PH.orange, PH.orange);
      break;
    case "disabled":
      satellite(ctx, x, y, PH.grey, PH.grey);
      break;
    case "datatx":
      circle(ctx, x, y, 18, PH.green, 2.4);
      satellite(ctx, x, y, PH.green, PH.green);
      break;
    default:
      circle(ctx, x, y, 18, PH.white, 2.4);
      satellite(ctx, x, y, PH.white, PH.white);
      cross(ctx, x, y, 17);
  }
}

export function phoneStateText(st: PhoneState, which: "cockpit" | "external"): string {
  switch (st) {
    case "idle":
      return "Idle";
    case "ringing":
      return "Ringing";
    case "connected":
      return "Connected";
    case "dialtone":
      return which === "cockpit" ? "Dial Tone" : "Connected";
    case "dialing":
      return "Dialing";
    case "disabled":
      return "Disabled";
    case "datatx":
      return "DATA TX";
    case "busy":
      return "Busy";
    case "failed":
      return "Failed";
  }
  return "";
}

// Iridium signal: five bars, filled green up to the strength.
export function signalBars(ctx: Ctx, x: number, y: number, n: number) {
  for (let i = 0; i < 5; i++) {
    const bx = x + i * 7.5;
    if (i < n) rect(ctx, bx, y - 5, 6, 10, PH.green);
    else rect(ctx, bx + 0.5, y - 4.5, 5, 9, undefined, PH.white, 1);
  }
}

// The line between the phones: dashed blue (calling), dashed green (on hold), solid green (connected).
export function connectionLine(ctx: Ctx, pts: [number, number][], kind: "calling" | "hold" | "connected") {
  ctx.save();
  ctx.beginPath();
  pts.forEach(([x, y], i) => (i ? ctx.lineTo(x, y) : ctx.moveTo(x, y)));
  ctx.lineWidth = kind === "connected" ? 4 : 5;
  ctx.lineCap = "butt";
  ctx.lineJoin = "miter";
  ctx.strokeStyle = kind === "calling" ? PH.blue : PH.green;
  ctx.setLineDash(kind === "connected" ? [] : [7, 6]);
  ctx.stroke();
  ctx.restore();
}

// ---- text message symbols (Table 8-4) ----------------------------------------------------------------
function envelope(ctx: Ctx, x: number, y: number, w: number, h: number, color: string, open: boolean) {
  ctx.save();
  ctx.strokeStyle = color;
  ctx.lineWidth = 1.8;
  const l = x - w / 2, r = x + w / 2, t = y - h / 2, b = y + h / 2;
  ctx.beginPath();
  if (open) {
    ctx.moveTo(l, t + h * 0.35);
    ctx.lineTo(x, t - h * 0.15);
    ctx.lineTo(r, t + h * 0.35);
    ctx.lineTo(r, b);
    ctx.lineTo(l, b);
    ctx.closePath();
    ctx.moveTo(l, t + h * 0.35);
    ctx.lineTo(x, t + h * 0.72);
    ctx.lineTo(r, t + h * 0.35);
    ctx.moveTo(l, b);
    ctx.lineTo(x - w * 0.12, t + h * 0.62);
    ctx.moveTo(r, b);
    ctx.lineTo(x + w * 0.12, t + h * 0.62);
  } else {
    ctx.rect(l, t, w, h);
    ctx.moveTo(l, t);
    ctx.lineTo(x, y + h * 0.12);
    ctx.lineTo(r, t);
    ctx.moveTo(l, b);
    ctx.lineTo(x - w * 0.14, y - h * 0.02);
    ctx.moveTo(r, b);
    ctx.lineTo(x + w * 0.14, y - h * 0.02);
  }
  ctx.stroke();
  ctx.restore();
}
function note(ctx: Ctx, x: number, y: number, color: string) {
  ctx.save();
  ctx.strokeStyle = color;
  ctx.lineWidth = 1.8;
  ctx.strokeRect(x - 11, y - 10, 19, 21);
  for (let i = 0; i < 4; i++) line(ctx, x - 8, y - 5 + i * 4, x + 1 - (i % 2) * 3, y - 5 + i * 4, color, 1.4);
  ctx.beginPath();
  ctx.moveTo(x + 1, y + 4);
  ctx.lineTo(x + 12, y - 9);
  ctx.lineTo(x + 14, y - 7);
  ctx.lineTo(x + 3, y + 6);
  ctx.closePath();
  ctx.stroke();
  ctx.restore();
}
function outgoing(ctx: Ctx, x: number, y: number, color: string, failed: boolean) {
  ctx.save();
  ctx.strokeStyle = color;
  ctx.lineWidth = 2;
  ctx.beginPath();
  ctx.moveTo(x - 9, y - 9);
  ctx.lineTo(x + 15, y - 9);
  ctx.lineTo(x + 9, y + 9);
  ctx.lineTo(x - 15, y + 9);
  ctx.closePath();
  ctx.stroke();
  if (failed) {
    line(ctx, x - 6, y - 6, x + 6, y + 6, color, 2.4);
    line(ctx, x - 6, y + 6, x + 6, y - 6, color, 2.4);
  } else {
    line(ctx, x - 7, y, x + 5, y, color, 2.4);
    ctx.beginPath();
    ctx.moveTo(x + 7, y);
    ctx.lineTo(x + 2, y - 4.5);
    ctx.lineTo(x + 2, y + 4.5);
    ctx.closePath();
    ctx.fillStyle = color;
    ctx.fill();
  }
  ctx.restore();
}
export function smsSymbol(ctx: Ctx, x: number, y: number, kind: SmsKind) {
  switch (kind) {
    case "unread":
      return envelope(ctx, x, y, 26, 18, PH.blue, false);
    case "read":
      return envelope(ctx, x, y + 2, 26, 18, PH.grey, true);
    case "draft":
      return note(ctx, x, y, PH.blue);
    case "sending":
      return outgoing(ctx, x, y, PH.blue, false);
    case "sent":
      return outgoing(ctx, x, y, PH.grey, false);
    case "failed":
      return outgoing(ctx, x, y, PH.orange, true);
    case "predefined":
      return note(ctx, x, y, PH.grey);
  }
}

// Beside the MFD page title: a new text message (envelope), an incoming call (ringing phone).
export function titleEnvelope(ctx: Ctx, x: number, y: number) {
  envelope(ctx, x, y, 18, 12, "#dfe6ea", false);
}
export function titleRinging(ctx: Ctx, x: number, y: number, now: number) {
  deskPhone(ctx, x, y + 2, "#dfe6ea");
  if (Math.floor(now / 500) % 2 === 0) waves(ctx, x, y + 1, 11, PH.blue);
}
