# RailwayRendering — decision register

Status legend:

- **Proposed binding** — the architecture depends on it; Codex implements it as written once the owner approves Build 004.1. Changing it later requires an architecture review.
- **Recommendation** — default for implementation; may be revised by a measured spike in the named sub-build without an architecture review, recorded in BUILDLOG.
- **Open** — needs an owner or data decision by the stated time; the default keeps work unblocked.

No decision is approved yet. Owner approval of the Build 004.1 PR approves the "proposed binding" entries. Entries RR-D21…RR-D35 belong to the Build 004.4 architecture extension (PR "Build 004.4 — Architecture Extension for Custom Rail Mesh Deformation") and are approved only with that PR; those marked "owner approval" change a data contract, the project format or a public interface (AGENTS.md).

## Summary

| ID | Topic | Status | Decision | Needed by |
|---|---|---|---|---|
| RR-D01 | Rendering backend | Proposed binding | core buffers → `FMeshDescription` → transient `UStaticMesh` (fast build) for rails/trackbed; ISM for sleepers/fasteners | 004.2 |
| RR-D02 | Runtime generation vs baking | Proposed binding | runtime-procedural first; baking is an editor export of the same buffers (later build) | 004.2 (interface 004.8) |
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
| RR-D21 | Rail mesh data asset structure (004.4 extension) | Proposed binding, owner approval | separate `URailwayRailMeshDefinition` + geometry mode in the visual definition; no base-class reparenting | 004.4 |
| RR-D22 | Visual definition fields | Proposed binding, owner approval (RR-O18) | additive `RailGeometryMode` (default procedural), `RailMesh`, `RailMeshMaterials`; schema stays 1 | 004.4 |
| RR-D23 | Mesh definition contents | Proposed binding, owner approval (RR-O24) | editor-only source reference; signed axes, units, crown reference point, gauge anchor, repeat/UV/normal modes; bulk-serialized float32 compiled data per LOD with seam flags, format/converter versions, hashes | 004.4 |
| RR-D24 | Repetition parameter | Proposed binding | global segment grid on 3D reference distance d, canonical boundary doubles | 004.4 |
| RR-D25 | Repetition strategies | Proposed binding | `ExactClip` (default) and `StretchToFit` (default limit 5 %, validated maximum 50 %) in 004.4; variants and start/end meshes later | 004.4 |
| RR-D26 | Source mesh access | Proposed binding | editor conversion from `FMeshDescription` into serialized data (Variant B); no runtime `UStaticMesh` read | 004.4 |
| RR-D27 | Deformation map | Proposed binding | `F = C + σ(w0 + u')R + v'U` at `s(d)`, identical to the procedural ring formula; exact per vertex | 004.4 |
| RR-D28 | Subdivision | Proposed binding | runtime slab cuts on original edges at sampler stations (sampled with 0.9·ε reserve for diagonal edges); no editor pre-slicing; bbox-corner station point set | 004.4 |
| RR-D29 | Mesh normals and tangents | Proposed binding | inverse-transpose Jacobian (default), pushed-forward tangents, computed binormal sign; frame rotation optional | 004.4 |
| RR-D30 | Seam contract | Proposed binding | validated start/end loops, end loop canonicalized to start loop at conversion | 004.4 |
| RR-D31 | Chunking for meshes | Proposed binding | the existing station chunks only; seam planes at `D_c` with exact `S_c` | 004.4 |
| RR-D32 | Mesh UVs | Recommendation | `Imported` (integer tile span, per-chunk integer offset) default, `TrackDistance` optional | 004.4 / 004.7 |
| RR-D33 | Mesh output path | Proposed binding, API extension (RR-O19) | same `FRenderMeshBuffers` → `ToMeshDescription` → transient fast-build mesh, no Nanite; buffers gain optional UV3 and colours (UV2 stays the editor highlight channel); `FCompiledTrackVisual` gets a second optional `RailMesh`, mutually exclusive with `Rail` | 004.4 |
| RR-D34 | Mesh caps | Recommendation | auto caps from boundary or cut loop; warning without cap for multi-loop sections | 004.4 |
| RR-D35 | Mesh budgets and failure scope | Proposed binding | per-segment, per-plane and per-chunk limits; deformation errors stop only the affected chunk | 004.4 |

