#!/usr/bin/env python3
"""The panel's blackbox: read its logs, and talk to it over USB.

The logs are ArduPilot DataFlash .BIN files (firmware/panel/Blackbox.h). Each one names
its own record types and fields, so this reader knows nothing about the panel: pymavlink,
MAVExplorer and UAV Log Viewer read the same files.

On the card a session's file is named by when it started, in UTC, and its number:
LOGS/2025-01-01_1200Z_123.BIN. One that never learnt the date has the number alone, LOGS/00000123.BIN,
as every session had before 12 December 2026.

  python tools/blackbox.py info  <log.BIN>         what is in it, and its event log
  python tools/blackbox.py csv   <log.BIN> .private/tables/    one CSV per record type
  python tools/blackbox.py gpx   <log.BIN> .private/track.gpx   the GPS track
  python tools/blackbox.py drive <log.BIN> [--from S] [--until S]   private validation report
  python tools/blackbox.py heading <log.BIN> .private/replay.csv   private heading replay
  python tools/blackbox.py crash <log.BIN>         where a crash was, from the .elf
  python tools/blackbox.py check <log.BIN>         decode every byte; exit 1 if any is wrong
  python tools/blackbox.py replay <log.BIN> .private/replay/   the records a replay feeds the panel (tools/replay.sh)
  python tools/blackbox.py name  <log.BIN>... [--rename]   the name with its date a log would have; and give it

With the panel on USB (needs pyserial: python -m pip install pyserial):

  python tools/blackbox.py stream <port> [--baud 460800] [--out .private/live.BIN] [--show ATT,AIR] [--seconds N]
  python tools/blackbox.py pull   <port> 142 [--baud 460800] [--out <file or folder>] [--core]
  python tools/blackbox.py list   <port>
  python tools/blackbox.py mark   <port>

Reading needs only the standard library.
"""
import argparse
import base64
import binascii
import csv
import datetime
import glob
import hashlib
import math
import os
import re
import struct
import subprocess
import sys
import time

HEAD = b"\xa3\x95"
FMT_TYPE = 128
# DataFlash field codes: struct code and the scale the value is stored at.
CODES = {
    "b": ("b", 1), "B": ("B", 1), "h": ("h", 1), "H": ("H", 1), "i": ("i", 1), "I": ("I", 1),
    "f": ("f", 1), "d": ("d", 1), "n": ("4s", 1), "N": ("16s", 1), "Z": ("64s", 1),
    "c": ("h", 0.01), "C": ("H", 0.01), "e": ("i", 0.01), "E": ("I", 0.01), "L": ("i", 1e-7),
    "M": ("B", 1), "q": ("q", 1), "Q": ("Q", 1),
}
EVENTS = {
    1: "started", 2: "card ready", 3: "takeoff", 4: "landing", 5: "mark", 6: "stream on", 7: "stream off",
    8: "live sensors", 9: "simulator", 10: "card fault", 11: "deleted for room", 12: "pod lost", 13: "pod back",
    14: "GPS fix", 15: "GPS lost", 16: "attitude lost", 17: "attitude back", 18: "altitude source",
    19: "airspeed lost", 20: "airspeed back", 21: "downloaded", 22: "pressed", 23: "pod restarted",
}
PRESSED = 22


def action_names():
    """The panel's actions by number, from enum Action in firmware/panel/PanelUi.h, when it is beside this tool."""
    path = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "firmware", "panel", "PanelUi.h")
    try:
        with open(path, encoding="utf-8") as f:
            text = f.read()
    except OSError:
        return {}
    body = re.search(r"enum Action\b[^{]*\{(.*?)\};", text, re.S)
    if not body:
        return {}
    names = []
    for line in body.group(1).splitlines():
        line = line.split("//")[0]
        names += [n.strip() for n in line.split(",") if re.fullmatch(r"\s*[A-Za-z_]\w*\s*", n)]
    return dict(enumerate(names))


ACTIONS = None
RESETS = {
    0: "unknown", 1: "power on", 2: "reset pin", 3: "restart", 4: "crash", 5: "interrupt watchdog",
    6: "task watchdog", 7: "watchdog", 8: "deep sleep", 9: "brownout", 10: "SDIO", 11: "USB", 12: "JTAG",
    13: "eFuse", 14: "power glitch", 15: "CPU lockup",
}
ENDS = ["recording", "power off", "brownout", "crash", "watchdog", "restart", "reset", "unknown"]
GPS_EPOCH = datetime.datetime(1980, 1, 6, tzinfo=datetime.timezone.utc)
LEAP_SECONDS = 18


class Format:
    def __init__(self, type_, length, name, fmt, labels):
        self.type, self.length, self.name, self.format = type_, length, name, fmt
        self.labels = labels.split(",") if labels else []
        self.codes = [CODES[c] for c in fmt]
        self.struct = struct.Struct("<" + "".join(c[0] for c in self.codes))
        self.units = [""] * len(self.labels)
        self.ok = self.struct.size + 3 == length and len(self.labels) == len(fmt)

    def decode(self, payload):
        out = {}
        for label, (code, scale), value in zip(self.labels, self.codes, self.struct.unpack(payload)):
            if isinstance(value, bytes):
                value = value.split(b"\0", 1)[0].decode("utf-8", "replace")
            elif scale != 1:
                value = value * scale
            out[label] = value
        return out


def text(raw):
    return raw.split(b"\0", 1)[0].decode("ascii", "replace")


class Reader:
    """Decodes DataFlash bytes, fed in pieces of any size. Skips what it cannot place and counts it."""

    def __init__(self):
        self.formats = {FMT_TYPE: None}
        self.units, self.fmtu = {}, {}
        self.buffer = bytearray()
        self.skipped = 0
        self.count = {}

    def feed(self, data):
        self.buffer += data
        out = []
        b = self.buffer
        i = 0
        while True:
            j = b.find(HEAD, i)
            if j < 0:
                keep = 1 if b.endswith(HEAD[:1]) else 0
                self.skipped += len(b) - i - keep
                i = len(b) - keep
                break
            self.skipped += j - i
            i = j
            if i + 3 > len(b):
                break
            t = b[i + 2]
            if t == FMT_TYPE:
                length = 89
            elif t in self.formats and self.formats[t]:
                length = self.formats[t].length
            else:  # Not a type this log has described: not a record start.
                self.skipped += 1
                i += 1
                continue
            if i + length > len(b):
                break
            payload = bytes(b[i + 3:i + length])
            i += length
            record = self.decode(t, payload)
            if record:
                out.append(record)
        del b[:i]
        return out

    def decode(self, t, payload):
        if t == FMT_TYPE:
            type_, length, name, fmt, labels = struct.unpack("<BB4s16s64s", payload)
            try:
                f = Format(type_, length, text(name), text(fmt), text(labels))
            except KeyError:
                return None
            if f.ok:
                self.formats[type_] = f
            return ("FMT", {"Type": type_, "Length": length, "Name": f.name, "Format": f.format,
                            "Columns": ",".join(f.labels)})
        f = self.formats[t]
        values = f.decode(payload)
        self.count[f.name] = self.count.get(f.name, 0) + 1
        if f.name == "UNIT":
            self.units[chr(values["Id"] & 255)] = values["Label"]
        elif f.name == "FMTU":
            target = self.formats.get(values["FmtType"])
            if target:
                ids = values["UnitIds"]
                target.units = [self.units.get(c, "") for c in ids[:len(target.labels)]]
        return (f.name, values)


def read_log(path):
    reader = Reader()
    with open(path, "rb") as f:
        data = f.read()
    records = reader.feed(data)
    return reader, records


def utc_offset(records):
    """Seconds to add to TimeUS / 1e6 for UTC, from the first GPS record with a week."""
    for name, r in records:
        if name == "GPS" and r.get("GWk"):
            utc = GPS_EPOCH + datetime.timedelta(weeks=r["GWk"], milliseconds=r["GMS"] - LEAP_SECONDS * 1000)
            return utc.timestamp() - r["TimeUS"] / 1e6
    return None


