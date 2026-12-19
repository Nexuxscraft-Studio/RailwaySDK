# RailwayTrack — validation rules and test concept

Status: proposed test specification for Build 003.1–003.10. **No test described here has been implemented or run in C++.** Reference values were produced by the isolated prototype [Reference/track_reference.py](Reference/track_reference.py) (standard library only, 50-digit `decimal` arithmetic, CPython 3.11.0). Rerun it with `python -I track_reference.py` from the `Reference` folder. All parameters are **synthetic**. None are real railway data.

## 1. Test infrastructure

| Item | Proposal |
|---|---|
| Framework | UE Automation tests (`IMPLEMENT_SIMPLE_AUTOMATION_TEST`, as RailwayCore/RailwayDefinitions) under `Plugins/RailwaySDK/Source/RailwayTrack/Private/Tests/` |
| Names | `Railway.Track.<Area>.<Case>`, e.g. `Railway.Track.Clothoid.Reference` |
| Runner | Extend `Scripts/Test-RailwayCore.ps1` with a track switch or a generic `-Filter` parameter (Codex decides in 003.1; keep English culture, NullRHI and isolated MCP port) |
| Core-only check | Compile all `TrackCore/` sources with plain MSVC C++20 outside UBT, plus a small `main` that runs the core reference cases. This proves the engine-independence boundary (ARCHITECTURE §4) |
| Reference data | Literal constants copied from the prototype output, with the test ID in a comment. Do not call Python at test time |
| Comparison helper | `ExpectNear(Actual, Expected, AbsTol, Label)` reports value, expectation, difference and tolerance. Vectors are compared by Euclidean distance |

## 2. Tolerance policy

Tolerances are set at about **100× the error measured in the prototype**. This absorbs differences between libm implementations (≤ 1 ulp per `sin`/`cos`) and compilers. Per-element tolerances stay at least 1000× below 1 µm; the 56 km long-chain tolerance (1e-8 m) is 100× below. All of them still catch real algorithmic defects (wrong formula, wrong sign, off-by-piece errors appear at ≥ 1e-6 m).

| Quantity | Tolerance | Justification |
|---|---|---|
| Plan position, straight/arc, L ≤ 1 km | 1e-11 m | measured ≤ 2.0e-14 m |
| Plan position, clothoid, L ≤ 1 km | 1e-11 m | normative knot algorithm, 41 stations per element incl. off-grid: ≤ 4.4e-13 m |
| Plan position, clothoid, L ≤ 5 km | 1e-10 m | knot algorithm: 3.7e-12 m (5000 m case) |
| Heading | 1e-13 rad | closed form; measured ≤ 2.8e-17 rad |
| Curvature | 1e-15 m⁻¹ | closed form |
| Frame orthonormality and Cross(T,R) = U | 1e-14 | prototype sweep of 1000 (ψ, g, h) triples: ≤ 2.3e-16 |
| Elevation (profile ≤ 1 km, \|z\| ≤ 1000 m) | 1e-11 m | closed form in double |
| Grade | 1e-14 | closed form |
| 3D distance over ≤ 1 km | 1e-10 m | GL-6 vs closed form; rounding of sums |
| Cant angle | 1e-15 rad | single `asin` |
| Long chain end position (T-LONG-1, 56 km) | 1e-8 m | measured 4.3e-11 m |
| Projection station | 1e-9 m | Newton stop criterion 1e-10 m |
| Continuity at element joints (derived poses) | 1e-9 m / 1e-12 rad | expected ~1e-13 (start pose = computed end; residual from evaluating the left element at its end); not measured in the prototype |
| Mirror symmetry (left vs right curve) | 4·DBL_EPSILON·L | `sin(−x) = −sin(x)` exactly in IEEE libms, but not guaranteed by the C++ standard |

## 3. Reference cases

All horizontal cases start at P0 = (0, 0), ψ0 = 0 unless stated. Values are the 50-digit reference rounded directly to 15 decimals (no double round-trip). Frame values F1 are computed in double from closed-form expressions.

### 3.1 Horizontal elements

