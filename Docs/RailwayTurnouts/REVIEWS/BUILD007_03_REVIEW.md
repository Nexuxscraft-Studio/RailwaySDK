# Review of Build 007.3 (definitions and saved data)

2026-12-30. **This is the review of the author (Claude Code), not an independent one.** The second review is below. Method: reading the whole difference with the questions of the brief, and tests.

## Findings

| | Finding | Result |
|---|---|---|
| S1 high | Split, Delete, undo and `BrokenBy` do not know ports: a change of a route with turnouts could tear joints without a message | such routes cannot be changed until 007.4; test `Guard`. All 14 functions that change tracks pass the lock |
| S2 medium | with a larger gauge in the definition the comparison with the saved paths stopped with a misleading message | gauge is compared first; test |
| S3 medium | the migration would have marked old definitions as synthetic, because that is the default of new ones | origin must be stated by the user; test |
| S4 low | "FootReach is not set" says nothing to a user | words for both values that are no field |
| S5 low | a turnout without a name gave messages without a subject | its ID is used |

## Questions of the brief

| Question | Answer |
|---|---|
| Loss of data in old files | none found: 650 lines of values, bit by bit, from a file of a real 006.10 |
| Schema versions | new GUIDs instead of higher numbers, so 006.10 opens the files; decided by the version of the file, not by `SchemaVersion`, which schema 1 files do not contain |
| Lost references | references are kept as paths also if their target is missing; the check names them. A missing definition does not change track |
| Dependencies | no cycle; RailwayTrack does not know RailwayTurnouts; TurnoutCore without Unreal, checked by its script |
| Duplicate mathematics | none in the conversion. `MeasureRail` calculates the gauge face like `CompileRailProfile`, because physics must not depend on rendering; a test compares both |
| Definition and placed turnout | saved paths decide place, gauge and lengths, the definition the parts; tested with a changed definition |
| Optional values | missing ones are *not checked*, never passed; tested for wheelset, foot width, own models and incomplete definitions |
| Changed track by accident | no function writes to tracks; opening and checking leave file and asset unchanged |

## Open points for the independent review

1. Is the lock of S1 the right place, or should 007.4 follow at once without it?
2. Ends that are connected twice in old files are now reported as errors in *Route Validation*. Such files were not examined; no one is known.
3. `SchemaFixtures.cpp` and `RailwayTurnoutTestTools.h` contain the same function that writes values as text, because the first must compile in an old SDK.

## Second review (2026-12-31)

By the project agent `railway-qa`: read-only, without the author's knowledge of the work. It read the code before this document. **It is a Claude model like the author, so it does not replace a cross-review by Codex.** It compiled and started nothing. The author checked every finding in the code. Result: no blocker, nothing high; merge after corrections.

| | Finding | Result |
|---|---|---|
| A1 medium | documentation: a definition of a newer schema is not protected against saving | corrected in the text; a real lock is not part of this build |
| A2 medium | documentation: `ConnectionAt` and `JointAt` agree only without turnouts | corrected; the callers are a condition for removing the lock |
| A3 low | text of the pull request: decisions "not confirmed" | the owner confirmed them on 2026-12-31; new text prepared |
| A4 low | a copy of an old, unsaved definition within the same package was migrated twice and lost the old length, the type and the stated origin | corrected, test. Narrower than reported: only if the file is outdated in another respect too, for example saved by an older engine |
| B1 low | end connected twice: the advice was to delete the track, although *Disconnect* is enough | text corrected |
| B2 low | unknown track ends in connections between tracks were not reported | corrected, test |
| B3 low | if new parts do not fit the saved paths, the changed definition was not named as cause | corrected, test |
| B4 low | the note about values of schema 1 stayed a warning for ever | information now |
| B5 low | Blueprints that read the replaced fields were not mentioned | added |
| B6, B7, B8 low | asset that cannot be loaded, undo and the lock, time of a search | not reachable without turnouts, or not measured; conditions for 007.4 in [implementation §4](../BUILD007_03_IMPLEMENTATION.md) |
| B9 low | outdated comment | corrected |
| C | the lock was tested with two functions only; some tests had not run on the final code | test `Guard` calls all 14 functions; all targeted tests repeated |

## Answer to the review by Codex (2026-12-31)

[BUILD007_03_CODEX_REVIEW](BUILD007_03_CODEX_REVIEW.md) examined `7e33a81` and recommended not to merge that state. The author checked every finding in the code; all are right. For H1 and M1 to M4 a test was written first and failed. Codex has not examined the corrections.

| | Result |
|---|---|
| H1 files of a newer SDK can be overwritten | corrected. The test showed that the file really was overwritten. `URailwayDefinition::Serialize` makes saving fail; tested for tracks and turnout definitions: file unchanged, copy and package with a second object refused. A1 above is settled by this |
| M1 impossible values of a changed definition were not reported for the route | corrected: the cause and "could not be compared" are reported; saved paths stay usable |
| M2 the validator passed a definition without calculating anything | corrected: *invalid*. *Not validated* is not accepted from a validator by the engine. A missing wheelset still does not fail |
| M3 one end connected in two assets without turnouts | corrected: checked for every route. The statement E5 was wrong |
| M4 the same segment ID in two assets | corrected: checked over tracks and paths of all assets |
| L1 text as key | corrected: the end itself is the key |
| L2 evidence for repeatability | map with two entries added to the file test. Limits are now named in the implementation document; the order of insertion into a map was not examined |
| conditions for 007.4 | unchanged and open; the quadratic search is gone, the time is still not measured |
