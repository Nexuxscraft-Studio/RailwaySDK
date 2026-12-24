# RailwayRendering — custom rail mesh deformation (Build 004.4)

Status: Build 004.4 architecture extension (proposed, pending owner approval). Formulas are **normative** for the Codex implementation of Build 004.4. They extend [MATHEMATICS.md](MATHEMATICS.md) and do not change any procedural formula. Measured values come from the isolated prototype [Reference/custom_mesh_reference.py](Reference/custom_mesh_reference.py) (CPython 3.11.0, Windows x64, standard library only, synthetic data). They are prototype measurements, not measurements of the future C++ code and not real railway data. Authoring rules, data assets and the editor conversion are in [CUSTOM_RAIL_MESH_AUTHORING.md](CUSTOM_RAIL_MESH_AUTHORING.md).

## 1. Notation

All MATHEMATICS §1 symbols keep their meaning. Additional symbols:

| Symbol | Meaning | Unit |
|---|---|---|
| (ξ, u, v) | rail-local mesh coordinates after editor conversion: ξ along the track (+ forward), u lateral (+ field side of the authored **right** rail), v up; origin at the running-surface reference point of the segment start | m |
| L_s | segment length of the source mesh (extent in ξ) | m |
| λ | longitudinal scale of the repetition (1 for exact repetition, MATHEMATICS-free stretch for fit mode, §3.3) | — |
| L_e = λ·L_s | effective segment length along d | m |
| d_A | segment grid anchor on the reference distance | m |
| d_k | boundary distance of segment k: `d_A + k·L_e` (§3.2) | m |
| σ | rail side: +1 right rail (as authored), −1 left rail (mirrored) | — |
| ω | frame angular velocity per station metre, RailwayTrack MATHEMATICS §8: `ω = ψ'·Z − θ'·Rh − φ'·T` | 1/m |
| J | Jacobian of the deformation map with respect to (ξ, u, v) | — |
| μ | normalized longitudinal stretch `(∂F/∂ξ · T)/λ` (§5.4) | — |

The brief's local vertex `p_local = (u, v, w)` (u along, v lateral, w vertical) is written `(ξ, u, v)` here, because u, v already denote the 2D rail profile coordinates and (w, z) the track-local cross-section coordinates. The mesh cross-section (u, v) is **the same coordinate system as a rail profile** (DATA_DEFINITIONS §3). Every profile rule (inclination, gauge anchor, mirroring, winding) therefore applies to a mesh cross-section without change.

## 2. Position in the shared pipeline

