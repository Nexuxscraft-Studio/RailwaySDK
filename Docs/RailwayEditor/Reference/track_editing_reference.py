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
    tb = (dx - ta * math.cos(a[2])) * math.cos(b[2]) + (dy - ta * math.sin(a[2])) * math.sin(b[2])
    if ta < 0 or tb < 0:
        return None, "tangents meet behind an end"
    arc = abs(d) - Ls / R
    if arc < 0:
        return None, "transition too long for the deflection angle"
    sign = math.copysign(1, d)
    curve = [(Ls, 0, sign / R), (arc * R, sign / R, sign / R), (Ls, sign / R, 0)]
    curve = [e for e in curve if e[0] > 0]
    ex, ey, _ = run((0, 0, 0), curve)
    T2 = ey / math.sin(d)
    T1 = ex - T2 * math.cos(d)
    return with_straights(ta - T1, curve, tb - T2)


ZERO = 1e-7        # m, rounding of an exact fit: the straight is left out
SHORTEST = 1e-3    # m, shortest element an edit may create
LONGEST = 5000.0   # m, search limit for one straight


def with_straights(first, curve, last):
    """Adds the straights; never returns an element that the builder would refuse."""
    if min(first, last) < -ZERO:
        return None, "radius too large for the space"
    if any(ZERO < v < SHORTEST for v in (first, last)):
        return None, "remaining straight shorter than 1 mm"
    if max(first, last) > LONGEST:
        return None, "straight longer than the search limit"
    return ([(first, 0, 0)] if first > ZERO else []) + curve + ([(last, 0, 0)] if last > ZERO else []), None


def local(a, b):
    """Pose b in the frame of a."""
    dx, dy, c, s = b[0] - a[0], b[1] - a[1], math.cos(a[2]), math.sin(a[2])
    return dx * c + dy * s, -dx * s + dy * c, wrap(b[2] - a[2])


def half_turn(a, b, Ls):
    """Opposite headings: the lateral distance fixes the radius, one straight takes the rest."""
    x, y, _ = local(a, b)
    sign = math.copysign(1, y)

    def curve(R):
        e = [(Ls, 0, sign / R), (math.pi * R - Ls, sign / R, sign / R), (Ls, sign / R, 0)]
        return [q for q in e if q[0] > 0]
    lo, hi = max(Ls / math.pi * (1 + 1e-12), 1e-3), max(abs(y), Ls)
    if abs(run((0, 0, 0), curve(lo))[1]) > abs(y):
        return None, "transitions too long for this distance"
    for _ in range(200):
        m = (lo + hi) / 2
        lo, hi = (m, hi) if abs(run((0, 0, 0), curve(m))[1]) < abs(y) else (lo, m)
    e = curve((lo + hi) / 2)
    rest = x - run((0, 0, 0), e)[0]
    return with_straights(max(rest, 0), e, max(-rest, 0))


def reverse(start, elements):
    """Same geometry, opposite station."""
    x, y, h = run(start, elements)
    return (x, y, h + math.pi), [(L, -k1, -k0) for L, k0, k1 in reversed(elements)]


