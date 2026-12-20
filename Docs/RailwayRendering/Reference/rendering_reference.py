#!/usr/bin/env python3
"""
REFERENCE PROTOTYPE - NOT PRODUCTION CODE.

Isolated mathematical reference for RailwayRendering Build 004.1 (architecture
verification only). Standard library only. Every profile, gauge, cant width,
sleeper and trackbed value below is SYNTHETIC test data, not a real rail
profile, sleeper or railway standard.

What it checks (see Docs/RailwayRendering/VALIDATION_AND_TESTS.md):
  - gauge-anchored placement of an authored 2D rail profile in the canted
    RailwayTrack frame (no double cant, no double lateral shift)
  - adaptive, offset-aware station sampling with measured refinement
  - vertex/index generation, triangle winding in the Unreal convention,
    hard/soft edges, analytic normals, tangents, binormal signs, UVs, caps
  - chunk seams (positions, normals, UV fractions), float32 chunk-local
    coordinates far from the origin
  - deterministic sleeper placement on the 3D reference-distance grid with
    half-open chunk ownership (no duplicates, no gaps)
  - track-attached and level-attached trackbed vertices under cant

Geometry source: Docs/RailwayTrack/Reference/track_reference.py is imported
read-only for the plan evaluator (f_eval_element) and the track frame
(frame). Profile, cant and distance follow RailwayTrack MATHEMATICS.md
sections 6-8 and COORDINATE_SYSTEM.md sections 5-7.

Run:  python rendering_reference.py
Exit code 0 means every check passed. Results quoted in the documents were
produced with CPython 3.11.0 on Windows x64.
"""
from __future__ import annotations

import hashlib
import math
import os
import random
import struct
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)),
                                "..", "..", "RailwayTrack", "Reference"))
from track_reference import f_eval_element, frame as track_frame  # noqa: E402  (read-only reuse)

FAILURES: list[str] = []


def check(cond: bool, label: str, detail: str = "") -> None:
    status = "PASS" if cond else "FAIL"
    print(f"  [{status}] {label}" + (f"  ({detail})" if detail else ""))
    if not cond:
        FAILURES.append(label)


# ----------------------------------------------------------------- vectors
def add(a, b): return (a[0] + b[0], a[1] + b[1], a[2] + b[2])
def sub(a, b): return (a[0] - b[0], a[1] - b[1], a[2] - b[2])
def mul(a, k): return (a[0] * k, a[1] * k, a[2] * k)
def dot(a, b): return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]
def cross(a, b): return (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0])
def norm(a): return math.sqrt(dot(a, a))


def unit(a):
    n = norm(a)
    return (0.0, 0.0, 0.0) if n == 0 or not math.isfinite(n) else mul(a, 1.0 / n)


def angle(a, b):
    return math.atan2(norm(cross(a, b)), dot(a, b))


def f32(x: float) -> float:
    return struct.unpack("<f", struct.pack("<f", x))[0]


def ue_triangle_normal(p0, p1, p2):
    """Unreal geometric normal (StaticMeshOperations.cpp, UE 5.9):
    Cross(P2 - P0, P1 - P0), component cross product."""
    return unit(cross(sub(p2, p0), sub(p1, p0)))


# ------------------------------------------------- synthetic alignment model
class Alignment:
    """Minimal stand-in for FTrackAlignment: plan + PVI profile + linear cant.
    Formulas follow RailwayTrack MATHEMATICS.md; not a replacement for it."""

    def __init__(self, plan, pvis, cant_pts, gauge, e, d_g, pivot="Centerline",
                 x0=0.0, y0=0.0, psi0=0.0):
        self.gauge, self.e, self.d_g, self.pivot = gauge, e, d_g, pivot
        self.elems = []
        s, x, y, psi = 0.0, x0, y0, psi0
        for (length, k0, k1) in plan:
            self.elems.append((s, length, k0, k1, x, y, psi))
            x, y, psi, _ = f_eval_element(x, y, psi, k0, k1, length, length)
            s += length
        self.L = s
        # profile pieces: (s_a, s_b, z_a, g_a, g_b) with linear grade inside
        pv = [list(p) for p in pvis]
        pv[-1][0] = self.L
        self.pieces = []
        grades = [(pv[i + 1][1] - pv[i][1]) / (pv[i + 1][0] - pv[i][0]) for i in range(len(pv) - 1)]
        cursor_s, cursor_z = 0.0, pv[0][1]
        for i in range(1, len(pv) - 1):
            si, zi, lv = pv[i]
            g0, g1 = grades[i - 1], grades[i]
            sa, sb = si - lv / 2, si + lv / 2
            if sa > cursor_s:
                self.pieces.append((cursor_s, sa, cursor_z, g0, g0))
                cursor_z += g0 * (sa - cursor_s)
            if lv > 0:
                self.pieces.append((sa, sb, cursor_z, g0, g1))
                cursor_z = zi + g1 * (lv / 2)
            cursor_s = sb
        self.pieces.append((cursor_s, self.L, cursor_z, grades[-1], grades[-1]))
        # cumulative 3D distance of the reference line at piece starts
        self.dcum = [0.0]
        for (sa, sb, _, ga, gb) in self.pieces:
            self.dcum.append(self.dcum[-1] + self._piece_len(sb - sa, ga, gb))
        self.cant = [tuple(c) for c in cant_pts]
        self.cant[-1] = (self.L, self.cant[-1][1])

    @staticmethod
    def _F(g):
        return 0.5 * (g * math.sqrt(1 + g * g) + math.asinh(g))

    def _piece_len(self, ds, ga, gb):
        if ga == gb:
            return ds * math.sqrt(1 + ga * ga)
        return ds * (self._F(gb) - self._F(ga)) / (gb - ga)

    # boundary lists ------------------------------------------------------
    def breakpoints(self):
        pts = {e[0] for e in self.elems} | {p[0] for p in self.pieces} | {c[0] for c in self.cant}
        pts.add(self.L)
        return sorted(pts)

    @staticmethod
    def _locate(starts, s, side, last):
        # half-open ownership [s_i, s_{i+1}); Before takes (s_i, s_{i+1}]
        lo, hi = 0, last
        while lo < hi:
            mid = (lo + hi + 1) // 2
            if starts[mid] < s or (side == "After" and starts[mid] == s):
                lo = mid
            else:
                hi = mid - 1
        return lo

    # evaluations ----------------------------------------------------------
    def profile(self, s, side="After"):
        i = self._locate([p[0] for p in self.pieces], s, side, len(self.pieces) - 1)
        sa, sb, za, ga, gb = self.pieces[i]
        u = s - sa
        rate = (gb - ga) / (sb - sa) if sb > sa else 0.0
        return za + ga * u + 0.5 * rate * u * u, ga + rate * u, rate, i

    def distance(self, s):
        i = self._locate([p[0] for p in self.pieces], s, "After", len(self.pieces) - 1)
        sa, sb, za, ga, gb = self.pieces[i]
        rate = (gb - ga) / (sb - sa) if sb > sa else 0.0
        return self.dcum[i] + self._piece_len(s - sa, ga, ga + rate * (s - sa))

    def station(self, d):
        lo, hi = 0.0, self.L
        for _ in range(200):
            mid = 0.5 * (lo + hi)
            if self.distance(mid) < d:
                lo = mid
            else:
                hi = mid
            if hi - lo <= 1e-12 * max(1.0, hi):
                break
        return 0.5 * (lo + hi)

    def cant_at(self, s):
        for (sa, ha), (sb, hb) in zip(self.cant, self.cant[1:]):
            if sa <= s <= sb:
                return ha + (hb - ha) * (s - sa) / (sb - sa), (hb - ha) / (sb - sa)
        return self.cant[-1][1], 0.0

    def frame(self, s, side="After"):
        i = self._locate([e[0] for e in self.elems], s, side, len(self.elems) - 1)
        s0, length, k0, k1, x0, y0, psi0 = self.elems[i]
        u = min(max(s - s0, 0.0), length)
        x, y, psi, kappa = f_eval_element(x0, y0, psi0, k0, k1, length, u)
        z, g, gp, _ = self.profile(s, side)
        h, hp = self.cant_at(s)
        phi = math.asin(h / self.e)
        T, R, U, U0 = track_frame(psi, g, phi)
        Rh = (-math.sin(psi), math.cos(psi), 0.0)
        P = (x, y, z)
        C = P if self.pivot == "Centerline" else add(P, mul(U0, 0.5 * self.e * abs(math.sin(phi))))
        return {"s": s, "P": P, "C": C, "T": T, "R": R, "U": U, "Rh": Rh, "U0": U0,
                "kappa": kappa, "gp": gp, "h": h, "phi": phi, "g": g}


