# RailwayGeo — architecture

Status: Build 005.1 architecture specification. Build 005.2 implements the [foundation](BUILD005_02_VALIDATION.md) under GEO-O01/O02/O17. See the [editor quickstart](EDITOR_QUICKSTART.md). Later roadmap stages remain proposals. Decision IDs (GEO-Dxx) and open questions (GEO-Oxx) are listed in [DECISIONS.md](DECISIONS.md). Facts checked in the installed engine sources are marked UE-Gxx ([UNREAL_INTEGRATION.md](UNREAL_INTEGRATION.md)).

Document map: [MATHEMATICS](MATHEMATICS.md) · [COORDINATE_SYSTEMS](COORDINATE_SYSTEMS.md) · [VERTICAL_DATUMS](VERTICAL_DATUMS.md) · [API_SPECIFICATION](API_SPECIFICATION.md) · [DATA_DEFINITIONS](DATA_DEFINITIONS.md) · [GEO_DATA_IMPORT](GEO_DATA_IMPORT.md) · [TERRAIN_GENERATION](TERRAIN_GENERATION.md) · [POINT_CLOUD_PROCESSING](POINT_CLOUD_PROCESSING.md) · [UNREAL_INTEGRATION](UNREAL_INTEGRATION.md) · [TERRAIN_STREAMING](TERRAIN_STREAMING.md) · [THIRD_PARTY_DEPENDENCIES](THIRD_PARTY_DEPENDENCIES.md) · [CESIUM_INTEGRATION](CESIUM_INTEGRATION.md) · [PERFORMANCE_STRATEGY](PERFORMANCE_STRATEGY.md) · [VALIDATION_AND_TESTS](VALIDATION_AND_TESTS.md) · [IMPLEMENTATION_ROADMAP](IMPLEMENTATION_ROADMAP.md) · [SELKETALBAHN_REFERENCE](SELKETALBAHN_REFERENCE.md) · [EDITOR_INTEGRATION](EDITOR_INTEGRATION.md) · [DECISIONS](DECISIONS.md) · [Reference/](Reference/README.md) · [REVIEWS/BUILD005_01_REVIEW.md](REVIEWS/BUILD005_01_REVIEW.md)

## 1. Purpose and scope

RailwayGeo is the geographic foundation of the SDK: coordinate reference systems, vertical datums, the transform between geographic data and the authoritative route frame, geodata import, terrain preparation and Unreal terrain integration. It must serve narrow, standard and broad gauge lines, tramways, metros, mountain railways, international routes and fictional routes without any geographic reference. The Selketalbahn (HSB) is the first consumer and test case; nothing in reusable modules may be specific to Germany, the HSB or metre gauge.

Non-goals for RailwayGeo: authoritative track geometry (RailwayTrack), meshes for track (RailwayRendering), the map UI (Build 007 RailwayMap), the route wizard UI (Build 006 RailwayEditor), recognition of railway infrastructure from point clouds.

## 2. Existing state (verified on master 1fb7e67)

