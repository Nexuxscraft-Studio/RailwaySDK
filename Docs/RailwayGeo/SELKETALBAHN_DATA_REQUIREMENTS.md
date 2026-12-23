# Data requirements — Gernrode test and later Selketalbahn

Status: Build 005.10. Nothing below was downloaded. Tile names come from the
official tile index (WMS GetFeatureInfo, 2026-12-23), sizes are calculated.

## 1. Needed now: four official tiles (owner approval required)

| Tile | Easting | Northing |
|---|---|---|
| dgm1_32_646_5732_2_st_2024 | 646000..648000 | 5732000..5734000 |
| dgm1_32_648_5732_2_st_2024 | 648000..650000 | 5732000..5734000 |
| dgm1_32_646_5734_2_st_2024 | 646000..648000 | 5734000..5736000 |
| dgm1_32_648_5734_2_st_2024 | 648000..650000 | 5734000..5736000 |

- 4 files, together 4 x 4 km. Raw 2000 x 2000 x 4 byte = 16 MB each, so about
  **64 MB at most**; LVermGeo states LZW compression, so probably less.
- Source: map downloader of the
  [LVermGeo DGM product page](https://www.lvermgeo.sachsen-anhalt.de/de/gdp-dgm-dom-lsa.html)
  (at most five tiles at once). No direct file URL was verified. Do **not** take
  the state-wide packages (about 8 to 10 GB each).
- Store them outside the repository, e.g. `F:\RailwaySDK-Builds\B510-Data\official`.
- They close: official file format, complete 1020 m tiles, larger blocks.
- Smallest alternative: only the two 5732 tiles (32 MB). Then one tile border and
  no four-tile corner is tested.

## 2. Reference line

A KML of the real line is missing. It only selects terrain and serves as a
reference; it never becomes track. The owner needs to provide it or name a
source whose licence allows this use. The product page of the source, its date
and its licence go into the import provenance.

## 3. Later: the whole line (theoretical)

Basis: 40.38 km Gernrode–Hasselfelde plus 2.93 km Alexisbad–Harzgerode
([secondary source](SELKETALBAHN_REFERENCE.md)). Other branches are not included.
Upper bound for a straight line of 43.3 km with 3000 m per side and round ends:
area 6 x 43.3 + 28.3 = 288 km², perimeter 105 km. The number of touched grid
squares of edge a is about A/a² + 2P/(πa) + 1. The real, winding line needs less.

| | Upper bound |
|---|---|
| Official 2 km tiles | about 106 files, at most 1.7 GB raw |
| 1020 m data tiles | about 343 |
| Coverage, generation, saving at the 005.8 rates (0.48 + 1.25 + 0.27 s) | about 11 min |
| Growth of the editor process at 55 to 60 MiB per tile | about 18 to 20 GiB in total; use *Max Tiles Per Run* and restart |

These are extrapolations, not measurements. A real count needs the KML and the
tile planner, which works without any DGM file.

Open before that step:

- Whether the corridor reaches Thüringen (other provider, format and licence).
- Survey dates and versions differ between tiles; keep one version per project.
- Heights below bridges, in cuttings and on old embankments must be checked by
  eye: the DGM holds ground only, without buildings and bridges.

## 4. Licence

dl-de/by-2-0 requires the source note "© GeoBasis-DE / LVermGeo ST" and a link to
the licence; changes to the data must be marked. The product page also lists a
fee next to the Open Data download. The owner confirms the terms before content
is published.
