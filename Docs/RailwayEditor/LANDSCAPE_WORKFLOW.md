# RailwayEditor — Landscape workflow

Status: §1–§4 are the specification, §7 is what Build 006.5 implements and where it differs. User guide: [LANDSCAPE_QUICKSTART](LANDSCAPE_QUICKSTART.md).

## 1. States

```mermaid
stateDiagram-v2
    [*] --> Planned
    Planned --> Analysed: read coverage
    Analysed --> Generated: heights complete
    Analysed --> Skipped: heights missing, only with the option
    Analysed --> Failed: error
    Failed --> Analysed: repeat
    Generated --> OutOfDate: source, plan or settings changed
    OutOfDate --> Generated: update
    Skipped --> Analysed: new files
    Generated --> Retired: outside the corridor
```

This is the view of the panel. The states come from two fields (coverage and generation) and the list of retired tiles in `URailwayTerrainCorridorAsset` (exists).

## 2. Panel

| Part | Content |
|---|---|
| Summary | tiles complete, partial, missing, out of date; area; time of last run |
| Actions | Update plan, Check data, Generate, Continue, Show in viewport |
| Budget | memory limit, tiles per run; default values of the service |
| Details | block layout, proxy size, runtime grid, Z range, hashes |

## 3. Rules

1. Generation only through `FRailwayTerrainCorridorService::Generate`. No second path.
2. Missing heights are never invented. The default of the service is to **refuse the whole run** when a tile is incomplete. The panel offers "Skip incomplete tiles" as a visible option and lists them.
3. Before the first batch: unsaved work is saved or the run stops; the user is told that Undo is cleared.
4. Cancel works between blocks. "Continue" uses the manifest.
5. Update of the same layout rewrites only the layers `RailwayGenerated` and `RailwayConformance`. Artist layers stay.
6. A changed layout (origin, block size, Z range) deletes blocks. It needs an own confirmation with the list of affected blocks. Height layers of artists are resampled; paint layers, splines and foliage of these blocks are lost, and the dialog says so.
7. Retired tiles are never deleted automatically.
8. Existing Landscapes that RailwayGeo did not create are never changed. The generator recognises its blocks by `URailwayGeoTerrainBlockComponent`.
9. The Landscape material is a user choice at creation. The editor never changes it later; imagery does not need it (ED-B13).

## 4. New or existing level

New: World Partition level from the engine's Open World template without its Landscape, one anchor. Existing: must be a World Partition level without another anchor of the same route. Overlap with a foreign Landscape is shown before generation.

## 5. Open points from 005.7–005.10

| Point | Plan |
|---|---|
| editor memory grows about 60 MiB per tile (005.8) | measured again in 006.5 with nine tiles: about 13 MiB per tile. The cause of the older value was not looked for. The check still reserves 60 MiB per tile |
| 50–170 ms hitches in the package at the open terrain edge | stays open, not an editor topic |
| 100 km corridor not generated | performance gate in 006.10 |
| HLOD, Nanite Landscape | deferred |

## 6. Acceptance

1. Plan, check, generate, cancel and continue from the panel, with the same height hashes as the existing service test.
2. Changing one source file marks and updates only its tiles.
3. An artist layer survives an update bit by bit.
4. A foreign Landscape in the level has the same package hash before and after.

## 7. Implemented in 006.5

| Part | Where | Task |
|---|---|---|
| `FRailwayTerrainBuild` | RailwayGeoEditor, `GeoTerrainBuild.h` | check, consent, one tile per editor frame, stop, verification, rollback, terrain status |
| `RailwayEnvironment` | RailwayEditor | the five light and sky actors ([ENVIRONMENT_SETUP](ENVIRONMENT_SETUP.md)) |
| `SRailwayTerrainPanel`, `SRailwayLandscapeWindow` | RailwayEditor | settings in the wizard, window **Generate Landscape** for an open route |
| `FRailwayRouteCreation` | RailwayEditor | two new steps, journal format 3 |

Reused without a second path: `FRailwayTerrainCorridorService` (estimate, generation, manifest), `FRailwayLandscapeGenerator`, `IRailwayLandscapeWriter`, `FRailwayGeodataImport::MakeCorridorRequest`, all readers and transforms of RailwayGeo. No runtime module changed.

### Sizes that must not be mixed up

| Term | Default |
|---|---|
| source file | what the provider delivers, for DGM1 often 2 × 2 km |
| data tile | 1020 × 1020 m, on a lattice at the route origin |
| Landscape block | 4 × 4 components of 255 quads: one `ALandscape` per data tile |
| streaming proxy | 2 × 2 components: four `ALandscapeStreamingProxy` per block |
| World Partition cell | runtime grid of the level, chosen by Unreal |

One vertex per metre. 1 route metre is 100 Unreal units; Z = 0 is the height of the route origin.

### Consent for gaps

Tiles are complete, partial or missing. With gaps the generation starts only after a consent. The consent is bound to the strategy, the tiles and the content of their heights; any change asks again. Nothing is filled and the corridor is never narrowed.

### Stop, errors and rollback

| Case | Result |
|---|---|
| Stop | after the present tile; finished tiles are saved, a new run continues |
| a tile fails | its unsaved Landscapes are removed, the tile is marked as failed |
| saving fails while Landscapes are **replaced** | the new Landscapes stay unsaved in the level, because they hold the artist height layers. Save All, then generate again |
| new route, Undo Creation | removes terrain, light and all other files of the creation. Files that the user changed stay, with their group |
| existing route, Remove New Terrain | removes the Landscapes of this run while the window is open. Tiles that were updated in place keep their new heights. Replaced Landscapes cannot come back |
| Play In Editor during a rollback | the rollback waits. Another level: the rest stays and is named |
| crash of the editor | the journal marks a unit of work as open. Files of this route that it did not note are found by route ID and Landscape GUID and shown as "please check". **Tested only by a rebuilt journal, not by killing the editor**; no crash safety is claimed |

The route line and width of the checked heights are compared with the terrain settings of the route, also if only the width differs (gap of 006.4). Generation is blocked until **Take Over Values** or a new import.

### Differences from the specification

- §2: there is no "tiles per run". One tile per frame, with a check of memory and disk before.
- §1: the panel of the workspace shows the states of the quickstart, not this diagram.
- Undo history: cleared by the generation; adding light and sky from the menu can be undone.

### Limits

- A tile blocks the editor for 1.2 to 1.7 s. The progress counts tiles.
- Terrain is not loaded after opening the level until the user loads a region; that is World Partition.
- An **added** height file is not reported by itself after the check; changed and missing ones are.
- Review point N5 of 006.4 is open: two checks can clean the same cache folder. No wrong heights are possible; it costs time, or a tile cannot be generated if its source is gone too.
- Empty folders below `__ExternalActors__` remain after a rollback.
- Not generated as a whole: corridors longer than the tested 2 km with official data.
