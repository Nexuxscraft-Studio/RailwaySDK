# Build 004.1 — review register

Status: reviews of the Build 004.1 RailwayRendering specification, all read-only, run by four project agents on branch `feature/build004-01-rendering-architecture` before the Draft PR. Findings are summarized here. Disposition values:

- **Fixed:** the specification was changed in this build.
- **Recorded:** turned into an open question, a decision, or a test that a later sub-build implements.
- **Accepted:** no change needed, or the finding confirms the current text.

| Review | Agent | Critical | High | Medium | Low | Verdict given |
|---|---|---|---|---|---|---|
| Independent QA | RailwayQA | 0 | 3 | 8 | 12 | GO WITH CONDITIONS (H1–H3, M1–M3) |
| RailwayTrack interface | RailwayTrack | 0 | 1 | 5 | 8 | no RailwayTrack API change needed if H1 is fixed |
| RailwayEditor / UE editor integration | RailwayEditor | 0 | 4 | 9 | 9 | fix H1–H4 before approval |
| RailwayPhysics interface | RailwayPhysics | 0 | 0 | 4 | 5 | no blockers |

No Critical findings. Every High finding was fixed in the specification. All Medium and Low findings were fixed or recorded. No finding required a RailwayTrack API change.

Executed evidence for the reviews:

- Reviewers read the RailwayTrack headers and sources and the UE 5.9.0 engine sources (engine-relative paths cited in the documents).
- The RailwayTrack reviewer measured gauge-recovery rounding with a scratch script (not committed).
- After the fixes, the Python reference was rerun: 35 checks, all pass.
- No reviewer compiled or ran C++ or Unreal: NOT RUN.

## RailwayQA

| ID | Sev. | Finding | Disposition |
|---|---|---|---|
| QA-H1 | High | Unreal stores UVs as half floats by default (`bUseFullPrecisionUVs = false`). At u ≈ 100–200 that causes swimming and seam jumps. | Fixed: MATHEMATICS §6 (mandatory full precision), UNREAL_RENDERING_BACKEND UE-F9 and §4, MESH_GENERATION §8 memory, test RR-UE-MESHDESC-02 |
| QA-H2 | High | `HashAlignmentRange` hashes private descriptors, which would leave stale chunks after interior edits. | Fixed: API §3.7 and CHUNKING §5 now hash public Before/After frames at every breakpoint; test RR-S-HASH-01 |
| QA-H3 | High | Undefined types. `FRailwayTrackRenderSettings` placement could create a module cycle. | Fixed: API §3.2a defines all types; `FRailwayTrackRenderSettings` is a RailwayDefinitions USTRUCT; `SyntheticGaugeRatio` replaced by an explicit gauge override rule (API §5) |
| QA-M1 | Med | Breakpoint extraction is ambiguous; the host-list alternative is not exact. | Fixed: MATHEMATICS §4.2 (breakpoint-only `SampleStations`, host-list derivation forbidden, RENDERING_INTEGRATION reconciled); RR-O13, RR-S-CHUNK-04 |
| QA-M2 | Med | β contradiction in the synthetic fixture. | Fixed: `SYNTH_RailA` visual pinned to β = atan(1/40), t_pad = 5 mm (DATA_DEFINITIONS §7, RR-O04) |
| QA-M3 | Med | Two different "J1" fixtures. | Fixed: Python fixture renamed SYNTH-R60 and added as preset `SynthR60`; tests reassigned |
| QA-M4 | Med | `IFrameSource` lacks a side parameter and batch evaluation; `FRenderFrame` undefined. | Fixed: API §7, §3.2a; RR-D20 |
| QA-M5 | Med | Fastener foot centre undefined. | Fixed: MATHEMATICS §2.4 |
| QA-M6 | Med | Unclear where synthetic meshes come from (plugin cannot contain content). | Fixed: DATA_DEFINITIONS §10 (transient C++-built meshes or engine BasicShapes) |
| QA-M7 | Med | No chunk-partition tests; tie rule missing. | Fixed: tie rule in MATHEMATICS §9; RR-M-CHUNK-01/02 executed; RR-S-CHUNK-01..04 |
| QA-M8 | Med | BUILDLOG entry and review file missing. | Fixed: this file and BUILDLOG |
| QA-L1 | Low | Normal bound omits the LowRail terms. | Fixed: MATHEMATICS §5.2; RR-S-MESH-03 |
| QA-L2 | Low | Cap tangent and binormal hard-coded. | Fixed: prototype computes them; MATHEMATICS §5.3 |
| QA-L3 | Low | Mixed-anchor trackbed normals wrong by up to φ. | Fixed: 3D edge normals (MATHEMATICS §5.3) |
| QA-L4 | Low | Principle 7 overclaims chunk independence. | Fixed: ARCHITECTURE principle 7 |
| QA-L5 | Low | Double rounding of float→cm; TargetLength vs bound. | Fixed: single rounding with `PositionScale`, extent ≤ 512 m (MATHEMATICS §7) |
| QA-L6 | Low | Fast build hard-codes ScreenSize and keeps a CPU copy. | Fixed: UE-F10, backend §4, PERFORMANCE §2, PT-09 |
| QA-L7 | Low | DataValidation is a plugin (uplugin change). | Fixed: UE-F11, DATA_DEFINITIONS §1, API §6 (owner approval in 004.3) |
| QA-L8 | Low | Editor tick needs `ShouldTickIfViewportsOnly`. | Fixed: API §5 |
| QA-L9 | Low | Several Python checks pass by construction. | Fixed: PLACE-01 now independent, SEAM-01 covers both rails and the bed, SLEEPER-01 wording; remaining by-construction checks documented in VALIDATION §3 |
| QA-L10 | Low | Pre-split ignores cant rate; "relative" should be "absolute". | Fixed: MATHEMATICS §4.2, §6 |
| QA-L11 | Low | 004.5 and 004.6 not file-disjoint; editor features in 004.8; `MaxVerticesPerChunk` split identity undefined. | Fixed: roadmap overlap note, MESH §8 split rule. Recorded: highlight and preview remain 004.8 contracts so Build 005 does not reshape the component |
| QA-L12 | Low | Sleeper seed, fastener offsets and rotation, AnchorOffset units, RR-S-LOD-01, RR-S-GAUGE tolerance. | Fixed: MATHEMATICS §8, VALIDATION §4 |

