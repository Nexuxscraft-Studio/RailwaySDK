# RailwayRendering — validation and tests

Historical 004.1 test plan. See [Build 004.2 results and commands](BUILD004_02_VALIDATION.md) for completed tests and remaining gaps. The Build 004.4 architecture extension adds custom rail mesh tests: executed RR-M-CM (§3a) and planned RR-S-CM, RR-UE-CM, RR-GPU-CM and RR-PERF-CM (§4a–§7a).

## 1. Test classes

| Prefix | Class | Runner | Gate |
|---|---|---|---|
| RR-M | mathematical reference | `python Docs/RailwayRendering/Reference/rendering_reference.py` | exit 0 |
| RR-M-CM | custom rail mesh reference (004.4) | `python Docs/RailwayRendering/Reference/custom_mesh_reference.py` | exit 0 |
| RR-S | standalone C++ (no UE headers) | `Scripts/Test-RenderCore.ps1` (004.2), MSVC C++20 /O2 /W4 /WX /fp:precise, plus RenderGeometry token scan | zero failures |
| RR-UE | Unreal automation | `Scripts/Test-RailwayCore.ps1 -Editor … -IncludeTrack -IncludeRendering` (extend in 004.2), filter `Railway.Rendering` | all pass, English, NullRHI |
| RR-GPU | GPU integration capture | editor `-RenderOffscreen -RailwayRenderCapture`, image inspected | documented visual check |
| RR-VIS | visual checklist | human or agent inspection of captures/PIE | checklist signed in BUILDLOG |
| RR-PERF | performance benchmark | `Scripts/Benchmark-RenderCore.ps1`, UE Insights traces | reported, never gating correctness |

C++ tests must reuse the same synthetic fixtures as RR-M (alignment parameters, `SYNTH_RailA`, `SYNTH_BedA`, sleeper spacing) so values can be compared directly.

## 2. Tolerances and their basis

| Quantity | Tolerance | Basis |
|---|---|---|
| Double-precision positions vs. Python reference (same formulas) | 1e-9 m | RailwayTrack frames agree with references at 1e-12 m; profile ops add a few roundings |
| Rendered gauge at d_G (double) | 1e-9 m + 8·ulp(max(|C|, 1 m)) | measured 4.0e-14 m (RR-M-PLACE-01); ulp term needed far from origin (MATHEMATICS §2.4) |
| Cant single-application residual | 1e-12 m | measured 2e-15 m (RR-M-PLACE-02) |
| Float32 chunk-local positions | ≤ 0.5 ulp of the local coordinate magnitude after a single rounding (≤ 1.5e-5 m for chunks ≤ 256 m, ≤ 3.05e-5 m for ≤ 512 m) | MATHEMATICS §7 |
| Seam positions in double | exactly equal | canonical side rule |
| Seam positions after float conversion | ≤ 5e-5 m | two quantizations; measured 3.9e-6 m |
| Seam UV fractional part | ≤ 1e-5 | measured 1.7e-6 |
| Normals unit length / tangent ⟂ normal (float32) | 1e-6 | float precision |
| Analytic vs. surface normal | ≤ 1.01 × first-order twist prediction and ≤ 0.1° | measured ratio 1.000, 0.0558° |
| Tessellation error (dense check, 16 sub-samples) | ≤ ε of the LOD | measured 0.967 mm at ε = 1 mm |
| Sleeper ownership | exact integer sets | — |
| Sleeper chord spacing | ≤ 0.2 mm from nominal on fixtures | measured ≤ 0.058 mm |

## 3. Mathematical tests (RR-M, executed)

