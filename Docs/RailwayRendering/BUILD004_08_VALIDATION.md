# Build 004.8 streaming validation

Branch feature/build004-08-streaming-async from master 3ba4543 (PR #27). Synthetic fixtures only. No collision, baking, editor plugin, Blueprint API or track physics changes.

## Reproduce in a level

1. Place RailwayTrackPreviewActor at unit scale. Choose Straight10km and DA_SYNTH_TrackVisual_1000_Ballast. Start with both Streaming and Async Generation disabled for synchronous generation. For a cheaper initial check use Straight100m.
2. Enable Streaming and Async Generation. Try load 300 m, unload 450 m, four jobs and a 2 ms budget. Enable Use View Station and change View Station Meters from 200 to 5000 and back, or disable it to follow the viewport/player. Regenerate while jobs are pending.
3. Enable Draw Debug Geometry and Draw Chunk Boundaries. Select the actor or clear Debug Only When Selected. Green means active, yellow pending and red inactive. Check Streaming Status and run "stat RailwayRendering" in a stats-enabled build.
4. Set Update Range Meters inside an active chunk and invoke Invalidate Preview Range. This forces a rebuild without changing the route. Edit the inline source or visual and regenerate for actual data changes.

## Implementation and review

The preview keeps the full RailwayTrack alignment. Each UE task captures shared immutable alignment and compiled visual data plus its range, options and private output. Workers compute all requested LODs and placement. The game thread polls completed tasks and rejects cancelled or stale generations. Cancellation is cooperative. Placement and joins during teardown can delay shutdown. Game worlds preload soft visual dependencies in stages. Editor resolution and fallback loads can block.

The game thread retains canonical station ranges, reconciles hashes and compares resolved dependencies. Cumulative distances and stretch length can invalidate downstream geometry. Compatible material changes update existing components. Explicit invalidation includes both sides of an exact boundary. Preview commit/cancel refresh previewed and changed chunks. Highlight ranges supply primitive data (count, distance base, up to 15 station-offset pairs). A consuming highlight shader, UV2 and per-instance selection are outstanding.

Distance ordering uses conservative local bounds before first generation and component bounds afterwards. The time limit is checked between actions. Partitioning, scans, hashing, asset resolution, material updates and shrinking the partition can still take time outside it. One MeshDescription conversion, static mesh build, instance batch, registration or destruction cannot be preempted. The scheduler permits one action to avoid starvation. No hard frame-time guarantee.

Counters show the last component pumped. Running includes results awaiting application. Pending includes desired dirty chunks. Queue and worker times are samples for the last applied job. GameMs measures the pump. MeshDescription, StaticMesh and Registration are cycle counters. EstimatedBytes assumes 64 bytes per vertex, 12 per triangle and 64 per instance, excluding overhead and worker scratch space. It is not process or GPU residency.

## Standalone results

MSVC x64 Test-TrackCore.ps1 and Test-RenderCore.ps1 passed. Both Python references passed. RR-S-DET-01 and custom mesh replay compare LOD0 mesh and placement bytes against serial results in reverse order with eight threads, repeated jobs and a middle chunk rebuild. All chunks through 1 km and nine selected chunks on each longer route per rail source were compared.

RenderCore.exe --network generated all chunks across [25 runs](Build004_08/network.csv) with zero failures and 138 warnings in M-LOW and M-MED. The table gives wall milliseconds and aggregate generated buffer bytes. These runs do not measure Unreal streaming or peak resident memory.

| Route | Profile ms | M-MED ms | Profile bytes | M-MED bytes |
|---|---:|---:|---:|---:|
| 100 m | 17.111 | 28.508 | 600824 | 1691672 |
| 1 km | 39.728 | 52.149 | 2136024 | 11329304 |
| 10 km | 288.190 | 336.836 | 20178064 | 117113104 |
| 50 km | 1430.731 | 1687.258 | 99795792 | 587559312 |
| 100 km | 2971.360 | 3186.701 | 194535552 | 1165433632 |

The 004.4 high-density cost persists. SYNTH-R60 200 m took 15.889 ms profile, 58.348 ms M-MED and 671.829 ms M-STRESS. At 100 km M-STRESS took 47986.868 ms for 561 chunks and generated 15497323300 cumulative bytes.

## UE 5.9 Win64 results and decision

**NO-GO for merge.** PT-07 missed the frame budget on both runs. The automation pass checks functional completion. The timings are evaluated separately.

Development Editor and Shipping builds passed. DataValidation on /RailwaySDK/Examples/Track returned zero errors and warnings. Both automation runs passed 68/68 including ACTOR-02/03, partial updates, 100 km jumps and regeneration, PIE and GPU capture. [Final automation results](Build004_08/automation.csv) and [timing samples](Build004_08/measurements.txt). The second pass added editor-only capture instrumentation.

- PT-06 passed on the 10 km synthetic ballast visual with eight job slots. Initial generation took 556.111 and 954.611 ms against 2000 ms. No CPU affinity was enforced.
- PT-07 failed. Three jumps in the final run registered the target after 93.238–95.201 ms with peak actor ticks of 7.987–9.324 ms against 2 ms. The earlier run recorded 68.862–71.947 ms and 6.878–7.463 ms. Registration alone cannot verify the 250 ms visible-frame goal. The workstation also had an open editor and the first run overlapped cooking. These are development samples.
- The [sync](Build004_08/RR48-Sync.png) and [async](Build004_08/RR48-Async.png) views at 200 m settled in 86.226 and 27.138 ms with three and two active chunks respectively. Different previous windows and warm assets prevent a speedup claim. Exclusive generated static mesh resource sizes at sampled windows ranged from 566768 to 1371324 bytes.
- [10 km route at 5 km](Build004_08/RR48-Long.png), [active green and inactive red boundaries](Build004_08/RR48-Debug.png) with enlarged capture markers, [after moving to 850 m](Build004_08/RR48-Move.png), [after a local 40 mm cant change](Build004_08/RR48-Refresh.png) and [004.7 assembly](Build004_08/RR47-Assembly.png). The 810–890 m edit replaced exactly one of three active chunk components.
- BuildCookRun Shipping on Entry with explicit example CookDir passed. UnrealPak listed 50 track packages in the staged container. The hidden packaged GPU Entry smoke with -benchmark -benchmarkseconds=5 -fps=30 failed to exit in 60 seconds. The isolated test was stopped. Rendering and clean shutdown in Shipping remain unverified.

RailwayRendering reviewed cancellation and the soft budget. RailwayTrack reviewed alignment retention and override semantics. RailwayCore and RailwayQA shared a reviewer who checked worker isolation, diagnostics and failure recovery. Fixes addressed stale failed chunks and diagnostic accumulation. Additional risks include game-thread stalls at teardown, conservative first loads, and mixing direct native preview overrides with actor-authored inputs. Keep these ownership paths separate until override arbitration has coverage.

**NOT RUN** — controlled 40 m/s visible-frame fly-through, extended memory/leak soak, async soft-loading during PIE level transitions, full visual swap matrix during concurrent jobs, continuous LOD switching inspection, repeated 004.7 experimental 10 µm bed vector check, and packaged NullRHI retry. The earlier 600 m vector discrepancy remains open. No tolerances changed. Follow up with frame traces around registration and mesh building, repeated PIE teardown under load and an instrumented packaged route map.

Reproduce using the standalone scripts above, both Python scripts in Reference and the [004.7 build and automation commands](BUILD004_07_VALIDATION.md). Run Automation RunTests Railway.+RailwayGPU.Capture+RailwayPIE.Preview in a disposable editor project on Entry and inspect Saved/RailwayGPU. Use the same explicit example cook directory.
