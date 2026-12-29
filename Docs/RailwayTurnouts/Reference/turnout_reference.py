#!/usr/bin/env python3
"""
REFERENCE PROTOTYPE - NOT PRODUCTION CODE.

Reference calculations for RailwayTurnouts Build 007.1 (specification only).
Standard library only. ALL PARAMETERS ARE SYNTHETIC: round test values, not
dimensions of any real turnout, rail or wheelset.

Two independent methods for ports, frog, knees, frog point, blade tip, full
head, heel offset and all crossings (not for simple sums such as C, S, the
gap and heel stations, nor for S(q), whose minimum is compared with samples):
  A. closed formulas of MATHEMATICS.md in `decimal` with 50 digits;
  B. a general double-precision search that knows only paths (straights and
     arcs) and lateral offsets, no turnout formula.
A difference above the stated limit makes the script fail (exit code 1).

Turnout frame: X from Toe towards Through, Y right, Z up; heading from +X
towards +Y; curvature > 0 to the right; metres and radians.

Run:  python -I turnout_reference.py
"""
from __future__ import annotations

import math
import platform
import sys
from dataclasses import dataclass, replace
from decimal import Decimal as D, getcontext

getcontext().prec = 50
LIMIT = 1e-10            # m and rad, largest allowed |A - B|
FAILED: list[str] = []
WORST = 0.0


def check(name: str, ok: bool, info: str = "") -> None:
    if not ok:
        FAILED.append(f"{name} {info}")
        print(f"FAILED: {name} {info}")


def same(name: str, a, b, limit: float = LIMIT) -> None:
    global WORST
    diff = abs(float(a) - float(b))
    if limit == LIMIT:
        WORST = max(WORST, diff)
    check(name, diff <= limit, f"A={float(a)!r} B={float(b)!r} diff={diff:.2e}")


# ------------------------------------------------------------- decimal functions
def d_sin(x: D) -> D:
    term, total, i = x, x, 1
    while abs(term) > D("1e-55"):
        term *= -x * x / ((i + 1) * (i + 2))
        total += term
        i += 2
    return +total


def d_cos(x: D) -> D:
    term, total, i = D(1), D(1), 0
    while abs(term) > D("1e-55"):
        term *= -x * x / ((i + 1) * (i + 2))
        total += term
        i += 2
    return +total


def d_atan(t: D) -> D:
    """Newton on sin(y) - t cos(y) = 0, started from the double value."""
    y = D(math.atan(float(t)))
    for _ in range(6):
        s, c = d_sin(y), d_cos(y)
        y -= (s - t * c) / (c + t * s)
    return y


def d_acos(c: D) -> D:
    return d_atan((1 - c * c).sqrt() / c)          # 0 < c <= 1 here


def d_asin(s: D) -> D:
    return d_atan(s / (1 - s * s).sqrt())


# ----------------------------------------- method B: paths and offsets in double
class Path:
    """Chain of straights and arcs; (curvature, length) per element."""

    def __init__(self, elements, x=0.0, y=0.0, psi=0.0):
        self.el, s = [], 0.0
        for k, length in elements:
            self.el.append((s, float(length), x, y, psi, float(k)))
            x, y, psi = self._pose(self.el[-1], float(length))
            s += length
        self.length = float(s)

    @staticmethod
    def _pose(e, u):
        _, _, x, y, psi, k = e
        half = 0.5 * k * u
        chord = u * (math.sin(half) / half if abs(half) > 1e-4 else 1 - half * half / 6)
        return x + chord * math.cos(psi + half), y + chord * math.sin(psi + half), psi + k * u

    def pose(self, s):
        e = next(e for e in reversed(self.el) if s >= e[0] or e is self.el[0])
        return self._pose(e, s - e[0])

    def offset_point(self, s, a):
        x, y, psi = self.pose(s)
        return x - a * math.sin(psi), y + a * math.cos(psi)

    def project(self, x, y):
        """(station, signed lateral offset) of the nearest foot point, or None."""
        best = None
        for s0, length, x0, y0, psi, k in self.el:
            dx, dy = x - x0, y - y0
            along = dx * math.cos(psi) + dy * math.sin(psi)
            lateral = -dx * math.sin(psi) + dy * math.cos(psi)
            if k == 0.0:
                u, off = along, lateral
            else:                                   # avoids a difference of large radii
                w = 1 - k * lateral
                u = math.atan2(k * along, w) / k
                off = (2 * lateral - k * (along * along + lateral * lateral)) / (1 + math.hypot(k * along, w))
            if -1e-9 <= u <= length + 1e-9 and (best is None or abs(off) < abs(best[1])):
                best = (s0 + u, off)
        return best


