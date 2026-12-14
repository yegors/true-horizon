"""Trace every numbered requirement to the tests that prove it, and every test to its requirements.

    python tools/trace.py                  print where each system stands, and every problem found
    python tools/trace.py --table [file]   write the whole trace table as Markdown (to the screen without a file)
    python tools/trace.py --check          fail on any problem; write the table to .build/trace.md
    python tools/trace.py --write          rewrite the counts in docs/certification/requirements.md
    python tools/trace.py --next           print the next free number for each system

docs/certification/requirements.md says what the marks mean. In short:

  A requirement is marked on its system's page, after its text:   ... for 1 s. <sup>ALR-031</sup>
  Text that holds no rule of its own says so, after the text:     <!-- not numbered: why -->
  A whole section, on the line under its heading:                 <!-- not numbered, this section: why -->
  A test names what it proves in a comment:                       // Proves ALR-031, ALR-032.
  While its tests leave a part of it unproven, each says so:      // Proves part of ALR-033.

The systems, their prefixes and which are numbered come from the table under "The systems" in
requirements.md, and withdrawn numbers from "Retired numbers" there, singly or as a run ("TER-001 to TER-114"). The requirements known to be
proven in part or not at all come from docs/certification/requirements-open.md. A test is a function
in tests/*.cpp, a flight in tests/flights/*.h or a scenario in tests/scenarios. tests/run.sh says which
of them the desktop checks run.

Problems, each of which fails --check: a number used twice; a number on the wrong page; a tag naming
a requirement that does not exist; a number that has gone from its page without being retired; and on
a numbered system's page, text with neither a number nor a "not numbered", a requirement not proven
in full that requirements-open.md does not list as it stands, and one it lists that is now proven.

Standard library only. Run from anywhere.
"""

import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SYSTEMS = ROOT / "docs" / "systems"
PAGE = ROOT / "docs" / "certification" / "requirements.md"
OPEN = ROOT / "docs" / "certification" / "requirements-open.md"
TESTS = ROOT / "tests"
START, END = "<!-- trace:start -->", "<!-- trace:end -->"

ID = r"[A-Z]{3}-\d{3}"
TOKEN = re.compile(rf"<sup>({ID})</sup>|<!--\s*not numbered:\s*(.*?)\s*-->", re.S)
SECTION_SKIP = re.compile(r"^<!--\s*not numbered, this section:.*-->$", re.S)
OTHER_COMMENT = re.compile(r"<!--(?!\s*not numbered).*?-->", re.S)
HEADING = re.compile(r"^(#{1,6})\s+(.*?)\s*#*\s*$")
ITEM = re.compile(r"^(\s*)(?:[-*+]|\d+[.)])\s+")
# The sections of a system's page that say why, what is missing and what it is compared with. They hold
# no requirement of their own, so nothing in them has to carry a number; a mark there still counts.
UNNUMBERED = {"against the standard", "gaps and ideas", "decisions", "limits", "attribution"}
NOT_A_PAGE = {"_template.md"}

problems = []


def read(path):
    return path.read_text(encoding="utf-8").replace("\r\n", "\n")


def where(path, line=None):
    name = path.relative_to(ROOT).as_posix()
    return f"{name}:{line}" if line else name


def plain(text):
    """Markdown and marks taken off, as the trace table shows a requirement."""
    text = re.sub(r"<!--.*?-->", "", text, flags=re.S)
    text = re.sub(r"!\[[^\]]*\]\([^)]*\)", "", text)
    for _ in range(2):  # A picture inside a link leaves an empty link behind.
        text = re.sub(r"\[([^\]]*)\]\([^)]*\)", r"\1", text)
    text = re.sub(r"</?(?:sub|sup|br)\s*/?>", "", text)
    text = text.replace("**", "").replace("`", "").replace("\\*", "*")
    text = re.sub(r"\s*\|\s*", " | ", text)
    return re.sub(r"\s+", " ", text).strip(" |")


# ---- The register in requirements.md -------------------------------------------------------------


