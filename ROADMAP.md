# RailwaySDK roadmap

The owner approves scope. This is the build sequence; each build must have evidence before completion. Architecture V1.6 is a long-term target, not a request to implement all modules now.

The order below was set by the owner in the Build 006.1 brief (2026-12-24), revised on 2026-12-26 to prioritize turnouts, and is binding.

| Build | Module | Status | Scope | Acceptance gate |
|---|---|---|---|---|
| 001 | RailwayCore | functionally complete | Repo, shared agent rules, blank C++ UE host, plugin skeleton, RailwayCore | Project opens; native/editor target builds; core SI/time/logging smoke tests; documentation and evidence |
| 002 | RailwayDefinitions | functionally complete | Minimal typed definitions/registration/validation, stable IDs | Load a test definition, reject invalid data; tests |
| 003 | RailwayTrack | functionally complete | Own straight/arc/clothoid, vertical profile, cant, track frame, chaining, projection and debug drawing (sub-builds 003.1–003.10, `Docs/RailwayTrack/IMPLEMENTATION_ROADMAP.md`) | Reference-value tests per sub-build, continuity and projection tests, UE debug view of a synthetic alignment, independent review |
| 004 | RailwayRendering | functionally complete | Procedural rails and imported 3D rail meshes deformed along the track (004.4, proposed), instanced sleepers/fasteners, trackbed, chunking, LOD and an early preview actor (sub-builds 004.1–004.10, `Docs/RailwayRendering/IMPLEMENTATION_ROADMAP.md`) | Visible synthetic track in Editor and Shipping; geometry agreement with RailwayTrack; seam, determinism and placement tests; independent review |
| 005 | RailwayGeo | functionally complete | RailwayGeo: CRS and vertical datums, route-frame georeferencing, vector/raster/point-cloud import, Landscape generation, terrain streaming, optional Cesium (sub-builds 005.1–005.10, `Docs/RailwayGeo/IMPLEMENTATION_ROADMAP.md`) | Reference transforms against published values and PROJ, round trips, import and tile seam tests, UE Editor/Shipping evidence per sub-build, independent review |
| 006 | RailwayEditor | **completed except for deferred parts** (006.1 to 006.5, 006.7, 006.8, 006.9 part A and 006.10 merged; 006.6 (imagery) and 006.9 part B (terrain conformance) deferred, not completed) | Workspace, route creation wizard, guided geodata and Landscape workflow, imagery overlay from Cesium ion on the native Landscape, track placement and editing, height profile, visuals; automatic terrain fitting deferred (sub-builds 006.1–006.10, `Docs/RailwayEditor/IMPLEMENTATION_ROADMAP.md`) | A user creates a route with official terrain and lays, saves and reloads track without internal knowledge; undo tests; Shipping without editor or Cesium code |
| 007 | RailwayTurnouts | **current**: 007.1 (architecture and specification) merged; 007.2 (mathematical core) merged; 007.3 (definitions and saved data, no picture) merged; 007.4 (track integration) implemented, draft PR #59; the third review (N6, N7) asked to hold the merge; N1–N7 are corrected, but an independent review of the last corrections, a Windows run and owner approval are pending; 007.5–007.10 not started (`Docs/RailwayTurnouts/IMPLEMENTATION_ROADMAP.md`) | Procedural turnouts for narrow and standard gauge; interactive branch placement and precise definition-based placement; stock rails, movable blades, frog, wing/check rails, sleepers and fittings; minimal connection and branching contracts needed by turnouts | Validated geometry and both traversal paths, switch state, mesh checks, editor placement and persistence; no invented prototype dimensions |
| 008 | Network & TrackRules | planned | Full topology, directed traversal, segment rules; extend the minimal connection contracts from 007 | Connectivity, rule interval and persistence tests |
| 009 | RailwayMap | planned | Interactive schematic map for the simulator, built on RailwayGeo, RailwayTrack and the network including turnouts. Never a geometry source and not used by RailwayEditor | Map/world coordinate round trips; no full UI before approval |
| 010 | RailwayMarkers | planned | Track ranges, stations, platforms, stops | To be defined in 010.1 |
| 011 | RailwayPhysics | planned | Fixed-step longitudinal dynamics, resistance, grade, traction and braking in the native C++ core; **PhysikGraph**, the visual vehicle physics system (specification and implementation) | Analytic/reference tests, stable integration; a graph gives the same result as the same model built in C++ |
| 012 | RailwayVehicle | planned | Vehicle composition with Blueprints, data assets and PhysikGraph; Blueprint API; basic test vehicle on synthetic metre-gauge track, built without C++ | Drive, brake, traverse and reproduce recorded tests |
| 013 | RailwayControls | planned | Switches, levers, interlocks and state mapping | To be defined in 013.1 |
| 014 | RailwayInput | planned | Enhanced Input integration | To be defined in 014.1 |
| 015 | RailwayAudio | planned | State-driven MetaSounds, rail joints, squeal, brakes | To be defined in 015.1 |

