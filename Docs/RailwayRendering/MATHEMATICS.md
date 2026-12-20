# RailwayRendering — mathematics

Status: Build 004.1 specification (proposed, pending owner approval). Formulas in this document are **normative** for Builds 004.2–004.10. Measured values come from the isolated prototype [Reference/rendering_reference.py](Reference/rendering_reference.py) (CPython 3.11.0, Windows x64, standard library only). They are prototype measurements on **synthetic** data, not measurements of the future C++ implementation and not real railway data.

Conventions are inherited unchanged from RailwayTrack ([COORDINATE_SYSTEM.md](../RailwayTrack/COORDINATE_SYSTEM.md), [MATHEMATICS.md](../RailwayTrack/MATHEMATICS.md)): route-local X forward, Y right, Z up, metres, radians, `double`; component cross product; `Cross(T, R) = U`. RailwayRendering never re-derives plan, profile, cant or frame geometry. It only combines values returned by `FTrackAlignment` queries.

Imported 3D rail meshes (Build 004.4 extension, proposed) reuse §2.3, §2.4, §3, §4, §6, §7 and §9 unchanged; their deformation map, Jacobian normals, segment repetition and slicing are specified in [CUSTOM_RAIL_MESH_DEFORMATION.md](CUSTOM_RAIL_MESH_DEFORMATION.md). No formula in this document changes.

## 1. Notation

| Symbol | Meaning | Source | Unit |
|---|---|---|---|
| s | horizontal station | RailwayTrack `FStation` | m |
| d(s) | 3D length of the uncanted reference line | `StationToDistance` / `DistanceToStation` | m |
| P(s) | reference point (alignment + profile, before pivot) | `FTrackFrame::ReferencePoint` | m |
| C(s) | track centre at running-surface level (includes pivot offset) | `FTrackFrame::Origin` | m |
| T, R, U | canted frame (forward, right, up) | `FTrackFrame::Basis` | — |
| φ, h | cant angle, cant height (+ raises left rail) | `FTrackFrame::Cant` | rad, m |
| Rh, U0 | uncanted right and up axes | derived, §2.2 | — |
| κ, κ_v | horizontal curvature, vertical curvature | `FTrackFrame::Curvature` | 1/m |
| G, d_G, e | gauge, gauge measurement depth, cant reference width | alignment gauge parameters, §2.4 | m |
| (u, v) | rail-profile-local coordinates: u lateral (+ field side of the authored **right** rail), v up | rail profile definition | m |
| (w, z) | track-local cross-section coordinates: w along R (+ right), z along U (+ up) from running-surface level at C | compiled | m |
| β | rail inclination (positive tilts the head towards the track centre) | track visual definition | rad |
| ε, θ_max | chord tolerance, frame-rotation tolerance of a tessellation | render settings per LOD | m, rad |

## 2. Cross-section placement

### 2.1 Two anchoring modes

Every cross-section vertex of every extruded or placed object is attached in exactly one of two ways:

```
Track-attached:  X = C(s) + w·R(s) + z·U(s)            (rotates with cant and pitch; rails, sleepers, fasteners, ballast shoulder)
Level-attached:  X = P(s) + w·Rh(s) + z·U0(s)          (pitches with the track but ignores cant; formation, ballast toes, cess)
```

Track-attached vertices use C (pivot-adjusted) so that the cross-section rotates about the alignment's cant pivot exactly as the running surfaces do. Level-attached vertices use P so that formation-level geometry does not rise with the high rail under `LowRail` or `Centerline` pivots. This is the choice [RENDERING_INTEGRATION.md](../RailwayTrack/RENDERING_INTEGRATION.md) names: ReferencePoint for the underlying profile, Origin for a pivot-following section.

### 2.2 Uncanted axes from the returned frame (no reconstruction)

RailwayTrack defines `R = cosφ·Rh − sinφ·U0`, `U = sinφ·Rh + cosφ·U0`. Inverting the rotation within the plane orthogonal to T:

```
Rh = cosφ·R + sinφ·U
U0 = −sinφ·R + cosφ·U
```

This uses only `Basis` and `Cant.Angle` from one `FTrackFrame`. RR-M-BED-03 checks it against the RailwayTrack frame definition to 1e-15. Implementation option: the public `MakeTrackBasis(Heading, Pitch, 0)` yields the uncanted basis bit-identically to the U0 RailwayTrack uses for the pivot offset; either form is acceptable.

