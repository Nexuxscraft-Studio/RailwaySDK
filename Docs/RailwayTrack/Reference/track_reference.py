#!/usr/bin/env python3
"""
REFERENCE PROTOTYPE - NOT PRODUCTION CODE.

Isolated mathematical reference calculations for RailwayTrack Build 003
(architecture verification only). Standard library only; no third-party
packages. All parameters are synthetic test values, not real railway data.

Purpose:
  1. Produce high-precision reference values (Python `decimal`, 50 digits)
     for straight, arc and clothoid test cases in VALIDATION_AND_TESTS.md.
  2. Measure the error of the proposed double-precision Gauss-Legendre
     clothoid evaluation (MATHEMATICS.md section 4) against the reference.
  3. Measure long-chain error accumulation for chained start poses.
  4. Compare parabolic and circular vertical curves.

Conventions (see COORDINATE_SYSTEM.md): route-local X forward, Y right,
Z up; heading psi measured from +X towards +Y; curvature kappa = dpsi/ds,
positive = right-hand curve; s = horizontal station in metres.

Run:  python track_reference.py
Results quoted in the documents were produced with CPython 3.11.0 on Windows.
"""
from __future__ import annotations

import math
import time
from decimal import Decimal as D, getcontext

getcontext().prec = 50

# ---------------------------------------------------------------- decimal math
def d_pi() -> D:
    getcontext().prec += 5
    three = D(3)
    lasts, t, s, n, na, d, da = 0, three, 3, 1, 0, 0, 24
    while s != lasts:
        lasts = s
        n, na = n + na, na + 8
        d, da = d + da, da + 32
        t = (t * n) / d
        s += t
    getcontext().prec -= 5
    return +s


PI = d_pi()
TWO_PI = 2 * PI


def d_reduce(x: D) -> D:
    k = (x / TWO_PI).to_integral_value()
    return x - k * TWO_PI


def d_sin(x: D) -> D:
    x = d_reduce(x)
    getcontext().prec += 5
    i, lasts, s, fact, num, sign = 1, 0, x, 1, x, 1
    while s != lasts:
        lasts = s
        i += 2
        fact *= i * (i - 1)
        num *= x * x
        sign *= -1
        s += num / fact * sign
    getcontext().prec -= 5
    return +s


def d_cos(x: D) -> D:
    x = d_reduce(x)
    getcontext().prec += 5
    i, lasts, s, fact, num, sign = 0, 0, D(1), 1, D(1), 1
    while s != lasts:
        lasts = s
        i += 2
        fact *= i * (i - 1)
        num *= x * x
        sign *= -1
        s += num / fact * sign
    getcontext().prec -= 5
    return +s


def d_sqrt(x: D) -> D:
    return x.sqrt()


def d_asinh(x: D) -> D:
    return (x + d_sqrt(x * x + 1)).ln()


# --------------------------------------------- exact (50 digit) clothoid piece
def d_piece(alpha: D, beta: D, h: D) -> tuple[D, D]:
    """Integral_0^h exp(i(alpha u + beta u^2)) du as (re, im) by power series.

    E(u) = exp(i p(u)), p(u) = alpha u + beta u^2, E' = i p'(u) E, so the
    Taylor coefficients obey e_{k+1} = i(alpha e_k + 2 beta e_{k-1})/(k+1).
    Callers keep |alpha h| + |beta h^2| <= ~0.5 rad so the series is benign.
    """
    er_prev, ei_prev = D(0), D(0)      # e_{-1}
    er, ei = D(1), D(0)                # e_0
    hp = h                             # h^{k+1}
    re = er * hp
    im = ei * hp
    k = 0
    eps = D(10) ** (-(getcontext().prec + 2))
    while True:
        # i * (alpha e_k + 2 beta e_{k-1}) / (k+1)
        tr = alpha * er + 2 * beta * er_prev
        ti = alpha * ei + 2 * beta * ei_prev
        nr, ni = -ti / (k + 1), tr / (k + 1)
        er_prev, ei_prev, er, ei = er, ei, nr, ni
        k += 1
        hp *= h
        dr, di = er * hp / (k + 1), ei * hp / (k + 1)
        re += dr
        im += di
        # Coefficients can vanish individually (e.g. alpha = 0 gives e_odd = 0),
        # so stop only when two consecutive coefficient terms are negligible.
        small = abs(er) * hp < eps and abs(ei) * hp < eps
        prev_small = abs(er_prev) * hp / h < eps and abs(ei_prev) * hp / h < eps
        if k > 4 and small and prev_small:
            break
    return re, im


