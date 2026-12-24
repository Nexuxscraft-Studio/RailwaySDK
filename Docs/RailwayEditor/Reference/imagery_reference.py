#!/usr/bin/env python3
"""
REFERENCE PROTOTYPE - NOT PRODUCTION CODE.

Imagery projection math for the RailwayEditor overlay (Build 006.1,
IMAGERY_COORDINATE_TRANSFORMATIONS.md). Standard library only. Reuses the
Transverse Mercator and Route Frame model of RailwayGeo, which was compared
with PROJ in Build 005.1.

The route is synthetic (origin 51.7 N, 11.1 E, heading 33 deg); no measured
data is used.

Run:  python imagery_reference.py        (exit code 0 = all checks PASS)
"""
import math
import os
import struct
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "RailwayGeo", "Reference"))
import geo_reference as geo  # noqa: E402

R = 6378137.0
HALF = math.pi * R
FAILED = 0


def check(name, ok, detail):
    global FAILED
    FAILED += not ok
    print(f"{'PASS' if ok else 'FAIL'} {name}: {detail}")


def merc(lat, lon):
    return R * math.radians(lon), R * math.asinh(math.tan(math.radians(lat)))


def merc_inv(x, y):
    return math.degrees(math.atan(math.sinh(y / R))), math.degrees(x / R)


def tile_uv(x, y, z):
    """XYZ scheme: row 0 = north. TMS row = 2^z - 1 - row. v grows to the south."""
    n = 1 << z
    fx, fy = (x + HALF) / (2 * HALF) * n, (HALF - y) / (2 * HALF) * n
    c, r = min(int(fx), n - 1), min(int(fy), n - 1)
    return c, r, fx - c, fy - r


def tile_uv_inv(c, r, u, v, z):
    n = 1 << z
    return (c + u) / n * 2 * HALF - HALF, HALF - (r + v) / n * 2 * HALF


def f32(v):
    return struct.unpack("<f", struct.pack("<f", v))[0]


def frame(k0=1.0, heading=33.0):
    return geo.RouteFrame(geo.GRS80, 51.7, 11.1, 300.0, math.radians(heading), k0)


