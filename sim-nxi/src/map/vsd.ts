// The Vertical Situation Display: the profile inset along the bottom of the nav map (Map Opt > Inset
// > VSD, or MENU > Show VSD). Terrain and obstacles along the track (TRK) or the flight plan (FPL),
// the aircraft, its flight path, the selected altitude, the flight plan's waypoints and altitude
// constraints, and distance marks. PG pp. 239-241 (Figure 5-70).
import type { Sys, PlanLegView } from "../sys/contracts";
import { COL, Ctx, font, roundRect, text } from "../gdu/draw";
import { destination, distance, bearing } from "../nav/geo";
import { setupOf } from "./setup";
import { topoColor } from "./terrainTiles";
import { obstacleColor } from "./features";
import * as sym from "./symbols";

export const VSD_H = 290;

interface ProfilePoint {
  nm: number;
  lat: number;
  lon: number;
}

type VsdObstacle = { lat: number; lon: number; topFt: number; heightFt: number; lit: boolean; kind: number };

// ---- Loading and stale data (PG Table 5-13) ---------------------------------------------------------
// "Loading..." for a moment after a range change, a full/half width change or the VSD first being
// shown; "VSD Data Old. Deselect and Reselect VSD" when the profile has not updated for 2 s or more
// (the instructor's ext.vsdStall freezes it; deselecting the VSD clears the fault).
const LOAD_S = 1.2; // [EST]
interface VsdLive {
  selected: boolean;
  range: number;
  w: number;
  loadUntil: number;
  staleSince: number | null;
  cache: HTMLCanvasElement | null;
}
const live = new WeakMap<Sys, VsdLive>();
function liveOf(sys: Sys): VsdLive {
  let v = live.get(sys);
  if (!v) live.set(sys, (v = { selected: false, range: -1, w: -1, loadUntil: 0, staleSince: null, cache: null }));
  return v;
}
// Called every simulation step by the Navigation Map: whether the VSD is on screen now.
export function vsdTick(sys: Sys, selected: boolean) {
  const v = liveOf(sys);
  const t = sys.time.sim;
  if (selected && !v.selected) v.loadUntil = t + LOAD_S;
  if (!selected && v.selected) {
    sys.ext.vsdStall = false;
    v.staleSince = null;
  }
  v.selected = selected;
  if (selected && sys.ext.vsdStall) v.staleSince ??= t;
  else v.staleSince = null;
}
export function vsdMessage(sys: Sys): string | null {
  const v = liveOf(sys);
  const t = sys.time.sim;
  if (v.staleSince !== null && t - v.staleSince >= 2) return "VSD Data Old. Deselect and Reselect VSD";
  if (t < v.loadUntil) return "Loading...";
  return null;
}

export function drawVsd(ctx: Ctx, sys: Sys, rect: { x: number; y: number; w: number; h: number }, mapRangeNm: number, obstacles: VsdObstacle[]) {
  const v = liveOf(sys);
  const t = sys.time.sim;
  if (v.range !== mapRangeNm || v.w !== rect.w) {
    if (v.range !== -1) v.loadUntil = t + LOAD_S;
    v.range = mapRangeNm;
    v.w = rect.w;
  }
  const msg = vsdMessage(sys);
  if (msg) {
    vsdFrame(ctx, rect);
    text(ctx, msg, rect.x + rect.w / 2, rect.y + rect.h / 2, "#fff", 16, "center", 500);
    ctx.restore();
    return;
  }
  // Stalled, under 2 s: the last profile stays as it was.
  if (v.staleSince !== null && v.cache) {
    ctx.drawImage(v.cache, rect.x, rect.y, rect.w, rect.h);
    return;
  }
  drawVsdNow(ctx, sys, rect, mapRangeNm, obstacles);
  // Keep what was drawn, for a stall.
  try {
    const m = ctx.getTransform();
    const c = (v.cache ??= document.createElement("canvas"));
    c.width = Math.round(rect.w * m.a);
    c.height = Math.round(rect.h * m.d);
    c.getContext("2d")!.drawImage(ctx.canvas, rect.x * m.a + m.e, rect.y * m.d + m.f, c.width, c.height, 0, 0, c.width, c.height);
  } catch {
    v.cache = null;
  }
}
// The inset's background and top rule (leaves the context saved and clipped: restore after).
function vsdFrame(ctx: Ctx, rect: { x: number; y: number; w: number; h: number }) {
  const { x, y, w, h } = rect;
  ctx.save();
  ctx.beginPath();
  ctx.rect(x, y, w, h);
  ctx.clip();
  ctx.fillStyle = "#0b0d10";
  ctx.fillRect(x, y, w, h);
  ctx.strokeStyle = "#9aa0a6";
  ctx.lineWidth = 2;
  ctx.beginPath();
  ctx.moveTo(x, y + 1);
  ctx.lineTo(x + w, y + 1);
  ctx.stroke();
}

