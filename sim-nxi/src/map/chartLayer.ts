// The IFR/VFR chart rasters (the FAA's Seattle Sectional, the Seattle and Portland TACs, IFR Enroute Low
// L-1 and L-13, IFR Enroute High H-1), cut by tools/faacharts.py into latitude/longitude tiles under
// faacharts/. This draws them under a map the way the terrain basemap is drawn: each tile's corners
// through the map's projection, an affine image draw (exact, the projection being linear in lat/lon).
import type { MapCtx } from "./types";
import { DEG } from "../nav/geo";

export type ChartKind = "VFR" | "IFR_LOW" | "IFR_HIGH";

interface Level {
  ppn: number;
  dir: string;
  tiles: string[];
  have?: Set<string>;
}
interface Layer {
  name: string;
  levels: Level[];
  effective: string;
  expires: string;
}
interface Index {
  region: { south: number; north: number; west: number; east: number };
  lonScale: number;
  tile: number;
  cycle: string;
  layers: Record<string, Layer>;
}

interface Img {
  img: HTMLImageElement;
  ok: boolean;
  used: number;
}

// Below this range the VFR chart is the Terminal Area Chart where one covers (PG p152).
export const TAC_BELOW_NM = 10;

export class ChartTiles {
  index: Index | null = null;
  failed = false;
  private imgs = new Map<string, Img>();
  private frame = 0;
  private loading = 0;

  constructor(private base = "faacharts/") {
    void this.load();
  }
  private async load() {
    try {
      const r = await fetch(this.base + "index.json");
      if (!r.ok) throw new Error(String(r.status));
      const ix = (await r.json()) as Index | null;
      if (!ix) {
        this.failed = true;
        return;
      }
      for (const L of Object.values(ix.layers)) for (const lv of L.levels) lv.have = new Set(lv.tiles);
      this.index = ix;
    } catch {
      this.failed = true;
    }
  }
  get ready() {
    return !!this.index;
  }
  // The layers a chart kind draws, bottom first, at a range.
  layersFor(kind: ChartKind, rangeNm: number): string[] {
    if (kind === "IFR_LOW") return ["lo"];
    if (kind === "IFR_HIGH") return ["hi"];
    return rangeNm < TAC_BELOW_NM - 1e-6 ? ["sec", "tac"] : ["sec"];
  }
  // Which layer shows at a point (the top one that covers it), for the circle of uncertainty.
  layerAt(kind: ChartKind, rangeNm: number, lat: number, lon: number): string | null {
    const ix = this.index;
    if (!ix) return null;
    const ls = this.layersFor(kind, rangeNm).slice().reverse();
    for (const id of ls) {
      const L = ix.layers[id];
      if (!L) continue;
      const lv = L.levels[L.levels.length - 1];
      const { r, c } = this.cell(lv.ppn, lat, lon);
      if (lv.have!.has(`${r}_${c}`)) return id;
    }
    return null;
  }
  private cell(ppn: number, lat: number, lon: number) {
    const ix = this.index!;
    const dlat = 1 / (60 * ppn), dlon = dlat / ix.lonScale;
    return { r: Math.floor((ix.region.north - lat) / dlat / ix.tile), c: Math.floor((lon - ix.region.west) / dlon / ix.tile) };
  }
  private get(layer: string, lv: Level, key: string, want: boolean): Img | null {
    const url = `${this.base}${layer}/${lv.dir}/${key}.webp`;
    let e = this.imgs.get(url);
    if (!e && want && this.loading < 24) {
      const img = new Image();
      e = { img, ok: false, used: this.frame };
      const ent = e;
      this.loading++;
      img.onload = () => {
        ent.ok = true;
        this.loading--;
      };
      img.onerror = () => {
        this.loading--;
      };
      img.src = url;
      this.imgs.set(url, e);
    }
    if (e) e.used = this.frame;
    return e && e.ok ? e : null;
  }
  private trim() {
    if (this.imgs.size < 220) return;
    const old = [...this.imgs.entries()].sort((a, b) => a[1].used - b[1].used);
    for (const [k, v] of old.slice(0, this.imgs.size - 180)) if (v.ok || this.frame - v.used > 600) this.imgs.delete(k);
  }

