# Build 004.7 – Materials, UVs and LOD

**GO-WITH-CONDITIONS for owner review.** Draft PR #27 against master. No merge. See the [editor guide and eight exact visual names](TRACK_EXAMPLES.md). All comparisons use synthetic inputs. They establish no production railway dimensions.

## Content inventory

Paths below are relative to `/RailwaySDK/Examples/Track/`. [Cooked.csv](Build004_07/Cooked.csv) lists every staged package with its IoStore hash.

| Directory | Assets |
|---|---|
| Materials | M_Railway_Rail, M_Railway_Sleeper, M_Railway_Fastener, M_Railway_Ballast, M_Railway_Slab |
| Materials | MI_SYNTH_47_Polished, MI_SYNTH_47_Rust, MI_SYNTH_47_Timber, MI_SYNTH_47_Concrete, MI_SYNTH_47_Clip, MI_SYNTH_47_Grey, MI_SYNTH_47_Brown, MI_SYNTH_47_Slab |
| Materials | M_Railway_DebugUV, M_Railway_DebugRegions |
| Textures | T_SYNTH_Steel_D, T_SYNTH_Steel_N, T_SYNTH_Wood_D, T_SYNTH_Wood_N, T_SYNTH_Concrete_D, T_SYNTH_Concrete_N, T_SYNTH_Stone_D, T_SYNTH_Stone_N |
| Rails | DA_SYNTH_Profile, DA_SYNTH_Converted |
| Sleepers | DA_SYNTH_Sleeper, DA_SYNTH_Concrete |
| Fasteners | DA_SYNTH_Clip |
| Trackbeds | DA_SYNTH_Ballast, DA_SYNTH_Brown, DA_SYNTH_Slab |

[Texture generator](../../Scripts/GenerateTrackTextures.py) uses the Python standard library, seed 470, periodic noise and nearest-cell distances. Run in an empty scratch directory to produce the original eight 256 × 256 TGA files. D is sRGB colour and N is a tangent-space normal map. Machine-specific reimport metadata was removed. Use explicit reimport to replace a map. No new external textures, licensed packs or third-party models were used. Existing mesh provenance and original import materials are listed in the [004.6 inventory](TRACK_EXAMPLES.md).

The five surface graphs expose Surface, Normal, Scale, Tint, AO, Dirt, Roughness and Metallic. Only the rail graph adds Oxide, Rust and Wear. Wear reduces roughness on the UV1 region-zero band. Leave Wear at zero for arbitrary author UV1. The profile uses RunningBand, Steel, Web and Foot. The converted example inherits its single-slot topology and applies the rusty instance. Concrete reuses the synthetic sleeper shape. Imported multi-slot fasteners keep Guide and Zinc while TemperedSteel receives the clip instance.

## Validation

| Check | Result and scope |
|---|---|
| Standalone MSVC and Python | PASS. TrackCore zero failures. RenderCore passed including RR-S-MESH-04 and RR-S-LOD-02. Both Python rendering references passed. |
| UE 5.9 Win64 builds | Development Editor and Shipping succeeded. The isolated final copy contains no instrumentation modules. |
| [Automation](Build004_07/Automation.csv) | 65/65 including 63 Railway tests, RR-GPU-01 and RR-UE-PIE-01. Three tests logged expected warnings for rejected imports, invalid actor scale and missing profile. The editor stdout also printed two generic Condition failed messages before automation started. They are outside the 65 reported test results. |
| DataValidation | PASS. 50 example packages, 16 SDK definitions, zero commandlet errors or warnings. |
| Cook and package | PASS. BuildCookRun Win64 Shipping with the example directory explicitly cooked. UnrealPak -List on the staged .utoc contained all 50 .uasset paths including eight textures, eight new instances and eight visuals. No claim that an unreferenced plugin directory is auto-cooked by consumer projects. |
| Packaged runtime | Inconclusive. A NullRHI Entry-map smoke process started and did not terminate on its benchmark timer. The test process was stopped. Rendering a track in the packaged executable was NOT RUN. |
| RR-VIS-04 | Forced levels, adjacent LOD0/2 and automatic distance probes passed for the synthetic profile. No open crack seen at the captured interface. Continuous camera travel across every switch and arbitrary imported art NOT RUN. |
| RR-VIS-05 | Both rail sides checked against RailwayTrack 3D reference distance and perimeter at every sampled ring over 1 km, five chunks and 2.75 m × 0.375 m tiles. GPU UV readbacks on the 1 km preset before and after regeneration had 0/1,440,000 pixels changing by more than four R or G codes. The first cold debug capture failed. Final UV captures prime the proxy and disable postprocessing and AA for the phase comparison. |

**Additional precision finding.** Applying the short-route 10 µm Euclidean bed check to the extended kilometre fixture failed at station 600 m with 10.11134 µm. The measured local X and Y were about 141.68 and 140.88 m. The existing short-route assertion is unchanged. The new long test logs the maximum vector error and checks the [documented component bound](MATHEMATICS.md) of 15 µm for default chunk extents. That check passed. A stricter 10 µm vector guarantee on all routes remains unproven.

## GPU evidence

Original UE scene-capture outputs at 1600 × 900. No image retouching. The older screenshot is from the prior build using the same example camera.

