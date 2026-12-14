// The weather itself: one coherent December situation over the Pacific Northwest, from which every
// SiriusXM product is cut. A Pacific low off northern BC with its occluded, warm and cold fronts; a
// warm-sector rain band (an atmospheric river) ahead of the cold front over Puget Sound; a narrow
// cold-frontal rain band with embedded cores; post-frontal showers over the ocean and the coast.
// Everything moves east-northeast at about 20 kt. It is a pure function of time (UTC seconds) and a
// seed, positioned relative to the session's start so the front reaches Seattle about two hours in.
//
// Coordinates: kilometres east/north of 47.5N 122.3W on a flat projection (good enough for weather).
import type { Sys } from "../sys/contracts";

export const D2R = Math.PI / 180;
export const O_LAT = 47.5, O_LON = -122.3;
export const KX = 111.32 * Math.cos(O_LAT * D2R); // km per degree of longitude
export const KY = 111.2;
export const toKm = (lat: number, lon: number): [number, number] => [(lon - O_LON) * KX, (lat - O_LAT) * KY];
export const fromKm = (x: number, y: number) => ({ lat: O_LAT + y / KY, lon: O_LON + x / KX });
export const clamp = (v: number, a: number, b: number) => (v < a ? a : v > b ? b : v);
export const smooth = (a: number, b: number, x: number) => {
  const t = clamp((x - a) / (b - a), 0, 1);
  return t * t * (3 - 2 * t);
};

// The weather's grid: 2 km blocks, as the XM NEXRAD product.
export const DOM = { N: 54, S: 41, W: -130, E: -112, dLat: 0.018, dLon: 0.0266 };
export const ROWS = Math.round((DOM.N - DOM.S) / DOM.dLat);
export const COLS = Math.round((DOM.E - DOM.W) / DOM.dLon);

// ---- Noise ----------------------------------------------------------------------------------------
export function hash(a: number, b: number, c: number, seed: number): number {
  let h = seed ^ Math.imul(a | 0, 0x27d4eb2d) ^ Math.imul(b | 0, 0x165667b1) ^ Math.imul(c | 0, 0x2545f491);
  h = Math.imul(h ^ (h >>> 15), 0x85ebca6b);
  h = Math.imul(h ^ (h >>> 13), 0xc2b2ae35);
  h ^= h >>> 16;
  return (h >>> 0) / 4294967296;
}
export function hashStr(s: string): number {
  let h = 2166136261;
  for (let i = 0; i < s.length; i++) h = Math.imul(h ^ s.charCodeAt(i), 16777619);
  return h >>> 0;
}
export function rng(seed: number) {
  let a = seed >>> 0;
  return () => {
    a = (a + 0x6d2b79f5) | 0;
    let t = Math.imul(a ^ (a >>> 15), 1 | a);
    t = (t + Math.imul(t ^ (t >>> 7), 61 | t)) ^ t;
    return ((t ^ (t >>> 14)) >>> 0) / 4294967296;
  };
}
const fade = (t: number) => t * t * (3 - 2 * t);
export function vnoise2(x: number, y: number, seed: number): number {
  const xi = Math.floor(x), yi = Math.floor(y);
  const fx = fade(x - xi), fy = fade(y - yi);
  const a = hash(xi, yi, 0, seed), b = hash(xi + 1, yi, 0, seed), c = hash(xi, yi + 1, 0, seed), d = hash(xi + 1, yi + 1, 0, seed);
  return (a + (b - a) * fx) * (1 - fy) + (c + (d - c) * fx) * fy;
}
export function vnoise3(x: number, y: number, z: number, seed: number): number {
  const xi = Math.floor(x), yi = Math.floor(y), zi = Math.floor(z);
  const fx = fade(x - xi), fy = fade(y - yi), fz = fade(z - zi);
  const l = (k: number) => {
    const a = hash(xi, yi, k, seed), b = hash(xi + 1, yi, k, seed), c = hash(xi, yi + 1, k, seed), d = hash(xi + 1, yi + 1, k, seed);
    return (a + (b - a) * fx) * (1 - fy) + (c + (d - c) * fx) * fy;
  };
  const p = l(zi), q = l(zi + 1);
  return p + (q - p) * fz;
}
export function fbm3(x: number, y: number, z: number, seed: number): number {
  return 0.62 * vnoise3(x, y, z, seed) + 0.38 * vnoise3(x * 2.13 + 5.1, y * 2.13 - 3.7, z * 1.6, seed + 101);
}

