// The basemap: the terrain region (sim.grid) cut into tiles of latitude and longitude, each kept as
// its heights and drawn as an image: topographic shading, relative terrain (red, yellow, green
// against the aircraft's GPS altitude), or black with only the water. Tiles are made a few per frame
// and kept (least recently used out), so panning and zooming stay smooth.
import type { SimCore } from "../sim/core";

export type Basemap = "OFF" | "TOPO" | "REL";

const N = 128; // samples per tile side
const FT_PER_M = 1 / 0.3048;

// The region's coverage (measured from the data: every level stops at this box). Outside it there are
// no heights and the map stays black; west of it, south of Vancouver Island, is the open Pacific.
const COVER = { south: 44.98, north: 50.01, west: -125.4, east: -117.97 };
const PACIFIC_NORTH = 48.3;

export interface Tile {
  key: string;
  z: number;
  north: number;
  west: number;
  dLat: number;
  dLon: number;
  heights: Float32Array; // feet (the surface under water too), NaN outside the data; (N+2) x (N+2) with a one-sample border
  water: Uint8Array; // N x N, water coverage 0-255
  shade: Float32Array; // N x N hill shading factor
  minFt: number;
  maxFt: number;
  canvas: HTMLCanvasElement | null;
  ctx: CanvasRenderingContext2D | null;
  painted: string; // what the canvas holds: mode + reference altitude band
  used: number;
}

// Topographic colours by elevation (ft): a sectional-like ramp, green lowlands to brown peaks with
// snow on the highest. [EST] from the guide's figures.
const TOPO: [number, number, number, number][] = [
  [0, 0x4a, 0x66, 0x30],
  [500, 0x6a, 0x75, 0x34],
  [1000, 0x86, 0x86, 0x3b],
  [2000, 0xa6, 0x90, 0x43],
  [3000, 0xb6, 0x88, 0x46],
  [4500, 0xbd, 0x78, 0x40],
  [6000, 0xb8, 0x66, 0x36],
  [8000, 0x9e, 0x4f, 0x2f],
  [10000, 0x88, 0x55, 0x45],
  [11500, 0x9a, 0x94, 0x92],
  [14000, 0xd8, 0xd6, 0xd4],
  [15000, 0xe6, 0xe4, 0xe2],
];
const TOPO_LUT = new Uint8Array(16000 / 25 * 3 + 3);
(() => {
  for (let i = 0; i * 25 <= 16000; i++) {
    const ft = i * 25;
    let k = 0;
    while (k < TOPO.length - 2 && TOPO[k + 1][0] <= ft) k++;
    const a = TOPO[k], b = TOPO[k + 1];
    const t = Math.max(0, Math.min(1, (ft - a[0]) / (b[0] - a[0])));
    TOPO_LUT[i * 3] = a[1] + (b[1] - a[1]) * t;
    TOPO_LUT[i * 3 + 1] = a[2] + (b[2] - a[2]) * t;
    TOPO_LUT[i * 3 + 2] = a[3] + (b[3] - a[3]) * t;
  }
})();
export function topoColor(ft: number): [number, number, number] {
  const i = Math.max(0, Math.min(640, Math.round(ft / 25))) * 3;
  return [TOPO_LUT[i], TOPO_LUT[i + 1], TOPO_LUT[i + 2]];
}
export const WATER: [number, number, number] = [0x1f, 0x3c, 0xa8];
// Relative terrain colours (PG Figure 6-61) [EST hex].
export const REL_RED: [number, number, number] = [0xa0, 0x22, 0x22];
export const REL_YELLOW: [number, number, number] = [0xc8, 0xb4, 0x28];
export const REL_GREEN: [number, number, number] = [0x3c, 0x9c, 0x3c];

export class TerrainTiles {
  private tiles = new Map<string, Tile>();
  private madeThisFrame = 0;
  frame = 0;
  constructor(private sim: SimCore) {}

  // Tile size (degrees of latitude) for a scale: about two screen pixels per sample.
  static zoomFor(ppn: number): number {
    const want = (2 * N) / (60 * ppn);
    let z = Math.ceil(Math.log2(want));
    z = Math.max(-9, Math.min(5, z));
    return z;
  }
  static lonFactor = 1.5; // a tile spans 1.5x its latitude extent in longitude: square near 47 N

  beginFrame() {
    this.frame++;
    this.madeThisFrame = 0;
    if (this.tiles.size > 260) {
      const list = [...this.tiles.values()].sort((a, b) => a.used - b.used);
      for (const t of list.slice(0, list.length - 200)) this.tiles.delete(t.key);
    }
  }

