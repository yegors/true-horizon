"""Build the G1000 NXi simulator's navigation database for one region: sim-nxi/data/navdb-<region>.json.gz.

Inputs (not in the repository; fetch them first):
  FAA CIFP, Coded Instrument Flight Procedures (US government work, public domain), as the zip that
      tools/plates/cifp.py sync keeps under .build/assets/plates/cifp/<cycle>/CIFP_<yymmdd>.zip
  OurAirports airports.csv, runways.csv, airport-frequencies.csv (public domain), under
      .build/assets/ourairports/ (https://davidmegginson.github.io/ourairports-data/<name>.csv)

From the project root:
    python -I tools/plates/cifp.py sync --cycles current
    python -I sim-nxi/tools/navdb.py [--cycle 2612] [--region pnw]

What it holds, inside the region's box: airports with their runways, frequencies, minimum sector altitudes and
every procedure (departures, arrivals and approaches, as ARINC 424 legs), VORs, NDBs, localizers and glide
slopes, enroute and terminal waypoints, and the airways that touch the box (whole). Courses are magnetic
unless marked true, distances NM, altitudes feet. The legs are cifp.py's own decoding (leg()), so the two tools
read the FAA's file the same way.

This is not a certified navigation database. It drives a simulator.
"""
import argparse
import csv
import gzip
import json
import re
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent.parent
sys.path.insert(0, str(ROOT / "tools" / "plates"))
sys.dont_write_bytecode = True
import cifp  # noqa: E402

col, latlon, number, altitude, course = cifp.col, cifp.latlon, cifp.number, cifp.altitude, cifp.course

# Regions: south, west, north, east. The box the simulator flies in, with room for a cross-country.
REGIONS = {
    "pnw": (44.4, -125.8, 49.2, -116.4),
}
OURAIRPORTS = ROOT / ".build" / "assets" / "ourairports"
OUT = ROOT / "sim-nxi" / "data"


def inside(box, lat, lon, margin=0.0):
    return lat is not None and box[0] - margin <= lat <= box[2] + margin and box[1] - margin <= lon <= box[3] + margin


def read_extra(stream):
    """The records cifp.read_records does not keep: departures, arrivals, airways, and for approaches the SBAS
    levels of service (continuation records of application type W) and the SBAS path points (channel, reference
    path, glide path angle)."""
    sids, stars, airways, service, paths = {}, {}, {}, {}, {}
    for raw in stream:
        line = raw.rstrip("\r\n")
        if len(line) != 132 or line[0] != "S":
            continue
        section = line[4]
        if section == "P":
            airport, sub = col(line, 7, 10), line[5] if line[5] != " " else line[12]
            if sub == "F" and line[38] not in "01" and line[39] == "W":
                # Level of service authorisations: A/N + a ten-letter name (LPV, LP, LNAV/VNAV, LNAV).
                levels = {}
                for at in range(40, 84, 11):
                    name = line[at + 1:at + 11].strip()
                    if name:
                        levels[name] = line[at] == "A"
                service[(airport, col(line, 14, 19))] = levels
            elif sub == "P" and line[26] == "1":
                gpa = number(line[66:70], 100)
                paths.setdefault((airport, col(line, 14, 19)), {}).update(
                    {"ref": line[32:36].strip(), "gpa": gpa, "tch": number(line[102:108], 10),
                     "width_m": number(line[93:98], 100)})
            elif sub == "P" and line[26] == "2":
                m = re.search(r"(LPV|LP)\s+(\d{5})", line[40:])
                if m:
                    paths.setdefault((airport, col(line, 14, 19)), {}).update({"service": m[1], "channel": int(m[2])})
            if sub in "DE" and line[38] in "01":
                book = sids if sub == "D" else stars
                book.setdefault((airport, col(line, 14, 19)), []).append(line)
        elif section == "E" and line[5] == "R" and line[38] in "01":
            airways.setdefault(col(line, 14, 18), []).append(line)
    return sids, stars, airways, service, paths


