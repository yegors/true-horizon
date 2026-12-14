#!/usr/bin/env python3
"""What the tests reach of firmware/panel, from gcovr's JSON (tools/coverage.sh writes it).

    python tools/coverage_report.py .build/coverage/coverage.json [--flights flights.json] [--top 40] [--all]

Prints line and branch coverage for each file of the panel's firmware (and, with --flights, the lines the
end-to-end flights reach on their own), the totals, and then the largest
blocks of the safety files that no test runs: runs of code lines never executed, each with the function it
is in and its first line, largest first. A block counts its code lines only (comments and blank lines are
not code, and do not end a block). Those are where a bug could sit that no flight and no check would see.
"""
import argparse
import json
import os
import sys

# The files whose behaviour a pilot trusts with the aircraft: alerting, the terrain look-ahead, the
# director, the position, the attitude, the approaches, the glide, and what draws and says them.
SAFETY = [
    "PanelAlerts.h", "Terrain.h", "TerrainClearance.h", "FlightDirector.h", "Position.h", "Ahrs.h",
    "ImuProcessing.h", "ApproachScreen.h", "Approach.h", "VisualApproach.h", "Glide.h", "PanelActions.h",
    "FlightScreen.h", "PanelAudio.h",
]


def pct(hit, total):
    return 100.0 * hit / total if total else 100.0


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("json", help="gcovr --json output")
    ap.add_argument("--flights", help="gcovr --json of the flights alone, for a column of their own")
    ap.add_argument("--top", type=int, default=40, help="uncovered blocks to list (default 40)")
    ap.add_argument("--all", action="store_true", help="list blocks in every file, not the safety files only")
    a = ap.parse_args()
    data = json.load(open(a.json))
    flown = {}
    if a.flights:
        for f in json.load(open(a.flights))["files"]:
            seen = {}
            for l in f["lines"]:
                if not l.get("gcovr/noncode"):
                    seen[l["line_number"]] = max(seen.get(l["line_number"], 0), l["count"])
            flown[f["file"]] = seen
    root = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(a.json))))
    rows, blocks = [], []
    tl = th = tb = tbh = 0
    for f in data["files"]:
        name = f["file"]
        lines = [l for l in f["lines"] if not l.get("gcovr/noncode")]
        # A line may come more than once (a template's instances): counted once, hit if any instance is.
        by = {}
        for l in lines:
            n = l["line_number"]
            b = by.setdefault(n, {"count": 0, "branches": {}})
            b["count"] = max(b["count"], l["count"])
            for i, br in enumerate(l.get("branches", [])):
                b["branches"][i] = max(b["branches"].get(i, 0), br["count"])
        hit = sum(1 for v in by.values() if v["count"] > 0)
        br_total = sum(len(v["branches"]) for v in by.values())
        br_hit = sum(sum(1 for c in v["branches"].values() if c > 0) for v in by.values())
        rows.append((name, hit, len(by), br_hit, br_total))
        tl += len(by); th += hit; tb += br_total; tbh += br_hit
        base = os.path.basename(name)
        if not (a.all or base in SAFETY):
            continue
        funcs = {l["line_number"]: l.get("function_name", "") for l in lines}
        try:
            source = open(os.path.join(root, name), encoding="utf-8", errors="replace").read().split("\n")
        except OSError:
            source = []
        run = []
        for n in sorted(by):
            if by[n]["count"] == 0:
                run.append(n)
                continue
            if run:
                blocks.append((len(run), name, run[0], run[-1], funcs, source))
            run = []
        if run:
            blocks.append((len(run), name, run[0], run[-1], funcs, source))
    def flights_pct(name, total):
        seen = flown.get(name)
        if not a.flights:
            return ""
        if seen is None:
            return "%8s" % "-"
        return "%7.1f%%" % pct(sum(1 for c in seen.values() if c > 0), total)

    print("%-30s %7s %7s %8s" % ("firmware/panel", "lines", "branch", "flights" if a.flights else ""))
    fl_hit = fl_total = 0
    for name, hit, total, bh, bt in sorted(rows, key=lambda r: r[0]):
        print("%-30s %6.1f%% %6.1f%% %s   %d/%d lines" % (name.replace("firmware/panel/", ""), pct(hit, total),
                                                            pct(bh, bt), flights_pct(name, total), hit, total))
        seen = flown.get(name, {})
        fl_hit += sum(1 for c in seen.values() if c > 0)
        fl_total += total
    print("%-30s %6.1f%% %6.1f%% %s   %d/%d lines" % ("all", pct(th, tl), pct(tbh, tb),
                                                        "%7.1f%%" % pct(fl_hit, fl_total) if a.flights else "",
                                                        th, tl))
    print()
    print("Largest blocks no test runs%s:" % ("" if a.all else " (safety files)"))
    for size, name, first, last, funcs, source in sorted(blocks, key=lambda b: -b[0])[:a.top]:
        fn = funcs.get(first, "")
        text = source[first - 1].strip() if 0 < first <= len(source) else ""
        print("  %3d lines  %s:%d-%d  %s" % (size, name.replace("firmware/panel/", ""), first, last,
                                              (fn.split("(")[0] + ": " if fn else "") + text[:70]))
    return 0


if __name__ == "__main__":
    sys.exit(main())