def bisect(f, lo, hi):
    flo = f(lo)
    for _ in range(200):
        mid = 0.5 * (lo + hi)
        if mid in (lo, hi):
            break
        fm = f(mid)
        if (fm < 0) == (flo < 0):
            lo, flo = mid, fm
        else:
            hi = mid
    return 0.5 * (lo + hi)


def intersections(pa: Path, a: float, pb: Path, b: float, cells: int = 32):
    """All transverse crossings of 'offset a of path A' and 'offset b of path B'.

    phi(s) = lateral offset, relative to A, of the offset point of B, minus a.
    phi' has the sign of sin(psi_B - psi_A); cells are split at its zeros, so
    each part holds at most one root. Returns (x, y, s_A, s_B, angle).
    """
    def phi(s):
        hit = pa.project(*pb.offset_point(s, b))
        return None if hit is None else hit[1] - a

    def turn(s):
        hit = pa.project(*pb.offset_point(s, b))
        return None if hit is None else math.sin(pb.pose(s)[2] - pa.pose(hit[0])[2])

    knots = [s0 + length * i / cells for s0, length, *_ in pb.el for i in range(cells)] + [pb.length]
    parts = []
    for lo, hi in zip(knots, knots[1:]):
        tl, th = turn(lo), turn(hi)
        if tl is None or th is None:
            continue
        if tl * th < 0:
            mid = bisect(turn, lo, hi)
            parts += [(lo, mid), (mid, hi)]
        else:
            parts.append((lo, hi))
    out = []
    for lo, hi in parts:
        fl, fh = phi(lo), phi(hi)
        if abs(fl) < 1e-12 and abs(fh) < 1e-12:
            continue                               # common part, not a crossing
        if (fl < 0) == (fh < 0):
            continue
        s = bisect(phi, lo, hi)
        x, y = pb.offset_point(s, b)
        sa = pa.project(x, y)[0]
        angle = pb.pose(s)[2] - pa.pose(sa)[2]
        xa, ya = pa.offset_point(sa, a)
        check("intersection residual", math.hypot(xa - x, ya - y) < 1e-11)
        out.append((x, y, sa, s, angle))
    return out


# ----------------------------------------------------- simple turnout, method A + B
@dataclass
class Turnout:
    name: str
    gauge: str
    lead: str
    radius: str
    angle: D
    through: str
    tail: str
    tip: str            # lateral offset of the blade gauge face at the tip
    head: str           # rail head width
    blade: str          # blade length, station difference on its own path
    throw: str          # opening at the tip
    wing: str           # frog flangeway
    check: str          # check rail flangeway
    nose: str           # width of the blunted frog point
    hand: int = 1

    def __post_init__(self):
        for f in ("gauge", "lead", "radius", "through", "tail", "tip", "head", "blade", "throw", "wing", "check", "nose"):
            setattr(self, f, D(getattr(self, f)))


def through_path(t):
    return Path([(0.0, float(t.through))])


def diverging_path(t):
    k = t.hand / float(t.radius)
    el = [(0.0, float(t.lead)), (k, float(t.radius * t.angle)), (0.0, float(t.tail))]
    return Path([e for e in el if e[1] > 0])


def diverging_at(t, left, y):
    """Closed form (right turnout): where the line 'left' metres left of the
    diverging path reaches height y. Returns x, heading, station, on_arc."""
    ro, a = t.radius + left, t.angle
    th = d_acos((t.radius - y) / ro)
    if th <= a:
        return t.lead + ro * d_sin(th), th, t.lead + t.radius * th, True
    tt = (y - t.radius * (1 - d_cos(a)) + left * d_cos(a)) / d_sin(a)
    x = t.lead + (t.radius + left) * d_sin(a) + tt * d_cos(a)
    return x, a, t.lead + t.radius * a + tt, False


