#!/usr/bin/env python3
"""What a change did to the flights: two runs of tests/Flights.cpp set side by side.

    python tools/flightdiff.py <before> <after> [--moved 2] [--detail] [--all]
    python tools/flightdiff.py <run>                  one run's summary: alerts, short ones, failures
    python tools/flightdiff.py <then> <now> --kinds ALERT,SAYS,SENSOR   only those (a replay's, tools/replay.sh)

A run is the folder of timelines Flights writes (<output folder>/timeline, one <flight>.tsv each), or a
log of its output (stdout), which is how runs from before the timelines were kept can still be read.

Per flight, what the pilot would notice: alerts raised or gone, phrases said or not, the director's
modes, escapes, the terrain phase, the approach's calls, the wheels, crashes and failed checks; and each
event both runs have that moved by more than --moved seconds. The explanation lines are compared too
with --detail, their figures left out. Then a summary: alerts by level, phrases, short alerts (gone within
a second with nothing higher taking over, the nuisance a pilot learns to ignore), failures, crashes.

Then the truth monitors' worst errors (tests/Truth.h, the TRUTH row): the worst flight for each figure, and
with two runs each flight whose worst grew by more than a quarter of its bound, the drift a change brought
before any monitor fails.
"""
import argparse
import difflib
import os
import re
import sys

KINDS = {"ALERT", "SAYS", "FD-LAT", "FD-VERT", "ESCAPE", "PHASE", "APPROACH", "WHEELS", "CRASH", "FAIL", "LEG", "AIR/GND",
         "SENSOR"}
LEVELS = {"advisory": 1, "caution": 2, "warning": 3}
LOG_LINE = re.compile(
    r"^(\S+)\s+(-?[\d.]+) s\s+(-?\d+) AGL\s+(-?\d+) MSL\s+(-?\d+) kt\s+([+-]?\d+) fpm\s+"
    r"(?:-?[\d.]+ NM [+-][\d.]+\s+)?([A-Z/-]+)\s+(.*)$"
)


# The truth monitors' bounds, as tests/Truth.h has them: a growth past a quarter of one is shown.
TRUTH_BOUNDS = {"bank": 5, "pitch": 3, "alt": 60, "ias": 6, "hdg": 8, "trk": 6, "gs": 5, "agl": 50, "pos": .05,
                "vs": 300, "dr": .25}


class Event:
    __slots__ = ("s", "kind", "what", "segment")

    def __init__(self, s, kind, what, segment):
        self.s, self.kind, self.what, self.segment = s, kind, what, segment

    def key(self, detail):
        what = re.sub(r"\d[\d,.]*", "#", self.what) if self.kind == "DETAIL" else self.what
        return (self.segment, self.kind, what)


def read_tsv_folder(folder):
    flights = {}
    for file in sorted(os.listdir(folder)):
        if not file.endswith(".tsv"):
            continue
        events, segment, last = [], 0, -1.0
        for line in open(os.path.join(folder, file), encoding="utf-8", errors="replace"):
            parts = line.rstrip("\n").split("\t")
            if len(parts) < 3:
                continue
            try:
                s = float(parts[0])
            except ValueError:  # Not a line a flight writes: two writers in one file. Said, not fatal.
                print(f"{file}: a line without a time: {line.strip()[:60]!r}", file=sys.stderr)
                continue
            if s < last - 1:  # The flight began again: a flight in two parts.
                segment += 1
            last = s
            events.append(Event(s, parts[1], parts[2], segment))
        flights[file[:-4]] = events
    return flights


def read_log(path):
    flights, name, segment = {}, None, 0
    for line in open(path, encoding="utf-8", errors="replace"):
        line = line.rstrip("\n")
        m = re.match(r"^==== (\S+) ====$", line)
        if m:
            segment = segment + 1 if m.group(1) in flights else 0
            name = m.group(1)
            flights.setdefault(name, [])
            continue
        m = re.match(r"^TRUTH (\S+) (.*)$", line)
        if m and m.group(1) in flights:
            at = flights[m.group(1)][-1].s if flights[m.group(1)] else 0
            flights[m.group(1)].append(Event(at, "TRUTH", m.group(2), segment))
            continue
        if line.startswith("FAIL ") and name:
            m = re.match(r"^FAIL (\S+): (.*)$", line)
            if m and m.group(1) in flights:
                at = flights[m.group(1)][-1].s if flights[m.group(1)] else 0
                flights[m.group(1)].append(Event(at, "FAIL", re.sub(r" at [\d.]+ s \[.*\]$", "", m.group(2)), segment))
            continue
        m = LOG_LINE.match(line)
        if m and m.group(1) in flights:
            flights[m.group(1)].append(Event(float(m.group(2)), m.group(7), m.group(8), segment))
    return flights


def read_run(path):
    if os.path.isdir(path):
        sub = os.path.join(path, "timeline")
        return read_tsv_folder(sub if os.path.isdir(sub) else path)
    return read_log(path)


def level_of(alert):
    m = re.search(r"\((\w+)\)$", alert)
    return LEVELS.get(m.group(1), 0) if m else 0


def short_alerts(events):
    """Alerts gone within a second with nothing higher taking over."""
    out, current, since = [], None, 0.0
    for e in events:
        if e.kind != "ALERT":
            continue
        if current and e.s - since < 1.0 and level_of(e.what) <= level_of(current):
            out.append((since, current, e.s - since))
        current, since = (None if e.what == "-" else e.what), e.s
    return out


