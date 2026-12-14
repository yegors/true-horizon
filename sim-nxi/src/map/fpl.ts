// The flight plan on the maps (PG Table 5-8): the active leg magenta, other legs white (thick in the
// current flight segment), heading legs as arrowheads, arcs and holds as their paths, the missed
// approach when previewed or active, waypoint symbols and flags, VNAV constraint tags and TOD.
import type { Ctx } from "../gdu/draw";
import { font } from "../gdu/draw";
import type { FlightPlanView, PlanLegView } from "../sys/contracts";
import { destination, distance, bearing } from "../nav/geo";
import type { Airport, Vor } from "../nav/navdb";
import type { MapCtx } from "./types";
import { setupOf } from "./setup";
import { Labeler, Pickable, aptInfo } from "./features";
import * as sym from "./symbols";

const MAGENTA = "#ff40ff";

type Pt = { lat: number; lon: number };

function segmentKey(leg: PlanLegView): string {
  if (leg.isMissed) return "missed:" + (leg.procedure ?? "");
  return leg.procedure ?? "enroute";
}

export function planIdents(plan: FlightPlanView): Set<string> {
  const s = new Set<string>();
  for (const l of plan.legs) if (l.lat !== null) s.add(l.ident);
  if (plan.directTo) s.add(plan.directTo.ident);
  return s;
}

