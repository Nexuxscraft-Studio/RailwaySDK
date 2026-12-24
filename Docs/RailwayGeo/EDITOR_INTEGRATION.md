# RailwayGeo — editor integration and authoring workflows

Status: Build 005.1 specification (proposed), written after the RailwayEditor review (EDT-REV-1…21). Engine facts were read from the installed UE 5.9 sources (`LandscapeEditorSubsystem.h`, `LandscapeScriptUtils.h`, `Landscape.h`, `CoreMiscDefines.h`). Nothing here is implemented. The full Route Creation Wizard UI is out of scope; these are the services and rules it will use.

## 1. Route anchor — GEO-D21 extension, owner decision GEO-O17

Today every `ARailwayTrackPreviewActor`/`URailwayTrackRenderComponent` uses its own transform as `RouteToWorld` and references an alignment, not a route definition. A single placement therefore needs an explicit owner:

- `ARailwayRouteAnchor` (RailwayGeo, GeoUnreal; `bIsSpatiallyLoaded = false`, always loaded under World Partition) holds `TSoftObjectPtr<URailwayRouteDefinition> Route` and the authoritative `RouteToWorld` (its actor transform; rigid; **yaw-only** when the route has Landscape terrain, because Landscape data APIs reject tilted landscapes).
- Geo-owned actors (generated Landscape blocks via an attached `URailwayGeoTerrainBlockComponent`, far-terrain actors) store the route `DefinitionId` and their block key and are validated individually against the anchor (actor-level validation works for external actor packages without loading the whole world).
- Track hosts (RailwayTrack/RailwayRendering actors) are **not** changed in 005.x. Associating them with a route anchor (e.g. a `RouteDefinitionId` property on the host) would be a change request to those modules; until then the 005.2 validator covers Geo-owned actors only and offers a manual "check track hosts against anchor" command that compares transforms of selected track actors. GEO-O17 asks the owner to approve the anchor and, separately, the later change request.
- One anchor per route; a world may contain several anchors (several routes). `URailwayGeoSubsystem` keys its state by route `DefinitionId` (frame, RouteToWorld, height-field snapshot) instead of assuming one route per world.

## 2. Module responsibilities for authoring

| Concern | Module | Notes |
|---|---|---|
| Parsing, CRS registry, sampling in source CRS, proposed field values | RailwayGeoImport | returns payloads + issues; never creates or modifies assets; no UnrealEd |
| Asset creation/modification, transactions, Landscape writes, validators, commands | RailwayGeoEditor | through `IGeoAssetWriter` and `IRailwayLandscapeWriter` |
| Uncooked commandlets | RailwayGeoImport (no Landscape) / RailwayGeoEditor (Landscape) | commandlets use `CreatePackage`/`SavePackage` without undo |
| World-independent route frame | GeoUnreal `MakeRouteFrame(const URailwayGeoDefinition&) -> TGeoResult<FRouteFrame>` | for editor tabs and RailwayMap tools without a world |

## 3. Asset creation and undo — EDT-REV-3

- Creating definitions (Geo, Terrain, GeoSource) is **atomic and not undoable**: validate everything first, create all packages, and delete the newly created packages if any step fails. The UI says so before committing.
- Later property edits use `FScopedTransaction` + `Modify` + `PostEditChange` (RailwayRenderingEditor pattern) with undo/redo automation tests.
- Imports update an existing GeoSource only on success, in one transaction at the end; cancelled or failed imports leave assets unchanged (files: temp then rename).

## 4. Origin protection — EDT-REV-4/5

- `bOriginLocked` is `VisibleAnywhere`; only the wizard (sets it on completion) and "Change Route Origin" toggle it.
- Edits are blocked in `CanEditChange` for the origin group while locked. Because Python/C++/paste can bypass `CanEditChange`, the definition stores `OriginGroupHash` (recorded at lock time) and `Validate` fails if the origin group no longer matches it.
- "Resolve CRS" action: allowed while locked, only for `GeographicCrs`/`VerticalCrs` with `Resolution ∈ {Unresolved, MigratedFromToken}`, without changing other values; records `AssignedByUser`/`Resolved` in a transaction and updates the hash. This is the consumer migration path of DATA_DEFINITIONS §3.3.
- Two distinct tools:
  - **Upgrade Geo Definition Schema** — schema 1 → 2 resave (DATA_DEFINITIONS §3.2).
  - **Change Route Origin** — edits the origin group. Dry-run report first (affected manifests, tiles, Landscape blocks, edit layers, reference lines); then a non-undoable batch with mandatory source-control checkout and save; invalidates manifests atomically; applies the regeneration policy of §6; never edits track data. Tests: track data byte-identical; origin hash updated; "terrain out of date" validator fires until regeneration.

