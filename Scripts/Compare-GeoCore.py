"""Compare 270 matching GeoCore samples from two builds (MATHEMATICS §12)."""
import math
from pathlib import Path
import sys


def load(path):
    rows = [list(map(float, line.split())) for line in Path(path).read_text().splitlines()]
    if len(rows) != 270 or any(len(row) != 6 or not all(map(math.isfinite, row)) for row in rows):
        raise ValueError(f"Bad GeoCore sample file: {path}")
    return rows


def geographic_distance(a, b):
    # GRS80 meridional and prime-vertical radii at the reference latitude.
    lat, lon, h = a[3:]
    f = 1 / 298.257222101
    e2 = f * (2 - f)
    d = 1 - e2 * math.sin(lat)**2
    n = 6378137 / math.sqrt(d)
    m = n * (1 - e2) / d
    return math.hypot((lat - b[3]) * (m + h),
                      math.remainder(lon - b[4], math.tau) * (n + h) * math.cos(lat), h - b[5])


if __name__ == "__main__":
    reference, other = map(load, sys.argv[1:])
    xyz = max(math.dist(a[:3], b[:3]) for a, b in zip(reference, other))
    geo = max(geographic_distance(a, b) for a, b in zip(reference, other))
    print(f"270 samples: max ECEF {xyz:.6g} m, max geographic {geo:.6g} m")
    if max(xyz, geo) > 1e-7:
        raise SystemExit("GEO-D20 tolerance exceeded")
