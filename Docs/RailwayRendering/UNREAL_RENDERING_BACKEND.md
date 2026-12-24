# RailwayRendering — Unreal rendering backend

Status: Build 004.1 investigation and recommendation (proposed, pending owner approval). Capabilities marked **verified** were checked in the locally installed UE 5.9.0 sources (Build.version 5.9.0, changelist 61469031); paths are relative to the engine root. Items marked **to verify** must be confirmed by a spike or benchmark in the named sub-build before they are relied upon. Nothing here was compiled or run in Build 004.1.

## 1. Verified engine facts

| ID | Fact | Evidence (UE 5.9.0 source) |
|---|---|---|
| UE-F1 | `UStaticMesh::BuildFromMeshDescriptions` exists at runtime. In non-editor builds `bFastBuild` is mandatory (`check(Params.bFastBuild)` under `#if !WITH_EDITOR`). The fast path builds classic `FStaticMeshLODResources` per LOD and calls `InitResources()`. | `Source/Runtime/Engine/Classes/Engine/StaticMesh.h` (`FBuildMeshDescriptionsParams`), `Source/Runtime/Engine/Private/StaticMesh.cpp` (`UStaticMesh::BuildFromMeshDescriptions`) |
| UE-F2 | `NaniteBuilder.h` is included only under `#if WITH_EDITOR` in StaticMesh.cpp. The runtime fast path does not build Nanite data. **Runtime-generated static meshes are not Nanite meshes.** | same file, include block guarded by `WITH_EDITOR` |
| UE-F3 | `bMarkPackageDirty = false` lets the caller run the build "from any thread", with the caller responsible for package dirtying. The editor path cancels distance-field/card tasks when `IsInGameThread()`. Treat the call as game-thread work until a spike proves otherwise. | `StaticMesh.h` comment on `bMarkPackageDirty`; `StaticMesh.cpp` |
| UE-F4 | `UDynamicMeshComponent` lives in the engine **runtime module** `GeometryFramework` (`Source/Runtime/GeometryFramework`), not a plugin. It supports complex-as-simple collision, simple collision shapes, deferred collision updates, `bUseAsyncCooking`, and fast partial render updates (`FastNotify*`). Its public dependencies include `InteractiveToolsFramework`, `GeometryCore`, `MeshConversion`, `MeshDescription`. | `Source/Runtime/GeometryFramework/Public/Components/DynamicMeshComponent.h`, `GeometryFramework.Build.cs` |
| UE-F5 | `UProceduralMeshComponent` is a runtime plugin (`Plugins/Runtime/ProceduralMeshComponent`, enabled by default, not beta). Mesh sections via `CreateMeshSection_LinearColor` / `UpdateMeshSection_LinearColor`, `bUseComplexAsSimpleCollision`, `bUseAsyncCooking`. No LOD chain. | `ProceduralMeshComponent.h`, `ProceduralMeshComponent.uplugin` |
| UE-F6 | `UInstancedStaticMeshComponent` offers batch `AddInstances`, id-based `AddInstancesById` / `UpdateInstanceTransformById` (`FPrimitiveInstanceId`), `BatchUpdateInstancesTransforms`, `PreAllocateInstancesMemory`, per-instance custom data floats. `UHierarchicalInstancedStaticMeshComponent` still exists (internal cluster-node types deprecated, class not deprecated). | `Source/Runtime/Engine/Classes/Components/InstancedStaticMeshComponent.h`, `HierarchicalInstancedStaticMeshComponent.h` |
| UE-F7 | Unreal geometric triangle normal is `Cross(P2 − P0, P1 − P0)` and the bitangent is reconstructed as `Cross(Normal, Tangent)·BinormalSign`. | `Source/Runtime/StaticMeshDescription/Private/StaticMeshOperations.cpp` |
| UE-F8 | The PCG framework is a plugin (`Plugins/PCG`) with further experimental interop plugins. | directory listing |
| UE-F9 | Static-mesh UVs are stored as half floats unless `FBuildMeshDescriptionsLODParams::bUseFullPrecisionUVs` is true (default false); the fast build applies it per LOD through `PerLODOverrides`. | `StaticMesh.h` |
| UE-F10 | The fast build assigns LOD screen sizes `0.75^k` itself and sets `bNeedsCPUAccess = true` on the built LOD resources, so a CPU copy of vertex/index data is kept regardless of `bAllowCpuAccess`. | `StaticMesh.cpp` (fast-build branch of `BuildFromMeshDescriptions`) |
| UE-F11 | `DataValidation` (`UEditorValidatorBase`, `UEditorValidatorSubsystem`) is a plugin, not an engine module. | `Plugins/Editor/DataValidation` |
| UE-F12 | Source models and their `FMeshDescription` are editor-only: `SourceModels` sits in `WITH_EDITORONLY_DATA`; `UStaticMesh::GetMeshDescription(int32 LodIndex)` is declared inside `#if WITH_EDITORONLY_DATA`. Cooked builds keep CPU copies of LOD vertex data only if `bAllowCPUAccess` is set: `bNeedsCPUAccess = !FPlatformProperties::RequiresCookedData() \|\| bMeshCPUAcces`. `bAllowCPUAccess` is an `EditAnywhere` per-asset flag. `GetMeshDescription` is a const accessor that may create and cache the description on the fly; `CloneMeshDescription(LodIndex, Out)` (~1665) returns a copy, which the converter uses so the source asset is never modified. Nanite meshes may have a separate `HiResSourceModel` (~682, `GetHiResMeshDescription` ~1714). Details-panel `CallInEditor` buttons run inside an `FScopedTransaction` (`PropertyCustomizationHelpers.cpp` ~419) but do not call `Modify()`. (Build 004.4) | `Source/Runtime/Engine/Classes/Engine/StaticMesh.h` (`SourceModels` ~670–677, `GetMeshDescription` ~1652–1657, `bAllowCPUAccess` ~1443, `GetSourceModel` ~1996); `Source/Runtime/Engine/Private/StaticMesh.cpp` ~983–989 |
| UE-F13 | For Nanite meshes the classic `FStaticMeshLODResources` are a *fallback* mesh built from `FMeshNaniteSettings` (`FallbackTarget` Auto / PercentTriangles / RelativeError), not necessarily the source geometry. When cooking for a Nanite platform that strips fallbacks, the fallback is removed unless `GenerateFallback == Enabled` or `bAllowCPUAccess` is set (`ShouldStripNaniteFallbackMesh`). (Build 004.4) | `Source/Runtime/Engine/Classes/Engine/EngineTypes.h` (`FMeshNaniteSettings` ~3287, fallback enums ~3229–3425); `StaticMesh.cpp` ~221–230 (also requires `!TargetPlatform->HasEditorOnlyData()`) |
| UE-F14 | The cvar `r.Nanite.Cook.ZeroFallbackAttributes` (with a path filter) can zero fallback vertex attributes at cook time for matching packages. Runtime reads of fallback attributes are therefore not reliable in cooked builds. (Build 004.4) | `StaticMesh.cpp` ~242–250 |
| UE-F15 | Classic LOD render data stores tangents as 8-bit unless `bUseHighPrecisionTangentBasis` and UVs as half floats unless `bUseFullPrecisionUVs` (`FMeshBuildSettings` and `FBuildMeshDescriptionsLODParams`). `FMeshBuildSettings` also controls `bRecomputeNormals`, `bRecomputeTangents`, `bUseMikkTSpace`, `bRemoveDegenerates`, which change the render data relative to the source. (Build 004.4) | `EngineTypes.h` `FMeshBuildSettings` ~2949ff; `StaticMesh.h` ~1859, ~1864 |
| UE-F16 | Editor-side tangent tools on `FMeshDescription`: `FStaticMeshOperations::ComputeTriangleTangentsAndNormals`, `ComputeTangentsAndNormals`, `RecomputeNormalsAndTangentsIfNeeded`, `ComputeMikktTangents`. Triangles are iterated via `FMeshDescription::Triangles()`. (Build 004.4) | `Source/Runtime/StaticMeshDescription/Public/StaticMeshOperations.h` ~66–80; `Source/Runtime/MeshDescription/Public/MeshDescription.h` ~146–147 |
| UE-F17 | Classic render data access: `FStaticMeshLODResources` (`Sections`, `VertexBuffers`, `IndexBuffer`), `FStaticMeshSection` (material index, first index, triangle count, vertex range), `FRawStaticIndexBuffer::Is32Bit/GetArrayView`, position/static-mesh vertex buffer accessors. Static mesh LODs can be streamed out (`FStaticMeshStreamOut`) unless `NeverStream`. `GetPhysicsTriMeshData` warns when CPU access is missing in cooked builds. (Build 004.4) | `Source/Runtime/Engine/Public/StaticMeshResources.h` ~198–216, ~419–483; `Source/Runtime/Engine/Public/RawIndexBuffer.h` ~254, ~310; `Rendering/StaticMeshVertexBuffer.h`, `PositionVertexBuffer.h`; `StaticMesh.cpp` ~9816, ~9932–9960; `Source/Runtime/Engine/Classes/Engine/StreamableRenderAsset.h` ~371 |

