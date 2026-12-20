# RailwayRendering — decision register

Status legend:

- **Proposed binding** — the architecture depends on it; Codex implements it as written once the owner approves Build 004.1. Changing it later requires an architecture review.
- **Recommendation** — default for implementation; may be revised by a measured spike in the named sub-build without an architecture review, recorded in BUILDLOG.
- **Open** — needs an owner or data decision by the stated time; the default keeps work unblocked.

No decision is approved yet. Owner approval of the Build 004.1 PR approves the "proposed binding" entries.

## Summary

| ID | Topic | Status | Decision | Needed by |
|---|---|---|---|---|
| RR-D01 | Rendering backend | Proposed binding | core buffers → `FMeshDescription` → transient `UStaticMesh` (fast build) for rails/trackbed; ISM for sleepers/fasteners | 004.2 |
| RR-D02 | Runtime generation vs baking | Proposed binding | runtime-procedural first; baking is an editor export of the same buffers (Build 005+) | 004.2 (interface 004.8) |
| RR-D03 | Nanite | Proposed binding | no Nanite for runtime meshes; Nanite for baked assets and source instance meshes after verification | 004.5 / 004.9 |
| RR-D04 | Rail profile format | Proposed binding | 2D closed CCW outline, right-rail convention, origin at running-surface point, per-vertex hard/soft + region, LOD outlines, CSV/JSON import | 004.3 |
| RR-D05 | Track geometry asset for the preview | Proposed binding | inline existing `FRailwayAlignmentData` + C++ presets; no new geometry asset in Build 004 | 004.2 |
| RR-D06 | Sleeper stationing | Proposed binding | grid on 3D reference distance d, half-open chunk ownership | 004.5 |
| RR-D07 | Rail lateral anchoring | Proposed binding | gauge-anchored placement at depth d_G, width check against e | 004.3 |
| RR-D08 | Chunk system | Proposed binding | station chunks (200 m default), canonical seam side, chunk-local float origins, content hashes | 004.4 |
| RR-D09 | UV system | Proposed binding | u from reference distance with integer per-chunk tile offset; v from perimeter in metres | 004.4 / 004.7 |
| RR-D10 | Collision | Proposed binding | no collision on visual rails/sleepers; optional simplified walkable trackbed; physics never uses meshes | 004.8 |
| RR-D11 | Module structure | Proposed binding | one runtime module `RailwayRendering` with `RenderGeometry/` (engine-free) + `RenderUnreal/`; editor module later | 004.2 |
| RR-D12 | Visual definitions placement | Proposed binding | five Primary Data Assets in RailwayDefinitions; compile + geometric validation in RailwayRendering | 004.3 |
| RR-D13 | Gauge parameter source | Recommendation | derive G, e, d_G from public `EvaluateRail` queries; cross-check with host data; no RailwayTrack API change | 004.2 |
| RR-D14 | Rail material slots | Recommendation | one rail material with UV1 region mask (one draw); per-region slots optional | 004.7 |
| RR-D15 | Asynchronous generation | Proposed binding | core on workers with immutable snapshots; UObject work on game thread, budgeted; generation ids for cancellation | 004.2 (sync) / 004.8 (async) |
| RR-D16 | Preview actor | Proposed binding | `ARailwayTrackPreviewActor` + reusable `URailwayTrackRenderComponent`; transient generated components; deferred/coalesced rebuilds | 004.2 |
| RR-D17 | Sampling | Proposed binding | offset-aware pre-split + measured quarter-point bisection on top of breakpoints | 004.2 |
| RR-D18 | Normals | Proposed binding | analytic cross-section normals from frames | 004.4 |
| RR-D19 | Instancing class | Recommendation | ISM default, HISM selectable | 004.5 |
| RR-D20 | Extension interface | Proposed binding | `IFrameSource` + contributor ranges for turnouts and custom geometry | 004.4 (internal use) |

## Details

### RR-D01 Rendering backend

