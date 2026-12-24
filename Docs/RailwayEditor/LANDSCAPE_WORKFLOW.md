# RailwayEditor — Landscape workflow

Status: specification for 006.5. The services exist since 005.7/005.8; this document describes how the editor guides them.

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
| editor memory grows about 60 MiB per tile | find the cause in 006.5; until then the panel limits tiles per run and suggests a restart |
| 50–170 ms hitches in the package at the open terrain edge | stays open, not an editor topic |
| 100 km corridor not generated | performance gate in 006.10 |
| HLOD, Nanite Landscape | deferred |

## 6. Acceptance

1. Plan, check, generate, cancel and continue from the panel, with the same height hashes as the existing service test.
2. Changing one source file marks and updates only its tiles.
3. An artist layer survives an update bit by bit.
4. A foreign Landscape in the level has the same package hash before and after.
