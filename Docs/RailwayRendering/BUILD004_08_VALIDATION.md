# Build 004.8 streaming validation

**GO-WITH-CONDITIONS for owner review.** The measured gates passed on the synthetic fixtures. Approval remains with the owner. See the runtime limits and outstanding checks below.

Branch feature/build004-08-streaming-async from master 3ba4543 (PR #27). Synthetic fixtures only. No collision, baking, editor plugin, Blueprint API or track physics changes.

## Reproduce in a level

1. Place RailwayTrackPreviewActor at unit scale. Choose Straight10km and DA_SYNTH_TrackVisual_1000_Ballast. Start with both Streaming and Async Generation disabled for synchronous generation. For a cheaper initial check use Straight100m.
2. Enable Streaming and Async Generation. Try load 300 m, unload 450 m, four jobs and a 2 ms budget. Enable Use View Station and change View Station Meters from 200 to 5000 and back, or disable it to follow the viewport/player. Regenerate while jobs are pending.
3. Enable Draw Debug Geometry and Draw Chunk Boundaries. Select the actor or clear Debug Only When Selected. Green means active, yellow pending and red inactive. Check Streaming Status and run "stat RailwayRendering" in a stats-enabled build.
4. Set Update Range Meters inside an active chunk and invoke Invalidate Preview Range. This forces a rebuild without changing the route. Edit the inline source or visual and regenerate for actual data changes.

## Implementation and review

The preview keeps the full RailwayTrack alignment. Each UE task captures shared immutable alignment and compiled visual data plus its range, options and private output. Workers compute all requested LODs, private MeshDescriptions and placement. No task touches a UObject. The game thread uses the public UE fast-build LOD API on an unpublished transient mesh. Each pending slot roots its mesh until registration or cancellation. The existing UE RenderCore module is linked privately for the runtime ray-tracing capability check. The game thread polls completed tasks and rejects cancelled or stale generations. Cancellation is cooperative. Placement and joins during teardown can delay shutdown. Game worlds preload soft visual dependencies in stages. Editor resolution and fallback loads can block.

The game thread retains canonical station ranges, reconciles hashes and compares resolved dependencies. Cumulative distances and stretch length can invalidate downstream geometry. Compatible material changes update existing components. Explicit invalidation includes both sides of an exact boundary. Preview commit/cancel refresh previewed and changed chunks. Highlight ranges supply primitive data (count, distance base, up to 15 local-distance pairs). SetHighlightRanges converts station endpoints to local 3D distances. The unlit M_Railway_Highlight overlay reads UV2.x on continuous meshes and per-instance float 0 on sleepers and fasteners. Highlighted Nanite instances use their classic fallback for the translucent pass. The overlay is cleared when selection ends. Cook the example material when using this feature. [Selection spanning a seam](Build004_08/RR48-Highlight.png).

Before first generation, the endpoint chord and arc length bound the centreline. A provisional 5 m margin covers the synthetic visuals. Oversized custom assets can exceed it. Actual component bounds replace the estimate after registration. The time limit is checked between actions. Partitioning, scans, hashing, asset resolution, material updates and shrinking the partition can still take time outside it. Each streaming pump advances at most one ready job by one LOD, resource initialization or registration. Initial generation without streaming can also advance other jobs within budget. A single LOD build, instance batch, registration or destruction cannot be preempted. The scheduler permits one action to avoid starvation. No hard frame-time guarantee.

Counters show the last component pumped. Running includes results awaiting application. Pending includes desired dirty chunks. Queue and worker times are samples for the last applied job. GameMs measures the pump. MeshDescription, StaticMesh and Registration are cycle counters. EstimatedBytes assumes 64 bytes per vertex, 12 per triangle and 64 per instance, excluding overhead and worker scratch space. It is not process or GPU residency.

## Standalone results

MSVC x64 Test-TrackCore.ps1 and Test-RenderCore.ps1 passed. Both Python references passed. RR-S-DET-01 and custom mesh replay compare LOD0 mesh and placement bytes against serial results in reverse order with eight threads, repeated jobs and a middle chunk rebuild. All chunks through 1 km and nine selected chunks on each longer route per rail source were compared.

[Standalone samples](Build004_08/standalone.txt) include the 004.7 bed experiment. The 1 km maximum endpoint vector error remains 10.11134 µm. This exceeds the experimental 10 µm vector threshold. The published 15 µm component check and the original short-route check both passed. No tolerance changed.

RenderCore.exe --network generated all chunks across [25 runs](Build004_08/network.csv) with zero failures and 138 warnings in M-LOW and M-MED. Buffer totals include local distance and are cumulative, excluding engine objects. These measurements overlap other development work and cannot establish peak residency or comparative speedups.

| Route (m) | Profile ms | M-MED ms | Profile bytes | M-MED bytes |
|---|---:|---:|---:|---:|
| 100 | 18.007 | 26.027 | 635352 | 1776504 |
| 1000 | 39.931 | 40.761 | 2258808 | 11915544 |
| 10000 | 273.064 | 284.684 | 21337968 | 123154128 |
| 50000 | 1685.058 | 1773.002 | 105532464 | 617858064 |
| 100000 | 2479.768 | 2966.854 | 205718784 | 1225577664 |

The 004.4 high-density cost persists. SYNTH-R60 200 m took 15.235 ms for the profile, 66.139 ms for M-MED and 1033.995 ms for M-STRESS. At 100 km M-STRESS took 50283.200 ms for 561 chunks and generated 16269202500 cumulative bytes.

## UE 5.9 Win64 results

[Final automation results](Build004_08/automation.csv) cover 70 successes including four with warnings and no failures. The warnings include invalid-input fixtures and an Epic telemetry DNS failure during PIE. [Timing and resource samples](Build004_08/measurements.txt) were recorded on a development workstation with an AMD Radeon RX 9070 XT. Standalone benchmarking overlapped this run.

| Gate | Measurement | Result |
|---|---|---|
| PT-06, 10 km in 2 s | 1133.956 ms, 50 chunks, eight job slots, nominal 60 Hz manual ticks | PASS |
| PT-07, 2 ms game-thread work | Three cold jumps peaked at 1.174, 1.279 and 1.342 ms per actor tick. Peak streaming pump during the PIE drive was 1.178 ms | PASS in these samples |
| PT-07, visible within 250 ms | Registration in 85.737–86.498 ms in jump tests. First on-screen observation in 70.297 ms during PIE | PASS in these samples |

The previous peak of 9.324 ms included conversion of all LODs on the game thread. The new job queue orders completed work by current view distance. Finer initial bounds avoid premature activation followed by immediate unloading. The 60 Hz PT-06 probe includes initial regeneration and settling. It exercises the scheduler, without simulating the cost of drawing full frames. The PIE camera moved from 10 m to 1 km at 40 m/s on a 10 km alignment. The probe sampled pending status and GetLastRenderTimeOnScreen for chunk 3 once per automation update. The pump peak excludes initial asset resolution and the subsequent imported rail switch. These observations cannot guarantee a hard deadline on other hardware or routes.

### Behaviour and evidence

- The [sync](Build004_08/RR48-Sync.png) and [async](Build004_08/RR48-Async.png) views at 200 m settled in 91.389 and 34.901 ms. Both held two active chunks and 566768 exclusive static mesh bytes. Window history and asset warmth differ. No general speedup is inferred.
- [10 km route at 5 km](Build004_08/RR48-Long.png), [green active and red inactive boundaries](Build004_08/RR48-Debug.png) with enlarged capture markers, [after moving to 850 m](Build004_08/RR48-Move.png), [after a local 40 mm cant change](Build004_08/RR48-Refresh.png) and [004.7 assembly](Build004_08/RR47-Assembly.png). The 810–890 m edit replaced exactly one of three active chunk components.
- RR-SOAK-48 alternated 120 times between 100 m and 99900 m, switching from ISM to HISM halfway through. One chunk remained at each settled sample. Previous weak component and mesh references were invalid after periodic GC. All eight saved visuals replaced pending work and settled with three LODs. This bounded test does not establish allocator or GPU memory stability over hours.
- RR-FLY-48 switched to the imported rail source in PIE and requested a remote window immediately before teardown. ACTOR-02/03 cover undo, redo, reload and duplication. The highlight readback recorded 63119 pixels with increased red intensity against the same view. The comparison checks visibility, not pixel-exact selection contours.

### Packaging and reproduction

Use a disposable project on the approved build volume. Run the standalone scripts above with MSVC, both Python references, and RenderCore.exe --network. Build RailwaySDKEditor Win64 Development and RailwaySDK Win64 Shipping. Run UnrealEditor-Cmd on Entry with Automation RunTests Railway.+RailwayGPU.Capture+RailwayPIE.Preview and export the JSON report. Use DataValidation on /RailwaySDK/Examples/Track and BuildCookRun Shipping on Entry with the explicit plugin Content/Examples/Track CookDir.

For the bounded smoke test only, copy Scripts/RailwayShippingFixture.cpp to RailwayRendering/Private in the disposable project. Rebuild Shipping and stage the same cook. Launch the staged Shipping binary on Entry with -unattended -nosound -windowed and distinct -userdir paths for -NullRHI and -d3d12. Require exit 0, two generated=OK entries and streaming=OK in Saved/RailwayShippingFixture.txt. The probe checks both cooked sources and transient LOD0 construction, then streams a three-LOD ballast window. D3D12 additionally requires an on-screen mesh timestamp. Remove the fixture, rebuild and repackage before distribution.

The [D3D12](Build004_08/Shipping-d3d12.txt) and [NullRHI](Build004_08/Shipping-NullRHI.txt) probes both passed with exit 0. The earlier uninstrumented benchmark timeout remains inconclusive. The new fixture supplies its own completion signal and is excluded from the regular build. DataValidation finished with zero errors and warnings. After removal of the test fixture the regular Shipping rebuild and BuildCookRun passed. The staged executable matched the clean build by SHA-256. UnrealPak listed 51 example packages including M_Railway_Highlight.

### QA scope

RailwayTrack reviewed distance semantics. RailwayRendering reviewed worker ownership, staged publication and cancellation. RailwayCore and RailwayQA reviewed the smoke test and timing scope. Review prompted a paced PT-06 test and a separate PIE pump peak. The evidence supports owner review of synthetic streaming. **NOT RUN** — multi-hour soak, exhaustive manual LOD inspection, uninstrumented packaged route playthrough and production-route performance. The previous 004.7 precision finding and 004.4 dense-mesh costs remain documented above.