| ID | Element (κ in 1/m, L in m) | Station | Expected x [m] | Expected y [m] | Expected ψ [rad] |
|---|---|---|---|---|---|
| H1 | Straight, L = 100 | 100 | 100.000000000000000 | 0.000000000000000 | 0 |
| H2 | Arc κ = +0.01 (R 100, right), L = 50 | 50 | 47.942553860420300 | 12.241743810962728 | 0.5 |
| H3 | Arc κ = −0.01 (left), L = 50 | 50 | 47.942553860420300 | −12.241743810962728 | −0.5 |
| H4 | Arc κ = +0.01, L = 50π (quarter circle) | 50π | 100.000000000000000 | 100.000000000000000 | π/2 |
| H5 | Clothoid 0 → 0.005, L = 60 | 60 | 59.865140552005603 | 2.995182021777425 | 0.15 |
| H5m | same | 30 | 29.995781524649290 | 0.374962334274647 | 0.0375 |
| H5L | Clothoid 0 → −0.005 (mirror of H5) | 60 | 59.865140552005603 | −2.995182021777425 | −0.15 |
| H6 | Clothoid 1/300 → 1/150, L = 40 | 40 | 39.775244800786971 | 3.544620869092234 | 0.2 |
| H7 | Clothoid −0.005 → +0.005, L = 80 (inflection) | 80 | 79.786802078520021 | −5.327240557455447 | 0 |
| H8 | Clothoid 0.005 → 0, L = 60 | 60 | 59.640513962152175 | 5.984585448073732 | 0.15 |
| H9 | Clothoid 0.002 → 0.002 + 1e-12, L = 100 | 100 | 99.334665397281717 | 9.966711081025899 | 0.20000000005 |
| H10 | Clothoid 0 → 0.05, L = 200 (5 rad) | 200 | 36.819929947006837 | 52.231959934603659 | 5.0 (stored/normalized: 5 − 2π) |
| H11 | Arc κ = +1e-12 (R = 1e12 m), L = 100 | 100 | 99.999999999999999999833 (double: 100.0) | 4.9999999999999999999958e-9 | 1e-10 |

Additional horizontal tests:

- **T-H-ARC-CENTRE:** for H2 the centre is (0, 100). Every evaluated point at 10 stations has distance 100 ± 1e-11 m from it. For H3 the centre is (0, −100).
- **T-H-ARC-SMALL (H11 and sweep):** an arc with small κ is **not** equal to the straight within 1e-12 m over 100 m. Its lateral deviation is y = (1 − cos κL)/κ ≈ κL²/2 = 5.0e-9 m for κ = 1e-12 m⁻¹. Required: |x − 100| ≤ 1e-12 m and |y − κL²/2| ≤ 1e-6·κL²/2 (the next term, κ³L⁴/24, is 4e-30 m). Sweep κ ∈ {1e-6, 1e-9, 1e-12, 1e-15} m⁻¹: y/(κL²/2) − 1 must lie within 1e-6 for each, including the case where the y deviation drops below a 1e-12 m absolute tolerance (κ = 1e-15: y = 5e-12 m). The prototype's sinc-chord evaluation reproduces y exactly (relative 0) for all four.
- **T-H-STRAIGHT-OFFSET:** H1 with P0 = (90000, −90000), ψ0 = 0.7. End = P0 + 100·(cos 0.7, sin 0.7) within 1e-10 m. This checks large coordinates.
- **T-H-9 continuity:** the Δκ sweep of MATHEMATICS §4.4. |clothoid − arc| equals Δκ·L²/6 within 0.2 % relative for Δκ ∈ {1e-6, 1e-9, 1e-12}, and is ≤ 1e-11 m for Δκ = 1e-15. No discontinuity for Δκ → 0.
- **T-H-GL:** Gauss–Legendre constants. Σw_j = 2 within 4·DBL_EPSILON. ∫_{-1}^{1} x^k is exact (relative 1e-15) for k = 0…15.
- **T-H-KNOTS:** for H10 the knot count is ceil(0.05·200/1) = 10. Evaluating at every knot station equals the stored knot within 1e-12 m. Evaluating just below and above a knot is continuous within 1e-12 m.
- **T-H-SUBSTATION:** for every element type, evaluating at s then continuing with a new element starting at the pose of s (split test) reproduces the end point of the unsplit element within the position tolerance.

### 3.2 Vertical profile

