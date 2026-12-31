# Build 007.3 — definitions and saved data of turnouts: implementation and tests

Specification: [DATA_DEFINITIONS](DATA_DEFINITIONS.md), [TRACK_INTEGRATION §2, §3](TRACK_INTEGRATION.md), [VALIDATION_AND_TESTS §5](VALIDATION_AND_TESTS.md). Review: [BUILD007_03_REVIEW](REVIEWS/BUILD007_03_REVIEW.md). **Every dimension in code, tests and files is synthetic.** The SDK contains no real turnout.

## 1. What exists

| Module | New |
|---|---|
| RailwayDefinitions | `RailwayTurnoutDefinition.h`: `URailwayTurnoutDefinition`, **schema 2**. `RailwayFindings.h`: results of a check with the kinds *invalid, unsupported, warning, information, not checked* |
| RailwayTrack | geometry asset **schema 3**: `Turnouts` (hand, reference to the definition, paths, normal positions, side of the drive) and `TurnoutConnections`. `RailwayTrackJoints`: `JointAt`, `PortStates`, `CheckStoredTurnout`. `TrackCore/TrackEnds`: comparison of two ends, moved from RailwayEditor without a change; the old names stay |
| RailwayTurnouts | `TurnoutUnreal/RailwayTurnoutConversion`: definition → values of TurnoutCore; values → saved paths; saved paths → plan and layout; comparison with a changed definition; reports → findings. `TurnoutCore/RailSection`: width of head and foot from the outline of a rail |
| RailwayRenderingEditor | `RailwayTurnoutValidator`: data check of definitions and placed turnouts that needs calculated geometry |
| RailwayEditor | *Route Validation* checks turnouts of the whole route; routes with turnouts are protected against changes (§4) |

The mathematics of 007.2 is unchanged and is called, not copied. TurnoutCore has no Unreal type. New dependencies: RailwayTurnouts → RailwayDefinitions; RailwayEditor and RailwayRenderingEditor → RailwayTurnouts. RailwayTrack still does not know RailwayTurnouts.

Not contained: cutting or inserting into tracks, meshes, sleepers, editor tools, movement and states, network, physics.

**C++ projects** that use `URailwayTurnoutDefinition` must include `RailwayTurnoutDefinition.h`. `TurnoutType` and `LengthMeters` no longer exist as usable fields. **Blueprints** that read these two get an error too; the old values are in `LegacyTypeText` and `LegacyLengthMeters`.

## 2. Compatibility

| File | Opened in | Result |
|---|---|---|
| tracks, schema 1 or 2 | new SDK | opens unchanged; no turnouts; the file changes only when the user saves |
| turnout definition, schema 1 | new SDK | radius and angle stay; length and type become read-only information; everything else is "not set" and reported. The origin has to be stated by the user. No value is guessed |
| anything saved by the new SDK | new SDK | bit by bit equal |
| any definition or tracks, a still newer schema | new SDK | shown and reported as not valid. **Saving fails** with a message, also by hand, as a copy or together with another object; the file stays as it is. The tools do not change such tracks. This protection is in the common base class, so it covers routes, geo references and constructions too. It cannot protect files in 006.10 and older |
| tracks, schema 3, **also without turnouts** (DD-O5) | real 006.10 | tracks visible with all values; "was saved by a newer RailwaySDK"; changes refused |
| turnout definition, schema 2 | real 006.10 | opens, "Unsupported SchemaVersion", not valid |

**Way back:** none by command. If someone saves a new file by hand in the asset window of 006.10, turnouts and their connections are lost. This was measured. Use a backup or Git.

There is no automatic migration of the project. A file is converted in memory when it is opened, and on disk only when it is saved.

## 3. Decisions in the code

| | |
|---|---|
| DD-O5 | **decided by the owner on 2026-12-30: always schema 3** |
| DD-O1, TI-O1, TO-O4 | hand in the placed turnout; own entity with three ports; simple turnout only |
| DD-O2, DD-O3, TI-O4, PI-O1, RS-O6, REN-O1, REN-O3, REN-O6 | used as recommended, **confirmed by the owner on 2026-12-31** |
| VT-O1, VT-O4 | used as recommended, not confirmed separately (test procedure) |

### Differences from the specification

| | Specification | Implementation | Reason |
|---|---|---|---|
| E1 | wing rail with a length before the frog point | only behind it | it starts at the knee, which is calculated (007.2) |
| E2 | a derived value is a warning | information | leaving the value at 0 is the normal case |
| E3 | — | a migrated definition is not marked as synthetic | schema 1 said nothing about the origin; "synthetic" would be a claim |
| E4 | route with turnouts editable | **every change of such a route is refused until 007.4** | §4 |
| E5 | — | ends that are connected twice are now also reported in old files, within one asset and over all assets of the route | asked for in TRACK_INTEGRATION §2. The report does not block editing |
| E6 | the declared dimensions of own models are compared | reported as *not checked* | nothing uses models yet |
| E7 | warning about short sleepers, distance between turnouts, short neighbours | not made | they need sleepers or placed turnouts of later builds |

`ConnectionAt` stays. For routes without turnouts it gives the same answers as `JointAt` (tested). It does not see joints at ports: Route Properties shows such an end as not connected. Its callers change in 007.4 (§4).

## 4. Protection of routes with turnouts

Split, Delete, the undo step and the check of neighbours do not know ports yet. A change could therefore tear a joint without a message. `URailwayTrackEditing::CanEdit` refuses changes while an asset of the route contains turnouts, with a reason. Every changing function passes through it. Routes without turnouts are not affected. 007.4 removes this lock when the tools know ports. No tool of 007.3 can create a turnout, so only C++ code can bring a route into this state.