// ---- The season ----------------------------------------------------------------------------------
// Puget Sound lowland normals (Seattle-Tacoma, 1991-2020), mean daily temperature and half the
// daily range, °C, by month.
const NORMAL_MEAN = [5.6, 6.2, 8.1, 10.4, 13.8, 16.4, 19.4, 19.6, 16.8, 11.9, 7.8, 5.2];
const NORMAL_HALF = [2.6, 3.2, 3.9, 4.6, 5.2, 5.4, 6.2, 6.0, 5.6, 4.2, 2.8, 2.6];
// The sea-level temperature of the day at the session's hour, °C: the normals for the date, the
// daily swing (halved: the situation is overcast, a warm sector ahead of a Pacific front) peaking
// about 15:00 local solar time, and the warm sector's mildness. [EST: +1.5 °C for the warm sector]
export function seasonalSeaLevelC(utc: Date, lon = O_LON): number {
  const y0 = Date.UTC(utc.getUTCFullYear(), 0, 1);
  const m = ((utc.getTime() - y0) / 86400000 / 365.25) * 12 - 0.5; // months from mid-January
  const i = Math.floor(m), f = m - i;
  const at = (a: number[]) => a[(i + 12) % 12] + (a[(i + 13) % 12] - a[(i + 12) % 12]) * f;
  const solarH = (utc.getUTCHours() + utc.getUTCMinutes() / 60 + lon / 15 + 24) % 24;
  return at(NORMAL_MEAN) + 0.5 * at(NORMAL_HALF) * Math.cos(((solarH - 15) / 24) * 2 * Math.PI) + 1.5;
}
// The sim's ISA deviation for that day, whole degrees (the instructor's slider steps): the sim's
// atmosphere, the OAT and density altitude, the METARs, the winds-aloft temperatures and the
// freezing level all follow it.
export function seasonalIsaDev(utc: Date, lon = O_LON): number {
  return Math.round(seasonalSeaLevelC(utc, lon) - 15);
}

// ---- Fronts (moving frame, km, at the session's start) ---------------------------------------------
type P = [number, number];
export const COLD: P[] = [[-316, 334], [-150, 150], [-86, 0], [-110, -250], [-200, -611], [-330, -900], [-470, -1200]];
export const WARM: P[] = [[-316, 334], [-150, 345], [0, 320], [150, 270], [320, 230], [520, 200]];
export const OCCL: P[] = [[-654, 589], [-560, 545], [-450, 470], [-380, 400], [-316, 334]];
export const TROUGH: P[] = [[-520, 300], [-420, 90], [-390, -150], [-430, -420], [-520, -700]];
export const LOW: P = [-654, 589];
export const HIGH: P = [330, -460];
export const HIGH2: P = [-900, -800];
// The system's motion: toward 075° at 20 kt.
export const VX = (37 * Math.sin(75 * D2R)) / 3600; // km/s
export const VY = (37 * Math.cos(75 * D2R)) / 3600;
// The steering flow for showers: toward 055° at about 30 kt.
const STEER_DIR = 55, STEER_KMH = 56;

