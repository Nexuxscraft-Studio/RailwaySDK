# Build 006.8 — validation

2026-12-27, UE 5.9.0, Win64, D3D12 on an AMD RX 9070 XT. All results come from automated runs. **The owner's check by hand has not been done**: [16 steps](TRACK_GEOMETRY_EDITING_QUICKSTART.md#handprüfung-für-die-abnahme).

## Results

All on commit `b2a1137`, unless noted. What was repeated after the later correction of two panels is listed [below](#after-the-correction-of-low-panels). D3D12 tests ran strictly one after another in one editor. No graphics reset. GPU load, video memory and temperatures could not be read on this machine and were not checked.

| Check | Result |
|---|---|
| Win64 Development Editor, `-DisableAdaptiveUnity` | succeeded |
| Win64 Shipping | succeeded |
| Automation, all `Railway.Editor.*`, `Railway.Rendering.*`, `RailwayGPU.*`, `RailwayPIE.*` with D3D12 | 103 of 103 |
| Automation, `Railway.Core`, `Definitions`, `Track`, `Geo` with NullRHI | 80 of 80 |
| of these only a note about a missing switch or data | 4; all four were run separately with it |
| `Change.Tour`, `Tracks.Tour`, `Geodata.RealRoute`, `Terrain.RealRoute` with official DGM1 | 4 of 4 |
| `Tracks.Restart` in two processes, with changed, split, reversed and joined track | passed, every number equal |
| a route saved by Build 006.7 | opens with equal data (six decimals), can be changed, undo passed |
| engine-free cases of 006.7 and 006.8 | 14148 and 56905 checks, 0 failed (commit `689c1fe`, this code is unchanged since) |
| cook, package and Shipping run with terrain and changed track | [see below](#cook-package-and-shipping-run) |

## After the correction of low panels

While the open `Selection.Restart` was being done, two tests failed that had passed before. The cause was a real defect of this build that depends on the saved window layout: in a low docked panel the cant band of the Height Profile and the fields of Route Properties could lie outside the visible part. Both panels now keep a usable height and scroll. One of the two messages had already appeared in the first full run and was then wrongly taken as fixed.

The final code is `871a0ca`. As agreed with the owner, only the affected checks were repeated on it. Between the steps only `RailwayEditor` (editor panels and tests) changed; the Shipping build does not contain this module.

| State | Check | Result |
|---|---|---|
| `871a0ca` (final) | Development Editor; `Change.Tour`, `Tracks.Tour`, `Tracks.Construction` with D3D12 | built; 3 of 3 |
| `f464bfa` (before the last pixel of the scroll bar) | `Selection.Restart` with the level of a route as start map; `Change.Tour` with official DGM1 | passed |
| `f464bfa` | `Core`, `Definitions`, `Track`, `Geo` with NullRHI; `Tracks.Restart` in two processes; route of 006.7; Win64 Shipping build | 80 of 80; passed; passed; succeeded |
| first correction, not committed | all D3D12 groups | 102 of 103; `Tracks.Construction` failed, corrected afterwards |
| same | `Tracks.Tour`, `Geodata.RealRoute`, `Terrain.RealRoute` with official DGM1 | 3 of 3 |
| same | cook, package, Shipping run | 595 packages, 0 errors, 0 warnings; 1 of 1 track ready, 321 sleepers, 1926 fastener parts |

**No complete regression ran on the final commit.** A run on `f464bfa` was stopped at the owner's request, without a failure until then. The last change was not reviewed again.

## Tests

| Test | Content |
|---|---|
| `Railway.Editor.GeometryEdit.*` | engine-free: elements, drags, height and cant points, splits, joins, reverse, from terrain, hard cuts, 18,000 random changes (15,092 accepted, 2,908 refused with a reason) |
| `Change.Values`, `Draft`, `Handles`, `Connections` | typed values, one preview for all inputs, handles, connected ends never move |
| `Change.SplitJoin`, `Reverse`, `Ring` | IDs, sections, connections, a closed circle |
| `Change.Sequence` | 100 random confirmed steps of all kinds, 75 further ones refused; undo of all and redo of all give exactly the same data |
| `Change.Review` | findings of the reviews |
| `Change.Tour` | the whole workflow in the real editor with mouse and key events: handles, values, profile, cant, terrain, split, join, reverse, save, open again, Simulate |
| `Profile.Edit`, `Terrain`, `Performance` | dragged = typed, gaps, drawn line against `EvaluateElevation`, times |
| `Tracks.*` | all tests of 006.7 stay; `Construction` and `Persistence` were extended |

References that share no code with the product: Simpson integration of the curvature, integration of the gradient, own interpolation of the cant. Gauges 750, 1000, 1435 mm and one of its own.

The events are made by the tests. This is automation, not operation by a person.

## Limits of the mathematics

| Value | Limit |
|---|---|
| joint between elements | 1e-6 m, 1e-9 rad (unchanged since 003) |
| end pose with both ends fixed | 1e-7 m, 1e-10 rad; gradient 1e-8 |
| Join: largest movement | 1e-5 m |
| places in a track | equal or at least 0.9 mm apart |
| drawn height against `EvaluateElevation`, 10 km | below 1 mm |
| Reverse twice | lengths, curvatures, heights and cant equal bit by bit unless a station had to be rounded; start position within 1e-12 m |

## Performance

`Profile.Performance`, D3D12 editor, one run. "Picture" is the time to prepare the drawing in the processor, not the GPU time.

| Track | open | picture, median / 95 % | step of a drag, median / largest | apply | undo |
|---|---|---|---|---|---|
| 5 km, 100 segments | 0.1 ms | 0.18 / 0.33 ms | 0.5 / 0.9 ms | 3.2 ms | 1.9 ms |
| 10 km, 1000 segments | 0.9 ms | 0.19 / 0.34 ms | 3.8 / 4.3 ms | 15.8 ms | 10.6 ms |
| 50 km, 1000 segments | 0.8 ms | 0.20 / 0.43 ms | 5.4 / 8.9 ms | 16.8 ms | 11.4 ms |
| 100 km, 10,000 segments | 9.4 ms | 0.32 / 0.73 ms | **49 / 74 ms** | **152 ms** | **102 ms** |

- Pan and zoom at 50 km need far less than the 33 ms of 30 frames per second.
- With 10,000 segments in one track, dragging falls to about 20 steps per second.
- Suggestion from the terrain without the engine: up to 0.8 s for 50 km (all 81 cases measured again after the last change of this code).
- Elevation tiles, four tiles in three runs: at most 45 ms from the cache, **up to 0.75 s without it**. Reading happens on the main thread, one tile at a time, so the editor stops for this moment. It happens once per tile, when the cache was deleted. Moving it to a worker is open.

## Cook, package and Shipping run

In a disposable copy: `Change.Tour` with official DGM1 and `-RailwayKeepRoute` leaves its saved route with terrain and with a track that was changed, split, joined and reversed. `Scripts/TrackPackageProbe.cpp` is the entry point, the level of the route the start map (`GameDefaultMap`). Commands as in [006.7](BUILD006_07_VALIDATION.md#cook-package-and-shipping-run). In Git Bash the call needs `MSYS_NO_PATHCONV=1`, otherwise the name of the map is changed and the package contains no track, without an error.

| Check | Result |
|---|---|
| Cook and package | successful, 595 packages, 0 errors, 0 warnings |
| Shipping run, D3D12 | 1 of 1 track ready, no error, editor module not loaded |
| Parts of the track | rails, trackbed, 321 sleepers, 1926 fastener parts, no default material |
| Terrain | visible together with the track in both pictures |

The pictures show official data and are not in the repository. Heights in the package were looked at, not measured.

## Test track

Synthetic, 1000 mm. The tour also ran on official DGM1 near Gernrode in a separate test route. The track there is invented and **no survey of the Selketalbahn**. No route or level of the owner was opened. Screenshots in this folder show only synthetic data.

| | |
|---|---|
| ![](Build006_08/01_CurveSelected.png) curve with handles | ![](Build006_08/02_DragRadius.png) radius with the mouse |
| ![](Build006_08/03_HeightProfile.png) height point | ![](Build006_08/09_CantAndWarnings.png) cant with a warning |
| ![](Build006_08/04_FromTerrain.png) suggestion from the terrain | ![](Build006_08/08_Refused.png) refused |
| ![](Build006_08/05_Split.png) split | ![](Build006_08/06_Joined.png) joined |
| ![](Build006_08/07_Reversed.png) reversed | |

## Runs that do not count

- The first full run (commit `11c852e`) had 3 failures: a wrong test step, leftovers of one test in another, and a real defect with several constructions. All fixed.
- One run was stopped to include findings of the review.
- One run was spoiled by a mistake of the test scripts: the project copy was updated while a test used it, and `Tracks.Tour` failed with missing terrain files. It was stopped and repeated completely.
- The first package was made without the route, because the shell changed the name of the map. It was thrown away.

## NOT RUN

- the owner's check by hand; Play with a player character; several viewports; view from above; scaled display
- GPU time of the height profile, memory, long sessions
- frame times in the package, installation on another computer
- source control, two users on one asset, crash while saving
- a complete regression and a package on the final commit, see [above](#after-the-correction-of-low-panels)

## Left for Build 006.10

Not critical, found in the last review:

- Track Placement and Track Snapping can still become too low for their settings when messages are long or the help is open (since 006.7).
- After scrolling down in low Route Properties, the preview with Apply, Cancel and the reason of a refusal is above the visible part.
- The mouse wheel zooms the Height Profile; in a low window only the scroll bar reaches the cant band.
- An elevation tile that is not in the cache stops the editor for up to 0.75 s.

From the owner's check by hand (2026-12-28, still going on): the controls of the Height Profile are hard to understand. A height was typed into *Heights x*, which only stretches the drawing, because *Height (m)* is hidden until a point is selected. Proposed, the mathematics stays as it is:

- Three separate groups: *Selected Point* (height, gradient, vertical curve; always visible, with a hint when nothing is selected), *Heights from Terrain* (limits and *Suggest*), *View* (exaggeration, terrain, *Whole Track*; collapsed).
- Rename *Heights x*, for example to *Vertical Exaggeration*.
- Limit zooming out to about twice the length of the track, also for *Whole Track* with a large exaggeration.
- Messages of a refusal also say what to do, for example to lower the end point.
- Show controls and messages once that now stand in both the Height Profile and Route Properties (*Keep Heights*, *Split Track Here*, the preview).

## Deviations from the brief and limits

| Topic | Built |
|---|---|
| both ends fixed | only straight – curve – straight; not with one single gradient from end to end |
| Join | equal gradients needed; the engine-free function can add a vertical curve, the editor does not offer it |
| length and curvature of one arc with both ends fixed | refused, because only one of them can be free |
| Heights from Terrain | a heuristic: finding nothing is no proof. Deviation is measured to the grade lines |
| split of imported track with places closer than 0.9 mm | heights may change by less than 0.02 mm without a note |
| list of proposals to connect two ends, inserting a border without a split, limits from TrackRules | not built |
