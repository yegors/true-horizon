"""Build the panel's browser pages into .build/web: the showcase at / and the bench at /bench/.

    python web/build.py                 compile panel.wasm and assemble .build/web
    python web/build.py --serve         ... then serve it at http://localhost:8000 (--port to change)
    python web/build.py --check         ... also run every bench preset on the desktop and print its alerts
    python web/build.py --deploy        ... then publish .build/web to Cloudflare Pages, served at https://true.aero
    python web/build.py --refresh --store <folder holding terrain/> [--airspace <folder holding airspace/>]
                                        [--approaches <approaches.bin>] [--region]
                                        ... first re-cut web/data and re-make the pictures in web/site/img

The app's flight display beside the panel is the app's own Kotlin (web/app), compiled with the app's Gradle,
which needs a JDK (17 or later); without one the page shows the panel alone. Filament's web build is fetched
once into .build.

What is served is web/site as it is, plus panel.wasm, the app's display in app/, and web/data's files as base64 text (hosts that
refuse binary files can serve them too). Edit the pages in web/site: --serve serves them from there, so a
page change needs only a reload. A change to WebPanel.cpp or the firmware needs a build.

The compiler is zig from PyPI (python -m pip install ziglang), on every system, so that every build
of the program is the same. --refresh also needs Pillow and numpy, and Node.js 20.15 or later.
"""
import argparse
import base64
import functools
import hashlib
import http.server
import os
import re
import shutil
import subprocess
import sys
import tarfile
import urllib.request

WEB = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(WEB)
SITE = os.path.join(WEB, "site")
DATA = os.path.join(WEB, "data")
REFRESH = os.path.join(WEB, "refresh")
BUILD = os.path.join(ROOT, ".build")
OUT = os.path.join(BUILD, "web")
WASM = os.path.join(BUILD, "panel.wasm")
APP = os.path.join(ROOT, "app", "android")
APP_WEB = os.path.join(WEB, "app")
# Filament's own WebAssembly build, of the version the app links (app/android/app/build.gradle.kts): the app's
# outside view on the page draws through it. Fetched once into .build and checked against its hash.
FILAMENT = "1.81.1"
FILAMENT_URL = f"https://github.com/google/filament/releases/download/v{FILAMENT}/filament-v{FILAMENT}-web.tgz"
FILAMENT_SHA256 = "84509ea546c22deac239efd0af929db9c9881dc00923890a8efdd02c9044813d"
SECRET = os.path.join(ROOT, "firmware", "libraries", "PodLink", "src", "PodLinkSecret.h")
PAGES_PROJECT = "true-horizon"
SITE_URL = "https://true.aero"  # The Pages project's custom domain; https://true-horizon.pages.dev serves the same.

# web/data's files and the names the showcase loads them by. The approach pack's name carries its format
# (ApproachPack.h's version), so a browser that cached an older one never hands it to the panel: change it
# here and in site/index.html together when the format changes.
SERVED = {"terrain.bin": "terrain.txt", "airspace.bin": "airspace.txt", "approach.bin": "approach-v3.txt"}

# The page's stills (refresh/stills.js): its tour over the Seattle region, and two places with their own.
SCENES = "display,bugs,director,towers,airspace,airview,engine,valley,pullup,gyros,pages"
PLACES = [("denali", 62.95, 63.40, -151.45, -150.55), ("canyon", 35.95, 36.40, -112.55, -111.85)]
# The bench's terrain, each around an airport: flat, hills and lakes, mountains. web/data/areas/<name>.bin,
# served as areas/<name>.txt; the bench's AREAS (site/bench/index.html) names the same files.
AREAS = [("toronto", 43.48, 43.88, -79.90, -79.25), ("finger-lakes", 42.25, 42.72, -77.00, -76.35),
         ("aspen", 38.98, 39.40, -107.15, -106.62)]


def say(text):
    print(text, flush=True)


def run(command, what):
    if subprocess.call(command, cwd=ROOT):
        sys.exit(f"{what} failed")


def zig(flags):
    """zig's C++ compiler. Its cache sometimes fails on the first try ("checking cache failed")."""
    env = dict(os.environ, ZIG_LOCAL_CACHE_DIR=os.path.join(BUILD, "zig-cache"))
    for _ in range(3):
        if not subprocess.call([sys.executable, "-m", "ziglang", "c++", *flags], cwd=BUILD, env=env):
            return
    sys.exit("The compiler failed. Is ziglang installed? python -m pip install -r requirements.txt")


