# RailwayGeo — validation and tests

Status: Build 005.1 specification (proposed). Section 3 contains **actual results** of the Build 005.1 reference; every GEO-S/GEO-T test in §4 is planned and NOT RUN.

## 1. Test ID scheme

`GEO-M-*` Python reference checks (run in 005.1) · `GEO-S-*` engine-free C++ GeoCore/ImportCore tests (standalone MSVC, `Scripts/Test-GeoCore.ps1` from 005.2) · `GEO-T-*` import/processing/definition tests (uncooked automation or commandlet) · `GEO-T-UE-*` Unreal automation/PIE/Shipping · `GEO-T-SEC-*` fuzz/security · `GEO-PB-*` benchmarks (PERFORMANCE_STRATEGY).

## 2. Accuracy budgets (kept separate)

| Budget | Component | Target / bound | Basis |
|---|---|---|---|
| B1 math | geodetic↔ECEF↔ENU round trip | ≤ 1e-8 m | GEO-M-ECEF-03, ENU-02 |
| B1 math | TM/route frame vs PROJ | ≤ 1e-8 m (measured ≤ 2.5e-9 m) | GEO-M-PROJ-* |
| B1 math | route frame round trip | ≤ 1e-8 m within 200 km (measured ≤ 9.4e-10 m at 7.6–212 km) | GEO-M-ROUTE-01 |
| B1 math | cross-platform | ≤ 1e-7 m geographic/ECEF, ≤ 1e-8 m route XY; NOT RUN (one platform only) | MATHEMATICS §12 |
| B2 projection | route TM scale (documented property, not an error) | k − 1 ≈ x²/2R²: 1.2/30.7/122.7 ppm at 10/50/100 km east-west; GroundAtOrigin removes h0/R_G | GEO-M-ROUTE-04/05 |
| B3 datum/vertical | ETRS89↔WGS 84 null transform (approximate sources only) | 1 m | EPSG:1149 |
| B3 datum/vertical | ETRS89 h → DHHN2016 via GCG2016 | 0.02 m (EPSG:9925) | proj.db |
| B4 source | DGM/LiDAR stated accuracy | as published per dataset; unknown ⇒ "unknown", never assumed | source definition |
| B5 resampling | bilinear on smooth terrain | ≤ (Δx²·|f_xx| + Δy²·|f_yy|)/8; sample-convention errors must be zero by test (half-cell misread up to 0.33 m one-axis / 0.47 m diagonal on a 1:1.5 slope at 1 m) | MATHEMATICS §7 |
| B6 Landscape | 16-bit quantization | ≤ Scale.Z/256 cm per seam group (3.9 mm at Scale.Z = 100; 1.4 cm at 1800 m relief) | GEO-M-LS-01 |
| B6 Landscape | LOD/collision/normals/block borders | not geometric authority; visual and poke-through tests | TERRAIN_GENERATION §6/§6a |
| B7 Unreal | double world positions; render floats chunk-local | no float32 world coordinates in RailwayGeo (1 cm ulp at 100 km) | GEO-M-FP-01 |

Total terrain height uncertainty per tile = RSS(B3, B4, B5 estimate, B6), never smaller than B4.

## 3. Build 005.1 results (actual)

Command: `python -I -B Docs/RailwayGeo/Reference/geo_reference.py` — 2026-12-20, CPython 3.11.0 (MSC v.1933 64 bit, AMD64), Windows x64 — **47 checks, 47 PASS**, exit 0 (40 own checks + 7 against the archived PROJ table `Reference/proj_oracle.txt`; by evidence class: **34 independent, 9 self-consistency, 4 contract illustration**), determinism hash `96e38600557e9866`. Pass thresholds equal the B1 budgets (1e-8 m) since the QA review (QA-REV-6).
Oracle regeneration: `Scripts/Test-GeoReference.ps1 -WorkDir <task folder under the build workspace> -EngineDir <UE 5.9>/Engine [-UpdateArchive]` in an x64 MSVC environment (`vcvars64.bat`). GeoProjProbe compiled with MSVC against UE 5.9's PROJ 9.1.1 static library (proj.db EPSG v10.076, PROJ_DATA 1.12; values printed with 10 decimals): **47 checks, 47 PASS**; the freshly generated table was byte-identical to the archived one. `GEO-M-PROJ-00` is a failure-only guard (oracle row count) and is not counted.

