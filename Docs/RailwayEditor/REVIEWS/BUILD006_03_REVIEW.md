# Review of Build 006.3 (route creation wizard)

2026-12-25, one independent read-only QA review of code, specification and engine source. It ran nothing itself. Its verdict was "do not merge before findings 1 to 3 are fixed". All findings below were then fixed; the fixes were tested but **not** reviewed again.

| # | Severity | Finding | Result |
|---|---|---|---|
| 1 | high | after a stop, a level or asset that the user made under the planned name was taken over, and undo deleted its actors | names are checked again before each step; test |
| 2 | high | continue noted changes of the user as content of the wizard | such files stay marked "please check"; actors of the user are never noted; test |
| 3 | high | undo trusted the asset registry while it still reads the project | undo is refused until then; **not tested** |
| 4 | medium | replacing the journal could leave only the temporary file | complete temporary files are taken over; test |
| 5 | medium | the German height system was chosen in neighbouring countries without a remark | page Origin and Summary always say so; test with Zurich. A border polygon would be better |
| 6 | medium | height systems of other countries were called ellipsoidal | own message, marked in the search; test |
| 7 | medium | the anchor was removed from an existing level although something else used it | same check as for new levels; **not tested** |
| 8 | medium | wrong menu name "Vector Import" | corrected |
| 9 | low | Summary not refreshed after the project was read; wrong sentence when closing after Keep; last page lost when the editor closes | fixed; **not tested** |
| 10 | low | the confirmed undo list did not include the content of the files; anchor name in the journal checked too loosely | hash is compared, name must lie in the actor folder; test |
| 11 | low | an estimated height did not say that it is used as a height in the chosen system | the warning names the system |
| 12 | low | results of closing and saving the level not checked in undo | checked, nothing is deleted then; **not tested** |

Found by the new tests, not by the review:

- Undo crashed the editor if a staged `.tmp` file was left.
- An asset that was saved a moment ago, or not saved yet, was not seen as a user of the route, and undo deleted what it uses.
- The creation stood still while the wizard window was not drawn.

Confirmed as correct by the review: refusal with unsaved level changes and during Play In Editor, no asset before Create Route, units and heading, order of the origin lock, module boundaries, no token field, window lifetime.

Added after this review and **not** reviewed independently: place, author and default gauge with schema 2 of the route asset (owner decision 2026-12-25). They are covered by tests.

Open: the check runs on every key press and lists the actors of a chosen existing level. The time in very large levels was not measured.