interface PolyHit {
  d: number; // signed: + on the left of travel (-dy, dx) normal
  s: number; // along, km
}
function polyLen(p: P[]) {
  let l = 0;
  for (let i = 1; i < p.length; i++) l += Math.hypot(p[i][0] - p[i - 1][0], p[i][1] - p[i - 1][1]);
  return l;
}
export const COLD_LEN = polyLen(COLD);
export function polyDist(x: number, y: number, p: P[]): PolyHit {
  let best = Infinity, sign = 1, along = 0, acc = 0;
  for (let i = 1; i < p.length; i++) {
    const ax = p[i - 1][0], ay = p[i - 1][1], bx = p[i][0], by = p[i][1];
    const dx = bx - ax, dy = by - ay, L2 = dx * dx + dy * dy, L = Math.sqrt(L2);
    let u = ((x - ax) * dx + (y - ay) * dy) / L2;
    const uc = u < 0 ? 0 : u > 1 ? 1 : u;
    const px = ax + dx * uc, py = ay + dy * uc;
    const dd = Math.hypot(x - px, y - py);
    if (dd < best) {
      best = dd;
      const cr = (-dy * (x - ax) + dx * (y - ay)) / L;
      sign = cr >= 0 ? 1 : -1;
      along = acc + uc * L;
      // Beyond the ends: use the perpendicular sense of the end segment.
      if ((i === 1 && u < 0) || (i === p.length - 1 && u > 1)) sign = cr >= 0 ? 1 : -1;
    }
    acc += L;
  }
  return { d: best * sign, s: along };
}
export function polyPoint(p: P[], s: number): [number, number, number, number] {
  let acc = 0;
  for (let i = 1; i < p.length; i++) {
    const ax = p[i - 1][0], ay = p[i - 1][1], bx = p[i][0], by = p[i][1];
    const L = Math.hypot(bx - ax, by - ay);
    if (acc + L >= s || i === p.length - 1) {
      const u = clamp((s - acc) / L, 0, 1);
      return [ax + (bx - ax) * u, ay + (by - ay) * u, -(by - ay) / L, (bx - ax) / L];
    }
    acc += L;
  }
  return [p[0][0], p[0][1], 1, 0];
}

// ---- Cells ---------------------------------------------------------------------------------------
export interface Cell {
  id: number;
  tb: number; // born, UTC s
  life: number; // s
  peak: number; // dBZ
  r: number; // km, core radius
  x0: number;
  y0: number;
  vx: number; // km/s
  vy: number;
  ncfr: boolean; // embedded in the cold-frontal rain band
}
export function cellPos(c: Cell, t: number): [number, number] {
  return [c.x0 + c.vx * (t - c.tb), c.y0 + c.vy * (t - c.tb)];
}
export function cellI(c: Cell, t: number): number {
  const a = (t - c.tb) / c.life;
  if (a < 0 || a > 1) return 0;
  return c.peak - (1 - Math.pow(Math.sin(Math.PI * a), 0.6)) * 24;
}
// The NEXRAD mosaic's block texture over the stratiform field, dBZ, at a block centre (km, in the
// frame moving with the system).
export function blockTexture(mx: number, my: number): number {
  return (vnoise2(mx / 3.1, my / 3.1, 77) - 0.5) * 9 + (vnoise2(mx / 1.1, my / 1.1, 78) - 0.5) * 4;
}
// A cell's reflectivity over one mosaic block (row r, column q), the block centre dx, dy km from the
// cell's core; I is cellI(c, t).
export function cellBlockDbz(c: Cell, I: number, dx: number, dy: number, r: number, q: number, t: number): number {
  return I - 28 * ((dx * dx + dy * dy) / (c.r * c.r)) + (hash(r, q, Math.floor(t / 300), c.id) - 0.5) * 7;
}
export function cellTop(c: Cell, t: number): number {
  return Math.round((10000 + Math.max(0, cellI(c, t) - 25) * 650 + (c.id % 7) * 300) / 500) * 500; // winter PNW: tops 15-30k
}

export interface FrontState {
  dcf: number; // km ahead (east) of the cold front, negative behind
  dwf: number; // km north of the warm front (cold side), negative south
  scf: number; // along the cold front
  xm: number; // moving-frame position
  ym: number;
  tau: number; // hours since the session's start
}

// ---- The model ----------------------------------------------------------------------------------
export class WxModel {
  seed = 1207;
  private spawnCache = new Map<number, Cell[]>();
  private cellsCache = new Map<number, Cell[]>();
  elev: Float32Array | null = null; // coarse ground elevation, ft (0.05°), for precipitation type
  elevDims = { rows: 0, cols: 0, step: 0.05 };

  constructor(public sys: Sys, public epoch: number) {}
  // A new session time (a scenario set the clock): the weather starts again from there.
  setEpoch(e: number) {
    this.epoch = e;
    this.spawnCache.clear();
    this.cellsCache.clear();
  }