def synthetic_alignment(pivot="Centerline", x0=0.0, y0=0.0, z0=10.0, psi0=0.0,
                        e=1.050, cant_peak=0.055):
    """Fixture SYNTH-R60 (SYNTHETIC; deliberately NOT RailwayTrack's J1):
    straight, clothoid, R=60 m arc, clothoid, straight, reverse R=120 m curve;
    grade +2.5 % then -1.5 % with an 80 m crest; cant 55 mm / -27.5 mm."""
    k = 1.0 / 60.0
    plan = [(40.0, 0.0, 0.0), (30.0, 0.0, k), (50.0, k, k), (30.0, k, 0.0),
            (20.0, 0.0, 0.0), (25.0, 0.0, -k / 2), (40.0, -k / 2, -k / 2), (25.0, -k / 2, 0.0),
            (30.0, 0.0, 0.0)]
    pvis = [(0.0, z0, 0.0), (120.0, z0 + 3.0, 80.0), (290.0, z0 + 0.45, 0.0)]
    cant = [(0.0, 0.0), (40.0, 0.0), (70.0, cant_peak), (120.0, cant_peak), (150.0, 0.0),
            (170.0, 0.0), (195.0, -cant_peak / 2), (235.0, -cant_peak / 2), (260.0, 0.0), (290.0, 0.0)]
    return Alignment(plan, pvis, cant, gauge=1.000, e=e, d_g=0.014, pivot=pivot, x0=x0, y0=y0, psi0=psi0)


# ---------------------------------------------------- SYNTHETIC rail profile
# Authored as the RIGHT rail seen along +T: u = lateral, positive towards the
# field side (+R), v = up (+U), metres. Origin = running-surface reference
# point on the crown. Counter-clockwise outer loop. Flags: H = hard vertex,
# S = soft vertex. Region 0 = rail head contact band, 1 = rail steel.
SYNTHETIC_RAIL_A = [
    (0.050, -0.100, "H", 1), (0.050, -0.092, "H", 1), (0.006, -0.084, "H", 1),
    (0.006, -0.040, "H", 1), (0.025, -0.030, "H", 1), (0.025, -0.008, "S", 0),
    (0.020, -0.002, "S", 0), (0.008, 0.000, "S", 0), (-0.008, 0.000, "S", 0),
    (-0.020, -0.002, "S", 0), (-0.025, -0.008, "S", 1), (-0.025, -0.030, "H", 1),
    (-0.006, -0.040, "H", 1), (-0.006, -0.084, "H", 1), (-0.050, -0.092, "H", 1),
    (-0.050, -0.100, "H", 1),
]
SYNTHETIC_RAIL_A_LOD1 = [p for i, p in enumerate(SYNTHETIC_RAIL_A) if i not in (6, 9)]
SYNTHETIC_INCLINATION = math.atan(1.0 / 40.0)   # synthetic test value
SYNTHETIC_PAD = 0.005                            # m, synthetic seat pad
SYNTHETIC_SLEEPER = {"spacing": 0.65, "length": 2.0, "width": 0.22, "height": 0.15}
# Trackbed top surface, left to right, (w, z, mode); z relative to running surface.
SYNTHETIC_BED_A = [(-2.30, -0.60, "Level"), (-1.50, -0.105, "Track"), (-1.20, -0.105, "Track"),
                   (1.20, -0.105, "Track"), (1.50, -0.105, "Track"), (2.30, -0.60, "Level")]


def polygon_area(pts):
    return 0.5 * sum(a[0] * b[1] - b[0] * a[1] for a, b in zip(pts, pts[1:] + pts[:1]))


