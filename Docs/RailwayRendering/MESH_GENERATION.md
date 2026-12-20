# RailwayRendering — mesh generation

Status: Build 004.1 specification (proposed, pending owner approval). Formulas are in [MATHEMATICS.md](MATHEMATICS.md) and are not repeated here. This document fixes the algorithmic steps, data layout and failure handling that Codex implements in 004.2–004.8. Rails from imported 3D meshes (Build 004.4 extension) follow §2a and §3a; their mathematics is in [CUSTOM_RAIL_MESH_DEFORMATION.md](CUSTOM_RAIL_MESH_DEFORMATION.md).

## 1. Pipeline per rebuild

```
Inputs (game thread)
  FRailwayAlignmentData / preset ──ToDesc──► FTrackAlignmentDesc ──Build──► shared_ptr<const FTrackAlignment>
  URailwayTrackVisualDefinition ──CompileTrackVisual──► FCompiledTrackVisualPtr (+ resolved asset pointers)
  DeriveGaugeParams (and compare with FRailwayAlignmentData gauge fields)
        │
        ▼
PartitionAlignment ──► FChunkRange[]   (station chunks, cached D0/D1, origins, geometry hashes)
        │
        ▼ for each dirty chunk (worker threads, independent)
  for each LOD:  SampleRenderStations ─► stations ─► EvaluateTrackFrames (sorted, batch) ─► frames
                 extrude right rail, left rail (mirrored), trackbed ─► FRenderMeshBuffers
  PlaceSleepers ─► PlaceFasteners ─► FRenderInstance[]
        │
        ▼ (game thread, budgeted)
  ToMeshDescription ×LOD ─► BuildTransientStaticMesh ─► UStaticMeshComponent (relative location 100·Origin)
  ISM per (chunk, asset): AddInstances(ToInstanceTransform)
```

## 2. Profile compilation (once per visual + gauge)

1. Validate the outline (DATA_DEFINITIONS §3 codes).
2. Apply inclination β, find the gauge face at −d_G, compute w0 and `H_seat` (MATHEMATICS §2.4).
3. Build the **ring layout** per LOD: walk vertices 0..n−1. A vertex becomes two ring entries (incoming edge end, outgoing edge start) if it is hard, if the material region changes at it, or if it is vertex 0 of a closed outline; otherwise one soft entry. Each entry stores (w, z) for the right rail, the 2D normal (edge normal or normalized sum of both edge normals), the 2D edge direction (for the binormal sign), perimeter coordinate and region.
4. Build strips: one per outline edge, `(outgoing entry of vertex j, incoming entry of vertex j+1, region)`.
5. Triangulate the outline once for caps (ear clipping on the CCW (u, v) polygon; the profile may instead provide explicit cap triangles in a later schema version).
6. Compute `MaxRadius = max(|w| + |z|)` over all rail and trackbed entries for the sampler.
7. Check LOD deviation: Hausdorff distance between LOD k and LOD0 outlines ≤ min(declared, ε_k).

Synthetic rail A (16 outline vertices: 10 hard including vertex 0, 6 soft of which 2 sit on material-region changes) yields 28 ring entries per rail (10 hard × 2 + 2 region splits × 2 + 4 soft single entries). Its LOD1 outline yields 26, synthetic bed A (6 hard vertices, open) yields 10. Values from the prototype.

## 2a. Rail mesh compilation (004.4 extension, once per visual + gauge)

1. Convert the mesh definition's `CompiledLods` into `FRailMeshDesc` (adapter, game thread).
2. Re-validate: finite values, index range, triangle count, segment extent, seam loops, slot indices (codes CUSTOM_RAIL_MESH_AUTHORING §6).
3. Gauge face at −d_G on the reference slice (or explicit), w0, `H_seat` over all vertices, foot centre (CUSTOM_RAIL_MESH_DEFORMATION §4.3).
4. Inclined bounding-box corners (u', v') for the sampler point set, sampled with `ε_s = 0.9·ε` (diagonal-edge reserve, CUSTOM_RAIL_MESH_DEFORMATION §6.1); `MaxRadius` from these corners and the trackbed.
5. Repeat plan per visual range (`PlanRailMeshRepeat`): anchor, λ, first/last segment index; `SegmentStretchExceeded` check.
6. Precompute per source triangle its ξ range and canonical edge keys; precompute `SourceSlices`.

## 3. Rings and vertices

For each station s_i of the chunk's station list (canonical `ETrackSide::After`, MATHEMATICS §9):

