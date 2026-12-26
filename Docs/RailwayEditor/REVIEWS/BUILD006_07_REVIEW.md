# Review of Build 006.7 (interactive track placement)

2026-12-26, independent read-only QA reviews of code and tests by separate review agents. The reviewers changed nothing and ran nothing themselves. No critical finding in any round.

## Round 1: mathematics and parallels

| # | Severity | Finding | Result |
|---|---|---|---|
| A1 | high | parallels ignored the gradient of a joined end | height and gradient of the same cross-section are solved; warning if there is no room; test |
| A2 | high | two vertical curves could overlap by rounding, the click failed | fixed distance between them; test |
| A3 | medium | tiny automatic transitions between nearly equal radii | at least 0.1 m, equal within 1e-9 1/m; test |
| A4 | medium | joins ignored *Through Mouse* and *Side* | largest radius that fits; wrong side is refused; test |
| A5–A9 | low to medium | wrong limit in a message, reference of the parallel solution, start gradient of a free start, nearly symmetric tangents, negative radius and heights that are not numbers | fixed; tests |
| A10 | low | comment on the range of an angle | corrected |

## Round 1: persistence, undo, rendering

| # | Severity | Finding | Result |
|---|---|---|---|
| B1 | high | a deleted track stayed invisible after Undo | meshes are built again; test with a renderer |
| B2 | high | after copying the asset, edits could go into the wrong one | reported, no change until one is deleted; test |
| B3 | medium | a connected end could be extended when it was met without a snap | refused, the chain ends; test |
| B4 | medium | a missing asset was loaded again in every frame | once; test |
| B5 | medium | a file of a newer version could be changed | refused; test |
| B6 | medium | no common time limit for many tracks | about 4 ms per frame for all |
| B7–B13 | low | assets still being read, invalid scale, write-protected asset and Show Tracks, "changed" mark after a refusal, damaged tracks, commandlets | fixed, partly with tests; copies in data layers are a known limit |

## Round 1: tools and usability

| # | Severity | Finding | Result |
|---|---|---|---|
| C1 | high | a name that was being typed could be given to the track selected next | each item has its own object; test |
| C2 | high | wheel messages and the preview disappeared after each step | stay until the mouse moves; test with real events |
| C3 | medium | settings changed after the first click had no effect | direction, gauge and parallels follow until the first segment; later changes are announced; test |
| C4 | medium | an end could be taken from too far beside the ray | limited by Snap Distance; test |
| C5 | medium | the construction was checked for each mouse move | remembered; measured |
| C6 | medium | start height with Gradient Lock came from Elevation instead of the terrain | terrain; the lock acts on segments only |
| C7 | medium | search for each selected element, drawing without cache | map of elements, cached paths; measured |
| C8 | medium | saving a level ended the tool | does not any more |
| C9–C17 | low | unknown height shown as 0, start of a range, dependent switches, notice for a taken-over construction, several objects at once, text in the wrong view, frequent saving of settings, a test without effect | fixed, partly with tests |

## Found by the end-to-end test after round 1

Points of the track a few nanometres apart made the mesh of a whole chunk fail; the track was stored correctly but not visible. High. Fixed in the mathematics ([§4](../TRACK_PLACEMENT_MATHEMATICS.md)); every random chain is now checked for it.

## Round 2: check of the fixes

| # | Severity | Finding | Result |
|---|---|---|---|
| D1 | medium | outliner and validation used the old list of assets once | read before; test through Refresh only |
| D2 | medium | Show Tracks was off for a write-protected asset; copies would have been treated wrongly | own check; test with a protected file |
| D3 | medium | switching the grid on moved a start that was already set | the start stays; test |
| D4 | medium | *Through Mouse* between parallel ends missed narrow ranges of radii | exact lower limit; test |
| D5 | medium | tracks of a hidden and shown level stayed invisible in the game | built again; test in Play In Editor |
| D6 | medium | chunks were not updated when the anchor moved and the camera did not | measured relative to the track; **not tested** |
| D7 | medium | views from above did not report their position | the editor passes it; **not tested** |
| D8–D14 | low | text beside the mouse in two views, missing construction loaded again, damaged asset with the same track twice, nearly equal tangents, warnings in each frame, curve ends near an element border | fixed; tests for the mathematics and the construction |

## Round 3: check of round 2

| # | Severity | Finding | Result |
|---|---|---|---|
| E1 | medium | the view from above was still ignored while a perspective view was visible | the viewport in which the user works comes first; **not tested** |
| E2 | low | the text could still appear in two views | only in the view with the mouse |
| E3 | low | advice for a damaged asset could not be followed | names the earlier version of the file |

These last three changes were tested, but not reviewed again.

A snap to an end high above the mouse is intended and [documented](../SNAPPING.md).

## Manual check by the owner, 2026-12-26

Finding: track laid with simple rails could not be changed to `DA_SYNTH_TrackVisual_1000_Ballast_Wood` afterwards. Examined on a separate synthetic route with real mouse events in the panels.

| # | Severity | Finding | Result |
|---|---|---|---|
| F1 | high | after selecting track, Track Placement stayed in front of Route Properties. Both had a field *Track Construction*; the visible one is only for new track, and changing it did nothing to the selected track, without a message | selected track brings Route Properties to the front; the other field is named *(new track)*, with a note and a button; test |
| F2 | high | simple track with cant was refused by every SDK construction, because the rails are 15 mm nearer than the cant reference width | allowed, geometry stays bit by bit; test |
| F3 | medium | changing the construction of track without cant changed the stored cant reference width | stays; test |

Asset list, comparison with the gauge, meshes, undo, redo and saving worked before. F1 fits the saved data of the owner (new construction in the settings for new track, track without cant and still simple). That these were the steps of the owner is a **conclusion, not observed**.

The list of constructions is not filtered by gauge: constructions for 1435 mm are offered and accepted on 1000 mm too. Route Validation only warns if the sleepers are unusually long for the gauge (ED-O17); this was not checked for each SDK construction.

## Round 4: review of these corrections

By a separate review agent that only read the code. No case was found in which a change of the construction changes the geometry or leaves an old mesh.

| # | Severity | Finding | Result |
|---|---|---|---|
| G1 | medium | F1 was not solved while Lay Track stays on after Finish: no panel, no note | only a running chain counts now; test with the tool switched on |
| G2 | low | the test did not switch the tool on and could not find G1 | done |
| G3 | low | changing the construction of a track whose chain is still being laid: the next piece becomes a new, connected track | documented, not changed |
| G4 | low | a wrong stored reference width was no longer reported | warning above 5 % of the gauge; test |
| G5 | low | three statements in documents and a comment did not fit the code | corrected |
| G6 | low | some tests prove less than their name says; none measures the distance of the rails or the angle in the mesh | open |
| G7 | low | Route Properties docked in the stack of the Route Outliner covers it after the first click; in a sidebar it may not open (suspected) | open; the default layout is not affected |

The corrections of this round were tested, but not reviewed again.