export function drawFlightPlan(ctx: Ctx, mc: MapCtx, plan: FlightPlanView, lab: Labeler, picks: Pickable[]) {
  if (!mc.layers.flightPlan) return;
  const s = mc.sys;
  const st = setupOf(s.settings.mfdMap);
  const legs = plan.legs;
  const act = plan.activeIndex;
  const activeSeg = act >= 0 && legs[act] ? segmentKey(legs[act]) : "";
  const magVar = s.sensors.gps.magVar;
  const showMissed = plan.missedActive || st.on.missedApr;
  const dto = plan.directTo;

  // Each leg's line, from the previous point.
  let prev: Pt | null = null;
  const unanchored: (Pt & { ident: string; active: boolean })[] = [];
  const lines: { pts: Pt[]; color: string; width: number; arrows?: boolean; dashed?: boolean }[] = [];
  for (let i = 0; i < legs.length; i++) {
    const leg = legs[i];
    if (leg.isMissed && !showMissed) {
      prev = leg.lat !== null ? { lat: leg.lat, lon: leg.lon! } : prev;
      continue;
    }
    const isActive = i === act;
    const onDirect = !!dto && i === act;
    const color = isActive && !onDirect ? MAGENTA : "#ffffff";
    const width = isActive || segmentKey(leg) === activeSeg ? 4 : 2.5;
    const fix: Pt | null = leg.lat !== null && leg.lon !== null ? { lat: leg.lat, lon: leg.lon } : null;
    if (leg.path && leg.path.length >= 2) {
      const pts = leg.path.map(([lat, lon]) => ({ lat, lon }));
      if (prev && !leg.isHold && distance(prev, pts[0]) > 0.05) pts.unshift(prev);
      if (!(onDirect && !leg.isHold)) lines.push({ pts, color: leg.isHold && !isActive ? "#ffffff" : color, width });
      if (!fix && UNANCHORED.test(leg.kind)) unanchored.push({ ...pts[pts.length - 1], ident: leg.ident, active: isActive });
      prev = fix ?? pts[pts.length - 1];
      continue;
    }
    if (leg.isHold && fix) {
      // A racetrack from the fix: inbound course = the leg's DTK, right turns, 1 min legs at ~90 kt.
      const inbound = (leg.dtk ?? 0) + magVar;
      lines.push({ pts: racetrack(fix, inbound, 1.6, true), color, width: 2.5 });
      prev = fix;
      continue;
    }
    if (fix) {
      if (prev && !onDirect && distance(prev, fix) > 0.01) lines.push({ pts: [prev, fix], color, width });
      prev = fix;
      continue;
    }
    // A leg without a fix (heading or course to an altitude, vectors): arrowheads along its course
    // for an estimated length.
    if (prev && leg.dtk !== null) {
      const len = /^V[MI]$/.test(leg.kind) ? Math.min(6, mc.radiusNm) : 2.5; // [EST]
      const end = destination(prev, leg.dtk + magVar, len);
      lines.push({ pts: [prev, end], color, width, arrows: true });
      // A leg that ends at an altitude or a distance ends at a point with no fixed position: the
      // unanchored waypoint symbol there (PG p479). Vectors and manual legs have no end.
      if (UNANCHORED.test(leg.kind)) unanchored.push({ ...end, ident: leg.ident, active: isActive });
      prev = end;
    }
  }
  // Off-plan or on-plan direct-to: magenta from where it began.
  if (dto) lines.push({ pts: [{ lat: dto.fromLat, lon: dto.fromLon }, { lat: dto.lat, lon: dto.lon }], color: MAGENTA, width: 4 });

  // Draw: white first, magenta on top.
  const order = [...lines].sort((a, b) => Number(a.color === MAGENTA) - Number(b.color === MAGENTA));
  for (const l of order) {
    const xy = l.pts.map((p) => mc.toScreen(p.lat, p.lon));
    if (l.arrows) {
      drawArrowLine(ctx, xy[0], xy[xy.length - 1], l.color);
      continue;
    }
    ctx.beginPath();
    xy.forEach(([x, y], k) => (k ? ctx.lineTo(x, y) : ctx.moveTo(x, y)));
    ctx.lineJoin = "round";
    ctx.lineCap = "round";
    ctx.lineWidth = l.width + 2;
    ctx.strokeStyle = "rgba(0,0,0,0.55)";
    ctx.stroke();
    ctx.lineWidth = l.width;
    ctx.strokeStyle = l.color;
    ctx.stroke();
  }

  // Waypoints: symbol and flag. The active one in magenta.
  const activeIdent = dto ? dto.ident : act >= 0 ? legs[act]?.ident : null;
  const seen = new Set<string>();
  const vnavNext = nextConstraintIndex(plan);
  for (let i = 0; i < legs.length; i++) {
    const leg = legs[i];
    if (leg.lat === null || leg.lon === null) continue;
    if (leg.isMissed && !showMissed) continue;
    const key = leg.ident + leg.lat.toFixed(4);
    if (seen.has(key)) continue;
    seen.add(key);
    const [x, y] = mc.toScreen(leg.lat, leg.lon);
    if (!mc.inside(x, y, -10)) continue;
    if (UNANCHORED.test(leg.kind)) sym.unanchoredWpt(ctx, x, y);
    else drawWaypointSymbol(ctx, mc, leg.ident, leg.lat, leg.lon, x, y);
    const active = leg.ident === activeIdent && (i === act || !!dto);
    // The flag above and right of the point.
    font(ctx, 12, 700);
    const w = ctx.measureText(leg.ident).width + 8;
    const fx = x + 6, fy = y - 15;
    lab.take(fx, fy - 8, w, 16);
    drawFlag(ctx, leg.ident, fx, fy, active);
    // VNAV constraint tag left of the flag.
    const alt = leg.altitude;
    if (alt && st.on.vnav && mc.showAt(st.range.vnav) && (st.on.vnavAll ? i >= act : i === vnavNext) && (alt.designated || st.on.vnavAll)) {
      const t = `${alt.ft}`;
      font(ctx, 11, 700);
      const tw = ctx.measureText(t).width + 26;
      const tx = fx - tw - 2, ty = fy - 8;
      ctx.fillStyle = "#000";
      ctx.fillRect(tx, ty, tw, 16);
      ctx.strokeStyle = alt.designated ? "#00e8ff" : "#fff";
      ctx.lineWidth = 1.2;
      ctx.strokeRect(tx + 0.5, ty + 0.5, tw - 1, 15);
      ctx.fillStyle = alt.designated ? "#00e8ff" : "#fff";
      ctx.textAlign = "left";
      ctx.textBaseline = "middle";
      ctx.fillText(t, tx + 3, ty + 8.5);
      font(ctx, 8, 700);
      ctx.fillText("FT", tx + tw - 15, ty + 10);
    }
    picks.push({ x, y, hit: () => ({ lines: [leg.ident], distPx: 0, kind: "waypoint", ident: leg.ident, x, y }) });
  }
  for (const u of unanchored) {
    const [x, y] = mc.toScreen(u.lat, u.lon);
    if (!mc.inside(x, y, -10)) continue;
    sym.unanchoredWpt(ctx, x, y);
    if (u.ident) drawFlag(ctx, u.ident, x + 8, y - 15, u.active);
  }
  if (dto && !seen.has(dto.ident + dto.lat.toFixed(4))) {
    const [x, y] = mc.toScreen(dto.lat, dto.lon);
    drawWaypointSymbol(ctx, mc, dto.ident, dto.lat, dto.lon, x, y);
    drawFlag(ctx, dto.ident, x + 6, y - 15, true);
  }

  drawBod(ctx, mc, plan);
  // Top of descent.
  const g = s.fms.guidance;
  const tod = g.vnav?.todInSeconds ?? g.timeToTod;
  if (tod !== null && tod !== undefined && tod > 0 && s.sensors.gps.valid && s.sensors.gps.gs > 30) {
    const p = alongPlan(mc, plan, (s.sensors.gps.gs * tod) / 3600);
    if (p) {
      const [x, y] = mc.toScreen(p.lat, p.lon);
      if (mc.inside(x, y)) {
        ctx.beginPath();
        ctx.arc(x, y, 5, 0, Math.PI * 2);
        ctx.strokeStyle = "#fff";
        ctx.lineWidth = 1.5;
        ctx.stroke();
        ctx.beginPath();
        ctx.arc(x, y, 1.5, 0, Math.PI * 2);
        ctx.fillStyle = "#fff";
        ctx.fill();
        font(ctx, 11, 700);
        ctx.fillStyle = "#1d4d22";
        ctx.fillRect(x + 7, y - 7, 30, 14);
        ctx.fillStyle = "#fff";
        ctx.textAlign = "left";
        ctx.textBaseline = "middle";
        ctx.fillText("TOD", x + 10, y + 0.5);
      }
    }
  }
}