### 2.3 Single-application rule (no double cant, no double shift)

| Effect | Applied exactly once, by | Never additionally applied by |
|---|---|---|
| Cant rotation φ | RailwayTrack basis R, U | profile compiler, extruder, instance transforms |
| Cant pivot offset (`LowRail`) | RailwayTrack C(s) | renderer (it never adds (e/2)·|sinφ|·U0) |
| Lateral rail position | gauge anchor w-offset of the compiled profile (§2.4) | extruder (it never adds e/2 or G/2 again) |
| Rail inclination β | profile compiler (2D rotation) | frame, instance rotation |
| Grade / pitch | RailwayTrack T, U | renderer |

RR-M-PLACE-02 verifies that the rendered rail-top height difference equals `(2·w0/e)·h` with 2e-15 m residual on the synthetic alignment, i.e. cant is applied once.

### 2.4 Gauge-anchored rail profile placement (normative)

1. **Inclination.** Rotate each authored right-rail profile vertex about the profile origin (running-surface reference point on the crown):
   `u' = u·cosβ − v·sinβ,  v' = u·sinβ + v·cosβ`. A point above the origin moves towards −u (the gauge side), so β > 0 tilts the head inwards.
2. **Gauge face.** Intersect the inclined outline with the line `v' = −d_G`. The gauge-face coordinate `u_g` is the **minimum** u' among all edge crossings (the gauge side of a right rail faces −u). No crossing → error `NoGaugeFaceAtMeasurementDepth`.
3. **Lateral offset of the profile origin.** `w0 = G/2 − u_g`.
4. **Track-local coordinates.** Right rail: `w = w0 + u'`, `z = v'`. Left rail: `w = −(w0 + u')`, `z = v'` (mirror; reverses winding, §5.4).
5. **World position.** Track-attached (§2.1): `X = C + w·R + z·U`.

Consequences, verified by RR-M-PLACE-01: the two gauge-face points at depth d_G are exactly G apart along R (3.3e-14 m residual), the rail origins sit at running-surface level (z = 0 at C), and the gauge points coincide with RailwayTrack's `EvaluateRail(…, ERailReference::GaugePoint)` definition `C ± (G/2)·R − d_G·U`.

**Consistency check.** The rendered rail-centre distance `2·w0` should equal the alignment's cant reference width e. Two configurable thresholds apply:

- `|2·w0 − e| > τ_e` (default 2 mm) → warning `RailWidthMismatch`.
- `|2·w0 − e| > τ_e,err` (default max(10 mm, 0.01·e)) → error-level `RailWidthMismatch`. Geometry is still emitted so the author can see the problem, but the render state is `Error` and the preview actor shows the message persistently. Typical cause: a profile authored for another gauge family.

A mismatch means the profile and the alignment's gauge data describe different rails. Rendered rails and RailwayTrack's running-surface points lie on the same rigidly canted plane through C, so the discrepancy is **lateral**: the rendered crown is offset by `w0 − e/2` from the physics contact line. In the prototype it shows up as a rail-top height difference of `(2·w0/e)·h` instead of h between the two rendered crowns (RR-M-PLACE-02/03). Synthetic rail A with the synthetic inclination β = atan(1/40) gives `2·w0 − e = −0.684 mm` against synthetic e = 1.050 m (β = 0 would give 2·w0 = e exactly).

**Deliberate deviation from RailwayTrack wording.** RailwayTrack COORDINATE_SYSTEM §7.4 calls the running-surface points `C ± (e/2)·R` both the wheel–rail contact reference and "the rail-head centre line for rendering". RailwayRendering instead places rails by the gauge face (RR-D07), so the rendered crown coincides with `C ± (e/2)·R` only when `2·w0 = e`. Normative rule: **physics and vehicle visuals use RailwayTrack's running-surface points `L_rs`, `R_rs`, never the rendered rail.** A follow-up RailwayTrack documentation change should amend the §7.4 sentence (not in Build 004.1 scope; recorded as RR-O12).

**Foot centre.** `u_fc` = midpoint of the minimum and maximum u among authored outline vertices whose v is within 1e-4 m of the outline's minimum v, then inclined with β like every other point. Fastener seats use it (§8.3).

