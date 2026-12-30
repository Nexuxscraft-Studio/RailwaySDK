#!/usr/bin/env python3
"""
REFERENCE VALUES FOR THE TESTS OF BUILD 007.2 - NOT PRODUCTION CODE.

Prints the literal constants of TurnoutReferenceValues.h. ALL PARAMETERS ARE SYNTHETIC.
Method: closed formulas of MATHEMATICS.md in `decimal` with 50 digits (method A of turnout_reference.py, imported) and,
for the smallest flangeway, a ternary search over closed distances. The C++ code does neither: it searches crossings of
offset curves in double and looks for a change of sign of the slope. The tests contain the printed numbers and never
call Python.

Added to the cases of 007.1:
  SYN-T9   arc shorter than the blades, heel on the straight
  SYN-T10  smallest flangeway between full head and heel
  SYN-T11  smallest flangeway at the heel

Run:  python -I turnout_reference_007_2.py > ../../../Plugins/RailwaySDK/Source/RailwayTurnouts/Private/Tests/TurnoutReferenceValues.h
"""
import pathlib
import sys
from dataclasses import replace
from decimal import Decimal as D

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
sys.dont_write_bytecode = True
import turnout_reference as ref                                             # noqa: E402
from turnout_reference import Turnout, d_acos, d_asin, d_atan, d_cos, d_sin  # noqa: E402

ZONE = D("0.3")


def digits(v) -> str:
    return f"{float(v)!r}" if v == 0 else f"{v:.21g}"


def distance_diverging(t, s):
    """Left rail of Diverging above the left rail of Through (right turnout)."""
    ro, end = t.radius + t.gauge / 2, t.lead + t.radius * t.angle
    if s <= end:
        return ro * (1 - d_cos((s - t.lead) / t.radius))
    return ro * (1 - d_cos(t.angle)) + (s - end) * d_sin(t.angle)


def distance_through(t, s):
    """Right rail of Diverging as seen from the right rail of Through."""
    half, u = t.gauge / 2, s - t.lead
    ri = t.radius - half
    xe, ye = t.radius * d_sin(t.angle), t.radius * (1 - d_cos(t.angle))
    along = (u - xe) * d_cos(t.angle) + (half - ye) * d_sin(t.angle)
    if along <= 0:
        return (u * u + ri * ri).sqrt() - ri
    return half - (-(u - xe) * d_sin(t.angle) + (half - ye) * d_cos(t.angle))


def left_rail(t, s):
    """Point of the left rail of Diverging: the gauge face of its blade."""
    half, turn = t.gauge / 2, min(max((s - t.lead) / t.radius, D(0)), t.angle)
    behind = max(D(0), s - t.lead - t.radius * t.angle)
    ro = t.radius + half
    return (min(s, t.lead) + ro * d_sin(turn) + behind * d_cos(turn), t.radius - ro * d_cos(turn) + behind * d_sin(turn))


def distance(a, b):
    return ((a[0] - b[0]) ** 2 + (a[1] - b[1]) ** 2).sqrt()


def shape(q, zone):
    if zone == 0:
        return q
    lever = 1 - zone / 2
    return q * q / (2 * zone * lever) if q < zone else (q - zone / 2) / lever


def smallest(t, distance, tip, full, heel, zone):
    def free(s):
        return t.throw * shape((heel - s) / t.blade, zone) + max(D(0), distance(t, s) - t.head)
    lo, hi = full, heel                       # the sum of two convex functions is convex here
    for _ in range(130):
        a, b = lo + (hi - lo) / 3, hi - (hi - lo) / 3
        lo, hi = (lo, b) if free(a) < free(b) else (a, hi)
    return min(free(tip), free(full), free((lo + hi) / 2), free(heel))


