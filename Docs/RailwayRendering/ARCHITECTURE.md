# RailwayRendering — architecture (Build 004)

Build 004.1 was merged in PR #18. See [004.2 implementation and evidence](BUILD004_02_VALIDATION.md) for the subset implemented so far. Build 004.4 extends this architecture with imported 3D rail meshes (§3a); the extension is a proposal pending owner approval.

## 1. Scope and principles

RailwayRendering produces the **visual** representation of railway track: rails, sleepers, fasteners and trackbed, chunked and level-of-detailed, in the Unreal editor and at runtime. It serves narrow, metre, standard and broad gauge, different rail profiles, sleeper types, fastening systems, ballast and slab trackbeds, track without visible ballast and, later, street track. The first practical consumer is the future HSB simulator (1,000 mm), but no reusable module contains HSB-specific values.

Principles (binding through AGENTS.md and the top-level ARCHITECTURE):

1. **RailwayTrack is the only authority for track geometry.** RailwayRendering consumes immutable `FTrackAlignment` objects through their public queries and never modifies, re-derives or approximates plan, profile, cant or frame geometry. It only combines returned frames with authored 2D cross-sections (MATHEMATICS §2).
2. **Unreal splines are never geometry.** Mesh components are outputs only.
3. **SI and double until the boundary.** Route-local metres in `double`; float32 only relative to chunk origins; centimetres only in the Unreal adapter.
4. **Rendering never feeds physics.** RailwayPhysics depends on RailwayTrack, never on RailwayRendering or render meshes (UNREAL_RENDERING_BACKEND §7).
5. **No cyclic module dependencies.** RailwayDefinitions does not depend on RailwayRendering.
6. **No invented real data.** All built-in profiles, sleepers, fasteners and trackbeds are synthetic and labelled; real data requires provenance.
7. **Determinism.** Same binary and inputs give bit-identical buffers for a given chunk partition, independent of thread count, generation order and partial vs full regeneration. Buffers are chunk-local, so origins and vertex sets depend on the partition; the geometry they describe (positions after restoring origins, sleeper sets) does not, within the stated float tolerances.

## 2. Module responsibilities and dependencies

| Module | Responsibility for track visuals |
|---|---|
| RailwayCore | SI units, conversion helpers, logging infrastructure |
| RailwayDefinitions | visual Primary Data Assets (rail profile, rail mesh from 004.4, sleeper, fastener, trackbed, track visual), field validation, IDs |
| RailwayTrack | alignments, frames, rail reference points, stations/distances, breakpoints, debug drawing |
| **RailwayRendering** (new, runtime) | profile compilation, sampling, extrusion, placement, chunking, UE mesh/instance output, preview actor |
| RailwayRenderingEditor (new, editor, from 004.3) | geometric data validation in the editor, import actions, rail mesh conversion (004.4), later bake tooling |
| RailwayEditor (Build 006) | interactive track laying/editing; drives RailwayRendering through its public API |
| RailwayPhysics (Build 011) | vehicle dynamics on RailwayTrack geometry only |

```mermaid
flowchart LR
    Core[RailwayCore] --> Defs[RailwayDefinitions]
    Core --> Track[RailwayTrack]
    Defs --> Track
    Track --> Render[RailwayRendering]
    Defs --> Render
    Core --> Render
    Render --> RenderEd[RailwayRenderingEditor]
    Render -. public API .-> Editor[RailwayEditor, Build 006]
    Track --> Physics[RailwayPhysics, Build 011]
```

## 3. Rendering pipeline

```
RailwayDefinitions assets ─┐
FRailwayAlignmentData ─────┤ (game thread)
                           ▼
   ToDesc → FTrackAlignmentBuilder::Build → shared_ptr<const FTrackAlignment>      [RailwayTrack]
   CompileTrackVisual → FCompiledTrackVisual (immutable snapshot)                  [RailwayRendering adapter]
                           ▼
   PartitionAlignment → chunks (station ranges, distance ranges, origins, hashes)  [core]
                           ▼  per dirty chunk, per LOD (workers from 004.8)
   Geometry sampling → rail extrusion (R, L mirrored) → trackbed extrusion         [core]
   Sleeper placement → fastener placement                                         [core]
   → FRenderMeshBuffers + FRenderInstance lists
                           ▼  (game thread, budgeted)
   ToMeshDescription → transient UStaticMesh (LOD chain) → UStaticMeshComponent    [adapter]
   ISM per (chunk, asset) ← instance transforms                                  [adapter]
   Material assignment (visual definition slots, UV1 region mask)                [adapter]
                           ▼
   Unreal Engine rendering (classic LODs; Nanite only for editor-built assets)
```

