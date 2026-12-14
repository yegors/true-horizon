// The map renderer: one for every map (the MFD pages, the PFD inset and HSI maps, the WPT, NRST,
// FPL and PROC page maps). A page hands it a MapView; it projects, draws the basemap (topographic or
// relative terrain, water), the land, airspace, airways, airports and navaids, obstacles, the flight
// plan, the hazard painters (weather, traffic, terrain alerts), the aircraft and the map's furniture
// (range ring or compass arc and label, orientation, north arrow, wind and track vectors, fuel range
// rings, selected-altitude arc, topo scale or terrain legend, status icons).
//
// Geometry: the range on the label is the distance from the aircraft to the range ring. The ring's
// radius is a fixed share of the map: 0.257 of the height on MFD maps (about 175 px on the nav map,
// "roughly half the range to the top edge"), 0.44 of the height in the PFD inset, and the rose's
// radius (rect.w / 2) for the HSI map. Projection: equirectangular about the view's centre, rotated so
// `upTrue` points up.
import type { MapRenderer, MapView, Sys } from "../sys/contracts";
import { MAP_RANGES_NM, MapSettings, rangeParts } from "../sys/settings";
import { COL, Ctx, font, line, measure, roundRect, text } from "../gdu/draw";
import { inflate } from "../nav/navdb";
import { DEG, norm360 } from "../nav/geo";
import type { MapCtx, MapLayers, MapPainter, PointerHit } from "./types";
import { setupOf } from "./setup";
import { TerrainTiles, Basemap, topoColor, REL_RED, REL_YELLOW, REL_GREEN } from "./terrainTiles";
import { AirspaceDb, Airspace } from "./airspace";
import { Labeler, Pickable, ObstacleIndex, drawLand, drawAirspace, drawAirways, drawAviation, drawObstacles, airspaceHit, runwaysOf } from "./features";
import { drawFlightPlan, planIdents } from "./fpl";
import * as sym from "./symbols";
import { chartTiles } from "./chartLayer";

const DEFAULT_LAYERS: MapLayers = {
  terrain: "TOPO", aviation: true, flightPlan: true, obstacles: false, traffic: false,
  nexrad: false, lightning: false, cellMov: false, metar: false, sigAir: false, tfr: true, echoTops: false, cloudTops: false,
  pireps: false, aireps: false, county: false, cyclone: false, sfc: "OFF", frzLvl: false, winds: null, icing: null, turb: null,
  rangeRing: true, orientationLabel: true, northArrow: true, windVector: true, trackVector: true, fuelRing: true, selAltArc: true,
  topoScale: true, terrainLegend: true, statusIcons: true, aircraft: true, compassArc: true, ageBoxes: true,
};

// The orientation a map shows: North up above the "North Up Above" range.
export function effectiveOrientation(sys: Sys, requested: MapView["orientation"], rangeNm: number): MapView["orientation"] {
  const m = sys.settings.mfdMap;
  if (m.autoNorthUpAboveNm !== null && m.autoNorthUpAboveNm !== undefined && rangeNm >= m.autoNorthUpAboveNm - 1e-6) return "NORTH_UP"; // "when the map range reaches" it (PG p133)
  return requested;
}
export function orientationOf(m: MapSettings): MapView["orientation"] {
  return m.orientation === "TRACK UP" ? "TRACK_UP" : m.orientation === "HDG UP" ? "HDG_UP" : "NORTH_UP";
}
// The basemap a map settings block asks for (TER softkey: Off / Topo / REL).
export function basemapOf(m: MapSettings): Basemap {
  if (m.terrain === "REL") return "REL";
  if (m.terrain === "TOPO" || m.terrain === "ABS") return "TOPO";
  return m.topo ? "TOPO" : "OFF";
}

export class Renderer implements MapRenderer {
  tiles: TerrainTiles;
  airspace = new AirspaceDb();
  obstacles = new ObstacleIndex();
  private lab = new Labeler();
  private picks = new Map<string, { list: Pickable[]; airspaces: Airspace[]; mc: MapCtx }>();
  // Displayed elevation extremes of the last topo draw, for the topo scale.
  private shownMin = 0;
  private shownMax = 0;

  constructor(public sys: Sys) {
    this.tiles = new TerrainTiles(sys.sim);
    void this.airspace.load("data/airspace.bin");
    void this.loadObstacles();
  }

  // The terrain region carries no obstacles: the FAA's obstacle file is served beside it
  // (tools/obstacles.py), and handed to the core's list for the terrain alerting too.
  private async loadObstacles() {
    try {
      const res = await fetch("data/obstacles-pnw.bin");
      if (!res.ok) return;
      const raw = await inflate(new Uint8Array(await res.arrayBuffer()));
      const d = JSON.parse(new TextDecoder().decode(raw));
      if (this.sys.sim.obstacleList.length === 0) {
        for (const [lat, lon, top, agl, lit, kind] of d.obstacles) this.sys.sim.obstacleList.push({ lat, lon, topFt: top, heightFt: agl, lit: !!lit, kind });
      }
    } catch (e) {
      console.warn("obstacles", e);
    }
  }

