// Great-circle navigation on a sphere, as a GPS navigator does it. Angles in degrees, distances in
// nautical miles unless named otherwise.
export const DEG = Math.PI / 180;
export const EARTH_NM = 3440.065;
export const FT_PER_NM = 6076.115;
export const M_PER_FT = 0.3048;

export interface LatLon {
  lat: number;
  lon: number;
}

export const norm360 = (a: number) => ((a % 360) + 360) % 360;
export const norm180 = (a: number) => {
  const x = norm360(a);
  return x > 180 ? x - 360 : x;
};
export const clamp = (v: number, lo: number, hi: number) => (v < lo ? lo : v > hi ? hi : v);
export const lerp = (a: number, b: number, t: number) => a + (b - a) * t;

export function distance(a: LatLon, b: LatLon): number {
  const p1 = a.lat * DEG, p2 = b.lat * DEG;
  const dp = p2 - p1, dl = (b.lon - a.lon) * DEG;
  const h = Math.sin(dp / 2) ** 2 + Math.cos(p1) * Math.cos(p2) * Math.sin(dl / 2) ** 2;
  return 2 * EARTH_NM * Math.asin(Math.min(1, Math.sqrt(h)));
}

// Initial true bearing from a to b.
export function bearing(a: LatLon, b: LatLon): number {
  const p1 = a.lat * DEG, p2 = b.lat * DEG, dl = (b.lon - a.lon) * DEG;
  const y = Math.sin(dl) * Math.cos(p2);
  const x = Math.cos(p1) * Math.sin(p2) - Math.sin(p1) * Math.cos(p2) * Math.cos(dl);
  return norm360(Math.atan2(y, x) / DEG);
}

export function destination(a: LatLon, bearingDeg: number, nm: number): LatLon {
  const d = nm / EARTH_NM, t = bearingDeg * DEG, p1 = a.lat * DEG, l1 = a.lon * DEG;
  const p2 = Math.asin(Math.sin(p1) * Math.cos(d) + Math.cos(p1) * Math.sin(d) * Math.cos(t));
  const l2 = l1 + Math.atan2(Math.sin(t) * Math.sin(d) * Math.cos(p1), Math.cos(d) - Math.sin(p1) * Math.sin(p2));
  return { lat: p2 / DEG, lon: norm180(l2 / DEG) };
}

// Signed cross-track distance of p from the great circle a->b, NM, right of course positive.
export function crossTrack(a: LatLon, b: LatLon, p: LatLon): number {
  const d13 = distance(a, p) / EARTH_NM;
  const t13 = bearing(a, p) * DEG, t12 = bearing(a, b) * DEG;
  return Math.asin(Math.sin(d13) * Math.sin(t13 - t12)) * EARTH_NM;
}

// Distance along the great circle a->b to the point abeam p, NM.
export function alongTrack(a: LatLon, b: LatLon, p: LatLon): number {
  const d13 = distance(a, p) / EARTH_NM;
  const xt = crossTrack(a, b, p) / EARTH_NM;
  const v = Math.cos(d13) / Math.cos(xt);
  const at = Math.acos(clamp(v, -1, 1)) * EARTH_NM;
  const t13 = bearing(a, p), t12 = bearing(a, b);
  return Math.abs(norm180(t13 - t12)) > 90 ? -at : at;
}

