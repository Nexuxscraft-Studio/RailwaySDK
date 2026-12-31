# RailwayTurnouts — validation and tests

Status: specification of Build 007.1. **Level 1, V01, V02, G01, G02 and G04 exist since 007.2** ([results](BUILD007_02_IMPLEMENTATION.md)), **A01 to A07 since 007.3** ([results](BUILD007_03_IMPLEMENTATION.md)); the others do not exist yet. Marks B, P, O as in [ARCHITECTURE](ARCHITECTURE.md); unmarked statements about new behaviour are P. All values are synthetic.

## 1. Levels, in the order of the owner (B)

| | Level | Runs as | Needs |
|---|---|---|---|
| 1 | independent mathematical reference | standalone program, plain MSVC | no Unreal |
| 2 | small deterministic functions | the same program | no Unreal |
| 3 | geometry and connections | the same program; edit functions as automation | NullRHI |
| 4 | saved files | automation | NullRHI |
| 5 | targeted rendering | mesh checks without GPU; four pictures | D3D12 only for the pictures |
| 6 | few editor integration tests | automation, session class without viewport | NullRHI |
| 7 | acceptance by the owner | by hand, short list (§9) | the owner's editor |

A lower level is not a reason to skip a higher one, but a fault should be found in the lowest level that can show it. **Large tours through the user interface are not an acceptance criterion (B).**

Sub-builds are those proposed in [IMPLEMENTATION_ROADMAP](IMPLEMENTATION_ROADMAP.md).

### 1.1 How they run

| Runner | Content |
|---|---|
| `Scripts/Test-TurnoutCore.ps1` (new) | like `Test-TrackCore.ps1`: search for engine names in `TurnoutCore`, then `cl.exe /std:c++20 /fp:precise /W4 /WX` with TrackCore and TurnoutCore, one program, exit code. The same case files are included in automation tests, as TrackCore does |
| `Scripts/Test-RailwayCore.ps1` | gets a switch `-IncludeTurnouts` with a list of names that must have passed. It runs with `-NullRHI` |
| `Scripts/Invoke-GpuTest.ps1` | **the only way** to start anything with D3D12 |

GPU rules (B, [AGENTS.md](../../AGENTS.md)): one D3D12 instance on the whole computer, one after another; every exit code is checked; **8 (blocked) and 9 (graphics reset) stop the whole chain**; no automatic repeats; after a reset only the owner allows further tests. A passed test is not run again without a changed reason. Tests that write assets need their own project copy. Build with `-DisableAdaptiveUnity` before a commit.

### 1.2 Tolerances

Rule of [RailwayTrack §2](../RailwayTrack/VALIDATION_AND_TESTS.md): about 100 times the error of the prototype, and far below 1e-6 m. The largest difference of the two methods in the prototype was 7.11e-15.

| Quantity | Limit |
|---|---|
| places, stations, offsets of the layout | 1e-11 m |
| angles | 1e-13 rad for closed forms, 1e-11 rad from a searched crossing |
| smallest blade gap against dense samples | 1e-6 m |
| heights and cant between span ends | 1e-6 m ([MATHEMATICS §8.3](MATHEMATICS.md)) |
| mirror image | 1e-12 m |
| p at an end position | exactly 0 or 1 |

These are first values. If a limit fails, the reason is found first; a limit is never raised to make a test pass.

## 2. Level 1: mathematics (007.2)

Expected values are literal constants from `Reference/turnout_reference.py` with the case in a comment. The test never calls Python and never takes its expectation from the code under test.

