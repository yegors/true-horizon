"""IFR/VFR charts for the G1000 NXi simulator's Map - IFR/VFR Charts page: crops the FAA's digital VFR and IFR
enroute charts (GeoTIFF) to the terrain region's box, reprojects them to latitude/longitude (the projection the
simulator's maps draw in) and cuts them into WebP tiles at a few scales, in .build/nxi-faacharts/. build.py copies
that folder into the site as faacharts/.

    python -I sim-nxi/tools/faacharts.py [--cycle 10-29-2026] [--assets DIR] [--out DIR] [--quality 62]

Inputs (FAA Aeronautical Information Services, US government works, public domain), downloaded into
.build/assets/faa-charts/ when absent (https://aeronav.faa.gov/visual/<cycle>/... and /enroute/<cycle>/...):
  Seattle.zip        Seattle Sectional, 1:500,000                                  -> layer "sec" (VFR)
  Seattle_TAC.zip    Seattle and Portland Terminal Area Charts, 1:250,000          -> layer "tac" (VFR below 10 NM)
  enr_l01.zip        IFR Enroute Low Altitude L-1 (Seattle, Vancouver, North Bend) -> layer "lo"
  enr_l13.zip        IFR Enroute Low Altitude L-13 (east of the Cascades)         -> layer "lo", under L-1
  enr_h01.zip        IFR Enroute High Altitude H-1                                 -> layer "hi"

Each GeoTIFF is Lambert conformal conic on NAD83 (the parameters are read from the .htm metadata beside it,
the pixel grid from its world file, rotated for the enroute charts). Only the chart's map frame is kept (the
legend panels and margins are masked off by a rectangle in the chart's own pixels, measured once per chart).

Output tile grid, shared by every layer: rows of latitude from REGION north, columns of longitude from REGION
west; a level of P pixels per NM has 1/(60 P) degrees of latitude per pixel and that over LON_SCALE of longitude
per pixel (square pixels at 47.5 N). Tiles are TILE pixels square: <layer>/<P>/<row>_<col>.webp, with alpha
where the chart does not cover. index.json lists the layers, their levels and which tiles exist.

Downloaded charts are untrusted data: this only decodes and resamples their pixels. Needs numpy and Pillow.
"""
import argparse
import datetime
import html
import json
import math
import os
import re
import shutil
import sys
import urllib.request
import zipfile
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path

import numpy as np
from PIL import Image

Image.MAX_IMAGE_PIXELS = None

HERE = Path(__file__).resolve().parent
SIM = HERE.parent
ROOT = SIM.parent
ASSETS = ROOT / ".build" / "assets" / "faa-charts"
OUT = ROOT / ".build" / "nxi-faacharts"

# The terrain region's box (src/map/terrainTiles.ts COVER), a little wider.
REGION = {"south": 44.9, "north": 50.1, "west": -125.5, "east": -117.9}
LON_SCALE = math.cos(math.radians(47.5))
TILE = 512
A_GRS80 = 6378137.0
F_GRS80 = 1 / 298.257222101

# Each source: the zip it comes in, the GeoTIFF inside, its map frame in its own pixels (x0, y0, x1, y1;
# measured from the chart's neat line), optional rectangles cut out of it (panels printed inside the frame),
# and optional west and south limits (the sectional's neat lines: its legend column lies west of 125 W and its
# margin south of 44.5 N).
SOURCES = {
    "sec": [
        {"zip": "visual/{cycle}/sectional-files/Seattle.zip", "tif": "Seattle SEC.tif",
         "frame": (0, 0, 17869, 12333), "west": -125.0, "south": 44.5, "cut": [(0, 6200, 2430, 12333)]},
    ],
    "tac": [
        {"zip": "visual/{cycle}/tac-files/Seattle_TAC.zip", "tif": "Seattle TAC.tif", "frame": (1700, 572, 7565, 7444)},
        {"zip": "visual/{cycle}/tac-files/Seattle_TAC.zip", "tif": "Portland TAC.tif", "frame": (1866, 3112, 5944, 7362)},
    ],
    "lo": [
        {"zip": "enroute/{cycle}/enr_l01.zip", "tif": "ENR_L01.tif", "frame": (2212, 272, 21790, 7727)},
        {"zip": "enroute/{cycle}/enr_l13.zip", "tif": "ENR_L13.tif", "frame": (2211, 272, 21786, 7728)},
    ],
    "hi": [
        {"zip": "enroute/{cycle}/enr_h01.zip", "tif": "ENR_H01.tif", "frame": (2213, 212, 23888, 7788)},
    ],
}
# Pixels per NM of each level, finest first (native: SEC ~44, TAC ~88, L-1 ~50, H-1 ~20).
LEVELS = {"sec": [22, 11, 5.5, 2.75], "tac": [44, 22], "lo": [25, 12.5, 6.25], "hi": [10, 5, 2.5]}
NAMES = {"sec": "Seattle Sectional", "tac": "Seattle and Portland TAC", "lo": "IFR Enroute Low L-1, L-13", "hi": "IFR Enroute High H-1"}