def s_curve(a, b, R, Ls):
    """Parallel ends: two equal opposite curves, then the remaining straight."""
    along, offset, _ = local(a, b)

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
    p, e = lateral((lo + hi) / 2)
    if along - p[0] < -ZERO:
        return None, "not enough length"
    return with_straights(0, e, along - p[0])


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
                    assert all(q[0] > 0 for q in e)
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
        "tangents meet behind an end": tangent_curve((0, 0, 0), (-60, 60, math.pi / 2), 30, 0)[1],
        "straight longer than the search limit": tangent_curve((0, 0, 0), (0, 250, math.radians(179.9)), 100, 20)[1],
    }
    check("EDT-M-03 unsolvable cases are named", all(k == v for k, v in reasons.items()), "; ".join(map(str, reasons.values())))

    # E-04 ambiguity: many (R, Ls) pairs solve the same task
    b = (400, 300, math.radians(70))
    good = [(R, Ls) for R in range(60, 1000, 20) for Ls in (0, 20, 40, 60) if tangent_curve((0, 0, 0), b, R, Ls)[0]]
    check("EDT-M-04 the same two ends have many valid solutions", len(good) > 10,
          f"{len(good)} of {len(range(60, 1000, 20)) * 4} grid pairs valid, R {min(r for r, _ in good)} to {max(r for r, _ in good)} m")

    # E-05 parallel ends: S-curve, full pose, start pose rotated
    worst = [0, 0]
    for off in (4.5, -4.5, 12, 60):
        for along in (230, 400):
            b5 = run(a, [(along, 0, 0)])
            b5 = (b5[0] - off * math.sin(a[2]), b5[1] + off * math.cos(a[2]), a[2])
            e, why = s_curve(a, b5, 180, 20)
            assert e and all(q[0] > 0 for q in e), why
            g = gap(run(a, e), b5)
            worst = [max(worst[0], g[0]), max(worst[1], g[1])]
    check("EDT-M-05 S-curve between parallel ends, full pose", worst[0] < GAP / 100 and worst[1] < KINK / 100,
          f"max {worst[0]:.1e} m, {worst[1]:.1e} rad")
    why = [s_curve((0, 0, 0), q, 180, 20)[1] for q in ((400, .5, 0), (4000, 1000, 0), (150, 60, 0))]
    check("EDT-M-06 S-curve refusals", why == ["transitions alone exceed the offset", "offset too large", "not enough length"], "; ".join(why))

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
    # E-09 half turn: the distance fixes the radius
    worst = [0, 0]
    for x, y in ((0, 200), (90, -200), (-150, 120)):
        c, sn = math.cos(a[2]), math.sin(a[2])
        b9 = (a[0] + x * c - y * sn, a[1] + x * sn + y * c, a[2] + math.pi)
        e, why = half_turn(a, b9, 30)
        assert e and all(v[0] > 0 for v in e), why
        g = gap(run(a, e), b9)
        worst = [max(worst[0], g[0]), max(worst[1], g[1])]
    check("EDT-M-09 half turn", worst[0] < GAP / 100 and worst[1] < KINK / 100, f"max {worst[0]:.1e} m, {worst[1]:.1e} rad")

    # E-10 exact fit: no element of length zero
    e = with_straights(1e-12, [(10, 0, 0)], 0)[0]
    check("EDT-M-10 exact fit leaves the empty straight out", len(e) == 1 and with_straights(5e-4, [(10, 0, 0)], 1)[0] is None, f"{len(e)} element")

    # E-11 reverse: back at the start, twice gives the original (plan only)
    chain = [(50, 0, 0), (40, 0, 1 / 150), (70, 1 / 150, 1 / 150), (60, 1 / 150, -1 / 200), (30, -1 / 200, -1 / 200)]
    rs, rc = reverse(a, chain)
    back = run(rs, rc)
    g = gap(back, (a[0], a[1], a[2] + math.pi))
    _, twice = reverse(rs, rc)
    check("EDT-M-11 reverse", g[0] < GAP / 100 and g[1] < KINK / 100 and twice == chain, f"{g[0]:.1e} m, {g[1]:.1e} rad")

    # E-12 split inside a vertical curve: two parabolas with the PVI in the middle of each part
    worst = 0
    for f in (.1, .5, .83):
        s1 = f * L
        gm = g1 + (g2 - g1) * f
        first = lambda s: g1 * s + (gm - g1) * s * s / (2 * s1)
        second = lambda s: z(s1) + gm * (s - s1) + (g2 - gm) * (s - s1) ** 2 / (2 * (L - s1))
        worst = max([worst] + [abs(first(s1 * t) - z(s1 * t)) for t in (0, .3, 1)]
                    + [abs(second(s1 + (L - s1) * t) - z(s1 + (L - s1) * t)) for t in (0, .4, 1)])
    check("EDT-M-12 split inside a vertical curve", worst < 1e-12, f"max {worst:.1e} m")

    print(f"\n{'ALL PASS' if not FAILED else str(FAILED) + ' FAILED'}")
    return 1 if FAILED else 0


if __name__ == "__main__":
    sys.exit(main())