  // The tile at (z, i, j), made now if the frame's budget allows, else null.
  get(z: number, i: number, j: number, make: boolean): Tile | null {
    const key = `${z}/${i}/${j}`;
    let t = this.tiles.get(key);
    if (t) {
      t.used = this.frame;
      return t;
    }
    if (!make || this.madeThisFrame >= 6 || !this.sim.hasTerrain) return null;
    this.madeThisFrame++;
    t = this.make(z, i, j, key);
    this.tiles.set(key, t);
    return t;
  }

  // The grid's water fractions (SimCore's gridWater), read right after a grid() call; null with an
  // older core (then water is the grid's own all-four-samples flag).
  private waterOf(n: number): Float32Array | null {
    const x = (this.sim as any).x;
    if (!x?.gridWater) return null;
    return new Float32Array(x.memory.buffer, x.gridWater(), n);
  }

  private make(z: number, i: number, j: number, key: string): Tile {
    const dLat = Math.pow(2, z), dLon = dLat * TerrainTiles.lonFactor;
    const north = (i + 1) * dLat, west = j * dLon;
    const step = dLat / N, stepLon = dLon / N;
    // The terrain store's cell at this sampling (its level k samples every 3 * 2^k arc-seconds; the
    // core reads the coarsest level with a sample per cell), in tile samples. Close in, one cell
    // spans many samples: the shading then differences across a cell, not a sample, so the cells'
    // flat facets do not show, and the shoreline is the smooth 0.5 contour of the water fraction.
    let k = 0;
    while (k + 1 < 8 && (step * 1200) / Math.pow(2, k + 1) >= 1) k++;
    const cellSamples = Math.pow(2, k) / 1200 / step;
    const sk = Math.max(1, Math.min(40, Math.round(cellSamples * 0.75)));
    const B = sk; // border samples
    const M = N + 2 * B;
    const g = this.sim.grid(north + B * step, west - B * stepLon, step, stepLon, M, M);
    const raw = Float32Array.from(g);
    const wfr = this.waterOf(M * M);
    const wcopy = wfr ? Float32Array.from(wfr) : null;
    const heights = new Float32Array(M * M);
    const water = new Uint8Array(N * N); // 0..255: water coverage of the sample (anti-aliased)
    let minFt = Infinity, maxFt = -Infinity;
    for (let y = 0; y < M; y++)
      for (let x = 0; x < M; x++) {
        const v = raw[y * M + x];
        const lat = north + B * step - y * step, lon = west - B * stepLon + x * stepLon;
        const pacific = lon < COVER.west && lat <= PACIFIC_NORTH && lat > 30;
        const outside = !pacific && (lat < COVER.south || lat > COVER.north || lon > COVER.east || lon < COVER.west);
        const flagged = v <= -1000;
        const metres = flagged ? -1000 - v : v;
        const ft = outside ? NaN : pacific ? 0 : Math.max(0, metres * FT_PER_M);
        heights[y * M + x] = ft;
        if (x >= B && y >= B && x < N + B && y < N + B) {
          let cover: number;
          if (outside) cover = 0;
          else if (pacific) cover = 1;
          else if (wcopy) {
            // Coverage: a ramp about one sample wide across the fraction's 0.5 contour (the
            // fraction's own slope says how far the sample is from it).
            const wf = wcopy[y * M + x];
            const gx = (wcopy[y * M + x + 1] - wcopy[y * M + x - 1]) / 2, gy = (wcopy[(y + 1) * M + x] - wcopy[(y - 1) * M + x]) / 2;
            const slope = Math.hypot(gx, gy);
            cover = slope < 1e-4 ? (wf >= 0.5 ? 1 : 0) : Math.max(0, Math.min(1, 0.5 + (wf - 0.5) / Math.max(slope, 0.05)));
          } else cover = flagged ? 1 : 0;
          water[(y - B) * N + (x - B)] = Math.round(cover * 255);
          if (cover < 0.5 && !Number.isNaN(ft)) {
            if (ft < minFt) minFt = ft;
            if (ft > maxFt) maxFt = ft;
          }
        }
      }
    // Hill shading, light from the north-west, differenced over `sk` samples each side.
    const shade = new Float32Array(N * N);
    const cell = step * 60 * 6076; // ft per sample north-south
    const cellX = stepLon * 60 * 6076 * Math.cos(((north - dLat / 2) * Math.PI) / 180);
    const h = (x: number, y: number) => {
      const v = heights[y * M + x];
      return v > 0 ? v : 0;
    };
    for (let y = 0; y < N; y++)
      for (let x = 0; x < N; x++) {
        const X = x + B, Y = y + B;
        const dzdx = (h(X + sk, Y) - h(X - sk, Y)) / (2 * sk * cellX);
        const dzdy = (h(X, Y - sk) - h(X, Y + sk)) / (2 * sk * cell); // north positive
        // Light from the NW, 45 deg up: normal . light.
        const nx = -dzdx, ny = -dzdy, nz = 1;
        const len = Math.hypot(nx, ny, nz);
        const lx = -0.5, ly = 0.5, lz = 0.7071;
        const dot = (nx * lx + ny * ly + nz * lz) / len;
        shade[y * N + x] = dot / lz; // 1 on flat ground
      }
    // Keep only the tile's own samples (with the one-sample border paint() expects).
    const own = new Float32Array((N + 2) * (N + 2));
    for (let y = 0; y < N + 2; y++) for (let x = 0; x < N + 2; x++) own[y * (N + 2) + x] = heights[(y + B - 1) * M + (x + B - 1)];
    return { key, z, north, west, dLat, dLon, heights: own, water, shade, minFt, maxFt, canvas: null, ctx: null, painted: "", used: this.frame };
  }

