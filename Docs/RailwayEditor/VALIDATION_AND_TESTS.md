# RailwayEditor — validation and tests

## 1. Levels

| Level | What | Where |
|---|---|---|
| Math | Python reference, then C++ against the same numbers | `Reference/`, automation |
| Edit operations | without editor UI | automation, NullRHI |
| Services | import, plan, journal, error injection | automation, temporary folders |
| UI | open tabs, run commands, cancel | automation with a window |
| Rendering | overlay against CPU reference | automation, D3D12 |
| Manual | owner with a checklist | per sub-build |
| Shipping | host builds and runs, no editor or Cesium code | per sub-build |

Real tokens and paid services are never part of a test; a local fake server is used.

## 2. Checks that ran in Build 006.1

| ID | Check | Result |
|---|---|---|
| V1 | `imagery_reference.py`: 11 checks (IMG-01 against an EPSG example; others are round trips, identities and limits) | PASS |
| V2 | `track_editing_reference.py`: 12 checks | PASS |
| V3 | probe project compiles and links on UE 5.9 (`UEdMode`, interactive tool, scene view extension, global shader, DPAPI) | PASS |
| V4 | path logic of `MakeRelative` with 15 inputs, copied unchanged into the probe | refusals explained, [GEODATA_WORKFLOW §2](GEODATA_WORKFLOW.md) |
| V5 | DPAPI encrypt and decrypt of a dummy value | PASS |
| V6 | overlay on a native Landscape, two materials, opacity, off, mask without saved change, thin plate up to 2 km (second run after the review) | PASS, [PROJECTION §5](NATIVE_LANDSCAPE_IMAGERY_PROJECTION.md) |
| V7 | decals on the same scene | not usable, same table |

V4–V7 ran in a throwaway project outside the repository. Its source files and log lines are in [Reference/OverlayProbe](Reference/OverlayProbe/README.md).

## 2a. Build 006.2

| Test | Content |
|---|---|
| `Railway.Editor.Extensions` | registration rules, order, hidden areas, removal by owner |
| `Railway.Editor.Context` | open and close, missing, double and scaled anchor, wrong value, selection, search, position text, route of a level |
| `Railway.Editor.AutomaticUpdate` | the workspace notices a new anchor, a changed origin, delete, undo, redo, missing assets and generated Landscapes by itself |
| `Railway.Editor.Mode` | selection and F key, tool start, blocked tool, owner removed, change to Landscape Mode and back, used keys |
| `Railway.Editor.PlayInEditor` | read-only during the game (simulate), editable afterwards |
| `Railway.Editor.Workspace` | panels open and docked in the main window, readable outliner; `-RailwayEditorScreenshot=<file>` saves a picture |

`Railway.Editor.Workspace` checks the width only with real rendering (`-RenderOffscreen`), because widgets have no size with NullRHI.

NOT RUN in 006.2: real mouse clicks and dialogs by hand, deleting an open route asset, adding and removing a sublevel with the anchor, change between several viewports, read-only details panel during the game, scaled display.

Run tests that write assets (`Railway.Geo.*`) without other editors on the same project folder. In one parallel run `Railway.Geo.PublishRollback` failed because a file was locked (Windows error 32); alone it passed 4 of 4 times. The parallel editors are the likely cause, this is not proven.

Build with `-DisableAdaptiveUnity` before a commit. Without it, Unreal compiles changed files one by one and hides name conflicts that break a clean checkout.

## 2b. Build 006.3

| Test | Content |
|---|---|
| `Railway.Editor.Wizard.CoordinateSystems` | search, presets by position, missing and unsuitable systems, origin limits |
| `Railway.Editor.RouteSchemaMigration` | a route asset saved by the SDK before schema 2 (`Tests/RouteSchema`): loads with all old values, file unchanged, nothing guessed, valid; save and reload with and without the new fields |
| `Railway.Definitions.Route` | new fields: defaults, round trip, limits of the gauge |
| `Railway.Editor.Wizard.Rules` | valid input, gauge choices and wrong gauges, coordinates, missing height source, CRS, double ID, name conflicts, folder, level, synthetic route |
| `Railway.Editor.Wizard.Draft` | save, restore, damaged and newer files, drafts without the fields for place, author and gauge, no path in the draft |
| `Railway.Editor.Wizard.Create` | assets, links, origin lock, anchor position, save and reopen |
| `Railway.Editor.Wizard.Faults` | error before and after each of the four steps, then continue or undo (16 cases) from the journal alone |
| `Railway.Editor.Wizard.ExistingLevel` | confirmation, existing anchor, unsaved changes block the start, files of the user keep their hash, undo removes only the own anchor |
| `Railway.Editor.Wizard.Protection` | changed files stay, an outdated confirmation is refused, a second route in the same folder |
| `Railway.Editor.Wizard.Interruption` | the user works on between stop and continue: own level or asset under the planned name, actor in the new level, other assets that use the route (saved and unsaved), half step with a staged file, lost and damaged journal, keep |
| `Railway.Editor.Wizard.Window` | the real window with key and mouse events: all pages, back, page list, cancel, draft after an interruption, error and undo, stop and continue, handover to the workspace, synthetic route. `-RailwayWizardScreenshots=<folder>` saves pictures |

