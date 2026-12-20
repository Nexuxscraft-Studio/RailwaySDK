#!/usr/bin/env python3
"""
REFERENCE PROTOTYPE - NOT PRODUCTION CODE.

Independent mathematical reference for RailwayGeo Build 005.1 (architecture
verification only). Standard library only. Parameters are synthetic test
values unless a check names a published source.

Covers (see Docs/RailwayGeo/MATHEMATICS.md):
  geodetic <-> ECEF, ECEF <-> ENU, Transverse Mercator (Krueger n-series,
  Karney 2011, 6th order) forward/inverse, meridian convergence and point
  scale, UTM zones, the proposed Route Frame (local TM + heading + height),
  Unreal centimetres, raster sample positions (PixelIsArea/PixelIsPoint),
  bilinear interpolation with NoData, deterministic tiling with shared
  borders, UE Landscape 16-bit height quantization, a synthetic quasigeoid
  grid, Web Mercator distortion and float32 precision.

Evidence classes (each check prints its class; the summary counts them):
  * [independent]   compared with a published value, an alternative algorithm
                    or an external oracle (PROJ).
  * [self-consistency] round trips or identities of this code with itself;
                    they catch regressions but prove nothing about correctness.
  * [contract illustration] demonstrates a required behaviour (refuse, clamp
                    detection); it is a specification aid, not a measurement.

Independent sources:
  * Published values: IOGP Guidance Note 7-2 (EPSG) worked examples for
    geocentric (method 9602), topocentric (9837) and Transverse Mercator
    (9807, OSGB 1936 example).
  * Alternative algorithms: Snyder/Redfearn TM series, finite-difference
    convergence and scale, decimal Newton inverse for ECEF->geodetic.
  * PROJ 9.1.1 (OSGeo) as an external oracle via Scripts/GeoProjProbe.cpp:
        python geo_reference.py --emit-points pts.txt
        GeoProjProbe.exe pts.txt <proj-data-dir> > proj.txt
        python geo_reference.py --proj-oracle proj.txt

Run:  python geo_reference.py            (exit code 0 = all checks PASS)
"""
from __future__ import annotations

import argparse
import hashlib
import math
import os
import struct
import sys
from decimal import Decimal as D, getcontext

# --------------------------------------------------------------------------
# Check bookkeeping
# --------------------------------------------------------------------------
RESULTS: list[tuple[str, bool, str, str]] = []
KINDS = ("independent", "self-consistency", "contract illustration")
HASH = hashlib.sha256()


def check(test_id: str, ok: bool, detail: str, kind: str = "independent") -> None:
    assert kind in KINDS
    RESULTS.append((test_id, bool(ok), detail, kind))
    print(f"{'PASS' if ok else 'FAIL'} {test_id} [{kind}]: {detail}")


def feed(*values: float) -> None:
    for v in values:
        HASH.update(struct.pack("<d", float(v)))


# --------------------------------------------------------------------------
# Ellipsoids (defining parameters a, 1/f)
# --------------------------------------------------------------------------
class Ellipsoid:
    def __init__(self, name: str, a: float, inv_f: float):
        self.name = name
        self.a = a
        self.f = 1.0 / inv_f
        self.b = a * (1.0 - self.f)
        self.e2 = self.f * (2.0 - self.f)
        self.ep2 = self.e2 / (1.0 - self.e2)
        self.n = self.f / (2.0 - self.f)


GRS80 = Ellipsoid("GRS80", 6378137.0, 298.257222101)
WGS84 = Ellipsoid("WGS84", 6378137.0, 298.257223563)
AIRY = Ellipsoid("Airy1830", 6377563.396, 299.3249646)


def dms(d: float, m: float, s: float) -> float:
    return math.copysign(abs(d) + m / 60.0 + s / 3600.0, d if d != 0 else 1.0)


# --------------------------------------------------------------------------
# Geodetic <-> ECEF
# --------------------------------------------------------------------------
def geodetic_to_ecef(ell: Ellipsoid, lat: float, lon: float, h: float):
    p, l = math.radians(lat), math.radians(lon)
    sp, cp = math.sin(p), math.cos(p)
    nu = ell.a / math.sqrt(1.0 - ell.e2 * sp * sp)
    return ((nu + h) * cp * math.cos(l), (nu + h) * cp * math.sin(l), (nu * (1.0 - ell.e2) + h) * sp)


def ecef_to_geodetic(ell: Ellipsoid, x: float, y: float, z: float):
    """Vermeille (2004) closed form, valid outside the evolute near the centre."""
    a2, e2 = ell.a * ell.a, ell.e2
    e4 = e2 * e2
    p = (x * x + y * y) / a2
    q = (1.0 - e2) / a2 * z * z
    r = (p + q - e4) / 6.0
    s = e4 * p * q / (4.0 * r ** 3)
    t = (1.0 + s + math.sqrt(s * (2.0 + s))) ** (1.0 / 3.0)
    u = r * (1.0 + t + 1.0 / t)
    v = math.sqrt(u * u + e4 * q)
    w = e2 * (u + v - q) / (2.0 * v)
    k = math.sqrt(u + v + w * w) - w
    dd = k * math.hypot(x, y) / (k + e2)
    lat = 2.0 * math.atan2(z, dd + math.hypot(dd, z))
    h = (k + e2 - 1.0) / k * math.hypot(dd, z)
    lon = math.atan2(y, x)
    return math.degrees(lat), math.degrees(lon), h


def ecef_to_geodetic_decimal(ell: Ellipsoid, x: float, y: float, z: float):
    """Independent algorithm: fixed-point/Newton iteration on latitude (double precision trig, decimal sums)."""
    getcontext().prec = 40
    X, Y, Z = D(repr(x)), D(repr(y)), D(repr(z))
    a, e2 = D(repr(ell.a)), D(repr(ell.e2))
    pp = (X * X + Y * Y).sqrt()
    # iterate phi = atan(Z / (p (1 - e2 nu/(nu+h)))) using float trig seeded in decimal
    lat = math.atan2(z, float(pp) * (1 - ell.e2))
    for _ in range(12):
        s = D(repr(math.sin(lat)))
        nu = a / (1 - e2 * s * s).sqrt()
        c = D(repr(math.cos(lat)))
        h = pp / c - nu if abs(lat) < 1.2 else Z / s - nu * (1 - e2)
        lat_new = math.atan2(float(Z), float(pp * (1 - e2 * nu / (nu + h))))
        if abs(lat_new - lat) < 1e-16:
            lat = lat_new
            break
        lat = lat_new
    s = D(repr(math.sin(lat)))
    nu = a / (1 - e2 * s * s).sqrt()
    h = pp / D(repr(math.cos(lat))) - nu
    return math.degrees(lat), math.degrees(math.atan2(y, x)), float(h)


# --------------------------------------------------------------------------
# ECEF <-> ENU (right-handed East-North-Up)
# --------------------------------------------------------------------------
def enu_matrix(lat0: float, lon0: float):
    p, l = math.radians(lat0), math.radians(lon0)
    sp, cp, sl, cl = math.sin(p), math.cos(p), math.sin(l), math.cos(l)
    return ((-sl, cl, 0.0), (-sp * cl, -sp * sl, cp), (cp * cl, cp * sl, sp))


def ecef_to_enu(ell, lat0, lon0, h0, x, y, z):
    x0, y0, z0 = geodetic_to_ecef(ell, lat0, lon0, h0)
    d = (x - x0, y - y0, z - z0)
    m = enu_matrix(lat0, lon0)
    return tuple(sum(m[i][j] * d[j] for j in range(3)) for i in range(3))


def enu_to_ecef(ell, lat0, lon0, h0, e, n, u):
    x0, y0, z0 = geodetic_to_ecef(ell, lat0, lon0, h0)
    m = enu_matrix(lat0, lon0)
    v = (e, n, u)
    return tuple((x0, y0, z0)[j] + sum(m[i][j] * v[i] for i in range(3)) for j in range(3))