def section(text, title):
    """The lines of requirements.md under one of its headings."""
    found, inside = [], False
    for line in text.split("\n"):
        heading = HEADING.match(line)
        if heading:
            inside = heading.group(2).strip().lower() == title
        elif inside:
            found.append(line)
    return found


def cells(line):
    return [cell.strip() for cell in line.strip().strip("|").split("|")]


def register():
    """The systems (prefix, name, page, numbered), the ids listed as not proven yet with how each
    stands ("part" or "none"), the retired ids, and the next number each prefix had when the counts
    were last written."""
    text = read(PAGE)
    systems = []
    for line in section(text, "the systems"):
        row = cells(line) if line.startswith("|") else []
        link = re.match(r"\[([^\]]+)\]\(([^)]+)\)", row[1]) if len(row) >= 3 else None
        if link and re.fullmatch(r"[A-Z]{3}", row[0]):
            page = (PAGE.parent / link.group(2)).resolve()
            systems.append({"prefix": row[0], "name": link.group(1), "page": page,
                            "numbered": row[2].lower().startswith("numbered")})
    retired = {}
    for line in section(text, "retired numbers"):
        if line.startswith("|"):
            first = cells(line)[0]
            for name in re.findall(ID, first):
                retired[name] = True
            # A run of them in one row: "TER-001 to TER-114".
            for prefix, low, high in re.findall(r"([A-Z]{3})-(\d{3}) to \1-(\d{3})", first):
                for n in range(int(low), int(high) + 1):
                    retired[f"{prefix}-{n:03d}"] = True
    unproven = {}
    for number, line in enumerate(read(OPEN).split("\n") if OPEN.exists() else [], 1):
        row = cells(line) if line.startswith("|") else []
        if len(row) >= 3 and re.fullmatch(ID, row[0]):
            stands = {"in part": "part", "no test": "none"}.get(row[1].lower())
            if row[0] in unproven:
                problems.append(f"{where(OPEN, number)}: {row[0]} is listed twice")
            if not stands:
                problems.append(f"{where(OPEN, number)}: {row[0]} must say \"In part\" or \"No test\"")
            if not re.search(r"[A-Za-z]", row[2]):
                problems.append(f"{where(OPEN, number)}: {row[0]} does not say what is missing")
            unproven[row[0]] = (stands, number)
    recorded = {}
    if START in text and END in text:
        for line in text.split(START, 1)[1].split(END, 1)[0].split("\n"):
            last = re.search(rf"\|\s*({ID})\s*\|\s*$", line)
            if last:
                recorded[last.group(1)[:3]] = int(last.group(1)[4:])
    return systems, unproven, retired, recorded


# ---- A system's page -----------------------------------------------------------------------------


