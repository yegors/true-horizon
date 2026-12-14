// Path geometry for the FMS: legs become polylines of [lat, lon] points (great circles densified, arcs
// sampled), and the guidance projects the aircraft onto them. A path is followed by distance along it,
// so arcs, holds and procedure turns are flown the same way as straight legs.
import { LatLon, DEG, destination, distance, bearing, norm180, norm360, clamp } from "../nav/geo";

export type Pt = [number, number]; // lat, lon

export const ll = (p: Pt): LatLon => ({ lat: p[0], lon: p[1] });
export const pt = (p: LatLon): Pt => [p.lat, p.lon];

// A great circle from a to b, a point every `step` NM.
export function gcPoints(a: LatLon, b: LatLon, step = 8): Pt[] {
  const d = distance(a, b);
  const n = Math.max(1, Math.ceil(d / step));
  const out: Pt[] = [pt(a)];
  if (n > 1) {
    const brg = bearing(a, b);
    for (let i = 1; i < n; i++) {
      // Re-aim at b from each point so the polyline stays on the great circle.
      const prev = ll(out[out.length - 1]);
      const left = d * (1 - (i - 1) / n);
      void brg;
      out.push(pt(destination(prev, bearing(prev, b), left / (n - i + 1))));
    }
  }
  out.push(pt(b));
  return out;
}

// An arc about c of radius r NM from bearing b0 to b1 (true, from the centre), turning "L" or "R".
export function arcPoints(c: LatLon, r: number, b0: number, b1: number, dir: "L" | "R", stepDeg = 4): Pt[] {
  let sweep = dir === "R" ? norm360(b1 - b0) : -norm360(b0 - b1);
  if (Math.abs(sweep) < 1e-6) sweep = 0;
  const n = Math.max(1, Math.ceil(Math.abs(sweep) / stepDeg));
  const out: Pt[] = [];
  for (let i = 0; i <= n; i++) out.push(pt(destination(c, b0 + (sweep * i) / n, r)));
  return out;
}

export function polyLength(pts: Pt[]): number {
  let s = 0;
  for (let i = 1; i < pts.length; i++) s += distance(ll(pts[i - 1]), ll(pts[i]));
  return s;
}

// Cumulative distances along a polyline.
export function cumulative(pts: Pt[]): number[] {
  const c = [0];
  for (let i = 1; i < pts.length; i++) c.push(c[i - 1] + distance(ll(pts[i - 1]), ll(pts[i])));
  return c;
}

// The point and the true track at distance s along the path (clamped to its ends).
export function pointAt(pts: Pt[], cum: number[], s: number): { p: LatLon; trk: number } {
  if (pts.length === 1) return { p: ll(pts[0]), trk: 0 };
  s = clamp(s, 0, cum[cum.length - 1]);
  let i = 1;
  while (i < cum.length - 1 && cum[i] < s) i++;
  const a = ll(pts[i - 1]), b = ll(pts[i]);
  const segLen = cum[i] - cum[i - 1];
  const t = segLen > 1e-9 ? (s - cum[i - 1]) / segLen : 0;
  const trk = segLen > 1e-9 ? bearing(a, b) : 0;
  return { p: segLen > 1e-9 ? destination(a, trk, segLen * t) : a, trk };
}

// The part of a path between s0 and s1.
export function slice(pts: Pt[], cum: number[], s0: number, s1: number): Pt[] {
  if (pts.length < 2) return pts.slice();
  const total = cum[cum.length - 1];
  s0 = clamp(s0, 0, total);
  s1 = clamp(s1, 0, total);
  if (s1 <= s0) return [pt(pointAt(pts, cum, s0).p)];
  const out: Pt[] = [pt(pointAt(pts, cum, s0).p)];
  for (let i = 1; i < pts.length - 1; i++) if (cum[i] > s0 && cum[i] < s1) out.push(pts[i]);
  out.push(pt(pointAt(pts, cum, s1).p));
  return out;
}

