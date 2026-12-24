# RailwayGeo — decision register

Status legend (same as RailwayRendering): **Proposed binding** — implemented as written once the owner approves Build 005.1; changing it later needs an architecture review. **Recommendation** — default; may change by a measured spike in the named sub-build, recorded in BUILDLOG. **Open** — owner/data decision needed by the stated time. The owner approved GEO-O01, GEO-O02 and GEO-O17 for Build 005.2. Other open decisions retain their previous status.

## Decisions

| ID | Topic | Status | Decision | Needed by |
|---|---|---|---|---|
| GEO-D01 | Route frame from geography | Proposed binding | Local TM at the geographic origin (grid north = true north at origin) rotated by heading; Z = H − H0 in the route vertical CRS; no ENU/UTM/UE equivalence | 005.3 |
| GEO-D02 | Route projection scale | Proposed binding (default open: GEO-O07) | `RouteProjectionScaleMode` {Ellipsoid, GroundAtOrigin}; K0 = 1 + h0_ell/R_G (R_G = √(M0·N0)) computed once, stored in `RouteProjectionScaleFactor`, locked with the origin group, never recomputed on load; refused without geoid model unless user accepts a recorded approximation; migrated routes = Ellipsoid | 005.2 |
| GEO-D03 | Module structure | Proposed binding | `RailwayGeo` (Runtime: GeoCore + GeoUnreal), `RailwayGeoImport` (UncookedOnly), `RailwayGeoEditor` (Editor), Cesium as separate plugin; suggested sub-areas are folders, not modules | 005.2 |
| GEO-D04 | Independence | Proposed binding | RailwayTrack/Rendering/Physics never depend on RailwayGeo; no cycles | 005.2 |
| GEO-D05 | Vertical model | Proposed binding | separate horizontal/vertical CRS, `EHeightKind`, one route vertical CRS, conversions recorded | 005.2 |
| GEO-D06 | No silent assumptions | Proposed binding | unknown CRS/vertical CRS refused or user-assigned; null transforms only by registry or explicit acceptance with accuracy | 005.3 |
| GEO-D07 | Runtime math | Proposed binding | own validated GeoCore at runtime; PROJ only uncooked | 005.2 |
| GEO-D08 | Readers | Recommendation | own readers for KML/GeoJSON/GPX/CSV/ASC/XYZ/LAS; library for GeoTIFF (GEO-O04) and LAZ (GEO-O05) | 005.4–005.6 |
| GEO-D09 | Origin rebasing | Proposed binding | no world origin rebasing; LWC + the RailwayTrack `RouteToWorld` translation | 005.2 |
| GEO-D10 | Height access for tools | Recommendation (interface location: GEO-O06) | engine-free `IHeightField` in route frame with immutable snapshots (`SnapshotId`); terrain never writes track data | 005.5 |
| GEO-D11 | Geodata authority | Proposed binding | KML/DGM/LiDAR are references; never auto-converted into or overriding RailwayTrack geometry/gradient | all |
| GEO-D12 | Asset set | Approved (GEO-O01/O02) | GeoDefinition schema 2 (custom version, Legacy* text, exact-EPSG-only migration) + editor-only `URailwayGeoSourceDefinition` + cooked `URailwayTerrainDefinition` (→ Geo, one-way); CRS, tiles, point clouds, import settings as structs | 005.2 |
| GEO-D13 | Provenance | Proposed binding | mandatory provenance/licence per source; data files outside Content with hash manifest; no geodata committed | 005.4 |
| GEO-D14 | Cesium | Proposed binding | optional separate plugin; never required; terrain as background only. Imagery on the native Landscape is decided separately (RailwayEditor ED-B08/B09) | 005.9 |
| GEO-D15 | Epic GeoReferencing | Recommendation | optional interop and possible PROJ supplier for uncooked code; never authority | 005.3 |
| GEO-D16 | Web Mercator | Proposed binding | display/map tiles only; never metric authority | 006.6 (imagery), 007 (map) |
| GEO-D17 | Terrain tiling | Proposed binding | route-frame grids, integer sample indices, half-open ownership + shared border, nested levels ×4, content hashes; data tiles separate from ≤ 129² render sections whose quad count divides the tile edge (102 quads for 1020-quad tiles) | 005.5 |
| GEO-D18 | Landscape | Recommendation | 4081² blocks (8161² only after GEO-PB-07), Location = centre, one Location.Z/Scale.Z per seam group, LOD0-identical borders (normals/LOD not shared), NoData refused by default, generated + conformance edit layers; editor-only creation | 005.7 |
| GEO-D19 | Sample convention | Proposed binding | explicit PixelIsArea/PixelIsPoint handling, logged; misread is a test failure | 005.5 |
| GEO-D20 | Determinism | Proposed binding | fixed-order reductions, no time-dependent ordering; same-platform reproducible; cross-platform tolerances per quantity (≤ 1e-7 m geographic/ECEF, ≤ 1e-8 m route XY); no bitwise promise | all |
| GEO-D21 | Route placement | Approved (GEO-O17) | one rigid `RouteToWorld` per route shared by RailwayTrack, RailwayRendering and RailwayGeo; validator in RailwayGeoEditor; no offset in GeoDefinition | 005.2 |
| GEO-D22 | Data tile edge | Proposed binding, harmonized 005.7 | 1020 m × 4^L (L0 = 4 × 255 quads at 1 m) for imported data tiles. The data tile grid and the Landscape block lattice are separate concepts (GEO-D25); Landscape components are not required to align with data tiles | 005.5 |
| GEO-D25 | Landscape block lattice | Approved (owner, O-507-6) | Landscape blocks and components lie on a lattice anchored permanently at the route origin (block 0,0 starts at route 0,0), independent of the import extent and of the data tile grid | 005.7 |
| GEO-D26 | Terrain corridor | Approved (owner, Build 005.8 brief) | Default 3000 m on each side of the KML line (6000 m in total), adjustable per corridor. The KML selects terrain tiles and serves as route reference; it never creates or changes track. Tile plan, source assignment, coverage, hashes and generation state live in an editor-only manifest (`URailwayTerrainCorridorAsset`) | 005.8 |
| GEO-D27 | Block transitions | Implementation decision 005.8 | All blocks of a seam group share one non-zero engine LOD group key, so the engine matches LODs and patches border heights and normals. Heights are never changed to hide seams | 005.8 |
| GEO-D28 | Terrain streaming | Approved (owner, Build 005.8 brief) | Native World Partition only: Landscape streaming proxies, external actors, runtime grids and streaming sources. No own streaming system, no separate track tiles; RailwayRendering chunks stay | 005.8 |
| GEO-D23 | Track corridor conformance | Recommendation | generated conformance edit layer under the trackbed footprint; no RailwayRendering change | 005.7 |
| GEO-D24 | Seam identity | Proposed binding | border samples written once (data-level identity); queries use one owning tile | 005.5 |

