# Review of Build 006.4 (automated geodata import)

2026-12-26, two rounds of independent read-only QA review of code and tests. The reviewer ran nothing itself. Round 1 found 13 points, round 2 checked their fixes and found 5 more. The fixes of round 2 were tested but **not** reviewed again.

## Round 1

| # | Severity | Finding | Result |
|---|---|---|---|
| 1 | blocker | a route with a line but without heights could not be created | fixed; test |
| 2 | high | later import discarded or overwrote what the user changed meanwhile | such an import is refused, only assets touched by the import are rolled back; test |
| 3 | high | Stop could miss a click, because the page was rebuilt every frame | page is rebuilt per step; test with press and release in different frames |
| 4 | high | covered width was too large when gaps were smaller than 10 m | edges of gaps are measured completely; test |
| 5 | high | later import did not notice a changed reference file | compared with the check; test |
| 6 | high | crash between the saves of a later import left no trace | the route check reports it and a new import repairs it; test of the report. **No journal for the later import** |
| 7 | high | a failed coverage analysis gave no reason and no way out | reason is shown, consent for WGS 84 and ETRS89 heights added; test of the consent |
| 8 | low | choosing a known folder again reset columns, recursion and geoid grid | kept; **not tested** |
| 9 | low | route ID was not checked before the cache folder is deleted | no dots in the folder name; **not tested** |
| 10 | low | refused files were not named when others were accepted | named; **not tested** |
| 11 | low | the kind of licence stayed when the licence was edited | derived from the text; **not tested**. Unknown licences count as text of the provider |
| 12 | low | window could open while the editor still reads the project | refused; **not tested** |
| 13 | low | report of a continued creation described a check that never ran | reads the saved manifest; **not tested** |

## Round 2

| # | Severity | Finding | Result |
|---|---|---|---|
| N1 | blocker | after removing the height folder the old coverage stayed and was saved | results without sources do not count; test |
| N2 | medium | files changed while the creation was stopped after the check were imported | line and height files are compared again; test |
| N3 | medium | after Stop and Undo the name of the geo asset could stay taken | the stopped import is released first; test |
| N4 | low | typed provenance was not saved in the draft in every case | marked as unsaved; **not tested** |
| N5 | low | a check during a later import can clean the same cache folder | open; costs only time |

Also from round 2: the consent is asked for every file, not only the first; the later import takes it over from the route; three weak tests were made strict.

## Confirmed by the review

Height and coordinate systems are never guessed, missing heights are never filled, no absolute path is stored, runtime modules have no editor dependency, and creation, undo and lifetimes follow the rules of 006.3.

## Open points

- Rollback of a later import saves the old values again. If this save fails too, the error is reported but the file is not restored byte by byte.
- An import that was interrupted after the reference asset was saved leaves this asset; the next import uses another name.
- Not testable by reading: native dialogs, closing the editor during a later import, source control, scaled displays, very large folders.
