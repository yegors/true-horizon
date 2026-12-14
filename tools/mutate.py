#!/usr/bin/env python3
"""Mutation testing: how much of the panel's decisions the checks would notice going wrong.

    python tools/mutate.py list <file> [--functions a,b] [--lines a-b]      the mutants there
    python tools/mutate.py run <file> [--functions a,b] [--lines a-b] [--sample N] [--seed S] [--jobs J]
                                      [--full-store <terrain root>] [--operators ...] [--again | --survivors]
    python tools/mutate.py report [<file> ...] [--context 2]                score per file, survivors
    python tools/mutate.py equivalent <id> <why>                            a mutant nothing could notice
    python tools/mutate.py accept <id> <why>                                one not worth a check of its own

A mutant is the firmware with one small change a slip of the pen could make: a comparison turned round,
&& for ||, a condition negated, a guard's early return taken out, a constant 20% out or off by one, fminf
for fmaxf, a minus dropped, true for false. Each is built in a copy of the project of its own (under
.build/mutation/slots, never the working tree) and put through the checks that include the file, cheapest
first, stopping at the first that fails:

    unit     the desktop checks (tests/*Checks.cpp) that include it
    render   RenderScreens, if it includes it
    flights  the CI flights (tests/run.sh's list) over web/data/terrain.bin
    full     with --full-store: every flight over the full terrain store

A mutant a check fails is killed; one that runs past its time is a timeout, killed too (it hung). One that
nothing notices survived: either the checks miss a change in what the pilot is told, or the mutant changes
nothing that can be seen (equivalent). The score is killed over killed and survived, equivalents left out.
Results go to .build/mutation/results.tsv, one line a mutant, and a run takes up where the last stopped:
mutants already there are not built again (--again does). A mutant's id comes from the file, the function,
the text of its line and the change, not the line's number, so it holds while the code around it moves.

Survivors judged are kept in tests/mutation/equivalent.tsv with the reason, so no later round reports
them again: `equivalent`, a mutant that changes nothing anything could see (left out of the score), or
`accepted`, one that changes a figure no rule names, by too little to matter (still counted against the
score, as it did survive). The checks a round adds to kill survivors are its result;
docs/systems/simulator.md says more.
"""
import argparse
import concurrent.futures
import hashlib
import os
import random
import re
import shutil
import subprocess
import sys
import threading
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
RESULTS = ROOT / ".build" / "mutation" / "results.tsv"
SLOTS = ROOT / ".build" / "mutation" / "slots"
EQUIVALENT = ROOT / "tests" / "mutation" / "equivalent.tsv"


def run_sh_checks():
    """The desktop checks tests/run.sh builds and runs, in its order, RenderScreens apart: a check added
    there joins the mutants' fast suite with nothing to change here."""
    m = re.search(r"^for name in (.*?); do", (ROOT / "tests" / "run.sh").read_text(), re.M)
    return [n for n in m.group(1).split() if n != "RenderScreens"]


CHECKS = run_sh_checks()
CHECK_ARGS = {"AirspaceChecks": [".build/airspace-checks", "tests/data"], "PhoneLinkChecks": ["tests/data/phone"]}
CXX = os.environ.get("CXX", "g++")
FLAGS = ["-std=c++17", "-O1", "-UNDEBUG", "-w", "-I", "tests/host", "-I", "firmware/libraries/PodLink/src"]
TIMEOUT = {"unit": 180, "render": 300, "flights": 900, "full": 3600}
FIELDS = ["id", "file", "line", "function", "operator", "original", "mutant", "status", "stage", "seconds",
          "detail"]

# ---- Finding the mutants -------------------------------------------------------------------------


def blank_strings(code):
    """The line with string and character literals' insides turned to spaces, so nothing in them is mutated."""
    out, quote, escape = [], None, False
    for c in code:
        if quote:
            if escape:
                escape = False
                out.append(" ")
            elif c == "\\":
                escape = True
                out.append(" ")
            elif c == quote:
                quote = None
                out.append(c)
            else:
                out.append(" ")
        else:
            if c in "\"'":
                quote = c
            out.append(c)
    return "".join(out)