# SID route types (ARINC 424 5.7): runway transitions, common route, enroute transitions. T and V are the
# runway and enroute transitions of a vector SID (KBFI KENT1, KPAE PAINE6); F/M/S the FMS ones.
SID_RUNWAY, SID_COMMON, SID_ENROUTE = set("14FT"), set("25M"), set("36SV")
# STAR route types: enroute transitions, common route, runway transitions (7-9 profile descents, F/M/S FMS).
STAR_ENROUTE, STAR_COMMON, STAR_RUNWAY = set("147F"), set("258M"), set("369S")

# The band a COM radio tunes: OurAirports lists military UHF and garbled values (36.1, 569.2) beside the VHF ones.
COM_BAND = (118.0, 136.995)
# OurAirports' own placeholder identifiers for fields with no official one: no avionics database has them.
SYNTHETIC_IDENT = re.compile(r"^[A-Z]{2}-\d+$")


def procedure(airport, ident, lines, resolver, navaids, star):
    out = {"id": ident, "runway": {}, "common": [], "enroute": {}}
    groups = {}
    for line in lines:
        kind, trans = line[19], col(line, 21, 25) or "ALL"
        groups.setdefault((kind, trans), []).append(line)
    for (kind, trans), rows in groups.items():
        legs = [cifp.leg(x, airport, resolver, navaids) for x in rows]
        if star:
            where = "enroute" if kind in STAR_ENROUTE else "common" if kind in STAR_COMMON else "runway"
        else:
            where = "runway" if kind in SID_RUNWAY else "common" if kind in SID_COMMON else "enroute"
        if kind == "0":  # Engine-out departure: not offered.
            continue
        if where == "common":
            out["common"] += legs
        else:
            out[where][trans] = legs
        if kind in "456":
            out["rnav"] = True
    return out


def airway(name, lines, resolver):
    fixes = []
    for line in sorted(lines, key=lambda x: int(x[25:29])):
        ident = col(line, 30, 34)
        where = resolver.fix("", ident, col(line, 35, 36), line[36:38].strip())
        if not where:
            continue
        fixes.append({"id": ident, "lat": where[0], "lon": where[1], "level": line[45], "dir": line[46].strip() or None,
                      "min": altitude(line[83:88]), "max": altitude(line[93:98]),
                      "out": course(line[70:74])[0], "in": course(line[78:82])[0]})
    return {"id": name, "fixes": [{k: v for k, v in f.items() if v is not None} for f in fixes]}


def ourairports(box):
    airports, runways, freqs = {}, {}, {}
    with open(OURAIRPORTS / "airports.csv", newline="", encoding="utf-8") as f:
        for row in csv.DictReader(f):
            try:
                lat, lon = float(row["latitude_deg"]), float(row["longitude_deg"])
            except ValueError:
                continue
            if inside(box, lat, lon, 0.3):
                airports[row["ident"]] = row
                for code in (row["gps_code"], row["icao_code"], row["local_code"]):
                    if code and code not in airports:
                        airports[code] = row
    with open(OURAIRPORTS / "runways.csv", newline="", encoding="utf-8") as f:
        for row in csv.DictReader(f):
            if row["airport_ident"] in airports:
                runways.setdefault(row["airport_ident"], []).append(row)
    with open(OURAIRPORTS / "airport-frequencies.csv", newline="", encoding="utf-8") as f:
        for row in csv.DictReader(f):
            if row["airport_ident"] in airports:
                freqs.setdefault(row["airport_ident"], []).append(row)
    return airports, runways, freqs


SURFACE = [("ASP", "HARD"), ("CON", "HARD"), ("PEM", "HARD"), ("BIT", "HARD"), ("PAVED", "HARD"), ("COP", "HARD"), ("TRTD", "HARD"),
           ("MATS", "HARD"), ("ROOF", "HARD"), ("WOOD", "HARD"), ("STEEL", "HARD"), ("METAL", "HARD"), ("TURF", "TURF"), ("GRS", "TURF"),
           ("GRASS", "TURF"), ("GRV", "GRAVEL"), ("GRAVEL", "GRAVEL"), ("DIRT", "DIRT"), ("WATER", "WATER"),
           ("SAND", "SAND"), ("SNOW", "SNOW")]


def surface(text):
    text = (text or "").upper()
    for key, value in SURFACE:
        if key in text:
            return value
    return "UNKNOWN" if not text else "OTHER"


