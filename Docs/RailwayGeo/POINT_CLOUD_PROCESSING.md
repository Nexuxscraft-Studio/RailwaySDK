# RailwayGeo — LiDAR and point cloud processing

Status: Build 005.1 specification (proposed). Implementation 005.6, editor/commandlet only (UncookedOnly). No automatic recognition or reconstruction of railway infrastructure is promised.

## 1. Data distinctions

| Data | Content | Role |
|---|---|---|
| DGM (DTM) | Interpolated bare-earth grid produced by the publisher from classified ground points | Primary terrain source |
| DOM (DSM) | Surface incl. buildings, vegetation, bridges | Object heights, never terrain |
| Raw/classified point cloud (LAS/LAZ) | Individual returns with class, return number, intensity, GPS time | Analysis, gap filling, features, verification |

Official DGM1 is usually derived from the same flights as the published point cloud; re-gridding ground points does not make terrain more accurate, it makes it *ours* (custom filters, newer flights, gaps). Default: use DGM1 for terrain, point clouds for features.

## 2. LAS model

- Versions 1.0–1.4, point data record formats 0–10. Fields used: X/Y/Z (scaled int32 × scale + offset — overflow and scale checks), intensity, return number / number of returns, classification, flags (synthetic, key-point, withheld, overlap in 1.4), scan angle, GPS time, RGB (formats 2/3/5/7/8/10).
- ASPRS classes relevant here: 2 ground, 3/4/5 low/medium/high vegetation, 6 building, 7 low noise, 9 water, 17 bridge deck (1.4), 18 high noise; publisher-specific classes are mapped via a per-source table, never assumed.
- CRS: GeoTIFF keys VLR (≤ 1.3) or OGC WKT VLR (1.4, mandatory for PDRF 6–10). Vertical CRS frequently missing → required from official metadata or user (VERTICAL_DATUMS §5).
- Sachsen-Anhalt publishes LAS 1.2, PDRF 3, typically 4–8 points/m² (LVermGeo page; [SELKETALBAHN_REFERENCE](SELKETALBAHN_REFERENCE.md)). PDRF 3 = 34 bytes per point → ≈ 136–272 MB uncompressed per km².

## 3. Processing architecture

```mermaid
flowchart LR
    F["LAS/LAZ files"] --> H["header + VLR scan<br/>(bounds, counts, CRS)"]
    H --> IDX["file-level spatial index<br/>(bounds tree)"]
    IDX --> CH["chunk reader (LAZ chunk table)<br/>bounded memory, cancellable"]
    CH --> FL["filters: class, return, flags,<br/>noise, clip polygon"]
    FL --> CELL["cell aggregation in route frame<br/>(per tile, e.g. 0.5–2 m cells)"]
    CELL --> O1["ground DTM grid (min/IDW/TIN per cell)"]
    CELL --> O2["nDSM, vegetation density, building masks"]
    CELL --> O3["profiles/cross-sections along a line"]
    O1 --> T["terrain tiles (same format as raster pipeline)"]
```

- Spatial index: per source, an R-tree/bounds list of files and LAZ chunks; per processing tile, a uniform cell grid in the route frame (cells are integer indices → deterministic). No global octree in memory.
- Chunking: work unit = (processing tile × source chunk); workers produce partial cell aggregates that are merged in a fixed order (sorted by chunk id) so results are deterministic regardless of thread timing.
- Downsampling for display: voxel-grid (one point per voxel by deterministic rule, e.g. lowest GPS time) — preview only.
- Memory: never hold a full file; cap = workers × chunk size (LAZ chunk default 50 000 points) × 64 bytes working set + per-tile aggregates (e.g. 1 km tile at 0.5 m cells = 4 M cells × ~16 bytes = 64 MB).
- Async: `UE::Tasks` in editor, cancellable per tile; commandlet path for CI and batch.

## 4. Later uses (research directions, unvalidated)

| Use | Approach | Validation need |
|---|---|---|
| Terrain creation / gap fill | ground class gridding, TIN interpolation | compare against official DGM1 on overlap |
| Embankments, cuttings | slope/curvature analysis of DTM along corridor, cross-sections | manual inspection |
| Building placement | building class footprints → masks; heights from nDSM | cadastral comparison (ALKIS) |
| Vegetation placement | density/height rasters from veg classes → PCG/foliage density maps | visual only |
| Track survey support | cross-sections along the reference line to locate ballast/rail heights | ground-truth survey data required; **no accuracy claimed** |

Detecting rails, platforms, signals or turnouts automatically requires validated algorithms and reference data; it is out of scope and not promised.

## 5. Limits and failure

Point count, file size, decompression ratio and scale/offset sanity limits (GEO_DATA_IMPORT §8). Corrupt chunks fail that chunk with a report; the tile is marked incomplete rather than silently filled.