- **Problem.** Continuous rails/trackbed must be generated at edit time and at runtime, support LOD, work in Shipping and later be bakeable; sleepers/fasteners must be cheap in count.
- **Alternatives.** (a) ProceduralMeshComponent; (b) DynamicMeshComponent; (c) transient UStaticMesh via `BuildFromMeshDescriptions` fast build; (d) only baked static meshes; (e) PCG.
- **Pros/cons.** (a) simple, no LOD, plugin, no ISM/HLOD path. (b) great for editing, heavy memory, single LOD. (c) LOD chain, same component type and code path as baking, Shipping-capable (UE-F1), no Nanite (UE-F2), rebuild per chunk. (d) best runtime quality, no runtime generation, needs editor bake for every change. (e) not deterministic by contract, plugin.
- **Recommendation.** (c) for rails/trackbed, ISM for discrete objects, (b) reserved for RailwayEditor live editing, (d) as an export later.
- **Rationale.** One intermediate (`FMeshDescription`) feeds runtime and bake; LOD is required for thin rails over distance.
- **Impact.** RailwayEditor (Build 005) can add a DMC live preview without changing core; baking (Build 005+) reuses converters.
- **Timing.** Before 004.2 implementation.

### RR-D02 Runtime generation versus baking

- **Problem.** Long routes need HLOD/World Partition/Nanite (editor-built); development needs immediate results.
- **Alternatives.** runtime only; bake only; both with one data path.
- **Recommendation.** Both, runtime first. Chunks are deterministic and keyed, so a baked chunk equals a runtime chunk.
- **Impact.** Bake tooling and chunk actors are Build 005+ and require RailwayTrack O-01 (geometry asset). Build 004 ships no bake tool.
- **Timing.** Interfaces in 004.8.

### RR-D03 Nanite strategy

- **Problem.** Nanite reduces LOD work but runtime fast build does not produce Nanite data (UE-F2).
- **Alternatives.** require Nanite everywhere; never Nanite; Nanite only for editor-built assets.
- **Recommendation.** Nanite only for editor-built assets (sleeper/fastener sources now, baked rails/trackbed after RR-O05). Runtime chunks use classic LODs.
- **Impact.** Profiles must provide LOD outlines; render settings carry LOD screen sizes.
- **Timing.** ISM+Nanite check 004.5; baked-seam spike 004.9.

### RR-D04 Rail profile format

- **Problem.** Profiles from different sources must extrude consistently with correct normals, materials and LOD.
- **Alternatives.** static mesh cross-section asset; spline curve; 2D polygon outline with flags; parametric rail generator.
- **Recommendation.** 2D outline (DATA_DEFINITIONS §3) with explicit conventions and LOD outlines; CSV/JSON import in core; CAD converted externally.
- **Rationale.** Exact, validatable, source-traceable; parametric generators would invent shapes.
- **Impact.** Groove rails (tram) later need an additional groove region but no format change; check rails/blades reuse the format.
- **Timing.** 004.3.

### RR-D05 Track geometry asset for the preview actor

- **Problem.** The preview needs editable alignments; RailwayTrack O-01 (geometry asset) is still open.
- **Alternatives.** new `URailwayTrackGeometryDefinition` now; inline `FRailwayAlignmentData` on the actor; presets only.
- **Recommendation.** Inline existing schema-1 struct plus C++ synthetic presets with "copy preset to inline". No new asset type, no DefaultGame.ini change for geometry.
- **Rationale.** 003.9 reflected data already serializes and converts (`ToDesc`); avoids pre-empting the Build 005 editor's asset design.
- **Impact.** O-01 is decided with RailwayEditor in Build 005 (baked chunks need it).
- **Timing.** 004.2.

### RR-D06 Sleeper stationing

- **Problem.** Spacing basis, determinism and chunk seams.
- **Alternatives.** horizontal station grid; 3D reference distance grid; per-rail length grid; per-chunk local grid.
- **Pros/cons.** Station: drifts from physical spacing on grades (45.9 mm over 290 m on the fixture). Distance: physical along the reference line, global and cheap (≈ 45 ns inverse). Per-rail: rails differ in curves, sleepers must be shared. Per-chunk: seam artefacts.
- **Recommendation.** Global distance grid, anchored per visual range, half-open ownership (MATHEMATICS §8).
- **Impact.** TrackRules ranges restart grids at range starts; turnouts claim ranges and place their own sleepers. Audio may use the engine-free sleeper query for rhythmic effects (presentation); physics must not depend on it.
- **Timing.** 004.5.

### RR-D07 Rail lateral anchoring