Details (specifying sections): D01/D02 → [COORDINATE_SYSTEMS §4](COORDINATE_SYSTEMS.md), [MATHEMATICS §5](MATHEMATICS.md) · D03/D04 → [ARCHITECTURE §3](ARCHITECTURE.md) · D05/D06 → [VERTICAL_DATUMS](VERTICAL_DATUMS.md) · D07/D08 → [THIRD_PARTY_DEPENDENCIES §2](THIRD_PARTY_DEPENDENCIES.md) · D09/D21 → [COORDINATE_SYSTEMS §5](COORDINATE_SYSTEMS.md), [EDITOR_INTEGRATION §1](EDITOR_INTEGRATION.md) · D10 → [API_SPECIFICATION §4, §9](API_SPECIFICATION.md) · D11 → [GEO_DATA_IMPORT](GEO_DATA_IMPORT.md) · D12/D13 → [DATA_DEFINITIONS](DATA_DEFINITIONS.md) · D14 → [CESIUM_INTEGRATION](CESIUM_INTEGRATION.md) · D15 → [UNREAL_INTEGRATION](UNREAL_INTEGRATION.md) · D16 → [MATHEMATICS §11](MATHEMATICS.md) · D17/D22/D24 → [TERRAIN_STREAMING §2, §4](TERRAIN_STREAMING.md), [MATHEMATICS §8](MATHEMATICS.md) · D18/D23 → [TERRAIN_GENERATION §6, §6a](TERRAIN_GENERATION.md), [EDITOR_INTEGRATION §5](EDITOR_INTEGRATION.md) · D19 → [MATHEMATICS §7](MATHEMATICS.md) · D20 → [MATHEMATICS §12](MATHEMATICS.md).

## Owner decisions and open questions