def code_part(line):
    """The line without its // comment, strings blanked: what the operators look at."""
    blank = blank_strings(line)
    cut = blank.find("//")
    return blank if cut < 0 else blank[:cut]


def regions(lines, functions, spans):
    """Line numbers (1-based) to mutate, each with the function it is in if named: the bodies of the named
    functions, and the given spans."""
    keep = {}
    for a, b in spans:
        for n in range(a, b + 1):
            keep.setdefault(n, None)
    for name in functions:
        found = False
        head = re.compile(r"\b" + re.escape(name) + r"\s*\(")
        for i, line in enumerate(lines):
            code = code_part(line)
            if not head.search(code) or re.match(r"\s*(if|return|else|while|for)\b", code):
                continue
            # The signature may run over a few lines; a call or a declaration ends in ; first.
            k = i
            while k < len(lines) and k < i + 5 and not code_part(lines[k]).rstrip().endswith("{"):
                if ";" in code_part(lines[k]) or (k == i and "=" in code_part(lines[k]).split("(")[0]):
                    break
                k += 1
            if k >= len(lines) or not code_part(lines[k]).rstrip().endswith("{"):
                continue
            i0, i = i, k
            depth, j = 0, i
            while j < len(lines):
                c = code_part(lines[j])
                depth += c.count("{") - c.count("}")
                if depth <= 0 and j > i or (depth == 0 and "}" in c and j >= i):
                    break
                j += 1
            for n in range(i + 2, j + 1):  # The body, not the signature.
                keep[n] = name
            found = True
        if not found:
            sys.exit(f"no function {name} in the file")
    return keep


NUMBER = re.compile(r"(?<![\w.])(\d+\.\d*|\.\d+|\d+)(f|u|U|ul|UL|l|L)?(?![\w.])")
OPERATORS = ["relational", "equality", "logical", "negate", "guard", "constant", "minmax", "arith", "sign",
             "bool", "boundary"]
DEFAULT_OPERATORS = [o for o in OPERATORS if o != "boundary"]


def nudge(text, suffix):
    """A constant 20% out each way; one out each way if a whole number under 10. One out on 2,000 ms or
    25 kt is a test of where a check samples, not of the rule: no pilot would see it, and it floods the
    report with survivors that each need judging."""
    if "." in text:
        v = float(text)
        if v == 0:
            return []
        out = []
        for k in (1.2, 0.8):
            s = f"{v * k:.6g}"
            if "." not in s and "e" not in s:
                s += ".0" if not suffix else "."
            out.append(s + (suffix or ""))
        return out
    v = int(text)
    if v > 1000000:
        return []
    near = (v + 1, v - 1) if v < 10 else (round(v * 1.2), round(v * .8))
    return [str(w) + (suffix or "") for w in near if w >= 0 and w != v]