def nose_distance(t, xf, sf):
    """r_b on the real path, also if the arc ends between F and the real point."""
    half, r, a = t.gauge / 2, t.radius, t.angle

    def width(s):
        th = min((s - t.lead) / r, a)
        tt = max(s - t.lead - r * a, D(0))
        x = t.lead + (r + half) * d_sin(th) + tt * d_cos(a)
        y = r - (r + half) * d_cos(th) + tt * d_sin(a)
        rho = ((x - xf) ** 2 + (y - half) ** 2).sqrt()
        return rho, ((x - xf - rho) ** 2 + (y - half) ** 2).sqrt()
    lo, hi = sf, sf + 3
    for _ in range(170):
        m = (lo + hi) / 2
        lo, hi = (m, hi) if width(m)[1] < t.nose else (lo, m)
    return width((lo + hi) / 2)[0]


def near_limit(t: Turnout):
    """Frog just above and below the limit angle; the real point then lies on the straight."""
    print("\n<!-- table limit -->\n| Case | alpha - theta_L | Frog x_F | Frog angle | r_b | r_b, arc formula |\n|---|---:|---:|---:|---:|---:|")
    limit = 2 * d_atan((t.gauge / (2 * t.radius)).sqrt())
    half = t.gauge / 2
    for name, delta in (("SYN-T7", D("1e-6")), ("SYN-T8", D("-1e-6"))):
        c = replace(t, name=name, angle=limit + delta)
        xf, th, sf, on_arc = diverging_at(c, half, half)
        check(name + " side of the limit", on_arc == (delta > 0))
        rho = nose_distance(c, xf, sf)
        pd = diverging_path(c)
        x, y, _, sb, ang = intersections(through_path(c), 0.5, pd, -0.5)[0]
        same(name + " x_F", xf, x)
        same(name + " theta_F", th, ang)
        dist = lambda s: math.dist(pd.offset_point(s, -0.5), (x, y))
        width = lambda s: math.dist(pd.offset_point(s, -0.5), (x + dist(s), y)) - float(c.nose)
        same(name + " r_b", rho, dist(bisect(width, sb, sb + 3)))
        if on_arc:
            lo, hi = D(0), c.nose / th
            for _ in range(170):
                m = (lo + hi) / 2
                lo, hi = (m, hi) if 2 * m * d_sin((th + d_asin(m / (2 * (c.radius + half)))) / 2) < c.nose else (lo, m)
            arc = fmt(lo)
        else:
            arc = "—"
        print(f"| {name} | {float(delta):.0e} | {fmt(xf)} | {fmt(th)} | {fmt(rho)} | {arc} |")


def solve(t: Turnout) -> dict:
    half, r, lead, a, sg = t.gauge / 2, t.radius, t.lead, t.angle, t.hand
    o = {}
    # ports
    o["Diverging.x"] = lead + r * d_sin(a) + t.tail * d_cos(a)
    o["Diverging.y"] = sg * (r * (1 - d_cos(a)) + t.tail * d_sin(a))
    o["Diverging.heading"] = sg * a
    o["Tangent point x_W"] = lead + r * d_sin(a / 2) / d_cos(a / 2)
    o["Limit angle theta_L"] = 2 * d_atan((t.gauge / (2 * r)).sqrt())
    # frog
    xf, th, sf, on_arc = diverging_at(t, half, half)
    o["Frog x_F"], o["Frog y_F"], o["Frog angle theta_F"], o["Frog station diverging"] = xf, sg * half, th, sf
    o["Frog kind"] = "curved" if on_arc else "straight"
    if on_arc:
        same("x_F = L0 + sqrt(2RG)", xf, lead + (2 * r * t.gauge).sqrt())
    else:
        same("x_F = x_W + G/2 cot(a/2)", xf, o["Tangent point x_W"] + half * d_cos(a / 2) / d_sin(a / 2))
    o["Throat knee K_T x"] = diverging_at(t, half - t.wing, half)[0]
    o["Throat knee K_D x"] = diverging_at(t, half, half - t.wing)[0]
    ro, ri = r + half, r - half
    if on_arc:                                     # blunted point: chord condition
        lo, hi = D(0), t.nose / th
        for _ in range(170):
            m = (lo + hi) / 2
            lo, hi = (m, hi) if 2 * m * d_sin((th + d_asin(m / (2 * ro))) / 2) < t.nose else (lo, m)
        rho = (lo + hi) / 2
    else:
        rho = t.nose / (2 * d_sin(a / 2))
    same(t.name + " r_b on the real path", rho, nose_distance(t, xf, sf))
    o["Frog point distance r_b"] = rho
    o["Check gauge C"] = t.gauge - t.check
    o["Guard face width S"] = t.gauge - t.check - t.wing
    o["Unguided gap through"] = xf + rho - o["Throat knee K_T x"]
    # blades (tip on the arc in all cases here)
    phi_t = d_acos(1 - t.tip / ro)
    x_t = ro * d_sin(phi_t)
    o["Blade tip x"] = lead + x_t
    o["Tip offset, through blade"] = (x_t * x_t + ri * ri).sqrt() - ri
    phi_w = d_acos(1 - t.head / ro)
    o["Full head, diverging blade, station"] = lead + r * phi_w
    o["Full head, through blade, station"] = lead + (2 * ri * t.head + t.head ** 2).sqrt()
    s_tip = lead + r * phi_t
    o["Heel station, diverging blade"] = s_tip + t.blade
    o["Heel station, through blade"] = lead + x_t + t.blade
    phi_h = phi_t + t.blade / r
    check(t.name + " heel on the arc", phi_h <= a)
    o["Heel offset, diverging blade"] = ro * (1 - d_cos(phi_h))
    compare(t, o)
    return o