  // ---- Projection and layers --------------------------------------------------------------------
  ctxFor(view: MapView, now: number): MapCtx {
    const s = this.sys;
    const pfd = view.owner === "PFD_INSET" || view.owner === "PFD_HSI";
    const settings = pfd ? s.settings.pfdMap : s.settings.mfdMap;
    const r = view.rect;
    const ringR = view.shape === "hsi-arc" || view.owner === "PFD_HSI" ? r.w / 2 : view.owner === "PFD_INSET" ? 0.44 * r.h : 0.257 * r.h;
    const rangeNm = view.rangeNm;
    const ppn = ringR / rangeNm;
    const orientation = effectiveOrientation(s, view.orientation, rangeNm);
    const ac = view.aircraft;
    let upTrue = 0;
    if (orientation === "TRACK_UP" && ac) upTrue = ac.trackTrue;
    else if (orientation === "HDG_UP" && ac) upTrue = ac.headingTrue;
    else if (orientation === "DTK_UP" && ac) upTrue = s.fms.guidance.active ? s.fms.guidance.dtk + s.sensors.gps.magVar : ac.trackTrue;
    const cx = r.x + r.w * view.anchor.x, cy = r.y + r.h * view.anchor.y;
    const c = view.center;
    const cosLat = Math.cos(c.lat * DEG);
    const cu = Math.cos(upTrue * DEG), su = Math.sin(upTrue * DEG);
    const toScreen = (lat: number, lon: number): [number, number] => {
      let dl = lon - c.lon;
      if (dl > 180) dl -= 360;
      else if (dl < -180) dl += 360;
      const e = dl * 60 * cosLat, n = (lat - c.lat) * 60;
      return [cx + ppn * (cu * e - su * n), cy - ppn * (su * e + cu * n)];
    };
    const toLatLon = (x: number, y: number) => {
      const ex = (x - cx) / ppn, ny = -(y - cy) / ppn;
      const e = cu * ex + su * ny, n = -su * ex + cu * ny;
      return { lat: c.lat + n / 60, lon: c.lon + e / (60 * cosLat) };
    };
    const corners = [[r.x, r.y], [r.x + r.w, r.y], [r.x, r.y + r.h], [r.x + r.w, r.y + r.h]];
    const radiusNm = Math.max(...corners.map(([x, y]) => Math.hypot(x - cx, y - cy))) / ppn;
    const decl = settings.declutter;
    const layers = { ...this.layersFor(view, settings, orientation), ...(view.layers ?? {}) } as MapLayers;
    const ri = MAP_RANGES_NM.findIndex((x) => Math.abs(x - rangeNm) < 1e-6);
    const gps = s.sensors.gps;
    return {
      sys: s,
      view: { ...view, orientation },
      layers,
      now,
      pfd,
      declutter: decl,
      settings,
      rangeNm,
      ppn,
      upTrue,
      cx,
      cy,
      radiusNm,
      rect: r,
      toScreen,
      toLatLon,
      screenAngle: (trueDeg: number) => (trueDeg - upTrue - 90) * DEG,
      inside: (x: number, y: number, m = 0) => x >= r.x - m && x <= r.x + r.w + m && y >= r.y - m && y <= r.y + r.h + m,
      showAt: (maxRangeNm: number) => {
        if (!pfd) return rangeNm <= maxRangeNm + 1e-6;
        // The PFD drops each item two range steps below the MFD setting.
        const k = MAP_RANGES_NM.findIndex((x) => x >= maxRangeNm - 1e-6);
        const lim = MAP_RANGES_NM[Math.max(0, (k < 0 ? MAP_RANGES_NM.length - 1 : k) - 2)];
        return (ri >= 0 ? MAP_RANGES_NM[ri] : rangeNm) <= lim + 1e-6;
      },
      ownAltFt: gps.valid || gps.dr ? gps.altFt : null,
    };
  }

  private layersFor(view: MapView, m: MapSettings, orientation: MapView["orientation"]): MapLayers {
    const s = this.sys;
    const st = setupOf(s.settings.mfdMap);
    const L: MapLayers = { ...DEFAULT_LAYERS };
    L.terrain = basemapOf(m);
    if (L.terrain !== "OFF" && !this.showTopo(m, view)) L.terrain = L.terrain === "REL" ? "REL" : "OFF";
    L.obstacles = !!st.on.obstacle;
    L.traffic = !!m.traffic;
    L.nexrad = !!m.nexrad;
    L.lightning = !!m.lightning;
    L.metar = !!m.metar;
    L.tfr = !!st.on.tfr;
    L.trackVector = !!s.settings.mfdMap.trackVector;
    L.windVector = !!s.settings.mfdMap.windVector;
    L.fuelRing = !!s.settings.mfdMap.fuelRing;
    L.selAltArc = !!s.settings.mfdMap.selAltArc;
    L.topoScale = !!s.settings.mfdMap.topoScale;
    L.compassArc = orientation !== "NORTH_UP";
    switch (view.owner) {
      case "PFD_INSET":
      case "PFD_HSI":
        L.windVector = false;
        L.topoScale = false;
        L.fuelRing = false;
        L.ageBoxes = !!s.ext.pfdWxLegend;
        L.statusIcons = view.owner === "PFD_INSET";
        L.terrainLegend = false;
        L.compassArc = false; // the PFD maps draw their own heading arc (HSI) or a plain ring
        if (view.owner === "PFD_HSI") {
          L.rangeRing = false;
          L.northArrow = false;
          L.orientationLabel = false;
        }
        break;
      case "MFD_TERRAIN":
        // Relative terrain and obstacles need the GPS position and altitude.
        L.terrain = s.sensors.gps.valid ? "REL" : "OFF";
        L.obstacles = s.sensors.gps.valid;
        L.nexrad = L.lightning = L.metar = false;
        L.traffic = false;
        L.ageBoxes = false;
        L.rangeRing = false;
        L.compassArc = true;
        L.topoScale = false;
        L.fuelRing = false;
        L.trackVector = false;
        L.selAltArc = false;
        L.statusIcons = false; // only the legend (Figures 6-64, 6-66)
        L.water = false; // terrain without the basemap (PG p316)
        break;
      case "MFD_CHARTS":
        // Only the overlays the guide lists for the charts (PG p152); the chart is the basemap.
        L.terrain = "OFF";
        L.aviation = false;
        L.obstacles = false;
        Object.assign(L, { nexrad: false, lightning: false, metar: false, tfr: false, irSat: false });
        L.fuelRing = false;
        L.topoScale = false;
        L.terrainLegend = false;
        L.ageBoxes = false;
        L.compassArc = false;
        break;
      case "MFD_WEATHER":
        L.terrain = "OFF";
        L.traffic = false;
        L.fuelRing = false;
        L.selAltArc = false;
        L.trackVector = false;
        L.topoScale = false;
        L.obstacles = false;
        break;
      case "MFD_WPT":
      case "MFD_NRST":
      case "MFD_FPL":
      case "MFD_PROC":
        L.windVector = view.owner !== "MFD_WPT";
        L.statusIcons = false;
        L.fuelRing = false;
        L.ageBoxes = false;
        L.topoScale = false;
        break;
    }
    // NEXRAD and relative terrain do not share a map: relative terrain wins (the softkeys keep
    // them apart on the MFD).
    if (L.terrain === "REL" && L.nexrad) L.nexrad = false;
    return L;
  }
  private showTopo(m: MapSettings, view: MapView): boolean {
    // Terrain Display's range limit (Map Setup), the PFD two steps earlier.
    const lim = (m.topoRangeNm as number) ?? 1000;
    void view;
    return view.rangeNm <= lim + 1e-6;
  }

