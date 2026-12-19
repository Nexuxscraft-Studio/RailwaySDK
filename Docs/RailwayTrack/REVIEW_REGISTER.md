# RailwayTrack review register through 003.9

Sources are the two checked-in mathematical reviews and the [build log](../../BUILDLOG.md). Status refers to the cited evidence. V means fixed and verified, P means fixed with verification incomplete, O means open, D means deliberately deferred, N means no longer applicable. See [final validation](FINAL_VALIDATION.md) for fresh runs and any new findings.

## [003.4](REVIEWS/BUILD003_04_REVIEW.md)

| ID | Status | Disposition and evidence |
|---|---|---|
| M-1 | V | 003.4.1 checked all 15 independent Appendix A samples including interior knots and displaced poses. |
| M-2 | V | Ten one-sided checks in 003.4.1 cover curvature and rate. |
| M-3 | V | 003.7 tests gaps, kinks, derived joins, optional G2 warnings and profile continuity. |
| M-4 | V | 003.4.1 added a four-spacing global rounding budget and tested distant poses. |
| L-1 | V | Both outer GL-8 literals corrected by one ULP in 003.4.1. |
| L-2 | V | Literal rates, mirrored references and the end-dominant nextafter limit in 003.4.1. Direct mirror comparison optional. |
| L-3 | V | 003.10 encapsulation and access checks. Retain the five-double knot including curvature. The old 32-byte estimate omitted this field. |
| L-4 | D | Linear curvature suffices for all supported types. Before a nonlinear transition is introduced, dispatch turn, integration, heading, curvature and rate by type. |
| L-5 | V | 003.7 AlignmentBuilderTests checks EqualCurvatureClothoid warning. The type stays clothoid and GetArcRadius returns InvalidInput. |
| L-6 | V | 003.7 PoseSanity tests and 003.8 PlanPosition guards for invalid station, missing knots, length and knot spacing. |
| L-7 | O | Review measured a 1.9e-12 m jump for 5 km. Keep H10 unchanged. Scaling the tolerance needs owner approval. Roundoff can take the local integration argument just outside the cell. |
| L-8 scan, access, array | V | 003.10 boundary checks, GetKnots index handling and quadrature size audit. |
| L-8 dependencies | V | RailwayCore and RailwayDefinitions moved private. Reflected TrackUnreal data still uses public UE dependencies. Keep core isolation independently tested. |
| L-8 H10 | V | Appendix A value 52.231959934603653 is exercised in ReviewReferenceTests. Earlier table rounding differs by under 1e-14 m. |
| L-8 D-14 | V | Word order documented in 003.7 and adapter conversion checked in 003.9. |

## [003.8](REVIEWS/BUILD003_08_REVIEW.md)

All four original reproductions are in Railway.Track.Projection.Reference. The corrective build log records the independent follow-up.

| ID | Status | Disposition |
|---|---|---|
| H1 | V | Derivative-based isolation recovers the missed clothoid minimum globally and in a narrow window. |
| M1 | V | Solved stations and one-sided growth remove false endpoint and joint hits. |
| M2 | V | Fused radial calculation fixes the reported arc. Near-centre conditioning remains a limitation. |
| M3 | V | Minimum residual retained at exhaustion with NotConverged. The 50-step cycle depends on platform rounding. |

## Other findings in the build log

| Build | Status | Disposition |
|---|---|---|
| 003 design | V | Local scalar, declarations, flags, Core naming and precise mode covered by foundation builds. One-sided frames, angular velocity signs, LowRail slope and corrected V5/P2–P4 expectations incorporated into specs and references. |
| PR #4 | V | H11 and small-curvature sweep replace the incorrect straight comparison. P7 and P9–P12 cover joint ownership, pruning and multiple turns. Later endpoint refinements are listed above. |
| 003.1–3 | V | Member defaults and regression, compensated 10,000 × 0.1 m series. No further blockers recorded. |
| 003.4 | V | Cache rebuild fixed before QA sign-off. The later mathematical report supersedes the initial pending review. |
| 003.5 | V | Iteration hook and mixed-plan coverage rechecked by QA. |
| 003.5/7 | O | Single-panel GL-6 exceeds 1e-10 m in five of seven extreme cases, up to 8.247e-7 m. The prescribed method remains unchanged. See [distance envelope](VALIDATION_AND_TESTS.md#single-panel-gl-6-distance-envelope). |
| 003.6 | V | BuildCant moved private and pitched gauge points checked for both pivots. |
| 003.7 | V | Duplicate IDs preserve join diagnostics in combined gap/kink regression. |
| 003.8 | V | Hinted arc turns bounded, aggregate knot order preserved, interval and boundary status reviewed with the corrective suite. |
| 003.9 | V | Conversion checks enforce 1e-12 m for all 4096 seeded samples. Separate 97000.001 m sample measured one ULP. F1 roll verified. |
