# Build 004.3 review register

Review scope includes the runtime adapter, geometry compilers, asset contracts, editor module, preview and tests. The lead integrated the fixes and ran verification. QA reviewed independently and did not execute the suite.

| Reviewer | Finding | Resolution |
|---|---|---|
| RailwayQA, RailwayTrack | High, severe width error dropped the compiled snapshot and removed preview geometry | Retain geometry only for width diagnostics, propagate issues into component state after mesh creation. RR-UE-DEF-01 checks Error with surviving chunk. The editor validator still rejects the mismatch. |
| RailwayQA | Medium, foot centre used only exact minimum vertices | Two passes include vertices within 0.0001 m. Added perturbed-foot test. |
| RailwayQA | Medium, finite extreme trackbed inputs could overflow derived lengths | Reject nonfinite perimeter or radius. Added extreme input test. |
| RailwayQA, RailwayDocs | Quickstart encoding failure, ambiguous bed order and fixture wording | Restored UTF-8 guide, clarified lateral order and transient test assets. |
| RailwayCore, RailwayTrack | Gauge, depth, effective cant distance, SI and boundaries | Standalone regression and boundary scan passed. |
| RailwayDefinitions | Asset contracts and sampling struct migration | Redirect for legacy sampling, archive tests and Asset Manager type checks. |
| RailwayRendering | Synthetic geometry and gauge reference | Python comparison and standalone checks passed. |
| RailwayEditor | Content Browser has no alignment | Documented synthetic validation context. Recheck against the intended alignment in preview. |
| RailwayPhysics | Separation | No new physics dependency or visual authority over alignment. |

No unresolved Critical or High findings from this review. Manual UI walkthrough remains open.