def segments_intersect(p1, p2, p3, p4):
    def orient(a, b, c):
        return (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0])
    d1, d2 = orient(p3, p4, p1), orient(p3, p4, p2)
    d3, d4 = orient(p1, p2, p3), orient(p1, p2, p4)
    return (d1 * d2 < 0) and (d3 * d4 < 0)


def validate_profile(raw, d_g):
    """Returns a list of error codes (empty = valid). Mirrors DATA_DEFINITIONS
    'RailProfile' compile-time validation."""
    errs = []
    if len(raw) < 3:
        return ["TooFewVertices"]
    pts = [(p[0], p[1]) for p in raw]
    if any(not (math.isfinite(u) and math.isfinite(v)) for u, v in pts):
        return ["NonFinite"]
    n = len(pts)
    for i in range(n):
        a, b = pts[i], pts[(i + 1) % n]
        if math.hypot(b[0] - a[0], b[1] - a[1]) < 1e-6:
            errs.append("DegenerateEdge")
            break
    if polygon_area(pts) <= 0:
        errs.append("NotCounterClockwise")
    for i in range(n):
        for j in range(i + 2, n):
            if i == 0 and j == n - 1:
                continue
            if segments_intersect(pts[i], pts[(i + 1) % n], pts[j], pts[(j + 1) % n]):
                errs.append("SelfIntersection")
                break
        if "SelfIntersection" in errs:
            break
    if not errs and gauge_face_u(pts, d_g) is None:
        errs.append("NoGaugeFaceAtMeasurementDepth")
    return errs


def incline(pts, beta):
    c, s = math.cos(beta), math.sin(beta)
    return [(u * c - v * s, u * s + v * c) for (u, v) in pts]


def gauge_face_u(pts, d_g):
    """Minimum u where the boundary crosses v = -d_G (gauge side, right rail)."""
    vline, best = -d_g, None
    n = len(pts)
    for i in range(n):
        (u0, v0), (u1, v1) = pts[i], pts[(i + 1) % n]
        if (v0 - vline) * (v1 - vline) <= 0 and v0 != v1:
            t = (vline - v0) / (v1 - v0)
            u = u0 + t * (u1 - u0)
            best = u if best is None else min(best, u)
    return best


def compile_rail(raw, al: Alignment, beta=SYNTHETIC_INCLINATION):
    """Compile once per (profile, inclination, gauge, d_G): returns track-local
    (w, z) for the RIGHT rail; the left rail mirrors w. No frame data used."""
    pts = incline([(p[0], p[1]) for p in raw], beta)
    ug = gauge_face_u(pts, al.d_g)
    shift = al.gauge / 2 - ug                       # lateral offset of profile origin
    wz = [(u + shift, v) for (u, v) in pts]
    return {"wz": wz, "flags": [p[2] for p in raw], "region": [p[3] for p in raw],
            "w0": shift, "uv": pts}


def place(fr, w, z, mode="Track"):
    if mode == "Track":
        return add(fr["C"], add(mul(fr["R"], w), mul(fr["U"], z)))
    return add(fr["P"], add(mul(fr["Rh"], w), mul(fr["U0"], z)))


# --------------------------------------------------- adaptive sampling (RR-SAMPLE)
def sample_range(al, sa, sb, cross_pts, eps, ang_eps, dmax, dmin, max_depth=20):
    """Deterministic: (1) mandatory stations = range ends + all plan/profile/
    cant breakpoints; (2) offset-aware sagitta pre-split; (3) bisection
    refinement measured at 1/4, 1/2, 3/4 against linear interpolation."""
    wmax = max(abs(w) + abs(z) for (w, z, _) in cross_pts)
    mand = [sa] + [b for b in al.breakpoints() if sa < b < sb] + [sb]
    st = [sa]
    for a, b in zip(mand, mand[1:]):
        fa, fb = al.frame(a, "After"), al.frame(b, "Before")
        K = math.hypot(max(abs(fa["kappa"]), abs(fb["kappa"])), max(abs(fa["gp"]), abs(fb["gp"])))
        step = dmax
        if K > 0:
            step = min(step, math.sqrt(8 * eps / (K * (1 + K * wmax))))
        n = max(1, math.ceil((b - a) / step))
        st.extend(a + (b - a) * (i / n) for i in range(1, n))
        st.append(b)
    stats = {"tolerance_not_met": 0, "evals": 0}

    def pos(fr):
        return [place(fr, w, z, m) for (w, z, m) in cross_pts]

    def refine(a, b, fa, fb, depth, out):
        err = 0.0
        pa, pb = pos(fa), pos(fb)
        for t in (0.25, 0.5, 0.75):
            fm = al.frame(a + (b - a) * t)
            stats["evals"] += 1
            for q, qa, qb in zip(pos(fm), pa, pb):
                err = max(err, norm(sub(q, add(mul(qa, 1 - t), mul(qb, t)))))
        rot = max(angle(fa["T"], fb["T"]), angle(fa["R"], fb["R"]))
        if (err > eps or rot > ang_eps) and depth < max_depth and (b - a) / 2 >= dmin:
            m = 0.5 * (a + b)
            fm = al.frame(m)
            refine(a, m, fa, fm, depth + 1, out)
            out.append(m)
            refine(m, b, fm, fb, depth + 1, out)
        elif err > eps or rot > ang_eps:
            stats["tolerance_not_met"] += 1

    out = [st[0]]
    for a, b in zip(st, st[1:]):
        refine(a, b, al.frame(a), al.frame(b), 0, out)
        out.append(b)
    return out, stats


def dense_error(al, stations, cross_pts, sub_n=16):
    worst = 0.0
    for a, b in zip(stations, stations[1:]):
        fa, fb = al.frame(a), al.frame(b)
        pa = [place(fa, w, z, m) for (w, z, m) in cross_pts]
        pb = [place(fb, w, z, m) for (w, z, m) in cross_pts]
        for k in range(1, sub_n):
            t = k / sub_n
            fm = al.frame(a + (b - a) * t)
            for (w, z, m), qa, qb in zip(cross_pts, pa, pb):
                q = place(fm, w, z, m)
                worst = max(worst, norm(sub(q, add(mul(qa, 1 - t), mul(qb, t)))))
    return worst


