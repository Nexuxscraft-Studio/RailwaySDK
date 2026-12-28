# Build 006.9 — terrain fitting

Status: **proposal, nothing implemented.** Replaces the model of the earlier draft [TERRAIN_CONFORMANCE](../TERRAIN_CONFORMANCE.md), sections 3 and 5, if approved.

- **Terrain Snap** reads the ground to set the height of a track. It never changes the Landscape.
- **Terrain Fitting** (conformance) changes the ground to fit a finished track. It never changes the track.

## 1. Control

Each track has ranges with a mode. The default is *Keep Terrain*: nothing ever changes without a decision by the user.

| Mode | Effect |
|---|---|
| Keep Terrain | no change. Also for bridges and tunnels |
| Cut | only lowers |
| Fill | only raises |
| Cut and Fill | both |

For each range: slope for cut and fill (left and right may differ) and the largest depth, height and width. All are required; there are no hidden defaults.

**Limits protect against forgotten bridges and tunnels.** If a range exceeds a limit, or a slope finds no ground within the largest width, *Apply* is refused and names the stations. The user raises the limit, changes the heights or chooses *Keep Terrain* there. Steep track itself is never refused.

**Borders between ranges**

- Same mode, other slopes: the slopes run linearly from one value to the other over a length shown in the settings, so no step appears.
- Other mode: this is an end of the fitting (section 3, *Ends*).
- Towards *Keep Terrain* the user chooses the end type. **Slope:** the embankment runs out below the bridge; the length is shown in the preview. **Abutment:** the ground ends at the border, and the tool names the height of the wall that is needed.

## 2. Where the change is written

| Way | Result |
|---|---|
| **Own calculated values in the existing additive layer `RailwayConformance`** | **recommended**: exact, repeatable, can be read back and removed, most of it testable without a GPU |
| Landscape Splines | second curve beside our geometry; no slope ratios |
| Landscape Patch, Blueprint Brush | calculated on the GPU, not exactly checkable, additional plugin |
| Deformation at runtime, Virtual Heightfield Mesh | no saved ground, no collision |

`RailwayGenerated` (official heights) and `Artist` are never written. Removing the fitting of one track calculates its area again from the remaining tracks; without any, the layer value is 0.

## 3. Calculation

Evaluated on the common grid of the route, for every grid point near a track. `G` = ground without fitting, `n` = run / rise.

1. **Position.** The formation is a surface between the cross-lines of consecutive stations. This leaves no gaps on the outside of curves. A point may lie on several parts (tight curve, hairpin): all count. Parts beyond the centre of a curve do not count.
2. **Formation height `F`.** From this 3D surface between left and right underside, minus clearance. Includes cant and steep gradients.
3. **Margin.** The formation is extended in its own plane by `√2 × grid size` (1.41 m at 1 m). Every ground triangle that touches the bed then has all its corners on the formation, so the ground cannot rise through the ballast at LOD 0.
4. **Slopes.** With distance `e` beyond the margin: fill `U = F - e / nFill`, cut `L = F + e / nCut`. *Cut* has no `U`, *Fill* no `L`.
5. **On a formation** its own height decides; the lowest one if several overlap. `U'` and `L'` are the slopes of all other formations and ends:

   | Mode | Height |
   |---|---|
   | Cut and Fill | `F` |
   | Cut | `min(F, max(G, U'))` |
   | Fill | `max(F, min(G, L'))` |

   So no slope of another track can bury or undermine a fitted track. Where two formations overlap at different heights, the upper one loses its ground there; this is reported as a wall.
6. **Beside the formations** `Z = min(max(G, highest U), lowest L)`. The order of the tracks has no influence.
7. **Only connected ground.** A change counts only if it is connected to a formation through neighbouring points governed by the same track, also across tiles. A valley behind a hill stays unchanged.
8. **Ends.** The formation continues two grid cells and then runs out with the same slopes. Not where a connected, fitted track continues, and not at an *Abutment*.
9. **Storage.** Whole height steps against the stored ground, so the error is at most half a step (step about 4 mm for the tested official data).

Rules 5 and 6 were checked with a separate calculation on cross-sections: 20,000 random arrangements of four tracks in all modes, without a formation changed by a foreign slope and independent of the order. Rules 1, 7 and 8 have not been tried yet.

