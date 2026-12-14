// Every system and page module, installed in order. Each module's install() registers its pages,
// windows, updaters and handlers with the App, and replaces the stub systems in app.ts with its own.
import type { App } from "./app";
import { install as cns } from "./cns/index";
import { install as pfdx } from "./pfdx/index";
import { install as fms } from "./fms/index";
import { install as afcs } from "./afcs/index";
import { install as map } from "./map/index";
import { install as pages } from "./pages/index";

// Order matters only for updaters: sensors and radios first, then the FMS, then the autopilot
// (which reads the FMS's guidance), then hazards; pages last.
export const modules: ((app: App) => void)[] = [cns, pfdx, fms, afcs, map, pages];

export function installModules(app: App) {
  for (const m of modules) m(app);
  // Until a module registers a page, the MFD shows a blank map page.
  if (!app.mfd.pages.length) {
    app.mfd.register({
      group: "Map",
      name: "Navigation Map",
      softkeys: () => [],
      draw: () => {},
      handle: () => false,
    });
  }
}