  // The screen asks for more detail than the chart raster has (over twice its finest scale): the map
  // shows the magnifier (overzoom) icon by its range.
  overzoom(mc: MapCtx, kind: ChartKind): boolean {
    const ix = this.index;
    if (!ix) return false;
    const finest = Math.max(...this.layersFor(kind, mc.rangeNm).map((id) => ix.layers[id]?.levels[0]?.ppn ?? 0));
    return finest > 0 && mc.ppn > finest * 2;
  }

  // Draws the chart; returns false when there is no chart data at all.
  draw(ctx: CanvasRenderingContext2D, mc: MapCtx, kind: ChartKind, night: boolean): boolean {
    const ix = this.index;
    if (!ix) return false;
    this.frame++;
    this.trim();
    ctx.save();
    // Night: the IFR charts inverted to light lines on black; the VFR charts dimmed. [EST]
    if (night) ctx.filter = kind === "VFR" ? "brightness(0.55) saturate(0.85)" : "invert(1) hue-rotate(180deg) brightness(0.9)";
    for (const id of this.layersFor(kind, mc.rangeNm)) {
      const L = ix.layers[id];
      if (!L) continue;
      // The finest level not much finer than the screen; while its tiles load, the next coarser shows.
      let k = L.levels.length - 1;
      for (let i = L.levels.length - 1; i >= 0; i--) if (L.levels[i].ppn >= mc.ppn * 0.75) {
        k = i;
        break;
      }
      if (L.levels[0].ppn < mc.ppn * 0.75) k = 0;
      const ks = k + 1 < L.levels.length ? [k + 1, k] : [k];
      for (const li of ks) this.drawLevel(ctx, mc, id, L.levels[li], true);
    }
    ctx.restore();
    return true;
  }

  private drawLevel(ctx: CanvasRenderingContext2D, mc: MapCtx, layer: string, lv: Level, want: boolean) {
    const ix = this.index!;
    const T = ix.tile;
    const dlat = 1 / (60 * lv.ppn), dlon = dlat / ix.lonScale;
    const tLat = T * dlat, tLon = T * dlon;
    const c = mc.view.center;
    const rLat = mc.radiusNm / 60, rLon = mc.radiusNm / (60 * Math.cos(c.lat * DEG));
    const r0 = Math.max(0, Math.floor((ix.region.north - (c.lat + rLat)) / tLat));
    const r1 = Math.floor((ix.region.north - (c.lat - rLat)) / tLat);
    const c0 = Math.max(0, Math.floor((c.lon - rLon - ix.region.west) / tLon));
    const c1 = Math.floor((c.lon + rLon - ix.region.west) / tLon);
    const R = mc.rect;
    const base = ctx.getTransform();
    ctx.imageSmoothingEnabled = true;
    ctx.imageSmoothingQuality = "high";
    for (let r = r0; r <= r1; r++) {
      for (let cc = c0; cc <= c1; cc++) {
        const key = `${r}_${cc}`;
        if (!lv.have!.has(key)) continue;
        const north = ix.region.north - r * tLat, west = ix.region.west + cc * tLon;
        const p0 = mc.toScreen(north, west), p1 = mc.toScreen(north, west + tLon), p2 = mc.toScreen(north - tLat, west), p3 = mc.toScreen(north - tLat, west + tLon);
        const xs = [p0[0], p1[0], p2[0], p3[0]], ys = [p0[1], p1[1], p2[1], p3[1]];
        if (Math.max(...xs) < R.x || Math.min(...xs) > R.x + R.w || Math.max(...ys) < R.y || Math.min(...ys) > R.y + R.h) continue;
        const im = this.get(layer, lv, key, want);
        if (!im) continue;
        const a = (p1[0] - p0[0]) / T, b = (p1[1] - p0[1]) / T, cx = (p2[0] - p0[0]) / T, d = (p2[1] - p0[1]) / T;
        ctx.setTransform(base.multiply(new DOMMatrix([a, b, cx, d, p0[0], p0[1]])));
        // A hair of overlap hides the seams.
        ctx.drawImage(im.img, 0, 0, T, T, -0.25, -0.25, T + 0.5, T + 0.5);
        ctx.setTransform(base);
      }
    }
  }
}

let the: ChartTiles | null = null;
export function chartTiles(): ChartTiles {
  return (the ??= new ChartTiles());
}
