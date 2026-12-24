# G1000 NXi simulator

A browser simulation of the Garmin G1000 NXi as installed in a Diamond DA40 NG: the primary flight display (PFD), the multifunction display (MFD), the GMA 1347 audio panel and the airplane's switch panel. It is the baseline for A/B testing True Horizon against the avionics a DA40 NG pilot flies today, so it aims to behave like the real unit in every screen, softkey, alert, voice and timing. A pilot who knows the airplane should find it familiar in every detail.

It flies the **same simulator** as True Horizon's web panel: `firmware/panel/FlightModel.h`, compiled to WebAssembly with the DA40 NG's engine, fuel and electrics around it (`core/`), over the same Seattle terrain region (`web/data/terrain.bin`). The two systems can therefore be compared on the same flight, in the same air, over the same ground.

A local build serves it at `/g1000nxi-sim/`. It is not published with the True Horizon pages.

This is an independent simulation for usability research. It is not affiliated with or endorsed by Garmin or Diamond Aircraft, and it is not for flight: the data is not current and the behaviour is not certified.

## Tests

Use Linux, Node.js 22, Python 3 and the project’s pinned `ziglang` package. From `sim-nxi/` run

~~~sh
npm ci
npx playwright install chromium
npm test
npm run typecheck
~~~

The tests build the simulator, generate its state layout and run the core and browser checks on a temporary loopback port. The type check also generates the layout, so it works before the first build.

## Build and serve

~~~text
cd sim-nxi && npm ci && cd ..                       # once: esbuild, TypeScript, Playwright
python sim-nxi/build.py --serve                          # then open http://localhost:8001/g1000nxi-sim/
python sim-nxi/build.py --watch                          # rebuilds when src/ or site/ change
~~~

`build.py` generates the shared state layout from the C++ enums (`src/sim/layout.gen.ts`), compiles `core/SimCore.cpp` with zig from PyPI, bundles `src/` with esbuild, and copies the site, the navigation database, the terrain, the airspace and the charts into `.build/web/g1000nxi-sim`. `python web/build.py` does the same as part of a local build of the whole site; its `--deploy` leaves the simulator out. Tests and `web/build.py --check` exclude local chart caches. Use `--no-local-charts` to preview that configuration with this simulator alone.

The FAA charts are rendered by `tools/charts.py` from the plates True Horizon's pipeline caches under `.build/assets`. That step needs a Python with PyMuPDF and Pillow; without one the build says so and the Charts pages report that no charts are loaded.

## Flying it

- **Start**: `?scenario=<id>` in the address, or the instructor station (**I**). The scenarios include the KBFI runway, cold and dark at KBFI, cruise, the KBFI ILS 14R, Rainier terrain, a traffic conflict and autopilot set-ups (`src/scenarios.ts`). `&utc=2026-12-10T19:00:00Z` fixes the clock: the session otherwise starts at the real time, and the date and hour set the sun, the season's temperature (so the airplane's performance) and the weather, so scripted comparisons should pin it.
- **The panel**: turn a knob with the mouse wheel (every notch is one detent, however slow; a trackpad swipe adds up), by dragging around it, or by clicking its left or right half (hold to keep turning). On a dual knob the outer ring is the outer knob: the ring under the pointer lights up, and Shift+wheel or a sideways swipe turns the outer knob from anywhere on it. Click the centre of a knob to push it, and click keys and softkeys. Type identifiers and other entries on the keyboard: letters, digits and space go to the field being edited on the display the pointer was last on, Enter is ENT, Esc is CLR and Backspace steps back (a letter no field takes still works as a flight key). Hold COM ⇆ for 121.5, and hold CLR for the default map.
- **The airplane**:
  - the arrow keys fly the yoke and Z/X the rudder;
  - F1–F4 set the power lever, F5–F8 the flaps, Home/End the trim, and B the brakes;
  - F9 is AP DISC, F10 GO AROUND, and hold C for CWS;
  - press ? for the full list.
