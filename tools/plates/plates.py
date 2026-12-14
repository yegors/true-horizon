"""Approach plates and other terminal charts, downloaded and kept current on this computer.

Inputs (fetched by this script; nothing here is in the repository):
  FAA d-TPP, the Digital Terminal Procedures Publication. US government work, public domain. 28-day cycle.
    https://www.faa.gov/air_traffic/flight_info/aeronav/digital_products/dtpp/
        names the zips of the current cycle and, 20 days before it starts, of the next one
    https://aeronav.faa.gov/d-tpp/<cycle>/xml_data/d-tpp_Metafile.xml
        every chart of the cycle, by state, city and airport
    https://aeronav.faa.gov/d-tpp/<cycle>/<file>.PDF
        one chart
    https://aeronav.faa.gov/upload_313-d/terminal/DDTPP{A,B,C,D,E}_<yymmdd>.zip
        every chart, in four zips A-D of about 1 GB; E holds change-comparison pages and an XML database
  NAV CANADA Canada Air Pilot (eCAP), (c) NAV CANADA: sold per volume on NAV CANADA's online store
  (products.navcanada.ca). Download the volumes from the store by hand; `nav-canada` then indexes the PDFs
  in the folder you give it. It needs pypdf to read page text.
  OurAirports airports.csv (public domain), only for --bbox: .build/assets/ourairports/airports.csv,
  where tools/navdata.py keeps it.

From the project root:
    python -I tools/plates/plates.py cycles
    python -I tools/plates/plates.py faa --airports KPAE,KBFI,KSEA --dry-run
    python -I tools/plates/plates.py faa --charts approaches,diagrams --bbox 46,-124,49.5,-120
    python -I tools/plates/plates.py faa --charts all --max-gb 5 --prune
    python -I tools/plates/plates.py nav-canada --from C:/Users/you/Downloads/eCAP --dry-run
    python -I tools/plates/plates.py status

`faa` fetches the cycle in effect and, once the FAA has published it, the next one. It reports how much
it will download before it starts, and stops if that is more than --max-gb (1 GB by default). Charts
already here are kept; an interrupted run resumes. A run with nothing new costs a page, two conditional
requests for the metafiles and no downloads.

Output, under .build/assets/plates/ (git-ignored: several GB, rebuilt every cycle):
  faa/<cycle>/charts/<FILE>.PDF   the charts, under the FAA's file names. Pages shared by many airports
                                  (takeoff and alternate minimums, hot spots) are stored once.
  faa/<cycle>/manifest.json       one entry per chart selected by this or an earlier run of the cycle:
                                  airport idents, procedure, chart type, runways, file, size and SHA-256
  faa/<cycle>/d-tpp_Metafile.xml  the FAA's metafile the manifest was made from
  faa/<cycle>/source.json         what was fetched from where, for conditional re-requests
  faa/index.json                  the cycles here, their dates and whether each is complete
  nav-canada/<cycle>/charts/      the eCAP PDFs as you downloaded them, byte for byte; approaches.py reads
                                  them for the panel
  nav-canada/<cycle>/manifest.json  the same format, one entry per chart page, with its page number
  nav-canada/<cycle>/unindexed.json pages no aerodrome or chart title was found on, for checking by eye

Downloads are data. They are parsed (XML with ElementTree, zips with zipfile) and checked (size, CRC,
"%PDF-" header), never run. File names from the metafile are checked against a strict pattern before
they become paths. One request at a time, --delay seconds apart (0.25 by default), with backoff on errors
and on 429/5xx, and a User-Agent that names no one.
"""
import argparse
import contextlib
import csv
import hashlib
import http.client
import json
import logging
import os
import re
import shutil
import ssl
import sys
import time
import unicodedata
import urllib.parse
import xml.etree.ElementTree as ET
import zipfile
import zlib
from datetime import date, datetime, timedelta, timezone
from pathlib import Path

root = Path(__file__).resolve().parent.parent.parent
plates = root / ".build" / "assets" / "plates"
ourairports = root / ".build" / "assets" / "ourairports" / "airports.csv"

USER_AGENT = "plates-sync/1 (Python)"
DTPP_PAGE = "https://www.faa.gov/air_traffic/flight_info/aeronav/digital_products/dtpp/"
DTPP_BASE = "https://aeronav.faa.gov/d-tpp/{}/"
METAFILE = "d-tpp_Metafile.xml"
ZIP_LINK = re.compile(r"https://aeronav\.faa\.gov/[\w/\-]+/DDTPP([A-E])_(\d{6})\.zip", re.I)
PDF_NAME = re.compile(r"[A-Z0-9][A-Z0-9_\-]{0,80}\.PDF")
CYCLE_NAME = re.compile(r"\d{4}")
AIRAC_EPOCH = date(2020, 1, 2)  # AIRAC 2001. Cycles follow every 28 days.
MAX_PDF = 64 << 20  # Largest chart accepted. The largest file in cycle 2612 is 5.2 MB.
ZIP_SHARE = 0.5  # Fetch a whole zip when the missing charts are at least this share of it.

# FAA chart code: (filter group, chart type in the manifest).
CHART_TYPES = {
    "IAP": ("approaches", "approach"),
    "APD": ("diagrams", "airport_diagram"),
    "DP": ("departures", "departure"),
    "ODP": ("departures", "obstacle_departure"),
    "DAU": ("departures", "departure_notes"),  # RNAV DP "attention all users" pages.
    "STR": ("arrivals", "arrival"),
    "MIN": ("minimums", "minimums"),  # Takeoff, alternate and radar minimums, diverse vector areas.
    "HOT": ("hotspots", "hot_spot"),
    "LAH": ("lahso", "lahso"),
}
GROUPS = sorted({group for group, _ in CHART_TYPES.values()} | {"other"})


def say(*parts):
    print(*parts, flush=True)


def human(size):
    for unit in ("B", "KB", "MB", "GB"):
        if size < 1000 or unit == "GB":
            return f"{size:,.0f} {unit}" if unit == "B" else f"{size:,.1f} {unit}"
        size /= 1000
    return ""


def now():
    return datetime.now(timezone.utc)


def stamp(moment):
    return moment.strftime("%Y-%m-%dT%H:%M:%SZ")


def write_json(path, value):
    """Written beside its place and moved in, so a reader never sees half a file."""
    part = path.with_name(path.name + ".part")
    with part.open("w", encoding="utf-8", newline="\n") as f:
        json.dump(value, f, indent=1, ensure_ascii=False)
        f.write("\n")
    os.replace(part, path)


def read_json(path):
    try:
        with path.open(encoding="utf-8") as f:
            return json.load(f)
    except (OSError, ValueError):
        return None


