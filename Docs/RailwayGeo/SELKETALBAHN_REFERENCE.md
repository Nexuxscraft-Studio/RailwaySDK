# RailwayGeo — Selketalbahn reference project

Status: Build 005.1 research (proposed). The Selketalbahn is the first application example, **not** a hard-coded case. No route is imported in Build 005.1. Values below are quoted with their source; secondary sources (Wikipedia) are marked and must be replaced by official data before use in content.

## 1. Route facts (secondary source, for orientation only)

Source: German Wikipedia "Schmalspurbahn Gernrode–Hasselfelde" and "Bahnhof Gernrode (Harz)", retrieved 2026-12-20. Not official, not survey data.

| Item | Value as printed |
|---|---|
| Line length Gernrode (Harz)–Hasselfelde | 40,38 km |
| Gauge | 1000 mm |
| Max. gradient | 40,2 ‰ |
| Min. radius | 60 m |
| Line speed | 40 km/h |
| Branch Alexisbad–Harzgerode | 2,93 km, max. gradient 33,5 ‰ |
| Gernrode (Harz) station coordinates | 51° 43′ 48″ N, 11° 8′ 58″ O (geohack 51.730031, 11.149353; datum unspecified, treat as WGS 84 approx.) |

| Station | km (line) | height as printed |
|---|---|---|
| Gernrode (Harz) | 0,00 | 204 m |
| Mägdesprung | 10,17 | 295 m |
| Alexisbad | 14,55 | 325 m |
| Harzgerode | branch km 2,93 | 400 m |
| Straßberg (Harz) | 21,81 | 363 m |
| Stiege | 35,71 | 485 m |
| Hasselfelde | 40,38 | 452 m |
| Eisfelder Talmühle, Quedlinburg | not in the table of that article | — |

Implications: the core network (Gernrode–Hasselfelde with branches) is about 40 km north-south/east-west mixed; route frame scale error stays well below the 30 ppm level if the origin is placed centrally (MATHEMATICS §5). Eisfelder Talmühle lies on the connection towards the Harzquerbahn; its federal state (believed to be Thüringen) is **not verified** by the sources read and must be confirmed before choosing data; Thüringen sources are listed as a precaution. Quedlinburg is in Sachsen-Anhalt.

## 2. Official geodata sources (Sachsen-Anhalt, Thüringen, federal)

| Dataset | Publisher | Format / CRS / height (as published) | Tiles / access | Licence (as found) | Status |
|---|---|---|---|---|---|
| ATKIS-DGM1 Sachsen-Anhalt | LVermGeo Sachsen-Anhalt | GeoTIFF; EPSG:25832 (ETRS89/UTM 32N); vertical DE_DHHN2016_NH (AdV metadata) | Geodatenportal: single tiles (max. 5 at once) or four state-wide parts (~8–10.8 GB ZIP each); also WCS | dl-de/by-2-0 per third-party summaries; LVermGeo terms of use apply | Confirm licence page and tile grid before 005.5 |
| DOP20 Sachsen-Anhalt | LVermGeo | 20 cm orthophotos, EPSG:25832; WMS open data | Map downloader, max. 5 tiles | listed as Open Data | Confirm licence |
| 3D-Messdaten (ALS point clouds) Sachsen-Anhalt | LVermGeo | LAS 1.2 / LAZ, PDRF 3, ~4–8 pts/m², 6-year cycle | product page; fee/open status unclear (a 190 € entry appears next to an "Open Data/Download" entry in the fee overview) | **unknown** | Owner/LVermGeo clarification required (GEO-O13) |
| DGM1, ALS Thüringen | TLBG / GDI-Th | DGM1 XYZ/GeoTIFF per km²; ALS LAS 1 km × 1 km (since 2010) | Geoportal Thüringen download | sources disagree: CC BY 4.0 (Atom feed), dl-de/by-2-0, dl-de/zero-2-0 | Confirm on Geoportal Thüringen |
| GCG2016 quasigeoid | BKG | binary + ASCII grid, ETRS89 → DHHN2016 | gdz.bkg.bund.de Open Data (Germany or 5 sub-regions) | CC BY 4.0 | Usable; conversion needed (VERTICAL_DATUMS §2) |