  // The sim's own weather, which the reports near the aircraft must agree with.
  isaDev() {
    return this.sys.sim.control("WIsaDev") || 0;
  }
  simWind() {
    return { from: this.sys.sim.control("WWindFrom") || 0, kt: this.sys.sim.control("WWindKt") || 0, gust: this.sys.sim.control("WGusts") || 0 };
  }
  slpHpa() {
    return this.sys.sim.control("WSeaLevelHpa") || 1013.25;
  }

  loadElevation() {
    const sim = this.sys.sim;
    if (!sim.hasTerrain || this.elev) return;
    const step = this.elevDims.step;
    const rows = Math.round((DOM.N - DOM.S) / step) + 1, cols = Math.round((DOM.E - DOM.W) / step) + 1;
    const g = sim.grid(DOM.N, DOM.W, step, step, cols, rows);
    const e = new Float32Array(rows * cols);
    for (let i = 0; i < e.length; i++) e[i] = g[i] < -999 ? 0 : Math.max(0, g[i] / 0.3048);
    this.elev = e;
    this.elevDims = { rows, cols, step };
  }
  groundFt(lat: number, lon: number): number {
    if (!this.elev) return 0;
    const { rows, cols, step } = this.elevDims;
    const r = Math.round((DOM.N - lat) / step), c = Math.round((lon - DOM.W) / step);
    if (r < 0 || c < 0 || r >= rows || c >= cols) return 0;
    return this.elev[r * cols + c];
  }

  front(x: number, y: number, t: number): FrontState {
    const dt = t - this.epoch;
    const xm = x - VX * dt, ym = y - VY * dt;
    const c = polyDist(xm, ym, COLD);
    const w = polyDist(xm, ym, WARM);
    // COLD runs north to south: its left normal points east (ahead). WARM runs west to east: left is north.
    // The front is not a ruled line: it bulges and lags along its length.
    return { dcf: c.d + this.frontWig(c.s), dwf: w.d, scf: c.s, xm, ym, tau: dt / 3600 };
  }

  // How far (km) the cold front lags behind its smooth line at a distance s along it.
  frontWig(s: number): number {
    return (vnoise2(s / 70, 3.7, this.seed + 11) - 0.5) * 46 + (vnoise2(s / 23, 9.1, this.seed + 12) - 0.5) * 14;
  }
  // The surface cold front as drawn at time t, km.
  coldFrontKm(t: number): [number, number][] {
    const dt = t - this.epoch, out: [number, number][] = [];
    for (let s = 0; s <= COLD_LEN; s += 15) {
      const [x, y, nx, ny] = polyPoint(COLD, Math.min(s, COLD_LEN));
      const w = this.frontWig(s);
      out.push([x - nx * w + VX * dt, y - ny * w + VY * dt]);
    }
    return out;
  }

  private spawn(k: number): Cell[] {
    let l = this.spawnCache.get(k);
    if (l) return l;
    l = [];
    const r = rng(this.seed * 7919 + k * 31);
    const n = 4 + Math.floor(r() * 3);
    for (let i = 0; i < n; i++) {
      const tb = k * 600 + r() * 600;
      const life = (30 + r() * 55) * 60;
      const ncfr = r() < 0.3;
      const s = (0.12 + r() * 0.74) * COLD_LEN;
      const [fx, fy, nx, ny] = polyPoint(COLD, s);
      const d = ncfr ? (r() - 0.5) * 6 : -(14 + Math.pow(r(), 1.5) * 330);
      const off = tb - this.epoch;
      const x0 = fx + nx * d + VX * off, y0 = fy + ny * d + VY * off;
      const lon = O_LON + x0 / KX;
      const water = lon < -124.3;
      const peak = ncfr ? 43 + r() * 10 : 33 + r() * 13 + (water ? 5 : 0);
      const dir = (ncfr ? 40 : STEER_DIR) + (r() - 0.5) * 26;
      const kmh = (ncfr ? 48 : STEER_KMH) * (0.8 + r() * 0.4);
      l.push({ id: k * 16 + i, tb, life, peak, r: 3.5 + r() * 5.5, x0, y0, vx: (kmh * Math.sin(dir * D2R)) / 3600, vy: (kmh * Math.cos(dir * D2R)) / 3600, ncfr });
    }
    this.spawnCache.set(k, l);
    if (this.spawnCache.size > 400) this.spawnCache.delete(this.spawnCache.keys().next().value!);
    return l;
  }
  // The cells alive at t (cached by the minute).
  cells(t: number): Cell[] {
    const key = Math.floor(t / 60);
    let l = this.cellsCache.get(key);
    if (l) return l;
    l = [];
    for (let k = Math.floor((t - 5400) / 600); k <= Math.floor(t / 600); k++) for (const c of this.spawn(k)) if (t >= c.tb && t < c.tb + c.life) l.push(c);
    this.cellsCache.set(key, l);
    if (this.cellsCache.size > 200) this.cellsCache.delete(this.cellsCache.keys().next().value!);
    return l;
  }