The tests compare all files of the content folder before and after with hashes. The window test ran with NullRHI and with D3D12 on the graphics card. It is automated. In addition the owner created one route by hand (SelkeTest, 2026-12-25, new level, 1000 mm): route, geo and terrain definition, new World Partition level and anchor were saved and linked, the origin was read back from the saved level, the workspace and Route Properties showed the route with 1.000 mm and schema 2, validation gave 0 errors, 0 warnings, 1 note. Not all edge cases were tried by hand.

NOT RUN in 006.3: other ways through the wizard by hand (existing level, drafts, stop and undo); the dialogs for files, levels and unsaved changes (they open system or modal windows); closing the editor during a creation; undo while the editor still reads the project; read-only and source-controlled files; scaled display; junction, symbolic link and network path (moved to 006.4).

The absolute geographic accuracy of the generated terrain was not checked independently. The route near Gernrode uses provisional coordinates; its height system is not confirmed.

Compatibility: a route asset of schema 2 is not guaranteed to load in an SDK from before 006.3.

### Checks by hand for the owner

1. New Route, cancel, and look into the Content Browser: nothing is there.
2. Create a synthetic route with only a name.
3. Create a route at a place you know and compare the coordinates in the report with an official map.
4. Change something in an open level, then press Create Route: the editor asks before it leaves the level.
5. Add a route to an existing World Partition level (use a copy).
6. Restart the editor and open the route again.

## 2c. Build 006.4

| Test | Content |
|---|---|
| `Railway.Editor.Geodata.Paths` | data roots, too wide folders, neighbours, `..`, a junction that leads out, unsafe entries of a draft |
| `Railway.Editor.Geodata.Files` | formats by content, damaged, empty, packed and LiDAR files, duplicates, wrong, missing and contradictory CRS, missing height system, provider text, provenance and licence, reuse of results |
| `Railway.Editor.Geodata.Lines` | choice of lines, formats, CSV columns, far lines, approximation |
| `Railway.Editor.Geodata.Coverage` | full, partial and missing tiles, NoData, small holes, covered width, consent for WGS 84 heights, other place, cancel |
| `Railway.Editor.Geodata.Create` | creation with geodata, line only, heights removed again, files changed while stopped, stop, error before and after the step, continue, undo, save and reload |
| `Railway.Editor.Geodata.LaterImport` | existing route, locked origin, read-only and unsaved assets, errors at each stage, cancel, edits during the import, changed line, second import |
| `Railway.Editor.Geodata.Window` | the real windows with key and mouse events, Stop during the import, workspace, later import |
| `Railway.Editor.Geodata.RealRoute` | the same with official files; needs `-RealRouteData=<folder>`, otherwise it only notes NOT RUN |

The file dialogs are system windows and are not automated: the tests hand the paths to the function behind the button. This is automation, not a test by a person.

NOT RUN in 006.4: the native file and folder dialogs; closing the editor during a later import; a crash between the saves of a later import (only the report of a mismatch exists); source control prompts; symbolic link, `subst` and network path; scaled displays; folders with thousands of files; official data from other providers; routes longer than 2 km with official data; a schema 2 route in an older SDK.

### Checks by hand for the owner

1. New Route, choose KML and DGM folder with the real dialogs, create, close and reopen the editor.
2. Import Geodata for a **copy** of an existing route.
3. Press Stop during the import, then Undo Creation; the Content Browser must be as before.
4. Close the editor while a check runs.
5. Compare the coordinates of the line with an official map.

## 2d. Build 006.5

| Test | Content |
|---|---|
| `Railway.Editor.Terrain.Rules` | plan, numbers, layout, material, disk, gaps, consent and when it ends, draft |
| `Railway.Editor.Terrain.Create` | creation with terrain and light, reload, heights and collision, unload and load, gaps, cut Landscapes, undo |
| `Railway.Editor.Terrain.Interruption` | errors before, in and after the steps, stop, continue, undo; foreign Landscapes after Stop and after a rebuilt crash journal; edited corridor file |
| `Railway.Editor.Terrain.Later` | existing route: locks, width mismatch, stop, rollback, failed save, replacement with an artist layer that cannot be saved, orphans |
| `Railway.Editor.Terrain.Environment` | no duplicates, own sun and sky systems, unloaded actors, errors, Ctrl+Z, reload |
| `Railway.Editor.Terrain.Window` | the real windows with key and mouse events, from the wizard to the reopened route |
| `Railway.Editor.RouteLevel` | the wizard sets the level; Open Route from another level; unsaved, missing, wrong and renamed level; later assignment with Yes, No, Cancel, Ctrl+Z; no object of a closed level stays; reload of the route asset |
| `Railway.Editor.OpenRoute` | MQA-002: from the level of one route to another one: level, Route Outliner, Route Properties, Railway Mode and camera coordinates; unsaved changes with cancel, keep, discard and save. The buttons of the save dialog are pressed by the test, the native window is not shown |
| `Railway.Editor.RouteLevelUndo` | an edited route keeps its level; crash between saving the level in the route and noting it, then undo or continue |
| `Railway.Editor.Selection.Rows` | each row of the outliner shows its values in Route Properties, also after a level change |
| `Railway.Editor.Selection.Mouse` | the same with mouse events, press and release in different frames; mouse capture lost, refresh or a new window in between; Open Route in the asset editor. Needs D3D12 |
| `Railway.Editor.Selection.Restart` | the editor was started with the level of a route; needs `-RailwayRestartLevel=<level>` and that level as startup map |
| `Railway.Editor.RouteSchemaMigration` | extended: a file of schema 2 becomes schema 3 with an empty level; the file changes only when it is saved |
| `Railway.Editor.Terrain.RealRoute` | the same with official files; needs `-RealRouteData=<folder>`, optional `-RealRouteWidth=<m>` |

