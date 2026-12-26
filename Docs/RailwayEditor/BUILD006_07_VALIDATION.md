# Build 006.7 — validation

2026-12-26, UE 5.9.0, Win64, D3D12 on an AMD RX 9070 XT. The results below come from automated runs. The owner accepted the manual check on 2026-12-26, after the correction of [one finding](#change-of-the-construction); the single steps were not reported.

## Results

| Check | Result |
|---|---|
| Win64 Development Editor, `-DisableAdaptiveUnity` | succeeded |
| Win64 Shipping | succeeded (only built, not packaged and not started) |
| Automation, all `Railway.*`, D3D12, three parallel project copies | 156 of 156 without failure, two of the three groups only in a second run ([driver reset](#graphics-driver-reset)); 4 tests only note a missing switch or data |
| of these with their switch or data | `Tracks.Restart` in two processes, `Tracks.Tour`, `Geodata.RealRoute` and `Terrain.RealRoute` with official DGM1: passed |
| `Railway.Editor.Tracks` with NullRHI | 14 of 14 |
| Placement cases without the engine | 14148 checks, 0 failed |

These results belong to commit `6f9c92b`. The code changed after that for the change of the construction and was tested again completely, see below.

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

## Change of the construction

Correction after a finding of the owner, 2026-12-26 ([causes](REVIEWS/BUILD006_07_REVIEW.md#manual-check-by-the-owner-2026-12-26)). D3D12 tests ran strictly one after another in one editor at a time; only the restart test with NullRHI and the Shipping build ran beside them. No graphics reset.

| Check | Result |
|---|---|
| Development Editor (`-DisableAdaptiveUnity`), Win64 Shipping | succeeded |
| Automation, all `Railway.*`, D3D12 | 157 of 157 in the first run; 4 only note a missing switch or data |
| `Tracks.Restart` in two processes, now with a construction set afterwards on track with cant | passed |
| `Tracks.Tour`, `Geodata.RealRoute`, `Terrain.RealRoute` with official DGM1 | passed |

New test `Railway.Editor.Tracks.Construction` on its own synthetic route: a track with gradient, transition and 40 mm cant, a track connected to it, and a third one, all with simple rails. Mouse events go to the real panels. It covers

- one track through the outliner, one segment through Select Track, three tracks with different constructions
- simple rails to `DA_SYNTH_TrackVisual_1000_Ballast_Wood` and back, one undo step each, undo and redo
- after each step the drawn parts: sleepers, fasteners and trackbed present, or none of them
- after each step all stored values except the construction: identical
- saved, level and route opened again, Simulate in the editor

| | |
|---|---|
| ![](Build006_07/21_ConstructionOfSeveral.png) three tracks changed | ![](Build006_07/22_PlacementIsForNewTrack.png) settings for new track |
| ![](Build006_07/23_ConstructionPlaying.png) Simulate | |

**Materials.** `Guide`, `Zinc`, `MI_SYNTH_47_Clip` and `MI_SYNTH_47_Timber` lacked the usage flag for instanced meshes ([found in 005.10](../RailwayGeo/BUILD005_10_VALIDATION.md)), so sleepers and fasteners got the default material with `-game`. The copies saved by the owner contain the flags and are now part of this build. Checked with `-game` and D3D12 on a synthetic route with this construction: 5 warnings "missing usage flag" with the old files, none with the new ones. `MI_SYNTH_47_Concrete` had the same defect: default material on 329 sleepers before, none after.

**After the independent review.** With its corrections all checks were repeated: 157 of 157 with D3D12, one after another; restart, real data, Development Editor and Shipping passed; no graphics reset.

## Cook, package and Shipping run

In a disposable copy with an invented route, `Scripts/TrackPackageProbe.cpp` as entry point and the route as start map:

```
RunUAT BuildCookRun -project=<uproject> -platform=Win64 -clientconfig=Shipping -build -skipbuildeditor -cook
  -map=<level> -stage -pak -archive -archivedirectory=<folder> -unattended -nop4
<archive>/RailwaySDK-Win64-Shipping.exe -RenderOffscreen -d3d12 -TrackProbe=<file>
```

| Check | Result |
|---|---|
| Cook and package | successful, 574 packages, 0 errors, 0 warnings |
| Shipping run, D3D12 | 3 of 3 tracks ready, no error, editor module not loaded |
| Track with timber construction, set afterwards, 40 mm cant | rails, trackbed, 331 sleepers, 1986 fastener parts, no default material |
| Track with concrete construction, set afterwards | rails, trackbed, 329 sleepers, 1974 fastener parts, no default material |
| Track with simple rails | drawn, with the grid material that simple rails always have |

The numbers are the same as with `-game`. The concrete construction is made for 1435 mm and was used on 1000 mm only to check its material. Terrain was not part of this package. The runtime code of the package is that of this branch; the editor corrections of the review came later and are not in a game.

![](Build006_07/24_ShippingPackage.png)

## Graphics driver reset

2026-12-26, first full run on `6f9c92b`. Up to three editors ran D3D12 tests at the same time; two were running at the moment of the reset.

**Observed**

- Both editors lost the graphics device in the same millisecond (`DXGI_ERROR_DEVICE_RESET`), during `Geodata.Files` and `Terrain.Interruption`. No test had failed until then, but 47 tests of the two groups had no result.
- Windows recorded a timeout of the AMD display driver at that time (LiveKernelEvent 117, `amdkmdag.sys`, driver 32.0.32015.16001) and black screen reports afterwards.
- About two and a half minutes later Windows recorded a second timeout with the same signature. According to the logs no editor of these tests was running then.
- The two editors used 2.1 GB and 1.2 GB of video memory, with a budget of about 15 GB each. Unreal reported no page fault. GPU load and temperatures were not measured.

**Cause: not known.** Parallel load, the driver, other software and the hardware or its settings are possible; none is proven. A contribution of the parallel tests cannot be excluded. Nothing found so far points to code of Build 006.7, which does not prove that it had no part.

**Handling.** The script carried on with further D3D12 tests after the reset, and both aborted groups were repeated at once and in parallel. Both groups passed completely (30 and 32), as in the full run on the commit before. This procedure was not careful enough and is no longer allowed: see "Test execution and system load" in [AGENTS.md](../../AGENTS.md).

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

- Play with a player character; several viewports; view from above; scaled display
- packaged game with terrain and track together, frame times in the package, installation on another computer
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
