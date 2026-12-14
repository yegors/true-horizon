#!/usr/bin/env python3
"""What the flights exercised of what the panel can do, from their timelines (tests/Flights.cpp timeline=).

    python tools/traceability.py <timeline folder> [--full] [--baseline FILE [--update]] [--check]

Each thing the panel can show, say or be asked to do is read from the firmware itself, and looked for in
the timelines' lines:

  alerts      every row of alertSpecs (PanelAlerts.h): ALERT lines. Alerts nothing feeds yet (EXPECTED_NEVER)
              are counted apart, with why.
  phrases     every clip of VoiceClips.h: SAYS lines.
  actions     every Action of PanelUi.h, pressed or called: ACTION lines.
  pages       every Page of PanelState.h, Settings with each tab, Approaches with each view: PAGE lines.
  approaches  the approach types (ILS, LOC, RNAV, VOR, NDB, visual, circling) and lines of minimums (LPV,
              LNAV/VNAV, LNAV, ...): APPROACH and MINIMUMS lines.
  legs        the step kinds (Approach.h), holds' phases, and the ARINC legs met: STEP lines.
  director    the director's lateral and vertical modes, and its terrain escapes: FD-LAT, FD-VERT, ESCAPE.
  terrain     the look-ahead's phases (TerrainClearance.h): PHASE lines.

Prints one line, then with --full what was never met in each, and the alerts raised by flights whose
source never names them (a rough list of the unexpected, for reading). With --baseline the alerts the file
lists must all be raised (a previously covered alert gone uncovered fails, exit 1); --update writes the
alerts raised now to it. --check holds tests/Flights.cpp's table of action names to PanelUi.h's enum.
"""
import argparse
import glob
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PANEL = os.path.join(ROOT, "firmware", "panel")

# Alerts that nothing in the panel raises yet, so no flight can: met only in the unit checks.
EXPECTED_NEVER = {
    "200 FT": "fineHeight is fed by nothing until a height finer than GPS's (PanelAlerts.h)",
    "100 FT": "fineHeight is fed by nothing",
    "50 FT": "fineHeight is fed by nothing",
    "40 FT": "fineHeight is fed by nothing",
    "30 FT": "fineHeight is fed by nothing",
    "20 FT": "fineHeight is fed by nothing",
    "10 FT": "fineHeight is fed by nothing",
    "APPROACHING STALL": "no stall sensor feeds nearStall (PanelAlerts.h)",
    "GROUND CONTACT": "the simulator's crash only; a crash fails the flight",
}
TABS = ["flight", "aircraft", "systems", "calibrate", "pod", "blackbox", "simulator", "phone"]
VIEWS = ["nearest", "airport", "detail", "search"]
APPROACH_TYPES = [("ILS", r"^ILS"), ("LOC", r"^LOC(?! BC)"), ("LOC BC", r"^LOC BC"), ("RNAV", r"^RNAV|^GPS"),
                  ("VOR", r"^VOR"), ("NDB", r"^NDB"), ("LDA/SDF", r"^LDA|^SDF"), ("visual", r"^VISUAL"),
                  ("circling", r"-[A-Z]\b")]
MINIMUM_LINES = ["S-ILS", "LPV", "LNAV/VNAV", "LNAV", "S-LOC", "CIRCLING"]
STEP_KINDS = ["to fix", "course to altitude", "intercept", "course only", "arc", "hold"]
LEG_TERMS = ["IF", "TF", "CF", "DF", "FA", "FC", "FD", "FM", "CA", "CD", "CI", "CR", "RF", "AF", "VA", "VD", "VI",
             "VM", "VR", "PI", "HA", "HF", "HM"]
HOLD_PHASES = ["entering", "outbound", "inbound"]
LATERAL = ["HDG", "NAV", "ROL"]
VERTICAL = ["ALT", "VS", "FLC", "GLD", "PATH", "PIT"]
ESCAPES = ["climb", "turn left", "turn right"]
PHASES = ["take-off", "cruise", "landing"]


def read(path):
    return open(path, encoding="utf-8", errors="replace").read()


