# RailwayRendering — performance strategy

Status: Build 004.1 proposal. **Every target in this document is unmeasured** unless a measurement is cited. Targets are development goals to be measured in the named sub-build; missed targets are reported, never silently relaxed (same rule as RailwayTrack ARCHITECTURE §11).

## 1. Inherited RailwayTrack performance findings (deferred by the owner)

From [BENCHMARKS.md](../RailwayTrack/BENCHMARKS.md) (standalone MSVC C++20 /O2, Ryzen 7 5700X, 003.10):

| Query | Target | Measured median | Status |
|---|---:|---:|---|
| `EvaluateTrackFrame` straight / arc / clothoid | 150 / 150 / 400 ns | 533.5 / 534.8 / 687.3 ns | missed |
| Frame with cursor / sequential | — | 584.8 / 652.1 ns | — |
| `FindElementAtStation` random, 10,000 elements | 100 ns | 152.7 ns | missed |
| `StationToDistance` / `DistanceToStation` | 200 / 500 ns | 41.1 / 47.2 ns | met |
| `ProjectPointNear` (hinted) | 2 µs | 5.3–5.6 µs | missed |
| `ProjectPoint` global, 200 km | 200 µs | 148.9 µs (P95 above) | median met |
| Build, 10,000 elements, incl. release | 20 ms | 8.16 ms | met |

**Design consequences for RailwayRendering (no RailwayTrack optimization in Build 004):**

- Budget every frame evaluation at **0.75 µs** (measured median plus margin), not at the RailwayTrack target.
- Evaluate frames in sorted batches (`EvaluateTrackFrames`, internal cursor) and per-thread cursors; avoid random-order queries.
- Do not use projection in generation paths. Projection is reserved for editor picking and debug queries, where 5–6 µs per query is irrelevant.
- Distance conversions are cheap (≈ 45 ns) and may be used freely for sleeper grids and UVs.
- Resulting frame cost estimate: a 100 km synthetic route at LOD0 needs roughly 40,000 ring frames plus ~120,000 refinement evaluations (≈ 0.12 s) and 154,000 sleepers × (0.05 + 0.75) µs (≈ 0.12 s) on one core. Track queries are therefore not the bottleneck; vertex generation and game-thread finalization are. Re-profile in 004.10 before any RailwayTrack change is proposed.

## 2. What is limited and how

| Resource | Strategy |
|---|---|
| Draw calls | one static mesh component per chunk containing both rails and trackbed (rails one material slot with UV1 region masking, RR-D14; trackbed 1–2 slots); one ISM per (chunk, sleeper/fastener asset) → ≤ 6 mesh draws per chunk before shadows |
| Actors | preview: 1 actor per alignment. Baked: 1 actor per 200 m chunk (500 per 100 km), streamed |
| Components | ≤ 1 + (sleeper variants) + (fastener types) per chunk; no per-sleeper actors or components |
| Vertices / indices | adaptive sampling (straights at Δ_max), per-LOD tolerances, profile LODs, `MaxVerticesPerChunk` |
| Memory | only resident chunks hold mesh data; `FMeshDescription` released after build. The runtime fast build keeps a CPU copy of vertex/index data (UNREAL_RENDERING_BACKEND UE-F10); its cost is measured in PT-05 and, if significant, addressed by a later spike (not assumed avoidable) |
| Editor re-registration | each rebuild re-registers changed chunk components; cost per component is measured with B-1KM in 004.2 (PT-10) |
| CPU | worker-thread generation, batch track queries, hash-based skip of unchanged chunks |
| Game thread | only UObject creation, fast mesh build, component registration and instance submission, budgeted per frame |
| Generation time | incremental (dirty chunks only); interactive edits generate LOD1 first |

## 3. Proposed targets (unmeasured)

Reference machine: the 003.10 benchmark machine class (8-core desktop, release build). Synthetic rail A and bed A, synthetic sleeper/fastener meshes.

