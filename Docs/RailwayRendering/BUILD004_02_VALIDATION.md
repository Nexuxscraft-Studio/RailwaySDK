# Build 004.2 — Rendering foundation

[Editor quickstart](EDITOR_QUICKSTART.md) · [Review register](REVIEWS/BUILD004_02_REVIEW.md)

## Delivered scope

RailwayRendering is a runtime plugin module. Public/RenderGeometry exposes DeriveGaugeParams, SampleRenderStations, PartitionAlignment and BuildChunkMesh. Their implementations use the public RailwayTrack alignment, one-sided frames, rail queries, SampleStations breakpoints and station-to-distance conversion. Public/RenderUnreal provides the mesh adapter, URailwayTrackRenderComponent and ARailwayTrackPreviewActor. Private/Tests contains editor automation. No production visual assets are required.

The component takes an immutable alignment through SetAlignment and builds synchronously through RequestRebuild(Immediate). GetState, GetLastReport, GetLastError, GetGenerationId and GetChunks expose diagnostics. The actor owns the reflected input. Generated components and meshes have transient, duplicate-transient and text-export-transient flags. They are excluded from transactions. The preview has one chunk, one LOD, the default surface material, two open-ended boxes and no collision. The adapter requests centimetres before the float cast. The chunk origin stays in metres until component placement. The fast path uses full-precision UV storage.

## Specification choices

- The concrete FLodTolerance fields in API §3.4 take precedence over the earlier shorthand. Geometry uses radians, the Details panel uses degrees. The temporary reflected sampling settings live in RailwayRendering to keep RailwayDefinitions unchanged.
- For SYNTH_RailBox the inner faces are at ±G/2. Width is e − G, depth max(0.15 m, d_G). A width below numerical resolution uses a synthetic 65 mm placeholder and reports the discrepancy. RR-D13 uses gauge points and running references separately.
- SynthR60 follows the Python fixture. Curve1km uses 200 / 100 / 400 / 100 / 200 m with R = 400 m. GradeAndCant uses a 300 m straight, grades ±3%, two 60 m vertical curves and cant ±65 mm. These synthetic values fill gaps in the shape-only definitions. The gauge variants and override use e = G + 65 mm, d_G = 14 mm.
- RR-O13 satisfied on this RailwayTrack version. RR-O16 closed. Production profile anchoring and validation move to 004.3. Multi-chunk precision, batching and incremental updates remain future work.

## Reproduction

Run in x64 MSVC developer PowerShell at the repository root. Set UE to the installed engine root. Use an isolated copy because the editor tests create temporary maps and invoke editor transactions. Both runners choose separate loopback ports and use English.

```powershell
./Scripts/Test-TrackCore.ps1
./Scripts/Test-RenderCore.ps1
python -B Docs/RailwayRendering/Reference/rendering_reference.py
$Project = (Resolve-Path RailwaySDK.uproject).Path
$Build = "$UE/Engine/Build/BatchFiles/Build.bat"
$Editor = "$UE/Engine/Binaries/Win64/UnrealEditor-Cmd.exe"
& $Build RailwaySDKEditor Win64 Development "-Project=$Project" -WaitMutex
& $Build RailwaySDK Win64 Shipping "-Project=$Project" -WaitMutex
./Scripts/Test-RailwayCore.ps1 -Editor $Editor -IncludeRendering
./Scripts/Test-RenderGPU.ps1 -Editor $Editor
```

## Evidence

- Standalone MSVC C++20 /O2 /W4 /WX /fp:precise, boundary scan and RailwayTrack regression passed. RR-S-GAUGE-01 covers four gauges, both pivots, 9.9e6 m displacement and contradictory host data. RR-S-PLACE-01 checks the gauge face in double precision at 1e-9 m before float conversion. Separate checks cover float storage, index bounds, winding and nonzero triangle area.
- RR-S-SAMPLE-01/02/03 passed including exact boundaries, repeated sampling, invalid parameters, a forced depth warning, crest, sag and a grade break with curvature and cant gradient jumps. Dense checks use 15 interior samples per interval. Maxima were 0.989969353, 0.990664655 and 0.989484966 mm respectively against 1 mm.
- Python reference passed all checks. For an identical comparison use synthetic_alignment(), four Track points (w = ±2 m, z = 0 or −0.5 m), sample_range over [0,290] with 0.001 m, one degree, 8 m and 0.05 m, then dense_error. Both implementations returned 273 stations and 0.989969353 mm. The reference script’s default 274 stations use a different section including the bed.
- Development and Shipping RailwayRendering.Shared.rsp contain /fp:precise and the corresponding Extrusion.cpp.obj.rsp files contain /std:c++20.
- UE 5.9 Win64 RailwaySDKEditor Development and RailwaySDK Shipping compiled and linked in a separate project copy. Packaged Shipping runtime **NOT RUN**. The engine fast builder enables section collision internally. The adapter limits collision to the empty simple shape and the component disables collision and overlaps.
- The automation runner verifies all five new Railway.Rendering tests explicitly. The two RHI-dependent tests run separately to avoid rendering through NullRHI. The GPU runner writes 1600 × 900 PNGs to Saved/RailwayGPU. Use the same camera station for SynthR60 and Overlay to compare the meshes and the RailwayTrack debug drawing.
- Final NullRHI suite passed 57/57 including 52 existing tests, RR-UE-MODULE-01, ACTOR-01/02/03 and MESH-01. Verified placeable class, first tick, preset changes, generation deduplication, invalid scale, undo/redo, map save/reload, duplicate, text copy/paste, flags, bounds and component release. A separate D3D12 run passed RR-UE-PIE-01 and RR-GPU-01 on AMD Radeon RX 9070 XT. The GPU-only fixture uses a separate capture component and a directional light in the empty test world. Earlier unlit black frames failed the pixel assertion. The final five captures show two continuous rails in the foreground with no visible flips. The SynthR60 centreline follows the gap between the rails. Distant subpixel edges alias. Numerical placement and triangle tests supplement the visual check.
- MCP discovery succeeded on an isolated port. Native automation performed the actual editor operations. Manual drag from Place Actors, Details panel screenshot and packaged runtime **NOT RUN**.