# --------------------------------------------------------- mesh generation
class Mesh:
    def __init__(self, origin):
        self.origin = origin
        self.pos, self.nrm, self.tan, self.bsign, self.uv, self.idx, self.section = [], [], [], [], [], [], []
        self.intended = []   # intended outward normal per triangle (for winding tests)
        self.rings = {}      # section name -> (first vertex, entries per ring, ring count)


def ring_layout(rail, closed=True):
    """Ring entries: (profile vertex j, normal2d, perimeter V, edge direction).
    Hard vertices and vertex 0 (UV seam) split into incoming/outgoing entries."""
    pts = rail["uv"] if "uv" in rail else [(w, z) for (w, z, _) in rail["wzm"]]
    n = len(pts)
    edges = n if closed else n - 1
    en, ed, elen = [], [], []
    for j in range(edges):
        a, b = pts[j], pts[(j + 1) % n]
        du, dv = b[0] - a[0], b[1] - a[1]
        L = math.hypot(du, dv)
        en.append((dv / L, -du / L))          # outward for a CCW loop
        ed.append((du / L, dv / L))
        elen.append(L)
    perim = [0.0]
    for L in elen:
        perim.append(perim[-1] + L)
    entries, out_of, in_of = [], {}, {}
    for j in range(n):
        has_in = closed or j > 0
        has_out = closed or j < n - 1
        e_in = (j - 1) % edges if has_in else None
        e_out = j if has_out and j < edges else None
        hard = rail["flags"][j] == "H" or (closed and j == 0)
        if rail.get("region") and e_in is not None and e_out is not None:
            hard = hard or rail["region"][j] != rail["region"][(j - 1) % n]
        if hard or e_in is None or e_out is None:
            if e_in is not None:
                in_of[j] = len(entries)
                entries.append((j, en[e_in], perim[e_in + 1], ed[e_in]))
            if e_out is not None:
                out_of[j] = len(entries)
                entries.append((j, en[e_out], perim[j], ed[e_out]))
        else:
            nn = (en[e_in][0] + en[e_out][0], en[e_in][1] + en[e_out][1])
            L = math.hypot(*nn)
            dd = (ed[e_in][0] + ed[e_out][0], ed[e_in][1] + ed[e_out][1])
            Ld = math.hypot(*dd)
            in_of[j] = out_of[j] = len(entries)
            entries.append((j, (nn[0] / L, nn[1] / L), perim[j], (dd[0] / Ld, dd[1] / Ld)))
    strips = [(out_of[j], in_of[(j + 1) % n], j) for j in range(edges)]
    return entries, strips, perim[-1]


def extrude(mesh, al, frames, dists, rail, side, tile_u, tile_v, k_tile, cap_start, cap_end, section):
    """side: +1 right rail (as authored), -1 left rail (mirrored), 0 trackbed."""
    closed = side != 0
    entries, strips, _ = ring_layout(rail, closed)
    wz = rail["wz"] if side != 0 else [(w, z) for (w, z, _) in rail["wzm"]]
    modes = ["Track"] * len(wz) if side != 0 else [m for (_, _, m) in rail["wzm"]]
    sgn = -1.0 if side < 0 else 1.0
    base = len(mesh.pos)
    nent = len(entries)
    mesh.rings[section] = (base, nent, len(frames))
    for fr, d in zip(frames, dists):
        u_tex = (d - k_tile * tile_u) / tile_u
        for (j, n2, pv, d2) in entries:
            w, z = wz[j]
            X = place(fr, sgn * w, z, modes[j])
            if modes[j] == "Track":
                N = unit(add(mul(fr["R"], sgn * n2[0]), mul(fr["U"], n2[1])))
                dXdv = unit(add(mul(fr["R"], sgn * d2[0]), mul(fr["U"], d2[1])))
            else:
                N = unit(add(mul(fr["Rh"], n2[0]), mul(fr["U0"], n2[1])))
                dXdv = unit(add(mul(fr["Rh"], d2[0]), mul(fr["U0"], d2[1])))
            if side == 0:
                N = mul(N, -1.0)     # open polyline authored left->right: up = -(CCW outward)
            Tx = unit(sub(fr["T"], mul(N, dot(fr["T"], N))))
            bs = 1.0 if dot(cross(N, Tx), dXdv) >= 0 else -1.0
            mesh.pos.append(X)
            mesh.nrm.append(N)
            mesh.tan.append(Tx)
            mesh.bsign.append(bs)
            mesh.uv.append((u_tex, pv / tile_v))
    mirrored = side < 0
    trackbed = side == 0
    for i in range(len(frames) - 1):
        r0, r1 = base + i * nent, base + (i + 1) * nent
        for (eo, ei, j) in strips:
            a, b, c, d = r0 + eo, r0 + ei, r1 + ei, r1 + eo
            if mirrored or trackbed:
                tris = [(a, b, c), (a, c, d)]
            else:
                tris = [(a, c, b), (a, d, c)]
            for t in tris:
                mesh.idx.append(t)
                mesh.section.append(section if not rail.get("region") else (section, rail["region"][j]))
                mesh.intended.append(unit(add(add(mesh.nrm[t[0]], mesh.nrm[t[1]]), mesh.nrm[t[2]])))
    if closed:
        tri2d = ear_clip([(p[0], p[1]) for p in rail["uv"]])
        for (fr, want_dir, make) in ((frames[0], -1.0, cap_start), (frames[-1], 1.0, cap_end)):
            if not make:
                continue
            N = mul(fr["T"], want_dir)
            cb = len(mesh.pos)
            for (w, z) in wz:
                mesh.pos.append(place(fr, sgn * w, z))
                mesh.nrm.append(N)
                Tx = unit(mul(fr["R"], sgn))          # texture u follows authored w, mirrored with the rail
                mesh.tan.append(Tx)
                mesh.bsign.append(1.0 if dot(cross(N, Tx), fr["U"]) >= 0 else -1.0)   # texture v follows U
                mesh.uv.append((w / tile_v, z / tile_v))
            # CCW (unmirrored) triangles face -T; flip for +T or for the mirrored rail
            flip = (want_dir > 0) != mirrored
            for (p, q, r) in tri2d:
                t = (cb + p, cb + r, cb + q) if flip else (cb + p, cb + q, cb + r)
                mesh.idx.append(t)
                mesh.section.append((section, 1))
                mesh.intended.append(N)


