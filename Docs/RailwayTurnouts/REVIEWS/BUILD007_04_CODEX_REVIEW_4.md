# Build 007.4 — final independent review (summary)

Codex, 2027-01-02, passed on by the owner. Examined: `072c937..66dbf0b` in a full local checkout. **GO for `66dbf0b` in the examined scope. No new findings that block a merge; N1–N7 are closed.**

| Point | Assessment |
|---|---|
| N6, files of a route that are not in memory | corrected |
| N7, content folders without access | corrected |
| folders that can be listed but not entered | corrected |
| undo of inserting a turnout refused without reason | corrected |
| empty packages of files that only the level names | corrected |

**Run by Codex itself** (UE 5.9.0, Linux, NullRHI, a separate copy of the project with the modules that were already compiled): `N6Unloaded` 6 of 6, `N7NoAccess` 7 of 7, `Turnouts.Unreadable` 1 of 1, no warnings. No access check was skipped.

**Evaluated from the existing reports, not run again:** 281 of 281 passed, 280 different tests, 19 with warnings. The test in two groups is `Railway.Editor.Tracks.Snapping`.

**Limits:** the editor modules were not built again. Wizard, GPU, manual undo, Shipping, cook and packaging are not examined. Windows is not required for this approval, by decision of the owner. Blocking changes because of unreadable files is accepted for this state of development; the time of the search should be watched in larger projects.