function drawVsdNow(ctx: Ctx, sys: Sys, rect: { x: number; y: number; w: number; h: number }, mapRangeNm: number, obstacles: VsdObstacle[]) {
  const st = setupOf(sys.settings.mfdMap);
  const { x, y, w, h } = rect;
  ctx.save();
  ctx.beginPath();
  ctx.rect(x, y, w, h);
  ctx.clip();
  ctx.fillStyle = "#0b0d10";
  ctx.fillRect(x, y, w, h);
  ctx.strokeStyle = "#9aa0a6";
  ctx.lineWidth = 2;
  ctx.beginPath();
  ctx.moveTo(x, y + 1);
  ctx.lineTo(x + w, y + 1);
  ctx.stroke();

  const g = sys.sensors.gps;
  const plan = sys.fms.plan();
  const hasPlan = plan.activeIndex >= 0 && plan.legs.length > 1;
  // Where the aircraft is against the active leg: FPL mode needs it along the leg. (PG p240) [EST] limits
  const legProblem = ((): string | null => {
    if (!hasPlan) return null;
    const to = plan.legs[plan.activeIndex], from = plan.legs[plan.fromIndex ?? plan.activeIndex - 1];
    if (!to || !from || to.lat === null || to.lon === null || from.lat === null || from.lon === null) return null;
    const A = { lat: from.lat, lon: from.lon }, B = { lat: to.lat, lon: to.lon };
    const len = distance(A, B);
    if (len < 0.1) return null;
    const dA = distance(A, g), rel = ((bearing(A, g) - bearing(A, B)) * Math.PI) / 180;
    const along = dA * Math.cos(rel), xtk = Math.abs(dA * Math.sin(rel));
    if (len > 200 && xtk > 10) return "Flight Plan mode unavailable because aircraft off course and active leg over 200 NM";
    if (along > len + 0.5) return "Aircraft Beyond Active Leg";
    if (along < -0.5) return "Active Leg Begins Beyond Aircraft Position";
    return null;
  })();
  const mode = st.vsdMode === "AUTO" ? (hasPlan && !legProblem ? "FPL" : "TRK") : st.vsdMode;
  const modeText = st.vsdMode === "AUTO" ? `AUTO ${mode}` : mode;
  text(ctx, modeText, x + 6, y + 11, "#fff", 12, "left", 600);
  // PG Table 5-13: no terrain database, GPS position or altitude, barometric altitude, or track and
  // heading; a range under 1 NM. Dead reckoning is no GPS position (PG p243).
  const sen = sys.sensors;
  const unavailable = !g.valid || g.dr || !sen.air.valid || !(sen.att.headingValid || g.gs > 2) || mapRangeNm < 1 || !sys.sim.hasTerrain;
  if (unavailable) {
    text(ctx, "VSD Not Available", x + w / 2, y + h / 2, "#fff", 16, "center", 500);
    ctx.restore();
    return;
  }
  if (mode === "FPL" && !hasPlan) {
    text(ctx, "Flight Plan Not Available", x + w / 2, y + h / 2, "#fff", 16, "center", 500);
    ctx.restore();
    return;
  }
  if (mode === "FPL" && legProblem) {
    text(ctx, legProblem, x + w / 2, y + h / 2, "#fff", 16, "center", 500);
    ctx.restore();
    return;
  }
  // The path: along the track, or along the plan from the aircraft.
  const span = mode === "TRK" ? mapRangeNm : Math.min(2 * mapRangeNm, Math.max(mapRangeNm, remainingPlanNm(sys)));
  const path: ProfilePoint[] = [];
  const wpts: { nm: number; leg: PlanLegView; active: boolean }[] = [];
  const steps = 120;
  if (mode === "TRK") {
    for (let i = 0; i <= steps; i++) {
      const nm = (span * i) / steps;
      const p = destination(g, g.track, nm);
      path.push({ nm, lat: p.lat, lon: p.lon });
    }
  } else {
    // Walk the plan.
    let at = { lat: g.lat, lon: g.lon };
    let done = 0;
    const pts: { lat: number; lon: number; nm: number }[] = [{ ...at, nm: 0 }];
    for (let i = plan.activeIndex; i < plan.legs.length && done < span; i++) {
      const l = plan.legs[i];
      if (l.lat === null || l.lon === null || l.isMissed) continue;
      const d = distance(at, { lat: l.lat, lon: l.lon });
      done += d;
      pts.push({ lat: l.lat, lon: l.lon, nm: done });
      wpts.push({ nm: done, leg: l, active: i === plan.activeIndex });
      at = { lat: l.lat, lon: l.lon };
    }
    for (let i = 0; i <= steps; i++) {
      const nm = (span * i) / steps;
      let k = 1;
      while (k < pts.length - 1 && pts[k].nm < nm) k++;
      const a = pts[k - 1], b = pts[Math.min(k, pts.length - 1)];
      if (b.nm <= a.nm || nm >= pts[pts.length - 1].nm) {
        const last = pts[pts.length - 1];
        const brg = pts.length > 1 ? bearing(pts[pts.length - 2], last) : g.track;
        const p = destination(last, brg, nm - last.nm);
        path.push({ nm, lat: p.lat, lon: p.lon });
      } else {
        const p = destination(a, bearing(a, b), nm - a.nm);
        path.push({ nm, lat: p.lat, lon: p.lon });
      }
    }
  }
  // Terrain under the path: the highest within the swath (terminal 2 nm, en route 4 nm wide).
  const phase = sys.fms.guidance.phase;
  const swath = phase === "ENR" || phase === "OCN" ? 4 : phase === "TERM" ? 2 : 0.6;
  const terrain = path.map((p, i) => {
    const brg = i < path.length - 1 ? bearing(p, path[i + 1]) : bearing(path[i - 1] ?? p, p);
    let hi = sys.sim.groundFt(p.lat, p.lon);
    for (const s of [-0.5, 0.5]) {
      const q = destination(p, brg + 90, s * swath);
      hi = Math.max(hi, sys.sim.groundFt(q.lat, q.lon));
    }
    return Math.max(0, hi);
  });
  // Vertical scale: the aircraft, the selected altitude and the terrain in view.
  const alt = sys.sensors.air.alt;
  const sel = sys.refs.selectedAltitude;
  const tMax = Math.max(...terrain);
  let top = Math.max(alt, sel, tMax) + 1500;
  let bot = Math.max(0, Math.min(alt, ...terrain) - 1500);
  const minSpan = 4000;
  if (top - bot < minSpan) top = bot + minSpan;
  const stepFt = top - bot > 12000 ? 5000 : top - bot > 6000 ? 2000 : 1000;
  bot = Math.floor(bot / stepFt) * stepFt;
  top = Math.ceil(top / stepFt) * stepFt;
  const px0 = x + 56, px1 = x + w - 14, py0 = y + 44, py1 = y + h - 22;
  const X = (nm: number) => px0 + ((px1 - px0) * nm) / span;
  const Y = (ft: number) => py1 - ((py1 - py0) * (ft - bot)) / (top - bot);
  // Altitude scale.
  ctx.strokeStyle = "#9aa0a6";
  ctx.lineWidth = 1;
  ctx.beginPath();
  ctx.moveTo(px0 - 6, py0);
  ctx.lineTo(px0 - 6, py1);
  ctx.stroke();
  for (let ft = bot; ft <= top; ft += stepFt) {
    const yy = Y(ft);
    ctx.beginPath();
    ctx.moveTo(px0 - 12, yy);
    ctx.lineTo(px0 - 6, yy);
    ctx.stroke();
    text(ctx, String(ft), px0 - 14, yy, "#fff", 11, "right", 500);
  }
  text(ctx, "FT", px0 - 14, py1 + 10, "#fff", 9, "right", 500);
  // Terrain profile, coloured by height like the topo map.
  for (let i = 0; i < path.length - 1; i++) {
    const xa = X(path[i].nm), xb = X(path[i + 1].nm);
    const t = terrain[i];
    const [r, gg, b] = topoColor(t);
    const grad = ctx.createLinearGradient(0, Y(t), 0, py1);
    grad.addColorStop(0, `rgb(${r},${gg},${b})`);
    grad.addColorStop(1, `rgb(${r * 0.55},${gg * 0.55},${b * 0.55})`);
    ctx.fillStyle = grad;
    ctx.fillRect(xa, Y(t), xb - xa + 0.6, py1 - Y(t));
  }
  // Obstacles within the swath.
  for (const o of obstacles) {
    if (o.heightFt < 200) continue;
    let best = Infinity, at = 0;
    for (let i = 0; i < path.length; i += 4) {
      const d = distance(path[i], o);
      if (d < best) (best = d), (at = path[i].nm);
    }
    if (best > swath / 2 || at <= 0) continue;
    sym.obstacle(ctx, X(at), Y(o.topFt) + 4, o.heightFt >= 1000, o.lit, obstacleColor(o.topFt, g.altFt), o.kind === 2);
  }
  // Waypoint columns and constraints (FPL).
  for (const wp of wpts) {
    if (wp.nm > span) break;
    const xx = X(wp.nm);
    ctx.save();
    ctx.setLineDash([3, 4]);
    ctx.strokeStyle = "#9aa0a6";
    ctx.beginPath();
    ctx.moveTo(xx, y + 34);
    ctx.lineTo(xx, py1);
    ctx.stroke();
    ctx.restore();
    font(ctx, 11, 700);
    const tw = ctx.measureText(wp.leg.ident).width + 8;
    roundRect(ctx, xx - tw / 2, y + 4, tw, 15, 2, "#000", wp.active ? COL.magenta : "#9aa0a6", 1);
    text(ctx, wp.leg.ident, xx, y + 12, wp.active ? COL.magenta : "#fff", 11, "center", 700);
    const c = wp.leg.altitude;
    if (c) {
      text(ctx, `${c.ft}FT`, xx, y + 28, c.designated ? COL.cyan : "#fff", 11, "center", 600);
      if (c.designated) {
        const yy = Y(c.ft);
        ctx.beginPath();
        ctx.moveTo(xx - 5, yy - 5);
        ctx.lineTo(xx + 5, yy - 5);
        ctx.lineTo(xx, yy + 1);
        ctx.closePath();
        ctx.strokeStyle = COL.cyan;
        ctx.lineWidth = 1.5;
        ctx.stroke();
      }
    }
  }
  // Winds aloft (Map Settings > VSD > Winds, data link winds): the head/tailwind component at each
  // scale altitude, five columns across, and the data's age box at the top right (PG pp. 294-295).
  if (st.on.vsdWinds !== false) drawVsdWinds(ctx, sys, path, bot, top, stepFt, X, Y, px1, y, x + w);
  // Selected altitude: a cyan dashed line and its value at the top left.
  ctx.save();
  ctx.setLineDash([8, 5]);
  ctx.strokeStyle = COL.cyan;
  ctx.lineWidth = 1.5;
  ctx.beginPath();
  ctx.moveTo(px0, Y(sel));
  ctx.lineTo(px1, Y(sel));
  ctx.stroke();
  ctx.restore();
  text(ctx, `${sel}`, x + 40, y + 28, COL.cyan, 14, "right", 600);
  text(ctx, "FT", x + 42, y + 30, COL.cyan, 9, "left", 600);
  // The aircraft and its flight path vector.
  const ay = Y(alt);
  const fpa = g.gs > 20 ? Math.atan2(sys.sensors.air.vs, g.gs * 101.27) : 0; // ft/min over ft/min
  const nmAhead = span;
  const endFt = alt + Math.tan(fpa) * nmAhead * 6076;
  ctx.strokeStyle = "#fff";
  ctx.lineWidth = 2;
  ctx.beginPath();
  ctx.moveTo(px0 + 10, ay);
  ctx.lineTo(X(nmAhead), Y(endFt));
  ctx.stroke();
  // Side view of the aircraft.
  ctx.save();
  ctx.translate(px0 + 2, ay);
  ctx.beginPath();
  ctx.moveTo(-12, -1);
  ctx.lineTo(8, -1);
  ctx.lineTo(12, 1);
  ctx.lineTo(-10, 2);
  ctx.closePath();
  ctx.moveTo(-12, -1);
  ctx.lineTo(-13, -6);
  ctx.lineTo(-9, -1);
  ctx.closePath();
  ctx.fillStyle = "#fff";
  ctx.fill();
  ctx.strokeStyle = "#000";
  ctx.lineWidth = 1;
  ctx.stroke();
  ctx.restore();
  // Distance marks.
  text(ctx, "0", px0, py1 + 11, "#fff", 11, "center", 500);
  const half = span / 2;
  const fmt = (v: number) => (v < 10 ? (Math.round(v * 10) / 10).toString() : Math.round(v).toString());
  text(ctx, `${fmt(half)}`, X(half), py1 + 11, "#fff", 11, "center", 500);
  text(ctx, `${fmt(span)}NM`, px1, py1 + 11, "#fff", 11, "right", 500);
  ctx.restore();
}