# --------------------------------------------------------------------------
# Transverse Mercator: Krueger n-series (Karney 2011, eq. 35/36), order 6
# --------------------------------------------------------------------------
class TransverseMercator:
    def __init__(self, ell: Ellipsoid, lat0: float, lon0: float, k0: float, fe: float, fn: float):
        self.ell, self.lon0, self.k0, self.fe, self.fn = ell, lon0, k0, fe, fn
        n = ell.n
        n2, n3, n4, n5, n6 = n * n, n ** 3, n ** 4, n ** 5, n ** 6
        self.A = ell.a / (1 + n) * (1 + n2 / 4 + n4 / 64 + n6 / 256)
        self.alpha = (
            n / 2 - 2 * n2 / 3 + 5 * n3 / 16 + 41 * n4 / 180 - 127 * n5 / 288 + 7891 * n6 / 37800,
            13 * n2 / 48 - 3 * n3 / 5 + 557 * n4 / 1440 + 281 * n5 / 630 - 1983433 * n6 / 1935360,
            61 * n3 / 240 - 103 * n4 / 140 + 15061 * n5 / 26880 + 167603 * n6 / 181440,
            49561 * n4 / 161280 - 179 * n5 / 168 + 6601661 * n6 / 7257600,
            34729 * n5 / 80640 - 3418889 * n6 / 1995840,
            212378941 * n6 / 319334400,
        )
        self.beta = (
            n / 2 - 2 * n2 / 3 + 37 * n3 / 96 - n4 / 360 - 81 * n5 / 512 + 96199 * n6 / 604800,
            n2 / 48 + n3 / 15 - 437 * n4 / 1440 + 46 * n5 / 105 - 1118711 * n6 / 3870720,
            17 * n3 / 480 - 37 * n4 / 840 - 209 * n5 / 4480 + 5569 * n6 / 90720,
            4397 * n4 / 161280 - 11 * n5 / 504 - 830251 * n6 / 7257600,
            4583 * n5 / 161280 - 108847 * n6 / 3991680,
            20648693 * n6 / 638668800,
        )
        self.m0 = self._forward_raw(lat0, lon0)[1] if lat0 != 0.0 else 0.0

    def _conformal(self, phi: float) -> float:
        e = math.sqrt(self.ell.e2)
        tau = math.tan(phi)
        sigma = math.sinh(e * math.atanh(e * tau / math.sqrt(1 + tau * tau)))
        taup = tau * math.sqrt(1 + sigma * sigma) - sigma * math.sqrt(1 + tau * tau)
        return taup

    def _forward_raw(self, lat: float, lon: float):
        phi = math.radians(lat)
        lam = math.radians(lon - self.lon0)
        taup = self._conformal(phi)
        xip = math.atan2(taup, math.cos(lam))
        etap = math.asinh(math.sin(lam) / math.hypot(taup, math.cos(lam)))
        xi, eta = xip, etap
        for j, a in enumerate(self.alpha, start=1):
            xi += a * math.sin(2 * j * xip) * math.cosh(2 * j * etap)
            eta += a * math.cos(2 * j * xip) * math.sinh(2 * j * etap)
        return self.A * eta, self.A * xi

    def forward(self, lat: float, lon: float):
        e, n = self._forward_raw(lat, lon)
        return self.fe + self.k0 * e, self.fn + self.k0 * (n - self.m0)

    def inverse(self, easting: float, northing: float):
        eta = (easting - self.fe) / (self.k0 * self.A)
        xi = ((northing - self.fn) / self.k0 + self.m0) / self.A
        xip, etap = xi, eta
        for j, b in enumerate(self.beta, start=1):
            xip -= b * math.sin(2 * j * xi) * math.cosh(2 * j * eta)
            etap -= b * math.cos(2 * j * xi) * math.sinh(2 * j * eta)
        taup = math.sin(xip) / math.hypot(math.sinh(etap), math.cos(xip))
        lam = math.atan2(math.sinh(etap), math.cos(xip))
        e = math.sqrt(self.ell.e2)
        tau = taup
        for _ in range(8):  # Newton for tau(taup), Karney 2011 eq. 19-21
            sigma = math.sinh(e * math.atanh(e * tau / math.sqrt(1 + tau * tau)))
            tp = tau * math.sqrt(1 + sigma * sigma) - sigma * math.sqrt(1 + tau * tau)
            dtau = (taup - tp) / (math.sqrt(1 + tp * tp)) * (1 + (1 - self.ell.e2) * tau * tau) / (
                (1 - self.ell.e2) * math.sqrt(1 + tau * tau))
            tau += dtau
            if abs(dtau) < 1e-15:
                break
        return math.degrees(math.atan(tau)), self.lon0 + math.degrees(lam)

    def convergence_scale(self, lat: float, lon: float):
        """Meridian convergence gamma (deg, grid north -> true north, positive east of CM) and point scale k."""
        phi = math.radians(lat)
        lam = math.radians(lon - self.lon0)
        taup = self._conformal(phi)
        xip = math.atan2(taup, math.cos(lam))
        etap = math.asinh(math.sin(lam) / math.hypot(taup, math.cos(lam)))
        p, q = 1.0, 0.0
        for j, a in enumerate(self.alpha, start=1):
            p += 2 * j * a * math.cos(2 * j * xip) * math.cosh(2 * j * etap)
            q += 2 * j * a * math.sin(2 * j * xip) * math.sinh(2 * j * etap)
        gamma_p = math.atan(math.tan(lam) * taup / math.sqrt(1 + taup * taup))
        gamma = gamma_p + math.atan2(q, p)
        tau = math.tan(phi)
        k = (self.k0 * math.sqrt(1 - self.ell.e2 * math.sin(phi) ** 2) * math.sqrt(1 + tau * tau)
             / math.hypot(taup, math.cos(lam)) * self.A / self.ell.a * math.hypot(p, q))
        return math.degrees(gamma), k


def snyder_tm_forward(ell: Ellipsoid, lat0, lon0, k0, fe, fn, lat, lon):
    """Independent series (Snyder 1987, eq. 8-9/8-10, Redfearn form). Valid within a few degrees of CM."""
    def merid(phi):
        e2 = ell.e2
        e4, e6 = e2 * e2, e2 ** 3
        return ell.a * ((1 - e2 / 4 - 3 * e4 / 64 - 5 * e6 / 256) * phi - (3 * e2 / 8 + 3 * e4 / 32 + 45 * e6 / 1024) * math.sin(2 * phi)
                        + (15 * e4 / 256 + 45 * e6 / 1024) * math.sin(4 * phi) - (35 * e6 / 3072) * math.sin(6 * phi))
    phi = math.radians(lat)
    nu = ell.a / math.sqrt(1 - ell.e2 * math.sin(phi) ** 2)
    T = math.tan(phi) ** 2
    C = ell.ep2 * math.cos(phi) ** 2
    A = math.radians(lon - lon0) * math.cos(phi)
    M, M0 = merid(phi), merid(math.radians(lat0))
    x = k0 * nu * (A + (1 - T + C) * A ** 3 / 6 + (5 - 18 * T + T * T + 72 * C - 58 * ell.ep2) * A ** 5 / 120)
    y = k0 * (M - M0 + nu * math.tan(phi) * (A * A / 2 + (5 - T + 9 * C + 4 * C * C) * A ** 4 / 24
                                             + (61 - 58 * T + T * T + 600 * C - 330 * ell.ep2) * A ** 6 / 720))
    return fe + x, fn + y


def utm_zone(lat: float, lon: float) -> int:
    """Standard 6-degree zones; Norway/Svalbard exceptions are applied by the CRS registry, not here."""
    z = int(math.floor((lon + 180.0) / 6.0)) + 1
    return min(max(z, 1), 60)


def utm(ell: Ellipsoid, zone: int, north: bool = True) -> TransverseMercator:
    return TransverseMercator(ell, 0.0, -183.0 + 6.0 * zone, 0.9996, 500000.0, 0.0 if north else 10000000.0)