// Bottom of descent: where the VNAV path ends, the white ring on its dark square (PG p479).
function drawBod(ctx: Ctx, mc: MapCtx, plan: FlightPlanView) {
  const s = mc.sys;
  const bodS = s.fms.guidance.vnav?.bodInSeconds;
  if (bodS === null || bodS === undefined || bodS <= 0 || !s.sensors.gps.valid || s.sensors.gps.gs < 30) return;
  const p = alongPlan(mc, plan, (s.sensors.gps.gs * bodS) / 3600);
  if (!p) return;
  const [x, y] = mc.toScreen(p.lat, p.lon);
  if (mc.inside(x, y)) sym.bod(ctx, x, y);
}

function nextConstraintIndex(plan: FlightPlanView): number {
  for (let i = Math.max(0, plan.activeIndex); i < plan.legs.length; i++) if (plan.legs[i].altitude?.designated) return i;
  return -1;
}

// The point a distance ahead of the aircraft along the active leg and the legs after it.
// Legs that end at an altitude or a distance rather than a fix (ARINC 424 CA, VA, FA, CD, VD, FD).
const UNANCHORED = /^(CA|VA|FA|CD|VD|FD)$/;

function alongPlan(mc: MapCtx, plan: FlightPlanView, nm: number): Pt | null {
  const g = mc.sys.sensors.gps;
  let at: Pt = { lat: g.lat, lon: g.lon };
  for (let i = Math.max(0, plan.activeIndex); i < plan.legs.length; i++) {
    const l = plan.legs[i];
    if (l.lat === null || l.lon === null) continue;
    const to = { lat: l.lat, lon: l.lon };
    const d = distance(at, to);
    if (d >= nm) return destination(at, bearing(at, to), nm);
    nm -= d;
    at = to;
  }
  return null;
}