| ID | Content | Passed if |
|---|---|---|
| T-TO-M01 | SYN-T1 to T4: every row of [MATHEMATICS §11.2](MATHEMATICS.md) | limits of §1.2 |
| T-TO-M02 | SYN-T6, C1, X1, M1 with the general crossing search | all roots, in order, with angles; none twice |
| T-TO-M03 | crossing search: root exactly on an element joint, common rail, touching rails, no crossing (`NoCrossing`), parallel rails, legs too short | one root, or the right status; ends within the limit of steps |
| T-TO-M04 | frog on both sides of θ_L: SYN-T7, T8, α = θ_L ± 1e-6 | position, angle and real point of [MATHEMATICS §11.3](MATHEMATICS.md) |
| T-TO-M05 | d(s), tip, full head, heel for both blades | limits of §1.2 |
| T-TO-M06 | S(q) of both approved forms (no clamped beam, MAT-O2): S(0) = 0, S(1) = 1, monotone, λ → 0 equals the rotation; borders of the zone | 1e-14 |
| T-TO-M07 | **dense samples of the free width** o(s): 20,001 stations per blade, both blades, both approved forms, T1, T3, T4 | no sample below the calculated minimum by more than 1e-9; difference ≤ 1e-6. *007.2:* the free width has a corner at the full head, and even samples (0.25 mm apart) can miss it by up to 3.3e-6 m. The station of the corner from the closed formula is therefore one more sample |
| T-TO-M08 | SYN-T5: plane, grade, cant, table for N = 1 to 8 | table values within 1 %, bounds never exceeded |
| T-TO-M09 | **the stored profile built by the real `FTrackAlignmentBuilder`**: T5 with N = 5, g = ±0.04, left and right, vertical curves of length w/2 − 2 mm ([MATHEMATICS §8.2](MATHEMATICS.md)); also N = 8 and a start at x, y = 1e5 | builds without error, no `VerticalCurveOverlap`, no `GradeBreak`; height ≤ 1e-6 at 20,001 stations; both rails in the plane; for g < 0 only the expected `CantSignMismatch` |

M09 matters because the reference script evaluates its own parabolas. In 007.1 a throwaway program ran the real builder on this case (§10); M09 makes it a permanent test.

## 3. Level 2: small functions (V: 007.2; S and P: 007.8)

**Validity codes.** Each code of [MATHEMATICS §9](MATHEMATICS.md) has at least one case that gives exactly this code and one just beside the limit that does not. T-TO-V01 takes SYN-E1 to E11. The codes without a case are T-TO-V02; proposed changes to SYN-T1. All wheelset cases use the **rotation**; with the bending zone the limits are others:

| Code | Change | Code | Change |
|---|---|---|---|
| `NonFinite` | NaN, ±∞ in every field | `ThroughNotStraight` | through path of SYN-C1 |
| `ElementTooShort` | L0 = 0.0005 | `ThroughCanted` | constant cant 0.01 |
| `RatioConflict` | α = 0.12 with 1:8 | `ThroughVerticalCurve` | curve inside the interval |
| `FrogNotUnique` | path of SYN-M1 | `PlaneMismatch` | height at the port + 1e-5 |
| `CrossingTooFlat` | α = 0.0005, both legs 2200 | `PivotUnsupported` | `LowRail` with cant |
| `BladeGapSmall` | required 0.050; rotation gives 0.0463 | `AdverseCrossSlope` | g = −0.04 |
| `CheckRailTooShort` | parallel part ends at 15.40 | `WheelsetNotGiven` | no wheelset |
| `NoseUnprotected` | A 0.930–0.935, d_f 0.025–0.028 | `RadiusBelowRule` | rule 150 |
| `WheelsetJams` | A_min = 0.910, throw 0.200 (else `OpenBladeTouched` comes too) | `GradeAboveRule` | g = 0.04, rule 0.03 |
| `OpenBladeTouched` | A_min = 0.920, d_f,min = 0.020 | `CantAboveRule` | T5, rule 0.004 |
| `HeelZoneInvalid` | flexible, zone 0 | `DropInvalid` | drop depth −0.001 |
| `ElementNotSupported` | arc replaced by a clothoid | `FrogBluntInvalid` | b = 0 |
| `NoCrossing` | general search with parallel rails | `FlangeDoesNotFit` | flange height = depth |
| `RailFeetAtPort` | L_T just behind the real point, synthetic rail foot | | |