def mutants_of(line, operators):
    """(column, original, replacement, operator) for each mutant of one line."""
    code = code_part(line)
    s = code.strip()
    if not s or s.startswith("#") or s.startswith("static_assert") or s.startswith("case "):
        return []
    found = []

    def each(pattern, swap, op):
        for m in re.finditer(pattern, code):
            r = swap(m.group(0))
            if r is not None and r != m.group(0):
                found.append((m.start(), m.group(0), r, op))

    if "relational" in operators:  # Turned round: a < b becomes a >= b.
        flip = {" < ": " >= ", " <= ": " > ", " > ": " <= ", " >= ": " < "}
        each(r" (<=|>=|<|>) ", lambda t: flip[t], "relational")
    if "boundary" in operators:
        edge = {" < ": " <= ", " <= ": " < ", " > ": " >= ", " >= ": " > "}
        each(r" (<=|>=|<|>) ", lambda t: edge[t], "boundary")
    if "equality" in operators:
        each(r" (==|!=) ", lambda t: " != " if t == " == " else " == ", "equality")
    if "logical" in operators:
        each(r" (&&|\|\|) ", lambda t: " || " if t == " && " else " && ", "logical")
    if "minmax" in operators:
        pairs = {"fminf(": "fmaxf(", "fmaxf(": "fminf(", "fmin(": "fmax(", "fmax(": "fmin(",
                 "std::min(": "std::max(", "std::max(": "std::min("}
        each(r"(std::min\(|std::max\(|\bfminf\(|\bfmaxf\(|\bfmin\(|\bfmax\()", lambda t: pairs[t], "minmax")
    if "arith" in operators:
        each(r" (\+|-) ", lambda t: " - " if t == " + " else " + ", "arith")
    if "sign" in operators:
        for m in re.finditer(r"(?:[=(,?:]\s*|return\s+)(-)(?=[A-Za-z_(.\d])", code):
            found.append((m.start(1), "-", "", "sign"))
    if "bool" in operators:
        each(r"\b(true|false)\b", lambda t: "false" if t == "true" else "true", "bool")
    if "constant" in operators:
        for m in NUMBER.finditer(code):
            before = code[: m.start()]
            if re.search(r"\[\s*$", before) or re.search(r"0x$", before):
                continue
            # `since = now ? now : 1`: a timer's start, never 0 as 0 means not started. Equivalent each way.
            if re.search(r"\?\s*now\s*:\s*$", before):
                continue
            for r in nudge(m.group(1), m.group(2)):
                found.append((m.start(), m.group(0), r, "constant"))
    if "negate" in operators:
        for m in re.finditer(r"\bif \(", code):
            depth, j = 1, m.end()
            while j < len(code) and depth:
                depth += {"(": 1, ")": -1}.get(code[j], 0)
                j += 1
            if depth == 0:
                inner = line[m.end(): j - 1]
                found.append((m.start(), line[m.start(): j], "if (!(" + inner + "))", "negate"))
    if "guard" in operators and re.match(r"\s*if \(.*\) (return|continue|break)\b[^;]*;\s*$", code):
        found.append((0, line, "", "guard"))
    return found


def function_of(lines, number):
    """The name of the function a line is in, for the report and the id."""
    for i in range(number - 1, -1, -1):
        m = re.match(r"\s*(?:static |inline |constexpr )*[\w:<>*&, ]+?\b(\w+)\(.*\)\s*(const)?\s*\{\s*$",
                     code_part(lines[i]))
        if m and m.group(1) not in ("if", "for", "while", "switch", "return"):
            return m.group(1)
    return "-"


def enumerate_mutants(rel, functions, spans, operators):
    path = ROOT / rel
    lines = path.read_text().split("\n")
    wanted = regions(lines, functions, spans) if functions or spans else dict.fromkeys(range(1, len(lines) + 1))
    out, seen = [], {}
    for number in sorted(wanted):
        line = lines[number - 1]
        fn = wanted[number] or function_of(lines, number)
        for col, original, replacement, op in mutants_of(line, operators):
            key = (fn, line.strip(), op, col, replacement)
            seen[key] = seen.get(key, 0) + 1
            digest = hashlib.sha1("\x1f".join([rel, *map(str, key), str(seen[key])]).encode()).hexdigest()[:10]
            if op == "guard":
                mutated = ""
            else:
                mutated = line[:col] + replacement + line[col + len(original):]
            out.append({"id": digest, "file": rel, "line": number, "function": fn, "operator": op,
                        "original": original.strip(), "mutant": replacement.strip() or "(removed)",
                        "text": line, "mutated": mutated})
    return out


# ---- Running them ------------------------------------------------------------------------------


def read_results():
    rows = {}
    if RESULTS.exists():
        for line in RESULTS.read_text().split("\n")[1:]:
            if line:
                parts = line.split("\t")
                rows[parts[0]] = dict(zip(FIELDS, parts))
    return rows


def read_equivalents():
    """id: kind (equivalent or accepted)."""
    rows = {}
    if EQUIVALENT.exists():
        for line in EQUIVALENT.read_text().split("\n"):
            if line and not line.startswith("#"):
                parts = line.split("\t")
                rows[parts[0]] = parts[1]
    return rows


lock = threading.Lock()


def record(row):
    with lock:
        new = not RESULTS.exists()
        RESULTS.parent.mkdir(parents=True, exist_ok=True)
        with RESULTS.open("a") as f:
            if new:
                f.write("\t".join(FIELDS) + "\n")
            f.write("\t".join(str(row.get(k, "")).replace("\t", " ").replace("\n", " ") for k in FIELDS) + "\n")