def blocks(path):
    """The page cut into blocks (a paragraph, a list item, a table row), each with its line, the heading
    it is under, and whether its section is one that need not be numbered."""
    text = OTHER_COMMENT.sub(lambda m: "\n" * m.group(0).count("\n"), read(path))
    # A "not numbered" that runs over a line end is put on one line, so it stays in its block.
    text = re.sub(r"<!--\s*not numbered.*?-->", lambda m: m.group(0).replace("\n", " ") + "\n" * m.group(0).count("\n"),
                  text, flags=re.S)
    found, current, fence = [], None, None
    heading, part, named_level, skipped, under_heading = "", 0, None, False, False
    for number, line in enumerate(text.split("\n"), 1):
        stripped = line.strip()
        if fence:
            fence = None if stripped.startswith(fence) else fence
            continue
        if re.match(r"^(```|~~~)", stripped):
            fence, current = stripped[:3], None
            continue
        title = HEADING.match(line)
        if title:
            level = len(title.group(1))
            if named_level is not None and level <= named_level:
                named_level = None
            if named_level is None and plain(title.group(2)).lower() in UNNUMBERED:
                named_level = level
            heading, part, skipped, current, under_heading = plain(title.group(2)), part + 1, False, None, True
            continue
        if not stripped:
            current = None
            continue
        if under_heading and SECTION_SKIP.match(stripped):
            skipped, under_heading = True, False
            continue
        under_heading = False
        if stripped.startswith(">"):
            current = None
            continue
        new = {"line": number, "heading": heading, "part": part, "free": named_level is not None or skipped,
               "indent": 0, "text": stripped}
        item = ITEM.match(line)
        if stripped.startswith("|"):
            new["kind"], current = "row", None
        elif item:
            new.update(kind="item", indent=len(item.group(1)), text=line[item.end():].strip())
            current = new
        elif current is not None:
            current["text"] += " " + stripped
            continue
        else:
            new["kind"] = "paragraph"
            current = new
        found.append(new)
    # A table's heading row and the rule under it are not text.
    rule = lambda b: b["kind"] == "row" and all(re.fullmatch(r":?-+:?", c) for c in cells(b["text"]))
    drop = {i for i, b in enumerate(found) if rule(b)}
    drop |= {i - 1 for i in drop if i and found[i - 1]["kind"] == "row"}
    found = [b for i, b in enumerate(found) if i not in drop]
    # A paragraph or an item that ends in a colon runs on through the list under it.
    merged = []
    for block in found:
        lead = merged[-1] if merged else None
        if (lead and lead.get("open") and block["kind"] == "item" and block["part"] == lead["part"]
                and (lead["kind"] == "paragraph" or block["indent"] > lead["indent"])):
            lead["text"] += " " + block["text"]
            continue
        if lead:
            lead["open"] = False
        block["open"] = block["kind"] != "row" and plain(TOKEN.sub("", block["text"])).endswith(":")
        merged.append(block)
    return merged


def is_text(block):
    """Whether a block says anything: not a picture, a bare label, the status line or the standing warning."""
    text = plain(TOKEN.sub("", block["text"]))
    label = re.fullmatch(r"\*\*[^*]+\*\*", TOKEN.sub("", block["text"]).strip())
    return bool(re.search(r"[A-Za-z]", text)) and not label and not text.startswith(
        ("Status:", "True Horizon is an experimental, uncertified prototype"))


def requirements(system, known):
    """Every requirement marked on a system's page, in page order. For a numbered system, also the text
    that has neither a number nor a "not numbered"."""
    path, found = system["page"], []
    for block in blocks(path):
        position, tokens = 0, 0
        for token in TOKEN.finditer(block["text"]):
            text = plain(block["text"][position:token.start()])
            position, tokens = token.end(), tokens + 1
            if token.group(1):
                name = token.group(1)
                if not text:
                    problems.append(f"{where(path, block['line'])}: {name} has no text before it")
                if name[:3] != system["prefix"]:
                    problems.append(f"{where(path, block['line'])}: {name} is not one of this page's "
                                    f"({system['prefix']})")
                if name in known:
                    problems.append(f"{where(path, block['line'])}: {name} is used twice "
                                    f"(also {where(known[name]['page'], known[name]['line'])})")
                else:
                    known[name] = {"id": name, "text": text, "page": path, "line": block["line"],
                                   "heading": block["heading"], "system": system, "tests": []}
                    found.append(known[name])
            else:
                for name in re.findall(ID, token.group(2)):
                    system.setdefault("named", []).append((name, block["line"]))
        if not system["numbered"] or block["free"] or not is_text(block):
            continue
        if not tokens:
            problems.append(f"{where(path, block['line'])}: no number, and no \"not numbered\": "
                            f"\"{plain(block['text'])[:70]}\"")
        elif plain(block["text"][position:]):
            problems.append(f"{where(path, block['line'])}: text after the last number, with no "
                            f"\"not numbered\": \"{plain(block['text'][position:])[:70]}\"")
    return found


# ---- The tests -----------------------------------------------------------------------------------