def stats(flights):
    st = {"flights": len(flights), "advisory": 0, "caution": 0, "warning": 0, "said": 0, "short": 0, "fail": 0, "crash": 0}
    for events in flights.values():
        for e in events:
            if e.kind == "ALERT" and e.what != "-":
                lv = level_of(e.what)
                for name, n in LEVELS.items():
                    if n == lv:
                        st[name] += 1
            st["said"] += e.kind == "SAYS"
            st["fail"] += e.kind == "FAIL"
            st["crash"] += e.kind == "CRASH"
        st["short"] += len(short_alerts(events))
    return st


def summary(flights, title):
    st = stats(flights)
    print(f"{title}: {st['flights']} flights; alerts {st['warning']} warnings, {st['caution']} cautions, "
          f"{st['advisory']} advisories; {st['said']} phrases; {st['short']} short alerts; "
          f"{st['fail']} failed checks; {st['crash']} crashes")
    return st


def truth_of(events):
    """The last TRUTH row's figures: {"bank": 1.2, ...}, none for a dash."""
    rows = [e for e in events if e.kind == "TRUTH"]
    if not rows:
        return {}
    words = rows[-1].what.split()
    return {k: float(v) for k, v in zip(words[::2], words[1::2]) if v != "-"}


def truth_worst(flights):
    worst = {}
    for name, events in flights.items():
        for k, v in truth_of(events).items():
            if k not in worst or v > worst[k][0]:
                worst[k] = (v, name)
    return worst


def truth_summary(before, after=None):
    wb = truth_worst(before)
    if not wb and not after:
        return
    wa = truth_worst(after) if after else {}
    print("truth, the worst error and its flight" + (" (before -> after)" if after else "") + ":")
    for k in TRUTH_BOUNDS:
        if k not in wb and k not in wa:
            continue
        b = f"{wb[k][0]:g} {wb[k][1]}" if k in wb else "-"
        line = f"  {k:<6} {b}"
        if after:
            line += f"  ->  {wa[k][0]:g} {wa[k][1]}" if k in wa else "  ->  -"
        print(line + f"   (bound {TRUTH_BOUNDS[k]:g})")
    if not after:
        return
    grew = []
    for name in sorted(set(before) & set(after)):
        tb, ta = truth_of(before[name]), truth_of(after[name])
        for k, bound in TRUTH_BOUNDS.items():
            if k in ta and ta[k] - tb.get(k, 0) > bound / 4:
                grew.append(f"  {name:<22} {k:<6} {tb.get(k, 0):g} -> {ta[k]:g}")
    print(f"truth grew by more than a quarter of its bound in {len(grew)} places" + (":" if grew else ""))
    for line in grew:
        print(line)


def show(e):
    return f"{e.s:7.1f} s  {e.kind:<8} {e.what}"


def diff_flight(a, b, moved, detail, only=None):
    kinds = (only or KINDS) | ({"DETAIL"} if detail else set())
    a = [e for e in a if e.kind in kinds]
    b = [e for e in b if e.kind in kinds]
    ka, kb = [e.key(detail) for e in a], [e.key(detail) for e in b]
    lines = []
    for op, i1, i2, j1, j2 in difflib.SequenceMatcher(None, ka, kb, autojunk=False).get_opcodes():
        if op == "equal":
            for i, j in zip(range(i1, i2), range(j1, j2)):
                if abs(a[i].s - b[j].s) > moved:
                    lines.append(f"  ~ {show(b[j])}   (was {a[i].s:.1f} s, {b[j].s - a[i].s:+.1f} s)")
            continue
        for i in range(i1, i2):
            lines.append(f"  - {show(a[i])}")
        for j in range(j1, j2):
            lines.append(f"  + {show(b[j])}")
    return lines


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("before")
    ap.add_argument("after", nargs="?")
    ap.add_argument("--moved", type=float, default=2.0, help="seconds an event may move unremarked (2)")
    ap.add_argument("--detail", action="store_true", help="compare the explanation lines too")
    ap.add_argument("--all", action="store_true", help="list each flight, changed or not")
    ap.add_argument("--kinds", help="compare only these kinds of event, comma-separated")
    args = ap.parse_args()
    only = set(args.kinds.split(",")) if args.kinds else None
    before = read_run(args.before)
    if not args.after:
        summary(before, "run")
        for name, events in sorted(before.items()):
            for since, alert, lasted in short_alerts(events):
                print(f"  short  {name:<22} {since:7.1f} s  {alert} for {lasted:.1f} s")
            for e in events:
                if e.kind in ("FAIL", "CRASH"):
                    print(f"  {e.kind.lower():<6} {name:<22} {e.s:7.1f} s  {e.what}")
        truth_summary(before)
        return 0
    after = read_run(args.after)
    changed = 0
    for name in sorted(set(before) | set(after)):
        if name not in after:
            print(f"\n{name}: gone")
            changed += 1
            continue
        if name not in before:
            print(f"\n{name}: new")
            changed += 1
            continue
        lines = diff_flight(before[name], after[name], args.moved, args.detail, only)
        if lines or args.all:
            changed += bool(lines)
            print(f"\n{name}: {'unchanged' if not lines else str(len(lines)) + ' changes'}")
            for line in lines:
                print(line)
    print()
    sb, sa = summary(before, "before"), summary(after, "after ")
    print(f"{changed} of {len(set(before) | set(after))} flights changed"
          + "".join(f"; {k} {sa[k] - sb[k]:+d}" for k in ("warning", "caution", "advisory", "short", "fail", "crash") if sa[k] != sb[k]))
    truth_summary(before, after)
    return 0


if __name__ == "__main__":
    sys.exit(main())