// The intersection of two radials (true), or null.
export function intersect(a: LatLon, ta: number, b: LatLon, tb: number): LatLon | null {
  const p1 = a.lat * DEG, l1 = a.lon * DEG, p2 = b.lat * DEG, l2 = b.lon * DEG;
  const t13 = ta * DEG, t23 = tb * DEG;
  const dp = p2 - p1, dl = l2 - l1;
  const d12 = 2 * Math.asin(Math.sqrt(Math.sin(dp / 2) ** 2 + Math.cos(p1) * Math.cos(p2) * Math.sin(dl / 2) ** 2));
  if (Math.abs(d12) < 1e-12) return { ...a };
  const cosA = (Math.sin(p2) - Math.sin(p1) * Math.cos(d12)) / (Math.sin(d12) * Math.cos(p1));
  const cosB = (Math.sin(p1) - Math.sin(p2) * Math.cos(d12)) / (Math.sin(d12) * Math.cos(p2));
  const ta2 = Math.acos(clamp(cosA, -1, 1)), tb2 = Math.acos(clamp(cosB, -1, 1));
  const t12 = Math.sin(l2 - l1) > 0 ? ta2 : 2 * Math.PI - ta2;
  const t21 = Math.sin(l2 - l1) > 0 ? 2 * Math.PI - tb2 : tb2;
  const a1 = t13 - t12, a2 = t21 - t23;
  if (Math.sin(a1) === 0 && Math.sin(a2) === 0) return null;
  if (Math.sin(a1) * Math.sin(a2) < 0) return null;
  const a3 = Math.acos(-Math.cos(a1) * Math.cos(a2) + Math.sin(a1) * Math.sin(a2) * Math.cos(d12));
  const d13 = Math.atan2(Math.sin(d12) * Math.sin(a1) * Math.sin(a2), Math.cos(a2) + Math.cos(a1) * Math.cos(a3));
  const p3 = Math.asin(Math.sin(p1) * Math.cos(d13) + Math.cos(p1) * Math.sin(d13) * Math.cos(t13));
  const l3 = l1 + Math.atan2(Math.sin(t13) * Math.sin(d13) * Math.cos(p1), Math.cos(d13) - Math.sin(p1) * Math.sin(p3));
  return { lat: p3 / DEG, lon: norm180(l3 / DEG) };
}

// A flat projection about a centre, NM east and north. Good to a few tenths of a percent within
// 200 NM, which is the map's whole reach.
export class Projection {
  cosLat: number;
  constructor(public center: LatLon) {
    this.cosLat = Math.cos(center.lat * DEG);
  }
  toXY(p: LatLon): [number, number] {
    return [norm180(p.lon - this.center.lon) * 60 * this.cosLat, (p.lat - this.center.lat) * 60];
  }
  toLatLon(x: number, y: number): LatLon {
    return { lat: this.center.lat + y / 60, lon: norm180(this.center.lon + x / (60 * this.cosLat)) };
  }
}

// Formatting the way the G1000 prints numbers.
export const pad = (n: number, width: number, ch = "0") => String(n).padStart(width, ch);
export function fmtCourse(deg: number): string {
  let v = Math.round(norm360(deg));
  if (v === 0) v = 360;
  return pad(v, 3) + "°";
}
export function fmtLat(lat: number): string {
  const h = lat >= 0 ? "N" : "S", a = Math.abs(lat), d = Math.floor(a), m = (a - d) * 60;
  return `${h} ${pad(d, 2)}°${m.toFixed(2).padStart(5, "0")}'`;
}
export function fmtLon(lon: number): string {
  const h = lon >= 0 ? "E" : "W", a = Math.abs(lon), d = Math.floor(a), m = (a - d) * 60;
  return `${h}${pad(d, 3)}°${m.toFixed(2).padStart(5, "0")}'`;
}
export function fmtDist(nm: number): string {
  if (!isFinite(nm)) return "____";
  if (nm < 10) return nm.toFixed(1);
  if (nm < 1000) return Math.round(nm).toString();
  return Math.round(nm).toString();
}
export function fmtTime(seconds: number, style: "hms" | "ms" | "hm" = "hms"): string {
  if (!isFinite(seconds) || seconds < 0) return "__:__";
  const s = Math.round(seconds);
  const h = Math.floor(s / 3600), m = Math.floor((s % 3600) / 60), sec = s % 60;
  if (style === "ms") return `${pad(Math.floor(s / 60), 2)}:${pad(sec, 2)}`;
  if (style === "hm") return `${pad(h, 2)}:${pad(m, 2)}`;
  return `${pad(h, 2)}:${pad(m, 2)}:${pad(sec, 2)}`;
}
// ETE as the G1000 shows it: mm:ss under an hour, hh:mm above.
export function fmtEte(seconds: number): string {
  if (!isFinite(seconds) || seconds < 0 || seconds > 359999) return "__:__";
  return seconds < 3600 ? fmtTime(seconds, "ms") : fmtTime(seconds, "hm");
}
