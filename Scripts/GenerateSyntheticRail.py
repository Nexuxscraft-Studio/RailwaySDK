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
             nodes=[dict(mesh=0, name="SYNTH_RailA")],
             meshes=[dict(name="SYNTH_RailA", primitives=[dict(indices=3, attributes=dict(POSITION=0, NORMAL=1, TEXCOORD_0=2))])],
             buffers=[dict(byteLength=len(blob), uri="data:application/octet-stream;base64,"+base64.b64encode(blob).decode())],
             bufferViews=views, accessors=accessors)
with (Path(sys.argv[1]) / "SYNTH_RailA.gltf").open("x") as stream:
    json.dump(model, stream)
