# Review of Build 007.1 (architecture of RailwayTurnouts)

2026-12-29. Two independent read-only reviews by agents that had written none of the documents: **A** data, integration, editor; **B** mathematics, rendering, state, tests. Both compared the documents with the code. **No critical finding.** 7 high, 16 medium and 12 low ones; all were worked into the documents.

The reviewers could not run anything. They calculated formulas and many table values by hand; the lead ran the reference script.

## High

| | Finding | Result |
|---|---|---|
| A1 | the planned check of a definition is in a module that cannot reach the layout or the rail profile | editor validator in RailwayRenderingEditor; one function for head and foot width (DATA_DEFINITIONS §6) |
| A2 | the asset has to compare ports, but the comparison is in the editor module | moves to TrackCore in 007.3 |
| A3 | moving a turnout as "remove and insert again" gives track the wrong construction and collects element borders | moving is an operation of its own (TRACK_INTEGRATION §5.3), with a test |
| A4 | in a new project no turnout would appear while branching, because the SDK has only synthetic definitions | one choice at the first branch, remembered; stated for the owner in DECISIONS (EW-O5) |
| B-H1 | the gap between blade and stock rail is smaller than the chord error of the coarser LODs, so both could overlap | own chord limit in every LOD (RENDERING §2.1) |
| B-H2 | with only one connected rear port two beds lie in one plane | trimmed there too (RENDERING §6.2), test |
| B-H3 | the existing code for beds refuses strips without width and skips close stations | three necessary changes named (RENDERING §6.2) |

## Medium

| | Finding | Result |
|---|---|---|
| A5 | some decisions were planned after the format that contains them; `JointAt` one build too late | moved to 007.3 |
| A6 | missing lengths were read as 0 | own value for "not set" |
| A7, B-M7 | different limits in two documents | MATHEMATICS decides |
| A8 | a port cannot be used where the editor expects a track | type "track end or port" |
| A9 | undo of the first branch segment would end the chain | goes back to the open port |
| A10 | moving without a neighbour was not specified | table in TRACK_INTEGRATION §5.3 |
| B-M1 | "leg too short" cannot be found by the general search | legs extended for the search only; new code `NoCrossing` |
| B-M2 | the formula of the real frog point is wrong just above the limit angle | confirmed by calculation (0.18 mm); numeric solution, new cases SYN-T7 and T8 |
| B-M3 | transfer zone at the frog in the wrong interval | table corrected |
| B-M4 | step number ambiguous with several steps in one frame | formula stated |
| B-M5 | "moving" and "end position" true at the same time | order of the states, more rows |
| B-M6 | a test case would raise two codes | other values, form of movement stated |
| B-M8 | sleepers with one connected rear port contradictory | one rule for each port |
| B-M9 | Shipping start missing in the GPU rules | counted, only through the script |
| B-M10 | search less accurate than the limit of its test | search down to the resolution of `double` |

## Low

A11 to A14 and B-L1 to L8 (missing codes and tests, includes, marks at a border, neighbours in another asset, station of trailing contact, mobility, wording of the script): corrected in the documents.

## Second check, of the corrections

Both reviewers checked the changed sections. No high finding left. They found 4 medium and 9 low remainders, all corrected afterwards: tests that use `ConnectionAt`, stations after a move and free turnouts, redo at the open port, track without sleepers if only one rear port is connected, and wording or numbers in single places. These last corrections were not reviewed again.

## Found correct

Callers of `ConnectionAt` complete; descriptions of `BrokenBy`, `FEdit`, `Commit`, `CutOut`, Split, Join, Reverse, custom versions and `PostLoad` agree with the code; no cycle in modules or build order; frog, blades, forms of movement, wheelset inequalities, common plane, stored parabolas and the formula of arrival derived again with the same result; synthetic values labelled.
