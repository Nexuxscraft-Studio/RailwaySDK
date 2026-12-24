# RailwayGeo — geodata import

Status: Build 005.1 specification (proposed); vector formats implemented in Build 005.4 (see §11). Implementation: vector formats 005.4, rasters 005.5, point clouds 005.6. All readers live in the UncookedOnly module `RailwayGeoImport`.

## 1. Format matrix

| Format | Class | Reader strategy (recommendation, GEO-D08) | CRS source | Height source | Sub-build |
|---|---|---|---|---|---|
| KML | vector | own XML reader on UE `FXmlFile` or a bounded SAX parser; no external entities | Always WGS 84 lon/lat (KML 2.2 spec) | `altitudeMode` + altitude | 005.4 |
| KMZ | vector | ZIP container (UE `FZipArchiveReader` if available in UncookedOnly context, else minimal reader); `doc.kml` or first `.kml` | as KML | as KML | 005.4 |
| GeoJSON | vector | UE JSON reader | RFC 7946: WGS 84 lon/lat; legacy `crs` member accepted only with explicit user confirmation | optional third coordinate = height above the WGS 84 ellipsoid (RFC 7946 §4), `Approximate` | 005.4 |
| GPX | vector | XML | WGS 84 | `<ele>` (GPX 1.1: metres, datum not stated → `LocalUnspecified` until assigned) | 005.4 |
| CSV | vector/points | own tokenizer; column mapping in options | user-chosen CRS (mandatory) | user-chosen vertical CRS or none | 005.4 |
| ASCII Grid (.asc) | raster | own parser (header `ncols`, `nrows`, `xllcorner|xllcenter`, `cellsize|dx/dy`, `NODATA_value`) | `.prj` sidecar (WKT) or user | user/metadata | 005.5 |
| XYZ raster | raster | own parser; detect regular grid, sort order, spacing; reject irregular | user/metadata (official XYZ files have none) | user/metadata | 005.5 |
| GeoTIFF | raster | library (libtiff + libgeotiff, or GDAL as optional tool) — GEO-O04; sample convention per backend (MATHEMATICS §7) | GeoKeys (EPSG codes or user-defined), `.prj`/`.aux.xml` | VerticalCSTypeGeoKey if present, else metadata/user | 005.5 |
| LAS 1.0–1.4 | point cloud | own reader for header/VLR/point records | GeoTIFF VLR (≤1.3) or OGC WKT VLR (1.4) | often missing → required from metadata/user | 005.6 |
| LAZ | point cloud | laz-perf (Apache-2.0) behind `IPointDecoder` — GEO-O05 | as LAS | as LAS | 005.6 |
| E57 | point cloud | later; libE57Format (BSL-1.0) candidate | per scan pose | — | later |
| DGM/DOM products | raster | product = format + metadata; product presets (resolution, CRS, sample convention) are **data**, not code | | | 005.5 |

## 2. Format detection

1. Extension gives a hint, never the decision.
2. Magic bytes: TIFF `II*\0`/`MM\0*` (BigTIFF `II+\0`), LAS `LASF`, ZIP `PK\3\4` (KMZ), XML prolog + root element (`kml`, `gpx`), JSON object with `type` (GeoJSON), ASC header keywords, XYZ numeric triplets.
3. Ambiguity (e.g. CSV vs XYZ) → ask the user; record the choice in the source definition.

## 3. Metadata extracted

Bounds (source CRS), CRS (horizontal, vertical, epoch), units, sample convention, resolution, NoData value, data type, point count/classes/returns (LAS), feature counts and geometry types (vector), acquisition dates when present, file hash and size. The import report lists every value and **where it came from** (file, sidecar, preset, user).

## 4. Import options (per kind)

- Raster: NoData override, sample-convention override (only with confirmation), vertical CRS assignment, scale/offset, clip polygon, target levels.
- Point cloud: class filter (ASPRS codes), return filter, withheld/overlap flags, intensity normalisation (display only), spatial subset, max points per chunk.
- Vector: feature filter (folder/name/regex), altitude-mode policy, densification step for reprojection (default 10 m), simplification tolerance (display only).
- CSV: delimiter, decimal separator, column mapping, axis order, units, CRS, vertical CRS.

