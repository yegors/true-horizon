// ENT with the map pointer on an airport, navaid, intersection or user waypoint (PG p137): the
// WPT - [type] Information page for it, with a Go Back softkey; CLR or ENT (cursor off) returns to the
// map. The pages are the pages module's; they are found when first needed, since it installs later.
import type { App } from "../app";
import type { MfdPage } from "../mfd/mfd";
import type { Facility } from "../nav/navdb";
import type { GduEvent } from "../gdu/events";
import type { Level } from "../gdu/softkeys";

type WptPage = MfdPage & {
  goBack?: MfdPage | null;
  kind?: string;
  set?(f: Facility): void;
  setAirport?(a: Facility): void;
  wpt?: Facility | null;
  doGoBack?(): void;
  __goBackPatched?: boolean;
};

function pageFor(app: App, f: Facility): WptPage | undefined {
  const pages = app.mfd.groupPages("WPT") as WptPage[];
  switch (f.kind) {
    case "airport":
      return pages.find((p) => p.name === "Airport Information");
    case "vor":
    case "ndb":
    case "int":
      return pages.find((p) => p.kind === f.kind && typeof p.set === "function");
    case "user":
      return pages.find((p) => p.name === "User WPT Information");
    default:
      return undefined;
  }
}

// The navaid and user pages have no Go Back of their own: it is added to the instance once.
function patchGoBack(app: App, p: WptPage) {
  if (p.__goBackPatched) return;
  p.__goBackPatched = true;
  const goBack = () => {
    const to = p.goBack;
    p.goBack = null;
    if (to) app.mfd.show(to);
  };
  const hasOwn = typeof p.doGoBack === "function"; // the airport page draws its own Go Back softkey
  if (!hasOwn) {
    const softkeys = p.softkeys.bind(p);
    p.softkeys = (): Level => {
      const l = softkeys().slice();
      while (l.length < 12) l.push(null);
      if (p.goBack) l[10] = { label: "Go Back", press: goBack };
      return l;
    };
  }
  const handle = p.handle.bind(p);
  p.handle = (ev: GduEvent): boolean => {
    if (p.goBack && ev.kind === "key" && (ev.key === "CLR" || ev.key === "ENT") && !p.cursorActive?.()) {
      if (hasOwn) p.doGoBack!();
      else goBack();
      return true;
    }
    return handle(ev);
  };
  const leave = p.leave?.bind(p);
  p.leave = () => {
    leave?.();
    // Leaving the page (Go Back, or the FMS knob) ends the round trip.
    p.goBack = null;
  };
}

export function installShowWaypoint(app: App) {
  const s = app.sys;
  // A WPT page opened from a map page (the pointer's new user waypoint): Go Back, and the map keeps
  // its pointer for the way back.
  s.ext.wptRoundTrip = (p: WptPage, from: MfdPage) => {
    patchGoBack(app, p);
    if (from && from !== p && "keepPointer" in from) (from as { keepPointer: boolean }).keepPointer = true;
    p.goBack = from !== p ? from : null;
  };
  s.ext.showWaypoint = (f: Facility) => {
    const p = pageFor(app, f);
    if (!p) return;
    const from = app.mfd.current;
    patchGoBack(app, p);
    // The map keeps its pointer for the way back.
    if (from && from !== p && "keepPointer" in from) (from as { keepPointer: boolean }).keepPointer = true;
    if (f.kind === "airport") p.setAirport?.(f);
    else if (f.kind === "user") p.wpt = f;
    else p.set?.(f);
    app.mfd.show(p);
    p.goBack = from !== p ? from : null;
    app.mfd.softkeys.home();
  };
}