def compile_program(check):
    os.makedirs(BUILD, exist_ok=True)
    source = os.path.join(WEB, "WebPanel.cpp")
    common = ["-std=c++17", "-Wall", "-Wno-unused-function",
              "-I", os.path.join(ROOT, "tests", "host"), "-I", os.path.join(ROOT, "firmware", "libraries", "PodLink", "src")]
    if check:
        exe = os.path.join(BUILD, "WebPanelCheck" + (".exe" if os.name == "nt" else ""))
        # The native Windows math headers gate M_PI behind this switch, as in tests/run.ps1.
        zig(common + ["-O1", "-D_USE_MATH_DEFINES", "-DPROTOTYPE_CHECK", "-o", exe, source])
        run([exe], "The desktop run of the presets")
    zig(common + ["-target", "wasm32-wasi", "-mexec-model=reactor", "-O2", "-s", "-fno-exceptions", "-o", WASM, source])
    # The pages may be published. The pod's Wi-Fi key is in a header the build can see, and the program
    # has no use for it: stop if any of it was compiled in.
    if os.path.exists(SECRET):
        program = open(WASM, "rb").read()
        for quoted in re.findall(r'"([^"]{6,})"', open(SECRET, encoding="utf-8", errors="replace").read()):
            if quoted.encode("latin-1", "replace") in program:
                os.remove(WASM)
                sys.exit("The Wi-Fi key from PodLinkSecret.h is in the program. Not building the pages.")
    say(f"Compiled {os.path.relpath(WASM, ROOT)} ({os.path.getsize(WASM) / 1e6:.1f} MB)")


def refresh(args):
    """Re-cut web/data from the full stores and fly the stills into web/site/img."""
    py = sys.executable
    os.makedirs(DATA, exist_ok=True)
    terrain = os.path.join(DATA, "terrain.bin")
    if args.region or args.store or not os.path.exists(terrain):
        run([py, os.path.join(REFRESH, "region.py"), args.store_or_default, terrain], "Cutting the terrain region")
    os.makedirs(os.path.join(DATA, "areas"), exist_ok=True)
    for name, *box in AREAS:
        cut = os.path.join(DATA, "areas", name + ".bin")
        if args.region or not os.path.exists(cut):
            run([py, os.path.join(REFRESH, "region.py"), args.store_or_default, cut, *map(str, box)], f"Cutting the {name} area")
    airspace = os.path.join(DATA, "airspace.bin")
    if args.airspace:
        info = os.path.join(args.airspace, "airspace", "info.txt")
        with open(info, encoding="utf-8") as f:
            sources = [line for line in f if line.startswith(("source ", "canada "))]
        if len(sources) != 1 or not sources[0].startswith("source FAA Aeronautical Information Services "):
            sys.exit("Public airspace requires the FAA-only store and its source record.")
        run([py, os.path.join(REFRESH, "airspace.py"), args.airspace, airspace], "Cutting the airspace")
    approach = os.path.join(DATA, "approach.bin")
    if args.approaches:
        fixture = os.path.join(ROOT, "tests", "data", "approach", "approaches.bin")
        with open(args.approaches, "rb") as source, open(fixture, "rb") as approved:
            if source.read() != approved.read():
                sys.exit("Review the FAA-only test pack before refreshing public approaches.")
        shutil.copyfile(fixture, approach)
    stills = os.path.join(BUILD, "stills")
    os.makedirs(stills, exist_ok=True)
    for old in os.listdir(stills):
        if old.endswith(".png"):
            os.remove(os.path.join(stills, old))
    shoot = ["node", os.path.join(REFRESH, "stills.js"), WASM]
    with_airspace = airspace if os.path.exists(airspace) else "-"
    if os.path.exists(approach):
        run(shoot + [terrain, with_airspace, stills, SCENES + ",approach", approach], "The stills")
    else:
        say("No web/data/approach.bin: the approach stills keep their committed pictures")
        run(shoot + [terrain, with_airspace, stills, SCENES], "The stills")
    for name, *box in PLACES:
        cut = os.path.join(stills, name + ".region")
        if args.region or not os.path.exists(cut):
            run([py, os.path.join(REFRESH, "region.py"), args.store_or_default, cut, *map(str, box)], f"Cutting the {name} region")
        run(shoot + [cut, "-", stills, name], f"The {name} still")
    run([py, os.path.join(REFRESH, "images.py"), ROOT], "The pictures")
    say("Refreshed web/data and web/site/img: commit them with the change that needed them")


def java_home():
    """A JDK for the app's build: JAVA_HOME, or the one java on PATH belongs to. None without one."""
    home = os.environ.get("JAVA_HOME")
    if home and os.path.exists(os.path.join(home, "bin", "java" + (".exe" if os.name == "nt" else ""))):
        return home
    java = shutil.which("java")
    return os.path.dirname(os.path.dirname(os.path.realpath(java))) if java else None