| ID | Purpose | Reference value (prototype) | Result |
|---|---|---|---|
| RR-M-PROFILE-01 | synthetic rail A valid | no errors | PASS |
| RR-M-PROFILE-02 | 2·w0 vs e | w0 = 0.524657811 m, 2·w0 − e = −0.6844 mm | PASS |
| RR-M-PROFILE-03 | rejects TooFewVertices, NotCounterClockwise, SelfIntersection, DegenerateEdge, NonFinite | codes | PASS (5) |
| RR-M-PROFILE-04 | rejects missing gauge face (d_G = 0.5 m) | code | PASS |
| RR-M-PLACE-01 | rendered gauge faces vs RailwayTrack gauge points `C ∓ (G/2)R − d_G·U` (independent comparison), 401 stations | 4.023e-14 m | PASS |
| RR-M-PLACE-02 | rail-top height difference = (2w0/e)·h | 1.960e-15 m | PASS |
| RR-M-PLACE-03 | LowRail low rail on profile line within (w0 − e/2)·sinφ | 1.792e-5 m | PASS |
| RR-M-SAMPLE-01 | adaptive sampling at ε = 1/5/20 mm | 274/196/170 stations; 0.967/4.43/7.78 mm | PASS (3) |
| RR-M-SAMPLE-02 | centreline-only bound under-samples offsets | 1.029 mm at ε = 1 mm | PASS |
| RR-M-SAMPLE-03 | 1 km straight uses Δ_max only | 126 stations | PASS |
| RR-M-MESH-01 | indices in range, no degenerate triangles | 0 / 0 | PASS |
| RR-M-MESH-02 | winding vs intended normal, 20,332 triangles incl. caps | min dot 0.9718 | PASS |
| RR-M-MESH-03 | unit normals, tangent orthogonality | 2.2e-16 / 1.4e-16 | PASS |
| RR-M-MESH-04 | binormal sign −1 right / +1 mirrored left | sets | PASS |
| RR-M-MESH-05 | analytic normal accuracy | 0.0558°, ratio 1.000 | PASS |
| RR-M-SEAM-01 | seam rings of both rails and trackbed bit-identical | 0 / 0 | PASS |
| RR-M-SEAM-02 | float32 seam mismatch | 3.922e-6 m | PASS |
| RR-M-SEAM-03 | UV fraction continuity | 1.68e-6 | PASS |
| RR-M-CHUNK-01 | snapping to nearest breakpoint within 0.05 m, strictly increasing, ends at L | 0, 70, 140.04, 210.06, 280.08, 290 | PASS |
| RR-M-CHUNK-02 | no breakpoint within snap → nominal boundary kept | — | PASS |
| RR-M-LARGE-01 | ~107 km from origin | local 4.20e-6 m, seam 3.79e-6 m (naive 4.82e-4 m) | PASS |
| RR-M-SLEEPER-01 | 200 random + adversarial partitions | 447 sleepers, identical sets | PASS |
| RR-M-SLEEPER-02 | chord spacing | 0.649965–0.650057 m | PASS |
| RR-M-BED-01/02/03 | level toes, track shoulders, Rh/U0 recovery | ≤ 1e-12 m, ≤ 1e-15 | PASS (3) |
| RR-M-DET-01 | regeneration hash | `724ec8ed6d6ff2e3` (CPython 3.11.0 Windows x64) | PASS |
| RR-M-LOD-01 | LOD1 fewer vertices | 7,458 → 3,658 per 100 m chunk | PASS |
| RR-M-RAILLEN-01 | rail lengths differ in curves | 290.4608 / 289.6301 m vs d = 290.0460 m | PASS |

Total: 35 checks, all PASS, exit 0 (CPython 3.11.0, Windows x64, 2026-12-20). Some checks pass partly by construction because the prototype implements the rule it tests (RR-M-SEAM-01 canonical side, RR-M-MESH-04 sign rule, RR-M-BED-03 recovery, RR-M-CHUNK-02, RR-M-DET-01 on one interpreter). Their value is as executable specification and regression; independent evidence comes from RR-M-PLACE-01 (RailwayTrack gauge points), RR-M-SAMPLE-01 (dense error), RR-M-MESH-05 (finite-difference normals) and RR-M-SLEEPER-01 (random partitions). C++ tests must not copy the prototype's structure blindly.

## 3a. Custom rail mesh reference (RR-M-CM, executed, Build 004.4 extension)

