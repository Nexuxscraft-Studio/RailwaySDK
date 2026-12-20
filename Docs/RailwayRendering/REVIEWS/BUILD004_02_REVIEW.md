# Build 004.2 review register

Base 7421900 (PR #18). Owner confirmed Build 003.10 acceptance during preparation, closing RR-O16. The owner designated the merged specification as binding for this implementation. Track performance follow-up remains deferred.

| Reviewer | Severity | Observation and disposition |
|---|---|---|
| RailwayQA, independent static review | Medium | A coarser result could show Ready without a warning. The actor now appends ToleranceNotMet and the standalone suite forces a depth limit. |
| RailwayQA | Medium | Explicit Regenerate masked initial placement. The spawn fixture now ticks first and checks generation 1. |
| RailwayQA | Low | Replaced fixed PIE delay with a bounded wait for BeginPlay. |
| RailwayTrack | Medium, known limitation | A single local float mesh can lose precision far from its origin. Collapsed or inverted triangles fail the build. Production partitioning belongs to 004.4. RR-O13 checked against SampleStations and exact fixture breakpoints. |
| RailwayRendering | Medium | Shipping FStaticMaterial constructor differs. Use two arguments. |
| RailwayRendering | Low | The adapter requests PositionScale 100 per MATHEMATICS §7. Default standalone buffers use metres. |
| RailwayCore | Medium | For e very close to G the fallback width may move the running centres. Report RailWidthMismatch and keep diagnostic geometry with Error state. RailwayTrack already rejects e ≤ G. Added a case with e − G = 5e-10 m. |
| RailwayEditor | Low | Keep generated parts outside transactions and defer changes during undo. Reconcile tagged parts and validate reload in an isolated map. |
| RailwayDefinitions | Low | GradeAndCant omitted from API enum table. Included per DATA_DEFINITIONS §10. No definitions or asset changes. |
| RailwayDocs | Documentation | German quickstart checked against actor properties. |

No Critical or High findings in the independent static review. Static checks do not establish editor or GPU behavior. See [validation](../BUILD004_02_VALIDATION.md).