| ID | Definition | Expected |
|---|---|---|
| V1 | Constant grade 0.025 over 100 m | d(100) = 100.031245118712783 m; θ = atan(0.025) |
| V2 | Grade break detection: PVIs (0, 0), (100, 2), (200, 0) with Lv = 0 | Error `GradeBreak` under default policy; accepted if `MaxGradeBreak ≥ 0.04` |
| V3 | Parabola g −0.02 → +0.02 over Lv = 80 (sag, R_v = 2000) | d over the curve = 80.005333013379039 m; z'' = 0.0005 |
| V4 | PVIs (0, 100.0, –), (200, 104.0, Lv 80), (500, 98.0, Lv 120), (800, 98.0, –) | see table below; d(800) = 800.085325334887 m |
| V5 | Overlapping curves: as V4 but crest Lv = 240 ([80, 320]) and sag Lv = 400 ([300, 700]) | Error `VerticalCurveOverlap` |
| V6 | Profile not covering [0, L] (last PVI at 790 for L = 800) | Error `ProfileCoverage` |

V4 expected values (crest at s = 200, sag at s = 500):

| s | z [m] | g | z'' [1/m] |
|---|---|---|---|
| 0 | 100.000000000000 | 0.02 | 0 |
| 100 | 102.000000000000 | 0.02 | 0 |
| 160 (curve start) | 103.200000000000 | 0.02 | −0.0005 (side After) / 0 (Before) |
| 180 | 103.500000000000 | 0.01 | −0.0005 |
| 200 | 103.600000000000 | 0.00 | −0.0005 |
| 220 | 103.500000000000 | −0.01 | −0.0005 |
| 240 (curve end) | 103.200000000000 | −0.02 | 0 (After) / −0.0005 (Before) |
| 300 | 102.000000000000 | −0.02 | 0 |
| 440 (curve start) | 99.200000000000 | −0.02 | +0.000166666666667 (After) |
| 500 | 98.300000000000 | −0.01 | +0.000166666666667 |
| 560 (curve end) | 98.000000000000 | 0.00 | 0 (After) |
| 700 | 98.000000000000 | 0.00 | 0 |
| 800 | 98.000000000000 | 0.00 | 0 |

Additional: **T-V-INVERSE**: for 50 stations on V4, `DistanceToStation(StationToDistance(s))` equals s within 1e-10 m. Monotonicity: d is strictly increasing. **T-V-KAPPA**: κ_v at s = 200 equals −0.0005 (g = 0). At s = 180 it is −0.0005/(1 + 0.01²)^{3/2}.

### 3.3 Cant

| ID | Definition | Expected |
|---|---|---|
| C1 | e = 1.1 m, h = 0.055 / 0.11 / −0.055 m | φ = 0.050020856805770 / 0.100167421161560 / −0.050020856805770 rad |
| C2 | Linear ramps, points (0, 0), (50, 0), (110, 0.066), (300, 0.066), (360, 0), e = 1.1 | see table |
| C3 | h ≥ e or e ≤ 0 | `InvalidInput` from `CantHeightToAngle`; build error `CantExceedsWidth` |
| C4 | Cant sign opposite to curvature in an arc | Warning `CantSignMismatch` (default on) |

C2 expected:

| s | h [m] | φ [rad] | dh/ds |
|---|---|---|---|
| 0 | 0 | 0 | 0 |
| 50 | 0 | 0 | 0 (Before) / 0.0011 (After) |
| 80 | 0.033 | 0.030004501823477 | 0.0011 |
| 110 | 0.066 | 0.060036058445278 | 0.0011 (Before) / 0 (After) |
| 200 | 0.066 | 0.060036058445278 | 0 |
| 330 | 0.033 | 0.030004501823477 | −0.0011 |
| 360 | 0 | 0 | −0.0011 |

### 3.4 Track frame and rails (F1)

Straight element, P0 = (0, 0), ψ0 = 0.3, elevation 10 m at s = 0, constant grade 0.02, constant cant h = 0.055 m, e = 1.1 m (synthetic), evaluated at s = 10:

| Item | Expected |
|---|---|
| φ, θ | 0.050020856805770, 0.019997333973151 |
| P(s) | (9.553364891256059, 2.955202066613396, 10.2) |
| T | (0.955145479128870, 0.295461120345311, 0.019996001199600) |
| R | (−0.294195429759677, 0.954437032343506, −0.049990002999000) |
| U | (−0.033855026335834, 0.041864993199742, 0.998549527833340) |
| Centerline: C, left rail, right rail | C = P. L = (9.715172377623881, 2.430261698824467, 10.227494501649449). R = (9.391557404888237, 3.480142434402324, 10.172505498350549) |
| LowRail: C, left rail, right rail | C = (9.552839561242539, 2.955039562997205, 10.227494501649449). L = (9.714647047610361, 2.430099195208277, 10.254989003298899). R = (9.391032074874717, 3.479979930786134, 10.2) |
| (left − right)·U0 | 0.055 = h (both pivots) |
| Vertical rail difference | 0.054989003298900 = h·cos θ |

Frame properties tested at 1000 seeded stations on J1 and V4/C2 combined: unit length, mutual orthogonality, Cross(T,R) = U, Cross(R,U) = T, U·Z > 0 (never upside down). The seed is a fixed integer and the generator is a linear congruential function written in the test, so results are reproducible without `std::random` distribution differences.

- **T-F-OMEGA:** on J1 combined with V4 and C2, at 50 stations away from boundaries: `(B(s+δ) − B(s−δ))/(2δ)` for each axis B ∈ {T, R, U} matches `Cross(ω, B)` from MATHEMATICS §8 within 1e-6 (δ = 1e-3 m; finite-difference truncation ≈ δ²·|ω|³).
- **T-F-LOWRAIL-SLOPE:** under LowRail on a linear cant ramp, the finite-difference dC/ds matches the formula of COORDINATE_SYSTEM §7.3 within 1e-6.
- **T-F-STATIC:** `static_assert` that `FTrackFrame`, `TTrackResult<FTrackFrame>` and `FTrackProjection` are default-constructible (compile-time).

### 3.5 Chained alignment (J1) and joins

J1: straight 100 → clothoid 0 → 0.005 (60) → arc 0.005 (50) → clothoid 0.005 → 0 (60) → straight 100, derived start poses from (0, 0), ψ0 = 0.

| End of element at s | x [m] | y [m] | ψ [rad] |
|---|---|---|---|
| 100 | 100.000000000000000 | 0 | 0 |
| 160 | 159.865140552005603 | 2.995182021777425 | 0.15 |
| 210 | 207.861182519015857 | 16.537198808408865 | 0.40 |
| 270 | 260.463226247245340 | 45.274477111484083 | 0.55 |
| 370 | 345.715678453195915 | 97.543200004549999 | 0.55 |

Join tests:

- **T-J-CONT:** at each joint, position from both sides differs ≤ 1e-9 m, heading ≤ 1e-12 rad, curvature equal (J1 is G2 by construction).
- **T-J-GAP:** explicit start poses with a 1e-3 m gap → error `PositionGap`. With 1e-7 m → accepted (tolerance 1e-6).
- **T-J-KINK:** heading kink 1e-6 rad → error `HeadingKink`.
- **T-J-G2:** straight directly into an arc. Accepted by default. With `bRequireCurvatureContinuity` → warning `CurvatureJump`. `EvaluateCurvature` at the joint returns 0 with `Before` and κ with `After`.
- **T-J-STATIONS:** element start stations equal the Neumaier sums of the lengths. The last station equals L exactly as computed by the builder.

### 3.6 Reverse evaluation (R)

- **T-R-1:** for J1 at 20 stations, `OrientFrame(F, Reverse)` gives T' = −T, R' = −R, U' = U, κ' = −κ, g' = −g, h' = −h, φ' = −φ, κ_v' = κ_v, dh/ds' = dh/ds, ψ' = wrap(ψ + π). Cross(T', R') = U'.
- **T-R-2:** walking J1 from s = L to 0 in steps of 0.37 m with a cursor reproduces the forward results at the same stations bit-for-bit.
- **T-R-3:** at each element boundary, `FindElementAtStation(s, Before)` returns element i−1 and `After` returns element i. At s = 0 `Before` returns element 0. At s = L `After` returns the last element.
- **T-R-4:** `ToAlignmentRailSide(Left, Reverse) = Right`, and the rail points evaluated accordingly coincide.

### 3.7 Coordinate transforms (Unreal)