`python Docs/RailwayRendering/Reference/custom_mesh_reference.py`, CPython 3.11.0, Windows x64, 2026-12-20, after the review corrections: **50 checks, all PASS, exit 0** (first run before the reviews: 43 checks). Synthetic data only. The script imports `rendering_reference.py` read-only; `rendering_reference.py` still passes its 35 checks unchanged.

| ID | Purpose | Reference value (prototype) | Result |
|---|---|---|---|
| RR-M-CM-SRC-01 | five synthetic meshes (box, rail A prism, irregular slices, multi-material, tapered) pass conversion | V/T 16/8, 56/32, 168/160, 84/64, 136/128; tapered warns `RailWidthMismatch` (expected) | PASS (5) |
| RR-M-CM-SRC-02 | ten invalid models rejected with codes | seam position, seam UV, seam normal, material, degenerate, NaN, outside segment, winding, face in seam plane, length mismatch | PASS |
| RR-M-CM-SRC-03 | no gauge face at d_G = 0.5 m | `NoGaugeFaceAtMeasurementDepth` | PASS |
| RR-M-CM-SRC-04 | signed axis mapping; rotated source identical, mirrored mapping (det −1) converted | deviation 0 m, no errors | PASS |
| RR-M-CM-GAUGE-01 | gauge from mesh slice = profile compiler | w0 = 0.524657811280 m, difference exactly 0 | PASS |
| RR-M-CM-DIST-01 | station inversion | 1.3e-10 m station, 5.7e-14 m round trip | PASS |
| RR-M-CM-SHAPE-00/01/02 | closed-form shapes (arc; 3 % grade + constant cant) | 8.9e-15 m, 8.9e-16 m | PASS (4) |
| RR-M-CM-CHUNK-01 | dense tessellation error incl. edge midpoints, every triangle, sampler at 0.9·ε | 0.917 mm ≤ 1 mm (1.009 mm without the reserve); 57,650 vertices, 54,764 triangles | PASS |
| RR-M-CM-SEAM-01 | seam vertices and normals bit-identical in double | 32/32 per seam and rail | PASS |
| RR-M-CM-SEAM-02 | float32 seam mismatch | 3.98e-6 m | PASS |
| RR-M-CM-SEAM-03 | watertight both rails incl. caps | 0 open edges | PASS |
| RR-M-CM-SEAM-04 | segment boundaries shared (adds nothing beyond SEAM-03) | 291 boundaries | PASS |
| RR-M-CM-SEAM-05 | imported UV fraction continuity, both rails | 3.4e-6 | PASS |
| RR-M-CM-NORM-01 | Jacobian normals vs finite differences (tapered mesh, both pivots; stations near breakpoints and φ = 0 excluded, covered by PIVOT-01) | 13,920 normals, 5.8e-8° | PASS |
| RR-M-CM-NORM-02 | frame-rotation deviation on non-prismatic mesh | Centerline 0.057°, LowRail 0.108° → Jacobian normative | PASS |
| RR-M-CM-NORM-03/04/05 | unit/orthogonal; winding incl. mirrored rail and caps; binormal signs on all vertices of the cap-free middle chunk | 3.3e-16; min dot 0.9375; right −1 left +1 | PASS (3) |
| RR-M-CM-EQ-01/02/03 | prism vs procedural extrusion | positions identical (8,372 vertices); 2.6e-16 rad; Jacobian 0.058° | PASS (3) |
| RR-M-CM-REP-01..03 | exact clip, stretch to fit, stretch rejection | 291 segments / last 0.045953 m; n = 290, λ−1 = 1.585e-4; rejected | PASS (3) |
| RR-M-CM-REP-04 | segment boundary vertex positions across three partitions | 4,656 positions bit-identical | PASS |
| RR-M-CM-PART-01 | three partitions | watertight, area within 3.4e-8 relative | PASS |
| RR-M-CM-DET-01 | regeneration hash | `c10e5633e3c73988` (CPython 3.11.0 Windows x64) | PASS |
| RR-M-CM-LEN-01 | inner/outer rail length on R = 60 m | 38.658642 / 39.340456 m over 39 m of d | PASS |
| RR-M-CM-JAC-01/02 | inversion and near-singularity; det sign at all bbox corners of all ring stations of chunk 0 | R = 0.45 m μ = −0.283, R = 0.9 m μ = 0.359, R = 60 m μ = 0.990; 792 evaluations | PASS (2) |
| RR-M-CM-SUBDIV-01/02/03 | coarse source restored by runtime cuts; plane budget; attributes (all intersection vertices), slots, hard edges | 206.6 → 0.870 mm; 67 planes dropped reported; attr error 0, 2,148 split positions | PASS (3) |
| RR-M-CM-PIVOT-01 | one-sided C' (LowRail Δ' at φ = 0) and ω × R vs forward differences at all breakpoints | 22 breakpoints, 2 φ = 0 ramp starts, 3.2e-8 | PASS |
| RR-M-CM-SNAP-01 | seams, interior plane and cap on/near interior source slices | watertight incl. caps, no `CapUnavailable` | PASS |
| RR-M-CM-FLOAT-01 | float32 segment lengths 0.6 / 1.1 m | watertight both rails, canonical boundaries | PASS |
| RR-M-CM-REF-01 | Detect on a shifted export | recovered exactly, 2·w0 − e = −0.684 mm | PASS |
| RR-M-CM-RS-01 | rendered head top at `R_rs`/`L_rs`, both rails, both pivots | +0.009 mm, w0 − e/2 = −0.342 mm, residual 2.6e-14 m | PASS |
| RR-M-CM-UV-01 | `TrackDistance` UV continuity, both rails | 3.4e-6 | PASS |
| RR-M-CM-LARGE-01 | ~107 km from origin | 4.01e-6 m | PASS |
| RR-M-CM-GAUGE-02 | metre and standard gauge vs RailwayTrack gauge points | 4.0e-14 m | PASS |
| RR-M-CM-CANT-01 | ± cant applied once | 1.9e-15 m | PASS |