| Stage | Input | Output | Owner of data / lifetime |
|---|---|---|---|
| Alignment build | `FRailwayAlignmentData` or preset | `shared_ptr<const FTrackAlignment>` | render component; replaced on edit, kept alive while jobs run |
| Visual compile | visual definition assets, gauge parameters | `FCompiledTrackVisualPtr`, resolved asset pointers | render component; replaced on asset/setting change |
| Partition | alignment, chunk settings | `FChunkRange[]` | render component, rebuilt per alignment |
| Sampling/extrusion/placement | alignment, snapshot, chunk, LOD | buffers, instances | job-local, moved to game thread, released after upload |
| UE upload | buffers, instances | transient meshes/components | render component (`Transient`), destroyed on rebuild/unload |

## 3a. Rail geometry sources

Owner decision for Build 004.4: rails come from either of two sources that share one rendering infrastructure. Principle: data-driven, no-code content authoring (CUSTOM_RAIL_MESH_AUTHORING §1).

| Shared by both sources | Procedural profile (`ProceduralProfile`, default) | Custom static mesh (`CustomStaticMesh`) |
|---|---|---|
| RailwayTrack alignment and frames, `DeriveGaugeParams`, gauge anchor w0, H_seat, foot centre | `URailwayRailProfileDefinition` → `CompileRailProfile` | `URailwayRailMeshDefinition` (editor conversion from the imported static mesh) → `CompileRailMesh` |
| `PartitionAlignment`, chunk origins, chunk hashes, seams on `ETrackSide::After` | rings at sampler stations | source segments on a global grid along d, cut at sampler and seam stations |
| `SampleRenderStations` (point set from the cross-section) | profile ring points | 8 bounding-box corner points |
| `FRenderMeshBuffers`, `ToMeshDescription`, transient fast-build mesh, materials, LOD selection | analytic normals | inverse-transpose Jacobian normals |
| sleepers, fasteners, trackbed (use w0, H_seat, foot centre) | — | — |
| validation reporting, preview actor, render component | — | — |

```
URailwayTrackVisualDefinition ── RailGeometryMode ──┬─ ProceduralProfile → RailProfile → FCompiledRail (profile)
                                                    └─ CustomStaticMesh  → RailMesh   → FCompiledRail (mesh)
FCompiledTrackVisual { Gauge, Rail (profile) | RailMesh (mesh) — at most one set, Trackbed, Sleepers, Fasteners, Settings, ContentHash }
BuildChunkMesh: shared stations → rail dispatch (extrude rings | deform segments) → trackbed → buffers
```

Rules:

1. The mesh deformation uses the same map as the procedural rings (`C + σ(w0 + u')R + v'U`) and the same frame side, so procedural and mesh rails share gauge, cant, pivot and chunk behaviour (CUSTOM_RAIL_MESH_DEFORMATION §4, §10).
2. Imported meshes are converted in the editor into serialized arrays (RR-D26). The runtime never reads `UStaticMesh` render data or source models.
3. Deformed meshes are runtime meshes: never Nanite (RR-D03), no collision (RR-D10), never used by physics.
4. There is one chunk system. Mesh segments that cross a chunk seam are cut there (RR-D31).
5. Turnouts (Build 009) can use the procedural source through `IFrameSource`. Mesh rails additionally need frame rates (ω) and the distance inverse, which `IFrameSource` does not offer yet; in Build 004 the mesh path uses `FTrackAlignment` directly, and Build 009 extends `IFrameSource` before mesh rails run on turnout curves.
6. Imported rail meshes are visual only: no collision, no physics or vehicle API exposure, never a wheel–rail contact profile (RR-O14). Their origin follows the profile crown convention, so the rendered head meets RailwayTrack's running-surface points (CUSTOM_RAIL_MESH_DEFORMATION §4.3).

## 4. Caching and update mechanisms

- **Caches kept:** compiled visual snapshot (by content hash), chunk partition, per-chunk `FChunkKey` (geometry + visual hash) and its components. No cache of frames or meshes outside resident chunks; RailwayTrack keeps its own immutable caches independent of mesh lifetime (003.10 review).
- **Invalidation:** alignment data edit → new alignment → re-partition → hash compare → regenerate changed chunks only (CHUNKING_AND_STREAMING §5). Visual/settings edit → new snapshot → all chunks' visual hash changes. Explicit `InvalidateStationRange` for editor tools.
- **Triggers:** `OnConstruction` is the single input entry point (input hash excluding the actor transform; `PostEditChangeProperty` only records the change type so drags coalesce as Interactive). Undo, load and duplicate request a full rebuild; `BeginPlay` and explicit `Regenerate` complete the list (API_SPECIFICATION §5). Generated objects are created and destroyed outside transactions and reconciled after undo (API_SPECIFICATION §4.3).

## 5. Threading boundaries

Core functions are pure and reentrant; they run on any thread with caller-owned cursors and outputs. Everything that touches UObjects (asset resolution, mesh objects, components, instances) runs on the game thread. Build 004.2–004.7 run the core synchronously on the game thread; 004.8 moves it to workers. Details: UNREAL_RENDERING_BACKEND §6.

## 6. Error handling

