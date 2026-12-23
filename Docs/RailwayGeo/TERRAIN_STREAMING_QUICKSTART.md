# Terrain corridor quickstart (Build 005.8)

From an imported KML line and local DGM files to a Landscape corridor that
World Partition loads and unloads. Window: **Tools > Railway > Terrain
Corridor...**. The window only calls C++ services; nothing runs in Blueprints.

![Tile planner](Build005_08/tile_planner.png)

## Before you start

- A saved World Partition level with streaming enabled and One File Per Actor.
- A registered `RailwayRouteAnchor` with a route and its GeoDefinition.
- The KML imported as vector reference ([VECTOR_IMPORT_QUICKSTART](VECTOR_IMPORT_QUICKSTART.md)).
- DGM files below a configured data root, outside `Content` and outside Git.

## Steps

1. **Route:** select the anchor in the level, press *Use Selected Anchor*,
   then *New Manifest* (or pick an existing corridor manifest).
2. **KML reference:** set *Corridor > Reference*. Empty *Feature Ids* uses all
   lines; list ids to use only some of them.
3. **Width:** *Half Width Meters* is measured on **each side** of the line.
   Default 3000 m, i.e. 6 km in total.
4. ***Plan Tiles*** selects every 1020 m tile that touches the corridor.
5. ***Add DGM Files...*** or ***Add DGM Folder...*** adds a source set. Enter
   provider, licence and attribution. Set the CRS only for files that carry
   none (ASC, XYZ).
6. ***Analyse Coverage*** assigns the files by their georeferencing, never by
   file name. Green: complete, amber: partial, red: no data.
7. Click a tile to see its files, missing samples and diagnostics.
8. ***Estimate*** shows vertices, batches, memory and time.
9. ***Generate and Save...*** builds the pending tiles. Every batch is saved
   and unloaded. Cancel at any time and generate again to continue.
10. Save the level once, so that new runtime grid settings are kept.

The KML selects terrain. It never creates or changes track.

## Rules worth knowing

- **Order decides:** the first valid file in the stored order wins. A later
  file only fills NoData. Deviations above 1 cm are reported. Nothing is
  averaged.
- **No invented heights:** incomplete tiles are refused by default. *Skip
  Incomplete Blocks* and *Clip To Valid Data* leave gaps on purpose.
- **Changed settings:** after changing the corridor or a source set, analyse
  again. Only affected tiles are processed.
- **More data later:** new blocks are added and matching blocks are updated in
  place. Artist layers stay.
- **Data removed later:** existing Landscape is kept and named in the report.
- **Another block size or Z range** replaces blocks and needs *Confirm Layout
  Change*. Artist height layers are resampled; weightmaps, splines and foliage
  on those blocks are lost.

## Memory and long corridors

*Landscape Budget* limits the blocks held at once, *Source Budget* the decoded
files. The editor process still grows by about 55 to 60 MiB per generated tile
until it is restarted. For very long corridors set *Max Tiles Per Run*, restart the
editor between runs and continue; finished tiles are recognised.

## Streaming

- Leave *Runtime Grid* empty to use the level's main grid, or enter a name such
  as `RailwayTerrain` and a *Loading Range*. The tool only edits the native
  World Partition settings of the level.
- Choose a loading range of at least the track chunk radius plus one tile.
- The player controller is a streaming source by default. For a train without a
  player use the engine's `WorldPartitionStreamingSourceComponent`.
- The route anchor is always loaded, so `RouteToWorld` works without terrain.
- In the editor use the World Partition window, or the *Keep Loaded* option, to see the
  generated blocks.
