"""Convert the showcase page's pictures to WebP in web/site/img, where they are committed.

    python web/refresh/images.py <project root>

Panel frames stay at the panel's 800 x 480. Renders and photographs are scaled to fit the page; drawings (SVG) are copied. Pictures the
page no longer names are removed. A picture whose source is missing (the approach stills need an
approach pack, the alerts the full terrain store's flights) keeps the committed copy.
"""
import os
import shutil
import sys

from PIL import Image

# (source under the project, name on the page, widest).
PICTURES = [
    # Flown by stills.js in the panel's WebAssembly build: the page's own scenes.
    (".build/stills/display.png", "display", 800),
    (".build/stills/bugs.png", "bugs", 800),
    (".build/stills/set-speed.png", "set-speed", 800),
    (".build/stills/set-heading.png", "set-heading", 800),
    (".build/stills/set-altitude.png", "set-altitude", 800),
    (".build/stills/brief.png", "brief", 800),
    (".build/stills/descent.png", "descent", 800),
    (".build/stills/final.png", "final", 800),
    (".build/stills/emergency.png", "emergency", 800),
    (".build/stills/gliding.png", "glide-turn", 800),
    (".build/stills/glide.png", "glide-map", 800),
    (".build/stills/ridge.png", "ridge", 800),
    (".build/stills/director.png", "director", 800),
    (".build/stills/pullup.png", "pullup", 800),
    (".build/stills/airview.png", "airspace-view", 800),
    (".build/stills/shelves.png", "airspace-profile", 800),
    (".build/stills/airspace.png", "map", 800),
    (".build/stills/page-aircraft.png", "page-aircraft", 800),
    (".build/stills/page-systems.png", "systems", 800),
    (".build/stills/page-pod.png", "page-pod", 800),
    (".build/stills/page-navdata.png", "page-navdata", 800),
    (".build/stills/page-blackbox.png", "page-blackbox", 800),
    (".build/stills/page-storage.png", "page-storage", 800),
    (".build/stills/page-simulator.png", "page-simulator", 800),
    (".build/stills/denali.png", "denali", 800),
    (".build/stills/canyon.png", "canyon", 800),
    # Each alert's first frame, flown by the end-to-end flights over the full terrain store (tools/flights.sh).
    (".build/flights-png/abn-baro-1000-alert-terrain.png", "alert-terrain", 800),
    (".build/flights-png/cedar-hill-alert-obstacle.png", "alert-obstacle", 800),
    (".build/flights-png/cytz-tower-chevrons-escape-warning.png", "alert-pull-up", 800),
    (".build/flights-png/pae-sink-rate-alert-sink-rate.png", "alert-sink-rate", 800),
    (".build/flights-png/dep-goaround-alert-don-t-sink.png", "alert-dont-sink", 800),
    (".build/flights-png/std-too-low-alert-too-low.png", "alert-too-low", 800),
    (".build/flights-png/bfi-rnav-14r-alert-500-ft.png", "alert-500-ft", 800),
    (".build/flights-png/gnd-engine-here-alert-terrain.png", "alert-landing-here", 800),
    (".build/flights-png/abn-stall-turn-alert-stall.png", "alert-stall", 800),
    (".build/flights-png/dep-slow-alert-airspeed-low.png", "alert-airspeed-low", 800),
    (".build/flights-png/std-bank-angle-alert-bank-angle.png", "alert-bank-angle", 800),
    (".build/flights-png/abn-spiral-alert-roll-left.png", "alert-roll-left", 800),
    (".build/flights-png/ups-knife-edge-alert-pitch-up.png", "alert-pitch-up", 800),
    (".build/flights-png/cov-vertical-alert-unusual-attitude.png", "alert-unusual-attitude", 800),
    (".build/flights-png/abn-overspeed-alert-caution-speed.png", "alert-caution-speed", 800),
    (".build/flights-png/abn-overspeed-alert-overspeed.png", "alert-overspeed", 800),
    (".build/flights-png/abn-laser-final-alert-approaching-minimums.png", "alert-approaching-minimums", 800),
    (".build/flights-png/abn-baro-app-300-alert-minimums.png", "alert-minimums", 800),
    (".build/flights-png/pae-low-slow-alert-glidepath.png", "alert-glidepath", 800),
    (".build/flights-png/pae-go-around-alert-missed-approach.png", "alert-missed-approach", 800),
    (".build/flights-png/abn-jam-final-alert-gps-lost.png", "alert-gps-lost", 800),
    (".build/flights-png/abn-link-final-alert-pod-lost.png", "alert-pod-lost", 800),
    (".build/flights-png/flt-ms5525-silent-alert-airspeed-fail.png", "alert-airspeed-fail", 800),
    (".build/flights-png/flt-pod-cell-alert-pod-battery.png", "alert-pod-battery", 800),
    (".build/flights-png/abn-pitot-climb-alert-ias-disagree.png", "alert-ias-disagree", 800),
    (".build/flights-png/abn-static-desc-alert-alt-disagree.png", "alert-alt-disagree", 800),
    (".build/flights-png/cov-att-disagree-alert-att-disagree.png", "alert-att-disagree", 800),
    (".build/flights-png/abn-att-climb-alert-attitude-fail.png", "alert-attitude-fail", 800),
    (".build/flights-png/abn-baro-1000-alert-check-altimeter.png", "alert-check-altimeter", 800),
    (".build/flights-png/abn-gps-final-alert-terrain-n-a.png", "alert-terrain-na", 800),
    (".build/flights-png/cov-terrain-fail-alert-terrain-fail.png", "alert-terrain-fail", 800),
    # Synthetic vision over the full terrain store, with the full airspace store (tests/TerrainScenes.cpp,
    # then tools/screens.py into .build/scenes-png).
    (".build/scenes-png/terrain-obstacles.png", "towers", 800),
    (".build/scenes-png/airspace-flight-restricted.png", "airspace-restricted", 800),
    (".build/scenes-png/airspace-seattle-sheet.png", "airspace-card", 800),
    # Rendered by the desktop build (tests/RenderScreens.cpp), kept with the documentation.
    ("docs/screens/flight-plan.png", "flight-plan", 800),
    # Hardware: photographs of what is built, renders of what is designed.
    ("hardware/photos/pod-mk0.jpg", "pod-mk0", 1200),
    ("hardware/photos/pod-mk1.jpg", "pod-mk1-photo", 1400),
    ("hardware/pod-mk1/preview/hero.png", "pod-mk1", 1200),
    ("hardware/pod-mk1/preview/open.png", "pod-mk1-open", 1200),
    ("hardware/pod-mk1/wiring/complete.png", "pod-mk1-wiring", 1400),
    *[(f".build/mk1b-showcase/{view}.png", f"pod-mk1b-{view}", 2560)
      for view in ("hero", "lift", "internals", "tail", "pitot", "pack", "silicon", "dock")],
    ("hardware/pod-mk1b/Layout.png", "pod-mk1b-layout", 2900),
    ("hardware/breakout-build/pod-diagram.svg", "pod-mk1b-diagram", 0),
    ("hardware/pod-mk2c/renders/hero.jpg", "pod-mk2c", 1400),
    ("hardware/pod-mk2c/renders/wing.jpg", "pod-mk2c-wing", 1400),
    ("hardware/pod-mk2c/renders/section.jpg", "pod-mk2c-section", 1400),
    ("hardware/pod-mk2c/renders/inside.jpg", "pod-mk2c-inside", 1400),
    ("hardware/pod-mk2/renders/hero.jpg", "pod-mk2", 1400),
    ("hardware/pod-mk2/renders/section.jpg", "pod-mk2-section", 1400),
    ("hardware/pod-mk2/renders/nose.jpg", "pod-mk2-nose", 1400),
    ("hardware/pod-mk2/renders/inside.jpg", "pod-mk2-inside", 1400),
    ("hardware/pod-mk2/diagram.svg", "pod-mk2-diagram", 0),
    ("hardware/pod-board/fab/render-top.png", "board", 1200),
    ("hardware/photos/cabin-v0.jpg", "cabin-v0", 1200),
    ("hardware/photos/cabin-v1.jpg", "cabin-v1", 1200),
    ("hardware/cabin-case-v2/renders/01-hero-front.jpg", "cabin-v2", 1400),
    ("hardware/cabin-case-v2/renders/02-rear.jpg", "cabin-v2-rear", 1400),
    ("hardware/cabin-case-v2/renders/04-exploded.jpg", "cabin-v2-exploded", 1400),
    ("hardware/cabin-case-v2/renders/05-cover-inside.jpg", "cabin-v2-inside", 1400),
    ("hardware/cabin-case-v2/renders/08-top-edge.jpg", "cabin-v2-top", 1400),
]