DEFINITION = re.compile(r"^(?!(?:namespace|struct|class|enum|union|typedef|using|template|extern|static_assert|"
                        r"return|if|for|while|switch|else|do)\b)[A-Za-z_][^;{}()=]*?\b([A-Za-z_]\w*)\s*\(")
RECORD = re.compile(r"^(?:struct|class)\s+(\w+)[^;]*\{\s*$")
TAG = re.compile(r"(?://|#)\s*Proves\s+(part of\s+)?(.*)$")
TAGGED = re.compile(rf"^({ID}(?:(?:\s*,\s*|\s+and\s+|\s+){ID})*)(.*)$")


def units(path):
    """The functions (and structs) of a C++ file, as (name, first line, last line), found by the layout
    clang-format gives them: a definition starts in the first column and ends at a brace there."""
    found, lines, at = [], read(path).split("\n"), 0
    while at < len(lines):
        line = lines[at]
        record, definition = RECORD.match(line), DEFINITION.match(line)
        if record:
            end = next((i for i in range(at, len(lines)) if lines[i].startswith("};")), at)
            found.append((record.group(1), at + 1, end + 1))
            at = end
        elif definition:
            head = at
            while head < len(lines) and not re.search(r"[{;]\s*(//.*)?$|\}\s*$", lines[head]):
                head += 1
            ends = lines[head].rstrip() if head < len(lines) else ";"
            if re.search(r"\{\s*(//.*)?$", ends):
                end = next((i for i in range(head + 1, len(lines)) if lines[i].startswith("}")), head)
                found.append((definition.group(1), at + 1, end + 1))
                at = end
            elif "{" in ends and ends.endswith("}"):
                found.append((definition.group(1), at + 1, head + 1))
                at = head
        at += 1
    return found


def checks_run():
    """What tests/run.sh runs: the check programs it names, and the beginnings of the flights it flies."""
    script = read(TESTS / "run.sh")
    programs = set(" ".join(re.findall(r"for name in ([^;]+);", script)).split())
    flown = re.search(r"flights=\(([^)]*)\)", script)
    if "tests/Flights.cpp" in script:
        programs.add("Flights")
    return programs, (flown.group(1).split() if flown else []), "scenario=" in script