  // Orographic effect on precipitation, dBZ.
  oro(lat: number, lon: number): number {
    let v = 0;
    // The crest is not a meridian: valleys let the rain through, spurs hold it back.
    lon -= (vnoise2(lat * 4.5, 1.3, 91) - 0.5) * 0.55 + (vnoise2(lat * 14, 2.1, 92) - 0.5) * 0.2;
    if (lat > 45.5 && lat < 49.2) {
      v += 6 * smooth(-122.4, -122.0, lon) * (1 - smooth(-121.45, -121.25, lon));
      v -= 15 * smooth(-121.3, -120.85, lon) * (1 - smooth(-119.2, -118.6, lon));
    }
    if (lat > 47.25 && lat < 48.0 && lon > -124.3 && lon < -123.2) v += 5;
    if (lat > 47.9 && lat < 48.3 && lon > -123.35 && lon < -122.6) v -= 8;
    return v;
  }

  // Stratiform reflectivity (no cells, no block texture), dBZ.
  strat(x: number, y: number, f: FrontState): number {
    const { dcf, dwf, xm, ym, tau } = f;
    const sd = this.seed;
    const lat = O_LAT + y / KY, lon = O_LON + x / KX;
    let z = 0;
    // Warm-sector rain band ahead of the cold front.
    if (dcf > -12 && dcf < 340 && dwf < 140) {
      const b = 30 * Math.exp(-(((dcf - 45) / 62) ** 2)) + 13 * Math.exp(-(((dcf - 155) / 70) ** 2));
      const n = fbm3(xm / 45, ym / 45, tau * 0.55, sd + 1);
      let v = b * (0.42 + 1.05 * n) - 5;
      v *= smooth(41.5, 44.8, lat) * (1 - smooth(60, 140, dwf));
      z = Math.max(z, v);
    }
    // Warm-frontal shield on the cold side.
    if (dwf > -25 && dwf < 280 && f.xm > -700) {
      const b = 25 * Math.exp(-(((dwf - 85) / 95) ** 2));
      const n = fbm3(xm / 50, ym / 50, tau * 0.5, sd + 2);
      z = Math.max(z, b * (0.4 + 1.0 * n) - 5);
    }
    // Comma head around the low.
    const lx = xm - LOW[0], ly = ym - LOW[1], ld = Math.hypot(lx, ly);
    if (ld < 320) {
      const n = fbm3(xm / 40, ym / 40, tau * 0.6, sd + 3);
      z = Math.max(z, (26 * (1 - ld / 320)) * (0.5 + n) - 2);
    }
    // The narrow cold-frontal rain band, broken into segments.
    if (Math.abs(dcf) < 9) {
      const g = vnoise2(f.scf / 28, tau * 0.8, sd + 4);
      if (g > 0.33) {
        const n = vnoise2(xm / 6, ym / 6, sd + 5);
        z = Math.max(z, (36 + (n - 0.5) * 14) * (1 - (Math.abs(dcf) / 9) ** 2) * smooth(0.33, 0.45, g) * smooth(41.5, 44, lat));
      }
    }
    // Showers behind the front.
    if (dcf < -15 && dcf > -650) {
      const n = fbm3(xm / 16, ym / 16, tau * 2.2, sd + 6);
      const w = 1 - smooth(-650, -250, -dcf) * 0;
      if (n > 0.6) z = Math.max(z, (14 + (n - 0.6) * 70) * w * (lon < -124.2 ? 1.12 : 1));
    }
    if (z > 0) z += this.oro(lat, lon);
    return z;
  }