def ear_clip(pts):
    idx = list(range(len(pts)))
    tris = []

    def is_convex(a, b, c):
        return (pts[b][0] - pts[a][0]) * (pts[c][1] - pts[a][1]) - (pts[b][1] - pts[a][1]) * (pts[c][0] - pts[a][0]) > 0

    def inside(p, a, b, c):
        def s(p1, p2, p3):
            return (p1[0] - p3[0]) * (p2[1] - p3[1]) - (p2[0] - p3[0]) * (p1[1] - p3[1])
        d1, d2, d3 = s(p, a, b), s(p, b, c), s(p, c, a)
        return not ((d1 < 0 or d2 < 0 or d3 < 0) and (d1 > 0 or d2 > 0 or d3 > 0))

    guard = 0
    while len(idx) > 3 and guard < 10000:
        guard += 1
        for k in range(len(idx)):
            a, b, c = idx[k - 1], idx[k], idx[(k + 1) % len(idx)]
            if not is_convex(a, b, c):
                continue
            if any(inside(pts[m], pts[a], pts[b], pts[c]) for m in idx if m not in (a, b, c)):
                continue
            tris.append((a, b, c))
            idx.pop(k)
            break
    tris.append(tuple(idx))
    return tris


def chunk_origin(fr, grid=1.0):
    return tuple(round(c / grid) * grid for c in fr["C"])


def build_chunk(al, sa, sb, rail, bed, eps=0.001, ang=math.radians(1.0), dmax=8.0, dmin=0.05,
                tile_u=2.0, tile_v=0.5, first=False, last=False):
    cross_pts = [(w, z, "Track") for (w, z) in rail["wz"]] + \
                [(-w, z, "Track") for (w, z) in rail["wz"]] + list(bed["wzm"])
    stations, stats = sample_range(al, sa, sb, cross_pts, eps, ang, dmax, dmin)
    frames = [al.frame(s) for s in stations]          # canonical side: After everywhere
    dists = [al.distance(s) for s in stations]
    k_tile = math.floor(al.distance(sa) / tile_u)
    mesh = Mesh(chunk_origin(frames[0]))
    extrude(mesh, al, frames, dists, rail, +1, tile_u, tile_v, k_tile, first, last, "RailR")
    extrude(mesh, al, frames, dists, rail, -1, tile_u, tile_v, k_tile, first, last, "RailL")
    extrude(mesh, al, frames, dists, bed, 0, tile_u, tile_v, k_tile, False, False, "Bed")
    return mesh, stations, stats, cross_pts


def mesh_hash(mesh):
    h = hashlib.sha256()
    for p in mesh.pos:
        h.update(struct.pack("<3f", *(f32(c - o) for c, o in zip(p, mesh.origin))))
    for n in mesh.nrm:
        h.update(struct.pack("<3f", *n))
    for uv in mesh.uv:
        h.update(struct.pack("<2f", *uv))
    for t in mesh.idx:
        h.update(struct.pack("<3I", *t))
    return h.hexdigest()[:16]


# ------------------------------------------------------ sleepers (RR-SLEEPER)
def sleeper_indices(al, d0, spacing, Da, Db, closed_end):
    """Half-open ownership [Da, Db) on the grid d_k = d0 + k*spacing; the
    final chunk is closed at the alignment end. Same predicate on both sides."""
    k = max(0, math.ceil((Da - d0) / spacing))
    while k > 0 and d0 + (k - 1) * spacing >= Da:
        k -= 1
    while d0 + k * spacing < Da:
        k += 1
    out = []
    while True:
        dk = d0 + k * spacing
        if dk < Db or (closed_end and dk <= Db):
            out.append(k)
            k += 1
        else:
            break
    return out


def chunk_boundaries(al, length, snap=0.05):
    bps = al.breakpoints()
    b = [0.0]
    s = length
    while s < al.L - 1e-9:
        near = sorted((abs(p - s), p) for p in bps if abs(p - s) <= snap)   # nearest, then lower
        b.append(near[0][1] if near else s)
        s += length
    if al.L - b[-1] < snap and len(b) > 1:
        b[-1] = al.L
    else:
        b.append(al.L)
    return b