NAME = re.compile(r"^(?:\d{4}-\d{2}-\d{2}_\d{4}Z_(\d{1,10})|(\d{8}))\.(BIN|CORE)$", re.I)


def name_session(name):
    """The session a file's name is of, in either form the panel gives (Blackbox.h, fileSession), or None."""
    m = NAME.match(os.path.basename(name))
    return int(m.group(1) or m.group(2)) if m else None


def log_session(records):
    """The session's number as the log has it: the BOOT record's, or the card's when it gave the number
    (the first BOOT is written before it has), or 0."""
    session = max((r.get("Sess", 0) for n, r in records if n == "BOOT"), default=0)
    return session or next((r["Value"] for n, r in records if n == "EV" and r["Id"] == 2 and r["Value"] > 0), 0)


def dated_name(records, session, kind="BIN"):
    """The name the panel gives this session's file (Blackbox.h, fileName): its start in UTC and its number,
    or the number alone when the GPS never gave the date. The start is the log's own, so a log copied off a
    panel that named it by number gets the name the panel would give it now."""
    offset = utc_offset(records)
    if offset is None:
        return f"{session:08d}.{kind}"
    start = datetime.datetime.fromtimestamp(offset, datetime.timezone.utc)
    return f"{start:%Y-%m-%d_%H%MZ}_{session}.{kind}"


def stamp(us, offset):
    if offset is None:
        return f"{us / 1e6:10.3f}s"
    return datetime.datetime.fromtimestamp(us / 1e6 + offset, datetime.timezone.utc).strftime("%Y-%m-%d %H:%M:%S.%f")[:-3]


def describe(name, r):
    if name == "MSG":
        return r["Message"]
    if name == "EV":
        if r["Id"] == PRESSED:
            global ACTIONS
            if ACTIONS is None:
                ACTIONS = action_names()
            action, arg = (r["Value"] >> 16) & 0xffff, r["Value"] & 0xffff
            return f"pressed: {ACTIONS.get(action, action)}" + (f" {arg}" if arg else "")
        return f"event: {EVENTS.get(r['Id'], r['Id'])}" + (f" ({r['Value']})" if r["Value"] else "")
    if name == "ALRT":
        return f"alert: {r['Text'] or 'clear'}"
    if name == "BOOT":
        end = ENDS[r["PrevEnd"]] if r["PrevEnd"] < len(ENDS) else r["PrevEnd"]
        prev = f", session {r['Prev']} before it ran {r['PrevUp']} s and ended: {end}" if r["Prev"] else ""
        # Logs from before the firmware had a version carry only when it was built.
        firmware = f"firmware {r['Ver']}+{r['Git']}, " if r.get("Ver") else ""
        return f"boot: {RESETS.get(r['Reason'], r['Reason'])}, start {r['Boots']}, {firmware}built {r['Build']}{prev}"
    if name == "CRSH":
        # A watchdog's dump has no exception: what is in its two registers then is left over, not a cause.
        cause = r["Cause"] & 0x7FFFFFFF
        registers = f" mcause=0x{r['Cause']:x} mtval=0x{r['Tval']:x}" if cause < 64 else " (no exception: a watchdog)"
        return f"crash: task {r['Task']} pc=0x{r['PC']:08x} ra=0x{r['RA']:08x}{registers}"
    return None


def cmd_info(args):
    reader, records = read_log(args.file)
    offset = utc_offset(records)
    times = [r["TimeUS"] for _, r in records if "TimeUS" in r]
    print(f"{args.file}: {os.path.getsize(args.file)} bytes, {len(records)} records, {reader.skipped} bytes skipped")
    if times:
        print(f"  {stamp(min(times), offset)} to {stamp(max(times), offset)}, {(max(times) - min(times)) / 1e6:.1f} s")
    print("  " + ", ".join(f"{k} {v}" for k, v in sorted(reader.count.items())))
    print()
    # Each event also has its line in the log, which tells it better; --all shows them too.
    # A long line was split into MSG records with the same time: put it back together.
    held, held_at = None, None
    for name, r in records:
        if name == "EV" and not args.all:
            continue
        line = describe(name, r)
        if not line:
            continue
        if name == "MSG" and held is not None and held_at == r["TimeUS"] and held_msg and piece >= 50:
            held += " " + line
            piece = len(line)
            continue
        if held is not None:
            print(f"{stamp(held_at, offset)}  {held}")
        held, held_at, held_msg, piece = line, r["TimeUS"], name == "MSG", len(line)
    if held is not None:
        print(f"{stamp(held_at, offset)}  {held}")


def cmd_csv(args):
    reader, records = read_log(args.file)
    os.makedirs(args.out, exist_ok=True)
    only = set(args.only.split(",")) if args.only else None
    writers, files = {}, []
    by_name = {f.name: f for f in reader.formats.values() if f}
    start = min((r["TimeUS"] for _, r in records if "TimeUS" in r), default=0)
    for name, r in records:
        if name in ("FMT", "UNIT", "MULT", "FMTU") or (only and name not in only):
            continue
        if name not in writers:
            f = open(os.path.join(args.out, f"{name}.csv"), "w", newline="")
            files.append(f)
            fmt = by_name[name]
            w = csv.writer(f)
            w.writerow(["Time_s"] + [f"{l}[{u}]" if u else l for l, u in zip(fmt.labels, fmt.units)])
            writers[name] = w
        writers[name].writerow([f"{(r.get('TimeUS', start) - start) / 1e6:.3f}"] + list(r.values()))
    for f in files:
        f.close()
    print(f"Wrote {len(files)} files to {args.out}")


def cmd_heading(args):
    """Export a private heading replay. Trimming or rotating cannot anonymize a route."""
    print("Private recording. Keep the export out of Git and public reports.", file=sys.stderr)
    reader, records = read_log(args.file)
    start = min((r["TimeUS"] for _, r in records if "TimeUS" in r), default=0)
    end = max((r["TimeUS"] for _, r in records if "TimeUS" in r), default=0)
    first, last = start + args.trim * 1e6, end - args.trim * 1e6
    turn = args.turn
    yaw, last_us, written = None, None, None
    gps = {"epoch": 0, "gms": None, "track": float("nan"), "knots": float("nan"), "sigma": 30.0, "fix": 0}
    rows = 0
    with open(args.out, "w", newline="") as f:
        f.write("t_s,yaw_deg,compass_deg,epoch,track_deg,knots,track_sigma,fix\n")
        for name, r in records:
            if name == "GPS":
                if r["GMS"] != gps["gms"]:
                    gps["gms"] = r["GMS"]
                    gps["epoch"] += 1
                good = r["Status"] >= 3 and r["HAcc"] < 50
                knots = r["Spd"] * 1.943844
                gps.update(track=r["GCrs"], knots=knots, fix=int(good),
                           sigma=2.0 if knots > 10 else 5.0 if knots > 5 else 30.0)
            elif name == "ATT":
                us = r["TimeUS"]
                rate = r["Turn"]  # Not `turn`: under that name it replaced --turn, and no bearing was turned.
                if rate != rate:  # No attitude: the yaw is lost with it.
                    yaw = None
                elif yaw is None:
                    yaw = 0.0
                else:
                    yaw = (yaw + rate * (us - last_us) / 1e6) % 360
                last_us = us
                if written is not None and us - written < 90000:  # Ten lines a second: the yaw at full rate.
                    continue
                written = us
                if us < first or us > last:
                    continue
                compass = (r["Yaw"] + turn) % 360 if r["HdgM"] and r["Yaw"] == r["Yaw"] else float("nan")
                track = (gps["track"] + turn) % 360
                f.write(f"{(us - first) / 1e6:.3f},{'nan' if yaw is None else f'{yaw:.2f}'},{compass:.1f},"
                        f"{gps['epoch']},{track:.1f},{gps['knots']:.1f},{gps['sigma']:.0f},{gps['fix']}\n")
                rows += 1
    print(f"Wrote {rows} lines to {args.out}")


# ---- The drive report --------------------------------------------------------------------------------
KT, FT = 1.943844, 3.28084
BANDS = (("stopped", 0, 2), ("10 to 25 kt", 10, 25), ("25 to 40 kt", 25, 40), ("40 to 55 kt", 40, 55),
         ("55 to 70 kt", 55, 70))
