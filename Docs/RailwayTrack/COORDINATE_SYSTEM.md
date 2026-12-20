# RailwayTrack — coordinate systems and sign conventions

Status: Build 003 architecture specification (proposed, awaiting owner approval). Nothing in this document is implemented yet.
Decision IDs (D-xx) are shared with [ARCHITECTURE.md](ARCHITECTURE.md). Formulas are derived in [MATHEMATICS.md](MATHEMATICS.md).

## 1. Frames overview

| Frame | Handedness / axes | Unit | Owner | Used for |
|---|---|---|---|---|
| Route-local frame **R** | X forward, Y right, Z up (same component layout as UE) | m, double | RailwayCore/Definitions contract (Build 002) | All authoritative track geometry |
| Track frame **K(s)** | T (longitudinal), R (right), U (up) at station s | m, double | RailwayTrack core | Evaluation results, wheel/rail positions |
| Travel frame **K_dir(s)** | K(s) re-oriented to a direction of travel | m | RailwayTrack core | Vehicles, bogies, cameras |
| Unreal world **W** | X forward, Y right, Z up | cm, double (LWC) | Unreal adapter | Rendering, debug drawing, actors |
| Geographic (ENU / projected CRS) | right-handed East-North-Up | m | RailwayGeo (Build 005, [Docs/RailwayGeo/COORDINATE_SYSTEMS.md](../RailwayGeo/COORDINATE_SYSTEMS.md)) | Imports; out of scope here |

## 2. Route-local frame (authoritative) — D-01

Build 002 already fixed this frame in `URailwayGeoDefinition`: *heading is clockwise in radians from true north to route +X, with +Y right and +Z up*. RailwayTrack uses this frame unchanged for all geometry.

- Origin: the route's geographic origin (GeoDefinition). Track coordinates are positions relative to it, in metres.
- +X: route forward (the GeoDefinition heading). +Y: to the right of +X seen from above. +Z: up (opposite to gravity; deflection of the vertical and earth curvature are ignored in the route-local frame — this is a planar, 1:1 local frame). "1:1" means one route-frame metre is one Unreal metre; how route metres relate to geographic ground distances (projection scale, ppm level) is defined by RailwayGeo GEO-D01/D02 and does not change any formula here.
- Seen from above with Z towards the viewer, X → Y is a **clockwise** quarter turn. This is the axis layout of Unreal Engine; it is left-handed under the right-hand rule. RailwayTrack never relies on a "right-hand rule" interpretation. All vector algebra is defined by components:
  `Cross(a, b) = (a.y b.z − a.z b.y, a.z b.x − a.x b.z, a.x b.y − a.y b.x)`, the same formula as `FVector::CrossProduct`. With it, `Cross(X, Y) = Z`.

Alternative considered: a right-handed ENU-like core frame with a Y flip at the Unreal boundary. Rejected because Build 002 data (stations, platform offsets, heading) already uses the X-forward/Y-right/Z-up contract. A second convention would introduce a sign flip on every boundary and invite bugs.

## 3. Horizontal quantities

| Quantity | Symbol | Definition | Sign |
|---|---|---|---|
| Station (chainage) | s | Horizontal (plan) arc length along the alignment from its start, metres | increases in alignment direction |
| Heading | ψ | Angle of the horizontal tangent from +X towards +Y | ψ increases when turning right (clockwise from above) |
| Horizontal curvature | κ = dψ/ds | 1/m, per metre of **station** | **κ > 0: right-hand curve**, κ < 0: left-hand curve, 0: straight |
| Radius | R = 1/|κ| | m, always positive; only used for display/authoring | — |

Horizontal unit tangent: `t_h = (cos ψ, sin ψ, 0)`. Horizontal right normal: `r_h = (−sin ψ, cos ψ, 0)`. Then `dt_h/ds = κ r_h`: positive curvature bends the path to the right. This matches Unreal's positive yaw (X towards Y).

Headings are stored normalized to (−π, π] per element start (D-03). Differences of headings are always computed as a wrapped difference `wrap(ψa − ψb)` into (−π, π].

## 4. Vertical quantities

