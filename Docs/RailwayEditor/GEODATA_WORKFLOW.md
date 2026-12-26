# RailwayEditor — geodata workflow

Status: implemented in 006.4 ([quickstart](GEODATA_QUICKSTART.md)); §9 lists the result and what differs. §1 describes the state before the import fix of 2026-12-24.

## 1. Owner test of Build 005.10

**Passed on 2026-12-24:** the owner imported a KML and the four official DGM1 tiles in the UI and generated terrain near Gernrode with it. The reference line was synthetic. Reopening the level and the test track were not reported.

It took several attempts. The wizard (006.3, 006.4) has to remove these obstacles:

| Obstacle | Required |
|---|---|
| `DefinitionId is required` | suggest an ID from the file name |
| height datum missing, five fields to fill in by hand | preset "DHHN2016 (EPSG:7837)"; suggest it when the provider's `.meta` file names it |
| the same folder added three times without a notice | refuse or merge duplicates |
| 3000 m by default, but only four tiles present: 56 tiles planned, most without data | say which width the present files cover |
| `Incomplete or unsafe Provenance` | name the missing field and the date format; preset for LVermGeo ST |
| only incomplete tiles are listed in the report | say which tiles are complete |

The analysis below describes the state before the import fix (ED-O16).

| # | Problem | Cause in the code | Solution |
|---|---|---|---|
| 1 | many assets by hand | each window expects existing assets | wizard creates and links them |
| 2 | Geo, Terrain, TerrainData unclear | internal classes in the UI | one "Terrain" entry, classes in Details |
| 3 | CRS field by field | raw structs in the details view | presets, embedded CRS of the file |
| 4 | data root key | must be typed in the raster window | created from the chosen folder |
| 5 | raster importer does not take files from the data root | field `Files` is a plain list without connection to the root | folder scan |
| 6 | list filled row by row | same | multi-select dialog and folder scan |
| 7 | import and Landscape in separate dialogs | two windows | one terrain page |
| 8, 9 | too many internals, too complex | windows mirror the service structs | workspace |

The corridor window already has "Add folder" and "Add files" with an automatic data root. The raster window, which the owner used, does not.

## 2. The two messages

**`Data root 'None' is not mapped on this machine.`** The field Data Root in the raster window was empty. `ResolveDataRoot(NAME_None)` returns nothing and the message prints the empty key. Confirmed in the code.

**`The file is not inside data root 'DGM1'.`** `FGeoVectorImportService::MakeRelative` makes the path absolute, normalises it, and compares it with the root. The same logic was run with 15 inputs:

| Input | Result |
|---|---|
| absolute with `/` or `\`, other upper/lower case, subfolder, `sub/../`, relative path from the file dialog | accepted |
| **empty row in the list** | refused |
| **file name only**, path relative to the data folder | refused |
| path in quotation marks (Explorer "Copy as path"), leading space | refused |
| the data folder itself | refused |
| neighbour folder (also `DGM1_other`), parent folder, other drive | refused, correct |

So slashes, case and subfolders are not the cause. A relative entry is resolved against the engine's `Binaries/Win64` folder, not against the data folder, and every case gives the same text. Which of these inputs the owner used is not known. The check itself works correctly; the reading of the input and the message do not.

## 3. New path rules (ED-P09)

The check stays and becomes stricter in one point (6).

1. Trim spaces and one pair of quotation marks. An empty row is reported as "row N is empty".
2. The file dialog can return a path relative to the engine folder. Such a result is made absolute **when it is chosen**. A typed or old relative entry is read relative to the data folder first; if no file is there, relative to the engine folder as today. Both results go through the same check.
3. Absolute, normalised, `..` collapsed, compared by whole path parts, without case on Windows. A name such as `DGM1_other` never matches `DGM1`.
4. The stored value is the relative path; it must pass `IsSafeRelative` as today.
5. The file is opened by the **checked** path. Today the raster window and the vector import check one string and open the original one.
6. New: links. One shared function opens the file, asks Windows for the final path of the **open file** (after junctions, symbolic links, `subst` and network paths), compares it with the final path of the root, and the readers use this open file. So nothing can be exchanged between check and reading. It replaces the separate checks in the raster window, vector import, corridor (single files and folder scan) and geoid files. Readers that need a file name must be changed or keep the file open without write sharing.

| Case | Message |
|---|---|
| no folder | "No data folder is selected." [Choose folder] |
| key unknown on this PC | "Data folder 'DGM1' is not set on this computer." [Choose folder] |
| folder missing | "The folder of 'DGM1' does not exist any more." [Choose folder] |
| empty row | "Row 2 is empty." [Remove] |
| file missing | "'x.tif' was not found in data folder 'DGM1'." |
| outside | "'x.tif' is outside data folder 'DGM1'." [Add its folder] [Remove] |
| link leaves the folder | "'x.tif' is a link to a place outside data folder 'DGM1'." |

Messages show the key and the relative part. The full path appears only in the dialog, never in logs, reports or assets.

## 4. Automatic data roots

- The user chooses a folder. If it lies in a known root, that root and the relative path are used. Otherwise a new key is made from the folder name after one confirmation.
- The logic exists as `RootFor` in the corridor window. It moves into a service (`FRailwayDataRoots`), uses the same comparison as §3, and handles files from several folders. Today only the folder of the first chosen file is considered.
- The dialog always shows the full folder and asks for confirmation. A whole drive, a network share root, the user profile and the Windows or program folders are refused as data folder, otherwise the check would protect nothing. The same holds for [Add its folder], which adds a **second** root and never widens the first.
- The mapping stays per user in the editor settings. A second computer only needs [Choose folder].

## 5. Index

| Step | Content |
|---|---|
| Find | `.tif`, `.tiff`, `.asc`, `.xyz` for heights; `.kml`, `.kmz`, `.geojson`, `.gpx`, `.csv` for lines; subfolders included |
| Read | size, date, SHA-256, format, CRS, bounds, spacing, NoData share, height range |
| Reuse | today every run hashes every file. Proposal: remember size and date, with "Check again" for all. This needs a new field in the manifest and can miss a file that was changed with the same size and date, so generation always hashes |
| Duplicates | same SHA-256: used once, second named |
| Overlap | first valid sample in list order wins (rule from 005.8); the order can be changed; a difference above 0.01 m in the overlap is a warning (exists) |
| Changed or missing | affected tiles become "out of date" |

Existing readers only; no new format in Build 006. Archives (`.zip`) are not opened: "Please unpack the archive first." Limits stay as they are: 256 MiB per file; 32 million samples per import in the raster window; memory budget in the corridor service.

Missing CRS or height system: asked once per folder and stored as assigned by the user. Provider, licence and attribution are mandatory before anything is created (GEO-D13). An `.xml` or `.meta` file beside the data is offered as text, never taken over by itself.

## 6. Assignment

Reuses 005.8 and 005.10: corridor from the reference line, 1020 m data tiles on the lattice at the route origin, files assigned by coordinates.

1. Reference line and width give the tiles.
2. Files are indexed.
3. Tile bounds are transformed to the CRS of each file.
4. Files are assigned; file names play no role.
5. Coverage per tile: complete, partial, missing.
6. Missing areas are listed with coordinates and, for 2 km official tiles, with a suggested tile name when the naming rule of the provider is configured.
7. The plan goes to [LANDSCAPE_WORKFLOW](LANDSCAPE_WORKFLOW.md).

## 7. Six different things

| Term | Size | Owner |
|---|---|---|
| Source tile | file of the provider, for example 2 km | provider |
| Data tile | 1020 m | RailwayGeo |
| Landscape block | 4 x 4 components by default, one per data tile | RailwayGeoEditor |
| Streaming proxy | 2 x 2 components | Unreal Landscape |
| World Partition cell | runtime grid | Unreal |
| Rendering chunk | about 200 m of track | RailwayRendering |

The UI shows "tiles" for data tiles only. No track tiles are introduced (ED-B07).

## 8. Acceptance

1. The four official DGM1 files of the 005.10 test are imported by choosing one folder, without typing a key or path.
2. All 15 path cases, a file picked with the "…" button, too wide data folders, plus junction, symbolic link, `subst` and network path have an automated test with the expected text.
3. A second check on unchanged files decodes no file.
4. **The owner repeats the manual 005.10 check successfully.** (import and terrain: done on 2026-12-24)

## 9. Implemented in 006.4

One service, two users: the wizard (pages Reference and Elevation) and **Import Geodata** for existing routes.

| Part | Where | Task |
|---|---|---|
| `FRailwayDataRoots` | RailwayGeoEditor | folder to key and relative path, link check |
| `FRailwayGeodataCheck` | RailwayGeoEditor | reads files, lists lines, plans the corridor, measures coverage; no asset, no level |
| `FRailwayGeodataImport` | RailwayGeoEditor | reference asset and corridor manifest from checked inputs |
| `FRailwayGeodataUpdate` | RailwayGeoEditor | import into an existing route with rollback |
| `FRailwayGeodataSession`, `SRailwayGeodataPanel` | RailwayEditor | state and user interface |

Readers, coordinate transforms, corridor plan, coverage and manifest are those of 005.3 to 005.10. No GIS or terrain algorithm was added. The corridor window uses the same data roots.

### Coordinate systems

1. The statement in the file wins. A different value of the user is reported as a contradiction and the file is not used.
2. A missing system must be chosen. A `.meta` file beside the data is shown as a suggestion and used only after a click.
3. An unknown height system is never assumed.
4. KML and KMZ are WGS 84. Setting WGS 84 and ETRS89 equal (about 1 m) needs a consent, separately for line and heights.

The list shows for every file whether a system comes from the file or from the user.

### Coverage

A tile is complete only if every sample has a height. NoData stays NoData. The "complete up to" distance is measured from the line to the nearest sample without a height, and is 0 if the line itself has a gap. Edges of gaps are measured at full resolution, their inside at about 10 m.

### Which partial results stay

| Case | Result |
|---|---|
| check cancelled or failed | no asset; finished file results are reused by the next check |
| new route, stop or error during the import | finished steps stay in the journal; Continue, Undo or Keep. An unfinished manifest is not saved |
| existing route, cancel or error | all or nothing: new assets are removed, changed ones restored |
| existing route, user edits the terrain settings or manifest meanwhile | the edit stays, the import is refused |
| existing route, crash while saving | reference and manifest may be new and the terrain settings old. The route check reports a different or missing line (`Geodata.LineMismatch`), a new import repairs it. Since 006.5 a different width alone is reported too |

Assets without write access or with unsaved changes are refused before anything is written. Raw files are never changed.

### Differences from the specification

- §5: no size and date shortcut. Every check hashes the files; decoding is skipped for unchanged ones.
- §5: overlap warnings come from the corridor service and appear in the report only.
- §6.6: the needed area is shown as coordinates; no tile names of providers are suggested.
- §3: junctions are tested. Symbolic links, `subst` and network paths use the same check but were NOT RUN.
- `SampleSourceHeight` ("height from elevation data") is not implemented.
- Listing a folder runs in one frame. A very large folder can stop the editor for a moment (not measured).

### Provenance

Provider, product, licence, attribution and dates are required before anything is created. The presets hold only facts that were checked: LVermGeo Sachsen-Anhalt DGM1 (dl-de/by-2-0, terms of use 5.0), OpenStreetMap, own line. Dates and reviewer are never filled in. The MIT License does not cover geodata.

## 10. Handover to 006.5

Terrain generation takes the checked geodata without asking again:

```cpp
FRailwayCorridorRequest Request;
FText Why;
if (FRailwayGeodataImport::MakeCorridorRequest(Route, World, Request, Why))
{
    // FRailwayTerrainCorridorService: Estimate, Generate, as the corridor window does
}
```

It returns false with a text for the user if geodata is missing, out of date, not unique, without any heights, or if the level does not contain exactly one anchor of the route. Contained: anchor, manifest with line, width, sources, CRS, hashes, coverage per tile. Not contained: a consent for tiles with gaps. 006.5 has to ask for it and must not fill gaps.

006.5 adds a step after "Import and assign the geodata" to the creation journal (`ERailwayCreationStep`) and raises its format number.

Done in 006.5, see [LANDSCAPE_WORKFLOW §7](LANDSCAPE_WORKFLOW.md). The gap in the table of §9 is closed: a different width alone is now reported and blocks the generation.

### Create default environment (implemented in 006.5)

An option on the Level page and a command in the workspace ([ENVIRONMENT_SETUP](ENVIRONMENT_SETUP.md)). It creates Directional Light, Sky Atmosphere, Sky Light, Volumetric Clouds and Exponential Height Fog.

- For each of the five kinds: if the level already has such an actor, nothing is created and nothing is changed.
- The actors are ordinary, freely editable Unreal actors without link to the SDK.
- They are written to the journal like the anchor, so that Undo removes only own, unchanged ones.
- It is not a weather or time-of-day system.