| ID | Check | Result |
|---|---|---|
| GEO-M-ECEF-01 | IOGP GN 7-2 geocentric example (WGS 84) | 0.358 mm (published to 1 mm) |
| GEO-M-ECEF-02 | IOGP inverse | 1.6e-5″, 0.069 mm |
| GEO-M-ENU-01 | IOGP GN 7-2 topocentric example | 0.306 mm |
| GEO-M-TM-01 | EPSG 9807 OSGB example (k0 as printed, 0.9996013) | 2.93 mm (published to 1 cm) |
| GEO-M-TM-02 | its inverse | 9.3e-5″ |
| GEO-M-ECEF-03 | 270-point round trip incl. poles, antimeridian, −430 m…20 km | 2.3e-9 m |
| GEO-M-ECEF-04 | Vermeille vs independent iteration (double precision) | 2.2e-9 m |
| GEO-M-ENU-02 | ENU round trip ≤ 200 km | 5.1e-10 m |
| GEO-M-TM-03 | Krüger vs Snyder series ≤ 3° | 0.58 mm (Snyder truncation) |
| GEO-M-TM-04 | UTM round trip ≤ 4.5° | 2.8e-9 m |
| GEO-M-TM-05/06 | convergence / scale vs finite differences | 1.4e-4″ / 3.3e-9 |
| GEO-M-UTM-01 | zone 32/33 boundary, cross-zone reprojection | 9.3e-10 m; 421 km coordinate jump |
| GEO-M-ROUTE-01 | route frame round trip, 4 headings, 7.6–212 km | 9.4e-10 m |
| GEO-M-ROUTE-02 | heading semantics | ψ=0: N→+X, E→+Y; ψ=90°: E→+X, N→−Y |
| GEO-M-ROUTE-03 | handedness by finite differences of the implementation | det = −0.999999999 |
| GEO-M-ROUTE-08 | R_G from ECEF geometry (parallel radius, meridian chord) vs closed form; K0 = 1 + h0/R_G | 6 383 090.908 m both |
| GEO-M-ROUTE-05 | GroundAtOrigin K0 (R_G = 6 383 090.908 m, h0_ell 250 m) | K0 = 1.000039166 (39.17 ppm); distances scale by K0; round trip exact |
| GEO-M-ROUTE-06 | point scale contains K0 (no double counting) | k_point(K0) = K0·k_point(1) to 1e-15 |
| GEO-M-ROUTE-07 | true azimuth = ψ + θ_R + γ_M vs finite differences ≤ 75 km | 0.001″ |
| GEO-M-UE-01 | route↔UE cm through a rigid RouteToWorld (yaw 23.7°, translation) | 5.5e-12 m round trip; distances preserved; yaw +90° maps +X → +Y |
| GEO-M-ROUTE-04 | ENU drop at 10 km | −7.823 m (table MATHEMATICS §5) |
| GEO-M-UTM-02 | UTM 32 at Gernrode sample | γ 1.68777°, k 0.99987049 (−129.5 ppm) |
| GEO-M-RAS-01…04 | sample conventions, planar exactness, half-cell misread, NoData/outside | PASS; 5.7e-14 m; 5.10 mm; no fill |
| GEO-M-RAS-05 | ASCII xllcorner/xllcenter → north origin | identical sample positions |
| GEO-M-RAS-06 | GeoTIFF PixelIsPoint via libgeotiff tiepoint (I,J)=(2,1) vs GDAL geotransform | identical; o = 0 on a GDAL transform detected |
| GEO-M-RAS-07 | mosaic sampler across a source-tile edge | equals single raster; per-file views return no value |
| GEO-M-TILE-01 | half-open tile index | PASS |
| GEO-M-TILE-02 | two target tiles resampled independently from one source on a rotated grid | border samples bit-identical (Python, one code path; C++ rule is data-level, GEO-D24) |
| GEO-M-LS-01 | quantization ≤ ½ step | 0.4992 steps |
| GEO-M-LS-03 | seam group vs per-block Location.Z/Scale.Z | identical vs 1.00 mm seam |
| GEO-M-LS-04 | resolution formula | PASS |
| GEO-M-VERT-01 | synthetic quasigeoid grid: stated node and cell-centre values | 39.1500 / 39.1750 m |
| GEO-M-MAP-01 | Web Mercator / true east-west parallel length at 51.73° N | 1.6112 |
| GEO-M-FP-01 | float32 ulp at 1e7 cm | 1 cm |
| GEO-M-PROJ-ECEF/UTM/ROUTETM/ENU | vs PROJ 9.1.1 (13 points: Gernrode area, zone boundary, Sydney, Iceland, equator, Alps, GroundAtOrigin K0, ~100/~200 km) | ≤ 1.0e-9 / 2.2e-9 / 2.5e-9 / 1.1e-9 m |
| GEO-M-PROJ-CONV/SCALE | vs `proj_factors` | 4.8e-7″ / 5.1e-11 |
| GEO-M-PROJ-EPSG | registry path EPSG:4258 → 25832/25833 | 10/10 eligible points compared, ≤ 2.3e-9 m |

