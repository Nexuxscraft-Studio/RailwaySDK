# RailwayTrack — implementation roadmap (Build 003.1 – 003.10)

Status: proposed plan for Codex implementation after owner approval of this architecture. Each sub-build is a small PR against the Build 003 integration branch, or a stacked branch if the owner prefers. Every sub-build must:

- compile RailwaySDKEditor Win64 Development,
- pass all `Railway.*` automation tests (the 14 existing tests plus new ones),
- pass the standalone `TrackCore/` compile check,
- record a BUILDLOG.md entry with commands, results and NOT RUN items,
- get an independent review by railway-qa or a cross-agent (Codex ↔ Claude) review.

Test IDs refer to [VALIDATION_AND_TESTS.md](VALIDATION_AND_TESTS.md).

## Overview and dependencies

```mermaid
flowchart LR
    A["003.1 Interfaces + frame"] --> B["003.2 Straight"]
    B --> C["003.3 Arc"]
    C --> D["003.4 Clothoid"]
    A --> E["003.5 Profile"]
    E --> F["003.6 Cant + rails"]
    D --> G["003.7 Chaining + validation"]
    F --> G
    G --> H["003.8 Distance + projection"]
    G --> I["003.9 UE adapter + debug draw"]
    H --> J["003.10 Integration + review"]
    I --> J
```

003.5 (profile) can run in parallel with 003.2–003.4 (horizontal) in separate worktrees, since they touch disjoint files. 003.8 and 003.9 can also run in parallel after 003.7.

| Sub-build | Content | Depends on | Owner suggestion |
|---|---|---|---|
| 003.1 | Module, core types, status/result, frame math, standalone compile check | Build 001/002 on master | Codex (railway-core assist) |
| 003.2 | Straight element, element lookup, station rules | 003.1 | Codex |
| 003.3 | Arc element (sinc chord) | 003.2 | Codex |
| 003.4 | Clothoid (GL-8, knots) | 003.3 | Codex |
| 003.5 | Vertical profile (PVI → elements, 3D distance) | 003.1 | Codex |
| 003.6 | Cant, pivot, full track frame, rails | 003.5, 003.1 | Codex |
| 003.7 | Alignment builder, chaining, continuity policy, report | 003.4, 003.6 | Codex |
| 003.8 | Station ↔ distance API, projection | 003.7 | Codex |
| 003.9 | USTRUCT data, conversion, Unreal transforms, debug draw | 003.7 | Codex (railway-rendering/editor consult) |
| 003.10 | Integration, benchmarks, full review | all | Claude review + railway-qa + owner |

## 003.1 — Mathematical interfaces and track coordinate system

Scope: create `Plugins/RailwaySDK/Source/RailwayTrack` (runtime module registered in `RailwaySDK.uplugin`) with the `TrackCore/` / `TrackUnreal/` layout. Implement `TrackTypes.h` (FStation, FTrackDistance, FTrackVec2/3 with Dot/Cross/Length/Normalize, ETrackStatus, TTrackResult, enums, FTrackElementId), `TrackConstants.h` (tolerances, budgets, GL-8 and GL-6 nodes/weights), the frame function `MakeTrackBasis(ψ, θ, φ)`, `CantHeightToAngle`/`CantAngleToHeight`, `WrapAngle` and `OrientFrame`. Add the standalone MSVC compile check of `TrackCore/` (script under `Scripts/`).

Acceptance:
- The module loads in the editor. The existing 14 tests still pass.
- Tests: frame properties (F1 basis values, orthonormality, Cross relations), C1, T-H-GL, `WrapAngle` edge cases (±π, multiples of 2π, NaN), T-R-1 on synthetic frames, NaN/Inf for all helpers.
- The standalone compile of `TrackCore/` succeeds without UE include paths (log the command and output).
- The standalone compile runs without `RAILWAYTRACK_API` predefined (shim header), and the effective `/fp` setting matches what UBT uses for the module (flags read from a UBT `.rsp` file and recorded in BUILDLOG).
- T-F-STATIC compiles. `TTrackScalar` arithmetic restrictions are verified by a negative-compile note: Station + Station must not compile, documented in a comment, not a build-breaking test.
- `grep` over `TrackCore/` finds no `#include "CoreMinimal.h"`, `UObject`, `FVector`, `TArray`, `UE_LOG` or `check(`.