function remainingPlanNm(sys: Sys): number {
  const plan = sys.fms.plan();
  const g = sys.sensors.gps;
  let at = { lat: g.lat, lon: g.lon };
  let d = 0;
  for (let i = Math.max(0, plan.activeIndex); i < plan.legs.length; i++) {
    const l = plan.legs[i];
    if (l.lat === null || l.lon === null || l.isMissed) continue;
    d += distance(at, { lat: l.lat, lon: l.lon });
    at = { lat: l.lat, lon: l.lon };
  }
  return d;
}

// One head/tailwind arrow: the shaft with its head pointing left (headwind) or right (tailwind), and
// the speed at the tail as on a wind barb: a pennant per 50 kt, a long tick per 10, a short one per 5;
// under 5 kt nothing (Table 6-5).
function windArrow(ctx: Ctx, xEnd: number, y: number, comp: number) {
  if (Math.abs(comp) < 5) return; // under 5 kt: none
  const kt = Math.round(Math.abs(comp) / 5) * 5;
  const head = comp > 0 ? -1 : 1; // headwind points left
  const L = 26;
  // The arrow sits left of xEnd: the head at the left end for a headwind, at the right for a tailwind.
  const x0 = xEnd - L, x1 = xEnd;
  const tip = head < 0 ? x0 : x1, tail = head < 0 ? x1 : x0;
  ctx.save();
  ctx.strokeStyle = "#fff";
  ctx.fillStyle = "#fff";
  ctx.lineWidth = 1.2;
  ctx.beginPath();
  ctx.moveTo(x0, y);
  ctx.lineTo(x1, y);
  ctx.moveTo(tip - head * 4, y - 3.5);
  ctx.lineTo(tip, y);
  ctx.lineTo(tip - head * 4, y + 3.5);
  ctx.stroke();
  let n50 = Math.floor(kt / 50), n10 = Math.floor((kt % 50) / 10), n5 = kt % 10 >= 5 ? 1 : 0;
  let bx = tail;
  const toward = head < 0 ? -1 : 1; // from the tail toward the head
  for (; n50 > 0; n50--) {
    ctx.beginPath();
    ctx.moveTo(bx, y);
    ctx.lineTo(bx, y - 7);
    ctx.lineTo(bx + toward * 4, y);
    ctx.closePath();
    ctx.fill();
    bx += toward * 5;
  }
  for (; n10 > 0; n10--) {
    ctx.beginPath();
    ctx.moveTo(bx, y);
    ctx.lineTo(bx, y - 7);
    ctx.stroke();
    bx += toward * 3;
  }
  if (n5) {
    ctx.beginPath();
    ctx.moveTo(bx, y);
    ctx.lineTo(bx, y - 4);
    ctx.stroke();
  }
  ctx.restore();
}

