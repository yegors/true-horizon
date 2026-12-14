// Drawing traffic: the ADS-B symbols (PG Table "Traffic Description": arrowheads along the target's
// track, the TA disc, proximity and other traffic, ground aircraft and vehicles, off-scale halves),
// the relative-altitude label and trend arrow, motion vectors, the nav-map overlay painter, the
// status icon and banners, and the PFD's traffic-only inset map.
import type { Ctx } from "../gdu/draw";
import { COL, measure, roundRect, text } from "../gdu/draw";
import type { MapCtx, MapPainter, PointerHit } from "../map/types";
import { setupOf } from "../map/setup";
import { MAP_RANGES_NM } from "../sys/settings";
import { bearing, destination, distance, norm360, DEG } from "../nav/geo";
import type { Tgt, TrafficSim, AltMode } from "./tfcSim";

export const TFC = {
  yellow: "#ffe11e",
  ta: "#ffd500",
  offGray: "#4b4f55",
  other: "#8f969d",
  brown: "#b06a3a",
  brownDark: "#4a2a14",
  label: "#ffffff",
};

// The arrowhead (pointing up, tip at -1, wings at the bottom, a notch in the tail), unit size.
function arrowPath(ctx: Ctx, s: number) {
  ctx.beginPath();
  ctx.moveTo(0, -1.0 * s);
  ctx.lineTo(0.72 * s, 0.85 * s);
  ctx.lineTo(0, 0.42 * s);
  ctx.lineTo(-0.72 * s, 0.85 * s);
  ctx.closePath();
}
function diamondPath(ctx: Ctx, s: number) {
  ctx.beginPath();
  ctx.moveTo(0, -s);
  ctx.lineTo(s, 0);
  ctx.lineTo(0, s);
  ctx.lineTo(-s, 0);
  ctx.closePath();
}

export interface SymbolOpts {
  threat: Tgt["threat"];
  onGround?: boolean;
  vehicle?: boolean;
  noDir?: boolean;
  coasting?: boolean;
  tis?: boolean;
}

// TIS-A symbols (PG Table 6-13): a diamond for other traffic, the amber disc for a TA, the disc split
// across a diagonal when off scale; a line from each along its track (to the nearest 45 degrees).
function drawTisSymbol(ctx: Ctx, t: SymbolOpts, ang: number, size: number, offScale: boolean, inward: number) {
  const ta = t.threat === "ta";
  if (!t.noDir) {
    ctx.save();
    ctx.rotate(ang);
    ctx.strokeStyle = ta ? TFC.yellow : "#fff";
    ctx.lineWidth = 1.6;
    ctx.beginPath();
    ctx.moveTo(0, -size * 0.6);
    ctx.lineTo(0, -size * 2.8); // [EST] length
    ctx.stroke();
    ctx.restore();
  }
  if (!ta) {
    diamondPath(ctx, size * 0.95);
    ctx.fillStyle = "#000";
    ctx.fill();
    diamondPath(ctx, size * 0.8);
    ctx.fillStyle = "#fff";
    ctx.fill();
    diamondPath(ctx, size * 0.45);
    ctx.fillStyle = "#26292d";
    ctx.fill();
    return;
  }
  const r = size * 0.85;
  ctx.beginPath();
  ctx.arc(0, 0, r, 0, Math.PI * 2);
  ctx.fillStyle = offScale ? "#5a6378" : TFC.ta;
  ctx.fill();
  if (offScale) {
    // The yellow half toward own ship, the dividing line tilted. [EST tilt]
    ctx.save();
    ctx.rotate(inward + 0.35);
    ctx.beginPath();
    ctx.moveTo(-r, 0);
    ctx.arc(0, 0, r, Math.PI, 2 * Math.PI);
    ctx.closePath();
    ctx.fillStyle = TFC.ta;
    ctx.fill();
    ctx.restore();
  }
  ctx.beginPath();
  ctx.arc(0, 0, r, 0, Math.PI * 2);
  ctx.strokeStyle = "#1c1c1c";
  ctx.lineWidth = 1.2;
  ctx.stroke();
}