```
frame_i = EvaluateTrackFrames(...)[i]                       (C, P, T, R, U, φ)
d_i     = frame_i.Distance (or StationToDistance)           (for u)
for each ring entry (w, z, n, dir, p, anchor) of each section:
    sign = −1 for the left rail, +1 otherwise (w and n_u mirrored)
    X  = anchor==Track ? C + sign·w·R + z·U : P + w·Rh + z·U0
    N  = Normalize(sign·n_u·R + n_v·U)        (Level: Rh, U0; trackbed: authored left→right so N is negated to face up)
    Tx = Normalize(T − (T·N)·N)
    b  = sign(Cross(N, Tx) · Normalize(sign·dir_u·R + dir_v·U))
    uv0 = ((d_i − k_c·L_u)/L_u, p/L_v),   uv1 = (region, p/P_total)
    write float32(X − Origin), N, Tx, b, uv0, uv1
```

Vertex order: section-major, then ring-major, then entry order: `index = sectionBase + i·entryCount + j`. This makes ring i of a section a contiguous block, which the seam tests rely on.

## 3a. Mesh rail chunk generation (004.4 extension)

Per chunk, LOD and rail side (right σ = +1, left σ = −1), after the shared station list is known:

1. Segment indices `k` with `[d_k, d_{k+1}]` overlapping `[D_c, D_{c+1}]` (enumeration like the sleeper grid, MATHEMATICS §8.1, from the repeat plan).
2. Per segment: piece bounds, seam/clip planes, interior planes from the station list, snapping, plane budget (CUSTOM_RAIL_MESH_DEFORMATION §6.3).
3. Slab decomposition of the source triangles whose ξ range overlaps the piece; crossing vertices keyed by (canonical edge, plane); fan triangulation from the canonical vertex.
4. Vertex mapping with a per-(segment, key) cache: station from plane override, canonical boundary or `DistanceToStation`; frames and rates sorted by station and evaluated in batches; position, Jacobian normal, tangent, binormal sign (deformation §4, §5); UVs (§9); colours.
5. Admissibility μ at every distinct station from the four inclined bounding-box corners (once per station, both rails); errors stop the chunk.
6. Left rail: reverse triangle winding (deformation §5.5).
7. Caps on the first/last chunk of the range (deformation §7.4).
8. Sections: one per mesh material slot, in slot order, for both rails together (right rail triangles first, then left, per slot), so the section list is a pure function of the mesh.

Vertex order: segments in increasing k, per segment the source triangle order, per triangle the slab order; first occurrence of a key allocates the vertex. The order is a function of inputs only, which makes buffers deterministic (§10).

## 4. Indices

For each section and each consecutive ring pair (i, i+1) and strip (Out, In):

```
a = base + i·n + Out,  b = base + i·n + In,  c = base + (i+1)·n + In,  d = base + (i+1)·n + Out
authored right rail:            (a, c, b), (a, d, c)
mirrored left rail, trackbed:   (a, b, c), (a, c, d)
```

Caps (closed sections, only at `bFirst`/`bLast` chunks): separate cap vertices (normal ±T, tangent R, planar UV `(w/L_v, z/L_v)`), triangles per MATHEMATICS §5.4. Indices are 32-bit. Sections (material slots) are written as contiguous index ranges: all triangles of one slot are emitted together, so the index buffer is ordered by slot, then section, then ring.

Degenerate triangles (area < 1e-12 m²) are an internal error: they indicate coincident stations or zero-length edges that compilation and sampling must already have excluded.

## 5. Sleepers and fasteners

1. Grid indices k in the chunk's half-open distance range (MATHEMATICS §8.1) for the active visual range.
2. Batch `DistanceToStation` for all d_k (sorted, single cursor) and `EvaluateTrackFrames` at the resulting stations.
3. Sleeper reference transform: `X_k = C − H_seat·U`, basis (T, R, U). Variant: `SplitMix64(seed ⊕ k) mod variants`.
4. Fasteners (unless the sleeper mesh `bIncludesFasteners`): for each rail and each seat offset, position `X_k + (±(w0 + u'_fc) + ±o_lat)·R + o_vert·U`, same basis; the left-rail instance applies the mirror rule (rotate 180° about U if `bMirrorForLeftRail`).
5. Output `FRenderInstance` lists grouped by asset slot. The adapter converts each to an ISM-relative `FTransform` (position ×100, rotation from basis via `ToUnrealRotation` semantics, then `AssetToTrack`, then `−AnchorOffset`) and adds them with one `AddInstances` call per component.

