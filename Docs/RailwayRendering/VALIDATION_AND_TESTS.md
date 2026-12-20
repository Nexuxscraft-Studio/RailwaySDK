# RailwayRendering — validation and tests

Status: Build 004.1 test specification. Only the **RR-M** tests below have been executed (Python prototype, 2026-12-20, CPython 3.11.0, Windows x64, 33/33 pass). Every other test is a specification for 004.2–004.10 and is **NOT RUN**. No result below is predicted or invented.

## 1. Test classes

| Prefix | Class | Runner | Gate |
|---|---|---|---|
| RR-M | mathematical reference | `python Docs/RailwayRendering/Reference/rendering_reference.py` | exit 0 |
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

## 7. Performance (RR-PERF, NOT RUN)

Scenarios B-100M … B-100KM and metrics from PERFORMANCE_STRATEGY §5, targets PT-01…PT-09.
