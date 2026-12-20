"""Write an open, synthetic two-metre rail segment in glTF 2.0 for the isolated import test."""
import base64
import csv
import json
import math
from pathlib import Path
import struct
import sys

source = Path(__file__).resolve().parents[1] / "Docs/RailwayRendering/Reference/SYNTH_RailA.csv"
with source.open() as stream:
    next(stream)
    ring = [(float(r["u_m"]), float(r["v_m"])) for r in csv.DictReader(stream) if r["lod"] == "0"]

positions, normals, uv, indices = [], [], [], []
for (u, v), (w, z) in zip(ring, ring[1:] + ring[:1]):
    n = len(positions)
    length = math.hypot(w-u, z-v)
    # glTF is right-handed and Y-up. Longitudinal axis is +X.
    for x, y, h, t in [(0,u,v,0), (0,w,z,1), (2,w,z,1), (2,u,v,0)]:
        positions.append((x, h, -y))
        normals.append((0, (u-w)/length, (v-z)/length))
        uv.append((x, t))
    indices.extend([(n,), (n+1,), (n+2,), (n,), (n+2,), (n+3,)])

def write_mesh(name, groups=None):
    blob = bytearray()
    views, accessors = [], []
    for i, rows in enumerate([positions, normals, uv, indices]):
        data = b"".join(struct.pack("<" + ("I" if i == 3 else "f")*len(row), *row) for row in rows)
        views.append(dict(buffer=0, byteOffset=len(blob), byteLength=len(data)))
        blob.extend(data)
        accessors.append(dict(bufferView=i, count=len(rows), componentType=5125 if i == 3 else 5126,
                              type=["VEC3","VEC3","VEC2","SCALAR"][i]))
    accessors[0].update(min=list(map(min, zip(*positions))), max=list(map(max, zip(*positions))))
    model = dict(asset=dict(version="2.0"), scene=0, scenes=[dict(nodes=[0])],
                 nodes=[dict(mesh=0, name=name)],
                 meshes=[dict(name=name, primitives=[dict(indices=3, attributes=dict(POSITION=0, NORMAL=1, TEXCOORD_0=2))])],
                 buffers=[dict(byteLength=len(blob), uri="data:application/octet-stream;base64,"+base64.b64encode(blob).decode())],
                 bufferViews=views, accessors=accessors)
    if groups:
        template = accessors.pop()
        primitives = []
        model["materials"] = []
        start = 0
        for slot, (end, material) in enumerate(groups):
            model["materials"].append(material)
            primitives.append(dict(indices=len(accessors), material=slot,
                                   attributes=dict(POSITION=0, NORMAL=1, TEXCOORD_0=2)))
            accessors.append(dict(template, byteOffset=start*4, count=end-start))
            start = end
        model["meshes"][0]["primitives"] = primitives
    with (Path(sys.argv[1]) / f"{name}.gltf").open("x") as stream:
        json.dump(model, stream)

write_mesh("SYNTH_RailA")


def box(name, width, length, bottom, top):
    positions.clear()
    normals.clear()
    uv.clear()
    indices.clear()
    bounds = [(-width/2, width/2), (bottom, top), (-length/2, length/2)]
    for axis in range(3):
        for side in range(2):
            start = len(positions)
            for u, v in [(0,0), (1,0), (1,1), (0,1)]:
                bits = [side, u, v] if side else [side, v, u]
                positions.append(tuple(bounds[i][bits[(i-axis)%3]] for i in range(3)))
                normals.append(tuple((2*side-1) if i == axis else 0 for i in range(3)))
                uv.append((u,v))
            indices.extend((start+i,) for i in (0,1,2,0,2,3))
    write_mesh(name)


if "--instances" in sys.argv:
    box("SYNTH_Sleeper", .22, 2., -.15, 0.)
    from SyntheticFastening import fastening
    write_mesh("SYNTH_Clip", fastening(positions, normals, uv, indices))
