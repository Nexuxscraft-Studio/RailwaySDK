# RailwayGeo 005.7 — Landscape quickstart

Generate native Unreal Landscapes directly from a height field imported with
[Build 005.5](RASTER_IMPORT.md). No external heightmap, no QGIS mosaic. UE 5.9,
Win64 editor only; cooked games load and stream the saved landscapes.

## Before you start

1. A route with a geographic definition and a `RailwayRouteAnchor` in the
   level (yaw-only rotation, unit scale). Its actor transform is the single
   `RouteToWorld` (GEO-D21); no second georeference exists.
2. A `RailwayTerrainDataAsset` filled by Tools > Railway > Import Terrain Raster.
   Several DGM tiles are mosaicked there: the first valid file wins, aligned
   differences above 1 cm raise RAS-OVERLAP, missing data stays NoData. The
   Landscape generator adds no overlap logic of its own.
3. For World Partition: open or create a partitioned level. Save it under
   /Game before saving the generated landscape.

## Workflow

Tools > Railway > Generate Landscape from Terrain...

1. **Route** — select the anchor in the Outliner and press *Use Selected
   Anchor*, or pick it in the Anchor field.
2. **Height field** — pick the imported `RailwayTerrainDataAsset`. Its origin
   group and vertical CRS must match the route; otherwise reimport.
3. **Region** — *RouteBounds* (route metres, X forward, Y right), *FullTerrain*
   or *Corridor* (an imported vector source and feature id; blocks without a
   corridor vertex are not generated). The rectangle snaps outward to whole
   Landscape components on a lattice anchored at the route origin, so block
   keys and borders do not depend on which tiles were imported. Edge
   components that reach past the data count as missing heights (see NoData).
4. **Landscape settings** — quads per section (7…255), sections (1/2),
   components per block (one `ALandscape` per block; at most 16 in World
   Partition), components per streaming proxy, vertical headroom for artist
   edits, NoData policy and optional material. With 255 quads at 1 m a full
   block of 16 components is 4080 m (4081² vertices).
5. **Analyze** — shows extent, raster resolution, route Z and NHN height range,
   blocks and components, missing heights, seam-group Location.Z and Scale.Z
   with quantization step, estimated editor memory, conformance status and
   whether generation is new, in-place or a layout change. The memory estimate
   comes from one measured 4081² block (about 270 B retained and 310 B peak per
   vertex in the editor process); treat it as a guide, not a bound.
6. **Generate** — analyses again and shows a confirmation that names the
   layout changes and untouched blocks, then creates or updates the blocks.
   *Confirm Layout Change* applies to that one Generate and is cleared after it. *Focus* frames them. *Query Z* compares the
   height field with the Landscape collision at the query position.
   *Save Level* writes the level and its external actor packages.

## NoData

Landscape vertices always carry a height, so missing data is never silently
replaced. *Refuse* (default) stops with the number of missing vertices and the
first affected block. *SkipIncompleteBlocks* leaves out every block with a
missing vertex. *ClipToValidData* shrinks each affected block to its largest
rectangle of components with complete data, typically at the edges of the
data. *Analyze* previews the kept components per block. It also warns how
many components are clipped and how many valid height samples of the
region the landscape will not cover; the Generate confirmation repeats
this. No height is invented. *FillFlagged* fills from the nearest valid sample (deterministic)
and records the filled count per block on its `RailwayGeoTerrainBlock`
component.

Technical limitations: components cannot be deleted individually in UE 5.9
(the deletion routine is private to the Landscape editor mode), and NoData
visibility holes are not implemented. Use smaller blocks, a tighter region
or *ClipToValidData*.

## Edit layers and regeneration

Each block has the edit layers `RailwayGenerated` (absolute heights, locked),
`RailwayConformance` (additive lowering under an optional trackbed footprint,
locked) and `Artist` (yours). Paint and sculpt only on `Artist` or further
layers you add above it.

- Only blocks inside the selected region are touched. Blocks of the same
  route outside it are never modified or deleted; new neighbouring blocks
  reuse their Location.Z/Scale.Z when the heights fit.
- **In-place** (same layout, same Z range fits): only the two locked layers are
  rewritten; artist layers, weightmaps and foliage stay.
- **Layout change** (region, quads, components, grid, origin or Z range):
  refused until *Confirm Layout Change* is set. Artist height layers are
  exported and resampled onto the new blocks; weightmaps, target layers,
  splines and foliage are reported as lost.
- Any failure removes new landscapes, restores rewritten layers and leaves
  the previous blocks and their records untouched; the report names anything
  it could not undo. The undo history is cleared after every run that wrote
  something. Nothing is saved until you save.

## Trackbed footprint (optional)

A JSON file `{"format":"RailwayTrackbedFootprint","version":1,"units":"m",
"frame":"route","polyline":[[x,y,zProfile],...],"leftHalfWidth":…,
"rightHalfWidth":…,"undersideOffset":…,"sourceHash":"…"}`. The conformance
layer lowers terrain to underside minus clearance inside the half widths and
blends to zero across the blend width. Terrain never changes track geometry
(GEO-D11). An exporter from RailwayTrack is not part of 005.7.

## Accuracy

Scale.XY = 100 × cell size (cm). One Location.Z/Scale.Z per generation (seam
group); Scale.Z is chosen from the height range plus headroom and rounded up to
1/1024. Heights are stored in steps of Scale.Z/128 cm; the maximum quantization
error is Scale.Z/256 cm plus float32 rounding. Example: Gernrode, 50 m headroom,
Scale.Z 21.14, step 0.165 cm. Landscape is a visual and collision
representation, never the geometric authority for track or physics.

Attribution for official data: © GeoBasis-DE / LVermGeo ST (dl-de/by-2-0).
Keep geodata outside the repository.

## Whole corridors

For terrain along a complete line use the corridor window of Build 005.8:
[TERRAIN_STREAMING_QUICKSTART](TERRAIN_STREAMING_QUICKSTART.md).
