// The SiriusXM products cut from the weather model, and the data link that delivers them: each
// product is broadcast on its own cadence (PG Table 6-1), stamped with the time its data was
// compiled, ages from there, turns amber at half its expiry and is removed at expiry. Products are
// computed lazily when a map asks for them, once per broadcast.
import type { Sys } from "../sys/contracts";
import type { Airport } from "../nav/navdb";
import {
  WxModel, DOM, ROWS, COLS, KX, KY, O_LAT, O_LON, toKm, fromKm, clamp, smooth, hash, hashStr, rng, vnoise2,
  cellPos, cellI, cellTop, Cell, COLD, WARM, OCCL, TROUGH, LOW, HIGH, HIGH2, VX, VY, D2R, blockTexture, cellBlockDbz,
} from "./wxModel";
import { flightCategory, metarFor, Report, stationsOf, Station, tafFor, clearTextCaches } from "./wxText";
import { ConnextWx } from "./connext";

// ---- The broadcast schedule ----------------------------------------------------------------------
export interface Sched {
  period: number; // s between broadcasts
  expiry: number; // s
  lag: [number, number]; // compile time before arrival, s
  content?: number; // content period: the compile time is the start of it (model data, hourly)
  delay?: number; // ... less this
}
export const SCHED: Record<string, Sched> = {
  nexrad: { period: 300, expiry: 1800, lag: [60, 240] },
  nexradCN: { period: 600, expiry: 1800, lag: [120, 360] },
  echoTops: { period: 450, expiry: 1800, lag: [120, 300] },
  cloudTops: { period: 1800, expiry: 3600, lag: [300, 900] },
  lightning: { period: 300, expiry: 1800, lag: [20, 110] },
  cellMov: { period: 75, expiry: 1800, lag: [45, 70] },
  sigmet: { period: 720, expiry: 3600, lag: [120, 600] },
  airmet: { period: 720, expiry: 3600, lag: [240, 720] },
  metar: { period: 720, expiry: 5400, lag: [60, 240] },
  metarCN: { period: 720, expiry: 5400, lag: [120, 480] },
  city: { period: 720, expiry: 5400, lag: [60, 300] },
  sfc: { period: 720, expiry: 3600, lag: [60, 300] },
  frzLvl: { period: 720, expiry: 7200, lag: [0, 0], content: 3600, delay: 2700 },
  winds: { period: 720, expiry: 5400, lag: [0, 0], content: 3600, delay: 600 },
  windsCN: { period: 720, expiry: 5400, lag: [0, 0], content: 3600, delay: 1200 },
  county: { period: 300, expiry: 3600, lag: [0, 300] },
  cyclone: { period: 720, expiry: 3600, lag: [60, 300] },
  icing: { period: 1320, expiry: 5400, lag: [0, 0], content: 3600, delay: 300 },
  pirep: { period: 720, expiry: 5400, lag: [60, 300] },
  airep: { period: 720, expiry: 5400, lag: [60, 300] },
  turb: { period: 720, expiry: 10800, lag: [0, 0], content: 3600, delay: 900 },
  noCov: { period: 300, expiry: 1800, lag: [60, 240] },
  tfr: { period: 720, expiry: 3600, lag: [60, 600] },
  taf: { period: 720, expiry: 3600, lag: [60, 300] },
};
export type ProductKey = keyof typeof SCHED;

export interface ProductState {
  key: string;
  age: number | null; // s since compiled; null: never received (N/A)
  expired: boolean;
  compile: number | null; // UTC s
  arrived: number | null;
}

export const NEX_RAIN = ["#EF4426", "#F37329", "#F9A42C", "#FFDC2C", "#FEDD2C", "#59AE47", "#6BBE4A"];
export const NEX_MIX = ["#D03070", "#F0436C", "#E44695", "#B164A8", "#9B71B0", "#AC85BC", "#D8CAE3"];
export const NEX_SNOW = ["#25306E", "#1B4698", "#0B4CA3", "#0050A2", "#2D6BB4", "#30C3E5", "#A4DCDD"];
export const NEX_LEVELS = [55, 50, 45, 40, 30, 20, 10];
export const NO_COVERAGE = "#564D61";
const rgb = (h: string) => [parseInt(h.slice(1, 3), 16), parseInt(h.slice(3, 5), 16), parseInt(h.slice(5, 7), 16)];
const PAL = [NEX_RAIN, NEX_MIX, NEX_SNOW].map((p) => p.map(rgb));
const NOCOV = rgb(NO_COVERAGE);

// The WSR-88D radars that make the composite (US) and the Canadian ones (CNDA).
const RADARS_US: [number, number][] = [[48.19, -122.5], [47.12, -124.11], [45.71, -122.97], [47.68, -117.63], [45.69, -118.85], [42.08, -122.72], [47.04, -113.99], [43.49, -116.24], [40.5, -124.29], [39.75, -119.46], [41.15, -112.45], [43.1, -108.48], [44.12, -124.42]];
const RADARS_CN: [number, number][] = [[48.93, -123.75], [49.02, -122.37], [50.37, -119.06], [53.61, -122.95], [50.9, -123.9], [52.9, -118.6]];

export interface Raster {
  canvas: HTMLCanvasElement;
  north: number;
  west: number;
  dLat: number;
  dLon: number;
  rows: number;
  cols: number;
  values?: Float32Array | Uint8Array | Uint16Array; // per pixel, for the pointer
}
export interface Strike {
  lat: number;
  lon: number;
}
export interface CellMov {
  lat: number;
  lon: number;
  dirTrue: number;
  kt: number;
  top: number;
}
export interface SigAir {
  id: string;
  kind: "SIGMET" | "CONV" | "IFR" | "MTN" | "ICE" | "TURB" | "WIND";
  label: string; // pointer summary line
  pts: { lat: number; lon: number }[];
  text: string;
  issued: number;
  until: number;
}
export interface Tfr {
  id: string;
  type: string; // "VIP", "Hazards"
  lat: number;
  lon: number;
  rings: { nm: number; floor: string; ceil: string }[];
  start: number;
  end: number;
  text: string;
  summary?: string[];
}
export interface Pirep {
  lat: number;
  lon: number;
  time: number;
  urgent: boolean;
  airep: boolean;
  raw: string;
  decoded: string[];
  summary: string;
}
export interface County {
  name: string;
  lat: number;
  lon: number;
  kind: "FLOOD" | "TSTORM" | "TORNADO";
}
export interface City {
  name: string;
  lat: number;
  lon: number;
  icon: "SUNNY" | "PARTLY" | "CLOUDY" | "RAIN" | "TSTORM" | "SNOW" | "WINDY" | "FOG" | "HAZE";
  hi: number;
  lo: number;
}
export interface FrontLine {
  kind: "COLD" | "WARM" | "OCCL" | "TROUGH";
  pts: { lat: number; lon: number }[];
}
export interface Sfc {
  fronts: FrontLine[];
  centers: { kind: "H" | "L"; lat: number; lon: number; mb: number }[];
}

