// The SVT symbols drawn in 2-D over the terrain with the same camera: the pathway boxes along the
// flight plan, the airport signs and the obstacle towers. Terrain hides signs and towers behind
// ridges (a line-of-sight check over the height grid, refreshed twice a second).
import type { Sys, PlanLegView } from "../../sys/contracts";
import type { SimCore, Obstacle } from "../../sim/core";
import type { Airport } from "../../nav/navdb";
import { distance, FT_PER_NM } from "../../nav/geo";
import { Camera, V3, FT, M_PER_DEG, EARTH_M } from "./camera";
import { drawSymbol, drawLabelAndTrend } from "../../hazards/tfcDraw";
import type { Tgt } from "../../hazards/tfcSim";

const MAGENTA = "#d848d8";
const GREEN = "#20e040";
const WHITE = "#e8e8e8";
const GREY = "#9a9a9a";

type Pt = { lat: number; lon: number };

export class SvtOverlay {
  private seen = new Map<string, boolean>();
  private seenAt = 0;
  private nearObs: Obstacle[] = [];
  private obsAt = -1e9;

  constructor(private sys: Sys, private sim: SimCore) {}

  draw(ctx: CanvasRenderingContext2D, cam: Camera, now: number) {
    const r = this.sys.refs;
    if (now - this.seenAt > 500) {
      this.seen.clear();
      this.seenAt = now;
    }
    this.obstacles(ctx, cam, now);
    if (r.svtPathways) this.pathways(ctx, cam);
    if (r.svtAptSign) this.airportSigns(ctx, cam);
    this.traffic(ctx, cam);
  }

  // ---- Traffic (PG p80) ----------------------------------------------------------------------------
  // The traffic the maps show, at its position in the scene, with the same symbols, colours, relative
  // altitude labels and trend arrows, larger as it gets closer. Not shown: traffic within 250 ft
  // laterally, traffic whose altitude is unknown, and ground traffic [EST]. Terrain hides it.
  private traffic(ctx: CanvasRenderingContext2D, cam: Camera) {
    const sim = this.sys.ext.trafficSim as { shown(): Tgt[] } | undefined;
    if (!sim) return;
    const list = sim.shown();
    if (!list.length) return;
    const shown: { d: number; x: number; y: number; t: Tgt; ang: number; size: number }[] = [];
    for (const t of list) {
      if (t.onGround || t.vehicle || t.noBearing || !Number.isFinite(t.relAltFt) || !Number.isFinite(t.altFt)) continue;
      const altM = cam.altM + t.relAltFt * FT;
      const rel = cam.rel(t.lat, t.lon, altM);
      const lateral = Math.hypot(rel[0], rel[1]);
      if (lateral < 250 * FT) continue;
      const c = cam.cam(rel);
      if (c[2] < 30) continue;
      const p = cam.screen(c);
      if (!p || p[0] < -30 || p[0] > 1054 || p[1] < -30 || p[1] > 798) continue;
      if (!this.visible("tfc:" + t.id + ":" + Math.round(t.lat * 2000) + "," + Math.round(t.lon * 2000), cam, t, altM)) continue;
      const d = Math.hypot(rel[0], rel[1], rel[2]);
      // Size with distance: about 20 px at half a mile, the map symbol's size near 3 NM, 7 px far off. [EST]
      const size = Math.max(7, Math.min(22, 18500 / Math.max(d, 1)));
      // The symbol points along the target's track as seen from behind own ship (heading-up).
      const ang = (((t.trackTrue - cam.heading) % 360) * Math.PI) / 180;
      shown.push({ d, x: p[0], y: p[1], t, ang, size });
    }
    if (!shown.length) return;
    shown.sort((a, b) => b.d - a.d);
    ctx.save();
    // Not over the airspeed and altitude tapes.
    ctx.beginPath();
    ctx.rect(0, 0, 1024, 768);
    ctx.rect(155, 85, 86, 396);
    ctx.rect(704, 85, 152, 396);
    ctx.clip("evenodd");
    for (const o of shown) {
      drawSymbol(ctx, o.x, o.y, o.t, o.ang, o.size);
      drawLabelAndTrend(ctx, o.x, o.y, o.t, o.size, Math.round(Math.max(13, Math.min(17, o.size * 1.1))));
    }
    ctx.restore();
  }