| Quantity | Symbol | Definition | Sign |
|---|---|---|---|
| Elevation | z(s) | Height of the profile reference line in route-local Z, metres | up positive |
| Grade | g = dz/ds | Rise over **horizontal** run, dimensionless ratio (Build 002 `MaxGradeRatio` contract) | g > 0 rises in alignment direction |
| Pitch | θ = atan(g) | Angle of the 3D tangent above the horizontal, rad | positive nose up |
| Vertical curvature | κ_v | `z''/(1+g²)^{3/2}`, 1/m | κ_v > 0: sag (Wanne), κ_v < 0: crest (Kuppe) |

‰ and % are display units only. Internal values are ratios (`0.025`, not `25`).

## 5. Station versus three-dimensional track length — D-02

- **Station s** is the horizontal arc length of the plan alignment. It is the canonical parameter of all geometry queries, element boundaries, profile points, cant points and (later) network markers. It matches railway chainage practice and does not change when the vertical profile is edited.
- **Track distance d** is the 3D arc length of the reference line (alignment + profile): `d(s) = ∫₀ˢ √(1 + g(σ)²) dσ`. It depends only on the vertical profile, because horizontal curvature does not change the plan arc length.
- Conversion: `StationToDistance(s)` (closed form/quadrature per profile element plus a cumulative table, O(log n)) and `DistanceToStation(d)` (monotone inverse, safeguarded Newton, O(log n)). See MATHEMATICS §6.4.
- Difference: at a constant grade g, `d = s √(1+g²)`. Example: g = 0.025 over 100 m gives d = 100.031245118712783 m (+31.2 mm).

| API family | Parameter | Reason |
|---|---|---|
| All `Evaluate*`, `FindElementAtStation`, projection results, markers, profile/cant definitions | station s | Stable under profile edits; matches design data |
| Vehicle odometry, running distance, energy/work integrals (Build 009) | track distance d, or station with `ds/dt = v·cos θ` | Physical path length |
| Rail mesh lengths (rendering) | sampled 3D length of each rail curve | Rails are offset curves; neither s nor d equals a rail length in curves |

Recommendation for Build 009 (not decided here): vehicles carry their position as a station and integrate `ds/dt = ±v·cos θ(s)` (+ Forward, − Reverse), where v ≥ 0 is the speed along the **reference line** P(s) (§7.3). This avoids an inverse per step. `DistanceToStation` is provided for odometers and tests.

## 6. Track frame K(s) — D-07

The track frame is a **gravity-referenced yaw–pitch–roll frame**, built analytically from (ψ, θ, φ) at each station. It is not a Frenet frame and not a rotation-minimizing (parallel-transport) frame.

```
T  = ( cosθ cosψ,  cosθ sinψ,  sinθ )      3D unit tangent (longitudinal)
Rh = ( −sinψ,       cosψ,       0    )      horizontal right normal (perpendicular to T)
U0 = ( −sinθ cosψ, −sinθ sinψ,  cosθ )      un-canted up = Cross(T, Rh)
R  =  cosφ·Rh − sinφ·U0                     canted right (lateral) axis
U  =  sinφ·Rh + cosφ·U0                     canted up axis
```

Properties: {T, R, U} is orthonormal and `Cross(T, R) = U`, `Cross(R, U) = T`, `Cross(U, T) = R` (component cross product). The frame has no singularity for |θ| < π/2. Validation restricts |g| to well below 1 (see VALIDATION_AND_TESTS). It does not flip at inflection points or on straights, unlike Frenet. It has no path-dependent twist, unlike parallel transport. It is the same at a station regardless of the direction or history of evaluation.

Why not Frenet: the normal is undefined for κ = 0 (straights) and flips sign at inflection points. It also ignores gravity, so "up" would not be up. Why not rotation-minimizing frames (Bishop 1975; Wang et al. 2008): they must be propagated along the curve, so the result depends on the start frame and integration path, and they drift from gravity-up on 3D curves. Railway cross-sections are defined relative to gravity (cant is a height difference), so a gravity-referenced frame is the physically meaningful choice.

## 7. Cant (superelevation) — D-06

### 7.1 Definitions

| Quantity | Symbol | Unit | Definition |
|---|---|---|---|
| Cant | h | m | Signed height difference of the two rails' running surfaces, measured in the track cross-section along U0 |
| Cant reference width | e | m | Distance between the two rail running-surface reference points (rail-centre distance). Per-track **parameter**, no built-in default |
| Track gauge | G | m | Distance between running edges, measured at depth d_G below the running surface |
| Gauge measurement depth | d_G | m | Parameter, no built-in default (the value depends on the applicable standard; see open question O-05) |
| Cant angle (roll) | φ | rad | Rotation of the cross-section about T |
| Cant gradient | dh/ds | m/m | Per metre of station |