// A TIS report without bearing, as text: "TA 4.0 +11 <DN>" (PG Figure 6-70).
export function nonBearingText(t: Tgt): string {
  const trend = t.vsFpm > 500 ? " <UP>" : t.vsFpm < -500 ? " <DN>" : "";
  return `TA ${(t.rangeNm ?? 0).toFixed(1)} ${altLabel(t.relAltFt)}${trend}`;
}
// The non-bearing reports a display lists. Only TAs [EST]: a non-threat without bearing is not shown.
export function nonBearing(list: Tgt[]): Tgt[] {
  return list.filter((t) => t.tis && t.noBearing && t.threat === "ta");
}

// One symbol at (x, y). `ang` is the screen angle of the target's track (radians, clockwise from up).
// `offScale` draws the TA half disc; `inward` is the screen angle pointing to own ship.
export function drawSymbol(ctx: Ctx, x: number, y: number, t: SymbolOpts, ang: number, size = 10, offScale = false, inward = 0) {
  ctx.save();
  ctx.translate(x, y);
  ctx.lineJoin = "round";
  if (t.coasting) ctx.globalAlpha = 0.6; // [EST] data getting old
  if (t.tis) {
    drawTisSymbol(ctx, t, ang, size, offScale, inward);
    ctx.restore();
    return;
  }
  if (t.threat === "ta" && !t.onGround) {
    const r = size * 0.85;
    if (offScale) {
      // Half yellow toward own ship, half dark grey outside. [EST orientation]
      ctx.beginPath();
      ctx.arc(0, 0, r, 0, Math.PI * 2);
      ctx.fillStyle = TFC.offGray;
      ctx.fill();
      ctx.save();
      ctx.rotate(inward);
      ctx.beginPath();
      ctx.moveTo(-r, 0);
      ctx.arc(0, 0, r, Math.PI, 2 * Math.PI);
      ctx.closePath();
      ctx.fillStyle = TFC.ta;
      ctx.fill();
      ctx.restore();
      ctx.beginPath();
      ctx.arc(0, 0, r, 0, Math.PI * 2);
      ctx.strokeStyle = "#2b2b2b";
      ctx.lineWidth = 1;
      ctx.stroke();
    } else {
      ctx.beginPath();
      ctx.arc(0, 0, r, 0, Math.PI * 2);
      ctx.fillStyle = TFC.ta;
      ctx.fill();
      ctx.strokeStyle = "#7a6400";
      ctx.lineWidth = 1;
      ctx.stroke();
    }
    if (!t.noDir) {
      ctx.rotate(ang);
      arrowPath(ctx, r * 0.62);
      ctx.strokeStyle = "#000";
      ctx.lineWidth = 1.6;
      ctx.stroke();
    }
    ctx.restore();
    return;
  }
  if (t.onGround) {
    if (t.vehicle) {
      // A rounded rectangle, a pointed end along the direction of travel.
      ctx.rotate(t.noDir ? 0 : ang);
      const w = size * 0.6, h = size * 0.85;
      ctx.beginPath();
      if (t.noDir) ctx.roundRect(-w, -h * 0.8, 2 * w, 1.6 * h, 2);
      else {
        ctx.moveTo(0, -h * 1.15);
        ctx.lineTo(w, -h * 0.55);
        ctx.lineTo(w, h);
        ctx.lineTo(-w, h);
        ctx.lineTo(-w, -h * 0.55);
        ctx.closePath();
      }
      ctx.fillStyle = TFC.brownDark;
      ctx.fill();
      ctx.strokeStyle = TFC.brown;
      ctx.lineWidth = 2;
      ctx.stroke();
    } else if (t.noDir) {
      diamondPath(ctx, size * 0.85);
      ctx.fillStyle = TFC.brown;
      ctx.fill();
      diamondPath(ctx, size * 0.45);
      ctx.fillStyle = "#000";
      ctx.fill();
    } else {
      // A dark arrowhead with a brown rim (PG Table 6-25).
      ctx.rotate(ang);
      arrowPath(ctx, size);
      ctx.fillStyle = "#241a12";
      ctx.fill();
      ctx.strokeStyle = TFC.brown;
      ctx.lineWidth = 2;
      ctx.stroke();
    }
    ctx.restore();
    return;
  }
  if (t.threat === "proximate") {
    // A Proximity Advisory is a solid white arrowhead or diamond (PG Table 6-25, p331).
    if (t.noDir) diamondPath(ctx, size * 0.85);
    else {
      ctx.rotate(ang);
      arrowPath(ctx, size);
    }
    ctx.fillStyle = "#fff";
    ctx.fill();
    ctx.strokeStyle = "#3a3d40";
    ctx.lineWidth = 1.2;
    ctx.stroke();
    ctx.restore();
    return;
  }
  // Other (non-threat) traffic: an open (dark) arrowhead or diamond with a white rim.
  if (t.noDir) {
    diamondPath(ctx, size * 0.85);
    ctx.fillStyle = "#fff";
    ctx.fill();
    diamondPath(ctx, size * 0.5);
    ctx.fillStyle = "#000";
    ctx.fill();
  } else {
    ctx.rotate(ang);
    arrowPath(ctx, size);
    ctx.fillStyle = "#1f2226";
    ctx.fill();
    ctx.strokeStyle = "#fff";
    ctx.lineWidth = 1.6;
    ctx.stroke();
  }
  ctx.restore();
}