Checks that pass partly by construction: SEAM-01/04, NORM-05, REP-04, DET-01, EQ-01 (both paths share the placement function), GAUGE-01. Independent evidence: SHAPE-01/02, NORM-01, PIVOT-01, CHUNK-01, SUBDIV-01, GAUGE-02, RS-01, SEAM-03, SNAP-01, FLOAT-01, PART-01. Not covered by the prototype: kinks with `MaxGradeBreak > 0`, multiple LODs, further UV channels in the seam check, uniform plane dropping (prototype drops in station order), conversion from a real `FMeshDescription`, a crowned real-rail head shape. Pre-existing gap found by this review: the procedural dense check (RR-M-SAMPLE-01) samples only constant-(w, z) paths, not quad diagonals; RR-S-SAMPLE-01 must add diagonals.

Additional tolerances for mesh rails:

| Quantity | Tolerance | Basis |
|---|---|---|
| C++ mesh positions vs Python (same formulas) | 1e-9 m | as procedural |
| seam vertices in double | exactly equal | RR-D31 slab rule |
| Jacobian vs finite-difference normals | ≤ 1e-4° | measured 5.8e-8° (finite-difference noise dominates in C++) |
| prism equivalence (same stations) | positions exactly equal for float32-representable profiles, else ≤ 1e-8 m; FrameRotation normals ≤ 1e-12 rad | EQ-01/02, float32 storage |
| head top at `R_rs`/`L_rs` | ≤ 1 mm (`RunningSurfaceMismatch` above) | RS-01 measured 0.009 mm |
| dense error with diagonals and edge midpoints | ≤ ε with sampler at 0.9·ε | CHUNK-01 0.917 mm |
| converted source vs authoring tool | positions ≤ 1e-6 m after cm→m | float32 source |

## 4. Standalone C++ tests (RR-S, NOT RUN)

