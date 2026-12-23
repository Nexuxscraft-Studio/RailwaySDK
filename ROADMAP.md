# RailwaySDK roadmap

The owner approves scope. This is the proposed build sequence; each build must have evidence before completion. Architecture V1.6 is a long-term target, not a request to implement all modules now.

| Build | Scope | Acceptance gate |
|---|---|---|
| 001 Foundation | Repo, shared agent rules, blank C++ UE host, plugin skeleton, RailwayCore | Project opens; native/editor target builds; core SI/time/logging smoke tests; documentation and evidence |
| 002 Definitions | Minimal typed definitions/registration/validation, stable IDs | Load a test definition, reject invalid data; tests |
| 003 Geometry | Own straight/arc/clothoid, vertical profile, cant, track frame, chaining, projection and debug drawing (sub-builds 003.1–003.10, `Docs/RailwayTrack/IMPLEMENTATION_ROADMAP.md`) | Reference-value tests per sub-build, continuity and projection tests, UE debug view of a synthetic alignment, independent review |
| 004 Rendering | Procedural rails and imported 3D rail meshes deformed along the track (004.4, proposed), instanced sleepers/fasteners, trackbed, chunking, LOD and an early preview actor (sub-builds 004.1–004.10, `Docs/RailwayRendering/IMPLEMENTATION_ROADMAP.md`) | Visible synthetic track in Editor and Shipping; geometry agreement with RailwayTrack; seam, determinism and placement tests; independent review |
| 005 Geo | RailwayGeo: CRS and vertical datums, route-frame georeferencing, vector/raster/point-cloud import, Landscape generation, terrain streaming, optional Cesium (sub-builds 005.1–005.10, `Docs/RailwayGeo/IMPLEMENTATION_ROADMAP.md`; renumbering by owner brief, GEO-O14) | Reference transforms against published values and PROJ, round trips, import and tile seam tests, UE Editor/Shipping evidence per sub-build, independent review |
| 006 Map | RailwayMap foundation on RailwayGeo interfaces (bounds, map projections, georeferenced imagery, KML layers) | Map/world coordinate round trips; no full UI before approval |
| 007 Turnouts | First validated procedural turnout and traversal paths | Both paths traversable, switch state and mesh checks |
| 008 Route wizard | Route origin, height, heading, map/definition creation using RailwayGeo services (geo foundations moved to Build 005) | Editor creates empty georeferenced route |
| 009 Physics | Fixed-step longitudinal vehicle, resistance, grade, traction and braking | Analytic/reference tests, stable integration |
| 010 Driving prototype | Basic test vehicle on synthetic meterspur track | Drive, brake, traverse and reproduce recorded tests |

Renumbered, pending owner confirmation (GEO-O14):

| Build | Scope | Acceptance gate |
|---|---|---|
| later Track editor | Basic own track placement and editing (previously Build 005) | Create/edit/save/reload test track |
| later Network and rules | Topology, directed traversal, segment rules (previously Build 006) | Connectivity, rule interval and persistence tests |

007 Turnouts depends on network topology (Docs/RailwayTrack/ARCHITECTURE.md), which now has no number; the order of Network and Turnouts is part of GEO-O14.

Priorities beyond the first playable prototype: realistic vehicle models (T1), original/state-driven audio, terrain imports and small real route section; then secondary features such as track ranges/stations/platform snapping and route map, visual physics graphs and cab authoring. Physical node/runtime and control APIs evolve with real needs, not speculative graph UIs. AI, timetable, signalling, dispatcher, passenger and scenario systems are explicitly later.

Build order can change with owner approval if integration reveals dependencies. No release date is promised.

Build 003.10 was accepted by the owner (RR-O16). Build 004.1 was merged in PR #18. Build 004.2 implements the [synthetic preview](Docs/RailwayRendering/EDITOR_QUICKSTART.md).

Build 005 was reassigned to RailwayGeo and Build 006 to RailwayMap by the owner's Build 005.1 brief; the former 005 track editor and 006 network entries keep their scope and get new numbers on owner confirmation (GEO-O14).

RailwayGeo status: 005.2–005.5 merged. 005.6 (LiDAR) is deferred by the owner; 005.7 (Landscape generation) does not depend on it and has a provisional GO WITH CONDITIONS ([validation](Docs/RailwayGeo/BUILD005_07_VALIDATION.md)). 005.8 (terrain corridor tiling and native World Partition streaming) is merged ([validation](Docs/RailwayGeo/BUILD005_08_VALIDATION.md)). 005.10 (real route validation) awaits its merge with a proposed GO WITH CONDITIONS: four complete neighbouring official DGM1 tiles are tested; the manual editor check by the owner is pending and the real route KML is postponed to the later route construction ([validation](Docs/RailwayGeo/BUILD005_10_VALIDATION.md)). 005.6 (LiDAR) and 005.9 (Cesium) are deferred, not complete. Next: Build 006 RailwayMap, independent of the postponed points (owner decision).
