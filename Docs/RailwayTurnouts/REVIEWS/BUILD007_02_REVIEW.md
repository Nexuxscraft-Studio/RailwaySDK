# Review of Build 007.2 (mathematical core of RailwayTurnouts)

2026-12-30. Two independent read-only reviews by agents that had written none of the code: **A** architecture and scope, **B** mathematics. **No critical finding.** 1 high, 7 medium and 8 low ones; one medium finding was accepted by the owner as a limit.

The reviewers could not run anything. The lead ran the tests and the Unreal compile after the corrections.

## High

| | Finding | Result |
|---|---|---|
| A-H1 | equal helper names in several files break the unity build of Unreal | found by the first Unreal compile at the same time; one shared constant, names made unique, compile passes |

## Medium

| | Finding | Result |
|---|---|---|
| B-M1 | a branch with a reverse curve beside its blades was accepted, and the smallest flangeway reported too large (about 0.027 m instead of 0.004 m) | refused as `ElementNotSupported`: the branch must turn away up to the heel (MATHEMATICS §7). Both cases of the reviewer are tests. Not possible with straight – arc – straight |
| B-M2 | a plan given directly, starting 5e-7 m beside Toe with a tip of 0, read an empty value | `PathsInvalid`; test |
| A-M1 | a missing wing rail was not reported | `CheckNotMade`; test |
| A-M2 | the measuring depth of the gauge was lost when paths were read, and not compared | part of the plan, compared, test |
| A-M3 | reasons were lost when paths were written or read | `MakeAlignments` reports its reason; `ReadAlignments` hands on the reports of the builder |
| A-M4 | several codes had no valid neighbour close to the limit | neighbours added at 1e-9 from the limits |
| A-M5 | the layout holds one frog and two paths, so a three-way turnout would change its interface | **accepted by the owner on 2026-12-30** for Build 007 ([TO-O4](../DECISIONS.md)). Only the simple turnout is approved (DD-O4). The crossing search itself is general |

## Low

| | Finding | Result |
|---|---|---|
| A-L1 | fewer pieces than needed can be written, but are refused when read | stated in the interface; test |
| A-L2 | `NotConverged` counted as "impossible" | meaning of *invalid* widened |
| A-L3 | documents incomplete | completed |
| A-L4 | `using namespace` at file level | single names |
| B-L1 | a contact beside a common rail could be lost | the common part is limited to both elements; test in both orders. Found with it: a common part in the middle of a long element is now recognised |
| B-L2 | with a head hardly thicker than the tip, the place of the smallest flangeway lay in front of the blade | starts at the tip; test |
| B-L3 | wrong code for a port less than a millimetre behind the frog on a reverse curve | both lengths are compared. No test of its own |
| B-L4 | no upper limit for the number of pieces | 100,000 for one arc; test |

Two remarks on comments (curvature of the free width, bound of the heights) were worked in, and a test in which the cant decides the number of pieces was added.

## Confirmed by calculation of reviewer B

Signs for both hands, crossing search, frog and limit angle, knees, guard faces, all wheelset inequalities, blade points, smallest flangeway of normal turnouts, common plane with the sign of the cant in all four cases, and **the corrected rotation of the blade** ([D1](../BUILD007_02_IMPLEMENTATION.md)).

## Review of the owner

The owner read the source before the merge and gave two hints. Both were tried in a throwaway program outside the repository.

| | Hint | Result |
|---|---|---|
| O-1 | `FindRailCrossings` divides by the change of station along the other rail, which can go to zero | **confirmed, low**: a rail shrunk to nearly a point beside the centre of an arc was reported as a common rail; with the paths exchanged as a touch, and below about 1e-15 not at all. No effect on the simple turnouts tried. Now such a rail is refused below `K_SmallestRailRatio`, and a common rail needs a length. Without the check of the length the new test fails |
| O-2 | `ReadAlignments` reads the first profile point; are empty profiles refused before? | **no fault**: the builder requires two points, so the function returns `PathsInvalid` earlier. About 60 faulty inputs were refused without a crash. Tests for profiles and cant with no or one point added |

The limit was first set to 1e-9. A new test showed that a touch could still be lost at 2e-9, because the station on such a small rail is rounded by about 1e-15 m divided by the ratio. It is therefore 1e-6. A test that expected `RadiusInvalid` for R = G/2 + 1e-12 had a wrong expectation: this turnout does not use the shrunk rail and stays valid. No tolerance of a test was changed. No agent has reviewed this correction.

## Second look

Reviewer B checked the corrections of B-M1, B-M2 and B-L1 to B-L4 again: fixed, and no valid straight – arc – straight turnout is refused by the new condition. One new low finding: a common rail on an arc could be reported as a contact, because the station on a circle starts again. Corrected with a test; **this last correction was not reviewed again**. It has no effect on turnouts, whose through path is straight.

Left as a known limit (low, theoretical): if a reverse arc lies beside a flexible blade and the branch still turns away, a minimum inside the bending zone could be missed by an estimated 0.1 mm or less. Not possible with straight – arc – straight. The corrections of review A were not checked again by a reviewer; tests cover them.