def filament():
    """filament.js and filament.wasm, fetched once into .build/filament-<version>/."""
    folder = os.path.join(BUILD, f"filament-{FILAMENT}")
    if all(os.path.exists(os.path.join(folder, f)) for f in ("filament.js", "filament.wasm")):
        return folder
    say(f"Fetching Filament {FILAMENT} for the web")
    data = urllib.request.urlopen(FILAMENT_URL, timeout=120).read()
    if hashlib.sha256(data).hexdigest() != FILAMENT_SHA256:
        sys.exit(f"{FILAMENT_URL} is not the file this build was made with (its SHA-256 differs)")
    os.makedirs(folder, exist_ok=True)
    archive = os.path.join(folder, "web.tgz")
    with open(archive, "wb") as f:
        f.write(data)
    with tarfile.open(archive) as tar:
        for name in ("filament.js", "filament.wasm"):
            with open(os.path.join(folder, name), "wb") as f:
                f.write(tar.extractfile(name).read())
    os.remove(archive)
    return folder


def build_app():
    """The app's flight display for the page (web/app): the app's own Kotlin, compiled to JavaScript with the
    app's Gradle. False, and the page shows the panel alone, without a JDK."""
    home = java_home()
    if not home:
        say("No JDK (JAVA_HOME or java on PATH): the showcase goes without the app beside the panel")
        return False
    gradlew = os.path.join(APP, "gradlew.bat" if os.name == "nt" else "gradlew")
    command = [gradlew] if os.name == "nt" else ["bash", gradlew]
    env = dict(os.environ, JAVA_HOME=home)
    if subprocess.call(command + ["-p", APP_WEB, "-q", "jsProductionExecutableCompileSync"], cwd=APP, env=env):
        sys.exit("The app's build for the page failed")
    say("Compiled the app's flight display for the page")
    return True


def assemble_app():
    """.build/web/app: the app's display, Filament, and the app's own materials and fonts."""
    out = os.path.join(OUT, "app")
    os.makedirs(os.path.join(out, "materials"))
    os.makedirs(os.path.join(out, "fonts"))
    built = os.path.join(APP_WEB, "build", "compileSync", "js", "main", "productionExecutable", "kotlin")
    shutil.copyfile(os.path.join(built, "true-horizon-web-app.mjs"), os.path.join(out, "app.mjs"))
    folder = filament()
    for name in ("filament.js", "filament.wasm"):
        shutil.copyfile(os.path.join(folder, name), os.path.join(out, name))
    assets = os.path.join(APP, "app", "src", "main", "assets")
    for name in os.listdir(os.path.join(assets, "materials")):
        shutil.copyfile(os.path.join(assets, "materials", name), os.path.join(out, "materials", name))
    for name in os.listdir(os.path.join(assets, "fonts")):
        shutil.copyfile(os.path.join(assets, "fonts", name), os.path.join(out, "fonts", name))


def assemble(app):
    if os.path.exists(OUT):
        shutil.rmtree(OUT)
    shutil.copytree(SITE, OUT)
    shutil.copyfile(os.path.join(DATA, "NOTICE.txt"), os.path.join(OUT, "terrain-notice.txt"))
    shutil.copyfile(WASM, os.path.join(OUT, "panel.wasm"))
    for source, served in SERVED.items():
        path = os.path.join(DATA, source)
        if os.path.exists(path):
            with open(os.path.join(OUT, served), "wb") as f:
                f.write(base64.b64encode(open(path, "rb").read()))
        else:
            say(f"No web/data/{source}: the showcase runs without it")
    os.makedirs(os.path.join(OUT, "areas"))
    for name, *_ in AREAS:
        path = os.path.join(DATA, "areas", name + ".bin")
        if os.path.exists(path):
            with open(os.path.join(OUT, "areas", name + ".txt"), "wb") as f:
                f.write(base64.b64encode(open(path, "rb").read()))
        else:
            say(f"No web/data/areas/{name}.bin: the bench offers it but cannot load it")
    if app:
        assemble_app()
    say(f"Built {os.path.relpath(OUT, ROOT)}: the showcase at /, the bench at /bench/")


def assemble_nxi(local_charts):
    """The G1000 NXi simulator (sim-nxi/) at /g1000nxi-sim/, built by its own script into .build/web."""
    script = os.path.join(ROOT, "sim-nxi", "build.py")
    if not os.path.exists(os.path.join(ROOT, "sim-nxi", "node_modules", ".bin", "esbuild")):
        say("No sim-nxi/node_modules (npm install in sim-nxi): the site goes without /g1000nxi-sim/")
        return False
    command = [sys.executable, script]
    if not local_charts:
        command.append("--no-local-charts")
    run(command, "The G1000 NXi simulator")
    return True


