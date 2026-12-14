#!/usr/bin/env python3
"""Inspect blackbox recordings on this computer. Offline by default.

  python tools/logview.py                       use .private/logs or drop a file
  python tools/logview.py <folders>             read only the named folders
  python tools/logview.py --no-open             start without opening a browser
  python tools/logview.py --online-map <folder> allow external scripts and location-based map requests

The local server saves summaries in .logview.json beside the logs. Keep both private.
Use the online map only with non-sensitive examples. Remote code runs in the viewer
and tile providers can see the area being viewed. Needs only the standard library.
"""
import argparse
import datetime
import http.server
import json
import mimetypes
from pathlib import Path
import os
import re
import subprocess
import sys
import threading
import urllib.parse
import webbrowser

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
PAGE = os.path.join(HERE, "logview")
FONTS = os.path.join(ROOT, "app", "android", "app", "src", "main", "assets", "fonts")
sys.path.insert(0, HERE)
import blackbox  # noqa: E402

KT = 1.943844
INDEX_VERSION = 4


def enum_names(header, name):
    """An enum's names by number, read from the firmware so the viewer says what the panel says."""
    try:
        with open(os.path.join(ROOT, "firmware", "panel", header), encoding="utf-8") as f:
            text = f.read()
    except OSError:
        return {}
    body = re.search(r"enum (?:class )?%s\b[^{;]*\{(.*?)\}" % name, text, re.S)
    if not body:
        return {}
    names = []
    for line in body.group(1).splitlines():
        line = line.split("//")[0]
        names += [n.strip() for n in line.split(",") if re.fullmatch(r"\s*[A-Za-z_]\w*\s*", n)]
    return dict(enumerate(names))


def names():
    return {
        "events": blackbox.EVENTS, "pressed": blackbox.PRESSED, "resets": blackbox.RESETS,
        "ends": dict(enumerate(blackbox.ENDS)), "verdicts": blackbox.VERDICTS,
        "actions": blackbox.action_names(), "pages": enum_names("PanelState.h", "Page"),
        "tabs": enum_names("PanelState.h", "Tab"), "levels": enum_names("PanelAlerts.h", "Level"),
        "altitudeSources": enum_names("AirInstruments.h", "AltitudeSource"),
        "limits": blackbox.LIMITS,
    }


def summary(path):
    """What the list says of a log, with no position in it."""
    reader, records = blackbox.read_log(path)
    times = [r["TimeUS"] for _, r in records if "TimeUS" in r]
    out = {"records": sum(reader.count.values()), "skipped": reader.skipped}
    if not times:
        return out
    start, end = min(times) / 1e6, max(times) / 1e6
    offset = blackbox.utc_offset(records)
    out["seconds"] = round(end - start, 1)
    if offset is not None:
        out["start"] = datetime.datetime.fromtimestamp(start + offset, datetime.timezone.utc).strftime(
            "%Y-%m-%dT%H:%M:%SZ")
    distance, top, last, fixes, top_ias = 0.0, 0.0, None, 0, 0.0
    alerts, worst, presses = 0, 0, 0
    for name, r in records:
        if name == "GPS":
            t = r["TimeUS"] / 1e6
            if r["Status"] >= 3 and r["HAcc"] < 50:
                fixes += 1
                if last is not None and 0 < t - last < 2:
                    distance += r["Spd"] * (t - last)
                top = max(top, r["Spd"] * KT)
                last = t
            else:
                last = None
        elif name == "AIR":
            if r["IAS"] == r["IAS"]:
                top_ias = max(top_ias, r["IAS"])
        elif name == "ALRT":
            if r["Text"]:
                alerts += 1
                worst = max(worst, r["Level"])
        elif name == "EV":
            presses += r["Id"] == blackbox.PRESSED
        elif name == "BOOT":
            out["session"] = r.get("Sess", 0)
            out["firmware"] = f"{r['Ver']}+{r['Git']}" if r.get("Ver") else f"built {r['Build'][:10]}"
            out["reset"] = blackbox.RESETS.get(r["Reason"], str(r["Reason"]))
            if r["Prev"]:
                out["previous"] = r["Prev"]
                out["previousEnd"] = blackbox.ENDS[r["PrevEnd"]] if r["PrevEnd"] < len(blackbox.ENDS) else "unknown"
                out["previousSeconds"] = r["PrevUp"]
        elif name == "CRSH":
            out["crash"] = r["Task"]
    if not out.get("session"):  # Logs from before the record named its session carry it in the file's name.
        digits = re.findall(r"\d+", os.path.splitext(os.path.basename(path))[0])  # A copy named by hand: 265.BIN
        out["session"] = blackbox.name_session(path) or (int(digits[-1]) if digits else 0)
    out.update(nm=round(distance / 1852, 1), topKt=round(top), topIasKt=round(top_ias), fixes=fixes,
               alerts=alerts, worstAlert=worst, presses=presses)
    return out