def compare(t, o):
    """Method B for all values of solve()."""
    n, sg, half = t.name, t.hand, float(t.gauge) / 2
    pt, pd = through_path(t), diverging_path(t)
    ex, ey, epsi = pd.pose(pd.length)
    same(n + " port x", o["Diverging.x"], ex)
    same(n + " port y", o["Diverging.y"], ey)
    same(n + " port heading", o["Diverging.heading"], epsi)
    hits = intersections(pt, sg * half, pd, -sg * half)
    check(n + " one frog", len(hits) == 1, str(hits))
    x, y, sa, sb, ang = hits[0]
    same(n + " x_F", o["Frog x_F"], x)
    same(n + " y_F", o["Frog y_F"], y)
    same(n + " theta_F", o["Frog angle theta_F"], sg * ang)
    same(n + " s_F", o["Frog station diverging"], sb)
    f = float(t.wing)
    same(n + " K_T", o["Throat knee K_T x"], intersections(pt, sg * half, pd, -sg * (half - f))[0][0])
    same(n + " K_D", o["Throat knee K_D x"], intersections(pt, sg * (half - f), pd, -sg * half)[0][0])
    # blunted point from distances only
    dist = lambda s: math.dist(pd.offset_point(s, -sg * half), (x, y))
    width = lambda s: math.dist(pd.offset_point(s, -sg * half), (x + dist(s), y)) - float(t.nose)
    same(n + " r_b", o["Frog point distance r_b"], dist(bisect(width, sb, sb + 3)))
    # blades: offset of the blade face from the stock rail by projection
    d_div = lambda s: sg * pt.project(*pd.offset_point(s, -sg * half))[1] + half
    d_thr = lambda s: half - sg * pd.project(*pt.offset_point(s, sg * half))[1]
    lead, end = float(t.lead), float(t.lead + t.radius * t.angle)
    s_tip = bisect(lambda s: d_div(s) - float(t.tip), lead, end)
    same(n + " tip", o["Blade tip x"], pd.offset_point(s_tip, -sg * half)[0])
    same(n + " tip offset through", o["Tip offset, through blade"], d_thr(float(o["Blade tip x"])))
    head = float(t.head)
    same(n + " full head D", o["Full head, diverging blade, station"], bisect(lambda s: d_div(s) - head, lead, end))
    same(n + " full head T", o["Full head, through blade, station"], bisect(lambda s: d_thr(s) - head, lead, end))
    s_heel = s_tip + float(t.blade)
    same(n + " heel offset", o["Heel offset, diverging blade"], d_div(s_heel))
    # smallest flangeway behind the open diverging blade: candidates against sampling
    for label, shape, slope in (("rigid", lambda q: q, lambda q: 1.0),
                                ("clamped beam", lambda q: q * q * (3 - q) / 2, lambda q: 3 * q - 1.5 * q * q),
                                ("bending zone 0.3 L_b", lambda q: (q * q / 0.6 if q < 0.3 else q - 0.15) / 0.85,
                                 lambda q: min(q / 0.3, 1.0) / 0.85)):
        q = lambda s: (s_heel - s) / float(t.blade)
        gap = lambda s: float(t.throw) * shape(q(s)) + max(0.0, d_div(s) - head)
        s_w = float(o["Full head, diverging blade, station"])
        ro, r = float(t.radius) + half, float(t.radius)
        rate = lambda s: ro / r * math.sin((s - lead) / r) - float(t.throw) / float(t.blade) * slope(q(s))
        cand = [s_tip, s_w, s_heel]
        if rate(s_w) * rate(s_heel) < 0:
            cand.append(bisect(rate, s_w, s_heel))
        best = min(cand, key=gap)
        brute = min(gap(s_tip + (s_heel - s_tip) * i / 200000) for i in range(200001))
        same(f"{n} smallest gap {label}", gap(best), brute, 1e-6)
        o[f"Smallest gap, {label}"] = gap(best)
        o[f"Station of it, {label}"] = best