# --------------------------------------------------------------------------
# Proposed Route Frame: local TM centred at the geographic origin + heading
# --------------------------------------------------------------------------
def gaussian_radius(ell: Ellipsoid, lat: float) -> float:
    """R_G = sqrt(M N) at latitude lat (Gaussian mean radius of curvature)."""
    s2 = math.sin(math.radians(lat)) ** 2
    w = 1.0 - ell.e2 * s2
    return ell.a * math.sqrt(1.0 - ell.e2) / w


def ground_scale_k0(ell: Ellipsoid, lat0: float, h0_ellipsoidal: float) -> float:
    """GroundAtOrigin: k0 = 1 + h0/R_G. Computed once by the editor and stored (locked), never recomputed on load."""
    return 1.0 + h0_ellipsoidal / gaussian_radius(ell, lat0)


class RouteFrame:
    """X forward (heading psi clockwise from true north at the origin), Y right, Z up, metres.
    Horizontal: TM with lat_0/lon_0 = origin and stored scale factor k0 (1 = Ellipsoid, ground_scale_k0 = GroundAtOrigin).
    Vertical: Z = H - H0 in the origin's vertical CRS."""

    def __init__(self, ell, lat0, lon0, h0_phys, heading_rad, k0=1.0):
        self.tm = TransverseMercator(ell, lat0, lon0, k0, 0.0, 0.0)
        self.h0, self.psi = h0_phys, heading_rad
        self.c, self.s = math.cos(heading_rad), math.sin(heading_rad)

    def from_geo(self, lat, lon, h_phys):
        e, n = self.tm.forward(lat, lon)
        return n * self.c + e * self.s, e * self.c - n * self.s, h_phys - self.h0

    def to_geo(self, x, y, z):
        e = x * self.s + y * self.c
        n = x * self.c - y * self.s
        lat, lon = self.tm.inverse(e, n)
        return lat, lon, z + self.h0


def route_to_unreal_cm(x, y, z, yaw_rad=0.0, t_cm=(0.0, 0.0, 0.0)):
    """Route metres -> UE world cm through the single rigid RouteToWorld (GEO-D21): x100, yaw about Z, translation.
    No axis flip. Yaw follows UE: +90 deg turns +X into +Y."""
    c, s_ = math.cos(yaw_rad), math.sin(yaw_rad)
    X, Y = x * 100.0, y * 100.0
    return (X * c - Y * s_ + t_cm[0], X * s_ + Y * c + t_cm[1], z * 100.0 + t_cm[2])


def unreal_cm_to_route(ux, uy, uz, yaw_rad=0.0, t_cm=(0.0, 0.0, 0.0)):
    c, s_ = math.cos(yaw_rad), math.sin(yaw_rad)
    X, Y = ux - t_cm[0], uy - t_cm[1]
    return ((X * c + Y * s_) / 100.0, (-X * s_ + Y * c) / 100.0, (uz - t_cm[2]) / 100.0)


# --------------------------------------------------------------------------
# Raster model
# --------------------------------------------------------------------------
class Raster:
    """Sample (i, j) lies at E = ox + (i + o) dx, N = oy - (j + o) dy (row 0 = north).
    o = 0.5 for PixelIsArea (origin = outer corner), 0.0 for PixelIsPoint (origin = first sample)."""

    def __init__(self, ox, oy, dx, dy, w, h, data, nodata=None, pixel_is_area=True):
        self.ox, self.oy, self.dx, self.dy, self.w, self.h = ox, oy, dx, dy, w, h
        self.data, self.nodata = data, nodata
        self.o = 0.5 if pixel_is_area else 0.0

    def sample_pos(self, i, j):
        return self.ox + (i + self.o) * self.dx, self.oy - (j + self.o) * self.dy

    def value(self, i, j):
        v = self.data[j * self.w + i]
        return None if (self.nodata is not None and v == self.nodata) or v != v else v

    def bilinear(self, e, n):
        fi = (e - self.ox) / self.dx - self.o
        fj = (self.oy - n) / self.dy - self.o
        i0, j0 = math.floor(fi), math.floor(fj)
        if fi == self.w - 1:
            i0 = self.w - 2
        if fj == self.h - 1:
            j0 = self.h - 2
        if i0 < 0 or j0 < 0 or i0 + 1 >= self.w or j0 + 1 >= self.h:
            return None  # outside: never extrapolate
        tx, ty = fi - i0, fj - j0
        q = [self.value(i0, j0), self.value(i0 + 1, j0), self.value(i0, j0 + 1), self.value(i0 + 1, j0 + 1)]
        if any(v is None for v in q):
            return None  # NoData is propagated, never silently filled
        return (q[0] * (1 - tx) + q[1] * tx) * (1 - ty) + (q[2] * (1 - tx) + q[3] * tx) * ty


class Mosaic:
    """Samples across neighbouring source tiles that share one grid (same cell size and alignment)."""

    def __init__(self, tiles):
        self.tiles = tiles
        t0 = tiles[0]
        self.ox, self.oy, self.dx, self.dy, self.o = t0.ox, t0.oy, t0.dx, t0.dy, t0.o

    def _sample(self, gi, gj):
        e, n = self.ox + (gi + self.o) * self.dx, self.oy - (gj + self.o) * self.dy
        for t in self.tiles:
            i = round((e - t.ox) / t.dx - t.o)
            j = round((t.oy - n) / t.dy - t.o)
            if 0 <= i < t.w and 0 <= j < t.h:
                return t.value(i, j)
        return None

    def bilinear(self, e, n):
        fi = (e - self.ox) / self.dx - self.o
        fj = (self.oy - n) / self.dy - self.o
        i0, j0 = math.floor(fi), math.floor(fj)
        tx, ty = fi - i0, fj - j0
        q = [self._sample(i0, j0), self._sample(i0 + 1, j0), self._sample(i0, j0 + 1), self._sample(i0 + 1, j0 + 1)]
        if any(v is None for v in q):
            return None
        return (q[0] * (1 - tx) + q[1] * tx) * (1 - ty) + (q[2] * (1 - tx) + q[3] * tx) * ty


def ascii_grid_origin(header: dict):
    """ESRI ASCII grid: lower-left corner or centre reference -> (O_E, O_N, o) of the north-up raster model."""
    nrows, cell = header["nrows"], header["cellsize"]
    if "xllcorner" in header:
        return header["xllcorner"], header["yllcorner"] + nrows * cell, 0.5
    return header["xllcenter"], header["yllcenter"] + (nrows - 1) * cell, 0.0


def geotiff_origin(backend: str, tie_ij, tie_xy, scale, raster_type_point: bool):
    """Origin of the raster model from GeoTIFF georeferencing.
    backend 'gdal': GDAL geotransform (already corner-based for PixelIsPoint unless GTIFF_POINT_GEO_IGNORE) -> o = 0.5.
    backend 'libgeotiff': ModelTiepoint (I, J) -> (X, Y) + ModelPixelScale; tiepoint refers to the pixel corner for
    PixelIsArea and to the pixel centre for PixelIsPoint."""
    i, j = tie_ij
    x, y = tie_xy
    sx, sy = scale
    if backend == "gdal":
        return x - i * sx, y + j * sy, 0.5
    return x - i * sx, y + j * sy, (0.0 if raster_type_point else 0.5)


def tile_index(coord: float, origin: float, size: float) -> int:
    return math.floor((coord - origin) / size)  # half-open [k*size, (k+1)*size)


# --------------------------------------------------------------------------
# UE Landscape height quantization (UE 5.9 LandscapeEditorSubsystem.h contract)
# --------------------------------------------------------------------------
def landscape_store(z_cm, loc_z_cm, scale_z):
    v = round(32768.0 + (z_cm - loc_z_cm) * 128.0 / scale_z)
    return min(max(v, 0), 65535)


def landscape_height(stored, loc_z_cm, scale_z):
    return loc_z_cm + (stored - 32768.0) * scale_z / 128.0


