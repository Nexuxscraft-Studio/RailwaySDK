"""Emit BKG gintbs input for a converted GCG2016v2023 Germany grid."""
import argparse
import random
import struct
from pathlib import Path

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("grid", type=Path)
args = parser.parse_args()
data = args.grid.read_bytes()
west, north, dx, dy, width, height = struct.unpack_from("<4dii", data)
if len(data) != 40 + width * height * 4 or min(width, height) < 2:
    raise ValueError("Invalid grid dimensions")

# BKG manual examples, selected inland, Alpine and coastal points, two nodes.
for point in ("49.027 11.287654987", "51.2000001 13.9", "48.55 9.0124",
              "51.73 11.14", "51.01 9.02", "53.645833333 13.86875",
              "53.645833333 13.88125", "52.52 13.405", "47.421 10.985",
              "54.322 10.131"):
    print(point)

rng = random.Random(503)
for _ in range(10000):
    x = rng.random() * (width - 1)
    y = rng.random() * (height - 1)
    offset = 40 + 4 * (int(y) * width + int(x))
    corners = [struct.unpack_from("<ff", data, offset + row * width * 4) for row in (0, 1)]
    if all(999999 not in pair for pair in corners):
        print(f"{north-y*dy:.9f} {west+x*dx:.9f}")