- **T-UE-1:** `ToUnrealPosition((1.5, −2.25, 3.125))` = (150, −225, 312.5) cm exactly. `FromUnrealPosition` round trip is exact for these dyadic values and within 1e-12 m for random values ≤ 1e5 m.
- **T-UE-2:** for F1, `ToUnrealRotation(basis).RotateVector(FVector::ForwardVector/RightVector/UpVector)` ≈ T, R, U within 1e-12.
- **T-UE-3:** with `RouteToWorld` = rotation 30° about Z plus translation (1e7, −5e6, 2e3) cm, positions and directions transform consistently. `IsValidRouteToWorld` rejects scale 1.001 and non-finite transforms.
- **T-UE-4:** `ToDesc` maps FGuid ↔ FTrackElementId losslessly and rejects an invalid GUID, NaN fields and out-of-range enum values with field-specific errors.

### 3.8 Long track (T-LONG)

- **T-LONG-1:** a deterministic 600-element chain (generator below, from `long_chain_elements` in the prototype), derived poses from the origin, ψ0 = 0. Total length 56,250 m. Expected end: x = 2604.525576327 m, y = −1429.937919030 m, ψ = −25.89375 rad (unwrapped sum; stored normalized). Tolerance 1e-8 m / 1e-12 rad.

  ```
  LENGTHS = {80, 100, 120, 150};  CURV = {1/400, 0, -1/250, 1/800, -1/400, 0};  k = 0
  for i in 0..599: L = LENGTHS[i % 4]
     i % 3 == 0: clothoid k -> CURV[(i/3) % 6] over L; k = CURV[(i/3) % 6]
     i % 3 == 1: arc/straight with curvature k over L
     i % 3 == 2: arc/straight with curvature k over L/2
  ```

  (An arc with k = 0 is authored as Straight.)
- **T-LONG-2:** 10,000 straight elements of 10 m each, chained (100 km). The end point is within 1e-8 m of 100 km along ψ0, and start stations are exact multiples of 10 within 1e-9 m.
- **T-LONG-3:** projection at station 99,995 m on T-LONG-2 is accurate to 1e-9 m.

### 3.9 Invalid input, NaN and Infinity (I)

Every query is called with s = NaN, +Inf and −Inf and returns `InvalidInput` with a default value. Every builder field is set to NaN and to ±Inf in turn and yields an Error issue naming that field. Specific cases:

| Case | Expected |
|---|---|
| Length ≤ 0 | Error `NonPositiveLength` |
| Straight with κ ≠ 0, or Arc with κ0 ≠ κ1, or Arc with κ = 0 | Error `TypeCurvatureMismatch` |
| \|κ\| > 1 m⁻¹ | Error `CurvatureSanity` |
| Clothoid K·L > 64 rad | Error `ClothoidTooLong` |
| \|g\| ≥ 0.5 between PVIs | Error `GradeSanity` |
| e ≤ G, G ≤ 0, d_G < 0 | Error `GaugeParameters` |
| Profile/cant stations not strictly increasing | Error `NonMonotonicStations` |
| Empty horizontal list, < 2 PVIs, < 2 cant points | Error `MissingData` |
| Duplicate or invalid element ID | Error `ElementId` |
| s = −1 m, L + 1 m with Reject / Clamp | `OutOfRange` (default value) / `Clamped` (end value) |
| s = −1e-12 m, L + 1e-12 m | `Ok`, value at the end (within ε_s) |
| `DistanceToStation` beyond d(L) | as stations |
| Projection with NaN point or MaxPlanDistance ≤ 0 | `InvalidInput` |
| Cursor from another alignment | ignored; results unchanged |

### 3.10 Projection (P)

Constructive tests: choose s*, lateral offset a, vertical offset b. Build `Q = P(s*) + a·Rh(s*) + b·Z` and expect a candidate with station s*, `LateralOffset` a, `VerticalOffset` b.