| ID | Case | Reference / acceptance |
|---|---|---|
| RR-S-PROFILE-01..04 | as RR-M-PROFILE on `SYNTH_RailA` | same codes; w0 within 1e-12 m of 0.524657811 m (Python, printed to 9 digits; C++ prints 17) |
| RR-S-PROFILE-05 | CSV/JSON round trip, unknown version, malformed rows, BOM, comments | exact descriptor equality; `UnsupportedFormatVersion`, `ParseError` with line numbers |
| RR-S-PROFILE-06 | inclination ±β, β = 0 | gauge face recomputed; mirrored rails symmetric to 1e-12 m |
| RR-S-GAUGE-01 | `DeriveGaugeParams` on SynthR60 and gauge presets 0.75/1.0/1.435/1.668 m (synthetic e, d_G), plus SynthR60 placed 9.9e6 m from origin | equals descriptor gauge to 1e-9 m + 8·ulp(max(|C|,1 m)); mismatch → `GaugeSourceMismatch` |
| RR-S-PLACE-01..03 | as RR-M-PLACE on SynthR60, both pivots, positive and negative cant | ≤ 1e-9 m |
| RR-S-PLACE-04 | `RailWidthMismatch` warning and error thresholds; error state keeps geometry | codes and render state |
| RR-S-SAMPLE-01 | straight, arc R = 60 m, clothoid, crest, sag, cant ramp both signs, reverse curve | dense error ≤ ε; all breakpoints present bit-exact; strictly increasing |
| RR-S-SAMPLE-02 | segment-boundary curvature jump, grade break, cant gradient jump | one-sided K used (no under-sampling on either side) |
| RR-S-SAMPLE-03 | invalid settings (ε ≤ 0, NaN, Δ_min > Δ_max, reversed range) | `InvalidInput`, no output |
| RR-S-MESH-01 | vertex/index consistency, section ranges contiguous and complete | exact counts per formula: rings × entries per section + caps |
| RR-S-MESH-02 | winding of every triangle (Unreal formula) vs intended normal | dot > 0.5 |
| RR-S-MESH-03 | normals, tangents, binormal signs; analytic-normal bound with `Centerline` and `LowRail` pivots; cap binormal signs | MATHEMATICS §5.2–5.3 |
| RR-S-MESH-07 | grade break with `MaxGradeBreak > 0`: mitre ring, no gap, no `ToleranceNotMet` | positions continuous to 1e-9 m |
| RR-S-MESH-04 | UV u = reference distance formula, v = perimeter | 1e-6 relative |
| RR-S-MESH-05 | hard/soft split counts for `SYNTH_RailA` | 28 entries (LOD0), 26 (LOD1), bed 10 |
| RR-S-MESH-06 | caps only on first/last chunk, facing −T/+T | count and dot |
| RR-S-SEAM-01/02 | every seam of SynthR60 and B-10KM: bit-identical double rings, no geometry beyond seam | exact |
| RR-S-CHUNK-01 | as RR-M-CHUNK-01/02 incl. tie rule (equidistant breakpoints → lower) | exact boundaries |
| RR-S-CHUNK-02 | `MaxVerticesPerChunk` split: deterministic, indices a pure function of inputs | identical partitions on repeat |
| RR-S-CHUNK-03 | `FindChunks` closed-interval semantics at exact boundaries | index sets |
| RR-S-CHUNK-04 | breakpoint-only `SampleStations(S0,S1,1e300,1e300)` returns exactly the element/profile/cant boundaries (mirrors RR-O13) | bit-exact set |
| RR-S-HASH-01 | geometry hash changes for a single-field edit inside a chunk (plan, profile, cant) and stays equal for an edit in another chunk with explicit start pose | hash comparison |
| RR-S-SEAM-03 | UV fraction continuity | ≤ 1e-5 |
| RR-S-SLEEPER-01 | random partitions (1,000, seed 4001), boundaries at `DistanceToStation(k·Δ)`; normative k enumeration (MATHEMATICS §8.1) | identical sets |
| RR-S-SLEEPER-02 | sleeper basis equals frame basis; position = C − H_seat·U | 1e-12 |
| RR-S-SLEEPER-03 | fasteners: 2 rails × offsets per sleeper, mirrored left with π rotation about U | exact count, symmetric to 1e-12 m on straights |
| RR-S-BED-01..03 | as RR-M-BED; datum conversion SleeperBottom → RunningSurface | 1e-12 |
| RR-S-LARGE-01 | SynthR60 placed 500 km from route origin | chunk-local float error ≤ 0.5 ulp of local magnitude |
| RR-S-DET-01 | same chunk generated by 1 and 8 threads, in different order, partial vs full | identical buffer hashes |
| RR-S-LOD-01 | LOD1 tolerances reduce station count; every LOD meets its own ε (dense check) | counts and dense error |
| RR-S-LOD-02 | profile LOD Hausdorff deviation check | rejects over-deviating LOD |
| RR-S-STATUS-01 | Clamped / NotConverged / OutOfRange from any track query inside a chunk → `TrackStatus` error for that chunk only | codes |
| RR-S-BED-04 | `TrackbedClearance` warning at max cant for both pivots | code |
| RR-S-INVALID-01 | invalid alignment status inside chunk, zero spacing, negative pad, budgets | proper codes; other chunks unaffected |

