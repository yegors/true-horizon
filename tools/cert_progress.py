"""Work out the certification scoreboard from its two lists, so the percentages are counted, not claimed.

docs/certification/readiness.md lists our own work by area ("## B. Software"), and
docs/certification/checklist.md lists the evidence each stage needs ("## Stage 2: ..."). Each section
has a table whose last two columns are Weight and Status. A section's score is the weight of its rows
that are done, with a partial row counting half, over the weight of all its rows:

    Done      the evidence exists and the row links to it
    Partial   some of it exists; the row says what is missing
    Open      nothing that would count as evidence yet

The scoreboard in docs/certification/README.md, between the two scoreboard comments, is written by
this tool and checked by the desktop checks: a status changed in either list without the scoreboard
rewritten fails them.

    python tools/cert_progress.py            print the scoreboard
    python tools/cert_progress.py --write    rewrite it in docs/certification/README.md
    python tools/cert_progress.py --check    fail if the README's scoreboard is not what the lists give

Standard library only. Run from anywhere.
"""

import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
TRACK = ROOT / "docs" / "certification"
README = TRACK / "README.md"
START, END = "<!-- scoreboard:start -->", "<!-- scoreboard:end -->"
CREDIT = {"done": 1.0, "partial": 0.5, "open": 0.0}
AREA = re.compile(r"^## ([A-Z])\. (.+?)\s*$")
STAGE = re.compile(r"^## (Stage \d+): (.+?)\s*$")
# The two goals, each the stages up to and including one: every row of those stages, by weight.
ROADS = (("The road to a NORSEE letter", 2), ("The road to approved installation", 3))


def sections(name, heading):
    """Each scored section of a list: its name, title and rows, as (id, weight, status)."""
    found, rows = [], None
    for number, line in enumerate((TRACK / name).read_text(encoding="utf-8").splitlines(), 1):
        match = heading.match(line)
        if match:
            rows = []
            found.append((match.group(1), match.group(2), rows))
        elif line.startswith("## "):
            rows = None
        elif rows is not None and line.startswith("|"):
            cells = [cell.strip() for cell in line.strip().strip("|").split("|")]
            if cells[0] in ("ID", "") or set(cells[0]) <= set("-: "):
                continue
            status = cells[-1].strip("*").lower()
            if status not in CREDIT:
                sys.exit(f"{name} line {number}: status '{cells[-1]}' is not Done, Partial or Open")
            try:
                weight = int(cells[-2])
            except ValueError:
                sys.exit(f"{name} line {number}: weight '{cells[-2]}' is not a whole number")
            rows.append((cells[0], weight, status))
    for section, _, rows in found:
        if not rows:
            sys.exit(f"{name}: {section} has no rows")
    return found


def tally(rows):
    """The weight earned and the weight in all."""
    return sum(weight * CREDIT[status] for _, weight, status in rows), sum(weight for _, weight, _ in rows)


def line(label, rows):
    earned, total = tally(rows)
    count = {key: sum(1 for _, _, status in rows if status == key) for key in CREDIT}
    return f"| {label} | {count['done']} | {count['partial']} | {count['open']} | **{round(100 * earned / total)} %** |"


def scoreboard():
    areas = sections("readiness.md", AREA)
    stages = sections("checklist.md", STAGE)
    lines = ["| Our own work | Done | Partial | Open | Complete |", "| --- | --- | --- | --- | --- |"]
    lines += [line(f"**{letter}.** {title}", rows) for letter, title, rows in areas]
    lines.append(line("**Readiness, all of it**", [row for _, _, rows in areas for row in rows]))
    lines += ["", "| Proven to others | Done | Partial | Open | Complete |", "| --- | --- | --- | --- | --- |"]
    lines += [line(f"**{name}:** {title}", rows) for name, title, rows in stages]
    by_name = {name: rows for name, _, rows in stages}
    for label, last in ROADS:
        earned, total = tally([row for n in range(last + 1) for row in by_name.get(f"Stage {n}", [])])
        lines.append(f"| *{label} (stages 0 to {last})* | | | | *{round(100 * earned / total)} %* |")
    return "\n".join(lines)


def main():
    board = scoreboard()
    text = README.read_text(encoding="utf-8").replace("\r\n", "\n")
    if START not in text or END not in text:
        sys.exit("docs/certification/README.md has lost its scoreboard comments")
    head, rest = text.split(START, 1)
    current, tail = rest.split(END, 1)
    if "--write" in sys.argv:
        README.write_text(f"{head}{START}\n{board}\n{END}{tail}", encoding="utf-8", newline="\n")
    elif "--check" in sys.argv:
        if current.strip() != board:
            sys.exit("The certification scoreboard is not what its lists give: "
                     "run python tools/cert_progress.py --write")
        return
    print(board)


if __name__ == "__main__":
    main()
