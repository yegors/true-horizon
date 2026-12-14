"""Build firmware/panel/AircraftBuiltin.h: the aircraft profiles the firmware carries.

Each is a text file in firmware/panel/aircraft/, the same format a profile on the card has
(docs/guides/aircraft-profiles.md). The header holds each file's text as it is; the panel reads it with the
same code that reads the card's (AircraftData.h), so a profile is checked the same way wherever it comes from.

    python3 -I tools/aircraft.py            write the header
    python3 -I tools/aircraft.py --check    fail if the header is not what the files make

The first in ORDER is the profile a new panel flies; the rest follow it in that order.
"""
import argparse
import pathlib
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
FOLDER = ROOT / "firmware" / "panel" / "aircraft"
HEADER = ROOT / "firmware" / "panel" / "AircraftBuiltin.h"
ORDER = ["DA40NG", "C172S", "PA28-181"]
DELIMITER = "profile"


def header():
    names = sorted(p.stem for p in FOLDER.glob("*.txt"))
    missing = [n for n in ORDER if n not in names]
    if missing:
        sys.exit(f"no {', '.join(missing)} in {FOLDER}")
    names = ORDER + [n for n in names if n not in ORDER]
    out = [
        "#pragma once",
        "// The aircraft profiles the firmware carries, as their text files have them (firmware/panel/aircraft/).",
        "// Written by tools/aircraft.py: change the files and run it, not this.",
        "namespace builtinaircraft {",
        "struct File {",
        "  const char* id;",
        "  const char* text;",
        "};",
        "constexpr File files[] = {",
    ]
    for name in names:
        text = (FOLDER / f"{name}.txt").read_text(encoding="ascii").replace("\r\n", "\n")
        if f'){DELIMITER}"' in text:
            sys.exit(f"{name}.txt holds the raw string's delimiter")
        if len(name) > 16:
            sys.exit(f"{name}: the name is longer than 16 characters")
        out.append(f'    {{"{name}", R"{DELIMITER}({text}){DELIMITER}"}},')
    out += ["};", "constexpr unsigned count = sizeof(files) / sizeof(*files);", "}  // namespace builtinaircraft", ""]
    return "\n".join(out)


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--check", action="store_true", help="fail if the header is out of date")
    args = parser.parse_args()
    text = header()
    if args.check:
        if not HEADER.exists() or HEADER.read_text(encoding="ascii").replace("\r\n", "\n") != text:
            sys.exit(f"{HEADER.relative_to(ROOT)} is out of date: run python3 -I tools/aircraft.py")
        print("AircraftBuiltin.h matches firmware/panel/aircraft/")
        return
    HEADER.write_text(text, encoding="ascii", newline="\n")
    print(f"wrote {HEADER.relative_to(ROOT)}")


if __name__ == "__main__":
    main()
