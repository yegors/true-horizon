"""Fabrication outputs from the routed board. Run with the system Python after make_board.py.

    python export.py

Refills the copper zones, runs KiCad's design-rule check, and writes ../fab: Gerbers and drill files
(also zipped), an assembly BOM and placement file with JLCPCB's column names, the check report, and
pictures of both sides. All coordinates count from the board's lower-left corner.
"""
import csv
import json
import os
import shutil
import subprocess
import sys
import zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path.insert(0, ROOT)
import design  # noqa: E402

# kicad-cli: $KICAD_CLI, else the one on PATH, else KiCad 10's default place on Windows.
CLI = (os.environ.get("KICAD_CLI") or shutil.which("kicad-cli")
       or os.path.join(os.environ.get("LOCALAPPDATA", ""), "Programs", "KiCad", "10.0", "bin", "kicad-cli.exe"))
BOARD = os.path.join(HERE, "sensor-pod.kicad_pcb")
FAB = os.path.join(ROOT, "fab")
LAYERS = "F.Cu,In1.Cu,In2.Cu,B.Cu,F.Paste,B.Paste,F.Silkscreen,B.Silkscreen,F.Mask,B.Mask,Edge.Cuts"


def cli(*args):
    r = subprocess.run([CLI, *args], capture_output=True, text=True)
    if r.returncode != 0:
        raise SystemExit(f"kicad-cli {' '.join(args[:3])} failed:\n{r.stdout}\n{r.stderr}")
    return r.stdout


def main():
    os.makedirs(os.path.join(HERE, "build"), exist_ok=True)
    os.makedirs(FAB, exist_ok=True)
    # the zones are filled here, with the project's rules loaded, and the result is what gets plotted
    drc = os.path.join(HERE, "build", "drc.json")
    cli("pcb", "drc", "--severity-all", "--refill-zones", "--save-board", "--format", "json", "-o", drc, BOARD)
    cli("pcb", "drc", "--severity-all", "--format", "report", "-o", os.path.join(FAB, "drc-report.txt"), BOARD)
    d = json.load(open(drc))
    bad, open_ = len(d["violations"]), len(d["unconnected_items"])

    gdir = os.path.join(FAB, "gerbers")
    shutil.rmtree(gdir, ignore_errors=True)
    os.makedirs(gdir)
    cli("pcb", "export", "gerbers", "-o", gdir + os.sep, "--layers", LAYERS, "--subtract-soldermask", "--no-netlist",
        "--use-drill-file-origin", BOARD)
    cli("pcb", "export", "drill", "-o", gdir + os.sep, "--format", "excellon", "--drill-origin", "plot", "--excellon-separate-th",
        "--excellon-units", "mm", "--excellon-oval-format", "alternate", "--generate-map", "--map-format", "gerberx2", BOARD)
    for f in os.listdir(gdir):
        if f.endswith(".gbrjob"):
            os.remove(os.path.join(gdir, f))
    zpath = os.path.join(FAB, "sensor-pod-rev-b-gerbers.zip")
    with zipfile.ZipFile(zpath, "w", zipfile.ZIP_DEFLATED) as z:
        for f in sorted(os.listdir(gdir)):
            z.write(os.path.join(gdir, f), f)

    # placement file: machine-placed parts only, JLCPCB's column names
    raw = os.path.join(HERE, "build", "pos.csv")
    cli("pcb", "export", "pos", "-o", raw, "--format", "csv", "--units", "mm", "--side", "front", "--exclude-dnp",
        "--use-drill-file-origin", BOARD)
    b = design.build()
    fit = {p.ref: p.fit for p in b.parts}
    rows = []
    with open(raw, newline="", encoding="utf-8") as f:
        for r in csv.DictReader(f):
            if fit.get(r["Ref"]) != "smt":
                continue
            rows.append([r["Ref"], r["Val"], r["Package"], f'{float(r["PosX"]):.3f}mm', f'{float(r["PosY"]):.3f}mm',
                         f'{float(r["Rot"]):g}', "Top"])
    with open(os.path.join(FAB, "sensor-pod-rev-b-cpl.csv"), "w", newline="", encoding="utf-8") as f:
        w = csv.writer(f)
        w.writerow(["Designator", "Val", "Package", "Mid X", "Mid Y", "Rotation", "Layer"])
        w.writerows(rows)

    lines = 0
    with open(os.path.join(FAB, "sensor-pod-rev-b-bom.csv"), "w", newline="", encoding="utf-8") as f:
        w = csv.writer(f)
        w.writerow(["Comment", "Designator", "Footprint", "LCSC Part #"])
        for r in b.bom_rows():
            if r["fit"] == "smt":
                w.writerow([r["mpn"] or r["value"], ",".join(r["refs"]), r["package"], r["lcsc"]])
                lines += 1

    for side in ("top", "bottom"):
        cli("pcb", "render", "-o", os.path.join(FAB, f"render-{side}.png"), "--side", side, "--width", "2400", "--height", "1600",
            "--quality", "high", "--background", "opaque", "--zoom", "0.92", BOARD)
    print(f"design-rule check: {bad} violations, {open_} unconnected")
    print(f"gerbers and drill: {len(os.listdir(gdir))} files, {os.path.getsize(zpath) // 1024} KB zipped")
    print(f"placement: {len(rows)} parts   assembly BOM: {lines} lines")
    if bad or open_:
        raise SystemExit("the board does not pass the design-rule check")


if __name__ == "__main__":
    main()