// A flat frame about a point, NM east and north: accurate to well under a tenth of a mile within the
// distances a projection is used for here (the neighbourhood of the aircraft or of a fix).
export class Local {
  cosLat: number;
  constructor(public c: LatLon) {
    this.cosLat = Math.cos(c.lat * DEG);
  }
  xy(p: LatLon | Pt): [number, number] {
    const lat = Array.isArray(p) ? p[0] : p.lat, lon = Array.isArray(p) ? p[1] : p.lon;
    return [norm180(lon - this.c.lon) * 60 * this.cosLat, (lat - this.c.lat) * 60];
  }
  ll(x: number, y: number): LatLon {
    return { lat: this.c.lat + y / 60, lon: norm180(this.c.lon + x / (60 * this.cosLat)) };
  }
}

export interface Projection {
  s: number; // distance along the path of the closest point
  xtk: number; // NM, + = the aircraft is right of the path
  trk: number; // true track of the path there
  dist: number; // NM from the aircraft to the path
}

// The closest point of the path to p, searched between distances sMin and sMax along it (the window
// keeps a hold's outbound and inbound legs, or a procedure turn's, apart).
export function project(pts: Pt[], cum: number[], p: LatLon, sMin = -Infinity, sMax = Infinity): Projection {
  const L = new Local(p);
  let best: Projection = { s: 0, xtk: 0, trk: 0, dist: Infinity };
  if (pts.length === 1) {
    const d = distance(p, ll(pts[0]));
    return { s: 0, xtk: 0, trk: bearing(ll(pts[0]), p), dist: d };
  }
  for (let i = 1; i < pts.length; i++) {
    if (cum[i] < sMin || cum[i - 1] > sMax) continue;
    const [ax, ay] = L.xy(pts[i - 1]), [bx, by] = L.xy(pts[i]);
    const dx = bx - ax, dy = by - ay;
    const len2 = dx * dx + dy * dy;
    // A zero-length segment (a repeated point where a turn arc meets its leg) has no direction:
    // it would give a cross-track of zero and hide the real distance off the path.
    if (len2 <= 1e-12) continue;
    let t = (-ax * dx - ay * dy) / len2;
    const segLen = cum[i] - cum[i - 1];
    // Respect the window inside the segment too.
    const tMin = segLen > 0 ? (sMin - cum[i - 1]) / segLen : 0, tMax = segLen > 0 ? (sMax - cum[i - 1]) / segLen : 1;
    t = clamp(t, Math.max(0, tMin), Math.min(1, tMax));
    const qx = ax + dx * t, qy = ay + dy * t;
    const d = Math.hypot(qx, qy);
    if (d < best.dist - 1e-9) {
      const trk = norm360(Math.atan2(dx, dy) / DEG);
      // Cross product: + when the aircraft (origin) is right of the segment direction.
      const cross = dx * (0 - ay) - dy * (0 - ax);
      best = { s: cum[i - 1] + segLen * t, xtk: len2 > 1e-12 ? (-cross / Math.sqrt(len2)) * 1 : 0, trk, dist: d };
      // Points before the start or past the end of the whole path keep their along-track sign.
    }
  }
  if (!isFinite(best.dist)) {
    const d = distance(p, ll(pts[0]));
    return { s: 0, xtk: 0, trk: bearing(ll(pts[0]), p), dist: d };
  }
  // Extend beyond the ends: along-track before 0 or past the end on the first/last segment's line
  // (the first and last segments with a length).
  const n = pts.length;
  let i0 = 0, i1 = n - 1;
  while (i0 < n - 2 && cum[i0 + 1] - cum[i0] < 1e-9) i0++;
  while (i1 > 1 && cum[i1] - cum[i1 - 1] < 1e-9) i1--;
  if (best.s <= cum[i0] + 1e-9 && sMin <= cum[i0]) {
    // Before the start the line runs back along the path's general direction (a chord of up to 5 NM),
    // not its first short segment: a leg activated far off course often begins with the turn arc
    // from the leg before, whose first piece points elsewhere.
    let j = i0 + 1;
    while (j < n - 1 && cum[j] - cum[i0] < 5) j++;
    const [ax, ay] = L.xy(pts[i0]), [bx, by] = L.xy(pts[j]);
    const dx = bx - ax, dy = by - ay, len = Math.hypot(dx, dy);
    if (len > 1e-9) {
      const along = (-ax * dx - ay * dy) / len;
      if (along < 0) {
        best.s = cum[i0] + along;
        const cross = dx * (0 - ay) - dy * (0 - ax);
        best.xtk = -cross / len;
        best.trk = norm360(Math.atan2(dx, dy) / DEG);
      }
    }
  } else if (best.s >= cum[i1] - 1e-9 && sMax >= cum[i1]) {
    const [ax, ay] = L.xy(pts[i1 - 1]), [bx, by] = L.xy(pts[i1]);
    const dx = bx - ax, dy = by - ay, len = Math.hypot(dx, dy);
    if (len > 1e-9) {
      const along = ((0 - bx) * dx + (0 - by) * dy) / len;
      if (along > 0) {
        best.s = cum[i1] + along;
        const cross = dx * (0 - ay) - dy * (0 - ax);
        best.xtk = -cross / len;
      }
    }
  }
  return best;
}

