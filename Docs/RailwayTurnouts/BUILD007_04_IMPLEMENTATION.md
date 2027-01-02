# Build 007.4 — connection of turnouts with track: implementation and tests

Specification: [TRACK_INTEGRATION](TRACK_INTEGRATION.md), [VALIDATION_AND_TESTS §4](VALIDATION_AND_TESTS.md). Reviews: [author](REVIEWS/BUILD007_04_REVIEW.md), [Codex](REVIEWS/BUILD007_04_CODEX_REVIEW.md), [answer to Codex](REVIEWS/BUILD007_04_CORRECTIONS.md). Second review: [Codex, NO-GO](REVIEWS/BUILD007_04_CODEX_NACHREVIEW.md), [answer with the runs on Linux](REVIEWS/BUILD007_04_CORRECTIONS_2.md). This report describes the state after the first corrections; where the second answer or the [third](REVIEWS/BUILD007_04_CORRECTIONS_3.md) differs, the latest counts. Final review: [GO](REVIEWS/BUILD007_04_CODEX_REVIEW_4.md). Start commit: `5db39e0` (`master` with 007.3, PR 58). Branch `feature/build007-04-track-integration`. **Every dimension in code and tests is synthetic.**

Turnouts can be inserted, connected and removed by C++ in the editor. There is no picture (007.5), no tool or button (007.6), and a placed turnout cannot be moved or updated (007.9).

## 1. Interfaces

| Where | What |
|---|---|
| `EditCore/TrackGeometryEdit` | `CutInterval`: cuts all pieces out of the same original geometry, with the limits of `Split`. `Lengthen`: straight on at an open end. `MergeElements`: two equal neighbours become one |
| `TrackUnreal/RailwayTrackJoints` | `FRailwayJointIndex`: the answers of `JointAt` without a search for each. `ForEachJoint` |
| `RailwayTurnoutPlacement.h` | `FRailwayTurnoutRequest` (what and where), `FRailwayTurnoutInsertPlan`, `FRailwayTurnoutRemovePlan` |
| `URailwayTrackEditing` | `PlanInsertTurnout`, `InsertTurnout`, `PlanRemoveTurnout`, `RemoveTurnout`, `DeleteTurnout`; `JointAt`, `LookAt`, `Turnouts`, `FindTurnout`, `DisconnectEnds`. `NearestEnd`, `OpenPairs`, `Connect` and `WhyNotConnected` use "track end or port" |

A plan is only calculated: no undo step, no changed data. `InsertTurnout` carries out exactly this plan, or refuses it if another route is open, the plan was altered after it was calculated, or the track, its asset, one of its two joints or the values of the definition that decide the paths are different now. `RemoveTurnout` takes an ID, not a plan, and plans again by itself, as `Join` does: it always carries out what is right for the present data, which may differ from an earlier preview. Its result says what was done.

The saved format is unchanged (schema 3). RailwayEditor now names RailwayTurnouts and RailwayDefinitions as public dependencies, because the new header uses their types. RailwayTrack still does not know RailwayTurnouts.

## 2. The four conditions of 007.3

| | Condition | Solution | Test |
|---|---|---|---|
| 1 | every caller uses `JointAt` | `RailwayTrackEditing`, `RailwayTrackChanging`, `RailwayTrackLaying`, `RailwayHeightProfile`, `RailwayTrackProperties` ask for a typed end (track end or port). No product code calls `ConnectionAt`; it stays for old tests | `Turnouts.Ends`, `TurnoutEditing.Beside`, `.Limits` |
| 2 | geometry that cannot be read | an asset of the route that cannot be loaded, has no readable entry in the asset registry, or any asset file in the content folders of the project and its plugins that the registry does not know, blocks every change. Nobody can tell to which route such a file belongs, so it blocks also if it belongs to another one. The message names the file; *Route Validation* reports `Track.Unreadable`. A file whose entry names another route does not block | `Turnouts.Unreadable`, `TurnoutFindings.H4Unreadable` |
| 3 | old undo steps | the editor remembers for each step the state of all geometry assets before and after it. If an undo or redo does not fit the present state **and** would change turnouts, the schema, or tear or double a joint, it is taken back with a message. Steps that the engine carries out before that are taken back too, in the opposite order. Routes that are not open are protected as well. The history is not cleared, and the same step works again when it fits | `Turnouts.OldSteps`, `TurnoutEditing.History`, `TurnoutFindings.H1Stacked`, `.H1OtherRoute`, `.H2History` |
| 4 | time of the checks | §6 | `Turnouts.Scale` |

The engine does not ask before an undo, so a step cannot be prevented, only taken back. This happens with the next frame and before every change; until then changes are refused.