## Details

### RR-D01 Rendering backend

- **Problem.** Continuous rails/trackbed must be generated at edit time and at runtime, support LOD, work in Shipping and later be bakeable; sleepers/fasteners must be cheap in count.
- **Alternatives.** (a) ProceduralMeshComponent; (b) DynamicMeshComponent; (c) transient UStaticMesh via `BuildFromMeshDescriptions` fast build; (d) only baked static meshes; (e) PCG.
- **Pros/cons.** (a) simple, no LOD, plugin, no ISM/HLOD path. (b) great for editing, heavy memory, single LOD. (c) LOD chain, same component type and code path as baking, Shipping-capable (UE-F1), no Nanite (UE-F2), rebuild per chunk. (d) best runtime quality, no runtime generation, needs editor bake for every change. (e) not deterministic by contract, plugin.
- **Recommendation.** (c) for rails/trackbed, ISM for discrete objects, (b) reserved for RailwayEditor live editing, (d) as an export later.
- **Rationale.** One intermediate (`FMeshDescription`) feeds runtime and bake; LOD is required for thin rails over distance.
- **Impact.** RailwayEditor (Build 006) can add a DMC live preview without changing core; baking (later build) reuses converters.
- **Timing.** Before 004.2 implementation.

### RR-D02 Runtime generation versus baking

- **Problem.** Long routes need HLOD/World Partition/Nanite (editor-built); development needs immediate results.
- **Alternatives.** runtime only; bake only; both with one data path.
- **Recommendation.** Both, runtime first. Chunks are deterministic and keyed, so a baked chunk equals a runtime chunk.
- **Impact.** Bake tooling and chunk actors come in a later build and require RailwayTrack O-01 (geometry asset). Build 004 ships no bake tool.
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
- **Rationale.** 003.9 reflected data already serializes and converts (`ToDesc`); avoids pre-empting the asset design of the editor (Build 006).
- **Impact.** O-01 is decided with RailwayEditor in Build 006 (ED-O03) (baked chunks need it).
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

- **Recommendation.** `IFrameSource` (batch evaluation with explicit `ETrackSide`) and `IRailwayTrackRenderContributor` with claims keyed by alignment id (API_SPECIFICATION §7); claim boundaries are mandatory stations and chunk cuts; caps, sleeper anchor and UV phase are explicit extrusion inputs. Build 004 implements only the alignment frame source internally; the public contributor interface may be revised in Build 009 before it is exposed.
- **Impact.** Build 009 turnouts add contributors (blades, frogs, check rails, long sleepers, moving parts as separate components) without changing sampling/extrusion/chunking.

### RR-D21 Rail mesh data asset structure

- **Problem.** Build 004.4 must support procedural profiles and imported 3D rail segments in the same infrastructure, without breaking existing assets.
- **Options.** Extend the profile class; separate mesh definition plus a mode in the visual; abstract base class; inline union struct in the visual.
- **Decision.** Separate `URailwayRailMeshDefinition` (CUSTOM_RAIL_MESH_AUTHORING §2.1 matrix). Reparenting the profile class would change its primary asset type (Build 002 rule) and break asset IDs.
- **Owner approval.** New primary asset type (RR-O17).

### RR-D22 Visual definition fields

- **Decision.** `RailGeometryMode` (`ProceduralProfile` default), `RailMesh`, `RailMeshMaterials` added to `URailwayTrackVisualDefinition`; existing assets load unchanged; `RailProfile` ignored but kept in mesh mode.
- **Owner approval.** Public data contract change (RR-O18).

### RR-D23 Mesh definition contents

