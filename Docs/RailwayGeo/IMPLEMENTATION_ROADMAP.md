# RailwayGeo — implementation roadmap (Build 005.x)

Status: Build 005.1 proposal. Codex implements from 005.2 after owner approval. Each sub-build: feature branch, draft PR, evidence in BUILDLOG, tests of the sub-build plus regression of all earlier GEO suites. No separate "QA build" — validation is part of every step.

Numbering note: before 005.1 the root ROADMAP listed "005 Track editor" and "008 Geo and route wizard". It now lists 005 Geo, 006 Map and 008 Route wizard; the track editor and network entries await new numbers (GEO-O14). Update 2026-12-24: the owner set 006 RailwayEditor (with route wizard and track editor), 007 RailwayMap, 008 Network; see ROADMAP.

| Build | Scope | Depends on | Key deliverables | Exit evidence |
|---|---|---|---|---|
| 005.1 | Architecture & specification | — | this folder, Python reference, PROJ probe + archived oracle table, reviews | 47/47 reference checks (34 independent), live PROJ oracle, review register |
| 005.2 | Foundation | owner approval (GEO-O01/O02/O17) | `RailwayGeo` runtime module with `GeoCore/` (ellipsoid, ECEF, ENU, status/result types, raster view, tile keys, `GeoCoreApi.h`), `GeoUnreal/` subsystem stub using the shared `RouteToWorld`; `URailwayGeoDefinition` schema 2 (custom version, Legacy* fields, `GetCurrentSchemaVersion`); two new definition classes; `Scripts/Test-GeoCore.ps1`; placement validator stub | GEO-S-ELL/ECEF/ENU/INV, GEO-T-DEF-01..11, GEO-T-ED-01/03, GEO-T-UE-PLACE-01, Shipping link (GEO-T-UE-SHIP-01 partial), Editor+Shipping builds |
| 005.3 | Coordinate systems & georeferencing | 005.2, GEO-O03 | TM + route frame in GeoCore; `RailwayGeoImport` module with `ICrsTransformer` (PROJ), vertical transforms with registered grids (GCG2016 conversion tooling, data not committed), conversion helpers, wizard services for CRS/heading | GEO-S-TM/ROUTE/DIST/UTM, GEO-T-CRS/VERT, GEO-PB-01/02 |
| 005.4 | Vector import | 005.3 | KML/KMZ/GeoJSON/GPX/CSV readers, reference lines in route frame, provenance, debug drawing of reference lines | GEO-T-KML/VEC/META, GEO-T-SEC-01/05 |
| 005.5 | DGM/DEM & raster import, corridor tiles | 005.3, GEO-O04 | ASC/XYZ/GeoTIFF readers, mosaic, resampling to route grid, tile format + manifest, `IHeightField` from tiles | GEO-T-RAS/RES/TILE/DET, GEO-PB-03..05 |
| 005.6 | LiDAR & point clouds (deferred by the owner; 005.7 went ahead without it) | 005.5, GEO-O05, GEO-O13 | LAS reader, LAZ via laz-perf, filters, gridding to tiles, nDSM/density products, profiles | GEO-T-LAS/PC-MEM, GEO-T-SEC-04, GEO-PB-06 |
| 005.7 | Unreal Landscape generation (implemented, provisional GO WITH CONDITIONS; see `BUILD005_07_VALIDATION.md`) | 005.5 | `RailwayGeoEditor`: block layout, Scale.Z/Location.Z policy, height export/import, edit-layer regeneration, WP proxies | GEO-T-UE-LS/WP, GEO-PB-07 |
| 005.8 | Terrain tiling & World Partition (implemented for L0, GO WITH CONDITIONS proposed; see `BUILD005_08_VALIDATION.md`; far bands need owner approval) | 005.5 (+005.7 for L0) | level bands, far mesh chunks, streamer, caches, budgets, stats; from 005.7: block border normal/LOD investigation and cook/package of a generated World Partition map | GEO-T-UE-STR/LWC/SHIP, GEO-PB-08/09 |
| 005.9 | Optional Cesium integration | Cesium UE 5.9 support, GEO-O12 | separate plugin `RailwayGeoCesium` | interop tests; skipped if Cesium unsupported |
| 005.10 | Integration & real route validation | 005.4–005.8 | Gernrode test area with official data (licence confirmed), including neighbouring DGM1 tiles for Landscape generation (from 005.7), attribution list, end-to-end documentation | GEO-T-REAL-*, final review |

Order rationale: vector import (005.4) is independent of rasters and gives early value for the editor; point clouds (005.6) after rasters because they reuse tiles; Landscape (005.7) before streaming (005.8) because L0 uses landscapes; Cesium last and optional. 005.4 and 005.5 can run in parallel worktrees after 005.3 (disjoint files).

Out of scope for all 005.x: full RailwayEditor and route wizard UI, RailwayMap UI (now Build 007), automatic alignment fitting beyond research prototypes, infrastructure recognition, full Selketalbahn import, changes to RailwayTrack mathematics, Blueprint interfaces (unless approved).

## 005.2 start checklist

- a) **Normative sections:** API_SPECIFICATION §0–§5 and §10; DATA_DEFINITIONS §2, §3, §7, §9; COORDINATE_SYSTEMS §4–§5; EDITOR_INTEGRATION §1, §3, §4; UNREAL_INTEGRATION §5; VALIDATION_AND_TESTS §2 and §4; DECISIONS GEO-D01–D04, D07, D09, D12, D20, D21.
- b) **Files to create:** `Plugins/RailwaySDK/Source/RailwayGeo/` with `RailwayGeo.Build.cs`, `Public/GeoCore/` (`GeoTypes.h`, `GeoStatus.h`, `Ellipsoid.h`, `Geocentric.h`, `CrsDescriptor.h`, `RasterGrid.h`, `TerrainTiles.h`, `GeoCoreApi.h`), `Public/GeoUnreal/` (`RailwayGeoSubsystem.h`, `RailwayRouteAnchor.h`), `Private/Tests/`; `Scripts/Test-GeoCore.ps1` (standalone MSVC build of GeoCore tests, like the Track/Rendering scripts); `FRailwayDefinitionsCustomVersion`, schema-2 fields and `GetCurrentSchemaVersion` in RailwayDefinitions; the two new definition classes and `URailwayTerrainDataAsset` (declarations); a test-only integration module for GEO-T-UE-PLACE-01.
- c) **Reference sources:** GEO-S-ELL/ECEF/ENU port the values printed by `geo_reference.py` (GEO-M-ECEF-01…04, ENU-01/02 with the IOGP inputs in the script) and the `cart`/`enu` columns of `Reference/proj_oracle.txt` (13 points, 10 decimals).
- d) **Host config:** `Config/DefaultGame.ini` scan rules for `RailwayGeoSourceDefinition` (editor-only, NeverCook) and `RailwayTerrainDefinition` (DATA_DEFINITIONS §4/§5).
- e) **Gates:** owner approval of GEO-O01, GEO-O02, GEO-O17 recorded in BUILDLOG before code lands.
- f) **Not in 005.2:** Transverse Mercator and route frame (005.3), any PROJ/GDAL linking, importers, Landscape, streaming, Cesium.
