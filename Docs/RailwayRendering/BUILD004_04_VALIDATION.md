# Build 004.4 validation

**Decision — NO-GO for production release.** Both geometry sources work in the isolated UE 5.9 project and packaged runtime. The curved-chunk performance targets were missed. The full acceptance matrix remains open. See [review](REVIEWS/BUILD004_04_REVIEW.md) and [editor workflow](EDITOR_QUICKSTART.md).

## Scope and evidence

All geometry, routes, grades, material slots and gauges used here are synthetic. Base master 4b34efb includes PRs #20 and #21. The owner approved RR-O12 and RR-O17 through O24 and a single PR. Production Blueprint additions are deferred.

| Check | Result |
|---|---|
| Python rendering_reference.py | PASS, 35 explicit checks |
| Python custom_mesh_reference.py | PASS, 49 explicit PASS records and an overall success line. The documented count of 50 individual checks was not reproduced. Dense reference error 0.917 mm. |
| Standalone MSVC C++20 TrackCore | PASS, zero failures |
| Standalone MSVC C++20 RenderCore | PASS, existing profile, gauge, sampling and import checks plus synthetic production and converted mesh cases |
| Numerical checks | Maximum custom edge midpoint error 0.920268 mm on SYNTH-R60. Dense sampler maxima 0.989969, 0.990665 and 0.989485 mm. Tapered normal helper vs central differences 1.381e-8 degrees. Different sample sets preclude direct equivalence to the Python result. |
| Unreal Engine 5.9 Win64 Development Editor and Shipping | PASS |
| Unreal automation, English culture | 61/61 PASS including Core 5, Definitions 10, Track 38 and Rendering 8. Conversion includes mirrored winding, three UVs, unavailable LOD, stale data, undo/redo and a source with Nanite enabled. |
| Isolated glTF import | PASS. Interchange imported the 200 × 10 × 10 cm open synthetic segment. No source material assigned, default surface used. Detect, convert, validate, save and switch actors on Straight100m, Curve1km and GradeAndCant. Later editor process reloaded the assets. |
| GPU and PIE | PASS, RailwayGPU.Capture.RR-GPU-01 and RailwayPIE.Preview.RR-UE-PIE-01. Eight additional 1600 × 900 images at 1000 mm gauge cover both sources, cant, both seams and a direct comparison. The readback test checks nonempty frames. It does not measure seam error. |
| Packaged Win64 Shipping | PASS. A test-only startup hook loads cooked visual assets and builds actual transient static meshes on a 250 m straight including a 50 m final chunk. Procedural 1488 + 480 vertices, imported 19232 + 5600. Compiled format 1 contains 96 source wedges, 96 indices, one section and a 2 m segment. The hook requests exit with status 0 after both pass. |

An earlier incremental build crashed in BuildChunkMesh after a shared struct layout changed during concurrent development. Recompiling the dependent modules and repeating import and automation resolved the crash. The original editor was not modified. The connected MCP instance belonged to a different project copy. Isolated tests used Unreal automation.

## Performance

Single-worker MSVC /O2 /fp:precise, both rails in the first 200 m SYNTH-R60 chunk, median of three complete standalone runs. Payload is the sum of populated output arrays and section records, excluding capacities, temporary allocations and UE objects. Timings vary with machine load.

| Source | ms | Vertices | Triangles | Payload bytes |
|---|---:|---:|---:|---:|
| Procedural | 14.747 | 14928 | 16988 | 1039848 |
| M-LOW | 14.108 | 11488 | 9948 | 900572 |
| M-MED | 45.288 | 41056 | 39804 | 3269480 |
| M-HIGH | 267.262 | 252288 | 262140 | 20301276 |
| M-STRESS | 553.736 | 464400 | 499996 | 37579188 |

PT-CM-01 (10 ms) and PT-CM-02 (40 ms) missed. The procedural rail-only measurement also exceeds the 3 ms rail-plus-bed target. Owner decision requested on scheduling a focused performance pass or explicitly deferring these targets. No tolerance changes were made.

The network run dispatched independent chunks on eight workers. The table records wall milliseconds for initial generation including partitioning, one run under variable load. Each cell gives milliseconds / chunk count. The CSV retained with the local evidence also reports total vertices, triangles, cumulative buffer bytes, per-chunk statistics and warning counts.

