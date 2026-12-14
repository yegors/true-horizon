// The map's symbols, drawn in code (no artwork): own aircraft, airports by type, VOR family, NDB,
// intersection, user waypoint, obstacles by height/lighting/relative colour, wind turbines.
import { Ctx, font } from "../gdu/draw";

export const MAG = "#d93aa8"; // non-towered airport magenta [EST from the figures]
export const TWR_BLUE = "#2b9fe6"; // towered airport blue
export const NAVAID = "#43c3cf"; // VOR family teal
export const NDB_COL = "#9a62b8";
export const INT_COL = "#9fdcdc";
export const USER_COL = "#f08a24";

// Own aircraft: a white top-view airplane, nose along `rot` (radians, 0 = up), about 28 px span.
export function aircraft(ctx: Ctx, x: number, y: number, rot: number, scale = 1, color = "#ffffff") {
  ctx.save();
  ctx.translate(x, y);
  ctx.rotate(rot);
  ctx.scale(scale, scale);
  ctx.beginPath();
  // fuselage and wings
  ctx.moveTo(0, -14);
  ctx.bezierCurveTo(1.8, -13, 2.2, -10, 2.2, -6);
  ctx.lineTo(2.2, -3.5);
  ctx.lineTo(13.5, -1);
  ctx.lineTo(13.5, 2);
  ctx.lineTo(2.2, 2.2);
  ctx.lineTo(1.6, 8.5);
  ctx.lineTo(5.5, 10.5);
  ctx.lineTo(5.5, 12.8);
  ctx.lineTo(0, 12);
  ctx.lineTo(-5.5, 12.8);
  ctx.lineTo(-5.5, 10.5);
  ctx.lineTo(-1.6, 8.5);
  ctx.lineTo(-2.2, 2.2);
  ctx.lineTo(-13.5, 2);
  ctx.lineTo(-13.5, -1);
  ctx.lineTo(-2.2, -3.5);
  ctx.lineTo(-2.2, -6);
  ctx.bezierCurveTo(-2.2, -10, -1.8, -13, 0, -14);
  ctx.closePath();
  ctx.lineJoin = "round";
  ctx.lineWidth = 2;
  ctx.strokeStyle = "#000";
  ctx.stroke();
  const g = ctx.createLinearGradient(-12, 0, 12, 0);
  g.addColorStop(0, color === "#ffffff" ? "#c9ccd0" : color);
  g.addColorStop(0.5, color);
  g.addColorStop(1, color === "#ffffff" ? "#c9ccd0" : color);
  ctx.fillStyle = g;
  ctx.fill();
  ctx.restore();
}

// Heading invalid: a grey circle with a black dot.
export function aircraftNoHeading(ctx: Ctx, x: number, y: number) {
  ctx.beginPath();
  ctx.arc(x, y, 8, 0, Math.PI * 2);
  ctx.fillStyle = "#a0a4a8";
  ctx.fill();
  ctx.strokeStyle = "#000";
  ctx.lineWidth = 1.5;
  ctx.stroke();
  ctx.beginPath();
  ctx.arc(x, y, 2.5, 0, Math.PI * 2);
  ctx.fillStyle = "#000";
  ctx.fill();
}

export type AptStyle = { towered: boolean; hard: boolean; services: boolean; private: boolean; heli: boolean; unknown: boolean; rwyRot: number };

