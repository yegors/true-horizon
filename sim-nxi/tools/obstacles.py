"""Obstacles for the simulator's maps and terrain alerting: the FAA Digital Obstacle File cut to the
navigation database's region, 200 ft above the ground and taller.

    python sim-nxi/tools/obstacles.py [DAILY_DOF_DAT.ZIP] [out.json.gz]

Defaults: the zip tools/terrain.py downloads (.build/assets/dof), and sim-nxi/data/obstacles-pnw.json.gz.
The terrain region (web/data/terrain.bin) carries none, so the page loads this file instead and hands
the obstacles to the core's list. Kinds as tools/terrain.py: 0 other, 1 tower or antenna, 2 wind
turbine, 3 building, 4 transmission line tower, 5 stack, 6 rig or crane, 7 pole.
"""
import gzip
import io
import json
import os
import sys
import zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
SOUTH, NORTH, WEST, EAST = 44.4, 49.2, -125.8, -116.4  # The navigation database's box.
MIN_AGL = 200
KINDS = [(1, ("TOWER", "T-L TWR", "ANTENNA", "CTRL TWR", "LIGHTHOUSE")), (2, ("WINDMILL", "WIND")),
         (3, ("BLDG", "BUILDING", "DOME", "HANGAR")), (5, ("STACK", "COOL TWR")), (6, ("RIG", "CRANE")),
         (7, ("POLE", "UTILITY POLE", "FLARE", "MONUMENT", "SPIRE"))]


def kind(text):
    text = text.strip()
    if text == "T-L TWR":
        return 4
    for k, names in KINDS:
        if any(text.startswith(n) for n in names):
            return k
    return 0


def main():
    source = sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, ".build", "assets", "dof", "DAILY_DOF_DAT.ZIP")
    out = sys.argv[2] if len(sys.argv) > 2 else os.path.join(HERE, "..", "data", "obstacles-pnw.json.gz")
    with zipfile.ZipFile(source) as z:
        text = z.read("DOF.DAT").decode("latin-1")
    rows, currency = [], ""

    def angle(deg, minutes, seconds, hemisphere, negative):
        v = int(deg) + int(minutes) / 60 + float(seconds) / 3600
        return -v if hemisphere == negative else v

    for line in io.StringIO(text):
        if "CURRENCY DATE" in line:
            currency = line.split("=")[-1].strip()
            continue
        if len(line) < 95 or not line[83:88].strip().isdigit():
            continue
        try:
            lat = angle(line[35:37], line[38:40], line[41:46], line[46], "S")
            lon = angle(line[48:51], line[52:54], line[55:60], line[60], "W")
            agl, top = int(line[83:88]), int(line[89:94])
        except ValueError:
            continue
        if agl < MIN_AGL or not (SOUTH <= lat <= NORTH and WEST <= lon <= EAST) or not 0 < top < 32768:
            continue
        lit = 0 if line[95] in "NU" else 1
        rows.append([round(lat, 5), round(lon, 5), top, agl, lit, kind(line[62:80])])
    rows.sort()
    data = json.dumps({"source": "FAA Digital Obstacle File", "currency": currency, "fields": ["lat", "lon", "topFt", "aglFt", "lit", "kind"], "obstacles": rows}, separators=(",", ":"))
    with gzip.open(out, "wt", encoding="utf-8", compresslevel=9) as f:
        f.write(data)
    print(f"{len(rows)} obstacles (DOF of {currency}) in {os.path.relpath(out)}, {os.path.getsize(out) / 1e3:.0f} kB")


if __name__ == "__main__":
    main()