VERDICTS = {0: "agree", 1: "disagree", 2: "compass left out", 3: "GPS left out"}
# What a drive must show (docs/certification/drives.md says why each).
LIMITS = {"fix_s": 60, "heading_median": 3, "heading_p95": 8, "turn_rate": 1, "roll_p95": 5, "attitude_out": 0.1,
          "static_ft": 30, "pod_linked": 99, "pod_gap_s": 2, "ias_floor_kt": 15, "fps_p5": 14,
          "gps_heard": 99}
# The airspeed as the panel's tape reads it: the pod's, eased over this long (ShownSpeed, FlightScreen.h).
SHOWN_SPEED_S = 0.5


def shown_speed(samples, seconds=SHOWN_SPEED_S):
    """The airspeed as read, from (time, airspeed as the pod sent it): eased, and taken as it is from nothing,
    to nothing and after a second and a half without one, as the panel does."""
    out, kt, at = [], None, None
    for t, live in samples:
        if not _ok(live) or kt is None or not _ok(kt) or live <= 0 or kt <= 0 or t - at > 1.5:
            kt = live
        else:
            kt += (1 - math.exp(-(t - at) / seconds)) * (live - kt)
        at = t
        out.append(kt)
    return out


def _steadiness(air):
    """How steady the airspeed is at a speed held: over each ten seconds in which the groundspeed, above
    40 kt, stayed within 1.5 kt, the spread of the airspeed and how often its whole-knot figure changed, as
    the pod sent it and as it is read. None with under three such stretches."""
    def spread(values):
        mean = sum(values) / len(values)
        return math.sqrt(sum((v - mean) ** 2 for v in values) / len(values))

    def changes(values, seconds):
        figures = [round(v) for v in values]
        return sum(a != b for a, b in zip(figures, figures[1:])) / seconds

    shown = shown_speed([(t, ias) for t, ias, _ in air])
    found, i = [], 0
    while i < len(air):
        j = i
        while j < len(air) and air[j][0] - air[i][0] < 10:
            j += 1
        part = air[i:j]
        speeds = [gs for _, _, gs in part]
        seconds = part[-1][0] - part[0][0]
        if j < len(air) and len(part) >= 50 and seconds > 9 and min(speeds) >= 40 and max(speeds) - min(speeds) < 1.5 \
                and all(_ok(ias) and ias > 0 for _, ias, _ in part):
            sent = [ias for _, ias, _ in part]
            found.append((spread(sent), changes(sent, seconds), spread(shown[i:j]), changes(shown[i:j], seconds)))
            i = j
        else:
            i += max(1, len(part) // 10)
    if len(found) < 3:
        return None
    return [_median([f[k] for f in found]) for k in range(4)] + [len(found)]


def _wrap(a):
    return (a + 180) % 360 - 180


def _pct(values, p):
    values = sorted(values)
    return values[min(len(values) - 1, int(p / 100 * len(values)))] if values else float("nan")


def _median(values):
    return _pct(values, 50)


def _ok(x):
    return x is not None and x == x and abs(x) != float("inf")


def _pressure_ft(hpa, setting_inhg):
    return 145366.45 * (1 - (hpa / (setting_inhg * 33.8639)) ** 0.190284)


def banner_names():
    """The alert banners, from the bold capitals of docs/systems/alerting.md when it is beside this tool: an
    alert's text that is not one of them is counted and not written, as it could name a place."""
    path = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "docs", "systems", "alerting.md")
    try:
        with open(path, encoding="utf-8") as f:
            return set(re.findall(r"\*\*([A-Z][A-Z /.']+)\*\*", f.read()))
    except OSError:
        return set()


def _line(xs, ys):
    """The least-squares line through the points: slope, intercept, r squared and the spread left over."""
    n = len(xs)
    mx, my = sum(xs) / n, sum(ys) / n
    sxx = sum((x - mx) ** 2 for x in xs)
    syy = sum((y - my) ** 2 for y in ys)
    if not sxx or not syy:
        return None
    k = sum((x - mx) * (y - my) for x, y in zip(xs, ys)) / sxx
    c = my - k * mx
    left = [y - (k * x + c) for x, y in zip(xs, ys)]
    return k, c, 1 - sum(v * v for v in left) / syy, math.sqrt(sum(v * v for v in left) / n)


class _Latest:
    """The newest of a record type as the log is read in order."""

    def __init__(self):
        self.r = None

    def get(self, key, now, age=1.0):
        if self.r is None or now - self.r["TimeUS"] / 1e6 > age:
            return float("nan")
        return self.r.get(key, float("nan"))


