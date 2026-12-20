#!/usr/bin/env python3
"""
REFERENCE PROTOTYPE - NOT PRODUCTION CODE.

Isolated mathematical reference for the Build 004.4 architecture extension
"custom rail meshes" (Docs/RailwayRendering/CUSTOM_RAIL_MESH_DEFORMATION.md).
Standard library only. Every mesh, profile, gauge, cant width and tile length
below is SYNTHETIC test data. No real rail profile is represented.

It imports the Build 004.1 prototype rendering_reference.py read-only for the
synthetic alignment, the profile compiler (inclination, gauge face), the
procedural extruder and the adaptive sampler, so that the custom-mesh path can
be compared with the procedural path on identical frames.

What it checks (test ids RR-M-CM-*, VALIDATION_AND_TESTS.md section 3a):
  - editor conversion contract: axis mapping, seam loops, validation codes
  - gauge anchoring derived from a mesh slice
  - exact vertex deformation against closed-form references (straight, grade,
    arc, cant) and dense tessellation error on clothoids, vertical curves and
    cant ramps after runtime slab slicing
  - analytic Jacobian (inverse transpose) normals against finite differences
  - tangents, binormal signs, winding, mirrored left rail
  - segment repetition (exact clip, stretch to fit), global phase
  - chunk seams and segment boundaries: bit-identical rings, watertightness
  - deterministic regeneration, large coordinates, inner/outer rail stretch
  - equivalence with the procedural extrusion for a profile-derived prism

Run:  python custom_mesh_reference.py      (exit code 0 = all checks passed)
"""
from __future__ import annotations

import hashlib
import math
import os
import random
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import rendering_reference as rr  # noqa: E402  (read-only reuse)
from rendering_reference import (  # noqa: E402
    add, sub, mul, dot, cross, norm, unit, angle, f32, ue_triangle_normal,
    incline, gauge_face_u, place, sample_range, ring_layout, Mesh, extrude,
    compile_rail, chunk_boundaries, ear_clip, chunk_origin, Alignment,
    synthetic_alignment, SYNTHETIC_RAIL_A, SYNTHETIC_INCLINATION, SYNTHETIC_PAD,
)

FAILURES: list[str] = []
ZAX = (0.0, 0.0, 1.0)
XI_EPS = 1e-9          # m, plane coincidence with a segment end (normative)
SNAP = 1e-7            # m, plane snapping onto an existing source slice (normative)
SEAM_TOL = 1e-5        # m, seam loop tolerance (default setting)


def check(cond: bool, label: str, detail: str = "") -> None:
    status = "PASS" if cond else "FAIL"
    print(f"  [{status}] {label}" + (f"  ({detail})" if detail else ""))
    if not cond:
        FAILURES.append(label)


# ============================================================ source meshes
class SrcMesh:
    """Rail-local source mesh after editor conversion. Axes: xi along the
    track (+forward), u lateral (+ field side of the authored RIGHT rail),
    v up; metres; origin = running-surface reference point at segment start.
    Wedge list as in Unreal render data: one vertex per distinct attribute set."""

    def __init__(self, length):
        self.L = length
        self.pos, self.nrm, self.tan, self.bs, self.uv, self.col = [], [], [], [], [], []
        self.tris, self.slot = [], []
        self.slot_names = []

    def add_vertex(self, p, n, t, b, uv, c):
        self.pos.append(p); self.nrm.append(n); self.tan.append(t)
        self.bs.append(b); self.uv.append(uv); self.col.append(c)
        return len(self.pos) - 1


def prism_mesh(profile, slices, tile_u=1.0, tile_v=0.5, scale_fn=None, slot_of_region=None):
    """SYNTHETIC test mesh: straight prism of a 2D profile [(u, v, 'H'|'S', region)],
    slices = sorted xi values incl. 0 and L. scale_fn(xi) -> (f, f') scales u
    (tapered feature with longitudinal normal components; f(0)=f(L)=1)."""
    L = slices[-1]
    m = SrcMesh(L)
    rail = {"uv": [(p[0], p[1]) for p in profile], "flags": [p[2] for p in profile],
            "region": [p[3] for p in profile]}
    entries, strips, perim = ring_layout(rail, True)
    pts = rail["uv"]
    nreg = max(rail["region"]) + 1
    m.slot_names = [f"Region{r}" for r in range(nreg)]
    rings = []
    for xi in slices:
        f, fp = scale_fn(xi) if scale_fn else (1.0, 0.0)
        ring = []
        for (j, n2, pv, d2) in entries:
            u, v = pts[j]
            # outward normal of the (possibly tapered) surface S(xi, t) = (xi, f(xi) u(t), v(t)):
            # proportional to (-f' u n_u, n_u, f n_v) with the 2D outward edge normal (n_u, n_v)
            n_loc = unit((-fp * u * n2[0], n2[0], f * n2[1])) if scale_fn else (0.0, n2[0], n2[1])
            tan = (1.0, 0.0, 0.0)
            bdir = (0.0, d2[0], d2[1])
            bsg = 1.0 if dot(cross(n_loc, tan), bdir) >= 0 else -1.0
            col = (float(rail["region"][j]), xi / L, 0.5, 1.0)
            ring.append(m.add_vertex((xi, f * u, v), n_loc, tan, bsg, (xi / tile_u, pv / tile_v), col))
        rings.append(ring)
    for i in range(len(slices) - 1):
        r0, r1 = rings[i], rings[i + 1]
        for (eo, ei, j) in strips:
            a, b, c, d = r0[eo], r0[ei], r1[ei], r1[eo]
            reg = rail["region"][j]
            for t in ((a, c, b), (a, d, c)):       # authored right rail winding (MATHEMATICS 5.4)
                m.tris.append(t)
                m.slot.append(slot_of_region[reg] if slot_of_region else reg)
    return m


SYNTH_BOX = [(0.025, -0.100, "H", 0), (0.025, 0.000, "H", 0), (-0.025, 0.000, "H", 0), (-0.025, -0.100, "H", 0)]


def taper(L, amp=0.15):
    def f(xi):
        s = math.sin(math.pi * xi / L)
        return 1.0 + amp * s * s, amp * 2.0 * s * math.cos(math.pi * xi / L) * math.pi / L
    return f


# ======================================================= editor conversion
def axis_matrix(longitudinal, lateral, vertical):
    """Signed source axes ('+X', '-Y', ...) -> 3x3 matrix mapping source to (xi, u, v)."""
    def vec(a):
        k = "XYZ".index(a[1])
        v = [0.0, 0.0, 0.0]
        v[k] = 1.0 if a[0] == "+" else -1.0
        return v
    return [vec(longitudinal), vec(lateral), vec(vertical)]


def det3(m):
    return (m[0][0] * (m[1][1] * m[2][2] - m[1][2] * m[2][1]) - m[0][1] * (m[1][0] * m[2][2] - m[1][2] * m[2][0])
            + m[0][2] * (m[1][0] * m[2][1] - m[1][1] * m[2][0]))


def mat_apply(m, p):
    return (dot(m[0], p), dot(m[1], p), dot(m[2], p))


def convert_source(raw_pos, raw_nrm, raw_tan, raw_bs, uv, col, tris, slots, axes, cm_to_m=0.01,
                   reference_cm=(0.0, 0.0, 0.0)):
    """Emulates the editor conversion of a UE static mesh LOD (centimetres, source
    axes) into the rail-local source format (RR-D30). Mirrored mappings flip
    triangle winding and binormal signs so that the stored mesh is proper."""
    A = axis_matrix(*axes)
    dA = det3(A)
    out_tris = [(a, c, b) if dA < 0 else (a, b, c) for (a, b, c) in tris]
    pos = [mat_apply(A, mul(sub(p, reference_cm), cm_to_m)) for p in raw_pos]
    nrm = [unit(mat_apply(A, n)) for n in raw_nrm]   # A orthogonal: inverse transpose = A
    tan = [unit(mat_apply(A, t)) for t in raw_tan]
    bs = [b * (1.0 if dA > 0 else -1.0) for b in raw_bs]
    return pos, nrm, tan, bs, out_tris, dA


def slice_polygon_segments(m, xi_p):
    """Cross-section of the source mesh at the plane xi = xi_p as (u, v) segments.
    Vertices lying in the plane count as intersection points; segments shared
    by two triangles (an edge in the plane) are reported once."""
    segs = {}
    for (a, b, c) in m.tris:
        pts = []
        for (i, j) in ((a, b), (b, c), (c, a)):
            pi, pj = m.pos[i], m.pos[j]
            if pi[0] == xi_p:
                pts.append((pi[1], pi[2]))
            elif (pi[0] - xi_p) * (pj[0] - xi_p) < 0:
                t = (xi_p - pi[0]) / (pj[0] - pi[0])
                pts.append((pi[1] + t * (pj[1] - pi[1]), pi[2] + t * (pj[2] - pi[2])))
        pts = sorted(set(pts))
        if len(pts) == 2:
            segs[tuple(pts)] = True
    return list(segs)


def vertical_hits(segs, u_c):
    """v values where the slice polygon crosses the vertical line u = u_c."""
    hits = []
    for (p0, p1) in segs:
        if (p0[0] - u_c) * (p1[0] - u_c) <= 0 and p0[0] != p1[0]:
            t = (u_c - p0[0]) / (p1[0] - p0[0])
            hits.append(p0[1] + t * (p1[1] - p0[1]))
    return hits


def detect_reference_point(m, depth=0.014, slice_frac=0.5):
    """Detect reference point (CUSTOM_RAIL_MESH_AUTHORING 3.2): head centre line at the
    reference depth below the slice top, crown height on that line. Profile convention:
    the origin is the running-surface point on the crown (DATA_DEFINITIONS 3)."""
    segs = slice_polygon_segments(m, slice_frac * m.L)
    vtop = max(max(p0[1], p1[1]) for p0, p1 in segs)
    line = vtop - depth
    us = []
    for (p0, p1) in segs:
        if (p0[1] - line) * (p1[1] - line) <= 0 and p0[1] != p1[1]:
            t = (line - p0[1]) / (p1[1] - p0[1])
            us.append(p0[0] + t * (p1[0] - p0[0]))
    u_c = 0.5 * (min(us) + max(us))
    return u_c, max(vertical_hits(segs, u_c))