  // ---- Line of sight -----------------------------------------------------------------------------
  private visible(key: string, cam: Camera, p: Pt, altM: number): boolean {
    const v = this.seen.get(key);
    if (v !== undefined) return v;
    const target = cam.rel(p.lat, p.lon, altM);
    let ok = true;
    const n = 24;
    for (let i = 2; i < n; i++) {
      const t = i / n;
      const lat = cam.lat + (p.lat - cam.lat) * t, lon = cam.lon + (p.lon - cam.lon) * t;
      const x = (lon - cam.lon) * cam.mPerDegLon, y = (lat - cam.lat) * M_PER_DEG;
      const ground = this.sim.groundFt(lat, lon) * FT - cam.altM - (x * x + y * y) / (2 * EARTH_M);
      if (ground > target[2] * t + 8) {
        ok = false;
        break;
      }
    }
    this.seen.set(key, ok);
    return ok;
  }

  // ---- Pathways ------------------------------------------------------------------------------------
  private pathways(ctx: CanvasRenderingContext2D, cam: Camera) {
    const s = this.sys;
    const g = s.fms.guidance;
    const plan = s.fms.plan();
    if (!g.active || !s.sensors.gps.valid) return;
    const legs = plan.legs;
    type Seg = { a: Pt; b: Pt; altA: number; altB: number; color: string; active: boolean; final: boolean };
    const segs: Seg[] = [];
    const selFt = s.refs.selectedAltitude;
    const vnavFt = g.vnav ? g.vnav.targetAlt : -Infinity;
    const levelFt = Math.max(selFt, vnavFt);
    const locCdi = s.cdi.source !== "GPS" && s.nav.rx[s.cdi.source === "NAV1" ? 0 : 1].isLoc;
    const isApproach = (l: PlanLegView) => !!l.procedure && /^Approach/i.test(l.procedure);
    const legAlt = (l: PlanLegView | undefined, fallback: number) => (l && l.altitude && !l.altitude.invalid ? l.altitude.ft : fallback);
    const has = (l: PlanLegView | undefined): l is PlanLegView & { lat: number; lon: number } => !!l && l.lat !== null && l.lon !== null;

    let from: Pt | null = null;
    let to: Pt | null = null;
    if (plan.directTo) {
      from = { lat: plan.directTo.fromLat, lon: plan.directTo.fromLon };
      to = { lat: plan.directTo.lat, lon: plan.directTo.lon };
    } else if (plan.activeIndex >= 0) {
      const t = legs[plan.activeIndex], f = legs[plan.fromIndex];
      if (has(t)) {
        to = t;
        from = has(f) ? f : null;
      }
    } else if (g.to) {
      to = g.to;
    }
    if (!to) return;
    if (!from) from = { lat: s.sensors.gps.lat, lon: s.sensors.gps.lon };
    const activeLeg = plan.directTo ? undefined : legs[plan.activeIndex];
    const fromLeg = plan.directTo ? undefined : legs[plan.fromIndex];
    const glide = g.glidepath && g.glidepath.valid ? g.glidepath.angle || 3 : 3;
    // The final approach segment (FAF to MAP) descends on the glidepath; elsewhere level.
    const final = !!(activeLeg && activeLeg.isMap && fromLeg && fromLeg.isFaf);
    const activeColor = final && locCdi ? GREEN : MAGENTA;
    if (final) {
      const mapFt = legAlt(activeLeg, s.sensors.air.alt - 1000);
      const dis = distance(from, to);
      segs.push({ a: from, b: to, altA: mapFt + Math.tan((glide * Math.PI) / 180) * dis * FT_PER_NM, altB: mapFt, color: activeColor, active: true, final: true });
    } else {
      const alt = activeLeg && isApproach(activeLeg) ? Math.max(legAlt(activeLeg, levelFt), vnavFt) : levelFt;
      segs.push({ a: from, b: to, altA: alt, altB: alt, color: activeColor, active: true, final: false });
    }
    // The next legs of the plan, white, until a leg without a fix or the missed approach.
    if (!plan.directTo && !g.susp && plan.activeIndex >= 0) {
      let prev: (PlanLegView & { lat: number; lon: number }) | null = has(activeLeg) ? activeLeg : null;
      for (let i = plan.activeIndex + 1; i < legs.length && segs.length < 4 && prev; i++) {
        const l = legs[i];
        if (!has(l) || l.isMissed || l.isHold) break;
        if (l.isMap && prev.isFaf) {
          const mapFt = legAlt(l, 0);
          const dis = distance(prev, l);
          segs.push({ a: prev, b: l, altA: mapFt + Math.tan((glide * Math.PI) / 180) * dis * FT_PER_NM, altB: mapFt, color: WHITE, active: false, final: true });
        } else {
          const alt = isApproach(l) ? legAlt(l, segs[segs.length - 1].altB) : Math.max(selFt, segs[segs.length - 1].altB);
          segs.push({ a: prev, b: l, altA: segs[segs.length - 1].altB, altB: alt, color: WHITE, active: false, final: false });
          segs[segs.length - 1].altA = alt; // drawn level at the leg's target
        }
        prev = l;
      }
    }

    // Box size: 700 x 200 ft; on an approach no larger than half the full scales.
    let wFt = 700, hFt = 200;
    if (g.approachActive) {
      wFt = Math.min(700, (g.fullScaleNm * FT_PER_NM) / 2);
      if (g.glidepath && Math.abs(g.glidepath.dots) > 0.05) hFt = Math.min(200, Math.abs((g.glidepath.devFt / g.glidepath.dots) * 2) / 2);
    }
    const spacingNm = 0.4;
    // Off the leg or off the altitude, more boxes; centred, four.
    const offAlt = Math.abs(s.sensors.air.alt - segs[0].altA);
    const intercepting = Math.abs(g.xtk) > 0.15 || offAlt > 150;
    let budget = Math.max(4, Math.min(20, 4 + Math.floor(Math.abs(g.xtk) / 0.1) + Math.floor(offAlt / 100)));
    ctx.save();
    ctx.lineJoin = "round";
    const acPos = { lat: s.sensors.gps.lat, lon: s.sensors.gps.lon };
    for (const seg of segs) {
      if (budget <= 0) break;
      const A = cam.rel(seg.a.lat, seg.a.lon, 0), Bp = cam.rel(seg.b.lat, seg.b.lon, 0);
      const ex = Bp[0] - A[0], ey = Bp[1] - A[1];
      const L = Math.hypot(ex, ey);
      if (L < 30) continue;
      const ux = ex / L, uy = ey / L;
      // Where the aircraft is along this leg.
      const along = seg.active ? -(A[0] * ux + A[1] * uy) : 0;
      void acPos;
      const step = spacingNm * 1852;
      let k = Math.max(0, Math.ceil((along + 0.25 * 1852) / step));
      for (; k * step < L - 1 && budget > 0; k++) {
        const sAt = k * step;
        const t = sAt / L;
        const lat = seg.a.lat + (seg.b.lat - seg.a.lat) * t, lon = seg.a.lon + (seg.b.lon - seg.a.lon) * t;
        const altFt = seg.altA + (seg.altB - seg.altA) * t;
        this.box(ctx, cam, lat, lon, altFt * FT, ux, uy, wFt * FT, hFt * FT, seg.color, seg.active && intercepting ? step * 0.22 : 0);
        budget--;
      }
    }
    ctx.restore();
  }