def drive_report(path, trim, banners, span=None, carried=True):
    """One drive as a section of Markdown with no position in it: no latitude or longitude, no place's name,
    no altitude (differences only) and no time of day. What is measured in motion leaves out the first and
    last `trim` seconds, to reduce endpoint detail; or, with `span`, is only what lies between
    those two times in seconds from power-on (None for an end left open), for a part of a drive on its own.
    `carried` False: the pod was left behind on purpose, so a link never made is not a failure."""
    reader, records = read_log(path)
    out = []
    times = [r["TimeUS"] for _, r in records if "TimeUS" in r]
    if not times:
        return ["### Private drive analysis", "", "No records.", ""]
    start, end = min(times) / 1e6, max(times) / 1e6
    first, last = start + trim, end - trim
    if span and span[0] is not None:
        first = max(first, start + span[0])
    if span and span[1] is not None:
        last = min(last, start + span[1])
    boots = [r for n, r in records if n == "BOOT"]
    rows = []  # (figure, value, limit, passed or None)

    def row(figure, value, limit="", passed=None):
        rows.append((figure, value, limit, "" if passed is None else "Pass" if passed else "**Fail**"))

    # One pass in the log's order: each GPS epoch is judged against the newest of the others.
    att, env, air, hdg, pod_r = _Latest(), _Latest(), _Latest(), _Latest(), _Latest()
    pitot = {}  # Ten seconds each: the pitot's pressure, the speed, and each static source's altitude less GPS's.
    gps_seen, fix_at, fix_sats, sats = None, None, None, []
    gps_last, gps_gap_s, gps_gaps = None, 0.0, 0  # Each epoch's time; the time and the number of gaps over a second.
    heard_at = None  # When the receiver first had a satellite in view (SKY): under a roof it has none.
    heading_err, heading_kind, turn_err, roll_turns, ias_gs = [], None, [], [], []
    heading_pairs, variations = [], []
    bands = {name: {"s": 0.0, "cabin": [], "pod": [], "between": []} for name, _, _ in BANDS}
    att_rows = att_out = 0  # From moving off: before it, the unit is being set in its place and turned about.
    att_before, att_gaps, moved_at = 0.0, [], None  # Seconds with none before then; (time, none) of each ATT.
    verdict_s, hdg_last = {}, None
    pod_rows = drops = 0
    pod_s = pod_linked_s = 0.0  # By time, not by records: the pod's are written at the rate its samples come.
    pod_gap, pod_lost_at, pod_was, pod_at = 0.0, None, None, None
    signal, restarts = [], 0
    air_rows = []  # (time, airspeed as the pod sent it, groundspeed) in the part measured.
    fps, worst, step, write_worst = [], [], [], []
    health, levels, chip_c = None, set(), []  # The last HLTH record, the interference levels seen, the chip's temperatures.
    alerts, other_alerts, chips, messages = {}, 0, {}, []
    prev_track = None
    for name, r in records:
        t = r.get("TimeUS", 0) / 1e6
        inside = first <= t <= last
        if name == "ATT":
            att.r = r
            att_gaps.append((t, r["Roll"] != r["Roll"]))
        elif name == "ENV":
            env.r = r
        elif name == "AIR":
            air.r = r
            if inside and _ok(r["IAS"]) and _ok(r["GS"]) and r["GS"] > 15:
                ias_gs.append(r["IAS"] - r["GS"])
            if inside and _ok(r["GS"]):
                air_rows.append((t, r["IAS"], r["GS"]))
        elif name == "HDG":
            hdg.r = r
            if hdg_last is not None and t - hdg_last[0] < 2:
                verdict_s[hdg_last[1]] = verdict_s.get(hdg_last[1], 0) + t - hdg_last[0]
            hdg_last = (t, r["Ver"])
        elif name == "POD":
            pod_r.r = r
            pod_rows += 1
            linked = bool(r["Conn"])
            if pod_at is not None:
                pod_s += min(t - pod_at, 2)
                pod_linked_s += min(t - pod_at, 2) if pod_was else 0
            pod_at = t
            if linked and r.get("Sig", 0) < 0:
                signal.append(r["Sig"])
            if pod_was and not linked:
                drops += 1
                pod_lost_at = t
            if linked and pod_lost_at is not None:
                pod_gap = max(pod_gap, t - pod_lost_at)
                pod_lost_at = None
            pod_was = linked
        elif name == "PERF":
            if t - start > 15:  # Start-up draws its own way.
                fps.append(r["FPS"]), worst.append(r["Worst"]), step.append(r["Step"])
            write_worst.append(r["WMax"])
        elif name == "ALRT":
            if r["Text"]:
                if r["Text"] in banners:
                    alerts[r["Text"]] = alerts.get(r["Text"], 0) + 1
                else:
                    other_alerts += 1
        elif name == "MSG":
            m = r["Message"]
            chip = re.search(r"HEADING (HDG [A-Z]+|references agree)", m)
            if chip:
                chips[chip.group(1)] = chips.get(chip.group(1), 0) + 1
            if "the loop was at" in m or re.search(r"BBOX (crash|older crash dump) in task", m):
                messages.append(re.sub(r"^.*BBOX ", "", m).strip())
            if re.search(r"TICK stopped|TICK counters|IMU port changed|IMU the sensor started again|CLOCK .* (jumped|stopped)|"
                         r"TERRAIN (slow request|a request has run)|BBOX an earlier restart|GPS link in the last minute", m):
                messages.append(m.strip())
            if "Pod restarted" in m:
                restarts += 1
                messages.append(re.sub(r"^.*(Pod restarted)", r"\1", m).strip())
            if re.search(r"Pod: .*(unasked|started again|watchdog|panic|brownout)", m):
                messages.append(re.sub(r"^.*(Pod: )", r"\1", m).strip())
            if re.search(r"Pod link lost \(.*signal", m):
                messages.append(re.sub(r"^.*(Pod link lost)", r"\1", m).strip())
        elif name == "HLTH":
            health = r
            chip_c.append(r["ChpT"])
            levels.add((r["Jam"], r["Spf"]))
        elif name == "SKY":
            if heard_at is None and r["GV"] + r["EV"] + r["BV"] + r["SV"] + r["OV"] > 0:
                heard_at = t
        elif name == "GPS":
            if gps_seen is None:
                gps_seen = t
            # The receiver reports 5 times a second, fix or none: a gap is its reports not reaching the panel.
            if gps_last is not None and t - gps_last > 1:
                gps_gap_s += t - gps_last
                gps_gaps += 1
            gps_last = t
            fixed = r["Status"] >= 3 and r["HAcc"] < 50
            if fixed and fix_at is None:
                fix_at, fix_sats = t - gps_seen, r["NSats"]
            if not fixed:
                prev_track = None
                continue
            knots = r["Spd"] * KT
            if moved_at is None and knots > 5:
                moved_at = t
            sats.append(r["NSats"])
            track_rate = None
            dt = t - prev_track[0] if prev_track is not None else 0  # Since the fix before, for the time in a band.
            if prev_track is not None and 0 < t - prev_track[0] < 1.5:
                track_rate = _wrap(r["GCrs"] - prev_track[1]) / (t - prev_track[0])
            prev_track = (t, r["GCrs"])
            if not inside:
                continue
            # The heading against the track, on the straights: in a turn a car's nose leads its track.
            if knots > 10 and track_rate is not None and abs(track_rate) < 2:
                shown, reference = hdg.get("Hdg", t), hdg.get("GHdg", t)
                if _ok(shown):
                    # Magnetic, as is the panel's own GPS reference: the two give the variation it used.
                    heading_pairs.append((shown, r["GCrs"]))
                    if _ok(reference):
                        variations.append(_wrap(r["GCrs"] - reference))
                else:
                    shown = att.get("Yaw", t, .3)
                    if _ok(shown):
                        heading_err.append(abs(_wrap(shown - r["GCrs"])))
                        heading_kind = "the heading shown, magnetic where the compass gave it,"
            turn = att.get("Turn", t, .3)
            if knots > 10 and track_rate is not None and _ok(turn):
                turn_err.append(abs(turn - track_rate))
                # A filter that took the turn's side force for gravity would lean by the turn's bank.
                if abs(math.degrees(math.atan(r["Spd"] * math.radians(turn) / 9.80665))) > 5:
                    roll = att.get("Roll", t, .3)
                    if _ok(roll):
                        roll_turns.append(abs(roll))
            # Each static source's altitude, at the altimeter's setting, less GPS's.
            setting, vacc = air.get("Baro", t, 3), r.get("VAcc", float("nan"))
            if _ok(setting) and setting > 20 and _ok(vacc) and vacc < 10:
                gps_ft = r["Alt"] * FT
                cabin, pod = env.get("CPrs", t, 3), env.get("PPrs", t, 3)
                for band, low, high in BANDS:
                    if low <= knots < high:
                        b = bands[band]
                        b["s"] += min(dt, 1) if dt > 0 else 0
                        if _ok(cabin) and cabin > 300:
                            b["cabin"].append(_pressure_ft(cabin, setting) - gps_ft)
                        if _ok(pod) and pod > 300:
                            b["pod"].append(_pressure_ft(pod, setting) - gps_ft)
                        if _ok(cabin) and _ok(pod) and cabin > 300 and pod > 300:
                            b["between"].append(_pressure_ft(pod, setting) - _pressure_ft(cabin, setting))
                q = pod_r.get("Diff", t, 1)
                if _ok(q) and _ok(cabin) and _ok(pod) and cabin > 300 and pod > 300:
                    w = pitot.setdefault(int(t // 10), {"q": [], "kt": [], "cabin": [], "pod": [], "ft_pa": []})
                    w["q"].append(q), w["kt"].append(knots)
                    w["cabin"].append(_pressure_ft(cabin, setting) - gps_ft)
                    w["pod"].append(_pressure_ft(pod, setting) - gps_ft)
                    w["ft_pa"].append((_pressure_ft(pod - .5, setting) - _pressure_ft(pod + .5, setting)) / 100)
    if pod_lost_at is not None:
        pod_gap = max(pod_gap, end - pod_lost_at)

    if heading_pairs and len(variations) >= 20:
        variation = _median(variations)  # Never written: it says roughly where.
        heading_err = [abs(_wrap(h + variation - track)) for h, track in heading_pairs]
        heading_kind = "the heading, less the variation the panel used,"
    elif heading_pairs:
        heading_err = [abs(_wrap(h - track)) for h, track in heading_pairs]
        heading_kind = "the magnetic heading, the variation left in,"

    L = LIMITS
    out += ["### Private drive analysis", "", "Share only aggregate findings after review.", ""]
    measured = last > first
    if not measured:
        out += [f"Too short to measure in motion once {trim / 60:.0f} min is cut from each end.", ""]

    if fix_at is None:
        row("GPS: first 3D fix", "none", f"within {L['fix_s']} s", False)
    else:
        # A receiver that starts under a roof hears nothing until it is driven out: the time is counted from
        # its first satellite then. The road test began with 220 s in a garage.
        roof = heard_at - gps_seen if heard_at is not None else 0
        if roof > 10 and heard_at < gps_seen + fix_at:
            took = gps_seen + fix_at - heard_at
            row("GPS: first 3D fix", f"{took:.0f} s after the first satellite was heard, {fix_sats} satellites; "
                f"none in view for the first {roof:.0f} s", f"within {L['fix_s']} s", took <= L["fix_s"])
        else:
            row("GPS: first 3D fix", f"{fix_at:.0f} s after the receiver's first report, {fix_sats} satellites",
                f"within {L['fix_s']} s", fix_at <= L["fix_s"])
        row("GPS: satellites used", f"median {_median(sats):.0f}, fewest {min(sats)}")
    if gps_seen is not None and gps_last > gps_seen:
        heard = 100 * (1 - gps_gap_s / (gps_last - gps_seen))
        row("GPS: its reports reaching the panel", f"{heard:.1f} % of the time; {gps_gaps} gaps over a second, "
            f"{gps_gap_s:.0f} s in all", f"{L['gps_heard']} %", heard >= L["gps_heard"])
    if measured:
        if heading_err:
            med, p95 = _median(heading_err), _pct(heading_err, 95)
            row(f"Heading: {heading_kind} against the GPS track, straight above 10 kt",
                f"median {med:.1f}°, 95 % within {p95:.1f}° ({len(heading_err)} fixes)",
                f"median {L['heading_median']}°, 95 % within {L['heading_p95']}°",
                med <= L["heading_median"] and p95 <= L["heading_p95"])
        else:
            row("Heading against the GPS track", "not measured: no straight above 10 kt with a heading")
        total = sum(verdict_s.values())
        if total:
            row("Heading: its references", ", ".join(
                f"{VERDICTS.get(v, v)} {100 * s / total:.0f} %" for v, s in sorted(verdict_s.items())))
        else:
            row("Heading: its references", "not recorded by this firmware")
        if chips:
            row("Heading: said in the log", ", ".join(f"{k} × {v}" for k, v in sorted(chips.items())))
        if turn_err:
            med = _median(turn_err)
            row("Turn rate: the gyro's against the track's, above 10 kt", f"median {med:.2f}°/s apart",
                f"{L['turn_rate']}°/s", med <= L["turn_rate"])
        if roll_turns:
            p95 = _pct(roll_turns, 95)
            row("Attitude: roll shown in turns a wing would bank over 5° for",
                f"95 % within {p95:.1f}° ({len(roll_turns)} fixes)", f"{L['roll_p95']}°: a car stays level",
                p95 <= L["roll_p95"])
        else:
            row("Attitude: roll shown in turns", "not measured: no turn hard enough")
    # A session a restart began counts from its start: what the restart cost is not setting up.
    if boots and boots[0]["PrevEnd"] in (2, 3, 4):
        moved_at = start
    for (t, none), (t2, _) in zip(att_gaps, att_gaps[1:] + [(None, None)]):
        if moved_at is not None and t >= moved_at:
            att_rows += 1
            att_out += none
        elif none and t2 is not None and t2 - t < 1:
            att_before += t2 - t
    if att_before >= 1:
        row("Attitude: none before moving off", f"{att_before:.0f} s, the unit being set in its place (not counted below)")
    if att_rows:
        share = 100 * att_out / att_rows
        row("Attitude: time with none", f"{share:.2f} %", f"{L['attitude_out']} %", share <= L["attitude_out"])
    if measured and ias_gs:
        row("Airspeed less groundspeed, above 15 kt", f"median {_median(ias_gs):+.1f} kt (the wind is in it)")
    if measured and air_rows:
        # The tape's floor (PitotIndication, SensorFilters.h): alive at 20 kt and zero again under 15 kt, so
        # no figure under 15 kt is ever read. One read lower says the pod's firmware is from before the floor.
        read = [ias for _, ias, _ in air_rows if _ok(ias) and ias > 0]
        flips = sum((a > 0) != (b > 0) for (_, a, _), (_, b, _) in zip(air_rows, air_rows[1:]) if _ok(a) and _ok(b))
        if read:
            row("Airspeed: its floor", f"the lowest figure read {min(read):.0f} kt; it left zero or went back to it "
                f"{flips} time{'s' * (flips != 1)}", f"none under {L['ias_floor_kt']} kt",
                min(read) >= L["ias_floor_kt"] - .5)
        steady = _steadiness(air_rows)
        if steady:
            row("Airspeed: at a speed held above 40 kt",
                f"as the pod sends it, {steady[0]:.1f} kt either way and its figure changing {steady[1]:.1f} times a "
                f"second; as it is read, {steady[2]:.1f} kt and {steady[3]:.1f} times a second "
                f"({steady[4]} stretches of 10 s)")
        else:
            row("Airspeed: at a speed held above 40 kt", "not measured: under three stretches of 10 s within 1.5 kt")
    if not carried:
        row("Pod", "left behind on purpose" + (": yet it linked" if pod_linked_s else ""))
    elif pod_rows and not pod_linked_s:
        row("Pod: linked", "never", f"{L['pod_linked']} %, no gap over {L['pod_gap_s']} s", False)
    elif pod_rows:
        share = 100 * pod_linked_s / pod_s
        row("Pod: linked", f"{share:.1f} % of the time, lost {drops} time{'s' * (drops != 1)}, longest {pod_gap:.1f} s",
            f"{L['pod_linked']} %, no gap over {L['pod_gap_s']} s", share >= L["pod_linked"] and pod_gap <= L["pod_gap_s"])
        if signal:
            row("Pod: its signal at the panel", f"median {_median(signal):.0f} dBm, weakest {min(signal)} dBm")
        row("Pod: restarts", "none said" if not restarts else f"{restarts}", "none", not restarts)
    if alerts or other_alerts:
        said = ", ".join(f"{k} × {v}" for k, v in sorted(alerts.items(), key=lambda kv: -kv[1]))
        if other_alerts:
            said += f"{', ' if said else ''}{other_alerts} not named here"
        row("Alerts raised", said, "none on the road", False)
    else:
        row("Alerts raised", "none", "none on the road", True)
    bad = [b for b in boots if b["PrevEnd"] in (3, 4)]
    row("Resets", "none before this session" if not bad else "; ".join(
        f"previous session ended in a {ENDS[b['PrevEnd']]}" for b in bad),
        "none", not bad)
    if fps:
        slow = _pct(fps, 5)
        row("Frame rate, all but the slowest 5 %", f"{slow:.1f} a second", f"over {L['fps_p5']}", slow > L["fps_p5"])
        row("Display", f"median {_median(fps):.0f} frames a second, slowest tenth {_pct(fps, 10):.0f}; "
            f"worst frame {max(worst):.0f} ms, worst loop step {max(step):.0f} ms, worst card write {max(write_worst):.0f} ms")

    if health:
        jam, spoof = max(j for j, _ in levels), max(s for _, s in levels)
        row("Attitude sensor's link", f"{health['Rej']} of {health['Frm'] + health['Rej']} frames rejected, "
            f"{health['Ovf']} port overflows, {health['Full']} buffer overflows, {health['Own']} restarts of its own")
        row("Receiver's interference", f"highest jamming level {jam}, spoofing {spoof} (2 is indicated)")
        row("Chip's temperature", f"{min(chip_c):.0f} to {max(chip_c):.0f} °C")

    out += ["| Figure | Measured | Must be | |", "| --- | --- | --- | --- |"]
    out += [f"| {a} | {b} | {c} | {d} |" for a, b, c, d in rows]
    out += [""]
    for m in messages:
        out += [f"The log says: `{m}`", ""]

    if measured and any(b["cabin"] or b["pod"] for b in bands.values()):
        def med(values):
            return _median(values) if len(values) >= 20 else None

        base = {k: med(bands["stopped"][k]) for k in ("cabin", "pod")}

        def cell(value, zero=None):
            if value is None:
                return "–"
            if zero is None:
                return f"{value:+.0f} ft"
            return f"{value - zero:+.0f} ft"

        out += ["Each static source's altitude, at the altimeter's setting, less GPS altitude: the median in each "
                "band of groundspeed, and its change from standing, which is what the airflow does to the port "
                f"(must stay within {L['static_ft']} ft). The level standing is the setting's and GPS's, not the "
                "port's.", ""]
        out += ["| Groundspeed | Time | Cabin | Cabin, from standing | Pod | Pod, from standing | Pod less cabin | |",
                "| --- | --- | --- | --- | --- | --- | --- | --- |"]
        for band, _, _ in BANDS:
            b = bands[band]
            c, p = med(b["cabin"]), med(b["pod"])
            if c is None and p is None:
                continue
            verdict = ""
            if band != "stopped":
                moved = [abs(v - base[k]) for k, v in (("cabin", c), ("pod", p)) if v is not None and base[k] is not None]
                if moved:
                    verdict = "Pass" if max(moved) <= L["static_ft"] else "**Fail**"
            out += [f"| {band} | {b['s']:.0f} s | {cell(c)} | "
                    f"{cell(c, base['cabin']) if band != 'stopped' and base['cabin'] is not None else '–'} | {cell(p)} | "
                    f"{cell(p, base['pod']) if band != 'stopped' and base['pod'] is not None else '–'} | "
                    f"{cell(med(b['between']))} | {verdict} |"]
        out += [""]
        out += _static_fit(pitot)
    return out


def _static_fit(windows):
    """Each static source's altitude less GPS's against the pitot's pressure. A port in the airflow reads
    wrong by a share of that pressure, and the share is the port's place: what is left once it is taken off
    is what the place does not explain. Told, not judged."""
    w = [{k: _median(v) for k, v in each.items()} for each in windows.values() if len(each["q"]) >= 20]
    moving = [x for x in w if x["kt"] >= 10]
    spread = _pct([x["q"] for x in moving], 90) - _pct([x["q"] for x in moving], 10) if moving else 0
    if len(moving) < 30 or spread < 100:
        return ["Against the pitot's pressure: not fitted. It takes 30 spans of ten seconds above 10 kt with "
                f"GPS height good to 10 m, their pitot pressures 100 Pa apart: this drive has {len(moving)}"
                + (f", {spread:.0f} Pa apart" if moving else "") + ".", ""]
    ft_pa = _median([x["ft_pa"] for x in moving])
    out, fits = [], {}
    for k, said in (("cabin", "the cabin's"), ("pod", "the pod's")):
        fit = _line([x["q"] for x in moving], [x[k] for x in moving])
        if fit:
            fits[k] = fit
            out.append(f"{said} {fit[0]:+.3f} ft for each pascal, {100 * fit[0] / ft_pa:.0f} % of the pitot's pressure "
                       f"(r² {fit[2]:.2f}, {fit[3]:.0f} ft left over)")
    if not fits:
        return []
    out = [f"The same against the pitot's pressure, over {len(moving)} spans of ten seconds above 10 kt, the median "
           "of each: " + "; ".join(out) + ". A port's place in the airflow gives it a share of that pressure, and the "
           "share is the place's: what is left with it taken off, by speed, is what the place does not explain.", ""]
    out += ["| Groundspeed | Spans | " + " | ".join(f"{k.capitalize()}, less its share" for k in fits) + " |",
            "| --- | --- |" + " --- |" * len(fits)]
    for band, low, high in BANDS:
        inside = [x for x in w if low <= x["kt"] < high]
        if len(inside) < 3:
            continue
        out.append(f"| {band} | {len(inside)} | " + " | ".join(
            f"{_median([x[k] - fits[k][0] * x['q'] - fits[k][1] for x in inside]):+.0f} ft" for k in fits) + " |")
    return out + [""]


def cmd_drive(args):
    """A validation drive's report (docs/certification/drives.md), a section for each log."""
    banners = banner_names()
    for path in args.files:
        print("\n".join(drive_report(path, args.trim, banners, (args.since, args.until), not args.no_pod)))


def cmd_gpx(args):
    reader, records = read_log(args.file)
    points = []
    for name, r in records:
        if name == "GPS" and r["Status"] >= 2:
            when = ""
            if r["GWk"]:
                t = GPS_EPOCH + datetime.timedelta(weeks=r["GWk"], milliseconds=r["GMS"] - LEAP_SECONDS * 1000)
                when = f"<time>{t.strftime('%Y-%m-%dT%H:%M:%S.%f')[:-3]}Z</time>"
            points.append(f'<trkpt lat="{r["Lat"]:.7f}" lon="{r["Lng"]:.7f}"><ele>{r["Alt"]:.1f}</ele>{when}</trkpt>')
    with open(args.out, "w") as f:
        f.write('<?xml version="1.0" encoding="UTF-8"?>\n<gpx version="1.1" creator="true-horizon blackbox" '
                'xmlns="http://www.topografix.com/GPX/1/1"><trk><name>')
        f.write(os.path.basename(args.file) + "</name><trkseg>\n" + "\n".join(points) + "\n</trkseg></trk></gpx>\n")
    print(f"Wrote {len(points)} points to {args.out}")


def find_addr2line():
    root = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".arduino-cli", "data", "internal")
    for path in glob.glob(os.path.join(root, "*rv32*", "**", "riscv32-esp-elf-addr2line*"), recursive=True):
        return path
    return "riscv32-esp-elf-addr2line"


def cmd_crash(args):
    reader, records = read_log(args.file)
    crashes = [r for name, r in records if name == "CRSH"]
    if not crashes:
        print("No crash recorded in this session.")
        return
    # The record carries the start of the crashed program's ELF hash: only that build's .elf
    # turns its addresses into source lines. Look for it among the builds here.
    build = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".build")
    candidates = [args.elf] if args.elf else glob.glob(os.path.join(build, "*", "*.ino.elf"))
    hashes = {}
    for path in candidates:
        if os.path.exists(path):
            with open(path, "rb") as f:
                hashes[path] = hashlib.sha256(f.read()).hexdigest()
    boots = [r for name, r in records if name == "BOOT"]
    for r in crashes:
        print(describe("CRSH", r) + f"  (program {r['Sha']})")
        # The dump survives a power-off: after any reset but a crash or a watchdog it is older than
        # the session before, and may be another program's.
        if boots and boots[0]["Reason"] not in (4, 5, 6, 7, 15):
            print(f"  This session started from {RESETS.get(boots[0]['Reason'], boots[0]['Reason'])}, not a crash: "
                  "the dump is older than the session before it.")
        if r["Cause"] == 0xA5A5A5A5:
            print("  mcause and mtval read 0xa5a5a5a5, the stack's fill: the dump holds no exception frame for this "
                  "task, so the reason is not in this record. The session's .CORE file has every task's backtrace "
                  "(esp-coredump info_corefile with the matching .elf).")
        elf = next((p for p, h in hashes.items() if r["Sha"] and h.startswith(r["Sha"])), None)
        if not elf:
            tried = ", ".join(f"{os.path.relpath(p)} is {h[:len(r['Sha']) or 9]}" for p, h in hashes.items()) or "no .elf found"
            print(f"  No build here is the program that crashed ({tried}). Pass --elf with the one whose hash starts {r['Sha']}.")
            continue
        out = subprocess.run([find_addr2line(), "-pfiaC", "-e", elf, f"0x{r['PC']:x}", f"0x{r['RA']:x}"],
                             capture_output=True, text=True)
        print("  " + (out.stdout or out.stderr).strip().replace("\n", "\n  "))


