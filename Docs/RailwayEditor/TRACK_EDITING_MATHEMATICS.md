# RailwayEditor — track editing mathematics

Status: §1, §6, §6a and §7 are built in 006.8, §9 to §11 describe details of the implementation; §2, §3 and §7 are used in 006.7 as described in [TRACK_PLACEMENT_MATHEMATICS](TRACK_PLACEMENT_MATHEMATICS.md). Code: `EditCore/TrackGeometryEdit` and `EditCore/ProfileFromGround`, without engine types. The plan was first checked with [track_editing_reference.py](Reference/track_editing_reference.py). Element formulas, signs and frames are those of [RailwayTrack MATHEMATICS](../RailwayTrack/MATHEMATICS.md) and are not repeated: X forward, Y right, heading and curvature positive to the right.

## 1. Split

Element with length `L`, curvature `k0` to `k1`, split at `s`: `km = k0 + (k1 - k0) s / L`. Parts `(s, k0, km)` and `(L - s, km, k1)`. The start pose of the second part is evaluated by RailwayTrack. Checked for straight, arc and clothoid: 6e-14 m and 2e-16 rad.

**Heights at a split.** On a constant grade both parts get an end point at the split height. Inside a vertical curve each part becomes its own parabola: grade point in the middle of the part, curve length = length of the part, end point with curve length 0 (checked: 1e-16 m). Because the builder compares curve ends strictly and `MaxGradeBreak` is 0, the operation chooses stations in double precision so that a curve never ends behind the next point, and always runs the builder before it reports success.

**Cant at a split** is interpolated linearly; both parts get that value.

Splits closer than 1 mm to an element border are refused, because they would create elements that no one can select. Splits closer than 0.9 mm to the end of a vertical curve or to a cant point are refused too: the stations would have to be moved together (§10) and the heights would change.

## 2. Tangent to tangent

Poses `A` and `B`, deflection `d = wrap(hB - hA)`. The tangents meet in `V`. Symmetric curve: transition `Ls`, arc `R`, transition `Ls`.

1. Arc angle: `|d| - Ls / R`. Negative: transition too long for this angle.
2. The curve is integrated once from the pose (0, 0, 0): end `(ex, ey, d)`.
3. Tangent lengths: `T2 = ey / sin d`, `T1 = ex - T2 cos d`.
4. Straights: `a = |AV| - T1`, `b = |VB| - T2`. Both must be at least 0, otherwise the radius is too large for the space. A straight shorter than 1e-7 m is rounding and is left out, because the builder refuses length 0. Between 1e-7 m and 1 mm the proposal is dropped.

Because step 2 uses the evaluated curve and not a series, the end meets `B` within rounding: 85 solved cases, 4e-13 m and 4e-16 rad.

If `V` lies behind an end, the reason is "tangents meet behind an end", not the radius. Near 180 degrees `V` moves very far away; proposals with a straight above 5 km (setting) are dropped.

**Exactly 0 degrees:** §3. **Exactly 180 degrees (return loop):** the lateral distance fixes the radius for a given `Ls`; it is found by bisection, and one straight takes the rest. Checked: 1e-13 m.

## 3. Parallel ends

Two equal opposite curves with transitions. The lateral offset grows with the arc length, so the arc is found by bisection in the frame of `A`. The remaining length along the track becomes a straight. Refusals: transitions alone exceed the offset; offset too large for a turn below 90 degrees; not enough length. Checked with the full end pose and a rotated start: 6e-14 m.

General position (different heading, no space for one curve): two curves with one free parameter. Not built in 006.7. Planned: a bracketed search over the radius with the same checks; no result is accepted on iteration count alone.

## 4. Ambiguity

Two ends do not define one curve. In the reference example 69 of 188 pairs of `(R, Ls)` were valid, with radii from 60 to 400 m. Therefore the tool shows proposals and the user decides. Fixed order: rule breach, largest radius, shortest total length, shorter transition. So the same input always gives the same list.