## 4a. Standalone C++ tests for mesh rails (RR-S-CM, NOT RUN, Build 004.4)

| ID | Case | Reference / acceptance |
|---|---|---|
| RR-S-CM-DEF-01 | `CompileRailMesh` on the five synthetic meshes; invalid descriptors (index out of range, NaN, wrong extent, seam mismatch, array count mismatch, section overlap) | codes as RR-M-CM-SRC-01/02 and `CompiledDataInvalid`; w0 equals profile compiler within float32 rounding (≤ 1e-8 m) |
| RR-S-CM-SHAPE-01/02 | closed-form arc and grade+cant | ≤ 1e-9 m |
| RR-S-CM-EQ-01 | rail A prism vs procedural extrusion with matched stations | bit-identical for a float32-representable profile variant; ≤ 1e-8 m for `SYNTH_RailA` |
| RR-S-CM-FLOAT-01 | L_s = 0.6 m and 1.1 m, float32 compiled data, seam flags | watertight; boundary vertices use `d_{k+1}` |
| RR-S-CM-SNAP-01 | seams, interior planes and caps on and within SnapTolerance of interior slices | watertight incl. caps |
| RR-S-CM-RS-01 | head top at `R_rs`/`L_rs` on SynthR60, cant ramps, both pivots; lateral `w0 − e/2` | ≤ 1 mm; values reported |
| RR-S-CM-PIVOT-01 | one-sided C' and ω at breakpoints incl. φ = 0 under LowRail | forward-difference agreement ≤ 1e-5 |
| RR-S-CM-SEAM-01 | every chunk seam of SynthR60 and B-10KM, M-MED and M-STRESS | bit-identical double seam vertices; equal counts |
| RR-S-CM-SEAM-02 | float32 seams | ≤ 5e-5 m |
| RR-S-CM-SEAM-03 | watertightness over chunks, segment boundaries and caps, both rails, ExactClip and StretchToFit | 0 open edges |
| RR-S-CM-SEAM-04 | UV fraction continuity, `Imported` and `TrackDistance` | ≤ 1e-5 |
| RR-S-CM-NORM-01 | Jacobian normals vs central differences on tapered mesh, both pivots, cant sign changes | ≤ 1e-4° |
| RR-S-CM-NORM-02 | winding and binormal signs, mirrored rail, caps | dot > 0.5; signs as NORM-05 |
| RR-S-CM-REP-01..04 | exact clip, stretch, stretch rejection, phase offset, partition independence (1,000 random partitions, seed 4004) | identical boundary sets |
| RR-S-CM-SUBDIV-01..03 | coarse source, plane budget (uniform dropping, per segment piece, 50 m segment), attribute interpolation, slots, hard edges; post-deformation estimate on all diagonal edges vs dense error (edge midpoints) | dense error ≤ ε; `ToleranceNotMet` when budget hit; estimate ≥ measured |
| RR-S-CM-JAC-01 | synthetic R = 0.45/0.9/60 m | `InvertedDeformation`, `DeformationNearSingular`, none; only the affected chunk fails |
| RR-S-CM-LEN-01 | inner/outer lengths | as RR-M-CM-LEN-01 within 1e-6 m |
| RR-S-CM-KINK-01 | grade break with `MaxGradeBreak > 0` | mitre map at the kink plane, no gap |
| RR-S-CM-LARGE-01 | 500 km from origin | ≤ 0.5 ulp chunk-local |
| RR-S-CM-DET-01 | 1 vs 8 threads, order, partial vs full | identical buffer hashes |
| RR-S-CM-BUDGET-01 | `MaxSegmentsPerChunk`, vertex density limit, `MaxVerticesPerChunk` prediction from breakpoint curvature, deterministic split with 25 m / depth-4 stop | codes, identical partitions |
| RR-S-CM-HASH-01 | visual hash changes with source hash, converter version and each deformation parameter; procedural visual hashes unchanged by the new optional fields | hash comparison |
| RR-S-CM-COMPAT-01 | procedural buffers with the extended `FRenderMeshBuffers` identical to 004.4.1 output (empty optional channels) | bit-identical hashes |