def enum_names(text, name):
    body = re.search(r"enum %s\b[^{]*\{(.*?)\};" % name, text, re.S).group(1)
    body = re.sub(r"//[^\n]*", "", body)
    return [re.match(r"\s*([A-Za-z]\w*)", item).group(1) for item in body.split(",") if re.match(r"\s*[A-Za-z]", item)]


def universe():
    alerts_h = read(os.path.join(PANEL, "PanelAlerts.h"))
    specs = alerts_h[alerts_h.index("constexpr AlertSpec alertSpecs[]"):]
    specs = specs[:specs.index("};")]
    alerts = re.findall(r'\{"([^"]+)", PanelAlerts::', specs)
    clips = re.findall(r'\{"([^"]+)", "[^"]*", clip\d+', read(os.path.join(PANEL, "VoiceClips.h")))
    actions = enum_names(read(os.path.join(PANEL, "PanelUi.h")), "Action")[1:]  # NoAction is none.
    pages = ["flight", "direct", "altimeter", "map", "emergency"] + ["settings " + t for t in TABS] + \
        ["approaches " + v for v in VIEWS]
    return alerts, clips, actions, pages


def check_names():
    enum = enum_names(read(os.path.join(PANEL, "PanelUi.h")), "Action")
    flights = read(os.path.join(ROOT, "tests", "Flights.cpp"))
    table = flights[flights.index("const char* const actionNames[] = {"):]
    table = re.findall(r'"(\w+)"', table[:table.index("};")])
    if table != enum:
        at = next((i for i, (a, b) in enumerate(zip(table, enum)) if a != b), min(len(table), len(enum)))
        print("FAIL tests/Flights.cpp's actionNames part from PanelUi.h's Action at %d: %s, not %s" %
              (at, table[at] if at < len(table) else "(end)", enum[at] if at < len(enum) else "(end)"))
        return False
    return True