Links: [LVermGeo Open Data](https://www.lvermgeo.sachsen-anhalt.de/de/gdp-open-data.html), [LVermGeo DGM1](https://www.lvermgeo.sachsen-anhalt.de/de/gdp-dgm1.html), [DGM1 landesweit](https://www.lvermgeo.sachsen-anhalt.de/de/gdp-dgm1-landesweit.html), [AdV-MIS ATKIS-DGM1 ST](https://advmis.geodatenzentrum.de/trefferanzeige?docuuid=3CEC6571-5638-4341-A9E5-ACDF9100E1B9), [LVermGeo 3D-Messdaten](https://www.lvermgeo.sachsen-anhalt.de/de/gdp-3d-messdaten.html), [LVermGeo Orthophotos](https://www.lvermgeo.sachsen-anhalt.de/de/gdp-digitale-orthophotos.html), [Geoportal Thüringen downloads](https://www.geoportal-th.de/de-de/Downloadbereiche/Download-Offene-Geodaten-Thüringen/downloadatkisbasisdlm), [TLBG Atom feed DGM](https://geoportal.geoportal-th.de/dienste/atom_th_hoehendaten_dgm), [BKG quasigeoid documentation](https://sgx.geodatenzentrum.de/web_public/gdz/dokumentation/eng/quasigeoid_eng.pdf), [BKG GCG2016 metadata](https://mis.bkg.bund.de/trefferanzeige?docuuid=983fac52-b7de-4f43-a6f5-91e007a6f963).

No data were downloaded in Build 005.1.

## 3. Licence assessment (to be confirmed by the owner)

- dl-de/by-2-0 and CC BY 4.0 allow commercial use, modification and redistribution with attribution. If confirmed, DGM1/DOP20/GCG2016 can be used in a commercial HSB simulator with an attribution screen generated from `FRailwayDataProvenance`.
- Point-cloud licence/fee is unresolved → not used until clarified.
- Wikipedia texts/tables are CC BY-SA; only facts are used here, not copied content, and they are not used as content data.
- Trademarks (HSB, Selketalbahn) concern the separate HSB project, not the SDK.

## 4. Test area around Gernrode — proposal for 005.5/005.10

- Centre: Gernrode (Harz) station, approximate position 51.730031° N, 11.149353° E (secondary source). In ETRS89/UTM 32N (computed by the reference implementation and PROJ, GEO-M-PROJ-UTM, treating the coordinate as ETRS89): E 648 432.1 m, N 5 733 198.4 m.
- Area: 3 km × 3 km, E 647 000–650 000, N 5 732 000–5 735 000 (EPSG:25832); ~9 M samples at 1 m, ~18 MB as 16-bit. The LVermGeo DGM1 tile size and grid (1 km or 2 km, km-aligned or not) is **not verified**; the number of tiles follows from the official tile index in 005.5.
- Route frame origin for the test: the station position above; H0 = 204 m is a Wikipedia value whose height system (NN/HN/NHN) is unknown, so it is recorded with `OriginHeightSource = AssignedByUser` until replaced by a DGM1 sample or official height; vertical CRS EPSG:7837, geographic CRS EPSG:4258, heading from the line direction in DGM/DOP, `GroundAtOrigin` scale (K0 from h0_ell via GCG2016 once available).
- Purpose: validate import (CRS, sample convention, NoData), GCG2016 conversion of a GNSS check point if available, landscape block generation (one to four 4080 m blocks of 4 × 4 L0 tiles, depending on heading and grid alignment — the 3 km square spans up to 4.24 km when rotated 45°; full block residency ≈ 170–270 MB estimated, TERRAIN_STREAMING §3), seams, conformance layer, height queries and attribution. Not a route import.

## 5. Risks

Legacy height systems in historic data (SNN76/HN), unclear point-cloud licence, state boundary (Thüringen) with possibly different CRS/products, tile grid assumptions, large official downloads (statewide ZIP files ~10 GB).