UE-F12…F17 were read in the local UE 5.9.0 sources during the Build 004.4 architecture extension (line numbers approximate, may shift with hotfixes). None was compiled or executed.

## 1a. Source data for custom rail meshes (Build 004.4, RR-D26)

| Criterion | A: runtime read of `UStaticMesh` LOD render data | **B: editor conversion from `FMeshDescription` into own serialized arrays** | C: runtime `FMeshDescription` |
|---|---|---|---|
| available in cooked Shipping | only with `bAllowCPUAccess` on every source mesh (UE-F12); author error → no rails in Shipping only | **yes, plain UPROPERTY arrays** | no (UE-F12) |
| Nanite source meshes | fallback may be reduced, stripped or zeroed (UE-F13/F14) | **unaffected: reads source description** | — |
| precision | 8-bit tangents, half UVs by default (UE-F15) | **float32 positions, normals, tangents, UVs** | full |
| build-setting side effects | recomputed normals/tangents, removed degenerates, welded vertices (UE-F15) | **reads authored wedges; recompute only if missing, explicit** | full |
| LOD streaming | LODs may be streamed out (UE-F17) | **not applicable** | — |
| validation time | at runtime (late, per level load) | **at authoring (Convert, data validation)** | — |
| memory | GPU + CPU copy of the source mesh | **compact bulk data in the definition; source mesh expected not to be cooked unless referenced elsewhere (to verify, RR-UE-CM-COOK-01)** | — |
| complexity | render-buffer decoding, section mapping | **conversion + versioning (`ConverterVersion`, `SourceContentHash`)** | — |
| decision | rejected as default; possible later optional fast path | **chosen** | impossible |

