# Build 007.4 — answer to the second Codex review

Second review: [NO-GO for `ca82238`](BUILD007_04_CODEX_NACHREVIEW.md), findings N1–N5. First answer: [corrections](BUILD007_04_CORRECTIONS.md). **Codex has not examined the corrections below**, so the NO-GO stands until it has.

Branch `feature/build007-04-linux`, from `ca82238`, with `master` at `168f1ae` merged. The corrections of N1–N5 were written on Windows on 2027-01-01 and saved unfinished (`111c1f4`). N5 was finished on Linux on 2027-01-02.

## Findings

| | Correction | Test `Railway.Editor.TurnoutFindings.` |
|---|---|---|
| N1 | the engine can only cancel a step as a whole. Inside of a step of somebody else every change is refused before it begins (`CanBegin`), and that step goes on | `N1Nested` |
| N2 | while a refused step waits, each later step also keeps the state of assets that were not kept yet, so a second route can be restored too | `N2TwoRoutes` |
| N3 | inserting checks the joints at its borders again directly before writing. An end that got a second connection after the plan was made is refused | `N3LateJoint` |
| N4 | every change searches the files again; only the display uses the remembered answer. A folder that could not be searched completely blocks changes | `N4NewFile` |
| N5 | undo and redo are taken back if an ID of a track, turnout, path, segment, section or connection would be in use twice afterwards and was not before | `N5OldId`, `N5OtherFile` |

## N5: what was still wrong

`N5OldId.ConnectionUndo` and `.TrackUndo` failed in the last run on Windows.

- **Test.** It restored actors after the step under test. That made an undo step of its own, and the test took back that one. The call is removed. With the check switched off on purpose, 6 of the 7 cases of `N5OldId` fail, so they do test it.
- **Product.** `Delete`, `Split`, `Join` and `Reverse` recorded *all* geometry files of the route in their step, also unchanged ones. Undo therefore reset the other files and silently removed what had been added to them afterwards. They now record only the files they change; `MoveEnds` adds those with connections. `N5OtherFile` has one case for each command, and all four failed on the old code.

## Found by the first run on Linux

| | Kind | Cause and correction |
|---|---|---|
| `Tracks.RangeDrag` crashed the editor | product | `FRailwayTrackRange::OnSelectionChanged` read the range in the same expression as a call that can remove it. The order is up to the compiler. Now one after the other |
| `Turnouts.Unreadable` | product | an attempt to load a file with a damaged header leaves an empty package in memory. The search took that as proof that the file is known, so it did **not** block changes. Only a package with content counts now |
| `Turnouts.Unreadable` | test | a file that should keep its header was cut at a fixed size, here inside the header. It is now cut at its end |
| `Turnouts.OldTracks` | test | 16 evaluated lines of a track differ from the values written on Windows in the last bit (at most 3.6e-15). Outside Windows one unit in the last place is accepted for evaluated values. Stored values are compared bit by bit everywhere, and on Windows everything is |
| `Geo.Import.InputFile` | test | an absolute path with backslashes exists only on Windows. That case runs only there |

## Runs

Kubuntu, UE 5.9.0, Clang 20.1.8, NullRHI. `RailwaySDKEditor Linux Development` succeeded (`-NoUBA`, because of a guard script of the machine that was used). All groups ran on the final code.

| Group | Result |
|---|---|
| turnouts, definitions, files, geo import (with three `TurnoutFindings`) | 37 of 37 |
| `TurnoutFindings` (others) | 16 of 16, 48 of 48 |
| `TurnoutEditing` | 10 of 10 |
| connect, undo, lay, split, join, reverse, `GeometryEdit`, `Placement`, … | 38 of 38 |
| `Railway.Track`, `Railway.Turnouts`, `Railway.Rendering` | 95 of 95 |
| construction, range, height, profile, snapping, messages | 14 of 14 |
| own copy, restart, terrain, selection | 10 of 10, in each of three runs |
| engine-free cores, compiled with g++ | TrackCore 0 failures, TurnoutCore 29 of 29 |

268 results, one test belongs to two groups. 18 passed with warnings, mostly missing objects and folders that are not there any more.

## Open

- **NOT RUN:** Windows with the changes of this page (build and all tests); the rules of `Test-TrackCore.ps1` and `Test-TurnoutCore.ps1` about forbidden engine dependencies; `Railway.Editor.Wizard`; Vulkan or D3D12; undo by hand in the editor window; Shipping, cook, package.
- Three terrain tests failed now and then on Windows. They passed three times here. The cause is still unknown.
- A package that was loaded in good order before its file was damaged still counts as known. This is as before and not tested.