# ------------------------------------------------------------------ slope
def report_slope(t: Turnout, g: D, e: D, spans: int):
    """Diverging path on the plane z = g x: exact values and the stored form."""
    r, lead, a = float(t.radius), float(t.lead), float(t.angle)
    gd, ed, pd = float(g), float(e), diverging_path(t)
    c = gd / math.sqrt(1 + gd * gd)
    arc = r * a
    z = lambda s: gd * pd.pose(s)[0]
    m = lambda s: gd * math.cos(pd.pose(s)[2])
    h = lambda s: ed * c * math.sin(pd.pose(s)[2])
    w = arc / spans
    prof, cant = [(0.0, 0.0, 0.0)], ([(0.0, 0.0)] if lead > 0 else [])
    for i in range(spans):
        p, q = lead + i * w, lead + (i + 1) * w
        # Curves end 1 mm before their neighbours, element borders and cant points (rule of the SDK: equal or >= 0.9 mm apart)
        prof.append((p + w / 4, z(p) + m(p) * w / 4, w / 2 - 0.002))
        prof.append((q - w / 4, z(q) - m(q) * w / 4, w / 2 - 0.002))
        cant.append((p, h(p)))
    cant.append((lead + arc, h(lead + arc)))
    prof.append((pd.length, z(pd.length), 0.0))
    if t.tail > 0:
        cant.append((pd.length, h(pd.length)))
    grades = [(b[1] - a_[1]) / (b[0] - a_[0]) for a_, b in zip(prof, prof[1:])]
    for p, q in zip(prof, prof[1:]):
        check("curves do not overlap", p[0] + p[2] / 2 <= q[0] - q[2] / 2)
    places = sorted([k[0] - k[2] / 2 for k in prof] + [k[0] + k[2] / 2 for k in prof] + [k[0] for k in cant])
    check("places equal or 0.9 mm apart", all(q - p < 1e-12 or q - p >= 0.0009 for p, q in zip(places, places[1:])))

    def stored(s):
        for i in range(1, len(prof) - 1):
            sk, zk, lv = prof[i]
            if abs(s - sk) <= lv / 2:
                v, d = s - (sk - lv / 2), grades[i] - grades[i - 1]
                return zk - grades[i - 1] * lv / 2 + grades[i - 1] * v + d * v * v / (2 * lv), grades[i - 1] + d * v / lv
        i = max(j for j in range(len(prof) - 1) if prof[j][0] <= s)
        return prof[i][1] + grades[i] * (s - prof[i][0]), grades[i]

    def cant_at(s):
        i = max(j for j in range(len(cant) - 1) if cant[j][0] <= s)
        (s0, h0), (s1, h1) = cant[i], cant[i + 1]
        return h0 + (h1 - h0) * (s - s0) / (s1 - s0)

    worst_z = worst_g = worst_h = exact_plane = stored_plane = 0.0
    norm = math.sqrt(1 + gd * gd)
    n = 20000
    for i in range(n + 1):
        s = pd.length * i / n
        x, y, psi = pd.pose(s)
        zs, gs = stored(s)
        worst_z, worst_g = max(worst_z, abs(zs - z(s))), max(worst_g, abs(gs - m(s)))
        worst_h = max(worst_h, abs(cant_at(s) - h(s)))
        for grade, cnt, zz, exact in ((m(s), h(s), z(s), True), (gs, cant_at(s), zs, False)):
            th, ph = math.atan(grade), math.asin(cnt / ed)
            for side in (-0.5, 0.5):               # running surface points C -+ e/2 R
                rx = -math.cos(ph) * math.sin(psi) + math.sin(ph) * math.sin(th) * math.cos(psi)
                rz = -math.sin(ph) * math.cos(th)
                off = abs((zz + side * ed * rz - gd * (x + side * ed * rx)) / norm)
                if exact:
                    exact_plane = max(exact_plane, off)
                else:
                    stored_plane = max(stored_plane, off)
    check("exact frame lies in the plane", exact_plane < 1e-14, str(exact_plane))
    estimate_z = abs(gd) * r * a ** 3 / (324 * spans ** 3)     # leading term
    bound_z = abs(gd) * r * a ** 3 / (96 * spans ** 3)         # guaranteed, |d3z/ds3| <= |g| / R^2
    bound_g = abs(gd) * a * a / (24 * spans ** 2)
    bound_h = ed * abs(c) * math.sin(a) * a * a / (8 * spans ** 2)
    turn = abs(gd) * a * w / (2 * r)                           # change of grade in one curve
    more_z, more_g = turn * 0.002 / 8, turn * 0.002 / w        # because every curve is 2 mm shorter
    check("height bound", worst_z <= bound_z + more_z, f"{worst_z} {bound_z}")
    check("height estimate", estimate_z * 0.98 <= worst_z <= estimate_z * 1.02 + more_z, f"{worst_z} {estimate_z}")
    check("grade estimate", worst_g <= bound_g * 1.02 + more_g, f"{worst_g} {bound_g}")
    check("cant bound", worst_h <= bound_h, f"{worst_h} {bound_h}")
    ze, ge = stored(pd.length)
    same("port height", ze, z(pd.length), 1e-12)
    same("port grade", ge, m(pd.length), 1e-12)
    print(f"| {spans} | {len(prof)} | {worst_z:.2e} | {estimate_z:.2e} | {bound_z:.2e} | {worst_g:.2e} | {bound_g:.2e} | {worst_h:.2e} | {bound_h:.2e} | {stored_plane:.2e} |")
    return prof, cant