class Library:
    """The folders' logs and their sums. The sums are kept beside the logs, by each file's size and time."""

    def __init__(self, folders):
        self.folders = [os.path.abspath(f) for f in folders]
        self.lock = threading.Lock()

    def scan(self):
        logs = []
        with self.lock:
            for n, folder in enumerate(self.folders):
                if not os.path.isdir(folder):
                    continue
                cache_path = os.path.join(folder, ".logview.json")
                try:
                    with open(cache_path, encoding="utf-8") as f:
                        cache = json.load(f)
                    if cache.get("version") != INDEX_VERSION:
                        cache = {}
                except (OSError, ValueError):
                    cache = {}
                kept, changed = {}, False
                for name in sorted(os.listdir(folder)):
                    if not name.upper().endswith(".BIN"):
                        continue
                    path = os.path.join(folder, name)
                    st = os.stat(path)
                    key = f"{st.st_size}:{int(st.st_mtime)}"
                    entry = cache.get("logs", {}).get(name)
                    if not entry or entry.get("key") != key:
                        try:
                            entry = {"key": key, "summary": summary(path)}
                        except Exception as e:  # A file that is no log is listed as such, not hidden.
                            entry = {"key": key, "summary": {"error": str(e)}}
                        changed = True
                    kept[name] = entry
                    if not entry["summary"].get("records"):  # A .bin that is no log, such as a firmware image.
                        continue
                    logs.append({"id": f"{n}/{name}", "name": name, "bytes": st.st_size,
                                 "core": os.path.exists(os.path.splitext(path)[0] + ".CORE"), **entry["summary"]})
                if changed or set(kept) != set(cache.get("logs", {})):
                    try:
                        with open(cache_path, "w", encoding="utf-8") as f:
                            json.dump({"version": INDEX_VERSION, "logs": kept}, f)
                    except OSError:
                        pass
        return logs

    def path(self, log_id):
        """The file an id names, only if it is a log in one of the folders."""
        n, _, name = log_id.partition("/")
        if not n.isdigit() or int(n) >= len(self.folders) or name != os.path.basename(name):
            return None
        if not name.upper().endswith(".BIN"):
            return None
        path = os.path.join(self.folders[int(n)], name)
        return path if os.path.isfile(path) else None


def viewer_page(online_map=False):
    with open(os.path.join(PAGE, "index.html"), encoding="utf-8") as f:
        html = f.read()
    if online_map:
        html = html.replace("<!-- online-map-style -->", '<link rel="stylesheet" href="https://unpkg.com/maplibre-gl@5.6.0/dist/maplibre-gl.css">')
        html = html.replace("<!-- online-map-script -->", '<script src="https://unpkg.com/maplibre-gl@5.6.0/dist/maplibre-gl.js"></script>')
        html = html.replace(">Offline</span>", ">Online map</span>")
    return html.encode("utf-8")


