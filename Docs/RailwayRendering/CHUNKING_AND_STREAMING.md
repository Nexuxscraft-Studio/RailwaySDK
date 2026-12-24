# RailwayRendering — chunking and streaming

Status: Build 004.1 specification (proposed, pending owner approval). Scalability to several hundred kilometres is an **architecture target, not a demonstrated property**. Build 004 demonstrates chunked generation, seams and partial regeneration on synthetic routes up to 100 km in benchmarks (RR-PERF), not production streaming.

## 1. Chunk model (RR-D08)

| Aspect | Decision |
|---|---|
| Partition key | horizontal station ranges [S_c, S_{c+1}) per alignment, nominal length `TargetLength` (default 200 m) |
| Boundary rule | nominal `c·TargetLength`, snapped to a plan/profile/cant breakpoint within `SnapDistance` (0.05 m); final remainder < SnapDistance merged |
| Ownership of continuous geometry | rings at both ends; the seam ring is evaluated identically by both chunks (canonical After side) |
| Ownership of discrete objects | half-open distance range [D_c, D_{c+1}), last chunk closed (MATHEMATICS §8.1) |
| Local coordinates | origin `O_c = round(C(S_c)/1 m)·1 m`, float32 offsets (MATHEMATICS §7) |
| Spatial bounds | AABB of all chunk vertices and instance bounds in route-local metres, used for culling, streaming distance and World Partition placement |
| Identity | `FChunkKey { FName AlignmentId (SegmentId); int32 Index; uint64 GeometryHash; uint64 VisualHash; }` |

Why station chunks instead of a spatial grid: seams must lie on exact stations to be shared bit-exactly; spatial cells would cut the track at arbitrary, curve-dependent stations and require per-cell clipping of extrusions. Spatial information is still kept per chunk (AABB) for visibility and streaming. Hairpins or bridges where two chunks overlap spatially are allowed.

Why 200 m: about 300 sleepers (0.65 m synthetic spacing), 10–20 k LOD0 rail/bed vertices, small float32 error (< 1.5e-5 m), cheap regeneration (< a few ms on a worker, PERFORMANCE_STRATEGY targets). Adjustable per visual.

## 2. Settings defaults

| Setting | Default | Range |
|---|---|---|
| `TargetLength` | 200 m | 25–1000 m |
| `SnapDistance` | 0.05 m | 0–1 m |
| `OriginGrid` | 1 m | 0.01–100 m |
| `MaxVerticesPerChunk` | 500,000 | — |
| `MaxInstancesPerComponent` | 20,000 | — |
| Streaming load radius (runtime-procedural) | 2,000 m | host setting |
| Streaming unload radius | 2,500 m (hysteresis) | > load radius |

## 3. Seam guarantees (each tested)

| Defect | Prevention | Test |
|---|---|---|
| Gaps | both chunks evaluate the seam station with the same call | RR-M-SEAM-01 (bit-identical doubles), RR-S-SEAM-01 |
| Overlaps | rings stop at the seam; no geometry beyond S_{c+1} | RR-S-SEAM-02 |
| Different edge positions | same as gaps; float32 mismatch bounded by origin quantization | RR-M-SEAM-02 (3.9e-6 m), RR-M-LARGE-01 |
| Normal jumps | analytic normals from the same frame | RR-M-SEAM-01 |
| UV jumps | integer tile offset k_c per chunk | RR-M-SEAM-03 |
| Duplicate / missing sleepers | half-open distance ownership | RR-M-SLEEPER-01 (200 random partitions) |
| Missing fasteners | fasteners derive from the owning chunk's sleepers only | RR-S-SLEEPER-03 |
| LOD cracks | profile LOD deviation ≤ ε_k | RR-S-LOD-02, RR-VIS-04 |
| Caps at seams | caps only on first/last chunk | RR-S-MESH-06 |
| Mesh rail seam vertices differ (004.4) | segments cut at `D_c` in both chunks; crossings only on original edges; exact station `S_c` | RR-M-CM-SEAM-01 (32/32 vertices bit-identical), RR-S-CM-SEAM-01 |
| Gaps at mesh segment boundaries (004.4) | canonical boundary double `d_{k+1}`; end loop canonicalized to start loop | RR-M-CM-SEAM-03/04, RR-S-CM-SEAM-03 |
| Mesh UV jumps (004.4) | integer tile span per segment, integer per-chunk segment offset | RR-M-CM-SEAM-05 |
| Mesh partition dependence (004.4) | global segment grid on d, never per chunk | RR-M-CM-REP-04, RR-M-CM-PART-01 |

### 3.1 Mesh rails in the shared chunk system (004.4 extension, RR-D31)

There is no separate chunk system for imported rail meshes. The partition, origins, AABBs, hashes and ownership rules above apply unchanged. Specific rules (CUSTOM_RAIL_MESH_DEFORMATION §6.3, §7):