- **Decision.** CUSTOM_RAIL_MESH_AUTHORING §2.3. The source mesh reference is an editor-only property; runtime reads only compiled data (bulk-serialized, `CompiledFormatVersion`). Conversion is explicit, never implicit (load, cook, validation). Fields are split into Conversion (hashed, need Convert) and Deformation (live). The mesh origin follows the profile crown convention.
- **Owner approval.** The class is a new versioned data contract at `SchemaVersion = 1` (RR-O24). Visual-only rule and separation from the Build 011 contact profile: RR-O14.

### RR-D24 Repetition parameter

- **Decision.** Global grid `d_k = d_A + k·L_e` on the 3D reference distance; segment ends evaluated with the boundary double `d_{k+1}` (CUSTOM_RAIL_MESH_DEFORMATION §3.2). Station grid rejected (grade drift), per-rail length rejected (breaks chunk independence, differs between rails).
- **Consequence.** Inner/outer rail stretch `|κ|·|w|`, same bound as RR-D09 (RR-O22).

### RR-D25 Repetition strategies

- **Decision.** `ExactClip` (default) and `StretchToFit` (`|λ − 1| ≤ MaxSegmentStretchRatio`, default 0.05, validated maximum 0.5; `n = floor(x + 0.5)`; evaluated per visual range) are mandatory in 004.4. Variable segment sequences and dedicated start/end meshes are deferred; the data format leaves room.

### RR-D26 Source mesh access

- **Decision.** Variant B. Variant A (runtime `FStaticMeshLODResources`) depends on `bAllowCPUAccess`, Nanite fallback data, precision settings and LOD streaming (UE-F12…F16); Variant C (runtime `FMeshDescription`) is impossible in cooked builds.

### RR-D27 Deformation map

- **Decision.** CUSTOM_RAIL_MESH_DEFORMATION §4: one exact frame evaluation per vertex station, same arithmetic order as the procedural extruder; inclination, gauge anchor, mirror and cant each applied once. Prototype: bit-identical to the procedural extrusion for a profile prism (RR-M-CM-EQ-01).

### RR-D28 Subdivision

- **Decision.** Runtime slab decomposition of original triangles between cut planes from `SampleRenderStations` (bounding-box corner point set, error bound for constant-(w, z) paths in CUSTOM_RAIL_MESH_DEFORMATION §6.1, sampler tolerance 0.9·ε as reserve for diagonal edges, measured 1.009 mm without and 0.917 mm with the reserve at ε = 1 mm); snapping to source slices, also for caps; no editor pre-slicing (curvature-dependent, impossible for runtime-procedural tracks).

### RR-D29 Mesh normals and tangents

- **Decision.** `N = normalize(J⁻ᵀ n)` via cross products divided by det J; tangents pushed forward with J and orthogonalized; binormal sign computed (flips on the mirrored rail). Frame rotation deviates up to 0.057° (Centerline) / 0.108° (LowRail) on a non-prismatic mesh (RR-M-CM-NORM-02) and is optional only. Runtime MikkTSpace recomputation rejected (seam- and tessellation-dependent).

### RR-D30 Seam contract

- **Decision.** CUSTOM_RAIL_MESH_DEFORMATION §8. Non-repeatable meshes are rejected for rails in 004.4.

### RR-D31 Chunking for meshes

- **Decision.** No separate mesh chunk system. Segments crossing a chunk seam are cut at `D_c` in both chunks with the exact station `S_c`; crossings only on original edges make seam vertices bit-identical (RR-M-CM-SEAM-01).

### RR-D32 Mesh UVs

- **Recommendation.** `Imported` default with per-chunk integer segment offset; `TrackDistance` for procedural-like texturing; full-precision UVs.

### RR-D33 Mesh output path