// "+12" in hundreds of feet, above the symbol when the target is above, below when below.
export function altLabel(rel: number): string {
  const h = Math.round(rel / 100);
  const sign = h > 0 ? "+" : h < 0 ? "-" : rel >= 0 ? "+" : "-";
  return sign + String(Math.abs(h)).padStart(2, "0");
}
export function drawLabelAndTrend(ctx: Ctx, x: number, y: number, t: { relAltFt: number; vsFpm: number; threat: Tgt["threat"] }, size = 10, font = 17, showLabel = true) {
  const color = t.threat === "ta" ? TFC.yellow : TFC.label;
  if (showLabel) {
    const above = t.relAltFt > 0;
    const ly = above ? y - size - font * 0.55 : y + size + font * 0.6;
    text(ctx, altLabel(t.relAltFt), x, ly, color, font, "center", 700);
  }
  if (Math.abs(t.vsFpm) > 500) {
    // The vertical trend arrow right of the symbol.
    const ax = x + size + 6, up = t.vsFpm > 0;
    const h = size * 0.95;
    ctx.save();
    ctx.strokeStyle = color;
    ctx.fillStyle = color;
    ctx.lineWidth = 2;
    ctx.beginPath();
    ctx.moveTo(ax, y + (up ? h * 0.7 : -h * 0.7));
    ctx.lineTo(ax, y + (up ? -h * 0.2 : h * 0.2));
    ctx.stroke();
    ctx.beginPath();
    const tip = y + (up ? -h * 0.75 : h * 0.75);
    ctx.moveTo(ax, tip);
    ctx.lineTo(ax - 4, tip + (up ? 6 : -6));
    ctx.lineTo(ax + 4, tip + (up ? 6 : -6));
    ctx.closePath();
    ctx.fill();
    ctx.restore();
  }
}

// ---- A heading-up traffic display (the Traffic Map page and the PFD's traffic inset) -------------
export interface TfcGeom {
  cx: number;
  cy: number;
  outerR: number; // px
  outerNm: number;
  upTrue: number; // true bearing pointing up
  own: { lat: number; lon: number; track: number; gs: number };
}
export function geomPoint(g: TfcGeom, lat: number, lon: number): [number, number] {
  const d = distance(g.own, { lat, lon });
  const b = (bearing(g.own, { lat, lon }) - g.upTrue) * DEG;
  const r = (d / g.outerNm) * g.outerR;
  return [g.cx + Math.sin(b) * r, g.cy - Math.cos(b) * r];
}

export function drawOwnShip(ctx: Ctx, x: number, y: number, s = 1, color = "#dfe4e8") {
  ctx.save();
  ctx.translate(x, y);
  ctx.scale(s, s);
  ctx.beginPath();
  // A small top-view aircraft, nose up.
  ctx.moveTo(0, -12);
  ctx.quadraticCurveTo(2, -10, 2, -5);
  ctx.lineTo(12, 1);
  ctx.lineTo(12, 3.5);
  ctx.lineTo(2, 1);
  ctx.lineTo(1.4, 8);
  ctx.lineTo(5, 11);
  ctx.lineTo(5, 12.5);
  ctx.lineTo(0, 11.5);
  ctx.lineTo(-5, 12.5);
  ctx.lineTo(-5, 11);
  ctx.lineTo(-1.4, 8);
  ctx.lineTo(-2, 1);
  ctx.lineTo(-12, 3.5);
  ctx.lineTo(-12, 1);
  ctx.lineTo(-2, -5);
  ctx.quadraticCurveTo(-2, -10, 0, -12);
  ctx.closePath();
  ctx.fillStyle = color;
  ctx.fill();
  ctx.strokeStyle = "#1a1a1a";
  ctx.lineWidth = 1;
  ctx.stroke();
  ctx.restore();
}