def solve(t):
    half, ro = t.gauge / 2, t.radius + t.gauge / 2
    ri = t.radius - half
    a, end = t.angle, t.lead + t.radius * t.angle
    o = {k: getattr(t, f) for k, f in (("Gauge", "gauge"), ("Lead", "lead"), ("Radius", "radius"), ("Angle", "angle"),
         ("Through", "through"), ("Leg", "tail"), ("Tip", "tip"), ("Head", "head"), ("Blade", "blade"), ("Throw", "throw"),
         ("Wing", "wing"), ("Check", "check"), ("Blunt", "nose"))}
    o["PortX"] = t.lead + t.radius * d_sin(a) + t.tail * d_cos(a)
    o["PortY"] = t.radius * (1 - d_cos(a)) + t.tail * d_sin(a)
    xf, th, sf, on_arc = ref.diverging_at(t, half, half)
    o["FrogX"], o["FrogAngle"], o["FrogStation"], o["Curved"] = xf, th, sf, D(1 if on_arc else 0)
    kt, kd = ref.diverging_at(t, half - t.wing, half), ref.diverging_at(t, half, half - t.wing)
    o["KneeThroughX"], o["KneeThroughFollow"], o["KneeDivergingX"], o["KneeDivergingStation"] = kt[0], kt[2], kd[0], kd[2]
    rho = ref.nose_distance(t, xf, sf)
    o["RealDistance"] = rho
    if on_arc:                                # both points on the arc in the cases of this table
        turn = th + 2 * d_asin(rho / (2 * ro))
        assert turn <= a
        o["RealStation"] = t.lead + t.radius * turn
    else:
        o["RealStation"] = sf + rho
    phi = d_acos(1 - t.tip / ro)
    tip_d, tip_t = t.lead + t.radius * phi, t.lead + ro * d_sin(phi)
    o["TipX"], o["TipStation"] = tip_t, tip_d
    o["TipOffsetThrough"] = distance_through(t, tip_t)
    full_d, full_t = t.lead + t.radius * d_acos(1 - t.head / ro), t.lead + (2 * ri * t.head + t.head ** 2).sqrt()
    assert full_d <= end
    o["FullDiverging"], o["FullThrough"] = full_d, full_t
    heel_d, heel_t = tip_d + t.blade, tip_t + t.blade
    o["HeelDiverging"], o["HeelThrough"] = distance_diverging(t, heel_d), distance_through(t, heel_t)
    for name, zone in (("Hinged", D(0)), ("Zone", ZONE)):
        o["Gap" + name + "Diverging"] = smallest(t, distance_diverging, tip_d, full_d, heel_d, zone)
        o["Gap" + name + "Through"] = smallest(t, distance_through, tip_t, full_t, heel_t, zone)
        lever = t.blade * zone / 2            # from the heel to the middle of the bending zone
        for side, arm in (("Diverging", distance(left_rail(t, tip_d), left_rail(t, heel_d - lever))), ("Through", t.blade - lever)):
            o["Rotation" + name + side] = 2 * d_asin(t.throw / (2 * arm))
    return o


def crossings():
    """Rows of MATHEMATICS 11.3 with more digits, and the limit angle cases."""
    h, out = D("0.5"), []
    r, l0 = D(150), D(1)
    out.append(("T6", l0 + (r * 2 * h + h * h).sqrt(), D(0), 2 * d_acos(r / (r + h))))
    r1, r2 = D(300), D(100)
    a, b = r1 - h, r2 + h
    y = (a * a - b * b - r1 * r1 + r2 * r2) / (2 * (r2 - r1))
    x = (a * a - (y - r1) ** 2).sqrt()
    out.append(("C1", l0 + x, y, d_atan(x / (r2 - y)) - d_atan(x / (r1 - y))))
    w = D("0.2")
    for sa, sb, what in ((1, -1, "X1RL"), (-1, 1, "X1LR"), (1, 1, "X1RR"), (-1, -1, "X1LL")):
        out.append((what, (sa * h * d_cos(w) - sb * h) / d_sin(w), sa * h, w))
    w, r = D("0.12"), D(100)
    cx, cy, ri = 1 + 2 * r * d_sin(w), r - 2 * r * d_cos(w), r - h
    dx = (ri * ri - (h - cy) ** 2).sqrt()
    out += [("M1A", cx - dx, h, d_asin(dx / ri)), ("M1B", cx + dx, h, -d_asin(dx / ri))]
    return out