## RailwayTrack

| ID | Sev. | Finding | Disposition |
|---|---|---|---|
| T-H1 | High | Chunk change detection incomplete (same issue as QA-H2). | Fixed (see QA-H2) |
| T-M1 | Med | Breakpoint source ambiguous (same issue as QA-M1). | Fixed; regression test offered by RailwayTrack recorded as RR-O13 |
| T-M2 | Med | Track status handling unspecified. | Fixed: Reject policy; any non-Ok status, including Clamped and NotConverged, is a `TrackStatus` error (MATHEMATICS §8.1); RR-S-STATUS-01 |
| T-M3 | Med | Grade-break kinks not handled. | Fixed: mitre-ring rule (MATHEMATICS §4.2); RR-S-MESH-07 |
| T-M4 | Med | `GaugeSourceMismatch` tolerance too tight far from origin (2.06e-9 m at 9.9e6 m). | Fixed: 1e-9 m + 8·ulp (MATHEMATICS §2.4); RR-S-GAUGE-01 far-origin case |
| T-M5 | Med | Turnout and network hooks under-specified. | Fixed: side and batch parameters, claims keyed by alignment, claim boundaries as cuts, `bCapStart`/`bCapEnd`, explicit anchor and UV phase (API §7). Recorded: RR-O15 (split vs claim) |
| T-L1 | Low | `DeriveGaugeParams` must use the After frame's Origin and Basis. | Fixed: MATHEMATICS §2.4 |
| T-L2 | Low | `MakeTrackBasis(Heading, Pitch, 0)` as an alternative. | Fixed: noted as implementation option (MATHEMATICS §2.2) |
| T-L3 | Low | Level datum depends on pivot; clearance check. | Fixed: `TrackbedClearance` (MATHEMATICS §10); RR-S-BED-04 |
| T-L4 | Low | RR-M-SEAM-01 tautological in Python. | Accepted: documented; RR-S-SEAM-01 in Development and Shipping is the real proof |
| T-L5 | Low | Sleeper k enumeration, containment, inverse tolerance. | Fixed: MATHEMATICS §8.1 |
| T-L6 | Low | Frame budget below random-order median and clothoid P99. | Recorded: re-measure in 004.10 (PERFORMANCE §1) |
| T-L7 | Low | Gauge override must rewrite the data before the build; `SyntheticGaugeRatio` undefined. | Fixed: API §5 |
| T-L8 | Low | Snap tie rule; pre-split limitations. | Fixed: MATHEMATICS §4.2, §9 |

## RailwayEditor