def compile_rail_mesh(m, al, beta=SYNTHETIC_INCLINATION, pad=SYNTHETIC_PAD, gauge_slice=0.5,
                      seam_tol=SEAM_TOL, uv_mode="Imported"):
    """Editor conversion validation + derived installation (RR-D23, RR-D34).
    Returns (errors, warnings, compiled dict)."""
    errs, warns = [], []
    L = m.L
    if not (math.isfinite(L) and L >= 0.05):
        return ["SegmentLengthInvalid"], warns, None
    for p in m.pos + m.nrm + m.tan:
        if not all(math.isfinite(c) for c in p):
            return ["NonFinite"], warns, None
    lo = min(p[0] for p in m.pos)
    hi = max(p[0] for p in m.pos)
    if lo < -seam_tol or hi > L + seam_tol:
        errs.append("VertexOutsideSegment")
    if abs(hi - lo - L) > seam_tol:
        errs.append("SegmentLengthMismatch")
    for (a, b, c) in m.tris:
        xs = (m.pos[a][0], m.pos[b][0], m.pos[c][0])
        if all(abs(x) <= seam_tol for x in xs) or all(abs(x - L) <= seam_tol for x in xs):
            errs.append("FaceInSeamPlane")
            break
    for (a, b, c) in m.tris:
        pa, pb, pc = m.pos[a], m.pos[b], m.pos[c]
        if norm(cross(sub(pb, pa), sub(pc, pa))) < 2e-12:
            errs.append("DegenerateTriangle")
            break
        nt = ue_triangle_normal(pa, pb, pc)
        if dot(nt, add(add(m.nrm[a], m.nrm[b]), m.nrm[c])) <= 0:
            errs.append("WindingNormalMismatch")
            break
    # seam contract: start loop (xi = 0) and end loop (xi = L) carry identical wedges
    start = [i for i, p in enumerate(m.pos) if abs(p[0]) <= seam_tol]
    end = [i for i, p in enumerate(m.pos) if abs(p[0] - L) <= seam_tol]
    n_u = None
    def qkey(i):
        return (round(m.pos[i][1] / seam_tol), round(m.pos[i][2] / seam_tol))
    if len(start) != len(end) or not start or sorted(map(qkey, start)) != sorted(map(qkey, end)):
        errs.append("SeamPositionMismatch")
    else:
        used = set()
        spans = []
        for i in start:
            best = None
            for j in end:
                if j in used:
                    continue
                dp = math.hypot(m.pos[j][1] - m.pos[i][1], m.pos[j][2] - m.pos[i][2])
                if dp <= seam_tol and angle(m.nrm[i], m.nrm[j]) <= math.radians(1.0) \
                        and abs(m.uv[j][1] - m.uv[i][1]) <= 1e-4:
                    best = j
                    break
            if best is None:
                pos_ok = any(math.hypot(m.pos[j][1] - m.pos[i][1], m.pos[j][2] - m.pos[i][2]) <= seam_tol for j in end)
                code = "SeamNormalOrUvMismatch" if pos_ok else "SeamPositionMismatch"
                if code not in errs:
                    errs.append(code)
                continue
            used.add(best)
            spans.append(m.uv[best][0] - m.uv[i][0])
        # material per boundary: the slot set of triangles touching each loop must match
        def loop_slots(ids):
            s = set(ids)
            return sorted({m.slot[t] for t, tri in enumerate(m.tris) if sum(v in s for v in tri) >= 2})
        if not errs and loop_slots(start) != loop_slots(end):
            errs.append("SeamMaterialMismatch")
        if spans and uv_mode == "Imported":
            n_u = round(spans[0])
            if any(abs(sp - n_u) > 1e-4 for sp in spans):
                errs.append("SeamUvSpanNotInteger")
    # gauge face from a reference slice, inclined (MATHEMATICS 2.4 applied to the slice)
    segs = slice_polygon_segments(m, gauge_slice * L)
    vline = -al.d_g
    c, s = math.cos(beta), math.sin(beta)
    ug = None
    for (p0, p1) in segs:
        q0 = (p0[0] * c - p0[1] * s, p0[0] * s + p0[1] * c)
        q1 = (p1[0] * c - p1[1] * s, p1[0] * s + p1[1] * c)
        if (q0[1] - vline) * (q1[1] - vline) <= 0 and q0[1] != q1[1]:
            t = (vline - q0[1]) / (q1[1] - q0[1])
            uu = q0[0] + t * (q1[0] - q0[0])
            ug = uu if ug is None else min(ug, uu)
    if ug is None:
        errs.append("NoGaugeFaceAtMeasurementDepth")
        return errs, warns, None
    w0 = al.gauge / 2 - ug
    vmin = min(p[1] * s + p[2] * c for p in m.pos)
    us = [p[1] for p in m.pos]
    vs = [p[2] for p in m.pos]
    bbox = (min(us), max(us), min(vs), max(vs))
    if abs(2 * w0 - al.e) > 0.002:
        warns.append("RailWidthMismatch")
    comp = {"L": L, "w0": w0, "beta": beta, "H_seat": -vmin + pad, "bbox": bbox, "n_u": n_u,
            "start": start, "end": end, "ug": ug}
    if errs:
        return errs, warns, None
    # canonicalize the end loop onto the start loop (RR-D34): identical (u, v) and attributes
    for i in start:
        for j in end:
            if math.hypot(m.pos[j][1] - m.pos[i][1], m.pos[j][2] - m.pos[i][2]) <= seam_tol \
                    and angle(m.nrm[i], m.nrm[j]) <= math.radians(1.0):
                m.pos[j] = (L, m.pos[i][1], m.pos[i][2])
                m.nrm[j], m.tan[j], m.bs[j] = m.nrm[i], m.tan[i], m.bs[i]
                m.uv[j] = (m.uv[i][0] + (n_u or 0), m.uv[i][1])
                # vertex colours are not part of the seam contract (a longitudinal colour ramp is
                # allowed); they are kept as authored, so the seam may carry a colour discontinuity
        m.pos[i] = (0.0, m.pos[i][1], m.pos[i][2])
    return errs, warns, comp


# =============================================================== track side
class Track:
    """Frame, rate and distance queries with a per-station cache. Rates follow
    RailwayTrack MATHEMATICS 8: omega = psi' Z - theta' Rh - phi' T."""

    def __init__(self, al: Alignment):
        self.al = al
        self.cache = {}
        self.dcache = {}

    def cant_rate_after(self, s):
        c = self.al.cant
        for (sa, ha), (sb, hb) in zip(c, c[1:]):
            if sa <= s < sb:
                return (hb - ha) / (sb - sa)
        return 0.0

    def eval(self, s):
        e = self.cache.get(s)
        if e is not None:
            return e
        al = self.al
        fr = al.frame(s, "After")
        _, g, gp, _ = al.profile(s, "After")
        hp = self.cant_rate_after(s)
        thp = gp / (1.0 + g * g)
        php = hp / math.sqrt(al.e * al.e - fr["h"] * fr["h"])
        omega = sub(sub(mul(ZAX, fr["kappa"]), mul(fr["Rh"], thp)), mul(fr["T"], php))
        ddds = math.sqrt(1.0 + g * g)
        dC = mul(fr["T"], ddds)                           # dP/ds = (cos psi, sin psi, g)
        phi = fr["phi"]
        # sgn(phi) at phi = 0: sign of phi' on the evaluated (After) side (DEFORMATION 5.2)
        sg = math.copysign(1.0, phi) if phi != 0.0 else (math.copysign(1.0, php) if php != 0.0 else 0.0)
        if al.pivot == "LowRail" and sg != 0.0:
            delta = 0.5 * al.e * abs(math.sin(phi))
            ddelta = 0.5 * al.e * sg * math.cos(phi) * php
            omega0 = sub(mul(ZAX, fr["kappa"]), mul(fr["Rh"], thp))
            dC = add(dC, add(mul(fr["U0"], ddelta), mul(cross(omega0, fr["U0"]), delta)))
        e = (fr, omega, dC, ddds)
        self.cache[s] = e
        return e

    def distance(self, s):
        d = self.dcache.get(s)
        if d is None:
            d = self.al.distance(s)
            self.dcache[s] = d
        return d

    def station(self, d):
        """Inverse of d(s) by bracketed Newton per profile piece (production
        stand-in); RR-M-CM-DIST-01 compares it with the reference bisection."""
        al = self.al
        if d <= 0.0:
            return 0.0
        i = max(0, min(len(al.pieces) - 1, next((k for k in range(len(al.pieces)) if al.dcum[k + 1] > d),
                                                len(al.pieces) - 1)))
        sa, sb, za, ga, gb = al.pieces[i]
        rate = (gb - ga) / (sb - sa) if sb > sa else 0.0
        target = d - al.dcum[i]
        u = min(sb - sa, target / math.sqrt(1 + ga * ga))
        lo_u, hi_u = 0.0, sb - sa
        for _ in range(60):
            fu = al._piece_len(u, ga, ga + rate * u) - target
            if fu > 0:
                hi_u = u
            else:
                lo_u = u
            step = fu / math.sqrt(1 + (ga + rate * u) ** 2)
            un = u - step
            if not (lo_u <= un <= hi_u):
                un = 0.5 * (lo_u + hi_u)
            if abs(un - u) <= 1e-15 * max(1.0, abs(sa + u)):
                u = un
                break
            u = un
        return sa + u


# ======================================================== deformation (core)
def deform_vertex(tr, s, lam, p_loc, n_loc, t_loc, b_loc, side, comp, normal_mode="Jacobian"):
    """Exact deformation map (CUSTOM_RAIL_MESH_DEFORMATION 3-4).
    p_loc = (xi, u, v); side +1 right rail (as authored), -1 left (mirrored)."""
    fr, omega, dC, ddds = tr.eval(s)
    beta = comp["beta"]
    cb, sb = math.cos(beta), math.sin(beta)
    _, u, v = p_loc
    up, vp = u * cb - v * sb, u * sb + v * cb              # same arithmetic as rr.incline
    w = side * (up + comp["w0"])
    z = vp
    X = place(fr, w, z)                                    # identical to procedural extrusion
    R, U, T = fr["R"], fr["U"], fr["T"]
    s_xi = lam / ddds
    a = mul(add(dC, add(mul(cross(omega, R), w), mul(cross(omega, U), z))), s_xi)
    b = add(mul(R, side * cb), mul(U, sb))
    c = add(mul(R, -side * sb), mul(U, cb))
    det = dot(a, cross(b, c))
    if normal_mode == "Jacobian":
        N = unit(mul(add(add(mul(cross(b, c), n_loc[0]), mul(cross(c, a), n_loc[1])), mul(cross(a, b), n_loc[2])),
                     1.0 / det))
    else:  # FrameRotation: rotate (and mirror) the local normal with the canted frame only
        N = unit(add(add(mul(T, n_loc[0]), mul(R, side * (n_loc[1] * cb - n_loc[2] * sb))),
                     mul(U, n_loc[1] * sb + n_loc[2] * cb)))
    tw = add(add(mul(a, t_loc[0]), mul(b, t_loc[1])), mul(c, t_loc[2]))
    Tx = unit(sub(tw, mul(N, dot(tw, N))))
    B_loc = mul(cross(n_loc, t_loc), b_loc)
    Bw = add(add(mul(a, B_loc[0]), mul(b, B_loc[1])), mul(c, B_loc[2]))
    bs = 1.0 if dot(cross(N, Tx), Bw) >= 0 else -1.0
    mu = dot(a, T) / lam                                   # normalized longitudinal stretch
    return X, N, Tx, bs, det, mu


