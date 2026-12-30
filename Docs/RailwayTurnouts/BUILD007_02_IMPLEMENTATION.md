# Build 007.2 — mathematical core of RailwayTurnouts: implementation and tests

Specification: [MATHEMATICS](MATHEMATICS.md), [VALIDATION_AND_TESTS](VALIDATION_AND_TESTS.md). Review: [BUILD007_02_REVIEW](REVIEWS/BUILD007_02_REVIEW.md). **Every dimension in code, tests and documents is synthetic.** Nothing here describes a real turnout or proves that a turnout may be used in operation.

## 1. What exists

New runtime module `RailwayTurnouts`, depends on `Core` and `RailwayTrack`. `TurnoutCore/` contains no Unreal type.

| File | Content |
|---|---|
| `PlanPath` | path of straights and arcs in plan: evaluate, offset point, projection |
| `RailCrossing` | general crossing search of two offset paths: crossings, touches, common rail |
| `BladeMotion` | S(q) for hinged heel and bending zone, rotation angle, lowered tops |
| `InclinedPlane` | height, grade and cant of the common plane |
| `TurnoutTypes` | input values, codes, report, conversion of the ratio |
| `TurnoutLayout` | the result: ports, frog, knees, gaps, check gauge, blades, check and wing rails, list of rails; compiled once, then constant |
| `TurnoutPaths` | paths as `FTrackAlignmentDesc` in a route, and back |
| `TurnoutUnreal/RailwayTurnouts` | module start only |

Not contained: assets, schema, track cutting, actors, meshes, editor, Blueprint, state machine, intervals and contact query, network. Existing modules are unchanged; the plugin descriptor lists the new module.

## 2. Approved decisions in the code

| Decision | Where |
|---|---|
| TI-O1 own entity | layout with three ports and its own paths; no reference to a track |
| TO-O1 own module | `RailwayTurnouts` |
| DD-O1 one definition for both hands | the hand is an argument, not part of the values |
| MAT-O1 `tan α = 1/n` | `AngleFromRatio`, `RatioFromAngle`, `CheckRatio` |
| MAT-O3 exact common plane | `InclinedPlane`, `MakeAlignments` |
| MAT-O2, REN-O2 | `EHeelType::Pivoted` rotation, `Flexible` bending zone. No clamped beam |

Section 3 of [DECISIONS](DECISIONS.md): DD-O4, MAT-O4, MAT-O5, PI-O3 and PI-O5 are used as recommended.

## 3. Differences from the specification of 007.1

No difference changes the architecture. **D1 corrects a formula; please read it.**

| | Specification | Implementation | Reason |
|---|---|---|---|
| D1 | angle of the blade `2 asin(D/(2 L_b))` | `2 asin(D/(2 r))`, r = pivot to tip at the gauge face | L_b is a length along the path. The curved blade is longer at its gauge face; the formula opened the tip of SYN-T1 by 0.48 mm too much, more than the 0.1 mm of RENDERING §4. The straight blade is unchanged. Documents corrected |
| D2 | M07: even samples, difference ≤ 1e-6 | the corner at the full head is one more sample | even samples miss the corner by up to 3.3e-6 m. The limit is unchanged |
| D3 | search skips element pairs by bounding box | every pair is calculated | few elements; one less place for a lost root |
| D4 | tests with three forms of movement | two | the clamped beam was not approved |
| D5 | codes `RadiusBelowRule`, `GradeAboveRule`, `CantAboveRule` | not repeated; the builder of RailwayTrack reports them for the stored paths | one place for one rule; tested |
| D6 | `RailFeetAtPort` | error if the layout is for display, else warning; without foot width "not checked" | as the table of codes says |
| D7 | — | new codes `NotConverged`, `GuardRailInvalid`, `WheelsetInvalid`, `PathsInvalid`, `CheckNotMade` | cases without a code |
| D8 | — | a branch with a reverse curve beside its blades is refused (`ElementNotSupported`) | condition of MATHEMATICS §7; review B-M1 |

Assumptions: lengths of check and wing rails are measured from the theoretical frog point. The flare is a straight line. A lowered frog point is not longer than the way from the real point to the nearer port.

Kinds of finding: *invalid* and *unsupported* (no layout), *warning*, *information*, *not checked*. A check whose values are missing is reported as not checked, never as passed.

## 4. Tests