// Airport symbol, ~14 px: filled circle with a white stroke along the longest runway (hard surface),
// open ring (soft), four tabs (services), R (private), H (heliport), ? (unknown).
export function airport(ctx: Ctx, x: number, y: number, s: AptStyle, highlight = false) {
  const col = s.towered ? TWR_BLUE : MAG;
  const r = 6.5;
  ctx.save();
  ctx.translate(x, y);
  if (highlight) {
    ctx.beginPath();
    ctx.arc(0, 0, 11, 0, Math.PI * 2);
    ctx.fillStyle = "rgba(255,255,255,0.35)";
    ctx.fill();
  }
  if (s.services && !s.private && !s.heli) {
    // Tabs: a rotated square behind the circle (the "gear" look at this size).
    ctx.save();
    ctx.rotate(Math.PI / 4);
    ctx.fillStyle = "#000";
    ctx.fillRect(-r - 1.2, -r - 1.2, (r + 1.2) * 2, (r + 1.2) * 2);
    ctx.fillStyle = col;
    ctx.fillRect(-r, -r, r * 2, r * 2);
    ctx.restore();
  }
  ctx.beginPath();
  ctx.arc(0, 0, r, 0, Math.PI * 2);
  ctx.lineWidth = 1.2;
  ctx.strokeStyle = "#000";
  if (!s.hard && !s.private && !s.heli && !s.unknown) {
    // Soft surface: an open ring.
    ctx.lineWidth = 4.2;
    ctx.strokeStyle = "#000";
    ctx.beginPath();
    ctx.arc(0, 0, r - 1.6, 0, Math.PI * 2);
    ctx.stroke();
    ctx.lineWidth = 2.6;
    ctx.strokeStyle = col;
    ctx.stroke();
    ctx.restore();
    return;
  }
  ctx.fillStyle = col;
  ctx.fill();
  ctx.stroke();
  if (s.private || s.heli || s.unknown) {
    font(ctx, 9.5, 700);
    ctx.fillStyle = "#fff";
    ctx.textAlign = "center";
    ctx.textBaseline = "middle";
    ctx.fillText(s.heli ? "H" : s.private ? "R" : "?", 0, 0.5);
  } else {
    ctx.rotate(s.rwyRot);
    ctx.beginPath();
    ctx.moveTo(0, -r + 1.6);
    ctx.lineTo(0, r - 1.6);
    ctx.strokeStyle = "#fff";
    ctx.lineWidth = 1.8;
    ctx.stroke();
  }
  ctx.restore();
}

// VOR family. type: VOR, VOR/DME, VORTAC, TACAN, DME.
export function vor(ctx: Ctx, x: number, y: number, type: string) {
  ctx.save();
  ctx.translate(x, y);
  ctx.lineJoin = "round";
  const hex = (r: number) => {
    ctx.beginPath();
    for (let i = 0; i < 6; i++) {
      const a = (Math.PI / 3) * i;
      ctx.lineTo(Math.cos(a) * r, Math.sin(a) * r);
    }
    ctx.closePath();
  };
  const t = type.toUpperCase();
  const isDme = t === "DME" || t === "DHW" || t === "DUW";
  if (t.includes("DME") && !isDme) {
    // VOR-DME: hexagon in a rectangle.
    ctx.fillStyle = "#000";
    ctx.fillRect(-8.5, -6.5, 17, 13);
    ctx.fillStyle = NAVAID;
    ctx.fillRect(-7.5, -5.5, 15, 11);
    hex(4.6);
    ctx.fillStyle = "#0a2830";
    ctx.fill();
  } else if (isDme) {
    ctx.fillStyle = "#000";
    ctx.fillRect(-8.5, -6, 17, 12);
    ctx.fillStyle = NAVAID;
    ctx.fillRect(-7.5, -5, 15, 10);
    ctx.fillStyle = "#0a2830";
    ctx.fillRect(-3, -2, 6, 4);
  } else if (t === "VORTAC" || t === "TACAN") {
    // Hexagon with three tabs (TACAN: the tabs only, around a dark centre).
    for (let i = 0; i < 3; i++) {
      ctx.save();
      ctx.rotate((Math.PI * 2 * i) / 3 + Math.PI / 6);
      ctx.fillStyle = "#000";
      ctx.fillRect(-4.6, 3.2, 9.2, 6);
      ctx.fillStyle = NAVAID;
      ctx.fillRect(-3.6, 4, 7.2, 4.4);
      ctx.restore();
    }
    hex(6.2);
    ctx.fillStyle = t === "TACAN" ? "#0a2830" : NAVAID;
    ctx.fill();
    ctx.strokeStyle = "#000";
    ctx.lineWidth = 1;
    ctx.stroke();
    if (t === "VORTAC") {
      hex(3);
      ctx.fillStyle = "#0a2830";
      ctx.fill();
    }
  } else {
    hex(6.5);
    ctx.fillStyle = NAVAID;
    ctx.fill();
    ctx.strokeStyle = "#000";
    ctx.lineWidth = 1.2;
    ctx.stroke();
    hex(3.2);
    ctx.fillStyle = "#0a2830";
    ctx.fill();
  }
  ctx.beginPath();
  ctx.arc(0, 0, 1.2, 0, Math.PI * 2);
  ctx.fillStyle = NAVAID;
  ctx.fill();
  ctx.restore();
}