| ID | Geometry | Points | Expected |
|---|---|---|---|
| P1 | J1 | s* on every element (incl. 3 per clothoid), a ∈ {−5, −0.5, 0, 0.5, 5}, b ∈ {0, 2} | station within 1e-9 m, offsets within 1e-9 m |
| P2 | J1, MaxPlanDistance 150 | Q before the start (−20, 3, 0) | endpoint candidate s = 0, flag `AtStart` |
| P3 | Hairpin: straight 100 from (0,0) ψ0 0 → arc κ = 0.05 over 20π (ends at (100, 40), ψ = π) → straight 100 | Q = (50, 20, 0), MaxPlanDistance 150 | two candidates: s = 50 and s = 212.831853071795865, both lateral +20, distance 20. Sorted by station on tie |
| P4 | Arc H2, MaxPlanDistance 150 | Q = centre (0, 100) | one candidate, flag `Ambiguous` |
| P5 | J1 | Q 30 m away, MaxPlanDistance 10 | `NoCandidate` |
| P6 | J1 + V4-like profile | Q above the track by 8 m, MaxVerticalDistance 5 | `NoCandidate`. With 10 → candidate with VerticalOffset 8 |
| P7 | J1 | Q exactly on the joint at s = 160 (lateral 0 and lateral −3) | exactly one candidate at s = 160, owned by the element starting there (the arc), no `Ambiguous` flag |
| P8 | J1 | `ProjectPointNear` with hint ±window vs global | identical candidates within the window. A minimum outside the window and the artificial window limits are not reported |
| P9 | J1, MaxPlanDistance 150 | Q constructed at s* = 185 (arc), lateral −5 | exactly one candidate (s = 185). **No** spurious candidates at joints 100, 160, 210, 270, where f does not change sign |
| P10 | J1 with explicit poses, kink of 5e-10 rad at s = 160 (within tolerance) | Q on the normal of the element starting at s = 160, lateral 2 | exactly one candidate at s = 160 |
| P11 | Hairpin of P3, MaxPlanDistance 150 | Q = (50, 10, 0) | two candidates: s = 50 (lateral +10, distance 10) and s = 212.831853071795865 (lateral +30, distance 30). Fails if the broad phase prunes by the best candidate so far |
| P12 | Arc κ = 0.01 (R 100), L = 500π (2.5 revolutions), start (0,0) ψ0 = 0, PVIs (0, 0) and (500π, 10π) (grade 0.02), MaxPlanDistance 10 | Q = (88.354453404829130, 43.268257883845322, 2.0) (s* = 100, lateral −5, on the profile) | three candidates, lateral −5 each: s = 100 (vertical 0, distance 5), s = 100 + 200π = 728.318530717959 (vertical −12.566370614359, distance 13.524558048876), s = 100 + 400π = 1356.637061435917 (vertical −25.132741228718, distance 25.625274275014). No start/end candidates (f(0) = −88.354 < 0, f(L) = +88.354 > 0). With MaxVerticalDistance 5 only s = 100 remains. With MaxCandidates 2: the first two plus `Truncated` |

### 3.11 API behaviour (API)

- **T-API-1:** every function in API_SPECIFICATION §4 is called at least once per element type.
- **T-API-2:** `EvaluateTrackFrame` fields equal the individual `Evaluate*` results bit-for-bit.
- **T-API-3:** `SampleStations` includes every element, profile and cant boundary in range, and satisfies the chord bound (max deviation of the chord midpoint from the curve ≤ tolerance, checked by evaluation).
- **T-API-4:** `EvaluateTrackFrames` equals single calls, for sorted and shuffled inputs.
- **T-API-5:** a built alignment is used from 8 threads concurrently (`ParallelFor` in the UE test) with identical results to single-threaded evaluation. This is a smoke test, not proof of race freedom. Core has no mutable state by design.
- **T-API-6:** results with cursor == without cursor, bit-for-bit, for random-access and sequential patterns.

### 3.12 Performance (PERF) — 003.10, informational

A micro-benchmark in a Development/Test build, not part of pass/fail automation, reports the operations in ARCHITECTURE §11 (median over ≥ 1e6 calls, machine and compiler recorded). Results go to BUILDLOG.md as measurements. Targets that are missed are reported, not hidden.

## 4. Validation rule catalogue (codes for `ETrackIssueCode`)

Errors: `NonFinite`, `NonPositiveLength`, `TypeCurvatureMismatch`, `CurvatureSanity`, `ClothoidTooLong`, `PositionGap`, `HeadingKink`, `GradeSanity`, `GradeBreak`, `VerticalCurveOverlap`, `ProfileCoverage`, `CantCoverage`, `CantExceedsWidth`, `GaugeParameters`, `NonMonotonicStations`, `MissingData`, `ElementId`, `GaugeMismatchRule` (if enabled as error).
Warnings: `CurvatureJump`, `CantGradientJump`, `CantRampTransitionMismatch`, `CantSignMismatch`, `RadiusBelowRule`, `GradeAboveRule`, `CantAboveRule`.

