"""Convert BKG GCG2016 ASCII nodes (documentation §6.2) for RailwayGeoImport."""
import argparse
import hashlib
import struct
from array import array
from itertools import groupby
from math import isfinite
from pathlib import Path
import sys


def spacing(axis):
    if len(axis) < 2:
        raise ValueError("need at least two nodes per axis")
    step = (axis[-1] - axis[0]) / (len(axis) - 1)
    # BKG coordinates are rounded to eight decimal places.
    if step <= 0 or any(abs(x - axis[0] - i * step) > 2e-8 for i, x in enumerate(axis)):
        raise ValueError("irregular or reversed axis")
    return step


def convert(lines):
    nodes = (tuple(map(float, line.split())) for line in lines if line.strip())
    latitudes, columns, samples = [], [], array("f")
    for latitude, row in groupby(nodes, key=lambda node: node[0]):
        latitudes.append(-latitude)
        longitudes = []
        for _, longitude, anomaly in row:
            if not (-90 <= latitude <= 90 and -180 <= longitude <= 180 and isfinite(anomaly)):
                raise ValueError("invalid node")
            longitudes.append(longitude)
            samples.append(anomaly)
            if len(samples) * 4 + 40 > 128 * 1024**2:
                raise ValueError("grid exceeds import limit")
        if columns and columns != longitudes:
            raise ValueError("inconsistent longitude nodes")
        columns = longitudes
    dx, dy = spacing(columns), spacing(latitudes)
    if sys.byteorder != "little":
        samples.byteswap()
    return struct.pack("<4dii", columns[0], -latitudes[0], dx, dy,
                       len(columns), len(latitudes)) + samples.tobytes()


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("destination", type=Path)
    args = parser.parse_args()
    with args.source.open(encoding="ascii") as source:
        data = convert(source)
    with args.destination.open("xb") as destination:
        destination.write(data)
    print(hashlib.sha256(data).hexdigest())