def slope_values(t: Turnout, g: D, e: D):
    c = g / (1 + g * g).sqrt()
    a, r = t.angle, t.radius
    xe = t.lead + r * d_sin(a) + t.tail * d_cos(a)
    s = t.lead + r * a + t.tail
    sf = c * d_sin(t.hand * a)
    return {
        "height z": g * xe, "grade": g * d_cos(a), "cant angle phi": d_asin(sf), "cant h": e * sf,
        "error with constant grade g": g * s - g * xe, "rail height error without cant at the port": e * sf / 2,
        "LowRail minus Centerline height": -(e / 2) * abs(sf) / (1 + (g * d_cos(a)) ** 2).sqrt(),
    }


# ----------------------------------------------------- validity of the inputs
def codes(t: Turnout) -> list[str]:
    """The error codes of MATHEMATICS.md section 9 that need no wheelset."""
    out, half = [], t.gauge / 2
    if t.gauge <= 0:
        return ["GaugeInvalid"]
    if t.radius < 1 or t.radius <= half:
        return ["RadiusInvalid"]
    if not 0 < t.angle < D(math.pi) / 2:
        return ["AngleInvalid"]
    if t.lead < 0 or t.tail < 0:
        return ["LegNegative"]
    if t.wing <= 0 or t.check <= 0 or t.wing + t.check >= t.gauge:
        return ["FlangewayInvalid"]
    xf, th, sf, _ = diverging_at(t, half, half)
    rho = t.nose / (2 * d_sin(th / 2))
    if t.lead + t.radius * t.angle + t.tail <= sf + rho:
        out.append("DivergingEndsBeforeFrog")
    if t.through <= xf + rho:
        out.append("ThroughEndsBeforeFrog")
    if not 0 <= t.tip < t.head:
        return out + ["BladeTipInvalid"]
    ro = t.radius + half
    s_heel = t.lead + t.radius * d_acos(1 - t.tip / ro) + t.blade
    if s_heel < t.lead + t.radius * d_acos(1 - t.head / ro):
        out.append("BladeTooShort")
    if s_heel >= diverging_at(t, half, half - t.wing)[2]:
        out.append("BladeReachesFrog")
    if t.throw <= 0:
        out.append("ThrowInvalid")
    return out


def fmt(v) -> str:
    return v if isinstance(v, str) else f"{v.quantize(D(1).scaleb(-12)) + 0:.12f}" if isinstance(v, D) else f"{v:.6f}"