function racetrack(fix: Pt, inboundTrue: number, legNm: number, right: boolean): Pt[] {
  const r = legNm / Math.PI; // turn radius so each turn takes about as long as a leg [EST]
  const out = (inboundTrue + 180) % 360;
  const side = right ? 90 : -90;
  const pts: Pt[] = [fix];
  // Turn from the fix to outbound.
  const c1 = destination(fix, inboundTrue + side, r);
  for (let a = 0; a <= 180; a += 15) pts.push(destination(c1, inboundTrue - side + (right ? a : -a), r));
  const outEnd = destination(pts[pts.length - 1], out, legNm);
  pts.push(outEnd);
  const c2 = destination(outEnd, out + side, r);
  for (let a = 0; a <= 180; a += 15) pts.push(destination(c2, out - side + (right ? a : -a), r));
  pts.push(fix);
  return pts;
}

function drawArrowLine(ctx: Ctx, a: [number, number], b: [number, number], color: string) {
  const dx = b[0] - a[0], dy = b[1] - a[1];
  const len = Math.hypot(dx, dy);
  if (len < 4) return;
  const ux = dx / len, uy = dy / len;
  ctx.fillStyle = color;
  ctx.strokeStyle = "#000";
  ctx.lineWidth = 1;
  for (let t = 10; t < len; t += 16) {
    const x = a[0] + ux * t, y = a[1] + uy * t;
    ctx.beginPath();
    ctx.moveTo(x + ux * 6, y + uy * 6);
    ctx.lineTo(x - ux * 4 - uy * 5, y - uy * 4 + ux * 5);
    ctx.lineTo(x - ux * 1.5, y - uy * 1.5);
    ctx.lineTo(x - ux * 4 + uy * 5, y - uy * 4 - ux * 5);
    ctx.closePath();
    ctx.fill();
    ctx.stroke();
  }
}

// Flight plan waypoint flags: white box with black text; the active waypoint magenta text on black
// with a white border.
export function drawFlag(ctx: Ctx, s: string, x: number, y: number, active: boolean) {
  font(ctx, 12, 700);
  const w = ctx.measureText(s).width + 8;
  ctx.fillStyle = active ? "#000" : "#fff";
  ctx.fillRect(x, y - 8, w, 16);
  ctx.strokeStyle = active ? "#e8e8e8" : "#000";
  ctx.lineWidth = 1.3;
  ctx.strokeRect(x + 0.5, y - 7.5, w - 1, 15);
  ctx.fillStyle = active ? MAGENTA : "#000";
  ctx.textAlign = "left";
  ctx.textBaseline = "middle";
  ctx.fillText(s, x + 4, y + 0.5);
}

function drawWaypointSymbol(ctx: Ctx, mc: MapCtx, ident: string, lat: number, lon: number, x: number, y: number) {
  // The FMS names an along-track offset waypoint by its offset ("+10", "-5") and a parallel track
  // waypoint by its parent's ident with "-p".
  if (/^[+-]\d/.test(ident)) return sym.atkWpt(ctx, x, y);
  if (/-p$/.test(ident)) return sym.ptkWpt(ctx, x, y);
  const f = mc.sys.db.findOne(ident, { lat, lon });
  if (f && distance(f, { lat, lon }) < 1) {
    if ((f as any).runways && (f as Airport).freqs) {
      const info = aptInfo(f as Airport);
      info.style.rwyRot = mc.screenAngle(info.rwyTrue) + Math.PI / 2;
      sym.airport(ctx, x, y, info.style);
      return;
    }
    if (f.kind === "vor") return sym.vor(ctx, x, y, (f as Vor).type);
    if (f.kind === "ndb") return sym.ndb(ctx, x, y);
    if (f.kind === "user") return sym.userWpt(ctx, x, y);
  }
  sym.intersection(ctx, x, y);
}
