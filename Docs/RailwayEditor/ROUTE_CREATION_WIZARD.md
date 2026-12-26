# RailwayEditor — route creation wizard

Status: implemented in 006.3 ([quickstart](WIZARD_QUICKSTART.md)); pages C and D import since 006.4 ([quickstart](GEODATA_QUICKSTART.md)). The full page E follows in 006.5, page F in 006.6. §9 and §10 list what differs from this specification.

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

Order in the UI: the reference file and the elevation folder can be chosen before the origin ("From KML start", "DGM1 at this point"). If the folder comes later, page B is marked "height not confirmed" and Create stays off until it is, because the origin is locked afterwards.

Without a reference line there is no corridor. Then page D offers a rectangle around the origin only as a later extension; in Build 006 terrain needs a reference line.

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
- Manual mode: search by EPSG code or name through the PROJ database. `SuggestCrs` and `ListCrs` exist since 006.3. The preset areas are rectangles that also cover parts of neighbouring countries, so page B always says that the German systems were chosen. Heights are accepted only in the systems whose kind of height the SDK knows (nine EPSG codes); others are marked "not supported yet".
- Outside Germany the wizard shows no preset until one is checked; manual mode works everywhere PROJ does.

Height: number with source `{measured, from elevation data, from map, estimated}`. "From elevation data" samples the source files at the point (`SampleSourceHeight`, 006.4) and needs a confirmation. Scale factor: GroundAtOrigin needs an ellipsoidal height and therefore a geoid grid; without it the page offers Ellipsoid with an explanation. The default is still GEO-O07.

## 4. Draft

Each page saves to `Saved/RailwayEditor/Drafts/<guid>.json` (per user, ignored by Git): all inputs, data root keys instead of paths, no token. "New route" lists open drafts.

## 5. Creation

| Step | Action | Existing service | If it fails |
|---|---|---|---|
| 1 | save or cancel unsaved levels, check everything again, reserve names | validators | nothing was written |
| 2 | Geo, Terrain, Route assets | `CreateRouteSet` (atomic) | rolled back by the service |
| 3 | import reference; it needs the saved Geo asset | `CreateGeoSource` | that step removes its own package |
| 4 | corridor manifest | `CreateManifest` | delete the new manifest |
| 5 | create or open the level | level service (new) | a new empty level is removed; an existing one is not saved |
| 6 | place `ARailwayRouteAnchor`, save | anchor class exists | remove the actor |
| 7 | plan and analyse tiles | corridor service | manifest stays, resume |
| 8 | generate Landscape in batches | corridor service | finished batches stay, resume |
| 9 | open the workspace | — | message only |

A **journal** beside the draft records **before** each step what will be created (step, package names, actor packages) and after it the hashes. Every later save by the wizard's own services (for example the manifest after each batch) updates the hash. So after a crash between writing and noting, the files are known and can be taken over or removed, including `.tmp` files. After an error, a cancel or a crash the wizard offers:

- **Continue** from the first unfinished step.
- **Undo creation**: lists the files of steps 2–6 and removes those whose hash still matches the journal. Changed files stay and are named. The user confirms the list. Before removal the level is closed and references are released. An existing level loses only the anchor that the wizard added, and its runtime grid setting returns to the noted old value if nobody changed it since.
- **Keep** what exists and close.

Generated Landscape blocks are removed only by an explicit second question, because generation can take long.

## 6. Undo

| Part | Unreal Undo |
|---|---|
| Input on pages | no, Back button |
| Steps 2–5, 7, 8 | no; journal instead. Generation resets the undo buffer, page G says so |
| Step 6 in an existing level | yes until the level is saved, but the journal is the documented way |

## 7. Estimate on page G

The existing `Plan`, `Analyze` and `Estimate` need an anchor in the level, a route and a manifest, which do not exist yet on pages D and G. So a **new preflight function without assets and level** is needed (`FRailwayTerrainPreflight`, 006.4) that uses the same internal calculation. It returns tiles, coverage, vertices, batches, peak memory, seconds. Measured reference from 005.8: 1.25 s per tile, about 60 MiB editor memory growth per tile. The page compares with free disk and physical memory and warns at 80 %.

## 8. Acceptance (006.3, extended in 006.4–006.6)