## 5. Closing

- Curves are computed in coordinates relative to `A`, then stored. Far from the origin this keeps the last digits.
- The final check is always `FTrackAlignmentBuilder` plus the comparison of the end pose with `B` (1e-6 m, 1e-9 rad).
- Rounding lengths to 1 mm breaks the joint: 0.36 mm gap and 5e-7 rad kink in the example, 360 and 480 times the limits. Rounded values must be put in **before** solving. A pose in the plan has three values, so **three** unknowns must stay free (for example two straights and the arc length). One free element is not enough.

## 6. Change of a value

The alignment is a chain. Changing element `i` moves all later elements by one rigid motion in the plane (rotation and shift). For a fixed end, two lengths and one curvature must be solved together. If the neighbours are straight - curve - straight, §2 is used with the same tangents; otherwise the change is refused in Build 006. Details: §9.

Heights and cant belong to stations. When the length changes, points behind the element move by the difference and points inside keep their relative place. Moving stations alone changes grades: 10 m rise on 1000 m is 10 ‰; with 100 m more length it is 9.09 ‰, also in front of the element. So each operation has a rule:

| Operation | Heights | Cant |
|---|---|---|
| change length, default "keep heights" | heights stay, grades change; old and new grade are shown | values stay |
| change length, option "keep grades" | later points move up or down | values stay |
| append, prepend | new end point continues the last grade; the old end point is removed when the grade does not change | last value continues, 0 on a straight only when the user sets it |
| delete at an end | new end point at the cut, as in §1 | interpolated at the cut |

The first and last point must always be at 0 and at the total length, otherwise the builder reports missing coverage. A shorter tangent can make vertical curves overlap; then the edit is refused with the place.

## 6a. Join and reverse

**Join** needs equal gauge, reference width, pivot and cant at the joint, and equal height. Equal grade: the point at the joint is removed, and two parabolas made by a split become one again. A point with curve length 0 is never kept there: rounding gives a tiny grade break, which the exact limit 0 refuses. Different grade: the user must enter a vertical curve. In the plan, the second track gets a derived start, so it moves by the remaining gap. The largest movement along the track (gap + kink x length, and the same for a remaining difference of the gradients) is shown and must stay below 1e-5 m, otherwise the join is refused.

**Reverse**, length `L`: order of elements reversed; `k0' = -k1`, `k1' = -k0`; start = old end pose with heading + 180 degrees; stations `L - s`; heights and vertical curve lengths stay; cant `h' = -h`, because left and right change; the ramp flag of an interval moves to its new first point. The low-rail pivot is not affected (it uses the amount of cant). Negative zero is stored as zero. The plan part was checked (6e-14 m, twice reversed = original); cant and profile are checked in C++ against RailwayTrack (`TrackGeometryEditCases.inl`, case `Reverses`). Twice reversed gives the same lengths, curvatures, heights and cant bit by bit where no station had to be rounded; the start pose is evaluated and returns within 1e-12 m.

## 7. Vertical curve

Between grades `g1` and `g2` with length `L`: parabola, `z = g1 s + (g2 - g1) s² / (2 L)`, radius `L / |g2 - g1|`, offset at the grade change `|g2 - g1| L / 8`, high or low point at `-g1 L / (g2 - g1)` when inside. Example +25 ‰ to -10 ‰ with 60 m: radius 1714 m, offset 262.5 mm. The representation is that of RailwayTrack; no circular vertical curves (O-06).

## 8. Limits

Reference checks cover the plan and simple parabolas only and use the same element integration for solving and checking. They prove the closing, not the element formulas; those were proven in Build 003. C++ tests in 006.7 and 006.8 compare with RailwayTrack directly and with references that share no code with the product: Simpson integration of the curvature, integration of the gradient, own linear interpolation of the cant.

## 9. What stays when an element changes (006.8)