Synthetic wheelset that must pass all three checks: A 0.930–0.932, d_f 0.026–0.027.

**State** ([RUNTIME_STATE](RUNTIME_STATE.md)):

| ID | Content | Passed if |
|---|---|---|
| T-TO-S01 | T = 2 s, 100 Hz: step 50 → p = 0.25; step 199 → 0.995; step 200 → 1 | exact at the ends, else 1e-15 |
| T-TO-S02 | arrival step for T = k/f, seven frequencies from 50 to 1000 Hz, k = 0 to 5000; T = 0.105 at 100 Hz → step 11 | step k, or 11 |
| T-TO-S03 | reversal at step 50 → p = 0 at step 100; 10,000 random reversals | always inside [0, 1]; ends exact |
| T-TO-S04 | T = 0; same command twice; two opposite commands in one step | table of RUNTIME_STATE §4 |
| T-TO-S05 | every row of the command table, with secured, guard, missing definition | result, and record bitwise unchanged on refusal |
| T-TO-S06 | stop, go on, reset of the clock with rebase | p unchanged by the rebase |
| T-TO-S07 | `EvaluatePath`: no need, one, several switches; between, wrong end | three results, right priority |
| T-TO-S08 | one minute of seeded commands, **each bound to a step number**, at 30 and 144 frames per second, with several steps in one frame, and the same run twice | equal records at equal steps |

**Contact query** ([PHYSICS_INTERFACES](PHYSICS_INTERFACES.md)):

| ID | Content | Passed if |
|---|---|---|
| T-TO-P01 | intervals of T1 to T4: complete, without overlap, borders equal the layout; `Before` and `After` at every border | table of PHYSICS_INTERFACES §2.2 |
| T-TO-P02 | gauge face along a set path: distance of both guiding faces | G, except in front of the tip and in the guidance gap |
| T-TO-P03 | gauge face over p = 0 to 1 | δ of M06; continuous |
| T-TO-P04 | choice at the tip for p = 0, 1, 0.5, 1e-15; change of address by projection | right path or `NoPath`; place in space within 1e-9 |
| T-TO-P05 | free width at a trailed blade, d_f = 0.025: left blade 5.1325 on `Through`; right blade 5.1320 on `Diverging` | 1e-4 |

## 4. Level 3: geometry and connections (G01, G02, G04: 007.2; C07: 007.9; others: 007.4)

| ID | Property | Content |
|---|---|---|
| T-TO-G01 | mirror | left = right with `y → −y`, stations and gaps equal; for 1000 seeded valid sets |
| T-TO-G02 | rigid motion | placed at 16 headings and at 1e5 m: the layout in the turnout frame is bitwise equal, places in the route agree within the allowance of RailwayTrack |
| T-TO-G03 | reverse | through path from a track in both directions; twice reversed 1e-12 m; hand unchanged when the main track is reversed |
| T-TO-G04 | closed formula = general search | the 1000 sets of G01; the generator is written in the test, seed fixed |
| T-TO-G05 | connections | `WhyNotFitting` at all three ports with track on either side; each tolerance once inside and once outside |
| T-TO-C01 | `CutInterval` | every row of [TRACK_INTEGRATION §4.2](TRACK_INTEGRATION.md); track before and behind stays in place; station maps, also for a mark exactly at `S0` and `S1` |
| T-TO-C02 | IDs | unique over tracks and paths; element IDs of cut pieces |
| T-TO-C03 | insert, remove, insert | geometry within the joint tolerance; ID of the track returns |
| T-TO-C04 | every operation of TRACK_INTEGRATION §5.2 beside a turnout | joint kept, or refused with nothing changed |
| T-TO-C07 | move by `+d`, then `−d` (007.9); every row for missing or used up neighbours; station maps of a move | constructions and number of elements as before; IDs and connections as specified |
| T-TO-C05 | failing step | both new arrays restored by `FEdit` |
| T-TO-C06 | ring, turnouts port to port, two assets, 1e5 m from the origin | as specified there |