def d_eval_element(x0: D, y0: D, psi0: D, k0: D, k1: D, length: D, s: D,
                   max_phase: D = D("0.25")):
    """Exact-reference pose (x, y, psi, kappa) at station s inside an element
    with linear curvature k0 -> k1 over `length` (straight/arc/clothoid)."""
    c = (k1 - k0) / length
    x, y, psi, kap = x0, y0, psi0, k0
    done = D(0)
    while done < s:
        # piece length limited by phase variation
        kmax = max(abs(kap), abs(kap + c * (s - done)))
        h = s - done
        if kmax > 0:
            h = min(h, max_phase / kmax)
        if abs(c) > 0:
            h = min(h, d_sqrt(2 * max_phase / abs(c)))
        re, im = d_piece(kap, c / 2, h)
        cp, sp = d_cos(psi), d_sin(psi)
        x += cp * re - sp * im
        y += sp * re + cp * im
        psi += kap * h + c * h * h / 2
        kap += c * h
        done += h
    return x, y, psi, kap


# ----------------------------------------------- proposed double-precision method
GL_CACHE: dict[int, tuple[list[float], list[float]]] = {}


def gauss_legendre(n: int):
    if n in GL_CACHE:
        return GL_CACHE[n]
    xs, ws = [], []
    for i in range(1, n + 1):
        x = math.cos(math.pi * (i - 0.25) / (n + 0.5))
        for _ in range(100):
            p0, p1 = 1.0, x
            for k in range(2, n + 1):
                p0, p1 = p1, ((2 * k - 1) * x * p1 - (k - 1) * p0) / k
            dp = n * (x * p1 - p0) / (x * x - 1)
            dx = p1 / dp
            x -= dx
            if abs(dx) < 1e-16:
                break
        xs.append(x)
        ws.append(2 / ((1 - x * x) * dp * dp))
    GL_CACHE[n] = (xs, ws)
    return xs, ws


def f_eval_element(x0, y0, psi0, k0, k1, length, s, n=8, theta=1.0):
    """Proposed production algorithm (double): composite Gauss-Legendre of
    order n on pieces with |kappa|_max * h <= theta (heading budget)."""
    if length <= 0:
        raise ValueError
    c = (k1 - k0) / length
    if c == 0.0 and k0 == 0.0:                       # straight, closed form
        return x0 + s * math.cos(psi0), y0 + s * math.sin(psi0), psi0, 0.0
    if c == 0.0:                                     # arc, closed form via sinc
        half = 0.5 * k0 * s
        sinc = 1.0 + half * half * (half * half / 120 - 1 / 6) if abs(half) < 1e-3 else math.sin(half) / half
        chord = s * sinc
        mid = psi0 + half
        return x0 + chord * math.cos(mid), y0 + chord * math.sin(mid), psi0 + k0 * s, k0
    xs, ws = gauss_legendre(n)
    kmax = max(abs(k0), abs(k0 + c * s))
    pieces = max(1, math.ceil(kmax * s / theta))
    h = s / pieces
    dx = dy = 0.0
    for p in range(pieces):
        a = p * h
        sx = sy = 0.0
        for xi, wi in zip(xs, ws):
            t = a + 0.5 * h * (xi + 1.0)
            ph = k0 * t + 0.5 * c * t * t           # heading change from psi0
            sx += wi * math.cos(ph)
            sy += wi * math.sin(ph)
        dx += 0.5 * h * sx
        dy += 0.5 * h * sy
    cp, sp = math.cos(psi0), math.sin(psi0)
    return (x0 + cp * dx - sp * dy, y0 + sp * dx + cp * dy,
            psi0 + k0 * s + 0.5 * c * s * s, k0 + c * s)


