# RailwayEditor — route creation wizard

Status: specification for 006.3 (pages A–C, G, H) and 006.4–006.6 (pages D–F).

## 1. Pages

| Page | Input | Derived or checked | Can be skipped |
|---|---|---|---|
| A General | name, description, place, real or fictional, default gauge, author | ID from the name (editable, unique per type), folder, units fixed to SI with display option | no |
| B Origin | region preset, latitude, longitude, height, direction | CRS pair, scale factor, height source | fictional route: only direction |
| C Reference | KML, KMZ, GeoJSON, GPX or CSV | line list, length, bounds, distance to the origin | yes |
| D Elevation | folder, height system if not in the files, licence data, corridor width | formats, CRS, resolution, coverage, overlaps, missing tiles | yes, terrain later |
| E Level | new or existing World Partition level, start point of `RouteToWorld` | blocks, memory, time, disk | no |
| F Imagery | source, on/off, opacity, quality, token | connection, licence note, attribution | yes, default off |
| G Summary | confirmation | full list of assets, files and costs in time and memory | no |
| H Create | — | progress, cancel, result | — |

Order in the UI: a reference file can be chosen before the origin, so "From KML start" can fill page B.

## 2. Four different points

| Term | Meaning | Stored in |
|---|---|---|
| Geographic origin | zero point of the route frame, locked after creation | `URailwayGeoDefinition` |
| Route start | end of the first track | track data |
| Stationing | km values along a track | alignment, later builds add km offsets |
| Spawn point | where a player starts | level |

The wizard never sets one from the other without showing it.

## 3. Coordinate presets

A preset is a data row with source and check date: name, area of use, horizontal CRS, vertical CRS, note. First rows: Germany ETRS89 / UTM 31N, 32N, 33N with DHHN2016. The zone comes from the longitude and is shown. Presets with an old system (for example Gauss-Krüger, DHHN92) are only offered as source systems for files, not for new routes.

- A preset is a suggestion; page B shows the codes under "Details".
- Unknown or missing CRS is never replaced silently (GEO-D06). The user must choose, and the choice is stored as "assigned by user".
- Manual mode: search by EPSG code or name through the PROJ database. `SuggestCrs` and `ListCrs` do not exist yet and are part of 006.3.
- Outside Germany the wizard shows no preset until one is checked; manual mode works everywhere PROJ does.

Height: number with source `{measured, from elevation data, from map, estimated}`. "From elevation data" samples the source files at the point (`SampleSourceHeight`, 006.4) and needs a confirmation. Scale factor: GroundAtOrigin needs an ellipsoidal height and therefore a geoid grid; without it the page offers Ellipsoid with an explanation. The default is still GEO-O07.

## 4. Draft

Each page saves to `Saved/RailwayEditor/Drafts/<guid>.json` (per user, ignored by Git): all inputs, data root keys instead of paths, no token. "New route" lists open drafts.

## 5. Creation

| Step | Action | Existing service | If it fails |
|---|---|---|---|
| 1 | check everything again, reserve names | validators | nothing was written |
| 2 | import reference | `CreateGeoSource` | that step removes its own package |
| 3 | Geo, Terrain, Route assets | `CreateRouteSet` (atomic) | rolled back by the service |
| 4 | corridor manifest | `CreateManifest` | delete the new manifest |
| 5 | create or open the level | level service (new) | a new empty level is removed; an existing one is not saved |
| 6 | place `ARailwayRouteAnchor`, save | anchor class exists | remove the actor |
| 7 | plan and analyse tiles | corridor service | manifest stays, resume |
| 8 | generate Landscape in batches | corridor service | finished batches stay, resume |
| 9 | open the workspace | — | message only |

A **journal** beside the draft records each finished step with the created package names and their hashes. After an error, a cancel or a crash the wizard offers:

- **Continue** from the first unfinished step.
- **Undo creation**: lists the files of steps 2–6 and removes those whose hash still matches the journal. Changed files stay and are named. The user confirms the list. An existing level loses only the anchor that the wizard added.
- **Keep** what exists and close.

Generated Landscape blocks are removed only by an explicit second question, because generation can take long. Before step 5 all unsaved levels must be saved or the user cancels.

## 6. Undo

| Part | Unreal Undo |
|---|---|
| Input on pages | no, Back button |
| Steps 2–5, 7, 8 | no; journal instead. Generation resets the undo buffer, page G says so |
| Step 6 in an existing level | yes until the level is saved, but the journal is the documented way |

## 7. Estimate on page G

Uses `FRailwayTerrainCorridorService::Estimate`: tiles, vertices, batches, peak memory, seconds. Measured reference from 005.8: 1.25 s per tile, about 60 MiB editor memory growth per tile. The page compares with free disk and physical memory and warns at 80 %.

## 8. Acceptance (006.3, extended in 006.4–006.6)

1. A fictional route is created with name and direction only.
2. A real route in Germany is created without typing an EPSG code.
3. Error injected at every step: no half-written asset, continue works, undo removes only own files.
4. Cancel during generation and continue gives the same height hashes as an uninterrupted run.
5. No token and no absolute path in draft, journal, assets or log (text search in the test).
6. An existing level keeps all its actors.