## 5. Unreal automation (RR-UE, NOT RUN)

| ID | Case |
|---|---|
| RR-UE-MODULE-01 | module loads in Editor and Shipping; RenderGeometry has no UE includes (scan) |
| RR-UE-MESHDESC-01 | `ToMeshDescription`: counts, polygon groups per section, ×100 scaling with single rounding, attributes copied (normals, tangents, binormal signs, UV0, UV1) |
| RR-UE-MESHDESC-02 | built static mesh at a seam with u ≈ 200: UVs read back from render data are full precision (fraction continuity ≤ 1e-5); LOD screen sizes are the configured ones, not 0.75^k |
| RR-UE-MESH-01 | `BuildTransientStaticMesh` with 3 LODs in a transient world: valid render data, bounds, LOD screen sizes as configured |
| RR-UE-WINDING-01 | built static mesh triangle normals (recomputed with `Cross(P2−P0,P1−P0)`) agree with stored normals |
| RR-UE-ACTOR-01 | preview actor: preset SynthR60 → Ready; chunk components at 100·Origin; route transform with scale ≠ 1 → Error |
| RR-UE-ACTOR-02 | property change, undo, redo, save/load map: generated components never serialized or recorded in transactions; after undo no orphaned `RailwayGenerated` components; geometry hash identical after reload |
| RR-UE-ACTOR-03 | copy/paste (T3D export contains no generated objects) and Ctrl+D duplicate (copy regenerates its own components) |
| RR-UE-ACTOR-04 | interactive change coalescing (≤ 1 rebuild per 100 ms); transform-only change triggers no rebuild; `bAutoRegenerate = false` still rebuilds on load/undo |
| RR-UE-ACTOR-05 | `SetPreviewOverride` with station window, `CommitPreview` regenerates changed downstream chunks, `CancelPreview` restores |
| RR-UE-ACTOR-06 | commandlet run (`-run=ResavePackages` smoke) generates no geometry |
| RR-UE-COLL-01 | walkable strip (if enabled): profile `RailwayTrackbedWalkable`, top ≤ ballast/sleeper top, no triangle inside the rail-head exclusion region |
| RR-UE-ISM-01 | sleeper count per chunk equals core count; transforms match core within 1e-3 cm |
| RR-UE-DET-01 | two rebuilds produce identical mesh hashes |
| RR-UE-PIE-01 | PIE start/stop with a preview actor; BeginPlay generation path |
| RR-UE-SHIP-01 | Shipping build compiles RailwayRendering; debug drawing symbol absent; runtime fast-build path executes in a packaged smoke map |
| RR-UE-DEF-01 | five new definition classes: field validation, primary asset IDs, archive round trip |

### 5a. Unreal automation for mesh rails (RR-UE-CM, NOT RUN, Build 004.4)