## 5. What these tests do not establish

- They do not validate real-world track data, design limits or comfort criteria. Those require sourced data and licensed standards.
- They do not prove race freedom (only a smoke test) or cross-platform bitwise reproducibility (not promised).
- The performance numbers in ARCHITECTURE §11 remain targets until 003.10 measures them.

## Build 003.4.1 regression suite

Both runners execute the three Railway.Track.Review cases. See [Claude review, Appendix A](REVIEWS/BUILD003_04_REVIEW.md) for all 15 independent positions and headings.

- ClothoidReviewReference checks off-grid and later pieces, inflections, the 64-piece limit and a 5 km spiral. Additional checks include mirrored H10, H9 and a constant-curvature spiral against the circular solution.
- ClothoidReviewCoordinates checks the 90 km pose and rotates and translates H10 to 200 km. Compare Euclidean XY error using the global position rule in MATHEMATICS.md. Local floors are 1e−11 m through 1 km and 1e−10 m for 5 km. Heading tolerance is 1e−13 rad. Existing thresholds remain unchanged.
- BoundaryReview checks Before and After at four J1 joins and a signed arc jump. Compare both curvature and rate with literals. The jump distinguishes side selection even when rates agree. Chain validation belongs to 003.7.

### Build 003.6 automated fixtures

Railway.Track.CantFrame.Reference covers the C1/C2 tables and F1, including both gauge points in the pitched and rolled frame. Sweep uses explicit J1 reference poses, extending the last straight and the zero tail of C2 to match V4 at 800 m. Sampling stays within the original J1 range [0,370] m. The 1,000 basis samples use seed 36 and a 32-bit LCG. The 50 derivative samples use s = 0.5 + 7.4 i m, i = 0…49. Central differences use δ = 0.001 m and tolerance 1e-6 for angular velocity and centre slope.

Validation covers C3/C4, invalid geometry inputs, station policy, gauge separation, low-rail sign reversal and a 100,000 km plan offset. The large-coordinate X check allows two ULPs at the expected coordinate. Both runners use the same test bodies.

## Build 003.7 acceptance evidence

The five Builder tests run from the same C++ fixtures under MSVC and UE. Reference covers J1, both limits, combined grades and cant, offset poses and reverse cursor traversal. Validation covers M-3, ordered multi-error reports, invalid geometry and policy warnings. LongChain checks T-LONG-1 and compensated fractional prefixes. NonFinite mutates individual fields including limits (NaN means unchecked for optional limits). ExtremeGrades checks accepted grades, the strict 0.5 boundary and 51 station samples per case for monotonic distance and inverse error ≤ 1e-10 m.

### Single-panel GL-6 distance envelope

Reference lengths use 60-digit decimal arithmetic and the analytic integral of sqrt(1+g²) for linearly varying grade. The GL-6 column isolates quadrature bias using independently tabulated nodes and weights. MSVC errors are absolute differences from the rounded analytic lengths, measured with /fp:precise. The small differences between columns include binary64 rounding.

| Length (m) | Grades (‰) | GL-6 bias (m) | MSVC error (m) | Within 1e-10 m |
|---:|---:|---:|---:|:---:|
| 1000 | −222.5 → 222.5 | 9.84677e-11 | 9.84528e-11 | yes |
| 1000 | 223 → −223 | 1.01101e-10 | 1.01068e-10 | no |
| 1000 | −240 → 240 | 2.39477e-10 | 2.39538e-10 | no |
| 1000 | −100 → 380 | 2.97744e-12 | 2.95586e-12 | yes |
| 1000 | −490 → 490 | 8.24670e-7 | 8.24670e-7 | no |
| 100 | 490 → −490 | 8.24670e-8 | 8.24670e-8 | no |
| 10 | −490 → 490 | 8.24670e-9 | 8.24670e-9 | no |

The regression verifies both the budget classification and the predicted bias within two ULPs of the length. The 445–446 ‰ crossing applies to the symmetric 1 km case. Equal grade changes can have different biases. Roundtrips do not establish absolute distance accuracy.

### Additional builder diagnostics