  // Composite reflectivity at a point, dBZ; `conv` when a cell dominates.
  dbz(x: number, y: number, t: number, fine = 0.5): { dbz: number; cell: Cell | null } {
    const f = this.front(x, y, t);
    let v = this.strat(x, y, f);
    if (v > 0) v += (fine - 0.5) * 7;
    let cell: Cell | null = null;
    for (const c of this.cells(t)) {
      const [cx, cy] = cellPos(c, t);
      const dx = x - cx, dy = y - cy;
      if (Math.abs(dx) > 25 || Math.abs(dy) > 25) continue;
      const w = cellI(c, t) - 28 * ((dx * dx + dy * dy) / (c.r * c.r)) + (fine - 0.5) * 6;
      if (w > v) {
        v = w;
        cell = c;
      }
    }
    return { dbz: v, cell };
  }

  // The NEXRAD product's value for the 2 km block holding a point, dBZ, computed exactly as
  // WxProducts.field() builds the whole mosaic (the stratiform field on its 8 km lattice, the block
  // texture, the cells over their footprints, stored as whole dBZ), and the cell that painted it.
  // The METARs read their precipitation from it, so a station under green on the radar reports it.
  radarBlock(lat: number, lon: number, t: number): { dbz: number; cell: Cell | null } {
    const r = Math.floor((DOM.N - lat) / DOM.dLat), q = Math.floor((lon - DOM.W) / DOM.dLon);
    if (r < 0 || q < 0 || r >= ROWS || q >= COLS) return { dbz: 0, cell: null };
    const C = 4, rr = r / C, r0 = Math.floor(rr), fr = rr - r0, qq = q / C, q0 = Math.floor(qq), fq = qq - q0;
    const node = (nr: number, nq: number) => {
      const la = DOM.N - nr * C * DOM.dLat, lo = DOM.W + nq * C * DOM.dLon;
      const [x, y] = toKm(la, lo);
      return Math.fround(this.strat(x, y, this.front(x, y, t))); // the mosaic keeps its lattice in Float32
    };
    const a = node(r0, q0), b = fq > 0 ? node(r0, q0 + 1) : 0, c = fr > 0 ? node(r0 + 1, q0) : 0, d = fq > 0 && fr > 0 ? node(r0 + 1, q0 + 1) : 0;
    let v = (a + (b - a) * fq) * (1 - fr) + (c + (d - c) * fq) * fr;
    let out = 0;
    const by = (DOM.N - (r + 0.5) * DOM.dLat - O_LAT) * KY, bx = (DOM.W + (q + 0.5) * DOM.dLon - O_LON) * KX;
    if (v > 3) {
      const dt = t - this.epoch, sx = VX * dt, sy = VY * dt;
      v += blockTexture(bx - sx, by - sy);
      out = v > 0 ? Math.trunc(Math.min(75, v)) : 0;
    }
    let cell: Cell | null = null;
    for (const cl of this.cells(t)) {
      const I = cellI(cl, t);
      if (I < 12) continue;
      const [cx, cy] = cellPos(cl, t);
      const R = cl.r * Math.sqrt((I - 8) / 28);
      const p = fromKm(cx, cy);
      if (r < Math.floor((DOM.N - p.lat - R / KY) / DOM.dLat) || r > Math.ceil((DOM.N - p.lat + R / KY) / DOM.dLat)) continue;
      if (q < Math.floor((p.lon - DOM.W - R / KX) / DOM.dLon) || q > Math.ceil((p.lon - DOM.W + R / KX) / DOM.dLon)) continue;
      const w = cellBlockDbz(cl, I, bx - cx, by - cy, r, q, t);
      if (w > out) {
        out = Math.trunc(Math.min(75, w));
        cell = cl;
      }
    }
    return { dbz: out, cell };
  }

