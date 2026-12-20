# Build 005.2 validation

Windows x64, MSVC 14.44 toolchain, UE 5.9, isolated project copy. Base `23ae880`. [Independent reviews](REVIEWS/BUILD005_02_REVIEW.md) · [Editor quickstart](EDITOR_QUICKSTART.md)

| Suite | Outcome | Evidence |
|---|---|---|
| GEO-S-ELL, ECEF, ENU | PASS | MSVC C++20 /fp:precise /W4 /WX. GRS80/WGS84, IOGP examples, 270 round trips, directional ENU sweep to 200 km, archived PROJ XYZ and ENU at 13 points. |
| GEO-S-INV | PASS for foundation | NaN, infinity, bad latitude, longitude wrap, central exclusion, invalid ellipsoid. Raster interpolation and large-offset edge smoke checks. TM domain, route K0 factory and tile-index conversion wait for those APIs. |
| TrackCore / RenderCore | PASS | Unchanged baseline. Dense max 0.00098948496648 m. Network benchmark 25 configurations, 4130 chunks, 138 warnings, zero failures. |
| Python | PASS | Four reference scripts. Live Geo probe 47/47, 34 independent. EPSG 10/10, max 2.260e-09 m. |
| Development Editor / Win64 Shipping | PASS | Both link. Shipping response contains Geo runtime objects and no RailwayGeoImport, RailwayGeoEditor, RailwayGeoTests or UnrealEd library. GEO-T-UE-SHIP-01 partial. |
| Railway automation | PASS | 70 successful tests, exit 0 with NullRHI. Two startup “Condition failed” log entries before the test queue were outside the reported tests. |
| GEO-T-DEF-01–04, 09 | PASS | A baseline Definitions binary created two real packages with EPSG and unknown tokens. Fresh commandlets migrated, checked clean packages, resaved and reloaded. Legacy labels, coordinates, lock and schema verified. |
| GEO-T-DEF-05 | Expected rejection | UE linker reported RailwayDefinitions PackageVersion 3 MaxExpected 2 and returned no asset. This negative commandlet logs errors by design. Windows held the synthetic file open until shutdown. |
| GEO-T-DEF-06–08, 10–11 | PASS for exercised cases | Per-class schema, source path cases, local route, frozen defaults, round trips, mismatched Geo and stale manifest rejection. |
| GEO-T-ED-01/03 | PASS for exercised cases | Invalid set rejected, successful retry, replacement refused, origin bypass rejected. Explicit locked CRS assignment succeeded in memory. |
| GEO-T-UE-PLACE-01 | PASS | Two simultaneous routes, duplicate ID, unit scale, Landscape tilt, exact Track position parity, moved block rejection, destruction. |
| World Partition and PIE | PASS | Created and saved partitioned map with external anchor. Reloaded in a separate process and found the stable route ID in both editor and PIE registries. |
| DataValidation | PASS with negative control | Unresolved legacy fixtures produced four expected CRS errors. After moving only the negative fixtures out of Content, on-disk validation including the synthetic map and linked assets reported zero errors and zero warnings. |

## Reproduction

Use disposable Windows project copies under the approved build root. Keep generated content outside source control. From x64 Developer PowerShell run `Scripts/Test-GeoCore.ps1`, `Scripts/Test-TrackCore.ps1`, `Scripts/Test-RenderCore.ps1`, the resulting RenderCore executable with `--network`, and `Scripts/Test-GeoReference.ps1` with EngineDir and a dedicated WorkDir. Run each Python reference with `python -I -B`.

With the engine batch directory on PATH and an absolute project filename in $Project run

```powershell
Build.bat RailwaySDKEditor Win64 Development "-Project=$Project" -WaitMutex -NoHotReloadFromIDE
Build.bat RailwaySDK Win64 Shipping "-Project=$Project" -WaitMutex -NoHotReloadFromIDE
$common = @($Project, '-unattended', '-nullrhi', '-nosound')
$tests = @('-ExecCmds=Automation RunTests Railway.; Quit', '-TestExit=Automation Test Queue Empty')
UnrealEditor-Cmd.exe @common -GeoCreateFixture @tests
UnrealEditor-Cmd.exe @common -GeoLoadFixture @tests
UnrealEditor-Cmd.exe @common -run=DataValidation -IncludeOnlyOnDiskAssets
```

The fixture switches levels and writes /Game/GeoWorld502. Use only a fresh project copy. Without the flags the persistent test is skipped. For the migration suite use a separate copy. Run the following with the baseline editor for create, then rebuild with 005.2 and repeat with resave and verify in separate processes.

```powershell
$env:RAILWAY_GEO_FIXTURE = 'create'
UnrealEditor-Cmd.exe @common '-EnablePlugins=PythonScriptPlugin,EditorScriptingUtilities' -run=pythonscript "-script=$PWD/Scripts/GeoSchemaFixture.py"
```

After verify substitute GeoFutureVersionFixture.py for the negative test. Check the custom version tag and explicit rejection marker. Keep negative packages outside the positive validation run.

## Limits and open decisions

NOT RUN: unregistered GUID build, forced mid-publish disk failure, interactive undo/redo, manual selected-host command, live cell eviction, cross-platform comparisons, full cook and packaged execution. The initial build hit Live Coding in another project and the first schema compile exposed a duplicate reflected name. Both were corrected before retest. No numeric tolerance was relaxed.

The writer currently creates the Geo/Terrain/Route set only. Source settings and tile payloads are reserved for later stages. No registry lookup, automatic datum mapping, Wizard UI, projection conversion, terrain streaming or host attachment. GEO-O03 remains open for 005.3, GEO-O07 for the wizard scale default and GEO-O16 for baked track chunks. See [decisions](DECISIONS.md) for all remaining questions.