C04 needs one case for each caller of `ConnectionAt`. The review searches for callers that were left.

## 5. Level 4: saved files (007.3; A08: 007.8; A09: 007.10)

**The files of the old version must be made as the first step of 007.3**, with the unchanged `master` before the first schema change (`1c00531`, Build 006.10). Later they can only be made with an own build of the old commit. Precedent: `Tests/TrackSchema/TrackSchema1.uasset`, saved by 006.8.

| File to make | Content |
|---|---|
| `Tests/TrackSchema/TrackSchema2.uasset` | several tracks, connections, sections, constructions |
| `Tests/TurnoutSchema/TurnoutSchema1.uasset` | one definition with type, length, radius, angle |

| ID | Content | Passed if |
|---|---|---|
| T-TO-A01 | both old track files (schema 1 and 2) in the new SDK | all values equal, no turnouts, file bytes unchanged by opening |
| T-TO-A02 | old turnout definition | migration table of [DATA_DEFINITIONS §2.5](DATA_DEFINITIONS.md); missing values named; nothing guessed |
| T-TO-A03 | save, load, undo, redo, copy of a route with turnouts | bitwise equal numbers |
| T-TO-A04 | file with a higher schema number | shown, not changed, clear message |
| T-TO-A05 | new file in a **real build of 006.10** | tracks visible, change refused, no crash. Once for each schema, by a script like in 006.9 |
| T-TO-A06 | damaged data: every error of DATA_DEFINITIONS §6 | message; no crash; connected track unchanged |
| T-TO-A07 | stored paths against a changed definition | warning with the right distance; nothing moves |
| T-TO-A08 | snapshot of states: normal, moving, unknown turnout, newer version | table of RUNTIME_STATE §6.3 |
| T-TO-A09 | cook and Shipping start of a level with one turnout. The start is a D3D12 program: only through `Scripts/Invoke-GpuTest.ps1` | loads; no editor code; state can be switched |

## 6. Level 5: rendering (rails 007.5, sleepers and beds 007.7, movement 007.8)

Without GPU, NullRHI or standalone: T-TO-R01 to R11 are the eleven checks of [RENDERING §11](RENDERING.md) in that order. Expected widths come from the constants of level 1, not from the builder.

T-TO-R12, **D3D12**: the four pictures named there (whole turnout, blade tip, frog, beds behind the ports), taken in **one** program start; the fourth only from 007.7 on. Passed if they are not empty, the log has no error, and a person has looked at them. No comparison pixel by pixel.

## 7. Level 6: editor and runtime in Unreal (E01–E06, E11: 007.6; E08–E10: 007.8; E07: 007.9)

T-TO-E01 to E07 are the seven tests of [EDITOR_WORKFLOW §12](EDITOR_WORKFLOW.md), NullRHI. In addition:

| ID | Content |
|---|---|
| T-TO-E08 | subsystem: exists in PIE and Game, not in the editor world; register, normal position, command, events once and in order |
| T-TO-E09 | switching with the actor unloaded or absent; the actor that appears shows the actual position |
| T-TO-E10 | test position: nothing saved, no undo step, *Play* starts with the normal position |
| T-TO-E11 | terrain: hashes of Landscape files equal before and after inserting and removing |

**GPU tests: 3 program starts** for the accepted version of 007.10: R12, one run of E01 in a real viewport with mouse events, and the Shipping start of A09. Before that, one start each in 007.5, 007.6 and 007.7. More only after a change of code that concerns them.

## 8. Regression, performance, coverage

**Regression rule (P):** all existing `Railway.*` tests stay unchanged and pass. Known exceptions, each named in the build report:

| Test | Reason |
|---|---|
| `Railway.Definitions.Turnout` | uses the fields of schema 1. The name must stay, because `Test-RailwayCore.ps1` requires it |
| two checks in `RailwayTrackVisualTests.cpp` (old and new track file) | expect `SchemaVersion == 2`; becomes 3 |

No existing test looks for the message "Branches need a turnout…" (text search).