| Hold | Moves | Heights |
|---|---|---|
| Start | everything behind the element, as one piece | Keep Heights: points keep their height. Keep Gradients: later points move up or down |
| End | everything before it. The new start pose is the rigid motion that brings the new end pose onto the old one | the same, counted from the end: the end keeps its height |
| Both | nothing outside of straight – curve – straight | both ends keep height **and gradient** |

**Both.** The curve between the two straights has the turn `T`, which must stay. If length and radius are not both free, one of them follows from `T`:

- radius given: arc length `L = (T - turn of the other elements) / k`
- length given: `k = (T - other turn) / (L + half the lengths of the transitions that follow the arc)`, because the turn of a transition is linear in its end curvature
- transition changed: the arc beside it takes up the difference

The two straights close the plan in the frame of the first one: `b = (goal.y - curve.y) / sin T`, `a = goal.x - curve.x - b cos T`. The end pose is evaluated again and must meet the old one within a tenth of the limits of the builder (1e-7 m, 1e-10 rad). Refused with its reason: no straight on both sides, parallel straights (`|sin T| < 1e-6`), transitions that turn further than the curve, a straight shorter than 1 mm, a curve that would turn to the other side.

With both ends fixed the total length changes, so the outermost height points slide along the gradients of the ends. With a single point its station follows from both gradients. If the profile has one gradient from end to end, a different total length cannot keep both heights and both gradients; the change is refused. After solving, the gradients of both ends are compared with the old ones (1e-8).

**Transitions follow.** A transition that touched the old curvature takes over the new one (switch in the panel). Otherwise the sudden change of curvature is reported.

## 10. Stations that are almost equal

The mesh cannot separate two stations a few nanometres apart, and the builder compares strictly. After every change the stations of elements, cant points and ends of vertical curves are therefore either exactly equal or at least 0.9 mm apart. Closer than 1e-6 m counts as the same place. Where that is not possible, the vertical curve becomes up to 16 mm shorter, 2 mm per step, and this is reported.

Every change returns a map from old to new stations, piece by piece and linear. `URailwayTrackEditing::OnStationsChanged` hands it on.

A height typed for any place is the height of the **track**, not of the grade point: inside a vertical curve the height depends linearly on the grade point, so its movement follows from one division. Grade points closer together than a new vertical curve move together; moving only one of them would make a steep step.

## 11. Heights from the terrain

Input: heights of the terrain along the track, largest gradient `g`, vertical radius `R`, wanted height above the terrain. All limits come from the user. The end points of the part keep their height; where the track is connected they also keep their gradient.

1. Terrain every 5 m. Every ground point between the ends is checked. A gap, or two points more than 20 m apart, is refused with its place and never bridged.
2. The middle between the lowest and the highest `g`-limited envelope of the terrain. It keeps `g` itself and is the centre of the candidates: 13 heights up to 4 m above and below, every 20 m.
3. Shortest path. One step joins two candidates up to 1 km apart (more if `R` needs it) with one gradient. Its cost is the squared deviation from the terrain, from prefix sums, plus 5 m²·m for each further point. A state remembers gradient and free length of the step before it, so a vertical curve of length `R |g2 - g1|` always fits between its neighbours. Per point, the cheapest state in each of 8 gradient classes is kept.
4. Points that save too little are removed, the others are moved off the grid in steps that become smaller. Each step keeps all limits.
5. Radius and gradient of the result are checked against the entered values. A gradient that exactly reaches the limit is allowed. Then the builder decides, as for every change.

It is a heuristic: not finding a profile is no proof that none exists. The deviation is measured to the grade lines, not to the parabolas between them. The result is only a preview.

Measured without the engine, 81 synthetic lines of 1, 10 and 50 km with gradients of 10, 25 and 40 ‰ and radii of 500, 2000 and 10,000 m: 80 profiles, all accepted by the builder and none above the limit; one correct refusal because the fixed heights needed 20.6 ‰. Time up to 4 ms for 1 km, 125 ms for 10 km and about 0.8 s for 50 km.