- **Segment grid.** Segment boundaries `d_k` form a global grid on the visual range, independent of chunk boundaries. A segment crossing `D_c` is cut by the seam plane in both chunks; each keeps its half.
- **Ownership.** Continuous geometry, as for profile rings: the seam cut loop belongs to both chunks and is bit-identical. Triangles lying exactly in a plane ξ = const belong to the half-open piece `[lo, hi)`.
- **Coincident boundaries.** A segment boundary within 1e-9 m of `D_c` is the seam itself; no extra plane.
- **AABB.** From all deformed vertices (exact, computed after generation) — no prediction from the source bounding box needed.
- **Hashes.** `VisualHash` includes the mesh source hash and deformation parameters; `GeometryHash` is unchanged. Partial regeneration therefore works per chunk exactly as for profile rails. `StretchToFit` depends on the whole visual range: changing the range length changes λ and hence every chunk of that range (expected, the visual hash covers the range length for this mode).
- **Budgets.** Predicted vertex count per chunk from segment count and cut planes feeds the existing deterministic split (MESH_GENERATION §8).

## 4. Operating modes

### 4.1 Preview mode (Build 004)

One `ARailwayTrackPreviewActor` with one `URailwayTrackRenderComponent`, which owns one static mesh component per chunk and ISM components per (chunk, asset). All chunks of the alignment are generated (no distance streaming). Intended for ≤ 10 km. Not World Partition-streamed.

### 4.2 Runtime-procedural streaming (004.8 implementation, opt-in)

The render component (or a later `URailwayTrackRenderSubsystem` holding several alignments) activates chunks whose AABB is within the load radius of any streaming source (player camera / `UWorld` streaming sources) and releases chunks beyond the unload radius. Generation runs on workers; game-thread finalization is budgeted per frame (PERFORMANCE_STRATEGY §4). Chunks stay deterministic, so a re-generated chunk is identical to its previous version. LWC: positions are double until the chunk origin; components carry double world transforms.

### 4.3 Baked, World Partition-streamed (later build; interfaces fixed now)

An editor bake converts each chunk to persistent assets (rail/bed `UStaticMesh` with Nanite after RR-O05, ISM data) inside one `ARailwayTrackChunkActor` per chunk, placed at `RouteToWorld(100·O_c)`, spatially loaded by World Partition and eligible for HLOD. The bake records `FChunkKey`; a re-bake regenerates only chunks whose geometry or visual hash changed. Requires the track geometry asset decision (RailwayTrack O-01) because baked chunks must reference persistent alignment data.

## 5. Partial regeneration and reuse

1. An edit (alignment data, visual definition, settings) produces a new immutable alignment or compiled visual.
2. Re-partition. For each chunk compute `GeometryHash = HashAlignmentRange(S0, S1)` and `VisualHash`. The geometry hash covers Before and After frames (Station, Origin, ReferencePoint, Basis, Heading, Grade, Curvature, Cant, Distance) at every breakpoint returned by the breakpoint-only `SampleStations(S0, S1, 1e300, 1e300)`, plus both ends (API_SPECIFICATION §3.7). It uses only the public RailwayTrack API; no private element descriptors.
3. Chunks whose key is unchanged keep their components (no work). Changed chunks regenerate. Chunk indices that no longer exist are released.
4. With derived start poses, a plan-length edit moves all downstream geometry; the hashes detect this and downstream chunks regenerate (correct, not optimizable without explicit poses).
5. `InvalidateStationRange` forces chunks overlapping the range even if hashes match (editor live preview, debugging).

Mesh data reuse across chunks (identical straight chunks) is not attempted in Build 004: identical geometry at different positions differs in UV offsets and origins. Instanced straight-chunk reuse is a measured-need optimization (PERFORMANCE_STRATEGY §6).

## 6. Visibility

- Chunk components use their AABB for frustum and distance culling; `CachedMaxDrawDistance` per chunk from render settings (rails far cull distance, fasteners earlier).
- ISM uses GPU-Scene per-instance culling; HISM selectable (UNREAL_RENDERING_BACKEND §2).
- Shadows: rails and sleepers cast dynamic shadows by default; fasteners optionally not (setting).

## 7. Large routes

| Concern | Handling |
|---|---|
| Geometry memory | RailwayTrack alignments < 2 MB per 200 km (measured 1,888,902 bytes, 10,000 elements, 003.10). Never streamed. |
| Mesh memory | LOD0 ~2.4 MB/km (estimate, MESH_GENERATION §8) → only loaded chunks resident; 100 km fully resident would be ~240 MB LOD0 and is not a supported mode |
| Coordinates | double route-local, chunk-local float32, LWC world transforms |
| Several alignments | one render component per alignment in Build 004; network-level management with Build 008 topology |

## 004.8 implementation

For validation, controls and known differences from this specification see [the streaming report](BUILD004_08_VALIDATION.md). Both switches default off for existing levels. The preview actor pumps the render component on the game thread. Native hosts using async or streaming mode must call PumpStreaming with a world-space view location each tick. Supply updated alignment and visual snapshots via SetAlignment and RequestRebuild when source data changes. InvalidateStationRange operates on the current snapshot and includes both seam owners.
