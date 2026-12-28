# Review of Build 006.8 (track geometry and profile editing)

2026-12-27, independent read-only QA reviews of code and tests by separate review agents. The reviewers changed nothing and ran nothing themselves; "confirmed" means traced in the code. No critical finding.

## Round 1: persistence, IDs, undo, connections, rendering

| # | Severity | Finding | Result |
|---|---|---|---|
| A1 | medium | after Undo the marked place was at another place of the track | the mark is dropped when the track changes without an announced map; test |
| A2 | medium | write-protected level and actor files were not checked before Split, Join and Delete | checked before anything changes in the level; test |
| A3 | low | a refused step could place a missing actor without an undo step | the level is only touched when the step got that far; test |
| A4 | low | Split in the height profile selected only the second half | both halves; test |
| A5 | low | the preview could change a track that is not selected without naming it | the box always names the track |
| A6 | low | the mark was lost when its track was joined into another one | the map is applied after the change; test |
| A7 | low | Reverse: direction of the parallel offset undefined, the same ID twice turned sections twice | direction documented in the asset header (comment only), IDs used once; test |
| A8 | low | a new step of the curvature at a connection was not reported | warning; test |
| A9 | low, suspected | Undo during a drag | the drag ends |

## Round 1: usability

| # | Severity | Finding | Result |
|---|---|---|---|
| B1 | high | *Split Track Here* could split a track that is not selected | the marked place counts only for a selected track |
| B2 | high | Delete in a panel could delete actors selected in the level | the panels keep the key; test with real key events |
| B3 | medium | leaving a number field without typing could change the geometry by rounding | an entry equal to the shown value is no change; curvature with nine digits; test |
| B4 | medium | the dragged value was not shown | old and new value beside the mouse |
| B5 | medium | a valid preview was red after a refused input | the colour belongs to the preview, the refused input has its own text; test |
| B6 | medium | the preview did not name its track | same as A5 |
| B7 | low | "Other segments that move" gave only a number | names the segments |
| B8 | low | *Suggest* was grey without a reason | stays enabled and gives the reason |
| B9 | low | mixed decimal separators | one format |
| B10 | low | Marked Place accepted places outside the track | refused |
| B11 | low | several elevation data sets were reported as none | own text |
| B12 | medium, suspected | Undo during a drag, closing the panel during a drag | the drag ends; the panel ends it when it is closed |
| B13 | medium, suspected | pauses while a tile without cache is read | measured, see [validation](../BUILD006_08_VALIDATION.md#performance) |

## Round 1: mathematics and profiles

| # | Severity | Finding | Result |
|---|---|---|---|
| C1 | high | with both ends fixed and one single gradient, the end gradients changed without a message | refused; end gradients compared after every such change; test |
| C2 | medium | terrain gaps shorter than 5 m were bridged by the suggestion | every ground point is checked, more than 20 m without a point is a gap; test |
| C3 | medium | a split 0.5 to 0.9 mm beside a vertical curve changed heights by about 0.01 mm | refused below 0.9 mm; test |
| C4 | low | a suggested vertical curve could fall slightly below the entered radius | reserve between curves and a final check; test |
| C5 | low | a gradient exactly at the limit was refused | allowed; test |
| C6 | low | Join did not count the effect of a small difference of the gradients | counted; test |
| C7 | low | a height outside the track was accepted by the interface | refused; test |
| C8 | low | elements below 0.5 mm disappeared in a split | kept; test |
| C9 | low | contradicting values were partly ignored | refused; test |
| C10 | low, suspected | two halves of a vertical curve might not become one again near its end | the height at the joint is compared; test |

The reviewers also named tests that would have passed with wrong code. These tests are stricter now, and `Change.Review`, `Change.Ring`, `Change.Sequence` and the case `HardCuts` were added.

## Found by the tests after round 1

| Severity | Finding | Result |
|---|---|---|
| high | several tracks with different constructions: the panel read itself again in the middle of the change and overwrote the chosen value | the panel waits until the change is finished; test without and with renderer |
| test only | comparisons of stored data used six decimals | all digits now |

## Round 2: check of the fixes

A fourth reviewer checked the fixes of round 1. Most were confirmed; the following was left or new. No critical or high finding.

| # | Severity | Finding | Result |
|---|---|---|---|
| D1 | medium | Ctrl + click on another point: the field that lost the focus wrote its value to the new selection | the focus moves before the selection changes; test with real mouse events |
| D2 | medium | Delete still reached the level editor after a click beside the controls | the panel takes the focus; test with real events |
| D3 | medium | Undo and a mouse movement in the same frame left an unwanted preview, possibly with an old element number | the tracks are read before each step of a drag; test |
| D4 | low to medium | a refused step could add another missing actor | the level is only touched after all checks |
| D5 | low to medium | a write-protected actor in a wrong place was still changed | refused before anything changes |
| D6 | low | From Terrain: a gap that reaches over the end of the part was missed; a gradient exactly at the limit depended on rounding | fixed; tests |
| D7 | low | the marked place could be lost after extending a track; two "not used" messages | fixed |
| D8 | low | a track with places closer than 0.9 mm in its data: a vertical curve becomes slightly shorter in a split, below 0.02 mm in height, without a note | **open**, documented; the editor itself never makes such data |

## Round 3: check of the fixes of round 2

The same reviewer confirmed D1 to D7. Two low findings were new: a drag whose steps had all been refused survived an undo, and an old message could be repeated. Both were fixed afterwards and are covered by tests, but not reviewed again. While testing this, one more was found and fixed: a drag directly after redo would have ended at once.

## Round 4: correction of low panels

One reviewer read commit `f464bfa`. No critical or high finding, three medium ones: one pixel was left to scroll in high panels, the test accepted that, and Track Placement has the same defect as the corrected panels. The new test also stood in the wrong tour and checked Route Properties without a selected track. The scroll bar and the test were corrected and tested, not reviewed again. The rest is listed for [Build 006.10](../BUILD006_08_VALIDATION.md#left-for-build-00610).

## Known limits that the reviews confirmed

- Reading an elevation tile that is not in the cache blocks the editor for a moment ([measured](../BUILD006_08_VALIDATION.md#performance)).
- The buttons in the Height Profile act on the track that this window shows and names, also when nothing is selected.
- Connection, element and section IDs are not part of the message about stations; see [requirements for later builds](../FUTURE_TRACK_REFERENCES.md).