def com_frequency(row):
    """The frequency in MHz of an OurAirports frequency row, or None when it is not a VHF COM channel."""
    try:
        mhz = float(row["frequency_mhz"])
    except ValueError:
        return None
    return mhz if COM_BAND[0] <= mhz <= COM_BAND[1] else None


def oa_runway_ends(rows):
    """Both ends of each open OurAirports runway as navdb runways (for airports CIFP has no runways for)."""
    runways = []
    for o in rows:
        if o["closed"] == "1":
            continue
        for end in ("le", "he"):
            if not o[end + "_ident"]:
                continue
            try:
                rlat, rlon = float(o[end + "_latitude_deg"]), float(o[end + "_longitude_deg"])
            except ValueError:
                rlat = rlon = None
            ident = o[end + "_ident"]
            runways.append({k: v for k, v in {"id": ident, "lat": rlat, "lon": rlon,
                            "length": number(o["length_ft"] or ""), "width": number(o["width_ft"] or ""),
                            "bearing_true": float(o[end + "_heading_degT"]) if o[end + "_heading_degT"] else None,
                            "elev": number(o[end + "_elevation_ft"] or ""),
                            "surface": runway_surface(ident, o["surface"], rows), "lit": o["lighted"] == "1"}.items()
                            if v is not None})
    return runways


def runway_surface(ident, text, rows):
    """A runway's surface: its own OurAirports text, else WATER for a water runway (16W) or the airport's commonest
    known surface (helipads and runways OurAirports names differently)."""
    value = surface(text)
    if value not in ("UNKNOWN", "OTHER"):
        return value
    if re.fullmatch(r"\d\d[LCR]?W", ident or ""):
        return "WATER"
    known = [surface(o["surface"]) for o in rows if surface(o["surface"]) not in ("UNKNOWN", "OTHER")]
    return max(set(known), key=known.count) if known else value


def airport_elevation(elev, runways):
    """The airport's elevation, or when OurAirports has none, the highest surveyed runway end."""
    if elev is not None:
        return elev
    ends = [r["elev"] for r in runways if r.get("elev") is not None]
    return max(ends) if ends else None