  // ---- Drawing ----------------------------------------------------------------------------------
  draw(ctx: Ctx, view: MapView, now: number): void {
    const s = this.sys;
    // The PFD's traffic inset is the traffic module's own drawing.
    if ((view.owner as string) === "PFD_TFC" && s.ext.drawTrafficMap) {
      s.ext.drawTrafficMap(ctx, view.rect, now);
      return;
    }
    const mc = this.ctxFor(view, now);
    const r = view.rect;
    const lab = this.lab;
    lab.reset();
    const picks: Pickable[] = [];
    const airspaces: Airspace[] = [];
    this.picks.set(view.owner, { list: picks, airspaces, mc });
    const painters: MapPainter[] = s.ext.mapPainters ?? [];
    // Without a valid GPS position (dead reckoning included) the hazards drawn on the maps are removed
    // until it returns, their status icons crossed out (CRG p109); the hazard pages keep their own.
    const hazOwn = view.owner === "MFD_WEATHER" || view.owner === "MFD_TRAFFIC" || view.owner === "MFD_TERRAIN";
    const hazards: MapPainter[] = s.sensors.gps.valid || hazOwn ? painters : [];
    ctx.save();
    ctx.beginPath();
    if (view.shape === "hsi-arc") ctx.arc(r.x + r.w / 2, r.y + r.h / 2, r.w / 2, 0, Math.PI * 2);
    else ctx.rect(r.x, r.y, r.w, r.h);
    ctx.clip();
    ctx.fillStyle = "#000";
    ctx.fillRect(r.x, r.y, r.w, r.h);

    const gpsOk = s.sensors.gps.valid || s.sensors.gps.dr;
    const charts = view.owner === "MFD_CHARTS";
    if (charts) chartTiles().draw(ctx, mc, mc.layers.chart ?? "VFR", !!mc.layers.chartNight);
    else this.drawBasemap(ctx, mc);
    for (const p of hazards) safe(() => p.draw(ctx, mc, "under"));
    if (!charts) drawLand(ctx, mc, lab);
    if (mc.layers.aviation && this.airspace.ready) drawAirspace(ctx, mc, this.airspace, picks, airspaces);
    const plan = s.fms.plan();
    const pIdents = mc.layers.flightPlan ? planIdents(plan) : new Set<string>();
    const awyFixes = new Set<string>();
    drawAirways(ctx, mc, lab, awyFixes);
    if (this.obstacles.built !== s.sim.obstacleList.length) this.obstacles.build(s.sim.obstacleList);
    const st = setupOf(s.settings.mfdMap);
    const obsRange = view.owner === "MFD_TERRAIN" ? 1000 : mc.pfd ? stepsDown(st.range.obstacle, 2) : st.range.obstacle;
    drawObstacles(ctx, mc, this.obstacles, picks, obsRange);
    drawAviation(ctx, mc, lab, picks, s.sim.runwayList, awyFixes, pIdents);
    if (st.on.rwyExt && mc.showAt(st.range.rwyExt) && mc.layers.flightPlan) drawRunwayExtensions(ctx, mc, pIdents, s.sim.runwayList);
    drawFlightPlan(ctx, mc, plan, lab, picks);
    for (const p of hazards) safe(() => p.draw(ctx, mc, "over"));
    if (gpsOk && view.aircraft) {
      this.drawFuelRing(ctx, mc);
      this.drawSelAltArc(ctx, mc);
      this.drawTrackVector(ctx, mc);
      if (!charts) this.drawFieldOfView(ctx, mc);
    }
    // On a chart the aircraft shows only where the chart covers its position, in its gray circle of
    // uncertainty (PG p152, p407).
    const onChart = !charts || (view.aircraft ? chartTiles().layerAt(mc.layers.chart ?? "VFR", mc.rangeNm, view.aircraft.lat, view.aircraft.lon) : null);
    if (charts && onChart && view.aircraft && gpsOk) this.drawUncertainty(ctx, mc, onChart as string);
    if (mc.layers.aircraft && view.aircraft && gpsOk && onChart) this.drawAircraft(ctx, mc);
    for (const p of hazards) safe(() => p.draw(ctx, mc, "top"));
    // Furniture.
    this.drawRange(ctx, mc);
    this.drawOrientation(ctx, mc);
    if (mc.layers.windVector) this.drawWind(ctx, mc);
    let topRight = r.y + 4 + (mc.layers.windVector && this.windShown(mc) ? 21 : 0);
    if (mc.layers.ageBoxes) for (const p of painters) if (p.ageBoxes) safe(() => (topRight = p.ageBoxes!(ctx, mc, r.x + r.w - 4, topRight)));
    void topRight;
    let right = r.x + r.w - 4;
    const bottom = r.y + r.h - 4;
    if (mc.layers.terrain === "REL" && mc.layers.terrainLegend) right = this.drawTerrainLegend(ctx, mc, right, bottom) - 4;
    else if (mc.layers.terrain === "TOPO" && mc.layers.topoScale && !mc.pfd) right = this.drawTopoScale(ctx, mc, right, bottom) - 4;
    if (mc.layers.statusIcons) {
      if (mc.layers.terrain === "REL") right -= this.drawTerrainIcon(ctx, right, bottom, !s.sensors.gps.valid) + 3;
      for (const p of painters) if (p.statusIcon) safe(() => (right -= p.statusIcon!(ctx, mc, right, bottom) + 3));
    }
    let left = bottom;
    if (mc.declutter > 0 && !mc.pfd && !charts) left -= this.drawDetailIcon(ctx, r.x + 4, bottom, mc.declutter) + 4;
    for (const p of hazards) if (p.banners) safe(() => (left -= p.banners!(ctx, mc, r.x + 4, left)));
    // (The terrain page has its own centre banners, PG Table 6-12.)
    if (!gpsOk && view.owner !== "MFD_WEATHER" && view.owner !== "MFD_TERRAIN") {
      font(ctx, 17, 600);
      const t = "NO GPS POSITION";
      const w = ctx.measureText(t).width + 16;
      const x = r.x + r.w / 2, y = r.y + r.h / 2;
      roundRect(ctx, x - w / 2, y - 13, w, 26, 3, "#000", "#fff", 1);
      text(ctx, t, x, y + 1, COL.yellow, 17, "center", 600);
    }
    ctx.restore();
  }

  // The airspaces drawn on a map that contain a point (the pointer's "Review Airspaces").
  airspacesAt(owner: string, lat: number, lon: number): Airspace[] {
    const last = this.picks.get(owner);
    return last ? last.airspaces.filter((a) => AirspaceDb.contains(a, lat, lon)) : [];
  }
  // What is under a screen point of a view: the nearest feature within 12 px, else the airspace it
  // is inside.
  pick(view: MapView, x: number, y: number, now: number): PointerHit | null {
    const last = this.picks.get(view.owner);
    if (!last) return null;
    const mc = last.mc;
    let best: PointerHit | null = null;
    let bestD = 13;
    for (const p of last.list) {
      const d = Math.hypot(p.x - x, p.y - y);
      if (d < bestD) {
        bestD = d;
        best = { ...p.hit(), distPx: d };
      }
    }
    for (const p of this.sys.ext.mapPainters ?? []) {
      if (!p.pointer) continue;
      const h = p.pointer(mc, x, y);
      if (h && h.distPx < bestD) {
        bestD = h.distPx;
        best = h;
      }
    }
    if (best) return best;
    const ll = mc.toLatLon(x, y);
    for (const a of last.airspaces) if (AirspaceDb.contains(a, ll.lat, ll.lon)) return airspaceHit(a);
    void now;
    return null;
  }

