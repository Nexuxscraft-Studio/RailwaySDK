# Build 005.1 — review register

Status: all reviews of the Build 005.1 RailwayGeo specification, read-only subagent reviews on branch `feature/build005-01-geo-architecture`, 2026-12-20. Round 1: RailwayCore, RailwayGeo, RailwayTrack, RailwayDefinitions, RailwayRendering. Round 2 (after fixes): RailwayEditor, RailwayDocs, RailwayQA. Dispositions name the file/section where the fix lives (paths relative to `Docs/RailwayGeo/` unless stated). "Fixed" means fixed in the specification; nothing is implemented in C++.

## Counts

| Review | Critical | High | Medium | Low | Total |
|---|---|---|---|---|---|
| RailwayCore (CORE-REV) | 0 | 3 | 9 | 6 | 18 |
| RailwayGeo (GEO-REV) | 0 | 2 | 8 | 8 | 18 |
| RailwayTrack (TRK-REV) | 0 | 1 | 5 | 4 | 10 |
| RailwayDefinitions (DEF-REV) | 1 | 6 | 11 | 9 | 27 |
| RailwayRendering (REN-REV) | 0 | 4 | 10 | 5 | 19 |
| RailwayEditor (EDT-REV) | 0 | 7 | 10 | 4 | 21 |
| RailwayDocs (DOC-REV) | 0 | 2 | 8 | 11 | 21 |
| RailwayQA (QA-REV) | 0 | 1 | 9 | 16 | 26 |
| **Total** | **1** | **26** | **70** | **63** | **160** |

Dispositions: 153 fixed in the specification; 7 accepted, deferred or partly fixed (listed below). No Critical or High finding is open in the documents.

## Open Critical/High items → owner decisions

The fixes for these findings define contracts that need owner approval before 005.2:

| Owner decision | Findings it covers |
|---|---|
| GEO-O01 — `URailwayGeoDefinition` schema 2 and migration | DEF-REV-1 (Critical), DEF-REV-2/3/4, QA-REV-9 |
| GEO-O02 — new asset types, scan rules, `Terrain` field, `URailwayTerrainDataAsset` | DEF-REV-5/6/7, CORE-REV-2, QA-REV-3 |
| GEO-O17 — route placement contract with `ARailwayRouteAnchor` | TRK-REV-1, REN-REV-1, EDT-REV-1 |

QA verified the 17 round-1 Critical/High fixes: 11 addressed, 4 partly (DEF-REV-7, CORE-REV-1/2, REN-REV-4 → closed by QA-REV-3/-4/-13 and QA-REV-2), 1 unidentifiable only because this register was missing; QA-REV-9 tightened DEF-REV-1. Recommendation of the QA review: **GO-WITH-CONDITIONS** for owner architecture review, conditions met by the round-2 fixes recorded here.

## Not fixed in full

| ID | Severity | Disposition |
|---|---|---|
| CORE-REV-8 | Medium | Accepted as owner question GEO-O06 with default "no" (API §9) |
| CORE-REV-14 | Low | Deferred by design: GeoCore stays engine-free with suffixed doubles; revisit in 005.2 |
| DEF-REV-27 | Low | Deferred to 005.2 (DATA_DEFINITIONS §3.3) |
| REN-REV-13 | Medium | Deferred: separate RailwayDocs change listed in BUILDLOG; GEO-O16 |
| DOC-REV-8 | Medium | Partly fixed: Track ARCHITECTURE line fixed; Rendering references listed as BUILDLOG follow-up (trigger GEO-O14) |
| DOC-REV-20 | Low | Deferred to 005.2 (editorial) |
| DOC-REV-21 | Low | Partly fixed: MATHEMATICS §13; IOGP revision and ETRS89 drift source pending 005.3 |

## RailwayCore review (CORE-REV)