const COUNTIES: [string, number, number][] = [
  ["Grays Harbor", 47.14, -123.83], ["Pacific", 46.56, -123.73], ["Lewis", 46.58, -122.39], ["Thurston", 46.93, -122.83],
  ["Mason", 47.35, -123.18], ["Cowlitz", 46.19, -122.68], ["Pierce", 47.04, -122.14], ["King", 47.49, -121.83],
  ["Snohomish", 48.05, -121.72], ["Skagit", 48.48, -121.73], ["Whatcom", 48.83, -121.72], ["Clallam", 48.11, -123.93],
  ["Jefferson", 47.75, -123.56], ["Wahkiakum", 46.29, -123.43], ["Clark", 45.78, -122.48], ["Clatsop", 46.02, -123.7],
  ["Tillamook", 45.46, -123.75], ["Columbia", 45.94, -123.09],
];
const CITIES: [string, number, number][] = [
  ["Seattle", 47.61, -122.33], ["Portland", 45.52, -122.68], ["Spokane", 47.66, -117.43], ["Yakima", 46.6, -120.51],
  ["Bellingham", 48.75, -122.48], ["Olympia", 47.04, -122.9], ["Eugene", 44.05, -123.09], ["Vancouver", 49.28, -123.12],
  ["Victoria", 48.43, -123.37], ["Wenatchee", 47.42, -120.31], ["Bend", 44.06, -121.31], ["Pendleton", 45.67, -118.79],
  ["Boise", 43.62, -116.2], ["Kelowna", 49.89, -119.5], ["Aberdeen", 46.98, -123.82], ["Astoria", 46.19, -123.83],
  ["Medford", 42.33, -122.87], ["Lewiston", 46.42, -117.02], ["Missoula", 46.87, -113.99], ["Prince George", 53.92, -122.75],
];

// ---- The products --------------------------------------------------------------------------------
export class WxProducts {
  // The weather source shown system-wide (WDL page MENU: Display XM / FIS-B / Connext Weather), and
  // Connext's request link, whose deliveries replace the broadcast schedule when it is the source.
  source: "XM" | "FISB" | "CNXT" = "XM";
  cnxt: ConnextWx | null = null;
  failAt: number | null = null;
  coldStarted = false; // the data link stopped receiving at this time (UTC s)
  stations: Station[] = [];
  private cache = new Map<string, any>();
  private phase: Record<string, number> = {};

  constructor(public sys: Sys, public model: WxModel) {
    for (const k of Object.keys(SCHED)) this.phase[k] = (hashStr(k) % 997) / 997 * SCHED[k].period;
    this.stations = stationsOf(sys.db.airports as Airport[]);
  }

  reset() {
    this.cache.clear();
    clearTextCaches();
  }
  now(): number {
    return this.sys.time.utc.getTime() / 1000;
  }
  // Power on: the receiver needs a little time before the first broadcast arrives.
  private powerOn(t: number): number {
    // A warm start (scenarios start with 1000 s of power) has been receiving for long already.
    const pf = this.sys.sensors.poweredFor;
    if (pf >= 999 && !this.coldStarted) return t - 86400;
    if (pf < 999) this.coldStarted = true;
    return t - (this.sys.power.avionics ? pf : 0) + 25;
  }

  // The latest broadcast of a product received by t.
  state(key: string, t = this.now(), src = this.source): ProductState {
    if (src === "CNXT") return this.cnxt ? this.cnxt.state(key, t) : { key, age: null, expired: false, compile: null, arrived: null };
    const s = SCHED[key];
    const ph = this.phase[key];
    let k = Math.floor((t - ph) / s.period);
    if (this.failAt !== null && t > this.failAt) k = Math.min(k, Math.floor((this.failAt - ph) / s.period));
    const arrived = k * s.period + ph;
    if (!this.sys.power.avionics || arrived < this.powerOn(t)) return { key, age: null, expired: false, compile: null, arrived: null };
    let compile: number;
    if (s.content) compile = Math.floor((arrived - (s.delay ?? 0)) / s.content) * s.content;
    else compile = arrived - (s.lag[0] + hash(k, 3, 0, hashStr(key)) * (s.lag[1] - s.lag[0]));
    const age = t - compile;
    return { key, age, expired: age >= s.expiry, compile, arrived };
  }
  // The product's compile time when it is current (received and not expired), else null.
  current(key: string, t = this.now()): number | null {
    const st = this.state(key, t);
    return st.compile !== null && !st.expired ? st.compile : null;
  }

  private cached<T>(key: string, make: () => T): T {
    if (this.cache.has(key)) return this.cache.get(key);
    const v = make();
    this.cache.set(key, v);
    if (this.cache.size > 120) this.cache.delete(this.cache.keys().next().value!);
    return v;
  }

  // ---- Reflectivity field (2 km) ----
  private coverage: Uint8Array | null = null; // coarse (8 km) coverage: 1 US, 2 CN
  private cov(): Uint8Array {
    if (this.coverage) return this.coverage;
    const cr = Math.ceil(ROWS / 4), cc = Math.ceil(COLS / 4);
    const c = new Uint8Array(cr * cc);
    for (let r = 0; r < cr; r++)
      for (let q = 0; q < cc; q++) {
        const lat = DOM.N - (r * 4 + 2) * DOM.dLat, lon = DOM.W + (q * 4 + 2) * DOM.dLon;
        const [x, y] = toKm(lat, lon);
        const near = (list: [number, number][], km: number) => list.some(([a, b]) => {
          const [rx, ry] = toKm(a, b);
          return Math.hypot(x - rx, y - ry) < km;
        });
        c[r * cc + q] = near(RADARS_US, 235) ? 1 : near(RADARS_CN, 250) ? 2 : 0;
      }
    this.coverage = c;
    return c;
  }
  // dBZ per 2 km block (Uint8, 0 = none) and the precipitation type, for time t.
  field(t: number): { dbz: Uint8Array; type: Uint8Array; conv: Uint8Array } {
    return this.cached("field" + Math.round(t), () => {
      const m = this.model;
      m.loadElevation();
      const C = 4, cr = Math.ceil(ROWS / C) + 1, cc = Math.ceil(COLS / C) + 1;
      const strat = new Float32Array(cr * cc), ty = new Uint8Array(cr * cc);
      for (let r = 0; r < cr; r++)
        for (let q = 0; q < cc; q++) {
          const lat = DOM.N - r * C * DOM.dLat, lon = DOM.W + q * C * DOM.dLon;
          const [x, y] = toKm(lat, lon);
          const f = m.front(x, y, t);
          strat[r * cc + q] = m.strat(x, y, f);
          ty[r * cc + q] = m.ptype(lat, lon, x, y, t, f);
        }
      const dbz = new Uint8Array(ROWS * COLS), type = new Uint8Array(ROWS * COLS), conv = new Uint8Array(ROWS * COLS);
      const dt = t - m.epoch, sx = VX * dt, sy = VY * dt;
      for (let r = 0; r < ROWS; r++) {
        const rr = r / C, r0 = Math.floor(rr), fr = rr - r0;
        const lat = DOM.N - (r + 0.5) * DOM.dLat;
        const y = (lat - O_LAT) * KY;
        for (let q = 0; q < COLS; q++) {
          const qq = q / C, q0 = Math.floor(qq), fq = qq - q0;
          const i = r0 * cc + q0;
          const a = strat[i], b = strat[i + 1], c = strat[i + cc], d = strat[i + cc + 1];
          let v = (a + (b - a) * fq) * (1 - fr) + (c + (d - c) * fq) * fr;
          const o = r * COLS + q;
          type[o] = ty[(Math.round(rr)) * cc + Math.round(qq)];
          if (v > 3) {
            const x = (DOM.W + (q + 0.5) * DOM.dLon - O_LON) * KX;
            v += blockTexture(x - sx, y - sy); // as WxModel.radarBlock (the METARs read it)
            dbz[o] = v > 0 ? Math.min(75, v) : 0;
          }
        }
      }
      // Cells over their footprints.
      for (const c of m.cells(t)) {
        const I = cellI(c, t);
        if (I < 12) continue;
        const [cx, cy] = cellPos(c, t);
        const R = c.r * Math.sqrt((I - 8) / 28);
        const p = fromKm(cx, cy);
        const r0 = Math.floor((DOM.N - p.lat - R / KY) / DOM.dLat), r1 = Math.ceil((DOM.N - p.lat + R / KY) / DOM.dLat);
        const q0 = Math.floor((p.lon - DOM.W - R / KX) / DOM.dLon), q1 = Math.ceil((p.lon - DOM.W + R / KX) / DOM.dLon);
        for (let r = Math.max(0, r0); r <= Math.min(ROWS - 1, r1); r++) {
          const y = (DOM.N - (r + 0.5) * DOM.dLat - O_LAT) * KY;
          for (let q = Math.max(0, q0); q <= Math.min(COLS - 1, q1); q++) {
            const x = (DOM.W + (q + 0.5) * DOM.dLon - O_LON) * KX;
            const dx = x - cx, dy = y - cy;
            const w = cellBlockDbz(c, I, dx, dy, r, q, t);
            const o = r * COLS + q;
            if (w > dbz[o]) {
              dbz[o] = Math.min(75, w);
              conv[o] = 1;
            }
          }
        }
      }
      return { dbz, type, conv };
    });
  }