Heights are read as collision hits in the reloaded level and compared with an independent calculation. For official data a separate Python script reads the GeoTIFF files itself. This is the accuracy of the conversion; the accuracy of the DGM1 survey is a different matter and was not examined.

This is automation, not a test by a person.

NOT RUN in 006.5: native dialogs; killing the editor during the generation; Play In Editor, change of the level or closing the window while terrain is generated or rolled back; read-only files and source control; undo in an existing level with an own light after reopening; current data layer; Level Instances and Blueprints with light components on real assets; full disk; packaged run; official data of other providers.

Also NOT RUN for the level of a route: the native save window with unsaved changes in the open level (choosing a route in the native window was confirmed by the owner with SelkeTest, 2026-12-26); two matching levels for an older route; source control; a cook of a route with its level; a schema 3 file in an older SDK.

### Checks by hand for the owner

0. Open an older route with **Open Route**, accept the level, save, restart the editor, click each row of the Route Outliner.
1. New Route with KML and DGM folder in the real dialogs, terrain and light, create, close and reopen the editor.
2. **Generate Landscape** and **Add Light and Sky** for a **copy** of an existing route with own light.
3. Stop during the generation, then Continue; the same with Undo Creation.
4. Load and unload regions in World Partition, walk over a block border in Play In Editor.
5. Compare two or three heights with an official map.

## 2e. Build 006.7

Tests, results, screenshots and what was not run: [BUILD006_07_VALIDATION](BUILD006_07_VALIDATION.md).

## 2f. Build 006.8

Tests, results, screenshots and what was not run: [BUILD006_08_VALIDATION](BUILD006_08_VALIDATION.md). The owner's check in 16 steps: [quickstart](TRACK_GEOMETRY_EDITING_QUICKSTART.md).

## 2g. Build 006.9 part A

Tests, results, pictures and what was not run: [BUILD006_09_A_VALIDATION](BUILD006_09_A_VALIDATION.md). The owner's check: [quickstart](TRACK_VISUALS_QUICKSTART.md#handprüfung-für-die-abnahme).

New messages of Check Route: `Track.ConstructionTransition` (a stored transition cannot be drawn), `Track.ConstructionGauge` (stated gauge does not match), `Track.ConnectionAssets` (note: connected tracks in different assets).

## 2h. Build 006.10

Tests, results, measurements, pictures and what was not run: [BUILD006_10_VALIDATION](BUILD006_10_VALIDATION.md). The owner's check: [user guide](EDITOR_USER_GUIDE.md#handprüfung-für-die-abnahme).

## 3. NOT RUN in Build 006.1

| Check | Reason |
|---|---|
| RailwaySDK build, automation, packaging | no code of the SDK was changed |
| Cesium for Unreal or cesium-native on UE 5.9 | needs downloads; first step of 006.6 |
| any request to Cesium ion | no token, no account action allowed |
| overlay in the real editor viewport, temporal upscaling, streaming proxies, Nanite, several viewports, GPU time | gates of 006.6 |
| real imagery position with control points | no approved imagery |
| junction, symbolic link, `subst`, network path | part of 006.4 |
| the owner's manual import | passed on 2026-12-24 after the import fix, see [GEODATA_WORKFLOW](GEODATA_WORKFLOW.md) |

## 4. Acceptance of Build 006 (006.10)

The user interface is accepted against its [binding requirements](BUILD006_10_UI_REQUIREMENTS.md).

1. A person without knowledge of the internals creates a route with DGM1 terrain in the wizard: at most 20 inputs, no typed key, path or EPSG code.
2. The same person lays 2 km of track with three curves, sets heights, chooses a visual and shapes the terrain by hand (automatic fitting is deferred).
3. Save, restart, reload: data equal, terrain hashes equal.
4. All test groups of 001–005 stay green; new groups `Railway.Editor.*` are green.
5. Error injection at each wizard step passes.
6. Win64 Shipping builds and runs without editor and Cesium code.
7. The performance table is filled with measured values.
8. No token, absolute path or licensed file in the repository (scan).
9. Owner's manual check passed.

## 5. Error scenarios to test

Disk full, folder removed, file locked, read-only asset, editor closed during generation, map changed during a task, two anchors, wrong CRS, height system missing, damaged TIFF, network lost, wrong token, two users on one asset, undo during generation, plugin missing, level without World Partition.