def admissibility(tr, stations, comp, mu_min=0.5):
    """Per ring: mu is affine in (w, z), so its minimum over the cross-section is
    attained at a bounding-box corner (CUSTOM_RAIL_MESH_DEFORMATION 5.4)."""
    umin, umax, vmin, vmax = comp["bbox"]
    worst = float("inf")
    for s in stations:
        for side in (1, -1):
            for (u, v) in ((umin, vmin), (umin, vmax), (umax, vmin), (umax, vmax)):
                _, _, _, _, _, mu = deform_vertex(tr, s, 1.0, (0.0, u, v), (0, 1, 0), (1, 0, 0), 1.0, side, comp)
                worst = min(worst, mu)
    if worst <= 0:
        return "InvertedDeformation", worst
    if worst < mu_min:
        return "DeformationNearSingular", worst
    return None, worst


def bbox_cross_points(comp):
    umin, umax, vmin, vmax = comp["bbox"]
    c, s = math.cos(comp["beta"]), math.sin(comp["beta"])
    pts = []
    for (u, v) in ((umin, vmin), (umin, vmax), (umax, vmin), (umax, vmax)):
        up, vp = u * c - v * s, u * s + v * c
        for side in (1, -1):
            pts.append((side * (up + comp["w0"]), vp, "Track"))
    return pts


# ============================================================ slab slicing
def canon(m, i, j):
    """Canonical endpoint order of an original edge: by position (xi, u, v)."""
    return (i, j) if m.pos[i] <= m.pos[j] else (j, i)


def slab_decompose(m, planes, xi_lo, xi_hi):
    """Decomposes every source triangle into convex pieces between consecutive
    cut planes (RR-D28/RR-D29). Intersections are taken only on ORIGINAL
    triangle edges, so the vertices on a plane depend only on the source
    triangles and that plane, never on other planes. Keeps pieces inside
    [xi_lo, xi_hi]; a triangle lying in one plane xi = const is kept on the
    half-open interval [xi_lo, xi_hi). Returns [(key triple, source triangle)]."""
    cuts = sorted(p for p in planes if xi_lo < p < xi_hi)
    out = []
    for ti, tri in enumerate(m.tris):
        xs = [m.pos[k][0] for k in tri]
        tmin, tmax = min(xs), max(xs)
        if tmin == tmax:
            if xi_lo <= tmin < xi_hi:
                out.append(((("o", tri[0]), ("o", tri[1]), ("o", tri[2])), ti))
            continue
        lo, hi = max(tmin, xi_lo), min(tmax, xi_hi)
        if hi <= lo:
            continue
        bounds = [lo] + [p for p in cuts if lo < p < hi] + [hi]
        for a, b in zip(bounds, bounds[1:]):
            poly = []
            for e in range(3):
                i, j = tri[e], tri[(e + 1) % 3]
                xi_i, xi_j = xs[e], xs[(e + 1) % 3]
                if a <= xi_i <= b:
                    poly.append(("o", i))
                crossings = []
                for p in (a, b):
                    if (xi_i - p) * (xi_j - p) < 0:
                        ci, cj = canon(m, i, j)
                        crossings.append(((p - xi_i) / (xi_j - xi_i), ("e", ci, cj, p)))
                crossings.sort()
                poly.extend(k for _, k in crossings)
            if len(poly) < 3:
                continue
            P = [vertex_local(m, k)[0] for k in poly]
            start = min(range(len(poly)), key=lambda q: (P[q], poly[q]))   # canonical first vertex
            poly = poly[start:] + poly[:start]
            P = P[start:] + P[:start]
            for q in range(1, len(poly) - 1):                               # fan, orientation preserved
                if norm(cross(sub(P[q], P[0]), sub(P[q + 1], P[0]))) < 1e-18:
                    continue
                out.append(((poly[0], poly[q], poly[q + 1]), ti))
    return out


_VL_CACHE = {}


def vertex_local(m, key):
    """Local attributes of an original or intersection vertex (linear
    interpolation from the canonical endpoint; normals renormalized)."""
    ck = (id(m), key)
    r = _VL_CACHE.get(ck)
    if r is not None:
        return r
    if key[0] == "o":
        i = key[1]
        r = (m.pos[i], m.nrm[i], m.tan[i], m.bs[i], m.uv[i], m.col[i], m.slot_names and None)
    else:
        _, i, j, p = key
        pi, pj = m.pos[i], m.pos[j]
        t = (p - pi[0]) / (pj[0] - pi[0])

        def lerp(x, y):
            return tuple(xa + t * (ya - xa) for xa, ya in zip(x, y))
        pos = (p, pi[1] + t * (pj[1] - pi[1]), pi[2] + t * (pj[2] - pi[2]))
        bsv = m.bs[i] + t * (m.bs[j] - m.bs[i])
        r = (pos, unit(lerp(m.nrm[i], m.nrm[j])), lerp(m.tan[i], m.tan[j]), 1.0 if bsv >= 0 else -1.0,
             lerp(m.uv[i], m.uv[j]), lerp(m.col[i], m.col[j]), None)
    _VL_CACHE[ck] = r
    return r


# ====================================================== segment repetition
class RepeatPlan:
    """Global segment grid on the 3D reference distance d (RR-D24/RR-D25)."""

    def __init__(self, L, D_start, D_end, mode="ExactClip", phase=0.0, max_stretch=0.05):
        self.L, self.D_start, self.D_end, self.mode = L, D_start, D_end, mode
        if mode == "ExactClip":
            self.lam = 1.0
            self.d_anchor = D_start + phase
        else:  # StretchToFit
            n = max(1, math.floor((D_end - D_start) / L + 0.5))   # C++: floor(x + 0.5)
            self.lam = (D_end - D_start) / (n * L)
            self.d_anchor = D_start
            self.n = n
            if abs(self.lam - 1.0) > max_stretch:
                raise ValueError("SegmentStretchExceeded")
        self.Leff = self.lam * L

    def boundary(self, k):
        if self.mode == "StretchToFit" and k == self.n:
            return self.D_end                           # exact range end
        return self.d_anchor + k * self.Leff

    def xi_of(self, k, d):
        return (d - self.boundary(k)) / self.lam

    def segments(self, Da, Db):
        k0 = math.floor((Da - self.d_anchor) / self.Leff)
        k1 = math.ceil((Db - self.d_anchor) / self.Leff) - 1
        return range(k0 - 1, k1 + 2)                    # padded; empty pieces are skipped


def build_mesh_rail_chunk(tr, m, comp, plan, Sa, Sb, Da, Db, req_stations, side, first, last,
                          normal_mode="Jacobian", uv_mode="Imported", tile_u=1.0, max_planes=10 ** 9,
                          caps=True):
    """Custom-mesh rail generation for one chunk [Sa, Sb] (distances Da, Db) and
    one rail (CUSTOM_RAIL_MESH_DEFORMATION 6-8)."""
    L = m.L
    slices = sorted({p[0] for p in m.pos})
    verts = {}
    out = {"X": [], "N": [], "T": [], "B": [], "UV": [], "C": [], "S": [], "tris": [], "slot": [],
           "tol_not_met": 0, "seg_bounds": [], "warnings": []}
    req_d = [(tr.distance(s), s) for s in req_stations if Sa < s < Sb]
    k_c = None

    def snap(xi):
        near = min(slices, key=lambda q: (abs(q - xi), q))
        return near if abs(near - xi) <= SNAP else None

    for k in plan.segments(Da, Db):
        dk0, dk1 = plan.boundary(k), plan.boundary(k + 1)
        lo_d, hi_d = max(dk0, Da), min(dk1, Db)
        if hi_d - lo_d <= XI_EPS:
            continue
        planes = {}
        # lower / upper bound of this segment's piece: segment end or chunk seam (exact station)
        if lo_d - dk0 <= XI_EPS:
            xi_lo = 0.0
        else:
            xi_lo = plan.xi_of(k, lo_d)
            sn = snap(xi_lo)
            if sn is None:
                planes[xi_lo] = Sa
            else:
                xi_lo = sn
        if dk1 - hi_d <= XI_EPS:
            xi_hi = L
        else:
            xi_hi = plan.xi_of(k, hi_d)
            sn = snap(xi_hi)
            if sn is None:
                planes[xi_hi] = Sb
            else:
                xi_hi = sn
        inner = 0
        for (dd, ss) in req_d:
            if lo_d < dd < hi_d:
                xi = plan.xi_of(k, dd)
                if not (xi_lo < xi < xi_hi) or snap(xi) is not None:
                    continue
                if inner < max_planes:
                    planes[xi] = ss
                    inner += 1
                else:
                    out["tol_not_met"] += 1
        if k_c is None:
            k_c = k
        out["seg_bounds"].append((k, dk0))
        for (tri_k, ti) in slab_decompose(m, list(planes.keys()), xi_lo, xi_hi):
            idx = []
            for key in tri_k:
                vk = (k, key)
                if vk not in verts:
                    pos, nl, tl, bl, uvl, cl, _ = vertex_local(m, key)
                    xi = pos[0]
                    if key[0] == "e" and planes.get(key[3]) is not None:
                        s = planes[key[3]]                   # exact station override (seam, sampler plane)
                    elif xi == 0.0:
                        s = tr.station(dk0)                  # canonical segment boundary
                    elif xi == L:
                        s = tr.station(dk1)
                    else:
                        s = tr.station(dk0 + plan.lam * xi)
                    X, N, Tx, bs, det, mu = deform_vertex(tr, s, plan.lam, pos, nl, tl, bl, side, comp, normal_mode)
                    if uv_mode == "Imported":
                        uv = (uvl[0] + (k - k_c) * (comp["n_u"] or 0), uvl[1])
                    else:
                        kk = math.floor(Da / tile_u)
                        uv = ((tr.distance(s) - kk * tile_u) / tile_u, uvl[1])
                    verts[vk] = len(out["X"])
                    for name, val in (("X", X), ("N", N), ("T", Tx), ("B", bs), ("UV", uv), ("C", cl), ("S", s)):
                        out[name].append(val)
                idx.append(verts[vk])
            if side < 0:
                idx = [idx[0], idx[2], idx[1]]               # det J < 0: reverse winding
            out["tris"].append(tuple(idx))
            out["slot"].append(m.slot[ti])
    if caps:
        for (want, flag, s_cap, d_cap) in ((-1.0, first, Sa, Da), (1.0, last, Sb, Db)):
            if flag:
                add_cap(tr, m, comp, plan, out, want, s_cap, d_cap, side, normal_mode)
    return out


