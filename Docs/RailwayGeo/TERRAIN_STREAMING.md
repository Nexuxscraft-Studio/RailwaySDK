# RailwayGeo — terrain tiling and streaming

> **Build 005.8 (implemented):** L0 is generated for a corridor of 3000 m on
> each side by default (GEO-D26) and streamed by native World Partition
> (GEO-D28). There is no RailwayGeo streamer, snapshot cache or far mesh at
> runtime. The bands L1 to L3 and the sections on mesh streaming below remain a
> proposal that needs owner approval (GEO-O15). See
> [BUILD005_08_VALIDATION](BUILD005_08_VALIDATION.md) and
> [TERRAIN_STREAMING_QUICKSTART](TERRAIN_STREAMING_QUICKSTART.md).

Status: Build 005.1 specification (proposed, revised after REN-REV-3/4/7/8/9/10/12). Implementation 005.8. All numbers are design estimates from the stated parameters, **not measurements**.

## 1. Corridor concept

| Band | Distance from centreline (default proposal) | Cell size | Source | Representation |
|---|---|---|---|---|
| L0 near | 0–250 m | 1 m | DGM1 (or local LiDAR DTM) | Landscape blocks (editor-generated, WP streamed) |
| L1 middle | 250–1500 m | 4 m | DGM1 box-filtered, DGM5 | **mesh sections only** (no second Landscape under L0) |
| L2 far | 1.5–8 km | 16 m | DGM10 / national DEM | mesh sections |
| L3 horizon | 8–30 km | 64 m | coarse DEM | mesh sections or optional Cesium |

Band widths are `URailwayTerrainDefinition` data (owner confirmation GEO-O15). The centreline is a reference line or an exported polyline of the RailwayTrack alignment (no module dependency).

## 2. Tile grid — GEO-D22

- Tile edge per level = **1020 m × 4^L** (L0 1020 m = 4 × 255 quads at 1 m; L1 4080 m; L2 16 320 m; L3 65 280 m). Levels nest exactly (parent index = ⌊ix/4⌋), and Landscape components of 255 quads at 1 m align with L0 tiles (4 components per tile edge). A 4080 m Landscape block (16 components × 255 quads, 4081² vertices) covers exactly 4 × 4 L0 tiles; a World Partition streaming proxy of 4 × 4 components covers exactly one L0 tile.
- `FTerrainTileKey {Level, Ix, Iy}`; samples per tile edge = 1020 (+1 shared border); route-frame bounds [Ix·E_L, (Ix+1)·E_L] × [Iy·E_L, (Iy+1)·E_L] from `TileOriginRouteMeters`; half-open ownership.
- Data tiles are separate from render sections (§4).
- Spatial index: tiles intersecting the band polygon of their level, stored sorted (Level, Iy, Ix). Content hash per tile (SHA-256 over samples + mask + metadata); unchanged inputs ⇒ identical hash ⇒ no rebuild.

## 3. Size and memory model (estimates)

Source data (16-bit samples, band area only, both sides, per km of route):

| Band | Width | Samples / route-km | Raw / route-km |
|---|---|---|---|
| L0 | 500 m | 0.50 M | 1.0 MB |
| L1 | 2.5 km | 0.16 M | 0.3 MB |
| L2 | 13 km | 0.05 M | 0.1 MB |
| L3 | 44 km | 0.01 M | 0.02 MB |

Landscape L0 is not band-shaped: `CreateLandscape` creates full rectangles of components. For a winding route a 4080 m block may contain 6–8× the corridor area. Mitigations: deleting components after creation is not possible through a public UE 5.9 API (verified in 005.7, documented limitation); use smaller blocks or 15-quad components for sparse corridors, corridor block skipping, or `ClipToValidData` at data edges. Landscape blocks follow the route-origin lattice (GEO-D25), separate from the data tile grid. Landscape residency was estimated at **10–16 bytes per vertex** (005.7 measured about 270 B retained and 310 B peak per vertex in the editor process for a 4081² block; runtime residency is measured in GEO-PB-09) (height+normal texture with mips, weightmaps, collision heightfield, plus Nanite data if enabled) — an estimate to be measured in GEO-PB-09. Example: a full 4081² block ≈ 16.7 M vertices ≈ 170–270 MB if fully resident; with components trimmed to a 500 m corridor ≈ 2 M vertices per 4 km ≈ 20–32 MB. The L0 budget in PERFORMANCE_STRATEGY §3 **assumes trimming**; untrimmed, a ~3 km World Partition loading range holds ≈ 27 proxies × 1.04 M vertices ≈ 280–450 MB (QA-REV-4). If 005.7 finds no trimming API, it uses 15-quad components or a smaller loading range and GEO-PB-09 re-derives the budget.