| ID | Severity | Finding | Disposition |
|---|---|---|---|
| CORE-REV-1 | High | Status/result types used UE types and lacked conventions | Fixed: API §0–§1 (std types, `TGeoResult` with optional storage, `EGeoStatus`/`EGeoImportStatus` split) |
| CORE-REV-2 | High | Registry validation in RailwayDefinitions would create a module cycle | Fixed: ARCHITECTURE §3 rule 4; DATA_DEFINITIONS §7.2/§7.3 (registry and file checks only in RailwayGeoEditor validators) |
| CORE-REV-3 | High | `IHeightField` thread safety and lifetime undefined | Fixed: API §4 immutable snapshots with `SnapshotId`; §5 thread-safe shared pointers |
| CORE-REV-4 | Medium | `GetRouteFrame()` lifetime during re-initialization | Fixed: API §5 shared pointer + generation counter |
| CORE-REV-5 | Medium | `TGeoResult<T>` required default-constructible `T` | Fixed: API §1 `std::optional` storage |
| CORE-REV-6 | Medium | Status naming inconsistent with existing modules | Fixed: API §1 (`IsOk`, `InvalidInput`) |
| CORE-REV-7 | Medium | Input validation unspecified | Fixed: API §2/§4 domain comments; GEO-S-INV-01 |
| CORE-REV-8 | Medium | `IRailwayHeightField` in RailwayCore | Accepted as owner question GEO-O06 with default "no" (API §9) |
| CORE-REV-9 | Medium | UncookedOnly module vs commandlets/CI usage | Fixed: ARCHITECTURE §3 table, UNREAL_INTEGRATION |
| CORE-REV-10 | Medium | Cross-platform 1e-9 m budget not meaningful | Fixed: MATHEMATICS §12, VALIDATION B1 (1e-7 m geographic/ECEF, 1e-8 m route XY; NOT RUN) |
| CORE-REV-11 | Medium | Bit-identical shared borders not guaranteed by independent computation | Fixed: GEO-D24 (border samples written once); GEO-M-TILE-02 labelled self-consistency |
| CORE-REV-12 | Medium | Performance limits and budgets incomplete | Fixed: PERFORMANCE_STRATEGY §2/§3 |
| CORE-REV-13 | Low | Units/naming suffixes | Fixed: API (M, Rad, Deg suffixes) |
| CORE-REV-14 | Low | Reuse of `RailwayUnits.h` in GeoCore | Deferred by design: GeoCore stays engine-free with suffixed doubles; revisit in 005.2 |
| CORE-REV-15 | Low | `FPSemantics = Precise` missing | Fixed: MATHEMATICS §12 |
| CORE-REV-16 | Low | Tile key hash unspecified | Fixed: API §4 `StableHash` (FNV-1a 64) |
| CORE-REV-17 | Low | Standalone build plumbing | Fixed: VALIDATION §1; IMPLEMENTATION_ROADMAP 005.2 checklist (`Test-GeoCore.ps1`) |
| CORE-REV-18 | Low | Streaming infrastructure duplicated with RailwayRendering | Fixed: TERRAIN_STREAMING §7; owner question GEO-O09 |

## RailwayGeo review (GEO-REV)

