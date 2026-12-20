# RailwayRendering — Build 004 implementation roadmap

Status: Build 004.1 proposal for owner approval. Each sub-build is one feature branch `feature/build004-NN-<topic>` from the latest master, one draft PR, RailwayQA review, BUILDLOG evidence. A sub-build is complete only with its acceptance evidence; NOT RUN checks are listed, never implied.

## 1. Changes against the initial proposal and why

| Initial | Revised | Reason (technical dependency) |
|---|---|---|
| 004.2 Rendering foundation & preview actor | **004.2 Foundation, sampling & preview actor** with a placeholder rail extrusion | early editor testing needs something visible beyond debug lines; sampling is a prerequisite of every mesh |
| 004.3 Rail profile definitions | 004.3 Visual data definitions & profile compiler | all five definitions share validation/registration work and are needed by 004.4–004.6 |
| 004.4 Procedural rail mesh | 004.4 Production rail mesh **with chunking** | seams, chunk origins and hashes must exist from the first production mesh; retrofitting chunking in 004.8 would rewrite extrusion |
| 004.5 Sleepers, 004.6 Fasteners | **004.5 Sleepers & fasteners** | fasteners reuse sleeper seats and the same ISM path; separately they would be a very small build |
| 004.7 Trackbed | **004.6 Trackbed** | — |
| 004.8 Chunking, materials & LOD | **004.7 Materials, UVs & LOD** | chunking moved to 004.4 |
| — | **004.8 Streaming, async generation & partial updates** | the scalability architecture needs its own verified build |
| 004.9 Unreal integration & visual validation | 004.9 Visual validation, Shipping & editor robustness | unchanged intent |
| 004.10 Final integration & QA | 004.10 Final integration, benchmarks & QA | unchanged intent |