def includes(target):
    """Which checks include the file, from the compiler's own list of what each includes."""
    found = {}
    for name in CHECKS + ["RenderScreens", "Flights"]:
        out = subprocess.run([CXX, *FLAGS, "-MM", f"tests/{name}.cpp"], cwd=ROOT, capture_output=True,
                             text=True).stdout
        paths = {os.path.normpath(p) for p in out.replace("\\\n", " ").split()[1:]}
        found[name] = os.path.normpath(target) in paths
    return found


def ci_flights():
    text = (ROOT / "tests" / "run.sh").read_text()
    m = re.search(r"^flights=\((.*?)\)", text, re.S | re.M)
    return ",".join(m.group(1).split())


def make_slot(k):
    slot = SLOTS / str(k)
    slot.mkdir(parents=True, exist_ok=True)
    subprocess.run(["rsync", "-a", "--delete", "--exclude", ".build", "--exclude", "app", "--exclude", "hardware",
                    "--exclude", "docs/screens", "--exclude", ".git", f"{ROOT}/", f"{slot}/"], check=True)
    (slot / ".build").mkdir(exist_ok=True)
    return slot


def run_stage(slot, stage, argv, timeout):
    """0 if it passed, else (status, detail)."""
    try:
        p = subprocess.run(argv, cwd=slot, capture_output=True, text=True, timeout=timeout)
    except subprocess.TimeoutExpired:
        return ("timeout", f"{stage} ran past {timeout} s")
    if p.returncode == 0:
        return 0
    text = (p.stdout + "\n" + p.stderr).split("\n")
    lines = [t for t in text if re.search(r"FAIL|Assertion|failed|error:|CHECK", t)] or [t for t in text if t]
    return ("killed", (lines[0] if lines else f"exit {p.returncode}")[:300])


def try_mutant(slot, m, uses, flights, full_store, flight_jobs, only=None):
    target = slot / m["file"]
    original = target.read_text()
    lines = original.split("\n")
    if lines[m["line"] - 1] != m["text"]:
        return {"status": "stale", "stage": "-", "detail": "the line is not as it was listed"}
    lines[m["line"] - 1] = m["mutated"]
    target.write_text("\n".join(lines))
    bin_dir = slot / ".build"
    try:
        stages = []
        units = [n for n in CHECKS if uses.get(n)]
        if units:
            stages.append(("unit", units))
        if uses.get("RenderScreens"):
            stages.append(("render", ["RenderScreens"]))
        if uses.get("Flights"):
            stages.append(("flights", ["Flights"]))
            if full_store:
                stages.append(("full", ["Flights"]))
        for stage, names in stages:
            if only and stage not in only:
                continue
            for name in names:
                exe = bin_dir / name
                if not (stage == "full"):
                    try:
                        b = subprocess.run([CXX, *FLAGS, "-o", str(exe), f"tests/{name}.cpp"], cwd=slot,
                                           capture_output=True, text=True, timeout=600)
                    except subprocess.TimeoutExpired:
                        return {"status": "compile-error", "stage": stage, "detail": "the build ran past 600 s"}
                    if b.returncode:
                        err = [t for t in b.stderr.split("\n") if "error" in t]
                        return {"status": "compile-error", "stage": stage, "detail": (err[0] if err else "")[:300]}
                if name == "Flights" and stage == "flights":
                    argv = [str(exe), "web/data/terrain.bin", "-", "-", f"only={flights}", f"jobs={flight_jobs}"]
                elif name == "Flights":
                    argv = [str(exe), full_store, "-", "-", f"jobs={flight_jobs}"]
                else:
                    argv = [str(exe), *CHECK_ARGS.get(name, [])]
                verdict = run_stage(slot, stage, argv, TIMEOUT[stage])
                if verdict:
                    return {"status": verdict[0], "stage": f"{stage}:{name}", "detail": verdict[1]}
        return {"status": "survived", "stage": "-", "detail": ""}
    finally:
        target.write_text(original)