Instance budgets per chunk are checked before submission (`InstanceBudgetExceeded`, error).

## 6. Trackbed

Compiled as an open section (no caps). Level-attached vertices use P, Rh, U0; track-attached use C, R, U (MATHEMATICS §2.1). Datum conversion happens at compile time. Hard/soft flags and regions work as for rails. UV u is the reference distance; v is the polyline length from the left toe divided by `TileLengthAcrossMeters`. The trackbed shares the chunk's station list with the rails.

## 7. LOD chain

Per chunk, LOD k uses its own station list (ε_k, θ_k, Δ_max,k) and the rail profile LOD k. All LODs of a chunk go into one transient `UStaticMesh` (one `FMeshDescription` per LOD) with explicit screen sizes from the visual's render settings; the fast-build default `0.75^k` is overridden. Sleepers use their assets' own LODs (or Nanite). Fasteners may be culled at a configurable `InstanceEndCullDistance` because they are small.

## 8. Buffer limits and memory

| Item | Limit / estimate |
|---|---|
| Vertices per chunk mesh | `MaxVerticesPerChunk` (default 500,000). Checked during `PartitionAlignment` from the predicted station count; an over-budget chunk is split at its station midpoint (snapped like any boundary) before generation, so the split is part of the partition and chunk indices stay a pure function of alignment and settings. Split chunks get ordinary consecutive indices; `FChunkKey` identity follows from (S0, S1). |
| Index format | 32-bit |
| Per-vertex GPU data (static mesh, full-precision UVs) | ~36 bytes (12 position, 8 packed tangent basis, 8 UV0 float, 8 UV1 float) — estimate, measure in 004.10 |
| CPU copy | the fast build keeps a CPU copy of vertex/index data (UNREAL_RENDERING_BACKEND UE-F10), roughly doubling resident mesh memory; measured in PT-05 |
| Prototype LOD0 density | 7,458 vertices per 100 m chunk for synthetic rail A + bed A at ε = 1 mm with R = 60–120 m curves (MATHEMATICS §11) |
| Mesh rails (004.4) | core constants: `MaxSourceVerticesPerSegment` 65,536 and 20,000 per metre (conversion), cut planes per segment piece `max(64, ceil(16·L_s/m))` with uniform dropping, `MaxSegmentsPerChunk` 20,000; predicted chunk vertices `N_seg·(V_src + 2·E·P̄)` with P̄ from breakpoint curvature (CUSTOM_RAIL_MESH_DEFORMATION §6.5) feed the existing split rule, which stops at 25 m chunk length or depth 4. Prototype: 1 m prism segments of synthetic rail A (56 vertices) on SYNTH-R60 give 57,650 vertices for both rails over 290 m (CUSTOM_RAIL_MESH_DEFORMATION §12) |
| Extra channels (004.4) | +8 bytes per extra UV channel, +4 bytes for colours, only when the mesh has them |

## 9. Failure handling

| Failure | Behaviour |
|---|---|
| Alignment build errors | no rendering; report forwarded with element IDs; debug drawing disabled |
| Gauge source mismatch | error, no rails/sleepers (trackbed still allowed) |
| Profile invalid | error, no rails; sleepers/trackbed still generated if their inputs are valid |
| Rail mesh missing, not converted or invalid (004.4) | error, no rails; sleepers/trackbed still generated (they use w0/H_seat only if the mesh compiled) |
| `InvertedDeformation` / `DeformationNearSingular` (004.4) | error for that chunk, with station and rail; other chunks proceed |
| Cut-plane budget reached (004.4) | `ToleranceNotMet` warning; coarser geometry kept |
| `ToleranceNotMet` | warning with station; geometry still produced |
| Track query status ≠ Ok inside a chunk | error for that chunk; other chunks proceed |
| Budget exceeded | split (vertices) or error (instances) |
| Missing mesh/material asset | instances of that asset skipped with warning; default material for missing materials |
| Cancellation | partial results discarded, no component changes |

## 10. Determinism

Same binary, inputs, settings and floating-point environment produce bit-identical float32 buffers and instance lists, independent of thread count, chunk processing order and partial vs. full regeneration (RR-M-DET-01 in Python; RR-S-DET-01 and RR-UE-DET-01 in C++). Cross-compiler or cross-platform bitwise equality is not promised (RailwayTrack MATHEMATICS §10).