  private box(ctx: CanvasRenderingContext2D, cam: Camera, lat: number, lon: number, altM: number, ux: number, uy: number, w: number, h: number, color: string, tick: number) {
    const c = cam.rel(lat, lon, altM);
    if (Math.hypot(c[0], c[1]) > 30000) return;
    const rx = uy, ry = -ux;
    const corner = (sx: number, sz: number, a = 0): V3 => cam.cam([c[0] + rx * sx * w / 2 + ux * a, c[1] + ry * sx * w / 2 + uy * a, c[2] + sz * h / 2]);
    const pts = [corner(-1, -1), corner(1, -1), corner(1, 1), corner(-1, 1)];
    const lines: [number, number, number, number][] = [];
    for (let i = 0; i < 4; i++) {
      const sgm = cam.segment(pts[i], pts[(i + 1) % 4]);
      if (sgm) lines.push(sgm);
    }
    if (tick > 0)
      for (const [sx, sz] of [[-1, -1], [1, -1], [1, 1], [-1, 1]]) {
        const sgm = cam.segment(corner(sx, sz), corner(sx, sz, tick));
        if (sgm) lines.push(sgm);
      }
    if (!lines.length) return;
    const dist = Math.hypot(c[0], c[1], c[2]);
    const lw = Math.max(1.5, Math.min(3, 9000 / Math.max(dist, 1)));
    for (const [pass, col, wdt] of [[0, "rgba(0,0,0,0.55)", lw + 1.5], [1, color, lw]] as [number, string, number][]) {
      void pass;
      ctx.beginPath();
      for (const [x1, y1, x2, y2] of lines) {
        ctx.moveTo(x1, y1);
        ctx.lineTo(x2, y2);
      }
      ctx.strokeStyle = col;
      ctx.lineWidth = wdt;
      ctx.stroke();
    }
  }

