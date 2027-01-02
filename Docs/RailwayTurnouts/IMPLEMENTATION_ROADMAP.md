# RailwayTurnouts — implementation roadmap

Status (2027-01-02): 007.1 architecture approved; 007.2 ([report](BUILD007_02_IMPLEMENTATION.md), PR 57) and 007.3 ([report](BUILD007_03_IMPLEMENTATION.md), PR 58) merged. 007.4 track integration is in [draft PR 59](https://github.com/Nexuxscraft-Studio/RailwaySDK/pull/59): the third review (N6, N7) asked to hold the merge; N1–N7 are corrected, but an independent review of the last corrections, a Windows run and owner approval are pending ([answer](REVIEWS/BUILD007_04_CORRECTIONS_3.md)). 007.5–007.10 not started. The sequence and scope below are unchanged. Native Linux is now the primary development platform; Windows remains supported ([development setup](../DEVELOPMENT_SETUP.md)). Each sub-build has its own branch, draft pull request, tests, independent review and approval, as in Build 006.

## 1. Sub-builds

| Build | Content | Needs | Result and gate |
|---|---|---|---|
| **007.1** | this specification | — | decisions of the owner |
| **007.2** Mathematics | new module `RailwayTurnouts` with the engine-free `TurnoutCore/`: paths from the values, frog, blades, clearances, check rails, common plane in a gradient, layout, error codes. No assets, no picture | 007.1 | all synthetic reference cases agree with the independent reference; standalone tests without Unreal |
| **007.3** Data | first step, before any class changes: save test files with an unchanged 006.10 (VT-O1). Then `URailwayTurnoutDefinition` schema 2, geometry asset schema 3, stored turnouts and their connections, `JointAt`, comparison of two ends moved from RailwayEditor to TrackCore without a change of behaviour, validation, conversion of schema 1 | 007.2 | saved and loaded data are bitwise equal; routes of 006.10 open unchanged; behaviour of a real 006.10 build with new files is recorded |
| **007.4** Track integration | `CutInterval`, all callers changed to `JointAt` and to the type "track end or port", extension of edit step, `BrokenBy`, Split, Join, Reverse, Delete; insert and remove as one undo step. Then the lock of 007.3 is removed, which refuses every change of a route with turnouts. Editor interface without user interface | 007.3 | after insert and undo the data are bitwise equal; every existing track operation has a test beside a turnout |
| **007.5** Rails | loft, cut sections, stock rails, closed blades, closure rails, frog, wing and check rails; `ARailwayTurnoutActor`; streaming | 007.4 | first visible turnout; measured flangeways in the mesh agree with the layout; bodies closed and without overlap |
| **007.6** Building in the editor | *Track Branch* in Lay Track, live preview, automatic direction, hand and definition, *Place Turnout*, continuing the branch, cant ramp behind a turnout in a gradient, removing | 007.5 | **first check by hand by the owner**: the eight steps of the brief, after a definition or a synthetic example was chosen once |
| **007.7** Sleepers and ballast | individual and common sleepers, plates and fasteners, joined trackbeds, transition to the neighbouring tracks, also behind the ports | 007.5 | no collision of sleepers and no flickering beds; plain track unchanged where no turnout is near |
| **007.8** States and movement | state machine, runtime store, moving blades, Blueprint interface, test position in the editor; contact query as pure functions (PI-O4) | 007.5 | switching rebuilds no surrounding mesh; states are repeatable and work without a loaded actor |
| **007.9** Later changes and own models | move, change and update turnouts, ending a chain on a track, imported parts, drive and rods | 007.6, 007.7, 007.8 | every change is one undo step; connected track never moves |
| **007.10** Acceptance | complete route with several turnouts, cook, Shipping package, performance measured, guides, final review | all | the owner's check by hand; open points named |

```mermaid
flowchart LR
    1[007.1] --> 2[007.2] --> 3[007.3] --> 4[007.4] --> 5[007.5]
    5 --> 6[007.6] --> 9[007.9] --> 10[007.10]
    5 --> 7[007.7] --> 9
    5 --> 8[007.8] --> 9
```

007.6, 007.7 and 007.8 do not need each other. The proposed order is 6, 7, 8, because the owner can then check the workflow early. Turnouts look unfinished until 007.7 (rails without their sleepers).

## 2. Why this order

1. **Mathematics before data.** The fields of the definition follow from the formulas. Changing a saved format later costs a migration.
2. **Data and connections before the picture.** The largest risk for existing routes is the change of the edit step and of the connections, not the mesh. It is tested without a GPU.
3. **Rails before sleepers.** Frog and blades decide whether the approach works.
4. **Movement late.** Closed blades are enough for building. The definition contains the values for movement from 007.3, so no format change follows.

Existing tests that must change, all in 007.3: `Railway.Definitions.Turnout` (fields of schema 1) and two checks of `SchemaVersion == 2` in `RailwayTrackVisualTests.cpp`. Every other existing test stays as it is ([VALIDATION_AND_TESTS §8](VALIDATION_AND_TESTS.md)). If tests call `NearestEnd` or `OpenPairs`, 007.4 changes at most the call, never the expected result.

## 3. Risks and stop rules

| Build | Risk | Stop and ask the owner if |
|---|---|---|
| 007.2 | layout too narrow for real drawings | a real drawing supplied by the owner cannot be described without a new kind of value |
| 007.3 | older SDK damages files | a 006.10 build changes a new file without a warning |
| 007.4 | a forgotten caller treats an end at a turnout as free | an existing test of `Railway.Editor.*` fails and the reason is the approach, not the code |
| 007.5 | cut sections break for certain profiles | the synthetic profiles of the SDK cannot be cut without holes |
| 007.6 | branching disturbs normal laying | laying without a turnout behaves differently from 006.10 (with *Track Branch* off) |
| 007.7 | trimmed beds behind the ports change plain track | chunks far from turnouts get other hashes; then the fallback of [RENDERING §6.2](RENDERING.md) |
| 007.8 | visible gap or shadow errors at moving blades | they cannot be solved without changing the user's materials |

## 4. Not in Build 007

Symmetrical and curved turnouts, three-way turnouts, crossings, slips, a crossover command, movable frogs, dual gauge, cant or vertical curves in a turnout, adapting a connected branch automatically, network and rules (008), interlocking, AI, multiplayer, vehicle physics, sound. The model was checked against the other types ([ARCHITECTURE §6](ARCHITECTURE.md)); none of them was specified in detail. Which one comes first is a later decision of the owner (TO-O2).

## 5. What the owner can supply

None of this blocks 007.2 to 007.6, which use synthetic values.

- A drawing or data sheet of one real turnout with source and permission to use it. Without it no real definition can be shipped or checked.
- Values of the wheelset for the optional checks.
- Pictures or models of frogs, blades and drives for the comparison of the look.