  // ---- Basemap ----------------------------------------------------------------------------------
  private drawBasemap(ctx: Ctx, mc: MapCtx) {
    const s = this.sys;
    const t = this.tiles;
    t.beginFrame();
    const mode = mc.layers.terrain;
    const z = TerrainTiles.zoomFor(mc.ppn);
    const dLat = Math.pow(2, z), dLon = dLat * TerrainTiles.lonFactor;
    const c = mc.view.center;
    const rLat = mc.radiusNm / 60, rLon = mc.radiusNm / (60 * Math.cos(c.lat * DEG));
    const i0 = Math.floor((c.lat - rLat) / dLat), i1 = Math.floor((c.lat + rLat) / dLat);
    const j0 = Math.floor((c.lon - rLon) / dLon), j1 = Math.floor((c.lon + rLon) / dLon);
    const ref = mc.ownAltFt ?? 0;
    const onGround = this.relOnGround();
    const N = TerrainTiles.N;
    let mn = Infinity, mx = -Infinity;
    // The tiles nearest the centre are made first.
    const order: [number, number][] = [];
    for (let i = i0; i <= i1; i++) for (let j = j0; j <= j1; j++) order.push([i, j]);
    const ci = (c.lat / dLat), cj = (c.lon / dLon);
    order.sort((a, b) => Math.hypot(a[0] + 0.5 - ci, a[1] + 0.5 - cj) - Math.hypot(b[0] + 0.5 - ci, b[1] + 0.5 - cj));
    if (order.length > 400) order.length = 400;
    ctx.save();
    ctx.imageSmoothingEnabled = mc.ppn * dLat * 60 / N > 1.2;
    for (const [i, j] of order) {
      const north = (i + 1) * dLat, west = j * dLon;
      // Cull tiles off the map.
      const corners = [mc.toScreen(north, west), mc.toScreen(north, west + dLon), mc.toScreen(north - dLat, west), mc.toScreen(north - dLat, west + dLon)];
      const xs = corners.map((p) => p[0]), ys = corners.map((p) => p[1]);
      const r = mc.rect;
      if (Math.max(...xs) < r.x || Math.min(...xs) > r.x + r.w || Math.max(...ys) < r.y || Math.min(...ys) > r.y + r.h) continue;
      let tile = t.get(z, i, j, true);
      let src: [number, number, number, number] = [0, 0, N, N];
      if (!tile) {
        const fb = t.fallback(z, i, j);
        if (!fb) continue;
        tile = fb.t;
        src = fb.sub;
      } else {
        mn = Math.min(mn, tile.minFt);
        mx = Math.max(mx, tile.maxFt);
      }
      const img = t.paint(tile, mode, ref, onGround, mc.layers.water !== false);
      // Affine map of the tile's samples to the screen (exact: the projection is linear in lat/lon).
      const [x0, y0] = corners[0];
      const [x1, y1] = corners[1];
      const [x2, y2] = corners[2];
      const a = (x1 - x0) / N, b = (y1 - y0) / N, cc = (x2 - x0) / N, d = (y2 - y0) / N;
      ctx.setTransform(a, b, cc, d, x0, y0);
      // A hair of overlap hides the seams between tiles.
      ctx.drawImage(img, src[0], src[1], src[2], src[3], -0.02, -0.02, N + 0.6, N + 0.6);
    }
    ctx.restore();
    if (isFinite(mn)) {
      this.shownMin = mn;
      this.shownMax = mx;
    }
  }

  // ---- Aircraft and vectors ---------------------------------------------------------------------
  private acScreen(mc: MapCtx): [number, number] {
    const ac = mc.view.aircraft!;
    return mc.toScreen(ac.lat, ac.lon);
  }
  private drawAircraft(ctx: Ctx, mc: MapCtx) {
    const s = this.sys;
    const ac = mc.view.aircraft!;
    const [x, y] = this.acScreen(mc);
    if (!mc.inside(x, y, 20)) return;
    const hdgValid = s.sensors.att.valid && s.sensors.att.headingValid !== false;
    if (!hdgValid && s.sensors.gps.gs < 5) {
      sym.aircraftNoHeading(ctx, x, y);
      return;
    }
    const dir = hdgValid ? ac.headingTrue : ac.trackTrue;
    const scale = mc.pfd ? 0.85 : 1;
    sym.aircraft(ctx, x, y, (dir - mc.upTrue) * DEG, scale);
    if (s.sensors.gps.dr) text(ctx, "DR", x, y + 1, COL.amber, 13, "center", 700);
  }

  // The gray circle of uncertainty about the aircraft on a chart: the chart's own positional error,
  // so it differs by chart and grows with the scale. [EST radii, measured on Figures 5-22 to 5-24 at
  // 15 NM: VFR sectional about 2.4 NM, IFR Low about 15 NM, IFR High about 12.5 NM; the TAC half the
  // sectional's.]
  private drawUncertainty(ctx: Ctx, mc: MapCtx, layer: string) {
    const nm = ({ sec: 2.4, tac: 1.2, lo: 15, hi: 12.5 } as Record<string, number>)[layer] ?? 2.4;
    const [x, y] = this.acScreen(mc);
    const r = Math.max(14, Math.min(nm * mc.ppn, mc.rangeNm * mc.ppn * 1.05));
    ctx.save();
    ctx.beginPath();
    ctx.arc(x, y, r, 0, Math.PI * 2);
    ctx.fillStyle = "rgba(118,118,118,0.5)";
    ctx.fill();
    ctx.lineWidth = 1;
    ctx.strokeStyle = "rgba(90,90,90,0.6)";
    ctx.stroke();
    ctx.restore();
  }

  // SVT field of view (Map Settings > Map > Field of View, MFD maps): two dashed lines from the
  // aircraft along the edges of the PFD's synthetic vision view. [EST ±25° about the heading]
  private drawFieldOfView(ctx: Ctx, mc: MapCtx) {
    const s = this.sys;
    if (mc.pfd || !s.settings.mfdMap.fieldOfView || !s.sensors.att.headingValid) return;
    const [x0, y0] = this.acScreen(mc);
    const hdg = s.sensors.att.heading + s.sensors.gps.magVar;
    const L = Math.max(mc.rect.w, mc.rect.h);
    ctx.save();
    ctx.setLineDash([8, 6]);
    for (const off of [-25, 25]) {
      const a = (hdg + off - mc.upTrue) * DEG;
      line(ctx, x0, y0, x0 + Math.sin(a) * L, y0 - Math.cos(a) * L, "#000", 4);
      line(ctx, x0, y0, x0 + Math.sin(a) * L, y0 - Math.cos(a) * L, "#fff", 2);
    }
    ctx.restore();
  }