// Rings: the outer and inner dashed white circles with squares every 45° (larger on the cardinal
// points), and their range labels in cyan boxes at the lower left.
export function drawRings(ctx: Ctx, cx: number, cy: number, rings: { r: number; label: [string, string] | null }[], small = false) {
  for (const ring of rings) {
    ctx.save();
    ctx.setLineDash(small ? [3, 3] : [4, 4]);
    ctx.strokeStyle = "#e8e8e8";
    ctx.lineWidth = 1.2;
    ctx.beginPath();
    ctx.arc(cx, cy, ring.r, 0, Math.PI * 2);
    ctx.stroke();
    ctx.restore();
    for (let k = 0; k < 8; k++) {
      const a = (k * 45 * Math.PI) / 180;
      const big = k % 2 === 0;
      const s = small ? (big ? 4 : 2.5) : big ? 6 : 4;
      ctx.fillStyle = "#fff";
      ctx.fillRect(cx + Math.sin(a) * ring.r - s / 2, cy - Math.cos(a) * ring.r - s / 2, s, s);
    }
    if (ring.label) {
      const a = (232 * Math.PI) / 180; // lower left [EST from the figures]
      const lx = cx + Math.sin(a) * ring.r, ly = cy - Math.cos(a) * ring.r;
      rangeBox(ctx, lx, ly, ring.label, small);
    }
  }
}
export function rangeBox(ctx: Ctx, x: number, y: number, [v, u]: [string, string], small = false) {
  const fs = small ? 12 : 14, us = small ? 9 : 10;
  const w = measure(ctx, v, fs, 600) + measure(ctx, u, us, 600) + 8;
  const h = small ? 15 : 18;
  roundRect(ctx, x - w / 2, y - h / 2, w, h, 3, "#000", "#d8d8d8", 1);
  const x0 = x - w / 2 + 4;
  text(ctx, v, x0, y + 0.5, COL.cyan, fs, "left", 600);
  text(ctx, u, x0 + measure(ctx, v, fs, 600), y + 1.5, COL.cyan, us, "left", 600);
}

export interface DrawTargetsOpts {
  size?: number;
  font?: number;
  labels?: boolean;
  motion?: { mode: "ABS" | "REL"; seconds: number } | null;
  selectedId?: string | null;
  offScale?: boolean; // draw TAs beyond the outer ring as half discs on the ring
}
// Targets on a heading-up display; returns the TAs that were off scale.
export function drawTargets(ctx: Ctx, g: TfcGeom, list: Tgt[], o: DrawTargetsOpts = {}): Tgt[] {
  const size = o.size ?? 10, font = o.font ?? 17;
  const off: Tgt[] = [];
  // Non-threats first, TAs on top.
  const order = { other: 0, proximate: 1, ta: 2 } as const;
  const sorted = [...list].sort((a, b) => order[a.threat] - order[b.threat]);
  for (const t of sorted) {
    if (t.tis && t.noBearing) continue; // listed as text by the display
    let [x, y] = geomPoint(g, t.lat, t.lon);
    const dx = x - g.cx, dy = y - g.cy;
    const rpx = Math.hypot(dx, dy);
    let offScale = false;
    if (rpx > g.outerR) {
      if (t.threat !== "ta" || !o.offScale) {
        if (t.threat === "ta") off.push(t);
        continue;
      }
      offScale = true;
      off.push(t);
      x = g.cx + (dx / rpx) * g.outerR;
      y = g.cy + (dy / rpx) * g.outerR;
    }
    const ang = (t.trackTrue - g.upTrue) * DEG;
    const inward = Math.atan2(g.cx - x, -(g.cy - y));
    if (o.motion && !t.onGround && !offScale) {
      const secs = o.motion.seconds;
      let vx = Math.sin(t.trackTrue * DEG) * t.gs, vy = Math.cos(t.trackTrue * DEG) * t.gs;
      if (o.motion.mode === "REL") {
        vx -= Math.sin(g.own.track * DEG) * g.own.gs;
        vy -= Math.cos(g.own.track * DEG) * g.own.gs;
      }
      const nm = (Math.hypot(vx, vy) * secs) / 3600;
      const dir = Math.atan2(vx, vy) / DEG;
      const end = destination(t, dir, nm);
      const [ex, ey] = geomPoint(g, end.lat, end.lon);
      ctx.save();
      // Absolute vectors white (yellow from a TA), relative ones green (PG Figures 6-82, 6-83).
      ctx.strokeStyle = t.threat === "ta" ? TFC.yellow : o.motion.mode === "REL" ? "#3fcf3f" : "#cfd3d6";
      ctx.lineWidth = 1.6;
      ctx.beginPath();
      ctx.moveTo(x, y);
      ctx.lineTo(ex, ey);
      ctx.stroke();
      ctx.restore();
    }
    drawSymbol(ctx, x, y, t, ang, size, offScale, inward);
    if (!t.onGround) drawLabelAndTrend(ctx, x, y, t, size, font, o.labels !== false);
    if (o.selectedId === t.id) {
      ctx.save();
      ctx.strokeStyle = COL.cyan;
      ctx.lineWidth = 2;
      ctx.strokeRect(x - size - 5, y - size - 5, 2 * size + 10, 2 * size + 10);
      ctx.restore();
    }
  }
  return off;
}