def run(args):
    rel = str(Path(args.file).resolve().relative_to(ROOT))
    mutants = enumerate_mutants(rel, split(args.functions), spans_of(args.lines), args.operators.split(","))
    done, equivalent = read_results(), read_equivalents()
    if args.survivors:  # After checks were added: does each kill what it was written for?
        todo = [m for m in mutants if m["id"] not in equivalent and done.get(m["id"], {}).get("status") == "survived"]
    else:
        todo = [m for m in mutants if m["id"] not in equivalent and (args.again or m["id"] not in done)]
    random.Random(args.seed).shuffle(todo)
    if args.sample:
        todo = todo[: args.sample]
    if not todo:
        print(f"{rel}: nothing left to run ({len(mutants)} mutants, all in the results or equivalent)")
        return
    uses = includes(rel)
    print(f"{rel}: {len(todo)} of {len(mutants)} mutants; checks that include it: "
          + ", ".join(n for n, u in uses.items() if u))
    flights = ci_flights()
    full = str(Path(args.full_store).resolve()) if args.full_store else None
    jobs = max(1, min(args.jobs, len(todo)))
    slots = [make_slot(k) for k in range(jobs)]
    # The checks must pass on the code as it is, or every mutant would look killed.
    only = split(args.stages)
    base = try_mutant(slots[0], {**todo[0], "mutated": todo[0]["text"]}, uses, flights, full, args.flight_jobs,
                      only)
    if base["status"] != "survived":
        sys.exit(f"the checks fail without a mutant: {base['stage']} {base['detail']}")
    free = list(slots)
    started = time.time()
    counts = {}

    def one(m):
        with lock:
            slot = free.pop()
        try:
            t0 = time.time()
            verdict = try_mutant(slot, m, uses, flights, full, args.flight_jobs, only)
            row = {**m, **verdict, "seconds": f"{time.time() - t0:.0f}"}
            if not (only and verdict["status"] == "survived"):  # Not every stage ran: it stays as it was.
                record(row)
            with lock:
                counts[verdict["status"]] = counts.get(verdict["status"], 0) + 1
                n = sum(counts.values())
                print(f"[{n}/{len(todo)} {time.time() - started:.0f} s] {verdict['status']:13} {m['id']} "
                      f"{rel}:{m['line']} {m['operator']} {m['original']} -> {m['mutant']}  {verdict['stage']}",
                      flush=True)
        finally:
            with lock:
                free.append(slot)

    with concurrent.futures.ThreadPoolExecutor(jobs) as pool:
        list(pool.map(one, todo))
    print(", ".join(f"{k} {v}" for k, v in sorted(counts.items())))


# ---- Reading them -------------------------------------------------------------------------------


def report(args):
    rows, equivalent = read_results(), read_equivalents()
    files = [str(Path(f).resolve().relative_to(ROOT)) for f in args.files] if args.files else None
    by_file = {}
    for r in rows.values():
        if files and r["file"] not in files:
            continue
        if r["id"] in equivalent and r["status"] == "survived":
            r["status"] = equivalent[r["id"]]
        by_file.setdefault(r["file"], []).append(r)
    print(f"{'file':42} {'mutants':>7} {'killed':>6} {'timeout':>7} {'survived':>8} {'accepted':>8} {'equiv':>5} "
          f"{'no build':>8} {'score':>6}")
    total = {}
    for f, rs in sorted(by_file.items()):
        c = {s: sum(1 for r in rs if r["status"] == s) for s in
             ("killed", "timeout", "survived", "accepted", "equivalent", "compile-error", "stale")}
        for k, v in c.items():
            total[k] = total.get(k, 0) + v
        dead = c["killed"] + c["timeout"]
        lived = c["survived"] + c["accepted"]
        score = f"{100 * dead / (dead + lived):.0f}%" if dead + lived else "-"
        print(f"{f:42} {len(rs):7} {c['killed']:6} {c['timeout']:7} {c['survived']:8} {c['accepted']:8} "
              f"{c['equivalent']:5} {c['compile-error']:8} {score:>6}")
    if len(by_file) > 1:
        dead = total["killed"] + total["timeout"]
        lived = total["survived"] + total["accepted"]
        print(f"{'all':42} {sum(len(v) for v in by_file.values()):7} {total['killed']:6} {total['timeout']:7} "
              f"{total['survived']:8} {total['accepted']:8} {total['equivalent']:5} {total['compile-error']:8} "
              f"{100 * dead / max(1, dead + lived):5.0f}%")
    survivors = [r for rs in by_file.values() for r in rs if r["status"] == "survived"]
    if survivors and not args.quiet:
        print(f"\n{len(survivors)} survived. Kill each with a check of the rule it breaks, or mark it: "
              "`tools/mutate.py equivalent <id> <why>` if nothing could see it, `accept` if no rule names it:")
        for r in sorted(survivors, key=lambda r: (r["file"], int(r["line"]))):
            print(f"\n{r['id']}  {r['file']}:{r['line']}  in {r['function']}  {r['operator']}: "
                  f"{r['original']}  ->  {r['mutant']}")
            lines = (ROOT / r["file"]).read_text().split("\n")
            n = int(r["line"])
            for k in range(max(1, n - args.context), min(len(lines), n + args.context) + 1):
                print(f"  {'>' if k == n else ' '} {k:5} {lines[k - 1]}")