  private drawTrackVector(ctx: Ctx, mc: MapCtx) {
    const s = this.sys;
    const g = s.sensors.gps;
    if (!mc.layers.trackVector || g.gs < 30 || s.sim.get("OnGround") > 0.5) return;
    const T = Number(s.settings.mfdMap.trackVectorSeconds) || 60;
    const [x0, y0] = this.acScreen(mc);
    let trk = g.track;
    const rate = T <= 60 ? s.sensors.att.turnRate : 0; // deg/s
    const steps = 24;
    const dt = T / steps;
    let x = x0, y = y0, turned = 0;
    ctx.beginPath();
    ctx.moveTo(x, y);
    for (let k = 0; k < steps; k++) {
      const dd = (g.gs / 3600) * dt * mc.ppn;
      if (Math.abs(turned) < 90) {
        trk += rate * dt;
        turned += rate * dt;
      }
      const a = (trk - mc.upTrue) * DEG;
      x += Math.sin(a) * dd;
      y -= Math.cos(a) * dd;
      ctx.lineTo(x, y);
    }
    ctx.lineWidth = 4;
    ctx.strokeStyle = "rgba(0,0,0,0.6)";
    ctx.stroke();
    ctx.lineWidth = 2;
    ctx.strokeStyle = COL.cyan;
    ctx.stroke();
  }

  private drawFuelRing(ctx: Ctx, mc: MapCtx) {
    const s = this.sys;
    if (!mc.layers.fuelRing) return;
    const g = s.sensors.gps;
    const ff = s.sim.get("FuelFlow");
    if (g.gs < 30 || ff < 0.5 || s.sim.get("OnGround") > 0.5) return;
    const fob = s.sim.get("FuelLeft") + s.sim.get("FuelRight") + s.sim.get("FuelAuxLeft") + s.sim.get("FuelAuxRight");
    const hours = fob / ff;
    const reserveH = (Number(s.settings.mfdMap.fuelReserveMin) || 45) / 60;
    const [x, y] = this.acScreen(mc);
    const total = g.gs * hours * mc.ppn;
    const toReserve = g.gs * (hours - reserveH) * mc.ppn;
    ctx.save();
    ctx.lineWidth = 2;
    if (hours <= reserveH) {
      ctx.strokeStyle = COL.amber;
      ctx.beginPath();
      ctx.arc(x, y, total, 0, Math.PI * 2);
      ctx.stroke();
    } else {
      ctx.strokeStyle = "#3fd23f";
      ctx.beginPath();
      ctx.arc(x, y, total, 0, Math.PI * 2);
      ctx.stroke();
      ctx.setLineDash([8, 6]);
      ctx.beginPath();
      ctx.arc(x, y, toReserve, 0, Math.PI * 2);
      ctx.stroke();
      ctx.setLineDash([]);
      // The time to reserve in a small box on the dashed ring.
      const lx = x + toReserve * Math.cos(-Math.PI / 4), ly = y + toReserve * Math.sin(-Math.PI / 4);
      if (mc.inside(lx, ly, -20)) {
        const m = Math.round((hours - reserveH) * 60);
        const t = `${String(Math.floor(m / 60)).padStart(2, "0")}h ${String(m % 60).padStart(2, "0")}m`;
        font(ctx, 11, 600);
        const w = ctx.measureText(t).width + 8;
        roundRect(ctx, lx - w / 2, ly - 8, w, 16, 2, "#000", "#3fd23f", 1);
        text(ctx, t, lx, ly + 0.5, "#3fd23f", 11, "center", 600);
      }
    }
    ctx.restore();
  }

  private drawSelAltArc(ctx: Ctx, mc: MapCtx) {
    const s = this.sys;
    if (!mc.layers.selAltArc) return;
    const g = s.sensors.gps;
    const alt = s.sensors.air.alt, vs = s.sensors.air.vs, sel = s.refs.selectedAltitude;
    const diff = sel - alt;
    if (g.gs < 30 || Math.abs(vs) < 150 || Math.abs(diff) < 75 || Math.sign(diff) !== Math.sign(vs)) return;
    const nm = (g.gs * (Math.abs(diff) / Math.abs(vs))) / 60;
    const rad = nm * mc.ppn;
    if (rad < 12) return;
    const [x, y] = this.acScreen(mc);
    const a = (g.track - mc.upTrue - 90) * DEG;
    const half = Math.min(0.6, 28 / rad);
    ctx.beginPath();
    ctx.arc(x, y, rad, a - half, a + half);
    ctx.lineWidth = 4;
    ctx.strokeStyle = "rgba(0,0,0,0.6)";
    ctx.stroke();
    ctx.lineWidth = 2;
    ctx.strokeStyle = COL.cyan;
    ctx.stroke();
  }