def make_handler(library, online_map=False):
    banners = blackbox.banner_names()
    named = names()

    class Handler(http.server.BaseHTTPRequestHandler):
        protocol_version = "HTTP/1.1"

        def log_message(self, *args):
            pass

        def send(self, body, kind="application/json", status=200):
            if not isinstance(body, bytes):
                body = json.dumps(body).encode()
            self.send_response(status)
            self.send_header("Content-Type", kind)
            self.send_header("Content-Length", str(len(body)))
            self.send_header("Cache-Control", "no-store")
            self.send_header("Referrer-Policy", "no-referrer")
            if not online_map:
                self.send_header("Content-Security-Policy",
                                 "default-src 'self'; style-src 'self' 'unsafe-inline'; img-src 'self' data:; "
                                 "object-src 'none'; frame-ancestors 'none'; base-uri 'none'")
            self.end_headers()
            self.wfile.write(body)

        def file(self, base, rel):
            path = os.path.realpath(os.path.join(base, rel))
            if not Path(path).is_relative_to(Path(base).resolve()) or not os.path.isfile(path):
                return self.send({"error": "not found"}, status=404)
            kind = mimetypes.guess_type(path)[0] or "application/octet-stream"
            if path.endswith(".js"):
                kind = "text/javascript"
            with open(path, "rb") as f:
                self.send(f.read(), kind)

        # The paths say "blackbox", "sessions", "file" and "figures", and carry the log's id in the path, not after
        # a question mark: an ad blocker's list of trackers stops "/api/log?id=" (seen 12 December 2026), and the
        # page then opens with no log.
        def do_GET(self):
            url = urllib.parse.urlparse(self.path)
            query = urllib.parse.parse_qs(url.query)
            route = urllib.parse.unquote(url.path)
            if route in ("/", "/index.html"):
                return self.send(viewer_page(online_map), "text/html; charset=utf-8")
            if route == "/blackbox/sessions":
                return self.send({"folders": [os.path.basename(folder) for folder in library.folders], "logs": library.scan()})
            if route == "/blackbox/names":
                return self.send(named)
            for kind in ("file", "figures"):
                if not route.startswith(f"/blackbox/{kind}/"):
                    continue
                path = library.path(route[len(f"/blackbox/{kind}/"):])
                if not path:
                    return self.send({"error": "no such log"}, status=404)
                if kind == "file":
                    with open(path, "rb") as f:
                        return self.send(f.read(), "application/octet-stream")
                trim = float(query.get("trim", ["180"])[0])
                return self.send({"markdown": "\n".join(blackbox.drive_report(path, trim, banners))})
            if route.startswith("/fonts/"):
                return self.file(FONTS, route[len("/fonts/"):])
            return self.file(PAGE, route.lstrip("/"))

    return Handler


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("folders", nargs="*", help="folders of .BIN logs (default: .private/logs)")
    p.add_argument("--online-map", action="store_true",
                   help="load external map code and reveal the displayed area to tile providers")
    p.add_argument("--port", type=int, default=8640, help="the first port to try (default 8640)")
    p.add_argument("--no-open", action="store_true", help="do not open the browser")
    args = p.parse_args()
    folders = args.folders or [os.path.join(ROOT, ".private", "logs")]
    if args.online_map:
        print("Online map enabled. Remote scripts can access the viewer and tile requests reveal locations.")
    handler, server = make_handler(Library(folders), args.online_map), None
    for port in range(args.port, args.port + 10):  # Another viewer, or something else, may hold the first.
        try:
            server = http.server.ThreadingHTTPServer(("127.0.0.1", port), handler)
            break
        except OSError:
            continue
    if server is None:
        sys.exit(f"No free port from {args.port} to {args.port + 9}.")
    url = f"http://localhost:{port}/"
    print(f"Log viewer at {url}\n  " + "\n  ".join(os.path.abspath(f) for f in folders) + "\nCtrl+C stops it.")
    if not args.no_open:
        if "microsoft" in os.uname().release.lower() if hasattr(os, "uname") else False:
            subprocess.Popen(["cmd.exe", "/c", "start", url], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        else:
            webbrowser.open(url)
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        pass


if __name__ == "__main__":
    main()
