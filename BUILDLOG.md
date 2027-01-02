# Build log

## Build 001 — RailwayCore validation (2026-12-19)

Branch `feature/build001-railwaycore` from `master` at `4a334d2`. Generated output cleanup in `2ac7f32`, implementation in `632b545`.

- Added the default-enabled RailwaySDK plugin with one runtime module under `Plugins/RailwaySDK`. Its only Unreal dependency is Core. The host, project descriptor and MCP settings are unchanged.
- RailwayUnits uses explicit double quantities. Convert at boundaries and keep SI values inside the simulation. RailwayMath provides stable small-angle sinc and (1−cos x)/x.
- RailwaySimulation returns a step count for the caller to execute. The default is 100 Hz with up to eight steps per call. Excess whole steps are discarded and the fraction survives. Pause ignores incoming time. Reset resumes at zero and keeps settings. Successful reconfiguration resets the timeline.
- Removed 47 previously tracked generated files from the index only and added *.slnx to .gitignore. `git ls-files -ci --exclude-standard` returned no paths.

### Reproduction and evidence

Used an isolated copy of the tracked host with identical plugin sources to keep the existing editor session open. UE 5.9.0 CL 61469031, MSVC 14.44.35230, Windows SDK 10.0.26100.0. Run from the project root in PowerShell with UE executables on PATH.

```powershell
Build.bat RailwaySDKEditor Win64 Development "-Project=$PWD/RailwaySDK.uproject" -WaitMutex -NoHotReloadFromIDE
./Scripts/Test-RailwayCore.ps1
```

- Win64 Development Editor succeeded (32 actions). The initial attempt without -NoHotReloadFromIDE stopped because Live Coding was active. UBT warned about the engine Fab plugin's undeclared ToolsetRegistry dependency.
- Temporary standalone MSVC C++20 smoke test exited 0. For every integer FPS from 13 through 360, advancing by 1/FPS for 60 seconds yielded 6,000 steps. Checked sinc(0) = 1.
- Unreal MCP EditorAppToolset.IsPIERunning returned false in the existing editor. Plugin startup was checked separately in the test editor.
- Plugin mounted and emitted `LogRailwayCore: RailwayCore runtime loaded`. FrameTimes emitted `LogRailwaySimulation: Testing fixed-step simulation`.
- Automation exit 0. Report/index.json recorded 5/5 Success with zero errors and warnings per test (Railway.Core.FrameTimes, InvalidInputs, Lifecycle, Precision, Units). QA's 17 FPS boundary case is covered alongside 30, 60 and 144 FPS.

### Startup investigation and revalidation (2026-12-19, PR #2)

The first run produced 16 generic condition failures before Railway.Core started. A German-language control with `-DisablePlugins=RailwaySDK` reproduced all 16 without loading RailwayCore. A second German run with the plugin enabled and `-LogCmds="LogAutomationTest VeryVerbose"` identified the failing UE Core smoke tests.

| UE 5.9.0 smoke test | German failed checks | English rerun |
|---|---:|---|
| FUnifiedErrorTest_CreateErrorMessage | 7 | Success |
| FUnifiedErrorTest_CreateErrorMessageWithContext | 4 | Success |
| FStructuredLogFormatTest | 5 | Success |

The engine tests compare localized output with English expectations. For example, the log contained "Leerer Fehler" where the test expects "Empty error". See UE source under `Source/Runtime/Core/Tests` in `Experimental/UnifiedError/UnifiedErrorTests.cpp` and `Logging/StructuredLogFormatTest.cpp`. The validation script selects `-culture=en` for the child process and checks all three results. No smoke tests are suppressed. Interactive German starts can still reproduce this upstream issue.

The original editor logged a listener on 127.0.0.1:8000 at 08:46:32 UTC. The second process tried the same endpoint at 08:53:58 UTC. The script asks Windows for a free loopback port, passes it through `-ModelContextProtocolPort`, and verifies listener and server startup. A competing bind during startup fails validation. No project, engine or persistent MCP settings changed.

- Repeated RailwaySDKEditor Win64 Development build succeeded (up to date, zero compile actions). The Fab dependency warning remains.
- Concurrent NullRHI editors started MCP on 8000 and 62286. Both exited 0 with 5/5 Railway.Core tests passing, zero test errors or warnings each. The scripted editor log had no error entries. Each scripted run writes a fresh `Report/RailwayCore-<guid>/` with Editor.log and index.json.
- A further live check on port 8000 returned false from Unreal MCP `EditorToolset.EditorAppToolset.IsPIERunning` before automation exited 0.

Status: implementation validated for Win64 Development Editor, awaiting review. No shipping build, physics or gameplay validation.

## Historical bootstrap snapshot

2026-12-17 — repository bootstrap, architecture V1.6, roadmap and shared instructions for Codex and Claude Code; feature branch feature/build001-foundation.

| Check | Status |
|---|---|
| Repository access / initial bootstrap | Done |
| Documentation and agent definitions | Prepared for review |
| Exact UE install / toolchain verification | NOT RUN |
| Blank RailwaySDK.uproject imported | NOT DONE |
| RailwaySDK plugin and RailwayCore implementation | NOT DONE |
| Native/UE compilation and tests | NOT RUN |
| Codex/Claude agent discovery in installed clients | NOT RUN |

No physics or Unreal functionality is implemented. Next: review foundation PR, import the local blank C++ project without overwriting existing Git history, identify engine/SDK/compiler versions, create a minimal reusable plugin and core tests. Record exact commands and outputs when available.

### Entry template

Date; build ID; branch/commit/PR; scope and changed files; test commands and observed results (or NOT RUN + reason); decisions and data assumptions; blockers; next action; status.

## Build 002 — RailwayDefinitions (verified locally, pending owner review)

2026-12-19 · `feature/build002-definitions` · master at `4a334d2` lacked RailwayCore. The branch includes the Build 001 commits through `402f880` from feature/build001-railwaycore. Review the Build 002 delta against that commit until master catches up.

- Registered RailwayDefinitions in RailwaySDK.uplugin and nine Primary Data Asset types in Config/DefaultGame.ini. Added schema 1, SI fields, soft references, runtime and editor validation, tests and architecture notes. All fixtures are synthetic. No route content, geometry or simulation.
- UE 5.9, MSVC 14.44.35230, Windows SDK 10.0.26100.0. Ran `Build.bat RailwaySDKEditor Win64 Development -Project="<root>/RailwaySDK.uproject" -WaitMutex -NoHotReloadFromIDE`. Succeeded. Engine FabToolset warned about a missing ToolsetRegistry plugin declaration.
- Ran `./Scripts/Test-RailwayCore.ps1 -Editor "<engine>/Binaries/Win64/UnrealEditor-Cmd.exe" -IncludeDefinitions` with English culture and NullRHI. Passed 14/14 including five Core regressions and nine definition cases with valid and invalid inputs, IDs and in-memory serialization. The interactive English editor also passed 14/14 via `Automation RunTests Railway.`.
- Unreal MCP created, saved and opened a synthetic Geo asset. WidgetFinder confirmed visible identity, display name, latitude, longitude, heading and datum fields. Reloading its package preserved RailwayGeoDefinition:Smoke002, Synthetic origin and 12.3456789 degrees latitude. Removed the temporary asset. Individual UI inspections of the other eight types were not run.
- Independent railway-qa review led to editor checks for dangling required references and a regression test. Authors must still ensure unique definition IDs across assets of the same type. Next action is owner review of both branch ancestry and the schema.

## Build 003 — RailwayTrack architecture and mathematics (documentation, pending owner review)

2026-12-19 · `feature/build003-track-architecture` from `master` at `a553861` (Builds 001 and 002 verified as ancestors) · draft PR against master.

- Added `Docs/RailwayTrack/` with ARCHITECTURE, MATHEMATICS, COORDINATE_SYSTEM, API_SPECIFICATION, VALIDATION_AND_TESTS and IMPLEMENTATION_ROADMAP. Short Build 003 notes went into the top-level ARCHITECTURE.md and ROADMAP.md. No production C++, no change to RailwayCore, RailwayDefinitions, project settings or the engine.
- Main decisions (D-01…D-19, all awaiting approval):
  - route-local frame from Build 002;
  - horizontal station as the canonical parameter;
  - straight/arc/clothoid with stored start poses, clothoids evaluated by composite Gauss–Legendre (n = 8, Θ = 1 rad) with a knot cache;
  - PVI profiles with parabolic vertical curves;
  - signed cant with φ = asin(h/e) and a per-alignment pivot;
  - gravity-referenced yaw–pitch–roll frame;
  - immutable alignments;
  - a single RailwayTrack module with an engine-independent `TrackCore/` folder.

  Open questions O-01…O-10 need owner decisions. O-01 (geometry asset container) and the module/.uplugin entry block sub-build 003.1.
- Isolated reference prototype `Docs/RailwayTrack/Reference/track_reference.py` (standard library only; clearly marked not production) ran with `python -I track_reference.py` on CPython 3.11.0, Windows. Results are recorded in MATHEMATICS §4.4–4.6 and §6.3 and in VALIDATION_AND_TESTS §2–3:
  - 50-digit decimal references;
  - the normative knot algorithm reached ≤ 3.7e-12 m (≤ 7.4e-16·L) at end, interior and off-grid stations;
  - a 600-element / 56.25 km chain reached 4.3e-11 m;
  - frame sweep ≤ 2.3e-16;
  - parabola vs circle ≤ 0.32 mm.
- Independent read-only reviews by railway-qa, railway-physics and railway-core. Findings were incorporated:
  - a Track-local strong scalar, because `TQuantity` has no default constructor;
  - a normative class declaration and plain projection-flag bitmask;
  - floating-point mode verification in 003.1;
  - `TrackCore/` naming;
  - frame angular velocity ω = ψ′Z − θ′Rh − φ′T (checked numerically by finite differences, 3e-13);
  - one-sided frame queries;
  - LowRail centre-path slope;
  - corrected V5/P2–P4 test expectations;
  - prototype measurement of the normative knot algorithm;
  - reference digits rounded directly from 50-digit values.
- NOT RUN: any C++ compile, UE build or automation test (none were added). Performance and memory figures are proposed targets, not measurements.