**Conditions for removing the lock in 007.4:**

1. Every product caller of `ConnectionAt` uses `JointAt`: `RailwayTrackEditing`, `RailwayTrackChanging`, `RailwayTrackLaying`, `RailwayHeightProfile`, `RailwayTrackProperties`.
2. A geometry asset of the route that cannot be loaded is reported and stops changes. Today `Assets()` leaves it out silently, so turnouts in it would not be noticed.
3. Undo of a step from before the turnouts was considered. The engine does not ask `CanEdit`.
4. The time of the checks was not measured with a large route. The search for ends that are connected twice is no longer quadratic.

## 5. Tests

**After the corrections of both later reviews (2026-12-31), final code:** `RailwaySDKEditor Win64 Development` succeeded; NullRHI 65 of 65 (turnouts, definitions, all track editing tests named below, `Railway.Geo.Import`, `.PublishRollback`, `.Placement`) and 95 of 95 (`Railway.Track`, `Railway.Turnouts`, `Railway.Rendering`). `Test-TurnoutCore.ps1` 29 of 29 and `Test-TrackCore.ps1` 0 failures were run before the corrections of the Codex review, which did not touch the two cores. The new tests failed before the corrections.

**Failing, not caused by this build:** `Railway.Editor.Wizard.ExistingLevel`, `.Faults` and `.Window` (6 of 9 passed). The file of a new route cannot be deleted or moved during undo, Windows error 32 (in use). The same three fail on the base `197986b` without any change of 007.3. In one run together with other tests `.Interruption` failed in the same way. The cause is not known.

The comparison of values covers doubles bit by bit and texts as shown; identity of localized texts and bytes of packages are not compared. The saved format did not change, so the run in the real 006.10 was not repeated. The table shows the runs of 2026-12-30.

| Check | Result |
|---|---|
| test files written by a real 006.10 (`1c00531`) before the first change (`Scripts/SchemaFixtures.cpp`) | 3 files with a text of all values |
| `Scripts/Test-TurnoutCore.ps1` | 29 of 29, 1150 values, 15,746 conditions |
| `Scripts/Test-TrackCore.ps1` | 0 failures |
| `RailwaySDKEditor Win64 Development`, UE 5.9, `-DisableAdaptiveUnity` | succeeded; failed attempts: §5.1 |
| NullRHI, final code: `Railway.Editor.Turnouts`, `Railway.Definitions`, `Railway.Rendering.Editor`, `Railway.Editor.Tracks.Validation`, `.VisualFiles`, `.Connect` | 28 of 28 and 3 of 3 |
| NullRHI, before the last small changes (§5.1): `Railway.Track`, `Railway.Turnouts`, `Railway.Rendering` | 94 of 94 |
| the same: selected tests of `Railway.Editor.Tracks`, `.Change`, `.GeometryEdit`, `.Placement`, `.RouteSchemaMigration` | 30 of 30 and 7 of 7 |
| `RailwaySchema.Read` in a real build of 006.10 with files of this build | 1 of 1; three files, 860 of 860 values of the tracks equal |

| Test | Content | |
|---|---|---|
| `Editor.Turnouts.OldTracks` | file of 006.10: every value and 101 calculated frames for each track equal; file bytes unchanged; `JointAt` = `ConnectionAt`; editing and undo | A01 |
| `Editor.Turnouts.Migration` | both old definitions; nothing invented; saved again | A02 |
| `Editor.Turnouts.Files` | save, load, undo, redo, copy; newer schema | A03, A04 |
| `Editor.Turnouts.Damaged` | 28 kinds of damage, each with its message | A06 |
| `Editor.Turnouts.ChangedDefinition` | distance against closed formulas; nothing moves | A07 |
| `Editor.Turnouts.Hands`, `.Conversion`, `.Joints`, `.RailSection`, `.Guard` | mirror image and reference values; every field; repeatable; ports over two assets; same width as the drawn rail; protection | |
| `Definitions.Turnout`, `Rendering.Editor.TurnoutValidator`, `Turnouts.Rail.Section` | missing, wrong and optional values; data check; closed formulas | |

Tolerances of existing tests are unchanged. **Changed existing tests:** `Railway.Definitions.Turnout` is rewritten, because its fields were replaced; `Railway.Editor.Tracks.VisualFiles` expects schema 3 instead of 2 in two places.

### 5.1 Failures on the way

| | Cause | Change |
|---|---|---|
| first compile | old test used replaced fields | test rewritten |
| `Definitions.Turnout` crashed the editor | the test added an element of an array to the same array | test |
| `ChangedDefinition` | **fault in the product:** with a larger gauge the comparison stopped with a message about the reference width instead of naming the gauge | gauge is compared first |
| fourth compile | wrong function name in the new validator test | test |

After the runs marked "before the last small changes" only the wording of messages was changed and one new test added. A run of `RailwaySchema.Write` in 006.10 is shown as failed by Unreal, because saving the intentionally empty definition logs its missing values; the files were written.

### 5.2 NOT RUN

Shipping, cook, package, D3D12, editor window, performance and size of large routes, all other historic regression tests. Not part of this build. Opening in an SDK older than 006.10 was not tried.

## 6. Limits

- Simple turnout only: one frog, two paths, through path straight. Other forms are *unsupported*, not damaged.
- A wheelset is never saved. Without it flanges and flangeways are *not checked*, and every report says so.
- The check of a definition alone assumes that the gauge is measured 14 mm below the top of rail, as new tracks do, and says so. A placed turnout uses the depth of its track.
- The outline of a rail must have one head at this depth. For grooved rails the head width has to be entered.
- Some messages of TurnoutCore name a field instead of using words of the user.
- `Validate` with turnouts loads their definitions and constructions.