1. A fictional route is created with name, default gauge and direction only.
2. A real route in Germany is created without typing an EPSG code.
3. Error injected at every step: no half-written asset, continue works, undo removes only own files.
4. Cancel during generation and continue gives the same height hashes as an uninterrupted run.
5. No token and no absolute path in draft, journal, assets or log (text search in the test).
6. An existing level keeps all its actors.

State in 006.3: 1, 2, 5 and 6 are covered by automated tests. 3 is covered for the steps that exist (see §9). 4 needs the generation of 006.5.

## 9. Implemented in 006.3

| Topic | Specification | 006.3 |
|---|---|---|
| Page A | place, default gauge, author | as specified (owner decision 2026-12-25). Place and author are optional and stored in the route asset. The gauge must be chosen: 750, 900, 1000, 1435 mm or an own value from 100 to 3000 mm. It is stored in metres as a preset for new tracks and does not limit the route. No tool reads it yet, because tracks come later |
| Pages C and D | import | files are only noted (name and size, no path). Import and folder search are 006.4. The corridor width and height distance are stored in the terrain definition |
| Page B | "From KML start", "From elevation data" | not offered until 006.4, because nothing is imported yet |
| Height source | measured, elevation data, map, estimated | official survey or model, map, estimated or unknown. Only the first is stored as official, the others as "assigned by user" with a note; an estimate also gives a warning |
| Page F | source, opacity, token | the choice is only noted in the draft; no token field exists |
| Steps 3, 4, 7, 8 | reference, manifest, tiles, Landscape | not run. The steps are: assets, level, anchor, check |
| Data roots, path rules | page C needs them | moved to 006.4 together with the import |
| `RegisterWizardPage` | extension point | comes with its first user (006.6) |

The corridor window has its own width field (default 3000 m) and does not read the terrain definition yet. The wizard says so in its report.

**Limits of undo.** Creating packages and levels is not part of the Unreal transaction system, so Ctrl+Z does not remove a created route. The journal is the way back, and only until the creation is finished or the files are kept; afterwards the route is ordinary content. Undo treats the level files and the asset files as one group each: if one file of a group was changed, contains objects of others or is used elsewhere, the whole group stays. Deleted files do not go to the recycle bin.

**Work of the user during an interruption.** Before a step starts for the first time, its names are checked again; a level or asset that somebody made in the meantime is never taken over. Files that an interrupted step could not note are shown as "please check", also after continuing. In a level that the wizard made, only the actors of an empty level and the own anchor count as its own.

## 10. Changed in 006.4

- Pages C and D check the chosen files while the user works on. Errors block Create Route; gaps in the heights are a warning.
- Page G shows line, coverage, files and the estimate; page H has the new step **Import and assign the geodata** after the anchor. It shows progress and can be stopped.
- Steps 3 and 4 of §5 are this one step. They run after the level, because the reference line needs the saved geo asset only. Step 7 is part of the check; step 8 is 006.5.
- `FRailwayTerrainPreflight` became `FRailwayGeodataCheck` ([GEODATA_WORKFLOW §9](GEODATA_WORKFLOW.md)).
- The draft keeps data root key and relative path. Journal format is 2; journals of 006.3 are still read.
- If the files changed between check and creation, the import stops and asks for a new check.
- "From KML start" and "From elevation data" on page B are still not offered.
- A route with a line and without heights is allowed. Heights without a line are not, because the corridor follows the line.

## 11. Changed in 006.5

- Page D has the section **Terrain**: together with the route, or later; gaps and consent; material; advanced layout.
- Page E has **Create default environment**, preselected for a new level and off for an existing one.
- New steps after the geodata: **Generate the terrain** (one tile per frame, can be stopped) and **Add light and sky**. Journal format 3; journals of 006.3 and 006.4 are still read.
- The report names tiles, Landscapes, proxies, left-out areas and what was added or kept of light and sky.
- While files are written that the journal does not know yet, it says so. Only after a crash in this state does Undo look for further files, and only for those of this route. After a normal Stop nothing unknown is ever counted as own.
- The eight pages are unchanged. Page F (imagery) stays a note until 006.6.

The route asset gets the reference to its level in the step *Level*, because the level does not exist before. The journal marks the route file before this save and notes the new content after it, so a run that is interrupted in between can continue or be undone; the undo list then shows the file as "please check". A route file that the user changed in the meantime keeps its first note and stays. Verify checks the reference.
