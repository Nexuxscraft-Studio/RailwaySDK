# RailwayEditor — architecture

Status: Build 006.1 specification. Layout, module split, order, geometry asset and track actor were approved in principle on 2026-12-24; open questions are in [DECISIONS](DECISIONS.md). Implemented since 006.2: module `RailwayEditor` with workspace, Railway Mode, route context, extension points and validation list ([VALIDATION_AND_TESTS §2a](VALIDATION_AND_TESTS.md)). Since 006.7 also the geometry asset, the track actor and laying of track ([INTERACTIVE_TRACK_PLACEMENT](INTERACTIVE_TRACK_PLACEMENT.md)). Nothing else described here is implemented unless the text says "exists".

RailwayEditor is the authoring application for routes inside Unreal Editor. It connects existing services into guided workflows. It does not own geometry, terrain, coordinates or rendering.

## 1. How to read this folder

| Topic | Document |
|---|---|
| Modules and allowed dependencies | [MODULE_DEPENDENCIES](MODULE_DEPENDENCIES.md) |
| Interfaces | [API_SPECIFICATION](API_SPECIFICATION.md) |
| Decisions, open owner questions | [DECISIONS](DECISIONS.md) |
| Look and layout | [UI_DESIGN](UI_DESIGN.md), [EDITOR_WORKSPACE](EDITOR_WORKSPACE.md), [EDITOR_WORKFLOWS](EDITOR_WORKFLOWS.md) |
| New route | [ROUTE_CREATION_WIZARD](ROUTE_CREATION_WIZARD.md) |
| Elevation and terrain | [GEODATA_WORKFLOW](GEODATA_WORKFLOW.md), [LANDSCAPE_WORKFLOW](LANDSCAPE_WORKFLOW.md), [TERRAIN_CONFORMANCE](TERRAIN_CONFORMANCE.md) |
| Aerial imagery | [CESIUM_INTEGRATION](CESIUM_INTEGRATION.md), [NATIVE_LANDSCAPE_IMAGERY_PROJECTION](NATIVE_LANDSCAPE_IMAGERY_PROJECTION.md), [IMAGERY_COORDINATE_TRANSFORMATIONS](IMAGERY_COORDINATE_TRANSFORMATIONS.md), [IMAGERY_STREAMING](IMAGERY_STREAMING.md), [IMAGERY_LICENSING](IMAGERY_LICENSING.md) |
| Track, as built in 006.7 | [INTERACTIVE_TRACK_PLACEMENT](INTERACTIVE_TRACK_PLACEMENT.md), [TRACK_PLACEMENT_MATHEMATICS](TRACK_PLACEMENT_MATHEMATICS.md), [PARALLEL_TRACK_GEOMETRY](PARALLEL_TRACK_GEOMETRY.md), [SNAPPING](SNAPPING.md), [TRACK_CONNECTIONS](TRACK_CONNECTIONS.md), [TRACK_SELECTION](TRACK_SELECTION.md), [EDITOR_KEYBOARD_SHORTCUTS](EDITOR_KEYBOARD_SHORTCUTS.md), [BUILD006_07_VALIDATION](BUILD006_07_VALIDATION.md) |
| Track, specification | [TRACK_EDITING](TRACK_EDITING.md), [TRACK_EDITING_MATHEMATICS](TRACK_EDITING_MATHEMATICS.md), [TRACK_PERSISTENCE](TRACK_PERSISTENCE.md), [TRACK_PROFILE_EDITOR](TRACK_PROFILE_EDITOR.md), [TRACK_VISUAL_SELECTION](TRACK_VISUAL_SELECTION.md) |
| Cross-cutting | [UNDO_REDO_AND_TRANSACTIONS](UNDO_REDO_AND_TRANSACTIONS.md), [PERFORMANCE_STRATEGY](PERFORMANCE_STRATEGY.md), [VALIDATION_AND_TESTS](VALIDATION_AND_TESTS.md) |
| Sub-builds | [IMPLEMENTATION_ROADMAP](IMPLEMENTATION_ROADMAP.md) |
| Review record | [REVIEWS/BUILD006_01_REVIEW](REVIEWS/BUILD006_01_REVIEW.md), [REVIEWS/BUILD006_02_REVIEW](REVIEWS/BUILD006_02_REVIEW.md) |

Labels: **B** binding owner decision, **P** proposal, **O** open owner decision (all in [DECISIONS](DECISIONS.md)). "Measured" means that a check ran in Build 006.1 ([VALIDATION_AND_TESTS §2](VALIDATION_AND_TESTS.md)); "source" means that it was read in the code or engine source only.

## 2. Boundaries

| Module | Owns | RailwayEditor uses it for |
|---|---|---|
| RailwayCore | units, time, IDs | value types |
| RailwayDefinitions | asset classes, field validation | creating and linking assets |
| RailwayTrack | the only authoritative track geometry | building, evaluating, projecting |
| RailwayRendering | track meshes, preview, highlight | live preview and final display |
| RailwayGeo | route frame, `RouteToWorld`, tiles, block plan | every coordinate conversion |
| RailwayGeoImport | CRS, vector and raster readers | probing files |
| RailwayGeoEditor | asset writer, corridor service, Landscape generation | all terrain work |
| RailwayRenderingEditor | mesh conversion, visual validator | visual checks |
| **RailwayEditor (new)** | workspace, wizard, tools, edit operations, workflow state | — |
| RailwayMap (Build 007) | schematic map for the simulator | nothing: RailwayEditor never depends on it, and the map is never a geometry source |

