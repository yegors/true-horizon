// The SVT camera: where the eye is, which way it looks, and how a point in the world lands on the
// 1024 x 768 screen. The GL shaders and the 2-D overlay use the same numbers, so the terrain, the
// runways, the pathways and the signs all agree with the pitch ladder the PFD draws.
export const SVT_CAM = { cx: 460, cy: 285, focal: 819, w: 1024, h: 768 };
export const M_PER_DEG = 111120; // metres per degree of latitude (60 NM)
export const EARTH_M = 6371000;
export const FT = 0.3048;

export type V3 = [number, number, number];

export class Camera {
  lat = 0;
  lon = 0;
  altM = 0; // eye, metres MSL
  heading = 0; // true, deg
  pitch = 0;
  roll = 0;
  // Basis in east-north-up: right, up, forward.
  R: V3 = [1, 0, 0];
  U: V3 = [0, 0, 1];
  F: V3 = [0, 1, 0];
  mPerDegLon = M_PER_DEG;

  set(lat: number, lon: number, altM: number, headingTrue: number, pitch: number, roll: number) {
    this.lat = lat;
    this.lon = lon;
    this.altM = altM;
    this.heading = headingTrue;
    this.pitch = pitch;
    this.roll = roll;
    this.mPerDegLon = M_PER_DEG * Math.cos((lat * Math.PI) / 180);
    const d = Math.PI / 180;
    const sp = Math.sin(headingTrue * d), cp = Math.cos(headingTrue * d);
    const st = Math.sin(pitch * d), ct = Math.cos(pitch * d);
    const sf = Math.sin(roll * d), cf = Math.cos(roll * d);
    const F: V3 = [sp * ct, cp * ct, st];
    const R0: V3 = [cp, -sp, 0];
    const U0: V3 = [-sp * st, -cp * st, ct];
    // Rolling right puts the right wing down.
    this.R = [cf * R0[0] - sf * U0[0], cf * R0[1] - sf * U0[1], cf * R0[2] - sf * U0[2]];
    this.U = [sf * R0[0] + cf * U0[0], sf * R0[1] + cf * U0[1], sf * R0[2] + cf * U0[2]];
    this.F = F;
  }

  // A point relative to the eye, metres east/north/up, with the earth's curvature taken off.
  rel(lat: number, lon: number, altM: number): V3 {
    const x = (lon - this.lon) * this.mPerDegLon, y = (lat - this.lat) * M_PER_DEG;
    return [x, y, altM - this.altM - (x * x + y * y) / (2 * EARTH_M)];
  }
  // Camera space: x right, y up, z forward (distance along the line of sight).
  cam(d: V3): V3 {
    const { R, U, F } = this;
    return [d[0] * R[0] + d[1] * R[1] + d[2] * R[2], d[0] * U[0] + d[1] * U[1] + d[2] * U[2], d[0] * F[0] + d[1] * F[1] + d[2] * F[2]];
  }
  // Camera space to the screen, or null behind the eye.
  screen(c: V3): [number, number] | null {
    if (c[2] < 1) return null;
    return [SVT_CAM.cx + (SVT_CAM.focal * c[0]) / c[2], SVT_CAM.cy - (SVT_CAM.focal * c[1]) / c[2]];
  }
  project(lat: number, lon: number, altM: number): [number, number] | null {
    return this.screen(this.cam(this.rel(lat, lon, altM)));
  }
  // A segment in camera space clipped to the near plane, as screen points.
  segment(a: V3, b: V3, near = 5): [number, number, number, number] | null {
    if (a[2] < near && b[2] < near) return null;
    if (a[2] < near) {
      const t = (near - a[2]) / (b[2] - a[2]);
      a = [a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t, near];
    } else if (b[2] < near) {
      const t = (near - b[2]) / (a[2] - b[2]);
      b = [b[0] + (a[0] - b[0]) * t, b[1] + (a[1] - b[1]) * t, near];
    }
    const p = this.screen(a)!, q = this.screen(b)!;
    return [p[0], p[1], q[0], q[1]];
  }
}