| ID | Question | Default if unanswered | Blocking |
|---|---|---|---|
| GEO-O01 | **Approved by owner for 005.2.**  Approve `URailwayGeoDefinition` schema 2 and migration (DATA_DEFINITIONS §3)? | approved | no |
| GEO-O02 | **Approved by owner for 005.2.**  Approve two new primary asset types (`RailwayGeoSourceDefinition` editor-only, `RailwayTerrainDefinition`), the cooked data container `URailwayTerrainDataAsset`, their DefaultGame.ini scan rules and the optional `Terrain` field on `URailwayRouteDefinition`? | approved | no |
| GEO-O03 | PROJ supply for the uncooked module: A) engine GeoReferencing's PROJ 9.1.1, B) own pinned PROJ via vcpkg | A for 005.3 prototype, revisit before 005.10 | blocks 005.3 |
| GEO-O04 | GeoTIFF: A) libtiff (engine) + libgeotiff, B) GDAL CLI external converter only | A | blocks 005.5 |
| GEO-O05 | LAZ: laz-perf (Apache-2.0) vs LASzip (Apache-2.0) | laz-perf | blocks 005.6 |
| GEO-O06 | Put `IRailwayHeightField` into RailwayCore (public interface change)? | keep in RailwayGeo (RailwayCore owner recommends "no") | no |
| GEO-O07 | Default projection scale for new routes: GroundAtOrigin or Ellipsoid | GroundAtOrigin | no |
| GEO-O08 | Accept documented route TM scale error for long east-west routes (123 ppm at 100 km) or require origin placement rules | documented + wizard warning above 50 ppm | no |
| GEO-O09 | Who owns the per-frame game-thread streaming budget shared by track and terrain (shared RailwayCore scheduler contract vs host configuration)? Code sharing optional. | decide before 005.8 | blocks 005.8 |
| GEO-O10 | Where may licensed geodata live for tests (never in this public repo)? e.g. owner-local data root, private LFS repo | owner-local data root | blocks 005.10 |
| GEO-O11 | Licence review of third-party notices for editor distribution of the SDK | before first integration | blocks 005.3 integration |
| GEO-O12 | Start 005.9 Cesium when Cesium supports UE 5.9? | defer | no |
| GEO-O13 | Clarify LVermGeo point-cloud licence/fee before use | do not use | blocks real data in 005.6/005.10 |
| GEO-O14 | **Decided by the owner (Build 006.1 brief, 2026-12-24).** 005 RailwayGeo, 006 RailwayEditor, 007 RailwayMap, 008 Network & TrackRules, 009 Turnouts; complete list in ROADMAP | decided | no |
| GEO-O15 | Confirm terrain band defaults (TERRAIN_STREAMING §1) for the HSB project | defaults | no |
| GEO-O16 | When do RailwayRendering's baked World Partition track chunks (RR-O07) land relative to 005.8? Long routes need both. | before 005.8 | no |
| GEO-O17 | **Approved by owner for 005.2.**  Approve the route placement contract GEO-D21 (no independent moving/rotating of a georeferenced track host) with `ARailwayRouteAnchor` as the owner of `RouteToWorld` ([EDITOR_INTEGRATION §1](EDITOR_INTEGRATION.md)); the association of track hosts with an anchor is a later, separate change request to RailwayTrack/RailwayRendering | approved | no (host integration separate) |

Critical/High review findings were fixed in the documents; the contracts they depend on were approved by the owner for Build 005.2: GEO-O01/O02 (definition contract, incl. DEF-REV-1…7, CORE-REV-2, QA-REV-3), GEO-O17 (placement contract, incl. TRK-REV-1, REN-REV-1, EDT-REV-1). See [REVIEWS/BUILD005_01_REVIEW.md](REVIEWS/BUILD005_01_REVIEW.md).

## Build 005.3 implementation record

GEO-D01/D02/D07 retain local TM, physical H − H0 and the stored K0. Compute
GroundAtOrigin only from independently sourced ellipsoidal origin height with
ComputeGroundScaleFactor and record ScaleFactorSource before LockOrigin.
Loading never recalculates K0. GEO-O07 remains an authoring default decision.
GEO-O03 option A works on UE 5.9 Win64 x64 via the installed static archives
and offline engine database solely in RailwayGeoImport. Reassess portability
before 005.10. GEO-O11 notices are in the plugin. Editor redistribution still
requires owner review. No grid redistribution or change to GEO-O10.

## Build 005.4 implementation record

Local implementation decisions within GEO-D08/D11 and GEO_DATA_IMPORT. None of
them changes an approved owner decision.

- Vector results live on `URailwayGeoSourceDefinition::VectorData` (editor-only
  data, Kind `VectorReference`) and are not stored in a separate asset type. VectorReference sources
  may leave `VerticalCrs` empty (Kind None) for 2D data.
- KML MultiGeometry and GeoJSON GeometryCollection stay one multi-part feature. This deviates
  from the "flatten with group id" row in GEO_DATA_IMPORT §5.