| ID | Sev. | Finding | Disposition |
|---|---|---|---|
| E-H1 | High | Transient properties are still recorded in undo; "excluded from undo buffers" was false. | Fixed: `NonTransactional`, create/destroy outside transactions, reconcile after undo (API §4.3, §5); RR-UE-ACTOR-02 |
| E-H2 | High | Copy/paste exports generated objects. | Fixed: `RF_TextExportTransient` and related flags, mesh outer rule (API §4.3); RR-UE-ACTOR-03 |
| E-H3 | High | Event table conflicts with `AActor::PostEditChangeProperty` always rerunning construction. | Fixed: single entry point in `OnConstruction`, input hash without transform, precedence table, no components in OnConstruction (API §5); PT-10 |
| E-H4 | High | Interactive track-laying contract too thin. | Fixed: `SetPreviewOverride(Temp, FRailwayPreviewOptions)`, `CommitPreview`, `CancelPreview` (API §4.3, §6); RR-UE-ACTOR-05 |
| E-M1 | Med | Deferred tick mechanism unspecified. | Fixed: component tick rules, actor `ShouldTickIfViewportsOnly` |
| E-M2 | Med | Commandlet, navigation, HLOD, mobility side effects. | Fixed: API §4.3, backend §2; RR-UE-ACTOR-06 |
| E-M3 | Med | DataValidation plugin dependency; `IsDataValid` wording. | Fixed: DATA_DEFINITIONS §1, API §6 |
| E-M4 | Med | Per-tick debug drawing does not scale. | Fixed: cached stations, selected-only option (API §5) |
| E-M5 | Med | Component not self-sufficient; raw pointer to source data. | Fixed: `IRailwayRenderSource` pull contract, copied source data, `NotifySourceChanged` (API §4.3) |
| E-M6 | Med | Editor query hooks missing. | Fixed: API §4.3 query hooks and delegates |
| E-M7 | Med | Highlight and contributor hooks under-specified. | Fixed: UV2 distance plus custom primitive data, per-instance custom data, Add/Remove/InvalidateContributor, claims keyed by alignment |
| E-M8 | Med | Inline alignment data invalid by default. | Fixed: GUID and default handling, `CopyPresetToInline` rules (API §5) |
| E-M9 | Med | Synchronous rebuild cost; in-place rebuild stalls. | Fixed: dirty-chunk and time-budget limit, new mesh objects per rebuild (API §4.3, §5) |
| E-L1 | Low | `ForceActorNonSpatiallyLoaded` override. | Fixed: API §5 |
| E-L2 | Low | PIE duplicate plus BeginPlay double request. | Fixed: generation-id dedup, `RF_DuplicateTransient` |
| E-L3 | Low | Actor not clickable in Error state. | Fixed: editor billboard |
| E-L4 | Low | Scale gizmo puts the actor into Error. | Fixed: warn and reset; transform changes only trigger a validity check |
| E-L5 | Low | `bAutoRegenerate` scope. | Fixed: gates property edits only |
| E-L6 | Low | Packed Level Actor / Merge Actors. | Fixed: documented unsupported |
| E-L7 | Low | Synchronous asset loading hitch. | Recorded: async loading in 004.8 |
| E-L8 | Low | Units in Details. | Fixed: `Units` meta; customization optional 004.9 |
| E-L9 | Low | Undefined UE types; `WITH_EDITOR` guards. | Fixed: API §3.2a, §5 |

## RailwayPhysics

| ID | Sev. | Finding | Disposition |
|---|---|---|---|
| P-M1 | Med | Rendered rail-head line differs from COORDINATE_SYSTEM §7.4 wording. | Fixed: deliberate deviation documented, physics uses `L_rs`/`R_rs` (MATHEMATICS §2.4). Recorded: RR-O12 |
| P-M2 | Med | Large rail-width mismatch gives no hard signal. | Fixed: error threshold max(10 mm, 1 % e) (MATHEMATICS §2.4); RR-S-PLACE-04 |
| P-M3 | Med | Rail joints have no owner. | Recorded: RR-O11 (RailwayTrack-owned data on d); reserved field noted in DATA_DEFINITIONS §1 |
| P-M4 | Med | Walkable strip could interfere with vehicles. | Fixed: `RailwayTrackbedWalkable` profile, height and rail-head exclusion (backend §7); RR-UE-COLL-01 |
| P-L1 | Low | Vehicle visuals must not trace track meshes. | Fixed: backend §7, RR-D10, ARCHITECTURE §8 |
| P-L2 | Low | "Height error" is really lateral. | Fixed: MATHEMATICS §2.4 |
| P-L3 | Low | Visual profile is not the physical contact profile. | Fixed: backend §7. Recorded: RR-O14 |
| P-L4 | Low | Sleeper query for audio, not for physics. | Fixed: backend §7, RR-D06 |
| P-L5 | Low | Single route-to-world source. | Fixed: backend §7 |
