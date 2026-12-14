// The airspace alert messages in the PFD Alerts window (PG Table 5-7, Appendix A): inside, ahead
// within ten minutes, near and ahead, near (within 2 NM). The proximity list is the pages module's
// (sys.ext.airspaceAlerts, the same list the Nearest Airspaces page shows); Aux - System Setup 1's
// Airspace Alerts box turns each class's messages on or off, and its altitude buffer is applied there.
import type { App } from "../app";
import { AsKind } from "./airspace";

interface Item {
  a: { kind: AsKind };
  status: "INSIDE" | "AHEAD" | "AHEAD < 2NM" | "WITHIN 2NM" | "";
}

const MSG: Record<string, [string, string]> = {
  INSIDE: ["arspc-inside", "INSIDE ARSPC – Inside airspace."],
  AHEAD: ["arspc-ahead", "ARSPC AHEAD – Airspace ahead less than 10 minutes."],
  "AHEAD < 2NM": ["arspc-near-ahead", "ARSPC NEAR – Airspace near and ahead."],
  "WITHIN 2NM": ["arspc-near", "ARSPC NEAR – Airspace near – less than 2 nm."],
};

function classKey(k: AsKind): "classB" | "classC" | "classD" | "restricted" | "moa" | "other" {
  switch (k) {
    case AsKind.ClassB:
      return "classB";
    case AsKind.ClassC:
      return "classC";
    case AsKind.ClassD:
      return "classD";
    case AsKind.Moa:
      return "moa";
    case AsKind.Advisory:
      return "other";
    default:
      return "restricted";
  }
}

// Nested airspaces (Class B shelves, a restricted area inside a MOA) can raise several of these at
// once: each message is one line of the Alerts window per kind, posted while any airspace has that
// status, so INSIDE ARSPC and ARSPC AHEAD (the next shelf) show together. The guide lists the four as
// separate messages and gives each airspace its own status on the Nearest Airspaces page; nothing in
// it says one suppresses another. [EST: not confirmed on a unit]
export function installAirspaceAlerts(app: App) {
  const s = app.sys;
  let t = 0;
  app.updaters.push((dt) => {
    t += dt;
    if (t < 1) return;
    t = 0;
    const want = new Set<string>();
    const fn = s.ext.airspaceAlerts as (() => Item[]) | undefined;
    if (fn && s.power.on && s.sim.get("OnGround") < 0.5) {
      const cfg = s.settings.sys.airspaceAlerts;
      for (const it of fn()) {
        if (!it.status || !cfg[classKey(it.a.kind)]) continue;
        want.add(it.status);
      }
    }
    for (const [status, [id, msg]] of Object.entries(MSG)) {
      if (want.has(status)) s.alerts.post(id, msg, "message");
      else s.alerts.clear(id);
    }
  });
}