| ID | Severity | Finding | Disposition |
|---|---|---|---|
| GEO-REV-1 | High | GroundAtOrigin scale factor underspecified and not frozen | Fixed: GEO-D02, DATA_DEFINITIONS §3.1, COORDINATE_SYSTEMS §4; GEO-M-ROUTE-05/08 |
| GEO-REV-2 | High | GeoTIFF PixelIsPoint rule wrong when GDAL supplies the geotransform | Fixed: MATHEMATICS §7 per-backend rule; GEO-M-RAS-06 (illustration), real backends in GEO-T-RAS (005.5) |
| GEO-REV-3 | Medium | KML and GeoJSON vertical datums swapped | Fixed: VERTICAL_DATUMS §5, GEO_DATA_IMPORT (KML absolute → EGM96; GeoJSON z ellipsoidal) |
| GEO-REV-4 | Medium | ASCII grid north origin not derived | Fixed: MATHEMATICS §7; GEO-M-RAS-05 |
| GEO-REV-5 | Medium | Heading transfer and `TrueAzimuth` signature | Fixed: MATHEMATICS §5, API §3; GEO-M-ROUTE-07 |
| GEO-REV-6 | Medium | `k_total` double-counted k0 | Fixed: MATHEMATICS §5; GEO-M-ROUTE-06 |
| GEO-REV-7 | Medium | Trivial checks counted as evidence | Fixed: evidence classes printed per check (see QA-REV-5) |
| GEO-REV-8 | Medium | PROJ-EPSG check could pass vacuously | Fixed: required eligible count; probe fails on a missing operation |
| GEO-REV-9 | Medium | PROJ independence and evidence storage thin | Fixed: archived `proj_oracle.txt`, live regeneration, Reference/README |
| GEO-REV-10 | Medium | Landscape block and tile alignment inconsistent | Fixed: GEO-D22 (1020 m × 4^L) |
| GEO-REV-11 | Low | Resampling Jacobian incomplete, variation claim wrong | Fixed: MATHEMATICS §7.2 (corrected again by QA-REV-14) |
| GEO-REV-12 | Low | Evidence ranges overstated | Fixed: VALIDATION §3 |
| GEO-REV-13 | Low | Vertical registry details | Fixed: VERTICAL_DATUMS |
| GEO-REV-14 | Low | Source-tile edges with PixelIsArea | Fixed: mosaic sampler, MATHEMATICS §7.1; GEO-M-RAS-07 |
| GEO-REV-15 | Low | B5 bilinear bound imprecise | Fixed: VALIDATION B5, MATHEMATICS §7.1 |
| GEO-REV-16 | Low | Dynamic-datum route policy missing | Fixed: COORDINATE_SYSTEMS §7 |
| GEO-REV-17 | Low | Selketalbahn statements | Fixed: SELKETALBAHN_REFERENCE |
| GEO-REV-18 | Low | Editorial | Fixed |

## RailwayTrack review (TRK-REV)

| ID | Severity | Finding | Disposition |
|---|---|---|---|
| TRK-REV-1 | High | Two sources for route-to-world placement | Fixed: GEO-D21, COORDINATE_SYSTEMS §5, EDITOR_INTEGRATION §1; contract approval GEO-O17 |
| TRK-REV-2 | Medium | Heading transfer formula | Fixed: MATHEMATICS §5, API §3 |
| TRK-REV-3 | Medium | Ground vs ellipsoid; no RailwayTrack-facing section | Fixed: COORDINATE_SYSTEMS §4, §9 |
| TRK-REV-4 | Medium | Scale and offset fields | Fixed: DATA_DEFINITIONS §3.1 (locked scale factor, offset removed) |
| TRK-REV-5 | Medium | KML altitudeMode absolute | Fixed: GEO_DATA_IMPORT §5 (EGM96) |
| TRK-REV-6 | Medium | Fitting research section | Fixed: GEO_DATA_IMPORT §5.1 rewritten |
| TRK-REV-7 | Low | Frame wording | Fixed: COORDINATE_SYSTEMS §2/§4 |
| TRK-REV-8 | Low | Unreal conversion wording | Fixed: MATHEMATICS §6 |
| TRK-REV-9 | Low | Height query semantics | Fixed: TERRAIN_GENERATION §4 |
| TRK-REV-10 | Low | Track docs cross-references | Fixed: Track COORDINATE_SYSTEM §1/§2/§9.4 (body per QA-REV-8), ARCHITECTURE §7 |

## RailwayDefinitions review (DEF-REV)