# ---- HTTP ------------------------------------------------------------------------------------
class Http:
    """One request at a time over kept-alive HTTPS connections, spaced by `delay`, retried with backoff."""

    def __init__(self, delay, tries=6):
        self.delay, self.tries = delay, tries
        self.connections = {}
        self.last = 0.0
        self.requests = 0
        self.received = 0
        self.context = ssl.create_default_context()

    def _drop(self, host):
        connection = self.connections.pop(host, None)
        if connection:
            connection.close()

    def _open(self, url, method, headers):
        """Sends one request, following up to five redirects. Returns (response, final url)."""
        for _ in range(6):
            parts = urllib.parse.urlsplit(url)
            if parts.scheme != "https":
                raise RuntimeError(f"refusing a non-HTTPS URL: {url}")
            wait = self.delay - (time.monotonic() - self.last)
            if wait > 0:
                time.sleep(wait)
            connection = self.connections.get(parts.netloc)
            if connection is None:
                connection = http.client.HTTPSConnection(parts.netloc, timeout=60, context=self.context)
                self.connections[parts.netloc] = connection
            sent = {"User-Agent": USER_AGENT, "Accept-Encoding": "identity", **headers}
            try:
                connection.request(method, parts.path + (f"?{parts.query}" if parts.query else ""), headers=sent)
                response = connection.getresponse()
            except Exception:
                self._drop(parts.netloc)
                raise
            self.last = time.monotonic()
            self.requests += 1
            if response.status in (301, 302, 303, 307, 308) and response.getheader("Location"):
                response.read()
                url = urllib.parse.urljoin(url, response.getheader("Location"))
                continue
            return response, url
        raise RuntimeError(f"too many redirects: {url}")

    def _retry(self, attempt, url, why, after=None):
        if attempt == self.tries - 1:
            raise RuntimeError(f"{url}: {why}")
        pause = min(300, after) if after is not None else min(60, 2 ** (attempt + 1))
        say(f"  retry in {pause} s: {why}")
        time.sleep(pause)

    def get(self, url, headers=None, method="GET"):
        """Returns (status, headers, body). 200, 206, 304 and 404 are answers; other failures are retried."""
        for attempt in range(self.tries):
            host = urllib.parse.urlsplit(url).netloc
            try:
                response, _ = self._open(url, method, headers or {})
                body = response.read()  # Empty for HEAD, but read so the connection can be used again.
                self.received += len(body)
            except (OSError, http.client.HTTPException) as e:
                self._drop(host)
                self._retry(attempt, url, e)
                continue
            if response.status in (200, 206, 304, 404):
                return response.status, {k.lower(): v for k, v in response.getheaders()}, body
            after = response.getheader("Retry-After")
            self._retry(attempt, url, f"HTTP {response.status}", int(after) if after and after.isdigit() else None)
        raise AssertionError("unreachable")

    def download(self, url, path, size=None, limit=None, validator=None):
        """Streams url into path, resuming a partial path.part with Range and If-Range. Returns bytes written.

        `validator` (an ETag) lets a part left by an earlier run be resumed rather than fetched again."""
        part = path.with_name(path.name + ".part")
        for attempt in range(self.tries):
            host = urllib.parse.urlsplit(url).netloc
            have = part.stat().st_size if part.exists() else 0
            if size is not None and have > size:
                part.unlink()
                have = 0
            headers = {}
            if have and validator:
                headers = {"Range": f"bytes={have}-", "If-Range": validator}
            elif have:
                part.unlink()  # A part left by an earlier run, with nothing to prove it is the same file.
                have = 0
            try:
                response, _ = self._open(url, "GET", headers)
                if response.status not in (200, 206):
                    response.read()
                    if response.status == 404:
                        raise FileNotFoundError(url)
                    if response.status in (429, 500, 502, 503, 504):
                        after = response.getheader("Retry-After")
                        self._retry(attempt, url, f"HTTP {response.status}",
                                    int(after) if after and after.isdigit() else None)
                        continue
                    raise RuntimeError(f"{url}: HTTP {response.status}")
                validator = response.getheader("ETag") or response.getheader("Last-Modified")
                mode = "ab" if response.status == 206 else "wb"
                length = response.getheader("Content-Length")
                total = (have if mode == "ab" else 0) + int(length) if length and length.isdigit() else None
                if limit is not None and total is not None and total > limit:
                    response.close()
                    self._drop(host)
                    raise RuntimeError(f"{url}: {total} bytes, more than the {limit} allowed")
                with part.open(mode) as f:
                    while True:
                        chunk = response.read(1 << 16)
                        if not chunk:
                            break
                        f.write(chunk)
                        self.received += len(chunk)
                        if limit is not None and f.tell() > limit:
                            raise RuntimeError(f"{url}: more than the {limit} bytes allowed")
                done = part.stat().st_size
                if (total is not None and done != total) or (size is not None and done != size):
                    raise OSError(f"short read, {done} of {total if total is not None else size} bytes")
                os.replace(part, path)
                return done
            except (OSError, http.client.HTTPException) as e:
                if isinstance(e, FileNotFoundError):
                    raise
                self._drop(host)
                self._retry(attempt, url, e)
        raise AssertionError("unreachable")


class RemoteFile:
    """A file on a server read through Range requests, so zipfile can list a zip without fetching it."""

    BLOCK = 1 << 18

    def __init__(self, client, url, size):
        self.client, self.url, self.size = client, url, size
        self.position = 0
        self.blocks = {}

    def seekable(self):
        return True

    def tell(self):
        return self.position

    def seek(self, offset, whence=0):
        base = (0, self.position, self.size)[whence]
        self.position = base + offset
        return self.position

    def read(self, n=-1):
        n = self.size - self.position if n is None or n < 0 else min(n, self.size - self.position)
        out = bytearray()
        while n > 0:
            block, offset = divmod(self.position, self.BLOCK)
            if block not in self.blocks:
                start = block * self.BLOCK
                end = min(self.size, start + self.BLOCK) - 1
                status, _, body = self.client.get(self.url, {"Range": f"bytes={start}-{end}"})
                if status != 206 or len(body) != end - start + 1:
                    raise RuntimeError(f"{self.url}: range request answered {status}")
                self.blocks[block] = body
            data = self.blocks[block][offset:offset + n]
            out += data
            self.position += len(data)
            n -= len(data)
        return bytes(out)