// ---- The nav-map overlay ---------------------------------------------------------------------------
export function altModeShort(m: AltMode): string {
  return m === "NORMAL" ? "NORM" : m === "UNREST" ? "UNRES" : m; // [EST] abbreviations
}

export function makePainter(sim: TrafficSim): MapPainter {
  const visible = (mc: MapCtx) => {
    if (!mc.layers.traffic) return false;
    const su = setupOf(mc.settings);
    return su.on.traffic !== false && mc.showAt(su.range.traffic ?? 50);
  };
  const labelsOn = (mc: MapCtx) => {
    const su = setupOf(mc.settings);
    return su.on.trafficLabels !== false && mc.showAt(su.range.trafficLabels ?? 50);
  };
  const angleOf = (mc: MapCtx, t: Tgt) => {
    const [x0, y0] = mc.toScreen(t.lat, t.lon);
    const p = destination(t, t.trackTrue, Math.max(0.05, mc.rangeNm / 20));
    const [x1, y1] = mc.toScreen(p.lat, p.lon);
    return Math.atan2(x1 - x0, -(y1 - y0));
  };
  // Map Settings > Traffic > Traffic Mode: all traffic, TAs and PAs only, or TAs only (PG p336).
  const byMode = (mc: MapCtx, list: Tgt[]) => {
    const m = setupOf(mc.settings).trafficMode;
    return m === "TA ONLY" ? list.filter((t) => t.threat === "ta") : m === "TA/PA" ? list.filter((t) => t.threat !== "other") : list;
  };
  const offScale = (mc: MapCtx) => sim.shown().filter((t) => t.threat === "ta" && !t.onGround && !(t.tis && t.noBearing) && !mc.inside(...mc.toScreen(t.lat, t.lon)));
  return {
    draw(ctx, mc, phase) {
      if (phase === "under" || !visible(mc)) return;
      const list = byMode(mc, sim.shown()).filter((t) => (phase === "top" ? t.threat === "ta" : t.threat !== "ta"));
      const size = mc.pfd ? 8 : 9, font = mc.pfd ? 13 : 15;
      const labels = labelsOn(mc);
      for (const t of list) {
        if (t.tis && t.noBearing) continue;
        const [x, y] = mc.toScreen(t.lat, t.lon);
        if (!mc.inside(x, y, -4)) continue;
        drawSymbol(ctx, x, y, t, angleOf(mc, t), size);
        if (!t.onGround) drawLabelAndTrend(ctx, x, y, t, size, font, labels);
      }
    },
    pointer(mc, px, py): PointerHit | null {
      if (!visible(mc)) return null;
      let best: PointerHit | null = null;
      for (const t of sim.shown()) {
        const [x, y] = mc.toScreen(t.lat, t.lon);
        const d = Math.hypot(x - px, y - py);
        if (d > 14 || (best && d >= best.distPx)) continue;
        const lines = [t.callsign ?? "TRAFFIC"];
        if (!t.onGround) lines.push(`${t.relAltFt >= 0 ? "+" : ""}${t.relAltFt}FT ${t.vsFpm > 500 ? "↑" : t.vsFpm < -500 ? "↓" : ""}`.trim());
        lines.push(`${t.gs}KT`);
        best = { lines, distPx: d, kind: "traffic", ident: t.callsign, x, y };
      }
      return best;
    },
    statusIcon(ctx, mc, right, bottom) {
      if (!mc.layers.traffic) return 0;
      const mode = sim.mode();
      // Also crossed out while the GPS position is invalid (the targets are then removed, CRG p109).
      const crossed = mode === "OFF" || mode === "N/A" || mode === "FAIL" || mode === "TEST" || (!!mc.sys && !mc.sys.sensors.gps.valid);
      const txt = altModeShort(sim.altMode);
      const fs = mc.pfd ? 10 : 11;
      const w = measure(ctx, txt, fs, 700) + 30, h = mc.pfd ? 15 : 17;
      const x = right - w, y = bottom - h;
      roundRect(ctx, x, y, w, h, 2, "#000", "#e0e0e0", 1);
      text(ctx, txt, x + 4, y + h / 2 + 0.5, "#fff", fs, "left", 700);
      // The glyph: a small diamond and an up arrow.
      const gx = right - 17, gy = y + h / 2;
      ctx.save();
      ctx.translate(gx, gy);
      diamondPath(ctx, 4);
      ctx.fillStyle = "#fff";
      ctx.fill();
      ctx.strokeStyle = "#fff";
      ctx.lineWidth = 1.5;
      ctx.beginPath();
      ctx.moveTo(8, 4);
      ctx.lineTo(8, -4);
      ctx.moveTo(5.5, -1.5);
      ctx.lineTo(8, -4.5);
      ctx.lineTo(10.5, -1.5);
      ctx.stroke();
      ctx.restore();
      if (crossed) {
        ctx.save();
        ctx.strokeStyle = "#fff";
        ctx.lineWidth = 1.6;
        ctx.beginPath();
        ctx.moveTo(x + 2, y + 2);
        ctx.lineTo(x + w - 2, y + h - 2);
        ctx.moveTo(x + w - 2, y + 2);
        ctx.lineTo(x + 2, y + h - 2);
        ctx.stroke();
        ctx.restore();
      }
      return w;
    },
    banners(ctx, mc, left, bottom) {
      if (!visible(mc)) return 0;
      const lines: string[] = [];
      if (offScale(mc).length) lines.push("TA OFF SCALE");
      // TIS: a TA without bearing as a banner on maps other than the Traffic Map (PG p322).
      for (const t of nonBearing(sim.shown())) lines.push(nonBearingText(t));
      // The unit failed, or nothing heard from it (PG Table 6-28).
      if (sim.failed) lines.push("TRFC FAIL");
      else if (sim.noData()) lines.push("NO TRFC DATA");
      let y = bottom;
      for (const l of lines.filter(Boolean)) y -= banner(ctx, left, y, l, mc.pfd ? 11 : 13) + 2;
      return bottom - y;
    },
  };
}
// A yellow banner (black box, yellow text and border), bottom-left at (x, bottom); returns its height.
export function banner(ctx: Ctx, x: number, bottom: number, s: string, fs = 13, color = TFC.yellow) {
  const w = measure(ctx, s, fs, 700) + 12, h = fs + 6;
  roundRect(ctx, x, bottom - h, w, h, 3, "#000", color, 1.2);
  text(ctx, s, x + w / 2, bottom - h / 2 + 0.5, color, fs, "center", 700);
  return h;
}