| ID | Severity | Finding | Disposition |
|---|---|---|---|
| DEF-REV-1 | Critical | Schema detection by CDO-defaulted `SchemaVersion` loses data on resave | Fixed: DATA_DEFINITIONS §3.2 custom version (+ frozen defaults, QA-REV-9); approval GEO-O01 |
| DEF-REV-2 | High | `Validate` hard-codes schema 1 for all classes | Fixed: §3.2 `GetCurrentSchemaVersion` per class |
| DEF-REV-3 | High | Country-specific vertical token mapping at runtime | Fixed: §3.2, VERTICAL_DATUMS §6 (exact `EPSG:<int>` only) |
| DEF-REV-4 | High | Older builds would strip schema-2 fields | Fixed (specification): §3.2; engine behaviour checked by GEO-T-DEF-05 in 005.2 |
| DEF-REV-5 | High | Registry check in `IsDataValid` | Fixed: §7.2/§7.3 |
| DEF-REV-6 | High | Two-way Geo↔Terrain references | Fixed: §5 one-way Terrain → Geo |
| DEF-REV-7 | High | DataRoot, files and manifest for runtime streaming | Fixed: §4, §6.2; cooked `URailwayTerrainDataAsset` (QA-REV-3) |
| DEF-REV-8 | Medium | Primary asset IDs | Fixed: §4/§5 |
| DEF-REV-9 | Medium | GeoSource cooked | Fixed: editor-only type, NeverCook |
| DEF-REV-10 | Medium | `UnrealWorldOffsetCm` | Fixed: removed (GEO-D21) |
| DEF-REV-11 | Medium | `OriginEllipsoidalHeightMeters` zero sentinel | Fixed: replaced by locked factor + `ScaleFactorSource` |
| DEF-REV-12 | Medium | `ReferenceProjectedCrs` parsed from free text | Fixed: exact EPSG token only |
| DEF-REV-13 | Medium | Deprecated properties lifetime | Fixed: §3.2 |
| DEF-REV-14 | Medium | PostLoad marks packages dirty | Fixed: §3.2 (never) |
| DEF-REV-15 | Medium | Load-free validation list | Fixed: §7.1 |
| DEF-REV-16 | Medium | Path rules | Fixed: §4, §7.1 |
| DEF-REV-17 | Medium | Manifest format | Fixed: §6.1 |
| DEF-REV-18 | Medium | Module ownership of shared structs | Fixed: §2 (RailwayDefinitions header) |
| DEF-REV-19 | Low | CRS code type | Fixed: §2 |
| DEF-REV-20 | Low | Sentinel zeros | Fixed: `bHas…` flags |
| DEF-REV-21 | Low | Provenance fields | Fixed: §2 |
| DEF-REV-22 | Low | UPROPERTY specifiers | Fixed: §2/§3 |
| DEF-REV-23 | Low | Boolean semantics | Fixed: §3.1/§3.4 |
| DEF-REV-24 | Low | `HeightPolicy` enum | Fixed: removed (GEO-D11 binding) |
| DEF-REV-25 | Low | Three settings structs per source | Fixed: `FInstancedStruct` by `Kind` |
| DEF-REV-26 | Low | Definition tests | Fixed: §9, GEO-T-DEF-01..11 |
| DEF-REV-27 | Low | Root ARCHITECTURE "nine types" sentence | Deferred to 005.2 (DATA_DEFINITIONS §3.3) |

## RailwayRendering review (REN-REV)

| ID | Severity | Finding | Disposition |
|---|---|---|---|
| REN-REV-1 | High | Two sources for route-to-world placement | Fixed: GEO-D21; approval GEO-O17 |
| REN-REV-2 | High | Track/terrain interface unspecified | Fixed: TERRAIN_GENERATION §6a, GEO-D23, `FTrackbedFootprint` (EDITOR_INTEGRATION §9) |
| REN-REV-3 | High | Far-terrain tiles not publishable under the frame budget | Fixed: TERRAIN_STREAMING §4 render sections; GEO-PB-08; GEO-O09 blocks 005.8 |
| REN-REV-4 | High | Memory estimates ignore Landscape residency | Fixed: TERRAIN_STREAMING §3 (made conditional, QA-REV-4); GEO-PB-09 |
| REN-REV-5 | Medium | `CreateLandscape` takes the centre | Fixed: TERRAIN_GENERATION §6 (UE-G07) |
| REN-REV-6 | Medium | "No geometric seam" overstated | Fixed: TERRAIN_GENERATION §6 item 3 |
| REN-REV-7 | Medium | Tile grid vs Landscape geometry | Fixed: GEO-D22 |
| REN-REV-8 | Medium | Band transitions with Landscapes | Fixed: TERRAIN_STREAMING §6 |
| REN-REV-9 | Medium | Shared frame budget and worker pool | Fixed: TERRAIN_STREAMING §7; GEO-O09 |
| REN-REV-10 | Medium | Streaming radii not coordinated | Fixed: TERRAIN_STREAMING §1/§7 |
| REN-REV-11 | Medium | NoData has no Landscape representation | Fixed: TERRAIN_GENERATION §6 item 4 |
| REN-REV-12 | Medium | Far-mesh budget not derived | Fixed: TERRAIN_STREAMING §3, PERFORMANCE_STRATEGY §3 |
| REN-REV-13 | Medium | "RailwayRendering: None" hides follow-ups | Deferred: separate RailwayDocs change listed in BUILDLOG; GEO-O16 |
| REN-REV-14 | Medium | Landscape benchmark below allowed maximum | Fixed: GEO-PB-07 |
| REN-REV-15 | Low | WP component limit is a setting | Fixed: UNREAL_INTEGRATION |
| REN-REV-16 | Low | One seam group ties quantization to whole route | Fixed: per-seam-group policy, MATHEMATICS §9 |
| REN-REV-17 | Low | Round-trip test constraints | Fixed: GEO-T-UE-LS-01 |
| REN-REV-18 | Low | 004.x limitations partly carried over | Fixed: ARCHITECTURE §2 |
| REN-REV-19 | Low | HLOD/Nanite citations | Fixed: UNREAL_INTEGRATION |

