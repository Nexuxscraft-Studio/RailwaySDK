# Build 005.3 validation

Base aa05584 includes PR #30 (ff5e8b7). Code a392428, 97264c0, 0a07cef.
Windows x64, UE 5.9.0, MSVC 19.44.35230, AMD Ryzen 7 5700X. All values
below are sample maxima. They measure numerical agreement, not survey accuracy.

| Check | Result |
|---|---|
| Scripts/Test-GeoCore.ps1 | PASS, /O2 /fp:precise /W4 /WX. ECEF, ENU, ellipsoids, IOGP, 270 round trips, invalid inputs, raster and 13 PROJ references. UTM max 2.1371e-9 m, TM 1.81287e-9 m, inverse 2.79397e-9 m, convergence 4.76352e-7 arcsec, scale 5.0651e-11. Adjacent zones 32/33 agree. |
| Independent QA | PASS. 13 reference and 252 extra cases × 5 headings. Max UTM 3.755e-9 m, route XY 6.287e-9 m, inverse 2.842e-9 m, Z 0, convergence 7.884e-7 arcsec, scale 5.817e-11. See [review](REVIEWS/BUILD005_03_REVIEW.md). |
| Scripts/Test-GeoReference.ps1 | Archived and fresh 47/47 each, registry 10/10 max 2.260e-9 m, byte-identical regenerated oracle. |
| GEO-S-DIST | 200 km grid east at 51.73° origin, 250 m ellipsoidal height, K/K0 − 1 = 490.874 ppm. Round trip below 1e-8 m. Scale varies across the route. |
| GEO-PB-01 | PASS 0.392598 s per million single-thread route round trips, max 4.20437e-9 m. Separate run 0.460874 s. |
| GEO-PB-02 | 0.179795 s for one million copies of (9°, 51°) to UTM32, excluding operation creation. |
| Standalone regressions | TrackCore zero failures. RenderCore dense max 0.00098948496648 m and separate -Network exit 0. Test-TrackShipping precise and expected debug symbols. |
| UE builds | RailwaySDKEditor Win64 Development and RailwaySDK Win64 Shipping linked. |
| UE automation | 4/4 Geo fixture creation, then 72/72 Railway tests on fresh reload, exit 0. Includes World Partition eviction and PIE, placement, two anchors, physical height, rotated true/grid north, probe, EPSG axes including 31468 and US survey feet, explicit approximate 1149, missing grid, bad hash and synthetic height inverse. |
| Converter | Python synthetic grid matches the SHA-256 used by CrsRegistry. Empty, ragged, reversed and irregular inputs rejected. |
| Packaging | RunUAT BuildCookRun Shipping, cook zero errors and warnings, stage/pak/IoStore/package/archive exit 0. Shipping link response includes RouteFrame and subsystem, excludes PROJ, UnrealEd, GeoImport, GeoEditor and GeoTests. Staging manifests and archive scan found no PROJ database or DLL. |
| Packaged smoke | Stock nested Shipping exe ran with NullRHI, no PROJ or editor DLL among 85 loaded modules. Quit and benchmark flags did not stop it within 45 s. Test process stopped manually. Windowed shutdown verified separately below. No in-game assertions in this smoke. |

## Reproduce

Use the isolated build setup in [005.2 validation](BUILD005_02_VALIDATION.md)
from a clean copy. Run the scripts above in x64 developer PowerShell. Use
Build.bat for the two targets with the project argument. Launch UnrealEditor-Cmd
with -unattended -NullRHI -nosound -culture=en and a free MCP port, twice

    -GeoCreateFixture "-ExecCmds=Automation RunTests Railway.Geo.;Quit" "-TestExit=Automation Test Queue Empty"
    -GeoLoadFixture "-ExecCmds=Automation RunTests Railway.;Quit" "-TestExit=Automation Test Queue Empty"