**Sign:** h > 0 and φ > 0 **raise the left rail and lower the right rail** (seen in alignment direction). In a right-hand curve (κ > 0) the outer rail is the left rail. Normally applied cant therefore has the **same sign as κ**. A sign mismatch between h and κ in a curve is a validation warning, not a structural error (it can be intentional, e.g. on reverse curves with shared ramps).

### 7.2 Height–angle conversion

Exact: `h = e · sin φ`, so `φ = asin(h / e)`. Validation requires |h| < e (in practice much smaller; see the TrackRuleDefinition `MaxCantMeters`). The small-angle approximation `φ ≈ h/e` is **not** used. Its error is 2.09e-5 rad at h/e = 0.05 and 1.67e-4 rad at h/e = 0.1, which is large compared with the frame tolerances.

Vertical (gravity-direction) rail height difference on a grade: `h · cos θ`. The difference from h is below 0.2 % for |g| ≤ 0.063. It is documented and tested, not neglected silently.

### 7.3 Rotation axis (pivot) — per alignment

The plan alignment always describes the **track centreline in plan** (at zero cant). The vertical profile z(s) describes one of the following, selected by `ECantPivot` per alignment:

| Pivot | Profile z(s) describes | Track centre point C(s) |
|---|---|---|
| `Centerline` | Height of the track centre (midpoint of the running surfaces) | `C = P(s)` |
| `LowRail` | Height of the low rail's running surface (along U0) | `C = P(s) + (e/2)·|sin φ|·U0` |

Here `P(s) = (x(s), y(s), z(s))` is the reference-line point. For `LowRail` the pivot switches rails when the cant changes sign. Because the offset is (e/2)|sin φ|, C(s) stays continuous (C0) at h = 0. Its derivative kinks only if the cant ramp passes through zero with nonzero slope. Which pivot applies to a real line is a data question, not an engine constant (open question O-04). The API default is `Centerline`.

**Which line T, g, θ and d refer to:** always the reference line P(s), for both pivots. Under `LowRail` the centre path C(s) = P(s) + Δ(s)·U0(s), Δ = (e/2)|sin φ|, has the derivative

```
dC/ds = √(1+g²)·T + Δ'·U0 + Δ·dU0/ds,   Δ' = sgn(h)·h'/2,   dU0/ds = −θ'·T − κ·sinθ·Rh
```

Along a cant ramp, C therefore climbs about |h'|/2 more than P. For a 1:400 ramp that is ~1.25 ‰ (synthetic example). C also shifts slightly along T, so the station of C is not exactly s. Whether physics uses P or C for grade resistance is a Build 009 decision. Under `Centerline`, C = P and the question does not arise. At h = 0 with nonzero h', Δ' is one-sided (C kinks).

Rails are placed at ±e/2 along the **canted** R axis, so their plan offset from the centreline is (e/2)cos φ, not e/2. At φ = 0.1 rad the difference is 0.5 % of e/2. This follows from rigid rotation of the cross-section and is intentional.

### 7.4 Rail reference points

With C(s), R, U from above (left = −R side):

```
Left running-surface point   L_rs = C − (e/2)·R
Right running-surface point  R_rs = C + (e/2)·R
Left gauge point             L_g  = C − (G/2)·R − d_G·U
Right gauge point            R_g  = C + (G/2)·R − d_G·U
```

"Left" and "right" always refer to the **alignment direction** (increasing station). Running-surface points are the wheel–rail contact reference for vehicle physics. Rendering places each crown using the installed gauge anchor for both profiles and imported rails ([RailwayRendering mathematics §2.4](../RailwayRendering/MATHEMATICS.md)). Gauge points are for gauge checks and later flange/turnout geometry. Validation requires e > G > 0 and d_G ≥ 0.

## 8. Direction of travel — D-17

Track data is always evaluated in **alignment direction**. A traversal direction `ETrackDirection { Forward, Reverse }` re-orients results:

| Quantity | Forward | Reverse |
|---|---|---|
| Station progress | ds > 0 | ds < 0 |
| T_dir | T | −T |
| R_dir | R | −R |
| U_dir | U | U |
| Curvature seen by vehicle κ_dir | κ | −κ |
| Grade seen by vehicle g_dir | g | −g |
| Cant seen by vehicle φ_dir / h_dir | φ / h | −φ / −h |
| Heading ψ_dir | ψ | wrap(ψ + π) |
| dκ/ds, dh/ds (per vehicle travel) | as stored | unchanged (both numerator and ds change sign) |
| κ_v, dθ/ds | as stored | unchanged (a sag stays a sag) |
| Left rail (vehicle view) | alignment-left | alignment-right |

`Cross(−T, −R) = Cross(T, R) = U`, so the travel frame stays a proper frame with the same handedness. Physical rail positions do not change. Only labels and signs relative to the vehicle change. Element lookup always uses station and the half-open rule of ARCHITECTURE §6. The lookup function is the same in both directions, but a vehicle moving in Reverse should request `ETrackSide::Before` at boundaries to get the one-sided limit of the element it is leaving or entering in its own travel sense.

## 9. Unreal Engine mapping — D-15

### 9.1 Units and axes

Unreal world axes have the same layout as the route-local frame (X forward, Y right, Z up). **No axis flip is required.** Conversion is a uniform scale by 100 (m → cm), optionally followed by a route-to-world transform:

```
P_W[cm] = RouteToWorld.TransformPosition( 100 · P_R[m] )
v_W     = RouteToWorld.TransformVectorNoScale( v_R )           (directions are unitless)
```

- `RouteToWorld` is a double-precision `FTransform` (UE 5 LWC: `FVector` and `FTransform` are double). The default is identity: route origin = world origin, route +X = world +X. It exists for hosts that place several routes or sub-levels. It must be rigid (rotation + translation, scale 1). A non-unit scale is rejected because it would break the 1:1 rule.
- Conversion functions live only in the Unreal adapter. They use `Railway::Units::ToUnrealCentimeters` / `ToMeters` from RailwayCore. Core code never sees centimetres.
- Floating origin / origin rebasing: UE 5 LWC normally does not need rebasing. If a host rebases, only `RouteToWorld` changes. Track data never changes.

### 9.2 Orientation

Build orientations from basis vectors, never from Euler angles:

```
FMatrix M(FPlane(T,0), FPlane(R,0), FPlane(U,0), FPlane(0,0,0,1));   // rows = X, Y, Z axes
FQuat   Q(M);                                                         // then RouteToWorld.GetRotation() * Q
```

Required test (VALIDATION_AND_TESTS T-UE-2): `Q.RotateVector(FVector::ForwardVector) ≈ T`, `RightVector ≈ R`, `UpVector ≈ U`. `FRotator` (Yaw = ψ, Pitch = θ) may be used for display only. Do not derive it by hand from φ: UE 5.9 displays positive roll for positive cant in F1 (+2.865983982599° verified in 003.9, O-08). The basis-vector construction avoids the issue.

### 9.3 Unreal splines

`USplineComponent` instances may be generated **from** sampled track frames for previews or editor handles. They are never read back as geometry. Spline tangent units (cm per unit input key) and parameterization differ from station. Any editor interaction that moves a spline must be translated into an edit of the mathematical element parameters, which then regenerate the spline.

### 9.4 Geographic frames (reference; specified by RailwayGeo GEO-D01, not implemented in Build 003)

For route Transverse Mercator coordinates (e, n) of the local projection centred at the geographic origin ([RailwayGeo COORDINATE_SYSTEMS §4](../RailwayGeo/COORDINATE_SYSTEMS.md)) and GeoDefinition heading H (clockwise from true north to route +X), positions map as:

```
x =  n·cos H + e·sin H
y = −n·sin H + e·cos H
z =  H_phys − H0   (physical height in the route vertical CRS minus the origin height)
```

Check: H = 0 gives x = n, y = e (east is right of north). H = π/2 gives x = e, y = −n. ENU, UTM or other projected coordinates are never used directly as (e, n); datum, geoid, convergence and scale handling belong to RailwayGeo and happen before this rotation. Doc-only clarification; no formula in RailwayTrack changes.

## 10. Summary of sign conventions

| Item | Positive means |
|---|---|
| κ, ψ increase | right-hand curve / clockwise from above |
| g, θ | rising in alignment direction |
| κ_v | sag (concave up) |
| h, φ | left rail raised, right rail lowered |
| Lateral offset (projection, platforms) | to the right (+R_h), consistent with Build 002 `LateralOffsetMeters` |
| Vertical offset (projection) | above the reference line |