| Check | Result |
|---|---|
| `python -I turnout_reference.py` | passed, two methods differ by at most 7.11e-15 |
| `Scripts/Test-TurnoutCore.ps1` (MSVC 14.44, `/std:c++20 /fp:precise /W4 /WX`) | 28 of 28 tests, 1146 compared values and 15,739 conditions (after the correction from the owner's review) |
| `Scripts/Test-TrackCore.ps1` (TurnoutCore is built on it; its code is unchanged) | 0 failures |
| `RailwaySDKEditor Win64 Development`, UE 5.9, `-DisableAdaptiveUnity` | succeeded, without starting the editor. The first attempt failed (names in the unity build) |
| `Scripts/Test-RailwayCore.ps1 -IncludeTurnouts` (NullRHI, on request of the owner after the first report, **before** the correction from the owner's review) | 241 of 241 passed, 28 of them `Railway.Turnouts.*`; module started; no error in the log |

The program writes every compared value with expected value, calculated value, absolute and relative difference, limit and result to `Report/TurnoutCore-<id>/TurnoutCoreValues.csv`.

Expected values are literals from [turnout_reference_007_2.py](Reference/turnout_reference_007_2.py): closed formulas with 50 digits. The C++ code does not use these formulas; it searches crossings. Three cases were added: SYN-T9 (heel on the straight), SYN-T10 and T11 (smallest flangeway between full head and heel, and at the heel).

| Group | Tests | Largest difference | Limit |
|---|---|---|---|
| ports, both hands | `Geometry.Ports`, `Ratio`, `Continuity`, `Gauges` | 7.1e-15 m | 1e-11 m |
| left against right, 1000 seeded sets | `Geometry.Mirror` | 6.1e-14 m | 1e-12 m |
| frog, knees, gaps, check gauge | `Frog.Reference`, `LimitAngle`, `GuardRails` | 1.1e-14 m | 1e-11 m |
| closed formula against search, 1000 sets | `Frog.ClosedAgainstSearch` | 7.3e-14 m | 1e-11 m |
| other crossings, joints, touches, common rail | `Crossing.*` | 8.9e-15 m; two roots near a touch 6.9e-11 m | 1e-11 m; 1e-9 m |
| blade points, smallest flangeway, rotation | `Blade.Reference` | 2.5e-14 m; 1.4e-17 rad | 1e-11 m; 1e-13 rad |
| smallest flangeway against 20,001 samples | `Blade.DenseFlangeway` | 6.9e-10 m | 1e-6 m |
| movement, positions, lowered tops | `Blade.Movement`, `Positions`, `LoweredTops` | 4.4e-16 | 1e-14 |
| heights and cant at the ports, common plane | `Slope.Ports`, `CommonPlane` | 1.3e-15 m | 1e-11 m |
| stored heights, table N = 1 to 8 | `Slope.StoredTable` | within 1 % of the table | 1 % |
| stored form in the real builder, N = 5 and 8, 20,001 stations | `Slope.StoredInRoute` | 3.3e-7 m off the plane | 1e-6 m |
| the same at 1e5 m | `Slope.StoredInRoute`, `RigidMotion` | 2.1e-11 m | 1e-9 m |
| codes, neighbours of the limits, NaN and ±∞, wheelsets | `Validation.*`, `Slope.ReadStoredPaths` | — | exact set of codes |

### 4.1 Failures while the tests were written

The first run passed 24 of 28. No limit was changed.

| Test | Cause | Change |
|---|---|---|
| `Blade.Positions` | D1, a fault in formula and product code | code and documents corrected |
| `Blade.DenseFlangeway` | D2 | corner added to the samples |
| `Frog.ClosedAgainstSearch` (1.97e-11 m) | the comparison formula in the test lost digits in `Ro − Up`. A calculation with 50 digits agrees with the product code within 3e-15 m | formula of the test |
| `Validation.FurtherCodes` | the test looked at one blade only | expected value of the test |

### 4.2 NOT RUN

- NullRHI automation after the correction from the owner's review. Repeated after it: the standalone tests and the Unreal compile.
- Shipping build, cook, package, D3D12, use in the editor window: not part of this build.
- Rounding and the 1000 sets were tried with one compiler only.

## 5. Limits

- Through path straight, diverging path of straights and arcs with a turn below 90°. No clothoid, no other turnout types.
- `BladePoint` moves points at right angles to the closed blade. The rigid rotation differs by 0.011 mm sideways and 1.5 mm along the track at the tip of SYN-T1.
- A reverse arc beside a flexible blade: see the known limit in the [review](REVIEWS/BUILD007_02_REVIEW.md).
- The layout describes one frog and two paths. Other turnout types need another interface; accepted by the owner for Build 007 ([TO-O4](DECISIONS.md)).
- The movement is a kinematic form, no calculation of bending or strength. The checks with a wheelset are simple lateral comparisons without yaw, wear or tolerances.
- Heights and cant in the stored form are approximations of the plane within 1e-6 m for the default number of pieces; plan and port values are exact.
- Fields of the values are not a file format; 007.3 defines the stored data.