// A compass rose around a VOR at small ranges: a circle with ticks every 10 degrees and a north
// pointer, turned to the VOR's magnetic north (`rot` radians = where magnetic north points on screen).
export function vorRose(ctx: Ctx, x: number, y: number, rot: number, r = 42) {
  ctx.save();
  ctx.translate(x, y);
  ctx.rotate(rot);
  ctx.strokeStyle = "rgba(67,195,207,0.85)";
  ctx.lineWidth = 1.2;
  ctx.beginPath();
  ctx.arc(0, 0, r, 0, Math.PI * 2);
  ctx.stroke();
  for (let d = 0; d < 360; d += 10) {
    const a = (d * Math.PI) / 180;
    const l = d % 30 === 0 ? 7 : 4;
    ctx.beginPath();
    ctx.moveTo(Math.sin(a) * r, -Math.cos(a) * r);
    ctx.lineTo(Math.sin(a) * (r - l), -Math.cos(a) * (r - l));
    ctx.stroke();
  }
  ctx.beginPath();
  ctx.moveTo(0, -r - 7);
  ctx.lineTo(-4, -r);
  ctx.lineTo(4, -r);
  ctx.closePath();
  ctx.fillStyle = "rgba(67,195,207,0.95)";
  ctx.fill();
  ctx.restore();
}

export function ndb(ctx: Ctx, x: number, y: number) {
  ctx.save();
  ctx.translate(x, y);
  ctx.beginPath();
  ctx.arc(0, 0, 7.5, 0, Math.PI * 2);
  ctx.fillStyle = "#24122e";
  ctx.fill();
  ctx.fillStyle = NDB_COL;
  for (let ring = 0; ring < 2; ring++) {
    const r = ring ? 6 : 3.8;
    const n = ring ? 12 : 8;
    for (let i = 0; i < n; i++) {
      const a = (Math.PI * 2 * i) / n;
      ctx.beginPath();
      ctx.arc(Math.cos(a) * r, Math.sin(a) * r, 0.95, 0, Math.PI * 2);
      ctx.fill();
    }
  }
  ctx.beginPath();
  ctx.arc(0, 0, 1.6, 0, Math.PI * 2);
  ctx.fill();
  ctx.restore();
}

// A small light-cyan triangle, about 10 px across (Figure 5-11 at display scale).
export function intersection(ctx: Ctx, x: number, y: number, color = INT_COL) {
  ctx.beginPath();
  ctx.moveTo(x, y - 4.5);
  ctx.lineTo(x + 5, y + 3.5);
  ctx.lineTo(x - 5, y + 3.5);
  ctx.closePath();
  ctx.fillStyle = color;
  ctx.fill();
  ctx.strokeStyle = "#000";
  ctx.lineWidth = 1;
  ctx.stroke();
}

