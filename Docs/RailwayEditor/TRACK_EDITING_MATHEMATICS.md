# RailwayEditor — track editing mathematics

Status: proposal, checked with [track_editing_reference.py](Reference/track_editing_reference.py). Element formulas, signs and frames are those of [RailwayTrack MATHEMATICS](../RailwayTrack/MATHEMATICS.md) and are not repeated: X forward, Y right, heading and curvature positive to the right.

## 1. Split

Element with length `L`, curvature `k0` to `k1`, split at `s`: `km = k0 + (k1 - k0) s / L`. Parts `(s, k0, km)` and `(L - s, km, k1)`. The start pose of the second part is evaluated by RailwayTrack. Checked for straight, arc and clothoid: 6e-14 m and 2e-16 rad.

Splits closer than 1 mm to an element border are refused, because they would create elements that no one can select.

## 2. Tangent to tangent

Poses `A` and `B`, deflection `d = wrap(hB - hA)`. The tangents meet in `V`. Symmetric curve: transition `Ls`, arc `R`, transition `Ls`.

1. Arc angle: `|d| - Ls / R`. Negative: transition too long for this angle.
2. The curve is integrated once from the pose (0, 0, 0): end `(ex, ey, d)`.
3. Tangent lengths: `T2 = ey / sin d`, `T1 = ex - T2 cos d`.
4. Straights: `a = |AV| - T1`, `b = |VB| - T2`. Both must be at least 0, otherwise the radius is too large for the space.

Because step 2 uses the evaluated curve and not a series, the end meets `B` within rounding: 85 solved cases, 4e-13 m and 4e-16 rad.

`d` near 0 or 180 degrees has no usable intersection: parallel ends use §3, opposite directions are refused.

## 3. Parallel ends

Two equal opposite curves with transitions. The lateral offset grows with the arc length, so the arc is found by bisection. Refusals: transitions alone exceed the offset; offset too large for a turn below 90 degrees. Checked: 4e-14 m.

General position (different heading, no space for one curve): two curves with one free parameter. Solved in 006.7 by a bracketed search over the radius with the same checks; no result is accepted on iteration count alone.

## 4. Ambiguity

Two ends do not define one curve. In the reference example 69 of 188 pairs of `(R, Ls)` were valid, with radii from 60 to 400 m. Therefore the tool shows proposals and the user decides. Fixed order: rule breach, largest radius, shortest total length, shorter transition. So the same input always gives the same list.

## 5. Closing

- Curves are computed in coordinates relative to `A`, then stored. Far from the origin this keeps the last digits.
- The final check is always `FTrackAlignmentBuilder` plus the comparison of the end pose with `B` (1e-6 m, 1e-9 rad).
- Rounding lengths to 1 mm breaks the joint: 0.36 mm gap and 5e-7 rad kink in the example, 360 and 480 times the limits. Rounded values must be put in **before** solving; one element stays free and takes the rest.

## 6. Change of a value

The alignment is a chain. Changing element `i` moves all later elements by one rigid motion in the plane (rotation and shift). For a fixed end, two lengths and one curvature must be solved together. If the neighbours are straight - curve - straight, §2 is used with the same tangents; otherwise the change is refused in Build 006.

Heights belong to stations. After a length change the profile points and cant points behind the element move by the change of length; points inside keep their relative place. The tool shows this shift. It is reported in `FStationMap`.

## 7. Vertical curve

Between grades `g1` and `g2` with length `L`: parabola, `z = g1 s + (g2 - g1) s² / (2 L)`, radius `L / |g2 - g1|`, offset at the grade change `|g2 - g1| L / 8`, high or low point at `-g1 L / (g2 - g1)` when inside. Example +25 ‰ to -10 ‰ with 60 m: radius 1714 m, offset 262.5 mm. The representation is that of RailwayTrack; no circular vertical curves (O-06).

## 8. Limits

Reference checks use the same element integration for solving and checking. They prove the closing, not the element formulas; those were proven in Build 003. C++ tests in 006.7 compare with RailwayTrack directly.