Output of deformed meshes uses the existing path (§4): `FRenderMeshBuffers` → `ToMeshDescription` → transient fast-build `UStaticMesh`. Deformed rails are runtime meshes: **no Nanite** (UE-F2), classic LODs (004.7), no collision (RR-D10). Extra UV channels (UV3; UV2 stays the editor highlight channel) and linear vertex colours are created in the mesh description only if the buffer carries them (API_SPECIFICATION §3.5); `bUseFullPrecisionUVs` applies to all channels.

**To verify in 004.4 (RR-UE-CM-COOK-01).** That an editor-only `TSoftObjectPtr<UStaticMesh>` inside `WITH_EDITORONLY_DATA` does not pull the source mesh into the cook when nothing else references it. Evidence: the cooked asset registry / cook dependency output for a test map. Until verified, the documentation states it as expected behaviour, not as a fact.

## 2. Candidate technologies

| Technology | Role considered | Assessment |
|---|---|---|
| Procedural Mesh Component | rails/trackbed at runtime | Simple and Shipping-capable, but no LOD chain, no Nanite, own array formats, plugin dependency, cannot feed ISM/HLOD. **Not used.** |
| Dynamic Mesh Component (GeometryFramework) | editor live editing of one segment | Rich editing and fast partial updates, collision support, Shipping-capable. Heavier memory (FDynamicMesh3 topology + render buffers), single LOD, not an ISM source, no Nanite at runtime. **Optional, RailwayEditor live-edit preview only (Build 006).** |
| Geometry Script | editor bake utilities | Editor tooling over dynamic meshes and static-mesh conversion. **Optional for bake tooling later; never a runtime dependency.** |
| Static Mesh, runtime fast build (`FMeshDescription` → transient `UStaticMesh`) | rails/trackbed chunks in preview and runtime-procedural mode | Same component type as baked assets, LOD chain, works in Shipping (UE-F1), shares the `FMeshDescription` path with baking. No Nanite (UE-F2). **Primary runtime backend.** |
| Static Mesh, editor-built persistent asset | baked route chunks | Full feature set including Nanite, HLOD, distance fields, cooking. **Baked backend (production routes; later build tooling, interface defined in 004).** |
| Instanced Static Mesh | sleepers, fasteners | Batched draw per mesh/material, GPU-Scene instance culling, id-based updates, custom data for variation. Works with Nanite-enabled source meshes (**to verify on UE 5.9 in 004.5**). **Primary instancing backend.** |
| Hierarchical ISM | sleepers/fasteners with classic LODs | Adds a CPU cluster tree and per-cluster LOD. Benefit over ISM must be measured. **Selectable component class; default ISM until RR-PERF shows otherwise (004.5).** |
| Nanite | baked rails, trackbed, sleeper/fastener source assets | Only for editor-built assets (UE-F2). Boundary preservation of separately baked chunks under Nanite simplification is **to verify** (004.9 spike). |
| World Partition | streaming of chunk actors | Actor is the streaming unit; one preview actor cannot stream partially. **Baked/partitioned chunk actors, later build; preview actor not partitioned.** |
| HLOD | far representation | Built in the editor from saved actors. Transient runtime meshes are excluded explicitly: chunk components set `bEnableAutoLODGeneration = false` and the render component reports itself HLOD-irrelevant. **Baked mode only.** |
| PCG | scatter (vegetation, clutter) along the track | Not deterministic-by-contract for SDK placement, plugin dependency, version churn. **Not used for sleepers/fasteners. Optional later consumer of exported placement data.** |