def mark(args):
    rows = read_results()
    r = rows.get(args.id)
    if not r:
        sys.exit(f"no mutant {args.id} in {RESULTS}")
    kind = "equivalent" if args.command == "equivalent" else "accepted"
    EQUIVALENT.parent.mkdir(parents=True, exist_ok=True)
    new = not EQUIVALENT.exists()
    with EQUIVALENT.open("a") as f:
        if new:
            f.write("# Survivors judged (tools/mutate.py): id, kind, where (the line when judged), in, what, why.\n"
                    "# equivalent: nothing could tell it from the code as it is. accepted: a figure no rule names,\n"
                    "# changed by too little to matter; it still counts against the score.\n")
        f.write("\t".join([r["id"], kind, f"{r['file']}:{r['line']}", r["function"],
                           f"{r['original']} -> {r['mutant']}", " ".join(args.why)]) + "\n")
    print(f"{args.id} marked {kind}")


def split(text):
    return [t for t in (text or "").split(",") if t]


def spans_of(text):
    out = []
    for part in split(text):
        a, _, b = part.partition("-")
        out.append((int(a), int(b or a)))
    return out


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = p.add_subparsers(dest="command", required=True)
    for name in ("list", "run"):
        s = sub.add_parser(name)
        s.add_argument("file")
        s.add_argument("--functions", help="comma-separated: mutate inside these functions only")
        s.add_argument("--lines", help="comma-separated spans, e.g. 300-320,400")
        s.add_argument("--operators", default=",".join(DEFAULT_OPERATORS),
                       help="of " + ", ".join(OPERATORS) + "; boundary (< for <=) is off by default: between "
                       "floats it is nearly always equivalent")
        if name == "run":
            s.add_argument("--sample", type=int, help="this many, chosen by --seed")
            s.add_argument("--seed", type=int, default=1)
            s.add_argument("--jobs", type=int, default=min(16, os.cpu_count() or 4))
            s.add_argument("--flight-jobs", type=int, default=1, help="flights at once within one mutant")
            s.add_argument("--full-store", help="also fly every flight over this terrain store root")
            s.add_argument("--again", action="store_true", help="run mutants already in the results again")
            s.add_argument("--stages", help="run only these of unit, render, flights, full: a quick look at "
                           "whether new checks kill the survivors; a mutant that passes them is not recorded")
            s.add_argument("--survivors", action="store_true",
                           help="run again only the survivors not yet judged: after adding checks")
    s = sub.add_parser("report")
    s.add_argument("files", nargs="*")
    s.add_argument("--context", type=int, default=2)
    s.add_argument("--quiet", action="store_true", help="the scores only")
    for name in ("equivalent", "accept"):
        s = sub.add_parser(name)
        s.add_argument("id")
        s.add_argument("why", nargs="+")
    args = p.parse_args()
    if args.command == "list":
        rel = str(Path(args.file).resolve().relative_to(ROOT))
        ms = enumerate_mutants(rel, split(args.functions), spans_of(args.lines), args.operators.split(","))
        for m in ms:
            print(f"{m['id']}  {rel}:{m['line']}  {m['function']}  {m['operator']}: {m['original']} -> {m['mutant']}")
        print(f"{len(ms)} mutants")
    elif args.command == "run":
        run(args)
    elif args.command == "report":
        report(args)
    else:
        mark(args)


if __name__ == "__main__":
    main()