def add_cap(tr, m, comp, plan, out, want, s_cap, d_cap, side, normal_mode):
    """End cap from the boundary loop (xi = 0 / L) or the cut loop at the range end."""
    L = m.L
    k = math.floor((d_cap - plan.d_anchor) / plan.Leff)
    if want > 0 and plan.boundary(k) - d_cap >= -XI_EPS and plan.boundary(k) - d_cap <= XI_EPS:
        k -= 1
    xi_p = plan.xi_of(k, d_cap)
    dk0, dk1 = plan.boundary(k), plan.boundary(k + 1)
    if d_cap - dk0 <= XI_EPS:
        xi_p, s_cap = 0.0, tr.station(dk0)                   # same rule as the tube piece bound
    elif dk1 - d_cap <= XI_EPS:
        xi_p, s_cap = L, tr.station(dk1)
    else:
        slices = sorted({p[0] for p in m.pos})
        near = min(slices, key=lambda q: (abs(q - xi_p), q))
        if abs(near - xi_p) <= SNAP:                         # snapped like the tube's clip plane
            xi_p = near
            s_cap = tr.station(dk0) if near == 0.0 else tr.station(dk1) if near == L else \
                tr.station(dk0 + plan.lam * near)
    loop = cap_loop(m, xi_p)
    if loop is None:
        out["warnings"].append("CapUnavailable")
        return
    pts, tris = cap_triangulate(loop)
    base = len(out["X"])
    for (u, v) in pts:
        X, N, Tx, bs, det, mu = deform_vertex(tr, s_cap, plan.lam, (xi_p, u, v), (want, 0.0, 0.0), (0.0, 1.0, 0.0),
                                              1.0, side, comp, normal_mode)
        for name, val in (("X", X), ("N", N), ("T", Tx), ("B", bs), ("UV", (u / 0.5, v / 0.5)),
                          ("C", (0.0, 0.0, 0.0, 1.0)), ("S", s_cap)):
            out[name].append(val)
    flip = (want > 0) != (side < 0)
    for (p, q, r) in tris:
        out["tris"].append((base + p, base + r, base + q) if flip else (base + p, base + q, base + r))
        out["slot"].append(0)


def cap_loop(m, xi_p):
    """Single closed loop of the mesh cross-section at xi_p in (u, v), CCW. It
    contains every point where the deformed tube has a vertex on that plane
    (also diagonal crossings), so caps close the tube without T-junctions."""
    # vertices lying in the plane count (segment ends and interior source slices),
    # plus strict crossings of original edges; edges shared by triangles on both
    # sides of an interior slice are deduplicated
    segs = set()
    for (a, b, c) in m.tris:
        on = [i for i in (a, b, c) if m.pos[i][0] == xi_p]
        if len(on) == 3:
            continue                                         # face inside the plane (rejected at conversion)
        pts = [(m.pos[i][1], m.pos[i][2]) for i in on]
        for (i, j) in ((a, b), (b, c), (c, a)):
            if (m.pos[i][0] - xi_p) * (m.pos[j][0] - xi_p) < 0:
                ci, cj = canon(m, i, j)
                pos = vertex_local(m, ("e", ci, cj, xi_p))[0]
                pts.append((pos[1], pos[2]))
        pts = sorted(set(pts))
        if len(pts) == 2:
            segs.add((pts[0], pts[1]))
    segs = list(segs)
    if not segs:
        return None
    adj = {}
    for (p, q) in segs:
        adj.setdefault(p, []).append(q)
        adj.setdefault(q, []).append(p)
    if any(len(v) != 2 for v in adj.values()):
        return None
    start = min(adj)
    loop, prev, cur = [start], None, start
    while True:
        nxt = adj[cur][0] if adj[cur][0] != prev else adj[cur][1]
        if nxt == start:
            break
        loop.append(nxt)
        prev, cur = cur, nxt
        if len(loop) > len(adj):
            return None
    if len(loop) != len(adj):
        return None                                          # several loops: CapUnavailable
    if rr.polygon_area(loop) < 0:
        loop.reverse()
    return loop


def cap_triangulate(loop):
    """Ear clipping on the corner polygon; triangles whose boundary edges carry
    collinear loop points are fanned from their centroid (no T-junctions)."""
    n = len(loop)

    def coll(i):
        a, b, c = loop[i - 1], loop[i], loop[(i + 1) % n]
        return abs((b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0])) <= 1e-15
    corners = [i for i in range(n) if not coll(i)]
    tri_c = ear_clip([loop[i] for i in corners])
    pts = list(loop)
    tris = []
    for (a, b, c) in tri_c:
        poly = []
        for (x, y) in ((a, b), (b, c), (c, a)):
            i0, i1 = corners[x], corners[y]
            poly.append(i0)
            if (i1 - i0) % n != 0 and (y - x) % len(corners) == 1:
                j = (i0 + 1) % n
                while j != i1:
                    poly.append(j)
                    j = (j + 1) % n
        if len(poly) == 3:
            tris.append(tuple(poly))
        else:
            cu = sum(pts[i][0] for i in poly) / len(poly)
            cv = sum(pts[i][1] for i in poly) / len(poly)
            pts.append((cu, cv))
            ci = len(pts) - 1
            for q in range(len(poly)):
                tris.append((ci, poly[q], poly[(q + 1) % len(poly)]))
    return pts, tris


# ============================================================== utilities
def dense_mesh_error(tr, m, comp, plan, out, side, sample_every=1):
    """Independent tessellation error: barycentric interior points of output
    triangles against the exact map of the interpolated local point."""
    worst = 0.0
    bary = ((1 / 3, 1 / 3, 1 / 3), (0.6, 0.2, 0.2), (0.2, 0.6, 0.2), (0.2, 0.2, 0.6),
            (0.5, 0.5, 0.0), (0.0, 0.5, 0.5), (0.5, 0.0, 0.5))     # edge midpoints: chord maximum
    S = out["S"]
    for n, t in enumerate(out["tris"]):
        if n % sample_every:
            continue
        P = [out["X"][i] for i in t]
        ss = [S[i] for i in t]
        if max(ss) - min(ss) <= 0:
            continue
        for (l0, l1, l2) in bary:
            Xl = add(add(mul(P[0], l0), mul(P[1], l1)), mul(P[2], l2))
            # exact: same local point; station by linear interpolation in d
            d = l0 * tr.distance(ss[0]) + l1 * tr.distance(ss[1]) + l2 * tr.distance(ss[2])
            s = tr.station(d)
            fr = tr.eval(s)[0]
            # local (w, z) interpolate linearly (map is affine in (w, z) at fixed s)
            wz = []
            for i in t:
                fr_i = tr.eval(S[i])[0]
                rel = sub(out["X"][i], fr_i["C"])
                wz.append((dot(rel, fr_i["R"]), dot(rel, fr_i["U"])))
            w = l0 * wz[0][0] + l1 * wz[1][0] + l2 * wz[2][0]
            z = l0 * wz[0][1] + l1 * wz[1][1] + l2 * wz[2][1]
            Xe = place(fr, w, z)
            worst = max(worst, norm(sub(Xe, Xl)))
    return worst


def watertight_open_edges(outs):
    edges = {}
    for out in outs:
        for t in out["tris"]:
            P = [out["X"][i] for i in t]
            for (a, b) in ((0, 1), (1, 2), (2, 0)):
                key = tuple(sorted((P[a], P[b])))
                edges[key] = edges.get(key, 0) + 1
    return sum(1 for n in edges.values() if n != 2)


def out_hash(out, origin):
    h = hashlib.sha256()
    for p in out["X"]:
        h.update(struct.pack("<3f", *(f32(c - o) for c, o in zip(p, origin))))
    for n in out["N"]:
        h.update(struct.pack("<3f", *n))
    for uv in out["UV"]:
        h.update(struct.pack("<2f", *uv))
    for t in out["tris"]:
        h.update(struct.pack("<3I", *t))
    return h.hexdigest()[:16]


def area(out):
    return sum(0.5 * norm(cross(sub(out["X"][t[1]], out["X"][t[0]]), sub(out["X"][t[2]], out["X"][t[0]])))
               for t in out["tris"])


# Mesh rails sample with 0.9 eps: the sampler bounds constant-(w, z) point paths; slab triangles also have
# diagonal edges whose (w, z) change inside a slab (cross term, DEFORMATION 6.1). Measured: 1.009 mm at
# eps = 1 mm without the reserve, within eps with it (RR-M-CM-CHUNK-01).
SAMPLER_RESERVE = 0.9


def generate(tr, m, comp, plan, bounds, eps=0.001, normal_mode="Jacobian", uv_mode="Imported", sample=True,
             max_planes=10 ** 9, sides=(1, -1), extra_stations=()):
    """Whole alignment in chunks; returns per-chunk outputs for both rails."""
    al = tr.al
    cross_pts = bbox_cross_points(comp)
    chunks = []
    for ci, (Sa, Sb) in enumerate(zip(bounds, bounds[1:])):
        Da, Db = tr.distance(Sa), tr.distance(Sb)
        req = sample_range(al, Sa, Sb, cross_pts, eps * SAMPLER_RESERVE, math.radians(1.0), 8.0, 0.05)[0] \
            if sample else [Sa, Sb]
        req = sorted(set(req) | {x for x in extra_stations if Sa < x < Sb})
        first, last = ci == 0, ci == len(bounds) - 2
        rails = {side: build_mesh_rail_chunk(tr, m, comp, plan, Sa, Sb, Da, Db, req, side, first, last,
                                             normal_mode, uv_mode, max_planes=max_planes) for side in sides}
        chunks.append((Sa, Sb, Da, Db, req, rails))
    return chunks


