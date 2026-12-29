# RailwayEditor — terrain conformance

Status: **deferred by the owner on 2026-12-29, not completed.** Track never changes terrain; the user shapes the layer `Artist` with the Landscape tools. The existing functions and data stay and are not developed further.

Early proposal for 006.9 (ED-O13, ED-O14). The present proposal is [Build006_09/TERRAIN_FITTING](Build006_09/TERRAIN_FITTING.md); it corrects the model of section 3. Section 3 also says that 006.5 stores the active footprint: this was **not** built.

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

`F(s)` is the underside of the trackbed minus the clearance (0.05 m today). For a grid point with distance `d` from the axis on one side and half width `w` of the formation:

- `d <= w`: target `T = F`
- `d > w`: first compare `F` with the ground at `d = w`. Ground lower: fill; ground higher: cut. Then walk outwards along the cross-section.
- fill: `T = F - (d - w) / n_fill`; up to the **first** point where `T <= ground` (toe)
- cut: `T = F + (d - w) / n_cut`; up to the first point where `T >= ground`
- behind the toe the ground stays, also when a valley further out would be below `T` again. If no toe is found within the largest width, the range is marked and not changed. Before the start and after the end of the track nothing changes; the last 5 m are blended.
- `n` is the slope ratio (run / rise) and an author input. There is no hidden default for real routes.

`Delta = T - generated height` is written to the conformance layer. Where several tracks are close, the lowest target inside any formation wins, so a neighbouring slope never covers a track. Outside all formations, where slopes meet: two fills take the higher target, two cuts the lower one, a cut and a fill keep the ground. The result does not depend on the order of the tracks.

The ground is always the generated height, never the current merged result. So a second run gives the same values.

The corridor service compares the footprint of its options with the stored one. A later terrain update **without** the footprint would mark fitted tiles as changed and overwrite the fitting. Therefore the active footprint is stored per route and used by every generation (006.5).

## 4. Limits of the Landscape

- Grid 1 m: edges of ditches and walls are not sharp. A formation of 3 m is only three to four points wide. For metre gauge this is enough for the ground, not for the visible ballast edge, which is mesh.
- Vertical walls, overhangs, tunnels and bridges are impossible in the height field. The tool marks the range and leaves the terrain.
- The 16-bit height range of the block must contain the change. Otherwise the tool reports the needed range (layout change, [LANDSCAPE_WORKFLOW §3](LANDSCAPE_WORKFLOW.md)).

## 5. Workflow

Select tracks or a station range > Fit terrain > preview with cut and fill volume, largest depth and height, marked limits > Apply. The preview is computed on the height grid and drawn as lines and coloured points; it does not touch the Landscape. Apply is a batch, not undoable; "Remove fitting" writes zero to the layer. When the track changes later, affected tiles are marked, not changed.

Data flow: RailwayTrack frames and RailwayRendering trackbed width -> RailwayEditor builds the footprint -> RailwayGeoEditor consumes it. RailwayGeo still does not depend on RailwayTrack.

## 6. Acceptance

1. Synthetic plane, straight track in cut and fill: height error at grid points at most 1 mm plus one height step (both layers are rounded separately).
2. Second run without change: identical hash.
3. Track 1 m above ground: ground below the bed at `F` (underside minus clearance), slope as entered.
4. Order of two tracks changed: identical result.
5. Existing lower-only tests of 005.7 stay green.
6. Valley behind the toe, slopes of two tracks that meet, track end: result as in §3. A terrain update after fitting keeps the fitting.
7. No change in `FRailwayAlignmentData` (hash).
