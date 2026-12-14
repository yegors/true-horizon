// The airspace around the region: True Horizon's store (firmware/panel/Airspace.h, cut by
// web/refresh/airspace.py), served gzipped as data/airspace.bin. Read once at start-up.
import { inflate } from "../nav/navdb";

export const enum AsKind { ClassB, ClassC, ClassD, Restricted, Prohibited, Danger, Warning, Alert, Advisory, Moa }
export const AS_FLAG = { FloorAgl: 1, CeilingAgl: 2, NoCeiling: 4, PartTime: 8, ControlZone: 16, TerminalArea: 32, FloorLevel: 64, CeilingLevel: 128 };

export interface Airspace {
  kind: AsKind;
  flags: number;
  south: number;
  west: number;
  north: number;
  east: number;
  labelLat: number;
  labelLon: number;
  floorFt: number;
  ceilingFt: number;
  khz: number;
  airport: string;
  ident: string;
  name: string;
  detail: string;
  times: string;
  rings: Float64Array[]; // lat, lon pairs
}

export const AS_KIND_NAME = ["CLASS B", "CLASS C", "CLASS D", "RESTRICTED", "PROHIBITED", "DANGER", "WARNING", "ALERT", "ADVISORY", "MOA"];

export class AirspaceDb {
  list: Airspace[] = [];
  ready = false;

  async load(url: string) {
    try {
      const res = await fetch(url);
      if (!res.ok) return;
      const raw = await inflate(new Uint8Array(await res.arrayBuffer()));
      this.parse(raw);
      this.ready = true;
    } catch (e) {
      console.warn("airspace", e);
    }
  }

  parse(b: Uint8Array) {
    const dv = new DataView(b.buffer, b.byteOffset, b.byteLength);
    if (String.fromCharCode(b[0], b[1], b[2], b[3]) !== "GNCA") return;
    const size = dv.getUint16(6, true);
    const count = dv.getUint32(8, true), namesAt = dv.getUint32(12, true), geometryAt = dv.getUint32(20, true);
    const dec = new TextDecoder();
    const str = (at: number): [string, number] => {
      let e = at;
      while (b[e]) e++;
      return [dec.decode(b.subarray(at, e)), e + 1];
    };
    for (let i = 0; i < count; i++) {
      const o = 64 + i * size;
      const geom = dv.getUint32(o + 24, true), names = dv.getUint32(o + 28, true);
      const rings = dv.getUint16(o + 42, true);
      const kind = b[o + 46], flags = b[o + 47];
      let airport = "";
      for (let k = 0; k < 4; k++) if (b[o + 48 + k]) airport += String.fromCharCode(b[o + 48 + k]);
      let at = namesAt + names;
      const w: string[] = [];
      for (let k = 0; k < 4; k++) {
        const [s, n] = str(at);
        w.push(s);
        at = n;
      }
      const rs: Float64Array[] = [];
      let g = geometryAt + geom;
      for (let r = 0; r < rings; r++) {
        const n = dv.getInt32(g, true);
        g += 4;
        const ring = new Float64Array(n * 2);
        for (let k = 0; k < n; k++) {
          ring[k * 2] = dv.getInt32(g, true) / 1e6;
          ring[k * 2 + 1] = dv.getInt32(g + 4, true) / 1e6;
          g += 8;
        }
        rs.push(ring);
      }
      this.list.push({
        kind,
        flags,
        south: dv.getInt32(o, true) / 1e6,
        west: dv.getInt32(o + 4, true) / 1e6,
        north: dv.getInt32(o + 8, true) / 1e6,
        east: dv.getInt32(o + 12, true) / 1e6,
        labelLat: dv.getInt32(o + 16, true) / 1e6,
        labelLon: dv.getInt32(o + 20, true) / 1e6,
        floorFt: dv.getInt32(o + 32, true),
        ceilingFt: dv.getInt32(o + 36, true),
        khz: dv.getUint16(o + 44, true),
        airport,
        ident: w[0],
        name: w[1],
        detail: w[2],
        times: w[3],
        rings: rs,
      });
    }
  }

  // Inside test (even-odd over all rings).
  static contains(a: Airspace, lat: number, lon: number): boolean {
    if (lat < a.south || lat > a.north || lon < a.west || lon > a.east) return false;
    let inside = false;
    for (const r of a.rings) {
      const n = r.length / 2;
      for (let i = 0, j = n - 1; i < n; j = i++) {
        const yi = r[i * 2], xi = r[i * 2 + 1], yj = r[j * 2], xj = r[j * 2 + 1];
        if (yi > lat !== yj > lat && lon < ((xj - xi) * (lat - yi)) / (yj - yi) + xi) inside = !inside;
      }
    }
    return inside;
  }
}

// Altitude text as the labels and the pointer show it.
export function limitText(a: Airspace, ceiling: boolean): string {
  const ft = ceiling ? a.ceilingFt : a.floorFt;
  const agl = ceiling ? a.flags & AS_FLAG.CeilingAgl : a.flags & AS_FLAG.FloorAgl;
  const fl = ceiling ? a.flags & AS_FLAG.CeilingLevel : a.flags & AS_FLAG.FloorLevel;
  if (ceiling && a.flags & AS_FLAG.NoCeiling) return "UNLTD";
  if (!ceiling && ft <= 0 && !fl) return "SFC";
  if (fl) return `FL${Math.round(ft / 100)}`;
  return `${ft}FT ${agl ? "AGL" : "MSL"}`;
}
