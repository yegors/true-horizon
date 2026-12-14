// window.nxiFms: shortcuts for tests and agents to set up flight plans without turning knobs.
//   nxiFms.plan({ origin: "KBFI", enroute: ["SEA", "OLM"], dest: "KOLM" })
//   nxiFms.departure("KSEA", "BANGR9", "RW16L", "ARRIE")
//   nxiFms.arrival("KSEA", "HAWKZ7", "BTG", "RW16R")
//   nxiFms.approach("KBFI", "I14R", "VECTORS" | transition | null, activate)
//   nxiFms.direct("KPAE"); nxiFms.vtf(); nxiFms.missed(); nxiFms.legs()
import type { App } from "../app";
import type { Airport, Facility } from "../nav/navdb";
import { distance } from "../nav/geo";
import type { Fms } from "./fms";
import { FlightPlan, buildApproach, buildArrival, buildDeparture, legFromFacility } from "./plan";
import type { FplPages } from "./pages";
import type { ProcKind, ProcLoadPage } from "./proc";

export function installTestHooks(app: App, fms: Fms, pages: FplPages, proc: Record<ProcKind, ProcLoadPage>) {
  const s = app.sys;
  const near = (id: string, kinds?: Facility["kind"][]) => {
    const list = s.db.find(id).filter((f) => !kinds || kinds.includes(f.kind));
    const g = s.sensors.gps;
    return list.sort((a, b) => distance(g, a) - distance(g, b))[0] ?? null;
  };
  const apt = (id: string) => s.db.airport(id) as Airport;
  const api = {
    fms,
    pages,
    proc,
    plan(o: { origin?: string; enroute?: string[]; dest?: string }) {
      const p = new FlightPlan();
      const mv = (f: Facility) => s.sim.magVar(f.lat, f.lon);
      if (o.origin) {
        const a = apt(o.origin);
        p.origin = Object.assign(legFromFacility(a, "origin", mv(a)), { pt: "IF" });
      }
      for (const id of o.enroute ?? []) {
        const f = near(id);
        if (f) p.enroute.push(legFromFacility(f, "enroute", mv(f)));
      }
      if (o.dest) {
        const a = apt(o.dest);
        p.destination = legFromFacility(a, "destination", mv(a));
      }
      fms.replacePlan(p);
      return fms.legs.map((l) => l.ident);
    },
    departure(a: string, id: string, runway: string | null, trans: string | null) {
      const A = apt(a);
      const p = A.sids?.find((x) => x.id === id);
      if (!p) return null;
      fms.loadDeparture(buildDeparture(s.db, A, p, runway, trans));
      return fms.legs.map((l) => `${l.pt} ${l.ident}`);
    },
    arrival(a: string, id: string, trans: string | null, runway: string | null) {
      const A = apt(a);
      const p = A.stars?.find((x) => x.id === id);
      if (!p) return null;
      fms.loadArrival(buildArrival(s.db, A, p, trans, runway));
      return fms.legs.map((l) => `${l.pt} ${l.ident}`);
    },
    approach(a: string, ident: string, trans: string | null, activate = false) {
      const A = apt(a);
      const ap = A.approaches?.find((x) => x.ident === ident);
      if (!ap) return null;
      fms.loadApproach(buildApproach(s.db, A, ap, trans), activate);
      return fms.legs.map((l) => `${l.pt} ${l.ident}${l.roles.length ? "(" + l.roles.join(",") + ")" : ""}`);
    },
    approaches(a: string) {
      return (apt(a).approaches ?? []).map((x) => `${x.ident} ${x.name} [${Object.keys(x.transitions).join(",")}]`);
    },
    procs(a: string) {
      const A = apt(a);
      return { sids: (A.sids ?? []).map((p) => `${p.id} rw:${Object.keys(p.runway)} tr:${Object.keys(p.enroute)}`), stars: (A.stars ?? []).map((p) => `${p.id} rw:${Object.keys(p.runway)} tr:${Object.keys(p.enroute)}`) };
    },
    direct(id: string) {
      const f = near(id);
      if (f) fms.directTo(f);
    },
    // An airway from an enroute waypoint to an exit, as Load Airway does: nxiFms.airway("SEA", "V23", "PAE")
    airway(entry: string, id: string, exit: string) {
      const p = fms.fpl;
      const at = p.enroute.findIndex((l) => l.ident === entry);
      const aw = (s.db.airwaysByFix.get(entry) ?? []).find((a) => a.id === id);
      if (at < 0 || !aw) return null;
      const i0 = aw.fixes.findIndex((f) => f.id === entry), i1 = aw.fixes.findIndex((f) => f.id === exit);
      if (i0 < 0 || i1 < 0 || i0 === i1) return null;
      const seq = i1 > i0 ? aw.fixes.slice(i0 + 1, i1 + 1) : aw.fixes.slice(i1, i0).reverse();
      const gid = p.airwayGid++;
      const legs = seq.map((f) => {
        const fac = s.db.findOne(f.id, f) ?? ({ kind: "int", id: f.id, lat: f.lat, lon: f.lon, type: "E" } as Facility);
        const l = legFromFacility(fac, "enroute", s.sim.magVar(f.lat, f.lon));
        l.airway = { gid, name: aw.id, collapsed: false };
        return l;
      });
      // An exit already in the plan right after the entry is replaced by the airway's.
      if (p.enroute[at + 1]?.ident === exit) p.enroute.splice(at + 1, 1);
      p.enroute.splice(at + 1, 0, ...legs);
      fms.changed();
      fms.autoActivate();
      return fms.legs.map((l) => l.ident);
    },
    airways: (fix: string) => (s.db.airwaysByFix.get(fix) ?? []).map((a) => `${a.id}: ${a.fixes.map((f) => f.id).join(" ")}`),
    // The FPL page's cursor onto a leg (by ident, the n-th match), and the open MFD menu's item by label.
    select(ident: string, nth = 0) {
      const pg: any = app.mfd.current;
      const L = pg?.list;
      if (!L) return -1;
      const items = L.items();
      const hits = items.map((it: any, i: number) => (it.row?.leg?.ident === ident ? i : -1)).filter((i: number) => i >= 0);
      L.cursor = hits[nth] ?? -1;
      L.onAlt = false;
      return L.cursor;
    },
    menuPick(label: string) {
      const m: any = (app.mfd as any).menu;
      if (!m) return "no menu";
      const i = m.items.findIndex((x: any) => x.label === label);
      if (i < 0) return "no item";
      if (m.items[i].enabled === false) return "disabled";
      m.index = i;
      (window as any).nxi.press("MFD", "ENT");
      return "ok";
    },
    menuItems: () => ((app.mfd as any).menu?.items ?? []).map((x: any) => `${x.label}${x.enabled === false ? " (off)" : ""}`),
    vtf: () => fms.activateVtf(),
    activateApproach: () => fms.activateApproach(),
    missed: () => fms.activateMissed(),
    legs: () => fms.legs.map((l) => ({ pt: l.pt, ident: l.ident, seg: l.seg, dtk: l.dtkMag, dist: l.legDist, roles: l.roles, alt: l.dbAlt, active: l === fms.active })),
  };
  (window as any).nxiFms = api;
}
