# Review of Build 006.5 (terrain generation and environment)

2026-12-26, independent read-only QA review of code and tests by two reviewers: one for the editor part, one for the geo services. The last fixes of 006.4, which had not been reviewed, were included. The reviewers ran nothing themselves. A second round checked the fixes.

## Round 1: 006.5

| # | Severity | Finding | Result |
|---|---|---|---|
| B1 | critical | after a stop during the terrain or light step, Undo counted every unknown Landscape, proxy, folder or light in the level as its own | the journal marks open work; unknown files are looked for only after a crash and only by route ID, Landscape GUID and name; test with a foreign Landscape |
| A1 | critical | if saving failed during a confirmed replacement, the new Landscapes with the user's height layers were deleted | they stay in the level, the user is told to save; test with an artist layer |
| B2 | medium | a corridor file edited after Stop counted as changed by the run | only after a crash; test |
| B3 | medium | new actors got the data layer that is current in the editor | own empty context; **not tested** |
| B4 | medium | light inside of actors that are not loaded was not mentioned | their number is named; **not tested** |
| B5 | medium | Add Light and Sky could not be undone | one transaction; test |
| B6 | medium | the consent for gaps survived another strategy or moved holes | bound to strategy and content of the heights; test |
| B7 | medium | the report could say "Nothing is added" after adding | names what was added and kept |
| A2 | medium | with an old corridor file and finished Landscapes the creation could not be completed | one run corrects the file; test |
| A3 | medium | rollback wrote an old coverage over a newer import | only the generation notes are restored; test |
| A4 | medium | the layout was guessed too small from cut Landscapes | block numbers decide; test |
| A5 | low | tiles whose data are gone made the run fail | own state and text |
| A6 | low | a second rollback repeated old messages | reset |
| A7 | low | rollback did not handle Play In Editor or another level | waits, or names the rest; **not tested** |
| B8 | low | missing geodata blocked light and sky in the window | terrain is switched off then |
| B9 | low | Add Light and Sky during Play In Editor | refused; **not tested** |
| B10 | low | "Husky" was taken for a sky system | upper and lower case count |

## Round 1: fixes of 006.4

N1 to N4 are right. N2 does not report an **added** file. N5 is open and low: no wrong heights are possible, only lost time, or a tile that cannot be generated because its source is gone too.

## Round 2

A1 and B1 are confirmed as fixed. The reviewer followed each case of a failed replacement and found no way to lose heights. New points:

| # | Severity | Finding | Result |
|---|---|---|---|
| C1 | medium | a refused start or Stop before the first tile left the crash mark in the journal | the mark is set only directly before the work; test |
| C2 | low to medium | tiles that keep older heights offered "correct the file" without end | named as own state; doubled Landscapes are reported; test |
| C3 | low | leftovers after two failures in a row were in no journal | noted as "please check"; **not tested** |
| C4 | low | the list of emptied files survived another level | bound to the level; **not tested** |

## Round 3

The fix of C1 to C3 was checked again.

| # | Severity | Finding | Result |
|---|---|---|---|
| M1 | medium | terrain that the user makes between Stop and Continue could be noted as own when the run fails afterwards | files are listed again before each continuation, also after the Stop button of the open wizard; test for both ways |
| M2 | low to medium | after a crash and a refused start, Undo left the route assets | the corridor file is noted as "please check"; **not tested** |
| M3 | low | a crash file edited by the user was noted with its new content | keeps the old mark and stays; **not tested** |

The reviewer confirmed that M1 is closed and found no other defect of medium or higher severity in the changes.

## Confirmed by the review

Units, axes and offsets; heights against the source; one generation service for wizard and window; cancel and consent; detection of a different line or width; lifetimes of background work; visibility and collision of cut areas.

## Open points

- A sky class written only in lower case is not recognised as a sky system.
- After a crash in the light step, actors of the user with the same names (for example "SkyLight") are listed as "please check".
- Not proven: killing the editor during a save, source control, locked files, Play In Editor and change of the level during a run.