def main() -> int:
    sys.stdout.reconfigure(encoding="utf-8")
    print(f"Implementation: {platform.python_implementation()} {platform.python_version()}")
    t1 = Turnout("SYN-T1", "1.000", "1", "100", D("0.12"), "20", "8", "0.003", "0.060", "5", "0.100", "0.045", "0.040", "0.010")
    t2 = replace(t1, name="SYN-T2", hand=-1)
    t3 = Turnout("SYN-T3", "1.435", "0.5", "200", D("0.14"), "40", "5", "0.003", "0.070", "10", "0.120", "0.045", "0.042", "0.012")
    t4 = Turnout("SYN-T4", "0.750", "0", "60", d_atan(D(1) / 7), "14", "5", "0.002", "0.050", "3.5", "0.090", "0.040", "0.036", "0.008")
    cases = [t1, t2, t3, t4]
    fields = ("gauge", "lead", "radius", "angle", "through", "tail", "tip", "head", "blade", "throw", "wing", "check", "nose", "hand")
    names = ("G", "L0", "R", "alpha", "L_T", "T", "t", "W", "L_b", "D", "f_w", "f_c", "b", "sigma")
    print("\n<!-- table inputs -->\n| Input | " + " | ".join(c.name for c in cases) + " |\n|---" + "|---:" * len(cases) + "|")
    for f, nme in zip(fields, names):
        print(f"| {nme} | " + " | ".join(f"{getattr(c, f).normalize() + 0:.12f}".rstrip("0").rstrip(".") if isinstance(getattr(c, f), D) else str(getattr(c, f)) for c in cases) + " |")
    res = [solve(c) for c in cases]
    print("\n<!-- table simple -->\n| Value | " + " | ".join(c.name for c in cases) + " |\n|---" + "|---:" * len(cases) + "|")
    for key in res[0]:
        print(f"| {key} | " + " | ".join(fmt(o[key]) for o in res) + " |")
    for key in res[0]:                             # mirror image
        a, b = res[0][key], res[1][key]
        if not isinstance(a, str):
            same("mirror " + key, a, -b if key in ("Diverging.y", "Diverging.heading", "Frog y_F") else b)

    near_limit(t1)

    # other types: only paths and offsets change
    print("\n<!-- table general -->\n| Case | Crossing | x | y | angle |\n|---|---|---:|---:|---:|")

    def row(case, what, closed, hit):
        for a, b in zip(closed, (hit[0], hit[1], hit[4])):
            same(case + what, a, b)
        print(f"| {case} | {what} | " + " | ".join(fmt(v) for v in closed) + " |")
    # symmetrical: two arcs R = 150, G = 1, L0 = 1
    r, h, l0 = D(150), D("0.5"), D(1)
    pr, pl = (Path([(0, 1), (s / 150, 150 * 0.09), (0, 12)]) for s in (1, -1))
    th = d_acos(r / (r + h))
    hits = intersections(pl, 0.5, pr, -0.5)
    check("SYN-T6 one frog", len(hits) == 1)
    row("SYN-T6", "frog", (l0 + (r * 2 * h + h * h).sqrt(), D(0), 2 * th), hits[0])
    # inside curve: through R = 300, diverging R = 100, both to the right
    r1, r2 = D(300), D(100)
    a, b = r1 - h, r2 + h
    y = (a * a - b * b - r1 * r1 + r2 * r2) / (2 * (r2 - r1))
    x = (a * a - (y - r1) ** 2).sqrt()
    hits = intersections(Path([(0, 1), (1 / 300, 30)]), 0.5, Path([(0, 1), (1 / 100, 30)]), -0.5)
    check("SYN-C1 one frog", len(hits) == 1)
    row("SYN-C1", "frog", (l0 + x, y, d_atan(x / (r2 - y)) - d_atan(x / (r1 - y))), hits[0])
    # diamond: two straights through the origin, angle 0.2
    w = D("0.2")
    pa = Path([(0, 40)], -20.0, 0.0, 0.0)
    pb = Path([(0, 40)], -20 * math.cos(0.2), -20 * math.sin(0.2), 0.2)
    for sa, sb, what in ((1, -1, "right x left (acute)"), (-1, 1, "left x right (acute)"),
                         (1, 1, "right x right (obtuse)"), (-1, -1, "left x left (obtuse)")):
        hits = intersections(pa, sa * 0.5, pb, sb * 0.5)
        check("SYN-X1 one crossing", len(hits) == 1)
        row("SYN-X1", what, ((sa * h * d_cos(w) - sb * h) / d_sin(w), sa * h, w), hits[0])
    # reverse curve: the diverging rail crosses the through rail twice
    w, r = D("0.12"), D(100)
    cx, cy, ri = 1 + 2 * r * d_sin(w), r - 2 * r * d_cos(w), r - h
    dx = (ri * ri - (h - cy) ** 2).sqrt()
    hits = intersections(Path([(0, 60)]), 0.5, Path([(0, 1), (0.01, 12), (-0.01, 24), (0, 5)]), -0.5)
    check("SYN-M1 two crossings", len(hits) == 2, str(hits))
    for sgn, hit in zip((-1, 1), hits):
        row("SYN-M1", f"root {1 if sgn < 0 else 2}", (cx + sgn * dx, h, -sgn * d_asin(dx / ri)), hit)
    # parallel tracks never cross
    check("no crossing", intersections(Path([(0, 60)]), 0.5, Path([(0, 60)], 0.0, 4.0), -0.5) == [])
    # conditioning: a lateral error moves the frog by error / sin(angle)
    p1, p2 = through_path(t1), diverging_path(t1)
    moved = (intersections(p1, 0.5 + 1e-6, p2, -0.5)[0][3] - intersections(p1, 0.5, p2, -0.5)[0][3]) / 1e-6
    same("conditioning", moved, 1 / math.sin(0.12), 1e-6)
    print(f"\nConditioning, SYN-T1: d s / d offset = {moved:.6f}, 1/sin(alpha) = {1 / math.sin(0.12):.6f}")

    print("\nSYN-T5: plan of SYN-T1 on the plane z = g x, e = 1.06")
    print("\n<!-- table slope -->\n| Port Diverging | g = 0.04 | g = -0.04 | g = 0.04, left |\n|---|---:|---:|---:|")
    sl = [slope_values(t1, D("0.04"), D("1.06")), slope_values(t1, D("-0.04"), D("1.06")), slope_values(t2, D("0.04"), D("1.06"))]
    for key in sl[0]:
        print(f"| {key} | " + " | ".join(fmt(v[key]) for v in sl) + " |")
    print("\n<!-- table spans -->\n| N | profile points | height error | estimate | bound | grade error | estimate | cant error | bound | rail off the plane |\n|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|")
    wanted = max(math.ceil(0.12 * (0.04 * 100 / 96e-6) ** (1 / 3)),
                 math.ceil(0.12 * math.sqrt(1.06 * 0.04 / math.sqrt(1.0016) * math.sin(0.12) / 8e-6)))
    for n in (1, 2, 3, 4, 5, 8):
        prof, cant = report_slope(t1, D("0.04"), D("1.06"), n)
        if n == wanted:
            keep = prof, cant
    print(f"\nSpans for 1e-6 m by the formulas of section 8.3: N = {wanted}")
    print("\n<!-- table pvi -->\n| Profile point | station | height | vertical curve | | Cant point | station | cant |\n|---:|---:|---:|---:|---|---:|---:|---:|")
    prof, cant = keep
    for i, (s, zz, lv) in enumerate(prof):
        right = f"{i} | {cant[i][0]:.9f} | {cant[i][1]:.12f}" if i < len(cant) else " | | "
        print(f"| {i} | {s:.9f} | {zz:.12f} | {lv:.9f} | | {right} |")

    print("\n<!-- table invalid -->\n| Case | Change of SYN-T1 | Result |\n|---|---|---|")
    bad = [("gauge", "0", "GaugeInvalid"), ("radius", "0.4", "RadiusInvalid"), ("angle", "0", "AngleInvalid"),
           ("lead", "-1", "LegNegative"), ("wing", "0.97", "FlangewayInvalid"), ("tail", "1.5", "DivergingEndsBeforeFrog"),
           ("through", "15", "ThroughEndsBeforeFrog"), ("tip", "0.07", "BladeTipInvalid"), ("blade", "2", "BladeTooShort"),
           ("blade", "14", "BladeReachesFrog"), ("throw", "0", "ThrowInvalid")]
    for c in cases:
        check(c.name + " valid", codes(c) == [], str(codes(c)))
    sym = dict(zip(fields, names))
    for i, (f, v, want) in enumerate(bad, 1):
        got = codes(replace(t1, **{f: D(v)}))
        check(f"SYN-E{i}", got == [want], str(got))
        print(f"| SYN-E{i} | {sym[f]} = {v} | {', '.join(got)} |")

    print(f"\nLargest difference between method A and B: {WORST:.2e} (limit {LIMIT:.0e})")
    print("RESULT: " + ("FAILED, " + str(len(FAILED)) + " checks" if FAILED else "all checks passed"))
    return 1 if FAILED else 0


if __name__ == "__main__":
    sys.exit(main())
