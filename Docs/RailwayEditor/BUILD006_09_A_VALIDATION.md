# Build 006.9 part A — validation

2026-12-28, UE 5.9.0, Win64, D3D12 on an AMD RX 9070 XT. The results below come from automated runs. **The owner's check by hand is open** ([14 steps](TRACK_VISUALS_QUICKSTART.md#handprüfung-für-die-abnahme)). Part B (terrain) is not started.

## Results

On the final code `95f389d`, unless noted. D3D12 tests ran strictly one after another in one editor. No graphics reset. GPU load, video memory and temperatures could not be read on this machine and were not checked.

| Check | Result |
|---|---|
| Win64 Development Editor, `-DisableAdaptiveUnity` | succeeded |
| all `Railway.Editor`, `Railway.Rendering`, `RailwayGPU`, `RailwayPIE` with D3D12 and official DGM1 | 127 of 127; two of them (`Tracks.Restart`, `Selection.Restart`) only note a missing switch |
| `Railway.Rendering`, `Definitions`, `Track`, `Core`, `Geo` with NullRHI | 110 of 110 |
| `Tracks.Restart` in two processes | passed, every number equal |
| Win64 Shipping build, cook, package, run | 600 packages, 0 errors, 0 warnings; [see below](#package) |
| engine-free cases of the rendering core (`d155401`; this code did not change afterwards) | 275,524 joints, 25,000 closed loops, 0 failed |
| a route saved by a real build of 006.8 (code `cd7b956`) | opens with equal data, can be changed, undo passed |
| a route saved by 006.9, opened in 006.8 (code `cd7b956`) | shown, change refused with the reason ([details](Build006_09/SCHEMA_AND_DOWNGRADE.md)) |
| `Change.Tour` with synthetic terrain (code `cd7b956`) | 1 of 1 |

### Runs that do not count

- The first full D3D12 run stopped with a **crash**: undo of *Delete Track*. It was a real defect of this build and is fixed ([review](REVIEWS/BUILD006_09_A_REVIEW.md#found-by-tests-afterwards)). The complete run was repeated on the final code.
- The first five runs of the extended `Change.Tour` failed because of mistakes in the test, not in the product.
- The first package stopped at a compile error in the test program `TrackPackageProbe.cpp`. A later one showed no track, because the script that updates the test copy had deleted the track actors of the route there. The route was made again and the package repeated.

## The defects at joints

Shown first with tests on the old code (`aeac82c`), then fixed.

| Joint of two connected tracks | Before | After |
|---|---|---|
| smallest distance of sleepers, spacing 0.6 m | 0.000 m (two in one place) and 0.100 m | at least half a spacing, and 5 cm between the sleepers where the spacing allows it |
| largest distance | 1.200 m and 1.240 m | at most 1.5 spacings |
| change of the trackbed | open hole, no end face | closed |

Only sleepers at a joint are added or left out (decision E3). In existing routes some sleepers there therefore change.

## Tests

| Test | Content |
|---|---|
| `Rendering.Joints.*` | sleepers and ends of the bed, all four combinations of ends |
| `Rendering.Constructions.Ranges`, `Fallback`, `Preview`, `Highlight` | several constructions, one that does not fit, preview, marking |
| `Constructions.ExtremeGeometry` | radius 1 m, 49 % gradient, large cant |
| `Constructions.Neighbours`, `Restored`, `Ring`, `UndoDelete` | change at a neighbour, a missing construction comes back, closed loop, undo of a deletion |
| `RailwayGPU.Constructions.Pictures` | 14 pictures with real materials, looked at |
| `Editor.Tracks.Range`, `RangeDrag`, `RangeConstruction`, `OwnCopy`, `ConstructionPanel` | range by numbers, segments and mouse; own copies; the panel |
| `Editor.Tracks.VisualFiles`, `Definitions.*` | files of schema 1 written by a real 006.8 build; save and load of schema 2 |
| `Editor.Change.Tour` | the whole way in the real editor with mouse and keys: range, steel, own copy, spacing, transition, split, save, open again, Play |

The events are made by the tests. This is automation, not operation by a person.

## Package

Test route: one track with timber, an own copy with steel sleepers, timber, simple rails and timber; split at 130 m into two connected tracks. In the Shipping run both tracks were ready without a problem: 316 sleepers (228 timber, 88 steel), both trackbeds, all materials; no editor module in the package. Terrain from official DGM1. The plain grid material belongs to the part with simple rails, which has no construction.

## Performance

NullRHI, median. The tests have no limit for these times.

| 100 connected tracks | 006.8 | 006.9 |
|---|---|---|
| one track gets longer | 24.0 ms | 8.2 ms |
| revision without a change | 0.05 ms | 0.13 ms |

With D3D12, median: search under the mouse 0.006 ms (006.8: 0.005), preview of a curve 0.030 ms (0.028), start of a track with a construction 0.005 ms.

## Acceptance criteria

[Numbers of the plan](Build006_09/IMPLEMENTATION_PLAN.md#3-acceptance-criteria); 10 to 19 and 21 belong to part B.

| No. | State |
|---|---|
| 1 geometry, IDs, connections unchanged | met; compared exactly in the tests |
| 2 routes of 006.8 | met for the data; pictures were not compared pixel by pixel |
| 3 no new limits, extreme geometry | met |
| 4 builds | met |
| 5 sleepers at joints | met, with the limit L3 below |
| 6 no holes, no double faces | met |
| 7 only chunks near the change | met |
| 8 ranges after all operations | met |
| 9 wrong gauge refused | met |
| 20 Play and package (visuals) | met |
| 22 speed and regression | regression met; the rebuild time **while dragging** was not compared directly, only the values above |
| 23 clicks, low windows, owner | 4 clicks for a range, 3 for an own copy; **owner's check open** |

## Known limits

- Tracks in different geometry assets are not fitted to each other. Check Route names them.
- Transitions work only between two trackbeds of the form *Ballast*. One that becomes shorter than 0.1 m by a later change is drawn as a change in one place.
- *Join* can still be refused when the cant reference widths differ.
- The list of constructions does not show the gauge before selection; *Applies To* and *Constructions of This Track* do.
- The panel changes one kind of fastener; more are possible in the asset.
- Write-protected own constructions cannot be changed in the panel.
- An added sleeper can be slightly nearer than the 5 cm rule (L3 of the review); no overlap was found with usual widths.
- A construction refused because of an extremely large mesh, or `SleeperSpacingOverrideMeters` of a component, is not known to the connected neighbour.
- In the game, track farther than 2000 m from the player is not loaded. This is as before.
- `URailwayTrackProperties::Visual` of the panel class is replaced by the new entries.
- All example constructions are synthetic and are no measured prototypes.

## NOT RUN

- the owner's check by hand
- frames per second, GPU time and memory; Nanite (decision E13 is open)
- `Selection.Restart` (opens the last route after a restart); not touched by this build
- source control with locked files, other platforms, several users
- the old asset window of 006.8 after a downgrade: that saving there loses the new values follows from the code

## Repeat

```text
Build.bat RailwaySDKEditor Win64 Development -Project=<project> -DisableAdaptiveUnity
UnrealEditor-Cmd <project> -nullrhi -unattended -ExecCmds="Automation RunTests Railway.Rendering+Railway.Definitions+Railway.Track+Railway.Core+Railway.Geo" -TestExit="Automation Test Queue Empty"
UnrealEditor-Cmd <project> -d3d12 -unattended -RealRouteData=<DGM1 folder> -ExecCmds="Automation RunTests Railway.Editor+Railway.Rendering+RailwayGPU+RailwayPIE" -TestExit="Automation Test Queue Empty"
```

Tests write assets: use a copy of the project. D3D12 tests one at a time.