  // ---- Airport signs -------------------------------------------------------------------------------
  private airportSigns(ctx: CanvasRenderingContext2D, cam: Camera) {
    const s = this.sys;
    const here = { lat: cam.lat, lon: cam.lon };
    const list = s.db.near(here, 15.5).airports as Airport[];
    const signs: { d: number; x: number; y: number; ident: string | null }[] = [];
    for (const a of list) {
      if (a.type === "heliport" || a.type === "closed" || a.type === "balloonport") continue;
      const d = distance(here, a);
      if (d > 15 || d < 4.5) continue;
      const elevM = (a.elev ?? this.sim.groundFt(a.lat, a.lon)) * FT;
      const p = cam.project(a.lat, a.lon, elevM);
      if (!p || p[0] < -60 || p[0] > 1084 || p[1] < 0 || p[1] > 760) continue;
      if (!this.visible("apt:" + a.ident, cam, a, elevM + 15)) continue;
      signs.push({ d, x: p[0], y: p[1], ident: d <= 8 ? a.ident : null });
    }
    if (!signs.length) return;
    signs.sort((a, b) => b.d - a.d);
    ctx.save();
    // Not behind the airspeed and altitude tapes.
    ctx.beginPath();
    ctx.rect(0, 0, 1024, 768);
    ctx.rect(155, 85, 86, 396);
    ctx.rect(704, 85, 152, 396);
    ctx.clip("evenodd");
    ctx.font = "500 15px Roboto";
    ctx.textAlign = "center";
    ctx.textBaseline = "middle";
    for (const g of signs) {
      const post = 44;
      const top = g.y - post;
      ctx.strokeStyle = "rgba(0,0,0,0.5)";
      ctx.lineWidth = 3;
      ctx.beginPath();
      ctx.moveTo(g.x, g.y);
      ctx.lineTo(g.x, top);
      ctx.stroke();
      ctx.strokeStyle = "#e8e8e8";
      ctx.lineWidth = 1.5;
      ctx.stroke();
      if (g.ident) {
        const w = ctx.measureText(g.ident).width + 8;
        ctx.fillStyle = "rgba(16,20,26,0.9)";
        ctx.fillRect(g.x - w / 2, top - 17, w, 17);
        ctx.strokeStyle = "#fff";
        ctx.lineWidth = 1;
        ctx.strokeRect(g.x - w / 2 + 0.5, top - 16.5, w - 1, 16);
        ctx.fillStyle = "#fff";
        ctx.fillText(g.ident, g.x, top - 8);
      } else {
        ctx.fillStyle = "#3a7ac8";
        ctx.fillRect(g.x - 18, top - 10, 36, 10);
        ctx.strokeStyle = "#8db8ea";
        ctx.lineWidth = 1;
        ctx.strokeRect(g.x - 17.5, top - 9.5, 35, 9);
      }
    }
    ctx.restore();
  }