- **Problem.** Running surface (e) and gauge (G, d_G) are separate parameters; a profile must be placed without double shifting.
- **Alternatives.** anchor profile origin at ±e/2; anchor gauge face at ±G/2 at depth d_G.
- **Recommendation.** Gauge anchor; warn when 2·w0 ≠ e beyond τ_e.
- **Rationale.** Visible gauge is exact for any profile and inclination; later flangeways/check rails depend on gauge faces. e keeps its RailwayTrack role (cant angle only).
- **Impact.** Profiles must reach depth d_G on the gauge side (validated).
- **Timing.** 004.3.

### RR-D08 Chunk system

- **Problem.** Hundreds of kilometres cannot be generated or resident at once; seams must be invisible; edits must be local.
- **Alternatives.** station chunks; spatial grid cells; per-element chunks.
- **Recommendation.** Station chunks with snapping, spatial AABBs for culling/streaming, hashes for reuse (CHUNKING_AND_STREAMING).
- **Impact.** Baked chunk actors and World Partition later use the same keys.
- **Timing.** 004.4 (chunked from the first production mesh).

### RR-D09 UV system

- **Alternatives.** u from station; u from reference distance; u from per-rail accumulated length; per-chunk local u.
- **Recommendation.** reference distance with integer tile offset; documented stretch ≤ |κ|·|w|.
- **Timing.** 004.4 (u, v), 004.7 (materials).

### RR-D10 Collision

- **Recommendation.** NoCollision on rails/sleepers/fasteners; optional simplified walkable trackbed strip per chunk; RailwayPhysics uses RailwayTrack only.
- **Impact.** RailwayPhysics/Vehicle never depend on RailwayRendering. Pedestrian navigation (later) uses the walkable strip or navmesh modifiers. The walkable strip uses collision profile `RailwayTrackbedWalkable` (blocks Pawn, ignores vehicle and physics-body channels) and stays below the ballast/sleeper top and outside the rail-head region. Vehicle and wheel visuals use RailwayTrack frames and rail reference points, never traces against track meshes or the strip.
- **Timing.** 004.8.

### RR-D11 Module structure

- **Alternatives.** separate engine-free module now; one module with an enforced folder boundary (RailwayTrack D-13 pattern).
- **Recommendation.** one runtime module with `RenderGeometry/` boundary scan; `RailwayRenderingEditor` from 004.3.
- **Timing.** 004.2.

### RR-D12 Visual definitions placement

- **Alternatives.** in RailwayDefinitions; in RailwayRendering.
- **Recommendation.** RailwayDefinitions (discovery, IDs, schema policy already there); geometric validation via RailwayRendering compiler and editor validator to avoid a cycle.
- **Impact.** Requires DefaultGame.ini registration (RR-O03) and an additive field on `URailwayTrackDefinition` (RR-O02).
- **Timing.** 004.3.

### RR-D13 Gauge parameter source

- **Problem.** `FTrackAlignment` has no public gauge getter (003.10 review).
- **Alternatives.** add `GetGaugeParams()` to RailwayTrack; pass host data; derive from public rail queries.
- **Recommendation.** Derive via `EvaluateRail` (three queries, exact by RailwayTrack definition) and cross-check with host data when present. A future RailwayTrack accessor remains a welcome simplification but is not required.
- **Timing.** 004.2.

### RR-D14 Rail material slots

- **Recommendation.** one material slot for rails with region id and perimeter fraction in UV1 (running band polish vs. rust), optional per-region slots via setting. Saves one draw per chunk.
- **Timing.** 004.7.

### RR-D15 Asynchronous generation

- **Recommendation.** 004.2–004.7 synchronous on the game thread with the same pure functions; 004.8 moves core generation to `UE::Tasks` workers with generation ids and per-frame finalization budget. No UObject access off the game thread.
- **Timing.** 004.8.

### RR-D16 Preview actor

- **Recommendation.** API_SPECIFICATION §5: placeable actor, Details-panel configuration, presets, inline data, gauge override, visual selection, debug overlay, Shipping-capable generation at BeginPlay. `OnConstruction` is the single input entry point (input hash excluding transform); generated objects are transient (`Transient, DuplicateTransient, NonTransactional`, `RF_Transient | RF_TextExportTransient | RF_DuplicateTransient`), created and destroyed outside transactions and reconciled after undo (API_SPECIFICATION §4.3, §5). Live preview through `SetPreviewOverride` / `CommitPreview` / `CancelPreview`.
- **Impact.** RailwayEditor reuses `URailwayTrackRenderComponent`.
- **Timing.** 004.2.