function drawVsdWinds(ctx: Ctx, sys: Sys, path: ProfilePoint[], bot: number, top: number, stepFt: number, X: (nm: number) => number, Y: (ft: number) => number, px1: number, y0: number, right: number) {
  const wx = (sys.ext as any).wxProducts;
  if (!wx || !wx.model || !sys.sensors.gps.valid) return;
  // The winds product: the Canadian one when the NEXRAD region is Canada, else the US one.
  const key = setupOf(sys.settings.mfdMap).nexradRegion === "CNDA" ? "windsCN" : "winds";
  const stt = wx.state ? wx.state(key) : null;
  const compile = stt && stt.compile !== null && !stt.expired ? stt.compile : null;
  // The age box: winds icon, region, age.
  const bw = 72, bx = right - bw - 4, by = y0 + 38;
  roundRect(ctx, bx, by, bw, 18, 3, "#000", "#9aa0a6", 1);
  ctx.save();
  ctx.strokeStyle = "#fff";
  ctx.lineWidth = 1.3;
  ctx.beginPath();
  ctx.moveTo(bx + 6, by + 13);
  ctx.lineTo(bx + 14, by + 5);
  ctx.lineTo(bx + 14, by + 9);
  ctx.stroke();
  ctx.restore();
  text(ctx, key === "windsCN" ? "CN" : "US", bx + 18, by + 9.5, "#fff", 11, "left", 600);
  const age = stt && stt.age !== null ? (stt.expired ? "--" : `${Math.max(0, Math.floor(stt.age / 60))}m`) : "N/A";
  text(ctx, age, bx + bw - 5, by + 9.5, "#fff", 11, "right", 600);
  if (compile === null) return;
  const span = path[path.length - 1].nm;
  for (let ft = bot; ft <= top; ft += stepFt) {
    if (ft <= 0) continue;
    const yy = Y(ft);
    for (let k = 1; k <= 5; k++) {
      if (k === 5 && yy > by - 8 && yy < by + 26) continue; // under the age box
      const nm = (span * (k - 0.05)) / 5;
      const i = Math.min(path.length - 2, Math.max(0, Math.round((nm / span) * (path.length - 1))));
      const p = path[i], q = path[i + 1];
      const trk = bearing(p, q);
      const w = wx.model.windAt(p.lat, p.lon, ft, compile);
      const comp = w.kt * Math.cos(((w.fromTrue - trk) * Math.PI) / 180); // + headwind
      windArrow(ctx, Math.min(px1, X(nm)), yy, comp);
    }
  }
}