// Signed curvature (1/NM, + turning right) of the path around s, from the track change over a span.
export function curvatureAt(pts: Pt[], cum: number[], s: number, span = 0.3): number {
  const total = cum[cum.length - 1];
  if (total <= 0 || pts.length < 3) return 0;
  const a = clamp(s - span / 2, 0, total), b = clamp(s + span / 2, 0, total);
  if (b - a < 0.05) return 0;
  const t0 = pointAt(pts, cum, a).trk, t1 = pointAt(pts, cum, b).trk;
  return (norm180(t1 - t0) * DEG) / (b - a);
}

// The bank the system plans its turns for at a ground speed: a standard-rate turn (3 deg/s), so the
// turn anticipation grows with speed, between 10 deg (slow) and 25 deg (the autopilot's GPS roll limit).
// The guide's "normal 15 deg" is the standard rate near 100 kt; the system can roll further (to 30 deg)
// to hold a path it has fallen behind. [EST] standard rate as the law.
export function turnBank(gsKt: number): number {
  const v = Math.max(gsKt, 1) * 1.68781; // ft/s
  const std = Math.atan((v * 3 * DEG) / 32.174) / DEG;
  return clamp(std, 10, 25);
}
// Holds are flown at standard rate or 25 deg, whichever is less (as the holding procedures prescribe).
export function holdBank(gsKt: number): number {
  return Math.min(25, turnBank(gsKt));
}

// Turn radius (NM) for a ground speed (kt) and bank (deg).
export function turnRadius(gsKt: number, bankDeg: number): number {
  const v = gsKt * 1.68781; // ft/s
  return (v * v) / (32.174 * Math.tan(bankDeg * DEG)) / 6076.115;
}

// The fly-by turn at a fix between an inbound track t1 and an outbound track t2 (true): where it
// starts and ends (distance d before and after the fix), its centre and the bisector point.
export interface Turn {
  d: number; // lead distance, NM
  r: number;
  delta: number; // signed course change, + right
  a: LatLon; // turn start, on the inbound leg
  b: LatLon; // turn end, on the outbound leg
  arc: Pt[]; // a .. b
  mid: number; // index distance of the bisector along arc (NM from a)
}
export function flyByTurn(fix: LatLon, t1: number, t2: number, r: number, maxD: number): Turn | null {
  const delta = norm180(t2 - t1);
  if (Math.abs(delta) < 2 || Math.abs(delta) > 135) return null;
  let d = r * Math.tan((Math.abs(delta) * DEG) / 2);
  if (d > maxD) {
    d = Math.max(0, maxD);
    r = d / Math.tan((Math.abs(delta) * DEG) / 2);
  }
  if (d < 0.01) return null;
  const a = destination(fix, t1 + 180, d);
  const b = destination(fix, t2, d);
  const side = delta > 0 ? 90 : -90;
  const c = destination(a, t1 + side, r);
  const arc = arcPoints(c, r, bearing(c, a), bearing(c, b), delta > 0 ? "R" : "L", 3);
  const len = polyLength(arc);
  return { d, r, delta, a, b, arc, mid: len / 2 };
}

// The intersection of a ray (point, true bearing) with the line through q along course c (either way),
// ahead of the ray's start; null when they do not meet within `maxNm`.
export function rayLine(p: LatLon, brg: number, q: LatLon, c: number, maxNm = 60): LatLon | null {
  const L = new Local(p);
  const [qx, qy] = L.xy(q);
  const dx = Math.sin(brg * DEG), dy = Math.cos(brg * DEG);
  const ex = Math.sin(c * DEG), ey = Math.cos(c * DEG);
  const den = dx * ey - dy * ex;
  if (Math.abs(den) < 1e-6) return null;
  const t = (qx * ey - qy * ex) / den;
  if (t < 0 || t > maxNm) return null;
  return L.ll(dx * t, dy * t);
}