| Route | Procedural | M-LOW | M-MED | M-HIGH | M-STRESS |
|---|---:|---:|---:|---:|---:|
| 100 m | 23.973 / 1 | 11.745 / 1 | 37.653 / 1 | 239.358 / 1 | 441.414 / 1 |
| 1000 m | 47.827 / 5 | 18.975 / 5 | 60.629 / 5 | 435.617 / 5 | 889.728 / 5 |
| 10000 m | 291.613 / 50 | 113.394 / 50 | 427.274 / 50 | 3054.108 / 50 | 7212.908 / 56 |
| 50000 m | 2424.911 / 250 | 814.224 / 250 | 2452.638 / 250 | 16128.610 / 250 | 23965.108 / 283 |
| 100000 m | 2449.127 / 500 | 968.723 / 500 | 2880.093 / 500 | 21611.032 / 500 | 46836.844 / 561 |

All 25 combinations completed with zero rejected chunks. M-LOW and M-MED each produced 1, 0, 6, 21 and 41 warnings in ascending route length. The network run counted warnings without preserving each issue code. It establishes throughput and completion, not a proof of compliance on every triangle. The measurements preceded a normal-helper extraction and optional debug-cut collection. The final standalone regression includes those changes.

## Reproduction in a disposable copy

1. From an x64 MSVC developer shell run both Python files in Docs/RailwayRendering/Reference, then Scripts/Test-TrackCore.ps1, Scripts/Test-RenderCore.ps1 and Scripts/Test-RenderCore.ps1 -Network.
2. Run `python -B Scripts/GenerateSyntheticRail.py .` once. Copy Scripts/RailwayImportFixture.cpp to RailwayRenderingEditor/Private and Scripts/RailwayShippingFixture.cpp to RailwayRendering/Private in this copy only. The second fixture **exits the packaged executable** after the check. Neither fixture belongs in normal plugin builds.
3. Build RailwaySDKEditor Win64 Development with UE 5.9 and -NoHotReloadFromIDE. Run the editor against the disposable project with -culture=en -unattended -RailwayIsolatedFixture and `-ExecCmds="Automation RunTests RailwayFixture.Import;Quit"`. The fixture expects an empty test directory. Then run Scripts/Test-RailwayCore.ps1 with -IncludeRendering and the editor path. In a separate GPU-enabled process run RailwayGPU.Capture+RailwayPIE.Preview with the fixture flag. Read Saved/RailwayGPU.
4. In the copy only, set GameDefaultMap to /Engine/Maps/Entry and exclude /Game/Railway/Test/Import via DirectoriesToNeverCook. Build RailwaySDK Win64 Shipping. Run RunUAT BuildCookRun with the project path, -platform=Win64 -clientconfig=Shipping -skipbuildeditor -cook -map=/Engine/Maps/Entry -CookDir pointing to Content/Railway/Test, -stage -pak -archive and an isolated archive directory. Launch the archived RailwaySDK-Win64-Shipping.exe. Check the exit status and Saved/RailwayShippingFixture.txt.
5. The first cook with the entire fixture directory included the imported static mesh. With the exclusion, the cooked AssetRegistry.bin contained the four SYNTH definition names and neither the Import directory nor SYNTH_RailA. The Shipping test passed again. This verifies the explicit exclusion case. Automatic exclusion for arbitrary host cook rules is not established.

## Remaining acceptance gaps

- **NOT RUN** as a complete matrix — individual RR-S-CM analytic position, seam permutations, every invalid converter diagnostic, all warning thresholds, isolated material/UV roundtrip through GPU, per-asset reimport and live refresh combinations. Tight radii 0.45 and 0.9 m exceed RailwayTrack's curvature sanity bound. The standalone test uses the analytic stretch values in the production predicate, not an end-to-end alignment at those radii.
- **NOT RUN** — per-plane inversion counts, peak allocator memory, conversion timing at 10000 source vertices, renderer finalization percentiles, incremental and streaming workloads, and a packaged GPU readback. The packaged smoke test generates renderable meshes. The captured images and PIE evidence are from the editor.
- The two mesh sources share RailwayTrack sampling, chunk ranges, output buffers, component and backend. The implementation uses native sampling helpers directly. A separate polymorphic IFrameSource was not introduced. To avoid a float-degenerate sliver, an optional cut within 0.05 times minimum spacing of a piece boundary may be omitted if the grade is continuous. The source-plane snap and the 1 mm acceptance threshold remain unchanged. Review this rule before release.