FREQ_TYPES = {"ATIS": "ATIS", "TWR": "TOWER", "TOWER": "TOWER", "GND": "GROUND", "GROUND": "GROUND", "CTAF": "CTAF",
              "UNIC": "UNICOM", "UNICOM": "UNICOM", "APP": "APPROACH", "DEP": "DEPARTURE", "CLD": "CLEARANCE",
              "CLNC": "CLEARANCE", "DEL": "CLEARANCE", "AWOS": "AWOS", "ASOS": "ASOS", "AFIS": "AFIS", "MULTICOM": "MULTICOM",
              "A/D": "APPROACH", "CNTR": "CENTER", "CTR": "CENTER", "FSS": "FSS", "RCO": "FSS", "OPS": "OPS", "PTD": "OPS"}


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("--cycle", help="CIFP cycle, e.g. 2612 (default: the newest here)")
    parser.add_argument("--region", default="pnw", choices=sorted(REGIONS))
    args = parser.parse_args()
    folder = cifp.folder_all
    cycles = sorted(p.name for p in folder.iterdir() if p.is_dir() and re.fullmatch(r"\d{4}", p.name))
    if not cycles:
        sys.exit("No CIFP here: run python -I tools/plates/cifp.py sync --cycles current")
    cycle = args.cycle or cycles[-1]
    zips = sorted((folder / cycle).glob("CIFP_*.zip"))
    if not zips:
        sys.exit(f"No CIFP zip for cycle {cycle}")
    box = REGIONS[args.region]

    archive, stream = cifp.open_member(zips[-1])
    try:
        data = cifp.read_records(stream)
    finally:
        stream.close()
        archive.close()
    archive, stream = cifp.open_member(zips[-1])
    try:
        sids, stars, airways, service, paths = read_extra(stream)
    finally:
        stream.close()
        archive.close()
    resolver = cifp.Resolver(data)
    oa_airports, oa_runways, oa_freqs = ourairports(box)

    out = {"format": "nxi-navdb 1", "cycle": data.header.get("cycle"), "effective": str(data.header.get("effective")),
           "region": args.region, "box": box, "source": "FAA CIFP " + zips[-1].name + "; OurAirports",
           "airports": [], "vors": [], "ndbs": [], "ils": [], "waypoints": [], "airways": []}

    approaches_by, sids_by, stars_by = {}, {}, {}
    for (apt, ident), lines in data.approach_lines.items():
        approaches_by.setdefault(apt, []).append((ident, lines))
    for (apt, ident), lines in sids.items():
        sids_by.setdefault(apt, []).append((ident, lines))
    for (apt, ident), lines in stars.items():
        stars_by.setdefault(apt, []).append((ident, lines))

    for ident, a in sorted(data.airports.items()):
        if not inside(box, a["lat"], a["lon"]):
            continue
        oa = oa_airports.get(ident) or oa_airports.get(a.get("faa") or "") or {}
        navaids = {}
        runways = []
        oa_rw = oa_runways.get(oa.get("ident"), [])
        for rw in sorted(data.runway_idents.get(ident, [])):
            r = data.runways[(ident, rw)]
            name = rw[2:] if rw.startswith("RW") else rw
            extra = {}
            for o in oa_rw:
                if name in (o["le_ident"], o["he_ident"]):
                    extra = {"surface": runway_surface(name, o["surface"], oa_rw), "lit": o["lighted"] == "1",
                             "widthOa": number(o["width_ft"] or "")}
            if "surface" not in extra:
                extra["surface"] = runway_surface(name, "", oa_rw)
            runways.append({k: v for k, v in {"id": name, **r, **extra}.items() if v is not None})
        if not runways:
            # CIFP keeps runway records only for airports with procedures: the rest from OurAirports.
            runways = oa_runway_ends(oa_rw)
        freqs = []
        for f in oa_freqs.get(oa.get("ident"), []):
            mhz = com_frequency(f)
            if mhz is None:
                continue
            kind = f["type"].upper().strip()
            freqs.append({"type": FREQ_TYPES.get(kind, kind), "name": f["description"].strip().upper()[:24], "mhz": mhz})
        entry = {k: v for k, v in a.items() if k not in ("area",) and v is not None}
        entry["elev"] = airport_elevation(entry.get("elev"), runways)
        entry.update({
            "city": (oa.get("municipality") or "").upper() or None,
            "kind": oa.get("type") or "small_airport",
            "use": a.get("use"),
            "runways": runways, "freqs": freqs,
            "msa": cifp.msa(ident, data.msa_lines.get(ident, []), resolver),
            "approaches": [cifp.approach(ident, i, lines, resolver, navaids) for i, lines in approaches_by.get(ident, [])],
            "sids": [procedure(ident, i, lines, resolver, navaids, False) for i, lines in sids_by.get(ident, [])],
            "stars": [procedure(ident, i, lines, resolver, navaids, True) for i, lines in stars_by.get(ident, [])],
        })
        for apch in entry["approaches"]:
            apch.pop("plate_files", None)
            levels = service.get((ident, apch["ident"]))
            if levels:
                apch["service"] = levels
            sbas = paths.get((ident, apch["ident"]))
            if sbas:
                apch["sbas"] = {k: v for k, v in sbas.items() if v is not None}
        out["airports"].append({k: v for k, v in entry.items() if v is not None})

    # Airports CIFP does not carry (private, no instrument procedure): from OurAirports, if they have runways.
    have = {a["ident"] for a in out["airports"]} | {a.get("faa") for a in out["airports"]}
    for code, row in sorted(oa_airports.items()):
        if code != row["ident"] or row["type"] in ("closed", "balloonport") or SYNTHETIC_IDENT.match(code):
            continue
        # The same field under its other codes (KS50 is S50 in CIFP): one entry only.
        if {code, row.get("gps_code"), row.get("local_code"), row.get("icao_code")} & have:
            continue
        lat, lon = float(row["latitude_deg"]), float(row["longitude_deg"])
        if not inside(box, lat, lon):
            continue
        runways = oa_runway_ends(oa_runways.get(code, []))
        freqs = []
        for f in oa_freqs.get(code, []):
            mhz = com_frequency(f)
            if mhz is not None:
                freqs.append({"type": FREQ_TYPES.get(f["type"].upper(), f["type"].upper()),
                              "name": f["description"].strip().upper()[:24], "mhz": mhz})
        # US fields without an ICAO code go by their FAA identifier (S50, 0S9), as the avionics database
        # names them; OurAirports' K-prefixed GPS code for them is its own invention.
        local, gps = row.get("local_code") or "", row.get("gps_code") or ""
        ident = local if gps == "K" + local and re.search(r"\d", local) else gps or code
        if ident in have:
            continue
        have.add(ident)
        out["airports"].append({k: v for k, v in {
            "ident": ident, "faa": local or code, "name": row["name"].upper(),
            "city": (row["municipality"] or "").upper() or None, "kind": row["type"],
            "lat": lat, "lon": lon, "elev": airport_elevation(number(row["elevation_ft"] or ""), runways),
            "private": True, "runways": runways, "freqs": freqs}.items() if v is not None})

    for (ident, region), n in sorted(data.vhf.items()):
        if inside(box, n["lat"], n["lon"], 1.0):
            out["vors"].append({"id": ident, "region": region, **n})
    ndbs = {**{(k[1], k[2]): v for k, v in data.terminal_ndb.items()}, **data.ndb}
    for (ident, region), n in sorted(ndbs.items()):
        if inside(box, n["lat"], n["lon"], 1.0):
            out["ndbs"].append({"id": ident, "region": region, **n})
    # A localizer's antenna stands on its airport: its elevation (the glide slope's, else the field's) keeps
    # the receiver's line of sight from running into the airfield's own ground.
    apt_elev = {a["ident"]: a.get("elev") for a in out["airports"]}
    for (apt, ident), n in sorted(data.localizers.items()):
        if inside(box, n.get("lat"), n.get("lon"), 0.5):
            elev = n.get("gs_elev") if n.get("gs_elev") is not None else apt_elev.get(apt)
            out["ils"].append({"id": ident, "airport": apt, **n, **({"elev": elev} if elev is not None else {})})
    seen = set()
    for (ident, region), (lat, lon) in sorted(data.enroute.items()):
        if inside(box, lat, lon, 1.0):
            out["waypoints"].append({"id": ident, "region": region, "lat": lat, "lon": lon, "kind": "E"})
            seen.add((ident, round(lat, 4), round(lon, 4)))
    for (apt, ident, region), (lat, lon) in sorted(data.terminal.items()):
        if inside(box, lat, lon, 0.5) and (ident, round(lat, 4), round(lon, 4)) not in seen:
            out["waypoints"].append({"id": ident, "region": region, "lat": lat, "lon": lon, "kind": "T", "airport": apt})
            seen.add((ident, round(lat, 4), round(lon, 4)))
    for name, lines in sorted(airways.items()):
        way = airway(name, lines, resolver)
        if any(inside(box, f["lat"], f["lon"]) for f in way["fixes"]):
            out["airways"].append(way)

    OUT.mkdir(parents=True, exist_ok=True)
    path = OUT / f"navdb-{args.region}.json.gz"
    raw = json.dumps(out, separators=(",", ":"), sort_keys=True).encode()
    with gzip.GzipFile(path, "wb", mtime=0) as f:
        f.write(raw)
    print(f"cycle {out['cycle']}: {len(out['airports'])} airports "
          f"({sum(len(a.get('approaches', [])) for a in out['airports'])} approaches, "
          f"{sum(len(a.get('sids', [])) for a in out['airports'])} departures, "
          f"{sum(len(a.get('stars', [])) for a in out['airports'])} arrivals), {len(out['vors'])} VHF navaids, "
          f"{len(out['ndbs'])} NDBs, {len(out['ils'])} localizers, {len(out['waypoints'])} waypoints, "
          f"{len(out['airways'])} airways; {len(raw) / 1e6:.1f} MB, {path.stat().st_size / 1e6:.2f} MB zipped -> "
          f"{path.relative_to(ROOT)}")


if __name__ == "__main__":
    main()