def main():
    sys.stdout.reconfigure(encoding="utf-8", newline="\n")
    t1 = Turnout("T1", "1.000", "1", "100", D("0.12"), "20", "8", "0.003", "0.060", "5", "0.100", "0.045", "0.040", "0.010")
    t3 = Turnout("T3", "1.435", "0.5", "200", D("0.14"), "40", "5", "0.003", "0.070", "10", "0.120", "0.045", "0.042", "0.012")
    t4 = Turnout("T4", "0.750", "0", "60", d_atan(D(1) / 7), "14", "5", "0.002", "0.050", "3.5", "0.090", "0.040", "0.036", "0.008")
    t9 = replace(t1, name="T9", angle=D("0.06"), through="25", tail="20", blade="8")
    t10 = replace(t1, name="T10", blade="7", throw="0.3")
    t11 = replace(t1, name="T11", throw="0.6")
    cases = [(t.name, solve(t)) for t in (t1, t3, t4, t9, t10, t11)]
    print("// Generated by Docs/RailwayTurnouts/Reference/turnout_reference_007_2.py. Do not edit. All values are synthetic.")
    print("#pragma once\n\nnamespace Railway::Turnouts::Tests\n{")
    print("struct FSimpleReference\n{\n\tconst char* Name;\n\tdouble " + ",\n\t\t".join(cases[0][1]) + ";\n};\n")
    print("// Right turnouts of MATHEMATICS 11.1; T2 is the mirror image of T1.\ninline constexpr FSimpleReference K_Simple[] = {")
    for name, o in cases:
        print(f"\t{{\"SYN-{name}\",")
        print("\n".join(f"\t\t{digits(v)}, // {k}" for k, v in o.items()) + "\n\t},")
    print("};\n\nstruct FCrossingReference { const char* Name; double X, Y, Angle; };\n\ninline constexpr FCrossingReference K_Crossings[] = {")
    for name, x, y, a in crossings():
        print(f"\t{{\"SYN-{name}\", {digits(x)}, {digits(y)}, {digits(a)}}},")
    print("};\n\nstruct FLimitReference { const char* Name; double Angle, FrogX, FrogAngle, RealDistance; };\n")
    print("// SYN-T1 with an angle just above and below the limit of the curved frog.\ninline constexpr FLimitReference K_Limits[] = {")
    limit = 2 * d_atan((t1.gauge / (2 * t1.radius)).sqrt())
    for name, delta in (("T7", D("1e-6")), ("T8", D("-1e-6"))):
        c = replace(t1, angle=limit + delta)
        xf, th, sf, _ = ref.diverging_at(c, D("0.5"), D("0.5"))
        print(f"\t{{\"SYN-{name}\", {digits(c.angle)}, {digits(xf)}, {digits(th)}, {digits(ref.nose_distance(c, xf, sf))}}},")
    print(f"}};\ninline constexpr double K_LimitAngle = {digits(limit)};\n")
    slope = ref.slope_values(t1, D("0.04"), D("1.06"))
    print("// Port Diverging of SYN-T5 (SYN-T1 with g = 0.04, e = 1.06)")
    for key, name in (("height z", "Height"), ("grade", "Grade"), ("cant angle phi", "CantAngle"), ("cant h", "Cant")):
        print(f"inline constexpr double K_Slope{name} = {digits(slope[key])};")
    print("}")
    return 1 if ref.FAILED else 0


if __name__ == "__main__":
    sys.exit(main())
