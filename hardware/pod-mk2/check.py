"""Check exported solids, required payload, access and simulated interference.
The only intended intersections are the reference wing and the ends of the tether.
"""
import itertools
import json
import sys
from pathlib import Path

import manifold3d as m3
import numpy as np
import trimesh

src = Path(sys.argv[1])
meta = json.loads((src / "parts.json").read_text())
expected = {frozenset(p) for p in (("eyelet","wing"),("eyelet","tether"),("lid","tether"))}
required = {"Olimex_S3","INA228_QT","STWD100","MiniBoost_4654","USB_inhibit","TPS22918",
            "camera_5V_space","Meshnology_3000","RunCam_Thumb_2","LR1200E2","EV_ICM45686",
            "RM3100","MS5525DSO","SDP33","BMP585","SHT41","total","total_small",
            "static_main","static_balance","static_small","static_cap","CN1","toggle","fuse"}
assert required <= meta.keys(), required-meta.keys()
parts = {}
for name in meta:
    mesh = trimesh.load(src / f"{name}.stl")
    mesh.merge_vertices()
    solid = m3.Manifold(m3.Mesh(vert_properties=mesh.vertices.astype("float32"),
                              tri_verts=mesh.faces.astype("uint32")))
    if not mesh.is_volume or solid.status()!=m3.Error.NoError or solid.is_empty():
        raise ValueError(f"Invalid solid {name}")
    parts[name] = solid,mesh.bounds

for name, size in {"Meshnology_3000":(65,36,10),"EV_ICM45686":(50,50,1.6),"CN1":(20,26,6),
                   "RunCam_Thumb_2":(55,27.5,26),"shell":(284,82,58.5)}.items():
    lo,hi = parts[name][1]
    assert np.allclose(hi-lo,size,atol=.04), (name,hi-lo)
assert parts["SHT41"][1][1,0] < parts["static_balance"][1][0,0]

def collision(a,b,offset=0):
    ma,ba = parts[a]
    mb,bb = parts[b]
    shifted = ba+[0,0,offset]
    if (shifted[1] <= bb[0]).any() or (bb[1] <= shifted[0]).any():
        return 0
    return (ma.translate((0,0,offset)) ^ mb).volume()

errors = []
for a,b in itertools.combinations(parts,2):
    v = collision(a,b)
    if v > .05 and frozenset((a,b)) not in expected:
        errors.append(f"{a} x {b}: {v:.3f} mm3")

# Lid, harness and hoses off. Remove both bridges, then the deck. Sample the
# travel of every rigid part through the opening, including the connector.
cell = {"Meshnology_3000","pack_pad","battery_tray"}
imu = {"motion_bridge","EV_ICM45686","EV_ICM45686_body","jumper_A","jumper_B","CN1"}
deck = {n for n in parts if n.startswith(("deck","Olimex","INA228","S3_","shunt_","USB_inhibit",
        "MiniBoost","STWD","TPS22918","BMP","baro_","SDP","MS55","barb_"))}
fixed = {"shell","camera_5V_space","camera_5V_space_body","RunCam_Thumb_2","LR1200E2",
         "SHT41","RM3100","toggle","fuse","probe","probe_hub"}
for group,remain in ((cell,fixed|imu|deck),(imu,fixed|cell|deck),(deck,fixed)):
    for a,b in itertools.product(group,remain):
        for step in range(1,48):
            if collision(a,b,step) > .05:
                errors.append(f"{a} hits {b} lifting {step} mm")
                break
print(f"{len(parts)} valid meshes. Battery, motion bridge and lower deck sampled every mm.")
if errors:
    sys.exit("\n".join(errors))
print("No unexpected intersections above 0.05 cubic millimetres.")
