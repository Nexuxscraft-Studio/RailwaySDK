# Review of Build 007.3 (definitions and saved data)

2026-12-30. **This is the review of the author (Claude Code), not an independent one.** The independent review by Codex/ChatGPT follows on the pull request. Method: reading the whole difference with the questions of the brief, and tests.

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