# =========================================================================
def main():
    print("RailwayRendering 004.1 reference (SYNTHETIC data only)")
    al = synthetic_alignment()
    al_low = synthetic_alignment(pivot="LowRail")
    print(f"alignment L = {al.L:.6f} m, d(L) = {al.distance(al.L):.9f} m, breakpoints = {len(al.breakpoints())}")

    print("\nRR-M-PROFILE  rail profile compilation and validation")
    errs = validate_profile(SYNTHETIC_RAIL_A, al.d_g)
    check(errs == [], "RR-M-PROFILE-01 synthetic rail A is valid", str(errs))
    rail = compile_rail(SYNTHETIC_RAIL_A, al)
    area = polygon_area([(p[0], p[1]) for p in SYNTHETIC_RAIL_A])
    print(f"  area = {area * 1e4:.4f} cm^2, origin lateral w0 = {rail['w0']:.9f} m, e/2 = {al.e / 2:.6f} m")
    check(abs(2 * rail["w0"] - al.e) < 0.002, "RR-M-PROFILE-02 |2 w0 - e| < 2 mm (gauge/cant width consistency)",
          f"{(2 * rail['w0'] - al.e) * 1000:.4f} mm")
    bad = {
        "TooFewVertices": SYNTHETIC_RAIL_A[:2],
        "NotCounterClockwise": list(reversed(SYNTHETIC_RAIL_A)),
        "SelfIntersection": SYNTHETIC_RAIL_A[:5] + [SYNTHETIC_RAIL_A[11]] + SYNTHETIC_RAIL_A[6:11] + [SYNTHETIC_RAIL_A[5]] + SYNTHETIC_RAIL_A[12:],
        "DegenerateEdge": SYNTHETIC_RAIL_A[:3] + [SYNTHETIC_RAIL_A[2]] + SYNTHETIC_RAIL_A[3:],
        "NonFinite": [(float("nan"), 0, "H", 1)] + SYNTHETIC_RAIL_A[1:],
    }
    for code, prof in bad.items():
        e = validate_profile(prof, al.d_g)
        check(code in e, f"RR-M-PROFILE-03 rejects {code}", str(e))
    check("NoGaugeFaceAtMeasurementDepth" in validate_profile(SYNTHETIC_RAIL_A, 0.5),
          "RR-M-PROFILE-04 rejects missing gauge face at d_G")

    print("\nRR-M-PLACE  rail placement in the canted frame")
    worst_gauge, worst_cant, worst_low = 0.0, 0.0, 0.0
    for s in [i * al.L / 400 for i in range(401)]:
        fr = al.frame(s)
        # gauge face points at depth d_G must be exactly G apart along R
        # rendered gauge-face points (from the compiled, inclined, mirrored outline) versus
        # RailwayTrack's gauge point definition C -/+ (G/2) R - d_G U (COORDINATE_SYSTEM 7.4)
        wz_r = rail["wz"]
        gr = place(fr, gauge_face_u(wz_r, al.d_g), -al.d_g)
        gl = place(fr, -gauge_face_u(wz_r, al.d_g), -al.d_g)
        tr = sub(add(fr["C"], mul(fr["R"], al.gauge / 2)), mul(fr["U"], al.d_g))
        tl = sub(sub(fr["C"], mul(fr["R"], al.gauge / 2)), mul(fr["U"], al.d_g))
        worst_gauge = max(worst_gauge, norm(sub(gr, tr)), norm(sub(gl, tl)))
        lo, ro = place(fr, -rail["w0"], 0.0), place(fr, rail["w0"], 0.0)
        worst_cant = max(worst_cant, abs(dot(sub(lo, ro), fr["U0"]) - (2 * rail["w0"] / al.e) * fr["h"]))
        fl = al_low.frame(s)
        if abs(fl["h"]) > 1e-9:
            low = place(fl, rail["w0"], 0.0) if fl["h"] > 0 else place(fl, -rail["w0"], 0.0)
            worst_low = max(worst_low, abs(dot(sub(low, fl["P"]), fl["U0"])))
    check(worst_gauge < 1e-12, "RR-M-PLACE-01 rendered gauge faces at d_G coincide with RailwayTrack gauge points C -/+ (G/2)R - d_G U", f"{worst_gauge:.3e} m")
    check(worst_cant < 1e-12, "RR-M-PLACE-02 rail-top height difference = (2 w0/e) h, cant applied once",
          f"{worst_cant:.3e} m")
    lim = abs(rail["w0"] - al.e / 2) * math.sin(math.asin(0.055 / al.e)) + 1e-12
    check(worst_low <= lim, "RR-M-PLACE-03 LowRail: low rail top on profile line within (w0-e/2) sin(phi)",
          f"{worst_low:.3e} m <= {lim:.3e} m")

    print("\nRR-M-SAMPLE  adaptive sampling")
    bed = {"wzm": SYNTHETIC_BED_A, "flags": ["H"] * len(SYNTHETIC_BED_A)}
    cross_pts = [(w, z, "Track") for (w, z) in rail["wz"]] + [(-w, z, "Track") for (w, z) in rail["wz"]] + SYNTHETIC_BED_A
    for eps in (0.001, 0.005, 0.02):
        st, stats = sample_range(al, 0.0, al.L, cross_pts, eps, math.radians(1.0), 8.0, 0.05)
        err = dense_error(al, st, cross_pts)
        bps = al.breakpoints()
        has_all = all(any(abs(b - s) == 0.0 for s in st) for b in bps)
        check(err <= eps and has_all and stats["tolerance_not_met"] == 0,
              f"RR-M-SAMPLE-01 eps={eps * 1000:g} mm: {len(st)} stations, dense max error {err * 1000:.4f} mm, all breakpoints exact")
    st_c, _ = sample_range(al, 0.0, al.L, [(0.0, 0.0, "Track")], 0.001, 10.0, 8.0, 0.05)
    err_c = dense_error(al, st_c, cross_pts)
    print(f"  centreline-only sampling at 1 mm: {len(st_c)} stations, offset-point error {err_c * 1000:.4f} mm "
          f"(shows why offset-aware refinement is required)")
    check(err_c > 0.001, "RR-M-SAMPLE-02 centreline-only bound under-samples offset cross-section points")
    straight = Alignment([(1000.0, 0, 0)], [(0, 0, 0), (1000, 0, 0)], [(0, 0), (1000, 0)], 1.0, 1.05, 0.014)
    st_s, _ = sample_range(straight, 0.0, 1000.0, cross_pts, 0.001, math.radians(1.0), 8.0, 0.05)
    check(len(st_s) == 126, "RR-M-SAMPLE-03 1 km level straight uses max spacing only", f"{len(st_s)} stations")

    print("\nRR-M-MESH  vertex, index, winding, normal, tangent, UV")
    bounds = chunk_boundaries(al, 100.0)
    meshes = []
    for ci, (a, b) in enumerate(zip(bounds, bounds[1:])):
        m, st, _, _ = build_chunk(al, a, b, rail, bed, first=ci == 0, last=ci == len(bounds) - 2)
        meshes.append((m, st))
    total_v = sum(len(m.pos) for m, _ in meshes)
    total_t = sum(len(m.idx) for m, _ in meshes)
    print(f"  chunks {len(meshes)} (bounds {', '.join(f'{b:g}' for b in bounds)}), vertices {total_v}, triangles {total_t}")
    worst_wind, bad_idx, degenerate = 1.0, 0, 0
    for m, _ in meshes:
        for t, want in zip(m.idx, m.intended):
            if max(t) >= len(m.pos) or min(t) < 0:
                bad_idx += 1
                continue
            p0, p1, p2 = (m.pos[i] for i in t)
            n = ue_triangle_normal(p0, p1, p2)
            if norm(cross(sub(p1, p0), sub(p2, p0))) < 1e-14:
                degenerate += 1
                continue
            worst_wind = min(worst_wind, dot(n, want))
    check(bad_idx == 0 and degenerate == 0, "RR-M-MESH-01 indices in range, no degenerate triangles",
          f"bad {bad_idx}, degenerate {degenerate}")
    check(worst_wind > 0.5, "RR-M-MESH-02 every triangle front face (Cross(P2-P0,P1-P0)) agrees with intended normal",
          f"min dot {worst_wind:.6f}")
    unit_err = max(abs(norm(n) - 1) for m, _ in meshes for n in m.nrm)
    orth = max(abs(dot(n, t)) for m, _ in meshes for n, t in zip(m.nrm, m.tan))
    check(unit_err < 1e-12 and orth < 1e-12, "RR-M-MESH-03 unit normals, tangent orthogonal to normal",
          f"{unit_err:.2e}, {orth:.2e}")
    # binormal sign consistency per rail side: mirrored rail must use the opposite sign
    m0 = meshes[1][0]
    br, nr, rr = m0.rings["RailR"]
    bl, nl, rl = m0.rings["RailL"]
    right_signs = {m0.bsign[br + i] for i in range(nr * rr)}
    left_signs = {m0.bsign[bl + i] for i in range(nl * rl)}
    check(right_signs == {-1.0} and left_signs == {1.0},
          "RR-M-MESH-04 binormal sign constant per rail: -1 authored right rail, +1 mirrored left rail",
          f"right {sorted(right_signs)}, left {sorted(left_signs)}")
    # analytic vertex normal vs finite-difference surface normal on canted, pitched clothoid
    worst_n, worst_ratio = 0.0, 0.0
    for s in (45.0, 60.0, 95.0, 135.0, 180.0, 250.0):
        fc = al.frame(s)
        h, hp = al.cant_at(s)
        omega_t = abs(fc["kappa"] * math.sin(math.atan(fc["g"])) - hp / math.sqrt(al.e ** 2 - h * h))
        for j, (w, z) in enumerate(rail["wz"]):
            if SYNTHETIC_RAIL_A[j][2] != "H":
                continue
            jn = (j + 1) % len(rail["wz"])
            w1, z1 = rail["wz"][jn]
            wm, zm = 0.5 * (w + w1), 0.5 * (z + z1)
            ds = 1e-4
            fa, fb = al.frame(s - ds), al.frame(s + ds)
            Xs = sub(place(fb, wm, zm), place(fa, wm, zm))
            Xt = sub(place(fc, w1, z1), place(fc, w, z))
            n_true = unit(cross(Xt, Xs))
            du, dv = w1 - w, z1 - z
            L = math.hypot(du, dv)
            n_an = unit(add(mul(fc["R"], dv / L), mul(fc["U"], -du / L)))
            a_err = angle(n_true, n_an)
            bound = math.atan(omega_t * math.hypot(wm, zm) / (1 - abs(fc["kappa"] * wm))) + 1e-7
            worst_n = max(worst_n, a_err)
            worst_ratio = max(worst_ratio, a_err / bound)
    check(worst_ratio <= 1.01 and worst_n < math.radians(0.1),
          "RR-M-MESH-05 analytic cross-section normal matches first-order twist prediction atan(|w.T| r/(1-|k|w)) and < 0.1 deg",
          f"max {math.degrees(worst_n):.5f} deg, max error/bound {worst_ratio:.3f}")

    print("\nRR-M-SEAM  chunk seams")
    worst_pos, worst_world, worst_nrm, worst_uv = 0.0, 0.0, 0.0, 0.0
    for (ma, sta), (mb, stb) in zip(meshes, meshes[1:]):
        for sec in ("RailR", "RailL", "Bed"):
            ba, na, ra = ma.rings[sec]
            bb, nb, _ = mb.rings[sec]
            for k in range(na):
                ia, ib = ba + (ra - 1) * na + k, bb + k
                worst_pos = max(worst_pos, norm(sub(ma.pos[ia], mb.pos[ib])))
                wa = tuple(f32(c - o) + o for c, o in zip(ma.pos[ia], ma.origin))
                wb = tuple(f32(c - o) + o for c, o in zip(mb.pos[ib], mb.origin))
                worst_world = max(worst_world, norm(sub(wa, wb)))
                worst_nrm = max(worst_nrm, angle(ma.nrm[ia], mb.nrm[ib]))
                fa_, fb_ = f32(ma.uv[ia][0]), f32(mb.uv[ib][0])
                worst_uv = max(worst_uv, abs((fa_ - math.floor(fa_)) - (fb_ - math.floor(fb_))))
    check(worst_pos == 0.0 and worst_nrm == 0.0, "RR-M-SEAM-01 seam rings of both rails and trackbed bit-identical in double (canonical After side)",
          f"pos {worst_pos:.1e} m, normal {worst_nrm:.1e} rad")
    check(worst_world < 2e-5, "RR-M-SEAM-02 float32 chunk-local seam mismatch after restoring origins",
          f"{worst_world:.3e} m")
    check(worst_uv < 1e-5, "RR-M-SEAM-03 UV u fractional parts continuous across seams", f"{worst_uv:.2e}")

    print("\nRR-M-CHUNK  chunk partition snapping")
    cb = chunk_boundaries(al, 70.02)          # nominal 70.02 m lies 0.02 m from the cant point at 70 m
    check(cb[1] == 70.0 and cb[-1] == al.L and all(a < b for a, b in zip(cb, cb[1:])),
          "RR-M-CHUNK-01 boundary snaps to the nearest breakpoint within 0.05 m; strictly increasing; ends at L",
          ", ".join(f"{b:g}" for b in cb))
    cb2 = chunk_boundaries(al, 145.0)         # nearest breakpoints 150 m and 170 m are farther than 0.05 m
    check(cb2[1] == 145.0, "RR-M-CHUNK-02 no breakpoint within snap distance keeps the nominal boundary")

    print("\nRR-M-LARGE  large route coordinates")
    far = synthetic_alignment(x0=98765.4, y0=-43210.9, z0=1234.0, psi0=2.1)
    fbounds = chunk_boundaries(far, 100.0)
    worst_local, worst_far_seam = 0.0, 0.0
    prev = None
    for ci, (a, b) in enumerate(zip(fbounds, fbounds[1:])):
        m, st, _, _ = build_chunk(far, a, b, compile_rail(SYNTHETIC_RAIL_A, far), bed)
        for p in m.pos:
            loc = tuple(f32(c - o) for c, o in zip(p, m.origin))
            worst_local = max(worst_local, norm(sub(add(loc, m.origin), p)))
        if prev is not None:
            pm, pst = prev
            nra = len(ring_layout(rail)[0])
            for k in range(nra):
                wa = tuple(f32(c - o) + o for c, o in zip(pm.pos[(len(pst) - 1) * nra + k], pm.origin))
                wb = tuple(f32(c - o) + o for c, o in zip(m.pos[k], m.origin))
                worst_far_seam = max(worst_far_seam, norm(sub(wa, wb)))
        prev = (m, st)
    naive = max(abs(f32(c) - c) for c in far.frame(far.L)["C"])
    check(worst_local < 2e-5 and worst_far_seam < 3e-5,
          "RR-M-LARGE-01 ~107 km from origin: chunk-local float32 error and seam mismatch",
          f"local {worst_local:.3e} m, seam {worst_far_seam:.3e} m, naive absolute float32 {naive:.3e} m")

    print("\nRR-M-SLEEPER  deterministic sleeper placement")
    sp = SYNTHETIC_SLEEPER["spacing"]
    dL = al.distance(al.L)
    reference = sleeper_indices(al, 0.0, sp, 0.0, dL, True)
    rng = random.Random(4001)
    ok = True
    for trial in range(200):
        cuts = sorted(rng.uniform(0, al.L) for _ in range(rng.randint(1, 12)))
        if trial == 0:
            # adversarial: chunk boundaries exactly on sleeper stations
            cuts = sorted(al.station(k * sp) for k in (7, 77, 177, 300))
        bnd = [0.0] + cuts + [al.L]
        got = []
        for ci, (a, b) in enumerate(zip(bnd, bnd[1:])):
            got += sleeper_indices(al, 0.0, sp, al.distance(a), al.distance(b), ci == len(bnd) - 2)
        ok &= got == reference
    check(ok, "RR-M-SLEEPER-01 200 random + adversarial partitions: identical set, no duplicates, no gaps",
          f"{len(reference)} sleepers over d(L) = {dL:.6f} m")
    centres = []
    H_seat = -min(v for _, v in rail["wz"]) + SYNTHETIC_PAD
    for k in reference:
        s = al.station(k * sp)
        fr = al.frame(s)
        centres.append(add(fr["C"], mul(fr["U"], -H_seat)))
    gaps = [norm(sub(b, a)) for a, b in zip(centres, centres[1:])]
    print(f"  centre chord spacing min {min(gaps):.9f} m, max {max(gaps):.9f} m, nominal {sp} m")
    check(max(abs(g - sp) for g in gaps[:-1]) < 2e-4,
          "RR-M-SLEEPER-02 chord spacing of sleeper-top centres within 0.2 mm of nominal (curvature, cant, seat depth)")
    s_grid = [k * sp for k in range(int(al.L / sp) + 1)]
    diff = max(abs(al.distance(s) - s) for s in s_grid)
    print(f"  horizontal-station grid would drift by up to {diff * 1000:.3f} mm in 3D over this alignment")

    print("\nRR-M-BED  trackbed anchoring under cant")
    fr = al.frame(95.0)   # full cant on the arc
    lt, rt = place(fr, -2.30, -0.60, "Level"), place(fr, 2.30, -0.60, "Level")
    ls, rs = place(fr, -1.50, -0.105, "Track"), place(fr, 1.50, -0.105, "Track")
    check(abs(dot(sub(lt, rt), fr["U0"])) < 1e-12, "RR-M-BED-01 level-attached toes stay level across the track")
    check(abs(dot(sub(ls, rs), fr["U0"]) - 3.0 * math.sin(fr["phi"])) < 1e-12,
          "RR-M-BED-02 track-attached shoulders follow the cant (3.0 m * sin(phi))")
    rh = add(mul(fr["R"], math.cos(fr["phi"])), mul(fr["U"], math.sin(fr["phi"])))
    u0 = add(mul(fr["R"], -math.sin(fr["phi"])), mul(fr["U"], math.cos(fr["phi"])))
    check(norm(sub(rh, fr["Rh"])) < 1e-15 and norm(sub(u0, fr["U0"])) < 1e-15,
          "RR-M-BED-03 uncanted basis recovered from (R, U, phi) without re-deriving geometry")

    print("\nRR-M-DET  determinism and LOD")
    h1 = [mesh_hash(m) for m, _ in meshes]
    h2 = [mesh_hash(build_chunk(al, a, b, rail, bed, first=ci == 0, last=ci == len(bounds) - 2)[0])
          for ci, (a, b) in enumerate(zip(bounds, bounds[1:]))]
    check(h1 == h2, "RR-M-DET-01 identical float32 buffer hashes on regeneration", h1[0])
    rail1 = compile_rail(SYNTHETIC_RAIL_A_LOD1, al)
    m1, st1, _, _ = build_chunk(al, 100.0, 200.0, rail1, bed, eps=0.004, ang=math.radians(3.0))
    m0b, st0b, _, _ = build_chunk(al, 100.0, 200.0, rail, bed)
    print(f"  chunk 100-200 m: LOD0 {len(m0b.pos)} vertices / {len(m0b.idx)} triangles, "
          f"LOD1 {len(m1.pos)} vertices / {len(m1.idx)} triangles, stations {len(st0b)} -> {len(st1)}")
    check(len(m1.pos) < len(m0b.pos), "RR-M-LOD-01 LOD1 reduces vertex count")

    print("\nRR-M-RAILLEN  per-rail length versus reference distance")
    st, _ = sample_range(al, 0.0, al.L, cross_pts, 0.001, math.radians(1.0), 8.0, 0.05)
    frs = [al.frame(s) for s in st]
    lenL = sum(norm(sub(place(b, -rail["w0"], 0), place(a, -rail["w0"], 0))) for a, b in zip(frs, frs[1:]))
    lenR = sum(norm(sub(place(b, rail["w0"], 0), place(a, rail["w0"], 0))) for a, b in zip(frs, frs[1:]))
    print(f"  d(L) {dL:.6f} m, left rail {lenL:.6f} m, right rail {lenR:.6f} m")
    check(lenL != lenR, "RR-M-RAILLEN-01 rail lengths differ from d and each other in curves (UV stretch bound |kappa| w)")

    print()
    if FAILURES:
        print(f"{len(FAILURES)} FAILED: {FAILURES}")
        return 1
    print("ALL CHECKS PASSED")
    return 0


if __name__ == "__main__":
    sys.exit(main())