# What tests/flights/Replay.h feeds the panel, one record a line: milliseconds from the log's start, the
# type, then the fields in the order of the type's "#" line. And the log's own timeline as the flights
# write theirs (tests/Flights.cpp note()), so tools/flightdiff.py sets what the panel did then beside
# what it does now with the same inputs.
REPLAYED = ("ATT", "IMU", "AIR", "GPS", "GPA", "ENV", "POD", "PANL", "EV", "ALRT", "MSG")


def cmd_replay(args):
    reader, records = read_log(args.file)
    name = args.name or "replay-" + os.path.splitext(os.path.basename(args.file))[0].lower()
    os.makedirs(os.path.join(args.out, "then"), exist_ok=True)
    start = next((r["TimeUS"] for n, r in records if "TimeUS" in r and n in REPLAYED), 0)
    by_name = {f.name: f for f in reader.formats.values() if f}
    levels = {1: "advisory", 2: "caution", 3: "warning"}
    lines, then, air = [], [], None

    def clean(v):
        if isinstance(v, float):
            return "nan" if v != v else f"{v:.7g}"
        return str(v).replace("\t", " ").replace("\n", " ")

    for t in REPLAYED:
        if t in by_name:
            lines.append("#" + t + "\t" + "\t".join(by_name[t].labels[1:]))
    for n, r in records:
        if n not in REPLAYED or "TimeUS" not in r:
            continue
        ms = (r["TimeUS"] - start) // 1000
        lines.append(f"{ms}\t{n}\t" + "\t".join(clean(v) for k, v in r.items() if k != "TimeUS"))
        s = f"{ms / 1000:.1f}"
        if n == "AIR":
            air = r
        where = "\t\t\t\t" if not air else "\t{}\t{}\t{}\t{}".format(
            *(("" if v != v else f"{v:.0f}") for v in (air["AGL"], air["IAS"], air["VS"], air["Alt"])))
        if n == "ALRT":
            then.append(f"{s}\tALERT\t" + (f"{r['Text']} ({levels.get(r['Level'], r['Level'])})" if r["Text"] else "-") + where)
        elif n == "MSG" and r["Message"].startswith("SOUND say="):
            said = r["Message"].split('"')
            if len(said) > 2:
                then.append(f'{s}\tSAYS\t"{said[1]}"' + (" (cuts in)" if said[2].strip().endswith("cut") else "") + where)
        elif n == "EV" and r["Id"] in (19, 20):
            then.append(f"{s}\tSENSOR\tairspeed " + ("lost" if r["Id"] == 19 else "back") + where)
        elif n == "EV" and r["Id"] == 18 and r["Value"] in (1, 2):
            then.append(f"{s}\tSENSOR\taltitude from " + ("STATIC" if r["Value"] == 1 else "CABIN") + where)
        elif n == "MSG" and r["Message"].split(":")[0] in ("Airborne", "On the ground"):
            # Alone in older logs; since 15 Dec 2026 with what it was judged by after a colon.
            then.append(f"{s}\tAIR/GND\t" + ("airborne" if r["Message"].startswith("Airborne") else "ground") + where)
        elif n == "MSG" and r["Message"].startswith("Airspace told"):
            then.append(f"{s}\tAIRSPACE\t" + r["Message"].split(": ", 1)[-1] + where)
        elif n == "MSG" and r["Message"].startswith("Airspace no longer told"):
            then.append(f"{s}\tAIRSPACE\t-" + where)
    with open(os.path.join(args.out, name + ".feed"), "w") as f:
        f.write("\n".join(lines) + "\n")
    with open(os.path.join(args.out, "then", name + ".tsv"), "w") as f:
        f.write("\n".join(then) + ("\n" if then else ""))
    print(f"Wrote {len(lines)} records to {os.path.join(args.out, name + '.feed')} and the log's "
          f"{len(then)} events to {os.path.join(args.out, 'then', name + '.tsv')}")