"Functionally complete" means that the agreed functions were merged. It does **not** close the open points below.

### Open points of 001–005

| Point | State |
|---|---|
| Owner's manual editor check of 005.10 (DGM1 import) | **import and terrain passed** on 2026-12-24 ([result](Docs/RailwayEditor/GEODATA_WORKFLOW.md)); reopening the level and the test track by hand are open |
| 005.6 LiDAR and point clouds | deferred, not complete |
| 005.9 Cesium terrain background | deferred, not complete. Imagery is a new scope in 006.6 |
| Real route KML | postponed by the owner |
| 50–170 ms hitches in the package near the open terrain edge (005.10) | open, cause unknown |
| Editor memory growth of about 60 MiB per generated tile (005.8) | about 13 MiB per tile measured in 006.5 with nine tiles; long corridors not measured |
| 50/100 km corridor with track; real overlaps and NoData | NOT RUN |
| Baked World Partition track chunks (RR-O07), Nanite and HLOD | deferred |
| Saved container for track geometry (RailwayTrack O-01) | built in 006.7 (ED-O03), merged |

### Next steps (owner, 2026-12-24)

1. Build 006.1 and the import fix (ED-O16) are merged. The manual import test of 005.10 passed.
2. Build 006.2 (workspace) is merged.
3. Build 006.3 (route wizard) is merged; the owner created a route with it by hand.
4. The compile test of cesium-native (ED-O18) is postponed by the owner (2026-12-25); nothing was downloaded ([needs](Docs/RailwayEditor/CESIUM_INTEGRATION.md)).
5. Build 006.4 (automated geodata import) is merged.
6. Build 006.5 (terrain from the wizard, "Create default environment") is merged.
7. Build 006.7 ([interactive track placement](Docs/RailwayEditor/INTERACTIVE_TRACK_PLACEMENT.md)) is merged; the owner accepted it by hand.
8. Build 006.8 ([track geometry and profile editing](Docs/RailwayEditor/TRACK_GEOMETRY_EDITING_QUICKSTART.md)) is merged (PR 52); it passed the owner's check by hand on 2026-12-28.
9. Build 006.9 part A ([track visuals](Docs/RailwayEditor/TRACK_VISUALS_QUICKSTART.md)) is merged (PR 53). Part B, automatic terrain conformance, is **deferred by the owner (2026-12-29) and not completed**: track never changes terrain, the user shapes it with the Landscape tools of Unreal.
10. Build 006.10 ([user interface](Docs/RailwayEditor/EDITOR_USER_GUIDE.md)) is **completed**: merged (PR 54), and it passed the owner's check by hand on 2026-12-29.
11. 006.6 (imagery from Cesium) stays deferred.
12. Build 007.1 ([architecture and specification of the turnouts](Docs/RailwayTurnouts/ARCHITECTURE.md)) is merged (PR 56); the owner approved the six decisions needed for 007.2. Build 007.2 ([mathematical core](Docs/RailwayTurnouts/BUILD007_02_IMPLEMENTATION.md)) is merged (PR 57). Build 007.3 ([definitions and saved data](Docs/RailwayTurnouts/BUILD007_03_IMPLEMENTATION.md)) is merged (PR 58). Build 007.4 is implemented on [draft PR 59](https://github.com/Nexuxscraft-Studio/RailwaySDK/pull/59); the third review (N6, N7) asked to hold the merge; N1–N7 are corrected, but an independent review of the last corrections, a Windows run and owner approval are pending ([answer](Docs/RailwayTurnouts/REVIEWS/BUILD007_04_CORRECTIONS_3.md)). Build 007.5 starts only after 007.4 is approved and merged.

Routes are developed without code; vehicles with Blueprints, data assets and PhysikGraph ([owner decisions](ARCHITECTURE.md#owner-decisions-on-authoring-2026-12-24)).

### Owner revision (2026-12-26)

Complete the remaining agreed editor work before 007; 006.6 remains deferred. Build 007 prioritizes realistic procedural turnouts with a no-code workflow: branch from an existing track with a validated preview, or place a precise reusable definition. Start with simple left/right turnouts; further types require scope approval. Bring forward only the minimal connection and branching contracts required for turnouts; full network and rules remain 008. Map moves to 009. Build 007.1 must specify dependencies, geometry, component tolerances and validation before implementation.

Future scope candidates (not scheduled or approved for implementation): RailwayElectrification (overhead contact lines, supports, junctions and later electrical interfaces) and RailwayTunnels (track-relative tunnel profiles, portals, landscape openings and custom assets). Consider stable track-relative attachment and update contracts during 006.8 and 007 without implementing these modules or delaying turnouts. Support railway and urban rail use cases without prototype-specific hardcoding. Exact module names, scope and build numbers require owner approval.

### Development platform update (owner, 2027-01-02)

Native Linux x64 is the primary development platform; Windows x64 remains supported. UE 5.9 and the existing architecture, build numbering and MIT/closed-source project boundaries are unchanged. See [development setup](Docs/DEVELOPMENT_SETUP.md). This is compatibility maintenance, not a new numbered feature build. The owner's first native editor compile and track/terrain smoke checks passed after three source corrections; Linux automation, Linux Shipping, Windows regression on the corrected sources and automated Vulkan test safety tooling remain open. Keep existing Windows test evidence as historical evidence, not proof of Linux parity. Do not bypass 007.4's review gate or expand the scope of 007.5 for the platform migration.

### Earlier numbering

Older documents and BUILDLOG entries keep the numbers that were valid when they were written. Before 2026-12-24: 006 Map, 007 Turnouts, 008 Route wizard, 009 Physics, 010 Driving prototype, "later" Track editor and Network. Route wizard and track editor are now part of 006; the driving prototype is part of 011 and 012. This closes GEO-O14.

Priorities beyond the first playable prototype: realistic vehicle models (T1), original/state-driven audio, terrain imports and small real route section; then secondary features such as track ranges/stations/platform snapping and route map, visual physics graphs and cab authoring. Physical node/runtime and control APIs evolve with real needs, not speculative graph UIs. AI, timetable, signalling, dispatcher, passenger and scenario systems are explicitly later.

Build order can change with owner approval if integration reveals dependencies. No release date is promised.

Build 003.10 was accepted by the owner (RR-O16). Build 004.1 was merged in PR #18. Build 004.2 implements the [synthetic preview](Docs/RailwayRendering/EDITOR_QUICKSTART.md).

Build 005 was reassigned to RailwayGeo by the owner's Build 005.1 brief. The Build 006.1 brief set the order subsequently revised on 2026-12-26.

RailwayGeo status: 005.2–005.5 merged. 005.6 (LiDAR) is deferred by the owner; 005.7 (Landscape generation) does not depend on it and has a provisional GO WITH CONDITIONS ([validation](Docs/RailwayGeo/BUILD005_07_VALIDATION.md)). 005.8 (terrain corridor tiling and native World Partition streaming) is merged ([validation](Docs/RailwayGeo/BUILD005_08_VALIDATION.md)). 005.10 (real route validation) is merged with GO WITH CONDITIONS: four complete neighbouring official DGM1 tiles are tested; the manual editor check by the owner is pending and the real route KML is postponed to the later route construction ([validation](Docs/RailwayGeo/BUILD005_10_VALIDATION.md)). 005.6 (LiDAR) and 005.9 (Cesium) are deferred, not complete. Next: Build 006 RailwayEditor (owner decision of 2026-12-24).