  // ---- Furniture --------------------------------------------------------------------------------
  private drawRange(ctx: Ctx, mc: MapCtx) {
    const L = mc.layers;
    const v = mc.view;
    const r = mc.rect;
    // Centre: the aircraft (the ring and arc are about it), else the map's centre.
    let [x, y] = v.aircraft ? this.acScreen(mc) : [mc.cx, mc.cy];
    if (v.pointer || !mc.inside(x, y)) [x, y] = [mc.cx, mc.cy];
    const R = mc.rangeNm * mc.ppn;
    let labelAt: [number, number] | null = null;
    if (L.compassArc && v.orientation !== "NORTH_UP" && !v.pointer) {
      // The heading arc: 120 degrees ahead, labels every 30 degrees (magnetic), the range label at
      // its left end.
      const magUp = norm360(mc.upTrue - this.sys.sensors.gps.magVar);
      ctx.save();
      ctx.strokeStyle = "#fff";
      ctx.lineWidth = 1.5;
      ctx.beginPath();
      ctx.arc(x, y, R, (-90 - 60) * DEG, (-90 + 60) * DEG);
      ctx.stroke();
      for (let d = Math.ceil((magUp - 60) / 10) * 10; d <= magUp + 60 + 1e-6; d += 10) {
        const rel = d - magUp;
        const a = (rel - 90) * DEG;
        const major = norm360(d) % 30 === 0;
        const l = major ? 9 : 5;
        ctx.beginPath();
        ctx.moveTo(x + Math.cos(a) * R, y + Math.sin(a) * R);
        ctx.lineTo(x + Math.cos(a) * (R - l), y + Math.sin(a) * (R - l));
        ctx.stroke();
        if (major) {
          const lbl = String(Math.round(norm360(d)) || 360).padStart(3, "0");
          sym.mapLabel(ctx, lbl === "360" ? "360" : lbl, x + Math.cos(a) * (R - 20), y + Math.sin(a) * (R - 20), "#fff", 12, "center", 700);
        }
      }
      // End caps.
      for (const e of [-60, 60]) {
        const a = (e - 90) * DEG;
        const tx = -Math.sin(a), ty = Math.cos(a);
        ctx.beginPath();
        ctx.moveTo(x + Math.cos(a) * R, y + Math.sin(a) * R);
        ctx.lineTo(x + Math.cos(a) * (R - 12), y + Math.sin(a) * (R - 12));
        ctx.moveTo(x + Math.cos(a) * R - tx * 5 * Math.sign(e), y + Math.sin(a) * R - ty * 5 * Math.sign(e));
        ctx.lineTo(x + Math.cos(a) * R, y + Math.sin(a) * R);
        ctx.stroke();
      }
      ctx.restore();
      // The range label sits just outside the arc, up and left (Figure 6-65).
      const a = (-44 - 90) * DEG;
      labelAt = [x + Math.cos(a) * (R + 14), y + Math.sin(a) * (R + 14)];
    } else if (L.rangeRing) {
      ctx.beginPath();
      ctx.arc(x, y, R, 0, Math.PI * 2);
      ctx.lineWidth = v.owner === "MFD_CHARTS" ? 2 : 1.5;
      // On the charts a dark grey ring, which shows on the white IFR charts (Figures 5-22 to 5-24).
      ctx.strokeStyle = v.owner === "MFD_CHARTS" ? "rgba(60,60,60,0.85)" : "rgba(255,255,255,0.92)";
      ctx.stroke();
      // PG Figure 5-3: the label's centre 45 degrees up-left, just outside the ring.
      const a = (-90 - 45) * DEG;
      labelAt = [x + Math.cos(a) * (R + 4), y + Math.sin(a) * (R + 4)];
    }
    // The range label. On the PFD inset it sits under the orientation label.
    if (v.owner === "PFD_INSET") labelAt = [r.x + 2, r.y + 21];
    else if (v.owner === "PFD_HSI") labelAt = [r.x + r.w * 0.18, r.y + r.h * 0.86];
    if (!labelAt) return;
    const [num, unit] = rangeParts(mc.rangeNm);
    if (v.owner === "PFD_INSET" && !v.autoRange) {
      // Native figure (PG p120): a white-edged dark box at x 1, y 506-528, the range in cyan
      // (17 px digits, 12 px unit).
      font(ctx, 17, 500);
      const n = ctx.measureText(num).width;
      font(ctx, 12, 500);
      const u = ctx.measureText(unit).width;
      const bx = r.x + 1, by = r.y + 24;
      roundRect(ctx, bx, by, n + u + 14, 22, 5, "rgba(24,28,30,0.85)", "#f0f4f4", 2);
      font(ctx, 17, 500);
      ctx.fillStyle = COL.cyan;
      ctx.textAlign = "left";
      ctx.textBaseline = "alphabetic";
      ctx.fillText(num, bx + 6, by + 17);
      font(ctx, 12, 500);
      ctx.fillText(unit, bx + 7 + n, by + 17);
      return;
    }
    // The MFD maps use the PFD inset's style (PG Figures 5-3, 5-9): a dark box with a thin white edge,
    // the range in cyan (17 px digits, 12 px unit); with auto zoom "AUTO" above the range in the same
    // box.
    font(ctx, 17, 500);
    const wn = ctx.measureText(num).width;
    font(ctx, 12, 500);
    const wu = ctx.measureText(unit).width;
    const auto = !!v.autoRange;
    const w = Math.max(wn + wu + 14, auto ? measure(ctx, "AUTO", 15, 500) + 12 : 0), h = 22;
    let bx = Math.round(labelAt[0] - w / 2), by = Math.round(labelAt[1] - h / 2);
    if (v.owner === "PFD_INSET") (bx = labelAt[0]), (by = labelAt[1]);
    if (auto) {
      roundRect(ctx, bx, by - 18, w, h + 18, 5, "rgba(24,28,30,0.9)", "#f0f4f4", 1.5);
      text(ctx, "AUTO", bx + w / 2, by - 1, COL.cyan, 15, "center", 500, "alphabetic");
    } else roundRect(ctx, bx, by, w, h, 5, "rgba(24,28,30,0.9)", "#f0f4f4", 1.5);
    // Overzoom: the range is below what the map data can show accurately (PG p133): a magnifying
    // glass left of the range. [EST: ranges under 0.5 NM on the maps; on the charts, past twice the
    // raster's own scale.]
    const overzoom = v.owner === "MFD_CHARTS" ? chartTiles().overzoom(mc, mc.layers.chart ?? "VFR") : mc.rangeNm < 0.45;
    if (overzoom) drawMagnifier(ctx, bx - 18 < r.x ? bx + w + 12 : bx - 11, by + h / 2);
    const tx = bx + (w - wn - wu - 1) / 2;
    font(ctx, 17, 500);
    ctx.fillStyle = COL.cyan;
    ctx.textAlign = "left";
    ctx.textBaseline = "alphabetic";
    ctx.fillText(num, tx, by + 17);
    font(ctx, 12, 500);
    ctx.fillText(unit, tx + wn + 1, by + 17);
  }

  private drawOrientation(ctx: Ctx, mc: MapCtx) {
    const v = mc.view;
    const r = mc.rect;
    // While the pointer is out its information box takes the label's place (Figures 5-10, 5-16);
    // the north arrow stays.
    if (mc.layers.orientationLabel && !(v.pointer && !mc.pfd)) {
      const t = v.orientation === "NORTH_UP" ? "NORTH UP" : v.orientation === "TRACK_UP" ? "TRK UP" : v.orientation === "HDG_UP" ? "HDG UP" : "DTK UP";
      {
        // Native figure (PG p120), the same on the MFD maps (PG Figure 5-6): a dark grey box x 1-87, y 483-500, no cyan edge; cyan 14 px
        // regular capitals, letter-spaced.
        ctx.save();
        font(ctx, 14, 400);
        (ctx as any).letterSpacing = "1.2px";
        const tw = ctx.measureText(t).width;
        roundRect(ctx, r.x + 1, r.y + 1, tw + 10, 17, 4, "rgba(30,34,36,0.85)", "#5d6468", 1);
        ctx.fillStyle = COL.cyan;
        ctx.textAlign = "left";
        ctx.textBaseline = "alphabetic";
        ctx.fillText(t, r.x + 6, r.y + 15);
        ctx.restore();
      }
    }
    if (mc.layers.northArrow) {
      const x = r.x + 18, y = v.owner === "PFD_INSET" ? r.y + 68 : r.y + 40;
      ctx.save();
      ctx.translate(x, y);
      ctx.rotate(-mc.upTrue * DEG);
      ctx.beginPath();
      ctx.moveTo(0, -14);
      ctx.lineTo(9, 10);
      ctx.lineTo(0, 5);
      ctx.lineTo(-9, 10);
      ctx.closePath();
      ctx.fillStyle = "#e9ecef";
      ctx.fill();
      ctx.strokeStyle = "#000";
      ctx.lineWidth = 1.5;
      ctx.stroke();
      ctx.restore();
      text(ctx, "N", x, y + 1, "#000", 10, "center", 800);
    }
  }