| ID | Case |
|---|---|
| RR-UE-CM-DEF-01 | `URailwayRailMeshDefinition`: field validation, primary asset ID (after RR-O17), bulk-serialization round trip with `CompiledFormatVersion` (payload size and load time reported), unsupported version rejected; visual validation in both modes; old visual assets without the mode field load with `ProceduralProfile` and render identically (backward compatibility); `Rail`/`RailMesh` exclusivity |
| RR-UE-CM-CONV-01 | Convert from a transient `UStaticMesh` built from an `FMeshDescription` (box, rail A prism, multi-material): compiled arrays equal the Python generator within 1e-6 m |
| RR-UE-CM-CONV-02 | signed axis mapping incl. mirrored (det −1): winding reversed, normals/tangents/signs transformed |
| RR-UE-CM-CONV-03 | invalid sources: each validation code from CUSTOM_RAIL_MESH_AUTHORING §6 with field path; old compiled data kept on failure; Convert inside a transaction: undo restores compiled data, hashes and report together; source mesh description not modified (clone) |
| RR-UE-CM-CONV-04 | Nanite-enabled source mesh converts from its mesh description (not fallback); `bAllowCPUAccess` false makes no difference; hi-res source present → `HiResSourceIgnored`; auto-generated LOD → `SourceMeshUnavailable` message |
| RR-UE-CM-CONV-05 | out-of-date detection only in validator / details panel (no source load on definition load); `PreSave` cook warning for stale data |
| RR-UE-CM-MESH-01 | `ToMeshDescription` with extra UV channels and colours; full-precision UVs read back |
| RR-UE-CM-ACTOR-01 | preview actor with a synthetic mesh visual on SynthR60 → Ready; switching `RailGeometryMode` back and forth regenerates; Convert, a Deformation-field edit and undo on the mesh definition refresh the preview automatically; debug toggles draw (non-Shipping) |
| RR-UE-CM-DET-01 | two rebuilds identical mesh hashes |
| RR-UE-CM-COOK-01 | cook a test map with a mesh visual: compiled data present, source `UStaticMesh` absent from the cooked set when not referenced elsewhere and stored in a cook-excluded directory (asset registry evidence); also the cook-everything host case |
| RR-UE-CM-SHIP-01 | packaged Shipping (cooked) build renders the mesh rail on the smoke map and exits cleanly; requires cooked synthetic content (RR-O21). **Mandatory before 004.4 acceptance; if content location is undecided, reported NOT RUN and 004.4 cannot be marked complete** |

## 6. GPU and visual tests (RR-GPU / RR-VIS, NOT RUN)

| ID | Check |
|---|---|
| RR-GPU-01 | SynthR60 preview capture: two rails, sleepers, trackbed; debug overlay (RailwayTrack layers) coincides with rail heads within the documented `w0 − e/2` lateral offset |
| RR-GPU-02 | close-up at a chunk seam on the SynthR60 R = 60 m arc under cant: no crack, no shading or UV discontinuity |
| RR-GPU-03 | Nanite-enabled synthetic sleeper mesh rendered by ISM (Nanite visualization mode) |
| RR-VIS-01 | rails follow cant ramps; low/high rail visibly correct for positive and negative cant |
| RR-VIS-02 | gauges 0.75/1.0/1.435/1.668 m side by side (synthetic) |
| RR-VIS-03 | sleepers aligned with canted frame; no floating or sunk sleepers on crest/sag |
| RR-VIS-04 | LOD transitions without visible cracks at the configured switch distances |
| RR-VIS-05 | texture density constant in real units along 1 km; no swimming when chunks regenerate |
| RR-GPU-CM-01 | synthetic mesh rail on SynthR60 under cant: close-up at a chunk seam and a segment boundary, no crack, shading or UV seam; normal map lit consistently |
| RR-GPU-CM-02 | procedural rail A and its M-MED prism mesh side by side (two preview actors): visually identical silhouette and shading |

## 7. Performance (RR-PERF, NOT RUN)

Scenarios B-100M … B-100KM and metrics from PERFORMANCE_STRATEGY §5, targets PT-01…PT-09.

## 7a. Performance of mesh rails (RR-PERF-CM, NOT RUN)

Tiers M-LOW, M-MED, M-HIGH, M-STRESS on B-100M … B-100KM with the metrics of PERFORMANCE_STRATEGY §3a, targets PT-CM-01…PT-CM-05. No results exist; none may be reported before measurement.