## RailwayEditor review (EDT-REV)

| ID | Severity | Finding | Disposition |
|---|---|---|---|
| EDT-REV-1 | High | No owner of the single `RouteToWorld` | Fixed: EDITOR_INTEGRATION §1 route anchor; approval GEO-O17 |
| EDT-REV-2 | High | Wizard service API incomplete | Fixed: EDITOR_INTEGRATION §10 |
| EDT-REV-3 | High | Asset creation, undo and module split for imports | Fixed: EDITOR_INTEGRATION §2–§3 |
| EDT-REV-4 | High | `bOriginLocked` bypassable | Fixed: EDITOR_INTEGRATION §4; DATA_DEFINITIONS §3.1 `OriginGroupHash` |
| EDT-REV-5 | High | Origin change workflow undefined | Fixed: EDITOR_INTEGRATION §4 "Change Route Origin" |
| EDT-REV-6 | High | Edit-layer semantics (absolute vs additive) | Fixed: EDITOR_INTEGRATION §5 rules 4–5 |
| EDT-REV-7 | High | Experimental Landscape subsystem with silent errors | Fixed: EDITOR_INTEGRATION §5 rules 1–2 (writer interface, pre-validation, read-back) |
| EDT-REV-8 | Medium | Regeneration policy | Fixed: EDITOR_INTEGRATION §6 |
| EDT-REV-9 | Medium | Residency and undo for Landscape writes | Fixed: EDITOR_INTEGRATION §5 rule 6 |
| EDT-REV-10 | Medium | Placement validation with rotation | Fixed: EDITOR_INTEGRATION §5 rule 7; COORDINATE_SYSTEMS §5 |
| EDT-REV-11 | Medium | Validator cost | Fixed: EDITOR_INTEGRATION §7 |
| EDT-REV-12 | Medium | Import UX and reports | Fixed: EDITOR_INTEGRATION §8 |
| EDT-REV-13 | Medium | DataRoot mapping | Fixed: EDITOR_INTEGRATION §8 (`URailwayGeoDataSettings`) |
| EDT-REV-14 | Medium | Footprint source for conformance | Fixed: EDITOR_INTEGRATION §9 |
| EDT-REV-15 | Medium | RailwayMap support types | Fixed: EDITOR_INTEGRATION §11 |
| EDT-REV-16 | Medium | Subsystem assumes one route per world | Fixed: EDITOR_INTEGRATION §1; API §5 |
| EDT-REV-17 | Medium | Wizard step order | Fixed: EDITOR_INTEGRATION §10 |
| EDT-REV-18 | Low | `Sources` cooking | Fixed: EDITOR_INTEGRATION §12; DATA_DEFINITIONS §5 |
| EDT-REV-19 | Low | Heightmap file import details | Fixed: EDITOR_INTEGRATION §5 rule 3 |
| EDT-REV-20 | Low | Status lines and review-register references | Fixed: this register; ARCHITECTURE/DECISIONS updated |
| EDT-REV-21 | Low | Wizard rows for name/region and heading | Fixed: EDITOR_INTEGRATION §10 rows 1 and 8 |