def fmt(v, digits=15) -> str:
    """Round a 50-digit Decimal directly (no float round-trip)."""
    if isinstance(v, D):
        return str(v.quantize(D(1).scaleb(-digits)))
    return f"{v:.{digits}f}"


# ------------------------------------------------------------------ reports
def report_reference_cases():
    print("== Reference cases (50-digit decimal; start pose (0,0,0)) ==")
    cases = [
        ("H1 straight L=100", "0", "0", "100"),
        ("H2 arc right R=100 L=50", "0.01", "0.01", "50"),
        ("H3 arc left R=100 L=50", "-0.01", "-0.01", "50"),
        ("H4 arc quarter circle R=100 L=50*pi", "0.01", "0.01", str(PI * 50)),
        ("H5 clothoid 0->1/200 L=60", "0", "0.005", "60"),
        ("H6 clothoid 1/300->1/150 L=40", str(D(1) / 300), str(D(1) / 150), "40"),
        ("H7 clothoid -1/200->+1/200 L=80 (inflection)", "-0.005", "0.005", "80"),
        ("H8 clothoid 1/200->0 L=60", "0.005", "0", "60"),
        ("H9 near-arc 1/500 -> 1/500+1e-12 L=100", "0.002", str(D("0.002") + D("1e-12")), "100"),
        ("H10 tight clothoid 0->1/20 L=200 (5 rad)", "0", "0.05", "200"),
    ]
    out = []
    for name, k0s, k1s, ls in cases:
        k0, k1, L = D(k0s), D(k1s), D(ls)
        x, y, psi, kap = d_eval_element(D(0), D(0), D(0), k0, k1, L, L)
        fx, fy, fpsi, _ = f_eval_element(0.0, 0.0, 0.0, float(k0), float(k1), float(L), float(L))
        err = math.hypot(fx - float(x), fy - float(y))
        print(f"{name}\n   end x={fmt(x)} y={fmt(y)} psi={fmt(psi)} rad kappa={fmt(kap)}"
              f"\n   GL8/theta=1 double error = {err:.3e} m, heading error = {abs(fpsi-float(psi)):.3e} rad")
        out.append((name, x, y, psi))
    # mid-station sample for H5
    x, y, psi, _ = d_eval_element(D(0), D(0), D(0), D(0), D("0.005"), D(60), D(30))
    print(f"H5 at s=30: x={fmt(x)} y={fmt(y)} psi={fmt(psi)}")
    # H2 closed form check: centre at (0, R) for right curve from origin heading +X
    x, y, psi, _ = d_eval_element(D(0), D(0), D(0), D("0.01"), D("0.01"), D(50), D(50))
    print(f"H2 closed form: x=R sin(0.5)={fmt(100*d_sin(D('0.5')))} y=R(1-cos0.5)={fmt(100*(1-d_cos(D('0.5'))))}")
    return out


def report_gl_study():
    print("\n== Gauss-Legendre order/heading-budget study (double vs 50-digit) ==")
    test = [("0->1/200 L60", 0.0, 0.005, 60.0), ("1/300->1/150 L40", 1 / 300, 1 / 150, 40.0),
            ("-1/200->1/200 L80", -0.005, 0.005, 80.0), ("0->1/20 L200", 0.0, 0.05, 200.0),
            ("1/50->1/2000 L300", 0.02, 0.0005, 300.0), ("0->1/150 L1000", 0.0, 1 / 150, 1000.0),
            ("-1/30->1/30 L400", -1 / 30, 1 / 30, 400.0), ("1/10000->1/9000 L5000", 1e-4, 1 / 9000, 5000.0)]
    refs = {}
    for name, k0, k1, L in test:
        refs[name] = d_eval_element(D(0), D(0), D(0), D(repr(k0)), D(repr(k1)), D(repr(L)), D(repr(L)))
    print("n  theta  max_err_m")
    for n in (4, 5, 6, 8):
        for theta in (0.25, 0.5, 1.0, 2.0):
            worst = 0.0
            for name, k0, k1, L in test:
                x, y, _, _ = refs[name]
                fx, fy, _, _ = f_eval_element(0.0, 0.0, 0.0, k0, k1, L, L, n=n, theta=theta)
                worst = max(worst, math.hypot(fx - float(x), fy - float(y)))
            print(f"{n}  {theta:<5}  {worst:.2e}")