## 3. Decision matrix

Scores: ++ strong, + adequate, ○ limited, − unsuitable. "Rails" means continuous extruded rails/trackbed.

| Criterion | PMC | DMC | Runtime static mesh | Baked static mesh (+Nanite) | ISM | HISM | PCG |
|---|---|---|---|---|---|---|---|
| Editor support | + | ++ | + | ++ | ++ | ++ | + |
| Runtime support | ++ | + | ++ | ++ (load) | ++ | ++ | ○ |
| Shipping compatibility | + (plugin) | + | ++ (fast build) | ++ | ++ | ++ | ○ (plugin) |
| Rendering performance | ○ (no LOD) | ○ (no LOD) | + (LOD chain) | ++ (Nanite) | ++ | ++ (to measure) | n/a |
| Memory | + | ○ (topology copy) | + (render data only if no CPU copy) | ++ (streamed) | ++ | + | n/a |
| Updatability | + (section update) | ++ (partial) | ○ (rebuild per chunk) | − (rebake) | ++ (id updates) | + | ○ |
| Threading | data off-GT, apply GT | data off-GT, apply GT | data off-GT, build GT (UE-F3) | editor only | data off-GT, apply GT | data off-GT, apply GT | own scheduler |
| Nanite | − | − | − (UE-F2) | ++ | ++ with Nanite source (to verify) | ○ | n/a |
| Collision | complex-as-simple | complex/simple, async cook | body setup on mesh | full | per-instance bodies (avoid) | per-instance bodies (avoid) | n/a |
| Dependencies | plugin | engine module (+ITF) | engine (MeshDescription) | engine | engine | engine | plugin |
| Role | none | editor live edit (later) | **rails/trackbed runtime & preview** | **rails/trackbed baked** | **sleepers/fasteners** | option | none |

