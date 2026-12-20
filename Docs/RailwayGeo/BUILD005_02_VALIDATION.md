# Build 005.2 validation

Windows, MSVC 14.44 and clang-cl, UE 5.9.0, isolated project copies. Updated 2026-12-21 for draft PR #30. Base `23ae880`. [Independent reviews](REVIEWS/BUILD005_02_REVIEW.md) · [Editor quickstart](EDITOR_QUICKSTART.md)

| Suite | Outcome | Evidence |
|---|---|---|
| GEO-S-ELL, ECEF, ENU | PASS | MSVC C++20 /fp:precise /W4 /WX. GRS80/WGS84, IOGP examples, 270 round trips, directional ENU sweep to 200 km, archived PROJ XYZ and ENU at 13 points. |
| GEO-S-INV | PASS for foundation | NaN, infinity, bad latitude, longitude wrap, central exclusion, invalid ellipsoid. Raster interpolation and large-offset edge smoke checks. TM domain, route K0 factory and tile-index conversion wait for those APIs. |
| TrackCore / RenderCore | PASS | Unchanged baseline. Dense max 0.00098948496648 m. Network benchmark 25 configurations, 4130 chunks, 138 warnings, zero failures. |
| Python | PASS | Four reference scripts. Live Geo probe 47/47, 34 independent. EPSG 10/10, max 2.260e-09 m. |
| Development Editor / Win64 Shipping | PASS | Both link. Shipping response contains Geo runtime objects and no RailwayGeoImport, RailwayGeoEditor, RailwayGeoTests, UnrealEd or PROJ library. See packaged execution below. |
| Railway automation | PASS | 71 successful tests, exit 0 with NullRHI. Two startup “Condition failed” log entries before the test queue were outside the reported tests. |
| GEO-T-DEF-01–04, 09 | PASS | A baseline Definitions binary created two real packages with EPSG and unknown tokens. Fresh commandlets migrated, checked clean packages, resaved and reloaded. Legacy labels, coordinates, lock and schema verified. |
| GEO-T-DEF-05, registered GUID | Expected rejection | UE linker reported RailwayDefinitions PackageVersion 3 MaxExpected 2 and returned no asset. This negative commandlet logs errors by design. Windows held the synthetic file open until shutdown. |
| GEO-T-DEF-06–08, 10–11 | PASS for exercised cases | Per-class schema, source path cases, local route, frozen defaults, round trips, mismatched Geo and stale manifest rejection. |
| GEO-T-ED-01/03 | PASS for exercised cases | Invalid set rejected, successful retry, replacement refused, origin bypass rejected. The selected-host console command reported a match. ResolveCrs undo restored the locked unresolved state and redo restored the verified hash. Both ran in the editor through automation. |
| GEO-T-UE-PLACE-01 | PASS | Two simultaneous routes, duplicate ID, unit scale, Landscape tilt, exact Track position parity, moved block rejection, destruction. |
| World Partition and PIE | PASS | Created and saved partitioned map with external anchor. Reloaded in a separate process. A temporary streaming source activated a spatial camera probe 20.2 km along each horizontal axis. Disabling the source removed the probe and cleared GetLoadedLevel on the captured streaming cell. Re-enabling restored the probe in that cell. The original anchor stayed valid and RouteToWorld remained available throughout. |
| DataValidation | PASS with negative control | Unresolved legacy fixtures produced four expected CRS errors. After moving only the negative fixtures out of Content, on-disk validation including the synthetic map and linked assets reported zero errors and zero warnings. |

## Follow-up results

**GEO-T-DEF-05, unregistered GUID.** Built 005.1 from 23ae880, copied only the synthetic Geo package to the same content path and loaded it without saving. The old Asset Registry skipped the unknown GUID. Direct loading warned but returned schema 1 with the first draft. After the serialization fix the same test returned schema 2 and direct validation returned Invalid with “SchemaVersion must be 1.” The old engine still allows direct loading. A batch scan that silently skips the asset is not a downgrade guard. Reproduce with Scripts/GeoLegacyReader.py using the baseline Python commandlet and the current WorldFixture file. Never resave with the old editor.

**Rollback (GEO-T-ED-01).** Railway.Geo.PublishRollback creates a unique disposable folder with a directory blocking the terrain or route filename. This reaches a real filesystem rename failure after one or two successful publications. The initial run removed files but left all three package names occupied until garbage collection. Rollback now releases package names immediately and reports cleanup errors. Both failure positions passed twice without GC. The obstruction survived, no staged or published files remained and the same names were reusable. The creation fixture also retries invalid input successfully without GC. Process termination and a second failure during cleanup remain outside this guarantee.