## 5. KML specifics

| KML element | Mapping |
|---|---|
| Document/Folder hierarchy | `FGeoFeature.Path` (e.g. `Selketalbahn/Strecke`), preserved for filtering |
| Placemark name/description/ExtendedData | attributes (description stored as plain text; HTML never rendered in editor without sanitising) |
| Point | point feature |
| LineString / LinearRing | polyline |
| Polygon (outer/inner boundaries) | polygon with holes |
| MultiGeometry | one multi-part feature (`GeometryCollection` or `Multi*` kind); 005.4 deviation, see §11 |
| `gx:Track`, `gx:MultiTrack` | polyline + timestamps (optional) |
| altitudeMode `clampToGround` / `relativeToGround` / `clampToSeaFloor` / `relativeToSeaFloor` | 2D reference (altitudes ignored or relative to an unknown surface → not used) |
| altitudeMode `absolute` | altitude kept as EGM96 height (EPSG:5773; OGC KML 2.2: relative to sea level, WGS 84 EGM96 geoid), class `Approximate`; explicit conversion required before profile use (test GEO-T-KML-07) |
| `NetworkLink`, external `href` | not followed (offline, untrusted) — reported |

Imported KML lines are **reference lines** in the route frame with accuracy class `Approximate` (null datum shift ETRS89↔WGS 84 at 1 m). They are never converted into RailwayTrack elements automatically (GEO-D11).

### 5.1 Later: from reference line to alignment suggestions (research, not promised)

Target: not planned in Build 006; the user lays track by hand in RailwayEditor. Research only. Pipeline candidates: (1) outlier detection (spikes, duplicate vertices, back-tracking via heading jumps > threshold); (2) simplification (Douglas–Peucker with tolerance from the stated source accuracy); (3) segmentation by curvature estimated from local circle fits; (4) fitting of straights (orthogonal regression) and arcs (Pratt or geometric circle fit; Kåsa alone is biased on short arcs); (5) a **joint** least-squares fit of straight–clothoid–arc–clothoid–straight sequences with the shift p ≈ L²/24R as a free parameter (a transition cannot be inserted while straight and arc both stay fixed); (6) identifiability rule: report the transition length as "not determinable" when p < k·σ_source (e.g. L = 30 m, R = 60 m gives p = 0.63 m, below metre-level KML noise); (7) output only RailwayTrack element kinds (Straight/Arc/Clothoid) validated by `FTrackAlignmentBuilder` for G0/G1/G2 at boundaries, with residuals, for user acceptance. Validation needs ground truth (surveyed alignments), which is not available; therefore no accuracy is claimed.

### 5.2 Engine-free import core

Parsers and processing kernels live in `RailwayGeoImport/Private/ImportCore/` (standard C++, no UE types, same forbidden-token scan as GeoCore) so they can be unit-tested and fuzzed standalone; the UE adapter (file IO via `IFileHandle`, progress, settings, assets) is thin. Commandlets that need no Landscape live in RailwayGeoImport (its Build.cs must not depend on UnrealEd); Landscape commandlets live in RailwayGeoEditor.

## 6. Large files

- Streaming reads with bounded buffers; rasters read by tile/strip; LAS/LAZ by chunk (LAZ chunk table).
- Limits (configurable, defaults in PERFORMANCE_STRATEGY §3): max dimensions, max points, max decompressed size, max XML depth/element count, max string length.
- Progress: `FGeoProgress` with phase, done/total units, bytes; reported to `FScopedSlowTask` in the editor and to stdout in commandlets.
- Cancellation: `FGeoCancelToken` checked per chunk; partial outputs are discarded atomically (write to temp, rename on success).

## 7. Validation and error handling

Each reader returns a structured report (`Info`, `Warning`, `Error` with codes). Hard errors: unknown CRS (unless user assigns), unknown vertical CRS for height data, non-finite values, inconsistent dimensions, irregular XYZ grids, bounds outside the CRS area of use by more than a margin, missing licence/attribution in the source definition. Warnings: aligned source samples differing by more than 1 cm (RAS-OVERLAP, first valid file wins), NoData coverage > threshold, sample convention inferred from preset, approximate datum shift, duplicate vertices.

