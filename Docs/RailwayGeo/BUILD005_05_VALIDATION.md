# Build 005.5 validation

Branch feature/build005-05-raster-import, base 04c6e12 (005.4 PR #32),
implementation ae21892. UE 5.9 Win64 x64. See [workflow](RASTER_IMPORT.md)
and [Gernrode reference](GERNRODE.md). No external survey files committed.

## Reproduction and observations

Use a disposable project worktree and an x64 MSVC developer shell.
Pass the engine directory and a separate reference output directory.

- Scripts/Test-GeoReference.ps1 -WorkDir <output> -EngineDir <Engine>
  passed 47/47 including 34 independent checks.
- Scripts/Test-GeoCore.ps1 passed including 270 round trips.
  Scripts/Test-GeoImportCore.ps1 -EngineDir <Engine> passed 9614 existing
  checks plus ASC/XYZ assertions for half-cell positions, interpolation,
  columns, invalid data, limits and cancellation. Last run before local
  variable rename for unity compilation.
- Scripts/Test-RasterGrid.ps1 -Benchmark passed. Five runs of 10 million
  queries, sequential median 23.766 ns, random 180.097 ns. Synthetic
  10001 by 501 resampling on one worker with identity XY took 1.5994 s.
  Combined observed process peak 254369792 bytes. Full PB-05 with eight
  workers, corridor geometry and PROJ was not measured.
- Separate local MSVC /O2 processes, one 1000 by 1000 constant 123.125 m
  fixture each. ASC including input read 89.208 ms, peak working set
  24690688 bytes. Single-strip uncompressed Float32 TIFF 10.493 ms,
  21393408 bytes. TIFF benchmark used the engine archives and standalone
  FString/function shims, with LNK4098 in the standalone harness.
  These measurements exclude editor overhead, hashing and reprojection.
- Build.bat RailwaySDKEditor Win64 Development -Project=<uproject>
  succeeded including committed unity compilation. Run UnrealEditor-Cmd
  with the project, -unattended -nullrhi -nosound -GernrodeTest=<tif>
  "-ExecCmds=Automation RunTests Railway.; Quit" "-TestExit=Automation Test Queue Empty".
  83/83 successful, exit 0. The two frame-zero Condition failed entries
  also seen in 005.4 precede the automation queue.
- Railway.Geo.Raster.Persistence exercised the editor action with a
  synthetic ASC, missing licence, asset save/unload/reload, failed update
  and successful replacement. GeoTIFF, Gernrode, Manifest and RouteImport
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
  succeeded. 717 cooked packages, zero cook errors/warnings. Local Zen
  restarted during staging after a connection refusal. No second cook.
  Scripts/Test-GeoShippingExit.ps1 started the nested executable and
  observed WM_CLOSE exit 0 after 955 ms.
- The Shipping linker response includes RailwayGeo and UE tiff.lib.
  Engine Source/Runtime/ImageWrapper/ImageWrapper.Build.cs requires
  LibTiff. Both 005.4 and 005.5 executables contain five libtiff and two
  TIFFReadEncodedTile ASCII matches. No new import dependency was found.
  Link inputs exclude RailwayGeoImport, RailwayGeoEditor, libgeotiff and
  PROJ. No corresponding staged files or proj.db. The packaged map
  does not exercise a cooked DGM. Shipping and DataValidation predate
  final editor-only origin checks, settings hash and reader variable rename.

## Outstanding review

- No live MCP connection. Editor validation used automation without a
  manual Slate session. No screenshots. No separate disk round trip of
  a populated TerrainOutput package. Manifest serialization tests use
  in-memory bytes. No raster-specific real-grid GCG2016 test.
- Confirm the overlap policy described in the workflow. Review GEO-O11
  before distributing editor binaries. For the GEO-O04 implementation
  and exact archive digest see the [notices](../../Plugins/RailwaySDK/ThirdParty/libgeotiff/README.md).
- Untrusted TIFF directory allocation remains a limitation. Scope is
  trusted offline data. The current workflow reads full source grids and
  materializes one dense L0 target. No streaming, landscape generation
  or changes to track geometry.