def cmd_check(args):
    reader, records = read_log(args.file)
    problems = []
    if reader.skipped:
        problems.append(f"{reader.skipped} bytes could not be decoded")
    names = {f.name for f in reader.formats.values() if f}
    for want in (args.expect.split(",") if args.expect else []):
        if want not in names:
            problems.append(f"no FMT for {want}")
        elif not reader.count.get(want):
            problems.append(f"no {want} records")
    for f in reader.formats.values():
        if f and f.name not in ("FMT", "UNIT", "MULT", "FMTU") and not any(f.units):
            problems.append(f"{f.name} has no units")
    last = -1
    for name, r in records:
        if "TimeUS" in r and name not in ("UNIT", "MULT", "FMTU"):
            if r["TimeUS"] + 2_000_000 < last:
                problems.append(f"time runs backwards at a {name} record")
                break
            last = max(last, r["TimeUS"])
    # Each receiver epoch once, in order of its own time (logs with GPS's Fix, from 11 Dec 2026, whose GMS is
    # the receiver's time of week). A switch between the cabin's receiver and the simulator's starts afresh.
    epoch = None
    for name, r in records:
        if name == "EV" and r["Id"] in (8, 9):
            epoch = None
        elif name == "GPS" and "Fix" in r and r["GWk"]:
            now = (r["GWk"], r["GMS"])
            if epoch is not None and now <= epoch:
                problems.append(f"GPS epoch {now[0]}:{now[1]} again or out of order at {r['TimeUS'] / 1e6:.3f} s")
                break
            epoch = now
    print(f"{args.file}: {len(records)} records, " + ", ".join(f"{k} {v}" for k, v in sorted(reader.count.items())))
    for p in problems:
        print("FAIL " + p)
    sys.exit(1 if problems else 0)