Both rail geometry sources share alignment, gauge derivation, partition, sampling, chunk origins, buffers, hashing and the Unreal backend ([ARCHITECTURE §3a](ARCHITECTURE.md#3a-rail-geometry-sources)). They differ only in how the rail surface of one chunk is produced:

| Step | Procedural profile | Custom static mesh |
|---|---|---|
| compile | `CompileRailProfile` → rings, strips, caps | `CompileRailMesh` → validated rail-local mesh, w0, H_seat, foot centre, bounding box |
| station list | `SampleRenderStations` (profile ring points) | `SampleRenderStations` with the 8 bounding-box corner points (§6.1) |
| surface | one ring per station, strips between rings | source segments instanced along d, cut by station planes, each vertex mapped exactly (§4) |
| normals | analytic cross-section normals (MATHEMATICS §5.2) | inverse-transpose Jacobian (§5), frame rotation optional |
| caps | ear-clipped profile at first/last chunk | ear-clipped boundary or cut loop at first/last chunk (§7.4) |

## 3. Distance mapping and segment repetition

### 3.1 Choice of the repetition parameter (RR-D24)

| Parameter | Behaviour on grades and in curves | Chunk independence | Decision |
|---|---|---|---|
| horizontal station s | segments shrink by `1/√(1+g²)` in 3D on grades (2.5 % → 0.03 %), drift against sleepers (45.9 mm after 290 m, MATHEMATICS §8.1) | yes | rejected |
| **3D reference distance d** | physical length along the uncanted reference line; identical for both rails, so segment boundaries stay square to the track and aligned with the sleeper grid (RR-D06) and texture u (RR-D09) | yes, `d_k` is a global grid | **chosen** |
| per-rail accumulated length | exact rail length, but left and right boundaries drift apart in curves; requires sequential accumulation across chunks, breaks chunk independence, differs between rails | no | rejected for Build 004.4; a later `PerRailLength` mode would need a precomputed per-rail length table on the alignment |

Consequence (documented approximation): a rail at lateral offset w is stretched longitudinally by `μ ≈ 1 − κ_⊥·w` relative to d (§5.4). The inner rail is compressed, the outer stretched. Measured on the synthetic R = 60 m arc (RR-M-CM-LEN-01): over 39 m of d the deformed right (inner) crown is 38.658642 m and the left (outer) crown 39.340456 m (μ = 0.99126 / 1.00873), equal to `1 ∓ κ·w0` with w0 = 0.5247 m. This is the same `|κ|·|w|` bound as the accepted UV stretch (MATHEMATICS §6). It is invisible for continuous rails. For discrete longitudinal features modelled into the mesh (bolts, clips, joint bars): a feature at ξ lies on the canted cross-section plane at `d = d_k + λ·ξ`, the same plane on which a sleeper at that d sits, so features **stay aligned with the sleeper grid** when L_s and the segment phase match the sleeper spacing and offset. What changes is the spacing measured *along each rail*: it is scaled by μ (compressed by up to `κ·w` on the inner rail, stretched on the outer; 0.87 % on R = 60 m). `StretchToFit` additionally stretches all features by `|λ − 1|` (≤ 5 % by default).

**Segment boundaries are not rail joints (normative).** The grid d_k and L_s are a tiling of the visual mesh, not rail lengths, joints or welds. No consumer (sleeper placement, audio, physics, vehicles) may derive joints or rhythm from them. Joints and welds come only from track data (RR-O11) and their visuals are added from that data (004.7 or later). The conversion reports `PossibleDiscreteFeatures` (info) when L_s > 2 m and the mesh has interior source slices with non-prismatic geometry, as a hint that such features may be modelled in.

### 3.2 Global segment grid (normative)

```
d_A = D_range_start + SegmentPhaseOffset          (ExactClip; Build 004: D_range_start = 0)
d_A = D_range_start                               (StretchToFit)
d_k = d_A + k·L_e,   k ∈ ℤ                        (StretchToFit: d_n = D_range_end exactly, §3.3)
d(k, ξ) = d_k            if ξ = 0                 (canonical start boundary)
        = d_{k+1}        if ξ = L_s               (canonical end boundary, NOT d_k + λ·L_s)
        = d_k + λ·ξ      otherwise
s(k, ξ) = DistanceToStation(d(k, ξ))              (EOutOfRangePolicy::Reject, status checked)
```

**Float32 storage of L_s (normative).** Compiled positions are float32 (CUSTOM_RAIL_MESH_AUTHORING §2.3). The converter writes start-loop vertices with ξ = 0.0f exactly and end-loop vertices with ξ = float32(L_s,authored); the compiled segment length is then `L_s := (double)float32(end ξ)` and this double is used for L_e, d_k and every boundary comparison. The converter also stores a per-vertex seam flag (start loop / end loop / interior), and the runtime selects the canonical boundary rule from that flag, not from a floating-point comparison. RR-M-CM-FLOAT-01 runs L_s = 0.6 m and 1.1 m (not float-representable) with float32-rounded positions: both rails watertight, all boundary vertices take the canonical `d_{k+1}`.

The two canonical boundary rules guarantee that the end ring of segment k and the start ring of segment k+1 are evaluated with the **same double** `d_{k+1}` and hence the same station and frame. `d_k + λ·L_s` and `d_A + (k+1)·L_e` are different floating-point expressions and must never be mixed. The grid depends only on the visual range and the alignment, never on the chunk partition (RR-M-CM-REP-04: identical 291 boundaries for three partitions).

Station mapping uses the RailwayTrack inverse `DistanceToStation`. The prototype's bracketed Newton inverse agrees with the reference bisection to 1.3e-10 m in station and 5.7e-14 m in the distance round trip (RR-M-CM-DIST-01). Vertices whose station is known exactly (seam, range clip and sampler planes, §6.3) use that station directly and never pass through the inverse.

### 3.3 Repetition strategies (RR-D25)

| Strategy | Definition | Gaps / overlaps | Material distortion | Build |
|---|---|---|---|---|
| **1. Exact repetition with geometric clipping (`ExactClip`, default)** | λ = 1; segments on the global grid; the range ends cut the first and last segment with planes (§6.3) | none (cut on original edges) | none; partial segment at the ends | **004.4, binding** |
| **2. Controlled stretching (`StretchToFit`)** | `n = max(1, floor((D_end − D_start)/L_s + 0.5))`, `λ = (D_end − D_start)/(n·L_s)`; error `SegmentStretchExceeded` if `|λ − 1| > MaxSegmentStretchRatio` (default 0.05) | none | uniform longitudinal stretch `|λ − 1|` of geometry and imported UVs | **004.4, binding** (cheap: only λ differs) |
| 3. Variable segment lengths / variants | sequence of segment meshes or lengths chosen per index (deterministic `SplitMix64(seed ⊕ k)` like sleeper variants) | requires each variant to satisfy the seam contract against all others | none | later (with per-range visuals, Build 008+); data format leaves room (`Lods[]` per variant) |
| 4. Prepared start and end segments | dedicated meshes for range start/end (e.g. a rail end with a chamfer) | requires matching boundary loops | none | later (004.7 or with rail breaks/turnouts); auto caps cover Build 004.4 |

Fit mode is evaluated per **visual range**, never per chunk, so the global grid survives chunking. Measured: SYNTH-R60 with d(L) = 290.045953 m gives n = 290, λ − 1 = +1.585e-4 (RR-M-CM-REP-02); exact clip gives 291 segments with a final 0.045953 m piece (RR-M-CM-REP-01). A 7 m segment on a 10 m range is rejected (RR-M-CM-REP-03).

## 4. Deformation map (normative)

### 4.1 Derivation

The conceptual starting point `P = C(s(u)) + v·R(s(u)) + w·U(s(u))` is correct only after four corrections, each applied exactly once (single-application rule, MATHEMATICS §2.3):

1. **Distance mapping.** The longitudinal coordinate is a distance along d, not a station: `s = s(k, ξ)` (§3.2).
2. **Inclination.** The cross-section rotates about the profile origin by β (MATHEMATICS §2.4 step 1): `u' = u·cosβ − v·sinβ`, `v' = u·sinβ + v·cosβ`.
3. **Gauge anchor.** The lateral offset w0 places the gauge face at depth d_G exactly at ±G/2 (§4.3, MATHEMATICS §2.4 steps 2–3).
4. **Mirror.** The left rail mirrors the lateral coordinate (σ = −1), which reverses orientation (§5.5).

With C, R, U from `EvaluateTrackFrame(s, ETrackSide::After)`:

```
w(u, v) = σ·(w0 + u·cosβ − v·sinβ)
z(u, v) =        u·sinβ + v·cosβ
F(k, ξ, u, v) = C(s(k, ξ)) + w(u, v)·R(s(k, ξ)) + z(u, v)·U(s(k, ξ))
```

Every vertex is mapped exactly; there is no interpolation of frames. F is **affine in (u, v) at fixed ξ** (positions on one cut plane lie on the canted cross-section plane through C) and nonlinear only through s(ξ). The arithmetic order (incline, add w0, multiply σ, then `C + w·R + z·U`) is identical to the procedural extruder, so a mesh vertex and a procedural ring entry with the same (s, u, v) are **bit-identical** (RR-M-CM-EQ-01: 8,372 vertices, maximum difference 0). In C++ this holds only when the profile coordinates are float32-representable, because compiled mesh positions are float32 while profiles are double; otherwise the difference is bounded by the float32 rounding of (u, v), below 1e-8 m for rail-sized coordinates.

### 4.2 Geometric effects covered by the frame

| Effect | Where it enters | Applied by |
|---|---|---|
| horizontal stationing, clothoids, arcs | C, T, R through s | RailwayTrack |
| 3D reference distance, grade | s(d) inverse; `ds/dd = 1/√(1+g²)` | RailwayTrack inverse, §5.2 |
| inner/outer rail length | `w·R'` term in ∂F/∂ξ, μ ≈ 1 − κ_⊥·w | automatic, §5.4 |
| cant, cant ramps (both signs) | R, U rotated by φ; φ' in ω | RailwayTrack |
| cant pivot (`Centerline`, `LowRail`) | C includes the pivot offset; C' (§5.2) | RailwayTrack; renderer adds nothing |
| vertical curves | U, T through θ; θ' in ω | RailwayTrack |
| rail inclination | (u', v') | compiler, once |
| gauge, rail width | w0 | compiler, once |

Rails are **track-attached** (MATHEMATICS §2.1). Level attachment is never used for rail meshes.

Verified against closed-form references that do not use the RailwayTrack frame code: straight + R = 60 m arc, 8.9e-15 m (RR-M-CM-SHAPE-01); 3 % grade with constant 40 mm cant along the 3D line, 8.9e-16 m (RR-M-CM-SHAPE-02). Positive and negative cant give the crown height difference `(2·w0/e)·h` with 1.9e-15 m residual, i.e. cant is applied once (RR-M-CM-CANT-01).

### 4.3 Gauge anchor of a mesh

The compiler slices the converted mesh with the plane `ξ = GaugeReferenceSliceFraction·L_s` (default 0.5), inclines the resulting segments by β and takes the **minimum** u' of all crossings with `v' = −d_G` (MATHEMATICS §2.4 step 2, applied to the slice polygon). Vertices lying exactly in the plane count as crossings. No crossing → error `NoGaugeFaceAtMeasurementDepth`. `w0 = G/2 − u'_g`. For a profile-derived prism the result equals the profile compiler exactly in the double prototype (RR-M-CM-GAUGE-01, difference 0; in C++ within the float32 rounding of the stored coordinates, ≤ 1e-8 m). Rendered gauge points coincide with RailwayTrack's `C ± (G/2)·R − d_G·U` (+ right rail, − left rail) to 4.0e-14 m for synthetic metre (G = 1.000 m) and standard (G = 1.435 m) gauge (RR-M-CM-GAUGE-02). An explicit `GaugeFaceLateralMeters` override exists for meshes whose gauge face is not representative at the reference slice (CUSTOM_RAIL_MESH_AUTHORING §3).

**Reference point and running surface.** The mesh origin follows the profile convention: the running-surface point on the crown at the head centre line (DATA_DEFINITIONS §3), which is what RailwayTrack's `R_rs`/`L_rs` represent. The gauge anchor makes the gauge exact regardless of the reference point, but the `RailWidthMismatch` check `|2·w0 − e|` and the height of the rendered head relative to `R_rs`/`L_rs` depend on it, so a wrong reference point shows up as a width warning/error and as wheels sinking into or floating above the rail (CUSTOM_RAIL_MESH_AUTHORING §3.2 defines Detect). RR-M-CM-REF-01: a synthetic export shifted by (0.031, 0.152) m is recovered exactly by Detect, 2·w0 − e = −0.684 mm. RR-M-CM-RS-01: along U through `R_rs`/`L_rs` the rendered head top lies +0.009 mm from the running surface, lateral offset `w0 − e/2` = −0.342 mm, mapped residual 2.6e-14 m (both rails, both pivots). Acceptance for C++ and real content: head-top height at `R_rs`/`L_rs` within ±1 mm (`RunningSurfaceMismatch` warning above), in addition to the existing width rule.

Derived installation values: `H_seat = −min_j v'_j + t_pad` over **all** mesh vertices (not only the slice), foot centre from the reference slice (MATHEMATICS §2.4). Both feed sleepers, fasteners and trackbed datum exactly as for profiles. The `RailWidthMismatch` check (MATHEMATICS §2.4) applies unchanged.

## 5. Jacobian, normals and tangents

### 5.1 Jacobian columns

```
J = [ a | b | c ] = [ ∂F/∂ξ | ∂F/∂u | ∂F/∂v ]

a = s_ξ · ( C'(s) + w·R'(s) + z·U'(s) ),     s_ξ = λ / d'(s),   d'(s) = √(1 + g(s)²)
R' = ω × R,   U' = ω × U                      (RailwayTrack MATHEMATICS §8, `EvaluateFrameRates`)
b = σ·cosβ·R + sinβ·U
c = −σ·sinβ·R + cosβ·U
```

b and c are orthonormal and span the canted cross-section plane; only a depends on curvature, twist and pivot.

### 5.2 Origin derivative C'

`P' = (cos ψ, sin ψ, g) = √(1+g²)·T`. With pivot offset `q = C − P = Δ·U0`:

```
Centerline:  C' = √(1+g²)·T                                         (Δ ≡ 0)
LowRail:     C' = √(1+g²)·T + Δ'·U0 + Δ·(ω0 × U0)
             Δ = (e/2)·|sin φ|,  Δ' = (e/2)·sgn(φ)·cos φ·φ',  ω0 = ψ'·Z − θ'·Rh
             sgn(φ) at φ = 0: sign of φ' on the evaluated side (After)
```

RailwayTrack has no public pivot accessor (RR-O08 remains optional). The renderer determines the pivot once per alignment from public data: the alignment is `LowRail` if `|C − P| > 1e-9 m + 1e-6·Δ_expected` at the station of maximum |φ| among the breakpoint frames (Δ_expected = (e/2)|sin φ| there), otherwise `Centerline`; if all breakpoint |φ| are below 1e-9 rad the choice is irrelevant (`Δ ≡ 0`). An alignment host that knows the pivot passes it explicitly and skips the inference. RR-M-CM-PIVOT-01 checks the analytic C' (including Δ' at φ = 0 ramp starts) and `ω × R` against one-sided forward differences at all 22 breakpoints of both pivot variants: 3.2e-8 maximum. e comes from `DeriveGaugeParams`. Under `LowRail`, Δ has a kink where φ changes sign. Vertices exactly at such a station use the After side like every other query; this is a sub-degree normal effect (`|Δ'| ≤ |h'|/2`).

### 5.3 Normals: inverse transpose (normative default)

For a local normal n = (n_ξ, n_u, n_v), the deformed normal is

```
det J = a · (b × c) = σ · (a · T)                        (b × c = σ·T)
N = Normalize( ( n_ξ·(b × c) + n_u·(c × a) + n_v·(a × b) ) / det J )        = Normalize(J⁻ᵀ n)
```

The cross-product form needs no explicit inverse and no matrix library. Division by `det J` (not by |det J|) keeps N **outward** also for the mirrored rail: covectors map as `J⁻ᵀ` regardless of orientation, so `N·ΔX` keeps the sign of `n·Δx` for every displacement. Using the cofactor matrix without the sign would flip mirrored normals inwards.

Why not a rotation of the original normal. A nonlinear deformation is not a rotation. The map stretches by μ along T and shears the cross-section along T where the frame twists (`a` has components along R and U from `w·R' + z·U'`). A face whose normal has a longitudinal component (chamfers, bolt heads, tapered features) tilts differently from a pure rotation. Measured on a synthetic tapered segment over clothoids and cant ramps with both pivots, frame-rotation normals deviate from the exact surface normals by up to **0.057°** with the `Centerline` pivot and **0.108°** with `LowRail` (RR-M-CM-NORM-02; the LowRail value includes the Δ' pivot term). The procedural 0.1° acceptance (MATHEMATICS §5.2) is therefore not met by frame rotation on non-prismatic meshes. The inverse-transpose normals agree with independent finite-difference normals of the deformed surface to 5.8e-8° over 13,920 normals (RR-M-CM-NORM-01).

`ERailMeshNormalMode::FrameRotation` remains selectable: `N = Normalize(n_ξ·T + σ·(n_u·cosβ − n_v·sinβ)·R + (n_u·sinβ + n_v·cosβ)·U)`. For a prismatic mesh it reproduces the procedural analytic normals to 2.8e-16 rad (RR-M-CM-EQ-02). The Jacobian normals of the same prism stay within the procedural first-order twist bound, 0.058° (RR-M-CM-EQ-03).

### 5.4 Stretch, near-singular and inverted deformation

```
μ = (a · T) / λ = (T·C' − w·(ω·U) + z·(ω·R)) / √(1+g²)
  ≈ 1 − κ_⊥·w + (twist and pivot terms)                       (Centerline, small grade)
```

μ is **affine in (w, z)** at a fixed station. Its minimum over the cross-section is therefore attained at a corner of the cross-section's bounding box, so checking the four inclined bounding-box corners per rail and per ring station is exact and cheap (`det J = σ·λ·μ`).

| Condition (per ring station, any corner, either rail) | Severity / code | Meaning |
|---|---|---|
| μ ≤ 0 | error `InvertedDeformation` | the deformed segment folds over itself |
| 0 < μ < `MinLongitudinalStretchRatio` (default 0.5) | error `DeformationNearSingular` | curvature radius below ≈ 2·r_max of the cross-section |
| μ > `MaxLongitudinalStretchRatio` (default 1.5) | warning `ExcessiveLongitudinalStretch` | same on the outer side |

Admissible curvature: with `r_max = max_corner |(w, z)|`, the deformation is admissible if `r_max·|ω_⊥| ≤ (1 − μ_min)·√(1+g²)`. This inequality is the `Centerline` approximation; the normative check evaluates μ itself, which includes the pivot terms of `T·C'` (§5.2). For the synthetic metre-gauge rail (r_max ≈ 0.58 m) it means R ≳ 1.2 m, far below any railway radius. Measured (RR-M-CM-JAC-01): R = 0.45 m → `InvertedDeformation` (μ = −0.283), R = 0.9 m → `DeformationNearSingular` (μ = 0.359), R = 60 m → admissible (μ = 0.990). `det J > 0` at all four bounding-box corners of every right-rail ring station of chunk 0 and `< 0` for the mirrored left rail (RR-M-CM-JAC-02, 792 evaluations). A failing chunk is an error for that chunk only; other chunks proceed (MESH_GENERATION §9).

### 5.5 Winding and degenerate triangles

The Unreal geometric normal is `Cross(P2 − P0, P1 − P0)` (UE-F7). For any C¹ map, `Cross(J·e1, J·e2) = det(J)·J⁻ᵀ(e1 × e2)`. Hence source winding is preserved for det J > 0 (right rail) and must be **reversed** for det J < 0 (mirrored left rail): emit `(i0, i2, i1)`. Caps follow MATHEMATICS §5.4. RR-M-CM-NORM-04 checks every triangle of all chunks, both rails and caps against its vertex normals: minimum dot product 0.937. The editor conversion rejects source triangles with area below `1e-12 m²` (`DegenerateTriangle`) and triangles whose geometric normal disagrees with their vertex normals (`WindingNormalMismatch`, typically a mirrored export). Slab slicing (§6) discards pieces with twice-area below 1e-18 m², which only occur when a cut plane passes within rounding of a vertex. Because μ ≥ μ_min, a non-degenerate source triangle cannot become degenerate after deformation.

### 5.6 Tangents, binormal sign, normal maps

```
T_x  = Normalize( J·t − ((J·t)·N)·N )                          (t: source tangent, direction of texture u)
B_l  = Cross(n, t)·b                                           (source bitangent, b = source binormal sign)
b'   = sign( Cross(N, T_x) · (J·B_l) ),  +1 if zero            (Unreal: B = Cross(N, T)·b, UE-F7)
```

The sign is computed, never copied: right rail b' = b, mirrored left rail b' = −b (RR-M-CM-NORM-05: source {−1} → right {−1}, left {+1}). Unit normals and tangent orthogonality hold to 2.2e-16 (RR-M-CM-NORM-03).

**Normal maps.** A tangent-space normal map baked on the undeformed segment stays attached to the surface because the tangent frame is pushed forward with J. The remaining error is the difference between this pushed-forward frame and a MikkTSpace frame recomputed on the deformed mesh. Its magnitude is bounded by the stretch `|μ − 1|` and the twist shear, both below about 1 % for radii of about 50 m and more, so normal-map lighting is unaffected in practice; tram radii of 15–25 m give 2–3.5 %, still a minor shading effect. Tangents are never recomputed with MikkTSpace at runtime: that would change with tessellation and break seam identity. Mirrored source meshes are converted to a proper orientation by the editor (CUSTOM_RAIL_MESH_AUTHORING §4); the left rail is a runtime mirror and uses the computed sign.

### 5.7 Analytic versus numerical Jacobian

| Aspect | Analytic (normative) | Central differences in ξ |
|---|---|---|
| cost per ring station | one `EvaluateFrameRates` (ω) plus a few vector operations | two extra frame evaluations and two station inversions |
| frame evaluation error | exact up to rounding | O(h²) truncation plus inverse noise (`ΔS/h`, 1e-12 m / h) |
| breakpoints | one-sided rates from the evaluated side, consistent with the frame | stencils straddle breakpoints unless made one-sided |
| seam identity | same inputs on both sides of a seam → bit-identical | depends on h and neighbouring evaluations |
| use | production | tests only (RR-M-CM-NORM-01 uses h = 1e-4 in ξ through the station inverse) |

## 6. Adaptive subdivision of imported meshes

### 6.1 Error bound for a cut mesh (theorem)

Between two consecutive cut planes, every output triangle has its vertices on the exact surface F and is linear in between. At a fixed station F is affine in (w, z), and the chord interpolation is affine as well, so the deviation vector `δ(w, z) = δ_C + w·δ_R + z·δ_U` of a point path from its chord is affine in (w, z). `|δ|` is convex, so its maximum over the cross-section is attained at a **corner of the cross-section's bounding box**. Consequently:

- The station list for a mesh rail is produced by the unchanged `SampleRenderStations` (MATHEMATICS §4.2) with the **8 points** formed by the inclined bounding-box corners of both rails. This guarantees the chord tolerance ε for every point of the mesh cross-section, regardless of the mesh's vertex count.
- **Scope.** This guarantee covers point paths of constant (w, z). Edges whose (w, z) change inside one slab — every quad diagonal of a face, and sloped or tapered faces — add a cross term of the second derivative, at most `(|Δw| + |Δz|)·|ω_⊥|·Δs/4`. It is not negligible at ε-level: with diagonals included, the dense error on SYNTH-R60 is 1.009 mm at ε = 1 mm.
- **Normative reserve.** Mesh rails call the sampler with `ε_s = 0.9·ε` (`MeshSamplerReserve`, default 0.9). The post-deformation estimate (§6.6) covers every diagonal edge and reports `ToleranceNotMet` if the reserve is insufficient.

Measured on SYNTH-R60 (clothoids, R = 60/120 m arcs, crest, cant ramps of both signs) with 1 m segments of synthetic rail A, sampling every output triangle at the centroid, three interior points and the three edge midpoints (where chord deviation peaks): dense error 0.917 mm at ε = 1 mm with the reserve, over all chunks and both rails (RR-M-CM-CHUNK-01). The procedural dense check (MATHEMATICS §4.3) samples only constant-(w, z) ring paths, so procedural quad diagonals have the same untested cross term; RR-S-SAMPLE-01 must include diagonals (pre-existing gap, recorded in the review register).

### 6.2 Detection of insufficient source subdivision

A source mesh needs runtime cuts wherever its own longitudinal slices are farther apart than the sampler's stations. Detection is implicit and exact: every sampler station inside a segment becomes a cut plane unless it lies within `SnapTolerance` (1e-7 m) of an existing source slice. The editor conversion reports the source slice spacing and, as information, the radius below which the source tessellation alone would exceed ε (`R_min ≈ Δξ_max²/(8ε)`). Example (RR-M-CM-SUBDIV-01): a synthetic 10 m box segment with only end slices on the R = 60 m arc has a 206.6 mm chord error without cuts and 0.870 mm with cuts (104 → 1,028 vertices for 50 m).

### 6.3 Slab decomposition (normative algorithm)

Per chunk, per rail, per segment k overlapping the chunk:

1. **Piece bounds.** `lo = max(d_k, D_c)`, `hi = min(d_{k+1}, D_{c+1})` with the chunk's cached `D_c = FChunkRange::D0`, `D_{c+1} = D1`. Skip if `hi − lo ≤ ξ_ε` (1e-9 m). A bound within ξ_ε of a segment end is that segment end (ξ = 0 or L_s); otherwise it is a **seam plane** at `ξ = (bound − d_k)/λ` carrying the exact station `S_c` or `S_{c+1}`.
2. **Interior planes.** Every station s_i of the chunk's station list (§6.1) with `lo < d(s_i) < hi` becomes a plane `ξ_i = (StationToDistance(s_i) − d_k)/λ` carrying the exact station s_i. The budget counts interior planes per **segment piece** (the part of a segment inside one chunk): at most `max(64, ceil(16 m⁻¹·L_s))` (`MaxCutPlanesPerSegment` 64, `MaxCutPlanesPerMeter` 16), so a 50 m segment may carry 800 planes. If the candidate count P exceeds the limit N, the kept planes are chosen uniformly by index (`i_j = floor(j·P/N)`, deterministic), never by truncating at the segment end; the dropped count is reported as `ToleranceNotMet` (warning). RR-M-CM-SUBDIV-02: 67 dropped planes reported with a limit of 2 (the prototype drops in station order; C++ uses the uniform rule).
3. **Snapping.** A plane (seam or interior) within `SnapTolerance` of an existing source slice value ξ_m is replaced by ξ_m and loses its station override (the source vertices there use the distance mapping). The rule depends only on the plane value and the source, so both chunks of a seam snap identically.
4. **Decomposition.** For every source triangle, take the sorted planes strictly inside its ξ range and clipped to the piece; for each slab between consecutive planes walk the three **original** edges in order: emit the start vertex if it lies in the slab, then the crossings of that edge with the slab's two planes in edge order. A crossing is keyed by (canonical edge, plane value) and computed from the edge's canonical endpoint order (lexicographic (ξ, u, v)) with `t = (ξ_p − ξ_a)/(ξ_b − ξ_a)`. A triangle lying in one plane ξ = const is kept on the half-open piece `[lo, hi)`.
5. **Triangulation.** The slab polygon is convex with at most five vertices. Rotate it to start at the vertex with the smallest local position (ties by key) and fan; orientation is preserved. Discard pieces with twice-area below 1e-18 m².
6. **Mapping.** Map every vertex once per (segment, key) with §4 and §5. Station: the plane's override if any; `DistanceToStation(d_k)` / `(d_{k+1})` for ξ = 0 / L_s; otherwise `DistanceToStation(d_k + λ·ξ)`.

Because crossings exist only on original edges, the vertices on a plane depend only on the source triangles and that plane: **seam vertices are identical in both chunks no matter which interior planes each chunk inserts**, and no T-junctions arise inside a chunk (all triangles crossing a plane are cut there). Neighbouring source triangles sharing an edge, also across hard edges with separate wedges, compute identical crossing positions from the same endpoint positions.

### 6.4 Attributes, material boundaries and hard edges

| Attribute | Rule on a crossing |
|---|---|
| position (ξ, u, v) | linear in t, ξ set to the plane value exactly |
| normal | linear in t, renormalized, then §5.3 |
| tangent | linear in t, then §5.6 (orthogonalized against N) |
| binormal sign | sign of the interpolated value (+1 at zero) |
| UV channels | linear in t (full precision), then §9 |
| vertex colour | linear in t, then quantized once to 8-bit at buffer write |
| material slot | inherited from the source triangle; pieces never merge triangles |

A crossing is created per **wedge** edge, so wedges that are split in the source (hard edges, UV seams, material boundaries) stay split after subdivision. RR-M-CM-SUBDIV-03: slots preserved, colour channel equal to the interpolated ξ with zero error, 2,148 split positions retained in a 50 m multi-material chunk (all intersection vertices scanned).

### 6.5 Determinism, growth bound and abort conditions

- Deterministic: fixed plane order, canonical edge order, canonical fan start, no hashing of pointers, no floating-point reassociation. RR-M-CM-DET-01 regenerates a chunk with fresh caches and obtains the identical float32 buffer hash.
- Vertex growth per segment: at most `Σ_planes (#source edges crossing that plane)`; for a prism with E longitudinal edges and P planes, `E·P` additional vertices, plus diagonal crossings of quads (`≤ 2·E·P` in total).
- Budgets (core constants in 004.4, not asset fields): `MaxSourceVerticesPerSegment` 65,536 (conversion error), `MaxSourceVertexDensity` 20,000 vertices per metre of L_s (conversion error; bounds output density on straights), cut-plane limit above (warning), `MaxSegmentsPerChunk` 20,000 (error) and the existing `MaxVerticesPerChunk` 500,000. `MinSegmentLength` 0.05 m, `MaxSegmentLength` 50 m.
- Prediction before sampling (no circularity): `P̄` per segment is predicted from the chunk's breakpoint frames as `L_e / Δ_pred` with `Δ_pred = min(Δ_max, sqrt(8·ε_s / max(|κ| + r_max·|ω_⊥|)))`, then `V_pred = N_seg·(V_src + 2·E·P̄)` feeds the deterministic split of MESH_GENERATION §8. Splitting stops at chunk length 25 m or split depth 4; a chunk still above budget is an error (`VertexBudgetExceeded`) for that chunk only.

### 6.6 Post-deformation error estimate

For every slab interval and every diagonal or sloped edge in it, the implementation records `e_est = ε_sampler,measured + (|Δw| + |Δz|)_max·|ω_⊥|_max·Δs/4` and reports `ToleranceNotMet` with station if `e_est > ε`. The sampler's measured quarter-point deviation is available from refinement; the cross term uses the slab's (w, z) extent and the larger |ω_⊥| of its end frames. Tests compare it with a dense measurement (RR-S-CM-SUBDIV-03).

### 6.7 Editor preparation versus runtime subdivision

| Option | Assessment |
|---|---|
| uniform editor pre-slicing of the source | independent of track curvature: either too coarse for tight curves or wasteful on straights; still needs runtime cuts at seams |
| per-curvature editor bake | depends on the alignment; impossible for runtime-procedural generation and invalidated by every track edit |
| **runtime slab slicing (chosen)** | curvature-adaptive, uses the existing sampler, exact seams, cost proportional to cut triangles only |

The editor conversion therefore validates, normalizes and canonicalizes the source but does not subdivide it (RR-D28). Authors may still model additional slices; they reduce runtime cuts on straights.

## 7. Chunk boundaries

### 7.1 Shared chunk system

The station chunks of CHUNKING_AND_STREAMING (200 m default, snapping, origins, hashes) are used unchanged. No separate chunk system exists for meshes. A segment that crosses a chunk boundary is cut by the seam plane in both chunks (§6.3 step 1). Each chunk keeps the pieces between its own bounds.

### 7.2 Seam guarantees

| Property | Mechanism | Prototype evidence |
|---|---|---|
| identical seam vertices | crossings only on original edges; same plane double `D_c` from `FChunkRange` | RR-M-CM-SEAM-01: 32/32 vertices per seam and rail, positions and normals bit-identical |
| exact seam station | seam vertices carry `S_c` directly | same |
| float32 | chunk-local origins (MATHEMATICS §7) | RR-M-CM-SEAM-02: 3.98e-6 m; RR-M-CM-LARGE-01: 4.01e-6 m at ~107 km |
| no gaps or overlaps along the track | canonical segment boundaries, half-open pieces, cuts on original edges | RR-M-CM-SEAM-03/04: both rails watertight over 3 chunks and 291 segment boundaries (every edge shared by exactly two triangles, caps on) |
| UV continuity | integer per-chunk segment offset (§9) | RR-M-CM-SEAM-05: fraction mismatch 3.4e-6 |
| partition independence | grid on d; vertices exact on F | RR-M-CM-REP-04: 4,656 segment-boundary vertex positions bit-identical across three partitions; RR-M-CM-PART-01: watertight, surface area within 3.4e-8 relative |

Different chunk partitions give the same surface within the tessellation tolerance but not bit-identical vertex sets, because each chunk's station list differs (same statement as ARCHITECTURE principle 7).

### 7.3 Segment boundary coinciding with a chunk boundary

If `|D_c − d_k| ≤ ξ_ε`, no seam plane is created: the segment boundary is the seam. Both chunks evaluate it with `DistanceToStation(d_k)`, which may differ from `S_c` by about 1e-12 m; the rail rings of both chunks are still bit-identical because both use the same rule. Procedural trackbed rings at `S_c` are separate objects and unaffected.

### 7.4 Caps

On the first and last chunk of a range, caps close the rail at the range ends. The cap loop is the source boundary loop (segment start/end lies on the range end) or the cut loop at the clip plane. It contains every point where the deformed tube has a vertex on that plane, including crossings of quad diagonals. The cap plane and its station are those of the tube piece it closes: snapped to a source slice under the same rule (§6.3 step 3), and the canonical boundary station when it coincides with a segment end. Vertices lying in the plane (segment ends and interior source slices) are loop points, edges shared by triangles on both sides of an interior slice are taken once. RR-M-CM-SNAP-01 places two chunk seams, an interior cut plane and the range-end cap on (or within 5e-8 m of) interior slices of an irregular mesh: watertight including caps, no `CapUnavailable`. Corners are ear-clipped (DATA_DEFINITIONS §3 algorithm); cap triangles whose boundary edges carry collinear loop points are fanned from their centroid, so no T-junction appears (RR-M-CM-SEAM-03 includes caps). Cap normals are the deformed ∓ξ normals (§5.3), tangents along u, planar UVs as procedural caps (MATHEMATICS §5.4). Multiple loops or an open loop → warning `CapUnavailable`, no cap.

## 8. Seamless repetition contract (validated)

A source segment is repeatable only if (CUSTOM_RAIL_MESH_AUTHORING §3.4):

1. All vertices lie in `0 ≤ ξ ≤ L_s` (tolerance `SeamTolerance`, default 1e-5 m) and the ξ extent equals L_s.
2. The start loop (ξ = 0) and end loop (ξ = L_s) contain the same multiset of (u, v) positions.
3. Matched wedges agree in normal (≤ 1°) and in UV v and the other UV channels (≤ 1e-4); vertex colours are exempt (a longitudinal colour ramp is allowed and produces a colour step at the seam, the author's choice). The UV u span `u_end − u_start` is the same integer n_U for every matched wedge (Imported UV mode).
4. The material slots of triangles touching each loop agree.
5. No triangle lies in a seam plane.

On success the converter **canonicalizes** the end loop to the start loop: identical (u, v), normal, tangent, sign and UV v (other channels copied), u shifted by exactly n_U; colours stay as authored. Combined with the canonical boundary distance (§3.2) this makes segment k's end ring and segment k+1's start ring bit-identical in position and normal. Codes: `SeamPositionMismatch`, `SeamNormalOrUvMismatch`, `SeamUvSpanNotInteger`, `SeamMaterialMismatch`, `VertexOutsideSegment`, `SegmentLengthMismatch`, `FaceInSeamPlane` (RR-M-CM-SRC-02 exercises ten invalid models including `FaceInSeamPlane` and `SegmentLengthMismatch`; the prototype checks UV0 v only, not further channels). Non-repeatable meshes are not accepted as rail meshes in Build 004.4.

## 9. Texture coordinates and vertex attributes

| Mode (`ERailMeshUvMode`) | UV0 u | UV0 v and other channels |
|---|---|---|
| `Imported` (default) | `u = u_src + (k − k_c)·n_U`, k_c = first segment index of the chunk | as authored |
| `TrackDistance` | `u = (d − k_t·L_u)/L_u`, `k_t = floor(D_c/L_u)` (MATHEMATICS §6) | as authored |

With integer n_U, u differs between neighbouring chunks by an integer at the seam, so the fractional parts match (RR-M-CM-SEAM-05). Magnitudes stay below `(chunk length/L_s + 1)·n_U`. Full-precision UVs are mandatory for all channels (UE-F9). Stretch-to-fit stretches imported u with the geometry. Curves stretch imported textures by μ like the geometry (§3.1). **Channel assignment (normative).** UV2 stays reserved for the editor highlight channel of both rail sources (API_SPECIFICATION §6). A mesh rail carries up to three imported channels: source UV0 → buffer UV0, source UV1 → buffer UV1 (the procedural UV1 region mask, RR-D14, is not generated for meshes; mesh materials come from mesh slots), source UV2 → buffer UV3. Further source channels are dropped with `ExtraChannelsDropped` (info). One RGBA8 vertex colour channel is carried; `FMeshDescription` colours are linear floats and are quantized to RGBA8 **as linear values** at conversion (no sRGB transform), and `ToMeshDescription` writes them back as linear. In a chunk buffer shared with the procedural trackbed, trackbed vertices get UV3 = (0, 0) and colour (255, 255, 255, 255); procedural rail and trackbed UV1 keep the region mask. RR-M-CM-UV-01 checks `TrackDistance` fraction continuity on both rails (3.4e-6).

## 10. Equivalence with the procedural extrusion

A mesh rail and a procedural rail are geometrically identical when all of the following hold:

1. The mesh is a straight prism of the profile: every cross-section equals the profile outline, normals have n_ξ = 0 and the wedge layout follows the profile's hard/soft and region splits.
2. Same β, t_pad, gauge parameters and side mirroring.
3. Same station set: the procedural station list contains every mesh vertex station (segment boundaries and cut planes) and vice versa.
4. Same frame side (After) and arithmetic order (§4.1).

Then positions are bit-identical (RR-M-CM-EQ-01) and `FrameRotation` normals equal the analytic procedural normals (2.8e-16 rad, EQ-02). With the default Jacobian normals the difference is the twist term already bounded in MATHEMATICS §5.2 (0.058°, EQ-03). Without condition 3 the two surfaces differ within ε, because each is a chordal approximation with its own stations. Texture u agrees only in `TrackDistance` mode.

## 11. Kinks

Mandatory kink stations (MATHEMATICS §4.2, grade breaks with `MaxGradeBreak > 0`) are interior planes with station overrides. A kink within ξ_ε of a segment boundary is not a separate plane; the boundary vertices then use the mitre map as well (the kink flag travels with the station). Vertices exactly on such a plane use the mitre map of MATHEMATICS §4.2 (bisector axes, offsets along the kink axis scaled by `1/cos(Δθ/2)`); their Jacobian uses the After side. This keeps mesh rails and procedural rails consistent at kinks. The synthetic fixtures contain no kinks; RR-S-CM-KINK-01 covers it.

## 12. Reference run summary

`python Docs/RailwayRendering/Reference/custom_mesh_reference.py` (CPython 3.11.0, Windows x64, after the review corrections): 50 checks, all PASS, exit 0. SYNTH-R60 with 1 m synthetic rail A segments in three chunks produces 57,650 vertices and 54,764 triangles for both rails at LOD0 with the 0.9·ε sampler reserve (for comparison, the procedural reference produces 18,346 vertices for rails plus trackbed on its three chunks, MATHEMATICS §11; mesh counts scale with the source mesh and the cut planes, not with a profile ring count). The determinism hash `c10e5633e3c73988` is specific to this interpreter and libm. Checks that pass partly by construction because the prototype implements the rule it tests: SEAM-01 and SEAM-04 (crossing keys and canonical boundaries; SEAM-04 adds no evidence beyond SEAM-03), NORM-05 (sign rule), REP-04 (boundary positions from the same d), DET-01 (one interpreter), EQ-01 (both paths use the same placement function, so it proves arithmetic-order identity, not independent correctness), GAUGE-01. Independent evidence: closed-form shapes (SHAPE), finite-difference normals (NORM-01), one-sided rate checks (PIVOT-01), dense tessellation error with edge midpoints (CHUNK-01, SUBDIV-01), RailwayTrack gauge and running-surface points (GAUGE-02, RS-01), topological watertightness (SEAM-03, SNAP-01, FLOAT-01, PART-01). The existing `rendering_reference.py` still passes all 35 checks unchanged.

## 13. Known limitations

- Per-rail longitudinal stretch `|κ|·|w|` (§3.1); no per-rail length mode in Build 004.4.
- Only repeatable, single-loop, watertight-tube segments get caps; other valid segments render without caps (warning).
- Normal maps use the pushed-forward tangent frame, not a recomputed MikkTSpace frame (§5.6).
- Mesh LODs and LOD crack control are prepared but not generated before Build 004.7.
- The pivot is inferred from public RailwayTrack data (§5.2) because RR-O08 is not implemented.
- All numbers are prototype measurements on synthetic data. C++ evidence is required through RR-S-CM and RR-UE-CM tests.
- **Visual only (normative).** The mesh cross-section, its deformation and its rendered length are visual. They are approximated (chord tolerance ε, LODs, author decimation), carry no collision (RR-D10) and are exposed to no RailwayPhysics or RailwayVehicle API. Provenance of a rail mesh describes the visual source, not contact accuracy. The Build 011 wheel–rail contact profile (RR-O14) is separate data, never derived from or validated against rail meshes or profiles. Rendered rail length is not the physical rail length; per-rail lengths for physics or audio come from RailwayTrack. RailwayPhysics and RailwayVehicle must not call `DeriveGaugeParams` or the pivot inference of RailwayRendering (RR-O08).