// Point along a ray from p (true bearing) where the distance to n reaches `dme` NM.
export function rayDme(p: LatLon, brg: number, n: LatLon, dme: number, maxNm = 60): LatLon | null {
  const d0 = distance(p, n);
  let prev = d0;
  for (let s = 0.1; s <= maxNm; s += 0.1) {
    const q = destination(p, brg, s);
    const d = distance(q, n);
    if ((d0 <= dme && d >= dme) || (d0 > dme && d <= dme)) return q;
    if (d0 > dme && d > prev && s > 2) return null;
    prev = d;
  }
  return null;
}

// A racetrack hold at a fix: inbound course (true), turn direction, leg length. One circuit, starting
// and ending at the fix: the turn to outbound, the outbound leg, the turn to inbound, the inbound leg.
export function racetrack(fix: LatLon, inbound: number, turn: "L" | "R", legNm: number, r: number): Pt[] {
  const side = turn === "R" ? 90 : -90;
  const c1 = destination(fix, inbound + side, r);
  const outEnd0 = destination(fix, inbound + side, 2 * r);
  const outEnd = destination(outEnd0, inbound + 180, legNm);
  const inStart = destination(fix, inbound + 180, legNm);
  const c2 = destination(inStart, inbound + side, r);
  const pts: Pt[] = [];
  pts.push(...arcPoints(c1, r, bearing(c1, fix), bearing(c1, outEnd0), turn, 6));
  pts.push(pt(outEnd));
  pts.push(...arcPoints(c2, r, bearing(c2, outEnd), bearing(c2, inStart), turn, 6).slice(1));
  pts.push(pt(fix));
  return pts;
}

export type HoldEntry = "DIRECT" | "TEARDROP" | "PARALLEL";
// Entry from the track flown to the fix (true), by the sector the aircraft arrives from.
export function holdEntry(trackToFix: number, inbound: number, turn: "L" | "R"): HoldEntry {
  // Bearing from the fix to where the aircraft comes from, relative to the inbound course.
  let rel = norm360(trackToFix + 180 - inbound);
  if (turn === "L") rel = norm360(-rel);
  if (rel >= 70 && rel <= 250) return "DIRECT";
  if (rel < 70) return "TEARDROP";
  return "PARALLEL";
}
// The first circuit of a hold with its entry; it ends at the fix, where the plain racetrack follows.
export function holdWithEntry(fix: LatLon, inbound: number, turn: "L" | "R", legNm: number, r: number, entry: HoldEntry): Pt[] {
  const side = turn === "R" ? 90 : -90;
  if (entry === "DIRECT") return racetrack(fix, inbound, turn, legNm, r);
  if (entry === "TEARDROP") {
    // Outbound 30 degrees into the holding side, then turn in the hold's direction to the inbound leg.
    const out = norm360(inbound + 180 + (turn === "R" ? -30 : 30));
    const p1 = destination(fix, out, legNm);
    // The turn back: the centre is on the holding side of the outbound ray.
    const c = destination(p1, out + side, r);
    const pts: Pt[] = [pt(fix), pt(p1)];
    const endBrg = norm360(inbound - side);
    pts.push(...arcPoints(c, r, bearing(c, p1), endBrg, turn, 6).slice(1));
    pts.push(pt(fix));
    return pts;
  }
  // Parallel: outbound along the inbound course line (non-holding side), turn the other way through more
  // than 180 degrees to come back to the fix.
  const other: "L" | "R" = turn === "R" ? "L" : "R";
  const oside = -side;
  const p1 = destination(fix, inbound + 180, legNm);
  const c = destination(p1, inbound + 180 + oside, r);
  // Turn until heading back toward the fix on a 45 degree intercept.
  const back = norm360(inbound + (turn === "R" ? -45 : 45));
  const endBrg = norm360(back + (other === "R" ? -90 : 90));
  const pts: Pt[] = [pt(fix), pt(p1)];
  pts.push(...arcPoints(c, r, bearing(c, p1), endBrg, other, 6).slice(1));
  pts.push(pt(fix));
  return pts;
}
