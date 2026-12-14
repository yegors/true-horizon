"""The panel's terrain store, built from the Copernicus DEM.

    python tools/terrain.py download TILES [--region na|europe] [--source glo90|glo30]
    python tools/terrain.py build STORE TILES [--base 3] [--only N49_00_W123_00,...]
    python tools/terrain.py runways STORE [--region na|europe]
    python tools/terrain.py obstacles STORE [--region na] [--min-agl 200]
    python tools/terrain.py seal STORE
    python tools/terrain.py verify STORE

`download` fetches every Copernicus tile of the region from its public bucket on AWS (no
account) into TILES, skipping tiles already there. North America is 4,230 tiles of GLO-90:
Alaska with the Aleutians, Canada with the Arctic islands, the United States with Hawaii,
Mexico, Central America and the Caribbean. Greenland is left out. Europe is 1,400-odd tiles: from
Iceland and the Azores to the Urals' west, the Canaries and Madeira, North Africa's coast left
out. The grid is global, so a store holds whatever tiles it was built from; but a row file holds a
whole row of the grid, so two regions built apart cannot be merged by copying: build one store
from both regions' tiles.

`build` writes STORE/terrain, which goes on the panel's SD card as /terrain:

  terrain/info.txt         "gnc-terrain 1", then "base <arc-seconds>", "levels 8", "chunk 256",
                           and "sums crc32" once every file carries its checksums
  terrain/<level>/<row>.pk one file for each row of chunks of a level
  terrain/files.bin        the list of those files, in a sealed store

Level k samples every base * 2^k arc-seconds on a global grid: sample (row, col) lies at
latitude 90 - row * s / 3600 and longitude -180 + col * s / 3600, with s that spacing. The
grid wraps at 180 degrees. A chunk is 256 x 256 samples, int16 little-endian, row-major from
its north-west corner. A value is the height in metres above the geoid (EGM2008), rounded to
an even number, with the low bit set over water. Level k+1 is level k under a [1 2 1] tent at
every second sample, so a coarse sample sits exactly on a fine one.

A row file: 32-byte header ("GNCT", u16 version 1, u8 level, u8 0, u32 row, u32 first column,
u32 columns, u32 the CRC-32 of those 20 bytes and the index, u32 where the chunks' sums are, u32
the CRC-32 of those sums), then the index, one u32 per column giving the chunk's offset in the file (0: not stored,
open water at sea level), zeros to the next 4 KB, then the chunks, then the sums: one u32 per
column, the CRC-32 of that chunk's bytes (0 where none is stored). A file written before the
sums has zeros for the header's last 12 bytes and ends with its last chunk.

The checksums are CRC-32 as zlib's. With "sums crc32" in info.txt the store is sealed: the panel
checks every index, chunk and table it reads against them and says TERRAIN FAIL for one that
fails, and treats a file without sums as failed. A sealed store also lists its row files, in
files.bin: a 16-byte header ("GNCF", u16 version 1, u16 0, u32 count, u32 the CRC-32 of the
records), then u32 level and u32 row for each file, sorted. A row with no file is open water;
a row that is listed and has no file is a file lost, and the panel says TERRAIN FAIL for it.
`build` writes all of it. `seal` adds it to a store built before, in place, without changing a
height: it reads the whole store once. `verify` reads a store and checks every sum and the
list against the files, as the panel would; run it on the card after copying.

The longitude spacing is the same at every latitude, so the far north is stored more finely
east-west than north-south: 16 GB for North America at 3 arc-seconds, where an equal-area
layout would take about 10. It fits a 32 GB card and keeps the mesh free of seams.

`runways` writes STORE/navdata/runways.bin, beside the airports from the same source (a card of
before 12 December 2026 had it as terrain/runways.bin, which the panel still reads), from
OurAirports' runways.csv (public domain, .build/assets/ourairports, where tools/navdata.py keeps
it): every open runway of the region with both ends surveyed, 32 bytes each, little-endian,
sorted by the latitude of the first end:

  f32 latitude[2], f32 longitude[2]  the two ends (thresholds as surveyed, not displaced)
  i16 elevation_ft[2]                -32768 when unknown
  u16 width_ft                       0 when unknown
  u8 surface                         0 unknown, 1 hard, 2 soft, 3 water
  u8 0
  char ident[2][4]                   each end's designator, NUL-padded

after a 16-byte header: "GNCR", u16 version 1, u16 0, u32 count, u32 the CRC-32 of the records.

`obstacles` writes STORE/obstacles/obstacles.bin, and obstacles/info.txt with the file's currency
date ("dof 2026-11-29"), from the FAA's Digital Obstacle File (public domain, fetched into
.build/assets/dof; terrain/obstacles.bin before 12 December 2026, still read). The file covers the
United States and a few neighbours' obstacles near it: no other region has one in it. It keeps
every obstacle of the region at least --min-agl feet above the ground (200, as the charts and
synthetic vision use), 12 bytes each, little-endian, sorted by latitude:

  f32 latitude, f32 longitude
  u16 top                            bits 0-14 feet above mean sea level, bit 15 set when lit
  u16 height                         bits 0-11 feet above the ground (to 4,095), bits 12-15 the
                                     kind: 0 other, 1 tower or antenna, 2 wind turbine,
                                     3 building, 4 power line tower, 5 stack, 6 rig or crane,
                                     7 pole

after a 16-byte header: "GNCO", u16 version 1, u16 0, u32 count, u32 the CRC-32 of the records.
The FAA file covers
the United States and its territories, and the obstacles just over the borders of Canada and
Mexico that it lists.

Copernicus DEM (c) DLR e.V. 2010-2014 and (c) Airbus Defence and Space GmbH 2014-2018,
provided under COPERNICUS by the European Union and ESA. See docs/reference/attributions.md.
"""
import argparse
import concurrent.futures
import os
import re
import struct
import sys
import time
import urllib.request
import zlib
from collections import defaultdict

