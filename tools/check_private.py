"""Check Git's index before sharing. Never print file contents or walk local folders."""

import argparse
import csv
import hashlib
import gzip
import io
from pathlib import Path, PurePosixPath
import re
import subprocess
import sys
import zipfile

ROOT = Path(__file__).resolve().parents[1]
LOCAL = {".private", ".scratch", ".secrets", ".build", ".arduino-cli", ".gradle", "node_modules",
         "logs", ".env", ".logview.json", ".netrc", ".npmrc", "podlinksecret.h", "firmwarestamp.h", "local.properties", "keystore.properties"}
PRIVATE = {".core", ".log", ".gpx", ".kml", ".kmz", ".fit", ".tcx", ".igc", ".nmea",
           ".key", ".pem", ".p12", ".pfx", ".jks", ".keystore", ".local", ".part",
           ".feed", ".elf", ".dmp", ".pcap", ".pcapng", ".p8", ".apk", ".aab", ".mobileprovision", ".ovpn"}
SECRET = re.compile(rb"-----BEGIN (?:[A-Z0-9 ]+ )?PRIVATE KEY-----|"
                    rb"\b(?:gh[pousr]_[A-Za-z0-9]{36,}|github_pat_\w{40,}|AKIA[A-Z0-9]{16}|"
                    rb"sk-[\w-]{32,}|AIza[\w-]{35,}|xox[baprs]-[\w-]{16,})")
COORDINATE = re.compile(rb"-?\d{1,3}\.\d{4,}|\d{1,3}\s*\xc2\xb0\s*\d{1,2}")
MAX_BYTES = 64 * 1024 * 1024


def problem(name, data, depth=0):
    path = PurePosixPath(name.lower().replace("\\", "/"))
    if (LOCAL.intersection(path.parts) or path.name.startswith(".env.") or path.suffix in PRIVATE
            or (path.suffix == ".tsv" and name != "tests/mutation/equivalent.tsv")
            or re.fullmatch(r"(?:\d{4}-\d\d-\d\d_\d{4}z_)?\d+\.bin", path.name)):
        return "local file, key or recording"
    if data.startswith(b"\xa3\x95\x80"):
        return "blackbox recording"
    if SECRET.search(data):
        return "possible credential"
    if data.startswith((b"\x1f\x8b", b"PK\x03\x04")):
        if depth >= 2:
            return "too many archive layers"
        if data.startswith(b"\x1f\x8b"):
            with gzip.GzipFile(fileobj=io.BytesIO(data)) as archive:
                raw = archive.read(MAX_BYTES + 1)
                if len(raw) > MAX_BYTES:
                    return "archive too large to check"
                return problem(path.stem, raw, depth + 1)
        with zipfile.ZipFile(io.BytesIO(data)) as archive:
            if sum(f.file_size for f in archive.infolist()) > 256 * 1024 * 1024:
                return "archive too large to check"
            for member in archive.infolist():
                issue = problem(member.filename, archive.read(member), depth + 1)
                if issue:
                    return issue
        return None
    head = data[:8192].decode("utf-8-sig", "replace").lower()
    if re.search(r"(?m)^#(?:att|imu|air|gps|panl)\t", head):
        return "blackbox replay"
    if re.search(r"(?m)^\d+(?:\.\d+)?\t(?:alert|detail|says|sensor|air/gnd)\t", head):
        return "recorded timeline"
    if re.search(r"<(?:gpx|kml|trkpt|gx:track)\b|\$g[an](?:rmc|gga|gll),", head):
        return "location track"
    # Recognize a delimited header even when the recording has been renamed.
    # Source expressions and JSON arrays also contain latitude and longitude names.
    for line in head.splitlines()[:8]:
        if not re.search(r"[,;\t]", line):
            continue
        if path.suffix not in {".csv", ".tsv"} and not re.fullmatch(r'[\w ."/,;\t()\[\]%-]+', line):
            continue
        fields = {v.split("[", 1)[0].strip() for v in next(csv.reader([re.sub(r"[;\t]", ",", line)]))}
        if (fields & {"lat", "lon", "lng", "long", "latitude", "longitude", "deglatitude", "deglongitude"}
                or {"time_s", "timeus"} <= fields or {"knots", "track_deg"} <= fields):
            return "recording or position table"
    if name == "docs/certification/drives.md" and COORDINATE.search(data):
        return "possible coordinate in road test report"
    return None


def indexed():
    # A forced add can bypass any .gitignore rule, including a developer's local one.
    ignored = subprocess.check_output(["git", "ls-files", "-ci", "--exclude-standard", "-z"], cwd=ROOT)
    if ignored:
        sys.exit("Git tracks ignored files. Review git ls-files -ci --exclude-standard locally.")
    listing = subprocess.check_output(["git", "ls-files", "--stage", "-z"], cwd=ROOT)
    with subprocess.Popen(["git", "cat-file", "--batch"], cwd=ROOT, stdin=subprocess.PIPE,
                          stdout=subprocess.PIPE) as git:
        for entry in listing.split(b"\0"):
            if not entry:
                continue
            meta, name = entry.split(b"\t", 1)
            mode, oid, stage = meta.split()
            if mode not in (b"100644", b"100755") or stage != b"0":
                raise ValueError("Resolve conflicts and remove links or nested repositories")
            git.stdin.write(oid + b"\n")
            git.stdin.flush()
            _, kind, size = git.stdout.readline().split()
            if kind != b"blob" or int(size) > MAX_BYTES:
                raise ValueError("Unexpected object or file too large to review")
            data = git.stdout.read(int(size))
            if git.stdout.read(1) != b"\n":
                raise ValueError("Incomplete Git object")
            yield name.decode(), data
        git.stdin.close()
        if git.wait():
            raise ValueError("Git could not read the index")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--staged", action="store_true", help="check exact indexed bytes, including unchanged files")
    args = parser.parse_args()
    count = failed = 0
    datasets = {}
    manifest = None
    for name, blob in indexed():
        if not args.staged:
            path = ROOT / name
            if path.is_symlink():
                raise ValueError("Cannot scan a symbolic link")
            if not path.exists():
                continue  # Local deletion. The staged check still checks Git's copy.
            blob = path.read_bytes()
        if name == "tools/public-data.sha256":
            manifest = blob.decode().splitlines()
        elif name.endswith((".bin", ".json.gz", ".dat")) and name.startswith(("tests/data/", "web/data/", "sim-nxi/data/")):
            datasets[name] = hashlib.sha256(blob).hexdigest()
        count += 1
        issue = problem(name, blob)
        if issue:
            print(f"{ascii(name)}: {issue}")
            failed += 1
    if manifest != [f"{datasets[name]}  {name}" for name in sorted(datasets)]:
        print("Public data changed. Verify origin and redistribution rights before updating tools/public-data.sha256.")
        failed += 1
    if not count:
        raise ValueError("No indexed files to check")
    print(f"Privacy check: {count} files, {failed} flagged. Review visual content and data sources separately.")
    return int(bool(failed))


if __name__ == "__main__":
    try:
        sys.exit(main())
    except (OSError, ValueError, RuntimeError, EOFError, zipfile.BadZipFile, subprocess.CalledProcessError) as exc:
        sys.exit(f"Privacy check incomplete ({type(exc).__name__}). Check Git and archive integrity.")