With no turnout in a route, results must be the same as in 006.10: hashes of track meshes before and after.

**Targets, not measured, no limits for acceptance:** layout of one turnout 1 ms; 1000 resting switches: no cost per step; 100 moving switches 0.05 ms per step; one contact query 1 µs; preview and rendering as in [EDITOR_WORKFLOW §11](EDITOR_WORKFLOW.md) and [RENDERING §4](RENDERING.md). Each is measured once with a stated computer, then the target is confirmed or changed.

| Specified in | Tests |
|---|---|
| MATHEMATICS 2, 3 (ports, frog, check rails) | M01, M04, V02 |
| 4 (crossings) | M02, M03, G04 |
| 5 (blades) | M05, M06, M07 |
| 6, 7 (continuity, other forms) | G05; several arcs: SYN-M1 in M02; clothoids: **no test**, not in 007 (VT-O2) |
| 8 (heights) | M08, M09 |
| 9 (validity) | V01, V02 |
| DATA_DEFINITIONS | A01–A07 |
| TRACK_INTEGRATION 2–7 | G03, G05, C01–C07, A03 |
| RENDERING | R01–R12; imported parts: one synthetic part in R11; moving shadows, motion vectors: **manual** |
| EDITOR_WORKFLOW | E01–E07, E10, E11; feeling of the pointer, texts, layout of panels: **manual** |
| RUNTIME_STATE | S01–S08, A08, E08–E10; Blueprint nodes: **manual**, one small level |
| PHYSICS_INTERFACES 1.2, 2, 4 | P01–P05; joints §1.1: C06 |
| PHYSICS_INTERFACES 3 (events) | none in 007, only specified; tests with 011 |
| multiplayer, trailable turnouts, other types | none, not in 007 |

## 9. Acceptance by the owner

The eleven steps of [EDITOR_WORKFLOW §12](EDITOR_WORKFLOW.md) on a **copy** of a route, and four more:

| | Do | Expect |
|---|---|---|
| 12 | open an older route, look, close without saving | everything as before, file unchanged |
| 13 | look at blade tip, frog and check rails from close by, both positions | no flicker, no gaps, blade closed; shadow follows |
| 14 | *Play*, switch during the movement, back again | blades turn round without a jump |
| 15 | look at the beds behind the turnout from above | no flicker |

Only the owner's own report counts as accepted. Automation is never reported as a check by hand.

## 10. Build 007.1

| Check | Result |
|---|---|
| `python -I turnout_reference.py` | exit code 0, "all checks passed", largest difference 7.11e-15 |
| calculation of the arrival step (RUNTIME_STATE §2.1), Python, outside the repository | form from the start: 0 wrong of 70,014; added form: 17,842 wrong of 35,000 |
| stored heights of SYN-T5 in the real `FTrackAlignmentBuilder`, standalone MSVC program with the sources of TrackCore, outside the repository | accepted; N = 5: height error 1.8e-7 m, running surface 3.3e-7 m; curves that touch exactly are refused with `VerticalCurveOverlap` |
| compiling in Unreal, NullRHI, D3D12, editor, cook, Shipping | **NOT RUN**: no code in this build |
| all T-TO tests | **NOT RUN**: they do not exist |
| existing `Railway.*` tests | **NOT RUN**: nothing was changed that they test |
| old files for level 4 | **not made** |
| numbers proposed in §3 for V02 | chosen by the formulas, not run |

## 11. Open

| ID | Question | Options | Recommendation |
|---|---|---|---|
| VT-O1 | when the files of the old version are made | first step of 007.3 / now | first step of 007.3, before any change of the classes; it needs Unreal, which 007.1 does not use |
| VT-O2 | reference values for clothoids in the diverging path | extend the script in 007.2 / later with the types | later; the first implementation refuses clothoids (`ElementNotSupported`) |
| VT-O3 | pictures compared automatically | by a person / with stored pictures | by a person: stored pictures change with driver and engine |
| VT-O4 | test in the real 006.10 | once per schema / never | once, as for 006.9 |