  private canvasOf(rows: number, cols: number): [HTMLCanvasElement, CanvasRenderingContext2D, ImageData] {
    const cv = document.createElement("canvas");
    cv.width = cols;
    cv.height = rows;
    const cx = cv.getContext("2d")!;
    return [cv, cx, cx.createImageData(cols, rows)];
  }

  // NEXRAD for the US (lat <= 49) or Canada (lat > 49, base reflectivity, mixed from 52N).
  nexrad(region: "US" | "CN", t = this.now()): Raster | null {
    const c = this.current(region === "US" ? "nexrad" : "nexradCN", t);
    if (c === null) return null;
    return this.cached(`nex${region}${c}`, () => {
      const f = this.field(c);
      const cov = this.cov(), cc = Math.ceil(COLS / 4);
      const rowSplit = Math.round((DOM.N - 49) / DOM.dLat);
      const r0 = region === "US" ? rowSplit : 0, r1 = region === "US" ? ROWS : rowSplit;
      const rows = r1 - r0;
      const [cv, cx, img] = this.canvasOf(rows, COLS);
      const px = img.data;
      for (let r = r0; r < r1; r++) {
        const lat = DOM.N - (r + 0.5) * DOM.dLat;
        for (let q = 0; q < COLS; q++) {
          const o = r * COLS + q, p = ((r - r0) * COLS + q) * 4;
          const cv0 = cov[Math.floor(r / 4) * cc + Math.floor(q / 4)];
          const covered = region === "US" ? cv0 === 1 : cv0 >= 1;
          if (!covered) {
            // No radar coverage inside the product's area. [EST] the US product reaches 125W offshore.
            if (region === "US" && DOM.W + q * DOM.dLon > -126) {
              px[p] = NOCOV[0], px[p + 1] = NOCOV[1], px[p + 2] = NOCOV[2], px[p + 3] = 255;
            }
            continue;
          }
          const v = f.dbz[o];
          if (v <= 10) continue;
          const lvl = v > 55 ? 0 : v > 50 ? 1 : v > 45 ? 2 : v > 40 ? 3 : v > 30 ? 4 : v > 20 ? 5 : 6;
          let ty = f.type[o];
          if (region === "CN" && lat > 52 && ty === 0) ty = 1;
          const col = PAL[ty][lvl];
          px[p] = col[0], px[p + 1] = col[1], px[p + 2] = col[2], px[p + 3] = 255;
        }
      }
      cx.putImageData(img, 0, 0);
      return { canvas: cv, north: DOM.N - r0 * DOM.dLat, west: DOM.W, dLat: DOM.dLat, dLon: DOM.dLon, rows, cols: COLS };
    });
  }

  // Echo tops: from the reflectivity field (18 dBZ and up), ft, grey shades.
  echoTops(t = this.now()): Raster | null {
    const c = this.current("echoTops", t);
    if (c === null) return null;
    return this.cached(`echo${c}`, () => {
      const f = this.field(c);
      const S = 2, rows = Math.ceil(ROWS / S), cols = Math.ceil(COLS / S);
      const [cv, cx, img] = this.canvasOf(rows, cols);
      const vals = new Uint16Array(rows * cols);
      for (let r = 0; r < rows; r++)
        for (let q = 0; q < cols; q++) {
          let v = 0, cvn = 0;
          for (let a = 0; a < S; a++)
            for (let b = 0; b < S; b++) {
              const rr = r * S + a, qq = q * S + b;
              if (rr >= ROWS || qq >= COLS) continue;
              const o = rr * COLS + qq;
              if (f.dbz[o] > v) v = f.dbz[o];
              cvn |= f.conv[o];
            }
          if (v < 18) continue;
          const top = cvn ? 9000 + (v - 18) * 520 : 6000 + (v - 18) * 320;
          const ft = Math.round(clamp(top, 5000, 70000) / 1000) * 1000;
          vals[r * cols + q] = ft / 100;
          const g = greyOf(ft);
          const p = (r * cols + q) * 4;
          img.data[p] = g, img.data[p + 1] = g, img.data[p + 2] = g, img.data[p + 3] = 255;
        }
      cx.putImageData(img, 0, 0);
      return { canvas: cv, north: DOM.N, west: DOM.W, dLat: DOM.dLat * S, dLon: DOM.dLon * S, rows, cols, values: vals };
    });
  }

  // Cloud tops (satellite IR), 8 km.
  cloudTops(t = this.now()): Raster | null {
    const c = this.current("cloudTops", t);
    if (c === null) return null;
    return this.cached(`ctop${c}`, () => {
      const S = 4, rows = Math.ceil(ROWS / S), cols = Math.ceil(COLS / S);
      const [cv, cx, img] = this.canvasOf(rows, cols);
      const vals = new Uint16Array(rows * cols);
      for (let r = 0; r < rows; r++)
        for (let q = 0; q < cols; q++) {
          const lat = DOM.N - (r + 0.5) * S * DOM.dLat, lon = DOM.W + (q + 0.5) * S * DOM.dLon;
          const [x, y] = toKm(lat, lon);
          const top = this.model.cloudTopFt(x, y, c);
          if (top <= 0) continue;
          const ft = Math.round(top / 500) * 500;
          vals[r * cols + q] = ft / 100;
          const g = greyOf(ft);
          const p = (r * cols + q) * 4;
          img.data[p] = g, img.data[p + 1] = g, img.data[p + 2] = g, img.data[p + 3] = 255;
        }
      cx.putImageData(img, 0, 0);
      return { canvas: cv, north: DOM.N, west: DOM.W, dLat: DOM.dLat * S, dLon: DOM.dLon * S, rows, cols, values: vals };
    });
  }

  // Infrared satellite (Connext IR SAT): cloud-top brightness temperature, the colder (higher) the
  // brighter; clear sky shows nothing. 8 km, from the same cloud tops.
  irSat(t = this.now()): Raster | null {
    const c = this.current("irSat", t);
    if (c === null) return null;
    return this.cached(`irsat${c}`, () => {
      const S = 4, rows = Math.ceil(ROWS / S), cols = Math.ceil(COLS / S);
      const [cv, cx, img] = this.canvasOf(rows, cols);
      const vals = new Int16Array(rows * cols);
      for (let r = 0; r < rows; r++)
        for (let q = 0; q < cols; q++) {
          const lat = DOM.N - (r + 0.5) * S * DOM.dLat, lon = DOM.W + (q + 0.5) * S * DOM.dLon;
          const [x, y] = toKm(lat, lon);
          const top = this.model.cloudTopFt(x, y, c);
          if (top <= 0) continue;
          // Standard atmosphere at the top: 15 C less 2 C per 1000 ft, not below -56.5 C.
          const tc = Math.max(-56.5, 15 - (2 * top) / 1000);
          vals[r * cols + q] = Math.round(tc);
          const k = clamp((10 - tc) / 66, 0, 1); // +10 C faint, -56 C white
          const g = Math.round(90 + 165 * k);
          const p = (r * cols + q) * 4;
          img.data[p] = g, img.data[p + 1] = g, img.data[p + 2] = g, img.data[p + 3] = Math.round(70 + 170 * k);
        }
      cx.putImageData(img, 0, 0);
      return { canvas: cv, north: DOM.N, west: DOM.W, dLat: DOM.dLat * S, dLon: DOM.dLon * S, rows, cols, values: vals as any };
    });
  }