**Evidence classes** (printed per check): *self-consistency* — GEO-M-ECEF-03, ENU-02, TM-04, ROUTE-01, ROUTE-05, ROUTE-06, UE-01, RAS-01, TILE-02 (round trips or identities of the same code; regression value only); *contract illustration* — GEO-M-RAS-06 (geotransform supplied by hand), LS-02 (clamping as documented in UE-G07), LS-03 (seam-group rule), VERT-02 (refusal by a test-local function). Real GDAL/libgeotiff behaviour is exercised only by GEO-T-RAS in 005.5.

Independence: published IOGP/EPSG values, different algorithms (Snyder, iteration, finite differences) and PROJ (separate code base). Both the Python TM and PROJ use Krüger-type series; published examples anchor both.

Limits: vertical transformations only synthetic; no real DGM/LAS data; no C++ GeoCore; no Unreal run; one platform.

## 4. Planned test matrix (NOT RUN)

| ID | Area | Test | Sub-build |
|---|---|---|---|
| GEO-S-ELL-01 | math | GRS80/WGS84 constants vs EPSG | 005.2 |
| GEO-S-ECEF-01..03, GEO-S-ENU-01..02 | math | ports of GEO-M-ECEF/ENU with stored references | 005.2 |
| GEO-S-TM-01..06 | math | GEO-M-TM-* + PROJ oracle table (10 decimals) | 005.3 |
| GEO-S-ROUTE-01..07 | route frame | round trips, heading semantics, handedness, GroundAtOrigin, K0 in point scale, true azimuth, unreferenced routes | 005.3 |
| GEO-S-INV-01 | invalid input | NaN/Inf, |lat| > π/2, lon wrap, ECEF near centre, |dλ| > 10°, `TileForPoint` out of int range, invalid ellipsoid/K0 | 005.2/005.3 |
| GEO-S-DIST-01 | large distances | 200 km route; distortion reported | 005.3 |
| GEO-S-UTM-01 | zone boundaries | sources in 32 and 33 into one route frame agree | 005.3 |
| GEO-S-XPLAT-01 | cross-platform | tolerances of MATHEMATICS §12 on a second compiler/platform | when available |
| GEO-T-DEF-01..11 | definitions | schema-1 load, EPSG token, unknown token, resave round trip, custom version rejection, per-class schema, path rules, non-geographic matrix, no dirtying in PostLoad, frozen origin-group defaults, route/terrain/geo consistency (DATA_DEFINITIONS §9) | 005.2 |
| GEO-T-ED-01..05 | editor workflows | atomic creation rolls back all packages on failure; property-edit undo/redo; origin lock + `OriginGroupHash` detects bypass; "Change Route Origin" keeps track data byte-identical and flags terrain out of date; Resolve CRS while locked (EDITOR_INTEGRATION §3–§4) | 005.2/005.3 |
| GEO-T-CRS-01..04 | CRS | EPSG 4258/4326/25832/25833/31468 (northing-first)/3857; axis order; feet units | 005.3 |
| GEO-T-VERT-01..04 | vertical | unknown refused; null only by registry; GridUnavailable; GCG2016 check points if published | 005.3 |
| GEO-T-META-01 | metadata | missing CRS/vertical CRS/licence ⇒ refused with code | 005.4/005.5 |
| GEO-T-KML-01..07 | vector | folders, MultiGeometry, polygons with holes, altitude modes, gx:Track, NetworkLink ignored, absolute altitude → EGM96 (EPSG:5773) | 005.4 |
| GEO-T-VEC-01..04 | vector | GeoJSON (ellipsoidal z, legacy crs), GPX, CSV mapping, KMZ | 005.4 |
| GEO-T-RAS-01..09 | raster | ASC corner/centre, XYZ regular/irregular, GeoTIFF PixelIsArea/Point through both backends, rotation rejected, NoData, tile overlaps, bounds, mosaic across tile edges | 005.5 |
| GEO-T-RES-01..03 | resampling | planar exactness, box filter, determinism (identical manifest hash) | 005.5 |
| GEO-T-TILE-01..03 | tiling | ownership, stored border bytes identical, nesting | 005.5/005.8 |
| GEO-T-LAS-01..06, GEO-T-PC-MEM-01 | point cloud | LAS 1.2/1.4, PDRF 3/6, CRS VLRs, filters, LAZ chunks, size mismatch; memory | 005.6 |
| GEO-T-UE-PLACE-01 | placement | (test-only integration module) RailwayTrack `ToUnrealPosition` = `RouteToWorldCm`; anchor validator rejects a moved Geo-owned actor; multi-anchor world keyed by `DefinitionId` | 005.2/005.7 |
| GEO-T-UE-LS-01..07 | Landscape | export round trip (`bSingleFile = true`, generated edit layer, not merged — works in commandlet/NullRHI); block borders identical stored values; Location centre/min-corner assertion; out-of-range rejection; regeneration keeps user layers; conformance (no terrain above trackbed at LOD0); NoData refusal; GEO-T-UE-LS-08 forced-failure `IRailwayLandscapeWriter` test (errors reported, read-back mismatch detected); GEO-T-UE-LS-09 regeneration policy (in-place keeps artist layers; layout change exports and reports losses); rotated (yaw) placement | 005.7 |
| GEO-T-UE-LOD-01 | Landscape LOD | worst LOD poke-through near the track at 0.5/1/2 km | 005.7 |
| GEO-T-UE-WP-01 | World Partition | generated blocks stream; HLOD build succeeds | 005.7 |
| GEO-T-UE-STR-01..05 | streaming | replay determinism, cancellation, budgets, concurrent height queries during publication/eviction (snapshot model), unloaded-L0 visual state | 005.8 |
| GEO-T-UE-SHIP-01 | Shipping | RailwayGeo links without editor/uncooked modules; RailwayGeoImport and PROJ absent; cooked tiles load; height query works | 005.2/005.8 |
| GEO-T-UE-LWC-01 | LWC | actors at ±100 km keep cm accuracy | 005.8 |
| GEO-T-SEC-01..05 | security | fuzz KML/KMZ (XXE, zip bomb, traversal), ASC/XYZ, TIFF, LAS/LAZ, CSV on the engine-free ImportCore | 005.4–005.6 |
| GEO-T-DET-01 | determinism | full pipeline twice ⇒ identical manifest hash | 005.5+ |
| GEO-T-REAL-01..04 | real data | Gernrode test area: import, CRS/vertical checks, landscape, attribution | 005.10 |

Regression: every sub-build reruns `geo_reference.py` and all earlier GEO suites; validation is continuous, not a final phase.
