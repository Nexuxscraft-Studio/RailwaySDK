# Build 004.6 — Trackbed generation

The feature branch starts at d52f056, including the installed-width correction from PR #24. The existing Trackbed reference selects an open section. Its shape defines the construction type. An empty reference disables it. No asset migration, new collision, automatic scaling or height correction is involved.

## Synthetic authoring examples

All dimensions below are synthetic metres for the test meshes only. In the isolated fixture, assign a bed to SYNTH_Procedural or SYNTH_Custom under /Game/Railway/Test. Each uses the existing 0.15 m high sleeper, SleeperBottom datum and engine fallback materials. The toes extend outwards by 1.6 times the drop. The central strip is Track anchored and the toes are Level anchored.

| Asset | Left shoulder extent | Right shoulder extent | Embedment | Drop |
| --- | ---: | ---: | ---: | ---: |
| SYNTH_Ballast | 1.50 | 1.50 | 0.075 | 0.50 |
| SYNTH_Flat | 1.35 | 1.35 | 0.035 | 0.22 |
| SYNTH_Slab | 1.30 | 1.30 | 0 | no toes |
| SYNTH_Asymmetric | 1.25 | 1.80 | 0.060 | 0.45 |

SYNTH_NoBed is a visual with the trackbed reference unset. The slab represents the top face only. Both rail sources supply installed seat depth. Placement checks at alignment breaks project the top surface into the sleeper frame at both foot centres and compare the two bottom corners with the formation interpolated between level points. The preview reports the first affected station. These checks use nominal dimensions and cannot certify arbitrary imported mesh anchors or local protrusions.

## Reproduction

Follow the isolated [004.5 fixture procedure](BUILD004_05_VALIDATION.md#reproduction-in-a-fresh-disposable-project-copy), including the editor-only copy of Scripts/RailwayImportFixture.cpp before compiling. Run Build.bat with RailwaySDKEditor Win64 Development and RailwaySDK Win64 Shipping, passing the absolute project file via -Project. Run both Python rendering references, Test-TrackCore.ps1 and Test-RenderCore.ps1 from an x64 MSVC shell. Run Test-RailwayCore.ps1 -IncludeRendering, then Test-RenderGPU.ps1 -ImportInstances and Test-RenderGPU.ps1 -Instances with -Editor pointing to UnrealEditor-Cmd.exe. The latter saves BED-*.png alongside the automation report.

## Validation on 2026-12-20

| Check | Result |
| --- | --- |
| Python rendering and imported mesh references | Both passed |
| MSVC x64 C++20 TrackCore and RenderCore | Passed, including invalid profiles, repeated generation, optional channels, region slots and UV phase |
| RR-S-BED-01 to 03 | Passed. Sleeper datum within 1e-12 m, recovered axes within 1e-15, reconstructed float chunk endpoints within 1e-5 m. The float test does not establish 1e-12 m accuracy for emitted vertices. |
| RR-S-BED-04 | Synthetic formation warning at 70 m for both Centerline and LowRail pivots |
| UE 5.9 Win64 Development Editor and Shipping | Both compiled and linked. Packaged Shipping runtime not run. |
| Railway automation | 63/63 passed. Three negative tests logged warnings. RR-UE-BED-01 checks visibility, material slots, regeneration and NoCollision. |
| Fixture import | Passed for both rail sources on straight, curve and grade/cant. Two glTF warnings for unassigned placeholder materials on rail and sleeper. |
| RR-GPU-01 and RR-UE-PIE-01 | Both passed without warnings on Radeon RX 9070 XT |
| RR-VIS-01 | Visual pass. Opposite high rails on the positive and negative cant views. No visible opening across the multi-chunk run. |

The initial compile caught an invalid fixture field and a first-include issue. An incremental run crashed in profile import after a source sync during compilation. Recompiling all rendering translation units from a single snapshot and repeating the full suite passed. Rebuild consumers of the changed native structs together.

### GPU evidence

Original captures and logs are delivered separately from the repository. The seven new views use the synthetic procedural visual. The existing imported views also use the synthetic bed.

| PNG under RailwayGPU | Observation |
| --- | --- |
| BED-RailHeight | Sleeper sides emerge from the plateau, with fasteners visible at the rail foot. |
| BED-Section | Orthographic, tilted down 3.9 degrees to expose the open contour and both slopes. |
| BED-Curve | Canted SYNTH-R60 arc with track-attached shoulders. |
| BED-MultiChunk | 290 m route crossing the 200 m chunk boundary. |
| BED-MetreLeft-StandardRight | 1.000 m on the left and 1.435 m on the right, with the same authored bed. |
| BED-CantPositive and BED-CantNegative | GradeAndCant at 58 m and 235 m. |

### QA disposition

GO WITH CONDITIONS for owner review. Independent RailwayQA review found no blocking issue. Its narrow-section finding led to an additional missing-support warning. Geometry review corrected mixed-anchor diagonal sampling and paired strip prediction. The synthetic variant assets were generated on import. The full GPU sequence used classic ballast only. This is a geometric and visual check with placeholder materials. The Build 004.4 imported mesh performance limitations and 004.5 instance finalization costs remain open. No terrain, collision, production material or streaming changes.