  // Icing potential at an altitude: 0 none, 1 light ... 4 extreme, +8 when SLD. 20 km.
  icing(ft: number, t = this.now()): Raster | null {
    const c = this.current("icing", t);
    if (c === null) return null;
    return this.cached(`ice${ft}|${c}`, () => {
      const S = 10, rows = Math.ceil(ROWS / S), cols = Math.ceil(COLS / S);
      const [cv, cx, img] = this.canvasOf(rows, cols);
      const vals = new Uint8Array(rows * cols);
      const cols4 = ["#33C6EA", "#1A8DD2", "#0A5BA4", "#073C78"].map(rgb);
      const m = this.model;
      for (let r = 0; r < rows; r++)
        for (let q = 0; q < cols; q++) {
          const lat = DOM.N - (r + 0.5) * S * DOM.dLat, lon = DOM.W + (q + 0.5) * S * DOM.dLon;
          const [x, y] = toKm(lat, lon);
          const f = m.front(x, y, c);
          const top = m.cloudTopFt(x, y, c);
          const fz = m.fzlFt(x, y, c, f);
          if (top < ft || ft < fz - 300 || ft > fz + 11000 || ft < 1500) continue;
          const wet = clamp(m.strat(x, y, f) / 30, 0, 1);
          const n = vnoise2(x / 70, y / 70, 31 + Math.floor(c / 3600));
          let sev = 0.25 + wet * 0.55 + (n - 0.5) * 0.5 - Math.abs(ft - (fz + 3000)) / 14000;
          if (sev < 0.15) continue;
          const lvl = sev > 0.95 ? 4 : sev > 0.72 ? 3 : sev > 0.45 ? 2 : 1;
          const sld = ft - fz < 2500 && f.dwf > -40 && f.dwf < 160 && n > 0.45 ? 8 : 0;
          vals[r * cols + q] = lvl | sld;
          const col = cols4[lvl - 1];
          const p = (r * cols + q) * 4;
          img.data[p] = col[0], img.data[p + 1] = col[1], img.data[p + 2] = col[2], img.data[p + 3] = 255;
        }
      cx.putImageData(img, 0, 0);
      return { canvas: cv, north: DOM.N, west: DOM.W, dLat: DOM.dLat * S, dLon: DOM.dLon * S, rows, cols, values: vals };
    });
  }

  // Turbulence at an altitude: 1 light ... 4 extreme. 20 km.
  turbulence(ft: number, t = this.now()): Raster | null {
    const c = this.current("turb", t);
    if (c === null) return null;
    return this.cached(`turb${ft}|${c}`, () => {
      const S = 10, rows = Math.ceil(ROWS / S), cols = Math.ceil(COLS / S);
      const [cv, cx, img] = this.canvasOf(rows, cols);
      const vals = new Uint8Array(rows * cols);
      const cols4 = ["#B8E04A", "#F2C230", "#F08A1E", "#E02A20"].map(rgb);
      const m = this.model;
      for (let r = 0; r < rows; r++)
        for (let q = 0; q < cols; q++) {
          const lat = DOM.N - (r + 0.5) * S * DOM.dLat, lon = DOM.W + (q + 0.5) * S * DOM.dLon;
          const [x, y] = toKm(lat, lon);
          const f = m.front(x, y, c);
          const n = vnoise2(f.xm / 60, f.ym / 60, 41 + Math.floor(c / 3600));
          // Shear on the jet's flanks, worst near its core level.
          const off = Math.abs(Math.abs(f.dcf + 120) - 260);
          let v = Math.max(0, 1 - off / 200) * Math.exp(-(((ft - 33000) / 7000) ** 2)) * (0.15 + 1.05 * n * n);
          // Mountain wave over the Cascades and the Rockies, up to the mid flight levels.
          const mw = (smooth(-122.1, -121.7, lon) * (1 - smooth(-120.9, -120.5, lon)) * smooth(45.3, 45.7, lat) + smooth(-116.8, -116.2, lon) * 0.8) * (1 - smooth(22000, 30000, ft));
          v = Math.max(v, mw * (0.5 + (n - 0.5) * 0.9));
          if (v < 0.42) continue;
          const lvl = v > 1.2 ? 4 : v > 1.0 ? 3 : v > 0.72 ? 2 : 1;
          vals[r * cols + q] = lvl;
          const col = cols4[lvl - 1];
          const p = (r * cols + q) * 4;
          img.data[p] = col[0], img.data[p + 1] = col[1], img.data[p + 2] = col[2], img.data[p + 3] = 255;
        }
      cx.putImageData(img, 0, 0);
      return { canvas: cv, north: DOM.N, west: DOM.W, dLat: DOM.dLat * S, dLon: DOM.dLon * S, rows, cols, values: vals };
    });
  }

  // Lightning: the strikes of the 5 minutes before the compile time, in the strong cores.
  lightning(t = this.now()): Strike[] | null {
    const c = this.current("lightning", t);
    if (c === null) return null;
    return this.cached(`ltg${c}`, () => {
      const out: Strike[] = [];
      for (const cell of this.model.cells(c - 150)) {
        const I = cellI(cell, c - 150);
        if (I < 45) continue;
        const r = rng(cell.id * 977 + Math.floor(c / 300));
        const n = Math.floor((I - 43) * 2.2 * r());
        for (let i = 0; i < n; i++) {
          const ts = c - r() * 300;
          const [x, y] = cellPos(cell, ts);
          const a = r() * Math.PI * 2, d = Math.sqrt(r()) * cell.r * 0.7;
          // Reported in 2 km squares.
          const p = fromKm(x + Math.cos(a) * d, y + Math.sin(a) * d);
          out.push({ lat: Math.round(p.lat / DOM.dLat) * DOM.dLat, lon: Math.round(p.lon / DOM.dLon) * DOM.dLon });
        }
      }
      return out;
    });
  }

  // Storm cell tracks (SCIT): one per cell of 40 dBZ or more.
  cellMov(t = this.now()): CellMov[] | null {
    const c = this.current("cellMov", t);
    if (c === null) return null;
    return this.cached(`cm${c}`, () => {
      const out: CellMov[] = [];
      for (const cell of this.model.cells(c)) {
        if (cellI(cell, c) < 40) continue;
        const [x, y] = cellPos(cell, c);
        const p = fromKm(x, y);
        if (p.lat > 49.2) continue;
        const kmh = Math.hypot(cell.vx, cell.vy) * 3600;
        out.push({ ...p, dirTrue: ((Math.atan2(cell.vx, cell.vy) / D2R) + 360) % 360, kt: Math.round(kmh / 1.852), top: cellTop(cell, c) });
      }
      return out;
    });
  }