| Item | State |
|---|---|
| `URailwayGeoDefinition` (RailwayDefinitions, schema 1) | `LatitudeDegrees`, `LongitudeDegrees`, `ElevationMeters`, `HeadingRadians` (clockwise from true north to route +X), `CRS` (FString, "projected CRS identifier"), `VerticalDatum` (FString). Validation: finite ranges, non-empty strings. The geographic datum of latitude/longitude and the meaning of the elevation are not specified. |
| `URailwayRouteDefinition` | `TSoftObjectPtr<URailwayGeoDefinition> Geo`, required. |
| RailwayTrack route frame | X forward, Y right, Z up, metres, double; planar 1:1, Earth curvature and deflection of the vertical ignored ([COORDINATE_SYSTEM §2](../RailwayTrack/COORDINATE_SYSTEM.md)); Unreal = ×100 without axis flip. |
| RailwayRendering | Merged up to Build 004.8 (PR #28, merge 1fb7e67). Station chunks with half-open ownership, chunk-local float32, content hashes, cancellable worker jobs with generation ids, budgeted game-thread publication. Known limits relevant to terrain: no hard frame-time guarantee; Build 004.4 dense-mesh cost; 004.7 1 km bed precision note (15 µm coordinate bound held, 10 µm vector threshold exceeded at 600 m); multi-hour soak and production-route performance NOT RUN ([BUILD004_08_VALIDATION](../RailwayRendering/BUILD004_08_VALIDATION.md)). Also relevant for terrain integration: provisional 5 m bounds margin before first generation; cooperative cancellation (placement and joins can delay teardown); editor asset resolution/fallback loads can block; `EstimatedBytes` is not residency; visual track meshes have no collision (RR-D10); the host actor transform is the single route-to-world source (UNREAL_RENDERING_BACKEND §7). RailwayGeo does not depend on RailwayRendering and does not redevelop it. |
| Plugin modules | RailwayCore, RailwayDefinitions, RailwayTrack, RailwayRendering (Runtime), RailwayRenderingEditor (Editor). No geo module. |
| UE 5.9.0 (CL 61469031) | Epic GeoReferencing plugin ships PROJ 9.1.1 with proj.db EPSG v10.076 (UE-G01…G04). |

## 3. Layered design

```mermaid
flowchart TD
    subgraph Runtime["Runtime (Shipping)"]
        GC["RailwayGeo / GeoCore (engine-free C++)<br/>ellipsoids, ECEF/ENU, TM, route frame,<br/>raster sampling, tiles, height fields, CRS descriptors"]
        GU["RailwayGeo / GeoUnreal<br/>definitions→runtime, UE cm, height service,<br/>terrain tile streaming, optional GeoReferencing interop"]
    end
    subgraph Uncooked["Editor + commandlets (UncookedOnly, never cooked)"]
        GI["RailwayGeoImport<br/>KML/KMZ/GeoJSON/GPX/CSV, ASC/XYZ/GeoTIFF,<br/>LAS/LAZ, CRS registry (PROJ), resampling, tiling"]
    end
    subgraph Editor["Editor"]
        GE["RailwayGeoEditor<br/>import UI, Landscape generation,<br/>wizard services, validation"]
    end
    OPT["RailwayGeoCesium (separate optional plugin)"]
    GC --> RC["RailwayCore"]
    GU --> GC
    GU --> RD["RailwayDefinitions"]
    GI --> GC
    GI --> RD
    GE --> GI
    GE --> GU
    OPT --> GU
    T["RailwayTrack"] -. "no dependency" .- GC
    R["RailwayRendering"] -. "no dependency" .- GC
```

| Module (proposal) | UE type | Depends on | Contains | Why separate |
|---|---|---|---|---|
| `RailwayGeo` | Runtime | Core, CoreUObject, Engine, RailwayCore, RailwayDefinitions | `GeoCore/` engine-free math and terrain model (same pattern as `TrackCore/`, `RenderGeometry/`); `GeoUnreal/` adapter, `URailwayGeoSubsystem` (world subsystem), `ARailwayRouteAnchor` (route placement owner, GEO-O17), terrain tile streaming | Shipping needs route↔geographic conversion, height queries and tile streaming, but no parser or third-party library |
| `RailwayGeoImport` | **UncookedOnly** | RailwayGeo, RailwayDefinitions; optional third-party (GEO-O03…O05); never UnrealEd | Engine-free `ImportCore/` (parsers, resampling, tiling, point-cloud kernels; standalone tests and fuzzing) + thin UE adapter; CRS registry adapter, datum/geoid transforms, provenance and manifests; commandlets without Landscape | Keeps parsers and third-party libraries out of cooked builds (smaller attack surface, licence notices, package size) and usable from commandlets/CI |
| `RailwayGeoEditor` | Editor | RailwayGeoImport, RailwayGeo, UnrealEd, Landscape, LandscapeEditor, DataValidation, … | Import dialogs, Landscape generation through `IRailwayLandscapeWriter` (editor-only engine API, UE-G07/G08), asset writes through `IGeoAssetWriter`, wizard services, `UEditorValidatorBase` validators (registry, hashes, placement against the route anchor), migration commands ([EDITOR_INTEGRATION](EDITOR_INTEGRATION.md)); no dependency on RailwayTrack or RailwayRendering | Editor-only engine APIs |
| `RailwayGeoCesium` | separate optional plugin | RailwayGeo, Cesium for Unreal | Background terrain adapter | Cesium must never become a mandatory dependency (GEO-D14) |

The suggested GeoCore/GeoCoordinates/GeoImport/GeoRaster/GeoPointCloud/GeoTerrain/GeoUnreal split is kept as **folders**, not modules (GEO-D03): coordinates, raster and terrain math share types and would form cycles as modules; parsers and point clouds go to the uncooked module.

```text
Plugins/RailwaySDK/Source/
  RailwayGeo/
    Public/GeoCore/      GeoTypes.h Ellipsoid.h Geocentric.h TransverseMercator.h RouteFrame.h
                         CrsDescriptor.h VerticalDatum.h RasterGrid.h HeightField.h TerrainTiles.h GeoStatus.h
    Public/GeoUnreal/    RailwayGeoSubsystem.h RailwayGeoConversion.h RailwayTerrainStreaming.h
    Private/GeoCore/ Private/GeoUnreal/ Private/Tests/
  RailwayGeoImport/      Public/{Vector,Raster,PointCloud,Crs,Provenance}/ Private/...
  RailwayGeoEditor/      Public/ Private/
```

Dependency rules (binding once approved):

1. RailwayTrack, RailwayRendering and RailwayPhysics never depend on any RailwayGeo module. They continue to work with routes that have no geographic data.
2. Terrain heights reach track authoring through an engine-free height-field interface (GEO-D10). The future RailwayEditor depends on RailwayTrack and RailwayGeo and is the only place that combines them. RailwayGeoEditor does not depend on RailwayTrack or RailwayRendering either (QA-REV-2): placement validation compares generic actor transforms with the route anchor, and track-derived input arrives as the versioned `FTrackbedFootprint` ([EDITOR_INTEGRATION §1, §9](EDITOR_INTEGRATION.md)). Tests that need both sides (GEO-T-UE-PLACE-01) live in a test-only integration module created in 005.2.
3. No runtime module depends on RailwayGeoImport, RailwayGeoEditor, PROJ, GDAL, PDAL, LAZ libraries or Cesium.
4. No cycles: RailwayCore ← RailwayDefinitions ← RailwayGeo ← RailwayGeoImport ← RailwayGeoEditor. RailwayDefinitions never includes RailwayGeo/RailwayGeoImport headers; registry- and file-based validation runs in RailwayGeoEditor validators, not in `IsDataValid` (CORE-REV-2).
5. Route placement: RailwayGeo uses the RailwayTrack-compatible `RouteToWorld` held by the route anchor `ARailwayRouteAnchor`, which calls `URailwayGeoSubsystem::InitializeFromRoute`; it stores no second offset (GEO-D21, GEO-O17).

## 4. Core concepts

1. **Route frame R is authoritative** (unchanged contract). RailwayGeo defines how geographic data maps into it: a local Transverse Mercator projection centred at the geographic origin with grid north = true north at the origin, rotated by the route heading, and Z = physical height minus origin height in an explicit vertical CRS (GEO-D01, [COORDINATE_SYSTEMS §4](COORDINATE_SYSTEMS.md)). ENU, UTM and Unreal coordinates are never equated with it. Evidence: at 10 km the ENU tangent plane drops 7.82 m below the ellipsoid; UTM 32 at the Gernrode sample point has 1.688° convergence and −129.5 ppm scale (GEO-M-ROUTE-04, GEO-M-UTM-02).
2. **Horizontal and vertical CRS are separate, explicit and never guessed** (GEO-D05/D06). Unknown → import refused or flagged, never filled with a default.
3. **Six independent positions** — geographic origin, route coordinate origin, Unreal world origin, operational route start, track station zero and player spawn ([COORDINATE_SYSTEMS §6](COORDINATE_SYSTEMS.md)).
4. **Geodata is reference, not geometry.** KML lines, DGM heights and point clouds inform authoring; they never overwrite RailwayTrack alignment, profile or cant (GEO-D11).
5. **Runtime math is own, validated code; registry/datum work uses established libraries offline** (GEO-D07). Shipping contains no PROJ database.
6. **Terrain is a corridor product** with level bands, deterministic route-frame tile grids and shared border samples ([TERRAIN_STREAMING](TERRAIN_STREAMING.md)).
7. **Provenance and licence travel with every dataset** (GEO-D13). Attribution strings are generated from definitions, not typed by hand per map.

## 5. Data flow

```mermaid
flowchart LR
    S["Source files<br/>(outside Content, hashed)"] --> I["RailwayGeoImport readers<br/>metadata + CRS + vertical CRS"]
    I --> V{"validation<br/>CRS known? datum known?<br/>NoData? bounds? licence?"}
    V -- reject --> Rep["import report"]
    V -- ok --> T["transform to route frame<br/>(PROJ offline for datum/geoid)"]
    T --> RS["resample to route-frame tile grid<br/>(deterministic, levels)"]
    RS --> TC["terrain tile cache (derived, versioned, hashed)"]
    TC --> L["Editor: Landscape generation"]
    KML["KML reference + DGM files"] --> CM["Editor: corridor manifest<br/>tiles, coverage, hashes (005.8)"]
    CM --> L
    TC --> HF["Runtime: height field + streaming"]
    I --> REF["vector reference lines (route frame)"]
    REF --> ED["RailwayEditor (later): fitting suggestions"]
```

## 6. Threading, memory and failure model

Same principles as RailwayRendering, re-implemented locally (no module dependency): immutable snapshots for workers, generation ids for cancellation, budgeted game-thread publication, status codes instead of exceptions in core code, per-tile failure isolation. Import is streaming (chunked reads, bounded memory) with progress and cancellation tokens ([PERFORMANCE_STRATEGY](PERFORMANCE_STRATEGY.md)). All imported files are untrusted input ([GEO_DATA_IMPORT §8](GEO_DATA_IMPORT.md)).

## 7. What changes elsewhere

| Area | Change | Approval |
|---|---|---|
| RailwayDefinitions | `URailwayGeoDefinition` schema 2 (custom version, additive fields, migration), `GetCurrentSchemaVersion` per class, two new primary types (`URailwayGeoSourceDefinition` editor-only, `URailwayTerrainDefinition`), optional `Terrain` reference on `URailwayRouteDefinition` | Owner (GEO-O01, GEO-O02) |
| RailwayCore | None by default (GEO-O06 recommendation "no"); a shared streaming budget contract only if GEO-O09 decides so | Owner |
| RailwayTrack | No code or mathematics change. Doc cross-references in Track COORDINATE_SYSTEM §1/§2/§9.4 and the build numbers in Track ARCHITECTURE "Out of scope" (done in 005.1). Integration contract: a georeferenced route's track host uses the shared `RouteToWorld`. | — |
| RailwayRendering | No code change. Integration contract (single placement, validated by RailwayGeoEditor). Doc follow-ups by RailwayDocs in a separate change (listed in BUILDLOG 005.1, trigger GEO-O14): renumbering of "Build 005/005+" editor references, rescheduling of baked WP track chunks (RR-O07, GEO-O16). Possible future change requests only: trackbed/terrain conformance geometry (TERRAIN_GENERATION §6a), shared scheduler (GEO-O09). | Owner for follow-ups |
| Plugin descriptor | Three modules added in their sub-builds; Cesium stays outside | Owner per sub-build |

## Build 005.2 implementation boundary

RailwayGeo contains engine-free GeoCore and the GeoUnreal adapter. RailwayGeoTests joins the track and geo APIs in editor tests. The import module defines diagnostics only. RailwayGeoEditor supplies the new-set writer and explicit CRS and placement commands. RailwayDefinitions retains its dependency direction and owns the reflected data. The existing visual provenance type already occupies the Unreal name RailwayDataProvenance, so the geographic schema uses FRailwayGeoDataProvenance. License schemes follow DATA_DEFINITIONS §2.

Route registration uses the live anchor transform, keyed by route DefinitionId within the world. Keep non-spatial anchors outside switchable data layers. The generic placement comparison lives alongside the runtime registry, with selected-host checks in the editor. Track and rendering hosts still need manual alignment. Use the stored geodetic origin and clockwise true-north heading for later time-of-day integration. ENU is a tangent frame, never a substitute for the route projection. The immutable projection implementation and true azimuth wait for 005.3.
