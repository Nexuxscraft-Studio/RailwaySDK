# Build 007.4 — answer to the third review

Third review, of `072c937`, static and on GitHub only, passed on by the owner on 2027-01-02: hold the merge until N6 is settled, and correct N7 in the same pass. Before: [second review](BUILD007_04_CODEX_NACHREVIEW.md), [answer](BUILD007_04_CORRECTIONS_2.md). **Nobody has reviewed the corrections below independently.**

Both findings are confirmed by tests that were written first and failed on `072c937`.

## Findings

| | Finding | Correction | Test `Railway.Editor.TurnoutFindings.` |
|---|---|---|---|
| N6, high | undo and redo of a route that is not open did not see its files that are not in memory, so an ID could come back that such a file uses now | before such a step all geometry files of the route are loaded and checked too. If one cannot be read, or the editor is still searching for assets, the step is taken back with a message that names the reason | `N6Unloaded`: undo, redo, damaged content, damaged header; two steps that fit |
| N7, medium | a content folder below a folder without access rights looked like a missing one and was skipped | if a folder seems to be missing, the folder above is listed. Only if that works and does not name it, it is missing. Otherwise changes are blocked and the folder is named | `N7NoAccess` (Unix only): missing; parent, root and a folder below, each closed and list-only |

## Found on the way

- **List-only folders.** On Unix a folder can be listed but not entered. The engine then leaves out its files and reports success. Such folders block changes now, at every depth.
- **A right undo was refused.** If another file of the route had gone out of memory since, undo of inserting a turnout was taken back although nothing had changed. A file that was loaded again is now recognised by its path and content.
- **Empty package in memory.** The gap that was closed for the search of all files also existed for files that only the level names. Tested in `Turnouts.Unreadable`, which failed before.

## Runs

Kubuntu, UE 5.9.0, Clang 20.1.8, NullRHI, Development Editor. All eight groups on the final code: **281 of 281** (one test is in two groups, 19 with warnings). These are the 268 of the last answer and 13 new ones.

Searching all content folders took 3.4 ms (2.7 ms before) in this project, and 87.5 ms (84.9 ms) with 3000 more files; one run each. Undo and redo of tracks now include this search.

## Open

- **NOT RUN:** Windows, including the new access check, whose test exists for Unix only; `Railway.Editor.Wizard`; any GPU run; undo by hand in the editor window; Shipping, cook, package. The engine-free cores were not run again, their code is unchanged.
- While a file anywhere in the content folders cannot be read, undo and redo of tracks in a saved route are refused, like every other change.