  // ---- METARs and TAFs ----
  metars(region: "US" | "CN", t = this.now()): Report[] | null {
    const c = this.current(region === "US" ? "metar" : "metarCN", t);
    if (c === null) return null;
    return this.cached(`metar${region}${c}`, () => {
      const out: Report[] = [];
      for (const st of this.stations) {
        if ((st.ident[0] === "C") !== (region === "CN")) continue;
        const r = metarFor(this.model, st, c - 120);
        if (r && c - r.obs < 2 * 3600) out.push(r);
      }
      return out;
    });
  }
  // The METARs the map shows and the pointer finds: under Connext only the delivered area's (none
  // before the first request arrives), the same stations metarOf() answers for.
  metarsShown(region: "US" | "CN", t = this.now()): Report[] | null {
    const list = this.metars(region, t);
    if (!list || this.source !== "CNXT") return list;
    return list.filter((r) => this.inCnxt(r.lat, r.lon));
  }
  // Connext text products exist only for the stations in the area requested.
  private inCnxt(lat: number, lon: number): boolean {
    return this.source !== "CNXT" || !this.cnxt || ConnextWx.inside(this.cnxt.areasDelivered(), lat, lon);
  }
  metarOf(ident: string, t = this.now()): Report | null {
    const id = ident.toUpperCase();
    const list = this.metars(id[0] === "C" ? "CN" : "US", t);
    const r = list?.find((r) => r.ident === id) ?? null;
    return r && this.inCnxt(r.lat, r.lon) ? r : null;
  }
  tafOf(ident: string, t = this.now()): string | null {
    const c = this.current("taf", t);
    if (c === null) return null;
    const st = this.stations.find((s) => s.ident === ident.toUpperCase());
    if (!st || !st.taf) return null;
    if (!this.inCnxt((st as any).lat, (st as any).lon)) return null;
    return tafFor(this.model, st, c - 600);
  }

  // ---- Freezing levels: contour lines every 2000 ft ----
  frzLvl(t = this.now()): { level: number; segs: number[][] }[] | null {
    const c = this.current("frzLvl", t);
    if (c === null) return null;
    return this.cached(`fz${c}`, () => {
      const step = 0.25;
      const rows = Math.round((DOM.N - DOM.S) / step) + 1, cols = Math.round((DOM.E - DOM.W) / step) + 1;
      const g = new Float32Array(rows * cols);
      for (let r = 0; r < rows; r++)
        for (let q = 0; q < cols; q++) {
          const [x, y] = toKm(DOM.N - r * step, DOM.W + q * step);
          g[r * cols + q] = this.model.fzlFt(x, y, c);
        }
      const out: { level: number; segs: number[][] }[] = [];
      for (let level = 2000; level <= 20000; level += 2000) {
        const segs: number[][] = [];
        for (let r = 0; r < rows - 1; r++)
          for (let q = 0; q < cols - 1; q++) {
            const v = [g[r * cols + q], g[r * cols + q + 1], g[(r + 1) * cols + q + 1], g[(r + 1) * cols + q]];
            const P = [[DOM.N - r * step, DOM.W + q * step], [DOM.N - r * step, DOM.W + (q + 1) * step], [DOM.N - (r + 1) * step, DOM.W + (q + 1) * step], [DOM.N - (r + 1) * step, DOM.W + q * step]];
            const cross: number[] = [];
            for (let e = 0; e < 4; e++) {
              const a = v[e], b = v[(e + 1) % 4];
              if ((a < level) !== (b < level)) {
                const u = (level - a) / (b - a);
                cross.push(P[e][0] + (P[(e + 1) % 4][0] - P[e][0]) * u, P[e][1] + (P[(e + 1) % 4][1] - P[e][1]) * u);
              }
            }
            if (cross.length >= 4) segs.push(cross.slice(0, 4));
            if (cross.length === 8) segs.push(cross.slice(4, 8));
          }
        if (segs.length) out.push({ level, segs });
      }
      return out;
    });
  }

  winds(ft: number, t = this.now()) {
    return this.current("winds", t);
  }