PoseSanity rejects start norms above 10⁷ m or absolute input headings above 4π rad. EqualCurvatureClothoid warns without changing element type. InvalidPolicy, InvalidCurveLength and UnsupportedType distinguish bad limits, vertical curve definitions and unsupported enum values. The optional ramp comparison checks both ends against one transition and reports at the ramp start with infinite offset if no candidate exists. CantSignMismatch is reported once per affected arc.

### Build 003.8 verification

ProjectionTests.inl runs in the standalone runner and Railway.Track.Projection.Reference. P1 uses independently integrated plan samples (composite Simpson) and normal offsets. P2–P12 use the fixtures above. Extra cases cover a late nearest candidate, opposite joint derivatives, multi-turn centre representatives and a negative tiny arc at large coordinates. Newton convergence is checked by reference accuracy. The review regression M3 below exercises the full 50 iterations under MSVC.

Builder coverage includes T-API-2/3/4/6, T-LONG-1 with 1000 constructive projection queries (seed 38), T-LONG-2 and T-LONG-3. Long-chain round trips check consistency separately from independent geometric references.

UE reported 8.79 ms for Projection.Reference and 13.44 ms for Builder.LongChain on one local run. Three PowerShell Measure-Command runs of the complete optimized standalone executable including startup took 41.92, 37.89 and 34.17 ms. These are fixture timings. Per-query benchmarks remain in 003.10.

### Build 003.8 mathematical review regressions

The existing Railway.Track.Projection.Reference automation test and standalone runner share the assertions in ProjectionTests.inl. See [the review](REVIEWS/BUILD003_08_REVIEW.md) for all input values, reference derivations and observed results.

- H1 checks two global minima, one hinted minimum and a mirrored spiral. The independent power series resolves the rising and falling crossings inside one knot subdivision.
- M1 rejects the stationary endpoint maximum and checks roots inside and outside the station snap band at an endpoint and joint.
- M2 compares the fused radial calculation to a high-precision angle computed using the exact binary curvature and coordinates.
- M3 exercises the unmodified solver budget, checks NotConverged, one finite estimate and the nearest representable reference station. The adjacent-double cycle was reproduced on x64 MSVC with /fp:precise. Revalidate on other toolchains before assuming identical rounding.

### Build 003.9 Unreal verification

Run Scripts/Test-RailwayCore.ps1 with -IncludeTrack and the UE 5.9 editor command executable. The runner requires the following five tests alongside the prior suite.

- Railway.Track.Unreal.Position checks T-UE-1 exactly for the fixed dyadic reference and to 1e−12 m on 4096 seeded coordinates in ±100 km. All seeded values round-tripped exactly. The 32-bit generator gives a binary grid. A separately measured 97000.001 m input differs by 1.4551915228366852e−11 m after conversion to double centimetres and back. That is one ULP here. A universal 1e−12 m absolute guarantee is impossible for arbitrary double inputs in this range. The grid test retains the specified absolute threshold and the separate representability check uses one ULP.
- Railway.Track.Unreal.Rotation compares all three F1 axes against the independent constants (T-UE-2). F1 displays +2.865983982599° roll. Euler angles are display-only.
- Railway.Track.Unreal.Route covers T-UE-3 with the specified 30° placement, inverse, frame composition, invalid scale, infinite translation and non-unit quaternion.
- Railway.Track.Unreal.Schema covers T-UE-4, D-14 packed word order, round trip, building the mapped description and indexed field errors. The test checks that a failed conversion preserves the last valid description.
- Railway.Track.Debug.J1 submits lines to a transient preview world and compares the returned count to UE line batches. It checks invalid placement, all layers off and each layer individually. Temporary tagged console overrides are removed on exit.

For a real rendered capture run the following separately in PowerShell with a free loopback port in $Port and the editor on PATH. The test writes Saved/RailwayTrack-J1.png (3200 × 1100) and requires over 1000 coloured pixels. Inspect the element transitions, white rails, RGB axes and yellow query segment. NullRHI alone cannot verify the rendered image.

~~~powershell
UnrealEditor-Cmd.exe "$PWD/RailwaySDK.uproject" -RenderOffscreen -unattended -nop4 -NoSound -NoSplash -culture=en "-ModelContextProtocolPort=$Port" -RailwayTrackCapture "-ExecCmds=Automation RunTests Railway.Track.Debug.J1;Quit" "-TestExit=Automation Test Queue Empty" -stdout
~~~