# ---- FAA cycles --------------------------------------------------------------------------------
def airac(day):
    """The AIRAC cycle starting on `day`, as YYNN, or None when no cycle starts then."""
    steps, rest = divmod((day - AIRAC_EPOCH).days, 28)
    if rest:
        return None
    first = -(-(date(day.year, 1, 1) - AIRAC_EPOCH).days // 28)
    return f"{day.year % 100:02d}{steps - first + 1:02d}"


def airac_start(cycle):
    year = 2000 + int(cycle[:2])
    first = -(-(date(year, 1, 1) - AIRAC_EPOCH).days // 28)
    return AIRAC_EPOCH + timedelta(days=28 * (first + int(cycle[2:]) - 1))


def published_cycles(client):
    """The cycles the FAA's d-TPP page offers zips for, oldest first: [(cycle, start date, {letter: url})]."""
    status, _, body = client.get(DTPP_PAGE)
    found = {}
    if status == 200:
        for m in ZIP_LINK.finditer(body.decode("utf-8", "replace")):
            found.setdefault(datetime.strptime(m[2], "%y%m%d").date(), {})[m[1].upper()] = m[0]
    cycles = []
    for day in sorted(found):
        cycle = airac(day)
        if cycle:
            cycles.append((cycle, day, found[day]))
        else:
            say(f"  ignoring zips dated {day}: no AIRAC cycle starts that day")
    if not cycles:  # The page moved or changed. Work out the cycles and let the metafiles confirm them.
        say("  the d-TPP page lists no zips; using the AIRAC calendar, without zips")
        steps = (now().date() - AIRAC_EPOCH).days // 28
        for k in (steps, steps + 1):
            day = AIRAC_EPOCH + timedelta(days=28 * k)
            cycles.append((airac(day), day, {}))
    return cycles


def pick_cycles(published, wanted):
    """current and next by date (a cycle starts at 0901Z), or cycles named outright."""
    moment = now()
    starts = [(c, d, z, datetime(d.year, d.month, d.day, 9, 1, tzinfo=timezone.utc)) for c, d, z in published]
    chosen = []
    for word in wanted:
        if word == "current":
            live = [s for s in starts if s[3] <= moment]
            if live:
                chosen.append(live[-1][:3])
            else:
                say("  no published cycle is in effect yet")
        elif word == "next":
            ahead = [s for s in starts if s[3] > moment]
            if ahead:
                chosen.append(ahead[0][:3])
            else:
                say("  the next cycle is not published yet (the FAA posts it 20 days ahead)")
        elif CYCLE_NAME.fullmatch(word):
            match = [p for p in published if p[0] == word]
            chosen.append(match[0] if match else (word, airac_start(word), {}))
        else:
            raise SystemExit(f"--cycles: '{word}' is not current, next or a cycle such as 2612")
    unique = []
    for item in chosen:
        if item[0] not in [u[0] for u in unique]:
            unique.append(item)
    return unique


# ---- FAA metafile ------------------------------------------------------------------------------
def edate(text):
    """'0901Z  11/26/26' -> datetime."""
    m = re.fullmatch(r"\s*(\d{2})(\d{2})Z\s+(\d{2})/(\d{2})/(\d{2})\s*", text or "")
    if not m:
        return None
    hour, minute, month, day, year = (int(g) for g in m.groups())
    return datetime(2000 + year, month, day, hour, minute, tzinfo=timezone.utc)


def runways(name):
    """Runways a chart names, two-digit as in ARINC 424 ('RWY 4L/R' -> ['04L', '04R'])."""
    found = []
    for group in re.findall(r"\bRWYS?\s+([0-9]{1,2}[LCR]?(?:\s*/\s*(?:[0-9]{1,2}[LCR]?|[LCR]))*)", name):
        number = ""
        for token in re.split(r"\s*/\s*", group):
            if token in ("L", "C", "R"):
                ident = number + token
            else:
                m = re.match(r"(\d+)([LCR]?)", token)
                number = m[1].zfill(2)
                ident = number + m[2]
            if ident not in found:
                found.append(ident)
    return found


def text(element, tag):
    value = element.findtext(tag)
    return value.strip() if value and value.strip() else None


def parse_metafile(path):
    data = path.read_bytes()
    if b"<!DOCTYPE" in data or b"<!ENTITY" in data:
        raise RuntimeError(f"{path}: the metafile declares a DTD or entities, which it never should")
    tree = ET.fromstring(data)
    if tree.tag != "digital_tpp":
        raise RuntimeError(f"{path}: not a d-TPP metafile (root <{tree.tag}>)")
    info = {"cycle": tree.get("cycle"), "effective": edate(tree.get("from_edate")),
            "expires": edate(tree.get("to_edate"))}
    charts, refused = [], 0
    for state in tree.findall("state_code"):
        for city in state.findall("city_name"):
            for airport in city.findall("airport_name"):
                for record in airport.findall("record"):
                    if (text(record, "useraction") or "").upper() == "D":
                        continue  # Deleted this cycle: listed, but no chart.
                    pdf = (text(record, "pdf_name") or "").upper()
                    if not PDF_NAME.fullmatch(pdf):
                        refused += 1
                        continue
                    code = (text(record, "chart_code") or "").upper()
                    name = text(record, "chart_name") or ""
                    m = re.fullmatch(r"(.*?),\s*CONT\.\s*(\d+)", name)
                    charts.append({
                        "icao": (airport.get("icao_ident") or "").strip().upper() or None,
                        "faa": (airport.get("apt_ident") or "").strip().upper() or None,
                        "airport": (airport.get("ID") or "").strip(),
                        "city": (city.get("ID") or "").strip(),
                        "state": (state.get("ID") or "").strip(),
                        "military": airport.get("military") == "Y",
                        "chart_type": CHART_TYPES.get(code, ("other", "other"))[1],
                        "chart_code": code,
                        "chart_name": name,
                        "procedure": m[1] if m else name,
                        "continuation": int(m[2]) if m else 0,
                        "runways": runways(name) if code in ("IAP", "LAH") else [],
                        "amendment": text(record, "amdtnum"),
                        "amendment_date": text(record, "amdtdate"),
                        "procuid": text(record, "procuid"),
                        "faanfd18": text(record, "faanfd18"),
                        "chartseq": text(record, "chartseq"),
                        "changed": text(record, "useraction"),
                        "pdf": pdf,
                    })
    if refused:
        say(f"  passed over {refused} records whose file name is not a plain NAME.PDF")
    return info, charts


def fetch_metafile(client, cycle, folder, source):
    """The cycle's metafile, re-requested only if the FAA has changed it. Returns True when it changed."""
    path = folder / METAFILE
    known = source.get("metafile", {})
    headers = {}
    if path.exists() and known.get("last_modified"):
        headers["If-Modified-Since"] = known["last_modified"]
    if path.exists() and known.get("etag"):
        headers["If-None-Match"] = known["etag"]
    status, answer, body = client.get(DTPP_BASE.format(cycle) + "xml_data/" + METAFILE, headers)
    if status == 304:
        return False
    if status == 404:
        raise FileNotFoundError(f"no metafile for cycle {cycle} yet")
    if status != 200 or not body:
        raise RuntimeError(f"metafile for {cycle}: HTTP {status}")
    folder.mkdir(parents=True, exist_ok=True)
    part = path.with_name(path.name + ".part")
    part.write_bytes(body)
    os.replace(part, path)
    source["metafile"] = {"url": DTPP_BASE.format(cycle) + "xml_data/" + METAFILE, "size": len(body),
                          "last_modified": answer.get("last-modified"), "etag": answer.get("etag"),
                          "fetched": stamp(now())}
    return True


def zip_index(client, zips, source, refresh):
    """name -> [zip letter, size, crc32] from the zips' central directories, read with a few Range requests."""
    if source.get("index") and not refresh:
        return source["index"]
    index, listed = {}, {}
    for letter, url in sorted(zips.items()):
        status, answer, _ = client.get(url, method="HEAD")
        if status != 200 or not answer.get("content-length", "").isdigit():
            say(f"  zip {letter}: HEAD answered {status}; its charts will be fetched one by one")
            continue
        size = int(answer["content-length"])
        old = source.get("zips", {}).get(letter, {})
        if source.get("index") and old.get("etag") == answer.get("etag") and old.get("size") == size:
            index.update({n: v for n, v in source["index"].items() if v[0] == letter})
        else:
            with zipfile.ZipFile(RemoteFile(client, url, size)) as archive:
                for member in archive.infolist():
                    name = member.filename.rsplit("/", 1)[-1].upper()
                    if "/" not in member.filename and PDF_NAME.fullmatch(name):
                        index[name] = [letter, member.file_size, member.CRC]
        listed[letter] = {"url": url, "size": size, "etag": answer.get("etag"),
                          "last_modified": answer.get("last-modified")}
    source["zips"], source["index"] = listed, index
    return index


# ---- Selection ---------------------------------------------------------------------------------
def airport_positions():
    """FAA LID and ICAO ident -> (latitude, longitude), from OurAirports."""
    if not ourairports.exists():
        raise SystemExit(f"--bbox needs {ourairports.relative_to(root)}: fetch it as tools/navdata.py describes")
    positions = {}
    with ourairports.open(encoding="utf-8-sig", newline="") as f:
        for row in csv.DictReader(f):
            try:
                where = (float(row["latitude_deg"]), float(row["longitude_deg"]))
            except ValueError:
                continue
            for key in ("ident", "gps_code", "icao_code", "local_code"):
                code = (row.get(key) or "").strip().upper()
                if code:
                    positions.setdefault(code, where)
    return positions


def select(charts, groups, airports, box):
    chosen = [c for c in charts if CHART_TYPES.get(c["chart_code"], ("other",))[0] in groups]
    if airports:
        chosen = [c for c in chosen if c["icao"] in airports or c["faa"] in airports]
        seen = {c["icao"] for c in charts} | {c["faa"] for c in charts}
        for code in sorted(airports - seen):
            say(f"  {code} has no charts in this cycle")
    if box:
        south, west, north, east = box
        positions = airport_positions()
        inside = {}
        for c in chosen:
            key = (c["icao"], c["faa"])
            if key not in inside:
                where = positions.get(c["icao"] or "") or positions.get(c["faa"] or "")
                inside[key] = bool(where) and south <= where[0] <= north and west <= where[1] <= east
        chosen = [c for c in chosen if inside[(c["icao"], c["faa"])]]
    return chosen


# ---- Files -------------------------------------------------------------------------------------
def check_pdf(path, size=None, crc=None):
    """Size, CRC and header of a chart. Returns (size, sha256) or raises."""
    digest, check, length = hashlib.sha256(), 0, 0
    with path.open("rb") as f:
        head = f.read(5)
        if head != b"%PDF-":
            raise RuntimeError(f"{path.name}: not a PDF")
        f.seek(0)
        while True:
            block = f.read(1 << 20)
            if not block:
                break
            digest.update(block)
            check = zlib.crc32(block, check)
            length += len(block)
    if size is not None and length != size:
        raise RuntimeError(f"{path.name}: {length} bytes, the zip directory says {size}")
    if crc is not None and check != crc:
        raise RuntimeError(f"{path.name}: CRC differs from the zip directory")
    return length, digest.hexdigest()


def chart_key(chart):
    return "|".join((chart["icao"] or "", chart["faa"] or "", chart["chart_code"], chart["chart_name"], chart["pdf"]))


def listed_before(folder):
    """The charts an earlier run of this cycle selected, so that a narrower run does not drop them."""
    manifest = read_json(folder / "manifest.json") or {}
    keys = set()
    for e in manifest.get("plates", []):
        keys.add("|".join((e.get("icao") or "", e.get("faa") or "", e.get("chart_code") or "",
                           e.get("chart_name") or "", (e.get("file") or "").rsplit("/", 1)[-1])))
    return keys


def manifest_entries(charts, files, listed):
    out = []
    for c in charts:
        if c["pdf"] in files and chart_key(c) in listed:
            entry = {k: v for k, v in c.items() if k != "pdf"}
            entry["file"] = f"charts/{c['pdf']}"
            entry["size"], entry["sha256"] = files[c["pdf"]]
            out.append(entry)
    out.sort(key=lambda e: (e["icao"] or e["faa"] or "", e["faa"] or "", e["chartseq"] or "", e["chart_name"]))
    return out


def write_manifest(folder, info, charts, files, listed):
    entries = manifest_entries(charts, files, listed)
    needed = {c["pdf"] for c in charts}
    write_json(folder / "manifest.json", {
        "format": "gnc-plates 1",
        "source": "faa",
        "product": "d-TPP",
        "cycle": info["cycle"],
        "effective": stamp(info["effective"]) if info["effective"] else None,
        "expires": stamp(info["expires"]) if info["expires"] else None,
        "metafile": METAFILE,
        "written": stamp(now()),
        "complete": needed <= set(files),
        "charts_in_cycle": len(charts),
        "files_in_cycle": len(needed),
        "charts": len(entries),
        "files": len({e["file"] for e in entries}),
        "bytes": sum(files[name][0] for name in {e["file"].rsplit("/", 1)[-1] for e in entries}),
        "plates": entries,
    })


def files_here(folder, refresh):
    """Charts already here: name -> (size, sha256). The hash is taken from the manifest when the size still
    matches, and worked out otherwise (a run stopped before it wrote the manifest), or always with --verify."""
    known = {}
    manifest = read_json(folder / "manifest.json") or {}
    for entry in manifest.get("plates", []):
        known[entry.get("file", "").rsplit("/", 1)[-1]] = (entry.get("size"), entry.get("sha256"))
    have = {}
    charts = folder / "charts"
    for path in sorted(charts.iterdir()) if charts.exists() else []:
        name = path.name
        if not (PDF_NAME.fullmatch(name) and path.is_file()):
            continue
        size, sha = known.get(name, (None, None))
        if refresh or not sha or path.stat().st_size != size:
            try:
                size, sha = check_pdf(path)
            except RuntimeError as e:
                say(f"  {name}: {e}; removed")
                path.unlink()
                continue
        have[name] = (size, sha)
    return have


def write_index(source="faa"):
    folder = plates / source
    cycles = []
    for path in sorted(folder.iterdir()) if folder.exists() else []:
        if path.is_dir() and CYCLE_NAME.fullmatch(path.name):
            m = read_json(path / "manifest.json")
            if m:
                cycles.append({k: m.get(k) for k in ("cycle", "effective", "expires", "complete", "charts", "files",
                                                     "bytes")})
    write_json(folder / "index.json", {"source": source, "written": stamp(now()), "cycles": cycles})
    return cycles


class Lock:
    """Keeps two runs (say, the scheduled one and a manual one) out of the same folder."""

    def __init__(self, path):
        self.path = path

    def __enter__(self):
        self.path.parent.mkdir(parents=True, exist_ok=True)
        try:
            if time.time() - self.path.stat().st_mtime > 12 * 3600:
                say(f"  removing a lock left 12 h ago: {self.path}")
                self.path.unlink()
        except OSError:
            pass
        try:
            handle = os.open(self.path, os.O_CREAT | os.O_EXCL | os.O_WRONLY)
        except FileExistsError:
            raise SystemExit(f"another run holds {self.path}; remove it if no run is going")
        os.write(handle, f"{os.getpid()} {stamp(now())}\n".encode())
        os.close(handle)
        return self

    def __exit__(self, *exc):
        self.path.unlink(missing_ok=True)


# ---- FAA sync ----------------------------------------------------------------------------------
def sync_cycle(client, args, cycle, start, zips, groups, airports, box):
    folder = plates / "faa" / cycle
    source = read_json(folder / "source.json") or {}
    say(f"FAA cycle {cycle}, from {start}")
    try:
        changed = fetch_metafile(client, cycle, folder, source)
    except FileNotFoundError as e:
        say(f"  {e}")
        return None
    info, charts = parse_metafile(folder / METAFILE)
    if info["cycle"] != cycle or not info["effective"] or info["effective"].date() != start:
        raise RuntimeError(f"cycle {cycle}: the metafile says cycle {info['cycle']} from {info['effective']}")
    say(f"  metafile {'fetched' if changed else 'unchanged'}: {len(charts):,} charts in "
        f"{len({c['pdf'] for c in charts}):,} files, {info['effective']:%Y-%m-%d} to {info['expires']:%Y-%m-%d}")

    index = zip_index(client, zips, source, changed or args.verify) if zips else source.get("index", {})
    write_json(folder / "source.json", source)
    chosen = select(charts, groups, airports, box)
    wanted = sorted({c["pdf"] for c in chosen})
    have = files_here(folder, args.verify)
    listed = listed_before(folder) | {chart_key(c) for c in chosen}
    for name in list(have):  # A chart the FAA changed under the same name.
        if name in index and index[name][1] != have[name][0]:
            del have[name]
    missing = [n for n in wanted if n not in have]
    known = [n for n in missing if n in index]
    need = sum(index[n][1] for n in known)
    say(f"  selected {len(chosen):,} charts in {len(wanted):,} files; {len(wanted) - len(missing):,} here, "
        f"{len(missing):,} to fetch, {human(need)}"
        + (f" (+{len(missing) - len(known)} of unknown size)" if len(known) < len(missing) else ""))

    # Whole zips where most of a zip is wanted (four requests instead of thousands); single charts otherwise.
    by_zip, singles, whole = {}, [n for n in missing if n not in index], {}
    for n in known:
        by_zip.setdefault(index[n][0], []).append(n)
    for letter, names in sorted(by_zip.items()):
        entry = source.get("zips", {}).get(letter)
        content = sum(v[1] for v in index.values() if v[0] == letter)
        if entry and not args.no_zips and sum(index[n][1] for n in names) >= ZIP_SHARE * content:
            whole[letter] = names
        else:
            singles += names
    singles.sort()
    staged = plates / "faa" / ".staging"
    download = sum(index[n][1] for n in singles if n in index)
    for letter in whole:
        entry = source["zips"][letter]
        part = staged / (entry["url"].rsplit("/", 1)[-1] + ".part")
        done = staged / entry["url"].rsplit("/", 1)[-1]
        download += 0 if done.exists() else entry["size"] - (part.stat().st_size if part.exists() else 0)
    if missing:
        say(f"  plan: {len(singles):,} single charts"
            + (f" and whole zip{'s' if len(whole) > 1 else ''} {', '.join(sorted(whole))}" if whole else "")
            + f"; {human(download)} to download")

    if not missing or args.dry_run:
        if changed or not (folder / "manifest.json").exists() or listed != listed_before(folder):
            if not args.dry_run:
                write_manifest(folder, info, charts, have, listed)
        return {"cycle": cycle, "complete": not missing, "fetched": 0, "bytes": download, "wanted": len(wanted)}
    if download > args.max_gb * 1e9:
        raise SystemExit(f"  {human(download)} to download is more than --max-gb {args.max_gb:g}. "
                         f"Run again with a larger --max-gb to go ahead.")

    (folder / "charts").mkdir(parents=True, exist_ok=True)
    fetched, last_save = 0, time.monotonic()

    def keep(name, size, sha):
        nonlocal fetched, last_save
        have[name] = (size, sha)
        fetched += 1
        if time.monotonic() - last_save > 30:
            write_manifest(folder, info, charts, have, listed)
            last_save = time.monotonic()

    for letter, names in sorted(whole.items()):
        fetch_zip(client, args, folder, letter, source["zips"][letter], names, index, keep)
    for i, name in enumerate(singles, 1):
        path = folder / "charts" / name
        try:
            client.download(DTPP_BASE.format(cycle) + name, path, index.get(name, [None, None])[1], MAX_PDF)
            size, sha = check_pdf(path, *(index[name][1:] if name in index else (None, None)))
        except FileNotFoundError:
            say(f"  {name}: not on the server")
            continue
        except RuntimeError as e:
            path.unlink(missing_ok=True)
            say(f"  {name}: {e}")
            continue
        keep(name, size, sha)
        if i % 100 == 0 or i == len(singles):
            say(f"  {i:,}/{len(singles):,} charts, {human(client.received)} received")
    write_manifest(folder, info, charts, have, listed)
    left = [n for n in wanted if n not in have]
    if left:
        say(f"  {len(left)} charts could not be fetched; run again to retry them")
    return {"cycle": cycle, "complete": not left, "fetched": fetched, "bytes": download, "wanted": len(wanted)}


def fetch_zip(client, args, folder, letter, listed, names, index, keep):
    staging = plates / "faa" / ".staging"
    staging.mkdir(parents=True, exist_ok=True)
    path = staging / listed["url"].rsplit("/", 1)[-1]
    say(f"  zip {letter}: {len(names):,} charts from {path.name}, {human(listed['size'])}")
    if not (path.exists() and path.stat().st_size == listed["size"]):
        client.download(listed["url"], path, listed["size"], validator=listed.get("etag"))
    wanted = set(names)
    try:
        with zipfile.ZipFile(path) as archive:
            for member in archive.infolist():
                name = member.filename.rsplit("/", 1)[-1].upper()
                if "/" in member.filename or name not in wanted:
                    continue
                if member.file_size > MAX_PDF or member.file_size != index[name][1]:
                    say(f"  {name}: {member.file_size} bytes in the zip, refused")
                    continue
                target = folder / "charts" / name
                part = target.with_name(name + ".part")
                with archive.open(member) as source, part.open("wb") as out:  # zipfile checks the CRC.
                    shutil.copyfileobj(source, out, 1 << 20)
                try:
                    size, sha = check_pdf(part, index[name][1], index[name][2])
                except RuntimeError as e:
                    part.unlink(missing_ok=True)
                    say(f"  {name}: {e}")
                    continue
                os.replace(part, target)
                keep(name, size, sha)
    except zipfile.BadZipFile as e:
        path.unlink(missing_ok=True)
        raise RuntimeError(f"{path.name}: {e}; removed, run again to fetch it anew") from e
    if not args.keep_zips:
        path.unlink(missing_ok=True)


def prune(results):
    """Removes cycles that have ended, once the cycle in effect is complete for this run's selection."""
    moment = now()
    folder = plates / "faa"
    live = [r for r in results if r and r["start"] <= moment]
    if not live or not all(r["complete"] for r in live):
        say("prune: the cycle in effect is not complete; nothing removed")
        return
    for path in sorted(folder.iterdir()):
        if not (path.is_dir() and CYCLE_NAME.fullmatch(path.name)):
            continue
        m = read_json(path / "manifest.json") or {}
        ends = m.get("expires")
        if ends and datetime.strptime(ends, "%Y-%m-%dT%H:%M:%SZ").replace(tzinfo=timezone.utc) <= moment:
            shutil.rmtree(path)
            say(f"prune: removed ended cycle {path.name}")
    oldest = min(r["start"] for r in live).date()
    staging = folder / ".staging"
    for path in sorted(staging.iterdir()) if staging.exists() else []:
        m = re.fullmatch(r"DDTPP[A-E]_(\d{6})\.zip(\.part)?", path.name)
        if m and datetime.strptime(m[1], "%y%m%d").date() < oldest:
            path.unlink()
            say(f"prune: removed {path.name}")


def faa(args):
    groups = set(GROUPS) if "all" in args.charts else set(args.charts)
    airports = {a.strip().upper() for a in (args.airports or "").split(",") if a.strip()}
    box = None
    if args.bbox:
        try:
            box = [float(v) for v in args.bbox.split(",")]
        except ValueError:
            box = []
        if len(box) != 4 or not (box[0] < box[2] and box[1] < box[3]):
            raise SystemExit("--bbox wants south,west,north,east in degrees, e.g. 46,-124,49.5,-120")
    client = Http(args.delay)
    with Lock(plates / "faa" / ".lock"):
        published = published_cycles(client)
        say("FAA d-TPP cycles on the FAA's page: " + ", ".join(f"{c} from {d}" for c, d, _ in published))
        results = []
        for cycle, start, zips in pick_cycles(published, args.cycles.split(",")):
            result = sync_cycle(client, args, cycle, start, zips, groups, airports, box)
            if result:
                result["start"] = datetime(start.year, start.month, start.day, 9, 1, tzinfo=timezone.utc)
                results.append(result)
        if not args.dry_run:
            write_index()
            if args.prune:
                prune(results)
    say(f"{client.requests} requests, {human(client.received)} received")
    incomplete = [r["cycle"] for r in results if not r["complete"]]
    if incomplete and not args.dry_run:
        say("incomplete: " + ", ".join(incomplete))
        return 1
    return 0


# ---- NAV CANADA import -------------------------------------------------------------------------
# The eCAP volumes come from NAV CANADA's store, downloaded by hand; this indexes those PDFs. Nothing here
# fetches anything from NAV CANADA. The PDFs are copied unchanged; approaches.py reads the panel's data from them.
NC_SOURCE = "nav-canada"
NC_CREDIT = "© NAV CANADA"
NC_EDITION_DAYS = 56
NC_MAX_FILE = 4 << 30
NC_EFFECTIVE = re.compile(r"\b(?:EFFECTIVE|EN VIGUEUR)\s+0901Z\s+(\d{1,2})\s+([A-Z]{3,4})\.?\s+(\d{4})")
NC_MONTHS = {"JAN": 1, "JANV": 1, "FEB": 2, "FEV": 2, "FEVR": 2, "MAR": 3, "MARS": 3, "APR": 4, "AVR": 4,
             "AVRI": 4, "MAY": 5, "MAI": 5, "JUN": 6, "JUIN": 6, "JUL": 7, "JUIL": 7, "AUG": 8, "AOU": 8,
             "AOUT": 8, "SEP": 9, "SEPT": 9, "OCT": 10, "NOV": 11, "DEC": 12}
NC_IDENT = re.compile(r"(?<![A-Z0-9])C[A-Z][A-Z0-9]{2}(?![A-Z0-9])")
# Words on charts that look like idents. Used only when OurAirports' list of Canadian aerodromes is missing.
NC_NOT_IDENTS = {"CALL", "CAMP", "CANT", "CAPE", "CARE", "CARD", "CARS", "CASE", "CATS", "CAUT", "CHAR", "CHEZ",
                 "CHGD", "CIRC", "CITY", "CLIM", "CLNC", "CLOS", "CLSD", "CNTR", "CODE", "COMM", "CONT", "COPT",
                 "CORR", "COST", "COTE", "COUR", "CRS", "CTAF", "CTRL", "CURR"}
NC_APPROACH = re.compile(
    r"(?:COPTER\s+)?(?:ILS|LOC|LDA|SDF|RNAV|GNSS|GPS|VOR|NDB|TACAN|PAR)\b[^\n]{0,50}?"
    r"(?:\b(?:RWY|PISTE)\s+\d{1,2}[LCR]?\b[^\n]{0,20}|\s[A-Z](?:\s*\((?:TRUE|VRAI)\))?)$")
# (pattern for a title line, chart type, code). Codes follow the FAA's where the chart is the same kind.
NC_KINDS = (
    (re.compile(r"\bSID\b.*\bDEP\b|\bSID\s*\("), "departure", "DP"),
    (re.compile(r"\bSTAR\b.*\bARR\b|\bSTAR\s*\("), "arrival", "STR"),
    (re.compile(r"\b(?:DIVERSE\s+)?DEPARTURE PROCEDURES?\b"), "departure", "DP"),
    (re.compile(r"\bAERODROME CHART\b|\bCARTE D.AERODROME\b|\bHELIPORT CHART\b"), "airport_diagram", "APD"),
    (re.compile(r"\bTAXI CHART\b|\bCARTE DE CIRCULATION\b"), "ground_movement", "GM"),
    (re.compile(r"\bPARKING\b|\bDE-ICING\b|\bSTATIONNEMENT\b|\bDEGIVRAGE\b"), "parking", "PARK"),
    (re.compile(r"\bNOISE ABATEMENT\b|\bATTENUATION DU BRUIT\b"), "noise_abatement", "NOISE"),
    (re.compile(r"\bVISUAL APPROACH\b|\bAPPROCHE VISUELLE\b"), "visual_approach", "VIS"),
)
# NAV CANADA's page identifiers: <ident>-<kind>[-<chart number><page letter>]. Their APD is parking, not a diagram.
NC_PAGE_ID = re.compile(r"(C[A-Z][A-Z0-9]{2})-([A-Z]{2,5})(?:-([A-Z0-9]{1,5}))?")
NC_PAGE_KINDS = {
    "IAP": ("approach", "IAP"),
    "VAP": ("visual_approach", "VIS"),
    "SID": ("departure", "DP"),
    "DP": ("departure", "DP"),
    "STAR": ("arrival", "STR"),
    "AD": ("airport_diagram", "APD"),
    "HP": ("airport_diagram", "APD"),  # Heliport chart.
    "GM": ("ground_movement", "GM"),  # Taxi charts, low-visibility procedures, de-icing.
    "APD": ("parking", "PARK"),
    "NOR": ("noise_abatement", "NOISE"),
}
NC_PREFIX = re.compile(r"(?:SID|STAR|DEPARTURE PROCEDURE)\b(?:\s*\([^)]*\))?")
NC_POSITION = re.compile(r"\s+\d{6}[NS]\s+\d{7}[EW]\s+VAR\b.*$")
NC_COMPUTER_CODE = re.compile(r"\(([A-Z0-9]{2,6}\d?\.(?:[A-Z0-9]{2,6}\d)?)\)")


def plain_upper(line):
    """Upper case without accents, single spaces: 'Carte d'aérodrome' -> "CARTE D'AERODROME"."""
    line = unicodedata.normalize("NFKD", line).encode("ascii", "ignore").decode().upper()
    return " ".join(line.split())


def canadian_aerodromes():
    """Canadian idents -> (name, province) from OurAirports, or {} when it is not here."""
    if not ourairports.exists():
        return {}
    known = {}
    with ourairports.open(encoding="utf-8-sig", newline="") as f:
        for row in csv.DictReader(f):
            if row.get("iso_country") != "CA":
                continue
            entry = ((row.get("name") or "").strip(), (row.get("iso_region") or "CA-").split("-", 1)[1])
            for key in ("ident", "gps_code", "icao_code", "local_code"):
                code = (row.get(key) or "").strip().upper()
                if NC_IDENT.fullmatch(code):
                    known.setdefault(code, entry)
    return known


def nc_page_id(lines):
    """A page by NAV CANADA's own page identifier, printed near its top (CYYZ-SID-1A, CYTZ-AD):
    (ident, identifier, chart type, code, title, prefix) or None. The title is the line that ends in the
    ident, without the aerodrome's position and variation that approach titles carry."""
    for j, line in enumerate(lines[:8]):
        m = NC_PAGE_ID.fullmatch(line)
        if m:
            break
    else:
        return None
    ident = m[1]
    kind, code = NC_PAGE_KINDS.get(m[2], ("other", "OTHER"))
    title, prefix = "", None
    for line in lines[j + 1:]:
        if not prefix:
            p = NC_PREFIX.match(plain_upper(line))
            prefix = p[0] if p else None
        if line.endswith(" " + ident) and not title:
            title = NC_POSITION.sub("", line[:-len(ident)]).strip()
        if title and prefix:
            break
    return ident, m[0], kind, code, " ".join(title.split()), prefix


def nc_title(lines):
    """The chart title among a page's lines, for pages without a page identifier: (chart type, code,
    title as printed) or None. Title lines are in capitals, which keeps prose out."""
    for line in lines:
        if len(line) > 90 or line != line.upper():
            continue
        upper = plain_upper(line)
        for pattern, kind, code in NC_KINDS:
            if pattern.search(upper):
                return kind, code, " ".join(line.split())
        if NC_APPROACH.match(upper):
            return "approach", "IAP", " ".join(line.split())
    return None


def nc_ident(text, known, hint):
    """The aerodrome a page belongs to: the ident it names most often, the file name's ident breaking ties."""
    counts = {}
    for m in NC_IDENT.finditer(plain_upper(text)):
        code = m.group(0)
        if (code in known) if known else (code not in NC_NOT_IDENTS):
            counts[code] = counts.get(code, 0) + 1
    if not counts:
        return hint if hint and (not known or hint in known) else None
    best = max(counts.values())
    tied = [c for c, n in counts.items() if n == best]
    return hint if hint in tied else tied[0]


def nc_edition_dates(text):
    found = []
    for day, month, year in NC_EFFECTIVE.findall(plain_upper(text)):
        try:
            found.append(date(int(year), NC_MONTHS[month], int(day)))
        except (KeyError, ValueError):
            pass
    return found


def nc_read_pages(path):
    """Text of every page of a PDF, parsed by pypdf (pure Python; nothing in the file is run)."""
    try:
        import pypdf  # Only this command needs it: python -m pip install pypdf
    except ImportError:
        raise SystemExit("nav-canada needs pypdf to read page text: python -m pip install pypdf")
    logging.getLogger("pypdf").setLevel(logging.ERROR)
    reader = pypdf.PdfReader(str(path), strict=False)
    if reader.is_encrypted:
        try:
            reader.decrypt("")
        except Exception as e:  # noqa: BLE001 - reported, the file is passed over.
            raise RuntimeError(f"encrypted and cannot be opened without a password: {e}") from e
    pages = []
    for page in reader.pages:
        try:
            pages.append(page.extract_text() or "")
        except Exception:  # noqa: BLE001 - one unreadable page is left unindexed, not the whole volume.
            pages.append("")
    return pages


def nc_index_file(path, known, label):
    """Charts in one PDF, `label` being its original file name: (entries, unindexed pages, edition dates,
    volume, page count)."""
    pages = nc_read_pages(path)
    name_upper = plain_upper(label.rsplit(".", 1)[0].replace("_", " ").replace("-", " "))
    hint = next((c for c in NC_IDENT.findall(name_upper) if not known or c in known), None)
    volume = None
    m = re.search(r"\bE?CAP\s*0?([1-7])\b", name_upper)  # eCAP4, CAP 04 (as in CAP_04_en_20261029.pdf)
    if m:
        volume = int(m[1])
    entries, unindexed, dates, volumes = [], [], [], {}
    previous = None
    page_lines = [[line.strip() for line in text.splitlines() if line.strip()] for text in pages]
    # A volume that prints page identifiers prints one on every chart; its other pages are the cover, the
    # index and notes, whose index lines would otherwise read as chart titles.
    by_ids = [nc_page_id(lines) for lines in page_lines]
    identified = sum(1 for b in by_ids if b) >= max(3, len(pages) // 4)
    for number, (text, lines, by_id) in enumerate(zip(pages, page_lines, by_ids), 1):
        dates += nc_edition_dates(text)
        for v in re.findall(r"\bCAP\s*([1-7])\b", plain_upper(text)):
            volumes[int(v)] = volumes.get(int(v), 0) + 1
        chart_id = None
        if by_id:
            ident, chart_id, kind, code, name, prefix = by_id
            title = (kind, code, name) if name else None
        elif identified:
            ident = title = prefix = None
        else:
            title = nc_title(lines)
            ident = nc_ident(text, known, hint)
            prefix = None
        follows = previous and previous["page"] == number - 1 and ident == previous["icao"]
        if title and ident:
            kind, code, name = title
            m = re.fullmatch(r"(.*?)[\s,]*\((?:CONT'?D|SUITE)\)", name, re.I)
            procedure = m[1] if m else name
            code_match = NC_COMPUTER_CODE.search(plain_upper(procedure))
            if code_match and kind in ("departure", "arrival"):  # "DUSOM TWO DEP (DUSOM2.) DEPARTURE ROUTES"
                procedure = procedure[:code_match.end()].strip()
            if prefix and not plain_upper(name).startswith(prefix.split()[0]):
                name = f"{prefix} {name}"  # "SID (RNAV)" is printed on the line above the procedure's name.
            continuation = (previous["continuation"] + 1 if follows and previous["procedure"] == procedure
                            and previous["chart_type"] == kind else 0)
            entry = {"icao": ident, "faa": None, "chart_type": kind, "chart_code": code, "chart_name": name,
                     "procedure": procedure, "continuation": continuation,
                     "runways": runways(plain_upper(name).replace("PISTE", "RWY")) if kind == "approach" else [],
                     "computer_code": code_match[1] if code_match else None, "chart_id": chart_id,
                     "page": number}
        elif follows:  # A page with the same aerodrome and no title of its own continues the chart before it.
            entry = dict(previous, continuation=previous["continuation"] + 1, page=number)
        else:
            unindexed.append({"page": number, "first_line": " ".join(lines[0].split())[:80] if lines else ""})
            previous = None
            continue
        entries.append(entry)
        previous = entry
    if volume is None and volumes:
        volume = max(volumes, key=volumes.get)
    return entries, unindexed, dates, volume, len(pages)


def nc_edition(text):
    """--edition as a cycle (2611) or a date (2026-10-29) -> start date."""
    if CYCLE_NAME.fullmatch(text):
        return airac_start(text)
    try:
        return date.fromisoformat(text)
    except ValueError:
        raise SystemExit("--edition wants a cycle such as 2611 or a date such as 2026-10-29")


def nc_sources(folder):
    """The user's PDFs under folder, and PDFs inside zips there: [(label, open-bytes function, size)]."""
    found = []
    for path in sorted(folder.rglob("*")):
        if not path.is_file():
            continue
        if path.suffix.lower() == ".pdf":
            found.append((path.name, path, path.stat().st_size))
        elif path.suffix.lower() == ".zip":
            with zipfile.ZipFile(path) as archive:
                for member in archive.infolist():
                    base = member.filename.replace("\\", "/").rsplit("/", 1)[-1]
                    if base.lower().endswith(".pdf") and not member.is_dir() and member.file_size <= NC_MAX_FILE:
                        found.append((base, (path, member.filename), member.file_size))
    return found


def nc_safe_name(name, sha):
    stem = re.sub(r"[^A-Za-z0-9._-]", "_", name.rsplit(".", 1)[0]).strip("._")[:80] or sha[:12]
    return f"{stem}.pdf"


def nav_canada(args):
    source = Path(args.source_folder).expanduser().resolve()
    if not source.is_dir():
        raise SystemExit(f"--from {args.source_folder}: not a folder")
    if plates.resolve() in (source, *source.parents):
        raise SystemExit("--from must be the folder you downloaded the eCAP into, not one under .build/assets/plates")
    known = canadian_aerodromes()
    if not known:
        say(f"  {ourairports.relative_to(root)} is missing: idents are found by pattern only, and airport names "
            "and provinces are left empty. tools/navdata.py describes how to fetch it.")
    found = nc_sources(source)
    if not found:
        raise SystemExit(f"no PDFs or zips of PDFs under {source}")
    say(f"NAV CANADA import: {len(found)} PDFs, {human(sum(size for _, _, size in found))}")

    base = plates / NC_SOURCE
    staging = base / ".staging"
    staging.mkdir(parents=True, exist_ok=True)
    with Lock(base / ".lock"):
        indexed = []  # (label, staged copy, sha256, size, entries, unindexed, dates, volume, pages)
        imported = {}  # sha256 -> "<edition>/<file>", from every edition here, so known files are not parsed again.
        for edition in sorted(base.iterdir()) if base.exists() else []:
            if edition.is_dir() and CYCLE_NAME.fullmatch(edition.name):
                for e in (read_json(edition / "manifest.json") or {}).get("plates", []) +                         (read_json(edition / "unindexed.json") or []):
                    imported.setdefault(e["sha256"], f"{edition.name}/{e['file']}")
        for label, where, size in found:
            staged = staging / f"{len(indexed):04d}.pdf.part"
            digest = hashlib.sha256()
            with contextlib.ExitStack() as stack:
                if isinstance(where, Path):
                    src = stack.enter_context(where.open("rb"))
                else:
                    src = stack.enter_context(stack.enter_context(zipfile.ZipFile(where[0])).open(where[1]))
                out = stack.enter_context(staged.open("wb"))
                head = src.read(5)
                if head != b"%PDF-":
                    say(f"  {label}: not a PDF, passed over")
                    out.close()
                    staged.unlink()
                    continue
                digest.update(head)
                out.write(head)
                while True:
                    block = src.read(1 << 20)
                    if not block:
                        break
                    digest.update(block)
                    out.write(block)
            sha = digest.hexdigest()
            if sha in imported or sha in {item[2] for item in indexed}:
                say(f"  {label}: already imported" + (f" as {imported[sha]}" if sha in imported else ""))
                staged.unlink()
                continue
            started = time.monotonic()
            try:
                entries, unindexed, dates, volume, pages = nc_index_file(staged, known, label)
            except Exception as e:  # noqa: BLE001 - a PDF pypdf cannot read is reported and passed over.
                say(f"  {label}: cannot be read ({e}); passed over")
                staged.unlink()
                continue
            say(f"  {label}: {pages} pages, {len(entries)} indexed, {len(unindexed)} not, "
                f"{time.monotonic() - started:.1f} s" + (f", CAP {volume}" if volume else ""))
            indexed.append((label, staged, sha, size, entries, unindexed, dates, volume, pages))
        if not indexed:
            say("nothing new to import")
            shutil.rmtree(staging, ignore_errors=True)
            return 0

        # The edition: given, or the date the pages say they take effect.
        if args.edition:
            start = nc_edition(args.edition)
        else:
            counts = {}
            for item in indexed:
                for d in item[6]:
                    counts[d] = counts.get(d, 0) + 1
            if not counts:
                raise SystemExit("no 'Effective 0901Z <date>' found on any page; give the edition with --edition, "
                                 "e.g. --edition 2026-10-29 (the store lists each edition's date)")
            start = max(counts, key=counts.get)
        cycle = airac(start)
        if not cycle:
            raise SystemExit(f"{start} is not an AIRAC date; give the edition with --edition")
        effective = datetime(start.year, start.month, start.day, 9, 1, tzinfo=timezone.utc)
        expires = effective + timedelta(days=NC_EDITION_DAYS)
        say(f"  edition {cycle}: {start} to {expires.date()}")

        folder = base / cycle
        old = read_json(folder / "manifest.json") or {}
        old_unindexed = read_json(folder / "unindexed.json") or []
        keep_files = {e["file"] for e in old.get("plates", [])} | {u["file"] for u in old_unindexed}
        plates_out = [e for e in old.get("plates", [])]
        unindexed_out = list(old_unindexed)
        have = {e["sha256"]: e["file"] for e in plates_out} | {u["sha256"]: u["file"] for u in old_unindexed}
        if not args.dry_run:
            (folder / "charts").mkdir(parents=True, exist_ok=True)
        added = 0
        for label, staged, sha, size, entries, unindexed, dates, volume, pages in indexed:
            other = sorted({d for d in dates if d != start})
            if dates and start not in dates:
                say(f"  {label}: its pages say {', '.join(map(str, other))}, not {start}; passed over. "
                    "Import each edition from its own folder.")
                staged.unlink()
                continue
            if sha in have:
                say(f"  {label}: already imported as {have[sha]}")
                staged.unlink()
                continue
            name = nc_safe_name(label, sha)
            if f"charts/{name}" in keep_files:
                name = f"{name[:-4]}-{sha[:8]}.pdf"
            rel = f"charts/{name}"
            for e in entries:
                airport, province = known.get(e["icao"], ("", ""))
                plates_out.append({"icao": e["icao"], "faa": None, "airport": airport, "city": None,
                                   "state": province or None, "military": None, **{k: e[k] for k in (
                                       "chart_type", "chart_code", "chart_name", "procedure", "continuation",
                                       "runways", "computer_code", "chart_id", "page")},
                                   "volume": volume, "file": rel, "size": size, "sha256": sha})
            for u in unindexed:
                unindexed_out.append({"file": rel, "page": u["page"], "first_line": u["first_line"],
                                      "sha256": sha})
            if not entries and not unindexed:
                unindexed_out.append({"file": rel, "page": None, "first_line": "(no pages)", "sha256": sha})
            if args.dry_run:
                staged.unlink()
            else:
                os.replace(staged, folder / rel)
            keep_files.add(rel)
            have[sha] = rel
            added += 1
        shutil.rmtree(staging, ignore_errors=True)
        if args.dry_run:
            say(f"dry run: {added} files would be added to {folder.relative_to(root)}; nothing written")
            return 0
        plates_out.sort(key=lambda e: (e["icao"] or "", e["file"], e["page"] or 0))
        sizes = {rel: (folder / rel).stat().st_size
                 for rel in {e["file"] for e in plates_out} | {u["file"] for u in unindexed_out}}
        write_json(folder / "unindexed.json", unindexed_out)
        write_json(folder / "manifest.json", {
            "format": "gnc-plates 1",
            "source": NC_SOURCE,
            "product": "CAP",
            "cycle": cycle,
            "effective": stamp(effective),
            "expires": stamp(expires),
            "written": stamp(now()),
            "credit": NC_CREDIT,
            "complete": None,
            "volumes": sorted({e["volume"] for e in plates_out if e["volume"]}),
            "charts": len(plates_out),
            "files": len(sizes),
            "bytes": sum(sizes.values()),
            "unindexed_pages": sum(1 for u in unindexed_out if u["page"]),
            "plates": plates_out,
        })
        write_index(NC_SOURCE)
    say(f"  {added} files added; {len(plates_out):,} charts indexed in {folder.relative_to(root)}; "
        f"{sum(1 for u in unindexed_out if u['page']):,} pages not indexed, listed in unindexed.json")
    return 0


def cycles_command(args):
    client = Http(args.delay)
    for cycle, start, zips in published_cycles(client):
        status, answer, _ = client.get(DTPP_BASE.format(cycle) + "xml_data/" + METAFILE, method="HEAD")
        total = 0
        for letter, url in sorted(zips.items()):
            if letter == "E":
                continue  # Change-comparison pages and the XML database, not charts.
            s, a, _ = client.get(url, method="HEAD")
            total += int(a.get("content-length", 0)) if s == 200 else 0
        say(f"FAA {cycle}: from {start} 0901Z to {start + timedelta(days=28)}; metafile "
            f"{'published' if status == 200 else f'HTTP {status}'}; chart zips {human(total)}")
    say("NAV CANADA CAP: not downloaded. Buy and download the eCAP volumes yourself, then "
        "plates.py nav-canada --from <folder>; see docs/systems/guidance/approach-data.md")
    return 0


def status_command(args):
    shown = 0
    for source, label in (("faa", "FAA"), (NC_SOURCE, "NAV CANADA")):
        for c in write_index(source) if (plates / source).exists() else []:
            state = {True: "complete", False: "partial", None: "imported"}[c["complete"]]
            say(f"{label} {c['cycle']}: {c['effective']} to {c['expires']}, {c['charts']:,} charts in "
                f"{c['files']:,} files, {human(c['bytes'] or 0)}, {state}")
            shown += 1
    if not shown:
        say(f"no plates under {plates.relative_to(root)}")
    return 0


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("--delay", type=float, default=0.25, help="seconds between requests (0.25)")
    commands = parser.add_subparsers(dest="command", required=True)
    commands.add_parser("cycles", help="the FAA cycles on offer, and NAV CANADA's status")
    commands.add_parser("status", help="the cycles on this computer")
    f = commands.add_parser("faa", help="fetch FAA d-TPP charts")
    f.add_argument("--charts", default="all", type=lambda s: [w.strip() for w in s.lower().split(",") if w.strip()],
                   help=f"comma list of {', '.join(GROUPS)}, or all (all)")
    f.add_argument("--airports", help="comma list of ICAO idents or FAA LIDs, e.g. KPAE,BFI")
    f.add_argument("--bbox", help="south,west,north,east in degrees (needs OurAirports' airports.csv)")
    f.add_argument("--cycles", default="current,next", help="current, next, or cycles such as 2612 (current,next)")
    f.add_argument("--max-gb", type=float, default=1.0, help="refuse to download more than this (1)")
    f.add_argument("--dry-run", action="store_true", help="report what would be fetched, fetch only metafiles")
    f.add_argument("--verify", action="store_true", help="re-hash charts here and re-read the zip directories")
    f.add_argument("--no-zips", action="store_true", help="fetch every chart singly, never a whole zip")
    f.add_argument("--keep-zips", action="store_true", help="keep whole zips in faa/.staging after unpacking")
    f.add_argument("--prune", action="store_true", help="remove ended cycles once the cycle in effect is complete")
    n = commands.add_parser("nav-canada", help="index eCAP PDFs you bought and downloaded from NAV CANADA")
    n.add_argument("--from", dest="source_folder", required=True, help="the folder holding your eCAP PDFs or zips")
    n.add_argument("--edition", help="the edition as a cycle (2611) or its date (2026-10-29), if the pages do not say")
    n.add_argument("--dry-run", action="store_true", help="index and report, copy nothing")
    args = parser.parse_args()
    if args.command == "faa":
        unknown = set(args.charts) - set(GROUPS) - {"all"}
        if unknown or not args.charts:
            parser.error(f"--charts: unknown {', '.join(sorted(unknown)) or 'empty'}; use {', '.join(GROUPS)} or all")
        if args.delay < 0.1:
            parser.error("--delay below 0.1 s is not polite to the FAA's servers")
    run = {"faa": faa, "nav-canada": nav_canada, "cycles": cycles_command, "status": status_command}
    return run[args.command](args)


if __name__ == "__main__":
    sys.exit(main())