def tests(known, retired):
    """Every test, as {name: {"runs": in the checks or by hand, "claims": [(id, file, line, whole)]}}.
    Each claim is also put on its requirement. A claim is whole unless it says "part of"."""
    programs, flown, scenarios = checks_run()
    found = {}

    def test(name, runs):
        return found.setdefault(name, {"runs": runs, "claims": []})

    def claim(name, runs, ids, path, line, whole):
        for requirement in ids:
            if requirement in retired:
                problems.append(f"{where(path, line)}: {requirement} is retired")
            elif requirement not in known:
                problems.append(f"{where(path, line)}: {requirement} is not a requirement on any page")
            else:
                test(name, runs)["claims"].append((requirement, path, line, whole))
                if (name, runs, path, line, whole) not in known[requirement]["tests"]:
                    known[requirement]["tests"].append((name, runs, path, line, whole))

    def tags(path):
        for number, line in enumerate(read(path).split("\n"), 1):
            tag = TAG.search(line)
            if tag:
                ids = TAGGED.match(tag.group(2).strip())
                if ids:
                    yield number, re.findall(ID, ids.group(1)), not tag.group(1)
                elif re.match(r"[A-Z]+-?\d", tag.group(2).strip()):
                    problems.append(f"{where(path, number)}: \"Proves\" with a number that is not written "
                                    f"as ALR-012")

    sources = sorted(TESTS.glob("*.cpp")) + sorted((TESTS / "flights").glob("*.h"))
    for path in sources:
        program = "Flights" if path.parent.name == "flights" else path.stem
        in_checks = program in programs
        functions = units(path)
        lines = read(path).split("\n")
        flights = {}  # function -> the flights it is registered as
        for name, function in re.findall(r"\badd\(\s*\"([^\"]+)\"\s*,\s*(?:\[\]\s*\{\s*)?(?:\w+::)*(\w+)", "\n".join(lines)):
            flights.setdefault(function, []).append(name)

        def callers(function, seen=()):
            """The registered flights' functions that call a helper, through other helpers in the file."""
            found = []
            for name, first, last in functions:
                if name != function and name not in seen and re.search(rf"\b{function}\(", "\n".join(lines[first:last])):
                    found += [name] if name in flights else callers(name, seen + (function,))
            return found

        def labels(function):
            """A function's tests: the flights it is, or itself. A helper the flights share stands for
            each flight that calls it."""
            if path.parent.name == "flights":
                registered = [function] if function in flights else sorted(set(callers(function)))
                return [(f"Flights {name}", in_checks and any(name.startswith(p) for p in flown))
                        for one in registered for name in flights[one]]
            return [(f"{program} {function}", in_checks)]

        # Every flight, and every function a check program's main calls, is a test whether or not it claims.
        if path.parent.name == "flights":
            for function in flights:
                for name, runs in labels(function):
                    test(name, runs)
        else:
            defined = {name for name, _, _ in functions}
            for name, first, last in functions:
                if name == "main":
                    body = lines[first:last]
                    for called in re.findall(r"^\s+(\w+)\(\);", "\n".join(body), re.M):
                        if called in defined:
                            test(f"{program} {called}", in_checks)
                    if any(re.search(r"\b(?:assert|expect|check|require)\(", text, re.I) for text in body):
                        test(f"{program} main", in_checks)
        for number, ids, whole in tags(path):
            inside = [f for f in functions if f[1] <= number <= f[2]]
            if not inside:  # In the comment above a function: nothing but comments down to its first line.
                below = [f for f in functions if f[1] > number]
                between = lines[number:below[0][1] - 1] if below else ["x"]
                if all(not t.strip() or t.lstrip().startswith(("//", "template")) for t in between):
                    inside = below[:1]
            named = labels(inside[0][0]) if inside else []
            if not named:
                problems.append(f"{where(path, number)}: this \"Proves\" is not in a test: put it in a check's function, "
                                f"or in a flight's or a helper one calls, or in the comment above one")
            for name, runs in named:
                claim(name, runs, ids, path, number, whole)
    for path in sorted((TESTS / "scenarios").glob("*.txt")):
        name = f"Flights scenario {path.stem}"
        test(name, scenarios and "Flights" in programs)
        for number, ids, whole in tags(path):
            claim(name, found[name]["runs"], ids, path, number, whole)
    return found


# ---- Putting it together -------------------------------------------------------------------------