Owner approvals needed before starting: D-01, D-13, D-18, the new module entry in the .uplugin, and the test-runner script change.

## 003.2 — Straight elements

Scope: `FHorizontalElement` runtime struct, Straight evaluation, horizontal element array with start stations (Neumaier), `FindElementAtStation` with half-open rule, side selection, ε_s handling, out-of-range policy and cursor.

Acceptance: H1, T-H-STRAIGHT-OFFSET, T-LONG-2 (lookup part), T-R-3 on a multi-straight alignment, T-API-6 for lookup, §3.9 station cases (NaN/Inf, Reject/Clamp, tolerance band).

## 003.3 — Circular arcs

Scope: Arc evaluation by sinc chord using `Railway::Math::Sinc`, heading, curvature, arc centre helper.

Acceptance: H2, H3, H4, T-H-ARC-CENTRE, mirror symmetry H2/H3, H11 (κ = 1e-12 m⁻¹, L = 100 m: lateral deviation y = 5.0e-9 m = κL²/2, matched within 1e-6 relative, and x = 100 within 1e-12 m), the T-H-ARC-SMALL sweep, and `TypeCurvatureMismatch` for an Arc with κ = 0.

## 003.4 — Clothoids

Scope: knot precomputation (N = max(1, ceil(K·L/Θ))), GL-8 piece integration relative to the knot heading, query via knot plus partial piece, `ClothoidTooLong` sanity check.

Acceptance: H5, H5m, H5L, H6–H10 at the tolerances of §2, T-H-9 continuity sweep, T-H-KNOTS, T-H-SUBSTATION for all three element types. Prototype cross-check: the 5000 m clothoid case of MATHEMATICS §4.6 within 1e-10 m. Decision point: if any case misses its tolerance, stop and review (do not tune Θ ad hoc).

## 003.5 — Vertical profiles

Scope: PVI validation (monotonic, coverage, overlap, grade sanity, grade-break policy), expansion into grade/parabola elements, `EvaluateElevation`, `EvaluateGradient(side)`, vertical curvature, pitch, GL-6 3D length, cumulative distance table, `StationToDistance` / `DistanceToStation` with safeguarded Newton.

Acceptance: V1–V6 including the full V4 table and d(800), T-V-INVERSE, T-V-KAPPA, the `NotConverged` path covered by a forced low iteration cap in a test-only build hook, and NaN/Inf.

## 003.6 — Cant and full track frame

Scope: cant point validation and linear ramps, `EvaluateCant(side)`, pivot handling (Centerline/LowRail), the full `EvaluateTrackFrame` combining horizontal, profile and cant, `EvaluateRail` (running surface and gauge point), `GaugeParameters` validation.

Acceptance: C1–C4, C2 table, F1 for both pivots including rail points, (left − right)·U0 = h, vertical difference h·cos θ, the frame property sweep of §3.4, and C(s) continuity under LowRail when cant changes sign (synthetic S-ramp test: |C(s+δ) − C(s−δ)| → 0 as δ → 0).

## 003.7 — Segment chaining and validation

Scope: `FTrackAlignmentDesc`, `FTrackValidationPolicy` and `FTrackAlignmentBuilder::Build` with derived and explicit poses, the full rule catalogue (§4 of the test document) and an ordered `FTrackBuildReport`. Element ID uniqueness and `FindElementById`. TrackRule limit hooks (values passed in, no UObject access in Core).

Acceptance: J1 table, T-J-CONT, T-J-GAP, T-J-KINK, T-J-G2, T-J-STATIONS, T-LONG-1, all §3.9 builder cases, T-R-2, and "all issues reported, not only the first" (a description with 3 independent errors yields 3 issues).