# ---- USB ------------------------------------------------------------------------------------------
def open_port(name, baud=115200):
    try:
        import serial
    except ImportError:
        sys.exit("Talking to the panel needs pyserial: python -m pip install pyserial")
    port = serial.Serial()
    port.port, port.baudrate, port.timeout = name, baud, 0.2
    port.dtr = port.rts = False  # Raised, either one resets the panel.
    port.open()
    return port


def lines(port, seconds):
    """Lines from the port for up to `seconds`, as text. A read that brings nothing gives an empty line, so a
    caller waiting on a quiet port still gets its turn."""
    end, pending = time.time() + seconds, b""
    while time.time() < end:
        got = port.read(4096)
        if not got:
            yield ""
        pending += got
        while b"\n" in pending:
            line, pending = pending.split(b"\n", 1)
            # Noise (the other end at another baud) as question marks: a console that is not UTF-8 cannot print
            # the replacement character, and the pull of 12 December 2026 ended on that.
            yield line.decode("ascii", "replace").replace("\ufffd", "?").strip()


def wait_for(port, prefix, seconds=3):
    for line in lines(port, seconds):
        if line.startswith(prefix):
            return line
        if line:
            print(line)
    return None


def chunk(line):
    """(sequence or offset, bytes) from a GBX/GBF line, or None when it is garbled."""
    parts = line.split(" ")
    if len(parts) != 4:
        return None
    try:
        data = base64.b64decode(parts[2], validate=True)
        if binascii.crc32(data) != int(parts[3], 16):
            return None
        return int(parts[1]), data
    except (ValueError, binascii.Error):
        return None


def cmd_stream(args):
    port = open_port(args.port)
    port.reset_input_buffer()
    port.write(f"R{args.baud}\n".encode())
    if not wait_for(port, "PANEL BBOX stream on"):
        sys.exit("The panel did not start the stream.")
    if args.baud != 115200:
        time.sleep(0.05)
        port.baudrate = args.baud
    out = open(args.out, "wb") if args.out else None
    show = set(args.show.split(",")) if args.show else set()
    reader, expected, bad, lost, received = Reader(), 0, 0, 0, 0
    offset = None
    started = time.time()
    try:
        for line in lines(port, args.seconds or 1e9):
            if line.startswith("GBX "):
                got = chunk(line)
                if not got:
                    bad += 1
                    continue
                sequence, data = got
                if sequence != expected:
                    lost += 1
                expected = sequence + 1
                received += len(data)
                if out:
                    out.write(data)
                for name, r in reader.feed(data):
                    if name == "GPS" and offset is None and r.get("GWk"):
                        offset = utc_offset([(name, r)])
                    words = describe(name, r)
                    if words:
                        print(f"{stamp(r['TimeUS'], offset)}  {words}")
                    elif name in show:
                        values = " ".join(f"{k}={v:.2f}" if isinstance(v, float) else f"{k}={v}"
                                          for k, v in r.items() if k != "TimeUS")
                        print(f"{stamp(r['TimeUS'], offset)}  {name} {values}")
            elif line:
                print(line)
    except KeyboardInterrupt:
        pass
    finally:
        port.write(b"R\n")
        time.sleep(0.3)
        port.baudrate = 115200
        wait_for(port, "PANEL BBOX stream off", 1)
        port.close()
        if out:
            out.close()
        seconds = time.time() - started
        print(f"{received} bytes in {seconds:.0f} s ({received / max(seconds, 1):.0f} B/s), "
              f"{bad} garbled lines, {lost} gaps, {reader.skipped} bytes skipped"
              + (f"; saved to {args.out}" if out else ""))