## RailwayDocs review (DOC-REV)

| ID | Severity | Finding | Disposition |
|---|---|---|---|
| DOC-REV-1 | High | Review register missing; cited IDs undefined | Fixed: this file |
| DOC-REV-2 | High | Untracked `Content/` and `__pycache__` at risk of being committed | Fixed: explicit staging, `__pycache__` deleted, scripts run with `-B`; `Content/` untouched and not committed (owner to decide) |
| DOC-REV-3 | Medium | Root ARCHITECTURE "route-to-world offset" | Fixed |
| DOC-REV-4 | Medium | Track COORDINATE_SYSTEM §9.4 body (ENU input) | Fixed (doc-only) |
| DOC-REV-5 | Medium | THIRD_PARTY "40/40" | Fixed (47/47) |
| DOC-REV-6 | Medium | VERTICAL_DATUMS used `EGeoStatus` for import statuses | Fixed (`EGeoImportStatus`) |
| DOC-REV-7 | Medium | ROADMAP order, "first ten builds", Turnouts vs Network | Fixed: ROADMAP sub-table and dependency note |
| DOC-REV-8 | Medium | Stale build numbers in Track/Rendering docs | Partly fixed: Track ARCHITECTURE line fixed; Rendering references listed as BUILDLOG follow-up (trigger GEO-O14) |
| DOC-REV-9 | Medium | Licence sources without URLs; wrong section references | Fixed: THIRD_PARTY licence source table; references to SELKETALBAHN §2/§3 |
| DOC-REV-10 | Medium | 005.2 handoff too dense | Fixed: IMPLEMENTATION_ROADMAP "005.2 start checklist" |
| DOC-REV-11 | Low | GEO_DATA_IMPORT §10 reference | Fixed |
| DOC-REV-12 | Low | Heading level of §5.2 | Fixed |
| DOC-REV-13 | Low | Numbering note stale | Fixed |
| DOC-REV-14 | Low | Legacy row section reference | Fixed (§3.2) |
| DOC-REV-15 | Low | `ContentVersion` undefined | Fixed (`ManifestHash`/`SnapshotId`) |
| DOC-REV-16 | Low | Undefined API names | Fixed: API §10 |
| DOC-REV-17 | Low | PROJ-00 undocumented, run metadata | Fixed: Reference/README, VALIDATION §3 |
| DOC-REV-18 | Low | PERFORMANCE command flags | Fixed (`-I -B`) |
| DOC-REV-19 | Low | DECISIONS has no details pointer | Fixed: details line under the decision table |
| DOC-REV-20 | Low | No anchors in cross-references | Deferred to 005.2 (editorial) |
| DOC-REV-21 | Low | Incomplete citations | Partly fixed: MATHEMATICS §13; IOGP revision and ETRS89 drift source pending 005.3 |

## RailwayQA review (QA-REV)