def say(*a):
    print(*a, flush=True)


# ---- Inputs ----------------------------------------------------------------------------------------------------
def fetch(assets, cycle):
    """Download and unpack each chart's zip into assets/<zip name>/ when it is not there."""
    assets.mkdir(parents=True, exist_ok=True)
    for srcs in SOURCES.values():
        for s in srcs:
            rel = s["zip"].format(cycle=cycle)
            z = assets / Path(rel).name
            d = assets / z.stem
            if not z.exists():
                url = "https://aeronav.faa.gov/" + rel
                say("Downloading", url)
                with urllib.request.urlopen(url, timeout=600) as r, open(z, "wb") as f:
                    shutil.copyfileobj(r, f)
            if not (d / s["tif"]).exists():
                with zipfile.ZipFile(z) as zf:
                    for m in zf.namelist():
                        name = Path(m).name
                        if name and not name.startswith(".") and Path(name).suffix.lower() in (".tif", ".tfw", ".tfwx", ".htm"):
                            d.mkdir(parents=True, exist_ok=True)
                            with zf.open(m) as fi, open(d / name, "wb") as fo:
                                shutil.copyfileobj(fi, fo)
            s["dir"] = d


def metadata(d, tif):
    """The LCC parameters (from the FGDC .htm beside the image) and the world file's affine."""
    stem = Path(tif).stem
    htm = next((p for p in d.glob("*.htm") if p.stem.startswith(stem)), None)
    t = re.sub(r"<[^>]+>", " ", htm.read_text(encoding="latin-1"))
    t = re.sub(r"\s+", " ", html.unescape(t))
    par = [float(x) for x in re.findall(r"Standard_Parallel:\s*(-?[\d.]+)", t)[:2]]
    lon0 = float(re.search(r"Longitude_of_Central_Meridian:\s*(-?[\d.]+)", t).group(1))
    lat0 = float(re.search(r"Latitude_of_Projection_Origin:\s*(-?[\d.]+)", t).group(1))
    eff = re.search(r"Beginning_Date:\s*(\d{8})", t)
    end = re.search(r"Ending_Date:\s*(\d{8})", t)
    wf = next(p for p in d.iterdir() if p.stem == stem and p.suffix.lower() in (".tfw", ".tfwx"))
    a, dd, b, e, c, f = [float(x) for x in wf.read_text().split()[:6]]
    return {"lcc": (par[0], par[1], lat0, lon0), "affine": (a, b, c, dd, e, f),
            "effective": eff.group(1) if eff else None, "expires": end.group(1) if end else None}