// Visual reporting point (US VFR waypoints are in the database as VRPs): an orange disc with a
// darker triangle, as Table 5-2 draws it.
export const VRP_COL = "#f07c1e";
export function vrp(ctx: Ctx, x: number, y: number) {
  ctx.beginPath();
  ctx.arc(x, y, 6.5, 0, Math.PI * 2);
  ctx.fillStyle = VRP_COL;
  ctx.fill();
  ctx.strokeStyle = "#000";
  ctx.lineWidth = 1;
  ctx.stroke();
  ctx.beginPath();
  ctx.moveTo(x, y - 4.2);
  ctx.lineTo(x + 4.2, y + 3);
  ctx.lineTo(x - 4.2, y + 3);
  ctx.closePath();
  ctx.fillStyle = "#7a2f00";
  ctx.fill();
}

export function userWpt(ctx: Ctx, x: number, y: number) {
  ctx.fillStyle = "#000";
  ctx.fillRect(x - 5, y - 5, 10, 10);
  ctx.fillStyle = USER_COL;
  ctx.fillRect(x - 4, y - 4, 8, 8);
}

// Appendix E map symbols (PG p479, colours sampled from the figure).
// Along-track (ATK) offset waypoint: a black square, tan ring, dark centre.
export function atkWpt(ctx: Ctx, x: number, y: number) {
  ctx.fillStyle = "#000";
  ctx.fillRect(x - 5.5, y - 5.5, 11, 11);
  ctx.fillStyle = "#b99177";
  ctx.fillRect(x - 4, y - 4, 8, 8);
  ctx.fillStyle = "#1a1410";
  ctx.fillRect(x - 2.5, y - 2.5, 5, 5);
  ctx.fillStyle = "#0a2a48";
  ctx.fillRect(x - 1, y - 1, 2, 2);
}
// Parallel track waypoint: an orange disc, black rim and centre dot.
export function ptkWpt(ctx: Ctx, x: number, y: number) {
  ctx.beginPath();
  ctx.arc(x, y, 5.5, 0, Math.PI * 2);
  ctx.fillStyle = "#f79c29";
  ctx.fill();
  ctx.lineWidth = 1.5;
  ctx.strokeStyle = "#000";
  ctx.stroke();
  ctx.beginPath();
  ctx.arc(x, y, 1.6, 0, Math.PI * 2);
  ctx.fillStyle = "#000";
  ctx.fill();
}
// Unanchored flight path waypoint (a leg end with no fixed position): a soft grey octagon ring.
export function unanchoredWpt(ctx: Ctx, x: number, y: number) {
  const oct = (r: number) => {
    ctx.beginPath();
    for (let i = 0; i < 8; i++) {
      const a = (i + 0.5) * (Math.PI / 4);
      const px = x + Math.cos(a) * r, py = y + Math.sin(a) * r;
      i ? ctx.lineTo(px, py) : ctx.moveTo(px, py);
    }
    ctx.closePath();
  };
  oct(6.5);
  ctx.fillStyle = "#8a8f93";
  ctx.fill();
  oct(4.5);
  ctx.fillStyle = "#c9cdd0";
  ctx.fill();
  oct(2.6);
  ctx.fillStyle = "#8a8f93";
  ctx.fill();
}
// Bottom of descent: a white ring with a black centre on a small dark square.
export function bod(ctx: Ctx, x: number, y: number) {
  ctx.fillStyle = "#000";
  ctx.fillRect(x - 6.5, y - 6.5, 13, 13);
  ctx.beginPath();
  ctx.arc(x, y, 4.8, 0, Math.PI * 2);
  ctx.fillStyle = "#d4dde6";
  ctx.fill();
  ctx.beginPath();
  ctx.arc(x, y, 2, 0, Math.PI * 2);
  ctx.fillStyle = "#000";
  ctx.fill();
}