## 3. Behaviour

**Insert.** The main track is never reversed; the hand counts from Toe. The interval has to be straight, without cant and with a constant gradient. Inside, at the start, at the end and the whole track are possible; beyond an *open* end the turnout goes on straight with the last gradient, also if it only touches the end. A joint at a border passes to the port with its ID. The track before the turnout keeps the ID, otherwise the one behind it. Free placement gives three open ports. Everything both paths share (gauge, reference width, measuring depth, definitions, rules) comes from the main track. A station that was entered is never changed; within 1e-6 m a border is meant exactly, as for `Split`.

**Remove.** The through path becomes track again and is joined with both neighbours. The track that *ends* at the turnout goes on with ID, name and direction; if both or none do, the one at Toe. Equal elements at the old borders become one. The branch stays with an open end. Removing is not Undo.

| Neighbours | Result |
|---|---|
| both | one track |
| one | joined with it; the added length stays |
| none | a track of its own |
| the same track on both sides (ring) | joined on one side, connected on the other |
| another turnout directly at a port, or `Join` is not possible | a track of its own, connected on both sides with the old joints. A note names the reason |

`DeleteTurnout` leaves a gap (TI-O2). It is also possible if the saved paths are damaged.

**Existing operations beside a turnout.** Joints follow a change in one place only (`FEdit::MoveEnds`), over both arrays and with their IDs.

| Operation | Behaviour |
|---|---|
| geometry, heights, cant (`Apply`) | refused if the end at the port would move; the other end is free |
| Split, Join, Reverse, Delete | the joint goes along, or disappears with its track; the turnout is never changed. Joining through a turnout is refused |
| Connect, Disconnect, laying | also with ports. New track from a port goes into the asset of the turnout |
| names, sections, constructions | no effect on joints |

Paths are not in `Tracks()`: they have no actor, cannot be picked and cannot be changed as tracks. A place in the panels that lies inside a new turnout is dropped.

## 4. Undo and failures

One undo step for each command, with tracks, turnouts, joints, all assets and actors. Before anything is written, all assets are checked for being readable, writable and unique. After writing, `FEdit::Finish` checks every touched track and turnout and all joints of the route; if one would be torn, doubled or get worse than before, or an ID would exist twice, all four arrays, the same actors with their names and places, and the "modified" marks of all packages come back and no step remains. An asset that was made for the change disappears again. If the level cannot be restored completely, a message says so and advises not to save. The tests compare every number bit by bit and texts as shown. Bytes of packages are not compared.

## 5. The lock

**Removed.** Each mutation goes through `CanChange` and `FEdit`; a search found no other place in the product that writes to the four arrays except the undo protection of §2. What still blocks every change: data of a newer SDK, unreadable files, write protection, the same track, turnout or path twice, and an undo that is being taken back. Damage that existed before does not block work elsewhere, but it must not get worse: a damaged joint may stay or get better, an end at something unreadable keeps its place, and an end with several or incomplete connections has to be disconnected before it is joined, extended or replaced.

## 6. Time of the checks

One asset, three tracks and three joints for each turnout, NullRHI, Development, one computer, nothing else running. Best of three; insert and remove once. For comparison only, not limits.

| Turnouts / tracks | 50 / 150 | 200 / 600 | 800 / 2400 |
|---|---|---|---|
| check of the asset, before → now | 1.8 → 2.2 ms | 7.1 → 7.6 ms | 29.5 → 31.0 ms |
| joints of all track ends: search → index | 0.09 → 0.03 ms | 1.2 → 0.12 ms | 19.4 → 0.52 ms |
| `OpenPairs`, before → now | 0.34 → 0.18 ms | 1.3 → 0.75 ms | 5.2 → 3.0 ms |
| *Route Validation* of the whole route, before → now | 13.2 → 15.2 ms | 53.3 → 55.8 ms | 223.6 → 231.7 ms |
| plan for inserting | 0.4 ms | 0.6 ms | 2.3 ms |
| insert / remove | 31 / 31 ms | 124 / 120 ms | 504 / 489 ms |

"Before" is the start commit with only this test added, measured once. The search for joints was quadratic and is now linear; everything else grows linearly. The small differences of the other checks were not examined. Half a second for a change in a route with 800 turnouts comes from checks over the whole route and its actors; the share of each part was not measured.

## 7. Tests

