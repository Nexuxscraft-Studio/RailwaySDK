# Build 005.5 validation

Branch feature/build005-05-raster-import, base 04c6e12 (005.4 PR #32),
implementation 7aad631. UE 5.9 Win64 x64. See [workflow](RASTER_IMPORT.md)
and [Gernrode reference](GERNRODE.md). No external survey files committed.

## Reproduction and observations

Use a disposable project worktree and an x64 MSVC developer shell.
Pass the engine directory and a separate reference output directory.

- Scripts/Test-GeoReference.ps1 -WorkDir <output> -EngineDir <Engine>
  passed 47/47 including 34 independent checks.
- Scripts/Test-GeoCore.ps1 passed including 270 round trips.
  Scripts/Test-GeoImportCore.ps1 -EngineDir <Engine> passed 9614 existing
  checks plus ASC/XYZ assertions for half-cell positions, interpolation,
  columns, invalid data, limits and cancellation.
- Scripts/Test-RasterGrid.ps1 -Benchmark passed. Five runs of 10 million
  queries, sequential median 25.126 ns, random 123.940 ns. Synthetic
  10001 by 501 resampling on one worker with identity XY took 1.8424 s.
  Eight independent bands covering the 10 km by 500 m rectangle at 1 m
  using GeoCore RouteFrame to UTM took 1.7228 s. Combined observed peak
  working set 299945984 bytes. The benchmark excludes file IO, editor
  progress, PROJ and arbitrary polyline clipping.
- Separate local MSVC /O2 processes, one 1000 by 1000 constant 123.125 m
  fixture each. ASC including input read 89.208 ms, peak working set
  24690688 bytes. Single-strip uncompressed Float32 TIFF 10.493 ms,
  21393408 bytes. TIFF benchmark used the engine archives and standalone
  FString/function shims, with LNK4098 in the standalone harness.
  These measurements exclude editor overhead, hashing and reprojection.
- Build.bat RailwaySDKEditor Win64 Development -Project=<uproject>
  succeeded including committed unity compilation. Run UnrealEditor-Cmd
  with the project, -unattended -nullrhi -nosound -RasterSlateTest -GernrodeTest=<tif>
  -GeoGcgControls=<directory containing grid.bin, input.txt and oracle.txt from 005.3>
  "-ExecCmds=Automation RunTests Railway.; Quit" "-TestExit=Automation Test Queue Empty".
  83/83 successful, exit 0. The two frame-zero Condition failed entries
  also seen in 005.4 precede the automation queue.
- Railway.Geo.Raster.Persistence exercised the editor action with a
  synthetic ASC, missing licence, asset save/unload/reload, failed update
  and successful replacement. Slate opened the actual import panel and
  simulated the Probe button. The preview contained route height output.
  The two files differed by 3 m on reimport. The warning named both paths,
  the first source won and the reloaded terrain package retained Z=15 m
  and the tile hash. Standalone checks cover exactly 1 cm, missing values,
  seam interpolation, cancellation and reversing mixed-resolution priority.
- The real GCG2016v2023 Germany grid converted synthetic ellipsoid height
  212 m at 51.73 N, 11.14 E to route Z -32.604136276 m at origin 200 m
  NHN. BKG gintbs gives anomaly 44.604 m. Wrong grid digest was rejected.
  All 5904 registry controls passed with maximum difference 0.003505 m.
  No tolerances changed. See [grid preparation](BUILD005_03_VALIDATION.md).
- GeoTIFF, Gernrode, Manifest and RouteImport
  passed. The external sample at E 648432.5 N 5733197.5 was 210.25 m NHN.
  With synthetic origin height 200 m and heading 0.3 rad the decoded
  manifest yielded route Z 10.250000000 m. This checks numeric consistency.
  The inverse registry operation set the test latitude and longitude.
- UnrealEditor-Cmd -run=DataValidation -IncludeOnlyOnDiskAssets checked
  53 project assets, zero errors and warnings. Temporary test assets had
  already been removed.
- Build.bat RailwaySDK Win64 Shipping succeeded. RunUAT BuildCookRun
  -platform=Win64 -clientconfig=Shipping -skipbuild -cook -map=/Game/NewMap
  -stage -pak -iostore -package -archive with project and archive paths
  succeeded in the original smoke test. 717 cooked packages, zero cook errors/warnings. Local Zen
  restarted during staging after a connection refusal.
  Scripts/Test-GeoShippingExit.ps1 started the nested executable and
  observed WM_CLOSE exit 0 after 955 ms.
- The Shipping linker response includes RailwayGeo and UE tiff.lib.
  Engine Source/Runtime/ImageWrapper/ImageWrapper.Build.cs requires
  LibTiff. Both 005.4 and 005.5 executables contain five libtiff and two
  TIFFReadEncodedTile ASCII matches. No new import dependency was found.
  Link inputs exclude RailwayGeoImport, RailwayGeoEditor, libgeotiff and
  PROJ. No corresponding staged files or proj.db.

## Scope and distribution

The owner selected first valid file and a warning strictly above 1 cm on
2026-12-22. GEO_DATA_IMPORT and TERRAIN_GENERATION now agree. Missing data
stays masked where no file contributes. The editor runs synchronously on
a dense L0 target. No streaming, landscape generation or track edits.
Editor validation used Slate automation under NullRHI, without a manual
visual inspection. The local MCP server answered list_toolsets.

GEO-O04 uses UE LibTiff and the pinned libgeotiff reader subset. Before
decoding, the importer validates directory layout, counts and byte budgets
on the hashed input. Automation rejects oversized metadata and strip
sizes. Keep input to trusted files. GEO-O11 still requires the owner's
review before redistribution of editor binaries, independent of source
integration. See the [notices](../../Plugins/RailwaySDK/ThirdParty/libgeotiff/README.md).

## Cooked height query reproduction

Use a fresh disposable worktree only. Build the unchanged Shipping target
first to verify the production link inputs. Run the above automation with
-RasterCookFixture once. It creates /Game/RasterCook505/Height505 and
refuses to overwrite it. For the test build only, copy Scripts/RasterShippingProbe.cpp
over Source/RailwaySDK/RailwaySDK.cpp and add RailwayGeo and RailwayDefinitions
to the game module private dependencies. Rebuild Shipping and run the
BuildCookRun command above with -cookdir=<project>/Content/RasterCook505.
Launch the nested Shipping executable with a dedicated -userdir. A successful
probe writes RasterCookProbe.txt and exits 0. Discard these temporary game
changes and the generated asset. Neither belongs in a release.

The follow-up cook included 718 packages, zero errors and zero warnings.
The packaged probe loaded the terrain, returned route Z 15 m at (0,0),
returned NoData at (10,10) and found no loaded import, editor or test
modules. RasterCookProbe.txt reported PASS and the process exited 0.