  // ---- SIGMETs and AIRMETs ----
  sigAir(t = this.now()): SigAir[] | null {
    const cs = this.current("sigmet", t), ca = this.current("airmet", t);
    if (cs === null && ca === null) return null;
    const out: SigAir[] = [];
    if (ca !== null) out.push(...this.cached(`airm${Math.floor((ca - 2700) / 21600)}`, () => this.makeAirmets(ca)));
    if (cs !== null) out.push(...this.cached(`sigm${Math.floor((cs - 3300) / 3600)}`, () => this.makeSigmets(cs)));
    return out;
  }
  private vorRef(lat: number, lon: number): string {
    let best: any = null, bd = Infinity;
    for (const v of this.sys.db.vors) {
      if (v.type === "TACAN") continue;
      const d = Math.hypot((v.lat - lat) * 60, (v.lon - lon) * 60 * Math.cos(lat * D2R));
      if (d < bd) (bd = d), (best = v);
    }
    if (!best) return `${lat.toFixed(1)}N${(-lon).toFixed(1)}W`;
    const nm = Math.round(bd / 10) * 10;
    if (nm < 5) return best.id;
    const brg = (Math.atan2((lon - best.lon) * Math.cos(lat * D2R), lat - best.lat) / D2R + 360) % 360;
    const dirs = ["N", "NNE", "NE", "ENE", "E", "ESE", "SE", "SSE", "S", "SSW", "SW", "WSW", "W", "WNW", "NW", "NNW"];
    return `${nm}${dirs[Math.round(brg / 22.5) % 16]} ${best.id}`;
  }
  private frontLon(lat: number, t: number): number {
    // Longitude of the surface cold front at a latitude.
    const y = (lat - O_LAT) * KY;
    let lo = -900, hi = 900;
    for (let i = 0; i < 30; i++) {
      const mid = (lo + hi) / 2;
      if (this.model.front(mid, y, t).dcf > 0) hi = mid;
      else lo = mid;
    }
    return O_LON + lo / KX;
  }
  private makeAirmets(t: number): SigAir[] {
    const issue = Math.floor((t - 2700) / 21600) * 21600 + 2700;
    const until = issue + 6 * 3600;
    const z = (s: number) => fmtDdhhmm(s);
    const out: SigAir[] = [];
    const head = (series: string, upd: string) => `WAUS46 KKCI ${z(issue)}\n${series} WA ${z(issue)}\nAIRMET ${upd} VALID UNTIL ${z(until)}\n.`;
    const text = (pts: { lat: number; lon: number }[]) => "FROM " + pts.map((p) => this.vorRef(p.lat, p.lon)).concat(this.vorRef(pts[0].lat, pts[0].lon)).join(" TO ");
    // IFR: the rain band west of the Cascades, ahead of the front.
    const lats = [49.0, 48.0, 47.0, 46.0, 45.3];
    const west = lats.map((la) => Math.max(-124.9, this.frontLon(la, t) - 0.25));
    if (west.some((w) => w < -122.2)) {
      const pts = [...lats.map((la, i) => ({ lat: la, lon: Math.min(west[i], -122.4) })), ...lats.slice().reverse().map((la) => ({ lat: la, lon: -121.95 }))];
      out.push({ id: "SIERRA-IFR", kind: "IFR", label: "AIRMET - IFR", pts, issued: issue, until, text: `${head("SFOS", "SIERRA UPDT 2 FOR IFR AND MTN OBSCN")}\nAIRMET IFR...WA OR\n${text(pts)}\nCIG BLW 010/VIS BLW 3SM PCPN/BR. CONDS CONTG BYD ${z(until).slice(2, 4)}Z THRU ${pad2((new Date(until * 1000).getUTCHours() + 6) % 24)}Z.` });
    }
    const cas = [{ lat: 49.0, lon: -121.95 }, { lat: 49.0, lon: -120.55 }, { lat: 47.3, lon: -120.75 }, { lat: 45.6, lon: -121.25 }, { lat: 45.4, lon: -122.0 }, { lat: 46.9, lon: -121.95 }];
    out.push({ id: "SIERRA-MTN", kind: "MTN", label: "AIRMET - MTN OBSCN", pts: cas, issued: issue, until, text: `${head("SFOS", "SIERRA UPDT 2 FOR IFR AND MTN OBSCN")}\nAIRMET MTN OBSCN...WA OR\n${text(cas)}\nMTNS OBSC BY CLDS/PCPN/BR. CONDS CONTG BYD ${z(until).slice(2, 4)}Z THRU ${pad2((new Date(until * 1000).getUTCHours() + 6) % 24)}Z.` });
    const oly = [{ lat: 48.2, lon: -124.3 }, { lat: 48.2, lon: -123.0 }, { lat: 47.35, lon: -123.0 }, { lat: 47.35, lon: -124.3 }];
    out.push({ id: "SIERRA-MTN2", kind: "MTN", label: "AIRMET - MTN OBSCN", pts: oly, issued: issue, until, text: `${head("SFOS", "SIERRA UPDT 2 FOR IFR AND MTN OBSCN")}\nAIRMET MTN OBSCN...WA\n${text(oly)}\nMTNS OBSC BY CLDS/PCPN/BR. CONDS CONTG BYD ${z(until).slice(2, 4)}Z.` });
    // Zulu: icing between the freezing level and FL180 over the cloud shield.
    const f0 = Math.round(this.model.fzlFt(0, 0, t) / 1000) * 10;
    const fl = (v: number) => (v <= 0 ? "SFC" : pad3(v));
    const ice = [{ lat: 49.2, lon: Math.max(-127, this.frontLon(49, t) - 3) }, { lat: 49.2, lon: -120.3 }, { lat: 44.6, lon: -120.8 }, { lat: 44.6, lon: Math.max(-127, this.frontLon(44.6, t) - 3) }];
    out.push({ id: "ZULU-ICE", kind: "ICE", label: "AIRMET - ICING", pts: ice, issued: issue, until, text: `${head("SFOZ", "ZULU UPDT 2 FOR ICE AND FRZLVL")}\nAIRMET ICE...WA OR CSTL WTRS\n${text(ice)}\nMOD ICE BTN FRZLVL AND FL180. FRZLVL ${fl(f0 - 20)}-${fl(f0 + 20)}. CONDS CONTG BYD ${z(until).slice(2, 4)}Z.` });
    // Tango: mountain wave over the Cascades and east.
    const tb = [{ lat: 49.2, lon: -122.0 }, { lat: 49.2, lon: -117.0 }, { lat: 44.6, lon: -117.0 }, { lat: 44.6, lon: -122.2 }];
    out.push({ id: "TANGO-TURB", kind: "TURB", label: "AIRMET - TURBULENCE", pts: tb, issued: issue, until, text: `${head("SFOT", "TANGO UPDT 2 FOR TURB AND STG SFC WNDS")}\nAIRMET TURB...WA OR ID\n${text(tb)}\nMOD TURB BTN FL040 AND FL180. CONDS CONTG BYD ${z(until).slice(2, 4)}Z THRU ${pad2((new Date(until * 1000).getUTCHours() + 6) % 24)}Z.` });
    const sw = this.model.simWind();
    if (sw.kt >= 24) {
      const cst = [{ lat: 48.4, lon: -124.9 }, { lat: 48.4, lon: -123.9 }, { lat: 45.5, lon: -123.7 }, { lat: 45.5, lon: -124.5 }];
      out.push({ id: "TANGO-WND", kind: "WIND", label: "AIRMET - SFC WINDS", pts: cst, issued: issue, until, text: `${head("SFOT", "TANGO UPDT 2 FOR TURB AND STG SFC WNDS")}\nAIRMET STG SFC WNDS...WA OR CSTL WTRS\n${text(cst)}\nSUSTAINED SFC WINDS GTR THAN 30KT EXP. CONDS CONTG BYD ${z(until).slice(2, 4)}Z.` });
    }
    return out;
  }
  private makeSigmets(t: number): SigAir[] {
    const issue = Math.floor((t - 3300) / 3600) * 3600 + 3300;
    const strong = this.model.cells(issue).filter((c) => cellI(c, issue) >= 47).map((c) => ({ c, p: fromKm(...cellPos(c, issue)) })).filter((x) => x.p.lat < 49 && x.p.lat > 42 && x.p.lon > -128);
    // One area: the cells within 160 km of the strongest.
    strong.sort((a, b) => cellI(b.c, issue) - cellI(a.c, issue));
    const k0 = strong.length ? toKm(strong[0].p.lat, strong[0].p.lon) : [0, 0];
    for (let i = strong.length - 1; i > 0; i--) {
      const k = toKm(strong[i].p.lat, strong[i].p.lon);
      if (Math.hypot(k[0] - k0[0], k[1] - k0[1]) > 160) strong.splice(i, 1);
    }
    if (strong.length < 2) return [];
    // A hull around them, 20 km out.
    const pts: { lat: number; lon: number }[] = [];
    for (const s of strong) for (let a = 0; a < 360; a += 45) pts.push({ lat: s.p.lat + (20 / KY) * Math.cos(a * D2R), lon: s.p.lon + (20 / KX) * Math.sin(a * D2R) });
    const hull = convexHull(pts);
    const num = 10 + (Math.floor(issue / 3600) % 40);
    const mv = strong[0].c;
    const dir = Math.round(((Math.atan2(-mv.vx, -mv.vy) / D2R + 360) % 360) / 10) * 10;
    const kt = Math.round((Math.hypot(mv.vx, mv.vy) * 3600) / 1.852 / 5) * 5;
    const top = Math.max(...strong.map((s) => cellTop(s.c, issue)));
    const until = issue + 2 * 3600;
    const simple = hull.filter((_, i) => i % Math.max(1, Math.floor(hull.length / 5)) === 0).slice(0, 6);
    const from = simple.map((p) => this.vorRef(p.lat, p.lon)).join("-");
    const text = `CONVECTIVE SIGMET ${num}W\nVALID UNTIL ${pad2(new Date(until * 1000).getUTCHours())}55Z\nWA OR CSTL WTRS\nFROM ${from}\nAREA EMBD TS MOV FROM ${pad3(dir)}${pad2(kt)}KT. TOPS TO FL${pad3(Math.round(top / 1000) * 10)}.`;
    return [{ id: `CONV-${num}W`, kind: "CONV", label: `CONVECTIVE SIGMET ${num}W`, pts: hull, issued: issue, until, text }];
  }

