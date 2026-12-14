"""Counts the terrain alerting's readiness against the standards from the rows of its page.

docs/systems/terrain-awareness.md lists, under Readiness, what TSO-C151c asks of a Class C TAWS as a
function, what a TSO authorization asks besides, and what the FAA's NORSEE policy asks. Each row has an
ID, a weight and a status: Done, Partial or Open. This writes the scoreboard between the page's
readiness markers: the weight of the rows done, a partial row counting half, over the weight of all.
The figures are a count of rows, not of cost or of time, and they move only when a row's status does.

    python tools/terrain_readiness.py           write the scoreboard
    python tools/terrain_readiness.py --check   fail if the page's scoreboard is not what the rows give

Standard library only. Run from anywhere.
"""
import re
import sys
from pathlib import Path

PAGE = Path(__file__).resolve().parent.parent / "docs" / "systems" / "terrain-awareness.md"
START, END = "<!-- readiness:start -->", "<!-- readiness:end -->"
GROUPS = [
    ("F", "**Class C, the functions** (TSO-C151c Appendix 3)"),
    ("A", "**Class C, the approval** (TSO-C151d: what an authorization asks besides)"),
    ("N", "**NORSEE** (PS-AIR-21.8-1602, section 1)"),
]
SHARE = {"Done": 1.0, "Partial": 0.5, "Open": 0.0}
ROW = re.compile(r"^\|\s*([FAN])-(\d+)\s*\|(.*)\|\s*(\d+)\s*\|\s*\**(Done|Partial|Open)\**\s*\|\s*$", re.M)


def rows(text):
    found = {}
    for letter, number, _, weight, status in ROW.findall(text):
        key = f"{letter}-{number}"
        if key in found:
            sys.exit(f"{PAGE.name}: row {key} is there twice")
        found[key] = (letter, int(weight), status)
    return found


def scoreboard(found):
    lines = ["| Against | Done | Partial | Open | Ready |", "| --- | --- | --- | --- | --- |"]
    totals = {}
    for letter, title in GROUPS:
        group = [(w, s) for g, w, s in found.values() if g == letter]
        if not group:
            sys.exit(f"{PAGE.name}: no rows {letter}-n")
        count = {s: sum(1 for _, status in group if status == s) for s in SHARE}
        weight = sum(w for w, _ in group)
        earned = sum(w * SHARE[s] for w, s in group)
        totals[letter] = (earned, weight)
        lines.append(f"| {title} | {count['Done']} | {count['Partial']} | {count['Open']} | **{round(100 * earned / weight)} %** |")
    earned = totals["F"][0] + totals["A"][0]
    weight = totals["F"][1] + totals["A"][1]
    lines.append(f"| *A Class C TSO authorization: the functions and the approval together* | | | | *{round(100 * earned / weight)} %* |")
    return "\n".join(lines)


def main():
    text = PAGE.read_text(encoding="utf-8")
    if START not in text or END not in text:
        sys.exit(f"{PAGE.name}: no readiness markers")
    head, rest = text.split(START, 1)
    old, tail = rest.split(END, 1)
    new = "\n" + scoreboard(rows(text)) + "\n"
    if "--check" in sys.argv:
        if old.replace("\r\n", "\n") != new:
            sys.exit(f"{PAGE.name}: the readiness scoreboard is not what its rows give: run tools/terrain_readiness.py")
        print("Terrain readiness: the scoreboard is what the rows give.")
        return
    PAGE.write_text(head + START + new + END + tail, encoding="utf-8", newline="\n")
    print(scoreboard(rows(text)))


if __name__ == "__main__":
    main()
