# Build 003.10 validation

Draft for owner review. PR #15 merged 68b127e into 3cf9a70 with identical trees. The previous BUILDLOG entry records the compiler, T-UE tests, QA, GPU and symbol evidence. Its local d0e3ab6f report confirms 52 successful and zero failed tests. The following runs used an isolated worktree on Windows x64.

## Functional evidence

- In an x64 MSVC developer shell run Scripts/Test-TrackCore.ps1. C++20 /O2 /W4 /WX /fp:precise passed with zero failures. The shared fixtures include tiny curvature, distant origins and ULP bounds, knot samples, invalid fields, orthonormal frames, one-sided limits, compensated chains, inverse distances and ambiguous projections. The scan covers shared headers and common Unreal tokens. The separate public translation unit checks that storage records are incomplete. Token scanning cannot prove every possible dependency absent.
- Run python Docs/RailwayTrack/Reference/track_reference.py. The independent 56,250 m chain ended with 4.306e-11 m and 1.776e-14 rad errors. H10 maximum GL8 position error over 41 points was 8.56e-14 m. These are Python measurements. C++ compares against the committed fixtures. No tolerance changed.
- Build.bat RailwaySDKEditor Win64 Development and RailwaySDK Win64 Shipping with -Project=<absolute uproject> -WaitMutex -NoHotReloadFromIDE succeeded on UE 5.9. Scripts/Test-TrackShipping.ps1 confirmed /fp:precise in both module responses and DrawTrackDebug only in Editor objects. Rebuild cleanly before checking symbols to avoid stale objects.
- [J1 GPU procedure](EDITOR_QUICKSTART.md) passed on Radeon RX 9070 XT. Visual inspection of the 3200 × 1100 PNG confirmed two white rails, cyan straights, magenta transitions, yellow arc, frame markers and projection line. A separate English offscreen editor on port 61534 used LevelEditorSubsystem to request play, observe IsInPlayInEditor and request end play. Both transitions succeeded. This checked the host lifecycle. J1 draws in a transient preview world.
- The first automation run on port 55253 stopped with exit 3 in the new schema test. A raw FMemoryWriter cannot handle FSoftObjectPtr. The corrected test uses FObjectAndNameAsStringProxyArchive for reflected save/load. There is no dedicated geometry asset to cycle through the package loader (O-01). No claim of asset GC or external reference resolution coverage.

The rebuilt editor passed Scripts/Test-RailwayCore.ps1 -Editor <engine>/Binaries/Win64/UnrealEditor-Cmd.exe -IncludeTrack with English culture, NullRHI and MCP port 54177. Local report 1ec0f7a0-b3ce-4d2a-89bf-49fe133d5f31 records 52/52 including T-UE-1 through 4, J1 and 64 archive round trips with reflected equality, conversion and alignment rebuild.

## Resources and review

[Benchmark results](BENCHMARKS.md) separate timings from correctness. The 200 km alignment retained 1,888,902 tracked bytes including an estimated 400,000 knot bytes. Observed ordinary allocation counts during queries were zero. Released builds returned to baseline. Serial and parallel readers matched checksums with separate cursors. No heap leak detector, race detector or cross-platform determinism proof was used.

RailwayQA independently inspected the implementation in progress and found no Critical or High regression. Its Medium finding concerned global timing on the first straight. Added a separate mixed midpoint sweep. Both Low findings were addressed by guarding allocator arithmetic and removing a duplicate outdated scan. QA confirmed all three fixes in a second static review and found no new Medium or higher issue. QA did not independently execute the suite. Claude CLI was unavailable for the additional cross-review. The project owner explicitly accepted Build 003.10 during Build 004.2 preparation (RR-O16). Performance follow-up remains deferred.

See [historical findings](REVIEW_REGISTER.md), especially L-7 and the GL-6 extreme-grade accuracy gap. Keep the existing numerical limits. Profile the missed frame, lookup and hinted projection budgets before optimizing. For Build 004 retain gauge metadata and breakpoint lists with the host descriptions as described in [rendering integration](RENDERING_INTEGRATION.md).

## RailwayPhysics interface review

StationToDistance and DistanceToStation convert between horizontal station and 3D reference-line travel in metres. EvaluateTrackFrame supplies reference position, pivot-adjusted centre, basis, grade in m/m, curvature in inverse metres and cant in metres and radians. Multiply the spatial angular velocity from EvaluateFrameRates by signed station speed v3D / sqrt(1 + grade²) for rad/s. Query Before and After at joins. Rates and curvature may jump. GetCurvatureJumps covers horizontal curvature only. LowRail can introduce a derivative discontinuity at cant reversal. Individual wheel paths require additional modelling. This was an interface review only.

## External diagnostics

UBT warned about FabToolset and the undeclared ToolsetRegistry plugin dependency. Epic telemetry connection warnings occurred in PIE. A fresh checkout lacked the empty Content directory and triggered a directory watcher warning. The directory was created locally.

## Packaged Shipping smoke

RunUAT BuildCookRun with Win64 Shipping, -skipbuild -cook -map=/Engine/Maps/Templates/OpenWorld -stage -pak succeeded. The cook reported zero errors and warnings. An offscreen launch was explicitly stopped after 63 seconds because Shipping disables the -seconds option. The initial windowed attempt did not confirm shutdown within the short timeout. On retry the staged RailwaySDK-Win64-Shipping.exe ran with -unattended -nosound -windowed -ResX=640 -ResY=360 -culture=en -NoSplash and a separate -UserDir. After 85 seconds the harness sent WM_CLOSE to the test process window. Process exit code 0 was observed after about 87 seconds. This establishes host startup and shutdown only. The packaged map has no J1 actor or track workload.