**Cook and Shipping (005.2 portion of GEO-T-UE-SHIP-01).** BuildCookRun completed a full Win64 Shipping cook, stage, Pak, IoStore, package and archive with exit 0. 541 packages cooked, seven platform skips, zero incremental skips, zero cook errors or warnings. The cooked reference set includes the synthetic map, a generated cell, Geo, Terrain and Route. The unchanged Shipping executable stayed alive under NullRHI for 20 seconds before the harness stopped it. A separate instrumented executable using the same cooked containers exited 0 with the success marker after BeginPlay. It found enabled World Partition, the registered SyntheticRoute502 and converted (1, 2, 3) m to (100, 200, 300) cm. The editor, import and integration test modules were absent. This does not test rendered output, streaming terrain tiles or height queries (005.8).

**GEO-D20.** All three standalone configurations passed. Compared with MSVC x64 over 270 samples, MSVC x86 differed by at most 1.31709e-9 m ECEF and 2.12799e-9 m geographic. Clang x64 matched MSVC x64 for these samples. Limit 1e-7 m. These are Windows architecture and compiler comparisons. No second OS was available. Route projection XY awaits 005.3.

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

For compiler comparisons run Test-GeoCore.ps1 in each developer shell, optionally with `-Compiler clang-cl.exe`. Each run prints a samples.txt path. Run `python Scripts/Compare-GeoCore.py first/samples.txt second/samples.txt` for each pair.

For packaging, set GameDefaultMap to /Game/GeoWorld502/SyntheticMap in the disposable copy only. After the Shipping build above, use

```powershell
RunUAT.bat BuildCookRun "-project=$Project" -noP4 -unattended -platform=Win64 -clientconfig=Shipping -nocompileeditor -skipbuildeditor -cook -map=/Game/GeoWorld502/SyntheticMap -stage -pak -iostore -package -archive "-archivedirectory=$Archive" -utf8output
```

Launch the archived Win64 Shipping binary with `-nullrhi -unattended -nosound -NoSplash` and a private user directory. For the assertion run make a second copy of the archive. In a disposable source copy substitute Scripts/GeoShippingProbe.cpp for Source/RailwaySDK/RailwaySDK.cpp, add RailwayGeo to the game module's private dependencies and rebuild Shipping. Replace only the second archive's nested Win64 executable. Use a fresh `-userdir` under the build root. Require exit 0 and a new Saved/GeoShippingProbe.txt. The probe is excluded from production targets. Never distribute the test binary. Use independent build intermediates for this variant. In the follow-up, restoring the original host source with its earlier timestamp caused an incremental link to reuse the probe object. The unintended variant was identified by its hash and marker, excluded from the stock results, and replaced by explicitly recompiling RailwaySDK.cpp and restaging from the same cook.

The fixture switches levels and writes /Game/GeoWorld502. Use only a fresh project copy. Without the flags the persistent test is skipped. For the migration suite use a separate copy. Run the following with the baseline editor for create, then rebuild with 005.2 and repeat with resave and verify in separate processes.

```powershell
$env:RAILWAY_GEO_FIXTURE = 'create'
UnrealEditor-Cmd.exe @common '-EnablePlugins=PythonScriptPlugin,EditorScriptingUtilities' -run=pythonscript "-script=$PWD/Scripts/GeoSchemaFixture.py"
```

After verify substitute GeoFutureVersionFixture.py for the negative test. Check the custom version tag and explicit rejection marker. Keep negative packages outside the positive validation run.

## Limits and open decisions

The editor commands and undo/redo used real editor APIs under NullRHI. No separate interactive UI pass was performed. The initial build hit Live Coding in another project and the first schema compile exposed a duplicate reflected name. Both were corrected before retest. No numeric tolerance was relaxed.

The writer currently creates the Geo/Terrain/Route set only. Source settings and tile payloads are reserved for later stages. No registry lookup, automatic datum mapping, Wizard UI, projection conversion, terrain streaming or host attachment. GEO-O03 remains open for 005.3, GEO-O07 for the wizard scale default and GEO-O16 for baked track chunks. See [decisions](DECISIONS.md) for all remaining questions.
