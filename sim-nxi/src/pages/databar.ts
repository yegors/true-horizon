// The MFD navigation data bar's fields (Aux - System Setup 1 > MFD Data Bar Fields) and the numbers
// several pages share: grid MORA (MSA), enroute safe altitude (ESA), fuel figures.
import type { Sys } from "../sys/contracts";
import { distance, fmtCourse, norm180 } from "../nav/geo";
import { fmtClock, fmtDur, fuelUnit, speedUnit, toDist, toFuel, toSpeed, distUnit, toAlt, altUnit, units } from "./ui";

export const DATA_BAR_OPTIONS = ["BRG", "DEST", "DIS", "DTG", "DTK", "END", "ENR", "ESA", "ETA", "ETE", "FLT", "FOB", "FOD", "GS", "ISA", "LDG", "MSA", "TAS", "TKE", "TRK", "VSR", "XTK"];
export const DATA_BAR_DEFAULT: [string, string, string, string] = ["GS", "DTK", "TRK", "ETE"];

export function fuelOnBoard(s: Sys) {
  return s.sim.get("FuelLeft") + s.sim.get("FuelRight") + s.sim.get("FuelAuxLeft") + s.sim.get("FuelAuxRight");
}

// Grid MORA of the one-degree cell around a point: the highest terrain sampled in the cell plus 1000 ft
// (2000 ft above 5000 ft), rounded up to the hundred. Cached per cell.
const moraCache = new Map<string, number>();
export function gridMora(s: Sys, lat: number, lon: number): number | null {
  const la = Math.floor(lat), lo = Math.floor(lon);
  const key = la + "," + lo;
  const c = moraCache.get(key);
  if (c !== undefined) return c;
  let max = -1e9;
  const n = 40;
  for (let i = 0; i <= n; i++)
    for (let j = 0; j <= n; j++) {
      const h = s.sim.groundFt(la + i / n, lo + j / n);
      if (isFinite(h) && h > max) max = h;
    }
  if (max < -1000) return null;
  const v = Math.ceil((Math.max(0, max) + (max > 5000 ? 2000 : 1000)) / 100) * 100;
  moraCache.set(key, v);
  return v;
}

// Enroute safe altitude: the highest grid MORA along the rest of the flight plan (or direct to the
// active waypoint), from the aircraft.
export function enrouteSafeAlt(s: Sys): number | null {
  const g = s.sensors.gps;
  if (!g.valid && !g.dr) return null;
  const pts: { lat: number; lon: number }[] = [{ lat: g.lat, lon: g.lon }];
  const plan = s.fms.plan();
  const start = plan.activeIndex >= 0 ? plan.activeIndex : plan.legs.length;
  for (let i = start; i < plan.legs.length; i++) {
    const l = plan.legs[i];
    if (l.lat !== null && l.lon !== null) pts.push({ lat: l.lat, lon: l.lon });
  }
  if (plan.directTo) pts.splice(1, pts.length - 1, { lat: plan.directTo.lat, lon: plan.directTo.lon });
  return routeSafeAlt(s, pts);
}

// The highest grid MORA along a route (sampled every 10 NM or less), from its first point. The
// active plan's ESA (from the aircraft) and the Flight Plan Catalog's (a whole stored plan) use it.
export function routeSafeAlt(s: Sys, pts: { lat: number; lon: number }[]): number | null {
  if (!pts.length) return null;
  let best: number | null = gridMora(s, pts[0].lat, pts[0].lon);
  for (let i = 1; i < pts.length; i++) {
    const a = pts[i - 1], b = pts[i];
    const n = Math.max(1, Math.ceil(distance(a, b) / 10));
    for (let k = 1; k <= n; k++) {
      const m = gridMora(s, a.lat + ((b.lat - a.lat) * k) / n, a.lon + ((b.lon - a.lon) * k) / n);
      if (m !== null && (best === null || m > best)) best = m;
    }
  }
  return best;
}