def report_small_dkappa():
    print("\n== Small curvature change: clothoid vs arc continuity (double) ==")
    for dk in (1e-6, 1e-9, 1e-12, 1e-15, 0.0):
        fx, fy, _, _ = f_eval_element(0, 0, 0, 0.002, 0.002 + dk, 100.0, 100.0)
        ax, ay, _, _ = f_eval_element(0, 0, 0, 0.002, 0.002, 100.0, 100.0)
        # analytic first-order offset of end point: lateral ~ dk*L^2/6
        print(f"dk={dk:.0e}: |clothoid-arc| = {math.hypot(fx-ax, fy-ay):.3e} m (first-order dk L^2/6 = {dk*100*100/6:.3e})")


def long_chain_elements(n_elem=600):
    """Deterministic synthetic chain (no RNG, reproducible in C++).

    Element i: kind = i % 3, length = LENGTHS[i % 4]; kind 0 is a clothoid to
    curvature CURV[(i // 3) % 6], kind 1 an arc/straight of length L at the
    current curvature, kind 2 the same with length L/2.
    """
    LENGTHS = (80.0, 100.0, 120.0, 150.0)
    CURV = (1 / 400, 0.0, -1 / 250, 1 / 800, -1 / 400, 0.0)
    elems, k = [], 0.0
    for i in range(n_elem):
        L = LENGTHS[i % 4]
        kind = i % 3
        if kind == 0:
            k_new = CURV[(i // 3) % 6]
            elems.append((k, k_new, L)); k = k_new
        elif kind == 1:
            elems.append((k, k, L))
        else:
            elems.append((k, k, L / 2))
    return elems


def report_long_chain(n_elem=600):
    print(f"\n== Long chain T-LONG-1: {n_elem} elements, start pose of each element = previous end ==")
    elems = long_chain_elements(n_elem)
    total = sum(e[2] for e in elems)
    t0 = time.time()
    x = y = psi = D(0)
    fx = fy = fpsi = 0.0
    worst = 0.0
    for k0, k1, L in elems:
        x, y, psi, _ = d_eval_element(x, y, psi, D(repr(k0)), D(repr(k1)), D(repr(L)), D(repr(L)))
        fx, fy, fpsi, _ = f_eval_element(fx, fy, fpsi, k0, k1, L, L)
        worst = max(worst, math.hypot(fx - float(x), fy - float(y)))
    print(f"total horizontal length {total:.1f} m; reference end x={fmt(x, 9)} y={fmt(y, 9)} psi={fmt(psi, 15)}")
    print(f"double chain: final |dP| = {math.hypot(fx-float(x), fy-float(y)):.3e} m; max |dP| along chain = {worst:.3e} m; "
          f"final heading error {abs(fpsi-float(psi)):.3e} rad ({time.time()-t0:.1f}s)")


def report_profile():
    print("\n== Vertical profile reference V4 (PVI list, parabolic curves) ==")
    # PVIs: (station, elevation, vertical curve length); synthetic values
    pvis = [(D(0), D("100.0"), D(0)), (D(200), D("104.0"), D(80)),
            (D(500), D("98.0"), D(120)), (D(800), D("98.0"), D(0))]
    grades = [(pvis[i + 1][1] - pvis[i][1]) / (pvis[i + 1][0] - pvis[i][0]) for i in range(len(pvis) - 1)]

    def z_g(s: D):
        # locate vertical curve
        for k in range(1, len(pvis) - 1):
            sk, zk, Lk = pvis[k]
            if Lk > 0 and sk - Lk / 2 <= s <= sk + Lk / 2:
                g0, g1 = grades[k - 1], grades[k]
                u = s - (sk - Lk / 2)
                z = zk - g0 * Lk / 2 + g0 * u + (g1 - g0) / (2 * Lk) * u * u
                return z, g0 + (g1 - g0) * u / Lk, (g1 - g0) / Lk
        for k in range(len(pvis) - 1):
            if pvis[k][0] <= s <= pvis[k + 1][0]:
                return pvis[k][1] + grades[k] * (s - pvis[k][0]), grades[k], D(0)
        raise ValueError(s)
    print("grades:", [float(g) for g in grades])
    for s in ("0", "100", "160", "180", "200", "220", "240", "300", "440", "500", "560", "700", "800"):
        z, g, zpp = z_g(D(s))
        print(f"  s={s:>4}: z={fmt(z, 12)} g={fmt(g, 12)} z''={fmt(zpp, 12)}")
    # 3D length of whole profile, piecewise exact
    F = lambda g: (g * d_sqrt(1 + g * g) + d_asinh(g)) / 2
    bounds = [D(0), D(160), D(240), D(440), D(560), D(800)]
    total = D(0)
    for a, b in zip(bounds[:-1], bounds[1:]):
        _, ga, _ = z_g(a + D("1e-30")); _, gb, _ = z_g(b - D("1e-30"))
        if abs(gb - ga) < D("1e-25"):
            total += (b - a) * d_sqrt(1 + ga * ga)
        else:
            total += (F(gb) - F(ga)) / ((gb - ga) / (b - a))
    print(f"  3D length over [0, 800] = {fmt(total, 12)} m (horizontal 800 m)")


def report_cant_profile():
    print("\n== Cant profile reference C2 (linear ramps, e = 1.1 m synthetic) ==")
    pts = [(0.0, 0.0), (50.0, 0.0), (110.0, 0.066), (300.0, 0.066), (360.0, 0.0)]
    e = 1.1
    for s in (0.0, 50.0, 80.0, 110.0, 200.0, 330.0, 360.0):
        for (s0, h0), (s1, h1) in zip(pts[:-1], pts[1:]):
            if s0 <= s <= s1:
                h = h0 + (h1 - h0) * (s - s0) / (s1 - s0)
                dh = (h1 - h0) / (s1 - s0)
                break
        print(f"  s={s:>5}: h={h:.15f} m phi={math.asin(h/e):.15f} rad dh/ds={dh:.15f}")


def frame(psi, g, phi):
    th = math.atan(g)
    T = (math.cos(th) * math.cos(psi), math.cos(th) * math.sin(psi), math.sin(th))
    Rh = (-math.sin(psi), math.cos(psi), 0.0)
    U0 = (-math.sin(th) * math.cos(psi), -math.sin(th) * math.sin(psi), math.cos(th))
    R = tuple(math.cos(phi) * a - math.sin(phi) * b for a, b in zip(Rh, U0))
    U = tuple(math.sin(phi) * a + math.cos(phi) * b for a, b in zip(Rh, U0))
    return T, R, U, U0


def cross(a, b):
    return (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0])


def report_frame():
    print("\n== Track frame reference F1 (straight psi0=0.3, grade 0.02, cant 0.055, e=1.1, z0=10) ==")
    psi, g, h, e, s = 0.3, 0.02, 0.055, 1.1, 10.0
    phi = math.asin(h / e)
    T, R, U, U0 = frame(psi, g, phi)
    P = (s * math.cos(psi), s * math.sin(psi), 10.0 + g * s)
    print(f"  phi={phi:.15f} theta={math.atan(g):.15f}")
    for name, v in (("P", P), ("T", T), ("R", R), ("U", U)):
        print(f"  {name} = ({v[0]:.15f}, {v[1]:.15f}, {v[2]:.15f})")
    c = cross(T, R)
    print(f"  |TxR - U| = {math.dist(c, U):.2e}")
    for pivot, delta in (("Centerline", 0.0), ("LowRail", 0.5 * e * abs(math.sin(phi)))):
        C = tuple(p + delta * u for p, u in zip(P, U0))
        L = tuple(c_ - 0.5 * e * r for c_, r in zip(C, R))
        Rr = tuple(c_ + 0.5 * e * r for c_, r in zip(C, R))
        dU0 = sum((l - r) * u for l, r, u in zip(L, Rr, U0))
        print(f"  {pivot}: C=({C[0]:.15f}, {C[1]:.15f}, {C[2]:.15f})")
        print(f"     left rail =({L[0]:.15f}, {L[1]:.15f}, {L[2]:.15f})")
        print(f"     right rail=({Rr[0]:.15f}, {Rr[1]:.15f}, {Rr[2]:.15f})")
        print(f"     (left-right).U0 = {dU0:.15f} (= h), vertical diff = {L[2]-Rr[2]:.15f} (= h cos(theta) = {h*math.cos(math.atan(g)):.15f})")


def report_vertical():
    print("\n== Vertical curves: parabola vs circle, 3D length ==")
    for R, g1, g2 in ((2000.0, -0.02, 0.02), (1000.0, 0.04, -0.04), (5000.0, 0.0, 0.025)):
        dg = g2 - g1
        L = R * abs(dg)               # parabola length for nominal radius R
        # parabola: z = g1 s + (dg/(2L)) s^2 ; circle tangent to both grades
        th1, th2 = math.atan(g1), math.atan(g2)
        worst = 0.0
        # circle in (s,z): centre offset normal to grade line at the curve start of the circle
        # tangent length of circle T = R tan(|th2-th1|/2) measured along each grade line
        Tc = R * math.tan(abs(th2 - th1) / 2)
        Tp = L / 2
        # Both curves share the PVI at s=0,z=0. Sample the vertical gap at fixed s.
        sgn = 1.0 if dg > 0 else -1.0
        # circle: start point on grade 1 at distance Tc before PVI
        sx0 = -Tc * math.cos(th1); sz0 = -Tc * math.sin(th1)
        cx = sx0 - sgn * R * math.sin(th1); cz = sz0 + sgn * R * math.cos(th1)
        for i in range(0, 201):
            s = -Tp + L * i / 200
            zp = g1 * (s + Tp) - g1 * Tp + (dg / (2 * L)) * (s + Tp) ** 2 if True else 0
            # circle height at s (inside circle span), else on tangents
            sx1 = Tc * math.cos(th2)
            if sx0 <= s <= sx1:
                zc = cz - sgn * math.sqrt(R * R - (s - cx) ** 2)
            elif s < sx0:
                zc = g1 * s
            else:
                zc = g2 * s
            worst = max(worst, abs(zp - zc))
        # 3D length of parabola, closed form
        F = lambda g: 0.5 * (g * math.sqrt(1 + g * g) + math.asinh(g))
        a = dg / L
        len3d = (F(g2) - F(g1)) / a
        print(f"R={R:.0f} m g1={g1} g2={g2}: parabola L={L:.3f} m, circle tangent {2*Tc:.4f} m, "
              f"max |z_par - z_circ| = {worst*1000:.4f} mm, parabola 3D length = {len3d:.9f} m")
    # exact reference for test V3 (decimal)
    g0, g1, L = D("-0.02"), D("0.02"), D("80")
    a = (g1 - g0) / L
    F = lambda g: (g * d_sqrt(1 + g * g) + d_asinh(g)) / 2
    print(f"V3 reference: 3D length of parabola g -0.02 -> +0.02 over 80 m = {fmt((F(g1)-F(g0))/a)} m")
    print(f"V1 reference: 3D length of constant grade 0.025 over 100 m = {fmt(100*d_sqrt(1+D('0.025')**2))} m")


def report_cant():
    print("\n== Cant reference ==")
    e = D("1.1")   # synthetic cant reference width
    for h in ("0.055", "0.11", "-0.055"):
        hh = D(h)
        phi = math.asin(float(hh / e))
        print(f"h={h} m e=1.1 m -> phi = asin(h/e) = {phi:.15f} rad; small-angle h/e = {float(hh/e):.15f} "
              f"(diff {phi-float(hh/e):.2e})")


def report_join():
    print("\n== Chained alignment J1: straight 100 / clothoid 0->1/200 L60 / arc 1/200 L50 / clothoid 1/200->0 L60 / straight 100 ==")
    elems = [(D(0), D(0), D(100)), (D(0), D("0.005"), D(60)), (D("0.005"), D("0.005"), D(50)),
             (D("0.005"), D(0), D(60)), (D(0), D(0), D(100))]
    x = y = psi = D(0)
    st = D(0)
    for k0, k1, L in elems:
        x, y, psi, _ = d_eval_element(x, y, psi, k0, k1, L, L)
        st += L
        print(f"  end of element at s={st}: x={fmt(x)} y={fmt(y)} psi={fmt(psi)}")
    print("\n== Hairpin P3: straight 100 / arc 1/20 over 20*pi / straight 100 ==")
    x, y, psi, _ = d_eval_element(D(100), D(0), D(0), D("0.05"), D("0.05"), 20 * PI, 20 * PI)
    print(f"  arc end: x={fmt(x)} y={fmt(y)} psi={fmt(psi)}; second minimum station = {fmt(100 + 20 * PI + 50)}")


class KnotClothoid:
    """Normative MATHEMATICS 4.3 algorithm (double): knots at uniform pieces with
    K*h <= theta, element-local knot positions, GL-8 of the phase relative to the
    knot heading for the partial piece."""

    def __init__(self, x0, y0, psi0, k0, k1, length, n=8, theta=1.0):
        self.x0, self.y0, self.psi0, self.k0, self.L, self.n = x0, y0, psi0, k0, length, n
        self.c = (k1 - k0) / length
        K = max(abs(k0), abs(k1))
        self.N = max(1, math.ceil(K * length / theta))
        self.h = length / self.N
        self.knots = []           # (u_k, dpsi_k (rel psi0), kappa_k, px_k, py_k) element-local
        px = py = 0.0
        for k in range(self.N + 1):
            u = k * self.h
            dpsi = self.k0 * u + 0.5 * self.c * u * u
            kap = self.k0 + self.c * u
            self.knots.append((u, dpsi, kap, px, py))
            if k < self.N:
                qx, qy = self._q(kap, self.h)
                cp, sp = math.cos(dpsi), math.sin(dpsi)
                px += cp * qx - sp * qy
                py += sp * qx + cp * qy

    def _q(self, a, tau):
        xs, ws = gauss_legendre(self.n)
        sx = sy = 0.0
        for xi, wi in zip(xs, ws):
            t = 0.5 * tau * (xi + 1.0)
            ph = a * t + 0.5 * self.c * t * t
            sx += wi * math.cos(ph)
            sy += wi * math.sin(ph)
        return 0.5 * tau * sx, 0.5 * tau * sy

    def eval(self, u):
        k = min(self.N - 1, int(u // self.h))
        uk, dpsi, kap, px, py = self.knots[k]
        qx, qy = self._q(kap, u - uk)
        psik = self.psi0 + dpsi
        c0, s0 = math.cos(self.psi0), math.sin(self.psi0)
        ck, sk = math.cos(psik), math.sin(psik)
        return (self.x0 + c0 * px - s0 * py + ck * qx - sk * qy,
                self.y0 + s0 * px + c0 * py + sk * qx + ck * qy)


def report_knot_algorithm():
    print("\n== Normative knot algorithm (GL-8, theta=1): end AND mid-element queries vs 50-digit ==")
    cases = [("H5 0->1/200 L60", 0.0, 0.005, 60.0), ("H6 1/300->1/150 L40", 1 / 300, 1 / 150, 40.0),
             ("H7 -1/200->1/200 L80", -0.005, 0.005, 80.0), ("H8 1/200->0 L60", 0.005, 0.0, 60.0),
             ("H9 near-arc L100", 0.002, 0.002 + 1e-12, 100.0), ("H10 0->1/20 L200", 0.0, 0.05, 200.0),
             ("0->1/150 L1000", 0.0, 1 / 150, 1000.0), ("-1/30->1/30 L400", -1 / 30, 1 / 30, 400.0),
             ("1/10000->1/9000 L5000", 1e-4, 1 / 9000, 5000.0)]
    overall = 0.0
    for name, k0, k1, L in cases:
        kc = KnotClothoid(0.0, 0.0, 0.0, k0, k1, L)
        worst = 0.0
        samples = 41
        for i in range(samples):
            u = L * i / (samples - 1)
            if 0 < i < samples - 1 and i % 7 == 3:
                u = u + 0.123456789          # off-grid station
            x, y, _, _ = d_eval_element(D(0), D(0), D(0), D(repr(k0)), D(repr(k1)), D(repr(L)), D(repr(u)))
            fx, fy = kc.eval(u)
            worst = max(worst, math.hypot(fx - float(x), fy - float(y)))
        overall = max(overall, worst)
        print(f"  {name}: knots N={kc.N}, max error over {samples} stations = {worst:.2e} m (rel {worst/L:.1e})")
    print(f"  overall max = {overall:.2e} m")


def report_frame_sweep():
    print("\n== Frame property sweep (1000 deterministic (psi, g, h) triples, e = 1.1) ==")
    worst = 0.0
    state = 12345
    for _ in range(1000):
        vals = []
        for _ in range(3):
            state = (1103515245 * state + 12345) % 2147483648   # LCG, reproducible in C++
            vals.append(state / 2147483648.0)
        psi = -math.pi + 2 * math.pi * vals[0]
        g = -0.1 + 0.2 * vals[1]
        h = -0.15 + 0.3 * vals[2]
        T, R, U, _ = frame(psi, g, math.asin(h / 1.1))
        dots = [abs(sum(a * b for a, b in zip(T, R))), abs(sum(a * b for a, b in zip(T, U))),
                abs(sum(a * b for a, b in zip(R, U)))]
        norms = [abs(math.sqrt(sum(a * a for a in v)) - 1) for v in (T, R, U)]
        cr = math.dist(cross(T, R), U)
        worst = max(worst, *dots, *norms, cr)
    print(f"  max deviation (|dot|, |norm-1|, |TxR-U|) = {worst:.2e}")


def report_small_arc():
    print("\n== H11 arc with kappa = 1e-12 1/m, L = 100 m (closed form, 50 digits) ==")
    k, L = D("1e-12"), D(100)
    x = d_sin(k * L) / k
    y = (1 - d_cos(k * L)) / k
    print(f"  x = {x:.40f}")
    print(f"  y = {y:.40e}  (kappa L^2/2 = {k*L*L/2:.3e}; lateral deviation from the straight)")
    fx, fy, _, _ = f_eval_element(0.0, 0.0, 0.0, 1e-12, 1e-12, 100.0, 100.0)
    print(f"  double sinc-chord: x = {fx!r}, y = {fy!r}; |y - y_ref|/y_ref = {abs(fy-float(y))/float(y):.1e}")
    for kk in ("1e-6", "1e-9", "1e-12", "1e-15"):
        kd = float(kk)
        _, fy, _, _ = f_eval_element(0.0, 0.0, 0.0, kd, kd, 100.0, 100.0)
        print(f"  kappa={kk}: y = {fy:.6e} (kappa L^2/2 = {kd*1e4/2:.6e})")


def report_helix():
    print("\n== P12 multi-revolution arc: kappa=0.01, L=500*pi (2.5 turns), grade 0.02 ==")
    k, R, g = 0.01, 100.0, 0.02
    def P(s):
        return (R * math.sin(k * s), R * (1 - math.cos(k * s)), g * s)
    s_star, a = 100.0, -5.0
    psi = k * s_star
    px, py, pz = P(s_star)
    Q = (px + a * -math.sin(psi), py + a * math.cos(psi), pz)
    print(f"  Q = ({Q[0]:.15f}, {Q[1]:.15f}, {Q[2]:.15f})")
    for n in range(3):
        s = s_star + n * 2 * math.pi / k
        zz = g * s
        dz = Q[2] - zz
        print(f"  candidate s={s:.12f}: lateral {a}, vertical offset {dz:.12f}, distance3D {math.hypot(5.0, dz):.12f}")
    L = 500 * math.pi
    T0 = (1.0, 0.0); f0 = (0 - Q[0]) * T0[0] + (0 - Q[1]) * T0[1]
    pL = P(L); TL = (math.cos(k * L), math.sin(k * L))
    fL = (pL[0] - Q[0]) * TL[0] + (pL[1] - Q[1]) * TL[1]
    print(f"  f(0) = {f0:.6f} (<0: start is not a minimum), f(L) = {fL:.6f} (>0: end is not a minimum)")


if __name__ == "__main__":
    t = time.time()
    report_reference_cases()
    report_gl_study()
    report_small_dkappa()
    report_vertical()
    report_cant()
    report_profile()
    report_cant_profile()
    report_frame()
    report_join()
    report_small_arc()
    report_helix()
    report_knot_algorithm()
    report_frame_sweep()
    report_long_chain()
    print(f"\nTotal runtime {time.time()-t:.1f}s")
