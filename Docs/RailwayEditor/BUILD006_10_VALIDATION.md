# Build 006.10 — validation

2026-12-29, UE 5.9.0, Win64, D3D12 on an AMD RX 9070 XT. The results come from automated runs, also with real mouse and key events in the editor. **The owner's check by hand passed on 2026-12-29** ([details](#check-by-hand)).

## Scope

- User interface of all Railway windows ([requirements and their state](BUILD006_10_UI_REQUIREMENTS.md#state), [approved layout](Build006_10/LAYOUT_PROPOSAL.md)) and elevation tiles in the background.
- **Automatic terrain adaptation is deferred. Build 006.9 part B is not completed.** Its older functions and data stay as they are.
- 006.6 (imagery from Cesium) stays deferred. Next is Build 007 (turnouts), after a separate order.
- No change of track mathematics, stationing, IDs, saved data, asset schemas or rendering.

## Results

Product code `ece80c2`; after it only the automation of `Change.Tour` changed. D3D12 runs strictly one after another. **There was one graphics driver reset, and the computer crashed about four minutes later** ([details](#graphics-driver-reset-and-crash)). **`Change.Tour` was a flaky test; after a rework of its automation it passed 8 of 8 runs** ([details](#flaky-test-changetour)). GPU load, video memory and temperatures could not be read on this machine and were not checked.

| Check | Result |
|---|---|
| Win64 Development Editor, `-DisableAdaptiveUnity` | succeeded |
| Win64 Shipping | succeeded |
| all 213 tests with NullRHI | 213 passed; 11 of them note that a part needs a renderer, real data or a second start. These parts are covered below, except `Selection.Restart` |
| `Railway.Editor`, `Railway.Rendering`, `RailwayGPU` with D3D12 | every test passed; `Change.Tour` failed in one of two runs of this chain and passed after its rework ([details](#flaky-test-changetour)). Groups in the chain: 44 (43 passed), 35, 29, and 4 single tests |
| of these with official DGM1 | wizard, geodata and terrain groups, 35 of 35; largest height difference to the source 1.7 mm |
| layout after a restart (two starts, D3D12) | passed |
| tracks after a restart (`Tracks.Restart`, two starts) | passed, every number equal |
| cook, package, run in Shipping | passed: 596 packages cooked, 0 errors, 0 warnings. The packaged game shows a test route saved by `Change.Tour`: both tracks ready, no editor module loaded |

The groups `Core`, `Definitions`, `Track` and `Geo` need no renderer and were not repeated with D3D12.

## Check by hand

Done by the owner in the real editor, reported as passed on 2026-12-29. Confirmed:

- The new user interface and the arrangement of the windows work.
- Laying and selecting track with the mouse works.
- Changing heights with height points works.
- Vertical curves and extreme gradients are shown.
- Rails, sleepers, fasteners and ballast follow the changed geometry.
- The terrain does not change when heights are edited.
- *Route Validation*: 0 errors, 0 warnings, 2 expected notes about terrain coverage.

The report does not name the single steps of the [list](EDITOR_USER_GUIDE.md#handprüfung-für-die-abnahme), so steps beyond these points are not recorded as checked.

## Room for the 3D viewport (W5)

Test `Layout.Measure`, real editor, standard layout.

| Main window | Before | Now | With Height Profile |
|---|---|---|---|
| 1926 x 1086 | about 21 % (measured in the [picture of 006.8](Build006_08/03_HeightProfile.png), 1308 x 327 pixels) | **50.0 %** (1160 x 902) | 32.3 % (1160 x 583) |
| 1286 x 726 | not measured | 44.7 % (770 x 542) | 28.8 % (770 x 349) |

The estimate of the proposal was 53 % and 36 %. The right column became wider than planned, so that the names of the tabs can be read.

| Before (006.8) | Now |
|---|---|
| ![before](Build006_08/03_HeightProfile.png) | ![now](Build006_10/01_Layout.png) |

## Elevation tiles

| Four tiles that are not in the cache | 006.8 | 006.10 |
|---|---|---|
| time for one tile | up to 0.75 s | up to 0.46 s |
| **longest wait of the editor** | **the same 0.75 s** | **0.3 ms** |

Tiles are calculated on another thread from copies of the data. The panel says that it is reading, and *Suggest* waits for all heights. Checked: heights equal to the last bit; a place without data stays a gap; a changed source file is an error and never another height; closing the panel, changing track, side or data while a tile is read; several threads with the same tile; nothing is left in memory or on disk.

## Tracks and terrain

`Terrain.TracksLeaveIt`: route with four Landscapes, one shaped by hand in the layer `Artist` and given another material. Then a track is laid, moved 6 m above and 6 m below the terrain, undone, saved and opened again. All three height layers are equal to the last bit, the material is the same, no Landscape is marked as changed, and the files on disk are equal.

Note: Unreal itself writes the Landscape proxies again the first time a new level is saved. This also happens without any track (checked with a control run), so the comparison starts after that.

The shape was written by the test into the layer `Artist`, not with the brush of Landscape Mode. A check with the brush is not recorded.

## Views and sizes

| Case | Result |
|---|---|
| tracks of 0.5 m, 120 m, 100 km, 45 % gradient up and down; exaggeration 1, 10, 1000; panels of 1900 x 600, 700 x 110, 220 x 90 | whole track shown, at most twice its length when zoomed out, never out of sight, `Dump` of the data unchanged |
| main window 1920 x 1080 and 1280 x 720 | pictures looked at |
| low Route Properties and Height Profile | *Apply*, *Cancel* and the reason do not scroll; the cant band has its own scroll bar |
| other display scalings than 100 % | NOT RUN |

## New tests

| Test | Content |
|---|---|
| `Layout.Measure` | *Reset Railway Layout*, share of the viewport, refusal while a window with work of its own is open |
| `Layout.PersonalFirst`, `PersonalSecond` | own arrangement and view options after a restart |
| `Profile.View` | limits of zoom and pan, whole track |
| `Profile.FlatTerrain` | tiles with equal content; the same height with 1 and 20 mouse moves, also if the panel changes its size meanwhile |
| `Profile.Terrain` (extended) | threads, changed files, copies |
| `Terrain.TracksLeaveIt` | see above |
| `Workspace` (extended) | each window alone, nothing opens unasked |
| `Change.Tour` (extended) | bar in the viewport with all windows closed, reason after a refused change |

## Flaky test: Change.Tour

The test is **not disabled**, and its earlier failures stay on record. No product defect was found behind its failures.

| Run (D3D12) | Result |
|---|---|
| `ece80c2`, alone | passed |
| `ece80c2`, in the group | failed: *Delete* after a click on *Whole Track* reached the level editor |
| with scrolling before this click, in the group | passed |
| the same, alone | failed: *Suggest* showed no preview |
| with scrolling before *Suggest*, alone | passed, stopped by the driver reset, passed |
| after the rework below, alone, after the crash, through the GPU lock | passed, no graphics reset |

Then seven more runs at the request of the owner, one after another through the GPU lock, **all passed, no graphics reset**:

| Condition | Runs |
|---|---|
| alone, new window arrangement | 3 of 3 |
| alone, arrangement of the run before | 1 of 1 |
| in the group with Change, Profile, Selection and Tracks (44 tests) | 2 of 2, all 44 passed each time |
| alone, with official DGM1 | 1 of 1 |

With the first one these are 8 of 8 since the rework; before it 2 of 6 completed runs failed. This is good evidence, but no proof for every computer or window size. The cause of the second failure below was not proven.

- First failure: the log shows that the button was outside of the visible part of the low panel. The click hit something beside the panel, which then rightly got the key. Error of the automation.
- Second failure: the cause is **not proven**. Possible are a button that was not in view, or a click while the panel was still reading elevation data; then it refuses with a message, as intended.

The whole test was reviewed once, and these weaknesses were fixed together, only in the automation:

- window size and arrangement are the same from the start, not only in the last part
- every control is scrolled into view, and the test waits until a click would really hit it
- it waits until the panel has read the elevation data
- the cant band is scrolled into view again after the panel changed
- the keyboard focus after a click is checked and logged

Steps for a check by hand of the same places: 9 to 11, 17 and 18 of the [list](EDITOR_USER_GUIDE.md#handprüfung-für-die-abnahme).

## Graphics driver reset and crash

2026-12-29, local time, during the second of three repeated runs of `Change.Tour`.

**Editors at that time:** the owner reports up to four Unreal editors with D3D12 open at the same time when the computer crashed. The script of this session started one at a time, and the logs found afterwards show no other. Whether others were open, and which, is therefore not explained.

| Time | Observed |
|---|---|
| 11:47:09 | The editor lost the graphics device (`DXGI_ERROR_DEVICE_RESET`) while Unreal merged the layers of a new test Landscape. Windows recorded a timeout of the AMD display driver (LiveKernelEvent 117, `amdkmdag.sys`, 32.0.32015.16001). |
| 11:47:16 to 11:49:02 | the third run, which passed |
| 11:48 and 11:49 | Windows recorded black screen reports |
| about 11:49 to 11:51 | Development Editor built again, one run without renderer: 32 passed, 0 failed when its log ends |
| 11:51 | The computer went down without a normal shutdown and started again (Kernel-Power 41). No bug check code was found. |

**Cause: not known**, neither of the reset nor of the crash. Several editors at the same time, the driver, the hardware and its temperature are possible, and a part of the tests cannot be excluded. The [reset in Build 006.7](BUILD006_07_VALIDATION.md#graphics-driver-reset) had the same signature and driver version, at that time with several D3D12 editors.

**Handling was wrong.** AGENTS.md demands to stop after a reset. The loop around the test script lost its exit code, so the third run started, and later a build and a run without renderer followed.

**Since then:** the owner allowed the tests again on the same day, with stricter rules. They are in [AGENTS.md](../../AGENTS.md). `Scripts/Invoke-GpuTest.ps1` is a lock for the whole computer: one GPU test at a time, and a block after a reset. It belongs to the test scripts only. Checked without graphics, with stand-ins for Unreal: parallel starts, waiting for a foreign editor, exit code, timeout, reset, block and its removal. It does not stop a person from opening a second editor while a test runs.

No files of the owner's test routes changed.

## Runs that do not count

- Two tests failed with D3D12 because they expected groups to be open that are closed at first now (*View*, *Construction*). The tests were changed, not the product.
- `Profile.Terrain` failed once: two threads wrote the same tile and one waited for the file. A real defect of this build, fixed with a test. The full run was repeated afterwards.
- Several runs before the final code; findings are in the [review](REVIEWS/BUILD006_10_REVIEW.md).

The owner's personal layout was compared with a backup before and after the tests: all layout files are equal. Unreal's list of recently opened projects changed.

## Known limits

- With four tabs in a narrow column Unreal shortens the names; icon and tooltip stay.
- During *Play* and without a viewport there is no bar with *Apply* and *Cancel*. Changes are locked during *Play* anyway.
- Unreal does not start Railway Mode again after a restart. *Open Route* does.
- *Reset Railway Layout* arranges all windows of the level editor, also Outliner, Details and Content Browser, after a question.
- A source file that was only locked is read again after *Terrain* is switched off and on; a changed file is noticed by itself.
- `Tracks.Tour` and `Change.Tour` use the arrangement of the engine, not the Railway layout.

## NOT RUN

- frames per second, GPU time and memory
- `Selection.Restart` (last route after a restart), other display scalings, several users with source control
- a corridor of 100 km with real terrain

## Repeat

```text
Build.bat RailwaySDKEditor Win64 Development -Project=<project> -DisableAdaptiveUnity
UnrealEditor-Cmd <project> -nullrhi -unattended -EditorLayoutINI=<own file> -ExecCmds="Automation RunTests Railway." -TestExit="Automation Test Queue Empty"
UnrealEditor-Cmd <project> -RenderOffscreen -unattended -EditorLayoutINI=<own file> -RealRouteData=<DGM1 folder> -ExecCmds="Automation RunTests Railway.Editor+Railway.Rendering+RailwayGPU" -TestExit="Automation Test Queue Empty"
```

Always use `-EditorLayoutINI`, or the tests change the personal layout. Tests write assets: use a copy of the project. D3D12 tests one at a time.