export function dataBarField(s: Sys, f: string): [string, string, string] {
  const g = s.fms.guidance;
  const gps = s.sensors.gps;
  const valid = gps.valid || gps.dr;
  const ff = s.sim.get("FuelFlow");
  const fob = fuelOnBoard(s);
  const dash = (label: string, v: string, u = ""): [string, string, string] => [label, v, u];
  const ang = units(s).navAngle === "TRUE" ? "T" : "";
  const course = (mag: number) => (ang ? fmtCourse(mag + gps.magVar) : fmtCourse(mag)) + ang;
  const dist = (nm: number) => {
    const v = toDist(s, nm);
    return v < 100 ? v.toFixed(1) : Math.round(v).toString();
  };
  switch (f) {
    case "GS":
      return valid ? ["GS", String(Math.round(toSpeed(s, gps.gs))), speedUnit(s)] : dash("GS", "___", speedUnit(s));
    case "DTK":
      return g.active ? ["DTK", course(g.dtk), ""] : dash("DTK", "___°" + ang);
    case "TRK":
      return valid ? ["TRK", course(gps.trackMag), ""] : dash("TRK", "___°" + ang);
    case "ETE":
      return g.active && gps.gs > 2 ? ["ETE", fmtDur((g.dis / gps.gs) * 3600), ""] : dash("ETE", "__:__");
    case "BRG":
      return g.active && valid ? ["BRG", course(g.brg), ""] : dash("BRG", "___°" + ang);
    case "DIS":
      return g.active && valid ? ["DIS", dist(g.dis), distUnit(s)] : dash("DIS", "___._", distUnit(s));
    case "DTG":
      return g.destination && valid ? ["DTG", dist(g.destinationDis), distUnit(s)] : dash("DTG", "___._", distUnit(s));
    case "XTK":
      return g.active && valid ? ["XTK", toDist(s, Math.abs(g.xtk)).toFixed(2), distUnit(s)] : dash("XTK", "___._", distUnit(s));
    case "TAS":
      return s.sensors.air.valid ? ["TAS", String(Math.round(toSpeed(s, s.sensors.air.tas))), speedUnit(s)] : dash("TAS", "___", speedUnit(s));
    case "ISA": {
      const v = s.sensors.air.isaDev;
      const fdeg = units(s).temp === "°F";
      return s.sensors.air.valid ? ["ISA", `${v >= 0 ? "+" : ""}${Math.round(fdeg ? v * 1.8 : v)}`, fdeg ? "°F" : "°C"] : dash("ISA", "___", "°C");
    }
    case "ENR":
      return g.destination && gps.gs > 2 ? ["ENR", fmtDur(g.eteDest), ""] : dash("ENR", "__:__");
    case "DEST": {
      const d = g.destination as any;
      return ["DEST", d ? d.ident ?? d.id : "_____", ""];
    }
    case "FOB":
      return ["FOB", toFuel(s, fob).toFixed(1), fuelUnit(s)];
    case "FOD": {
      if (!g.destination || gps.gs < 2 || ff < 0.1) return dash("FOD", "___._", fuelUnit(s));
      const v = fob - (ff * g.eteDest) / 3600;
      return ["FOD", toFuel(s, v).toFixed(1), fuelUnit(s)];
    }
    case "END":
      return ff > 0.2 ? ["END", fmtDur((fob / ff) * 3600), ""] : dash("END", "__:__");
    case "TKE": {
      if (!g.active || !valid || gps.gs < 2) return dash("TKE", "___°");
      const e = norm180(gps.trackMag - g.dtk);
      return ["TKE", `${Math.abs(Math.round(e))}°${e < -0.5 ? "L" : e > 0.5 ? "R" : ""}`, ""];
    }
    case "VSR":
      return g.vnav ? ["VSR", String(Math.round(g.vnav.requiredVs / 10) * 10), "FPM"] : dash("VSR", "_____", "FPM");
    case "ETA": {
      if (!g.active || gps.gs < 2) return dash("ETA", "__:__");
      const [t, suffix] = fmtClock(s, new Date(s.time.utc.getTime() + (g.dis / gps.gs) * 3600000), false);
      return ["ETA", t, suffix === "UTC" ? "UTC" : suffix === "LCL" ? "LCL" : suffix];
    }
    case "LDG": {
      if (!g.destination || gps.gs < 2) return dash("LDG", "__:__");
      const [t, suffix] = fmtClock(s, new Date(s.time.utc.getTime() + g.eteDest * 1000), false);
      return ["LDG", t, suffix];
    }
    case "FLT": {
      const t = s.ext.flightTimerS as number | undefined;
      return t === undefined ? dash("FLT", "__:__") : ["FLT", fmtDur(t), ""];
    }
    case "MSA": {
      if (!valid) return dash("MSA", "_____", altUnit(s));
      const m = gridMora(s, gps.lat, gps.lon);
      return m === null ? dash("MSA", "_____", altUnit(s)) : ["MSA", String(Math.round(toAlt(s, m))), altUnit(s)];
    }
    case "ESA": {
      const e = enrouteSafeAlt(s);
      return e === null ? dash("ESA", "_____", altUnit(s)) : ["ESA", String(Math.round(toAlt(s, e))), altUnit(s)];
    }
  }
  return [f, "___", ""];
}