def landscape_vertices(components, sections, quads):
    if sections not in (1, 2) or quads not in (7, 15, 31, 63, 127, 255):
        return None
    v = components * sections * quads + 1
    return v if v <= 8192 else None


def f32(x: float) -> float:
    return struct.unpack("<f", struct.pack("<f", x))[0]


# --------------------------------------------------------------------------
# Web Mercator (EPSG:3857, spherical, display only)
# --------------------------------------------------------------------------
def web_mercator(lat, lon, r=6378137.0):
    return r * math.radians(lon), r * math.log(math.tan(math.pi / 4 + math.radians(lat) / 2))


# --------------------------------------------------------------------------
# PROJ oracle points
# --------------------------------------------------------------------------
SAMPLE_ORIGIN = (51.730031, 11.149353)  # Bahnhof Gernrode (Harz), de.wikipedia geohack, secondary source, example only
ORACLE_POINTS = [
    # id, lat, lon, h_ellipsoidal, utm zone, route origin lat, lon, h, route k0
    ("P01", 51.730031, 11.149353, 250.0, 32, 51.730031, 11.149353, 250.0, 1.0),
    ("P02", 51.70, 11.05, 400.0, 32, 51.730031, 11.149353, 250.0, 1.0),
    ("P03", 51.65, 10.90, 520.0, 32, 51.730031, 11.149353, 250.0, 1.0),
    ("P04", 52.10, 11.60, 80.0, 32, 51.730031, 11.149353, 250.0, 1.0),
    ("P05", 51.0, 11.999999, 300.0, 32, 51.0, 12.0, 300.0, 1.0),
    ("P06", 51.0, 12.000001, 300.0, 33, 51.0, 12.0, 300.0, 1.0),
    ("P07", -33.9, 151.2, 50.0, 56, -33.9, 151.2, 0.0, 1.0),
    ("P08", 64.0, -21.9, 30.0, 27, 64.0, -21.9, 0.0, 1.0),
    ("P09", 0.0, 3.0, 0.0, 31, 0.0, 3.0, 0.0, 1.0),
    ("P10", 46.5, 8.0, 3400.0, 32, 46.5, 8.0, 3000.0, 1.0),
    # route origin at the Gernrode sample with GroundAtOrigin k0 (h0_ell = 250 m), points ~100 km and ~200 km away
    ("P11", 51.80, 12.60, 120.0, 33, 51.730031, 11.149353, 250.0, None),
    ("P12", 50.95, 13.90, 300.0, 33, 51.730031, 11.149353, 250.0, None),
    ("P13", 51.70, 11.05, 400.0, 32, 51.730031, 11.149353, 250.0, None),
]
ORACLE_POINTS = [p[:8] + ((ground_scale_k0(GRS80, p[5], p[7]) if p[8] is None else p[8]),) for p in ORACLE_POINTS]
EPSG_ELIGIBLE = sum(1 for p in ORACLE_POINTS if p[1] > 0 and 28 <= p[4] <= 38)


def emit_points(path: str) -> None:
    with open(path, "w", encoding="ascii") as f:
        for p in ORACLE_POINTS:
            f.write(" ".join(repr(v) if isinstance(v, float) else str(v) for v in p) + "\n")
    print(f"wrote {len(ORACLE_POINTS)} points to {path}")


def compare_proj(path: str) -> None:
    rows = {}
    with open(path, encoding="ascii") as f:
        for line in f:
            parts = line.split()
            if parts and parts[0].startswith("P"):
                rows[parts[0]] = [float(v) for v in parts[1:]]
    if len(rows) != len(ORACLE_POINTS):
        check("GEO-M-PROJ-00", False, f"oracle rows {len(rows)} != {len(ORACLE_POINTS)}")
        return
    worst = dict(ecef=0.0, utm=0.0, conv=0.0, k=0.0, tm=0.0, enu=0.0, epsg=0.0)
    n_epsg = 0
    for pid, lat, lon, h, zone, la0, lo0, h0, k0 in ORACLE_POINTS:
        r = rows[pid]
        x, y, z = geodetic_to_ecef(GRS80, lat, lon, h)
        worst["ecef"] = max(worst["ecef"], math.dist((x, y, z), r[0:3]))
        u = utm(GRS80, zone, lat >= 0).forward(lat, lon)
        worst["utm"] = max(worst["utm"], math.dist(u, r[3:5]))
        g, k = utm(GRS80, zone, lat >= 0).convergence_scale(lat, lon)
        worst["conv"] = max(worst["conv"], abs(g - r[5]) * 3600.0)
        worst["k"] = max(worst["k"], abs(k - r[6]))
        tm = TransverseMercator(GRS80, la0, lo0, k0, 0.0, 0.0).forward(lat, lon)
        worst["tm"] = max(worst["tm"], math.dist(tm, r[7:9]))
        enu = ecef_to_enu(GRS80, la0, lo0, h0, x, y, z)
        worst["enu"] = max(worst["enu"], math.dist(enu, r[9:12]))
        if len(r) > 12 and not math.isnan(r[12]):
            n_epsg += 1
            worst["epsg"] = max(worst["epsg"], math.dist(u, r[12:14]))
    tol = 1e-8  # budget B1 (VALIDATION_AND_TESTS); oracle printed with 10 decimals
    check("GEO-M-PROJ-ECEF", worst["ecef"] < tol, f"max |ECEF - PROJ cart| = {worst['ecef']:.3e} m")
    check("GEO-M-PROJ-UTM", worst["utm"] < tol, f"max |UTM - PROJ utm| = {worst['utm']:.3e} m")
    check("GEO-M-PROJ-CONV", worst["conv"] < 1e-5, f"max convergence diff = {worst['conv']:.3e} arcsec")
    check("GEO-M-PROJ-SCALE", worst["k"] < 1e-10, f"max point scale diff = {worst['k']:.3e}")
    check("GEO-M-PROJ-ROUTETM", worst["tm"] < tol, f"max |route TM - PROJ tmerc| incl. GroundAtOrigin k0 and 200 km = {worst['tm']:.3e} m")
    check("GEO-M-PROJ-ENU", worst["enu"] < tol, f"max |ENU - PROJ topocentric| = {worst['enu']:.3e} m")
    check("GEO-M-PROJ-EPSG", n_epsg == EPSG_ELIGIBLE and worst["epsg"] < tol,
          f"{n_epsg}/{EPSG_ELIGIBLE} registry comparisons (EPSG:4258->258xx from proj.db), max {worst['epsg']:.3e} m")