  private windShown(mc: MapCtx): boolean {
    const s = this.sys;
    return s.sensors.gps.gs > 30 && s.sim.get("WindKt") >= 1 && s.sim.get("OnGround") < 0.5;
  }
  private drawWind(ctx: Ctx, mc: MapCtx) {
    const s = this.sys;
    if (!this.windShown(mc) || (mc.view.pointer && mc.view.orientation !== "NORTH_UP")) return;
    const r = mc.rect;
    const kt = Math.round(s.sim.get("WindKt"));
    const from = s.sim.get("WindFromTrue");
    // PG Figure 5-18 (a 3x enlargement): a 70 x 21 px dark grey box with a light grey edge just under
    // the data bar; a white arrow 15 px long with a filled head; the speed in bold digits, "KT" small.
    const w = 70, h = 21;
    const x = r.x + r.w - w - 4 - (mc.view.owner === "MFD_TERRAIN" ? 110 : 0), y = r.y + 1;
    roundRect(ctx, x + 0.75, y + 0.75, w - 1.5, h - 1.5, 4, "#2e332e", "#aeb3b7", 1.5);
    // The arrow points the way the wind blows (drawn head down: a turn by the from-direction).
    const a = (from - mc.upTrue) * DEG;
    ctx.save();
    ctx.translate(x + 11, y + h / 2);
    ctx.rotate(a);
    ctx.beginPath();
    ctx.moveTo(0, -7.5);
    ctx.lineTo(0, 2);
    ctx.strokeStyle = "#fff";
    ctx.lineWidth = 3;
    ctx.stroke();
    ctx.beginPath();
    ctx.moveTo(-4.5, 1);
    ctx.lineTo(4.5, 1);
    ctx.lineTo(0, 7.5);
    ctx.closePath();
    ctx.fillStyle = "#fff";
    ctx.fill();
    ctx.restore();
    text(ctx, "KT", x + w - 6, y + 16.5, "#fff", 12, "right", 600, "alphabetic");
    text(ctx, String(kt), x + w - 6 - measure(ctx, "KT", 12, 600) - 1, y + 16.5, "#fff", 16, "right", 700, "alphabetic");
  }

  // Relative terrain uses the on-ground colours on the ground, unless a terrain alert is on (then the
  // in-air colours, PG p312).
  private relOnGround(): boolean {
    const s = this.sys;
    return s.sim.get("OnGround") > 0.5 && !s.ext.terrainSystem?.alert?.();
  }
  // The relative terrain legend (PG Figure 6-60): "FT" at the top, the thresholds written in white on
  // the boundaries between the colour bands. In the air: red, -100, yellow, -1000, green, -2000,
  // black. On the ground: red, 400, then dark grey with -100, -1000 and -2000.
  private drawTerrainLegend(ctx: Ctx, mc: MapCtx, right: number, bottom: number): number {
    const onGround = this.relOnGround();
    const w = 44, step = 17;
    const labels = onGround ? ["FT", "400", "-100", "-1000", "-2000"] : ["FT", "-100", "-1000", "-2000"];
    const h = labels.length * step + 4;
    const x = right - w, y = bottom - h;
    const ly = (k: number) => y + 10 + k * step; // label centre
    const dark = "#26292b";
    roundRect(ctx, x - 1, y - 1, w + 2, h + 2, 3, dark, "#8a9094", 1);
    ctx.save();
    ctx.beginPath();
    ctx.rect(x, y, w, h);
    ctx.clip();
    const band = (y0: number, y1: number, c: string) => {
      ctx.fillStyle = c;
      ctx.fillRect(x, y0, w, y1 - y0);
    };
    if (onGround) {
      band(y, ly(1), rgb(REL_RED));
    } else {
      band(y, ly(1), rgb(REL_RED));
      band(ly(1), ly(2), rgb(REL_YELLOW));
      band(ly(2), ly(3), rgb(REL_GREEN));
    }
    ctx.restore();
    ctx.save();
    ctx.lineJoin = "round";
    labels.forEach((t, k) => {
      font(ctx, 12, 700);
      ctx.textAlign = "center";
      ctx.textBaseline = "middle";
      ctx.strokeStyle = "#1a1a1a";
      ctx.lineWidth = 3;
      ctx.strokeText(t, x + w / 2, ly(k));
      ctx.fillStyle = "#fff";
      ctx.fillText(t, x + w / 2, ly(k));
    });
    ctx.restore();
    void mc;
    return x;
  }

  // The topo scale (Figure 5-15): a column of elevation bands with their lower bounds (hundreds
  // of feet with a small trailing digit: "6⁰" = 6,000), and the ELEVATION box with the highest and
  // lowest terrain on the map.
  private drawTopoScale(ctx: Ctx, mc: MapCtx, right: number, bottom: number): number {
    const bands: [number, string, string][] = [[27000, "27", "0"], [10500, "10", "5"], [8000, "8", "0"], [6000, "6", "0"], [3000, "3", "0"], [2000, "2", "0"], [500, "500", ""], [-500, "-500", ""], [-2000, "-2", "0"]];
    const bw = 46, bh = 19;
    const x = right - bw, y = bottom - bands.length * bh;
    roundRect(ctx, x - 1, y - 1, bw + 2, bands.length * bh + 2, 3, "#000", "#9aa0a6", 1);
    bands.forEach(([ft, big, small], k) => {
      const yy = y + k * bh;
      const mid = k === 0 ? 15000 : ft < 0 ? ft : ft + 200;
      const [cr, cg, cb] = ft < 0 ? (ft < -1000 ? [0x2c, 0x8a, 0x8c] : [0x23, 0x63, 0x6e]) : topoColor(mid);
      ctx.fillStyle = `rgb(${cr},${cg},${cb})`;
      ctx.fillRect(x, yy, bw, bh - 1);
      font(ctx, 13, 600);
      const wb = ctx.measureText(big).width;
      font(ctx, 9, 600);
      const ws = small ? ctx.measureText(small).width : 0;
      const tx = x + bw - 4 - ws - wb;
      const col = k === 0 ? "#000" : "#fff";
      ctx.save();
      ctx.shadowColor = "#000";
      ctx.shadowBlur = k === 0 ? 0 : 2;
      text(ctx, big, tx, yy + bh / 2 + 1, col, 13, "left", 600);
      if (small) text(ctx, small, tx + wb, yy + 5, col, 9, "left", 600);
      ctx.restore();
    });
    // The ELEVATION box to its left.
    const lo = Math.max(0, this.shownMin), hi = Math.max(lo, this.shownMax);
    const ew = 132, eh = 50, ex = x - ew - 3, ey = bottom - eh;
    roundRect(ctx, ex, ey, ew, eh, 4, "rgba(0,0,0,0.85)", "#9aa0a6", 1);
    text(ctx, "ELEVATION", ex + ew / 2, ey + 10, "#fff", 13, "center", 700);
    text(ctx, "MAX", ex + 5, ey + 26, "#fff", 12, "left", 600);
    text(ctx, String(Math.round(hi)), ex + ew - 24, ey + 26, "#fff", 13, "right", 600);
    text(ctx, "FT", ex + ew - 5, ey + 28, "#fff", 9, "right", 600);
    text(ctx, "MIN", ex + 5, ey + 41, "#fff", 12, "left", 600);
    text(ctx, String(Math.round(lo)), ex + ew - 24, ey + 41, "#fff", 13, "right", 600);
    text(ctx, "FT", ex + ew - 5, ey + 43, "#fff", 9, "right", 600);
    void mc;
    return ex;
  }