## 5. Landscape writing — EDT-REV-6/7/9/10/19

Engine facts: `ULandscapeEditorSubsystem` is `UE_EXPERIMENTAL(6.0)` (deprecation-style warning under `UE_VALIDATE_EXPERIMENTAL_API`); its errors are raised as script errors that are **silent from C++ without a script frame** (only logged); `ImportHeightmapFromFile`, `SetHeightmapData` and `DeleteLandscape` return void. The bottom edit layer holds absolute heights; other layers are additive relative to Location.Z. `CreateLandscape` makes one layer named "Layer"; more layers need `ALandscape::CreateLayer`. Writes to locked layers raise. Data APIs refuse unloaded proxies and tilted landscapes. Merged reads raise in commandlets and with `-NullRHI`.

Rules:

1. All access goes through an internal `IRailwayLandscapeWriter` (RailwayGeoEditor) with `PRAGMA_DISABLE_EXPERIMENTAL_WARNINGS` locally and a fallback implementation (`ALandscapeProxy::Import` + `CreateLayer`) behind the same interface.
2. Pre-validate every documented raise condition (editor world, layer exists and unlocked, full residency via `HasUnloadedComponentsInRegion`, value count, finite values, yaw-only rotation) and **read back** each written layer with `GetHeightmapData`, comparing stored values exactly. A forced-failure automation test proves errors are reported.
3. Prefer `SetHeightmapData` with in-memory stored values on the named layer. If files are used: single-file exact import only, files in `Intermediate/RailwayGeo/`, deleted after verification (per-proxy tile sets import only with inexact resampling).
4. Layer order: **[0] Generated** (absolute heights, locked), **[1] Conformance** (additive negative delta computed from the generated heights and the trackbed footprint at generation time, locked), **[2+] Artist** layers. Conformance is not a clamp: artist layers can raise terrain again; a validator compares the merged result with the trackbed underside (warning listing offending layers) in a rendering editor session.
5. Hashes (manifest, origin group, footprint, block key) are stored on `URailwayGeoTerrainBlockComponent` attached to each generated `ALandscape` (edit layers only have names).
6. Generation is a **block-by-block, non-undoable batch**: load the block region (`UWorldPartitionEditorLoaderAdapter`), write, verify, check out and save the dirty external packages, `GEditor->ResetTransaction` (user is warned beforehand), unload, restore the user's loaded regions. Cancellable between blocks; resumable from the manifest. Peak memory per block recorded in GEO-PB-07.
7. Placement with rotation: `Location = minCorner + R·(half·Scale.XY)` with R = RouteToWorld rotation (yaw-only). Validator: Landscape rotation/translation equal RouteToWorld composed with the block offset; `Scale.XY = 100 · cell size`, `Scale.Z` per seam group (the "scale 1" rule applies to RouteToWorld, not to Landscape actors).

## 6. Regeneration policy — EDT-REV-8

- **In-place** (same block layout): rewrite layers 0–1 only; artist layers, weightmaps, splines and foliage stay.
- **Layout-changing** (levels, `TileOriginRouteMeters`, Landscape settings, origin or block size changed): destructive, explicit confirmation; artist edit layers and weightmaps are exported before deletion and re-imported with resampling where possible; losses (splines, foliage, non-resampleable layers) are reported.
- The validator flags layout mismatch between the terrain definition and existing blocks ("terrain out of date").

## 7. Validators and data checks — EDT-REV-11

- Validators use cheap file stamps (size + modification time, cached per file key) and report "unverified" when changed; full SHA-256 runs only in "Verify Geo Source Data" (command/commandlet with progress and cancellation).
- PROJ registry handle cached per editor session; registry checks skipped during cook.

## 8. Import UX — EDT-REV-12/13

- Long imports run on workers with `FAsyncTaskNotification` (non-modal) and `FMessageLog("RailwayGeo")` entries with asset tokens; cancelled on editor shutdown, map change and PIE start.
- Reports are written to `Saved/RailwayGeo/Reports/` (shareable, paths shown as `<DataRoot:Key>/relative`); a summary is stored on the asset.
- "Reimport Geo Source" Content Browser action; "terrain out of date" validator warning comparing manifest hashes.
- DataRoot mapping: `URailwayGeoDataSettings : UDeveloperSettings` with `config = EditorPerProjectUserSettings`, map FName → folder; unmapped key ⇒ prompt in wizard/import; commandline override `-RailwayGeoDataRoot=Key=Path` for commandlets/CI; the folder must exist and be readable; absolute paths never appear in logs, reports or provenance (redacted to `<DataRoot:Key>`).

## 9. Trackbed footprint contract — EDT-REV-14