# --------------------------------------------------------------------------
# Checks
# --------------------------------------------------------------------------
def run_checks() -> None:
    # --- published IOGP GN 7-2 examples ---------------------------------
    lat, lon = dms(53, 48, 33.820), dms(2, 7, 46.380)
    x, y, z = geodetic_to_ecef(WGS84, lat, lon, 73.0)
    err = max(abs(x - 3771793.968), abs(y - 140253.342), abs(z - 5124304.349))
    check("GEO-M-ECEF-01", err < 0.0006, f"IOGP GN7-2 geocentric example, max error {err * 1000:.3f} mm (published to 1 mm)")
    feed(x, y, z)
    la, lo, hh = ecef_to_geodetic(WGS84, 3771793.968, 140253.342, 5124304.349)
    err_ang = max(abs(la - lat), abs(lo - lon)) * 3600.0
    check("GEO-M-ECEF-02", err_ang < 0.0005 and abs(hh - 73.0) < 0.001,
          f"IOGP inverse: dlat/dlon {err_ang:.2e} arcsec (published to 0.001 arcsec), dh {abs(hh - 73.0) * 1000:.3f} mm")
    e, n, u = ecef_to_enu(WGS84, 55.0, 5.0, 200.0, 3771793.968, 140253.342, 5124304.349)
    err = max(abs(e + 189013.869), abs(n + 128642.040), abs(u + 4220.171))
    check("GEO-M-ENU-01", err < 0.0006, f"IOGP GN7-2 topocentric example, max error {err * 1000:.3f} mm")
    feed(e, n, u)
    osgb = TransverseMercator(AIRY, 49.0, -2.0, 0.9996013, 400000.0, -100000.0)  # k0 as printed in the EPSG example
    E, N = osgb.forward(50.5, 0.5)
    err = max(abs(E - 577274.99), abs(N - 69740.50))
    check("GEO-M-TM-01", err < 0.006, f"EPSG method 9807 / GN7-2 TM (OSGB) example, max error {err * 1000:.2f} mm (published to 1 cm)")
    la, lo = osgb.inverse(577274.99, 69740.50)
    err_ang = max(abs(la - 50.5), abs(lo - 0.5)) * 3600.0
    check("GEO-M-TM-02", err_ang < 0.0005, f"IOGP TM inverse, max error {err_ang:.2e} arcsec")

    # --- ECEF round trips, alternative inverse ---------------------------
    worst_rt, worst_alt = 0.0, 0.0
    for la in (-89.9, -60.0, -33.9, 0.0, 0.0001, 45.0, 51.73, 78.0, 89.99):
        for lo in (-179.9, -21.9, 0.0, 11.15, 151.2, 180.0):
            for h in (-430.0, 0.0, 250.0, 8848.0, 20000.0):
                x, y, z = geodetic_to_ecef(GRS80, la, lo, h)
                la2, lo2, h2 = ecef_to_geodetic(GRS80, x, y, z)
                x2, y2, z2 = geodetic_to_ecef(GRS80, la2, lo2, h2)
                worst_rt = max(worst_rt, math.dist((x, y, z), (x2, y2, z2)))
                if abs(la) < 80:
                    la3, lo3, h3 = ecef_to_geodetic_decimal(GRS80, x, y, z)
                    dn = math.radians(abs(la3 - la2)) * 6.4e6
                    worst_alt = max(worst_alt, dn, abs(h3 - h2))
    check("GEO-M-ECEF-03", worst_rt < 1e-8, f"geodetic->ECEF->geodetic->ECEF, 270 points, max {worst_rt:.2e} m", "self-consistency")
    check("GEO-M-ECEF-04", worst_alt < 1e-8, f"Vermeille closed form vs independent iteration (double precision), max {worst_alt:.2e} m")

    # --- ENU round trip ---------------------------------------------------
    worst = 0.0
    for d in (1.0, 1000.0, 50000.0, 200000.0):
        for az in range(0, 360, 45):
            e0, n0, u0 = d * math.sin(math.radians(az)), d * math.cos(math.radians(az)), 37.0
            p = enu_to_ecef(GRS80, 51.73, 11.15, 250.0, e0, n0, u0)
            e1 = ecef_to_enu(GRS80, 51.73, 11.15, 250.0, *p)
            worst = max(worst, math.dist((e0, n0, u0), e1))
    check("GEO-M-ENU-02", worst < 1e-8, f"ENU->ECEF->ENU up to 200 km, max {worst:.2e} m", "self-consistency")

    # --- TM vs independent Snyder series + round trips -------------------
    worst_s, worst_rt = 0.0, 0.0
    tm32 = utm(GRS80, 32)
    for la in (47.3, 50.0, 51.73, 54.9):
        for lo in (6.0, 7.5, 9.0, 10.5, 11.15, 12.0, 13.5):
            a = tm32.forward(la, lo)
            b = snyder_tm_forward(GRS80, 0.0, 9.0, 0.9996, 500000.0, 0.0, la, lo)
            if abs(lo - 9.0) <= 3.0:
                worst_s = max(worst_s, math.dist(a, b))
            la2, lo2 = tm32.inverse(*a)
            worst_rt = max(worst_rt, math.dist(a, tm32.forward(la2, lo2)))
    check("GEO-M-TM-03", worst_s < 0.002, f"Krueger vs independent Snyder series within 3 deg of CM: max {worst_s * 1000:.3f} mm")
    check("GEO-M-TM-04", worst_rt < 1e-8, f"UTM forward/inverse/forward incl. 4.5 deg off CM: max {worst_rt:.2e} m", "self-consistency")

    # --- convergence / scale vs finite differences -----------------------
    worst_g, worst_k = 0.0, 0.0
    for la, lo in ((51.73, 11.15), (47.5, 6.2), (54.0, 13.9), (-33.9, 151.2 - 153.0 + 9.0)):
        g, k = tm32.convergence_scale(la, lo)
        dlat = 1e-6
        e1, n1 = tm32.forward(la + dlat, lo)
        e0, n0 = tm32.forward(la - dlat, lo)
        gamma_fd = math.degrees(math.atan2(-(e1 - e0), (n1 - n0)))  # grid azimuth of true north, negated
        arc = (GRS80.a * (1 - GRS80.e2) / (1 - GRS80.e2 * math.sin(math.radians(la)) ** 2) ** 1.5) * math.radians(2 * dlat)
        k_fd = math.hypot(e1 - e0, n1 - n0) / arc
        worst_g = max(worst_g, abs(g - gamma_fd) * 3600)
        worst_k = max(worst_k, abs(k - k_fd))
    check("GEO-M-TM-05", worst_g < 1e-3, f"convergence vs finite difference: max {worst_g:.2e} arcsec")
    check("GEO-M-TM-06", worst_k < 1e-8, f"point scale vs finite difference: max {worst_k:.2e}")

    # --- UTM zone boundary -------------------------------------------------
    z1, z2 = utm_zone(51.0, 11.999999), utm_zone(51.0, 12.000001)
    a = utm(GRS80, 33).forward(51.0, 11.999999)  # same point expressed in the neighbouring zone
    la2, lo2 = utm(GRS80, 33).inverse(*a)
    b = utm(GRS80, 32).forward(la2, lo2)
    ref = utm(GRS80, 32).forward(51.0, 11.999999)
    check("GEO-M-UTM-01", z1 == 32 and z2 == 33 and math.dist(b, ref) < 1e-7,
          f"zones {z1}/{z2}; zone33->geo->zone32 reprojection error {math.dist(b, ref):.2e} m; "
          f"coordinate jump across boundary {math.dist(a, ref) / 1000:.1f} km")
    feed(*a)

    # --- Route frame -------------------------------------------------------
    lat0, lon0 = SAMPLE_ORIGIN
    worst = 0.0
    for psi in (0.0, math.pi / 2, math.radians(-127.3), math.pi):
        rf = RouteFrame(GRS80, lat0, lon0, 204.0, psi)
        for la, lo, hp in ((lat0, lon0, 204.0), (51.70, 11.05, 400.0), (51.65, 10.90, 520.0), (52.10, 11.60, 80.0),
                           (51.80, 12.60, 120.0), (50.95, 13.90, 300.0)):
            xr, yr, zr = rf.from_geo(la, lo, hp)
            la2, lo2, h2 = rf.to_geo(xr, yr, zr)
            worst = max(worst, math.dist(rf.from_geo(la2, lo2, h2), (xr, yr, zr)))
    rf0 = RouteFrame(GRS80, lat0, lon0, 204.0, 0.0)
    o = rf0.from_geo(lat0, lon0, 204.0)
    check("GEO-M-ROUTE-01", worst < 1e-8 and max(map(abs, o)) < 1e-9,
          f"route frame round trip (4 headings, 7.6-212 km) max {worst:.2e} m; origin maps to {max(map(abs, o)):.1e}",
          "self-consistency")
    # axis semantics: heading 0 -> X north, Y east; heading 90 deg -> X east, Y south
    pn = RouteFrame(GRS80, lat0, lon0, 0.0, 0.0).from_geo(lat0 + 0.001, lon0, 0.0)
    pe = RouteFrame(GRS80, lat0, lon0, 0.0, 0.0).from_geo(lat0, lon0 + 0.001, 0.0)
    pe90 = RouteFrame(GRS80, lat0, lon0, 0.0, math.pi / 2).from_geo(lat0, lon0 + 0.001, 0.0)
    pn90 = RouteFrame(GRS80, lat0, lon0, 0.0, math.pi / 2).from_geo(lat0 + 0.001, lon0, 0.0)
    ok = pn[0] > 100 and abs(pn[1]) < 1e-6 and pe[1] > 60 and abs(pe[0]) < 0.01 and pe90[0] > 60 and pn90[1] < -100
    check("GEO-M-ROUTE-02", ok, f"heading semantics: psi=0 north->+X {pn[0]:.3f} m, east->+Y {pe[1]:.3f} m; "
                                f"psi=90deg east->+X {pe90[0]:.3f} m, north->-Y {pn90[1]:.3f} m")
    # handedness: determinant of d(X,Y,Z)/d(E,N,U) at the origin by finite differences of RouteFrame vs ENU
    rfd = RouteFrame(GRS80, lat0, lon0, 0.0, 0.7)
    cols = []
    for d in ((1.0, 0, 0), (0, 1.0, 0), (0, 0, 1.0)):
        pts = []
        for sgn in (1, -1):
            ex = enu_to_ecef(GRS80, lat0, lon0, 0.0, *(sgn * v for v in d))
            la, lo, hh = ecef_to_geodetic(GRS80, *ex)
            pts.append(rfd.from_geo(la, lo, hh))  # h used as physical height: fine for a 1 m derivative
        cols.append([(pts[0][k] - pts[1][k]) / 2.0 for k in range(3)])
    J = [[cols[c][r] for c in range(3)] for r in range(3)]
    det = (J[0][0] * (J[1][1] * J[2][2] - J[1][2] * J[2][1]) - J[0][1] * (J[1][0] * J[2][2] - J[1][2] * J[2][0])
           + J[0][2] * (J[1][0] * J[2][1] - J[1][1] * J[2][0]))
    check("GEO-M-ROUTE-03", abs(det + 1.0) < 1e-6,
          f"det d(X,Y,Z)/d(E,N,U) by finite differences of RouteFrame = {det:.9f} (ENU right-handed -> route frame left-handed, like UE)")
    # GroundAtOrigin: k0 = 1 + h0/R_G; distances near the origin scale by k0
    k0g = ground_scale_k0(GRS80, lat0, 250.0)
    # independent R_G: N from the ECEF parallel radius, M from the ECEF meridian chord (no closed-form radii used)
    xq, yq, _ = geodetic_to_ecef(GRS80, lat0, 0.0, 0.0)
    n_fd = math.hypot(xq, yq) / math.cos(math.radians(lat0))
    dphi = 1e-5
    m_fd = math.dist(geodetic_to_ecef(GRS80, lat0 + dphi, 0.0, 0.0), geodetic_to_ecef(GRS80, lat0 - dphi, 0.0, 0.0)) / math.radians(2 * dphi)
    rg_fd = math.sqrt(m_fd * n_fd)
    check("GEO-M-ROUTE-08", abs(rg_fd - gaussian_radius(GRS80, lat0)) < 1e-3 and abs(k0g - (1.0 + 250.0 / rg_fd)) < 1e-12,
          f"R_G = sqrt(M N) from ECEF geometry = {rg_fd:.3f} m vs closed form {gaussian_radius(GRS80, lat0):.3f} m; "
          f"GroundAtOrigin k0 matches 1 + h0/R_G")
    rg = RouteFrame(GRS80, lat0, lon0, 204.0, 0.3, k0=k0g)
    re = RouteFrame(GRS80, lat0, lon0, 204.0, 0.3)
    a, b = rg.from_geo(lat0 + 0.002, lon0 + 0.003, 204.0), re.from_geo(lat0 + 0.002, lon0 + 0.003, 204.0)
    ratio = math.hypot(a[0], a[1]) / math.hypot(b[0], b[1])
    back = rg.to_geo(*a)
    check("GEO-M-ROUTE-05", abs(ratio - k0g) < 1e-12 and abs(back[0] - (lat0 + 0.002)) < 1e-12,
          f"GroundAtOrigin k0 = {k0g:.12f} (R_G = {gaussian_radius(GRS80, lat0):.3f} m, h0_ell 250 m, {(k0g - 1) * 1e6:.2f} ppm); "
          f"route distances scale by k0, round trip exact", "self-consistency")
    # point scale returned by convergence_scale already contains k0 (no double counting in k_total)
    g1, k1 = rg.tm.convergence_scale(51.80, 12.60)
    g2, k2 = re.tm.convergence_scale(51.80, 12.60)
    check("GEO-M-ROUTE-06", abs(k1 - k0g * k2) < 1e-15 and g1 == g2,
          f"k_point(k0) = k0 * k_point(1) ({k1:.12f}); k_total = k_point / (1 + h/R_G)", "self-consistency")
    # true azimuth of a route-frame direction = psi + theta_R + gamma_M (finite differences on the ellipsoid)
    worst_az = 0.0
    rfa = RouteFrame(GRS80, lat0, lon0, 0.0, math.radians(-127.3))
    for (xr, yr) in ((0.0, 0.0), (30000.0, -12000.0), (-60000.0, 45000.0)):
        for theta in (0.0, 0.9, -2.4):
            la_a, lo_a, _ = rfa.to_geo(xr, yr, 0.0)
            la_b, lo_b, _ = rfa.to_geo(xr + 0.5 * math.cos(theta), yr + 0.5 * math.sin(theta), 0.0)
            e_, n_, _ = ecef_to_enu(GRS80, la_a, lo_a, 0.0, *geodetic_to_ecef(GRS80, la_b, lo_b, 0.0))
            az_fd = math.atan2(e_, n_)
            gam = math.radians(rfa.tm.convergence_scale(la_a, lo_a)[0])
            az = rfa.psi + theta + gam
            worst_az = max(worst_az, abs(math.remainder(az - az_fd, 2 * math.pi)))
    check("GEO-M-ROUTE-07", worst_az < 2e-6,
          f"true azimuth = psi + theta_R + gamma_M vs finite differences up to 75 km: max {math.degrees(worst_az) * 3600:.3f} arcsec")
    # Unreal conversion
    p = (12345.678912345, -9876.54321, 321.0001)
    q = (-4321.5, 777.25, 290.0)
    yaw, t = math.radians(23.7), (1.0e7, -2.0e6, -15000.0)
    ue, uq = route_to_unreal_cm(*p, yaw, t), route_to_unreal_cm(*q, yaw, t)
    back = unreal_cm_to_route(*ue, yaw, t)
    rigid = abs(math.dist(ue, uq) - 100.0 * math.dist(p, q))
    fwd90 = route_to_unreal_cm(1.0, 0.0, 0.0, math.pi / 2)
    check("GEO-M-UE-01", math.dist(back, p) < 1e-9 and rigid < 1e-6 and abs(fwd90[0]) < 1e-12 and abs(fwd90[1] - 100.0) < 1e-12,
          f"rigid RouteToWorld (x100, yaw 23.7 deg, translation, no axis flip): round trip {math.dist(back, p):.2e} m, "
          f"distance preserved to {rigid:.1e} cm, yaw +90 deg maps +X to +Y", "self-consistency")

    # --- ENU tangent plane vs route frame, UTM vs route frame (report) ----
    rows = []
    for dkm in (1, 5, 10, 25, 50, 100, 200):
        d = dkm * 1000.0
        # point on the ellipsoid surface (h = 0) due east of the origin along a geodesic ~ use TM inverse on route grid
        la, lo = rf0.tm.inverse(d, 0.0)
        enu = ecef_to_enu(GRS80, lat0, lon0, 0.0, *geodetic_to_ecef(GRS80, la, lo, 0.0))
        xr, yr, zr = RouteFrame(GRS80, lat0, lon0, 0.0, 0.0).from_geo(la, lo, 0.0)
        g, k = rf0.tm.convergence_scale(la, lo)
        rows.append((dkm, enu[2], yr - enu[0], (k - 1.0) * 1e6, g))
        feed(enu[2], k)
    drop10 = [r for r in rows if r[0] == 10][0][1]
    check("GEO-M-ROUTE-04", -7.9 < drop10 < -7.8,
          "tangent plane drop at 10 km = %.3f m (d^2/2R); ENU is not a valid 'flat' route frame" % drop10)
    print("     dist_km  ENU_U_drop_m  dE_route-ENU_m  routeTM_scale_ppm  convergence_deg")
    for r in rows:
        print("     %7d  %12.3f  %14.4f  %17.3f  %15.5f" % r)
    g, k = utm(GRS80, 32).convergence_scale(lat0, lon0)
    check("GEO-M-UTM-02", 1.5 < g < 1.7 and 0.9997 < k < 0.99995,
          f"UTM32 at sample origin ({lat0}, {lon0}): convergence {g:.5f} deg, scale {k:.8f} ({(k - 1) * 1e6:.1f} ppm) -> UTM is not route-local 1:1")
    feed(g, k)

    # --- raster -------------------------------------------------------------
    w, h = 6, 5
    plane = lambda E, N: 0.003 * (E - 600000) - 0.0021 * (N - 5730000) + 250.0
    area = Raster(600000.0, 5730010.0, 2.0, 2.0, w, h, [0.0] * (w * h), pixel_is_area=True)
    area.data = [plane(*area.sample_pos(i, j)) for j in range(h) for i in range(w)]
    point = Raster(600001.0, 5730009.0, 2.0, 2.0, w, h, list(area.data), pixel_is_area=False)
    same = all(area.sample_pos(i, j) == point.sample_pos(i, j) for i in range(w) for j in range(h))
    check("GEO-M-RAS-01", same, "PixelIsArea origin (corner) and PixelIsPoint origin (first centre) give identical sample positions "
                                "(origins offset by hand; real GDAL/libgeotiff behaviour is tested in GEO-T-RAS, 005.5)", "self-consistency")
    worst = 0.0
    for k_ in range(200):
        E = 600001.0 + (k_ * 0.0517) % 10.0
        N = 5730009.0 - (k_ * 0.0373) % 8.0
        worst = max(worst, abs(area.bilinear(E, N) - plane(E, N)), abs(point.bilinear(E, N) - plane(E, N)))
    check("GEO-M-RAS-02", worst < 1e-9, f"bilinear exact on planar terrain, max error {worst:.2e} m")
    wrong = Raster(600001.0, 5730009.0, 2.0, 2.0, w, h, list(area.data), pixel_is_area=True)  # misread flag
    shift = abs(wrong.bilinear(600004.0, 5730005.0) - plane(600004.0, 5730005.0))
    check("GEO-M-RAS-03", shift > 0.001, f"misread PixelIsArea/Point flag shifts by half a cell: height error {shift * 1000:.2f} mm on a 0.37 % slope")
    nd = list(area.data)
    nd[2 * w + 3] = -9999.0
    rnd = Raster(600000.0, 5730010.0, 2.0, 2.0, w, h, nd, nodata=-9999.0)
    v_nd = rnd.bilinear(*rnd.sample_pos(3, 2))
    v_ok = rnd.bilinear(*rnd.sample_pos(1, 1))
    outside = rnd.bilinear(599999.0, 5730000.0)
    check("GEO-M-RAS-04", v_nd is None and v_ok is not None and outside is None,
          "NoData corner and outside queries return 'no value' (no fill, no extrapolation)")
    corner = ascii_grid_origin({"nrows": h, "cellsize": 2.0, "xllcorner": 600000.0, "yllcorner": 5730000.0})
    centre = ascii_grid_origin({"nrows": h, "cellsize": 2.0, "xllcenter": 600001.0, "yllcenter": 5730001.0})
    rc = Raster(corner[0], corner[1], 2.0, 2.0, w, h, area.data, pixel_is_area=corner[2] == 0.5)
    rm = Raster(centre[0], centre[1], 2.0, 2.0, w, h, area.data, pixel_is_area=centre[2] == 0.5)
    check("GEO-M-RAS-05", all(rc.sample_pos(i, j) == rm.sample_pos(i, j) == area.sample_pos(i, j) for i in range(w) for j in range(h)),
          f"ASCII grid xllcorner/xllcenter -> north origin O_N = {corner[1]:.1f} / {centre[1]:.1f}: identical sample positions")
    # GeoTIFF: same raster described as PixelIsPoint, read through libgeotiff tiepoint and through a GDAL geotransform
    lib = geotiff_origin("libgeotiff", (2, 1), (600005.0, 5730007.0), (2.0, 2.0), True)    # tiepoint at centre of pixel (2,1)
    gdal = geotiff_origin("gdal", (0, 0), (600000.0, 5730010.0), (2.0, 2.0), True)         # GDAL shifted to the corner
    naive = (gdal[0], gdal[1], 0.0)                                                      # wrong: o = 0 on a GDAL transform
    r_lib = Raster(lib[0], lib[1], 2.0, 2.0, w, h, area.data, pixel_is_area=lib[2] == 0.5)
    r_gdal = Raster(gdal[0], gdal[1], 2.0, 2.0, w, h, area.data, pixel_is_area=gdal[2] == 0.5)
    r_naive = Raster(naive[0], naive[1], 2.0, 2.0, w, h, area.data, pixel_is_area=False)
    same = all(r_lib.sample_pos(i, j) == r_gdal.sample_pos(i, j) == area.sample_pos(i, j) for i in range(w) for j in range(h))
    check("GEO-M-RAS-06", same and r_naive.sample_pos(0, 0) != area.sample_pos(0, 0),
          "GeoTIFF PixelIsPoint: libgeotiff tiepoint (I,J)=(2,1) and GDAL geotransform (o=0.5) agree; o=0 on a GDAL transform is detected as a half-cell error "
          "(geotransform supplied by hand: rule illustration, GDAL itself is exercised in GEO-T-RAS, 005.5)", "contract illustration")
    # mosaic: a query in the outer half cell between two source tiles is valid and equals the single-raster result
    full = Raster(600000.0, 5730010.0, 2.0, 2.0, 8, h, [plane(600001.0 + 2 * i, 5730009.0 - 2 * j) + 0.05 * i * j for j in range(h) for i in range(8)])
    t_left = Raster(600000.0, 5730010.0, 2.0, 2.0, 4, h, [full.data[j * 8 + i] for j in range(h) for i in range(4)])
    t_right = Raster(600008.0, 5730010.0, 2.0, 2.0, 4, h, [full.data[j * 8 + i] for j in range(h) for i in range(4, 8)])
    mos = Mosaic([t_left, t_right])
    q_e, q_n = 600007.6, 5730004.3                                                       # between tile sample hulls
    check("GEO-M-RAS-07", t_left.bilinear(q_e, q_n) is None and t_right.bilinear(q_e, q_n) is None
          and abs(mos.bilinear(q_e, q_n) - full.bilinear(q_e, q_n)) < 1e-12,
          "source-tile edge: per-file views return no value, mosaic sampler matches the single raster")

    # --- tiling and shared borders ----------------------------------------
    ok = (tile_index(-0.0001, 0.0, 1000.0) == -1 and tile_index(0.0, 0.0, 1000.0) == 0
          and tile_index(999.9999, 0.0, 1000.0) == 0 and tile_index(1000.0, 0.0, 1000.0) == 1)
    check("GEO-M-TILE-01", ok, "half-open tile index, floor for negative coordinates")
    # resample a source DEM into two neighbouring target tiles of a rotated route grid; each tile is generated
    # independently with integer sample indices; compare the shared border column bit by bit
    sw, sh = 40, 40
    src = Raster(600000.0, 5730080.0, 2.0, 2.0, sw, sh,
                 [250.0 + 0.01 * i * i - 0.007 * j * j + 0.5 * math.sin(0.3 * i) * math.cos(0.2 * j) for j in range(sh) for i in range(sw)])
    ang, cx, cy, cell, n_t = 0.37, 600040.0, 5730040.0, 1.5, 8

    def gen_tile(ix):
        out = []
        for jj in range(n_t + 1):
            for ii in range(n_t + 1):
                gx, gy = (ix * n_t + ii) * cell, jj * cell           # integer index * cell, never accumulated
                e = cx + gx * math.sin(ang) + gy * math.cos(ang) - 10.0
                n = cy + gx * math.cos(ang) - gy * math.sin(ang) - 10.0
                out.append(src.bilinear(e, n))
        return out
    ta, tb = gen_tile(0), gen_tile(1)
    border_a = [ta[jj * (n_t + 1) + n_t] for jj in range(n_t + 1)]
    border_b = [tb[jj * (n_t + 1) + 0] for jj in range(n_t + 1)]
    bit = all(v is not None for v in border_a) and all(struct.pack("<d", a) == struct.pack("<d", b) for a, b in zip(border_a, border_b))
    check("GEO-M-TILE-02", bit, "two target tiles resampled independently from one source: shared border samples bit-identical "
                                "(Python, one code path; C++ writes border samples once, CORE-REV-11)", "self-consistency")

    # --- landscape quantization --------------------------------------------
    worst = 0.0
    for scale_z in (100.0, 50.0, 25.0):
        q = scale_z / 128.0
        for k_ in range(1000):
            zc = -250.0 * scale_z + k_ * 0.4999 * scale_z
            st = landscape_store(zc, 0.0, scale_z)
            worst = max(worst, abs(landscape_height(st, 0.0, scale_z) - zc) / q)
    check("GEO-M-LS-01", worst <= 0.5 + 1e-9, f"quantization error <= half step (max {worst:.6f} steps; step = ScaleZ/128 cm)")
    clamp = landscape_height(landscape_store(300.0 * 100.0 * 100.0, 0.0, 100.0), 0.0, 100.0)
    check("GEO-M-LS-02", abs(clamp - (65535 - 32768) * 100.0 / 128.0) < 1e-9,
          f"heights outside +-256*ScaleZ cm clamp (300 m at ScaleZ=100 stored as {clamp / 100:.3f} m) -> importer must reject, not clamp", "contract illustration")
    # two landscape blocks share a border column taken from the same tile samples
    border = [20412.3 + 37.77 * k + 0.31 * k * k for k in range(9)]            # cm
    block_a = border + [18000.0, 26000.0]
    block_b = border + [30500.0, 31000.0]

    def loc_scale(zs):                                                        # per-block choice (MATHEMATICS §9 rule)
        lo, hi = min(zs), max(zs)
        return 0.5 * (lo + hi), max(25.0, math.ceil(((hi - lo) / 2 + 100.0) / 256.0))
    group = loc_scale(block_a + block_b)                                      # one choice for the seam group
    za = [landscape_height(landscape_store(z, *group), *group) for z in border]
    zb = [landscape_height(landscape_store(z, *group), *group) for z in border]
    la_, lb_ = loc_scale(block_a), loc_scale(block_b)
    ya = [landscape_height(landscape_store(z, *la_), *la_) for z in border]
    yb = [landscape_height(landscape_store(z, *lb_), *lb_) for z in border]
    gap = max(abs(a - b) for a, b in zip(ya, yb))
    check("GEO-M-LS-03", za == zb and gap > 0.0,
          f"seam group with one Location.Z/Scale.Z: identical border heights; per-block choice opens a seam of {gap * 10:.2f} mm",
          "contract illustration")
    ok = (landscape_vertices(8, 1, 63) == 505 and landscape_vertices(64, 1, 63) == 4033
          and landscape_vertices(32, 2, 127) == 8129 and landscape_vertices(33, 2, 127) is None
          and landscape_vertices(8, 3, 63) is None and landscape_vertices(8, 1, 64) is None)
    check("GEO-M-LS-04", ok, "landscape vertex resolution = C*S*Q+1, S in {1,2}, Q in {7..255}, <= 8192")

    # --- synthetic quasigeoid and vertical CRS -----------------------------
    zeta = Raster(10.9, 51.9, 0.1, 0.1, 6, 5, [39.0 + 0.1 * i - 0.05 * j for j in range(5) for i in range(6)])
    # grid in degrees, synthetic values only
    # node (i=2, j=1) lies at lon 11.15, lat 51.75 with zeta = 39.0 + 0.2 - 0.05 = 39.15 (stated by construction);
    # the query point halfway to node (3, 2) must give the mean of the four corners = 39.175
    z_node = zeta.bilinear(11.15, 51.75)
    z_mid = zeta.bilinear(11.20, 51.70)
    z_q = zeta.bilinear(11.15, 51.73)
    H_normal = 250.0 - z_q
    check("GEO-M-VERT-01", abs(z_node - 39.15) < 1e-12 and abs(z_mid - 39.175) < 1e-12,
          f"SYNTHETIC quasigeoid grid (not GCG2016): node {z_node:.4f} m, cell centre {z_mid:.4f} m as constructed; "
          f"H_N = h - zeta = {H_normal:.4f} m for h = 250 m")

    def to_physical(h, vertical_crs):
        if vertical_crs in (None, "", "Unknown"):
            raise ValueError("vertical CRS unknown: refuse, do not assume")
        if vertical_crs == "Ellipsoidal":
            return h - z_q
        if vertical_crs == "EPSG:7837":
            return h
        raise ValueError("no transformation registered")
    refused = False
    try:
        to_physical(250.0, "Unknown")
    except ValueError:
        refused = True
    check("GEO-M-VERT-02", refused, "unknown vertical CRS raises an error instead of a silent assumption", "contract illustration")

    # --- web mercator --------------------------------------------------------
    x1, y1 = web_mercator(lat0, lon0)
    x2, y2 = web_mercator(lat0, lon0 + 0.01)
    # true east-west length along the parallel = parallel radius (from ECEF) * dlon
    xp, yp, _ = geodetic_to_ecef(GRS80, lat0, lon0, 0.0)
    ratio = (x2 - x1) / (math.hypot(xp, yp) * math.radians(0.01))
    check("GEO-M-MAP-01", 1.6 < ratio < 1.62, f"Web Mercator east-west scale at the sample origin = {ratio:.4f} x true length -> display only")

    # --- float32 precision ---------------------------------------------------
    print("     coordinate_cm  float32_ulp_cm")
    ulps = []
    for c in (1.0e4, 1.0e5, 1.0e6, 2.0e6, 1.0e7, 2.0e7):
        ulp = 2.0 ** (math.floor(math.log2(c)) - 23)  # float32 spacing at c
        ulps.append(ulp)
        print("     %13.0f  %14.6f" % (c, ulp))
    check("GEO-M-FP-01", ulps[4] == 1.0 and f32(1.0e7 + 0.4) == 1.0e7,
          "float32 at 100 km (1e7 cm) has 1 cm resolution -> double for geo/route, chunk-local float only for render data")

    # --- determinism ---------------------------------------------------------
    print(f"     determinism hash {HASH.hexdigest()[:16]} (CPython float, platform-specific libm)")


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--emit-points")
    ap.add_argument("--proj-oracle")
    args = ap.parse_args()
    if args.emit_points:
        emit_points(args.emit_points)
        return 0
    run_checks()
    archived = os.path.join(os.path.dirname(os.path.abspath(__file__)), "proj_oracle.txt")
    if args.proj_oracle:
        compare_proj(args.proj_oracle)
    elif os.path.exists(archived):
        print("     comparing with archived PROJ oracle table proj_oracle.txt (regenerate with Scripts/Test-GeoReference.ps1)")
        compare_proj(archived)
    failed = [r for r in RESULTS if not r[1]]
    counts = ", ".join(f"{sum(1 for r in RESULTS if r[3] == k)} {k}" for k in KINDS)
    print(f"{len(RESULTS)} checks, {len(RESULTS) - len(failed)} PASS, {len(failed)} FAIL ({counts})")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
