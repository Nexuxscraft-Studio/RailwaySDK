# Build 006.7 — validation

2026-12-26, UE 5.9.0, Win64, D3D12 on an AMD RX 9070 XT. All results come from automated runs. **No person has used the tool yet**; the owner's check is in the [quickstart](TRACK_PLACEMENT_QUICKSTART.md).

## Results

| Check | Result |
|---|---|
| Win64 Development Editor, `-DisableAdaptiveUnity` | succeeded |
| Win64 Shipping | succeeded (only built, not packaged and not started) |
| Automation, all `Railway.*`, D3D12, three parallel project copies | 156 of 156 without failure, two of the three groups only in a second run (see below); 4 tests only note a missing switch or data |
| of these with their switch or data | `Tracks.Restart` in two processes, `Tracks.Tour`, `Geodata.RealRoute` and `Terrain.RealRoute` with official DGM1: passed |
| `Railway.Editor.Tracks` with NullRHI | 14 of 14 |
| Placement cases without the engine | 14148 checks, 0 failed |

The code under test is commit `6f9c92b`; later commits change documents only.

**Graphics device reset.** In the first run on this commit, two editors running at the same time lost the graphics device in the same millisecond (`DXGI_ERROR_DEVICE_RESET`), during `Geodata.Files` and `Terrain.Interruption`. No test had failed until then, but 47 tests of these two groups had no result. The repeat of both groups passed completely (30 and 32), as did the full run on the commit before. Two processes at once point to the graphics card or its driver; the cause is not known.

| Test | Content |
|---|---|
| `Railway.Editor.Placement` | straight, curve, transition, joins, heights, cant, chains, parallels, cuts, review cases, about 2500 random chains |
| `Tracks.Lay` | chain, start direction, settings, cancel, refused clicks |
| `Tracks.Height` | order of the height sources, lock, offset, absolute heights |
| `Tracks.Parallel` | sides, radii, lengths, spacing, too small radii, one undo step |
| `Tracks.Snapping`, `Tracks.Connect` | ends, grid, several ends, each incompatibility, three modes, disconnect |
| `Tracks.Select`, `Tracks.Undo`, `Tracks.Validation` | units, ranges, rectangle, sections; each kind of step back and forward; each message |
| `Tracks.Review` | findings of the reviews |
| `Tracks.Persistence` | save, reload, other route and level, protected file, no preview on disk |
| `Tracks.Restart` | second start of the editor: same data and IDs |
| `Tracks.Terrain` | terrain over borders of tiles and proxies, not loaded, none; Landscape unchanged; the reference line attracts nothing |
| `Tracks.Tour` | whole workflow with mouse, wheel and key events in the real editor, screenshots, save, reopen, delete and undo, Play In Editor (Simulate) |
| `Tracks.Performance` | [measured values](PERFORMANCE_STRATEGY.md) |

The events of `Tracks.Tour` are made by the test. This is automation, not operation by a person.

## Test track

Synthetic, 1000 mm: straight, transition, curve of 160 m, three parallel tracks with counter-curve, terrain waves of ±5 m. The same tour ran on official DGM1 near Gernrode in a separate test route. The track there is invented and **no survey of the Selketalbahn**. The data were only read; no route or level of the owner was opened. Screenshots with official data are not in the repository.

## Screenshots

Taken from the real editor window in `Tracks.Tour`, synthetic data.

| | |
|---|---|
| ![](Build006_07/02_PreviewCurveWithTransitions.png) preview | ![](Build006_07/03_PreviewInvalid.png) refused |
| ![](Build006_07/06_PreviewParallel.png) parallels | ![](Build006_07/09_MultipleValues.png) several values |
| ![](Build006_07/12_OpenedAgain.png) opened again | ![](Build006_07/13_Play.png) Simulate |

Further pictures: `Build006_07/`.

## NOT RUN

- any use by a person; Play with a player character; several viewports; view from above; scaled display
- packaged game, cook of the new asset type, Shipping at runtime
- source control, two users on one asset, crash while saving
- tracks in data layers and Level Instances, moved anchor with a camera at rest
- random sequences of 100 edits with undo; memory use; corridors above 2 km with track; hitches while flying along long track
- `Selection.Restart` (needs a prepared startup level; last run in 006.5)

## Deviations from the brief

| Topic | Built |
|---|---|
| parallel transition | several short clothoids instead of one element, at most 0.1 mm beside the exact parallel |
| Undo of the very first segment | the new geometry asset stays, empty and unsaved |
| confirm and undo with 10,000 segments in one asset | slower than 50 ms, see performance. The target was set for 1000 and is met there |
| gauge check of a construction | by the length of the sleeper, because the asset has no gauge (ED-O17) |
| Properties while laying | own dockable windows Track Placement and Track Snapping instead of Route Properties |