try:
    import numpy as np
    from PIL import Image
except ImportError:  # `seal` and `verify` need neither.
    np = Image = None

CHUNK = 256
LEVELS = 8
SEA = 1  # Height 0, water.
BUCKETS = {
    "glo90": ("https://copernicus-dem-90m.s3.amazonaws.com", "Copernicus_DSM_COG_30_{}_DEM", 3),
    "glo30": ("https://copernicus-dem-30m.s3.amazonaws.com", "Copernicus_DSM_COG_10_{}_DEM", 1),
}
TILE = re.compile(r"Copernicus_DSM_COG_\d+_([NS])(\d+)_00_([EW])(\d+)_00_DEM")


def parse_name(text):
    m = TILE.search(text)
    if not m:
        return None
    lat = int(m[2]) * (1 if m[1] == "N" else -1)
    lon = int(m[4]) * (1 if m[3] == "E" else -1)
    return lat, lon


# ---- Region ---------------------------------------------------------------------------------
def greenland(lat, lon):
    """Tiles east of Baffin Bay and the Nares Strait."""
    if lat < 59 or lon < -73:
        return False
    if lat <= 66 and lon <= -60:  # Labrador and Baffin Island.
        return False
    if lat >= 74 and lon <= -70:  # Ellesmere and Devon Island.
        return False
    return lon > -66 or lat >= 76


def north_america(lat, lon):
    if 50 <= lat < 56 and 170 <= lon < 180:  # The western Aleutians, across 180 degrees.
        return True
    return 5 <= lat < 84 and -180 <= lon < -50 and not greenland(lat, lon)


def europe(lat, lon):
    if 36 <= lat < 40 and -32 <= lon < -24:  # The Azores.
        return True
    if 27 <= lat < 34 and -19 <= lon < -13:  # The Canaries and Madeira.
        return True
    if lat < 34 or lat >= 72 or lon < -25 or lon >= 45:
        return False
    if lat < 37 and lon < 12:  # Morocco, Algeria and Tunisia.
        return False
    if lat < 37 and lon >= 36:  # The Levant and Syria.
        return False
    return not (lat < 42 and lon >= 36)  # Eastern Turkey, the Caucasus' south: Asia.


REGIONS = {"na": north_america, "europe": europe}


# ---- Download -------------------------------------------------------------------------------
def fetch(url, path, tries=4):
    for attempt in range(tries):
        try:
            with urllib.request.urlopen(url, timeout=60) as r:
                data = r.read()
            with open(path + ".part", "wb") as f:
                f.write(data)
            os.replace(path + ".part", path)
            return len(data)
        except Exception as e:  # noqa: BLE001 - retried, then reported.
            if attempt == tries - 1:
                raise RuntimeError(f"{url}: {e}") from e
            time.sleep(2 * (attempt + 1))
    return 0