| ID | Scenario | Target | Rationale |
|---|---|---|---|
| PT-01 | Core rail+bed mesh, one 200 m curved chunk, LOD0, one worker | ≤ 3 ms | ~800 frame evals × 0.75 µs + ~15 k vertices × ~40 ns ≈ 1.2 ms, 2.5× margin |
| PT-02 | Sleeper + fastener placement, 200 m chunk | ≤ 0.5 ms | ~300 sleepers × 0.8 µs + fastener math |
| PT-03 | Game-thread finalization per chunk (mesh build + components + ISM add) | ≤ 4 ms editor, ≤ 3 ms Shipping | unknown engine cost; measure first in 004.4/004.5 |
| PT-04 | Preview actor, 1 km, full synchronous rebuild in editor | ≤ 150 ms | five chunks × (PT-01 + PT-02 + PT-03) ≈ 40 ms, margin for UObject churn |
| PT-05 | Preview actor, 100 m, interactive property drag | ≤ 33 ms per rebuild (LOD1) | 30 Hz editing feel |
| PT-06 | 10 km initial generation, async, 8 workers | ≤ 2 s wall | 50 chunks |
| PT-07 | Runtime streaming: chunk visible after activation request | ≤ 250 ms, with ≤ 2 ms game-thread work per frame | camera speed 40 m/s needs ~2 km lead |
| PT-08 | Rendering: track only, 1080p, B-VIS camera path, mid-range GPU | ≤ 1.0 ms GPU, ≤ 300 mesh draws visible | to be calibrated; not a promise |
| PT-09 | Memory, resident chunks within 2 km radius | ≤ 32 MB track meshes + instance data | ~20 chunks × ~1.5 MB; the fast build's CPU copy (UE-F10) may double this, measured with PT-05 |
| PT-10 | Editor component re-registration per rebuilt chunk | ≤ 0.5 ms per chunk (game thread) | unmeasured; measured with B-1KM in 004.2 |

## 3a. Custom rail meshes (Build 004.4 extension, all unmeasured)

Cost model per chunk and rail (CUSTOM_RAIL_MESH_DEFORMATION §6.5):

| Term | Estimate | Notes |
|---|---|---|
| segments per chunk | `N_seg = L_chunk / L_e + 1` | 201 for 1 m segments on a 200 m chunk |
| source vertices mapped | `N_seg·V_src` | one frame evaluation per distinct vertex station, shared by both rails; a prism has only 2 distinct stations per segment plus cut planes |
| cut vertices | `≤ 2·E·P` per segment (E longitudinal edges, P cut planes in the segment) | P = 0 on straights with segments shorter than Δ_max; grows with curvature |
| frame evaluations | distinct stations (segment boundaries + cut planes + source slices) | ~ `N_seg·(slices + P)`; each ≈ 0.75 µs (RailwayTrack 003.10 measurement, PERFORMANCE_STRATEGY §1) plus one `EvaluateFrameRates` |
| station inversions | one `DistanceToStation` per distinct non-plane station | the dominant cost for dense source slicing; cutting at sampler stations avoids inversions there |

| ID | Scenario | Target | Rationale |
|---|---|---|---|
| PT-CM-01 | Core mesh-rail generation, one 200 m curved chunk, M-MED, both rails, LOD0, one worker | ≤ 10 ms | ~400 boundary + ~800 plane stations × ~2 µs (frame + rates + inverse) + ~60 k vertices × ~60 ns ≈ 6 ms |
| PT-CM-02 | Same with M-HIGH (≈ 1,000 vertices per segment) | ≤ 40 ms | vertex mapping dominates; candidate for worker parallelism per segment (004.8) |
| PT-CM-03 | Editor conversion of a 10,000-vertex source segment | ≤ 1 s | one-time authoring cost |
| PT-CM-04 | Memory of compiled arrays per mesh definition (M-HIGH) | ≤ 0.2 MB | ~60 bytes per source vertex plus indices |
| PT-CM-05 | Game-thread finalization per chunk (mesh rail) | as PT-03 scaled by vertex count | fast build cost is linear in vertices (to measure) |

Benchmark tiers of synthetic source meshes (generated in tests, no real models):

| Tier | Source segment | Purpose |
|---|---|---|
| M-LOW | box section, 1 m, 16 vertices | lower bound, overhead of the segment pipeline |
| M-MED | prism of synthetic rail A, 1 m, 56 vertices | equivalence and direct comparison with procedural rails |
| M-HIGH | prism of a 64-vertex synthetic outline with 8 internal slices, 3 m, ≈ 1,000 vertices | typical detailed artist mesh |
| M-STRESS | 10,000 vertices, 12 m, irregular slices, 3 material slots | budgets, cut-plane limits, chunk splitting |