The editor view with aerial imagery is the normal level viewport. It is not a map and does not anticipate RailwayMap.

## 3. Current state from the source code (exists)

| Area | Reusable today | Missing for the editor |
|---|---|---|
| Assets | `IGeoAssetWriter::CreateRouteSet` writes Geo, Terrain and Route atomically with rollback; `CreateGeoSource`; 17 registered primary types | level creation, anchor placement, one result object with all links |
| CRS | `ICrsTransformer`, `HeadingFromGridBearing`, `ComputeGroundScaleFactor`, `URailwayGeoSubsystem::MakeGeoFrame` | `SuggestCrs`, `ListCrs`, `ValidateOrigin`, projected-to-geographic entry, heading from a line. They are sketched in RailwayGeo `EDITOR_INTEGRATION` §10 but do **not** exist |
| Vector | `FGeoVectorImportService` (Probe, Import, Reimport, Draw) for KML, KMZ, GeoJSON, GPX, CSV | embedding in the wizard |
| Raster and corridor | `FRailwayTerrainCorridorService` (Plan, Analyze, Estimate, Generate, resumable, cancellable) | folder probe without a manifest, height sample at one point, common error objects instead of report strings |
| Landscape | `FRailwayLandscapeGenerator`, `IRailwayLandscapeWriter` | embankments; removing blocks of a changed corridor with a guided step |
| Track | `FTrackAlignmentBuilder`, `FTrackAlignment` (evaluate, project, sample), `FRailwayAlignmentData`, `ToDesc` | saved container, edit operations, connection solver, reverse conversion from solver result to `FRailwayAlignmentData` |
| Rendering | `URailwayTrackRenderComponent`: `SetPreviewOverride`, `CommitPreview`, `CancelPreview`, `InvalidateStationRange`, `SetHighlightRanges` | a level actor that shows an alignment **asset**. `ARailwayTrackPreviewActor` only knows presets and inline data |
| Validation | `UEditorValidatorBase` classes in GeoEditor and RenderingEditor | one result list with "go to" actions |
| UI | four separate Slate windows under Tools > Railway | a workspace |
| Undo | raster window uses one transaction; asset creation and Landscape generation are deliberately not undoable | a common rule, see [UNDO_REDO](UNDO_REDO_AND_TRANSACTIONS.md) |

`RailwayGeoSubsystem.h` and `EDITOR_INTEGRATION` still use the name `MakeRouteFrame`; the implemented function is `MakeGeoFrame`.

## 4. Structure

```mermaid
flowchart TD
    subgraph UI[Workspace and wizard]
        W[Wizard] --- S[Workspace tabs] --- M[Railway Mode and tools]
    end
    UI --> C[Route context: active route, selection, tasks]
    C --> E[Edit operations: pure functions on alignment data]
    C --> A[Workflow services]
    E --> T[RailwayTrack builder]
    A --> G[RailwayGeoEditor services]
    A --> D[Assets and level]
    M --> R[RailwayRendering preview]
    I[Imagery overlay, own module] -->|registers itself| C
    I --> P[Provider interface]
    P -. optional plugin .-> CE[Cesium adapter]
```

Four layers, each usable without the one above:

1. **Edit operations** take alignment data and return new data plus issues. No UObject, no UI, automated tests without a window.
2. **Workflow services** run long steps (index, analyse, generate) with progress, cancel and resume.
3. **Route context** (`URailwayEditorSubsystem`, an editor subsystem) knows the active route, the anchor, the selection and running tasks. Exactly one per editor.
4. **UI** shows the context and calls services. No rule lives only in a widget.

## 5. Rules

1. Every coordinate goes through the `RouteToWorld` of `ARailwayRouteAnchor`. No tool keeps its own transform.
2. A tool never writes to an alignment directly. It creates a candidate, `FTrackAlignmentBuilder` checks it, then one transaction stores it.
3. Long work runs in steps that can be cancelled between units; finished units stay valid.
4. UE splines may draw a preview, but are never read back.
5. Nothing visual that belongs only to the editor (overlay, previews, helper lines) is saved or cooked.
6. No step of route development needs C++ or Blueprints (ED-B15). An extension may be written in C++, but no workflow may require it.
7. Every message names what is wrong, where, and what to do next.

## 6. Main risks

| Risk | Effect | Mitigation |
|---|---|---|
| No released Cesium for Unreal for UE 5.9 | 006.6 may be late | adapter in its own plugin, compile spike first, defined fallback ([CESIUM_INTEGRATION §4](CESIUM_INTEGRATION.md)) |
| Commercial imagery may not be traced | imagery cannot be used for laying track | licence flag per source; own upload of official orthophotos ([IMAGERY_LICENSING](IMAGERY_LICENSING.md)) |
| Overlay in the real editor viewport with temporal upscaling not measured | shimmering edges | first gate of 006.6 |
| `ULandscapeEditorSubsystem` is experimental in 5.9 | API change | stays behind `IRailwayLandscapeWriter` |
| New viewport interactions in `UEdMode` are experimental since 5.8, old drag tools deprecated | rework | tools use Interactive Tools Framework behaviours only |
| Editor memory grows by about 60 MiB per generated tile (005.8, open) | long corridors | resumable batches; fix is part of 006.5 |