def download(args):
    base, pattern, _ = BUCKETS[args.source]
    os.makedirs(args.tiles, exist_ok=True)
    listing = os.path.join(args.tiles, "tileList.txt")
    if not os.path.exists(listing):
        fetch(f"{base}/tileList.txt", listing)
    wanted = []
    for line in open(listing):
        place = parse_name(line)
        if place and REGIONS[args.region](*place):
            wanted.append(line.strip())
    todo = [n for n in wanted if not os.path.exists(os.path.join(args.tiles, n + ".tif"))]
    print(f"{len(wanted)} tiles in the region, {len(wanted) - len(todo)} already here, {len(todo)} to fetch", flush=True)
    done, total, start, failed = 0, 0, time.time(), []
    with concurrent.futures.ThreadPoolExecutor(args.jobs) as pool:
        jobs = {pool.submit(fetch, f"{base}/{n}/{n}.tif", os.path.join(args.tiles, n + ".tif")): n for n in todo}
        for job in concurrent.futures.as_completed(jobs):
            try:
                total += job.result()
            except RuntimeError as e:
                failed.append(str(e))
            done += 1
            if done % 100 == 0 or done == len(todo):
                rate = total / 1e6 / max(1e-3, time.time() - start)
                print(f"{done}/{len(todo)} tiles, {total / 1e9:.2f} GB, {rate:.1f} MB/s", flush=True)
    for f in failed:
        print("FAILED", f)
    if failed:
        sys.exit(1)


# ---- Tiles ----------------------------------------------------------------------------------
def water_mask(h, k=3):
    """Copernicus flattens lakes, rivers and the sea to one height. Water is wherever a k x k
    block is all one height, grown to the block's edge to reach the shore. GLO-90 takes 3 x 3;
    GLO-30 takes 5 x 5, as flat farmland can hold a 3 x 3 block by chance at 30 m."""
    rows, cols = h.shape
    flat = np.ones((rows - k + 1, cols - k + 1), bool)
    centre = h[k // 2 : rows - k // 2, k // 2 : cols - k // 2]
    for di in range(k):
        for dj in range(k):
            flat &= h[di : di + rows - k + 1, dj : dj + cols - k + 1] == centre
    water = np.zeros(h.shape, bool)
    for di in range(k):
        for dj in range(k):
            water[di : di + rows - k + 1, dj : dj + cols - k + 1] |= flat
    return water


def encode(heights, water):
    h = np.clip(np.round(heights / 2) * 2, -32766, 32766).astype(np.int16)
    return (h & ~np.int16(1)) | water.astype(np.int16)


def load_tile(path, base):
    """A tile as encoded int16 on the base grid: (first global row, first global col, array)."""
    image = Image.open(path)
    tags = image.tag_v2
    tie, scale = tags.get(33922), tags.get(33550)
    heights = np.asarray(image, dtype=np.float32)
    lon0, lat0 = tie[3], tie[4]
    dlon, dlat = scale[0] * 3600, scale[1] * 3600
    if abs(dlat - base) > 1e-6:
        raise ValueError(f"{path}: rows every {dlat} arc-seconds, expected {base}")
    heights = np.where(np.isfinite(heights) & (heights > -1000), heights, 0).astype(np.float32)
    water = water_mask(heights, 5 if base < 3 else 3)
    rows, cols = heights.shape
    want = int(round(cols * dlon / base))
    if want != cols:
        # Wider longitude spacing in the north: interpolate out to the base spacing.
        at = np.arange(want) * (base / dlon)
        i = np.minimum(at.astype(int), cols - 1)
        j = np.minimum(i + 1, cols - 1)
        t = (at - i).astype(np.float32)
        heights = heights[:, i] * (1 - t) + heights[:, j] * t
        water = water[:, np.minimum(np.round(at).astype(int), cols - 1)]
    row0 = int(round((90 - lat0) * 3600 / base))
    col0 = int(round((lon0 + 180) * 3600 / base))
    return row0, col0, encode(heights, water)


# ---- Runways --------------------------------------------------------------------------------
HARD = {"ASP", "ASPH", "ASPHALT", "ASHPHALT", "CON", "CONC", "CONCRETE", "BIT", "BITUMEN", "BITUMINOUS", "PAVED",
        "PAVEMENT", "TARMAC", "MAC", "MACADAM", "PEM", "PER", "COP", "BRI", "BRICK", "CHIPSEAL", "SEALED", "HARD"}
WATER = {"WATER", "WAT"}


def surface(text):
    """As tools/navdata.py reads it: the first word that names a material."""
    for word in re.findall(r"[A-Z]+", text.upper()):
        if word in HARD:
            return 1
        if word in WATER:
            return 3
        if word not in {"G", "F", "P", "E"}:  # Grades of a material, not one.
            return 2
    return 0


def runways(args):
    import csv
    source = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".build", "assets", "ourairports", "runways.csv")
    inside = REGIONS[args.region]
    records, skipped = [], defaultdict(int)

    def number(text, default):
        try:
            return float(text)
        except ValueError:
            return default

    with open(source, encoding="utf-8-sig", newline="") as f:
        for r in csv.DictReader(f):
            if r["closed"].strip() == "1":
                skipped["closed"] += 1
                continue
            ends = [(number(r[e + "_latitude_deg"], None), number(r[e + "_longitude_deg"], None)) for e in ("le", "he")]
            if any(lat is None or lon is None for lat, lon in ends):
                skipped["an end not surveyed"] += 1
                continue
            if not all(inside(int(np.floor(lat)), int(np.floor(lon))) for lat, lon in ends):
                skipped["outside the region"] += 1
                continue
            (la1, lo1), (la2, lo2) = ends
            length = np.hypot((la2 - la1) * 111320, (lo2 - lo1) * 111320 * np.cos(np.radians(la1)))
            if not 30 <= length <= 6000:
                skipped["ends under 30 m or over 6 km apart"] += 1
                continue
            elevation = [int(round(number(r[e + "_elevation_ft"], -32768))) for e in ("le", "he")]
            elevation = [e if -1500 < e < 16000 else -32768 for e in elevation]
            width = int(min(max(number(r["width_ft"], 0), 0), 1000))
            idents = [r[e + "_ident"].strip().encode("ascii", "replace")[:4].ljust(4, b"\0") for e in ("le", "he")]
            records.append((la1, struct.pack("<4f2hHBB4s4s", la1, la2, lo1, lo2, *elevation, width,
                                             surface(r["surface"]), 0, *idents)))
    records.sort(key=lambda rec: rec[0])
    folder = os.path.join(args.store, "navdata")
    os.makedirs(folder, exist_ok=True)
    body = b"".join(rec for _, rec in records)
    with open(os.path.join(folder, "runways.bin"), "wb") as f:
        f.write(b"GNCR" + struct.pack("<HHII", 1, 0, len(records), crc(body)))
        f.write(body)
    print(f"{len(records)} runways in {os.path.join(folder, 'runways.bin')}, {16 + 32 * len(records)} bytes")
    for why, n in sorted(skipped.items()):
        print(f"  left out, {why}: {n}")