  // ---- Obstacles -----------------------------------------------------------------------------------
  private obstacles(ctx: CanvasRenderingContext2D, cam: Camera, now: number) {
    if (now - this.obsAt > 2000 || now < this.obsAt) {
      this.obsAt = now;
      const dLat = 12 / 60, dLon = dLat / Math.cos((cam.lat * Math.PI) / 180);
      this.nearObs = this.sim.obstacleList.filter((o) => Math.abs(o.lat - cam.lat) < dLat && Math.abs(o.lon - cam.lon) < dLon && o.heightFt >= 200);
    }
    const altFt = cam.altM / FT;
    const shown: { d: number; x: number; yb: number; yt: number; lit: boolean }[] = [];
    for (const o of this.nearObs) {
      if (o.topFt < altFt - 1000) continue;
      const base = cam.rel(o.lat, o.lon, (o.topFt - o.heightFt) * FT);
      const d = Math.hypot(base[0], base[1]);
      if (d > 10 * 1852) continue;
      const b = cam.screen(cam.cam(base));
      const t = cam.screen(cam.cam([base[0], base[1], base[2] + o.heightFt * FT]));
      if (!b || !t || b[0] < -20 || b[0] > 1044 || t[1] > 768 || b[1] < 0) continue;
      if (!this.visible(`obs:${o.lat},${o.lon}`, cam, o, o.topFt * FT)) continue;
      shown.push({ d, x: b[0], yb: b[1], yt: Math.min(t[1], b[1] - 14), lit: o.lit });
    }
    shown.sort((a, b) => b.d - a.d);
    ctx.save();
    ctx.lineJoin = "round";
    for (const o of shown) {
      const h = o.yb - o.yt;
      const w = Math.max(5, h * 0.32);
      const path = () => {
        ctx.beginPath();
        ctx.moveTo(o.x - w / 2, o.yb);
        ctx.lineTo(o.x, o.yt);
        ctx.lineTo(o.x + w / 2, o.yb);
        ctx.moveTo(o.x - w / 4, o.yb - h * 0.5);
        ctx.lineTo(o.x + w / 4, o.yb - h * 0.5);
      };
      path();
      ctx.strokeStyle = "rgba(0,0,0,0.6)";
      ctx.lineWidth = 3;
      ctx.stroke();
      path();
      ctx.strokeStyle = "#e6e6e6";
      ctx.lineWidth = 1.4;
      ctx.stroke();
      ctx.fillStyle = "#e6e6e6";
      ctx.beginPath();
      ctx.arc(o.x, o.yt, 1.8, 0, Math.PI * 2);
      ctx.fill();
      if (o.lit) {
        ctx.strokeStyle = "#e6e6e6";
        ctx.lineWidth = 1;
        ctx.beginPath();
        for (const a of [-0.6, 0, 0.6]) {
          ctx.moveTo(o.x + Math.sin(a) * 3.5, o.yt - Math.cos(a) * 3.5);
          ctx.lineTo(o.x + Math.sin(a) * 7, o.yt - Math.cos(a) * 7);
        }
        ctx.stroke();
      }
    }
    ctx.restore();
  }
}
