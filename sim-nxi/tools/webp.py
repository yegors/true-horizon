"""Convert the PNG screenshots in a folder to WebP (quality 90) and remove the PNGs. Needs Pillow.

usage: python tools/webp.py docs/screens
"""
import pathlib
import sys

from PIL import Image

for png in sorted(pathlib.Path(sys.argv[1]).glob("*.png")):
    Image.open(png).convert("RGB").save(png.with_suffix(".webp"), quality=90, method=6)
    png.unlink()
    print(png.with_suffix(".webp").name)