class Lcc:
    """Lambert conformal conic, two standard parallels, on the GRS80 ellipsoid (Snyder, Map Projections p108)."""

    def __init__(self, p1, p2, lat0, lon0):
        self.e = e = math.sqrt(2 * F_GRS80 - F_GRS80 ** 2)
        m = lambda p: math.cos(p) / math.sqrt(1 - (e * math.sin(p)) ** 2)
        t = lambda p: math.tan(math.pi / 4 - p / 2) / ((1 - e * math.sin(p)) / (1 + e * math.sin(p))) ** (e / 2)
        p1, p2, lat0 = map(math.radians, (p1, p2, lat0))
        self.n = (math.log(m(p1)) - math.log(m(p2))) / (math.log(t(p1)) - math.log(t(p2))) if abs(p1 - p2) > 1e-9 else math.sin(p1)
        self.F = m(p1) / (self.n * t(p1) ** self.n)
        self.rho0 = A_GRS80 * self.F * t(lat0) ** self.n
        self.lon0 = math.radians(lon0)

    def forward(self, lat, lon):
        e, n = self.e, self.n
        p = np.radians(lat)
        es = e * np.sin(p)
        t = np.tan(np.pi / 4 - p / 2) / ((1 - es) / (1 + es)) ** (e / 2)
        rho = A_GRS80 * self.F * t ** n
        th = n * (np.radians(lon) - self.lon0)
        return rho * np.sin(th), self.rho0 - rho * np.cos(th)


# ---- Resampling ------------------------------------------------------------------------------------------------
def grid(P):
    dlat = 1 / (60 * P)
    dlon = dlat / LON_SCALE
    rows = math.ceil((REGION["north"] - REGION["south"]) / dlat / TILE)
    cols = math.ceil((REGION["east"] - REGION["west"]) / dlon / TILE)
    return dlat, dlon, rows, cols


class Source:
    """One chart image, reduced by an integer factor, with its projection and frame."""

    def __init__(self, s, P):
        md = metadata(s["dir"], s["tif"])
        self.md = md
        self.lcc = Lcc(*md["lcc"])
        a, b, c, d, e, f = md["affine"]
        native = 1852 / math.sqrt(abs(a * e - b * d))  # source pixels per NM
        self.k = k = max(1, int(native / P + 1e-6))
        im = Image.open(s["dir"] / s["tif"]).convert("RGB")
        x0, y0, x1, y1 = s["frame"]
        self.frame = (x0, y0, x1, y1)
        self.cuts = s.get("cut", [])
        self.west = s.get("west")
        self.south = s.get("south")
        if k > 1:
            im = im.reduce(k)
        self.img = np.asarray(im)
        det = a * e - b * d
        self.inv = (e / det, -b / det, -d / det, a / det, c, f)

    def sample(self, lat, lon):
        """RGB and coverage (0..1) at the arrays of points."""
        X, Y = self.lcc.forward(lat, lon)
        ia, ib, id_, ie, c, f = self.inv
        col = ia * (X - c) + ib * (Y - f)
        row = id_ * (X - c) + ie * (Y - f)
        x0, y0, x1, y1 = self.frame
        ok = (col >= x0) & (col <= x1) & (row >= y0) & (row <= y1)
        for cx0, cy0, cx1, cy1 in self.cuts:
            ok &= ~((col >= cx0) & (col <= cx1) & (row >= cy0) & (row <= cy1))
        if self.west is not None:
            ok &= lon >= self.west
        if self.south is not None:
            ok &= lat >= self.south
        # Into the reduced image (pixel centres), bilinear.
        k = self.k
        u = (col + 0.5) / k - 0.5
        v = (row + 0.5) / k - 0.5
        h, w, _ = self.img.shape
        u = np.clip(u, 0, w - 1.001)
        v = np.clip(v, 0, h - 1.001)
        i0 = np.floor(u).astype(np.int64)
        j0 = np.floor(v).astype(np.int64)
        fu = (u - i0)[..., None]
        fv = (v - j0)[..., None]
        im = self.img
        p00 = im[j0, i0].astype(np.float32)
        p01 = im[j0, i0 + 1].astype(np.float32)
        p10 = im[j0 + 1, i0].astype(np.float32)
        p11 = im[j0 + 1, i0 + 1].astype(np.float32)
        rgb = (p00 * (1 - fu) + p01 * fu) * (1 - fv) + (p10 * (1 - fu) + p11 * fu) * fv
        return rgb, ok


_SRC = None


def _init(srcs, P):
    global _SRC
    _SRC = [Source(s, P) for s in srcs]