## 4. Recommendation (RR-D01, RR-D02, RR-D03)

1. **Backend abstraction.** The engine-independent core emits `FRenderMeshBuffers` (float32 chunk-local metres, normals, tangents, binormal signs, UVs, 32-bit indices, sections) and instance lists (double route-local transforms). The adapter converts buffers to `FMeshDescription` once. No core code knows which backend consumes the data.
2. **Runtime/preview (Builds 004.2–004.9).** Transient `UStaticMesh` per chunk and LOD set, built with `bFastBuild = true`, `bMarkPackageDirty = false`, `bCommitMeshDescription = false`, `bBuildSimpleCollision = false`, `bAllowCpuAccess = false` (true only when collision is requested). For every LOD `bUseFullPrecisionUVs = true` (UE-F9, MATHEMATICS §6). After the build the adapter overrides the hard-coded LOD screen sizes (UE-F10) with the configured `LodScreenSizes` and accepts that the fast build keeps a CPU copy of render data (UE-F10; memory estimate in MESH_GENERATION §8). Rendered by one `UStaticMeshComponent` per chunk. Objects carry `RF_Transient | RF_TextExportTransient | RF_DuplicateTransient` and are never saved (API_SPECIFICATION §4.3).
3. **Instancing.** One `UInstancedStaticMeshComponent` per (chunk, mesh asset); HISM selectable via render settings.
4. **Baked mode (interface in 004.8, tooling later build).** An editor-only bake converts the same `FMeshDescription`s to persistent `UStaticMesh` assets with Nanite enabled and places chunk actors for World Partition/HLOD. Runtime-procedural and baked chunks are interchangeable at the chunk-key level.
5. **Not used:** ProceduralMeshComponent, PCG for SDK placement, UE splines as geometry. DynamicMeshComponent is reserved for RailwayEditor live editing.

## 5. Nanite strategy (RR-D03)

- Do not assume dynamically generated meshes are Nanite (UE-F2). Runtime chunks use classic LODs from §4.4 of [MATHEMATICS.md](MATHEMATICS.md).
- Sleeper and fastener **source assets** may be Nanite-enabled static meshes. ISM rendering of Nanite meshes is the expected UE path; confirm on UE 5.9 with a GPU capture in 004.5 (RR-GPU-03). Fall back to classic LODs per asset if a project disables Nanite.
- Baked rails/trackbed use Nanite after the 004.9 spike confirms that chunk boundary vertices remain crack-free under Nanite simplification (RR-O05). Until then, baked mode keeps classic LODs.
- Thin rails: Nanite's handling of long thin geometry at distance (aliasing, shadow) is a visual risk recorded for RR-VIS tests, not a blocker.
- Custom rail meshes (004.4): the *source* static mesh may be Nanite-enabled for other uses; conversion reads its `FMeshDescription` (§1a). The deformed runtime rail is never Nanite. A baked export of deformed rails (later build) could enable Nanite under the same RR-O05 conditions as procedural rails.

## 6. Threading boundaries

| Step | Thread | Notes |
|---|---|---|
| `ToDesc`, `FTrackAlignmentBuilder::Build` | any (game thread in 004.2) | alignment is immutable afterwards (RailwayTrack D-12) |
| Compile visual definitions to `FCompiledTrackVisual` | **game thread** | reads UObjects and soft references; produces plain data snapshot |
| Partition, sampling, vertex/index generation, instance transforms | **worker** (UE::Tasks) | uses `std::shared_ptr<const FTrackAlignment>` + immutable snapshot; caller-owned cursors; no UObject access |
| `FRenderMeshBuffers` → `FMeshDescription` | worker (**to verify** in 004.4 spike), else game thread | plain data, no UObject |
| `NewObject<UStaticMesh>`, `BuildFromMeshDescriptions`, component creation/registration, `AddInstances` | **game thread** | budgeted per frame in streaming mode (PERFORMANCE_STRATEGY §4) |
| Collision cooking | async (`bUseAsyncCooking` / Chaos async where available) | only for chunks with collision |
| Debug drawing (`DrawTrackDebug`) | game thread, non-Shipping | existing RailwayTrack API |