Gate for starting 004.2: owner approval of 004.1, and the formal owner acceptance of Build 003.10 (PR #16 is merged into master; FINAL_VALIDATION still records "owner acceptance remains pending").

## 2. Sub-builds

### 004.2 — Foundation, sampling & preview actor

- **Goal.** Place a track in the editor and see the mathematical debug geometry plus simple extruded rails within the first implementation build.
- **Scope.** Module `RailwayRendering` (uplugin entry, Build.cs with precise FP, log category); `RenderGeometry/` types, status/report, `DeriveGaugeParams`, `SampleRenderStations`, `PartitionAlignment` (single chunk allowed), minimal extruder for a built-in synthetic box-section rail (`SYNTH_RailBox`, no definitions yet) without UV/caps polish; `Scripts/Test-RenderCore.ps1` + RenderGeometry token scan; `URailwayTrackRenderComponent` (synchronous rebuild); `ARailwayTrackPreviewActor` with presets (Straight100m, Curve1km, SynthR60, GradeAndCant, gauge variants), inline `FRailwayAlignmentData`, gauge override, `bDrawDebugGeometry`, Regenerate, CopyPresetToInline, status text; transient static mesh build path (fast build) for the placeholder rails.
- **Dependencies.** 004.1 approval; RailwayTrack public API as merged in 003.10.
- **Modules.** new RailwayRendering; `RailwaySDK.uplugin`; test scripts. No RailwayTrack/RailwayDefinitions source changes.
- **Public interfaces.** API_SPECIFICATION §2, §3.1 (`DeriveGaugeParams`), §3.3, §3.4, §4.1 (subset), §4.3 (subset), §5.
- **Tests.** RR-S-GAUGE-01, RR-S-SAMPLE-01..03, RR-S-PLACE-01 (box rail), RR-UE-MODULE-01, RR-UE-ACTOR-01..03, RR-UE-MESH-01 (single LOD), RR-UE-PIE-01.
- **Acceptance.** Standalone C++ passes with zero failures; Editor + Shipping compile; automation passes; a human can place the actor, switch presets, see debug overlay and placeholder rails coinciding with RailwayTrack running-surface lines (RR-GPU-01 subset captured).
- **Not included.** Data assets, real profile extrusion details (hard/soft, UV, caps), sleepers, trackbed, LOD, async, streaming.

### 004.3 — Visual data definitions & profile compiler

- **Goal.** Author rail profiles, sleepers, fasteners, trackbeds and track visual definitions as assets; compile and validate them.
- **Scope.** Five Primary Data Assets in RailwayDefinitions (DATA_DEFINITIONS §2–7) with field validation; `CompileRailProfile`, `CompileTrackbed`, CSV/JSON parsers; `CompileTrackVisual` adapter; `RailwayRenderingEditor` module with data validator and import actions; synthetic assets `SYNTH_RailA`, `SYNTH_SleeperA`, `SYNTH_FastenerA`, `SYNTH_BedA`, `SYNTH_TrackVisualA` (generated or minimal content, clearly synthetic); preview actor `Visual` property. Owner decisions RR-O02, RR-O03, RR-O04 applied as approved.
- **Dependencies.** 004.2.
- **Modules.** RailwayDefinitions (new classes), RailwayRendering, RailwayRenderingEditor (new), optionally `Config/DefaultGame.ini` and `URailwayTrackDefinition` (only if approved).
- **Public interfaces.** DATA_DEFINITIONS §2–9, API_SPECIFICATION §3.1, §3.2, §4.2.
- **Tests.** RR-S-PROFILE-01..06, RR-S-LOD-02, RR-UE-DEF-01, editor validator test.
- **Acceptance.** Invalid profiles rejected with field paths; synthetic visual compiles; Python and C++ agree on w0 and ring counts.
- **Not included.** Mesh generation changes beyond using the compiled profile.

### 004.4 — Production Rail Mesh Generation, Custom Static Mesh Deformation & Shared Chunking

Expanded by the Build 004.4 architecture extension (owner decision: both procedural and imported 3D rails; approval of the scope is RR-O20). Specification: ARCHITECTURE §3a, [CUSTOM_RAIL_MESH_DEFORMATION.md](CUSTOM_RAIL_MESH_DEFORMATION.md), [CUSTOM_RAIL_MESH_AUTHORING.md](CUSTOM_RAIL_MESH_AUTHORING.md), RR-D21…D35.

- **Goal.** Correct, chunked rail meshes from compiled profiles **and** from converted static mesh segments, through one chunk system and one output path.
- **Internal steps** (recommended as stacked PRs — 004.4.1 first, then 004.4.2, then 004.4.3/004.4.4 in parallel, then 004.4.5 — because the full scope is large; a single PR with commits in this order is acceptable if the owner prefers):

| Step | Content | Files (indicative) | Tests |
|---|---|---|---|
| 004.4.1 Shared chunking and procedural production rails | original 004.4 scope: ring layout, indices, winding, analytic normals, tangents, binormal signs, UV0/UV1, caps, sections; `PartitionAlignment` full rules; chunk origins; `HashChunk`; `BuildChunkMesh` (rails); `ToMeshDescription`; one static mesh component per chunk; `IFrameSource` internal; spike RR-O09 | `RenderGeometry/Extrusion.*`, `Chunking.*`, `RenderHash.*`, `RenderUnreal/RailwayRenderMeshBuilder.*`, render component | RR-S-MESH-01..07, RR-S-SEAM-01..03, RR-S-CHUNK-01..04, RR-S-HASH-01, RR-S-LARGE-01, RR-S-DET-01, RR-UE-MESHDESC-01/02, RR-UE-WINDING-01, RR-UE-DET-01 |
| 004.4.2 Rail mesh data contract | `URailwayRailMeshDefinition`, enums, compiled LOD structs, visual definition fields (RR-D22), field validation, `FRailMeshDesc`, `FRenderMeshBuffers` optional channels, rail variant in `FCompiledTrackVisual`, hash extension | RailwayDefinitions `RailwayVisualDefinitions.h/.cpp` (or new `RailwayRailMeshDefinition.h/.cpp`), `RenderGeometry/RailMesh.h`, `MeshBuffers.h`, `Extrusion.h`, `RenderHash.*`, `Config/DefaultGame.ini` (only after RR-O17) | RR-S-CM-DEF-01, RR-UE-CM-DEF-01, existing RR-UE-DEF-01 unchanged |
| 004.4.3 Editor conversion | `CloneMeshDescription` reader, axis/unit conversion with mirror handling, validation codes, gauge slice, seam canonicalization and seam flags, crown reference point detection, `IDetailCustomization` buttons, ToolMenus entries (Convert, Create Rail Mesh Definition), conversion library, transactions, cheap out-of-date check, cook guard; new editor dependencies `PropertyEditor`, `MeshDescription`, `StaticMeshDescription` | RailwayRenderingEditor `RailMeshConversion.*`, details customization, validator, Build.cs | RR-UE-CM-CONV-01..04 |
| 004.4.4 Deformation core | `CompileRailMesh`, segment grid, station mapping, slab decomposition, deformation and Jacobian, admissibility, UV modes, caps, budgets, bounding-box point set for the sampler | `RenderGeometry/RailMesh.*`, `RailMeshDeform.*`, `Sampling.*` (point set input only) | RR-S-CM-* (VALIDATION_AND_TESTS §4a) |
| 004.4.5 Integration, preview and evidence | `BuildChunkMesh` dispatch, materials per mesh slot, preview debug toggles, automatic preview refresh on definition changes (editor), synthetic transient mesh definitions, benchmarks M-LOW…M-STRESS, cooked/packaged custom-mesh test (content location RR-O21) | render component, preview actor, `Scripts/Test-RenderCore.ps1` | RR-UE-CM-*, RR-GPU-CM-01/02, RR-PERF-CM, RR-UE-CM-SHIP-01 |

- **Dependencies.** 004.3; RR-O12 resolved (RailwayTrack running-surface wording) and RR-O17/O18/O19/O20/O24 approved before 004.4.2. Steps 004.4.2–004.4.5 depend on 004.4.1 (chunking, buffers, mesh builder). 004.4.3 and 004.4.4 are file-disjoint after 004.4.2 and may run in parallel worktrees.
- **Modules.** RailwayRendering, RailwayRenderingEditor, RailwayDefinitions (additive class and fields), host `Config/DefaultGame.ini` (RR-O17).
- **Interfaces.** API_SPECIFICATION §3.1, §3.1a, §3.2, §3.3, §3.5, §3.7, §4.1, §4.2, §7 (internal).
- **Acceptance.** All procedural seam tests exact; all mesh seam tests exact (bit-identical seam vertices, watertight over seams and segment boundaries); C++ equals the Python reference within the stated tolerances; synthetic mesh rail on SynthR60 shows no cracks or shading seams in a GPU close-up; existing procedural visual assets render unchanged (backward compatibility test); cooked build loads compiled mesh data without the source mesh (RR-UE-CM-COOK-01); PT-01 and PT-CM-01 measured and reported.
- **Not included.** Variable segment sequences, start/end meshes, mesh LOD generation (004.7), runtime `UStaticMesh` access, Nanite for deformed meshes, sleepers/fasteners (004.5), trackbed (004.6), streaming (004.8).

### 004.5 — Sleepers & fasteners

- **Goal.** Deterministic instanced sleepers and fasteners.
- **Scope.** `PlaceSleepers`, `PlaceFasteners`, variant selection, ISM per (chunk, asset), HISM option, anchor offsets and asset rotations, budgets; Nanite source mesh check (RR-GPU-03); ISM vs HISM benchmark.
- **Dependencies.** 004.4 (chunks), 004.3 (definitions).
- **Tests.** RR-S-SLEEPER-01..03, RR-UE-ISM-01, RR-GPU-03, RR-VIS-03, RR-PERF (PT-02, PT-03).
- **Acceptance.** No duplicate/missing instances across 1,000 random partitions; instance transforms match core.
- **Not included.** Turnout sleepers, per-range layouts.
- **Interface note (004.4 extension).** Sleeper seat height, foot centre and fastener seats use H_seat, w0 and foot centre from either rail source; nothing else changes. Discrete fastening features modelled into a rail mesh are not coordinated with the sleeper grid (RR-O22).
- **Overlap note.** 004.5 and 004.6 both touch `BuildChunk` orchestration and the render component's component lists; they are not file-disjoint and must be serialized or coordinated by the lead (AGENTS.md).

### 004.6 — Trackbed

- **Goal.** Ballast, slab and no-bed variants via cross-sections.
- **Scope.** Track/level anchoring, datum conversion, open-section extrusion sharing rail stations, materials per region, optional walkable strip prototype if RR-O06 says so.
- **Dependencies.** 004.4.
- **Tests.** RR-S-BED-01..03, RR-VIS-01.
- **Acceptance.** Shoulders follow cant, toes level, no seams.
- **Not included.** Landscape deformation, terrain blending, cross-section transitions.
- **Interface note (004.4 extension).** The trackbed shares the chunk station list; with a mesh rail that list comes from the mesh's bounding-box point set plus the trackbed points (one list per chunk and LOD, as before).

### 004.7 — Materials, UVs & LOD

- **Goal.** Real-unit texturing, rail region masking, LOD chains.
- **Scope.** Tile lengths, UV1 region mask, synthetic material instances (`SYNTH_` placeholders, no production textures), material parameters exposed via visual definition (wear/rust/dirt scalars as material instance parameters), per-LOD sampling and profile LODs, screen sizes, LOD crack validation.
- **Dependencies.** 004.4–004.6.
- **Tests.** RR-S-MESH-04, RR-S-LOD-02, RR-VIS-04, RR-VIS-05.
- **Acceptance.** Texture density constant along 1 km; LOD switches without visible cracks.
- **Not included.** Material library, production textures.
- **Interface note (004.4 extension).** Adds mesh rail LODs from `AdditionalSourceLods` (RR-O23) with the existing crack rule, per-slot material parameters for mesh rails and `TrackDistance` tile settings.

### 004.8 — Streaming, async generation & partial updates

- **Goal.** Scalable generation for long synthetic routes.
- **Scope.** Worker-thread generation (UE::Tasks), generation ids and cancellation, game-thread finalization budget, distance-based chunk activation (runtime-procedural mode), hash-based partial regeneration, `InvalidateStationRange`, `SetPreviewOverride`, `SetHighlightRanges`, `stat RailwayRendering`, optional walkable collision, baking interfaces (no bake tool).
- **Dependencies.** 004.4–004.7.
- **Tests.** RR-S-DET-01 (threads), RR-UE-ACTOR-02/03 (partial), RR-PERF B-10KM…B-100KM generation and fly-through.
- **Acceptance.** Identical results sync vs async; unchanged chunks untouched after local edits; PT-06/PT-07 measured.
- **Not included.** World Partition chunk actors, HLOD, bake tool.
- **Interface note (004.4 extension).** Mesh definitions load asynchronously by soft reference; the compiled mesh arrays are immutable and shared by workers like `FCompiledTrackVisual`; slab decomposition is pure core code and runs on workers.

### 004.9 — Visual validation, Shipping & editor robustness

- **Goal.** Evidence that the system works in Editor, PIE and packaged Shipping.
- **Scope.** GPU capture command (`-RailwayRenderCapture`), visual checklist, Shipping smoke map with a preview actor, undo/redo/duplicate/save stress, Nanite baked-seam spike (RR-O05).
- **Dependencies.** 004.2–004.8.
- **Tests.** RR-UE-SHIP-01, RR-UE-ACTOR-02, RR-GPU-01..03, RR-VIS-01..05.
- **Acceptance.** Packaged Shipping renders synthetic track and exits cleanly; all visual checklist items documented with captures.
- **Interface note (004.4 extension).** The Shipping smoke map includes a synthetic mesh rail visual (RR-UE-CM-SHIP-01 repeated) and the cook dependency check for source meshes.

### 004.10 — Final integration, benchmarks & QA

- **Goal.** Close Build 004.
- **Scope.** `Benchmark-RenderCore.ps1`, full RR-PERF runs, review register, documentation reconciliation, RailwayQA final review, Codex/Claude cross-review.
- **Acceptance.** All tests pass or are explicitly NOT RUN with reasons; targets reported as met/missed; no open Critical/High findings.
- **Interface note (004.4 extension).** Benchmarks cover both rail sources (RR-PERF and RR-PERF-CM tiers).

## 3. Dependency graph

```
004.1 ─► 004.2 ─► 004.3 ─► 004.4 ─┬─► 004.5 ─┐
                                  ├─► 004.6 ─┼─► 004.7 ─► 004.8 ─► 004.9 ─► 004.10
                                  └──────────┘
```

004.5 and 004.6 are independent after 004.4 and may run in parallel worktrees (disjoint files: `Placement.*` vs `CrossSection.*`/trackbed extrusion), integrated by the lead.

## 4. Out of scope for all of Build 004

Full track editor, network topology, runtime reading of `UStaticMesh` render data for rail deformation, Nanite for deformed meshes, TrackRules implementation, turnouts, vehicle physics/simulation, geodata and landscape generation, real Selketalbahn data, production 3D assets, HSB material library, RailwayTrack performance optimization, bake tool and World Partition chunk actors.