| Check | Result |
|---|---|
| `RailwaySDKEditor Win64 Development`, UE 5.9, `-DisableAdaptiveUnity` | succeeded |
| `Test-TrackCore.ps1`, `Test-TurnoutCore.ps1` | 0 failures; 29 of 29 |
| NullRHI, new: `Railway.Editor.TurnoutEditing`, `Railway.Editor.TurnoutFindings` | 10 of 10, 43 of 43 |
| NullRHI: turnouts, definitions, saving, geo import | 36 of 36 (two of them `TurnoutFindings`) |
| NullRHI: connect, undo, lay, split, join, reverse, `GeometryEdit`, `Placement`, … | 38 of 38 |
| NullRHI: `Railway.Track`, `Railway.Turnouts`, `Railway.Rendering` | 95 of 95 |
| NullRHI: construction, range, height, profile, selection, snapping, messages | 14 of 14 |
| NullRHI: own copy, restart, terrain, selection | 9 of 10, not stable, see below |
| NullRHI: `Railway.Editor.Wizard` | 9 of 9, see below |

| New test | Content | Specification |
|---|---|---|
| `GeometryEdit.CutIntervals` | every position, several elements, borders, vertical curves, cant, large coordinates, limits, IDs, maps without gap | C01, C02 |
| `TurnoutEditing.Insert` | 4 positions × 2 directions × 2 hands × 2 gradients with connected neighbours; plan without effect; undo, redo | G03, C01–C03 |
| `.InsertMore` | open ends, free, port to port, ring, two assets, 6.6e5 m from the origin | C06 |
| `.InsertRefused` | 18 kinds of refusal; six ways in which a plan is outdated | §9 |
| `.Rollback` | six damaged plans that fail after writing | C05 |
| `.Carried` | sections, constructions, groups, names, places at borders | C01 |
| `.Beside` | every operation of §3, level and in a gradient; damaged and duplicated turnout | C04 |
| `.Remove` | 8 combinations of directions; every row of §3 | C03 |
| `.History` | seven steps back and forward twice, over two assets; range of the panel | |
| `TurnoutFindings.*` (43) | the findings of the review by Codex and the gaps it names, see [answer](REVIEWS/BUILD007_04_CORRECTIONS.md) | C04, C05 |
| `.Limits` | each tolerance inside and outside, three ports, both ends of a track (78 cases); an end with two joints | G05 |

One expected text of an existing test was changed (`Tracks.Connect`, the message about ends in use), no expected number. **Removed:** `Turnouts.Guard`, which tested the lock; `.Beside` takes its place.

### 7.1 Not explained

- `Profile.FlatTerrain` failed once: a file of its test route could not be removed at the end, while two other test editors were running. All its other checks passed, and it passed alone. The cause is not proven.
- `Profile.Terrain` and `Terrain.TracksLeaveIt` fail now and then, on 007.3 too ([comparison](REVIEWS/BUILD007_04_CORRECTIONS.md#runs)).
- `Wizard.ExistingLevel`, `.Faults` and `.Window` failed in 007.3 and on its base. Here they passed in one run, alone on the computer. **Nothing was changed there, so this is no correction.** The known deviation of the base stays open.
- In one run three terrain tests disturbed each other, because they saved assets in the same project copy at the same time. This was a fault in how they were started; repeated one after the other, `Terrain.TracksLeaveIt` and `Profile.Terrain` passed.

### 7.2 NOT RUN

D3D12, editor window, Shipping, cook, package, all other historic regression tests. Undo by hand in the editor. Codex has not examined the corrections.

## 8. Differences from the specification

| | Specification | Implementation | Reason |
|---|---|---|---|
| E1 | equal elements are merged when removing | not if one of them belongs to a section | the specification also says that the middle belongs to no section; one element could not do both |
| E2 | a refusal names the station and the nearest suitable place | only the reason | the place is offered by the tool of 007.6 |
| E3 | the pivot comes from the main track | the branch in a gradient keeps the centre line | its heights are calculated for it; another pivot would give other heights |
| E4 | warning if a short rest is left | not made | needs the sleeper spacing of the construction. The specification asks for it, so this is open and not approved |
| E5 | a drawn branch is added in the same step | not part of the interface | needs the tool of 007.6. Connecting or laying it is a second step |

## 9. Limits

- **A branch in a gradient has a small cant at its end** (1 mm at 1 % in the test). The laying tool refuses to go on with a *straight* there, because the cant would need a transition. Track with the same cant can be connected. Level turnouts are not affected. To be solved with the tool of 007.6.
- Inserting only in straights without cant and with constant gradient. `CutInterval` has no such limit.
- Undo protection keeps its knowledge only while the editor runs, as the history itself.
- A damaged geometry file of any route blocks changes until it is restored or moved out of the project (§2).
- Turnouts are invisible: after inserting, the level shows a gap until 007.5.
