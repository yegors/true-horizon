# Web

**Fly it now: [true.aero](https://true.aero/)**, the showcase as published, with the bench at [/bench/](https://true.aero/bench/). Nothing to build.

The panel's firmware compiled to WebAssembly, in two pages, and on the showcase the Android app's flight display beside it. Nothing on the display is redrawn in JavaScript: `WebPanel.cpp` includes the same `firmware/panel/PanelScreens.h` as the panel's sketch, so the screens, alerts and logic are the firmware's own, and a page shows what the panel would draw for the same readings. Only the hardware is stood in for: the sensors are the simulator or the bench's controls, and the SD card holds only what the page hands it. Settings last until the page is reloaded, and the frame rate is the browser's.

| Page | Served at | What it is |
| --- | --- | --- |
| Showcase | `/` | The public page. The same program over a region of real terrain around Seattle, with airspace and approaches, a guided tour, and pictures of the display and the hardware. Beside the panel, the app on a phone, drawing what that panel sends it. |
| Bench | `/bench/` | A developer page with controls for the source, the screen, power, every sensor's state and flight presets, and terrain to choose: flat around Toronto Pearson, hills and lakes around Ithaca, mountains around Aspen. |

## The app beside the panel

The phone on the showcase runs the app's own flight display: `FlightDisplay.kt`, `Instruments.kt`, `gpu/`, `world/` and the link's wire format from `app/android`, compiled unchanged to JavaScript with Kotlin/JS (`web/app`). It draws through [Filament](https://github.com/google/filament)'s own WebAssembly build, of the version the app links, with the app's compiled materials and fonts, so its outside view and instruments are the ones on a phone.

It is not shown the panel's state. It is paired to the panel program on the page and talks the phone link with it, as a phone does over the panel's Wi-Fi: `WebPanel.cpp` exports the panel's side of the link (`phoneReceive`, `phoneNext`), and the page carries each datagram between the two programs. What the app knows of the flight is what the link brought it, so it shows what a phone paired to that panel would, a link's delay behind. Its terrain, runways and obstacles are read from the panel's terrain region, where the app reads its own copy of the card's data.

Only Android and the JVM are stood in for, in `web/app/src`: the `android.*` and `com.google.android.filament` calls the display makes, over the browser's canvas and Filament's JavaScript API; Java's threads as work run between frames; and the phone link's `PanelLink`, a single-threaded port of the app's, with the same messages, timings and pairing. The app's menu and settings are Compose and are not on the page: their keys say so.

The build needs a JDK, 17 or later (`JAVA_HOME`, or `java` on the `PATH`): it runs the app's Gradle on `web/app`. Without one it says so and the showcase shows the panel alone. Filament's web build is fetched once into `.build`, checked against its SHA-256.

## Build and serve

~~~text
python -m pip install -r requirements.txt     # once: ziglang, and Pillow and numpy for --refresh
python web/build.py --serve                   # then open http://localhost:8000/ or /bench/
~~~

`build.py` compiles `WebPanel.cpp` to `panel.wasm` with zig from PyPI, on Windows, macOS and Linux alike, and the app's display with the app's Gradle, and writes `.build/web`: what any static web server can host as it is. `--check` also runs every bench preset on the desktop and prints its alerts. The pages load the program with `fetch`, so they must be served, not opened from disk.

Only Arduino builds include the private Wi-Fi header. The web build also checks its compiled program for key strings.

## Publish

Use a clean checkout. Run `--refresh` separately, review the changes and commit the public assets first. The deploy check rejects local changes, untracked files in asset directories and changes to the recorded data hashes. Run `python web/build.py --check` and review `.build/web/` before deploying. Both `--check` and `--deploy` exclude ignored chart caches. Local previews can use [chart sources](../docs/reference/attributions.md).

~~~text
python web/build.py --deploy                  # build, then publish .build/web to https://true.aero
~~~

The page is published at a release, not with every change. `--deploy` builds as above and hands `.build/web` to Cloudflare Pages with [wrangler](https://developers.cloudflare.com/workers/wrangler/) (`npm install -g wrangler`; the first time, `wrangler login` in a browser). It refuses to publish without `airspace.bin` and `approach.bin` in `data/`, which the tour flies. Every deploy also gets its own address, printed at the end, which stays up after the next one replaces it at the main address.

The Pages project is `true-horizon`. Its production deployment is served at `true.aero`, a custom domain on the project (**Workers & Pages → true-horizon → Custom domains**, the zone in the same Cloudflare account), and at `true-horizon.pages.dev` as well. The page's canonical address, and the one its link previews give, is `https://true.aero/`.

The link preview, the card X, iMessage, Slack and the like show for the page, is `web/site/og.jpg`, named in the page's Open Graph and Twitter tags with the address above. Redraw it after a change to `web/refresh/card.html` with `node web/refresh/card.js` (Playwright). The same script draws the picture at the head of the project's README, `docs/screens/hero.jpg`, from `web/refresh/hero.html`: both show the showcase's own pictures, so run it after a `--refresh` too.

## What is where

| Path | What it is |
| --- | --- |
| `site/` | Exactly what is served, less the build's products: `index.html` (showcase), `bench/index.html`, `runtime.js`, and `img/`, the showcase's pictures. Edit the pages here: `--serve` reads them from here, so a page change needs only a reload. |
| `site/runtime.js` | The only code that speaks WASI to the program. The showcase, the bench, the stills and the smoke test all load the program through it. |
| `data/` | The pages' inputs, committed: `terrain.bin` (the Seattle region cut from the terrain store), `airspace.bin` and `approach.bin`, and `areas/`, the bench's three terrain regions (`AREAS` in `build.py`). The build serves each as base64 text (`terrain.txt`, `airspace.txt`, `approach-v3.txt`, `areas/<name>.txt`), so hosts that refuse binary files can serve them too. |
| `WebPanel.cpp` | The firmware's screens wrapped for the browser: the exports the pages call, the panel's side of the phone link among them. |
| `app/` | The app's flight display for the showcase: a Gradle build that compiles the app's own files from `app/android` to JavaScript, and in `src/` what stands in for Android, Filament's Java API and the JVM. Served as `.build/web/app/`. |
| `smoke.js` | The CI check: `node web/smoke.js` loads `.build/web/panel.wasm` through `runtime.js`, fails if the program imports a WASI call `runtime.js` lacks, and checks that it draws. |
| `refresh/` | The scripts behind `--refresh`. |

`.build/web` is the build's output; nothing in it is edited by hand.

## Window pod gallery

The hardware gallery opens with [MK1-B](../hardware/pod-mk1b/README.md). The ten views include a silent [exploded animation](site/img/pod-mk1b-exploded.mp4), its cover, seven other renders, the labelled layout and wiring diagram. The cover and animation share one slot. The gallery loads the video when opened. The [MK2 Camera flight pod](../hardware/pod-mk2/README.md#files) uses the same modules and battery. The [MK3 Final flight pod](../hardware/pod-mk3/README.md) has only a wireframe. Regenerate the MK2 renders, diagram and MK3 outline before running the pod image refresh.

The media in `site/img` are ready for a normal build. To regenerate them from the project root, use the [pod's CAD dependencies](../hardware/pod-mk1b/README.md#rebuild-and-check), Blender 5.x, Pillow and FFmpeg with libass and libx264. The labels use Arial. The 20° dock in the pictures is an example until the window is measured.

```sh
python -B hardware/pod-mk1b/generate.py --angle 20 --render-parts --out .build/mk1b-showcase
blender -b --factory-startup --python-exit-code 1 --python hardware/pod-mk1b/render.py -- .build/mk1b-showcase --showcase
blender -b --factory-startup --python-exit-code 1 --python hardware/pod-mk1b/render.py -- .build/mk1b-showcase --showcase --film --redo
python -B hardware/pod-mk1b/film.py .build/mk1b-showcase
python -B web/refresh/images.py . --pods
```

Copy `.build/mk1b-showcase/pod-mk1b-exploded.mp4` into `web/site/img/` after checking the film. Omit `--redo` to resume an interrupted sequence with unchanged geometry and staging. For a quick label check append `--draft 72 125 160 228` to the film render and `--proof` to the Python film command. Proof images stay under `.build/mk1b-showcase/proof/`.

## Refresh the showcase's data and pictures

A normal build needs nothing beyond the repository. To re-cut `data/` from the full stores, or re-make the pictures after a change to what the display draws:

~~~text
python web/build.py --refresh --store <folder holding terrain/> [--airspace <folder holding airspace/>] [--approaches <approaches.bin>]
~~~

| Step | Script | Needs |
| --- | --- | --- |
| Cuts the terrain, runways and obstacles around Seattle out of the store into `data/terrain.bin`, and the bench's areas into `data/areas/` when they are missing | `region.py` | The North America terrain store, [tools/terrain.py](../docs/systems/terrain-awareness.md) (default `.build/terrain-na`) |
| Cuts the airspace around the same area into `data/airspace.bin`, with `--airspace` | `airspace.py` | An airspace store, [tools/airspace.py](../docs/systems/navigation/airspace.md) |
| Copies the approach pack to `data/approach.bin`, with `--approaches` | | A pack from [tools/plates/pack.py](../docs/systems/guidance/approach-data.md) built with `--us-only` |
| Flies the page's scenes in the program just built and saves each as an 800 × 480 PNG in `.build/stills`: the flight display with its three bugs set, each bug's sheet, the settings pages, a turn with one gyro failed and then both, plus Denali and the Grand Canyon, each from its own region | `stills.js` | Node.js 20.15 or later |
| Converts the stills, hardware photographs, MK1 through MK2 renders and v2 cabin case to WebP in `site/img`, and copies the MK1-B and MK2 diagrams and MK3 wireframe | `images.py` | Pillow |

The alert pictures are frames of the test flights and scenes, which `--refresh` does not fly: `bash tools/flights.sh` writes `.build/flights-png`, and `TerrainScenes`' screens, converted with `python tools/screens.py <its folder> .build/scenes-png`, give the towers and the two airspace pictures. A picture whose source is missing keeps its committed copy.

Without `--airspace` or `--approaches`, the files already in `data/` are used. Without an approach pack the approach stills keep their committed pictures. `--region` cuts the Denali and Grand Canyon regions and the bench's areas again. Then commit `data/` and `site/img`.

**What the page may hold.** The page is public, so build its approach pack from United States airports only (the FAA's data is public domain). Do not publish a page built with NAV CANADA or openAIP data: those are for your own use. [Data, licences and attributions](../docs/reference/attributions.md)