- **Decision.** Mesh rails write into the same `FRenderMeshBuffers` as procedural rails (one buffer per chunk and LOD together with the trackbed) and use the existing `ToMeshDescription` → transient fast-build `UStaticMesh` path. No Nanite for deformed meshes. `FRenderMeshBuffers` gains optional `UV3` and `Colors` (empty for procedural output, so existing buffers and hashes are unchanged; trackbed vertices in a mesh-rail buffer get zero UV3 and white colour). Imported channels map to UV0, UV1, UV3; UV2 remains the editor highlight channel. `FCompiledTrackVisual` keeps `std::optional<FCompiledRail> Rail` and adds `std::optional<FCompiledRailMesh> RailMesh`; `CompileTrackVisual` guarantees at most one is set (tested).
- **Owner approval.** Public C++ interface change (RR-O19).

### RR-D34 Mesh caps

- **Recommendation.** Caps on the first and last chunk from the boundary or clip loop (ear clip plus centroid fan for collinear loop points); `CapUnavailable` warning otherwise.

### RR-D35 Mesh budgets and failure scope

- **Decision.** Core constants in 004.4 (not asset or settings fields): `MaxSourceVerticesPerSegment` 65,536 and `MaxSourceVertexDensity` 20,000 per metre (conversion errors), segment length 0.05–50 m, cut planes per segment piece `max(64, ceil(16·L_s/m))` with uniform dropping (warning `ToleranceNotMet`), existing `MaxVerticesPerChunk` 500,000 with deterministic split predicted from breakpoint curvature (stop at 25 m or depth 4), `MaxSegmentsPerChunk` 20,000. `InvertedDeformation`/`DeformationNearSingular`/`VertexBudgetExceeded` stop the affected chunk only.

## Owner approvals for Build 004.3 (2026-12-20)

- RR-O02 approved. The optional TrackDefinition.VisualDefinition is overridden by the preview actor's Visual.
- RR-O03 approved. The host scans all five visual types under /Game/Railway.
- RR-O04 approved. SYNTH_TrackVisualA uses atan(1/40) radians and 0.005 m pad thickness. Unassigned previews keep the legacy boxes.
- DataValidation approved exclusively for editor validation in RailwayRenderingEditor.

## Open questions