Mandatory 003.7 gate (M-3): verify position and unit tangent continuity on valid chains. Inject gaps and direction kinks separately in explicit poses. Verify curvature continuity and the prescribed severity for jumps under each applicable validation policy. Require positive and negative cases for elevation, grade and cant continuity. Check the reported rule and station for each defect. Review pose plausibility limits and optional equal-curvature spiral warnings (L-5/6).

### Extreme grade changes (003.7 validation)

Compare single-panel GL-6 distances against independent high-precision analytic references for symmetric crests and sags, asymmetric transitions and several lengths from 10 to 1,000 m. Include 445 ‰ and 446 ‰ symmetric changes over 1,000 m, the equal-change cases −240 to +240 ‰ and −100 to +380 ‰, and the ±490 ‰ stress case from BUILDLOG.md (003.5). Verify that the builder accepts valid extreme grades and rejects magnitudes ≥ 0.5.

Record absolute distance errors against the 1e-10 m budget, distinguish binary64 rounding from quadrature error and check monotonicity and inverse accuracy separately. A roundtrip alone can hide a shared distance bias. Report any exceedances and the affected range. Keep GL-6 and the existing tolerances unchanged.

## 003.8 — Distance queries and projection

Scope: `ProjectPoint`, `ProjectPointNear`, AABBs, candidate merge/sort/flags, `EvaluateTrackFrames`, `SampleStations`.

Acceptance: P1–P12 (including the no-best-candidate-pruning, joint and multi-revolution cases), T-LONG-3, T-API-2/3/4/6. Global projection on T-LONG-1 returns the constructive station for 1000 seeded points.

## 003.9 — Unreal integration and debug visualization

Scope: `RailwayTrackData.h` USTRUCTs (schema 1), `ToDesc`, conversion helpers, `IsValidRouteToWorld`, optional `URailwayTrackSubsystem`, debug drawer with CVars (`!UE_BUILD_SHIPPING`), and a synthetic test map or a level-less automation test that draws J1. The asset container `URailwayTrackGeometryDefinition` comes only if O-01 is approved, including the DefaultGame.ini entry.

Acceptance: T-UE-1…T-UE-4. Editor evidence: J1 drawn in a test level (screenshot or MCP WidgetFinder/viewport evidence recorded in BUILDLOG), visible element colours, rails and frames. Debug code is absent from a Shipping configuration build, or the build is marked NOT RUN with reproduction steps. The FRotator roll sign is checked for display (O-08).

## 003.10 — Integration and independent review

Scope: run the full test suite, the micro-benchmark (ARCHITECTURE §11) and the memory estimate check. Cross-agent review (Claude reviews Codex's implementation against these documents) and a railway-qa read-only review. Update the top-level ARCHITECTURE/ROADMAP/BUILDLOG.

Acceptance: all tests green with evidence. Benchmark numbers recorded as measurements, with missed targets listed. Review findings resolved or explicitly deferred. The documentation matches the implemented API (any deviation recorded with its reason). Owner sign-off. Only then is Build 003 marked complete.

## Out of scope for Build 003 (do not implement)

Network topology, nodes, directed traversal and turnouts (now Builds 008/009); rail/sleeper meshes (004); editor tools (now 006); georeferencing and CRS transforms (now 005); vehicle physics, wheel–rail contact and comfort metrics (now 011); Bloss/sinusoidal transitions and circular vertical curves (on demand, O-06/O-07); BVH/grid spatial index (only after measurement).

## Build 003.4 review follow-up

- By 003.8, before adding projection callers, guard PlanPosition against missing clothoid knots, non-finite local station and stations outside [0,L]. Test each invalid input (L-6).
- 003.10 (L-3/8): encapsulate horizontal runtime records and review the five-double knot layout. Extend the standalone boundary scan to shared test headers and UE types, macros and include paths. Audit GetKnots index handling, quadrature array sizes and public module dependencies.
- Future nonlinear transitions (L-4): dispatch heading, integration and curvature by element type. Evaluate the station-dependent derivative instead of reusing the constant clothoid rate.

See [003.10 evidence](FINAL_VALIDATION.md) and the [review register](REVIEW_REGISTER.md). Build 003 remains under review pending independent cross-review and owner acceptance.
