// Drawing helpers and the colour code shared by both displays.
//
// The colour code follows the system's convention: magenta for GPS-derived and active-leg data, green
// for VHF navigation and active modes and active COM, cyan for pilot-selectable values and the
// tuning box, white for armed modes and normal data, yellow for cautions, red for warnings.
export const COL = {
  white: "#ffffff",
  grey: "#9aa0a6",
  darkGrey: "#505458",
  black: "#000000",
  cyan: "#00e8ff",
  magenta: "#ff40ff",
  green: "#00ff40",
  yellow: "#ffe000",
  amber: "#ffc000",
  red: "#ff2020",
  blue: "#2850ff",
  sky: "#1e5fc0",
  skyHigh: "#0a3a9a",
  ground: "#7c4a1a",
  groundLow: "#5a3410",
  tape: "rgba(40,40,44,0.62)",
  box: "#000000",
  panel: "#1a1c1f",
  barBg: "#000000",
  softkey: "#2b2e33",
  softkeyEdge: "#4a4f56",
  frame: "#8a9096",
} as const;

export const FONT = "Roboto";

export type Ctx = CanvasRenderingContext2D;

// Type sizes in pixels at 1024 x 768, by role.
export const SIZE = { tiny: 13, small: 15, label: 17, body: 19, large: 22, big: 26, huge: 30 } as const;

export function font(ctx: Ctx, size: number, weight = 500, condensed = false) {
  ctx.font = `${weight} ${size}px ${FONT}`;
  // Chrome supports fontStretch on the canvas; elsewhere it is ignored and the normal width is used.
  (ctx as any).fontStretch = condensed ? "semi-condensed" : "normal";
}

export function text(ctx: Ctx, s: string, x: number, y: number, color: string, size: number = SIZE.body, align: CanvasTextAlign = "left", weight = 500, baseline: CanvasTextBaseline = "middle") {
  font(ctx, size, weight);
  ctx.fillStyle = color;
  ctx.textAlign = align;
  ctx.textBaseline = baseline;
  fillDashed(ctx, s, x, y);
}

// fillText, except that blank-field underscores ("___°", "__:__") are drawn as separate dashes the
// way the unit's font draws them (Roboto's underscores join into one line). Widths are unchanged:
// each underscore keeps its advance and is drawn about 2.5 px narrower.
export function fillDashed(ctx: Ctx, s: string, x: number, y: number) {
  if (!s.includes("_")) {
    ctx.fillText(s, x, y);
    return;
  }
  const align = ctx.textAlign;
  const total = ctx.measureText(s).width;
  let at = align === "center" ? x - total / 2 : align === "right" || align === "end" ? x - total : x;
  ctx.textAlign = "left";
  for (const part of s.split(/(_+)/)) {
    if (!part) continue;
    if (part[0] !== "_") {
      ctx.fillText(part, at, y);
      at += ctx.measureText(part).width;
      continue;
    }
    const a = ctx.measureText("_").width;
    for (let i = 0; i < part.length; i++) {
      ctx.save();
      ctx.translate(at + a / 2, 0);
      ctx.scale(Math.max(0.3, (a - 2.5) / a), 1);
      ctx.fillText("_", -a / 2, y);
      ctx.restore();
      at += a;
    }
  }
  ctx.textAlign = align;
}

// Text with a dark outline, for text drawn over the sky, ground or terrain.
export function outlined(ctx: Ctx, s: string, x: number, y: number, color: string, size: number = SIZE.body, align: CanvasTextAlign = "left", weight = 600) {
  font(ctx, size, weight);
  ctx.textAlign = align;
  ctx.textBaseline = "middle";
  ctx.lineJoin = "round";
  ctx.lineWidth = 3;
  ctx.strokeStyle = "rgba(0,0,0,0.85)";
  ctx.strokeText(s, x, y);
  ctx.fillStyle = color;
  ctx.fillText(s, x, y);
}

export function measure(ctx: Ctx, s: string, size: number, weight = 500): number {
  font(ctx, size, weight);
  return ctx.measureText(s).width;
}

