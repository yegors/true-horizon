"""Render the KiCad board to PNG for a look. Run with the system Python (needs PyMuPDF).

    python view.py [name] [layers] [--zoom x0,y0,x1,y1]   board millimetres, y up, as in design.py
"""
import os
import shutil
import subprocess
import sys

import fitz

HERE = os.path.dirname(os.path.abspath(__file__))
# kicad-cli: $KICAD_CLI, else the one on PATH, else KiCad 10's default place on Windows.
CLI = (os.environ.get("KICAD_CLI") or shutil.which("kicad-cli")
       or os.path.join(os.environ.get("LOCALAPPDATA", ""), "Programs", "KiCad", "10.0", "bin", "kicad-cli.exe"))
OX, OY, W, H = 100.0, 100.0, 60.0, 38.0


def main():
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    name = args[0] if args else "place"
    layers = args[1] if len(args) > 1 else "F.Cu,F.CrtYd,F.Fab,Edge.Cuts"
    zoom = None
    for i, a in enumerate(sys.argv):
        if a == "--zoom":
            zoom = [float(v) for v in sys.argv[i + 1].split(",")]
    svg = os.path.join(HERE, "build", name + ".svg")
    subprocess.run([CLI, "pcb", "export", "svg", "--layers", layers, "--mode-single", "--page-size-mode", "2",
                    "--exclude-drawing-sheet", "-o", svg, os.path.join(HERE, "sensor-pod.kicad_pcb")], check=True,
                   capture_output=True)
    doc = fitz.open(svg)
    page = doc[0]
    r = page.rect
    scale = r.width / W if not zoom else None
    clip = None
    if zoom:
        k = r.width / (W + 0.1)
        x0, y0, x1, y1 = zoom
        clip = fitz.Rect(x0 * k, (H - y1) * k, x1 * k, (H - y0) * k)
        px = 1800 / (clip.width)
    else:
        px = 2000 / r.width
    pix = page.get_pixmap(matrix=fitz.Matrix(px, px), clip=clip, alpha=False)
    out = os.path.join(HERE, "build", name + ".png")
    pix.save(out)
    print(out, pix.width, pix.height)


if __name__ == "__main__":
    main()