def main():
    root = sys.argv[1]
    out = os.path.join(root, "web", "site", "img")
    os.makedirs(out, exist_ok=True)
    kind = lambda source: ".svg" if source.endswith(".svg") else ".webp"
    total, made = 0, 0
    pictures = PICTURES
    if "--pods" in sys.argv[2:]:
        pictures = [p for p in PICTURES if p[1].startswith("pod-mk1b-")]
    for source, name, widest in pictures:
        path = os.path.join(out, name + kind(source))
        if not os.path.exists(os.path.join(root, source)):
            print(f"{source} is missing: " + ("kept the committed " + os.path.basename(path) if os.path.exists(path) else "the page has no " + name + " picture"))
            continue
        if source.endswith(".svg"):  # drawings are served as they are
            shutil.copyfile(os.path.join(root, source), path)
            total += os.path.getsize(path)
            made += 1
            continue
        image = Image.open(os.path.join(root, source)).convert("RGB")
        if image.width > widest:
            image = image.resize((widest, round(image.height * widest / image.width)), Image.LANCZOS)
        image.save(path, "WEBP", quality=92 if name.startswith("pod-mk1b-") else 88, method=6)
        total += os.path.getsize(path)
        made += 1
    print(f"{made} of {len(pictures)} pictures made, {total / 1e6:.2f} MB")


if __name__ == "__main__":
    main()
