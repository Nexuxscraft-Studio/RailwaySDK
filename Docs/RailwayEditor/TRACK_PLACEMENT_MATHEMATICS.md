# RailwayEditor — mathematics of track placement

Status: implemented in Build 006.7, `EditCore/TrackPlacement.*`. Elements, signs and frames are those of [RailwayTrack](../RailwayTrack/MATHEMATICS.md): metres, radians, X forward, Y right, curvature positive to the right. Ideas and reference checks: [TRACK_EDITING_MATHEMATICS](TRACK_EDITING_MATHEMATICS.md).

## 1. Free elements

| Element | Rule |
|---|---|
| straight | length = projection of the target on the tangent; behind the end: refused |
| curve, fixed radius | arc angle = angle of the target around the centre, `atan2(x, R - side·y)`; more than 270° counts as behind |
| curve through the mouse | the arc behind its transition passes through the target. The curvature is searched from flat to tight in steps of 15 % and bisected, so the largest radius is found first |
| length, arc angle | taken as given; both together are a contradiction |
| transition | clothoid from the present curvature to ±1/R or 0; length = distance to the target or as given |

Smallest radius 1 m and largest gradient are the limits of RailwayTrack itself. Shortest element: 1 mm. A full circle is refused.

## 2. Automatic transition

Length between curvature `k0` and `k1` with setting `Ls`: `Ls · |k1 - k0| / max(|k0|, |k1|)`, at least 0.1 m. So a transition from the straight has `Ls`, and a change to the opposite curve of equal radius has `2 Ls`. A difference below 1e-9 1/m is rounding; the old curvature is continued.

## 3. Reaching another end

The other end is first left backwards until its curvature is zero.

| Case | Solution |
|---|---|
| in line | straight |
| tangents meet | straight, transition, arc, transition, straight. The curve is evaluated once from the origin; tangent lengths follow from its end, so the closing error is rounding |
| parallel, shifted | curve and equal counter-curve; the arc is bisected, the rest is a straight |
| *Through Mouse* | the largest radius that fits |

Refused with a reason: opposite direction, tangents behind an end, not enough space, wrong side, transition mode, a given length or angle.

## 4. Heights

A change of gradient `dg` gets a parabola of length `Rv · |dg|`, at least 1 cm. It lies completely behind the start, so confirmed track keeps its height. For end height `Z1`, start gradient `g0`, length `L`, `H = Z1 - Z0 - g0·L`:

`g = g0 + sign(H) · 2|H| / (L + sqrt(L² - 2 Rv |H|))`

A negative root means that the height cannot be reached; the message names the limit. With height **and** gradient given (another track, parallels) a second vertical curve is put at the end and the middle gradient is bisected.

**Stations must not nearly coincide.** Meshes are stored in single precision. Two stations a few nanometres apart make a triangle without area, and the mesh of the whole chunk fails. This was found by the end-to-end test. Therefore vertical curves end 1 mm before their neighbours, and points of cant and profile are put exactly on the element border when they are closer than 1 µm. The shorter curve changes heights by less than 0.02 mm.

## 5. Cant

The cant setting applies to curves, with the sign of the curve. It changes only on clothoids. Without a transition a change is refused, never spread.

## 6. Cutting

A cut never moves track: the piece starts at the evaluated pose, parts of a parabola are parabolas again, cant is evaluated at the cut. Checked for every range of a mixed chain: plan 2 µm, height 0.02 mm, cant 1e-8 m.

## 7. Checks

`Railway.Editor.Placement` runs the same cases as a program without the engine: hand-calculated arcs, clothoid values from numerical integration, vertical curves, joins and about 2500 random chains. Each chain is built by `FTrackAlignmentBuilder`, so the tolerances of Build 003 hold (1e-6 m, 1e-9 rad). Refusals must have a reason. The program made 14138 checks without failure.
