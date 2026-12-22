"""Write a plain 3MF with independent, named, pre-oriented objects and no printer settings."""
import math
from pathlib import Path
from xml.etree import ElementTree as ET
from zipfile import ZipFile, ZIP_DEFLATED

import numpy as np
import trimesh as tm
from dock_fit import RECEIVER_PLATE

CONTENT = """<?xml version="1.0" encoding="UTF-8"?>
<Types xmlns="http://schemas.openxmlformats.org/package/2006/content-types">
<Default Extension="rels" ContentType="application/vnd.openxmlformats-package.relationships+xml"/>
<Default Extension="model" ContentType="application/vnd.ms-package.3dmanufacturing-3dmodel+xml"/>
</Types>"""
REL = """<?xml version="1.0" encoding="UTF-8"?>
<Relationships xmlns="http://schemas.openxmlformats.org/package/2006/relationships">
<Relationship Target="/3D/3dmodel.model" Id="model" Type="http://schemas.microsoft.com/3dmanufacturing/2013/01/3dmodel"/>
</Relationships>"""


def write_plate(folder,filename,sites,*,letters_up=False):
    data = ['<?xml version="1.0" encoding="UTF-8"?>',
            '<model unit="millimeter" xml:lang="en-US" xmlns="http://schemas.microsoft.com/3dmanufacturing/core/2015/02">',
            '<resources>']
    items,boxes = [],[]
    for i,(name,x,y,turn) in enumerate(sites,1):
        mesh = tm.load(folder/"print"/(name+".stl"))
        if name == "Cover" and letters_up:
            # The source STL is face down. Turn it over without mirroring the text.
            mesh.apply_transform(tm.transformations.rotation_matrix(math.pi,[1,0,0]))
        if turn:
            mesh.apply_transform(tm.transformations.rotation_matrix(math.pi/2,[0,0,1]))
        mesh.apply_translation([x,y,0]-mesh.bounds[0])
        for b in boxes:
            assert any((mesh.bounds[0,:2] >= b[1,:2]+3.8) | (mesh.bounds[1,:2]+3.8 <= b[0,:2])),name
        boxes.append(mesh.bounds)
        data.append(f'<object id="{i}" type="model" name="{name}"><mesh><vertices>')
        data.extend('<vertex x="%.6f" y="%.6f" z="%.6f"/>'%tuple(v) for v in mesh.vertices)
        data.append('</vertices><triangles>')
        data.extend('<triangle v1="%d" v2="%d" v3="%d"/>'%tuple(f) for f in mesh.faces)
        data.append('</triangles></mesh></object>')
        items.append(f'<item objectid="{i}"/>')
    data += ['</resources><build>',*items,'</build></model>']
    with ZipFile(folder/filename,'w',compression=ZIP_DEFLATED) as z:
        z.writestr('[Content_Types].xml',CONTENT)
        z.writestr('_rels/.rels',REL)
        z.writestr('3D/3dmodel.model','\n'.join(data))
    with ZipFile(folder/filename) as z:
        root = ET.fromstring(z.read('3D/3dmodel.model'))
    assert len(root.find('{*}build'))==len(sites)
    for mesh in root.findall('.//{*}mesh'):
        vertices = [[float(v.get(a)) for a in ('x','y','z')] for v in mesh[0]]
        faces = [[int(v.get(a)) for a in ('v1','v2','v3')] for v in mesh[1]]
        assert tm.Trimesh(vertices,faces).is_volume
    size = np.max([b[1] for b in boxes],axis=0)
    assert np.all(size[:2]<215)
    print(filename,size)


def slide_plate(out):
    # A revised slot can be tried on the existing full-length rail.
    write_plate(out,RECEIVER_PLATE,[("Fit-B-receiver",0,0,False)])
    write_plate(out,"Fit-B-slide.3mf",[("Fit-B-receiver",0,0,False),("Fit-B-rail",6,17,False)])


def grey_plate(out):
    # The lid and probe cap share a second, single-colour plate.
    write_plate(out, "MK1-B-Grey.3mf", [
        ("Tray", 0, 0, False),
        ("Probe-saddle", 47, 104, True),
        ("Air-well", 89, 104, False),
        ("Optical-blank", 140, 104, True),
    ])


def orange_plate(out, *, letters_up=False):
    # Only the optional face-up plate needs supports under the whole lid.
    filename = "MK1-B-Orange-Letters-Up.3mf" if letters_up else "MK1-B-Orange.3mf"
    write_plate(out, filename, [
        ("Cover", 0, 0, False),
        ("Probe-cap", 97, 94, False),
    ], letters_up=letters_up)


def pack(out):
    for file,tray in (("Overnight","Tray"),("Overnight-closed","Tray-closed")):
        write_plate(out,file+".3mf", [(tray,0,0,False),("Cover",0,100,False),
                ("Probe-saddle",0,192,True),("Probe-cap",40,192,False),
                ("Optical-blank",67,192,True),("Air-well",100,190,False)])
    write_plate(out,"USB-cover-TPU.3mf",[("USB-cover",0,0,False)])
    write_plate(out,"Fit-slots.3mf",[("Fit-slot-A",0,0,False),("Fit-slot",0,17,False),("Fit-slot-C",0,34,False)])
    write_plate(out,"Fit.3mf",[("Fit-key",0,0,False),("Fit-slot",0,16,False)])
    grey_plate(out)
    orange_plate(out)
    orange_plate(out, letters_up=True)
    slide_plate(out)


if __name__=="__main__":
    pack(Path(__file__).resolve().parent)