| ID | Severity | Finding | Disposition |
|---|---|---|---|
| QA-REV-1 | High | Review register missing | Fixed: this file |
| QA-REV-2 | Medium | RailwayGeoEditor undeclared dependencies on Track/Rendering | Fixed: no such dependency — generic transform validation against the anchor, `FTrackbedFootprint`, GEO-T-UE-PLACE-01 in a test-only integration module (ARCHITECTURE §3 rule 2, COORDINATE_SYSTEMS §5); anchor calls `InitializeFromRoute` |
| QA-REV-3 | Medium | `URailwayTerrainDataAsset` undefined; possible cycle | Fixed: DATA_DEFINITIONS §1/§5/§6.2 (cooked data container in RailwayDefinitions, single representation); part of GEO-O02 |
| QA-REV-4 | Medium | Landscape memory model and fallback inconsistent | Fixed: TERRAIN_STREAMING §3 (15-quad fallback, budget conditional on trimming), PERFORMANCE_STRATEGY §3 |
| QA-REV-5 | Medium | Evidence overclaimed (tautological checks) | Fixed: evidence classes in `geo_reference.py` (34 independent / 9 self-consistency / 4 illustration), independent R_G check GEO-M-ROUTE-08, real GDAL/libgeotiff in GEO-T-RAS |
| QA-REV-6 | Medium | Python gates looser than budgets | Fixed: 1e-8 m for ROUTE-01, TM-04, ECEF-04 and PROJ comparisons |
| QA-REV-7 | Medium | BUILDLOG entry missing | Fixed: BUILDLOG Build 005.1 |
| QA-REV-8 | Medium | Track §9.4 contradicts GEO-D01 | Fixed (doc-only) |
| QA-REV-9 | Medium | Origin-group fields depend on CDO defaults | Fixed: DATA_DEFINITIONS §3.2 frozen defaults, `SchemaVersion` set in PostLoad; GEO-T-DEF-10 |
| QA-REV-10 | Medium | No route/terrain/geo consistency rule | Fixed: DATA_DEFINITIONS §7.3, API §5; GEO-T-DEF-11 |
| QA-REV-11 | Low | THIRD_PARTY stale count | Fixed |
| QA-REV-12 | Low | `EGeoStatus::VerticalCrsUnknown` | Fixed |
| QA-REV-13 | Low | GeoCore API gaps | Fixed: API §2 (`FEllipsoid` accessors), §4 (`FRasterView::Create`, `FRasterMosaic`), §10 |
| QA-REV-14 | Low | Rotation variation overstated ~50× | Fixed: MATHEMATICS §7.2 |
| QA-REV-15 | Low | MAP-01 ignored convergence; diagonal misread | Fixed: GEO-M-MAP-01 = 1.6112; MATHEMATICS §7 0.47 m diagonal |
| QA-REV-16 | Low | Leftovers of the dropped world offset | Fixed: rigid `RouteToWorld` in `geo_reference.py`; root ARCHITECTURE |
| QA-REV-17 | Low | Landscape Location ignores rotation and Z translation | Fixed: TERRAIN_GENERATION §6 item 2 (yaw-only, rotated offset, translation Z) |
| QA-REV-18 | Low | Render sections do not divide the tile edge | Fixed: 102-quad sections (TERRAIN_STREAMING §4, GEO-D17) |
| QA-REV-19 | Low | `.pyc` and `Content/` at risk | Fixed: explicit staging |
| QA-REV-20 | Low | Test script overwrote tracked oracle; no workspace guard | Fixed: `-UpdateArchive` switch, work-directory guard |
| QA-REV-21 | Low | No field for origin-height provenance | Fixed: `OriginHeightSource` (DATA_DEFINITIONS §3.1) |
| QA-REV-22 | Low | One block covers the test area | Fixed: one to four blocks (SELKETALBAHN §4) |
| QA-REV-23 | Low | Validators "resolve" tokens | Fixed: validators read-only (DATA_DEFINITIONS §7.3) |
| QA-REV-24 | Low | Engine library claims without evidence; "Newton" | Fixed: directories verified in UE 5.9.0 `Engine/Source/ThirdParty`; README wording |
| QA-REV-25 | Low | L1 band arithmetic wording | Fixed |
| QA-REV-26 | Low | `Sources` in a cooked asset | Fixed: `WITH_EDITORONLY_DATA` |

## Evidence used by the reviews

- `python -I -B Docs/RailwayGeo/Reference/geo_reference.py`: 46/46 at review time (re-run independently by the RailwayDocs reviewer); after the QA fixes 47/47 (34 independent, 9 self-consistency, 4 contract illustration), hash `96e38600557e9866`.
- Live PROJ oracle (`Scripts/Test-GeoReference.ps1`, MSVC, UE 5.9.0 PROJ 9.1.1, EPSG v10.076): 47/47, regenerated table byte-identical to `Reference/proj_oracle.txt`.
- The RailwayQA reviewer had read-only tools and could not execute scripts or read engine sources; UE-G facts were read by the lead and the Editor/Rendering reviewers from the installed UE 5.9 sources.
