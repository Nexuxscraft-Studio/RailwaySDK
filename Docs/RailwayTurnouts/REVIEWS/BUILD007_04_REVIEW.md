# Review of Build 007.4 (connection of turnouts with track)

2026-12-31. **This is the review of the author (Claude Code), not an independent one.** Codex examined `e2c3bcf` after it and found nine faults that this review had missed: [review](BUILD007_04_CODEX_REVIEW.md), [answer](BUILD007_04_CORRECTIONS.md). Where this text differs from them, they are right. Method: reading the whole difference of the product code to `5db39e0`, a search for all places that write tracks, joints and turnouts, and tests.

## Findings

| | Finding | Result |
|---|---|---|
| R1 medium | the end of a track at a turnout with damaged paths could be moved without a message; a later repair of the turnout would have found its neighbour elsewhere | refused with the reason; `TurnoutEditing.Beside` |
| R2 medium | a range chosen in the construction panel could move onto a path of a new turnout, which is not a track | the range is dropped; `.History` |
| R3 medium | merging equal elements when removing would have pulled the former turnout into the section of a neighbour | not merged if a section ends there; `.Carried` |
| R4 low | the tolerances of joints at ports, and an end with two joints, had no test | `.Limits`, no fault found |
| R5 low | a valid file beside the route could look unreadable while the editor still searches for assets | no fault: changes are refused during the search, and the files are read again after it |

## Conditions for removing the lock

| | Evidence |
|---|---|
| the four conditions of 007.3 | [report §2](../BUILD007_04_IMPLEMENTATION.md) |
| all places that change data | search for writes to the four arrays: only `FEdit`, the operations inside of it, and the undo protection |
| ends and ports in one way | one type, `JointAt`, `LookAt`, `WhyNotMeeting`; no caller of `ConnectionAt` in the product |
| insert and remove are atomic; undo and redo | `.Rollback`, `.Insert`, `.Remove`, `.History` |
| newer, unreadable and duplicated data | `Turnouts.Files`, `.Unreadable`, `.Ends`; these checks were not relaxed |
| no way around the rules | `FEdit::Finish` compares all joints of the route before and after each change |

## Questions for the independent review

1. `FHistory` takes an undo step back **after** the engine has carried it out. Is there a sequence, for example undo inside of another tool or during a level change, in which another change comes between?
2. A joint that was broken before a change is allowed to stay broken, so that old damage does not block work elsewhere. Can this hide new damage at the same joint?
3. `RemoveTurnout`: direction, ID and joints of the ring, of neighbours in other assets, and of a neighbour that is also connected with the branch. The last case is not tested.
4. Damaged files are looked for beside the saved route and at track actors only. Is this enough for the usual folders of a project?
5. Is "a track of its own" right if the neighbours cannot be joined, or should removing be refused?

Not examined: display, level streaming, cook, behaviour in the open editor window.