DOF_URL = "https://aeronav.faa.gov/Obst_Data/DAILY_DOF_DAT.ZIP"
OBSTACLE_KINDS = [(1, ("TOWER", "T-L TWR", "ANTENNA", "CTRL TWR", "LIGHTHOUSE")), (2, ("WINDMILL", "WIND")),
                  (3, ("BLDG", "BUILDING", "DOME", "HANGAR")), (4, ("T-L TWR",)), (5, ("STACK", "COOL TWR")),
                  (6, ("RIG", "CRANE")), (7, ("POLE", "UTILITY POLE", "FLARE", "MONUMENT", "SPIRE"))]


def obstacle_kind(text):
    text = text.strip()
    if text == "T-L TWR":
        return 4
    for kind, names in OBSTACLE_KINDS:
        if any(text.startswith(name) for name in names):
            return kind
    return 0


def obstacles(args):
    import io
    import zipfile
    folder = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".build", "assets", "dof")
    os.makedirs(folder, exist_ok=True)
    source = os.path.join(folder, "DAILY_DOF_DAT.ZIP")
    if not os.path.exists(source):
        fetch(DOF_URL, source)
    with zipfile.ZipFile(source) as z:
        text = z.read("DOF.DAT").decode("latin-1")
    inside = REGIONS[args.region]
    records, skipped, currency = [], defaultdict(int), ""

    def angle(deg, minutes, seconds, hemisphere, negative):
        value = int(deg) + int(minutes) / 60 + float(seconds) / 3600
        return -value if hemisphere == negative else value

    for line in io.StringIO(text):
        if "CURRENCY DATE" in line:
            currency = line.split("=")[-1].strip()
            continue
        if len(line) < 95 or not line[83:88].strip().isdigit():
            continue
        try:
            lat = angle(line[35:37], line[38:40], line[41:46], line[46], "S")
            lon = angle(line[48:51], line[52:54], line[55:60], line[60], "W")
            height, top = int(line[83:88]), int(line[89:94])
        except ValueError:
            skipped["unreadable"] += 1
            continue
        if height < args.min_agl:
            skipped[f"under {args.min_agl} ft"] += 1
            continue
        if not inside(int(np.floor(lat)), int(np.floor(lon))):
            skipped["outside the region"] += 1
            continue
        if not 0 < top < 32768:
            skipped["no height above sea level"] += 1
            continue
        lit = 0 if line[95] in "NU" else 1
        records.append((lat, struct.pack("<2fHH", lat, lon, top | lit << 15, min(height, 4095) | obstacle_kind(line[62:80]) << 12)))
    records.sort(key=lambda rec: rec[0])
    folder = os.path.join(args.store, "obstacles")
    os.makedirs(folder, exist_ok=True)
    body = b"".join(rec for _, rec in records)
    with open(os.path.join(folder, "obstacles.bin"), "wb") as f:
        f.write(b"GNCO" + struct.pack("<HHII", 1, 0, len(records), crc(body)))
        f.write(body)
    month, day, year = (int(v) for v in currency.split("/"))
    with open(os.path.join(folder, "info.txt"), "w", newline="\n") as f:
        f.write(f"gnc-obstacles 1\ndof 20{year:02d}-{month:02d}-{day:02d}\nobstacles {len(records)}\n"
                f"min-agl {args.min_agl}\nregion {args.region}\n")
    print(f"{len(records)} obstacles (FAA DOF of {currency}) in {os.path.join(folder, 'obstacles.bin')}, "
          f"{16 + 12 * len(records)} bytes")
    for why, n in sorted(skipped.items()):
        print(f"  left out, {why}: {n}")