| Scenario | Evidence |
|---|---|
| Assembly and rail | [Assembly](Build004_07/RR47-Assembly.png), [running band and web](Build004_07/RR47-Head.png), [regions](Build004_07/RR47-Regions.png) |
| Sleepers | [Timber, brown ballast](Build004_07/DA_SYNTH_TrackVisual_1000_Ballast_Wood.png), [concrete, grey ballast](Build004_07/DA_SYNTH_TrackVisual_1435_Ballast_Concrete.png) |
| Imported rails | [1000 mm](Build004_07/DA_SYNTH_TrackVisual_1000_CustomRail.png), [1435 mm](Build004_07/DA_SYNTH_TrackVisual_1435_CustomRail.png) |
| Other assemblies | [Slab](Build004_07/DA_SYNTH_TrackVisual_1435_Slab.png), [no bed](Build004_07/DA_SYNTH_TrackVisual_1000_NoBed.png), [1435 mm](Build004_07/DA_SYNTH_TrackVisual_1435_Ballast.png) |
| Alignment | [Cant](Build004_07/RR47-Cant.png), [multiple chunks](Build004_07/RR47-Chunks.png) |
| Detail | [LOD0](Build004_07/RR47-LOD0.png), [LOD1](Build004_07/RR47-LOD1.png), [LOD2](Build004_07/RR47-LOD2.png), [neighbours](Build004_07/RR47-Mixed.png) |
| UV | [15 m](Build004_07/RR47-UV-Start.png), [200 m](Build004_07/RR47-UV.png), [repeat](Build004_07/RR47-UV-Repeat.png), [985 m](Build004_07/RR47-UV-End.png) |
| Comparison | [004.6 placeholder](TrackExamples/DA_SYNTH_TrackVisual_1000_Ballast.png), [004.7](Build004_07/DA_SYNTH_TrackVisual_1000_Ballast.png) |

## Performance

Ryzen 7 5700X, Radeon RX 9070 XT, UE 5.9 Windows Editor. [Full mesh table](Build004_07/Mesh.csv) includes all eight 100 m examples. Geometry counts cover the generated first chunk including its bed. ISM/HISM assets are separate. Bytes are exclusive mesh resources across all LODs. Timings are individual full Regenerate calls including synchronous loads, placement and finalization. They are repeated per level in the raw table and must not be summed.

| 1000 mm example | LOD0 vertices / triangles | LOD1 | LOD2 | Slots | Bytes | Regenerate |
|---|---|---|---|---|---|---|
| Profile | 932 / 966 | 520 / 482 | 298 / 256 | 6 | 175,360 | 123.312 ms |
| Import | 11,284 / 4,870 | 10,480 / 4,066 | 9,950 / 3,536 | 3 | 2,871,832 | 55.522 ms |

The 1435 mm profile with shared resources regenerated in 6.126 ms. First-use cost and imported rail memory remain material risks. The four named profile slots add two sections compared with the earlier two-region profile. Multiple definitions with identical fastener overrides can still split batches. No existing budget or mathematical tolerance was increased.

[Frame probe](Build004_07/FrameProbe.txt) measures whole-editor RHI counters over 60 frames after 30 warmup frames per phase. On the same geometry, 004.6 material overrides at LOD0 averaged 1.141 ms, new LOD0 1.169 ms and new LOD2 1.186 ms. Each averaged 219 draw calls. This small scene shows no reliable GPU-time reduction. Editor overhead, background work and shader warmup affect the result. The probe compares materials on the new geometry, not separate engine builds. With instances hidden, automatic views at 120, 450 and 3500 m reported 3800, 2832 and 2380 primitives. Forced references were 3800, 2832 and 2385.07. These include unrelated editor draws.

## Reproduction and QA

Use a disposable project on the approved build volume. Run Scripts/Test-TrackCore.ps1 and Scripts/Test-RenderCore.ps1 in an x64 MSVC session. Run both scripts under Docs/RailwayRendering/Reference using Python 3. Build RailwaySDKEditor Win64 Development and RailwaySDK Win64 Shipping. Run UnrealEditor-Cmd on /Engine/Maps/Entry with `-ExecCmds="Automation RunTests Railway.+RailwayGPU.Capture+RailwayPIE.Preview;Quit" -TestExit="Automation Test Queue Empty"` with a real GPU. Run a separate `-run=DataValidation -AssetPaths=/RailwaySDK/Examples/Track`. Package the Entry map with BuildCookRun and `-CookDir=<project>/Plugins/RailwaySDK/Content/Examples/Track -cook -stage -pak -package`. Inspect the staged IoStore container with UnrealPak -List.

For the optional performance run only, copy [RailwayFrameProbe.cpp](../../Scripts/RailwayFrameProbe.cpp) into the disposable RailwayRendering/Private/Tests directory and add RHI and RenderCore to its editor-only private dependencies. Build the editor and run RailwayProbe.Frames with a real GPU. The distributed runtime module has no new dependency.

RailwayRendering and RailwayTrack reviews identified slot coverage, shifted profile starts, hard-edge attributes and differing imported surfaces. The implementation now checks slots across levels, aligns the perimeter seam, joins matching strip ends using their incoming vertices and rejects uncertified imported geometry. [Imported LOD restrictions](CUSTOM_RAIL_MESH_AUTHORING.md) remain conservative. The included import has one source model. Its generated levels reduce subdivision. The standalone prism fixture also exercises a separate lower-density source. No automatic import decimation, new Nanite backend, streaming or asynchronous generation was introduced.

RailwayQA recommended conditional review. Conditions are the documented precision finding, continuous visual inspection at switch distances, imported art coverage, packaged runtime evidence and outstanding performance debt. The isolated first editor crash and cold UV comparison were not reproduced by the clean final build. No release sign-off is implied.
