# RailwayGeo — DGM/DEM processing and terrain generation

Status: Build 005.1 specification (proposed). Raster math: [MATHEMATICS §7–9](MATHEMATICS.md). Unreal specifics: [UNREAL_INTEGRATION](UNREAL_INTEGRATION.md). Streaming: [TERRAIN_STREAMING](TERRAIN_STREAMING.md).

## 1. Inputs

| Product | Meaning | Typical use |
|---|---|---|
| DGM1/DGM2/DGM5/DGM10 (German ATKIS-DGM) | Digital terrain model (bare earth) at 1/2/5/10 m | Near corridor (DGM1), middle/far bands (coarser) |
| DOM (digital surface model) | Includes buildings and vegetation | Never as terrain; reference for object heights (nDOM = DOM − DGM) |
| International DEMs (national LiDAR DTMs, Copernicus DEM, SRTM, …) | Varying resolution, often DSM-like | Far background; licence and DSM/DTM nature checked per dataset |
| Point-cloud-derived DTM | Gridded ground points | Gaps or newer data than official DGM ([POINT_CLOUD_PROCESSING](POINT_CLOUD_PROCESSING.md)) |

Resolution presets are data (`URailwayGeoSourceDefinition.NominalResolutionMeters`), not code paths.

## 2. Pipeline

```mermaid
flowchart TD
    A["source tiles (P, vertical CRS_src)"] --> B["read metadata, validate, NoData mask"]
    B --> C["vertical conversion to route vertical CRS<br/>(grid-based, e.g. GCG2016) — only if needed"]
    C --> D["mosaic index (bounds tree), overlap rules"]
    D --> E["route-frame target grid per level<br/>(integer sample indices)"]
    E --> F["sample: target pos → geographic → P → bilinear / box filter"]
    F --> G["gap policy: keep NoData | fill from lower-priority source | fill from coarser level (flagged)"]
    G --> H["tile write: samples + mask + metadata + content hash"]
    H --> I1["Landscape generation (editor)"]
    H --> I2["runtime height field / streaming"]
```

## 3. Grid alignment rules

- Source sample positions follow the sample convention (PixelIsArea/PixelIsPoint, `xllcorner`/`xllcenter`). The import report shows the convention and its origin.
- Target grid lives in the route frame, anchored at `TileOriginRouteMeters`, sample k at `k·Δ_L` exactly. Because the route frame is rotated by ψ and differs from P by convergence and scale, source and target grids never coincide; resampling is unavoidable and documented in the accuracy budget.
- Tile overlap between source tiles: identical samples (same grid) are compared; differences strictly above 1 cm produce one RAS-OVERLAP warning per pair with both relative paths and maximum deviation. Check all aligned shared samples before cropping. The first valid file in saved import order wins, also across different resolutions. Skip NoData. Never blend conflicting heights.
- Missing data: NoData stays NoData by default. Filling is explicit and flagged per sample mask; it never runs silently.

## 4. Height queries

`IHeightField::HeightAt(X, Y)` (route frame): finest level available at that position, bilinear, returns `NoData`/`OutsideCoverage` explicitly, plus accuracy and flags. Geographic queries: `FRouteFrame::FromGeographic` first. Both are deterministic for a given manifest (`ManifestHash`; runtime snapshot `SnapshotId`).

RailwayTrack does not call terrain. The future RailwayEditor may (a) show the terrain profile under an alignment, (b) suggest vertical profile points, (c) report clearance between profile and terrain. Semantics (TRK-REV-9): the track profile z(s) is the profile reference line P(s) (centreline or low-rail running surface per `ECantPivot`); DGM is bare ground or existing formation, typically well below rail top. Suggestions and clearances therefore need an explicit **rail-top-over-terrain offset** parameter (no built-in default), name whether P(s) or the centre path C(s) is compared, check suggested grades against the TrackRule `MaxGradeRatio`, and are applied only as user-accepted profile-point edits in an editor transaction. Terrain never modifies the authoritative gradient (GEO-D11).

## 5. Accuracy chain (see VALIDATION_AND_TESTS §2)

source stated accuracy (e.g. DGM1 vertical accuracy from publisher metadata) ⊕ vertical transformation (0.02 m for EPSG:9925) ⊕ resampling (bilinear ≤ (Δx²|f_xx| + Δy²|f_yy|)/8) ⊕ Landscape quantization (step Scale.Z/128 cm, maximum error Scale.Z/256 cm plus float32 rounding) ⊕ Landscape LOD/collision (not a geometric authority). No number below the source accuracy is claimed.

## 6. Unreal Landscape generation (editor)

Facts from the installed UE 5.9.0 sources (UE-G07…G10, G12; checked independently by the RailwayRendering review):

- `ALandscapeProxy::Import(...)` is inside `#if WITH_EDITOR`; `ULandscapeEditorSubsystem` (LandscapeEditor module, `UE_EXPERIMENTAL(6.0, ...)`) offers `CreateLandscape`, `ImportHeightmapFromFile`, export functions. Creation and height import are **editor-only**; cooked games display, stream and query saved landscapes.
- Vertex resolution per axis = components × sections (1 or 2) × quads per section (7…255) + 1, ≤ 8192. In World Partition `CreateLandscape` uses the editor setting `WorldPartitionRegionSize` (default 16 components per axis, clamp 4–64; not raised without verification) and `WorldPartitionGridSize` 1–16 components per streaming proxy.
- `CreateLandscape`'s `Location` is the **centre** of the landscape; the actor is spawned at the min corner = Location − (C·S·Q/2)·Scale.XY.
- Heights: 16-bit, stored = 32768 + (z − Location.Z)·128/Scale.Z (cm), range Location.Z ± 256·Scale.Z; out-of-range values clamp silently, so the generator refuses them, including the merged generated + conformance height (005.7).
- `ImportHeightmapFromFile`/`SetHeightmapData` refuse World Partition landscapes with unloaded proxies, so a block is fully resident in the editor while written; each write is an undo transaction (roughly doubles memory).
- Engine ships `LandscapeHLODBuilder.cpp` and `LandscapeNaniteComponent.cpp`; Nanite components are limited per proxy (`NaniteComponentMaxSide`). Behaviour with generated blocks is NOT VERIFIED (005.7).