# =========================================================================
def main():
    print("RailwayRendering 004.4 custom rail mesh reference (SYNTHETIC data only)")
    al = synthetic_alignment()
    tr = Track(al)
    L_al = al.L
    D_end = al.distance(L_al)
    print(f"alignment SYNTH-R60 L = {L_al:.3f} m, d(L) = {D_end:.9f} m")

    # ------------------------------------------------------------ sources
    print("\nRR-M-CM-SRC  editor conversion and authoring contract")
    m_box = prism_mesh(SYNTH_BOX, [0.0, 1.0])
    m_rail = prism_mesh(SYNTHETIC_RAIL_A, [0.0, 1.0])
    m_irreg = prism_mesh(SYNTHETIC_RAIL_A, [0.0, 0.07, 0.31, 0.32, 0.8, 1.0])
    m_multi = prism_mesh(SYNTHETIC_RAIL_A, [0.0, 0.5, 1.0], slot_of_region={0: 2, 1: 0})
    m_multi.slot_names = ["Steel", "Unused", "RunningBand"]
    m_taper = prism_mesh(SYNTH_BOX, [i / 16 for i in range(17)], scale_fn=taper(1.0))
    results = {}
    for name, m in (("box", m_box), ("railA", m_rail), ("irregular", m_irreg), ("multi", m_multi),
                    ("taper", m_taper)):
        e, w, comp = compile_rail_mesh(m, al)
        results[name] = comp
        check(e == [], f"RR-M-CM-SRC-01 synthetic mesh '{name}' passes conversion validation",
              f"V={len(m.pos)} T={len(m.tris)} errors={e} warnings={w}")
    # invalid models
    def broken(kind):
        m = prism_mesh(SYNTHETIC_RAIL_A, [0.0, 0.5, 1.0])
        end = [i for i, p in enumerate(m.pos) if p[0] == 1.0]
        if kind == "pos":
            i = end[3]; m.pos[i] = (1.0, m.pos[i][1] + 1e-3, m.pos[i][2])
        elif kind == "uv":
            for i in end:
                m.uv[i] = (m.uv[i][0] + 0.37, m.uv[i][1])
        elif kind == "nrm":
            i = end[5]; m.nrm[i] = unit(add(m.nrm[i], (0.0, 0.2, 0.3)))
        elif kind == "mat":
            for t, tri in enumerate(m.tris):
                if all(m.pos[v][0] >= 0.5 for v in tri) and m.slot[t] == 0:
                    m.slot[t] = 1
        elif kind == "degen":
            a, b, c = m.tris[0]; m.pos[c] = m.pos[a]
        elif kind == "nan":
            m.pos[0] = (float("nan"), 0.0, 0.0)
        elif kind == "outside":
            m.pos[0] = (-0.01, m.pos[0][1], m.pos[0][2])
        elif kind == "winding":
            m.tris = [(a, c, b) for (a, b, c) in m.tris]
        elif kind == "face":
            st = [i for i, p in enumerate(m.pos) if p[0] == 0.0]
            m.tris.append((st[0], st[2], st[4]))
            m.slot.append(0)
        elif kind == "length":
            m.L = 1.2
        return m
    expect = {"pos": "SeamPositionMismatch", "uv": "SeamUvSpanNotInteger", "nrm": "SeamNormalOrUvMismatch",
              "mat": "SeamMaterialMismatch", "degen": "DegenerateTriangle", "nan": "NonFinite",
              "outside": "VertexOutsideSegment", "winding": "WindingNormalMismatch",
              "face": "FaceInSeamPlane", "length": "SegmentLengthMismatch"}
    got = {}
    for kind, code in expect.items():
        e, _, _ = compile_rail_mesh(broken(kind), al)
        got[kind] = code in e
    check(all(got.values()), "RR-M-CM-SRC-02 invalid models rejected with their codes",
          ", ".join(f"{k}:{'ok' if v else 'MISSING'}" for k, v in got.items()))
    deep = synthetic_alignment()
    deep.d_g = 0.5
    e, _, _ = compile_rail_mesh(prism_mesh(SYNTHETIC_RAIL_A, [0.0, 1.0]), deep)
    check("NoGaugeFaceAtMeasurementDepth" in e, "RR-M-CM-SRC-03 no gauge face at d_G = 0.5 m rejected")

    # axis mapping: the same rail authored in other source axes converts identically
    # source axes: longitudinal = +Y, lateral = -X, vertical = +Z  (proper rotation, det +1)
    raw_pos = [(-p[1] * 100.0, p[0] * 100.0, p[2] * 100.0) for p in m_rail.pos]
    raw_n = [(-n[1], n[0], n[2]) for n in m_rail.nrm]
    raw_t = [(-t[1], t[0], t[2]) for t in m_rail.tan]
    pos, nrm, tan, bs, tris, dA = convert_source(raw_pos, raw_n, raw_t, m_rail.bs, m_rail.uv, m_rail.col,
                                                 m_rail.tris, m_rail.slot, ("+Y", "-X", "+Z"))
    dev = max(norm(sub(a, b)) for a, b in zip(pos, m_rail.pos))
    # mirrored mapping (lateral +X instead of -X) must flip winding and binormal signs
    raw_pos_m = [(p[1] * 100.0, p[0] * 100.0, p[2] * 100.0) for p in m_rail.pos]
    raw_n_m = [(n[1], n[0], n[2]) for n in m_rail.nrm]
    raw_t_m = [(t[1], t[0], t[2]) for t in m_rail.tan]
    pos_m, nrm_m, tan_m, bs_m, tris_m, dAm = convert_source(raw_pos_m, raw_n_m, raw_t_m, m_rail.bs, m_rail.uv,
                                                            m_rail.col, [(a, c, b) for (a, b, c) in m_rail.tris],
                                                            m_rail.slot, ("+Y", "+X", "+Z"))
    mm = SrcMesh(1.0)
    mm.pos, mm.nrm, mm.tan, mm.bs, mm.uv, mm.col, mm.tris, mm.slot = pos_m, nrm_m, tan_m, bs_m, list(m_rail.uv), \
        list(m_rail.col), tris_m, list(m_rail.slot)
    em, _, _ = compile_rail_mesh(mm, al)
    check(dA == 1 and dev < 1e-12 and dAm == -1 and "WindingNormalMismatch" not in em,
          "RR-M-CM-SRC-04 axis mapping: rotated source converts identically; mirrored mapping flips winding",
          f"rotated max dev {dev:.1e} m, mirrored det {dAm:+.0f}, mirrored errors {em}")

    comp = results["railA"]
    print(f"  derived: w0 = {comp['w0']:.12f} m, H_seat = {comp['H_seat']:.6f} m, uv span n_u = {comp['n_u']}")
    rail_proc = compile_rail(SYNTHETIC_RAIL_A, al)
    check(comp["w0"] == rail_proc["w0"],
          "RR-M-CM-GAUGE-01 gauge face from mesh slice equals profile compiler w0",
          f"{abs(comp['w0'] - rail_proc['w0']):.1e} m")

    # ------------------------------------------------------------ distance
    print("\nRR-M-CM-DIST  station inversion")
    rnd = random.Random(4404)
    worst = max(abs(tr.station(d) - al.station(d)) for d in (rnd.uniform(0, D_end) for _ in range(300)))
    rt = max(abs(al.distance(tr.station(d)) - d) for d in (rnd.uniform(0, D_end) for _ in range(300)))
    check(worst < 1e-9 and rt < 1e-11, "RR-M-CM-DIST-01 Newton inversion agrees with reference bisection",
          f"station diff {worst:.1e} m, round trip {rt:.1e} m")

    # ------------------------------------------------------------ closed form shapes
    print("\nRR-M-CM-SHAPE  exact deformation against closed-form references")
    R0 = 60.0
    al_arc = Alignment([(10.0, 0.0, 0.0), (60.0, 1 / R0, 1 / R0)], [(0.0, 5.0, 0.0), (70.0, 5.0, 0.0)],
                       [(0.0, 0.0), (70.0, 0.0)], gauge=1.0, e=1.05, d_g=0.014)
    g0 = 0.03
    al_grade = Alignment([(80.0, 0.0, 0.0)], [(0.0, 2.0, 0.0), (80.0, 2.0 + 80 * g0, 0.0)],
                         [(0.0, 0.04), (80.0, 0.04)], gauge=1.0, e=1.05, d_g=0.014)
    worst_arc = worst_grade = 0.0
    for (alx, kind) in ((al_arc, "arc"), (al_grade, "grade")):
        trx = Track(alx)
        cx = compile_rail_mesh(prism_mesh(SYNTHETIC_RAIL_A, [0.0, 1.0]), alx)[2]
        plan = RepeatPlan(1.0, 0.0, alx.distance(alx.L))
        out = build_mesh_rail_chunk(trx, m_rail, cx, plan, 0.0, alx.L, 0.0, alx.distance(alx.L),
                                    [], 1, False, False, caps=False)
        check(len(out["tris"]) > 0, f"RR-M-CM-SHAPE-00 {kind} fixture generates", f"{len(out['tris'])} triangles")
        cb, sb = math.cos(cx["beta"]), math.sin(cx["beta"])
        for k in range(int(alx.distance(alx.L) // 1.0)):
            for i, p in enumerate(m_rail.pos):
                d = k * 1.0 + p[0]
                up, vp = p[1] * cb - p[2] * sb, p[1] * sb + p[2] * cb
                w, z = up + cx["w0"], vp
                if kind == "arc":
                    s = d
                    if s <= 10.0:
                        Xe = (s, w, 5.0 + z)
                    else:
                        psi = (s - 10.0) / R0
                        Xe = (10.0 + R0 * math.sin(psi) - w * math.sin(psi), R0 * (1 - math.cos(psi)) + w * math.cos(psi),
                              5.0 + z)
                else:
                    s = d / math.sqrt(1 + g0 * g0)
                    phi = math.asin(0.04 / 1.05)
                    T0 = unit((1.0, 0.0, g0)); U0 = unit((-g0, 0.0, 1.0)); Rh = (0.0, 1.0, 0.0)
                    Rc = sub(mul(Rh, math.cos(phi)), mul(U0, math.sin(phi)))
                    Uc = add(mul(Rh, math.sin(phi)), mul(U0, math.cos(phi)))
                    P = (s, 0.0, 2.0 + g0 * s)
                    Xe = add(P, add(mul(Rc, w), mul(Uc, z)))
                X = deform_vertex(trx, trx.station(d), 1.0, p,
                                  m_rail.nrm[i], m_rail.tan[i], m_rail.bs[i], 1, cx)[0]
                errv = norm(sub(X, Xe))
                if kind == "arc":
                    worst_arc = max(worst_arc, errv)
                else:
                    worst_grade = max(worst_grade, errv)
    check(worst_arc < 1e-9, "RR-M-CM-SHAPE-01 straight + R = 60 m arc vertices equal closed form", f"{worst_arc:.2e} m")
    check(worst_grade < 1e-9, "RR-M-CM-SHAPE-02 3 % grade with constant cant equals closed form (d along 3D line)",
          f"{worst_grade:.2e} m")

    # ------------------------------------------------------------ full alignment, chunked
    print("\nRR-M-CM-CHUNK  SYNTH-R60 (clothoids, arcs, crest, +/- cant ramps), 1 m rail A segments")
    bounds = chunk_boundaries(al, 100.0)
    plan = RepeatPlan(1.0, 0.0, D_end)
    chunks = generate(tr, m_rail, comp, plan, bounds)
    nV = sum(len(c[5][s]["X"]) for c in chunks for s in (1, -1))
    nT = sum(len(c[5][s]["tris"]) for c in chunks for s in (1, -1))
    print(f"  chunk bounds {[round(b, 3) for b in bounds]}, vertices {nV}, triangles {nT}")
    dense = max(dense_mesh_error(tr, m_rail, comp, plan, c[5][s], s, sample_every=1) for c in chunks for s in (1, -1))
    check(dense <= 0.001 + 1e-9, "RR-M-CM-CHUNK-01 dense tessellation error after runtime slab slicing <= eps = 1 mm",
          f"{dense * 1000:.3f} mm")
    # seams: vertices on the shared seam plane bit-identical in both chunks
    worst_seam_pos = worst_seam_n = 0.0
    seam_counts = []
    for (ca, cb_) in zip(chunks, chunks[1:]):
        S = ca[1]
        for side in (1, -1):
            A = {}
            for X, N, s in zip(ca[5][side]["X"], ca[5][side]["N"], ca[5][side]["S"]):
                if s == S:
                    A[X] = N
            B = {}
            for X, N, s in zip(cb_[5][side]["X"], cb_[5][side]["N"], cb_[5][side]["S"]):
                if s == S:
                    B[X] = N
            seam_counts.append((len(A), len(B)))
            if set(A) != set(B):
                worst_seam_pos = float("inf")
            for X in set(A) & set(B):
                worst_seam_n = max(worst_seam_n, norm(sub(A[X], B[X])))
    check(worst_seam_pos == 0.0 and worst_seam_n == 0.0 and all(a == b and a > 0 for a, b in seam_counts),
          "RR-M-CM-SEAM-01 chunk seam vertices and normals bit-identical in double (seam planes on original edges)",
          f"seam vertex counts {seam_counts}")
    # float32 chunk-local mismatch
    worst_f = 0.0
    for (ca, cb_) in zip(chunks, chunks[1:]):
        oa = chunk_origin(al.frame(ca[0])); ob = chunk_origin(al.frame(cb_[0]))
        S = ca[1]
        for side in (1, -1):
            for X, s in zip(ca[5][side]["X"], ca[5][side]["S"]):
                if s == S:
                    pa = tuple(f32(c - o) + o for c, o in zip(X, oa))
                    pb = tuple(f32(c - o) + o for c, o in zip(X, ob))
                    worst_f = max(worst_f, norm(sub(pa, pb)))
    check(worst_f < 2e-5, "RR-M-CM-SEAM-02 float32 chunk-local seam mismatch", f"{worst_f:.2e} m")
    open_edges = watertight_open_edges([c[5][1] for c in chunks])
    open_edges_l = watertight_open_edges([c[5][-1] for c in chunks])
    check(open_edges == 0 and open_edges_l == 0,
          "RR-M-CM-SEAM-03 both rails watertight over all chunks and segments (every edge shared twice, caps on)",
          f"open edges R {open_edges}, L {open_edges_l}")
    # segment boundary rings within chunks: canonical d_k -> identical positions from both segments
    nb = len({s for c in chunks for (k, d) in c[5][1]["seg_bounds"] for s in [tr.station(d)]})
    check(open_edges == 0 and nb > 280,
          "RR-M-CM-SEAM-04 segment boundary rings shared by segments k and k+1 (canonical boundary distance)",
          f"{nb} boundaries closed without open edges")
    # UV continuity across chunk seams (Imported mode, integer span)
    worst_uv = 0.0
    for (ca, cb_) in zip(chunks, chunks[1:]):
        S = ca[1]
        for side in (1, -1):
            A = {(X, round(f32(uv[1]), 6)): f32(uv[0]) for X, uv, s in zip(ca[5][side]["X"], ca[5][side]["UV"],
                                                                           ca[5][side]["S"]) if s == S}
            for X, uv, s in zip(cb_[5][side]["X"], cb_[5][side]["UV"], cb_[5][side]["S"]):
                key = (X, round(f32(uv[1]), 6))
                if s == S and key in A:
                    du = abs(f32(uv[0]) - A[key])
                    worst_uv = max(worst_uv, abs(du - round(du)))
    check(worst_uv < 1e-5, "RR-M-CM-SEAM-05 imported UV u fractional parts continuous across chunk seams (both rails)",
          f"{worst_uv:.1e}")

    # normals, tangents, winding
    worst_unit = worst_orth = 0.0
    min_wind = 1.0
    signs = {1: set(), -1: set()}
    for c in chunks:
        for side in (1, -1):
            out = c[5][side]
            for N, T, b in zip(out["N"], out["T"], out["B"]):
                worst_unit = max(worst_unit, abs(norm(N) - 1))
                worst_orth = max(worst_orth, abs(dot(N, T)))
            for t in out["tris"]:
                nt = ue_triangle_normal(*(out["X"][i] for i in t))
                navg = unit(add(add(out["N"][t[0]], out["N"][t[1]]), out["N"][t[2]]))
                min_wind = min(min_wind, dot(nt, navg))
            if c is chunks[1]:
                signs[side] |= set(out["B"])                 # middle chunk: no caps, all vertices
    check(worst_unit < 1e-12 and worst_orth < 1e-12, "RR-M-CM-NORM-03 unit normals, tangents orthogonal",
          f"{worst_unit:.1e} / {worst_orth:.1e}")
    check(min_wind > 0.5, "RR-M-CM-NORM-04 every triangle front face (Cross(P2-P0,P1-P0)) agrees with normals incl. "
          "mirrored left rail and caps", f"min dot {min_wind:.4f}")
    src_signs = set(m_rail.bs)
    check(signs[1] == src_signs and signs[-1] == {-x for x in src_signs},
          "RR-M-CM-NORM-05 binormal signs computed: right = source sign, left = negated (det J < 0)",
          f"source {sorted(src_signs)}, right {sorted(signs[1])}, left {sorted(signs[-1])}")

    # Jacobian normals vs finite differences on a tapered (non-prismatic) mesh
    print("\nRR-M-CM-NORM  inverse-transpose Jacobian against finite differences")
    ctp = results["taper"]
    al_low = synthetic_alignment(pivot="LowRail")
    worst_fd = 0.0
    worst_rot = 0.0
    worst_rot_piv = {}
    n_cmp = 0
    for (alx, pivot) in ((al, "Centerline"), (al_low, "LowRail")):
        trx = Track(alx)
        cx = compile_rail_mesh(prism_mesh(SYNTH_BOX, [i / 16 for i in range(17)], scale_fn=taper(1.0)), alx)[2]
        bps = alx.breakpoints()
        for k in range(0, 289, 7):
            for i, p in enumerate(m_taper.pos):
                if p[0] in (0.0, 1.0):
                    continue
                d = k + p[0]
                s = trx.station(d)
                if min(abs(s - b) for b in bps) < 1e-3 or abs(alx.frame(s)["phi"]) < 1e-6:
                    continue
                for side in (1, -1):
                    X, N, Tx, bs, det, mu = deform_vertex(trx, s, 1.0, p, m_taper.nrm[i], m_taper.tan[i],
                                                          m_taper.bs[i], side, cx)
                    _, Nr, _, _, _, _ = deform_vertex(trx, s, 1.0, p, m_taper.nrm[i], m_taper.tan[i],
                                                      m_taper.bs[i], side, cx, "FrameRotation")
                    # independent: surface S(xi, t) of the tapered face through p, pushed through F by
                    # central differences in station (exact frames) and along the face direction
                    f, fp = taper(1.0)(p[0])
                    u0 = p[1] / f
                    # face through p: (xi, f(xi) (u0 + t e_u), v0 + t e_v) with the profile edge
                    # direction e recovered from the stored local normal (-f' u n_u, n_u, f n_v)
                    nl = m_taper.nrm[i]
                    n2 = unit((0.0, nl[1], nl[2] / f))
                    ed = (-n2[2], n2[1])

                    def F(xi, tt):
                        ff, _ = taper(1.0)(xi)
                        loc = (xi, ff * (u0 + tt * ed[0]), p[2] + tt * ed[1])
                        return deform_vertex(trx, trx.station(k + xi), 1.0, loc, (0, 1, 0), (1, 0, 0), 1.0, side, cx)[0]
                    h = 1e-4
                    dxi = mul(sub(F(p[0] + h, 0.0), F(p[0] - h, 0.0)), 0.5 / h)
                    dt = mul(sub(F(p[0], h), F(p[0], -h)), 0.5 / h)
                    nfd = unit(cross(dxi, dt))
                    if dot(nfd, N) < 0:
                        nfd = mul(nfd, -1.0)
                    worst_fd = max(worst_fd, angle(nfd, N))
                    worst_rot = max(worst_rot, angle(Nr, N))
                    worst_rot_piv[pivot] = max(worst_rot_piv.get(pivot, 0.0), angle(Nr, N))
                    n_cmp += 1
    check(worst_fd < 2e-6, "RR-M-CM-NORM-01 Jacobian normals equal finite-difference surface normals "
          "(tapered mesh, clothoids, cant ramps, both pivots)", f"{n_cmp} normals, max {math.degrees(worst_fd):.2e} deg")
    check(worst_rot_piv["Centerline"] > math.radians(0.05),
          "RR-M-CM-NORM-02 frame-rotation normals deviate measurably from the exact "
          "Jacobian normals on a non-prismatic mesh (Jacobian is the normative default)",
          f"Centerline {math.degrees(worst_rot_piv['Centerline']):.4f} deg, "
          f"LowRail {math.degrees(worst_rot_piv['LowRail']):.4f} deg")

    # ------------------------------------------------------------ equivalence with procedural
    print("\nRR-M-CM-EQ  profile-derived prism vs procedural extrusion (same stations)")
    Sa, Sb = bounds[0], bounds[1]
    c0 = chunks[0]
    out_r = build_mesh_rail_chunk(tr, m_rail, comp, plan, Sa, Sb, tr.distance(Sa), tr.distance(Sb), c0[4], 1,
                                  False, False, caps=False)
    stations = sorted(set(out_r["S"]))
    frames = [al.frame(s) for s in stations]
    dists = [al.distance(s) for s in stations]
    pm = Mesh(chunk_origin(frames[0]))
    extrude(pm, al, frames, dists, rail_proc, +1, 1.0, 0.5, 0, False, False, "RailR")
    proc = {}
    entries, _, _ = ring_layout(rail_proc, True)
    nent = len(entries)
    for i, s in enumerate(stations):
        for e in range(nent):
            proc.setdefault(s, []).append((pm.pos[i * nent + e], pm.nrm[i * nent + e]))
    worst_eq = worst_eqn_rot = worst_eqn_jac = 0.0
    matched = 0
    for c in (c0,):
        for side in (1,):
            out = out_r
            outr = build_mesh_rail_chunk(tr, m_rail, comp, plan, Sa, Sb, tr.distance(Sa), tr.distance(Sb),
                                         c[4], 1, False, False, normal_mode="FrameRotation", caps=False)
            for X, N, Nr, s in zip(out["X"], out["N"], outr["N"], out["S"]):
                cand = proc.get(s, [])
                best = min(cand, key=lambda q: norm(sub(q[0], X))) if cand else None
                if best is None or norm(sub(best[0], X)) > 1e-6:
                    continue                    # interior cut vertex on a profile edge (no ring entry)
                matched += 1
                worst_eq = max(worst_eq, norm(sub(best[0], X)))
                same = [q for q in cand if q[0] == best[0]]
                worst_eqn_rot = max(worst_eqn_rot, min(angle(q[1], Nr) for q in same))
                worst_eqn_jac = max(worst_eqn_jac, min(angle(q[1], N) for q in same))
    check(matched > 1000 and worst_eq == 0.0,
          "RR-M-CM-EQ-01 vertex positions identical to procedural rings at the same stations",
          f"{matched} vertices, max {worst_eq:.1e} m")
    check(worst_eqn_rot < 1e-12, "RR-M-CM-EQ-02 FrameRotation normals equal procedural analytic normals",
          f"{worst_eqn_rot:.1e} rad")
    check(math.degrees(worst_eqn_jac) < 0.1,
          "RR-M-CM-EQ-03 Jacobian normals within the procedural first-order twist bound (< 0.1 deg)",
          f"{math.degrees(worst_eqn_jac):.4f} deg")

    # ------------------------------------------------------------ repetition
    print("\nRR-M-CM-REP  segment repetition")
    all_s = [s for c in chunks for s in c[5][1]["S"]]
    nseg = len({k for c in chunks for (k, _) in c[5][1]["seg_bounds"]})
    check(min(all_s) == 0.0 and max(all_s) == L_al and nseg == math.ceil(D_end / 1.0),
          "RR-M-CM-REP-01 exact clip: coverage [0, L] exactly, partial last segment",
          f"{nseg} segments for d(L) = {D_end:.6f} m, last piece {D_end - math.floor(D_end):.6f} m")
    plan_fit = RepeatPlan(1.0, 0.0, D_end, mode="StretchToFit")
    ch_fit = generate(tr, m_rail, comp, plan_fit, bounds, sides=(1,))
    s_fit = [s for c in ch_fit for s in c[5][1]["S"]]
    open_fit = watertight_open_edges([c[5][1] for c in ch_fit])
    check(abs(plan_fit.lam - 1) <= 0.05 and max(s_fit) == L_al and open_fit == 0,
          "RR-M-CM-REP-02 stretch to fit: integer segment count, stretch within limit, watertight",
          f"n = {plan_fit.n}, lambda - 1 = {plan_fit.lam - 1:+.3e}")
    try:
        RepeatPlan(7.0, 0.0, 10.0, mode="StretchToFit")
        stretch_rejected = False
    except ValueError:
        stretch_rejected = True
    check(stretch_rejected, "RR-M-CM-REP-03 stretch above MaxSegmentStretch rejected (10 m range, 7 m segment)")
    # global phase / partition independence
    rnd = random.Random(4405)
    ref_bounds = {}
    part_hashes = []
    areas = []
    opens = []
    for trial in range(3):
        if trial == 0:
            bnd = bounds
        else:
            cuts = sorted(rnd.uniform(20, L_al - 20) for _ in range(2 + trial))
            bnd = [0.0] + cuts + [L_al]
        ch = generate(tr, m_rail, comp, plan, bnd, sides=(1,))
        bst = {tr.station(plan.boundary(k)) for c in ch for (k, _) in c[5][1]["seg_bounds"]}
        ref_bounds[trial] = {X for c in ch for X, s in zip(c[5][1]["X"], c[5][1]["S"]) if s in bst}
        areas.append(sum(area(c[5][1]) for c in ch))
        opens.append(watertight_open_edges([c[5][1] for c in ch]))
    same_bounds = all(ref_bounds[t] == ref_bounds[0] for t in ref_bounds)
    check(same_bounds and len(ref_bounds[0]) > 1000,
          "RR-M-CM-REP-04 segment boundary vertices bit-identical for 3 chunk partitions (global phase)",
          f"{len(ref_bounds[0])} boundary vertex positions")
    rel = max(abs(a - areas[0]) / areas[0] for a in areas)
    check(all(o == 0 for o in opens) and rel < 1e-5,
          "RR-M-CM-PART-01 different partitions: watertight, same surface within tessellation tolerance",
          f"open edges {opens}, area rel diff {rel:.1e}")

    # ------------------------------------------------------------ determinism
    h1 = out_hash(chunks[1][5][1], chunk_origin(al.frame(chunks[1][0])))
    _VL_CACHE.clear()
    tr2 = Track(al)
    again = build_mesh_rail_chunk(tr2, m_rail, comp, plan, chunks[1][0], chunks[1][1], chunks[1][2], chunks[1][3],
                                  chunks[1][4], 1, False, False)
    h2 = out_hash(again, chunk_origin(al.frame(chunks[1][0])))
    check(h1 == h2, "RR-M-CM-DET-01 regeneration produces identical float32 buffer hash", h1)

    # ------------------------------------------------------------ inner/outer rail
    print("\nRR-M-CM-LEN  rail lengths in curves")
    rail_len = {}
    for side in (1, -1):
        crown = []
        for k in range(75, 115):
            d = float(k)
            s = tr.station(d)
            crown.append(deform_vertex(tr, s, 1.0, (0.0, 0.0, 0.0), (0, 1, 0), (1, 0, 0), 1, side, comp))
        lens = [norm(sub(b[0], a[0])) for a, b in zip(crown, crown[1:])]
        mus = [0.5 * (a[5] + b[5]) for a, b in zip(crown, crown[1:])]
        rail_len[side] = (sum(lens), max(abs(l - mu) for l, mu in zip(lens, mus)))
    print(f"  39 m of d (s = 75..114 m) on the R = 60 m arc: right (inner) {rail_len[1][0]:.6f} m, left (outer) {rail_len[-1][0]:.6f} m")
    check(rail_len[1][0] < 39.0 < rail_len[-1][0] and max(rail_len[1][1], rail_len[-1][1]) < 1e-4,
          "RR-M-CM-LEN-01 inner rail compressed, outer stretched; segment chord equals stretch mu up to O(kappa^2)",
          f"max |length - mu| {max(rail_len[1][1], rail_len[-1][1]):.1e} m")

    # ------------------------------------------------------------ admissibility
    print("\nRR-M-CM-JAC  singularity and inversion detection")
    tight = {}
    for Rt in (0.45, 0.9, 60.0):
        alt = Alignment([(2.0, 1 / Rt, 1 / Rt)], [(0.0, 0.0, 0.0), (2.0, 0.0, 0.0)], [(0.0, 0.0), (2.0, 0.0)],
                        gauge=1.0, e=1.05, d_g=0.014)
        ct = compile_rail_mesh(prism_mesh(SYNTHETIC_RAIL_A, [0.0, 1.0]), alt)[2]
        code, mu = admissibility(Track(alt), [0.0, 1.0, 2.0], ct)
        tight[Rt] = (code, mu)
    check(tight[0.45][0] == "InvertedDeformation" and tight[0.9][0] == "DeformationNearSingular" and tight[60.0][0] is None,
          "RR-M-CM-JAC-01 inverted (R = 0.45 m) and near-singular (R = 0.9 m) deformations detected, R = 60 m admissible",
          ", ".join(f"R={k}: {v[0]} mu={v[1]:.3f}" for k, v in tight.items()))
    dets = []
    for c in chunks[:1]:
        for side in (1, -1):
            umin, umax, vmin, vmax = comp["bbox"]
            for s in c[4]:
                for (u, v) in ((umin, vmin), (umin, vmax), (umax, vmin), (umax, vmax)):
                    dets.append((side, deform_vertex(tr, s, 1.0, (0.0, u, v), (0, 1, 0), (1, 0, 0), 1, side, comp)[4]))
    check(all((dd > 0) == (sd > 0) for sd, dd in dets), "RR-M-CM-JAC-02 det J > 0 right rail, < 0 mirrored left rail (all bbox corners, all ring stations of chunk 0)",
          f"{len(dets)} evaluations")

    # ------------------------------------------------------------ subdivision
    print("\nRR-M-CM-SUBDIV  insufficient source subdivision")
    m_coarse = prism_mesh(SYNTH_BOX, [0.0, 10.0], tile_u=10.0)
    cc = compile_rail_mesh(m_coarse, al)[2]
    plan10 = RepeatPlan(10.0, 0.0, D_end)
    Sa, Sb = 70.0, 120.0
    nocut = build_mesh_rail_chunk(tr, m_coarse, cc, plan10, Sa, Sb, tr.distance(Sa), tr.distance(Sb), [], 1,
                                  False, False, caps=False)
    req = sample_range(al, Sa, Sb, bbox_cross_points(cc), 0.001 * SAMPLER_RESERVE, math.radians(1.0), 8.0, 0.05)[0]
    cut = build_mesh_rail_chunk(tr, m_coarse, cc, plan10, Sa, Sb, tr.distance(Sa), tr.distance(Sb), req, 1,
                                False, False, caps=False)
    e_no = dense_mesh_error(tr, m_coarse, cc, plan10, nocut, 1)
    e_cut = dense_mesh_error(tr, m_coarse, cc, plan10, cut, 1)
    print(f"  10 m box segment on the R = 60 m arc: {len(nocut['X'])} -> {len(cut['X'])} vertices, "
          f"error {e_no * 1000:.1f} mm -> {e_cut * 1000:.3f} mm")
    check(e_no > 0.05 and e_cut <= 0.001 + 1e-9, "RR-M-CM-SUBDIV-01 runtime slicing restores eps on a coarse source")
    lim = build_mesh_rail_chunk(tr, m_coarse, cc, plan10, Sa, Sb, tr.distance(Sa), tr.distance(Sb), req, 1,
                                False, False, caps=False, max_planes=2)
    check(lim["tol_not_met"] > 0, "RR-M-CM-SUBDIV-02 MaxCutPlanesPerSegment reports ToleranceNotMet",
          f"{lim['tol_not_met']} planes dropped")
    # attribute interpolation and slot preservation on the multi-material irregular mesh
    cm = results["multi"]
    om = build_mesh_rail_chunk(tr, m_multi, cm, RepeatPlan(1.0, 0.0, D_end), 70.0, 120.0, tr.distance(70.0),
                               tr.distance(120.0), req, 1, False, False, caps=False)
    slots_ok = set(om["slot"]) <= set(m_multi.slot) and set(om["slot"]) == set(m_multi.slot)
    # cut vertices: colour.g (= xi / L) equals the interpolated xi; uv.v unchanged along the cut
    worst_attr = 0.0
    for key, val in list(_VL_CACHE.items()):
        if key[0] != id(m_multi) or key[1][0] != "e":
            continue
        pos, nl, tl, bl, uvl, cl, _ = val
        worst_attr = max(worst_attr, abs(cl[1] - pos[0] / m_multi.L))
    hard_split = 0
    pos_normals = {}
    for X, N in zip(om["X"], om["N"]):
        pos_normals.setdefault(X, set()).add(tuple(round(c, 9) for c in N))
    hard_split = sum(1 for v in pos_normals.values() if len(v) > 1)
    check(slots_ok and worst_attr < 1e-12 and hard_split > 0,
          "RR-M-CM-SUBDIV-03 material slots preserved, attributes interpolated linearly, hard edges stay split",
          f"slots {sorted(set(om['slot']))}, attr err {worst_attr:.1e}, split positions {hard_split}")

    # ------------------------------------------------------------ review additions (QA M3, M4, M5, H1, L6)
    print("\nRR-M-CM-PIVOT / SNAP / FLOAT / UV  review additions")
    # PIVOT-01: analytic C' and omega against one-sided forward differences at every breakpoint
    # (one-sided rates, LowRail pivot incl. phi = 0 at cant-ramp starts and sign changes)
    worst_piv = 0.0
    n_piv = 0
    n_phi0 = 0
    for alx in (al, al_low):
        trx = Track(alx)
        for b in alx.breakpoints():
            if b >= alx.L - 1e-3:
                continue
            fr, omega, dC, _ = trx.eval(b)
            h = 1e-6
            f2 = alx.frame(b + h, "After")
            fdC = mul(sub(f2["C"], fr["C"]), 1.0 / h)
            fdR = mul(sub(f2["R"], fr["R"]), 1.0 / h)
            worst_piv = max(worst_piv, norm(sub(fdC, dC)), norm(sub(fdR, cross(omega, fr["R"]))))
            n_piv += 1
            n_phi0 += alx.pivot == "LowRail" and fr["phi"] == 0.0 and trx.cant_rate_after(b) != 0.0
    check(worst_piv < 1e-5 and n_phi0 > 0,
          "RR-M-CM-PIVOT-01 one-sided C' (incl. LowRail Delta' at phi = 0) and omega x R equal forward differences "
          "at all breakpoints", f"{n_piv} breakpoints ({n_phi0} LowRail phi = 0 ramp starts), max {worst_piv:.1e}")

    # SNAP-01: chunk seams, an interior cut plane and the range-end cap on (or within 1e-7 m of)
    # interior source slices of the irregular mesh
    ci_ = results["irregular"]
    plan_i = RepeatPlan(1.0, 0.0, D_end)
    d_seam1, d_seam2, d_end_i = 100.0 + 0.31 + 5e-8, 200.0 + 0.8, 250.0 + 0.32
    d_inner = 150.0 + 0.07
    bnd_i = [0.0, tr.station(d_seam1), tr.station(d_seam2), tr.station(d_end_i)]
    ch_i = generate(tr, m_irreg, ci_, plan_i, bnd_i, extra_stations=(tr.station(d_inner),))
    open_i = [watertight_open_edges([c[5][sd] for c in ch_i]) for sd in (1, -1)]
    warn_i = [w for c in ch_i for sd in (1, -1) for w in c[5][sd]["warnings"]]
    check(open_i == [0, 0] and "CapUnavailable" not in warn_i,
          "RR-M-CM-SNAP-01 seam, interior and cap planes snapped onto interior source slices: watertight incl. caps",
          f"open edges {open_i}, warnings {sorted(set(warn_i))}")

    # FLOAT-01: segment length not representable in float32 (H1). Positions stored as float32;
    # L_s := double(float32(end xi)); boundary vertices still take the canonical d_{k+1}
    float_res = []
    for Lf in (0.6, 1.1):
        mf = prism_mesh(SYNTHETIC_RAIL_A, [0.0, Lf], tile_u=Lf)
        mf.pos = [tuple(f32(c) for c in p) for p in mf.pos]
        mf.L = f32(Lf)
        cf_ = compile_rail_mesh(mf, al)[2]
        plan_f = RepeatPlan(mf.L, 0.0, D_end)
        bnd_f = [0.0, 30.0, 60.0]
        ch_f = generate(tr, mf, cf_, plan_f, bnd_f)
        opn = [watertight_open_edges([c[5][sd] for c in ch_f]) for sd in (1, -1)]
        bst = {tr.station(plan_f.boundary(k)) for c in ch_f for (k, _) in c[5][1]["seg_bounds"]}
        nb_v = sum(1 for c in ch_f for s_ in c[5][1]["S"] if s_ in bst)
        float_res.append((Lf, mf.L != Lf, opn, nb_v))
    check(all(nr and o == [0, 0] and nb > 0 for (_, nr, o, nb) in float_res),
          "RR-M-CM-FLOAT-01 float32 segment lengths 0.6 m / 1.1 m: canonical boundaries, watertight both rails",
          ", ".join(f"L={l}: f32 != double {nr}, open {o}, boundary vertices {nb}" for (l, nr, o, nb) in float_res))

    # REF-01 (physics review): an export with its origin elsewhere (here at the foot, offset laterally);
    # Detect recovers the crown reference point, so 2 w0 matches e and the crown meets the running surface
    shift = (0.0, 0.031, 0.152)
    msh = prism_mesh(SYNTHETIC_RAIL_A, [0.0, 1.0])
    msh.pos = [add(p, shift) for p in msh.pos]
    u_r, v_r = detect_reference_point(msh, depth=al.d_g)
    msh.pos = [(p[0], p[1] - u_r, p[2] - v_r) for p in msh.pos]
    e_r, _, c_r = compile_rail_mesh(msh, al)
    u0, v0 = detect_reference_point(m_rail, depth=al.d_g)
    check(e_r == [] and abs(2 * c_r["w0"] - al.e) <= 0.002 and abs(u_r - shift[1] - u0) < 1e-12,
          "RR-M-CM-REF-01 Detect recovers the crown reference point of a shifted export (|2 w0 - e| <= 2 mm)",
          f"detected ({u_r - shift[1]:+.6f}, {v_r - shift[2]:+.6f}) m relative to the profile origin, "
          f"2 w0 - e = {(2 * c_r['w0'] - al.e) * 1000:+.3f} mm")

    # RS-01 (physics review): rendered rail head vs RailwayTrack running-surface points R_rs / L_rs.
    # Along U through C +- (e/2) R the head top lies at z_top (inclined slice); exact at vertex stations
    segs0 = slice_polygon_segments(m_rail, 0.5)
    cb0, sb0 = math.cos(comp["beta"]), math.sin(comp["beta"])
    incl = [((p0[0] * cb0 - p0[1] * sb0, p0[0] * sb0 + p0[1] * cb0),
             (p1[0] * cb0 - p1[1] * sb0, p1[0] * sb0 + p1[1] * cb0)) for p0, p1 in segs0]
    z_top = max(vertical_hits(incl, al.e / 2 - comp["w0"]))
    worst_rs = 0.0
    for alx in (al, al_low):
        trx = Track(alx)
        cx = compile_rail_mesh(prism_mesh(SYNTHETIC_RAIL_A, [0.0, 1.0]), alx)[2]
        for s_ in [i * 2.9 for i in range(101)]:
            fr = alx.frame(s_)
            for sd in (1, -1):
                up = alx.e / 2 - cx["w0"]                      # inclined u' of the R_rs line
                ul, vl = up * cb0 + z_top * sb0, -up * sb0 + z_top * cb0
                X = deform_vertex(trx, s_, 1.0, (0.5, ul, vl), (0, 1, 0), (1, 0, 0), 1, sd, cx)[0]
                rs = add(fr["C"], mul(fr["R"], sd * alx.e / 2))
                rel = sub(X, rs)
                worst_rs = max(worst_rs, abs(dot(rel, fr["R"])), abs(dot(rel, fr["U"]) - z_top))
    check(abs(z_top) <= 0.001 and worst_rs < 1e-12,
          "RR-M-CM-RS-01 rendered head top meets RailwayTrack running-surface points (both rails, both pivots)",
          f"head-top height at R_rs/L_rs {z_top * 1000:+.3f} mm, lateral w0 - e/2 = {(comp['w0'] - al.e / 2) * 1000:+.3f} mm, "
          f"map residual {worst_rs:.1e} m")

    # UV-01: TrackDistance UV mode, both rails, fractional continuity across chunk seams
    ch_td = generate(tr, m_rail, comp, plan, bounds, uv_mode="TrackDistance")
    worst_td = 0.0
    for (ca, cb_) in zip(ch_td, ch_td[1:]):
        S = ca[1]
        for side in (1, -1):
            A = {(X, round(f32(uv[1]), 6)): f32(uv[0]) for X, uv, s_ in zip(ca[5][side]["X"], ca[5][side]["UV"],
                                                                            ca[5][side]["S"]) if s_ == S}
            for X, uv, s_ in zip(cb_[5][side]["X"], cb_[5][side]["UV"], cb_[5][side]["S"]):
                key = (X, round(f32(uv[1]), 6))
                if s_ == S and key in A:
                    du = abs(f32(uv[0]) - A[key])
                    worst_td = max(worst_td, abs(du - round(du)))
    check(worst_td < 1e-5, "RR-M-CM-UV-01 TrackDistance UV u fractional parts continuous across chunk seams (both rails)",
          f"{worst_td:.1e}")

    # ------------------------------------------------------------ large coordinates, gauges, cant
    print("\nRR-M-CM-LARGE / GAUGE / CANT")
    al_far = synthetic_alignment(x0=75000.0, y0=76000.0)
    trf = Track(al_far)
    cf = compile_rail_mesh(prism_mesh(SYNTHETIC_RAIL_A, [0.0, 1.0]), al_far)[2]
    Sa, Sb = 100.0, 200.0
    of = build_mesh_rail_chunk(trf, m_rail, cf, RepeatPlan(1.0, 0.0, al_far.distance(al_far.L)), Sa, Sb,
                               trf.distance(Sa), trf.distance(Sb), [Sa, Sb], 1, False, False, caps=False)
    org = chunk_origin(al_far.frame(Sa))
    worst_far = max(norm(sub(tuple(f32(c - o) + o for c, o in zip(X, org)), X)) for X in of["X"])
    check(worst_far < 2e-5, "RR-M-CM-LARGE-01 ~107 km from origin: chunk-local float32 error", f"{worst_far:.2e} m")
    gauge_res = []
    for (G, e) in ((1.000, 1.050), (1.435, 1.500)):
        alg = synthetic_alignment(e=e)
        alg.gauge = G
        cg = compile_rail_mesh(prism_mesh(SYNTHETIC_RAIL_A, [0.0, 1.0]), alg)[2]
        trg = Track(alg)
        cbb, sbb = math.cos(cg["beta"]), math.sin(cg["beta"])
        # gauge point in local (u, v): inclined (u_g, -d_G) rotated back by -beta
        ug, vg = cg["ug"], -alg.d_g
        ul, vl = ug * cbb + vg * sbb, -ug * sbb + vg * cbb
        worst_g = 0.0
        for s in [i * 2.9 for i in range(101)]:
            Xr = deform_vertex(trg, s, 1.0, (0.5, ul, vl), (0, 1, 0), (1, 0, 0), 1, 1, cg)[0]
            Xl = deform_vertex(trg, s, 1.0, (0.5, ul, vl), (0, 1, 0), (1, 0, 0), 1, -1, cg)[0]
            fr = alg.frame(s)
            Rg = sub(add(fr["C"], mul(fr["R"], G / 2)), mul(fr["U"], alg.d_g))
            Lg = sub(sub(fr["C"], mul(fr["R"], G / 2)), mul(fr["U"], alg.d_g))
            worst_g = max(worst_g, norm(sub(Xr, Rg)), norm(sub(Xl, Lg)))
        gauge_res.append((G, worst_g))
    check(all(w < 1e-12 for _, w in gauge_res),
          "RR-M-CM-GAUGE-02 metre and standard gauge: mesh gauge points coincide with RailwayTrack gauge points",
          ", ".join(f"G={g}: {w:.1e} m" for g, w in gauge_res))
    worst_cant = 0.0
    seen = set()
    for s in [i * 0.725 for i in range(401)]:
        fr = al.frame(s)
        if fr["h"] == 0:
            continue
        seen.add(fr["h"] > 0)
        Xr = deform_vertex(tr, s, 1.0, (0.0, 0.0, 0.0), (0, 1, 0), (1, 0, 0), 1, 1, comp)[0]
        Xl = deform_vertex(tr, s, 1.0, (0.0, 0.0, 0.0), (0, 1, 0), (1, 0, 0), 1, -1, comp)[0]
        dh = dot(sub(Xl, Xr), fr["U0"])
        worst_cant = max(worst_cant, abs(dh - 2 * comp["w0"] / al.e * fr["h"]))
    check(worst_cant < 1e-12 and seen == {True, False},
          "RR-M-CM-CANT-01 positive and negative cant: crown height difference (2 w0/e) h, cant applied once",
          f"{worst_cant:.1e} m")

    print()
    if FAILURES:
        print(f"{len(FAILURES)} FAILED: {FAILURES}")
        return 1
    print("ALL CHECKS PASSED")
    return 0


if __name__ == "__main__":
    sys.exit(main())
