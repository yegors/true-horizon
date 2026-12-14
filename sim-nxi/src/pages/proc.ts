// Procedures as the WPT and NRST pages list and preview them: names as the unit prints them
// ("RNAVGPS Y 14R LPV", "ILS 14R"), the runways and transitions of each, the waypoint sequence, and
// the lines the map preview draws.
import type { Airport, Approach, Leg, Procedure } from "../nav/navdb";
import { Ctx, measure, text } from "../gdu/draw";
import { bearing, distance, norm360 } from "../nav/geo";

export type ProcKind = "DP" | "STAR" | "APR";

// Approaches the system can load (RNP AR procedures are not in a G1000 database).
export function approaches(a: Airport): Approach[] {
  return (a.approaches ?? []).filter((p) => !/RNP/.test(p.type));
}

export function serviceLevel(p: Approach): string {
  const sv = p.service ?? {};
  if (!/RNAV|GPS/.test(p.type)) return "";
  if (sv.LPV || p.sbas?.service === "LPV") return "LPV";
  if (sv.LP || p.sbas?.service === "LP") return p.final.some((l) => l.vpa) ? "LP +V" : "LP";
  if (sv["LNAV/VNAV"]) return "L/VNAV";
  return p.final.some((l) => l.vpa) ? "LNAV+V" : "LNAV";
}

// [main, small, rest]: "RNAV" "GPS" " Y 14R LPV"; "ILS" "" " 14R".
export function approachParts(p: Approach): [string, string, string] {
  const rw = p.runway ? " " + p.runway : "";
  const variant = p.variant ? " " + p.variant : "";
  const lvl = serviceLevel(p);
  const m = /^RNAV \((GPS|RNP)\)/.exec(p.type);
  if (m) return ["RNAV", m[1], `${variant}${rw}${lvl ? " " + lvl : ""}`];
  const t = p.type.replace("VOR/DME", "VOR/DME").replace(" ", "");
  if (!p.runway) {
    // Circling approaches: "VOR-A".
    return [t, "", p.variant ? "-" + p.variant : ""];
  }
  return [t, "", `${variant}${rw}`];
}
export function approachName(p: Approach): string {
  const [a, b, c] = approachParts(p);
  return a + b + c;
}
// Draws the name with the GPS/RNP small, as the unit does.
export function drawApproachName(ctx: Ctx, p: Approach, x: number, y: number, color: string, size: number, prefix = "") {
  const [a, b, c] = approachParts(p);
  let cx = x;
  if (prefix) {
    text(ctx, prefix, cx, y, color, size, "left");
    cx += measure(ctx, prefix, size);
  }
  text(ctx, a, cx, y, color, size, "left");
  cx += measure(ctx, a, size);
  if (b) {
    text(ctx, b, cx, y + 2, color, Math.round(size * 0.7), "left");
    cx += measure(ctx, b, Math.round(size * 0.7));
  }
  text(ctx, c, cx, y, color, size, "left");
  return cx + measure(ctx, c, size) - x;
}

// Departure/arrival runway names: RW14B (both) is listed as each runway it serves.
export function procRunways(a: Airport, p: Procedure): string[] {
  const out: string[] = [];
  for (const k of Object.keys(p.runway)) {
    const m = /^RW(\d\d)B$/.exec(k);
    if (m) {
      for (const side of ["L", "C", "R"]) if (a.runways.some((r) => r.id === m[1] + side)) out.push(`RW${m[1]}${side}`);
    } else if (k === "ALL" || k === "") out.push("ALL");
    else out.push(k);
  }
  return out.length ? out : ["ALL"];
}
function runwayLegs(p: Procedure, rw: string): Leg[] {
  if (p.runway[rw]) return p.runway[rw];
  const m = /^RW(\d\d)[LCR]$/.exec(rw);
  if (m && p.runway[`RW${m[1]}B`]) return p.runway[`RW${m[1]}B`];
  return Object.values(p.runway)[0] ?? [];
}
export function procTransitions(p: Procedure): string[] {
  return Object.keys(p.enroute);
}

// The waypoint sequence of a selection, in flying order.
export function sequence(kind: ProcKind, a: Airport, sel: { proc: Procedure | Approach | null; runway: string | null; transition: string | null }): Leg[] {
  const p = sel.proc;
  if (!p) return [];
  if (kind === "APR") {
    const ap = p as Approach;
    const tr = sel.transition && sel.transition !== "VECTORS" ? ap.transitions[sel.transition] ?? [] : [];
    return dedupe([...tr, ...ap.final]);
  }
  const pr = p as Procedure;
  const rw = sel.runway ? runwayLegs(pr, sel.runway) : [];
  const en = sel.transition ? pr.enroute[sel.transition] ?? [] : [];
  if (kind === "DP") return dedupe([...rw, ...pr.common, ...en]);
  return dedupe([...en, ...pr.common, ...rw]);
  void a;
}
function dedupe(legs: Leg[]): Leg[] {
  const out: Leg[] = [];
  for (const l of legs) {
    const prev = out[out.length - 1];
    if (prev && l.fix && prev.fix === l.fix) continue;
    out.push(l);
  }
  return out;
}

// Sequence rows: ident (with the role suffix), DTK (magnetic) and leg distance.
export function sequenceRows(legs: Leg[], magVar: number): { ident: string; dtk: string; dis: string }[] {
  const rows: { ident: string; dtk: string; dis: string }[] = [];
  let prev: Leg | null = null;
  for (const l of legs) {
    let ident = l.fix ?? "";
    if (!l.fix) {
      if (l.pt === "CA" || l.pt === "VA" || l.pt === "FA") ident = `${l.alt1 ?? ""}FT`;
      else if (l.pt === "VM" || l.pt === "FM") ident = "MANSEQ";
      else if (l.pt === "VI" || l.pt === "CI") ident = "INTRCPT";
      else ident = l.pt;
    }
    const roles = l.roles ?? [];
    const suffix = roles.includes("FAF") ? " faf" : roles.includes("MAP") ? " map" : roles.includes("IAF") ? " iaf" : roles.includes("MAHP") ? " mahp" : "";
    let dtk = "", dis = "";
    if (prev && prev.lat !== undefined && l.lat !== undefined && prev.lon !== undefined && l.lon !== undefined) {
      const b = bearing({ lat: prev.lat, lon: prev.lon }, { lat: l.lat, lon: l.lon });
      dtk = String(Math.round(norm360(b - magVar)) || 360).padStart(3, "0") + "°";
      dis = distance({ lat: prev.lat, lon: prev.lon }, { lat: l.lat, lon: l.lon }).toFixed(1);
    } else if (l.course !== undefined) {
      dtk = String(Math.round(l.course) || 360).padStart(3, "0") + "°";
      if (l.dist) dis = l.dist.toFixed(1);
    }
    rows.push({ ident: ident + suffix, dtk, dis });
    prev = l;
  }
  return rows;
}