# ---- Store ----------------------------------------------------------------------------------
def width(base, level):
    """Samples around the world along a row of a level."""
    return int(360 * 3600 // (base * 2**level))


def crc(data):
    """CRC-32 as the panel computes it (firmware/panel/Crc32.h)."""
    return zlib.crc32(data) & 0xFFFFFFFF


CHUNK_BYTES = CHUNK * CHUNK * 2


def write_row(store, level, row, chunks):
    """chunks: {col: int16 array}."""
    if not chunks:
        return 0
    cols = sorted(chunks)
    first, count = cols[0], cols[-1] - cols[0] + 1
    folder = os.path.join(store, "terrain", str(level))
    os.makedirs(folder, exist_ok=True)
    # Chunks start on 4 KB boundaries, so the card reads them in whole sectors straight into
    # the panel's buffer.
    offset = (32 + 4 * count + 4095) // 4096 * 4096
    index, sums = [0] * count, [0] * count
    blobs = [chunks[c].astype("<i2").tobytes() for c in cols]
    for k, c in enumerate(cols):
        index[c - first] = offset + k * CHUNK_BYTES
        sums[c - first] = crc(blobs[k])
    index_bytes, sums_bytes = struct.pack(f"<{count}I", *index), struct.pack(f"<{count}I", *sums)
    header = b"GNCT" + struct.pack("<HBBIII", 1, level, 0, row, first, count)
    header += struct.pack("<III", crc(header + index_bytes), offset + len(cols) * CHUNK_BYTES, crc(sums_bytes))
    with open(os.path.join(folder, f"{row}.pk"), "wb") as f:
        f.write(header)
        f.write(index_bytes)
        f.write(bytes(offset - 32 - 4 * count))
        for blob in blobs:
            f.write(blob)
        f.write(sums_bytes)
    return len(cols)


def row_files(store):
    """Every row file of a store, by level and row."""
    root = os.path.join(store, "terrain")
    out = []
    for level in sorted(int(d) for d in os.listdir(root) if d.isdigit()):
        folder = os.path.join(root, str(level))
        out += [os.path.join(folder, n) for n in sorted(os.listdir(folder), key=lambda n: int(n[:-3])) if n.endswith(".pk")]
    return out


def check_row(path, write):
    """One row file's sums: written into it (`write`), else checked. Returns (chunks, faults)."""
    faults = []
    with open(path, "r+b" if write else "rb") as f:
        head = f.read(32)
        if len(head) != 32 or head[:4] != b"GNCT":
            return 0, [f"{path}: not a row file"]
        count = struct.unpack("<I", head[16:20])[0]
        index_bytes = f.read(4 * count)
        if len(index_bytes) != 4 * count:
            return 0, [f"{path}: its index is cut short"]
        index = struct.unpack(f"<{count}I", index_bytes)
        index_sum, sums_at, sums_sum = struct.unpack("<III", head[20:32])
        stored = [off for off in index if off]
        end = max(stored) + CHUNK_BYTES if stored else (32 + 4 * count + 4095) // 4096 * 4096
        sums = [0] * count
        for k, off in enumerate(index):
            if not off:
                continue
            f.seek(off)
            blob = f.read(CHUNK_BYTES)
            if len(blob) != CHUNK_BYTES:
                faults.append(f"{path}: the chunk of column {k} is cut short")
                continue
            sums[k] = crc(blob)
        sums_bytes = struct.pack(f"<{count}I", *sums)
        if write:
            if faults:
                return len(stored), faults
            f.seek(end)
            f.write(sums_bytes)
            f.truncate()
            f.seek(20)
            f.write(struct.pack("<III", crc(head[:20] + index_bytes), end, crc(sums_bytes)))
            return len(stored), faults
        if not sums_at:
            return len(stored), faults + [f"{path}: no sums"]
        level, row = head[6], struct.unpack("<I", head[8:12])[0]
        if [str(level), f"{row}.pk"] != path.replace("\\", "/").split("/")[-2:]:
            faults.append(f"{path}: it is the file of level {level}, row {row}")
        if crc(head[:20] + index_bytes) != index_sum:
            faults.append(f"{path}: its header and index fail their sum")
        f.seek(sums_at)
        kept = f.read(4 * count)
        if sums_at != end or len(kept) != 4 * count or crc(kept) != sums_sum:
            faults.append(f"{path}: its sums fail their own sum")
        else:
            for k, (mine, theirs) in enumerate(zip(sums, struct.unpack(f"<{count}I", kept))):
                if index[k] and mine != theirs:
                    faults.append(f"{path}: the chunk of column {k} fails its sum")
    return len(stored), faults


def table_path(store, folder, name):
    """Where a table is: its own folder, else terrain/, where stores before 12 December 2026 had it."""
    path = os.path.join(store, folder, name)
    return path if os.path.exists(path) else os.path.join(store, "terrain", name)


def check_table(path, magic, write):
    """A table's sum: written into its header (`write`), else checked. Returns the faults; none without the file."""
    if not os.path.exists(path):
        return []
    with open(path, "r+b" if write else "rb") as f:
        head, body = f.read(16), f.read()
        if len(head) != 16 or head[:4] != magic:
            return [f"{path}: not a table of the store"]
        if write:
            f.seek(12)
            f.write(struct.pack("<I", crc(body)))
            return []
        return [] if struct.unpack("<I", head[12:16])[0] == crc(body) else [f"{path}: fails its sum"]


def listed_rows(store):
    """(level, row) of every row file a store has."""
    return [(int(p.replace("\\", "/").split("/")[-2]), int(os.path.basename(p)[:-3])) for p in row_files(store)]


def write_list(store):
    """files.bin: the row files the store has, so that one lost later is not taken for open water."""
    rows = sorted(listed_rows(store))
    body = b"".join(struct.pack("<II", level, row) for level, row in rows)
    with open(os.path.join(store, "terrain", "files.bin"), "wb") as f:
        f.write(b"GNCF" + struct.pack("<HHII", 1, 0, len(rows), crc(body)) + body)
    return len(rows)


def check_list(store):
    """The faults of files.bin against the row files there are."""
    path = os.path.join(store, "terrain", "files.bin")
    if not os.path.exists(path):
        return [f"{path}: a sealed store has no list of its files: run `seal`"]
    faults = check_table(path, b"GNCF", False)
    if faults:
        return faults
    with open(path, "rb") as f:
        head, body = f.read(16), f.read()
    count = struct.unpack("<I", head[8:12])[0]
    if len(body) != 8 * count:
        return [f"{path}: cut short"]
    want = {struct.unpack_from("<II", body, 8 * k) for k in range(count)}
    have = set(listed_rows(store))
    root = os.path.join(store, "terrain")
    faults += [f"{os.path.join(root, str(level), f'{row}.pk')}: listed, and not there" for level, row in sorted(want - have)]
    faults += [f"{os.path.join(root, str(level), f'{row}.pk')}: not in the list" for level, row in sorted(have - want)]
    return faults


def sealed(store):
    with open(os.path.join(store, "terrain", "info.txt")) as f:
        return any(line.strip() == "sums crc32" for line in f)


def check_store(args, write):
    start = time.time()
    paths = row_files(args.store)
    chunks, faults = 0, []
    with concurrent.futures.ProcessPoolExecutor(args.jobs) as pool:
        for n, (count, found) in enumerate(pool.map(check_row, paths, [write] * len(paths), chunksize=8), 1):
            chunks += count
            faults += found
            if n % 500 == 0:
                print(f"  {n} of {len(paths)} files", flush=True)
    for path, magic in ((table_path(args.store, "navdata", "runways.bin"), b"GNCR"),
                        (table_path(args.store, "obstacles", "obstacles.bin"), b"GNCO")):
        faults += check_table(path, magic, write)
    if not write:
        faults += check_list(args.store)
    for fault in faults[:40]:
        print(fault)
    took = f"{len(paths)} files, {chunks} chunks, {time.time() - start:.0f} s"
    if faults:
        sys.exit(f"{len(faults)} faults in {took}. {'Nothing was sealed that failed' if write else 'Do not fly this store'}.")
    return took


def seal(args):
    """Adds the checksums to a store built before them, in place."""
    took = check_store(args, True)
    write_list(args.store)
    if not sealed(args.store):
        with open(os.path.join(args.store, "terrain", "info.txt"), "a", newline="\n") as f:
            f.write(f"sums crc32\nsealed {time.strftime('%Y-%m-%d')}\n")
    print(f"Sealed: {took}")


def verify(args):
    """Reads a whole store against its checksums, as the panel checks what it reads."""
    if not sealed(args.store):
        sys.exit("This store has no checksums: run `seal` on the copy it was built as, then copy it again.")
    print(f"Every sum holds: {check_store(args, False)}")


def read_row(store, level, row):
    path = os.path.join(store, "terrain", str(level), f"{row}.pk")
    if not os.path.exists(path):
        return {}
    data = open(path, "rb").read()
    _, _, _, _, r, first, count = struct.unpack("<4sHBBIII", data[:20])
    index = struct.unpack(f"<{count}I", data[32 : 32 + 4 * count])
    out = {}
    for k, off in enumerate(index):
        if off:
            out[first + k] = np.frombuffer(data, "<i2", CHUNK * CHUNK, off).reshape(CHUNK, CHUNK)
    return out


def build_finest(store, paths, base, jobs):
    """Level 0, one band of tile rows at a time, north to south."""
    by_row = defaultdict(list)
    for p in paths:
        place = parse_name(os.path.basename(p))
        if place:
            by_row[place[0]].append(p)
    pending = defaultdict(dict)  # chunk row -> {chunk col: array}
    written = 0
    per = int(round(3600 / base))  # Samples per degree.
    with concurrent.futures.ProcessPoolExecutor(jobs) as pool:
        lats = sorted(by_row, reverse=True)
        for n, lat in enumerate(lats):
            for row0, col0, tile in pool.map(load_tile, by_row[lat], [base] * len(by_row[lat]), chunksize=4):
                rows, cols = tile.shape
                for cr in range(row0 // CHUNK, (row0 + rows - 1) // CHUNK + 1):
                    for cc in range(col0 // CHUNK, (col0 + cols - 1) // CHUNK + 1):
                        chunk = pending[cr].get(cc)
                        if chunk is None:
                            chunk = pending[cr][cc] = np.full((CHUNK, CHUNK), SEA, np.int16)
                        top, left = cr * CHUNK, cc * CHUNK
                        r0, r1 = max(top, row0), min(top + CHUNK, row0 + rows)
                        c0, c1 = max(left, col0), min(left + CHUNK, col0 + cols)
                        chunk[r0 - top : r1 - top, c0 - left : c1 - left] = tile[r0 - row0 : r1 - row0, c0 - col0 : c1 - col0]
            # Rows of chunks wholly above the next band of tiles are complete.
            next_top = (90 - lats[n + 1]) * per - per if n + 1 < len(lats) else 1 << 40
            for cr in sorted(pending):
                if (cr + 1) * CHUNK <= next_top:
                    written += write_row(store, 0, cr, pending.pop(cr))
            print(f"level 0: {n + 1}/{len(lats)} rows of tiles, {written} chunks", flush=True)
    for cr in sorted(pending):
        written += write_row(store, 0, cr, pending.pop(cr))
    return written


def coarser(store, level, base):
    """Level `level` from the one below it."""
    fine = level - 1
    folder = os.path.join(store, "terrain", str(fine))
    rows = sorted(int(n[:-3]) for n in os.listdir(folder) if n.endswith(".pk"))
    parents = sorted({r // 2 for r in rows})
    around = width(base, fine)
    cache = {}
    weights = np.array([1, 2, 1], np.float32) / 4
    written = 0

    def row(r):
        if r not in cache:
            cache[r] = read_row(store, fine, r)
        return cache[r]

    for pr in parents:
        for r in list(cache):
            if r < 2 * pr - 1:
                del cache[r]
        cols = {c // 2 for r in (2 * pr, 2 * pr + 1) for c in row(r)}
        out = {}
        for pc in sorted(cols):
            top, left = 2 * pr * CHUNK - 1, 2 * pc * CHUNK - 1
            n = 2 * CHUNK + 2
            block = np.full((n, n), SEA, np.int16)
            for cr in range(top // CHUNK, (top + n - 1) // CHUNK + 1):
                for cc in range(left // CHUNK, (left + n - 1) // CHUNK + 1):
                    chunk = row(cr).get(cc % ((around + CHUNK - 1) // CHUNK) if cc < 0 else cc)
                    if chunk is None:
                        continue
                    r0, r1 = max(cr * CHUNK, top), min(cr * CHUNK + CHUNK, top + n)
                    c0, c1 = max(cc * CHUNK, left), min(cc * CHUNK + CHUNK, left + n)
                    block[r0 - top : r1 - top, c0 - left : c1 - left] = chunk[r0 - cr * CHUNK : r1 - cr * CHUNK, c0 - cc * CHUNK : c1 - cc * CHUNK]
            h = (block & ~np.int16(1)).astype(np.float32)
            w = (block & 1).astype(np.float32)
            sh = np.zeros((CHUNK, CHUNK), np.float32)
            sw = np.zeros((CHUNK, CHUNK), np.float32)
            for i, wi in enumerate(weights):
                for j, wj in enumerate(weights):
                    sh += wi * wj * h[i : i + 2 * CHUNK : 2, j : j + 2 * CHUNK : 2]
                    sw += wi * wj * w[i : i + 2 * CHUNK : 2, j : j + 2 * CHUNK : 2]
            out[pc] = encode(sh, sw >= 0.5)
        written += write_row(store, level, pr, out)
    return written


def build(args):
    base = args.base
    paths = sorted(os.path.join(args.tiles, n) for n in os.listdir(args.tiles) if n.endswith(".tif"))
    if args.only:
        keep = set(args.only.split(","))
        paths = [p for p in paths if any(k in os.path.basename(p) for k in keep)]
    if not paths:
        sys.exit("no tiles")
    os.makedirs(os.path.join(args.store, "terrain"), exist_ok=True)
    start = time.time()
    total = build_finest(args.store, paths, base, args.jobs)
    for level in range(1, LEVELS):
        n = coarser(args.store, level, base)
        total += n
        print(f"level {level}: {base * 2**level} arc-seconds, {n} chunks", flush=True)
    write_list(args.store)
    with open(os.path.join(args.store, "terrain", "info.txt"), "w", newline="\n") as f:
        f.write(f"gnc-terrain 1\nbase {base}\nlevels {LEVELS}\nchunk {CHUNK}\n")
        f.write(f"tiles {len(paths)}\nbuilt {time.strftime('%Y-%m-%d')}\nsums crc32\n")
        f.write("source Copernicus DEM (c) DLR e.V. 2010-2014 and (c) Airbus Defence and Space GmbH 2014-2018, "
                "provided under COPERNICUS by the European Union and ESA\n")
    if base == 3:
        notice = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "web", "data", "NOTICE.txt")
        with open(notice, encoding="utf-8") as source, open(
                os.path.join(args.store, "terrain", "NOTICE.txt"), "w", encoding="utf-8") as dest:
            dest.write(source.read())
    print(f"{len(paths)} tiles, {total} chunks, {total * CHUNK * CHUNK * 2 / 1e9:.2f} GB in "
          f"{os.path.join(args.store, 'terrain')}, {time.time() - start:.0f} s")


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    sub = parser.add_subparsers(dest="command", required=True)
    d = sub.add_parser("download")
    d.add_argument("tiles")
    d.add_argument("--region", default="na", choices=REGIONS)
    d.add_argument("--source", default="glo90", choices=BUCKETS)
    d.add_argument("--jobs", type=int, default=16)
    b = sub.add_parser("build")
    b.add_argument("store")
    b.add_argument("tiles")
    b.add_argument("--base", type=int, default=3, help="arc-seconds between samples of the tiles (3 for GLO-90)")
    b.add_argument("--only", help="comma-separated tile names to build, for a test store")
    b.add_argument("--jobs", type=int, default=max(1, (os.cpu_count() or 2) - 2))
    r = sub.add_parser("runways")
    r.add_argument("store")
    r.add_argument("--region", default="na", choices=REGIONS)
    o = sub.add_parser("obstacles")
    o.add_argument("store")
    o.add_argument("--region", default="na", choices=REGIONS)
    o.add_argument("--min-agl", type=int, default=200)
    for name in ("seal", "verify"):
        c = sub.add_parser(name)
        c.add_argument("store")
        c.add_argument("--jobs", type=int, default=max(1, (os.cpu_count() or 2) - 2))
    args = parser.parse_args()
    {"download": download, "build": build, "runways": runways, "obstacles": obstacles, "seal": seal,
     "verify": verify}[args.command](args)


if __name__ == "__main__":
    main()