**Seat depth.** `H_seat = −min_j v'_j + t_pad`, where `t_pad` is the seat pad / baseplate thickness from the track visual definition. Sleeper tops lie at `z = −H_seat` (track-attached, horizontal in the canted cross-section).

**Gauge parameters at runtime.** `FTrackAlignment` has no public gauge getter. RailwayRendering obtains G, e and d_G either from the host description (`FTrackAlignmentDesc::GaugeParams` / `FRailwayAlignmentData`) or, without any RailwayTrack API change, from three public queries at one station s* (normally 0):

```
G   = |EvaluateRail(s*, Right, GaugePoint) − EvaluateRail(s*, Left, GaugePoint)|
e   = |EvaluateRightRail(s*) − EvaluateLeftRail(s*)|
d_G = −((L_g + R_g)/2 − C(s*)) · U(s*)
```

These three relations are exact to rounding under both pivots and any cant, because all three values are offsets from one frame's Origin and Basis. Use `EvaluateTrackFrame(s*, After)` Origin and Basis, never ReferencePoint (wrong by |h|/2 under `LowRail`). Host data is the primary source; derivation is the fallback and the cross-check. When both exist, they must agree to `1e-9 m + 8·ulp(max(|C(s*)|, 1 m))` (else `GaugeSourceMismatch`, error). An absolute 1e-9 m would fail for valid alignments far from the origin: the RailwayTrack review measured 2.06e-9 m recovery error at 9.9e6 m. See [DECISIONS.md](DECISIONS.md) RR-D13.

## 3. Station, distance and what each consumer uses

| Consumer | Parameter | Reason |
|---|---|---|
| Mesh rings (rails, trackbed) | station s | all geometry queries and breakpoints are station-based |
| Rail/trackbed texture coordinate u | reference distance d(s) | continuous, global, chunk-independent (§6) |
| Sleeper grid | reference distance d | physical 3D spacing along the track (§8) |
| Chunk boundaries | station s, with d(S_c) cached | seams must be exact stations; distance range derived once |

## 4. Adaptive sampling (normative)

### 4.1 Error definition

For a station interval [s_a, s_b] and a cross-section point q (w, z, mode), the tessellation error is the maximum distance between the true point path `X_q(s)` and the straight segment between its end positions. For the whole interval: the maximum over all cross-section points of all objects extruded in the chunk (both rails at the current LOD, trackbed). The frame-rotation error is `max(∠(T_a, T_b), ∠(R_a, R_b))`.