def cmd_pull(args):
    """A session's file off the card, to <out>.part as it comes and under its name once it is whole. A pull
    that was stopped goes on from its .part."""
    kind = "CORE" if args.core else "BIN"
    plain = f"{args.session:08d}.{kind}"
    folder = args.out if args.out and (os.path.isdir(args.out) or args.out.endswith(("/", "\\"))) else None
    if folder:
        os.makedirs(folder, exist_ok=True)
    # Named when the panel says the name, or from the log itself once it is in: until then, by the number.
    part_path = (args.out if args.out and not folder else os.path.join(folder or "", plain)) + ".part"
    data = bytearray()
    if os.path.exists(part_path):
        with open(part_path, "rb") as f:
            data = bytearray(f.read())
    port = open_port(args.port)
    size, name = None, None
    part = None
    barren = 0  # Passes one after another that brought no byte.
    for attempt in range(8):
        port.baudrate = 115200
        port.reset_input_buffer()
        ask = f"Y{args.session},{args.baud},{len(data)}{',CORE' if args.core else ''}\n".encode()
        port.write(ask)
        line = wait_for(port, "PANEL BBOX send", 3)
        if not line or "interrupted" in line:
            # A panel still sending fast, from a pull that was stopped: what it heard just now ended that send
            # and was thrown away (BlackboxCard.h, hostSpokeOnFastLink). It is at the base rate now: ask again.
            time.sleep(0.5)
            port.reset_input_buffer()
            port.write(ask)
            line = wait_for(port, "PANEL BBOX send", 3)
        if not line or "failed" in line:
            if part:
                part.close()
            sys.exit(line or "The panel did not answer.")
        size = int(line.split("bytes=")[1].split()[0])
        if "name=" in line:
            name = line.split("name=")[1].split()[0]
        if len(data) > size:  # A .part of some other session of this number: a card since wiped.
            sys.exit(f"{part_path} is longer than the session on the card ({len(data)} bytes against {size}): "
                     "it is another session's. Move it away and pull again.")
        if part is None:
            if data:
                print(f"Going on from byte {len(data)} of {part_path}")
            part = open(part_path, "ab")
        if args.baud != 115200:
            time.sleep(0.05)
            port.baudrate = args.baud
        started, broken, heard, begun = time.time(), False, time.time(), len(data)
        for line in lines(port, 3600):
            if line.startswith("GBF "):
                heard = time.time()
                got = chunk(line)
                if not got or got[0] != len(data):
                    broken = True  # Ask again from the first byte missing, once this pass ends.
                    continue
                if not broken:
                    data += got[1]
                    part.write(got[1])
                    if len(data) % (192 * 200) < 192:
                        part.flush()
                        rate = (len(data) - begun) / max(time.time() - started, .1) / 1000
                        print(f"\r{len(data)} of {size} bytes, {rate:.1f} kB/s", end="", flush=True)
            elif line.startswith("PANEL BBOX sent") or line.startswith("PANEL BBOX send failed"):
                break
            # The panel's last line comes as it goes back to the base rate and can be lost: the pull of
            # 12 December 2026 had every byte and waited on for it. Three seconds with no piece ends the pass.
            if time.time() - heard > 3:
                break
        print()
        if len(data) >= size:
            break
        barren = 0 if len(data) > begun else barren + 1
        if barren == 2:
            # Pieces come and none passes its check: the panel's text has a byte wrong in every hundred or so
            # (12 December 2026: its UART's FIFO one over, docs/systems/blackbox.md). Asking again does not help.
            break
        print(f"Missing from byte {len(data)}; asking again.")
    port.close()
    part.close()
    if len(data) < size:
        sys.exit(f"Kept {len(data)} of {size} bytes in {part_path}: pull again to go on from there."
                 + (" Two passes brought nothing that passed its check: restart the panel first." if barren == 2 else ""))
    if args.out and not folder:
        out_path = args.out
    else:
        if not name:  # A panel from before it said: the name it would give, from the log itself.
            name = dated_name(Reader().feed(bytes(data)), args.session) if kind == "BIN" else plain
        out_path = os.path.join(folder or "", name)
    os.replace(part_path, out_path)
    print(f"Saved {len(data)} bytes to {out_path}")


def cmd_name(args):
    """The name with its date each log would have on the card now, and with --rename, the log given it: a log
    pulled before the names had dates, or copied off a card that still has it by its number."""
    for path in args.files:
        reader, records = read_log(path)
        session = log_session(records) or name_session(path)
        if session is None:
            digits = re.sub(r"\D", "", os.path.splitext(os.path.basename(path))[0])
            session = int(digits) if digits else 0
        name = dated_name(records, session)
        target = os.path.join(os.path.dirname(path), name)
        if os.path.basename(path) == name:
            print(f"{path}: named so already")
        elif not args.rename:
            print(f"{path} -> {name}")
        elif os.path.exists(target):
            print(f"{path}: {name} is there already, left as it is")
        else:
            os.rename(path, target)
            core = os.path.splitext(path)[0] + ".CORE"  # Its crash dump goes with it.
            if os.path.exists(core) and not os.path.exists(os.path.splitext(target)[0] + ".CORE"):
                os.rename(core, os.path.splitext(target)[0] + ".CORE")
            print(f"{path} -> {name}, renamed")


def cmd_list(args):
    port = open_port(args.port)
    port.reset_input_buffer()
    port.write(b"l")
    for line in lines(port, 1.5):
        if line.startswith("PANEL BBOX"):
            print(line[10:])
    port.close()


def cmd_mark(args):
    port = open_port(args.port)
    port.write(b"K")
    port.close()
    print("Marked.")


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = p.add_subparsers(dest="command", required=True)
    s = sub.add_parser("info"); s.add_argument("file"); s.add_argument("--all", action="store_true")
    s.set_defaults(run=cmd_info)
    s = sub.add_parser("csv"); s.add_argument("file"); s.add_argument("out"); s.add_argument("--only")
    s.set_defaults(run=cmd_csv)
    s = sub.add_parser("heading"); s.add_argument("file"); s.add_argument("out")
    s.add_argument("--trim", type=float, default=0); s.add_argument("--turn", type=float, default=0)
    s.set_defaults(run=cmd_heading)
    s = sub.add_parser("drive"); s.add_argument("files", nargs="+"); s.add_argument("--trim", type=float, default=180)
    s.add_argument("--from", dest="since", type=float, help="measure in motion only from this many seconds after power-on")
    s.add_argument("--until", type=float, help="and only until this many")
    s.add_argument("--no-pod", action="store_true", help="the pod was left behind on purpose")
    s.set_defaults(run=cmd_drive)
    s = sub.add_parser("gpx"); s.add_argument("file"); s.add_argument("out"); s.set_defaults(run=cmd_gpx)
    s = sub.add_parser("crash"); s.add_argument("file"); s.add_argument("--elf"); s.set_defaults(run=cmd_crash)
    s = sub.add_parser("check"); s.add_argument("file"); s.add_argument("--expect"); s.set_defaults(run=cmd_check)
    s = sub.add_parser("replay"); s.add_argument("file"); s.add_argument("out"); s.add_argument("--name")
    s.set_defaults(run=cmd_replay)
    s = sub.add_parser("stream"); s.add_argument("port"); s.add_argument("--baud", type=int, default=115200)
    s.add_argument("--out"); s.add_argument("--show"); s.add_argument("--seconds", type=float)
    s.set_defaults(run=cmd_stream)
    s = sub.add_parser("name"); s.add_argument("files", nargs="+"); s.add_argument("--rename", action="store_true")
    s.set_defaults(run=cmd_name)
    s = sub.add_parser("pull"); s.add_argument("port"); s.add_argument("session", type=int)
    s.add_argument("--baud", type=int, default=460800)
    s.add_argument("--out", help="the file to save as, or a folder to save in under the name the panel gives")
    s.add_argument("--core", action="store_true", help="the crash's core dump kept beside the session, not its recording")
    s.set_defaults(run=cmd_pull)
    s = sub.add_parser("list"); s.add_argument("port"); s.set_defaults(run=cmd_list)
    s = sub.add_parser("mark"); s.add_argument("port"); s.set_defaults(run=cmd_mark)
    args = p.parse_args()
    args.run(args)


if __name__ == "__main__":
    main()