// Obstacles (PG Figure 6-62 table): unlighted below 1000 ft AGL is a small tower, 1000 ft and over a
// tall one; lighted ones add rays; colour red / yellow / white by the top against the aircraft.
export function obstacle(ctx: Ctx, x: number, y: number, tall: boolean, lit: boolean, color: string, turbine = false) {
  ctx.save();
  ctx.translate(x, y);
  ctx.lineCap = "round";
  ctx.lineJoin = "round";
  const stroke = (w: number, c: string) => {
    ctx.lineWidth = w;
    ctx.strokeStyle = c;
    ctx.stroke();
  };
  if (turbine) {
    ctx.beginPath();
    ctx.moveTo(0, 8);
    ctx.lineTo(0, -3);
    for (let i = 0; i < 3; i++) {
      const a = (Math.PI * 2 * i) / 3 - Math.PI / 2;
      ctx.moveTo(0, -3);
      ctx.lineTo(Math.cos(a) * 7, -3 + Math.sin(a) * 7);
    }
    stroke(3.5, "#000");
    stroke(1.6, color);
    if (lit) {
      // A lighted turbine adds short rays around the hub (PG Table 6-9).
      ctx.beginPath();
      for (const a of [-150, -120, -60, -30, 20, 160]) {
        const r = (a * Math.PI) / 180;
        ctx.moveTo(Math.cos(r) * 8.5, -3 + Math.sin(r) * 8.5);
        ctx.lineTo(Math.cos(r) * 11.5, -3 + Math.sin(r) * 11.5);
      }
      stroke(3, "#000");
      stroke(1.3, color);
    }
    ctx.restore();
    return;
  }
  const h = tall ? 16 : 9;
  ctx.beginPath();
  if (tall) {
    // A tall mast with a splayed base.
    ctx.moveTo(-5, 0);
    ctx.quadraticCurveTo(-1.2, -3, -0.8, -h);
    ctx.lineTo(0.8, -h);
    ctx.quadraticCurveTo(1.2, -3, 5, 0);
  } else {
    ctx.moveTo(-5.5, 0);
    ctx.lineTo(0, -h);
    ctx.lineTo(5.5, 0);
  }
  stroke(3.6, "#000");
  stroke(1.8, color);
  ctx.beginPath();
  ctx.arc(0, -1.5, 1.4, 0, Math.PI * 2);
  ctx.fillStyle = color;
  ctx.fill();
  if (lit) {
    const cy = -h + (tall ? 1 : 2);
    ctx.beginPath();
    for (let i = 0; i < 8; i++) {
      const a = (Math.PI * 2 * i) / 8;
      ctx.moveTo(Math.cos(a) * 2.5, cy + Math.sin(a) * 2.5);
      ctx.lineTo(Math.cos(a) * 6.5, cy + Math.sin(a) * 6.5);
    }
    stroke(3, "#000");
    stroke(1.3, color);
  }
  ctx.restore();
}

// A label as the map writes idents: white bold text with a black outline.
export function mapLabel(ctx: Ctx, s: string, x: number, y: number, color = "#fff", size = 12, align: CanvasTextAlign = "center", weight = 700) {
  font(ctx, size, weight);
  ctx.textAlign = align;
  ctx.textBaseline = "middle";
  ctx.lineJoin = "round";
  ctx.lineWidth = 3;
  ctx.strokeStyle = "#000";
  ctx.strokeText(s, x, y);
  ctx.fillStyle = color;
  ctx.fillText(s, x, y);
}

// A flag: text in a black box (flight plan waypoints), border when active.
export function flag(ctx: Ctx, s: string, x: number, y: number, color: string, border: string | null, size = 12) {
  font(ctx, size, 700);
  const w = ctx.measureText(s).width + 6;
  const h = size + 4;
  ctx.fillStyle = "#000";
  ctx.fillRect(x, y - h / 2, w, h);
  if (border) {
    ctx.strokeStyle = border;
    ctx.lineWidth = 1.2;
    ctx.strokeRect(x + 0.5, y - h / 2 + 0.5, w - 1, h - 1);
  }
  ctx.fillStyle = color;
  ctx.textAlign = "left";
  ctx.textBaseline = "middle";
  ctx.fillText(s, x + 3, y + 0.5);
  return w;
}