### RR-D17 Sampling

- **Recommendation.** MATHEMATICS §4. RailwayTrack `SampleStations` is used for breakpoints, not as the sole error bound (RR-M-SAMPLE-02).
- **Timing.** 004.2.

### RR-D18 Normals

- **Recommendation.** analytic normals (MATHEMATICS §5.2), measured within the first-order twist bound; geometric normals rejected (seam-dependent, costlier).
- **Timing.** 004.4.

### RR-D19 Instancing class

- **Recommendation.** ISM default, HISM selectable; benchmark both in 004.5 (RR-PERF) and record.

### RR-D20 Extension interface for turnouts and custom geometry

- **Recommendation.** `IFrameSource` (batch evaluation with explicit `ETrackSide`) and `IRailwayTrackRenderContributor` with claims keyed by alignment id (API_SPECIFICATION §7); claim boundaries are mandatory stations and chunk cuts; caps, sleeper anchor and UV phase are explicit extrusion inputs. Build 004 implements only the alignment frame source internally; the public contributor interface may be revised in Build 007 before it is exposed.
- **Impact.** Build 007 turnouts add contributors (blades, frogs, check rails, long sleepers, moving parts as separate components) without changing sampling/extrusion/chunking.

## Open questions

| ID | Question | Default until decided | Owner of decision | Needed by |
|---|---|---|---|---|
| RR-O01 | Licensed source for real rail profiles, sleepers and fasteners for the HSB reference (1,000 mm) | synthetic assets only | owner / data | before HSB content, not Build 004 |
| RR-O02 | Add `VisualDefinition` soft reference to existing `URailwayTrackDefinition` | preview actor uses its own visual property | owner | 004.3 |
| RR-O03 | Register five new primary asset types in `Config/DefaultGame.ini` | not registered; assets loaded by direct reference | owner | 004.3 |
| RR-O04 | Default rail inclination and seat pad for synthetic presets | `SYNTH_RailA` visual: β = atan(1/40), t_pad = 5 mm (matches Python reference); other presets β = 0 | owner | 004.3 |
| RR-O05 | Nanite boundary preservation of separately baked chunks | baked mode uses classic LODs | spike | 004.9 |
| RR-O06 | Walkable trackbed collision required in Build 004? | off by default, implemented as option in 004.8 | owner | 004.8 |
| RR-O07 | Track geometry asset (RailwayTrack O-01) for baked chunks | deferred to Build 005 | owner | Build 005 |
| RR-O08 | Optional RailwayTrack read-only gauge/pivot accessor | not needed (RR-D13) | owner / RailwayTrack | any |
| RR-O09 | `FMeshDescription` population off the game thread safe in UE 5.9 | game thread | spike | 004.4 |
| RR-O10 | Tram/street track with groove rails and road surfaces in Build 004? | excluded; format leaves room | owner | after Build 004 |
| RR-O11 | Rail joints and welds: authored as RailwayTrack markers/definitions on d (rendering consumes only) | no joints rendered | owner / RailwayTrack / RailwayPhysics | 004.7 (visual), Build 009 (physics) |
| RR-O12 | Amend RailwayTrack COORDINATE_SYSTEM §7.4 ("rail-head centre line for rendering") to point to gauge-anchored placement (MATHEMATICS §2.4) | RailwayRendering documents the deviation; physics uses `L_rs`/`R_rs` | owner / RailwayTrack | before 004.4 |
| RR-O13 | RailwayTrack regression test pinning breakpoint-only `SampleStations(Sa,Sb,1e300,1e300)` behaviour | RailwayRendering mirrors it in RR-S-CHUNK-04 | owner / RailwayTrack | 004.2 |
| RR-O14 | Separate physical wheel–rail contact profile for Build 009 | visual profile is visual-only | owner / RailwayPhysics | Build 009 |
| RR-O15 | Turnout insertion: split alignments or claim a range of one alignment | contributor claims keyed by alignment id support both | owner / RailwayTrack | Build 006/007 |
| RR-O16 | Owner acceptance of Build 003.10 (FINAL_VALIDATION says acceptance pending) | Build 004.1 is specification only; 004.2 starts after acceptance | owner | 004.2 |