  private drawTerrainIcon(ctx: Ctx, right: number, bottom: number, crossed: boolean): number {
    const w = 22, h = 22;
    const x = right - w, y = bottom - h;
    ctx.fillStyle = "#000";
    ctx.fillRect(x, y, w, h);
    ctx.strokeStyle = "#9aa0a6";
    ctx.lineWidth = 1;
    ctx.strokeRect(x + 0.5, y + 0.5, w - 1, h - 1);
    ctx.beginPath();
    ctx.moveTo(x + 3, y + 18);
    ctx.lineTo(x + 9, y + 7);
    ctx.lineTo(x + 12, y + 12);
    ctx.lineTo(x + 15, y + 9);
    ctx.lineTo(x + 19, y + 18);
    ctx.closePath();
    ctx.fillStyle = "#c8b428";
    ctx.fill();
    ctx.beginPath();
    ctx.moveTo(x + 9, y + 7);
    ctx.lineTo(x + 11, y + 11);
    ctx.lineTo(x + 7, y + 11);
    ctx.closePath();
    ctx.fillStyle = "#a02222";
    ctx.fill();
    if (crossed) crossOut(ctx, x, y, w, h);
    return w;
  }

  private drawDetailIcon(ctx: Ctx, x: number, bottom: number, decl: number): number {
    const w = 34, h = 34, y = bottom - h;
    roundRect(ctx, x, y, w, h, 3, "#000", "#9aa0a6", 1);
    text(ctx, "Detail", x + w / 2, y + 8, "#fff", 9, "center", 600);
    // A funnel narrowing with the level.
    const lw = [0, 18, 13, 8][decl];
    ctx.beginPath();
    ctx.moveTo(x + w / 2 - lw / 2, y + 15);
    ctx.lineTo(x + w / 2 + lw / 2, y + 15);
    ctx.lineTo(x + w / 2 + 1.5, y + 25);
    ctx.lineTo(x + w / 2 + 1.5, y + 30);
    ctx.lineTo(x + w / 2 - 1.5, y + 30);
    ctx.lineTo(x + w / 2 - 1.5, y + 25);
    ctx.closePath();
    ctx.fillStyle = "#5fc6cf";
    ctx.fill();
    return h;
  }
}

function rgb(c: [number, number, number]) {
  return `rgb(${c[0]},${c[1]},${c[2]})`;
}
export function crossOut(ctx: Ctx, x: number, y: number, w: number, h: number) {
  ctx.beginPath();
  ctx.moveTo(x + 2, y + 2);
  ctx.lineTo(x + w - 2, y + h - 2);
  ctx.moveTo(x + w - 2, y + 2);
  ctx.lineTo(x + 2, y + h - 2);
  ctx.strokeStyle = "#fff";
  ctx.lineWidth = 2;
  ctx.stroke();
}
// The overzoom magnifier: a white lens with its handle down and left, outlined in black.
function drawMagnifier(ctx: Ctx, x: number, y: number) {
  ctx.save();
  ctx.lineCap = "round";
  for (const [w, c] of [[4, "#000"], [2, "#fff"]] as [number, string][]) {
    ctx.lineWidth = w;
    ctx.strokeStyle = c;
    ctx.beginPath();
    ctx.arc(x + 1.5, y - 1.5, 5, 0, Math.PI * 2);
    ctx.moveTo(x - 2, y + 2);
    ctx.lineTo(x - 7, y + 7);
    ctx.stroke();
  }
  ctx.restore();
}
// Runway extensions (Map Settings > Aviation > Runway Extension): a dashed white line out from each
// end of every runway of the flight plan's airports along the runway's centreline. [EST 5 NM long]
function drawRunwayExtensions(ctx: Ctx, mc: MapCtx, idents: Set<string>, regionRunways: Parameters<typeof runwaysOf>[1]) {
  const s = mc.sys;
  ctx.save();
  ctx.setLineDash([6, 5]);
  for (const id of idents) {
    const a = s.db.findOne(id, mc.view.center) as any;
    if (!a || !a.runways || !a.freqs) continue;
    for (const r of runwaysOf(a, regionRunways)) {
      const [p, q] = r.ends;
      const [x0, y0] = mc.toScreen(p[0], p[1]);
      const [x1, y1] = mc.toScreen(q[0], q[1]);
      const len = Math.hypot(x1 - x0, y1 - y0);
      if (len < 1) continue;
      const ux = (x1 - x0) / len, uy = (y1 - y0) / len;
      const ext = 5 * mc.ppn;
      for (const [sx, sy, dx, dy] of [[x0, y0, -ux, -uy], [x1, y1, ux, uy]]) {
        ctx.beginPath();
        ctx.moveTo(sx, sy);
        ctx.lineTo(sx + dx * ext, sy + dy * ext);
        ctx.lineWidth = 3;
        ctx.strokeStyle = "rgba(0,0,0,0.6)";
        ctx.stroke();
        ctx.lineWidth = 1.5;
        ctx.strokeStyle = "#fff";
        ctx.stroke();
      }
    }
  }
  ctx.restore();
}
function stepsDown(range: number, n: number): number {
  const k = MAP_RANGES_NM.findIndex((x) => x >= range - 1e-6);
  return MAP_RANGES_NM[Math.max(0, (k < 0 ? MAP_RANGES_NM.length - 1 : k) - n)];
}
function safe(f: () => void) {
  try {
    f();
  } catch (e) {
    console.error(e);
  }
}

let the: Renderer | null = null;
export function getRenderer(sys: Sys): Renderer {
  if (!the || the.sys !== sys) the = new Renderer(sys);
  return the;
}
// Hazard modules add their painters here (sys.ext.mapPainters).
export function addPainter(sys: Sys, p: MapPainter) {
  (sys.ext.mapPainters ??= []).push(p);
}