**Why the RailwayTrack sampler is not sufficient.** `SampleStations` bounds the chord error of the **centreline** (`Δs ≤ √(8ε/K)`) plus a cant-ramp step limit (`ε·√(1 − (h/e)²)/|h'|`). A point at lateral offset w on the outer side of a curve has a station-step sagitta `Δs²·κ·(1 + |κ|·|w|)/8`. RR-M-SAMPLE-02 measures 1.029 mm offset error for a 1 mm **centreline-only** sampling of the synthetic alignment with the prototype sampler (which omits RailwayTrack's cant limit, so it illustrates the offset effect rather than reproducing `SampleStations` exactly). RailwayRendering therefore keeps `SampleStations`-equivalent breakpoint handling but adds an offset-aware pre-split and a measured refinement.

### 4.2 Algorithm

Inputs: chunk range [S_a, S_b], cross-section point set Q, r_max = max_q(|w_q| + |z_q|), settings (ε, θ_max, Δ_max, Δ_min, depth_max).

1. **Mandatory stations.** S_a, S_b and every horizontal element, profile element and cant interval boundary strictly inside (S_a, S_b). Normative source: the **breakpoint-only call** `SampleStations(S_a, S_b, 1e300, 1e300, Out)`. With finite tolerances and spacing at least the range length, the RailwayTrack implementation yields exactly one interval per piece, so `Out` is precisely the merged, bit-exact boundary set from RailwayTrack's stored tables. Deriving boundaries from host PVI/cant lists is **not allowed**: profile breakpoints are vertical-curve tangent points (PVI ± L_v/2), the last point is replaced by L, and horizontal starts are compensated prefix sums. A RailwayTrack regression test pinning this breakpoint-only behaviour is proposed (RR-O13). This supersedes RENDERING_INTEGRATION's remark that breakpoint lists are unavailable: they are available through this call, not through a dedicated accessor.
2. **Offset-aware pre-split.** For each span between consecutive mandatory stations, with one-sided frames at both span ends (After at the start, Before at the end):
   `K = hypot(max|κ|, max|κ_v|)`, `Δs = min(Δ_max, √(8ε / (K·(1 + K·r_max))))` if K > 0, else Δ_max. Split the span uniformly into `n = ceil(length/Δs)` intervals (`s_i = s_a + length·(i/n)`, same expression as `SampleStations`).
3. **Measured refinement.** For each interval, evaluate frames at t ∈ {1/4, 1/2, 3/4}. If the maximum deviation of any q from linear interpolation exceeds ε, or the frame rotation across the interval exceeds θ_max, bisect at the exact midpoint and recurse, provided the half length ≥ Δ_min and depth < depth_max. Otherwise accept. An interval that cannot meet the tolerance at Δ_min or depth_max is accepted and counted in `ToleranceNotMet` (warning).
4. **Output.** Strictly increasing stations, including all mandatory stations. Deterministic: only exact midpoints and fixed-order recursion; the same inputs produce bit-identical stations.

Quarter points are tested in addition to the midpoint so that S-shaped deviations (inflections, reverse cant ramps) that cancel at the midpoint are detected. The pre-split takes κ_v only from span-end frames and ignores cant twist; crests with an interior extreme and cant ramps are caught by the measured refinement, not by the pre-split.

**Kinks at breakpoints (grade breaks).** RailwayTrack allows grade breaks without a vertical curve when `MaxGradeBreak > 0` (default 0); heading kinks up to `K_HeadingKink` are also tolerated. At every mandatory station compare the Before and After frames. If `max(∠(T⁻, T⁺), ∠(U⁻, U⁺)) > 1e-6 rad`, emit a **mitre ring**: position from the After frame's C (positions are continuous), cross-section axes R_m, U_m from the normalized bisectors of the two one-sided axes, and track-attached offsets scaled by `1/cos(Δθ/2)` along the axis lying in the kink plane, so both adjacent surfaces meet without a gap. The rule is deterministic and identical in both chunks at a seam. Intervals ending at a kink use the one-sided frame of their own side for the error test, so refinement converges and no `ToleranceNotMet` is reported for the kink itself.

### 4.3 Measured behaviour (prototype, synthetic fixture SYNTH-R60, 290 m, R = 60 m and 120 m arcs, 2.5 %/−1.5 % grades, 55 mm cant, rails + 4.6 m wide trackbed)

| ε | Stations | Dense max error (16 sub-samples per interval) | Breakpoints exact | ToleranceNotMet |
|---|---:|---:|---|---:|
| 1 mm | 274 | 0.967 mm | yes | 0 |
| 5 mm | 196 | 4.43 mm | yes | 0 |
| 20 mm | 170 | 7.78 mm (Δ_max = 8 m dominates) | yes | 0 |

A 1 km level straight with ε = 1 mm uses exactly `1000/8 + 1 = 126` stations (RR-M-SAMPLE-03).

### 4.4 Tolerances per LOD (proposed defaults, configurable)

| LOD | ε | θ_max | Δ_max | Rail profile |
|---|---:|---:|---:|---|
| 0 | 1 mm | 1° | 8 m | full outline |
| 1 | 4 mm | 3° | 16 m | reduced outline (profile LOD1) |
| 2 | 16 mm | 6° | 32 m | box or 4–6 vertex outline |

Screen-space justification: a world error ε at distance z projects to `ε·f/z` pixels with `f = (H_px/2)/tan(FOV_v/2)`. At 1080 rows and 90° vertical FOV, f = 540: 4 mm stays below 0.5 px beyond 4.3 m and 16 mm beyond 17.3 m. LOD switch distances follow from `z_k = ε_k·f / 0.5 px` and are recomputed for the host's resolution and FOV. LOD0's 1 mm is conservative for cab views where rails are 1–3 m from the camera.

## 5. Extruded surfaces

### 5.1 Surface parameterization

For a profile point path `t ↦ (w(t), z(t))`, the extruded surface is `X(s, t) = C(s) + w(t)·R(s) + z(t)·U(s)`.

### 5.2 Analytic vertex normals and their accuracy

For a profile edge direction `(w', z')`, the cross-section normal is `n = (z'·R − w'·U)/|(w', z')|` for the authored right rail (outward for a counter-clockwise outline, §5.4). Soft vertices use the normalized sum of the two adjacent edge normals; hard vertices use each edge's normal on a separate vertex.

The analytic normal is exactly orthogonal to ∂X/∂t. It deviates from the true surface normal because `∂X/∂s` contains `w·R' + z·U'`, whose components across the section stem from the frame twist `ω·T = κ·sinθ − φ'` (RailwayTrack MATHEMATICS §8, ω = ψ'·Z − θ'·Rh − φ'·T). To first order:

```
α ≈ atan( |ω·T| · r / (1 − |κ|·|w|) ),     r = |(w, z)|
```

Under `LowRail`, `∂X/∂s` gains `Δ'·U0 + Δ·dU0/ds` with `Δ = (e/2)|sinφ|` (RailwayTrack COORDINATE_SYSTEM §7.3), adding up to about `|Δ'| ≈ |h'|/2` rad to the deviation (1.25e-3 rad for a 1:400 ramp, synthetic example). The bound then reads `α ≈ atan((|ω·T|·r + |Δ'|)/(1 − |κ|·|w|))`, still well below shading visibility. RR-M-MESH-05 measures 0.0558° maximum on the synthetic alignment with the `Centerline` pivot (cant ramp + grade on an R = 60 m transition) and the measured/predicted ratio is 1.000; RR-S-MESH-03 adds a `LowRail` case. Analytic normals are therefore normative: they are cheaper than geometric normals, identical on both sides of a seam (§9) and accurate well below shading visibility. Geometric normals are not used.

### 5.3 Tangent basis (Unreal convention)

Unreal reconstructs the bitangent as `B = Cross(N, T_x)·BinormalSign` (verified in UE 5.9 `Engine/Source/Runtime/StaticMeshDescription/Private/StaticMeshOperations.cpp`). Normative:

```
T_x          = Normalize(T − (T·N)·N)                         (direction of increasing texture u = along track)
BinormalSign = sign( Cross(N, T_x) · ∂X/∂v_tex ),  +1 if zero   (∂X/∂v_tex = direction of increasing perimeter coordinate)
```

For a counter-clockwise right-rail outline, `BinormalSign = −1`. The mirrored left rail gives `+1` (RR-M-MESH-04). The sign is computed, never hard-coded, including for caps (cap texture u follows the mirrored w direction, v follows U).

**Trackbed and mixed-anchor normals.** For open sections the edge normal is computed in 3D: `n_edge = Normalize(Cross(T, X_{j+1} − X_j))` from the placed edge endpoints (left → right authoring makes it face up), and soft vertices use the normalized sum of adjacent edge normals. This is exact for edges joining a track-attached and a level-attached vertex, where a 2D normal applied in either basis would be wrong by up to φ.

### 5.4 Triangle winding (Unreal front face)

Unreal's geometric triangle normal is `N_tri = Normalize(Cross(P2 − P0, P1 − P0))` (component cross product, same source file; comment: left-handed system with counter-clockwise winding). A triangle is front-facing towards N_tri. For a ring quad with `a = (ring i, entry j)`, `b = (ring i, entry j+1)`, `c = (ring i+1, entry j+1)`, `d = (ring i+1, entry j)`:

| Surface | Triangles | Derivation |
|---|---|---|
| Authored right rail (CCW outline, unmirrored) | (a, c, b), (a, d, c) | `Cross(b−a, c−a) = Δs·Cross(e, T) = Δs·(e_v·R − e_u·U)` = outward |
| Mirrored left rail | (a, b, c), (a, c, d) | mirroring reverses orientation |
| Open trackbed polyline authored left → right | (a, b, c), (a, c, d) | opposite traversal to a CCW top edge; faces up |
| End cap at alignment start (faces −T), unmirrored | CCW profile triangles (p, q, r) | `Cross(b, a) = −(a_u·b_v − a_v·b_u)·T` |
| End cap at alignment end (faces +T), unmirrored | (p, r, q) | reversed |
| Caps on the mirrored rail | opposite of the above | mirroring |

RR-M-MESH-02 checks every triangle of three chunks (20,332 triangles) against its intended outward normal: minimum dot product 0.972.

### 5.5 Hard edges, material regions and UV seams

A profile vertex is split into an incoming and an outgoing ring entry when it is flagged hard, when the material region changes at it, or when it is vertex 0 of a closed outline (UV seam, perimeter 0 and perimeter P_total). Otherwise it is a single soft entry.

## 6. Texture coordinates

```
u = (d(s) − k_c·L_u) / L_u,    k_c = floor(d(S_c) / L_u)       (S_c = chunk start station)
v = p(t) / L_v                                                  (p = perimeter length from outline vertex 0, metres)
```

L_u and L_v are real-world tile lengths in metres from the visual definition. Because k_c is an integer per chunk, u at a seam differs between neighbouring chunks by an integer and the fractional parts match: RR-M-SEAM-03 measures 1.7e-6 after float32 conversion. Keeping |u| ≤ chunk length / L_u + 1 bounds float32 texture resolution (u ≈ 100 → absolute step 7.6e-6).

**Full-precision UVs are mandatory.** Unreal stores static-mesh UVs as half floats unless `FBuildMeshDescriptionsLODParams::bUseFullPrecisionUVs` is set (default false, `StaticMesh.h`; applied per LOD through `PerLODOverrides` in the fast path). Half precision at u ≈ 100–200 has a step of 0.06–0.125 and would cause visible texture swimming and seam jumps. The adapter sets `bUseFullPrecisionUVs = true` for every LOD (RR-UE-MESHDESC-02 reads the built UVs back at a seam).

**Known approximation (UV stretch).** All rail strips use the reference distance d, not each rail's own length. Rail lengths in curves differ by about `|κ|·|w|` relative (synthetic: left 290.461 m, right 289.630 m, d = 290.046 m; RR-M-RAILLEN-01). This stretches textures by under 1 % for R ≥ 60 m and keeps u chunk-independent. A per-rail accumulated length would require sequential accumulation across chunks and is rejected (RR-D09).

## 7. Chunk-local coordinates

Each chunk stores an origin `O_c = round(C(S_c)/g)·g` (g = origin grid, default 1 m) in double route-local metres. Vertex positions are written as `float32((X − O_c)·k)` with the subtraction and the scale k done in double and a single rounding to float. The core takes k as a plain number (`PositionScale`, 1 for metres); the Unreal adapter requests k = 100 so the buffer is already in centimetres without a second rounding. The adapter places the chunk component at `100·O_c` relative to the route actor (`ToUnrealPosition` semantics).

Error bound: chunk extents are limited to ≤ 512 m (TargetLength ≤ 400 m plus curvature margin). `ulp_float(512) = 6.1e-5 m`, so each coordinate is within 3.05e-5 m; for the 200 m default (extent ≤ 256 m) within 1.5e-5 m. Measured: 4.2e-6 m at ~107 km from the route origin (RR-M-LARGE-01), versus 4.8e-4 m for naive absolute float32 positions.

## 8. Sleeper and fastener placement

### 8.1 Distance grid and ownership

```
d_k = d_anchor + k·Δ_sleeper,   k ∈ ℤ, d_k ∈ [D_range_start, D_range_end]
Chunk c owns k  ⇔  D_c ≤ d_k < D_{c+1}      (last chunk: D_c ≤ d_k ≤ D_end)
D_c = StationToDistance(S_c)                (one call per boundary; both neighbours use the same double)
s_k = DistanceToStation(d_k)
```

The membership test evaluates the same expression `d_anchor + k·Δ` on both sides of a seam and compares against the same double D_c, so every k belongs to exactly one chunk. **Normative enumeration:** start from `k = ceil((D_c − d_anchor)/Δ)`, then decrement while `d_anchor + (k−1)·Δ ≥ D_c` and increment while `d_anchor + k·Δ < D_c`; emit while the ownership predicate holds. Never decide membership from the ceil result alone. `s_k` may lie about 1e-12 m outside [S_c, S_{c+1}] because of the inverse tolerance; do not assert station containment. RR-M-SLEEPER-01 checks 447 sleepers over 200 random partitions plus a partition with boundaries at `DistanceToStation(k·Δ)` (exact equality d_k = D_c is not guaranteed after the round trip, so this probes near-boundary cases rather than exact ties): identical sets, no duplicates, no gaps.

**Track query status.** All queries use `EOutOfRangePolicy::Reject`. Every `OutStatus` entry of `EvaluateTrackFrames` is checked (the call itself returns Ok whenever span sizes match). Any status other than Ok, including `Clamped` and `NotConverged` from `DistanceToStation`, becomes a `TrackStatus` error for the affected chunk.

**Why distance, not station.** On the synthetic alignment a horizontal-station grid differs from the 3D grid by up to 45.9 mm after 290 m at 1.5–2.5 % grade; spacing along the track would shrink by √(1+g²). The 3D reference-line grid keeps physical spacing. The remaining chord spacing deviation of sleeper-top centres (curvature, cant, pivot, seat depth) is within 0.2 mm of nominal (RR-M-SLEEPER-02: 0.649965–0.650057 m for 0.65 m).

### 8.2 Sleeper transform

```
X_k = C(s_k) − H_seat·U(s_k)                          (sleeper-top centre, track-attached)
B_k = (T, R, U)(s_k)                                  (sleeper rotates with cant)
Asset: world = Track(X_k, B_k) · AssetToTrack · Translate(−AnchorOffset)
```

AnchorOffset is the asset-local point (metres in the definition, converted to centimetres by the adapter) that represents the sleeper-top centre. Variant selection uses the per-alignment seed stored with the visual range (DATA_DEFINITIONS §8). AssetToTrack is a fixed rotation for assets not authored X-forward, Y-right, Z-up. Asset dimensions are never scaled to fit (top-level ARCHITECTURE rule).

### 8.3 Fastener seats

Per rail, the seat reference point is the inclined foot centre projected onto the sleeper top: `w_seat = ±(w0 + u'_fc)`, `z = −H_seat`, where `u'_fc` is the inclined u of the authored foot centre. Fastener instances are offset from the seat by authored `(lateral, vertical)` offsets: lateral along R (field side positive for the right rail, negated for the left rail), vertical along U. With `bMirrorForLeftRail` the left-rail instance basis is additionally rotated by π about U, so asymmetric fasteners face the field side on both rails. Instances share the sleeper's station and frame.

## 9. Seams and LOD transitions

- **Canonical side.** Every ring and instance is evaluated with `ETrackSide::After` (RailwayTrack resolves s = L to the last element). Both chunks therefore evaluate a seam station with the same call and receive bit-identical doubles (RR-M-SEAM-01: position and normal differences exactly 0). One-sided limits are used only for curvature bounds in §4.2.
- **Seam mismatch after float conversion** is bounded by the §7 error of both chunks: measured 3.9e-6 m near the origin and 3.8e-6 m at 107 km.
- **LOD seams.** Neighbouring chunks at different LODs share seam stations but not outlines. The crack width is bounded by the profile LOD's Hausdorff deviation δ_k from LOD0. Requirement: `δ_k ≤ ε_k` (validated at profile compile), so cracks remain below the LOD's own screen-space error.
- **Chunk boundary snapping.** A nominal chunk boundary within `snap` (default 0.05 m) of a breakpoint moves onto that breakpoint to avoid sliver intervals. Tie rule: nearest breakpoint, then the lower station (RR-M-CHUNK-01/02).

## 10. Trackbed cross-sections

The top surface is an open polyline authored left → right in (w, z) with a per-vertex anchoring mode (§2.1). Vertical datum is either `RunningSurface` (z as authored) or `SleeperBottom` (`z_rs = z − H_seat − H_sleeper`, converted once at compile time). Under cant, track-attached shoulders follow the sleepers (RR-M-BED-02: height difference 3.0 m·sinφ exactly) and level-attached toes stay level (RR-M-BED-01). Validation: at the maximum |cant| of the range, the lowest track-attached sleeper-bottom corner must stay above the level-attached formation polyline (warning `TrackbedClearance`), because the level datum depends on the pivot. Transitions between two trackbed sections (later builds) require identical vertex counts and anchoring modes and blend linearly in station over an authored transition length; otherwise the change is a hard break with a short skirt.

## 11. Reference run summary

`python Docs/RailwayRendering/Reference/rendering_reference.py` (CPython 3.11.0, Windows x64): 35 checks, all pass, exit 0 (after the review corrections). Three 100 m-class chunks of the synthetic alignment at LOD0 produce 18,346 vertices and 20,332 triangles; one 100 m chunk has 7,458 vertices at LOD0 and 3,658 at LOD1. These counts depend on the synthetic profile (16 outline vertices) and trackbed (6 vertices) and are not targets.