  // Freezing level, ft MSL.
  fzlFt(x: number, y: number, t: number, f = this.front(x, y, t)): number {
    const base = ((15 + this.isaDev()) / 1.98) * 1000;
    const lat = O_LAT + y / KY;
    const warm = smooth(-30, 40, f.dcf) * (1 - smooth(-60, 90, f.dwf));
    const post = 1 - smooth(-70, 10, f.dcf);
    const n = vnoise2(f.xm / 120, f.ym / 120, this.seed + 9);
    return clamp(base + 1300 * warm - 1400 * post - (lat - 47.5) * 450 + (n - 0.5) * 700, 0, 20000);
  }
  // Surface temperature, °C, consistent with the sim's standard-atmosphere lapse and ISA deviation.
  tempC(elevFt: number, f: FrontState): number {
    const warm = smooth(-30, 40, f.dcf) * (1 - smooth(-60, 90, f.dwf));
    const post = 1 - smooth(-70, 10, f.dcf);
    return 15 + this.isaDev() - 1.98 * (elevFt / 1000) + 0.8 * warm - 0.8 * post;
  }
  // Precipitation type at the ground: 0 rain, 1 mixed, 2 snow.
  ptype(lat: number, lon: number, x: number, y: number, t: number, f: FrontState): number {
    const g = this.groundFt(lat, lon);
    const z = this.fzlFt(x, y, t, f);
    if (g > z - 500) return 2;
    if (g > z - 1500) return 1;
    return 0;
  }

  // Cloud tops (satellite), ft MSL, 0 for clear.
  cloudTopFt(x: number, y: number, t: number): number {
    const f = this.front(x, y, t);
    const sd = this.seed;
    const n = fbm3(f.xm / 60, f.ym / 60, f.tau * 0.4, sd + 11);
    const n2 = vnoise2(f.xm / 14, f.ym / 14, sd + 12);
    let top = 0;
    if (f.dcf > -40 && f.dcf < 480 && f.dwf < 320) {
      const core = Math.exp(-(((f.dcf - 70) / 170) ** 2));
      const v = 14000 + 18000 * core * (0.55 + 0.7 * n) + (n2 - 0.5) * 3000;
      if (f.dcf < 300 || n > 0.45) top = Math.max(top, v);
    }
    if (f.dwf > -20 && f.dwf < 420) top = Math.max(top, 15000 + 12000 * Math.exp(-(((f.dwf - 120) / 160) ** 2)) * (0.6 + 0.6 * n));
    if (f.dcf <= -40) {
      const m = fbm3(f.xm / 22, f.ym / 22, f.tau * 1.5, sd + 13);
      if (m > 0.42) top = Math.max(top, 5500 + (m - 0.42) * 38000 + (n2 - 0.5) * 2000);
    }
    return top > 0 ? clamp(top, 3000, 45000) : 0;
  }

  // Winds aloft. Below 10,000 ft the sim's own wind (it is uniform in the sim); above, a jet from
  // the west-southwest, strongest over the front near FL320.
  windAt(lat: number, lon: number, ft: number, t: number): { fromTrue: number; kt: number; tempC: number } {
    const sw = this.simWind();
    const [x, y] = toKm(lat, lon);
    const f = this.front(x, y, t);
    const ax = -Math.sin(sw.from * D2R) * sw.kt, ay = -Math.cos(sw.from * D2R) * sw.kt; // blowing toward
    const jetAxis = Math.exp(-(((f.dcf + 120) / 380) ** 2));
    const shape = Math.exp(-(((ft - 32000) / 11000) ** 2));
    const jetKt = 45 + 85 * jetAxis;
    const dir = 245 + (f.dcf < 0 ? 15 : -10) * Math.min(1, Math.abs(f.dcf) / 300);
    const kt = 25 + (jetKt - 25) * shape + (ft > 36000 ? -(ft - 36000) / 400 : 0);
    const bx = -Math.sin(dir * D2R) * kt, by = -Math.cos(dir * D2R) * kt;
    const w = smooth(10000, 22000, ft);
    const vx = ax * (1 - w) + bx * w, vy = ay * (1 - w) + by * w;
    const spd = Math.hypot(vx, vy);
    const from = ((Math.atan2(-vx, -vy) / D2R) + 360) % 360;
    const isa = Math.max(-56.5, 15 - 1.98 * (ft / 1000));
    return { fromTrue: spd < 0.5 ? 0 : from, kt: spd, tempC: isa + this.isaDev() };
  }
}