// Text drawn in runs of colour and size, e.g. a value and its smaller unit: [["120", COL.white, 22], ["KT", COL.white, 14]].
export type Run = [string, string, number?, number?];
export function runs(ctx: Ctx, parts: Run[], x: number, y: number, align: "left" | "right" | "center" = "left", baseline: CanvasTextBaseline = "alphabetic") {
  let width = 0;
  for (const [s, , size, weight] of parts) width += measure(ctx, s, size ?? SIZE.body, weight ?? 500);
  let at = align === "left" ? x : align === "right" ? x - width : x - width / 2;
  for (const [s, color, size, weight] of parts) {
    font(ctx, size ?? SIZE.body, weight ?? 500);
    ctx.fillStyle = color;
    ctx.textAlign = "left";
    ctx.textBaseline = baseline;
    fillDashed(ctx, s, at, y);
    at += ctx.measureText(s).width;
  }
  return width;
}

export function rect(ctx: Ctx, x: number, y: number, w: number, h: number, fill?: string, stroke?: string, lw = 1) {
  if (fill) {
    ctx.fillStyle = fill;
    ctx.fillRect(x, y, w, h);
  }
  if (stroke) {
    ctx.strokeStyle = stroke;
    ctx.lineWidth = lw;
    ctx.strokeRect(x + lw / 2, y + lw / 2, w - lw, h - lw);
  }
}

export function roundRect(ctx: Ctx, x: number, y: number, w: number, h: number, r: number, fill?: string, stroke?: string, lw = 1) {
  ctx.beginPath();
  ctx.roundRect(x, y, w, h, r);
  if (fill) {
    ctx.fillStyle = fill;
    ctx.fill();
  }
  if (stroke) {
    ctx.strokeStyle = stroke;
    ctx.lineWidth = lw;
    ctx.stroke();
  }
}

export function line(ctx: Ctx, x1: number, y1: number, x2: number, y2: number, color: string, lw = 1) {
  ctx.beginPath();
  ctx.moveTo(x1, y1);
  ctx.lineTo(x2, y2);
  ctx.strokeStyle = color;
  ctx.lineWidth = lw;
  ctx.stroke();
}

export function poly(ctx: Ctx, pts: number[], fill?: string, stroke?: string, lw = 1, close = true) {
  ctx.beginPath();
  ctx.moveTo(pts[0], pts[1]);
  for (let i = 2; i < pts.length; i += 2) ctx.lineTo(pts[i], pts[i + 1]);
  if (close) ctx.closePath();
  if (fill) {
    ctx.fillStyle = fill;
    ctx.fill();
  }
  if (stroke) {
    ctx.strokeStyle = stroke;
    ctx.lineWidth = lw;
    ctx.stroke();
  }
}

// A window frame as the system draws its pop-up windows: dark fill, grey-blue border, a title bar.
export function windowFrame(ctx: Ctx, x: number, y: number, w: number, h: number, title?: string) {
  roundRect(ctx, x, y, w, h, 6, "rgba(0,0,0,0.92)", "#7f8a96", 2);
  if (title) {
    roundRect(ctx, x + 2, y + 2, w - 4, 22, 4, "#26313e");
    text(ctx, title, x + w / 2, y + 13, COL.cyan, SIZE.small, "center", 500);
  }
}

// A titled group box as MFD pages draw them: a thin frame with its title in a tab on the top edge.
export function groupBox(ctx: Ctx, x: number, y: number, w: number, h: number, title?: string) {
  roundRect(ctx, x, y, w, h, 5, "rgba(10,14,20,0.9)", "#6f7a86", 1.5);
  if (title) {
    font(ctx, SIZE.small, 500);
    const tw = ctx.measureText(title).width + 16;
    roundRect(ctx, x + w / 2 - tw / 2, y - 9, tw, 19, 4, "#1d2733", "#6f7a86", 1.5);
    text(ctx, title, x + w / 2, y + 1, COL.white, SIZE.small, "center", 500);
  }
}

// A selected (cursor) field: cyan-filled box with black text, flashing when `flash`.
export function cursorBox(ctx: Ctx, x: number, y: number, w: number, h: number) {
  rect(ctx, x, y, w, h, COL.cyan);
}

export function blink(periodMs = 1000, now = performance.now()): boolean {
  return Math.floor(now / (periodMs / 2)) % 2 === 0;
}
