"""Turn the RGB565 dumps from tests/RenderScreens (and tests/Flights) into PNG files.

    python tools/screens.py <dump folder> [<png folder>]

With numpy each frame is turned at once; without it, pixel by pixel, the frames shared between processes.
Either way the colours are the same: each 5 or 6 bit value widened by repeating its top bits.
"""
import sys
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path

from PIL import Image

try:
    import numpy as np
except ImportError:
    np = None


def convert(job):
    dump, out = job
    raw = Path(dump).read_bytes()
    if np is not None:
        v = np.frombuffer(raw, dtype="<u2")
        r, g, b = v >> 11, (v >> 5) & 63, v & 31
        rgb = np.stack([r << 3 | r >> 2, g << 2 | g >> 4, b << 3 | b >> 2], axis=-1).astype(np.uint8)
        Image.fromarray(rgb.reshape(480, 800, 3), "RGB").save(out)
        return
    rgb = bytearray(800 * 480 * 3)
    for i in range(800 * 480):
        v = raw[2 * i] | raw[2 * i + 1] << 8
        r, g, b = v >> 11, v >> 5 & 63, v & 31
        rgb[3 * i : 3 * i + 3] = bytes((r << 3 | r >> 2, g << 2 | g >> 4, b << 3 | b >> 2))
    Image.frombytes("RGB", (800, 480), bytes(rgb)).save(out)


def main():
    source = Path(sys.argv[1])
    target = Path(sys.argv[2]) if len(sys.argv) > 2 else source
    target.mkdir(parents=True, exist_ok=True)
    jobs = [(str(d), str(target / (d.stem + ".png"))) for d in sorted(source.glob("*.rgb565"))]
    if len(jobs) > 1:
        with ProcessPoolExecutor() as pool:
            list(pool.map(convert, jobs, chunksize=4))
    else:
        for job in jobs:
            convert(job)
    print(f"{len(jobs)} screens in {target}")


if __name__ == "__main__":
    main()