def gather():
    systems, untested, retired, recorded = register()
    registered = {system["page"] for system in systems}
    for path in sorted(SYSTEMS.rglob("*.md")):
        if path.name not in NOT_A_PAGE and path != SYSTEMS / "README.md" and path.resolve() not in registered:
            problems.append(f"{where(path)}: not in the table under \"The systems\" in {where(PAGE)}")
    known = {}
    for system in systems:
        if not system["page"].exists():
            problems.append(f"{where(PAGE)}: {system['name']}'s page does not exist")
            system["requirements"] = []
            continue
        system["requirements"] = requirements(system, known)
    for system in systems:
        for name, line in system.get("named", []):
            if name not in known:
                problems.append(f"{where(system['page'], line)}: a \"not numbered\" names {name}, which is on no page")
    found = tests(known, retired)
    for name in retired:
        if name in known:
            problems.append(f"{where(known[name]['page'], known[name]['line'])}: {name} is retired, and is here again")
    for requirement in known.values():
        whole = [t[0] for t in requirement["tests"] if t[4]]
        part = [t[0] for t in requirement["tests"] if not t[4]]
        if whole and part:
            problems.append(f"{where(requirement['page'], requirement['line'])}: {requirement['id']} is proven by "
                            f"{whole[0]} and \"part of\" by {part[0]}: once a requirement's tests prove it between "
                            f"them, none says \"part of\"")
    for name, (stands, line) in untested.items():
        if name not in known:
            problems.append(f"{where(OPEN, line)}: {name} is on no page")
        elif standing(known[name]) in ("checks", "hand"):
            problems.append(f"{where(OPEN, line)}: {name} is now proven by "
                            f"{next(t[0] for t in known[name]['tests'] if t[4])}: take it off the list")
        elif stands and stands != standing(known[name]):
            problems.append(f"{where(OPEN, line)}: {name} is listed as "
                            f"\"{'In part' if stands == 'part' else 'No test'}\", and the tests make it "
                            f"\"{'In part' if standing(known[name]) == 'part' else 'No test'}\"")
    for system in systems:
        used = {int(r["id"][4:]) for r in system["requirements"]}
        gone = {int(name[4:]) for name in retired if name[:3] == system["prefix"]}
        system["next"] = max([recorded.get(system["prefix"], 1)] + [n + 1 for n in used | gone])
        missing = [n for n in range(1, system["next"]) if n not in used and n not in gone]
        for number in missing:
            if number - 1 in missing:
                continue
            last = next(n for n in range(number, system["next"] + 1) if n + 1 not in missing)
            run = f"{system['prefix']}-{number:03d}" + (f" to {system['prefix']}-{last:03d} are" if last > number else " is")
            problems.append(f"{where(system['page'])}: {run} on no page and not under \"Retired numbers\": a number "
                            f"is never dropped, skipped or used again")
        if system["numbered"]:
            for requirement in system["requirements"]:
                if standing(requirement) in ("part", "none") and requirement["id"] not in untested:
                    problems.append(f"{where(requirement['page'], requirement['line'])}: {requirement['id']} "
                                    f"{'is proven only in part' if requirement['tests'] else 'has no test'}: tag the "
                                    f"test that proves it, or list it in {where(OPEN)} with what is missing")
    return systems, found, untested


def standing(requirement):
    """checks: a test the desktop checks run proves it; hand: only tests run by hand do; part: tests
    prove a part of it and none the whole; none."""
    if any(runs and whole for _, runs, _, _, whole in requirement["tests"]):
        return "checks"
    if any(whole for _, _, _, _, whole in requirement["tests"]):
        return "hand"
    return "part" if requirement["tests"] else "none"


def counts(systems):
    """The table and lists between the two trace comments in requirements.md."""
    lines = ["| System | Requirements | Proven by the desktop checks | Proven only by a test run by hand | "
             "Proven in part | No test | Next number |", "| --- | --- | --- | --- | --- | --- | --- |"]
    total, lists = [0, 0, 0, 0, 0], []
    for system in (s for s in systems if s["numbered"]):
        marks = [standing(r) for r in system["requirements"]]
        row = [len(marks)] + [marks.count(key) for key in ("checks", "hand", "part", "none")]
        total = [a + b for a, b in zip(total, row)]
        link = Path("..") / system["page"].relative_to(ROOT / "docs")
        lines.append(f"| [{system['name']}]({link.as_posix()}) | {' | '.join(map(str, row))} | "
                     f"{system['prefix']}-{system['next']:03d} |")
        for key, title in (("hand", "proven only by a test run by hand"), ("part", "proven in part"),
                           ("none", "no test")):
            ids = [r["id"][4:] for r in system["requirements"] if standing(r) == key]
            lists += ["", f"{system['name']}, {title}: " + (f"{system['prefix']}- " + ", ".join(ids) if ids else "none") + "."]
    lines.append(f"| **All of them** | {' | '.join(f'**{n}**' for n in total)} | |")
    lines += lists
    waiting = [f"{s['name']} ({s['prefix']})" for s in systems if not s["numbered"]]
    lines += ["", "Not yet numbered: " + (", ".join(waiting) if waiting else "none") + "."]
    return "\n".join(lines)