- Review follow-up (PR #4):
  - Corrected the 003.3 small-curvature acceptance test. An arc with κ = 1e-12 m⁻¹ over 100 m deviates laterally by κL²/2 = 5.0e-9 m, so "equals the straight within 1e-12 m" was wrong. New reference H11 and sweep T-H-ARC-SMALL; prototype sinc-chord matches with relative error 0.
  - Rewrote projection (MATHEMATICS §9): the broad phase prunes only by MaxPlanDistance (exact), never by the best candidate so far; joints are handled by a one-sided sign rule with tolerance τ_j, reported once and owned by the right element; arcs give one minimum per revolution; truncation happens only after all candidates are found.
  - New tests P9–P12 (no spurious joint candidates, kinked joint, hairpin without best-candidate pruning, 2.5-revolution helix with reference values from the prototype). P7 clarified.
  - NOT RUN: C++/UE.

Status: documentation complete for review; Build 003 implementation (003.1–003.10) not started. Next action: owner review of decisions and open questions, then Codex implements 003.1.

## Build 003.1 — RailwayTrack foundation (2026-12-19)

Verified locally on `feature/build003-01-track-foundation` from master `e35bd2d` (PR #4 including `36d065f`). Pending owner review. Build 003.2 onward remains open.

- Registered RailwayTrack at runtime. TrackUnreal owns module startup. TrackCore provides strong SI scalars, IDs, vectors, results, frame math, cant conversions, angle wrapping, orientation and GL-6/8 constants. No changes to RailwayCore or RailwayDefinitions.
- Scope clarification. The previous handoff lists O-01 as blocking 003.1, while IMPLEMENTATION_ROADMAP assigns asset integration to 003.9. The owner requested the module and 003.1 only. O-01 remains undecided. No asset or config changes. The projection record exists solely for T-F-STATIC. No projection or alignment algorithms. The arc and projection corrections in 36d065f apply to later builds.
- API §7 lists static helpers without an owning type. Used exported namespace functions per architecture §4. Invalid cant resets output and returns InvalidInput. Non-finite angles wrap to NaN. Invalid basis/frame inputs produce default objects. Normalize returns zero for zero or non-finite vectors. Raw arithmetic follows floating-point semantics.
- Independent RailwayQA review identified uninitialized fields on plain default construction. Added member defaults and regression coverage. Follow-up confirmed the fix and found no blockers.

### Reproduction from project root

1. In x64 VS 2022 Developer PowerShell run `./Scripts/Test-TrackCore.ps1`. MSVC 14.44, `cl.exe /std:c++20 /utf-8 /EHsc /O2 /fp:precise /W4 /WX` on TrackAlignment.cpp, TrackTypes.cpp and TrackCoreMain.cpp with SDK includes only and no API definition. Forbidden symbol scan passed. Output `TrackCore: 0 failures`.
2. Run `Build.bat RailwaySDKEditor Win64 Development "-Project=$PWD/RailwaySDK.uproject" -WaitMutex -NoHotReloadFromIDE` with UE 5.9. Succeeded. Existing FabToolset dependency warning persists. UBT response `Plugins/RailwaySDK/Intermediate/Build/Win64/x64/UnrealEditor/Development/RailwayTrack/RailwayTrack.Shared.rsp` line 31 sets `/fp:precise`, matching standalone. No fast-mode override needed.
3. Run `./Scripts/Test-RailwayCore.ps1 -Editor "<engine>/Binaries/Win64/UnrealEditor-Cmd.exe" -IncludeTrack`. English NullRHI, isolated MCP port 54244, module startup and smoke checks passed. 19/19 succeeded (5 Core, 9 Definitions, 5 Track). Report `Report/RailwayCore-7ce552fa-4fca-4717-9bcc-6312246292af/index.json`. Shared cases cover C1, F1 axes, 1000 seeded synthetic bases, 20 synthetic T-R-1 frames, T-H-GL, wrapping, invalid inputs and compile-time restrictions.

## Build 003.2 — Straight elements (2026-12-19)

Verified locally on `feature/build003-02-straight-elements` based on `f3cfc41` (003.1, PR #5). Stacked against the 003.1 branch while master is at `e35bd2d`. Pending owner review.

- Added straight runtime elements, stored explicit start poses, Neumaier prefix stations, immutable lookup with binary fallback, cursor serial and neighbour checks, side selection and endpoint tolerance. Exact joints use the stored next prefix and return the authored length on the preceding side.
- The private horizontal construction stage accepts straight descriptors only. `EvaluatePlanPosition` returns horizontal XY in metres. The future 3D centre query needs profile and cant. Derived poses, continuity reporting, ID uniqueness and lookup by ID remain in 003.7. No arcs, clothoids, assets or physics.
- Independent RailwayQA reviewed source, tests, runners and editor evidence. No blocking findings. Added a 10,000 × 0.1 m series to exercise compensation in addition to the 100 km lookup case.

### Reproduction from project root

1. x64 VS 2022 Developer PowerShell, `./Scripts/Test-TrackCore.ps1`. MSVC 14.44 C++20 with /O2 /W4 /WX /fp:precise, no UE headers or predefined API macro. Boundary scan passed. Output `TrackCore: 0 failures`.
2. UE 5.9 `Build.bat RailwaySDKEditor Win64 Development "-Project=$PWD/RailwaySDK.uproject" -WaitMutex -NoHotReloadFromIDE` succeeded. RailwayTrack.Shared.rsp line 31 confirms /fp:precise. Existing FabToolset dependency warning persists.
3. `./Scripts/Test-RailwayCore.ps1 -Editor "<engine>/Binaries/Win64/UnrealEditor-Cmd.exe" -IncludeTrack` passed 23/23, zero test warnings, English NullRHI, isolated MCP port 55665. Report `Report/RailwayCore-17df1b25-fd3f-4b73-8454-3d1a83678308/index.json`. All 19 regressions and four Straight cases passed. Coverage includes H1, T-H-STRAIGHT-OFFSET, T-LONG-2 lookup, T-R-3, T-API-6 sequential/random field-wise bit comparisons, non-finite inputs, Reject/Clamp and tolerance boundaries.

## Build 003.3 — Circular track elements (2026-12-19)

Verified locally on `feature/build003-03-circular-arcs` from `dad5026`, identical tree to master after PR #6 (`e270e29`). Draft for master. PR #7 subsequently reverted 003.2 on master. Integration requires 003.2 to be present again. This change only implements 003.3.

- Horizontal station is arc length in metres. Signed constant curvature drives the RailwayCore sinc chord, wrapped heading, unit tangent and curvature. Radius and centre are derived separately. Tangent and curvature assume the current flat profile. Explicit start poses remain required.
- The internal builder reports TypeCurvatureMismatch for zero or unequal arc curvatures and nonzero straight curvature. Non-finite values and |κ| > 1 m⁻¹ are rejected. No clothoids, meshes or vehicle physics.
- Independent read-only RailwayQA review of the diff, tests, tolerances and UE report found no blockers.

### Reproduction from project root

1. x64 VS 2022 Developer PowerShell, `./Scripts/Test-TrackCore.ps1`. MSVC 14.44 C++20 /O2 /W4 /WX /fp:precise, boundary scan passed, `TrackCore: 0 failures`.
2. UE 5.9.0 CL 61469031, `Build.bat RailwaySDKEditor Win64 Development "-Project=$PWD/RailwaySDK.uproject" -WaitMutex -NoHotReloadFromIDE` succeeded. RailwayTrack.Shared.rsp line 31 confirms /fp:precise. Existing FabToolset dependency warning persists.
3. `./Scripts/Test-RailwayCore.ps1 -Editor "<engine>/Binaries/Win64/UnrealEditor-Cmd.exe" -IncludeTrack` passed 26/26, zero test warnings. Report `Report/RailwayCore-7ebb9b77-631f-4787-9cca-ad8d3f6b0286/index.json`. All 23 regressions plus Arc.Reference, Arc.Small and Arc.Integration cover H2/H3 mirror symmetry, H4, H11, T-H-ARC-CENTRE, T-H-ARC-SMALL with 36d065f tolerances, mixed joints and invalid inputs.

## Build 003.4 — Clothoid track elements (2026-12-19)

Implementation `3f3ec78` on `feature/build003-04-clothoids` from master `617907c`. Locally verified. Draft pending mathematical Claude review and owner approval.

- Signed linear curvature and rate, analytic heading and horizontal tangent. Composite GL-8 uses a 1 rad budget and N+1 cached boundaries for N pieces. Each knot stores five doubles including the absolute direction. Queries integrate at most one partial piece. Equal endpoint curvatures remain on the same quadrature path. Both curvatures must satisfy |k| <= 1/m and K times length must be <= 64 rad.
- Explicit start poses and flat track remain in force. No automatic chaining, elevation profiles, vehicle physics or meshes.
- Independent read-only RailwayQA found no blockers after the cache rebuild fix. Final mathematical Claude review NOT RUN here (no Claude session or CLI available). Review MATHEMATICS sections 4.3–4.6 against this branch before merge.

### Reproduction from project root

1. x64 VS 2022 Developer PowerShell, `./Scripts/Test-TrackCore.ps1`. MSVC 14.44 C++20 /O2 /W4 /WX /fp:precise, boundary scan passed, zero failures.
2. UE 5.9.0 CL 61469031, `Build.bat RailwaySDKEditor Win64 Development "-Project=$PWD/RailwaySDK.uproject" -WaitMutex -NoHotReloadFromIDE` succeeded. RailwayTrack.Shared.rsp line 31 confirms /fp:precise. Existing FabToolset dependency warning persists.
3. `./Scripts/Test-RailwayCore.ps1 -Editor "<engine>/Binaries/Win64/UnrealEditor-Cmd.exe" -IncludeTrack` passed 29/29 with zero test warnings. All 26 regressions plus Clothoid.Reference, Continuity and Integration. Report `Report/RailwayCore-358daa84-b7df-40f5-8e68-dfe44a8dc4d6/index.json`.
4. Shared literal tests cover H5, H5m, H5L, H6–H10, T-H-9, T-H-KNOTS, T-H-SUBSTATION for all three types, 5000 m and validation. Separately ran track_reference.py report_knot_algorithm and compared standalone MSVC EvaluatePlanPosition via a temporary driver to d_eval_element for the same nine cases and 41 stations each including off-grid offsets. Maximum Euclidean errors were 3.60e-13 m through 1 km and 9.38e-13 m at 5 km, rounded up. No tolerances changed.

## Build 003.4.1 — Mathematical Review & Hardening (2026-12-19)

Verified on feature/build003-04-review-fixes, master 6f02f44, Claude review e9cdd6f, implementation a37cdb9. Ready for owner review.

- M-1/M-4: all 15 Appendix A samples pass, including the 90 km pose. Added rotated 200 km, mirrored, near-constant and constant cases. Four binary64 spacings at the largest reference component cover global rounding where it exceeds the local budget. No existing tolerance changed.
- M-2: ten one-sided checks pass. No evaluator defect found. M-3 is a mandatory 003.7 gate in IMPLEMENTATION_ROADMAP.md.
- L-1: both outer GL-8 literals now round to the nearest double (one ULP correction). L-2: literal ramp rates and the missing end-dominant nextafter limit case improve detection without changing runtime behaviour. Direct mirror comparison remains optional. L-3 through L-6 and L-8 follow the roadmap. Equal curvature retains spiral semantics, including InvalidInput for GetArcRadius. L-7 knot tolerance and partial-piece roundoff remain under observation. No new profile, builder or physics work.
- Ran ./Scripts/Test-TrackCore.ps1 in VS 2022 x64 Developer PowerShell (MSVC C++20 /O2 /W4 /WX /fp:precise). Boundary scan passed, zero failures.
- Ran Build.bat RailwaySDKEditor Win64 Development "-Project=$PWD/RailwaySDK.uproject" -WaitMutex -NoHotReloadFromIDE with UE 5.9. Succeeded. RailwayTrack.Shared.rsp line 31 confirms /fp:precise. Existing FabToolset / ToolsetRegistry dependency warning remains.
- Ran ./Scripts/Test-RailwayCore.ps1 -Editor "<engine>/Binaries/Win64/UnrealEditor-Cmd.exe" -IncludeTrack with English culture, NullRHI and MCP port 50388. Report/RailwayCore-f788bcce-3890-439e-b233-95fa4a2e06b7/index.json records 32/32 passed (29 existing + 3 review), zero test warnings.
- Independent read-only RailwayQA checked Appendix A literals and the automation report. No blockers or unresolved Critical/High findings. Claude's original review supplied the references. No new Claude run.

## Build 003.5 — Vertical Track Profiles (2026-12-19)

Verified implementation 089d2d2 on feature/build003-05-vertical-profile from master 8df9308 (PR #10 merged). Draft for owner review.

- The internal BuildWithProfile stage expands PVIs independently of plan segmentation. It requires the first station at zero, snaps the final station within the alignment tolerance and rejects incomplete coverage, overlap, invalid lengths, non-finite data and grades of magnitude ≥ 0.5. Grade breaks require explicit permission via MaxGradeBreak. BuildHorizontal retains a level profile at zero elevation.
- FStation measures horizontal arc length. FTrackDistance measures the uncanted reference line. Immutable tables share cursor lookup, boundary ownership and Reject/Clamp rules. EvaluatePitch returns radians. Tangent and curvature include the profile. Full frame and cant integration remain in 003.6, general description validation in 003.7.
- Constant grades use analytic lengths. Parabolas use GL-6, including tiny grade changes. Neumaier prefixes support direct lookup and safeguarded Newton inversion with bisection fallback, step tolerance 1e-12 × max(1, s) and 32 iterations. Only test builds expose a lower cap.

Verification

1. Ran `./Scripts/Test-TrackCore.ps1` in VS 2022 x64 Developer PowerShell, MSVC 14.44 C++20 /O2 /W4 /WX /fp:precise. Engine dependency scan passed and standalone TrackCore reported zero failures without UE headers.
2. UE 5.9 `Build.bat RailwaySDKEditor Win64 Development "-Project=$PWD/RailwaySDK.uproject" -WaitMutex -NoHotReloadFromIDE` succeeded. RailwayTrack.Shared.rsp line 31 confirms /fp:precise. Existing FabToolset / ToolsetRegistry dependency warning remains.
3. Ran `./Scripts/Test-RailwayCore.ps1 -Editor "<engine>/Binaries/Win64/UnrealEditor-Cmd.exe" -IncludeTrack` with English culture, NullRHI and verified MCP port 52027. Report/RailwayCore-ea9065d8-366c-4c39-b313-931628bdab81/index.json records 38 passed, zero warnings, failures or skipped tests. Compared test paths against 003.4.1. All 32 regressions passed plus Profile.Reference, Table, Inverse, Validation, Range and Precision.
4. Shared tests cover V1–V6, all V4 rows and d(800), T-V-KAPPA, 50 T-V-INVERSE stations, monotonicity, exact prefixes, one-sided queries, forced NotConverged, invalid inputs, tiny changes and 10,000 intervals across 200 km at 90 km elevation. Large-coordinate comparisons use the 003.4.1 four-ULP rule. Reference tolerances unchanged.

Independent RailwayQA review found no Critical or High defects in V1–V6. Addressed the iteration hook and mixed-plan coverage findings before the final test run. RailwayQA verified both fixes, the final report and /fp:precise. QA independently obtained V4 d(800) = 800.085325334887237 m. The prescribed single GL-6 panel exceeds the 1e-10 m distance budget for an extreme 1 km parabola from −49% to +49% by producing about +8.247e-7 m error against the analytic integral. The reference cases pass. Review this envelope before relying on such extreme profiles. No quadrature or grade-policy change.

### GL-6 accuracy investigation

For a single 1,000 m vertical parabola with opposite grades of equal magnitude, the absolute quadrature error crosses the 1e-10 m distance budget at **about 445.585 ‰ total grade change** (−222.7924 ‰ to +222.7924 ‰ or the reverse). This is a numerical observation for symmetric curves. Length and mean grade both affect the threshold.

We compared one GL-6 panel with the analytic length `L × (F(g1) − F(g0)) / (g1 − g0)`, where `F(g) = (g × sqrt(1 + g²) + asinh(g)) / 2` and grades are ratios. We used 60-digit decimal arithmetic and bisection. The table isolates quadrature error. A separate binary64 calculation showed that rounding dominates at ordinary grades and can shift the apparent crossing slightly.

| Horizontal curve length (m) | Symmetric total grade change at budget (‰) |
|---:|---:|
| 10 | 661.93 |
| 20 | 623.25 |
| 50 | 575.80 |
| 80 | 552.97 |
| 100 | 542.47 |
| 200 | 511.17 |
| 500 | 472.68 |
| 1,000 | 445.58 |

| Grades over 1,000 m (‰) | Absolute quadrature error (m) |
|---|---:|
| −40 to +40 | 1.26e-19 |
| −70 to +70 | 1.03e-16 |
| −222.5 to +222.5 | 9.85e-11 |
| −223 to +223 | 1.01e-10 |
| −240 to +240 | 2.39e-10 |
| −100 to +380 | 2.98e-12 |
| 0 to +480 | 1.56e-10 |
| −490 to +490 | 8.25e-7 |

The ±40 ‰ and ±70 ‰ examples leave ample margin for conventional and steep adhesion railways. Extreme rack railway profiles warrant individual checks. Even the ±490 ‰ stress case differs by about 0.825 µm. The discrepancy affects 3D distance and its inverse. Elevation, grade, pitch and curvature at a fixed horizontal station are evaluated independently.

Retain single-panel GL-6, existing tolerances and grade validation. The distance budget is not guaranteed across the entire accepted grade range. Build 003.7 will check extreme transitions against the analytic reference.

## Build 003.6 — Cant & 3D Track Frame

Branch `feature/build003-06-cant-track-frame` from master 5e7f0a1 (003.5). Implementation and RailwayQA review complete. Independent Claude mathematical review pending.

### Geometry and architecture
- TrackCore stores validated linear intervals in horizontal station metres. The shared lookup handles one-sided limits, cursor reuse and Reject/Clamp. Interpolation starts at the nearer endpoint. C4 reports an optional sign warning on arc overlaps.
- The frame combines plan and profile with φ = asin(h/e). Centerline retains P. LowRail adds |h| U0 / 2. Running surfaces use e and gauge points use G and measurement depth. EvaluateFrameRates returns station derivatives and ω = ψ′Z − θ′Rh − φ′T. The roll denominator uses a factored square root.
- Explicit plan poses and gauge data remain required for the internal combined builder. Use two zero cant points for uncanted track. Full chaining and validation reports remain in 003.7. The 003.5 GL-6 extreme-grade distance limitation is unchanged.

### Verification
- Ran `./Scripts/Test-TrackCore.ps1` under x64 MSVC C++20 with /fp:precise, /W4 and /WX. Zero failures without Unreal headers.
- Ran `Build.bat RailwaySDKEditor Win64 Development -Project=<project> -WaitMutex -NoHotReloadFromIDE` on UE 5.9. Succeeded. Verified /fp:precise in RailwayTrack.Shared.rsp.
- Ran `./Scripts/Test-RailwayCore.ps1 -Editor <engine>/Binaries/Win64/UnrealEditor-Cmd.exe -IncludeTrack` in English with NullRHI and verified MCP port 65118. All 41 passed, zero test warnings, failures or skips. Local evidence in Report/RailwayCore-9c06ae48-ce37-4ab7-b9e4-3374defb1012/index.json. Includes 38 regressions and CantFrame.Reference, Sweep and Validation.
- C1–C4 and F1 use fixed references. Basis checks at 1,000 seeded stations use 1e-14 tolerance. All 50 finite-difference checks of frame motion and LowRail slope passed at 1e-6. The large-coordinate check uses two ULPs. J1 and C2 tails extend to the V4 endpoint for fixture coverage only.
- RailwayQA found no Critical or High issues. Moved BuildCant to private declarations and added pitched, canted gauge-point checks for both pivots following review. No outstanding QA findings. No automatic merge.

## Build 003.7 — Alignment Builder & Continuity Validation

Branch `feature/build003-07-alignment-builder` from master 75234da (PR #12). Implemented and locally verified for draft review.

- Public Build returns an immutable alignment or a station-ordered diagnostic report on failure. Reuses the existing plan evaluators, PVI expansion, cant intervals, frames and distance integration. Added derived and imported poses, compensated station prefixes, ID lookup, operational rule checks and signed curvature jumps.
- **003.4 M-3 resolved.** Explicit gaps above 1e-6 m and wrapped kinks above 1e-9 rad fail by default. Derived joins use the previous computed end. G2 is optional and warning-only. Tested unit tangents, one-sided curvature, height, grade and cant, including invalid steps and permitted breaks. No new projection or rendering scope.
- Independent RailwayQA review found no Critical or High defects. Verified the correction retaining join diagnostics after duplicate IDs. Added a combined ID/gap/kink regression and direct invalid local-station and missing-knot checks. Documented the D-14 word order without adding persistence.

### Final verification

- x64 MSVC 14.44 C++20 standalone `./Scripts/Test-TrackCore.ps1`, /O2 /fp:precise /W4 /WX, zero failures. TrackCore header dependency scan passed.
- UE 5.9 `Build.bat RailwaySDKEditor Win64 Development -Project=<project> -WaitMutex -NoHotReloadFromIDE` succeeded. Verified /fp:precise in RailwayTrack.Shared.rsp. UBT emitted an unrelated Fab/ToolsetRegistry dependency warning during makefile generation.
- `./Scripts/Test-RailwayCore.ps1 -Editor <engine>/Binaries/Win64/UnrealEditor-Cmd.exe -IncludeTrack` passed twice in English with NullRHI, MCP ports 57725 and 60055. Final 46/46 including 41 regressions and five Builder tests. Local report `Report/RailwayCore-9d549652-71c2-4721-b4eb-e9374effcfce/index.json`.
- Known 003.5 limitation confirmed by independent analytic and decimal GL-6 calculations and a local MSVC measurement harness. Five of seven extreme vertical curves exceed the absolute 1e-10 m distance budget, up to 8.247e-7 m. All monotonicity and inverse tests pass. See [measurements](Docs/RailwayTrack/VALIDATION_AND_TESTS.md#single-panel-gl-6-distance-envelope). Quadrature and tolerances unchanged per roadmap.

## Build 003.8 — Distance Queries & Track Projection

Branch feature/build003-08-track-projection from origin/master 0bc7306. Verified PR #13 merged and the tree matched d81b18e. Locally validated for draft review.

- Reused the existing typed profile integration, inverse, frame and boundary queries. Added batch frames, boundary-aware station sampling and plan projection with reference-line height and 3D ranking. Immutable plan boxes prune only by MaxPlanDistance. A caller-owned heap evaluates the full candidate stream without allocation. Arc-centre representatives follow P4.
- Closed L-6 by retaining existing guards and adding length and knot-spacing checks. Independent RailwayQA static review found no Critical or High defects. Bounded hinted arc turns and preserved aggregate knot field order in response. No UE asset, rendering or network changes.
- x64 VS 2022 developer shell, Scripts/Test-TrackCore.ps1, C++20 /O2 /fp:precise /W4 /WX, header scan passed and zero failures. Three additional timed runs passed.
- UE 5.9 Build.bat RailwaySDKEditor Win64 Development -Project=<project> -WaitMutex -NoHotReloadFromIDE succeeded. Verified /fp:precise in RailwayTrack.Shared.rsp.
- Scripts/Test-RailwayCore.ps1 -Editor <engine>/Binaries/Win64/UnrealEditor-Cmd.exe -IncludeTrack passed 47/47 in English with NullRHI, MCP port 60062. Local report Report/RailwayCore-f2b3ff3c-d029-4582-bace-af817b20a988/index.json.
- See Docs/RailwayTrack/VALIDATION_AND_TESTS.md for P1–P12, long chains, API tests and preliminary timings. No forced NotConverged test. Existing 003.5 single-panel GL-6 extreme-grade limitation remains unchanged. Full performance validation remains in 003.10.

### Build 003.8 review corrections on PR #14

- H1 isolates rising crossings via the derivative of f/cos θ on each sign-stable curvature cell. M1 uses solved stations for boundary snapping and one-sided growth for endpoint and joint classification. M2 uses a fused radial calculation. M3 selects the lowest residual at exhaustion and preserves NotConverged through boundary assignment. No tolerance or iteration-limit relaxation.
- Updated MATHEMATICS §9, API and validation notes. See Docs/RailwayTrack/REVIEWS/BUILD003_08_REVIEW.md for the original counterexamples and independent 60-digit comparisons. All four regressions are inside Railway.Track.Projection.Reference, including the actual 50-step cycle. RailwayQA verified the isolation argument and found no Critical or High defects in the corrective diff. Its interval and boundary status comments were addressed.
- Ran Scripts/Test-TrackCore.ps1 and UE automation three times during correction. Final x64 MSVC 14.44 C++20 standalone /O2 /fp:precise /W4 /WX passed the dependency scan with zero test failures. Three extra full executable runs including startup took 44.58, 36.87 and 37.06 ms. The local review probe linked to the final objects reproduced all corrected results.
- UE 5.9 Build.bat RailwaySDKEditor Win64 Development -Project=<project> -WaitMutex -NoHotReloadFromIDE succeeded. Verified /fp:precise in RailwayTrack.Shared.rsp. An intermediate build emitted the existing Fab/ToolsetRegistry dependency warning.
- Scripts/Test-RailwayCore.ps1 -Editor <engine>/Binaries/Win64/UnrealEditor-Cmd.exe -IncludeTrack passed 47/47 in English with NullRHI, final MCP port 57703. Local report Report/RailwayCore-1f8c655d-6123-4a20-9eca-c5df7823cbbe/index.json.
- Limits remain for ill-conditioned inputs near arc centres and platform-specific rounding of the M3 stress fixture. The pre-existing GL-6 extreme-grade envelope is unchanged. Full performance validation remains in 003.10.

## Build 003.9 — Unreal Integration & Debug Visualization

Branch feature/build003-09-unreal-integration from origin/master aef21b4 (PR #14). Ready for draft review.

- Added schema 1 reflected SI data, indexed field errors, explicit GUID word mapping, checked rigid placement and basis-derived quaternion conversion. The host owns the alignment. No optional world subsystem, geometry asset type or DefaultGame.ini change. O-01 remains open.
- Added the non-Shipping debug drawer with seven independently switchable layers and sampling controls. The J1 test uses a transient preview world. No project level or engine-independent TrackCore sources changed.
- RailwayQA static review found no Critical or High defects. Addressed its precision finding by enforcing the original 1e−12 m test on all 4096 seeded samples and testing a separate 97000.001 m case at one ULP. The measured errors were zero and 1.4551915228366852e−11 m respectively. Arbitrary large doubles cannot guarantee the absolute bound. O-08 verified F1 display roll +2.865983982599°.
- Scripts/Test-TrackCore.ps1 passed under x64 MSVC 14.44 C++20 /O2 /W4 /WX /fp:precise, including the dependency scan and all standalone regressions.
- Build.bat RailwaySDKEditor Win64 Development and Build.bat RailwaySDK Win64 Shipping with -Project=<project> -WaitMutex -NoHotReloadFromIDE succeeded on UE 5.9. Explicit module FPSemantics corrects the initial Shipping /fp:fast default. RailwayTrack.Shared.rsp confirmed /fp:precise for both. DUMPBIN /symbols found DrawTrackDebug in the Editor drawer object and no such symbol in Shipping. No cook or packaged game run. UBT also reported the existing Fab/ToolsetRegistry dependency warning.
- Scripts/Test-RailwayCore.ps1 -Editor <engine>/Binaries/Win64/UnrealEditor-Cmd.exe -IncludeTrack passed 52/52 in English with NullRHI, including all 47 prior tests, T-UE-1…4 and Debug.J1. Final MCP port 60958, local report Report/RailwayCore-d0e3ab6f-7063-456c-9d28-b36112348e5b/index.json.
- Separate UE GPU capture with -RenderOffscreen -RailwayTrackCapture passed on port 58509. Inspected Saved/RailwayTrack-J1.png (3200 × 1100). White running surfaces flank cyan straights, magenta transitions and a yellow arc. RGB triads, boundaries and the projection segment are visible. Reproduction and layer controls are in Docs/RailwayTrack/VALIDATION_AND_TESTS.md and API_SPECIFICATION.md §9. Generated images and logs stay local.

## 003.10 — Final integration, performance and quality assurance

Draft feature/build003-10-final-integration from 3cf9a70, PR #15. No merge or owner acceptance implied.

- Encapsulated four runtime records, audited module dependencies, expanded the boundary scan and added an isolated public contract check. Added a 64-cycle reflected archive regression. The first run failed on a soft pointer. The proxy archive fix passed the full rerun.
- MSVC 14.44 x64 C++20 standalone passed, UE 5.9 Development Editor and Win64 Shipping built with precise floating point, debug symbol absent from Shipping. English automation passed 52/52 on port 54177. J1 GPU capture and host PIE start/stop passed.
- Full standalone medians for 10,000 elements were 533.50/534.75/687.25 ns for straight/arc/clothoid frames, 152.70 ns lookup, 5.565 µs near projection, 148.866 µs global on the first straight and 8.162 ms build with release. Frame, lookup, hinted projection and 40-byte knot size miss targets. See [measurements](Docs/RailwayTrack/BENCHMARKS.md) for additional workloads and limitations.
- RailwayQA confirmed its three findings addressed. See [validation](Docs/RailwayTrack/FINAL_VALIDATION.md) and [register](Docs/RailwayTrack/REVIEW_REGISTER.md) for outstanding numerical limits, independent review and Build 004 dependencies.
- Cook and staging succeeded. After two inconclusive shutdown attempts the windowed Shipping host exited normally on WM_CLOSE after about 87 seconds. No packaged track workload. Mixed global midpoint projection median was 264.335 µs during cooking and 124.645 µs after packaging.

## Build 004.1 — RailwayRendering architecture & technical specification

Draft branch feature/build004-01-rendering-architecture from origin/master 72269fc. That base includes the Build 003.10 merge (e896725, PR #16). Status: specification only, pending owner approval. No merge or owner acceptance implied.

- Added Docs/RailwayRendering/:
  - architecture, normative mathematics, API, data definitions;
  - Unreal backend decision, mesh generation, chunking and streaming;
  - performance strategy, validation and tests, sub-build roadmap 004.2–004.10;
  - decisions RR-D01…D20 and open questions RR-O01…O16, plus the review register REVIEWS/BUILD004_01_REVIEW.md.
  Root ARCHITECTURE.md and ROADMAP.md gained short pointers. No source, project, plugin or config file changed. No new module exists yet.
- Dependency: Build 003.10 is merged into master. Docs/RailwayTrack/FINAL_VALIDATION.md still records owner acceptance as pending (RR-O16). Build 004.2 implementation should start only after that acceptance and owner approval of this specification.
- The reference prototype Docs/RailwayRendering/Reference/rendering_reference.py uses the standard library and synthetic data only, and imports the RailwayTrack reference read-only. `python Docs/RailwayRendering/Reference/rendering_reference.py` with CPython 3.11.0, Windows x64: 35 checks, all PASS, exit 0. Determinism hash 724ec8ed6d6ff2e3 (interpreter-specific).
- Unreal facts UE-F1…F11 were checked by reading the installed UE 5.9.0 engine sources (CL 61469031). Key facts:
  - Runtime fast build is mandatory outside the editor.
  - No runtime Nanite build.
  - Half-float UVs unless full precision is requested.
  - Hard-coded LOD screen sizes and a CPU copy in the fast build.
  - DataValidation and ProceduralMeshComponent are plugins; GeometryFramework is a runtime module.
- Reviews, all read-only: RailwayQA, RailwayTrack, RailwayEditor, RailwayPhysics. 0 Critical, 8 High, 26 Medium, 34 Low findings. All High findings were fixed in the specification. All others were fixed or recorded with an open question or a planned test. No RailwayTrack API change required.
- NOT RUN: any C++ compile, standalone RR-S tests, UE Editor or Shipping build, UE automation, GPU capture, visual checklist and performance benchmarks. The documents list these as planned tests with IDs; all performance targets PT-01…PT-10 are unmeasured proposals.

## Build 004.2 — Rendering Foundation, Sampling & Preview Actor (2026-12-20)

Draft feature/build004-02-rendering-foundation from master 7421900 (PR #18). Owner confirmed Build 003.10 acceptance (RR-O16). RailwayTrack and RailwayDefinitions source unchanged.

- New runtime RailwayRendering, adaptive offset sampling, gauge recovery, single local chunk and synthetic rail boxes. Synchronous transient static mesh preview with presets, inline editing, debug and regeneration.
- PASS MSVC RenderCore 5 groups, boundary scan, TrackCore, independent Python reference, UE 5.9 Win64 Development Editor and Shipping builds, 57/57 NullRHI automation, D3D12 GPU and PIE. Packaged Shipping runtime and manual Details-panel walkthrough NOT RUN.
- [Evidence and limitations](Docs/RailwayRendering/BUILD004_02_VALIDATION.md), [reviews](Docs/RailwayRendering/REVIEWS/BUILD004_02_REVIEW.md), [Quickstart](Docs/RailwayRendering/EDITOR_QUICKSTART.md). GO WITH CONDITIONS for owner preview. Retain the single-chunk and placeholder restrictions until 004.3/004.4. No automatic merge.

## Build 004.3 — Visual Data Definitions & Profile Compiler (2026-12-20)

Branch `feature/build004-03-visual-definitions` from master 87b9bec (merged PR #19, baseline 57/57). GO WITH CONDITIONS for owner review. No automatic merge.

- Owner approved RR-O02, RR-O03, RR-O04 and editor-only DataValidation. RailwayDefinitions adds five visual primary types and optional track link. RailwayRendering compiles the installation and resolves soft references. RailwayRenderingEditor validates assets and imports CSV/JSON. The actor samples the mirrored compiled LOD0 ring alongside the original single-chunk boxes. Build 004.4 can consume the compiled rings, strips and cap indices for actual extrusion.
- PASS in an isolated Win64 host with matching source, scripts and configuration. MSVC C++20 Test-TrackCore.ps1 and Test-RenderCore.ps1 including boundary scan, profile 01–06, LOD-02, import and bed cases. Verified /fp:precise in Unreal response files. Python rendering_reference.py passed. Synthetic area 0.003512 m², origin lateral 0.5246578112796781 m at atan(1/40), ring counts 28/26.
- PASS UE 5.9 Development Editor and Shipping builds using [004.2 commands](Docs/RailwayRendering/BUILD004_02_VALIDATION.md). First incremental editor link required recompiling the mesh builder after the sampling struct rename. Test-RailwayCore.ps1 -IncludeRendering passed 59/59 with -culture=en, including expected negative-case warnings. Test-RenderGPU.ps1 passed GPU capture and PIE (2/2).
- PASS editor automation for transactional import helper, invalid geometry, validation, archive round trips and preview assignment. Additional Unreal Python commandlet smoke in the isolated host created five synthetic assets under /Game/Railway/B43Smoke, populated 16 LOD0 vertices from the CSV using Python, saved, reloaded in a fresh process and verified the four references. GetPrimaryAssetIdList returned the expected synthetic ID for each type. DataValidation commandlet invoked RailwayVisualValidator on all five with zero errors and warnings. No generated assets committed.
- NOT RUN live MCP session, manual Details-panel/file picker walkthrough, screenshots of asset editors or packaged runtime. Verify the [owner walkthrough](Docs/RailwayRendering/EDITOR_QUICKSTART.md) before acceptance. The Content Browser uses a synthetic gauge context. [Import format](Docs/RailwayRendering/PROFILE_IMPORT.md) and [review register](Docs/RailwayRendering/REVIEWS/BUILD004_03_REVIEW.md).

004.3 follow-up. The owner checkout exposed MSVC C2872 in a combined unity translation unit. The original isolated build used adaptive exclusions. Qualified rendering symbols in RailwayVisualCompiler.cpp to prevent namespace leakage into preview code.

## Build 004.4 (architecture extension) — Procedural Rail Profiles & Custom 3D Rail Meshes (2026-12-20)

Draft branch `feature/build004-04-mesh-architecture-extension` from master df7614f (merged PR #20). Status: specification only, pending owner approval. It extends the 004.1 architecture and does not replace it. No source, project, plugin or config file changed. No merge or owner acceptance implied. The production implementation of 004.4 (Codex) follows after approval.

- Owner decision implemented in the specification: rails come from a procedural 2D profile (unchanged) or from an imported, repeatable 3D static mesh segment, in the same infrastructure. Shared with procedural rails:
  - gauge anchoring, frames, chunking, buffers, the fast-build output path and validation.
- New documents:
  - [CUSTOM_RAIL_MESH_DEFORMATION.md](Docs/RailwayRendering/CUSTOM_RAIL_MESH_DEFORMATION.md): normative mathematics. It covers the mapping, Jacobian normals and tangents, mirroring, singularities, adaptive slab subdivision, repetition, seams and budgets.
  - [CUSTOM_RAIL_MESH_AUTHORING.md](Docs/RailwayRendering/CUSTOM_RAIL_MESH_AUTHORING.md): data asset matrix, authoring contract, editor conversion (Variant B), no-code workflow and validation codes.
  - [Reference/custom_mesh_reference.py](Docs/RailwayRendering/Reference/custom_mesh_reference.py) and the review register [REVIEWS/BUILD004_04A_REVIEW.md](Docs/RailwayRendering/REVIEWS/BUILD004_04A_REVIEW.md).
- Updated documents: architecture §3a, API, data definitions, mesh generation, chunking, Unreal backend, performance, validation, roadmap and Reference/README. Decisions RR-D21…D35 and open questions RR-O17…O24 were added. Root ARCHITECTURE.md and ROADMAP.md got pointers.
- Roadmap: 004.4 is now "Production Rail Mesh Generation, Custom Static Mesh Deformation & Shared Chunking". It has internal steps 004.4.1–004.4.5, with stacked PRs recommended. 004.5–004.10 are unchanged apart from interface notes.
- Python evidence: `python Docs/RailwayRendering/Reference/custom_mesh_reference.py` with CPython 3.11.0, Windows x64: 50 checks, all PASS, exit 0. Determinism hash c10e5633e3c73988 (interpreter-specific). Key values:
  - dense error 0.917 mm ≤ 1 mm with the 0.9·ε sampler reserve;
  - seams bit-identical in double and watertight;
  - running surface at `R_rs`/`L_rs` +0.009 mm.
  `rendering_reference.py` reran: 35 checks, all PASS.
- Unreal facts UE-F12…F17 were checked by reading the installed UE 5.9 engine sources:
  - CPU access and cook stripping;
  - Nanite fallback reduction and stripping;
  - mesh description editor-only;
  - default tangent and UV precision;
  - LOD streaming.
  No Unreal build or editor run was involved.
- Reviews, all read-only: RailwayQA, RailwayDefinitions, RailwayEditor, RailwayPhysics. 0 Critical, 10 High, 38 Medium, 36 Low findings. All High findings were fixed. The others were fixed or recorded as owner decisions; see the register. One pre-existing gap was found: the procedural dense check samples no quad diagonals. RR-S-SAMPLE-01 must add them.
- Owner decisions open:
  - RR-O17 (new primary asset type), RR-O18 (visual fields), RR-O19 (public API), RR-O20 (scope/stacked PRs), RR-O21 (test content location), RR-O22 (stretch/feature limitation), RR-O23 (LODs) and RR-O24 (mesh definition contract);
  - RR-O12 is still open and blocks implementation approval;
  - RR-O08 is due before Build 009.
  The untracked `Content/` folder in the owner checkout is not part of this change.
- NOT RUN: any C++ compile, RR-S tests, UHT, UE Editor or Shipping build, UE automation, editor conversion of a real FBX/glTF, cook and packaged Shipping test (RR-UE-CM-COOK-01/SHIP-01), GPU capture and benchmarks. All performance tiers M-LOW…M-STRESS are unmeasured.

## Build 004.4 — production rail meshes (2026-12-20)

Branch `feature/build004-04-production-rail-mesh` from master 4b34efb. One PR in five steps. Owner approved RR-O12 and RR-O17 through O24. No merge.

Shared chunks and procedural extrusion, converted mesh asset, editor conversion, deformation and preview integration implemented. Standalone MSVC, TrackCore, both Python scripts, UE 5.9 Development Editor and Shipping builds, 61 automation cases, synthetic glTF import, GPU, PIE and the packaged cooked two-source smoke test passed. The Python mesh script printed 49 individual PASS records. All 25 network benchmark combinations generated geometry. Performance targets were missed and the acceptance matrix is incomplete. **NO-GO for production release.** See [measurements and remaining checks](Docs/RailwayRendering/BUILD004_04_VALIDATION.md) and [independent review](Docs/RailwayRendering/REVIEWS/BUILD004_04_REVIEW.md).

## Build 004.5 — Sleepers & Fasteners (2026-12-20)

Branch `feature/build004-05-sleepers-fasteners` from master 43bef69 (004.4 merged in #22, production gate still open). RailwayRendering adds signed global grid placement, variant selection, inclined foot seats, batched track frames, chunk-local ISM/HISM and preview controls. Existing authored definitions remain compatible. See [authoring and validation](Docs/RailwayRendering/BUILD004_05_VALIDATION.md). Standalone MSVC rendering and track passed, including 1,000 partition trials. Independent static review found no Critical or High defects. UE 5.9 Development Editor and Shipping builds, 62 automation tests, synthetic glTF import, GPU and PIE passed. PT-02 passed on the comparison route. PT-03 missed 4 ms. Shipping runtime NOT RUN. GO WITH CONDITIONS for feature review in draft PR #23.

004.5 detail revision — Paired spring fastening with guide plates, bent rods and hex heads replaces the block in the optional synthetic fixture. Editor rebuild, glTF import, GPU captures and PIE passed. One paired assembly per rail gives 322 instances for the 100 m fixture. Earlier performance numbers apply to the block geometry only.
Spring toe fit correction — Closed a measured 0.61–0.79 mm gap on SYNTH_RailA with zero inclination and no pad. All four toes have contact faces. UE import, GPU and PIE passed. No runtime or seat offset changes.

### Build 004.5 follow-up — profile-dependent cant reference width

Branch fix/build004-05-profile-cant-width from master 27c83b6 after merged PR #23. GaugeVariants and manual override now resolve the installed rail centres before building the preview alignment. Explicit inline widths and all existing tolerances remain unchanged. UE 5.9 Editor and Shipping builds, MSVC RenderCore, 62 automation tests, 16 GPU fixture combinations and PIE passed. Shipping runtime NOT RUN. See [measurements](Docs/RailwayRendering/BUILD004_05_VALIDATION.md).

### Build 004.6 — Trackbed generation

Branch feature/build004-06-trackbed from d52f056 including merged PR #24. Ready for owner review. Existing open profiles now generate alongside either rail source with shared stations, mixed anchors, region materials, sleeper clearance diagnostics and independent preview visibility. Five synthetic configurations are available through the fixture generator. MSVC standalone and both Python references passed. UE 5.9 Editor and Shipping compiled, 63 automation tests, import, GPU and PIE passed after a full rendering rebuild. Packaged runtime not run. Performance debt from 004.4 and 004.5 remains. See [validation and GPU evidence inventory](Docs/RailwayRendering/BUILD004_06_VALIDATION.md).

#### Build 004.6 – Ready-to-use plugin examples

Follow-up to merged PR #25 on feature/build004-06-trackbed. Six saved visuals share synthetic parts under /RailwaySDK/Examples/Track. Plugin content enabled. UE 5.9 Editor rebuilt, fresh-process DataValidation passed for 23 assets including 12 SDK definitions, RR-GPU-01 checked all six alignments and instance positions, and RR-UE-PIE-01 passed. Packaged examples not tested. See the [owner guide and six GPU captures](Docs/RailwayRendering/TRACK_EXAMPLES.md).

### Build 004.7 — partial material and UV integration

Branch feature/build004-07-materials-uv-lod from c5babb6. NO-GO. Named fastener overrides, imported rail null fallback and procedural rail tile lengths. See [example usage](Docs/RailwayRendering/TRACK_EXAMPLES.md). MSVC Test-TrackCore.ps1 and Test-RenderCore.ps1 passed including RR-S-LOD-02. Static review found a potential batch increase for repeated overrides. No new content or LOD chains yet. RR-S-MESH-04, RR-VIS-04/05, Shipping, packaged content, PIE, GPU captures and performance comparisons NOT RUN. Existing screenshots and performance data do not validate this branch.

Validation of 861d26c. The first NullRHI run crashed during map creation following an incremental build that rebuilt only RailwayDefinitions. After recompiling all SDK translation units for UE 5.9 Development Editor, Automation RunTests Railway.Rendering completed with 7 successes, 3 successes with warnings and 0 failures. This includes RR-UE-DEF-01 and RR-UE-ISM-01. The cause of the earlier crash is unconfirmed. Draft PR #27 remains NO-GO.

### Build 004.7 — Materials, UVs and LOD

Branch feature/build004-07-materials-uv-lod, draft PR #27 against master. GO-WITH-CONDITIONS for owner review. Five material masters, two debug graphs, eight instances, eight original textures, eight saved visuals and three generated LODs. Full-precision UVs, per-level sampling, internal seam rings, supplied import LOD conversion and named overrides. Standalone suites, Python references, Editor and Shipping builds, 65/65 automation including GPU and PIE, DataValidation and explicit example packaging passed. Verified 50 staged packages. The extra 1 km bed experiment exceeded a 10 µm vector threshold at 600 m while meeting the existing 15 µm coordinate bound. Packaged NullRHI exit inconclusive. Continuous visual switch inspection and packaged GPU runtime NOT RUN. See [measurements, QA limits and GPU evidence](Docs/RailwayRendering/BUILD004_07_VALIDATION.md) and [editor instructions](Docs/RailwayRendering/TRACK_EXAMPLES.md).

### Build 004.8 — Streaming, async generation and partial updates

Branch feature/build004-08-streaming-async from 3ba4543, draft PR #28. NO-GO. Opt-in UE tasks, distance streaming, invalidation, preview windows, primitive highlight data and stats. Standalone and Python checks, Editor/Shipping, 68 automation cases including GPU/PIE, DataValidation and explicit example packaging passed. PT-06 passed. PT-07 exceeded 2 ms per actor tick. Shipping exit inconclusive. Highlight shader and soak tests outstanding. [Results, captures and limitations](Docs/RailwayRendering/BUILD004_08_VALIDATION.md).

### Build 004.8 — follow-up on draft PR #28

Branch feature/build004-08-streaming-async. GO-WITH-CONDITIONS for owner review. Worker-owned MeshDescriptions, staged game-thread LODs, distance-correct highlight overlay and per-instance data. PT-06 passed in 1133.956 ms with 60 Hz pacing. PT-07 passed with a 1.342 ms peak actor tick, 1.178 ms PIE pump and 70.297 ms to on-screen observation. Standalone suites, 25 network runs, both references, Editor/Shipping builds, 70 automation tests, DataValidation and bounded D3D12/NullRHI Shipping probes passed. No change to precision thresholds. See [measurements, review limits and reproduction](Docs/RailwayRendering/BUILD004_08_VALIDATION.md).

## Build 005.1 — RailwayGeo architecture & specification (2026-12-20)

Branch `feature/build005-01-geo-architecture` from origin/master 1fb7e67 (includes the Build 004.8 merge, PR #28), draft PR pending. Status: **GO-WITH-CONDITIONS** for owner architecture review. Specification only, pending owner approval; blocked on owner decisions GEO-O01 (GeoDefinition schema 2 and migration), GEO-O02 (new asset types) and GEO-O17 (route placement contract with route anchor). Nothing implemented in C++. No library installed or integrated. No geodata downloaded.

- Added Docs/RailwayGeo/ (19 documents plus Reference/ and REVIEWS/):
  - module split: RailwayGeo runtime (engine-free GeoCore + GeoUnreal), RailwayGeoImport UncookedOnly, RailwayGeoEditor, optional separate RailwayGeoCesium plugin;
  - route frame from geography as a local TM at the origin rotated by the heading, Z = H − H0 in an explicit vertical CRS (GEO-D01), with a stored, locked scale factor (GEO-D02);
  - vertical datums, importers, terrain tiles (1020 m × 4^L), Landscape strategy, streaming, editor workflows, data definitions (schema 2, two new definitions, one cooked data container);
  - decisions GEO-D01…D24 and open questions GEO-O01…O17; Selketalbahn/Gernrode test-area proposal with official sources and unconfirmed licences.
- Changed outside RailwayGeo (doc-only): root ARCHITECTURE.md (RailwayGeo pointer), ROADMAP.md (005 Geo, 006 Map, renumbered entries pending GEO-O14), Docs/RailwayTrack/COORDINATE_SYSTEM.md §1/§2/§9.4 and Docs/RailwayTrack/ARCHITECTURE.md build numbers. No RailwayTrack or RailwayRendering code or mathematics changed.
- Added Scripts/GeoProjProbe.cpp and Scripts/Test-GeoReference.ps1. They validate against PROJ only and are not SDK code.
- Evidence:
  - `python -I -B Docs/RailwayGeo/Reference/geo_reference.py`, CPython 3.11.0 (MSC v.1933, AMD64), Windows x64: **47 checks, 47 PASS**, exit 0. 40 own checks plus 7 against the archived PROJ table. By evidence class: 34 independent, 9 self-consistency, 4 contract illustration. Determinism hash 96e38600557e9866 (interpreter-specific).
  - Live PROJ oracle: `Scripts/Test-GeoReference.ps1 -WorkDir <build workspace task folder> -EngineDir <UE 5.9>/Engine` from an MSVC 19.44.35230 x64 environment. It links UE 5.9.0 (CL 61469031) GeoReferencing PROJ 9.1.1 (proj.db EPSG v10.076, PROJ_DATA 1.12). Result 47/47. The regenerated table was byte-identical to `Docs/RailwayGeo/Reference/proj_oracle.txt`. Maximum differences: ECEF 1.0e-9 m, UTM 2.2e-9 m, route TM 2.5e-9 m, ENU 1.1e-9 m, EPSG registry path 10/10 at 2.3e-9 m.
  - Unreal facts UE-G01…G12 were checked by reading the installed UE 5.9.0 engine sources only.
- Reviews, all read-only: RailwayCore, RailwayGeo, RailwayTrack, RailwayDefinitions, RailwayRendering, RailwayEditor, RailwayDocs, RailwayQA. Findings: 1 Critical, 26 High, 70 Medium, 63 Low (160 total). 153 fixed in the specification, 7 accepted, deferred or partly fixed. No Critical or High finding is open in the documents. The contracts behind them await GEO-O01/O02/O17. Register: [Docs/RailwayGeo/REVIEWS/BUILD005_01_REVIEW.md](Docs/RailwayGeo/REVIEWS/BUILD005_01_REVIEW.md).
- NOT RUN:
  - C++ GeoCore and the standalone GEO-S tests;
  - any UE build, editor run, automation, cook or Shipping run;
  - real DGM/LAS data, GCG2016 and Landscape generation;
  - a second compiler or platform;
  - all GEO-PB benchmarks;
  - Cesium (no UE 5.9 support found).
  Engine behaviour for unknown custom versions is specified, not verified (GEO-T-DEF-05, 005.2).
- Follow-ups:
  - Stale "Build 005/006/008" references in Docs/RailwayRendering (ARCHITECTURE, API_SPECIFICATION, DECISIONS RR-D02/RR-O07, CHUNKING_AND_STREAMING 4.3, UNREAL_RENDERING_BACKEND, CUSTOM_RAIL_MESH_AUTHORING §5.3). Owner: RailwayDocs. Trigger: GEO-O14 confirmation.
  - Order of Network vs Turnouts (GEO-O14).
  - Root ARCHITECTURE "nine types" sentence (005.2).
  - Cross-reference anchors (005.2).
  - IOGP revision and ETRS89 drift citation (005.3).
- The untracked root `Content/` folder (test map, external actors) and Python `__pycache__` are not part of this build and are not committed.

## Build 005.2 — RailwayGeo foundation (2026-12-21)

Branch `feature/build005-02-geo-foundation` from `23ae880` (PR #29). Draft for review. Owner approvals GEO-O01/O02/O17 recorded. Runtime GeoCore and GeoUnreal, import/editor boundaries, schema-2 migration, origin protection, terrain/source assets, route anchors, world registry and synthetic tests. Track and rendering hosts unchanged.

UE 5.9 Development Editor and Win64 Shipping linked. 70/70 Railway automation tests passed with World Partition reload and PIE. Standalone GeoCore, TrackCore, RenderCore and Python regressions passed. DataValidation clean on valid assets, expected rejection on unresolved legacy inputs. Shipping link inspection only, no packaged run. See [validation and remaining coverage](Docs/RailwayGeo/BUILD005_02_VALIDATION.md), [reviews](Docs/RailwayGeo/REVIEWS/BUILD005_02_REVIEW.md) and [quickstart](Docs/RailwayGeo/EDITOR_QUICKSTART.md). GEO-O03 remains open.

### Build 005.2 follow-up — 2026-12-21

[Draft PR #30](https://github.com/Nexuxscraft-Studio/RailwaySDK/pull/30), branch `feature/build005-02-geo-foundation`, following `67d7470`. The updated [validation report](Docs/RailwayGeo/BUILD005_02_VALIDATION.md) supersedes the earlier coverage limits.

- 71/71 Railway tests passed. Real World Partition cell load, eviction and reload preserved the original anchor and registration. The editor tests exercised selected-host comparison and locked CRS undo/redo.
- Publication failures at files two and three exposed stale package names. Failed packages now release names before GC. Retries passed and the test obstruction survived.
- Win64 Shipping cook, Pak, IoStore, archive and NullRHI startup passed. A separate probe verified cooked route registration and metre-to-centimetre conversion. DataValidation reported zero errors and warnings on valid content. GeoCore passed MSVC x64/x86 and clang-cl x64 comparisons.
- Build 005.1 skips unknown custom versions in the Asset Registry yet permits direct load. The explicit schema marker now makes its direct validation reject new assets. **Do not resave migrated route content using 005.1 or earlier.** The 005.2 migration and resave were rerun with two real schema-1 packages.

## Build 005.3 — Coordinate systems and georeferencing (2026-12-21)

Draft on feature/build005-03-georeferencing from aa05584. PR #30 verified in
master. GeoCore a392428, uncooked PROJ and notices 97264c0, live anchor queries,
editor probe, grid converter and tests 0a07cef. MSVC 19.44.35230 x64 on Ryzen
7 5700X measured 0.392598 s per million route round trips. Independent QA max
route XY error 6.287e-9 m. Python 47/47, UE 72/72, standalone regressions,
Development Editor, Shipping and targeted packaging passed. Packaged process
required manual stop. Real grid accuracy and redistribution remain open.
See [validation](Docs/RailwayGeo/BUILD005_03_VALIDATION.md) and
[review](Docs/RailwayGeo/REVIEWS/BUILD005_03_REVIEW.md).

### Build 005.3 follow-up for draft PR #31

UE 5.9 Development Editor rebuilt. All 72 Railway automation tests passed with
the optional BKG controls enabled. GCG2016/2023 bilinear versus official gintbs
at 5,904 positions gave 3.505 mm maximum and 0.3945 mm RMS. Two stock Shipping
runs exited normally via WM_CLOSE. The original automated commands are disabled
in stock Shipping. Independent review led to projected CRS validation and
horizontal-only handling of 3D geographic sources in the probe. No runtime
changes. [Reproduction and limitations](Docs/RailwayGeo/BUILD005_03_VALIDATION.md).

## Build 005.4 — Vector data import (2026-12-21)

Draft on feature/build005-04-vector-import from f2df087 (005.3 merged, PR #31).
KML, KMZ, GeoJSON, GPX and CSV readers in an engine-free ImportCore produce one
format-independent model, transformed only through the 005.3 `ICrsTransformer`
into the route frame and stored on `URailwayGeoSourceDefinition::VectorData`
(editor-only). The editor workflow covers a window, console commands, atomic import and save,
reimport, drawing on all matching anchors and corridor regions. No tracks are created
(GEO-D11) and there is no new Blueprint interface. Results: Python fixtures byte-identical,
standalone ImportCore 9614 checks with zlib (max 6.3e-10 m vs Python), GeoReference
47/47, GeoCore, TrackCore and RenderCore passed, Development Editor and Win64 Shipping
linked, UE automation 78/78. Practical GUI import of all formats on two anchors,
with screenshots. DataValidation 0 errors. Shipping packaging exit 0, no importer, editor or
PROJ content. Independent QA found no critical issues; 7 of 11 findings were fixed.
Packaging ran before the final QA fixes and was not repeated. Real data, EGM96
and bounded-memory streaming are open. See [validation](Docs/RailwayGeo/BUILD005_04_VALIDATION.md),
[review](Docs/RailwayGeo/REVIEWS/BUILD005_04_REVIEW.md) and
[quickstart](Docs/RailwayGeo/VECTOR_IMPORT_QUICKSTART.md).


## Build 005.5 — RailwayGeo raster import (review pending)

2026-12-22, feature/build005-05-raster-import, implementation ae21892 on 04c6e12.
ASC, XYZ and GeoTIFF, route mosaic resampling, corridor masks, L0 terrain
manifest, native height snapshots and editor workflow. Development Editor
and Win64 Shipping built. Automation 83/83 including Gernrode DGM1, Python
47/47, DataValidation and targeted NewMap package passed. Review overlap
semantics, trusted TIFF limitation and editor redistribution before sign-off.
See [validation and gaps](Docs/RailwayGeo/BUILD005_05_VALIDATION.md)
and [editor instructions](Docs/RailwayGeo/RASTER_IMPORT.md).

### Build 005.5 follow-up — PR #33

2026-12-22, feature/build005-05-raster-import, implementation 7aad631.
Owner decision applied across code, tests and specifications. First valid
file wins. Aligned differences strictly above 1 cm warn with both paths
and maximum deviation. TIFF directory budgets run before LibTiff. Verified
the Slate Probe action, real BKG grid, two-file reimport, disk terrain
round trip, eight-worker benchmark and packaged Shipping height query.
83/83 automation passed, DataValidation clean. [Evidence](Docs/RailwayGeo/BUILD005_05_VALIDATION.md).
GEO-O11 editor binary redistribution remains subject to owner approval.

## Build 005.7 — RailwayGeo Landscape generation (provisional GO WITH CONDITIONS)

2026-12-22, feature/build005-07-landscape-generation on f120836.
Native Unreal Landscapes from the 005.5 height field: engine-free block
plan on a route-origin lattice, NoData policies, seam-group Z, edit layers
RailwayGenerated/RailwayConformance/Artist, in-place and layout-change
regeneration with rollback, World Partition proxies, editor window.
Development Editor and Win64 Shipping built. Automation 87/87 NullRHI;
Plan, Generate, Gernrode DGM1 and BlockPerformance passed on D3D12; GeoCore
PASS. Gernrode control point 210.25005 m NHN (expected 210.25). GEO-PB-07:
4081² block in 23–28 s, about 310 B peak editor memory per vertex.
Independent QA findings 1–7, 9–11 and 14 fixed; 8, 12, 13 open (8 fixed later, see below). 005.6 deferred.
See [validation](Docs/RailwayGeo/BUILD005_07_VALIDATION.md),
[review](Docs/RailwayGeo/REVIEWS/BUILD005_07_REVIEW.md) and
[quickstart](Docs/RailwayGeo/LANDSCAPE_QUICKSTART.md).

### Build 005.7 owner decisions — GO WITH CONDITIONS

2026-12-22, same branch. Owner decided O-507-1…6: route-origin block
lattice permanent (GEO-D25, GEO-D22 harmonized); footprint exporter later in
RailwayTrack/RailwayRendering; block border transitions and cook/package of
a generated WP map in 005.8; neighbouring official tiles in 005.10; HLOD and
Nanite deferred. Implemented the data-edge clip (`ClipToValidData`) with
preview and warning; visibility holes and component trimming documented as
technical limitations. Final code: Development Editor and Win64
Shipping built, automation 87/87 NullRHI, Plan/Generate/Gernrode passed on
D3D12, GeoCore PASS, GUI clip preview and generation with new screenshots.
Evidence in the [validation record](Docs/RailwayGeo/BUILD005_07_VALIDATION.md).

## Build 005.8 — RailwayGeo terrain tiling and World Partition (awaiting owner review)

2026-12-23, feature/build005-08-terrain-streaming on 45c2113.
KML-based corridor planning (3000 m on each side by default), automatic DGM
assignment by georeferencing, coverage manifest, batched Landscape generation
with cancel, resume and extension, native World Partition streaming, shared LOD
group for block borders, editor window. Development Editor and Win64 Shipping
built. Automation 92/92 NullRHI, 005.7 Landscape tests 4/4 and the five corridor
tests passed with their switches, engine-free tests PASS. Gernrode DGM1: 0 of 952
shared border normals differ on the GPU (861 without the engine's patching).
A generated map with 59 tiles was cooked, packaged and run in Shipping: no missing terrain, frame time p99 5.5 ms.
Generation 1.25 s per tile; editor memory grows by about 60 MiB per tile (open).
Independent QA: 4 High, 4 Medium and 4 Low findings, all fixed. NOT RUN: real
multi-tile corridor, 50/100 km with track, larger generated corridors.
See [validation](Docs/RailwayGeo/BUILD005_08_VALIDATION.md),
[review](Docs/RailwayGeo/REVIEWS/BUILD005_08_REVIEW.md) and
[quickstart](Docs/RailwayGeo/TERRAIN_STREAMING_QUICKSTART.md).

## Build 005.10 — RailwayGeo real route validation (GO WITH CONDITIONS proposed, awaiting merge)

2026-12-23, feature/build005-10-real-route-validation on add59bb.
Four complete official DGM1 tiles (approved by the owner, 37.2 MB archive) imported;
one 1020 m data tile around their common corner generated: 1,042,441 heights equal
to the source, no gap at the tile borders, collision within 2.7 mm after reload.
Before that, real DGM1 heights of four WCS extracts that meet at a corner of the official 2 km
tile grid near Gernrode, present locally: 256 x 256 m, 12 Landscape blocks,
48 proxies. Heights after reload within 1.64 mm of the source, no gap or changed
height at the tile borders, repeatable. A 150 m metre-gauge test track shares the
route frame; native streaming in `-game` without missing terrain.
Fixed: partly loaded blocks counted as complete (`IsFullyLoaded`), with a
regression test that fails without the fix. Development Editor and Win64 Shipping
built, automation 93/93 NullRHI, D3D12 Landscape 4/4 and Corridor 6/6, plus the new
RealRoute test. PENDING: manual editor check by the owner. POSTPONED by the owner:
real route KML. NOT RUN: real overlaps and NoData.
The official-tile map was packaged as Win64 Shipping and run: no missing terrain,
heights unchanged after a full unload and reload, track unchanged. OPEN: periodic
50 to 170 ms hitches in the package near the open terrain edge, cause unknown.
See [validation](Docs/RailwayGeo/BUILD005_10_VALIDATION.md),
[review](Docs/RailwayGeo/REVIEWS/BUILD005_10_REVIEW.md),
[quickstart](Docs/RailwayGeo/REAL_ROUTE_QUICKSTART.md) and
[data requirements](Docs/RailwayGeo/SELKETALBAHN_DATA_REQUIREMENTS.md).

Follow-up 2026-12-24, fix/geo-import-paths (owner decision ED-O16 of Build 006.1): file entries of the raster and vector
import are read as the user means them (quotation marks, outer spaces, names relative to the
data root), every refusal names its cause, and the checked path is the path that is read. The
rule that a file must be inside the data root is unchanged. New test
`Railway.Geo.Import.InputFile`. Development Editor built, `Railway.Geo` 26/26 NullRHI and
`Railway.Geo.Raster.Persistence` with the real window (D3D12). The owner's manual import test is **still open**.

Follow-up 2026-12-23, fix/geo-settings-path: the data root setting is under Editor
Preferences > Plugins > Railway Geo Data, not Project Settings. Three guides, two
error messages and two comments corrected. Development Editor built, `Railway.Geo`
25/25 NullRHI. Found by the owner in the manual editor check, which is still pending.

## Build 006.1 — RailwayEditor architecture (specification, approved in principle, merged)

2026-12-24, feature/build006-01-editor-architecture on c623604. Documentation and
throwaway probes only; no SDK code, asset or project setting changed.
Specification in [Docs/RailwayEditor](Docs/RailwayEditor/ARCHITECTURE.md): 25 documents,
reference material and review record. New binding build order in ROADMAP (006
RailwayEditor, 007 RailwayMap, 008 Network), references in ARCHITECTURE, README and the
module documents updated.
Checks that ran: two Python references (23 checks PASS); a probe module on UE 5.9.0
(outside the repository) for the imagery overlay and the path check. The overlay works on
a native Landscape independent of its material; switched off, the image is identical.
Decals do not meet the requirement. The 005.10 import messages are explained: an empty
data root, and relative or empty file entries that are resolved against the engine folder.
NOT RUN: SDK build and automation (no code changed), anything with Cesium (no release for
UE 5.9; compile test is the first step of 006.6), overlay in the real editor viewport,
with streaming proxies and Nanite. The owner's manual import of 005.10 is **not passed**
and stays open. Proposed: GO WITH CONDITIONS for 006.2.

Owner decisions 2026-12-24: layout, module split, order, geometry asset, track actor, DOP20
through Cesium ion (subject to the licence check), cesium-native test after 006.2 and a
separate import fix are approved in principle. New binding decisions on no-code routes and
PhysikGraph (Build 011/012) are documented in ARCHITECTURE, not implemented.

## Build 006.2 — RailwayEditor workspace (implemented, merged)

2026-12-24, feature/build006-02-editor-workspace on d43a34b. New editor module `RailwayEditor`:
Railway Mode with toolbar, Route Outliner, Route Properties, Height Profile (still empty),
Route Validation, route context, extension points for areas, tools and validators, user settings.
Not included: wizard, track tools, imagery, task queue.
Checks that ran: Development Editor and Win64 Shipping built (the module is not part of the game
target), automation 100/100 NullRHI (Editor 6, Geo 26, Track 38, Rendering 14, Definitions 11,
Core 5), `Railway.Editor.Workspace` also with D3D12 and a picture of the real editor window.
Railway Mode and Landscape Mode replace each other without conflict; key conflicts for the later
track tools are listed. Independent QA review, all findings fixed.
NOT RUN: work by hand in the editor, several viewports, sublevels with the anchor, packaged run.
Known: tests that write assets can fail when several editors use the same project folder.
See [quickstart](Docs/RailwayEditor/WORKSPACE_QUICKSTART.md),
[tests](Docs/RailwayEditor/VALIDATION_AND_TESTS.md) and
[review](Docs/RailwayEditor/REVIEWS/BUILD006_02_REVIEW.md).

Follow-up 2026-12-24, fix/editor-unity-build: 006.2 did not compile in a clean checkout (C4459 in
`RailwayPanels.cpp`: a constant in `RailwayEditorModule.cpp` had the same name as a parameter).
The build evidence above missed it, because Unreal compiles files with uncommitted changes
one by one. Reproduced with `-DisableAdaptiveUnity`, constant renamed, Development Editor built
with that option, `Railway.Editor` 6/6 NullRHI and the workspace test with D3D12.

## Build 005.10 — manual import check by the owner (passed)

2026-12-24, on f2c3e50. The owner imported a synthetic KML line and the four official DGM1 tiles in
the editor UI and generated terrain near Gernrode. Evidence: screenshot sent by the owner and the
vector import in the editor log. Not covered: reopening the level, test track, a real route KML.
Usability findings for 006.3 and 006.4 are in [GEODATA_WORKFLOW](Docs/RailwayEditor/GEODATA_WORKFLOW.md).
Earlier entries that call this check open describe the state at their time.

Follow-up 2026-12-24, fix/editor-terrain-status: the workspace of 006.2 showed "no terrain data yet"
although the corridor service had generated Landscapes (found by the owner). It only read the
terrain data asset. It now also counts the Landscapes that carry the ID of the open route, and
notices new and deleted ones. Development Editor built with `-DisableAdaptiveUnity`,
`Railway.Editor` 6/6 NullRHI (test extended). A copy of the owner's level shows 4 landscape blocks
and no issue. NOT RUN: Win64 Shipping (editor module only).

## Build 006.3 — RailwayEditor route creation wizard (implemented, merged)

2026-12-25, feature/build006-03-route-creation-wizard on f098e07. Merged on 2026-12-25 in PR 44 (`f4a1ffe`). **New Route** creates route, geo and
terrain definition, a World Partition level (or uses an existing one) and the route anchor, then opens the
route in the workspace. Drafts, a journal with continue, undo and keep, CRS search and German presets.
It uses `IGeoAssetWriter`, `URailwayGeoSubsystem`, the PROJ registry of RailwayGeoImport and the workspace of
006.2.
Owner decisions of 2026-12-25, added afterwards: the wizard and the route asset have place/region, author and a
default gauge (750, 900, 1000, 1435 mm or an own value). The gauge is a preset for new tracks, not a limit; no tool
reads it yet. `URailwayRouteDefinition` is now schema 2. Old route assets load unchanged with "not set"; the test
uses an asset saved by the SDK before the change. Runtime module changed: RailwayDefinitions.
The SDK is licensed under MIT (LICENSE, also in the plugin folder), third-party notices are listed in
THIRD_PARTY_NOTICES.md. The Cesium compile test is postponed by the owner; nothing was downloaded.
Not included: import of reference and elevation data (006.4), terrain generation (006.5), imagery (006.6).
Checks that ran: Development Editor and Win64 Shipping built with `-DisableAdaptiveUnity`; automation
110/110 NullRHI (9 new `Railway.Editor.Wizard.*`, 1 `Railway.Editor.RouteSchemaMigration`); all wizard tests and the
migration test also with D3D12 (the workspace test there only before the new fields) on
an AMD RX 9070 XT, with key and mouse events and pictures of all pages for a route near Gernrode
(provisional test data) and a synthetic route. The terrain status fix (PR 43) and its test are in master.
Independent QA review: three ways to lose user data after an interrupted creation and further findings; fixed
and tested, see [review](Docs/RailwayEditor/REVIEWS/BUILD006_03_REVIEW.md).
NOT RUN: file and level dialogs, closing the editor during a creation, read-only and
source-controlled files, packaged run, a schema 2 route in an older SDK, anything with Cesium (postponed).
Manual checks by the owner so far: on 2026-12-25 a route (SelkeTest, 1000 mm, new level) was created with the wizard in the
owner's editor and opened in the workspace with its assets, level and anchor; terrain generation confirmed; the workspace was opened by hand with the
generated terrain. The absolute geographic accuracy was **not** checked independently.
See [quickstart](Docs/RailwayEditor/WIZARD_QUICKSTART.md), [tests](Docs/RailwayEditor/VALIDATION_AND_TESTS.md).

Addition of 2026-12-26 to the manual check of 006.3 (merged in PR 44): the owner's route SelkeTest had saved and linked
route, geo and terrain definition, a new World Partition level with anchor, the origin read back from the saved level, 1.000 mm,
schema 2, and validation with 0 errors, 0 warnings, 1 note. Not all edge cases were tried by hand.

## Build 006.4 — RailwayEditor automated geodata import (implemented, merged)

2026-12-26, feature/build006-04-automated-geodata-import on f4a1ffe. Merged on 2026-12-26 in PR 45 (`f68d4a1`). The owner ended the planned development pause early.
The pages Reference and Elevation of the wizard check chosen files and import them with the route: line, coordinate and height
systems, duplicates, coverage per tile, provenance. **Import Geodata** does the same for an existing route; its origin stays locked.
One service in RailwayGeoEditor (`GeodataImport.h`, `GeoDataRoots.h`) serves both. Readers, transforms, corridor plan and manifest
of 005.3 to 005.10 are reused. Changed modules: RailwayGeoEditor, RailwayEditor. No runtime module, no Build.cs, no asset schema
changed; the creation journal has format 2.
Not included: terrain generation and the default environment (006.5), imagery (006.6).
Checks that ran on the final code, UE 5.9.0:

- Win64 Development Editor and Win64 Shipping built with `-DisableAdaptiveUnity`.
- Automation NullRHI 118/118 (8 new `Railway.Editor.Geodata.*`). Some tests only note that their external data is missing.
- `Railway.Editor` with D3D12 24/24, with key and mouse events and pictures.
- Official data with D3D12: `Railway.Editor.Geodata.RealRoute`, `Railway.Geo.Corridor.RealRoute`, `Railway.Geo.Corridor.Gernrode`,
  `Railway.Geo.Landscape.Gernrode`, `Railway.Geo.Raster.Gernrode` 5/5.

Gernrode run (provisional origin 51.725 N, 11.135 E, 200 m; self-drawn line of 1.98 km; four DGM1 files, dl-de/by-2-0, not in Git):
EPSG:25832 from the files, EPSG:7837 from the provider's text after a click. Corridor 3000 m: 56 tiles, 9 complete, 16 partly,
31 without heights, 27.5 % of the area, complete up to 870 m on each side. Check of the coverage 11 s, creation 1.1 s, longest frame 0.65 s,
editor process 4.4 GB, at most 4.5 GB. Later import with 250 m: 5 of 5 tiles complete. Route check 0 errors, 0 warnings, 2 notes.
Independent QA review in two rounds found two blockers and further points; fixed and tested, see
[review](Docs/RailwayEditor/REVIEWS/BUILD006_04_REVIEW.md). The last fixes were not reviewed again.
NOT RUN: native file dialogs (the tests call the function behind the button), any check by a person, closing the editor during a later
import, crash between its saves, source control, symbolic link, `subst` and network path, scaled displays, very large folders,
schema 2 in an older SDK, packaged run.
See [quickstart](Docs/RailwayEditor/GEODATA_QUICKSTART.md), [workflow and handover to 006.5](Docs/RailwayEditor/GEODATA_WORKFLOW.md),
[tests](Docs/RailwayEditor/VALIDATION_AND_TESTS.md).

## Build 006.5 — RailwayEditor terrain generation and default environment (implemented, merged)

2026-12-26, feature/build006-05-landscape-workflow on f253f6f. Built on the branch of 006.4 (PR 45). Merged on 2026-12-26 in PR 46 and 47 (`207bfa3`).
The wizard generates native Landscapes from the checked line and heights and adds light and sky on request. **Generate Landscape** and
**Add Light and Sky** do the same for an open route. One service, `FRailwayTerrainBuild` in RailwayGeoEditor, runs the existing
`FRailwayTerrainCorridorService` tile by tile with check, consent for gaps, stop, rollback and status. Changed modules: RailwayGeoEditor,
RailwayEditor, tests; RailwayDefinitions only for schema 3 of the route (see below). No Build.cs of a runtime module; the creation journal has format 3.
The gap of 006.4 is closed: a line or width that differs from the terrain settings is reported and blocks the generation.
Not included: imagery (006.6), track (006.7), stored footprint of the trackbed (proposed for 006.9).

Checks that ran, UE 5.9.0:

- Win64 Development Editor and Win64 Shipping built with `-DisableAdaptiveUnity`. After the last Shipping build only a screenshot step of an editor test changed.
- Automation NullRHI 125/125 without failure; 15 of them only note that external data or a switch is missing.
- D3D12 on an AMD RX 9070 XT: all `Railway.Editor.Terrain.*` 7/7 (RealRoute without data there); with data or switch: `Terrain.RealRoute` with 250 m and 3000 m, `Geodata.RealRoute`,
  `Railway.Geo.Corridor.{Coverage,Landscape,Regeneration,Gernrode,RealRoute}`, `Railway.Geo.Landscape.{Plan,Generate,Gernrode}`, `Railway.Geo.Raster.Gernrode`.
  `Corridor.Performance` and `Landscape.BlockPerformance` were not run.

Gernrode (provisional origin 51.725 N, 11.135 E, 200 m; self-drawn line of 1.98 km; four DGM1 files, dl-de/by-2-0, not in Git):

| | 250 m | 3000 m (default) |
|---|---|---|
| tiles complete / partly / without heights | 5 / 0 / 0 | 9 / 16 / 31 |
| area with heights | 100 % | 27.5 %, complete up to 870 m |
| Landscapes / streaming proxies | 5 / 20 | 9 / 36 |
| coverage check | 3.9 s | 15.4 s |
| terrain from the window | 7.0 s | 12.7 s, 47.5 MiB on disk |
| longest frame | 2.1 s | 2.2 s |
| editor memory at most | 4.9 GB | 5.1 GB |
| collision against the GeoTIFF files, own script | 425 places, mean 1.2 mm, max 2.5 mm | 650 places, mean 1.6 mm, max 3.5 mm |

`Corridor.RealRoute`: 21317 collision hits after reload and again after unload and load, max 2.7 mm; 2044 border vertices, 0 different.
This is the accuracy of the conversion, not of the survey. The disk size is from an earlier run of the same build.

### Follow-up from the owner's manual QA (2026-12-26)

1. **The route had no reference to its level.** `URailwayRouteDefinition` has `Level`, a soft reference to the `UWorld`, and is schema 3. The wizard sets it, Open Route opens it,
   the asset editor and Route Properties show it with **Open Route** and **Use Open Level**. Older assets load unchanged with an empty level; it is only assigned after a question or a click.
   Undo Creation now keeps a new level when the route that refers to it stays.
2. **Route Properties stayed empty after a click.** Rows reported a selection only when the mouse button was released. If the editor lost the mouse before, for example because another
   window opened, the row looked selected but nothing was shown, and further clicks on it had no effect. This was reproduced with mouse events; that it is what the owner saw is likely, not proven.
   Rows now report on press, and the route itself is selected after opening, after a level change and after a restart. Actors of a closed level are released at once.

Checks: Development Editor and Win64 Shipping built; after the Shipping build only a test changed. NullRHI 130/130 without failure; the 15 tests from above and the two new ones for mouse and restart only note what is missing there.
D3D12: selection, route level, restart, workspace, wizard and geodata windows, all `Railway.Editor.Terrain.*`, and the two real routes with 250 m of official data. The restart ran with a copy of the owner's route.
An independent review found one medium and six low points, all fixed.
3. **MQA-002, Open Route did not load the level.** The level reference of point 1 solves it. A test of the whole description found one remaining gap: the engine ends every editor mode
   when it loads a level, so the Railway Mode and its camera coordinates disappeared. Open Route now turns the mode on again. Opening a level without Open Route still ends the mode, as for every mode.
   All `Railway.Editor.*` tests ran again with NullRHI, and selection, route level and Open Route with D3D12.
   The owner then confirmed by hand (2026-12-26) that Open Route works with SelkeTest, an older route without a level, in the native windows: choose the route, accept the level, save.

Independent QA review found two critical points (Undo could delete terrain of others; height layers could be lost in a failed replacement) and further ones.
All critical and medium points are fixed and were checked again; the two critical ones have regression tests. See [review](Docs/RailwayEditor/REVIEWS/BUILD006_05_REVIEW.md).
NOT RUN: any check by a person except the observations and the run of Open Route above, native dialogs, killing the editor during a run (only a rebuilt journal), Play In Editor or change of the level during a run,
source control and locked files, full disk (only simulated), packaged run (a Shipping build does not prove it), walking over block borders in the game,
official data of other providers, corridors longer than 2 km with official data.
See [quickstart](Docs/RailwayEditor/LANDSCAPE_QUICKSTART.md), [environment](Docs/RailwayEditor/ENVIRONMENT_SETUP.md),
[workflow and limits](Docs/RailwayEditor/LANDSCAPE_WORKFLOW.md), [tests](Docs/RailwayEditor/VALIDATION_AND_TESTS.md).

## Build 006.7 — RailwayEditor interactive track placement (implemented, merged)

Branch `feature/build006-07-interactive-track-placement` from `master` at `207bfa3` (006.4 and 006.5 merged). 006.6 stays deferred and is no prerequisite. Date: 2026-12-26. Merged on 2026-12-26 in PR 48 (`94bb5aa`).

- New asset `URailwayTrackGeometryDefinition` (RailwayTrack, 18th primary asset type, schema 1) and `ARailwayTrackActor` (RailwayRendering), as approved in ED-O03 and ED-O04. No existing schema or public function was changed.
- Tools Lay Track, Select Track, Finish Track, Cancel Placement, Show Tracks and the windows Track Placement and Track Snapping: straights, curves, clothoids, automatic transitions, heights, gradient, cant, snap to terrain, ends and grid, parallels, connections, sections, multiple selection, construction, undo.
- Reference lines are no target for snapping (ED-B19).
- Geometry in the engine-free `EditCore/TrackPlacement`; mesh and preview use the existing interfaces.

Checks: Development Editor (`-DisableAdaptiveUnity`) and Win64 Shipping built; automation with D3D12 156/156 without failure, 4 of them only note a missing switch or data. Two of the three groups needed a second run, because the AMD display driver timed out and two editors running in parallel lost the graphics device; what caused the timeout is not known ([incident](Docs/RailwayEditor/BUILD006_07_VALIDATION.md#graphics-driver-reset)). As a result AGENTS.md now requires D3D12 tests to run one after another. Restart in two processes, the tour and the real-route tests with official DGM1 near Gernrode (data not in Git) passed; 14148 standalone checks of the mathematics.
Three rounds of independent review: no critical, six high findings, all fixed. The end-to-end test found one more: stations a few nanometres apart prevented a mesh; fixed in the mathematics.
Confirming takes 13 ms with 1000 and up to 144 ms with 10,000 segments in one asset.
Correction after the first manual check: the construction of laid track. Route Properties now comes to the front when track is selected, the setting for new track is named as such, and simple track with cant can be changed; only the look changes, never the geometry. New regression test `Tracks.Construction`; 157/157 with D3D12, one after another; restart, real data and Shipping passed.
Manual check: accepted by the owner on 2026-12-26, after the correction. The single steps were not reported.
Independent review of the correction: one medium finding (panel after Finish) and six low ones; four fixed, three low ones open or documented. All tests repeated, 157/157.
Cook, Win64 Shipping package and run of an invented route: 574 packages, 0 errors; rails, sleepers, fasteners and trackbed drawn. Five example materials got the usage flag for instances.
NOT RUN: package with terrain and track together, source control, view from above, memory and long tracks.
See [quickstart with the owner's check](Docs/RailwayEditor/TRACK_PLACEMENT_QUICKSTART.md), [validation](Docs/RailwayEditor/BUILD006_07_VALIDATION.md), [review](Docs/RailwayEditor/REVIEWS/BUILD006_07_REVIEW.md), [mathematics](Docs/RailwayEditor/TRACK_PLACEMENT_MATHEMATICS.md).

## Build 006.8 — RailwayEditor track geometry and profile editing (accepted by the owner, merged in PR 52)

Branch `feature/build006-08-track-geometry-profile-editing` from `master` at `b0d0bb5`. Date: 2026-12-27. Merged as `8921f6f`.

- Laid track can be changed without laying it again: numbers in Route Properties, handles in the viewport, and the new window Height Profile with heights, vertical curves, cant, plan and terrain. One unsaved preview for all of them; Apply is one undo step.
- Start, end or both ends stay; heights or gradients are kept. Connected track never moves; a change that would open a connection is refused.
- Split, Join and Reverse as own commands. Suggestion of heights from the terrain with limits typed by the user.
- Engine-free mathematics in `EditCore/TrackGeometryEdit` and `EditCore/ProfileFromGround`. The builder of RailwayTrack decides about every result.
- New public editor interfaces: `Apply`, `Split`, `PlanJoin`, `Join`, `Reverse`, `BrokenBy`, `WhyNotFitting`, `IsChanging` and `OnStationsChanged` in `URailwayTrackEditing`. No change of the saved format, no new dependency.

Checks on `b2a1137`, before that correction: Development Editor (`-DisableAdaptiveUnity`) and Win64 Shipping built; 103/103 with D3D12, one after another, and 80/80 with NullRHI, 4 of them only note a missing switch or data; restart in two processes; tours and real-route tests with official DGM1; a route of 006.7 opens unchanged; 56905 standalone checks. No graphics reset.
Cook, Win64 Shipping package and run with real terrain and a changed track together: 595 packages, 0 errors, 0 warnings; track and terrain drawn.
Four rounds of independent review: no critical, three high findings, all fixed; one low one open, some small ones left for 006.10.
Afterwards two panels were corrected that could not be used completely in a low window. Final code `871a0ca`: affected tours repeated, 3/3. `Selection.Restart` passed and the package was repeated just before the last correction; no complete regression on the final commit.
Dragging in a track with 10,000 segments takes about 49 ms per step. An elevation tile that is not in the cache stops the editor for up to 0.75 s.
Manual check: **passed**, reported by the owner on 2026-12-28. The findings about the user interface are [binding for 006.10](Docs/RailwayEditor/BUILD006_10_UI_REQUIREMENTS.md).
NOT RUN: Play with a player character, view from above, GPU time and memory, source control.
See [quickstart with the owner's check](Docs/RailwayEditor/TRACK_GEOMETRY_EDITING_QUICKSTART.md), [validation](Docs/RailwayEditor/BUILD006_08_VALIDATION.md), [review](Docs/RailwayEditor/REVIEWS/BUILD006_08_REVIEW.md), [mathematics](Docs/RailwayEditor/TRACK_EDITING_MATHEMATICS.md), [requirements for later builds](Docs/RailwayEditor/FUTURE_TRACK_REFERENCES.md).

## Build 006.9 — track visuals and terrain integration (part A merged; part B deferred)

Branch `feature/build006-09-track-visuals-terrain-integration` from `master` at `8921f6f`. Date: 2026-12-28. Part A merged (PR 53). Part B, automatic terrain conformance, was deferred by the owner on 2026-12-29 and is **not completed**.

Planning: inventory, proposals and decisions, approved by the owner on 2026-12-28 for part A.

**Part A, track visuals**

- Several constructions on one track, with a soft transition between two ballast beds. Geometry, IDs and connections do not change. They follow Split, Join, Reverse and changes of length.
- Defects at joints of connected tracks reproduced and fixed: sleepers in the same place, open trackbeds.
- Simple trackbeds (ballast, solid slab), stated gauge with refusal, synthetic steel sleeper.
- Range, construction, transition and own copies in Route Properties and Height Profile; no new window.
- Track asset, visual and trackbed definitions: schema 2. Routes of 006.8 open unchanged. 006.8 shows files of 006.9 but refuses to change them ([details](Docs/RailwayEditor/Build006_09/SCHEMA_AND_DOWNGRADE.md)).
- Join accepts tracks with different constructions. No new dependency.

Checks on `95f389d`: Development Editor (`-DisableAdaptiveUnity`) and Win64 Shipping built; 127/127 with D3D12 and official DGM1, one after another, and 110/110 with NullRHI, 2 of them only note a missing switch; restart in two processes; cook, package and Shipping run with two connected tracks and several constructions: 600 packages, 0 errors, 0 warnings. Files exchanged with a real build of 006.8 in both directions. No graphics reset.
Two independent reviews: no critical, two high findings, both fixed. The full D3D12 run then showed a crash when the deletion of a track is undone; fixed, with a test. The fixes and the editor panel were not reviewed again.
NOT RUN: the owner's check by hand, frame rate and GPU memory, source control, direct comparison of the rebuild time while dragging.
See [quickstart with the owner's check (German)](Docs/RailwayEditor/TRACK_VISUALS_QUICKSTART.md), [validation](Docs/RailwayEditor/BUILD006_09_A_VALIDATION.md), [review](Docs/RailwayEditor/REVIEWS/BUILD006_09_A_REVIEW.md), [plan and decisions (German)](Docs/RailwayEditor/Build006_09/README.md).

## Build 006.10 — user interface of RailwayEditor (completed)

Branch `feature/build006-10-editor-usability` from `master` at `de112ca`. Date: 2026-12-29. Merged by the owner (PR 54, `1c00531`).

- Every window can be opened and closed alone. New standard layout with *Reset Railway Layout*; the 3D viewport has 50 % of the window instead of about 21 %. Own arrangement and view options stay after a restart.
- A bar in the viewport shows preview, reason, *Apply* and *Cancel*, also with all Railway windows closed.
- Shorter toolbar, panels in groups, Height Profile with limits for zoom and pan, reasons for refused changes.
- Elevation tiles are read on another thread: longest wait of the editor 0.3 ms instead of up to 0.75 s.
- Tracks never change terrain; checked down to the files. No change of track mathematics, IDs, saved data or rendering. No new dependency.

Checks, product code `ece80c2`: Development Editor and Win64 Shipping built; 213/213 with NullRHI; D3D12 one after another with official DGM1, all passed, `Railway.Editor.Change.Tour` only after a rework of the test; cook, package and Shipping run without errors.
`Change.Tour` was flaky. Its automation was reworked afterwards and passed 8 of 8 runs, alone, in the group and with official DGM1.
**One graphics driver reset during these tests; the computer crashed about four minutes later. Cause not known.** The tests were not stopped at once, against AGENTS.md. New rules there, and `Scripts/Invoke-GpuTest.ps1` as a lock for the whole computer: one GPU test at a time, stop after a reset.
Three independent reviews: no critical finding, high findings fixed; the last fixes were not reviewed again.
Manual check: **passed**, reported by the owner on 2026-12-29 ([what was confirmed](Docs/RailwayEditor/BUILD006_10_VALIDATION.md#check-by-hand)). Route Validation: 0 errors, 0 warnings, 2 expected notes about terrain coverage.
After the merge the editor was built in the owner's project from `1c00531` without errors.
006.9 part B and 006.6 (Cesium) stay deferred. Next: Build 007, RailwayTurnouts, not started.
NOT RUN: frame rate and GPU memory, `Selection.Restart`, other display scalings, source control.
See [guide with the owner's check (German)](Docs/RailwayEditor/EDITOR_USER_GUIDE.md), [validation](Docs/RailwayEditor/BUILD006_10_VALIDATION.md), [review](Docs/RailwayEditor/REVIEWS/BUILD006_10_REVIEW.md), [requirements](Docs/RailwayEditor/BUILD006_10_UI_REQUIREMENTS.md).

## Build 007.1 — architecture and specification of RailwayTurnouts (in review)

Branch `feature/build007-01-turnout-architecture` from `master` at `dbbc5d7`. Date: 2026-12-29. Documentation only: no C++, no change of existing modules, assets or settings.

- Eleven documents in [Docs/RailwayTurnouts](Docs/RailwayTurnouts/ARCHITECTURE.md): architecture, mathematics, data, track integration, rendering, editor workflow, runtime state, physics interfaces, tests, sub-builds 007.2 to 007.10, [decisions](Docs/RailwayTurnouts/DECISIONS.md).
- Proposal: a turnout is an entity of its own with ports and paths that are normal alignments; it replaces an interval of a track.
- Formulas with synthetic reference cases and a small Python script that calculates them with two methods. No real turnout dimensions.
- Requirements, proposals and open decisions are marked. Six decisions are needed before 007.2.

Checks: `python -I Docs/RailwayTurnouts/Reference/turnout_reference.py` passed, largest difference of the two methods 7.11e-15. The stored heights of a branch in a gradient were accepted by the real `FTrackAlignmentBuilder` in a throwaway program outside the repository. All relative links and section numbers resolve.
Two independent reviews: no critical, 7 high and 16 medium findings, all worked in; the corrections were checked again ([review](Docs/RailwayTurnouts/REVIEWS/BUILD007_01_REVIEW.md)).
NOT RUN: Unreal compile, automation tests with NullRHI or D3D12, editor, cook, Shipping. No code was changed.
Status: waits for the owner's approval. 007.2 is not started.

## Build 007.2 — mathematical core of RailwayTurnouts (in review)

Branch `feature/build007-02-turnout-mathematics` from `master` at `9e69575` (007.1 merged, PR 56; six decisions approved by the owner). Date: 2026-12-30. All dimensions are synthetic.

- New runtime module `RailwayTurnouts` with the engine-free `TurnoutCore`: paths from the values, frog as a crossing of two rails, knees, gaps, check gauge, blades with their smallest flangeway, check and wing rails, common inclined plane, stored form for RailwayTrack, codes for invalid, unsupported, doubtful and unchecked values.
- No assets, schema, meshes, editor, state or network. Existing modules are unchanged.
- One formula of 007.1 was wrong for curved blades (angle of rotation, 0.48 mm at the tip of SYN-T1). Corrected in code and documents.

Checks: `Scripts/Test-TurnoutCore.ps1` 28 of 28 tests, 1146 compared values and 15,739 conditions, largest difference of a place 7.3e-14 m (limit 1e-11); `Scripts/Test-TrackCore.ps1` 0 failures; both reference scripts passed; `RailwaySDKEditor Win64 Development` compiled with `-DisableAdaptiveUnity`. `Scripts/Test-RailwayCore.ps1 -IncludeTurnouts` with NullRHI, on request of the owner: 241 of 241 passed, 28 of them turnouts (before the correction below).
Two independent reviews: no critical finding, 1 high and 7 medium. All corrected except one, which the owner accepted as a limit of Build 007 (layout for the simple turnout only, TO-O4).
Review of the source by the owner: two hints, one confirmed as a low fault (a rail shrunk to a point was reported as a common rail) and corrected with a test, one no fault, tests added. Standalone tests and Unreal compile repeated after it.
NOT RUN: NullRHI automation after this correction; editor window, Shipping, cook, D3D12.
See [implementation and tests](Docs/RailwayTurnouts/BUILD007_02_IMPLEMENTATION.md), [review](Docs/RailwayTurnouts/REVIEWS/BUILD007_02_REVIEW.md).
Status: draft pull request, waits for the owner's approval. 007.3 is not started.

## Build 007.3 — definitions and saved data of turnouts (in review)

Branch `feature/build007-03-turnout-definitions` from `master` at `197986b` (007.2 merged, PR 57). Date: 2026-12-30. All dimensions are synthetic.

- First step: test files saved by a real 006.10 (`1c00531`), committed before any class changed.
- `URailwayTurnoutDefinition` schema 2 in its own header; geometry asset schema 3 with placed turnouts and their connections; `JointAt` as the one answer to "what is connected here?"; conversion between assets and TurnoutCore; checks with the kinds invalid, unsupported, warning, information and not checked.
- Old files open unchanged; missing values are named and never guessed. The new SDK always saves schema 3 (DD-O5, decided by the owner): a real 006.10 shows such routes and refuses to change them.
- Until 007.4 no tool changes a route that contains turnouts, because the tools do not know ports. No tool of this build can create one.
- No track cutting, meshes, editor tools, movement or network.

Checks: `Scripts/Test-TurnoutCore.ps1` 29 of 29; `Scripts/Test-TrackCore.ps1` 0 failures; `RailwaySDKEditor Win64 Development` compiled with `-DisableAdaptiveUnity`; targeted NullRHI tests, last runs: 28 of 28 (turnouts, definitions, validators), 94 of 94 (track, TurnoutCore, rendering), 30 of 30, 7 of 7 and 3 of 3 (track editing); new files in a real build of 006.10: 860 of 860 values of the tracks equal, changes refused. One fault found by the tests and one by the author's review are corrected. Two existing tests were changed because of the schemas.
NOT RUN: Shipping, cook, package, D3D12, editor window, performance, the other historic regression tests.
See [implementation and tests](Docs/RailwayTurnouts/BUILD007_03_IMPLEMENTATION.md), [both reviews](Docs/RailwayTurnouts/REVIEWS/BUILD007_03_REVIEW.md).
2026-12-31: the owner confirmed eight decisions. Second review by the agent `railway-qa` (Claude, read-only): no blocker, nothing high. Four faults in the code, one message and the documentation corrected; new tests failed before and pass now. Repeated on the final code: editor compiled, NullRHI 61 of 61 and 95 of 95, TurnoutCore 29 of 29, TrackCore 0 failures. Review by Codex of `7e33a81`: one high and four medium findings, no merge of that state. All confirmed and corrected with tests that failed before: files of a newer SDK can no longer be overwritten, and four gaps in the checks are closed. Final code: editor compiled, NullRHI 65 of 65 and 95 of 95. Codex has not examined the corrections.
Found on the way: three tests `Railway.Editor.Wizard.*` fail because a file is in use; they fail on `197986b` too.
Status: merged (PR 58, `5db39e0`).

## Build 007.4 — connection of turnouts with track

Branch `feature/build007-04-track-integration` from `master` at `5db39e0` (007.3 merged, PR 58). Date: 2026-12-31. All dimensions are synthetic.

- The four conditions of 007.3: one question for joints of ends and ports; unreadable geometry blocks changes; old undo steps that would damage turnouts are taken back; time of the checks measured, search for joints no longer quadratic.
- `CutInterval`; inserting and removing a turnout as one undo step each, with a plan that changes nothing and is refused when it is outdated.
- Split, Join, Reverse, Delete, Apply, Connect, Disconnect and laying work beside turnouts. The lock of all routes with turnouts is replaced by checks of each change.
- No picture, no tool, no moving of placed turnouts. The saved format is unchanged.

Checks: `RailwaySDKEditor Win64 Development` compiled with `-DisableAdaptiveUnity`; `Scripts/Test-TrackCore.ps1` 0 failures; `Scripts/Test-TurnoutCore.ps1` 29 of 29; NullRHI: new tests 10 of 10, regression 34 of 34, 38 of 38, 95 of 95 and 14 of 14; group with saved assets 9 of 10, `Profile.FlatTerrain` failed once when removing its test files and passed alone (cause not proven); Wizard 9 of 9 in one run. Three Wizard tests failed on earlier bases; nothing was changed there, so this deviation stays open.
NOT RUN: Shipping, cook, package, D3D12, editor window, the other historic regression tests.
See [implementation and tests](Docs/RailwayTurnouts/BUILD007_04_IMPLEMENTATION.md), [review](Docs/RailwayTurnouts/REVIEWS/BUILD007_04_REVIEW.md).
2027-01-01: review by [Codex](Docs/RailwayTurnouts/REVIEWS/BUILD007_04_CODEX_REVIEW.md) of `e2c3bcf`: five high, two medium and two low findings, no merge of that state. All nine confirmed and [corrected](Docs/RailwayTurnouts/REVIEWS/BUILD007_04_CORRECTIONS.md); tests written first failed on the old code for H1–H5, M1 and M2. Final code: editor compiled; NullRHI 36 of 36, 38 of 38, 95 of 95, 41 of 41, 10 of 10 and 14 of 14; TurnoutCore 29 of 29, TrackCore 0 failures; group with saved terrain 9 of 10. Three terrain tests fail now and then, two of them on 007.3 too; cause unknown. No D3D12 run. Codex has not examined the corrections.
Status: merged (PR 59); see the entries of 2027-01-02 below.

## Status correction and development platform update (2027-01-02)

GitHub master at `5db39e0`: 007.3 merged via PR #58 after the independent Codex re-review of `97ef7f8` (GO; partial M4/L2 limitations were not merge blockers). 007.4 remains in draft PR #59, head `ca822387`: author corrections follow the independent NO-GO of `e2c3bcf`. The corrections and their test evidence require independent re-review and owner approval before merge. 007.5 has not started. See the [roadmap](ROADMAP.md); this entry does not supersede the review gate.

Owner switched the primary development machine to native Kubuntu 26.04 LTS, UE 5.9.0, Clang 20.1.8 and AMDGPU/RADV. Windows remains a supported target. The owner reported a successful native Linux Development Editor build after three small source fixes (FKey const reference, two explicit int64 format arguments and a unique ETrackHandleKind alias), an incremental build of 8/8 actions in 49.90 s, editor launch, opening an existing level, terrain and track rendering, interactive track laying and rejection of an invalid segment in the tested case. The exact local commit and logs were not supplied. These are owner-reported checks, not new runs on this PR.

This maintenance change reproduces those three source edits and updates the shared development instructions and status documents; no feature build number, schema, runtime architecture or Windows support is changed. Full Linux automation, Linux Shipping/cook/package, post-change Windows regression, and a validated Linux GPU test wrapper remain open. NOT RUN on this PR: Unreal compilation, automation, editor, GPU, Shipping, cook or packaging. See [development setup](Docs/DEVELOPMENT_SETUP.md).

## Build 007.4 — second review and first Linux run (2027-01-02)

Codex [re-reviewed](Docs/RailwayTurnouts/REVIEWS/BUILD007_04_CODEX_NACHREVIEW.md) `ca82238`: NO-GO with two high (N1, N2) and three medium findings (N3–N5). Corrections on branch `feature/build007-04-linux`, with `master` at `168f1ae` merged; see the [answer](Docs/RailwayTurnouts/REVIEWS/BUILD007_04_CORRECTIONS_2.md).

- N1–N5 corrected. Delete, Split, Join and Reverse no longer record files they do not change, because their undo removed later work in those files.
- Two product faults found by the first Linux run: a crash when the selection changes while a range is set, and a damaged file that no longer blocked changes after an attempt to load it. Three tests adapted to Linux.

Checks: `RailwaySDKEditor Linux Development` compiled; NullRHI 268 of 268 in eight groups (one test in two of them), without the Wizard; TrackCore 0 failures, TurnoutCore 29 of 29 with g++.
NOT RUN: Windows with these changes, Wizard, GPU, undo by hand in the editor window, Shipping, cook, package.
Status: the NO-GO stands until the corrections are reviewed independently. 007.5 is not started.

## Build 007.4 — third review (2027-01-02)

Static review of `072c937`: one high (N6) and one medium finding (N7), merge to be held. Both confirmed by tests that failed first, and [corrected](Docs/RailwayTurnouts/REVIEWS/BUILD007_04_CORRECTIONS_3.md): undo and redo also check files of a route that are not in memory, and content folders without access rights block changes. Three related gaps closed.

Checks: `RailwaySDKEditor Linux Development` compiled; NullRHI 281 of 281 in eight groups (one test in two of them), without the Wizard.
NOT RUN: Windows, Wizard, GPU, undo by hand in the editor window, Shipping, cook, package.
Final [review](Docs/RailwayTurnouts/REVIEWS/BUILD007_04_CODEX_REVIEW_4.md) of `66dbf0b` by Codex: GO, 14 of 14 tests run independently. The owner confirmed TI-O2, TI-O3 and E1–E5, does not require Windows for this approval, and approved the merge.
Status: merged (PR 59). The NOT RUN list stays open. 007.5 is not started.

## Linux PROJ follow-up to PR #60 (2027-01-02)

Based on 5fb6cc4. Linux x64 uses UE's overlay-x64-linux PROJ and SQLite archives and OpenSSL SHA-256 for GCG grids. Win64 retains BCrypt. The first rerun passed CrsRegistry but five Wizard tests failed with shared route IDs. Wizard fixtures now use trailing GUID digits to avoid the shared time prefix. Assertions are unchanged.

Ubuntu 26.04.1 x64, UE 5.9.0, Clang 20.1.8. RailwaySDKEditor Linux Development passed. One UnrealEditor-Cmd -NullRHI run repeated the 25 checks in the PR validation comment plus Railway.Geo.CrsRegistry. All 26 passed, including all eight previous failures. Seven Wizard tests logged warnings including missing watched directories, empty package names and malformed JSON. Exit 0, none skipped. NOT RUN here — Windows, GPU, external BKG controls, Shipping and packaging.