## 8. Untrusted input (security)

- Treat every file as hostile: integer overflow checks on width×height×bytes, header offsets inside file size, VLR lengths bounded, decompression ratio limits (zip bombs), no external entity resolution in XML (XXE), no network access (`NetworkLink`, remote `href`, PROJ network disabled), no path traversal when unpacking KMZ (reject `..`, absolute paths).
- Fuzz targets for each reader in 005.4–005.6 (corpus of truncated/corrupted files) — VALIDATION_AND_TESTS GEO-T-SEC-*.
- Libraries are pinned versions with known CVE status reviewed at integration (THIRD_PARTY_DEPENDENCIES §4).

## 9. Provenance and licences

Every import creates or updates a `URailwayGeoSourceDefinition` whose `Provenance` must be complete before terrain generation runs (`LicenseMissing` otherwise). The editor collects attributions of all sources used by a route into an attribution list for credits screens and map overlays. Licence texts are linked, not copied. Data files are not committed to the public repository; the manifest with hashes is.

## 10. Reimport

See DATA_DEFINITIONS §8 (reimport) and §6.1 (manifest). Import is deterministic given identical files, options and importer version; the settings hash is stored.

## 11. Build 005.4 implementation notes

Implemented and tested: [quickstart](VECTOR_IMPORT_QUICKSTART.md), [validation](BUILD005_04_VALIDATION.md).

- Readers are engine-free C++ in `RailwayGeoImport/ImportCore` (no `FXmlFile`, no UE JSON, own bounded XML/JSON/CSV tokenizers and a minimal ZIP reader). Raw deflate is injected: zlib via `FCompression` in UE, optional zlib in the standalone test. This keeps all format code fuzzable outside the engine (GEO-T-SEC).
- All formats produce one format-independent `FGeoVectorDataset`: stable ids (duplicates become `id~2`, `id~3` with a warning; `SourceId` keeps the original), geometry kind, parts, rings with holes, optional per-vertex height (`std::optional`, never 0 as a stand-in), times, attributes, folder path, source location, bounds, stated CRS with evidence, height mode and diagnostics with rule ids.
- MultiGeometry/GeometryCollection stay **one** feature with several parts instead of flattened features with a group id. Ids stay stable on reimport, and the folder path already serves as the filter key. Nested GeometryCollections are flattened into parts with an info diagnostic.
- KMZ main document: `doc.kml`, else the first root `.kml`, else the first `.kml`. Other entries are listed as embedded resources and never imported.
- Transformation only via `ICrsTransformer` (005.3) to the route 2D CRS (4258 or 4326), then `FRouteFrame::FromGeographic`. CSV needs an explicit CRS. KML/GPX/GeoJSON are fixed to WGS 84 and refuse a conflicting assignment. WGS 84 ↔ ETRS89 needs explicit acceptance of EPSG:1149 with its stated accuracy.
- Densification (default 10 m, 0 = off): the route-frame length of each segment gives the subdivision count; inserted vertices are interpolated linearly in the **source CRS** and transformed like the originals. A straight source-CRS segment (lon/lat or UTM) is therefore followed in the route frame instead of being reduced to its chord. Inserted vertices carry `DensifiedFlag`; originals stay bit-identical to a run without densification.
- Results are stored on the `URailwayGeoSourceDefinition` (`VectorData`, editor-only data) with RouteGeo, origin group hash, transform descriptions, accuracy and diagnostics. An origin change makes the data out of date until reimport. Drawing refuses stale data.
- Corridor regions (`BuildVectorCorridor`) give route-frame capsules and a densified geographic envelope for the raster and point-cloud builds 005.5/005.6.
- Limitation (005.4): text formats are read whole (≤ 256 MB) and tokenised before the feature/coordinate limits apply, so peak memory can exceed the file size several times; there is no progress or cancellation yet. §6 streaming and §8 bounded memory remain targets for the vector readers.