def main():
    f = frame()
    pts = [(x, y) for x in (-20000, -3000, 0, 517.25, 18000) for y in (-3000, 0, 12.5, 3000)]

    # Published definition: EPSG:3857 worked example (IOGP 373-7-2, method 1024):
    # lat 24 22 54.433 N, lon 100 20 00 W -> E -11169055.58, N 2800000.00
    x, y = merc(24 + 22 / 60 + 54.433 / 3600, -(100 + 20 / 60))
    check("IMG-01 Web Mercator vs EPSG 1024 example", math.hypot(x + 11169055.58, y - 2800000.00) < 0.02,
          f"error {math.hypot(x + 11169055.58, y - 2800000.00):.4f} m (example printed to 1 cm, input to 0.001 arcsec)")

    # Direction without the route frame: 1 km along X / Y against the azimuth on the ellipsoid.
    a_, e2 = 6378137.0, 0.00669438002290
    w = 1 - e2 * math.sin(math.radians(51.7)) ** 2
    M, Nn = a_ * (1 - e2) / w ** 1.5, a_ / math.sqrt(w)
    worst = 0
    for p, az in (((1000, 0), 33.0), ((0, 1000), 123.0)):
        lat, lon = f.to_geo(*p, 0)[:2]
        north, east = math.radians(lat - 51.7) * M, math.radians(lon - 11.1) * Nn * math.cos(math.radians(51.7))
        worst = max(worst, math.hypot(north - 1000 * math.cos(math.radians(az)), east - 1000 * math.sin(math.radians(az))))
    check("IMG-11 direction and side of the route axes", worst < 0.2, f"max {worst:.3f} m at 1 km (local radii, first order)")

    # 2 full chain World cm -> route -> geographic -> mercator -> tile/uv and back
    worst = 0
    for yaw, t in ((0, (0, 0, 0)), (math.radians(33.7), (2.3e6, -1.7e6, 12000.0)), (math.radians(-120), (-9e7, 4e7, 0.0))):
        for px, py in pts:
            w = geo.route_to_unreal_cm(px, py, 5.0, yaw, t)
            rx, ry, rz = geo.unreal_cm_to_route(*w, yaw, t)
            lat, lon, _ = f.to_geo(rx, ry, rz)
            c, r, u, v = tile_uv(*merc(lat, lon), 19)
            lat, lon = merc_inv(*tile_uv_inv(c, r, u, v, 19))
            bx, by, _ = f.from_geo(lat, lon, 0)
            worst = max(worst, math.hypot(bx - px, by - py))
    check("IMG-02 round trip world-route-geo-tile-uv, 3 anchors", worst < 1e-6, f"max {worst:.2e} m")

    # 3 a moved or rotated anchor must not change the geographic result
    worst = 0
    for px, py in pts:
        res = []
        for yaw, t in ((0, (0, 0, 0)), (1.1, (5e6, -3e6, 100.0))):
            rx, ry, rz = geo.unreal_cm_to_route(*geo.route_to_unreal_cm(px, py, 0, yaw, t), yaw, t)
            res.append(merc(*f.to_geo(rx, ry, rz)[:2]))
        worst = max(worst, math.dist(*res))
    check("IMG-03 anchor independence", worst < 1e-6, f"max {worst:.2e} m (Mercator)")

    # 4 tile borders: same point from both neighbours
    worst = 0
    for z in (15, 17, 19):
        c, r, _, _ = tile_uv(*merc(51.7, 11.1), z)
        for q in (0, .25, 1):
            worst = max(worst, math.dist(tile_uv_inv(c, r, 1, q, z), tile_uv_inv(c + 1, r, 0, q, z)),
                        math.dist(tile_uv_inv(c, r, q, 1, z), tile_uv_inv(c, r + 1, q, 0, z)))
    check("IMG-04 shared tile borders", worst < 1e-7, f"max gap {worst:.2e} m")

    # 5 ground resolution per level at the origin
    k = 1 / math.cos(math.radians(51.7))
    print("INFO  IMG-05 ground resolution at 51.7 N, 256 px tiles: " +
          ", ".join(f"z{z} {2 * HALF / (256 << z) / k:.3f} m" for z in (14, 16, 17, 18, 19, 20)))

    # 6 naive placement: one affine/linear mapping instead of per-point reprojection
    o = merc(51.7, 11.1)
    e = 1.0
    ax = merc(*f.to_geo(e, 0, 0)[:2])
    ay = merc(*f.to_geo(0, e, 0)[:2])
    J = ((ax[0] - o[0]) / e, (ay[0] - o[0]) / e, (ax[1] - o[1]) / e, (ay[1] - o[1]) / e)
    det = J[0] * J[3] - J[1] * J[2]
    out = []
    for d in (100, 500, 1000, 3000, 10000):
        m = 0
        for a in range(0, 360, 15):
            px, py = d * math.cos(math.radians(a)), d * math.sin(math.radians(a))
            t = merc(*f.to_geo(px, py, 0)[:2])
            dx, dy = t[0] - (o[0] + J[0] * px + J[1] * py), t[1] - (o[1] + J[2] * px + J[3] * py)
            m = max(m, math.hypot((J[3] * dx - J[1] * dy) / det, (-J[2] * dx + J[0] * dy) / det))
        out.append((d, m))
    print("INFO  IMG-06 error of ONE affine map around the origin: " + ", ".join(f"{d} m -> {m:.3f} m" for d, m in out))
    check("IMG-06 one affine map is not sufficient for a 3 km corridor", dict(out)[3000] > 0.2, f"{dict(out)[3000]:.3f} m at 3 km")

    # 7 grid reprojection: exact at grid nodes, bilinear inside
    def grid_error(cx, cy, cell):
        n = [merc(*f.to_geo(cx + i * cell, cy + j * cell, 0)[:2]) for j in (0, 1) for i in (0, 1)]
        m = 0
        for i in range(9):
            for j in range(9):
                a, b = i / 8, j / 8
                t = merc(*f.to_geo(cx + a * cell, cy + b * cell, 0)[:2])
                p = [n[0][q] * (1 - a) * (1 - b) + n[1][q] * a * (1 - b) + n[2][q] * (1 - a) * b + n[3][q] * a * b for q in (0, 1)]
                m = max(m, math.dist(p, t) / k)
        return m
    res = {c: max(grid_error(px, py, c) for px, py in ((0, 0), (20000, 3000), (-20000, -3000))) for c in (16, 32, 64, 128, 256, 512, 1024)}
    print("INFO  IMG-07 bilinear grid error by cell: " + ", ".join(f"{c} m -> {m * 1000:.3f} mm" for c, m in res.items()))
    check("IMG-07 64 m reprojection grid", res[64] < 0.001, f"max {res[64] * 1000:.3f} mm")

    # 8 float32: absolute mercator in float vs camera-relative route metres
    a = max(abs(f32(v) - v) for px, py in pts for v in merc(*f.to_geo(px, py, 0)[:2])) / k
    check("IMG-08a absolute Mercator in float32 is not usable", a > 0.05, f"max {a:.3f} m")
    b = max(abs(f32(v) - v) for v in (4095.123456, 2047.987654, 8191.333333))
    check("IMG-08b route metres relative to a clipmap origin in float32", b < 0.0005, f"max {b * 1000:.4f} mm")

    # 9 scale factor K0 and convergence must come from the route frame, not be ignored
    g = frame(geo.ground_scale_k0(geo.GRS80, 51.7, 345.0))
    la1, la2 = f.to_geo(3000, 0, 0)[:2], g.to_geo(3000, 0, 0)[:2]
    d = math.dist(merc(*la1), merc(*la2)) / k
    print(f"INFO  IMG-09 ignoring GroundAtOrigin K0 (h 345 m): {d:.3f} m at 3 km from the origin")
    tm = f.tm
    conv = tm.convergence_scale(*f.to_geo(20000, 0, 0)[:2])
    print(f"INFO  IMG-10 convergence 20 km from the origin along the route: {conv[0]:.4f} deg, point scale {conv[1]:.8f}")

    # 11 TMS row flip and tile limits
    z = 17
    c, r, u, v = tile_uv(*merc(51.7, 11.1), z)
    tms = (1 << z) - 1 - r
    y0 = -HALF + tms * 2 * HALF / (1 << z)
    check("IMG-11 TMS row matches XYZ row", abs(y0 - tile_uv_inv(c, r, 0, 1, z)[1]) < 1e-6, f"xyz row {r}, tms row {tms}")
    lat = merc_inv(0, HALF)[0]
    check("IMG-12 latitude limit", abs(lat - 85.0511287798) < 1e-9, f"{lat:.10f} deg")

    # 13 datum: ETRS89 used as WGS84/ITRF for imagery (order of magnitude, plate motion about 2.5 cm/a since 1989)
    print("INFO  IMG-13 treating ETRS89 as WGS84 for display: about 0.9 m in 2026 (2.5 cm/a x 37 a, estimate, not a measurement)")

    # 14 clipmap budget: rings of 2048 px, RGBA8 with mips and BC1 without mips
    for n in (5, 6):
        ext = [0.25 * 2048 * 2 ** i for i in range(n)]
        print(f"INFO  IMG-14 {n} rings 2048 px from 0.25 m/px: extent {ext[-1] / 1000:.1f} km, "
              f"RGBA8 {n * 2048 ** 2 * 4 / 2 ** 20:.0f} MiB, BC1 {n * 2048 ** 2 / 2 / 2 ** 20:.0f} MiB")
    print(f"\n{'ALL PASS' if not FAILED else str(FAILED) + ' FAILED'}")
    return 1 if FAILED else 0


if __name__ == "__main__":
    sys.exit(main())