Check the log for actual fixture creation and the [probe results](EDITOR_QUICKSTART.md).
Without the flags the fixture test explicitly skips persistence. The initial smoke
did that, then both explicit runs above completed. Reuse 005.2 packaging command
and disposable default-map override for /Game/GeoWorld502/SyntheticMap.
No network grid access is needed. PROJ networking is disabled per context.
Physical network disconnection, non-Windows platforms, live survey controls,
real orthometric grids, external editor distribution,
and a separate schema migration matrix were NOT RUN. The 005.2 schema is unchanged.

## PR #31 follow-up, 2026-12-21

### GEO-T-VERT, GCG2016/2023 Germany

[Original BKG distribution](https://daten.gdz.bkg.bund.de/produkte/sonstige/quasigeoid/2023/)
quasigeoid.geo89.de.zip, SHA-256 d5a40a20ae4cdb372c6ca27dbf742c1f46d8e28be282a12ef083fb93b823c67a.
Data © [BKG](https://www.bkg.bund.de/) 2023, [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/).
Local processing converted the ASCII grid to float32 and compared bilinear
anomalies with BKG gintbs bicubic spline output from the separate binary grid.
No grid, BKG executable or output dataset is included.

10 selected points (including manual examples and two grid nodes) plus 5,894
valid samples from 10,000 seeded candidate positions. Cells with missing corners
were excluded before interpolation. Locations were matched before comparison.
The BKG reference prints millimetres. With h = 100 m, compare H = h − ζ in
the actual UE import module, EPSG:4937 → 4258+7837 and back.

| Statistic | Result |
|---|---|
| Max absolute difference | 3.504608 mm at 47.412167256° N, 10.999237115° E |
| RMS | 0.394485 mm |
| Maximum inverse height error | 0 m at reported double precision |
| Samples above 20 mm | 0 of 5,904 |

These are comparisons against the official model interpolator. They cannot
establish absolute height accuracy against surveyed benchmarks. AccuracyM
remains unknown. Keep the existing B3 budget and the bilinear implementation.
The earlier projected batch gave the same maximum forward discrepancy.
The geographic batch avoids assigning one UTM zone to the whole country.

To reproduce, use a fresh working directory with the Windows binary grid
GCG2016v2023 and the matching official gintbs.exe. Set $Scripts to the repository
Scripts folder and $Ascii to the original Windows ASCII file. In PowerShell run

    python "$Scripts/Convert-GCG2016.py" $Ascii grid.bin
    python "$Scripts/GeoGcgControls.py" grid.bin | Set-Content -Encoding ascii input.txt
    @('GCG2016v2023','input.txt','n','oracle.txt') | ./gintbs.exe

Pass -GeoGcgControls=<directory> to the reload command above. Check the log
for "BKG controls 5904". The test pins the converted grid digest and requires
all matched rows. Without the option only the synthetic fixtures run.

### Win64 Shipping shutdown

The original flags cannot schedule an exit in this stock build. UE 5.9
LaunchEngineLoop.cpp guards SECONDS and UnrealEngine.cpp guards ExecCmds with
!UE_BUILD_SHIPPING || ENABLE_PGO_PROFILE. No engine modification was needed.
Reused the archived Shipping executable (SHA-256
8fe6e7fdcd1eb2d7544e8a8e77fb5c7a5636269d0d9b3b3f59ae842482e43e31).
No runtime code or packaging inputs changed.

    ./Scripts/Test-GeoShippingExit.ps1 -Executable $NestedShippingExe -UserDirectory $FreshTestDirectory

The hidden windowed game runs for ten seconds after UnrealWindow appears.
The test checks ownership and stable handle, posts WM_CLOSE and waits up to
30 seconds. Two launches exited with code 0 after 699 and 712 ms. A timeout
reports the PID and leaves the process for diagnosis. This exercises the
Windows close path. NullRHI has no equivalent user window. The result does
not certify every gameplay system or an automatic headless exit.
