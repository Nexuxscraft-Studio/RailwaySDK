#!/usr/bin/env python3
"""
REFERENCE PROTOTYPE - NOT PRODUCTION CODE.

Geometry of the track editing operations proposed in Build 006.1
(TRACK_EDITING_MATHEMATICS.md): splitting elements, connecting two track ends
with straight - clothoid - arc - clothoid - straight, S-curves, vertical curves.
Standard library only. Synthetic values. Conventions of RailwayTrack: X forward,
Y right, heading positive to the right, curvature positive to the right.

Run:  python track_editing_reference.py      (exit code 0 = all checks PASS)
"""
import math
import sys

GAP, KINK = 1e-6, 1e-9  # K_PositionGap, K_HeadingKink of RailwayTrack
X8 = (0.18343464249564980, 0.52553240991632899, 0.79666647741362674, 0.96028985649753623)
W8 = (0.36268378337836198, 0.31370664587788729, 0.22238103445337447, 0.10122853629037626)
FAILED = 0


def check(name, ok, detail):
    global FAILED
    FAILED += not ok
    print(f"{'PASS' if ok else 'FAIL'} {name}: {detail}")


def advance(p, L, k0, k1):
    """End pose of one element with linear curvature (straight, arc, clothoid)."""
    x, y, h = p
    c = (k1 - k0) / L if L else 0.0
    n = max(1, math.ceil((abs(k0) + abs(k1)) * L * 2))
    d = L / n
    for i in range(n):
        m = (i + .5) * d
        for u, w in zip(X8, W8):
            for q in (-u, u):
                s = m + q * d / 2
                a = h + k0 * s + c * s * s / 2
                x += w * d / 2 * math.cos(a)
                y += w * d / 2 * math.sin(a)
    return x, y, h + k0 * L + c * L * L / 2


def run(p, elements):
    for e in elements:
        p = advance(p, *e)
    return p


def wrap(a):
    return math.atan2(math.sin(a), math.cos(a))


def gap(p, q):
    return math.hypot(p[0] - q[0], p[1] - q[1]), abs(wrap(p[2] - q[2]))


def tangent_curve(a, b, R, Ls):
    """Tangent to tangent: returns (elements, None) or (None, reason)."""
    d = wrap(b[2] - a[2])
    if abs(d) < 1e-9:
        return None, "parallel"
    det = math.sin(d)
    if abs(det) < 1e-9:
        return None, "opposite"
    dx, dy = b[0] - a[0], b[1] - a[1]
    ta = (dx * math.sin(b[2]) - dy * math.cos(b[2])) / det
    tb = (dx * math.sin(a[2]) - dy * math.cos(a[2])) / det  # distance from V to b along b
    tb = (dx - ta * math.cos(a[2])) * math.cos(b[2]) + (dy - ta * math.sin(a[2])) * math.sin(b[2])
    arc = abs(d) - Ls / R
    if arc < 0:
        return None, "transition too long for the deflection angle"
    sign = math.copysign(1, d)
    curve = [(Ls, 0, sign / R), (arc * R, sign / R, sign / R), (Ls, sign / R, 0)]
    curve = [e for e in curve if e[0] > 0]
    ex, ey, _ = run((0, 0, 0), curve)
    T2 = ey / math.sin(d)
    T1 = ex - T2 * math.cos(d)
    if ta - T1 < 0 or tb - T2 < 0:
        return None, "radius too large for the space"
    return [(ta - T1, 0, 0)] + curve + [(tb - T2, 0, 0)], None


def s_curve(offset, R, Ls):
    """Parallel shift by +offset: two equal opposite curves without a straight between them."""
    def lateral(arc):
        k = math.copysign(1 / R, offset)
        e = [(Ls, 0, k), (arc, k, k), (Ls, k, 0), (Ls, 0, -k), (arc, -k, -k), (Ls, -k, 0)]
        e = [q for q in e if q[0] > 0]
        return run((0, 0, 0), e), e
    if abs(lateral(0)[0][1]) > abs(offset):
        return None, "transitions alone exceed the offset"
    lo, hi = 0.0, R * math.pi / 2 - Ls
    if abs(lateral(hi)[0][1]) < abs(offset):
        return None, "offset too large"
    for _ in range(200):
        m = (lo + hi) / 2
        if abs(lateral(m)[0][1]) < abs(offset):
            lo = m
        else:
            hi = m
    return lateral((lo + hi) / 2)[1], None