def _tile(args):
    layer, P, r, c, out, quality = args
    dlat, dlon, _, _ = grid(P)
    j = np.arange(TILE) + 0.5
    lat = REGION["north"] - (r * TILE + j) * dlat
    lon = REGION["west"] + (c * TILE + j) * dlon
    LON, LAT = np.meshgrid(lon, lat)
    rgb = np.zeros((TILE, TILE, 3), np.float32)
    alpha = np.zeros((TILE, TILE), bool)
    for s in _SRC:  # later sources under earlier ones
        px, ok = s.sample(LAT, LON)
        take = ok & ~alpha
        rgb[take] = px[take]
        alpha |= ok
    if not alpha.any():
        return None
    a = (alpha * 255).astype(np.uint8)
    im = Image.fromarray(np.dstack([np.clip(rgb + 0.5, 0, 255).astype(np.uint8), a]), "RGBA")
    path = Path(out) / layer / fmt(P) / f"{r}_{c}.webp"
    path.parent.mkdir(parents=True, exist_ok=True)
    if alpha.all():
        im.convert("RGB").save(path, "WEBP", quality=quality, method=6)
    else:
        im.save(path, "WEBP", quality=quality, method=6, alpha_quality=60)
    return f"{r}_{c}", path.stat().st_size


def fmt(P):
    return ("%g" % P).replace(".", "_")


def build_level(layer, P, out, quality, workers):
    _, _, rows, cols = grid(P)
    # Which tiles can hold the chart: the frame's corners and edges projected back are not needed; every tile is
    # tried, the empty ones cost little.
    jobs = [(layer, P, r, c, str(out), quality) for r in range(rows) for c in range(cols)]
    tiles, size = [], 0
    with ProcessPoolExecutor(workers, initializer=_init, initargs=(SOURCES[layer], P)) as ex:
        for res in ex.map(_tile, jobs, chunksize=4):
            if res:
                tiles.append(res[0])
                size += res[1]
    return sorted(tiles), size


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--cycle", default="10-29-2026", help="the FAA chart edition date, as aeronav.faa.gov names it")
    ap.add_argument("--assets", type=Path, default=ASSETS)
    ap.add_argument("--out", type=Path, default=OUT)
    ap.add_argument("--quality", type=int, default=62)
    ap.add_argument("--layers", default="sec,tac,lo,hi")
    ap.add_argument("--workers", type=int, default=max(1, (os.cpu_count() or 2) - 2))
    args = ap.parse_args()
    fetch(args.assets, args.cycle)
    out = args.out
    out.mkdir(parents=True, exist_ok=True)
    index_path = out / "index.json"
    index = json.loads(index_path.read_text()) if index_path.exists() else {}
    index.update({"region": REGION, "lonScale": LON_SCALE, "tile": TILE, "cycle": args.cycle,
                  "source": "FAA Aeronautical Information Services digital charts (public domain)"})
    index.setdefault("layers", {})
    total = 0
    for layer in args.layers.split(","):
        shutil.rmtree(out / layer, ignore_errors=True)
        md = metadata(SOURCES[layer][0]["dir"], SOURCES[layer][0]["tif"])
        levels = []
        for P in LEVELS[layer]:
            tiles, size = build_level(layer, P, out, args.quality, args.workers)
            total += size
            say(f"{layer} {P:g} px/NM: {len(tiles)} tiles, {size / 1e6:.1f} MB")
            levels.append({"ppn": P, "dir": fmt(P), "tiles": tiles})
        # The edition's dates: the metadata's when it has them, else the 56-day cycle from --cycle.
        start = datetime.datetime.strptime(args.cycle, "%m-%d-%Y").date()
        eff = md["effective"] or start.strftime("%Y%m%d")
        exp = md["expires"] or (start + datetime.timedelta(days=56)).strftime("%Y%m%d")
        index["layers"][layer] = {"name": NAMES[layer], "levels": levels, "effective": eff, "expires": exp}
    index_path.write_text(json.dumps(index, separators=(",", ":")))
    sizes = sum(p.stat().st_size for p in out.rglob("*") if p.is_file())
    say(f"{out}: {sizes / 1e6:.1f} MB in all")


if __name__ == "__main__":
    sys.exit(main())