**What the tool reports**

| Case | Effect |
|---|---|
| ground stays above the bed because of the mode (*Fill* in a cut), or a slope covers a track with *Keep Terrain* at ground level | *Apply* is refused, with stations |
| a step steeper than the entered slope remains between two tracks, where formations overlap, or at an abutment | "Retaining wall needed" with station and height; *Apply* only after confirmation in the window |

**Hand edits.** `G` includes the visible additive `Artist` layer. Hand edits stay stored, but on formations **and on the new slopes** the fitting decides, also at the next *Apply*. They remain visible where the fitting changes nothing. Other layer types (splines, brushes) cannot be read reliably: the tool names them and refuses in this area.

Not guaranteed: distant Landscape LODs have a coarser grid and can touch the ballast. Must be measured (section 7).

## 4. Protection of the Landscape

| Requirement | Answer |
|---|---|
| official heights stay | reliable: own layer |
| hand edits in `Artist` stay | reliable |
| hand edits in our layers | a hash of the written values is compared first; on a difference refused, with the offer to move them to `Artist` |
| change or remove a single track | reliable: old and new area are calculated again with **all** remaining tracks |
| no change elsewhere | needs partial writing. The function used today marks the whole block as changed. The engine has a region access; **must be tested first** |
| height range of the Landscape | refused if official heights, fitting and `Artist` together leave the 16-bit range; the engine would cut them off silently |
| no invented heights | no grid point = no change, the range is reported. Tiles with filled gaps are refused |
| foreign Landscapes | never written; only blocks with our own record |
| borders of tiles, Landscapes and World Partition | same grid, same result. All affected blocks are loaded before the first write, otherwise refused |
| failure | old values are kept in a journal on disk and restored, also at the next start after a crash |
| Undo / Redo | **not reliable** with the undo of the engine, because blocks are saved and unloaded. Settings are normal undo steps; *Apply* is not. Going back: undo or change the settings and apply again, or *Keep Terrain* and apply |

Today every generation clears the Undo history. Whether it can be kept is to be tested; until then *Apply* says so before it starts.

**New elevation data.** The generator reads the stored footprints and calculates the fitting again. Then the refusal `Terrain.Conformed` can go.

**Existing JSON footprints.** Refused on routes with stored fittings, so that the technical windows cannot overwrite them. Terrain that was already lowered with a file is not changed by an update of the SDK. It is shown as "fitted by file" and is replaced only at the first *Apply*, after confirmation.

**Snap and fitted ground.** *Snap to Terrain* reads the visible ground and would follow our own embankment. Proposal: it uses the ground without fitting, like the Height Profile. Disadvantage: new track beside an embankment snaps to the natural ground, which is hidden there.

## 5. Interface

```
RailwayTrack frames + formation of RailwayRendering
   -> RailwayEditor builds a neutral footprint
   -> RailwayGeo (engine-free): target heights, volumes, conflicts
   -> RailwayGeoEditor: check, journal, write, read back, record, save
```

The footprint contains for each station centre, right direction, left and right width and left and right underside, plus mode, slopes, limits and end type. Metres in the route frame. The owner is an opaque text ID, so RailwayGeo does not depend on RailwayTrack. Several footprints may overlap, as turnouts will need.

## 6. Stored data

| Data | Place |
|---|---|
| settings per range | `FRailwayStoredTrack`, schema 2, same station maps as constructions |
| applied footprints per route | new editor-only asset beside the terrain manifest |
| hash of the written layer and of the footprints touching a block | record of the block |

"Out of date" is derived from: footprint changed, ground changed, layer changed by hand. It is only shown, never updated automatically. The generator version must **not** be raised, otherwise every existing tile would be generated again.

## 7. Effort

Estimates: 6,000–36,000 changed grid points per km (flat to 10 m high); a 10 km line touches about 10–15 tiles. Today's generation needs about 1.5 s per tile (documented). Times for fitting: not measured.

Must be tested before the writer is built (one instance, D3D12): partial merge over component borders, keeping the Undo history, LOD against ballast, Nanite Landscape, collision after reload.