def flight_sources():
    """Each flight's name and the source text of its group, to see whether that group names an alert."""
    out = {}
    for path in glob.glob(os.path.join(ROOT, "tests", "flights", "*.h")):
        text = read(path)
        for name in re.findall(r'add\("([^"]+)"', text):
            out[name] = text
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("timelines", nargs="?", help="folder of <flight>.tsv")
    ap.add_argument("--full", action="store_true", help="list what was never met")
    ap.add_argument("--baseline", help="alerts that must stay raised (one a line)")
    ap.add_argument("--update", action="store_true", help="write the alerts raised now to --baseline")
    ap.add_argument("--check", action="store_true", help="hold the harness's action names to PanelUi.h")
    a = ap.parse_args()
    ok = True
    if a.check:
        ok = check_names()
        if not a.timelines:
            return 0 if ok else 1
    if not a.timelines:
        ap.error("a timeline folder")

    alerts, clips, actions, pages = universe()
    seen = {k: {} for k in ("ALERT", "SAYS", "ACTION", "PAGE", "APPROACH", "MINIMUMS", "STEP", "FD-LAT",
                            "FD-VERT", "ESCAPE", "PHASE")}
    files = sorted(glob.glob(os.path.join(a.timelines, "*.tsv")))
    if not files:
        print("no timelines in %s" % a.timelines)
        return 1
    for path in files:
        flight = os.path.basename(path)[:-4]
        for line in open(path, encoding="utf-8", errors="replace"):
            f = line.rstrip("\n").split("\t")
            if len(f) < 3 or f[1] not in seen:
                continue
            what = f[2]
            if f[1] == "ALERT":
                what = re.sub(r" \((advisory|caution|warning)\)$", "", what)
            elif f[1] == "SAYS":
                what = what.replace(" (cuts in)", "").strip('"')
            elif f[1] == "ACTION":
                what = what.split(" ")[0]
            seen[f[1]].setdefault(what, set()).add(flight)

    def met(kind, names, match=None):
        got = seen[kind]
        if match:
            return [n for n in names if any(match(n, w) for w in got)]
        return [n for n in names if n in got]

    feedable = [x for x in alerts if x not in EXPECTED_NEVER]
    alerts_met = met("ALERT", feedable)
    clips_met = met("SAYS", clips)
    actions_met = met("ACTION", actions)
    pages_met = met("PAGE", pages)
    types_met = [t for t, rx in APPROACH_TYPES if any(re.search(rx, w) for w in seen["APPROACH"])]
    lines_met = met("MINIMUMS", MINIMUM_LINES, lambda n, w: w.split(":")[0].split(" ")[0] == n)
    kinds_met = met("STEP", STEP_KINDS, lambda n, w: w.startswith(n + " "))
    terms_met = met("STEP", LEG_TERMS, lambda n, w: (" %s " % n) in (" " + w + " "))
    holds_met = met("STEP", HOLD_PHASES, lambda n, w: w.startswith("hold ") and w.endswith(" " + n))
    modes = ["lateral " + m for m in LATERAL] + ["vertical " + m for m in VERTICAL] + ["escape " + e for e in ESCAPES]
    modes_met = [m for m in modes if m.split(" ", 1)[1] in
                 seen["FD-LAT" if m.startswith("lateral") else "FD-VERT" if m.startswith("vertical") else "ESCAPE"]]
    phases_met = met("PHASE", PHASES)

    rows = [("alerts", alerts_met, feedable), ("phrases", clips_met, clips), ("actions", actions_met, actions),
            ("pages", pages_met, pages), ("approach types", types_met, [t for t, _ in APPROACH_TYPES]),
            ("minimums", lines_met, MINIMUM_LINES), ("step kinds", kinds_met, STEP_KINDS),
            ("legs", terms_met, LEG_TERMS), ("hold phases", holds_met, HOLD_PHASES),
            ("director", modes_met, modes), ("terrain phases", phases_met, PHASES)]
    print("Traceability over %d flights: " % len(files) +
          ", ".join("%s %d/%d" % (n, len(m), len(u)) for n, m, u in rows) + ".")

    if a.full:
        for n, m, u in rows:
            missing = [x for x in u if x not in m]
            if missing:
                print("\nNever met, %s:" % n)
                for x in missing:
                    print("  " + x)
        print("\nAlerts nothing raises yet (unit checks only):")
        for x in alerts:
            if x in EXPECTED_NEVER:
                print("  %-20s %s%s" % (x, EXPECTED_NEVER[x], " (raised anyway!)" if x in seen["ALERT"] else ""))
        sources = flight_sources()
        # Advisories (the calls) come on every approach: only cautions and warnings are listed.
        advisories = set(re.findall(r'\{"([^"]+)", PanelAlerts::Advisory', read(os.path.join(PANEL, "PanelAlerts.h"))))
        odd = []
        for alert, flights in sorted(seen["ALERT"].items()):
            if alert == "-" or alert not in alerts:
                continue
            for fl in sorted(flights):
                src = sources.get(fl)
                if src is not None and alert not in src and alert not in advisories:
                    odd.append((alert, fl))
        if odd:
            print("\nCautions and warnings raised in flights whose source never names them (expected, or a nuisance?):")
            for alert in sorted(set(x for x, _ in odd)):
                print("  %-20s %s" % (alert, ", ".join(fl for x, fl in odd if x == alert)))
        extra = sorted(set(seen["ALERT"]) - set(alerts) - {"-"})
        if extra:
            print("\nAlerts raised that alertSpecs does not list: " + ", ".join(extra))
            ok = False

    if a.baseline:
        if a.update:
            with open(a.baseline, "w") as out:
                out.write("# Alerts the CI flights raise (tests/run.sh): one gone fails the run. Written by\n"
                          "# tools/traceability.py --update; add to it when a flight comes to raise another.\n")
                for x in alerts:
                    if x in seen["ALERT"]:
                        out.write(x + "\n")
            print("wrote %s" % a.baseline)
        else:
            want = [l.strip() for l in open(a.baseline) if l.strip() and not l.startswith("#")]
            lost = [x for x in want if x not in seen["ALERT"]]
            for x in lost:
                print("FAIL %s was raised by the flights before and is raised by none now" % x)
            ok = ok and not lost
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