def main():
    # E-01 split: the two halves reproduce the end pose of the original
    worst = [0, 0]
    for L, k0, k1 in ((120, 0, 0), (80, 1 / 60, 1 / 60), (40, 0, 1 / 60), (60, 1 / 300, -1 / 180)):
        full = advance((10, -4, .7), L, k0, k1)
        for f in (.01, .37, .5, .99):
            s = f * L
            km = k0 + (k1 - k0) * f
            g = gap(run((10, -4, .7), [(s, k0, km), (L - s, km, k1)]), full)
            worst = [max(worst[0], g[0]), max(worst[1], g[1])]
    check("EDT-M-01 split of straight, arc and clothoid", worst[0] < GAP / 100 and worst[1] < KINK / 100,
          f"max {worst[0]:.1e} m, {worst[1]:.1e} rad")

    # E-02 connect two tangents, left and right, over the usual range
    worst, n, refused = [0, 0], 0, 0
    a = (3.0, -2.0, 0.4)
    for deg in (-150, -90, -35, -4, 4, 20, 60, 120, 170):
        for la, lb in ((150, 150), (400, 260)):
            v = (a[0] + la * math.cos(a[2]), a[1] + la * math.sin(a[2]))
            h = a[2] + math.radians(deg)
            b = (v[0] + lb * math.cos(h), v[1] + lb * math.sin(h), h)
            for R in (60, 100, 300):
                for Ls in (0, 20, 40):
                    e, why = tangent_curve(a, b, R, Ls)
                    if not e:
                        refused += 1
                        continue
                    n += 1
                    g = gap(run(a, e), b)
                    worst = [max(worst[0], g[0]), max(worst[1], g[1])]
    check("EDT-M-02 tangent to tangent closes within the RailwayTrack limits", worst[0] < GAP / 100 and worst[1] < KINK / 100 and n > 50,
          f"{n} solved, {refused} refused, max {worst[0]:.1e} m, {worst[1]:.1e} rad")

    # E-03 every refusal has a named reason
    reasons = {
        "parallel": tangent_curve((0, 0, 0), (200, 10, 0), 100, 20)[1],
        "opposite": tangent_curve((0, 0, 0), (0, 10, math.pi), 100, 20)[1],
        "transition too long for the deflection angle": tangent_curve((0, 0, 0), (300, 5, .03), 100, 40)[1],
        "radius too large for the space": tangent_curve((0, 0, 0), (60, 60, math.pi / 2), 300, 20)[1],
    }
    check("EDT-M-03 unsolvable cases are named", all(k == v for k, v in reasons.items()), "; ".join(map(str, reasons.values())))

    # E-04 ambiguity: many (R, Ls) pairs solve the same task
    b = (400, 300, math.radians(70))
    good = [(R, Ls) for R in range(60, 1000, 20) for Ls in (0, 20, 40, 60) if tangent_curve((0, 0, 0), b, R, Ls)[0]]
    check("EDT-M-04 the same two ends have many valid solutions", len(good) > 10,
          f"{len(good)} of {len(range(60, 1000, 20)) * 4} grid pairs valid, R {min(r for r, _ in good)} to {max(r for r, _ in good)} m")

    # E-05 parallel ends: S-curve
    worst = 0
    for off in (4.5, -4.5, 12, 60):
        e, why = s_curve(off, 180, 20)
        p = run((0, 0, 0), e)
        worst = max(worst, abs(p[1] - off), abs(p[2]) * 1e3)
    check("EDT-M-05 S-curve between parallel ends", worst < GAP / 10, f"max {worst:.1e} m")
    check("EDT-M-06 S-curve refusal", s_curve(.5, 180, 20)[0] is None and s_curve(1000, 180, 20)[0] is None,
          f"{s_curve(.5, 180, 20)[1]}; {s_curve(1000, 180, 20)[1]}")

    # E-07 sensitivity: why the last element is solved and not rounded
    e, _ = tangent_curve((0, 0, 0), b, 200, 40)
    r = [(round(L, 3), k0, k1) for L, k0, k1 in e]
    g = gap(run((0, 0, 0), r), b)
    check("EDT-M-07 lengths rounded to 1 mm break the joint", g[0] > GAP, f"gap {g[0] * 1000:.3f} mm, kink {g[1]:.1e} rad")

    # E-08 parabolic vertical curve between two grades
    g1, g2, L = .025, -.010, 60.0
    z = lambda s: g1 * s + (g2 - g1) * s * s / (2 * L)
    h = 1e-4
    ok = abs(z(L) - (g1 * L / 2 + g2 * L / 2)) < 1e-12 and abs((z(L) - z(L - h)) / h - g2) < 1e-5
    crest = -g1 * L / (g2 - g1)
    check("EDT-M-08 vertical curve", ok, f"radius {L / abs(g2 - g1):.1f} m, high point at {crest:.3f} m, offset at PVI {abs(g2 - g1) * L / 8 * 1000:.1f} mm")
    print(f"\n{'ALL PASS' if not FAILED else str(FAILED) + ' FAILED'}")
    return 1 if FAILED else 0


if __name__ == "__main__":
    sys.exit(main())