// ---- The PFD's traffic map (TFC Map layout, and the inset a TA pops up) ----------------------------
export const TFC_RANGES: [number | null, number][] = [
  [null, 750 / 6076.115],
  [750 / 6076.115, 1500 / 6076.115],
  [1500 / 6076.115, 0.5],
  [0.5, 1],
  [1, 2],
  [2, 6],
  [6, 12],
  [12, 24],
  [24, 40],
];
export function ringLabel(nm: number): [string, string] {
  return nm < 0.45 ? [String(Math.round(nm * 6076.115 / 50) * 50), "FT"] : [String(nm), "NM"];
}

export function drawTrafficInset(ctx: Ctx, sim: TrafficSim, r: { x: number; y: number; w: number; h: number }, now: number, rangeIdx?: number) {
  void now;
  const s = sim.sys;
  ctx.save();
  ctx.beginPath();
  ctx.rect(r.x, r.y, r.w, r.h);
  ctx.clip();
  ctx.fillStyle = "#000";
  ctx.fillRect(r.x, r.y, r.w, r.h);
  // The range: the smallest traffic range whose outer ring covers the PFD map range. [EST]
  let idx = rangeIdx ?? -1;
  if (idx < 0) {
    const want = MAP_RANGES_NM[Math.max(0, Math.min(MAP_RANGES_NM.length - 1, s.settings.pfdMap.rangeIndex))] ?? 6;
    idx = TFC_RANGES.findIndex(([, o]) => o >= want - 1e-6);
    if (idx < 0) idx = TFC_RANGES.length - 1;
  }
  const [inner, outer] = TFC_RANGES[idx];
  const o = sim.own();
  const cx = r.x + r.w / 2, cy = r.y + r.h * 0.55;
  const outerR = Math.min(r.w, r.h) * 0.43;
  const g: TfcGeom = { cx, cy, outerR, outerNm: outer, upTrue: o.heading, own: { lat: o.lat, lon: o.lon, track: o.track, gs: o.gs } };
  const rings: { r: number; label: [string, string] | null }[] = [{ r: outerR, label: ringLabel(outer) }];
  if (inner) rings.unshift({ r: (outerR * inner) / outer, label: ringLabel(inner) });
  drawRings(ctx, cx, cy, rings, true);
  const testing = sim.testing();
  if (testing) drawTargets(ctx, g, testTargets(sim, o, outer), { size: 7, font: 12, offScale: true });
  else drawTargets(ctx, g, sim.shown(), { size: 7, font: 12, offScale: true });
  drawOwnShip(ctx, cx, cy, 0.75);
  nonBearing(sim.shown()).forEach((t, i) => text(ctx, nonBearingText(t), cx, cy + 20 + i * 13, TFC.yellow, 11, "center", 700));
  // Orientation, status icon.
  roundRect(ctx, r.x + 2, r.y + 2, 54, 15, 2, "#000", COL.cyan, 1);
  text(ctx, "HDG UP", r.x + 29, r.y + 10, COL.cyan, 11, "center", 600);
  const mode = sim.mode();
  if (mode === "OFF" || mode === "N/A" || mode === "FAIL" || mode === "TEST") {
    const t = sim.tis ? (mode === "OFF" ? "STANDBY" : mode === "N/A" ? "TRFC UNAVAIL" : "TRFC FAIL") : mode === "TEST" ? "TEST MODE" : mode === "OFF" ? "ADS-B TRFC OFF" : `ADS-B TRFC ${mode}`;
    banner(ctx, cx - measure(ctx, t, 11, 700) / 2 - 6, cy - 24, t, 11, mode === "TEST" || mode === "OFF" ? "#fff" : TFC.yellow);
  }
  ctx.restore();
  const painter = makePainter(sim);
  painter.statusIcon?.(ctx, { layers: { traffic: true }, pfd: true } as unknown as MapCtx, r.x + r.w - 3, r.y + r.h - 3);
}

// The test pattern as targets around own ship.
// The pattern is laid out for a 12 NM outer ring (Figure 6-81) and scaled to the display's range,
// so the whole of it shows at any range. [EST]
export function testTargets(sim: TrafficSim, o: { lat: number; lon: number; heading: number }, outerNm = 12): Tgt[] {
  return sim.testPattern().map((p, i) => {
    const pos = destination(o, norm360(o.heading + p.relBrg), (p.nm * outerNm) / 12);
    return {
      id: "TEST" + i,
      lat: pos.lat,
      lon: pos.lon,
      altFt: 0,
      relAltFt: p.rel,
      trackTrue: norm360(o.heading + p.track),
      gs: 120,
      vsFpm: p.vs,
      threat: p.threat,
      ageS: 0,
    };
  });
}
