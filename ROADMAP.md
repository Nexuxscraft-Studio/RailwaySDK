# RailwaySDK roadmap

The owner approves scope. This is the proposed first ten builds; each build must have evidence before completion. Architecture V1.6 is a long-term target, not a request to implement all modules now.

| Build | Scope | Acceptance gate |
|---|---|---|
| 001 Foundation | Repo, shared agent rules, blank C++ UE host, plugin skeleton, RailwayCore | Project opens; native/editor target builds; core SI/time/logging smoke tests; documentation and evidence |
| 002 Definitions | Minimal typed definitions/registration/validation, stable IDs | Load a test definition, reject invalid data; tests |
| 003 Geometry | Own straight/arc/clothoid, vertical profile, cant, track frame, chaining, projection and debug drawing (sub-builds 003.1–003.10, `Docs/RailwayTrack/IMPLEMENTATION_ROADMAP.md`) | Reference-value tests per sub-build, continuity and projection tests, UE debug view of a synthetic alignment, independent review |
| 004 Rendering | Procedural rails, instanced sleepers/fasteners, trackbed, chunking, LOD and an early preview actor (sub-builds 004.1–004.10, `Docs/RailwayRendering/IMPLEMENTATION_ROADMAP.md`) | Visible synthetic track in Editor and Shipping; geometry agreement with RailwayTrack; seam, determinism and placement tests; independent review |
| 005 Track editor | Basic own track placement and editing | Create/edit/save/reload test track |
| 006 Network and rules | Topology, directed traversal, segment rules | Connectivity, rule interval and persistence tests |
| 007 Turnouts | First validated procedural turnout and traversal paths | Both paths traversable, switch state and mesh checks |
| 008 Geo and route wizard | Route origin, height, heading, map/definition creation; geodata transform foundations | Reference coordinate and round-trip tests; editor creates empty georeferenced route |
| 009 Physics | Fixed-step longitudinal vehicle, resistance, grade, traction and braking | Analytic/reference tests, stable integration |
| 010 Driving prototype | Basic test vehicle on synthetic meterspur track | Drive, brake, traverse and reproduce recorded tests |

Priorities beyond the first playable prototype: realistic vehicle models (T1), original/state-driven audio, terrain imports and small real route section; then secondary features such as track ranges/stations/platform snapping and route map, visual physics graphs and cab authoring. Physical node/runtime and control APIs evolve with real needs, not speculative graph UIs. AI, timetable, signalling, dispatcher, passenger and scenario systems are explicitly later.

Build order can change with owner approval if integration reveals dependencies. No release date is promised.

Build 003.10 is merged (PR #16); its owner acceptance is still recorded as pending in [FINAL_VALIDATION](Docs/RailwayTrack/FINAL_VALIDATION.md). Build 004.1 (RailwayRendering architecture and specification) is a draft for owner review. Implementation sub-builds 004.2–004.10 start only after both approvals.
