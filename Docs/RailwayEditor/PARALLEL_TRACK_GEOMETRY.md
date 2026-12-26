# RailwayEditor — parallel tracks

Status: implemented in Build 006.7 (`MakeParallel`). Every parallel is a track of its own with its own radii, lengths, IDs and actor. It is calculated from the elements of the track laid by hand, not copied with a shift.

## 1. Settings

*Number of Tracks* counts the additional tracks; with *Both Sides* it counts for each side. Track `i` lies at `±i · Track Spacing`, horizontally, to the right positive. Number, side and spacing can be changed until the first segment is confirmed. Later changes are announced for the next track.

## 2. Plan

Reference curvature `k`, offset `a`, scale `1 - k·a`:

| Element | Parallel | Accuracy |
|---|---|---|
| straight | same length | exact |
| arc | radius `R·(1 - k·a)`, length `L·(1 - k·a)` | exact |
| clothoid | is **not** a clothoid | chain, see below |

The parallel of a clothoid has the curvature `k(s) / (1 - k(s)·a)` over the length `s - a·θ(s)`. It is replaced by 3 to 96 clothoids (doubling) with the exact curvature at the joints. Three small unknowns, one for the length and two for the inner curvatures, are solved by Newton's method, so that the end meets the exact place and direction (1e-10 m). The lateral distance is then measured at eight places of each piece. The chain is accepted below **0.1 mm**; otherwise the segment is refused.

Largest value in about 1900 random parallels: 0.0997 mm. So a parallel transition appears as several segments in the Route Outliner.

If a parallel would have a radius below 1 m, or the offset lies behind the centre of the curve, the whole step is refused with the number of the track. No parallel is left out and no spacing is changed.

## 3. Height and cant

At the end of each segment all tracks have the same height on the same cross-section, and the gradient `g / (1 - k·a)` that belongs to it. In between their heights can differ, because their lengths differ; above 20 mm the tool shows the largest difference. If a second vertical curve has no room, only the height is met and a warning names the difference of the gradient. Cant is equal on the same cross-section.

## 4. Storing

One click is one undo step for all tracks. They share `ParallelGroup` and keep `ParallelOffsetMeters` for later tools. Afterwards the tracks are independent: deleting or extending one does not change the others.