`FTrackbedFootprint { route-frame polyline (m, double), left/right half-widths (m), underside offset below the profile reference line (m), source hash }`, stored as a versioned asset or JSON file under the terrain definition. RailwayGeoEditor consumes it and does **not** link RailwayTrack. Producers: the later RailwayEditor; for 005.7 a test fixture and a minimal export command placed in a module that may depend on RailwayTrack (RailwayRenderingEditor already depends on rendering/track data) — the exact host of that command is decided in 005.7 (change request if it touches RailwayRenderingEditor).

## 10. Wizard service contract — EDT-REV-2/17/21

> State 2026-12-24: of this sketch `CreateRouteSet`, `HeadingFromGridBearing`, `ComputeGroundScaleFactor` and `MakeGeoFrame` (here called `MakeRouteFrame`) exist. The others are not implemented; RailwayEditor plans them in 006.3 and 006.4 ([ROUTE_CREATION_WIZARD](../RailwayEditor/ROUTE_CREATION_WIZARD.md)).

All services are synchronous on the game thread unless marked async (async ones take an `FGeoCancelToken` and report progress). Results are `FGeoImportResult<T>` with an issue list.

| Step | Service (module) | Signature (sketch) |
|---|---|---|
| 1 Route identity | Editor | `ValidateRouteIdentity(FName DefinitionId, FText DisplayName, FString PackagePath)` — uniqueness per type |
| 2 Fictional? | Editor | branch: `bHasGeographicReference = false` skips steps 3–8 (heading for north arrow only) |
| 3 CRS | Import | `SuggestCrs(double LatDeg, double LonDeg) -> TArray<FCrsCandidate>` (area of use); `DescribeCrs`, `ListCrs(FCrsFilter)` |
| 4 Origin | Import | `ValidateOrigin(FGeoPoint, FRailwayCrsReference)`, `ConvertProjectedToGeographic(E, N, Crs)` |
| 5 Sources | Import (async) | `ProbeSourceFolder(FName DataRootKey, FString Rel) -> FGeoSourceProbe` (formats, CRS, bounds, licence fields to fill) |
| 6 Start height | Import | `SampleHeightInSourceCrs(Source, LatDeg, LonDeg) -> FHeightSample` (source-CRS point sampler, before any route tiles exist); user confirms |
| 7 Scale | Import | `ComputeGroundScaleFactor(Origin, H0, VerticalCrs) -> {K0, SourceRecord}`; needs PROJ + geoid grid; otherwise user chooses Ellipsoid or accepts an approximation |
| 8 Heading | Import | `HeadingFromGridBearing(Bearing, Crs, Origin)` (ψ = β + γ_P); `HeadingFromReferenceLine(GeographicLine, ERule)` with rule = chord start→end (default) or first-segment, always confirmed |
| 9 Frame | GeoUnreal | `MakeRouteFrame` from the provisional definition |
| 10 Reference line + corridor | Import | `TransformLineToRoute(Line, Frame)`, `EstimateCorridor(RouteLine, Bands) -> {tiles, memory, disk}` |
| 11 Terrain settings | Editor | levels/band presets (GEO-O15), `FRailwayLandscapeSettings` |
| 12 Placement | Editor | target world (WP or not), anchor creation, RouteToWorld translation proposal (route centroid) |
| 13 Create | Editor | `IGeoAssetWriter::CreateRouteSet(...)`: Route, Geo, Terrain (+ links), atomic (§3), provenance and DataRoot mapping checked |

Route name/ID belong to `URailwayRouteDefinition`; the wizard creates or links it and sets `Geo` and the optional `Terrain`.

## 11. RailwayMap support types — EDT-REV-15

- GeoCore (engine-free): `FGeoBounds` (lat/lon min/max, antimeridian flag), `IMapProjection` (`RouteFrameMap`, `WebMercatorMap`, `GeographicMap`), `FMapTileKey {Z, X, Y}`.
- GeoUnreal: `FGeoCoordinateDisplay` (formatted lat/lon/H with CRS names), `MapToWorld`, texture-backed `FGeoRasterImage` (pre-warped).
- Warping of orthophotos into route-frame tiles is **offline** (PROJ, uncooked). Runtime maps use a cooked derived container `URailwayMapOverlayData` (reference lines in route frame, warped raster tiles, attributions) referenced from the terrain definition or a later map definition.

## 12. Cooking detail — EDT-REV-18

`FRailwayTerrainSourceUse` (soft references to editor-only GeoSource assets) lives inside `WITH_EDITORONLY_DATA` in `URailwayTerrainDefinition`; `IsDataValid` resolves it only in the editor; a cook test confirms no never-cook references remain.