- Duplicate source ids become `id~N` with a warning. The original stays in `SourceId`.
- Densification counts by route-frame length and interpolates in the source CRS.
  Original vertices are unchanged and flagged apart from inserted ones.
- Readers, ZIP and XML parsing are engine-free and own code (no `FXmlFile`,
  `FZipArchiveReader` or UE JSON) so that GEO-T-SEC fuzzing runs standalone.
- An empty GeoSource display name defaults to its id.
- Open for the owner: real KML/GPX samples and licences, EGM96 grid supply for
  KML absolute altitudes, and whether WGS 84 ↔ ETRS89 at 1 m should stay an
  explicit per-import acceptance.

## Build 005.7 owner decisions

Build 005.7 received a provisional GO WITH CONDITIONS from the owner (2026-12-22).

- **O-507-6 → GEO-D25:** the Landscape block lattice is permanently anchored at
  the route origin. The import tile grid (GEO-D22) and the block lattice are
  separate concepts.
- **O-507-1:** the trackbed footprint exporter is integrated later in
  RailwayTrack/RailwayRendering. 005.7 reads the versioned JSON format.
- **O-507-2:** visible block borders and normal/LOD transitions are
  investigated in Build 005.8.
- **O-507-3:** official neighbouring DGM1 tiles are tested in the Real Route
  Validation (005.10), with the data kept outside the repository (GEO-O10).
- **O-507-4:** HLOD and Nanite for generated landscapes are deferred.
- **O-507-5:** data edges can be clipped to fully valid, technically supported
  Landscape areas, with preview and warning, without invented heights and
  without silent data loss. Implemented in 005.7 as the NoData policy
  `ClipToValidData`.
- Missing NoData visibility holes and component trimming are documented
  technical limitations (TERRAIN_GENERATION §6).
- Cook/package validation of a generated World Partition map moves to 005.8.

## Build 005.8 owner decisions and implementation record

Owner decisions from the Build 005.8 brief (2026-12):

- Corridor 3000 m on each side by default, adjustable (GEO-D26).
- The KML selects geographic tiles and is a route reference. Tracks are laid
  manually later in RailwayEditor. No automatic track generation from KML.
- No separate track tiles in the style of TSW. RailwayRendering chunks stay.
- Native World Partition is preferred; no additional proprietary streaming
  architecture (GEO-D28).
- LiDAR, Cesium, HLOD and Nanite are out of scope. No new Blueprint interfaces.
- Additional distance bands and far resolutions (GEO-O15) need owner approval.
  The manifest stores a level per tile; only L0 (DGM1, 1 m) is generated.

Local implementation decisions:

- A tile holds one block of 4 x 4 components by default (GEO-D22, GEO-D25 stay
  separate concepts; 2 x 2 blocks per tile are supported).
- Selection includes tiles that only touch the corridor (1 mm tolerance).
- Heights are saved before the block record that declares them current.
- Blocks are never deleted or shrunk because source data disappeared.

Still open: **GEO-O09** (shared frame budget). RailwayGeo adds no per-frame
work in 005.8, so it did not block this build, but track and terrain together
are not measured. **GEO-O15** and **GEO-O16** are unchanged.

## Build 005.10 owner decisions and record

Owner decisions from the Build 005.10 brief (2026-12): a small connected test area
at Gernrode only; no download without approval; no generation of the whole
Selketalbahn; the 3000 m default stays; 005.6 and 005.9 stay deferred.

- **GEO-O10:** the test used the owner-local data root. No geodata in Git.
- **O-507-3:** closed. Four neighbouring official tile files were tested
  ([validation](BUILD005_10_VALIDATION.md)).
- **O-507-1:** still open. The footprint for the conformance layer was written by
  the test.
- **GEO-O09, GEO-O16:** still open. Track and terrain work together on 150 m, but
  that is too short to measure a shared budget, and baked track chunks do not exist.
- The conformance layer only lowers terrain. Embankments below a track that lies
  above the ground need a decision before the real route is built.
- A block counts as loaded only if every streaming proxy of it is registered.

Owner decisions of 2026-12-23:

- The download of exactly four official DGM1 tiles was approved and done; further
  downloads need a new approval.
- All four files may be imported, but only a small area around their common corner
  is generated.
- The validation of a real route KML moves to the later route construction. The
  default corridor of 3000 m per side stays.
- The owner does the manual editor validation later with the
  [quickstart](REAL_ROUTE_QUICKSTART.md). Until then it is pending.
- Build 006 RailwayMap can be developed independently of these postponed points. Superseded on 2026-12-24: RailwayEditor is Build 006, RailwayMap is Build 007.