- **Controllers**: Honeycomb Alpha and Bravo, Thrustmaster TCA sidestick and quadrant, rudder pedals and generic joysticks are mapped by profile (`src/ui/controls.ts`). The instructor station shows which profile each device uses.
- **Equipment**: the default is a Canadian DA40 NG with GTX 345R, SiriusXM, SVT with ESP and the GFC 700, and Connext/Iridium; FIS-B is off. The instructor station changes it (`src/sys/equipment.ts`), and the displays show only what is installed.
- **Instructor station**: weather (wind, turbulence, temperature, pressure), time scale, fuel, and failures by system, including every system message the guide lists.

## Scripting

`window.nxi` drives the simulator from a test or an agent through the same paths as the bezel:

~~~js
nxi.scenario("kbfi-ils14r");
nxi.manualClock(true);                 // stop the real-time loop
nxi.press("MFD", "DIRECT");            // a bezel key
nxi.turn("MFD", "FMS_INNER", 3);       // a knob, in clicks
nxi.softkey("PFD", "CDI");             // the softkey with that label now
nxi.controls({ elevator: 0.1, power: 0.8 });
nxi.advance(30);                       // 30 s of simulated time, as fast as possible
nxi.state();                           // the airplane and the avionics, flat
nxi.screenshot("PFD");                 // a PNG data URL of one display
~~~

## Tests

~~~text
node sim-nxi/tests/smoke.mjs  http://127.0.0.1:8001/g1000nxi-sim/ [--shots DIR]   # every scenario, no page errors
node sim-nxi/tests/afcs.spec.mjs http://127.0.0.1:8001/g1000nxi-sim/              # the GFC 700 flown: modes, captures, ILS, ESP, bus loss
node sim-nxi/tests/takeoff.mjs http://127.0.0.1:8001/g1000nxi-sim/                # a take-off with a hand rotation, and a landing with a flare
node sim-nxi/tests/performance.mjs                                                 # cruise, climb, stall, glide and take-off against the AFM (wasm only, ~1 s)
~~~

How far the simulator covers the pilot's guide, item by item, is in [docs/coverage.md](docs/coverage.md). How the airplane's performance compares with the AFM is in [docs/performance.md](docs/performance.md). `tools/screens.mjs` takes the screenshots in `docs/screens/` through the bezel, so they can be taken again after a change.

| | |
| --- | --- |
| ![Approach to KPAE](docs/screens/panel-approach-kpae.webp) | ![Coupled ILS 14R](docs/screens/pfd-ils14r-coupled.webp) |

## How it is built

| Folder | What it holds |
| --- | --- |
| `core/` | `SimCore.cpp`: True Horizon's flight model with the DA40 NG's AE300 engine (the AFM's RPM schedule and fuel flow, glow, ECU lanes), fuel tanks and transfer, electrics and switches, autopilot servos and ESP forces, and terrain queries. |
| `src/gdu/` | The display framework: drawing, softkeys, menus and the frequency boxes. |
| `src/pfd/`, `src/pfdx/` | The PFD: instruments, windows, alerters, SVT (WebGL), power-up and reversionary mode. |
| `src/mfd/`, `src/pages/` | The MFD frame and its WPT, NRST and Aux pages, the checklists, the charts and the phone and SMS pages. |
| `src/fms/` | Flight plans, procedures from the FAA CIFP, guidance, VNAV, Direct-To and PROC. |
| `src/afcs/` | The GFC 700: modes, captures, disconnects, the status box and ESP. |
| `src/cns/`, `src/sys/` | Radios and receivers, the audio panel, the transponder, EIS, the CAS alerts, the system messages, the tones and voices, the sensors and the equipment. |
| `src/map/`, `src/hazards/` | One map renderer for every map, and the simulated traffic, SiriusXM and Connext weather, and terrain alerting. |
| `tools/` | `navdb.py` (CIFP and OurAirports to `data/navdb-pnw.json.gz`), `obstacles.py` (the FAA obstacle file), `charts.py` (FAA d-TPP plates), `faacharts.py` (the FAA sectional, TAC and enroute charts as map tiles; cut them again each 56-day cycle) and `screens.mjs` (the screenshots). |

Remote feeds such as SiriusXM and Connext weather, ADS-B traffic, METARs and Iridium calls are simulated in the browser. They keep a consistent weather situation, with product ages and failure modes that behave as the real feeds do.

The data and its licences are listed in [docs/reference/attributions.md](../docs/reference/attributions.md).