| ID | Question | Default until decided | Owner of decision | Needed by |
|---|---|---|---|---|
| RR-O01 | Licensed source for real rail profiles, sleepers and fasteners for the HSB reference (1,000 mm) | synthetic assets only | owner / data | before HSB content, not Build 004 |
| RR-O05 | Nanite boundary preservation of separately baked chunks | baked mode uses classic LODs | spike | 004.9 |
| RR-O06 | Walkable trackbed collision required in Build 004? | off by default, implemented as option in 004.8 | owner | 004.8 |
| RR-O07 | Track geometry asset (RailwayTrack O-01) for baked chunks | own asset approved in principle (ED-O03), built in 006.7; baked chunks stay deferred | owner | Build 006 |
| RR-O08 | Optional RailwayTrack read-only gauge/pivot accessor | not needed (RR-D13); mesh rails infer the pivot from public data (CUSTOM_RAIL_MESH_DEFORMATION §5.2), an accessor would simplify it. RailwayPhysics/Vehicle must not use the RailwayRendering helpers; they need host data or this accessor | owner / RailwayTrack | before Build 011 |
| RR-O09 | `FMeshDescription` population off the game thread safe in UE 5.9 | game thread | spike | 004.4 |
| RR-O10 | Tram/street track with groove rails and road surfaces in Build 004? | excluded; format leaves room | owner | after Build 004 |
| RR-O11 | Rail joints and welds: authored as RailwayTrack markers/definitions on d (rendering consumes only). Each marker needs a rail side (Left/Right/Both) and RailwayTrack documents the mapping from d to per-rail arc length, shared by rendering, audio and physics. Mesh segment boundaries are never joints (CUSTOM_RAIL_MESH_DEFORMATION §3.1) | no joints rendered | owner / RailwayTrack / RailwayPhysics | 004.7 (visual), Build 011 (physics) |
| RR-O12 | **Approved (004.4)** Amend RailwayTrack COORDINATE_SYSTEM §7.4 ("rail-head centre line for rendering") to point to gauge-anchored placement (MATHEMATICS §2.4) | RailwayRendering documents the deviation; physics uses `L_rs`/`R_rs`. Mesh rails use the same crown reference point as profiles (no third convention). Resolved by owner approval for 004.4 | owner / RailwayTrack | before 004.4 implementation |
| RR-O13 | RailwayTrack regression test pinning breakpoint-only `SampleStations(Sa,Sb,1e300,1e300)` behaviour | RailwayRendering mirrors it in RR-S-CHUNK-04 | owner / RailwayTrack | 004.2 |
| RR-O14 | Separate physical wheel–rail contact profile for Build 011 | visual profile is visual-only | owner / RailwayPhysics | Build 011 |
| RR-O15 | Turnout insertion: split alignments or claim a range of one alignment | contributor claims keyed by alignment id support both | owner / RailwayTrack | Build 008/009 |
| RR-O16 | Closed during 004.2 preparation. Owner confirmed acceptance of 003.10 | Build 004.1 is specification only; 004.2 starts after acceptance | owner | 004.2 |
| RR-O17 | **Approved (004.4)** Register `RailwayRailMeshDefinition` as a primary asset type in `Config/DefaultGame.ini` under `/Game/Railway` (project format) | not registered; tests use transient objects | owner | 004.4 |
| RR-O18 | **Approved (004.4)** Approve the additive `URailwayTrackVisualDefinition` fields of RR-D22 (data contract) | procedural only | owner | 004.4 |
| RR-O19 | **Approved (004.4)** Approve the public interface extensions: `FRenderMeshBuffers` optional `UV3`/`Colors`; `FCompiledTrackVisual::RailMesh` (second optional, exclusive); `FRailMeshDesc`/`FCompiledRailMesh`/`FRailMeshRepeatPlan`; `CompileRailMesh`, `PlanRailMeshRepeat`; `ERenderStatus::RailMeshInvalid` and the appended `ERenderIssueCode` values (CUSTOM_RAIL_MESH_AUTHORING §6); editor `URailwayRailMeshConversionLibrary` (`ConvertRailMesh`, `DetectReferencePoint`, `GetConversionState`); preview actor debug toggles; render component property-change subscription | no mesh rails | owner | 004.4 |
| RR-O20 | **Approved (004.4)** Approve the expanded 004.4 scope "Production Rail Mesh Generation, Custom Static Mesh Deformation & Shared Chunking" and its internal steps (IMPLEMENTATION_ROADMAP) | 004.4 procedural only | owner | before 004.4 implementation |
| RR-O21 | **Approved (004.4)** Location of cooked synthetic test content for the packaged custom-mesh test (host `/Game/Railway/Test`, separate test plugin, or generated) — the plugin has `CanContainContent: false` | packaged custom-mesh test NOT RUN | owner | 004.4 (test), 004.9 (Shipping) |
| RR-O22 | **Approved (004.4)** Accept the inner/outer rail longitudinal stretch `|κ|·|w|` of mesh rails (no per-rail length mode in Build 004). Discrete features stay aligned with sleepers only if L_s and the phase match the sleeper grid; segment boundaries are never joints | accepted as documented limitation | owner | 004.4 |
| RR-O23 | **Approved (004.4)** Mesh rail LODs: only artist-provided source LODs, or also automatic reduction at conversion | source LODs only, from 004.7 | owner | 004.7 |
| RR-O24 | **Approved (004.4)** Approve `URailwayRailMeshDefinition` (RR-D23) as a new versioned data contract (field set, categories, compiled-data format and `CompiledFormatVersion`) | not created | owner | 004.4 |


### Build 004.4 owner resolution

The owner approved RR-O12 and RR-O17 through RR-O24 for one PR in five steps. The approvals supersede the fallback column above. Test assets live under `/Game/Railway/Test` only in the isolated test copy. Longitudinal stretch is accepted. Starting in 004.7 only supplied LODs are planned. No additional Blueprint API is included.