  // Paints the tile's image for a mode (and, for relative terrain, the aircraft's altitude, in 50 ft
  // steps) if it does not hold it already. Water is blended over the land by its coverage, unless
  // `water` is false (the terrain page: relative terrain only).
  paint(t: Tile, mode: Basemap, refFt: number, onGround: boolean, water = true): HTMLCanvasElement {
    const band = mode === "REL" ? `${Math.round(refFt / 25)}${onGround ? "g" : ""}` : "";
    const want = mode + band + (water ? "" : "nw");
    if (t.canvas && t.painted === want) return t.canvas;
    if (!t.canvas) {
      t.canvas = document.createElement("canvas");
      t.canvas.width = N;
      t.canvas.height = N;
      t.ctx = t.canvas.getContext("2d")!;
    }
    const img = t.ctx!.createImageData(N, N);
    const d = img.data;
    const M = N + 2;
    for (let y = 0; y < N; y++)
      for (let x = 0; x < N; x++) {
        const o = (y * N + x) * 4;
        const ft = t.heights[(y + 1) * M + (x + 1)];
        const wc = water ? t.water[y * N + x] / 255 : 0;
        let r = 0, g = 0, b = 0, a = 255;
        if (Number.isNaN(ft)) {
          a = 0;
        } else if (wc < 1) {
          if (mode === "TOPO") {
            const c = topoColor(ft);
            const s = 0.55 + 0.45 * Math.max(0.2, Math.min(1.6, t.shade[y * N + x]));
            r = Math.min(255, c[0] * s);
            g = Math.min(255, c[1] * s);
            b = Math.min(255, c[2] * s);
          } else if (mode === "REL") {
            const rel = ft - refFt; // + above the aircraft
            let c: [number, number, number] | null;
            if (onGround) c = rel >= 400 ? REL_RED : null;
            else c = rel > -100 ? REL_RED : rel > -1000 ? REL_YELLOW : rel > -2000 ? REL_GREEN : null;
            if (c) {
              const s = 0.82 + 0.18 * Math.max(0.3, Math.min(1.5, t.shade[y * N + x]));
              r = c[0] * s;
              g = c[1] * s;
              b = c[2] * s;
            }
          } else {
            a = 0; // OFF: land is the black background
          }
        }
        if (wc > 0 && !Number.isNaN(ft)) {
          if (a === 0) {
            // Water over the black background: its own alpha.
            r = WATER[0];
            g = WATER[1];
            b = WATER[2];
            a = Math.round(wc * 255);
          } else {
            r = r + (WATER[0] - r) * wc;
            g = g + (WATER[1] - g) * wc;
            b = b + (WATER[2] - b) * wc;
          }
        }
        d[o] = r;
        d[o + 1] = g;
        d[o + 2] = b;
        d[o + 3] = a;
      }
    t.ctx!.putImageData(img, 0, 0);
    t.painted = want;
    return t.canvas;
  }

  // The best tile already made covering (z, i, j): itself, or a coarser one (for drawing while the
  // fine one is being made).
  fallback(z: number, i: number, j: number): { t: Tile; sub: [number, number, number, number] } | null {
    for (let up = 1; up <= 4; up++) {
      const zz = z + up;
      const f = Math.pow(2, up);
      const ii = Math.floor(i / f), jj = Math.floor(j / f);
      const t = this.tiles.get(`${zz}/${ii}/${jj}`);
      if (t) {
        t.used = this.frame;
        // The part of the parent image that is this tile: in samples.
        const sx = ((j - jj * f) / f) * N, sy = ((ii * f + f - 1 - i) / f) * N;
        return { t, sub: [sx, sy, N / f, N / f] };
      }
    }
    return null;
  }

  static N = N;
}
