# Build 007.4 — answer to the review by Codex

2027-01-01, Claude Code. Basis: [review by Codex](BUILD007_04_CODEX_REVIEW.md) of `e2c3bcf`. **Codex has not examined these corrections.**

Every finding was checked in the source of the SDK and of Unreal 5.9. For H1–H5, M1 and M2 tests were written first and run on the unchanged product code. L1 and L2 were confirmed by reading. `H5SavedRoute`, `H5Nested` and two cases of `M1Identity` were added later and were not run on the old code. **All nine findings are right; none is refuted.** Two details are answered without a change, see below.

Tests: `Railway.Editor.TurnoutFindings.*` in `RailwayTurnoutFindingTests.cpp`.

## Findings

| | On the old code | Correction | Test |
|---|---|---|---|
| **H1** | Seven of eight sequences lost data or reported "Nothing was changed" wrongly; a route that was not open was not protected. `UTransBuffer` calls Before, Apply and the final callback in one go, so a second undo can come before the first is settled | `FHistory` keeps the state before the first refused step, notes every later step and takes all of them back in the opposite order. If the engine has nothing to go back to (undo without redo, new step), tracks and turnouts are restored from the copy and the message says that other objects may have changed. Protection follows the route named in the asset, not the open one | `H1Stacked` (8), `H1OtherRoute` |
| **H2** | A joint 2 µm apart could be moved one metre further; an old entry excused new damage | `FJointCheck` records both ends of every joint directly before a step and compares them after it: a misfit may not grow. Used by changes and by the history. Other work stays possible | `H2Worse`, `H2History` |
| **H3** | A plan for route A was carried out in B; a plan without its rests deleted the track; one without `Base` ended the editor with an assertion | The plan names its route and asset and is sealed with a hash over its whole content. A different route, asset or content is refused | `H3Plan` (4) |
| **H4** | A file with a lost header in a subfolder or another content folder was not noticed | All content folders except those of the engine are searched. An asset file that the registry does not know, also after being asked once more, blocks changes | `H4Unreadable` |
| **H5** | All seven cases failed: other actors after the restore, lost labels and attachments, "modified" marks, an empty asset | Before cancelling, the open step puts every object back (`ITransaction::Apply`, as the engine does). Marks of all packages are restored. Surplus actors are removed last; attaching and removing are checked. A new asset is announced to the editor only when the change has succeeded. The level is compared with its state before, and a failure is reported | `H5Actors` (7), `H5SavedRoute`, `H5Nested` |
| **M1** | Eight of eight cases failed: duplicate segment IDs, records without a partner and ends with two joints were accepted | IDs of segments, sections and connections are counted over the whole route; a change may not add a duplicate. Ends with damaged connections have to be disconnected first. An ambiguous selection is refused. Found on the way: a section cut twice got the same ID in two pieces | `M1Identity` (10) |
| **M2** | A chosen port in use was skipped silently, and another end in the same place was connected | The track begins at the chosen port or the whole commit is refused | `M2Start` |
| **L1** | `Index + 1` overflows for the largest index | `Index > size - 2` after checking the size | `Tests/TrackGeometryEditCases.inl` |
| **L2** | The message announced turnouts for the future | Names both partners and says what to do; also in the two messages of the laying tool | `Tracks.Connect`, `TurnoutFindings.M2Start` |

## Answered without a change

- **H3, preview of removing.** `RemoveTurnout` takes an ID and plans again, as documented. So no outdated plan can be written, but the result can differ from an earlier preview. `Gaps.RemovePreview` records this. Whether the tool of 007.6 needs a binding preview is to be decided there.
- **H4, whose file is it?** Codex is right that a search does not answer this. The strict side was chosen: an unreadable file blocks also if it belongs to another route. A list of expected packages saved in the route would be more exact, but changes the project format and **needs the owner's approval**.

## Test gaps named by Codex

`TurnoutFindings.Gaps`: branch connected back to Toe and to Through, each in both directions and over two assets; a turnout with only the branch damaged; cant reference *low rail* in a gradient; removing after the preview is outdated. Apart from the damaged branch, where a new joint was still possible and is refused now, these passed on the old code too: they were gaps in the tests, not faults.

## Limits

- Inside a transaction of somebody else the step cannot be put back as a whole. Tracks and turnouts are restored; the level is placed again and checked, with a message if it differs (`H5Nested`).
- The seal of a plan protects against mistakes of a caller, not against intent.
- If a route was never saved, the content folders are not searched; its assets are known from memory and from the actors of the level.
- Files of single actors and names that the engine never loads (for example `Tracks - Copy`) are not regarded as lost geometry.
- The search took 8 ms for about 70 files. Large projects were not measured. During work an answer is used again for twenty times the duration of the search; opening a route searches at once.

## Runs

All on 2027-01-01, UE 5.9, NullRHI, on the final code unless a line says otherwise.

| Check | Result |
|---|---|
| `RailwaySDKEditor Win64 Development`, `-DisableAdaptiveUnity` | succeeded |
| files, definitions, turnouts, geo import, with H4 and `H5SavedRoute` | 36 of 36 |
| track editing | 38 of 38 |
| `Railway.Track`, `Railway.Turnouts`, `Railway.Rendering` | 95 of 95 |
| `TurnoutFindings`, all others | 41 of 41 |
| `TurnoutEditing` | 10 of 10 |
| construction, height, range, selection, messages | 14 of 14 |
| own copy, restart, terrain, selection | 9 of 10; repeated three times: 10, 10 and 8 of 10, see below |
| `Test-TrackCore.ps1`, `Test-TurnoutCore.ps1` (after them only one test file was changed) | 0 failures; 29 of 29 |
| `Railway.Editor.Wizard` (before the route and asset were added to the seal) | 9 of 9, four times |
| `Turnouts.Scale` (same state) | 800 turnouts: insert 457 ms, remove 461 ms, whole route 207 ms; 504, 489 and 232 ms before the corrections. Single runs, so no gain is claimed |

**Terrain tests that fail now and then.** `Profile.FlatTerrain` left a file of its test route behind in two of three complete runs; the same happened before the corrections. `Profile.Terrain` (a tile in `Saved/RailwayGeo` could not be moved) and `Terrain.TracksLeaveIt` (height layers differ after saving) failed once each. To compare, the three tests ran four times on 007.3 (the code of `5db39e0`) and on this build at the same time: **007.3 failed twice, with the same errors in `Profile.Terrain` and `TracksLeaveIt`; this build passed 12 of 12.** So these two do not come from 007.4. `FlatTerrain` did not fail in the comparison, so its origin is not proven. The cause of all three is unknown and nothing was changed there.

NOT RUN: D3D12 (nothing that is drawn was changed), editor window, undo by hand, Shipping, cook, package, other historic regression tests.

## Decisions that remain with the owner

TI-O2, TI-O3, the differences E1–E5 of the [report](../BUILD007_04_IMPLEMENTATION.md#8-differences-from-the-specification), and a list of packages in the route (H4).
