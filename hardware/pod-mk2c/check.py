"""Fit check for the MK2-C pod: every pair of parts that overlaps by more than 1 mm3.

python check.py <parts_dir>      (from `python mk2c.py <dir>`: <dir>/parts). Needs trimesh and manifold3d.
Expected: the static barbs pressed into their bosses, the eyelet's shank in the wing, and the
tether's ends in the two eyelets it joins.
"""
import itertools
import json
import sys
from pathlib import Path

import manifold3d as m3
import trimesh

EXPECTED = {frozenset(p) for p in (("shell", "static_barbs"), ("eyelet", "wing"), ("eyelet", "tether"), ("lid", "tether"))}
src = Path(sys.argv[1])
meta = json.loads((src / "parts.json").read_text())
parts = {}
for n in meta:
    t = trimesh.load(src / f"{n}.stl")
    t.merge_vertices()
    parts[n] = (m3.Manifold(m3.Mesh(vert_properties=t.vertices.astype("float32"), tri_verts=t.faces.astype("uint32"))), t.bounds)
bad = 0
for a, b in itertools.combinations(parts, 2):
    (ma, ba), (mb, bb) = parts[a], parts[b]
    if (ba[1] < bb[0]).any() or (bb[1] < ba[0]).any():
        continue
    v = (ma ^ mb).volume()
    if v > 1.0:
        tag = "expected" if frozenset((a, b)) in EXPECTED else "CLASH"
        bad += tag == "CLASH"
        print(f"{tag:8s} {a} x {b}: {v:.1f} mm3")
print(f"{len(parts)} parts, {bad} unexpected clashes")
sys.exit(1 if bad else 0)