Each tier runs on B-100M, B-1KM, B-10KM, B-50KM and B-100KM with the metrics of §5 plus: segments per chunk, cut planes per segment (mean, max), vertex growth factor (output / source vertices), distinct stations per chunk, station inversions per chunk. Comparison: the same route and LOD with the procedural profile (M-MED vs procedural rail A). No results exist yet; the Python prototype's counts (57,650 vertices for both rails over 290 m with M-MED) are not timings.

## 4. Game-thread budget in streaming mode

Finalization runs from a per-frame queue: process completed chunk results in priority order (distance to the nearest streaming source) until the frame budget (default 2 ms, setting) is used; a single chunk is never split across frames, so the budget may be exceeded by one chunk. Destruction of released chunks is deferred and also budgeted. Statistics: `stat RailwayRendering` group (004.8) with queue length, finalization ms, generated chunks per second.

## 5. Benchmark scenarios (RR-PERF)

All routes are generated deterministically by a documented synthetic generator (no real routes). Random draws use `std::mt19937_64` with fixed seeds and an explicit integer-to-double mapping (`(x >> 11) · 2⁻⁵³`), because standard-library distributions are not portable across implementations.

| ID | Route | Content |
|---|---|---|
| B-100M | 100 m | straight 30 m, clothoid 20 m, arc R = 60 m 30 m, clothoid 20 m; 2 % grade; 40 mm cant |
| B-1KM | 1 km | `Curve1km` preset + sag/crest |
| B-10KM | 10 km | generator seed 4010 |
| B-50KM | 50 km | generator seed 4050 |
| B-100KM | 100 km | generator seed 4100 |

Generator: repeating straight (150–400 m), clothoid (30–80 m), arc (R 80–600 m, alternating sign), clothoid; PVIs every 300–800 m with grades within ±3 % and 100 m vertical curves; cant 0–80 mm on arcs with ramps on the clothoids. All values synthetic.

Measured per scenario and mode (initial generation, incremental update of one element, editor preview rebuild, runtime streaming fly-through, rendering):

| Metric | Unit |
|---|---|
| chunks, stations per LOD, vertices, triangles, instances | count |
| core generation per chunk (mean, median, P95, max) | ms |
| game-thread finalization per chunk (median, P95) | ms |
| total wall time, worker count | s |
| resident memory (mesh, instance, CPU) | MB |
| draw calls and primitives visible (`stat scenerendering`, `stat rhi`) | count |
| GPU frame time on the camera path (`stat gpu`, Unreal Insights) | ms |
| allocations during generation per chunk | count |

Standalone core benchmarks run through `Scripts/Benchmark-RenderCore.ps1` (004.10) in the same style as `Benchmark-TrackCore.ps1`: warm-up, batches, quantiles of batch averages, checksums printed, no correctness gating by timing.

## 6. Optimizations deferred until measured

SIMD vertex generation, chunk mesh reuse for identical straights, GPU-side extrusion, frame caches across LODs (LOD1 stations are not a subset of LOD0 stations by construction), RailwayTrack frame/projection optimizations (owner deferral), HISM by default, Nanite for runtime meshes (impossible, UE-F2). For mesh rails (004.4): caching deformed straight segments for reuse (only valid for identical frames, i.e. exact straights without grade change), per-segment parallelism inside one chunk, SIMD vertex mapping, runtime `UStaticMesh` reads (rejected, RR-D26).

## 004.8 measurement protocol

See [measured standalone costs and UE gates](BUILD004_08_VALIDATION.md). Railway.Rendering.RR-PERF-48 drives 50 chunks with eight job slots at a nominal 60 Hz, then samples cold window jumps with 16 ms sleeps between manual actor ticks. PT-06 includes initial regeneration and settling. PT-07 records registration latency and peak actor tick, excluding render-thread presentation. Registration is a lower bound for visible latency. RR-FLY-48 tracks the on-screen render timestamp of chunk 3 on a 40 m/s PIE camera path and records peak pump duration after initial settling. GPU captures are separate. Capture runs can include warm assets, outstanding unloads and differing window contents.