  // ---- TFRs (daily) ----
  tfrs(t = this.now()): Tfr[] | null {
    const c = this.current("tfr", t);
    if (c === null) return null;
    const day = Math.floor(c / 86400);
    return this.cached(`tfr${day}`, () => {
      const d0 = day * 86400;
      const list: Tfr[] = [];
      const date = (s: number) => {
        const d = new Date(s * 1000);
        return `${d.getUTCMonth() + 1}/${d.getUTCDate()}/${d.getUTCFullYear()} ${pad2(d.getUTCHours())}:${pad2(d.getUTCMinutes())} UTC`;
      };
      const ymdhm = (s: number) => {
        const d = new Date(s * 1000);
        return `${String(d.getUTCFullYear()).slice(2)}${pad2(d.getUTCMonth() + 1)}${pad2(d.getUTCDate())}${pad2(d.getUTCHours())}${pad2(d.getUTCMinutes())}`;
      };
      // Flood relief over the Chehalis River basin (December floods).
      {
        const start = d0 - 86400 + 16.5 * 3600, end = d0 + 86400 + 3 * 3600;
        const id = `${(day % 9) + 1}/${4000 + (day % 997)}`;
        list.push({
          id, type: "Hazards", lat: 46.66, lon: -122.96, rings: [{ nm: 5, floor: "Surface", ceil: "3000" }], start, end,
          text: `TFR ID: ${id}\nLocation: CHEHALIS, WA\nActive: ${date(start)}\nExpire: ${date(end)}\n!FDC ${id} ZSE WA..AIRSPACE CHEHALIS, WA..TEMPORARY FLIGHT RESTRICTIONS WI AN AREA DEFINED AS 5NM RADIUS OF 464000N1225736W (OLM160022.3) SFC-3000FT. TO PROVIDE A SAFE ENVIRONMENT FOR FLOOD RELIEF ACTIVITIES PURSUANT TO 14 CFR SECTION 91.137(A)(2). ${ymdhm(start)}-${ymdhm(end)}`,
        });
      }
      // A VIP movement at Spokane.
      {
        const start = d0 + 15 * 3600, end = d0 + 22 * 3600;
        const id = `${(day % 9) + 1}/${2100 + (day % 89)}`;
        list.push({
          id, type: "VIP", lat: 47.62, lon: -117.53, rings: [{ nm: 10, floor: "Surface", ceil: "17999" }, { nm: 30, floor: "Surface", ceil: "17999" }], start, end,
          text: `TFR ID: ${id}\nLocation: SPOKANE, WA\nActive: ${date(start)}\nExpire: ${date(end)}\n!FDC ${id} ZSE WA..AIRSPACE SPOKANE, WA..TEMPORARY FLIGHT RESTRICTIONS. PURSUANT TO 49 USC 40103(B), THE FAA CLASSIFIES THE AIRSPACE DEFINED IN THIS NOTAM AS 'NATIONAL DEFENSE AIRSPACE'. 10NM INNER CORE AND 30NM OUTER RING OF 473711N1173158W (GEG) SFC-17999FT MSL. VIP MOVEMENT. ${ymdhm(start)}-${ymdhm(end)}`,
        });
      }
      return list;
    }).map((x: Tfr) => ({ ...x, summary: [`TFR: ${x.type}`, dateStr(x.start), dateStr(x.end), `${x.rings[0].floor} to ${x.rings[x.rings.length - 1].ceil}ft msl`] }));
  }

  // ---- PIREPs and AIREPs ----
  pireps(t = this.now()): Pirep[] | null {
    const c = this.current("pirep", t);
    if (c === null) return null;
    return this.cached(`pirep${c}`, () => {
      const out: Pirep[] = [];
      for (let k = Math.floor((c - 5400) / 600); k <= Math.floor(c / 600); k++) {
        const r = rng(k * 131 + 7);
        const n = r() < 0.55 ? 1 : r() < 0.6 ? 2 : 0;
        for (let i = 0; i < n; i++) {
          const time = k * 600 + r() * 600;
          if (time > c || c - time > 5400) continue;
          const p = this.makePirep(time, r);
          if (p) out.push(p);
        }
      }
      const ca = this.current("airep", t);
      if (ca !== null)
        for (let k = Math.floor((ca - 5400) / 900); k <= Math.floor(ca / 900); k++) {
          const r = rng(k * 733 + 19);
          const time = k * 900 + r() * 900;
          if (time > ca || ca - time > 5400) continue;
          out.push(this.makeAirep(time, r));
        }
      return out;
    });
  }
  private makePirep(time: number, r: () => number): Pirep | null {
    const types: [string, number, number][] = [["C172", 3000, 9000], ["PA28", 3000, 8000], ["DA40", 3000, 10000], ["SR22", 6000, 14000], ["PC12", 12000, 24000], ["BE20", 10000, 24000], ["DH8D", 8000, 22000], ["E75L", 10000, 30000], ["B738", 12000, 34000], ["C208", 4000, 12000]];
    const [tp, lo, hi] = types[Math.floor(r() * types.length)];
    const lat = 45.4 + r() * 3.6, lon = -124.4 + r() * 4.6;
    const ft = Math.round((lo + r() * (hi - lo)) / 1000) * 1000;
    const m = this.model;
    const [x, y] = toKm(lat, lon);
    const f = m.front(x, y, time);
    const fz = m.fzlFt(x, y, time, f);
    const top = m.cloudTopFt(x, y, time);
    const w = m.windAt(lat, lon, ft, time);
    const ta = Math.round(w.tempC);
    const wet = clamp(m.strat(x, y, f) / 30, 0, 1);
    let ic = "", tb = "", urgent = false;
    if (top > ft && ft > fz && ft < fz + 9000) {
      const s = wet + r() * 0.5;
      ic = s > 1.2 ? "SEV RIME" : s > 0.75 ? "MOD RIME" : s > 0.5 ? "LGT-MOD RIME" : "LGT RIME";
      if (s > 1.2) urgent = true;
    }
    const overMtn = lon > -122.0 && lon < -120.6;
    if (overMtn || r() < 0.35) {
      const s = (overMtn ? 0.5 : 0) + r() * 0.7;
      tb = s > 1.12 ? "SEV" : s > 0.75 ? "MOD" : s > 0.5 ? "LGT-MOD" : "LGT";
      if (s > 1.12) urgent = true;
    }
    const base = Math.max(500, Math.round((fz * 0.35 + r() * 2000) / 100) * 100);
    const sk = top > 0 ? `${top > ft ? "OVC" : "BKN"}${pad3(Math.round(base / 100))}-TOP${pad3(Math.round(top / 100))}` : "SKC";
    const ref = this.vorRef(lat, lon).split(" ");
    const vor = this.sys.db.vors.find((v) => v.id === (ref[1] ?? ref[0]));
    let ov = ref[1] ?? ref[0];
    if (vor) {
      const d = Math.hypot((lat - vor.lat) * 60, (lon - vor.lon) * 60 * Math.cos(lat * D2R));
      const brg = (Math.atan2((lon - vor.lon) * Math.cos(lat * D2R), lat - vor.lat) / D2R - (vor.var ?? 15) + 720) % 360;
      ov = `${vor.id}${pad3(Math.round(brg) || 360)}${pad3(Math.round(d))}`;
    }
    const tm = new Date(time * 1000);
    const hhmm = `${pad2(tm.getUTCHours())}${pad2(tm.getUTCMinutes())}`;
    const station = vor?.id ?? "SEA";
    const parts = [`${station} ${urgent ? "UUA" : "UA"}`, `/OV ${ov}`, `/TM ${hhmm}`, `/FL${pad3(ft / 100)}`, `/TP ${tp}`, `/SK ${sk}`, `/TA ${ta < 0 ? "M" + pad2(-ta) : pad2(ta)}`];
    if (ic) parts.push(`/IC ${ic}`);
    if (tb) parts.push(`/TB ${tb}${tb !== "LGT" && overMtn ? " MTN WAVE" : ""}`);
    if (!ic && !tb) parts.push(`/WV ${pad3(Math.round(w.fromTrue / 10) * 10 || 360)}${pad3(Math.round(w.kt))}KT`);
    const decoded = [`TIME: ${pad2(tm.getUTCHours())}:${pad2(tm.getUTCMinutes())}UTC`, `ALTITUDE: ${ft}FT`];
    if (tb) decoded.push("TURBULENCE:", tbWord(tb));
    if (ic) decoded.push("ICING:", icWord(ic));
    decoded.push(`TEMPERATURE: ${ta}°C`, `AIRCRAFT: ${tp}`);
    const summary = `${urgent ? "URGENT " : ""}PIREP ${hhmm}Z ${ft}FT ${tb ? "TB " + tb : ""}${ic ? (tb ? " " : "") + "IC " + ic : ""}`.trim();
    return { lat, lon, time, urgent, airep: false, raw: parts.join(""), decoded, summary };
  }
  private makeAirep(time: number, r: () => number): Pirep {
    const lat = 44 + r() * 7, lon = -129 + r() * 12;
    const ft = (30 + Math.floor(r() * 10)) * 1000;
    const w = this.model.windAt(lat, lon, ft, time);
    const tm = new Date(time * 1000);
    const hhmm = `${pad2(tm.getUTCHours())}${pad2(tm.getUTCMinutes())}`;
    const call = ["ASA", "UAL", "DAL", "AAL", "SWA", "ACA", "WJA", "FDX", "UPS"][Math.floor(r() * 9)] + (100 + Math.floor(r() * 899));
    const ll = `${pad2(Math.floor(lat))}${pad2(Math.round((lat % 1) * 60))}N${pad3(Math.floor(-lon))}${pad2(Math.round((-lon % 1) * 60))}W`;
    const tb = r() < 0.4 ? " TB LGT" : r() < 0.2 ? " TB MOD" : "";
    const raw = `ARP ${call} ${ll} ${hhmm} F${pad3(ft / 100)} MS${pad2(Math.round(-w.tempC))} ${pad3(Math.round(w.fromTrue / 10) * 10 || 360)}/${pad3(Math.round(w.kt))}${tb}`;
    return { lat, lon, time, urgent: false, airep: true, raw, decoded: [`TIME: ${pad2(tm.getUTCHours())}:${pad2(tm.getUTCMinutes())}UTC`, `ALTITUDE: ${ft}FT`, `AIRCRAFT: ${call}`, `WIND: ${pad3(Math.round(w.fromTrue))}° ${Math.round(w.kt)}KT`, `TEMPERATURE: ${Math.round(w.tempC)}°C`], summary: `AIREP ${hhmm}Z FL${pad3(ft / 100)}${tb}` };
  }

