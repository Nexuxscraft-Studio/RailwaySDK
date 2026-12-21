# RailwayGeo — third-party libraries

Status: Build 005.3 integrates the UE-supplied PROJ toolchain for Win64 x64 only. The comparison below is the original Build 005.1 research. Licence identifiers were read on 2026-12-20 from the GitHub licence API / LICENSE files of the upstream repositories; they must be re-checked for the exact version at integration time. This is technical due diligence, not legal advice; the owner decides (GEO-O03…O05, GEO-O11).

## 1. Comparison

| Library | Use | Licence (upstream) | Commercial use | Main dependencies | Windows / Linux | UE integration notes | Size / performance |
|---|---|---|---|---|---|---|---|
| **PROJ** | CRS registry, projections, datum and geoid transforms | MIT-style (COPYING: "MIT style license … including making proprietary derivatives") | yes, keep notice | SQLite (proj.db), optional libtiff (GeoTIFF grids), optional curl (network grids) | ✔ / ✔ | Already in UE 5.9 GeoReferencing as static 9.1.1 (UE-G02); newer versions via vcpkg; needs proj.db + grids at runtime of the tool | proj.db ~ several MB plus grids; fast |
| **GDAL** | universal raster/vector I/O and warping | MIT/X-style overall; LICENSE.TXT aggregates many component licences | yes, but each enabled driver/dependency must be reviewed | PROJ, libtiff, libgeotiff, many optional (curl, GEOS, expat, …) | ✔ / ✔ | Large build surface; best used as an **optional external tool** (gdalwarp/gdal_translate) or a minimal custom build | tens of MB with drivers |
| **libtiff + libgeotiff** | GeoTIFF reading only | libtiff: BSD-like; libgeotiff: MIT/BSD mix (verify at integration) | yes | zlib/deflate, optional LZW/ZSTD/JPEG | ✔ / ✔ | Small; UE 5.9 ships `Engine/Source/ThirdParty/LibTiff` (version/licence file to check in 005.5); libgeotiff is not shipped. UE also ships zlib, libzip, TinyXML2, pugixml, libxml2 (candidates for KMZ/XML; directory listing of `Engine/Source/ThirdParty` in UE 5.9.0, versions and licences checked at integration) | small |
| **GeographicLib** | geodesics, exact TM, geoid tools | MIT (GitHub licence API) | yes | none | ✔ / ✔ | header + sources; PROJ already contains its C geodesic port (`geodesic.h` present in UE's PROJ include) | small |
| **PDAL** | point-cloud pipelines | BSD (LICENSE.txt "released under the terms of the BSD open source license") | yes | GDAL, PROJ, many optional plugins | ✔ / ✔ | heavy; **external optional tool**, not linked | large |
| **LASzip** | LAZ (de)compression | Apache-2.0 (GitHub licence API; relicensed from LGPL in 2022 per Debian records — older versions LGPL-2.1) | yes (Apache-2.0 notice/patent terms) | none | ✔ / ✔ | C++ library with DLL API | fast |
| **laz-perf** | LAZ decompression (used by PDAL) | Apache-2.0 (GitHub licence API) | yes | none | ✔ / ✔ | small C++ sources, easy static build in an UncookedOnly module | fast, chunked |
| **libE57Format** | E57 (later) | BSL-1.0 | yes | Xerces-C (Apache-2.0) | ✔ / ✔ | later | — |
| **Cesium for Unreal / cesium-native** | optional background terrain/imagery | Apache-2.0 | plugin yes; Cesium ion data/service under separate terms | many (bundled) | ✔ / ✔ | see CESIUM_INTEGRATION; no UE 5.9 support found | — |
| Epic **GeoReferencing** plugin | PROJ wrapper, flat/round planet helpers | UE EULA (engine plugin) + PROJ MIT | per UE EULA | PROJ, SQLite | ✔ / ✔ | already installed | — |

Licence sources (default branch of each upstream repository, read 2026-12-20; no tag pinned — re-check the exact version at integration):

| Library | Repository | Licence file |
|---|---|---|
| PROJ | https://github.com/OSGeo/PROJ | `COPYING` |
| GDAL | https://github.com/OSGeo/gdal | `LICENSE.TXT` |
| GeographicLib | https://github.com/geographiclib/geographiclib | `LICENSE.txt` |
| PDAL | https://github.com/PDAL/PDAL | `LICENSE.txt` |
| LASzip | https://github.com/LASzip/LASzip | `COPYING` |
| laz-perf | https://github.com/hobuinc/laz-perf | `LICENSE` |
| libE57Format | https://github.com/asmaloney/libE57Format | `LICENSE.md` |
| Cesium for Unreal | https://github.com/CesiumGS/cesium-unreal | `LICENSE` |

## 2. Recommendation — GEO-D07/D08

| Context | Recommendation |
|---|---|
| **Runtime (Shipping)** | **No third-party geo library.** Own engine-free GeoCore (ECEF/ENU/TM/route frame/raster/tiles), validated against published values and PROJ (47/47 checks, 34 independent; [VALIDATION_AND_TESTS §3](VALIDATION_AND_TESTS.md)). Cooked data are already in the route frame. |
| **Editor + commandlets (UncookedOnly)** | **PROJ** for CRS registry and datum/geoid transformations. Option A (default for 005.3 prototyping): link the PROJ module that UE's GeoReferencing plugin ships (no download, Epic-redistributed, but 9.1.1/EPSG v10.076 from 2022 and a plugin dependency). Option B: own pinned PROJ (vcpkg) in `Plugins/RailwaySDK/Source/ThirdParty` with current EPSG. Owner decision GEO-O03. |
| GeoTIFF | libtiff + libgeotiff in the uncooked module (GEO-O04 option A), or GDAL command-line as an optional external converter (option B). Not GDAL linked into the plugin. |
| LAS/LAZ | own LAS reader + **laz-perf** (Apache-2.0) for LAZ (GEO-O05). LASzip as alternative if laz-perf lacks a needed format feature. |
| Point-cloud pipelines | PDAL optional, external, user-installed; never required. |
| Geodesics | not needed in 005.x; if needed, use PROJ's bundled geodesic functions. |
| Cesium | optional separate plugin only (GEO-D14). |

Rationale: smallest Shipping footprint, no database or grid files in cooked builds, permissive licences only, third-party parsing confined to editor/commandlet processes.

## 3. Build, linking, packaging

- Static linking preferred for uncooked tools (no DLL search issues); UE's PROJ module already links `proj.lib` + `sqlite3.lib` (+ `ole32`, `shell32` per proj.pc). The validation probe `Scripts/GeoProjProbe.cpp` linked exactly these on Windows x64 with MSVC (Build 005.1 evidence).
- PROJ data (proj.db, grids) are resolved through `proj_context_set_search_paths` with network disabled; grids are registered resources with SHA-256 (no implicit downloads; offline by design).
- Shipping packages contain none of these libraries (UncookedOnly), so no third-party notices are added to cooked games by RailwayGeo itself. Editor distributions of the SDK must ship licence notices for every linked library (`ThirdParty/*/LICENSE`, `.tps`-style manifest).
- Linux: same libraries available; build via vcpkg triplets (UE's GeoReferencing ships `overlay-x64-linux`). Not tested in 005.1.

## 4. Security and maintenance

- Parsers of untrusted files are the main risk (TIFF, LAS/LAZ, XML/ZIP). Mitigations: uncooked-only, size/limit checks before allocation, fuzzing (GEO-T-SEC-*), pinned versions with CVE review on each update, network disabled in PROJ.
- Pin versions in a manifest (`ThirdParty/RailwayGeo.thirdparty.json` proposal: name, version, source URL, licence, SHA-256 of archive). Update policy: at least yearly review; EPSG database updates documented in BUILDLOG because results can change.

## 5. Not recommended

- Implementing datum transformations, geoid grid formats or the full EPSG registry ourselves (error-prone; PROJ covers it).
- Linking GDAL or PDAL into runtime modules.
- Depending on online services (Cesium ion, WMS) for core functionality.

## 6. Data licences relevant to the reference project

| Data | Publisher | Licence (as published) | Commercial use |
|---|---|---|---|
| GCG2016 quasigeoid | BKG | CC BY 4.0 (BKG Open Data since 2023; attribution "© BKG (year) CC BY 4.0") | yes with attribution |
| DGM1 Sachsen-Anhalt | LVermGeo Sachsen-Anhalt | dl-de/by-2-0 reported by third-party summaries; **to be confirmed on the LVermGeo terms page** (attribution e.g. "© GeoBasis-DE / LVermGeo ST") | dl-de/by-2-0 permits commercial use with attribution — confirm |
| DOP20 Sachsen-Anhalt | LVermGeo | listed under Open Data (licence to confirm) | confirm |
| LiDAR point clouds Sachsen-Anhalt | LVermGeo | product page lists LAS/LAZ; open-data status and fee not unambiguous in sources found | **unknown — owner must confirm before use** |
| Thüringen DGM1 / ALS | TLBG / GDI-Th | sources disagree (CC BY 4.0 vs dl-de/by-2-0 vs dl-de/zero-2-0) | confirm on Geoportal Thüringen |

Links: [SELKETALBAHN_REFERENCE §2](SELKETALBAHN_REFERENCE.md); assessment: §3.

## 7. Build 005.3 integration and notices (GEO-O03 / GEO-O11)

Reviewed the installed UE 5.9 GeoReferencing overlay-x64-windows notices before linking.
The exact PROJ 9.1.1 header version is checked at compile time. PROJ has MIT-style
permission including commercial derivatives with the notice retained. SQLite is public
domain. Include the MIT notice for nlohmann-json as well. The three installed notice
texts are preserved under Plugins/RailwaySDK/ThirdParty/{proj,sqlite3,nlohmann-json}/LICENSE.
For any editor binary distribution, ship all three alongside the SDK. No engine
archives, EPSG database, third-party grids or binaries are redistributed by this change.
The owner still reviews distribution terms including UE licensing and data rights before release.

RailwayGeoImport links the same installed proj.lib and sqlite3.lib as the standalone
probe via Build.cs. This avoids enabling the GeoReferencing runtime plugin and staging
its database. Windows system libraries include bcrypt for SHA-256. Unsupported targets
return TransformUnavailable. Each operation owns an offline context pointing only to
Engine/Plugins/Runtime/GeoReferencing/Resources/PROJ. A missing database fails closed.
Operations are single-threaded, use visualization XY in CRS units, and preserve ancillary
Z for 2D calls. AxisToSI exposes the conversion factors in registry order. Set
bRequireHeight for heights. Always provide an area when selecting regional operations.
Ballpark operations are disabled. ETRS89/WGS84 requires explicit acceptance of an
approximate source with positive accuracy. Dynamic epochs are unsupported.

For ETRS89 EPSG:4937 to/from EPSG:4258+7837 or EPSG:25832+7837, supply
Gcg2016Path and Gcg2016Sha256 in FCrsOperationPolicy. The local little-endian grid
contains west, north, positive longitude and latitude steps (four doubles, degrees),
width and height (two int32), then float32 anomalies in metres from north-west in row
order. 999999 marks missing data, as specified by [BKG §6.2](https://sgx.geodatenzentrum.de/web_public/gdz/dokumentation/eng/quasigeoid_eng.pdf).
The operation applies H = h − ζ using FRasterView bilinear interpolation. This differs
from BKG spline interpolation. AccuracyM returns −1 (unknown). See [BKG model comparisons](BUILD005_03_VALIDATION.md). Do not assign the published 2 cm EPSG method accuracy to these results.
Other vertical operations depend on available non-ballpark PROJ operations and grids.
No online grid retrieval is performed.
