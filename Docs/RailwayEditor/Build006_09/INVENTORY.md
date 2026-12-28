# Build 006.9 — inventory and gaps

Read from the code of `master` at `8921f6f` on 2026-12-28. No editor, build or test was run for this document. **It describes the state before part A**; what changed since is in the [validation](../BUILD006_09_A_VALIDATION.md).

**Exists** = found in the code. **Partly** = usable with the stated limit. **Missing** = not in the code. **Documented** = taken from an earlier validation document, not repeated.

## 1. Track visuals

`URailwayTrackVisualDefinition` combines a rail profile or rail mesh, sleeper, fasteners and trackbed ([RailwayVisualDefinitions.h](../../../Plugins/RailwaySDK/Source/RailwayDefinitions/Public/RailwayVisualDefinitions.h)).

| Function | State | Limit |
|---|---|---|
| different rail profiles, imported rail meshes | exists | |
| wood, concrete, steel sleepers | partly | `Category` is only a label; examples for timber and concrete, none for steel |
| own sleeper models, several variants | exists | the variant order is the same on every track, `Seed` is never set |
| sleeper spacing | exists | one constant value per track |
| fastening systems | exists | the same set on every sleeper |
| own materials | exists | sleepers: one material for all slots |
| ballast width and slope | partly | only as a free cross-section, no simple values |
| slab track | partly | upper face only; no thickness, sides or end |
| no trackbed | exists | |
| imported 3D assets | exists | for rail, sleeper and fastener, not for the trackbed |
| several constructions along one track | **missing** | one `Visual` per `FRailwayStoredTrack`; `FTrackVisualRange` is documentation only |
| gauge of a construction | **missing** | stopgap: sleeper length against gauge (ED-O17) |
| `CollisionMode`, `bCastShadows`, `bUseHierarchicalInstancing` | **without effect** | the fields exist, nothing uses them |

## 2. Mesh generation

| Topic | State |
|---|---|
| Chunks | about 200 m, seams inside one track are identical on both sides |
| LOD | three classic LODs for rail and bed; sleepers and fasteners use the LODs of their asset |
| Instancing | ISM is the default, HISM can be switched on |
| Loading | asynchronous, 2000 m load and 2500 m unload distance |
| Storage | all meshes are transient and are built again in the editor, in Play and in the package |
| Collision | none |
| Local change of geometry, same length | only the affected chunks are rebuilt |
| Change of the track length | **all** active chunks are rebuilt, because the total length is part of every chunk hash ([RenderHash.cpp:54](../../../Plugins/RailwaySDK/Source/RailwayRendering/Private/RenderGeometry/RenderHash.cpp)) |
| Change of the sleeper spacing | rebuilds rail and bed meshes too |
| Change of a material only | in place, no rebuild |

### Where two tracks meet

| Part | Today |
|---|---|
| Sleepers | The grid starts at 0 on every track and includes the end ([Placement.cpp:48](../../../Plugins/RailwaySDK/Source/RailwayRendering/Private/RenderGeometry/Placement.cpp)). If the length is a multiple of the spacing, **two sleepers lie in the same place**. Otherwise the gap is anything between nothing and one spacing; between tracks of opposite direction up to two |
| Trackbed | equal beds meet; different beds leave an **open hole**, because the bed has no end face |
| Rails | gauge faces and top of rail agree; heads and feet of different profiles make a hard step |

Splitting a track is the way documented today to change the construction, so it can cause the sleeper defect. No test covers it. Read from the code; the look must be confirmed in the editor.

## 3. Geometry and references

- Gauge, cant and geometry are in `Data`; the visual is stored outside of it. A visual cannot change geometry through the data model.
- Stable IDs: track (`trk_…`), element, section and connection.
- Split, Join, Reverse, Delete and changes of geometry already produce a station map (`FStationPiece`, `OnStationsChanged`).
- Join refuses tracks with different constructions.
- Reverse does not mirror an asymmetric construction: it changes sides in the world.
- A connection guarantees equal position, direction, gradient, cant and gauge. It does not guarantee equal curvature, cant pivot or cant reference width.
- Existing limits: radius from 1 m, gradient below 50 %, cant below the reference width. 006.9 adds none.

## 4. Terrain

| Function | State |
|---|---|
| Edit layers `RailwayGenerated`, `RailwayConformance` (additive), `Artist` | exists |
| Lowering under a track (`ConformanceDelta`) | partly: one line with constant width from a hand-written JSON file; **no** fill, slopes, cant or several tracks |
| Way for the user | only the technical windows under Tools > Railway |
| Terrain window of 006.5 | refuses to run as soon as terrain was lowered (`Terrain.Conformed`) |
| Stored footprint per route | **missing** (an earlier document says otherwise) |
| Change detection | one hash for the whole footprint file, so one changed track makes every tile out of date |
| Hand edits in `Artist` | preserved |
| Hand edits in our own two layers | overwritten without a check; only the layer lock protects them |
| Failure during a run | both layers are restored from memory; not after a crash |
| Undo | generation clears the complete Undo history of the editor |
| Terrain Snap | reads the visible Landscape, never changes it |
| Height Profile | reads the elevation source tiles, not the Landscape |

### Defect: terrain is cut too deep on gradients

`ConformanceDelta` ([LandscapePlan.cpp:376](../../../Plugins/RailwaySDK/Source/RailwayGeo/Private/GeoCore/LandscapePlan.cpp)) also uses the nearest end of neighbouring line segments. The lower ones pull the ground down. The formula was calculated again separately: 3 m half width, 5 m blend, axis of the track, 5 m deep cut.

| Gradient | largest error | average, points every 2 m | average, points every 10 m |
|---|---|---|---|
| 1.9 % | 6 cm | 4 cm | 1 cm |
| 5 % | 15 cm | 10 cm | 2 cm |
| 20 % | 60 cm | 44 cm | 11 cm |

The exact tests use a level line, and the test with real terrain only checks that the ground is not above the target. So the tests pass. The correction is part of the proposed terrain step.

## 5. Open points of Build 004

All values are **documented** (synthetic data).

| Point | State |
|---|---|
| Imported rail meshes: 200 m curve in 45–66 ms, extreme mesh 554–1034 ms | targets of 10 and 40 ms missed |
| Creating sleepers and fasteners: 3–23 ms per chunk | target of 4 ms missed; measured before the asynchronous pipeline |
| 10 km in 2 s | 1.1 s, passed |
| GPU time on long routes, GPU memory, shadows, many parallel tracks | never measured |
| Baked track chunks (RR-O07), HLOD | deferred |

## 6. Branch `feature/example-material-usage-flags`

Superseded. `Guide` and `Zinc` are identical to `master`; commit `9c4034b` on `master` has the same purpose for all four files. `Clip` and `Timber` differ as binary files and a trial merge conflicts there. **Proposal:** do not merge. Look once in the editor whether `Timber` on `master` has the Nanite flag; then the owner can delete branch and worktree `MatUsage-005`. Nothing was deleted.