  // ---- County warnings: flood warnings under the long rain ----
  counties(t = this.now()): County[] | null {
    const c = this.current("county", t);
    if (c === null) return null;
    return this.cached(`cty${Math.floor(c / 300)}`, () => {
      const out: County[] = [];
      for (const [name, lat, lon] of COUNTIES) {
        const [x, y] = toKm(lat, lon);
        const f = this.model.front(x, y, c);
        // Rain has fallen for hours: from about 3 h before the front until 2 h after it passes.
        const h = hash(hashStr(name), 0, 0, 5);
        if (f.dcf < 140 + h * 60 && f.dcf > -80 && h > 0.25) out.push({ name, lat, lon, kind: "FLOOD" });
      }
      // A severe thunderstorm warning where a strong cell crosses the coast.
      for (const cell of this.model.cells(c)) {
        if (cellI(cell, c) < 52) continue;
        const p = fromKm(...cellPos(cell, c));
        const near = COUNTIES.find(([, a, b]) => Math.abs(a - p.lat) < 0.3 && Math.abs(b - p.lon) < 0.4);
        if (near && !out.some((o) => o.name === near[0] && o.kind === "TSTORM")) out.push({ name: near[0], lat: p.lat, lon: p.lon, kind: "TSTORM" });
      }
      return out;
    });
  }

  // ---- Surface analysis and city forecasts ----
  sfc(hours: number, t = this.now()): Sfc | null {
    const c = this.current("sfc", t);
    if (c === null) return null;
    // The current analysis is hourly [EST]; the forecasts from the 3-hourly synoptic time.
    const valid = hours ? Math.floor(c / 10800) * 10800 + hours * 3600 : Math.floor(c / 3600) * 3600;
    return this.cached(`sfc${valid}`, () => {
      const dt = valid - this.model.epoch;
      const mv = (p: [number, number][]) => p.map(([x, y]) => fromKm(x + VX * dt, y + VY * dt));
      const slp = this.model.slpHpa();
      return {
        fronts: [
          { kind: "COLD" as const, pts: this.model.coldFrontKm(valid).map(([x, y]) => fromKm(x, y)) },
          { kind: "WARM" as const, pts: mv(WARM) },
          { kind: "OCCL" as const, pts: mv(OCCL) },
          { kind: "TROUGH" as const, pts: mv(TROUGH) },
        ],
        centers: [
          { kind: "L" as const, ...fromKm(LOW[0] + VX * dt, LOW[1] + VY * dt), mb: Math.round(slp - 28) },
          { kind: "H" as const, ...fromKm(HIGH[0] + VX * dt * 0.4, HIGH[1] + VY * dt * 0.4), mb: Math.round(slp + 14) },
          { kind: "H" as const, ...fromKm(HIGH2[0] + VX * dt * 0.6, HIGH2[1] + VY * dt * 0.6), mb: Math.round(slp + 18) },
        ],
      };
    });
  }
  cities(hours: number, t = this.now()): City[] | null {
    const c = this.current("city", t);
    if (c === null) return null;
    const valid = Math.floor(c / 10800) * 10800 + hours * 3600;
    return this.cached(`city${valid}`, () =>
      CITIES.map(([name, lat, lon]) => {
        const m = this.model;
        const [x, y] = toKm(lat, lon);
        const f = m.front(x, y, valid);
        const z = m.dbz(x, y, valid).dbz;
        const elev = m.groundFt(lat, lon);
        const T = m.tempC(elev, f);
        const cell = m.cells(valid).some((cc) => cellI(cc, valid) > 45 && Math.hypot(...(cellPos(cc, valid).map((v, i) => v - [x, y][i]) as [number, number])) < 60);
        let icon: City["icon"] = "CLOUDY";
        if (cell && f.dcf < 0) icon = "TSTORM";
        else if (z > 15 || (f.dcf > 0 && f.dcf < 160 && f.dwf < 100)) icon = T < 1 ? "SNOW" : "RAIN";
        else if (f.dcf < -150 || f.dcf > 400) icon = hash(hashStr(name), Math.floor(valid / 10800), 0, 3) > 0.5 ? "PARTLY" : "SUNNY";
        else if (m.simWind().kt > 28) icon = "WINDY";
        return { name, lat, lon, icon, hi: Math.round(c2f(T + 3)), lo: Math.round(c2f(T - 4)) };
      }),
    );
  }
}

export function greyOf(ft: number): number {
  return Math.round(60 + clamp((ft - 5000) / 65000, 0, 1) * 195);
}
const c2f = (c: number) => (c * 9) / 5 + 32;
export const pad2 = (n: number) => String(Math.max(0, Math.round(n))).padStart(2, "0");
export const pad3 = (n: number) => String(Math.max(0, Math.round(n))).padStart(3, "0");
export function fmtDdhhmm(s: number) {
  const d = new Date(s * 1000);
  return `${pad2(d.getUTCDate())}${pad2(d.getUTCHours())}${pad2(d.getUTCMinutes())}`;
}
function dateStr(s: number) {
  const d = new Date(s * 1000);
  return `${d.getUTCMonth() + 1}/${d.getUTCDate()}/${d.getUTCFullYear()} ${pad2(d.getUTCHours())}:${pad2(d.getUTCMinutes())} UTC`;
}
function tbWord(s: string) {
  return s.replace("LGT-MOD", "LIGHT TO MODERATE").replace("LGT", "LIGHT").replace("MOD", "MODERATE").replace("SEV", "SEVERE");
}
function icWord(s: string) {
  return tbWord(s).replace("RIME", "RIME");
}
function convexHull(p: { lat: number; lon: number }[]) {
  const pts = p.slice().sort((a, b) => a.lon - b.lon || a.lat - b.lat);
  const cross = (o: any, a: any, b: any) => (a.lon - o.lon) * (b.lat - o.lat) - (a.lat - o.lat) * (b.lon - o.lon);
  const lower: any[] = [], upper: any[] = [];
  for (const q of pts) {
    while (lower.length >= 2 && cross(lower[lower.length - 2], lower[lower.length - 1], q) <= 0) lower.pop();
    lower.push(q);
  }
  for (const q of pts.reverse()) {
    while (upper.length >= 2 && cross(upper[upper.length - 2], upper[upper.length - 1], q) <= 0) upper.pop();
    upper.push(q);
  }
  return lower.slice(0, -1).concat(upper.slice(0, -1));
}
export { flightCategory, smooth };
