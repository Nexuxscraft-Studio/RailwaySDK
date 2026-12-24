# RailwayEditor — terrain conformance

Status: proposal for 006.9 (ED-O13, ED-O14).

## 1. Today (exists)

`ConformanceDelta` lowers the terrain under a footprint to the underside of the trackbed minus 0.05 m clearance, with a linear blend of 5 m. It never raises terrain. The footprint is a JSON file with one polyline, constant widths and one offset, chosen by hand. The result goes to the edit layer `RailwayConformance`.

## 2. Missing

| Gap | Proposal |
|---|---|
| footprint by hand | generated from the alignment and its trackbed definition |
| constant width | stations with own left and right width |
| no fill | second rule: raise terrain up to the formation level |
| no slopes | slope left and right for cut and for fill, up to the natural ground |
| no limits | maximum depth, height and width; above them stop and mark (bridge, tunnel, wall) |
| batch per tile | affected tiles from the footprint bounds |

## 3. Model

For a grid point with distance `d` from the axis on one side, half width `w` of the formation and formation level `F(s)`:

- `d <= w`: target `T = F`
- `d > w`, fill: `T = F - (d - w) / n_fill`; used while `T > ground`
- `d > w`, cut: `T = F + (d - w) / n_cut`; used while `T < ground`
- otherwise the ground stays. `n` is the slope ratio (run / rise) and an author input. There is no hidden default for real routes.

`Delta = T - generated height` is written to the conformance layer. Where several tracks are close, the lowest target inside any formation wins, so a neighbouring slope never covers a track. The result does not depend on the order of the tracks.

The ground is always the generated height, never the current merged result. So a second run gives the same values.

## 4. Limits of the Landscape

- Grid 1 m: edges of ditches and walls are not sharp. A formation of 3 m is only three to four points wide. For metre gauge this is enough for the ground, not for the visible ballast edge, which is mesh.
- Vertical walls, overhangs, tunnels and bridges are impossible in the height field. The tool marks the range and leaves the terrain.
- The 16-bit height range of the block must contain the change. Otherwise the tool reports the needed range (layout change, [LANDSCAPE_WORKFLOW §3](LANDSCAPE_WORKFLOW.md)).

## 5. Workflow

Select tracks or a station range > Fit terrain > preview with cut and fill volume, largest depth and height, marked limits > Apply. The preview is computed on the height grid and drawn as lines and coloured points; it does not touch the Landscape. Apply is a batch, not undoable; "Remove fitting" writes zero to the layer. When the track changes later, affected tiles are marked, not changed.

Data flow: RailwayTrack frames and RailwayRendering trackbed width -> RailwayEditor builds the footprint -> RailwayGeoEditor consumes it. RailwayGeo still does not depend on RailwayTrack.

## 6. Acceptance

1. Synthetic plane, straight track in cut and fill: height error at grid points at most 1 mm plus half a height step.
2. Second run without change: identical hash.
3. Track 1 m above ground: ground below the bed at the formation level minus clearance, slope as entered.
4. Order of two tracks changed: identical result.
5. Existing lower-only tests of 005.7 stay green.
6. No change in `FRailwayAlignmentData` (hash).