Strategy (GEO-D18, revised):

1. **Blocks** of 16 components × 1 section × 255 quads at 1 m = 4080 m (4081² vertices). The block lattice is anchored permanently at the route origin (block 0,0 starts at route 0,0), independent of the import extent (GEO-D25, owner decision 005.7). It is a separate concept from the data tile grid (GEO-D22); blocks are not required to align with L0 data tiles. Larger blocks (8161²) only after GEO-PB-07 measures peak editor memory and time at that size. 005.7 measured 4081²: 23–28 s and about 310 B peak editor memory per vertex (BUILD005_07_VALIDATION.md).
2. **Placement:** block min corner in W = RouteToWorld(100 · block min in R) (GEO-D21); pass `Location = min corner + Rot·((C·S·Q/2)·(Scale.X, Scale.Y), 0)` with Rot = RouteToWorld rotation (yaw-only for routes with Landscape terrain) and Location.Z = RouteToWorld translation Z + seam-group Z (EDITOR_INTEGRATION §5 rule 7); assert after spawning that the actor location equals the min corner (GEO-T-UE-LS-03).
3. **Seams between blocks:** border rows/columns are written from the same stored tile samples with one Location.Z/Scale.Z per seam group ⇒ **LOD0 vertex positions identical**. Not shared across separate landscapes (engine-verified by the rendering review): normal computation (each ALandscape has its own `ULandscapeInfo`), heightmap mip edge fixup and LOD transitions; different LODs on neighbours can open cracks. 005.7 verified identical LOD0 border heights; visible normal/LOD transitions remain and are investigated in 005.8 (owner decision). Candidate mitigations: overlap + skirt meshes along block borders, or block layout that keeps borders away from the track, plus a rule that artist edit layers within N quads of a border are authored across both blocks or forbidden.
4. **NoData:** Landscape vertices always hold a height. Generation is refused for blocks containing unfilled NoData (default, GEO-T-UE-LS-07) unless the user chooses (a) skipping incomplete blocks, (b) clipping each block to its largest rectangle of complete components (`ClipToValidData`, owner decision 005.7: preview of clipped components and of valid samples left uncovered, warning in report and confirmation, no invented heights), or (c) explicit fill with a flagged mask. **Technical limitation (005.7):** visibility-layer holes for NoData components are not implemented.
5. Heights are written through `IRailwayLandscapeWriter`: preferred `SetHeightmapData` with in-memory stored values on the named layer, read back and compared exactly; `ImportHeightmapFromFile` (single file) or `ALandscapeProxy::Import` as fallbacks with identical data. Layer order [0] Generated, [1] Conformance, [2+] Artist; hashes live on `URailwayGeoTerrainBlockComponent`; regeneration follows the in-place/layout-changing policy ([EDITOR_INTEGRATION §5–§6](EDITOR_INTEGRATION.md)).
6. Trimming: **technical limitation (005.7).** UE 5.9 keeps component deletion private to the Landscape editor mode, so components outside band + margin are not removed after creation. Generated landscapes are rectangles of components per block; corridor limiting skips whole blocks and `ClipToValidData` shrinks blocks to rectangles (TERRAIN_STREAMING §3).

Landscape is a **visual and collision** representation. Physics/track never use Landscape heights as authority. Visual track meshes have no collision (RR-D10); players walk on the Landscape or an optional simplified trackbed strip.

## 6a. Track corridor conformance — REN-REV-2

DGM1 contains the real formation and embankments; the authored profile, bilinear resampling and Landscape LODs will not match it exactly, so terrain can cross ballast shoulders or poke through sleepers, and distant Landscape LODs can cover far track LODs.

- A **conformance edit layer** (generated, separate from source heights) lowers terrain inside the trackbed footprint by a chosen clearance below the trackbed underside, with a blend to the shoulders. Footprint = the versioned `FTrackbedFootprint` (route-frame polyline, half-widths, underside offset, source hash; [EDITOR_INTEGRATION §9](EDITOR_INTEGRATION.md)) ± margin; RailwayGeoEditor consumes it without linking RailwayTrack. Optional cut-and-fill shaping is a later editor feature. It applies to L0 and to any mesh band under the track.
- Tests: GEO-T-UE-LS-06 (no terrain above the trackbed surface at Landscape LOD0 along the synthetic route) and GEO-T-UE-LOD-01 (worst Landscape LOD near the track at 0.5/1/2 km; poke-through recorded). Nanite landscape is evaluated as a mitigation for LOD poke-through in 005.7.
- Any trackbed skirt, terrain blend geometry or conform data in RailwayRendering would be a future change request to RailwayRendering; nothing in 005.x implies one.

## 7. Runtime alternatives

For distant bands or projects without Landscape: chunked static meshes generated from tiles (same pattern as RailwayRendering chunks) or Cesium (optional). Decision per band in [TERRAIN_STREAMING](TERRAIN_STREAMING.md).