class Handler(http.server.SimpleHTTPRequestHandler):
    """.build/web, with web/site's own files read where they are, so an edited page needs only a reload."""
    extensions_map = {**http.server.SimpleHTTPRequestHandler.extensions_map, ".wasm": "application/wasm"}

    def end_headers(self):
        # A rebuilt panel.wasm keeps its name: without this a browser may run the one it kept from before.
        self.send_header("Cache-Control", "no-cache")
        super().end_headers()

    def translate_path(self, path):
        built = super().translate_path(path)
        source = os.path.join(SITE, os.path.relpath(built, OUT))
        return source if os.path.exists(source) else built


def serve(port):
    handler = functools.partial(Handler, directory=OUT)
    with http.server.ThreadingHTTPServer(("127.0.0.1", port), handler) as server:
        say(f"Serving http://localhost:{port}/ (the showcase) and http://localhost:{port}/bench/. Ctrl+C stops it.")
        try:
            server.serve_forever()
        except KeyboardInterrupt:
            pass


def deploy():
    """Publish .build/web as the Pages project's production deployment, with wrangler (npm install -g wrangler).
    The first deploy on a machine asks for wrangler login, in a browser."""
    missing = [source for source in SERVED if not os.path.exists(os.path.join(DATA, source))]
    missing += [f"areas/{name}.bin" for name, *_ in AREAS if not os.path.exists(os.path.join(DATA, "areas", name + ".bin"))]
    if missing:
        sys.exit(f"Not deploying: web/data lacks {', '.join(missing)}, which the public pages need")
    wrangler = shutil.which("wrangler") or shutil.which("npx")
    if not wrangler:
        sys.exit("Not deploying: no wrangler (npm install -g wrangler)")
    command = [wrangler] + ([] if os.path.basename(wrangler).startswith("wrangler") else ["wrangler"])
    run(command + ["pages", "deploy", OUT, "--project-name", PAGES_PROJECT, "--branch", "main",
                   "--commit-dirty=true"], "The deploy")
    say(f"Published {SITE_URL}/")


def check_publish_inputs():
    """A local build may include work in progress. Never deploy from one."""
    run([sys.executable, os.path.join(ROOT, "tools", "check_private.py"), "--staged"], "Privacy check")
    paths = ["web/site", "web/data", "sim-nxi/site", "sim-nxi/data", "app/android/app/src/main/assets"]
    # No --exclude-standard here. An ignored file in a copied directory is private too.
    if subprocess.check_output(["git", "ls-files", "--others", "-z", "--", *paths], cwd=ROOT):
        sys.exit("Untracked files in public asset folders. Deploy from a clean checkout.")
    if subprocess.check_output(["git", "status", "--porcelain", "--", "."], cwd=ROOT):
        sys.exit("Deploy from a clean, committed checkout.")


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("--serve", action="store_true", help="serve .build/web once it is built")
    parser.add_argument("--port", type=int, default=8000)
    parser.add_argument("--deploy", action="store_true", help="publish .build/web to Cloudflare Pages once it is built")
    parser.add_argument("--check", action="store_true", help="run every bench preset on the desktop first")
    parser.add_argument("--refresh", action="store_true", help="re-cut web/data and re-make web/site/img")
    parser.add_argument("--store", help="the North America terrain store, a folder holding terrain/ (.build/terrain-na)")
    parser.add_argument("--airspace", help="an airspace store, a folder holding airspace/airspace.bin")
    parser.add_argument("--approaches", help="an approach pack built with --us-only: the page is public")
    parser.add_argument("--region", action="store_true", help="cut the terrain regions again")
    args = parser.parse_args()
    if args.deploy:
        if args.refresh:
            parser.error("Refresh and review assets before deploying in a separate step.")
        check_publish_inputs()
    if (args.store or args.airspace or args.approaches or args.region) and not args.refresh:
        parser.error("--store, --airspace, --approaches and --region go with --refresh")
    args.store_or_default = args.store or os.path.join(BUILD, "terrain-na")
    compile_program(args.check)
    app = build_app()
    if args.deploy and not app:
        sys.exit("Not deploying without the app beside the panel: install a JDK (17 or later) first")
    if args.refresh:
        refresh(args)
    assemble(app)
    if not assemble_nxi(local_charts=not (args.deploy or args.check)) and args.deploy:
        sys.exit("Not deploying without /g1000nxi-sim/: npm install in sim-nxi first")
    if args.deploy:
        deploy()
    if args.serve:
        serve(args.port)


if __name__ == "__main__":
    main()