Cancellation: each rebuild has a monotonically increasing generation id. Worker results carrying an older id are discarded on the game thread. Workers check a cancellation flag between chunks.

## 7. Collision (RR-D10)

| Layer | Geometry | Owner |
|---|---|---|
| Wheel–rail contact, guidance, grade resistance | RailwayTrack mathematics (stations, frames, rail reference points) | RailwayPhysics (Build 011) |
| Visual rails, sleepers, fasteners | none by default (`NoCollision`) | RailwayRendering |
| Walkable trackbed for players/pedestrians | optional per chunk: simplified top-surface strip at coarse sampling (ε = 50 mm, Δ_max = 32 m), complex-as-simple on an invisible static mesh, or simple boxes per chunk. Collision profile `RailwayTrackbedWalkable`: blocks Pawn, ignores vehicle and physics-body channels. The strip stays at or below the ballast/sleeper top and outside the rail-head region (|lateral| ≤ w0 + head half-width + 0.05 m is excluded), so it can never support a wheel (RR-UE-COLL-01). | RailwayRendering (004.8 option) |
| Sleepers as obstacles | none; walkable strip covers the trackbed | — |
| Vehicles vs. world | vehicle bodies, not track meshes | RailwayVehicle/Physics |

Railway physics never queries render meshes or Unreal collision for track geometry, so it is independent of visual tessellation. Per-instance ISM collision bodies are avoided (body count). No complex per-triangle collision on rails.

Further rules agreed with RailwayPhysics:

- Vehicle visuals (wheels, bogies) are placed from RailwayTrack frames and running-surface points, never by tracing track meshes.
- The visual rail profile is visual-only. A physical wheel–rail contact profile, if Build 011 needs one, is a separate definition (RR-O14).
- Audio may use the core sleeper query (`PlaceSleepers` positions) for rhythmic effects; physics may not.
- Rail mesh segment boundaries (Build 004.4) are neither joints nor an acoustic rhythm source; neither sleeper nor rail-segment positions may be used by physics. Joints come only from RR-O11 track data.
- RailwayPhysics and RailwayVehicle must not call `DeriveGaugeParams` or the cant-pivot inference of RailwayRendering; they use RailwayTrack host data or a future RailwayTrack accessor (RR-O08).
- Rail joints and welds are authored track data on the reference distance d, owned by RailwayTrack markers or definitions; rendering only consumes them (RR-O11).
- The host actor transform is the single route-to-world source for rendering, debug drawing and vehicles.

## 004.7 implementation

The renderer samples each render setting independently. A preview sampling override controls level zero. Later levels use the data asset tolerances. The nearest available profile or converted source at or below the requested index is used. Missing coarse source geometry therefore keeps the last supplied source and can still benefit from reduced subdivision. Runtime automatic source reduction is disabled. Internal profile boundaries use LOD0 rings on both sides. A transition joins unequal ring sizes by perimeter order. Matching strip endpoints retain their incoming hard-edge attributes. The perimeter seam is aligned during profile compilation.

Static mesh descriptions share material indices across levels. All levels request full precision UVs. The component assigns the visual screen sizes before attaching the new transient mesh. The default thresholds are 1, 0.25 and 0.0625. Sleeper and fastener ISM/HISM batches use the source static mesh LODs. A named fastener override creates a separate batch per definition. Shared geometry with identical overrides can still produce repeated batches.

For authoring, visual evidence and constraints see [004.7 validation](BUILD004_07_VALIDATION.md).
