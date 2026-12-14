"""Check the project's Markdown links, and the documentation paths that code names.

Every relative link in a Markdown file must reach a file or folder that exists, and a link with a
#fragment must name a heading in that file (GitHub's anchors). Every `docs/....md` path written in
code, scripts or the web pages must exist. Links to the web are not fetched.

Standard library only. Run from anywhere: python tools/check_docs.py
"""

import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
CODE = {".h", ".hpp", ".c", ".cpp", ".ino", ".py", ".ps1", ".sh", ".js", ".html", ".yml", ".yaml"}

LINK = re.compile(r"(?<!!)\[(?:[^\]\[]|\[[^\]]*\])*\]\(([^)\s]+)(?:\s+\"[^\"]*\")?\)|!\[[^\]]*\]\(([^)\s]+)\)")
REFERENCE = re.compile(r"^\s*\[[^\]]+\]:\s*(\S+)", re.M)
FENCE = re.compile(r"^(```|~~~).*?^\1\s*$", re.M | re.S)
INLINE_CODE = re.compile(r"`[^`\n]*`")
HEADING = re.compile(r"^(#{1,6})\s+(.*?)\s*#*\s*$", re.M)
HTML_ANCHOR = re.compile(r"<a\s+(?:name|id)=\"([^\"]+)\"", re.I)
DOC_PATH = re.compile(r"\bdocs/[A-Za-z0-9_./-]+\.md\b")


def files(suffixes):
    # Local experiments and generated trees may contain private notes or broken links.
    names = subprocess.check_output(["git", "ls-files", "-z"], cwd=ROOT).decode().split("\0")
    for name in names:
        path = ROOT / name
        if path.suffix in suffixes and not path.is_symlink() and path.is_file():
            yield path


def slug(text):
    """GitHub's anchor for a heading: markup dropped, lower case, punctuation removed, spaces to hyphens."""
    text = re.sub(r"!\[[^\]]*\]\([^)]*\)", "", text)
    text = re.sub(r"\[([^\]]*)\]\([^)]*\)", r"\1", text)
    text = re.sub(r"<[^>]+>", "", text)
    text = text.replace("`", "").replace("*", "").replace("~", "")
    text = re.sub(r"[^\w\- ]", "", text.strip().lower())
    return text.replace(" ", "-")


anchor_cache = {}


def anchors(path):
    if path not in anchor_cache:
        text = FENCE.sub("", path.read_text(encoding="utf-8"))
        seen, found = {}, set()
        for match in HEADING.finditer(text):
            base = slug(match.group(2))
            count = seen.get(base, 0)
            seen[base] = count + 1
            found.add(base if count == 0 else f"{base}-{count}")
        found.update(HTML_ANCHOR.findall(text))
        anchor_cache[path] = found
    return anchor_cache[path]


def check_markdown(path, problems):
    text = path.read_text(encoding="utf-8")
    body = INLINE_CODE.sub("", FENCE.sub("", text))
    targets = [m.group(1) or m.group(2) for m in LINK.finditer(body)] + REFERENCE.findall(body)
    for target in targets:
        target = target.strip("<>")
        if re.match(r"^[a-z][a-z0-9+.-]*:", target, re.I):  # http:, https:, mailto: and the like
            continue
        file_part, _, fragment = target.partition("#")
        destination = path if not file_part else (path.parent / file_part).resolve()
        where = path.relative_to(ROOT)
        if not destination.is_relative_to(ROOT) or not destination.exists():
            problems.append(f"{where}: {target} -> no such file")
            continue
        if fragment and destination.suffix == ".md" and fragment not in anchors(destination):
            problems.append(f"{where}: {target} -> no heading #{fragment}")


def check_code(path, problems):
    text = path.read_text(encoding="utf-8", errors="replace")
    for match in DOC_PATH.finditer(text):
        named = match.group(0)
        if not (ROOT / named).exists():
            line = text.count("\n", 0, match.start()) + 1
            problems.append(f"{path.relative_to(ROOT)}:{line}: {named} -> no such file")


def main():
    problems = []
    for path in sorted(files({".md"})):
        check_markdown(path, problems)
    for path in sorted(files(CODE)):
        if path.name != "check_docs.py":
            check_code(path, problems)
    for problem in problems:
        print(problem)
    if problems:
        print(f"{len(problems)} broken documentation link(s).")
        return 1
    print("Documentation links: all resolve.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