Far meshes at RailwayRendering's ~64 B per vertex: L1 band (2.5 km total width, both sides) around a 4 km viewer window ≈ 0.6 M vertices ≈ 40 MB; L2 within 8 km radius ≈ 0.8 M vertices ≈ 50 MB; L3 to 30 km ≈ 0.7 M vertices ≈ 45 MB at LOD0 (lower LODs smaller). Hence the far-mesh budget below (≈ 192 MB) supports L1–L3 to about 30 km at one LOD each; larger radii need lower LODs or Cesium.

Totals for 10/50/100/200 km (source raw, excluding Landscape overhead): ≈ 14/70/140/280 MB. A full DGM1 rectangle of 40 km × 20 km would be 1.6 GB raw — the corridor is required.

## 4. Render sections for meshes — REN-REV-3

- Far-band data tiles are split into render sections of at most **129 × 129 vertices** (16-bit indices) whose quad count divides the tile edge: for 1020-quad tiles, 102-quad sections (103² = 10.6 k vertices, 10 × 10 per tile). One section LOD is the unit of game-thread publication.
- At most one section LOD is published per streaming pump; target cost per section publication ≤ 0.5 ms (to be measured, GEO-PB-08). Large non-preemptible actions such as 1 M-vertex tiles are forbidden by construction.
- Section origin = section min corner rounded to 1 m in route frame; vertices are float32 offsets (chunk-local, same principle as RailwayRendering).
- Skirts belong to sections (vertical strips at section borders and at band transitions).

## 5. Streaming

- Distance-based priority from the active viewer(s) in route frame; hysteresis on load/unload radii per level.
- Worker tasks decode tiles and build section buffers; UObject work is budgeted on the game thread. Cancellation via generation ids (pattern of RailwayRendering RR-D15, re-implemented; no module dependency).
- Cache: LRU of decoded tiles with a byte budget; height queries use the current **snapshot** (API §4) and return `NotResident` instead of blocking; tools use async `RequestHeights`.
- **Radius coordination (REN-REV-10):** the World Partition loading range of terrain cells must be ≥ the track chunk load radius (RailwayRendering default 2000 m) + one L0 tile; the host sets both from one setting. GEO-PB-08 counts "track visible without L0 underneath" events.
- Determinism: boundaries, sample positions and contents are independent of streaming order; only residency changes.

## 6. Band transitions and overlap — REN-REV-8

- The L0 footprint is the set of **existing Landscape components** (after trimming), not the band polygon; masks for coarser bands derive from that set.
- Coarser meshes under finer coverage are kept (no residency-dependent holes) but lowered by a stated offset (default 2 m below the finer surface's minimum within the section) and hidden by depth; skirts close the gaps. A visual test covers an unloaded-L0 state (GEO-T-UE-STR-05).
- L1 is mesh-only; a Landscape L1 would need visibility-layer holes (which also remove collision) and is not proposed.
- Same-level seams: shared border samples written once (MATHEMATICS §8). Exact geometric continuity between Landscape (L0) and mesh sections is not promised; skirts and visual tests (005.8).

## 7. Budgets shared with RailwayRendering — REN-REV-9, CORE-REV-18

- RailwayRendering measured PT-07 peaks of 1.18–1.34 ms per actor tick with a 2 ms gate and no hard guarantee (one non-preemptible action per pump).
- Before 005.8 starts, the owner decides one per-frame game-thread streaming budget owner (a small shared scheduler contract in RailwayCore, or host configuration) — GEO-O09. Until then the terrain publish budget is 1 ms/frame p99 for RailwayGeo-named scopes, and GEO-PB-08 is measured as a **combined** gate: track + terrain + World Partition Landscape streaming work per frame on the same replay.
- Worker concurrency: one cap across both systems (default: rendering 8 slots, terrain 4 slots, total ≤ cores − 2) or independent caps with measured contention.

## 8. Reuse of RailwayRendering concepts

Reused as patterns: half-open ownership, chunk-local float origins, content hashes, generation ids, budgeted publication, distance streaming with hysteresis, stats counters. Not reused as code (no RailwayGeo → RailwayRendering dependency). Long routes beyond about 10 km also rely on RailwayRendering's planned baked World Partition track chunks (RR-O07), which became unscheduled by the renumbering; scheduling them relative to 005.8 is owner question GEO-O16.