def table(systems, found):
    """The whole trace, both ways, as Markdown."""
    def place(path, line):
        return f"{path.relative_to(ROOT).as_posix()}:{line}"

    out = ["# Trace table", "", "Written by `tools/trace.py`. Not kept in the repository: run the tool for a fresh one.",
           "A test marked *by hand* is not run by `tests/run.sh`: it needs the full terrain store.", ""]
    for system in systems:
        if not system["requirements"]:
            continue
        out += [f"## {system['name']}", "", "| Requirement | Under | What it says | Tests |", "| --- | --- | --- | --- |"]
        for r in system["requirements"]:
            proof = "; ".join(f"{name}{'' if whole else ' *(in part)*'}{'' if runs else ' *(by hand)*'} "
                              f"({place(path, line)})" for name, runs, path, line, whole in r["tests"]) or "**none**"
            if standing(r) == "part":
                proof = "**In part only.** " + proof
            out.append(f"| {r['id']} | {r['heading']} | {r['text'].replace('|', '/')} | {proof} |")
        out.append("")
    out += ["## Each test and what it claims", "", "| Test | Run by | Requirements |", "| --- | --- | --- |"]
    for name in sorted(found):
        whole = {claim[0] for claim in found[name]["claims"] if claim[3]}
        claims = sorted({claim[0] + ("" if claim[0] in whole else " (part)") for claim in found[name]["claims"]})
        if claims:
            out.append(f"| {name} | {'the checks' if found[name]['runs'] else 'hand'} | {', '.join(claims)} |")
    silent = sorted(name for name in found if not found[name]["claims"])
    out += ["", f"## Tests that claim no requirement ({len(silent)} of {len(found)})", ""]
    out += [f"- {name}{'' if found[name]['runs'] else ' *(by hand)*'}" for name in silent]
    return "\n".join(out) + "\n"


def main():
    systems, found, untested = gather()
    board = counts(systems)
    text = read(PAGE)
    if START not in text or END not in text:
        sys.exit(f"{where(PAGE)} has lost its trace comments")
    head, rest = text.split(START, 1)
    current, tail = rest.split(END, 1)
    if "--next" in sys.argv:
        for system in systems:
            print(f"{system['prefix']}-{system['next']:03d}  {system['name']}")
        return 0
    if "--table" in sys.argv:
        target = sys.argv[sys.argv.index("--table") + 1:]
        if target and not target[0].startswith("--"):
            Path(target[0]).resolve().parent.mkdir(parents=True, exist_ok=True)
            Path(target[0]).write_text(table(systems, found), encoding="utf-8", newline="\n")
        else:
            sys.stdout.reconfigure(encoding="utf-8")
            print(table(systems, found))
        return 0
    if "--write" in sys.argv:
        PAGE.write_text(f"{head}{START}\n{board}\n{END}{tail}", encoding="utf-8", newline="\n")
    elif "--check" in sys.argv:
        if current.strip() != board:
            problems.append(f"{where(PAGE)}: the counts are not what the pages and tests give: "
                            f"run python tools/trace.py --write")
        build = ROOT / ".build"
        build.mkdir(exist_ok=True)
        (build / "trace.md").write_text(table(systems, found), encoding="utf-8", newline="\n")
    for problem in problems:
        print(problem)
    marked = [r for s in systems for r in s["requirements"]]
    silent = sum(1 for name in found if not found[name]["claims"])
    summary = (f"{len(marked)} requirements: {sum(standing(r) == 'checks' for r in marked)} proven by the desktop "
               f"checks, {sum(standing(r) == 'hand' for r in marked)} only by hand, "
               f"{sum(standing(r) == 'part' for r in marked)} in part, "
               f"{sum(standing(r) == 'none' for r in marked)} with no test. {silent} of {len(found)} tests claim none.")
    if problems:
        print(f"{len(problems)} problem(s) in the requirements trace. {summary}")
        return 1
    if "--check" in sys.argv:
        print(f"Requirements trace: {summary} Table in .build/trace.md.")
    else:
        sys.stdout.reconfigure(encoding="utf-8")
        print(board + "\n\n" + summary)
    return 0


if __name__ == "__main__":
    sys.exit(main())