Status codes and reports, no exceptions (RailwayTrack D-11 style). Errors stop the affected output (alignment → everything; profile → rails; single chunk → that chunk, including any non-Ok RailwayTrack query status); warnings (tolerance not met, rail width mismatch below the error threshold, synthetic data) never stop output. A rail width mismatch above the error threshold is the one error that still emits geometry, so the author can see it, but sets the render state to `Error` (MATHEMATICS §2.4). All diagnostics carry station, value, limit and field path; the preview actor shows the first error in its Status field and logs all (MESH_GENERATION §9).

## 7. Editor and runtime behaviour

| Aspect | Editor | Runtime (PIE, Shipping) |
|---|---|---|
| Generation trigger | `OnConstruction` input-hash change (interactive drags coalesced), undo/load/duplicate full rebuild | BeginPlay (preview), streaming (004.8) |
| Debug overlay | `DrawTrackDebug` (non-Shipping) | non-Shipping only |
| Saved data | authored properties only | same |
| Generated meshes | transient, non-transactional, not exported on copy/paste, rebuilt on load | transient, built at BeginPlay/streaming |
| Commandlets (cook, resave, WP builders) | no generation | — |
| Baked assets | later build tooling | loaded like any static mesh |

## 8. Collision and physics separation

Visual meshes have no collision by default. An optional simplified walkable trackbed strip serves players and pedestrians. Wheel–rail geometry and vehicle dynamics use RailwayTrack mathematics, so physics results are independent of tessellation, LOD and chunking. Physics and vehicle visuals use RailwayTrack's running-surface points `L_rs`/`R_rs`, never the rendered rail, and never trace track meshes. Rules for the walkable strip, joints, the contact profile and the shared route-to-world transform: UNREAL_RENDERING_BACKEND §7.

## 9. Preparation for RailwayEditor and turnouts

RailwayEditor drives `URailwayTrackRenderComponent` (live preview overrides, partial invalidation, highlights, visual switching; API_SPECIFICATION §6). Turnouts (Build 009) plug in through `IFrameSource` (any curve with frames can be extruded and instanced) and render contributors that claim station ranges (API_SPECIFICATION §7). Per-range visual definitions (wooden vs concrete sleepers, slab transitions) use the reserved `FTrackVisualRange` list (DATA_DEFINITIONS §8). None of this is implemented in Build 004, but nothing in the core assumes a single unbranched alignment beyond the frame-source abstraction.

## 10. Dependency on Build 003.10

Build 003.10 is merged into master (PR #16 `e896725`, followed by PR #17 documentation). The owner accepted 003.10 during 004.2 preparation and designated PR #18 as binding. The deferred RailwayTrack performance misses are accounted for in PERFORMANCE_STRATEGY §1; no RailwayTrack change is required by Build 004 (RR-D13 avoids a gauge accessor).

## 11. Document map

| Document | Contents |
|---|---|
| [MATHEMATICS.md](MATHEMATICS.md) | normative formulas: placement, gauge anchoring, sampling, normals, winding, UVs, chunk coordinates, sleepers, trackbed |
| [MESH_GENERATION.md](MESH_GENERATION.md) | algorithms, vertex/index layout, LOD, failure handling |
| [DATA_DEFINITIONS.md](DATA_DEFINITIONS.md) | Primary Data Assets, descriptors, import formats, provenance, presets |
| [API_SPECIFICATION.md](API_SPECIFICATION.md) | module layout, C++ core API, Unreal adapter, preview actor, editor/turnout interfaces |
| [UNREAL_RENDERING_BACKEND.md](UNREAL_RENDERING_BACKEND.md) | verified UE 5.9 facts, technology matrix, Nanite, threading, collision |
| [CHUNKING_AND_STREAMING.md](CHUNKING_AND_STREAMING.md) | chunk model, seams, modes, partial regeneration |
| [PERFORMANCE_STRATEGY.md](PERFORMANCE_STRATEGY.md) | inherited RailwayTrack findings, budgets, unmeasured targets, benchmarks |
| [VALIDATION_AND_TESTS.md](VALIDATION_AND_TESTS.md) | test IDs, tolerances, executed RR-M results |
| [IMPLEMENTATION_ROADMAP.md](IMPLEMENTATION_ROADMAP.md) | sub-builds 004.2–004.10 (004.4 expanded) |
| [CUSTOM_RAIL_MESH_DEFORMATION.md](CUSTOM_RAIL_MESH_DEFORMATION.md) | normative mathematics of imported rail mesh deformation (004.4) |
| [CUSTOM_RAIL_MESH_AUTHORING.md](CUSTOM_RAIL_MESH_AUTHORING.md) | rail mesh data asset, authoring contract, editor conversion, validation messages (004.4) |
| [DECISIONS.md](DECISIONS.md) | decisions RR-D01…D35, open questions RR-O01…O24 |
| [REVIEWS/BUILD004_01_REVIEW.md](REVIEWS/BUILD004_01_REVIEW.md) | independent QA and module reviews of this specification |
| [REVIEWS/BUILD004_04A_REVIEW.md](REVIEWS/BUILD004_04A_REVIEW.md) | reviews of the Build 004.4 architecture extension |
| [Reference/](Reference/README.md) | Python prototype and results |
