# RailwaySDK architecture V1.6

Status: agreed direction and proposed interfaces, not an implementation inventory. UE 5.9 is the chosen target; verify the installed patch version, compiler and optional plugin compatibility before compiling. As of 2027-01-02, native Linux x64 (Clang/Vulkan) is the primary development platform and Win64 (MSVC/D3D12) remains a maintained target. Platform-specific build/test adapters must not change portable C++ geometry, saved schemas or runtime/editor boundaries. See [development setup](Docs/DEVELOPMENT_SETUP.md).

## System boundaries

```mermaid
flowchart TD
    H["HSBSimulator: Selketalbahn + T1"] --> API["C++ API / optional Blueprints / Data Assets"]
    API --> SDK["RailwaySDK reusable UE plugin"]
    E["RailwayEditor: route, track, ranges, graphs"] --> SDK
    SDK --> T["Track + Rendering"]
    SDK --> P["Physics + Vehicle + Controls"]
    SDK --> G["Geo"]
    SDK --> D["Definitions"]
    SDK --> A["Audio"]
    T --> C["RailwayCore: SI, clock, math, IDs, contracts"]
    P --> C
    G --> C
    D --> C
    A --> C
    SDK --> UE["Unreal Engine 5 integration"]
```

Root RailwaySDK.uproject is a development/test host. Reusable implementation belongs in Plugins/RailwaySDK. The HSB Simulator is a separate repository/project; routes and vehicles can be content or C++ extension plugins. Runtime must not depend on editor modules. Native core should have a standalone CMake/test path where practical. Actual module split can be introduced incrementally; listed modules are ownership domains, not instructions to generate empty modules now.

| Domain | Responsibility |
|---|---|
| RailwayCore | SI units, math, simulation time/fixed step, IDs, contracts, logging and tests |
| RailwayDefinitions | Versioned definitions, Primary Data Asset adapters, discovery and validation |
| RailwayTrack | Own geometry, network topology, routes through turnouts, track rules and ranges |
| RailwayRendering | Rails, sleepers, ballast, procedural turnout rendering, instancing, LOD |
| RailwayPhysics | Traction, resistance, brakes, adhesion, grade, vehicle dynamics and coupled solvers |
| RailwayVehicle | Vehicle composition, powertrain, brake, suspension, couplings, control/state interface |
| RailwayGeo | CRS/vertical datum, transformations, DEM/LiDAR/KML imports, optional Cesium |
| RailwayAudio | State-driven MetaSounds, RPM/load, rail joints, squeal and brake audio |
| RailwayEditor | UE editor tools, route wizard, track laying, network editing, validation/debuggers |
| RailwayTurnouts | Turnout geometry, validated paths and minimal branching contracts (Build 007); full network follows in Build 008 |
| RailwayMap | Interactive schematic map for the simulator (Build 009). Not an editor, not an aerial map, never a geometry source |
| RailwayMarkers | Track ranges, stations, platforms and stops (Build 010) |
| RailwayInput / RailwayControls | Later: Enhanced Input integration, switches, levers, interlocks and state mapping |

## Track and routes

Own mathematical geometry: lines, circular arcs, clothoids, grade/vertical curves and cant; evaluate distance along the track with explicit frames and continuous connections. Network nodes, segment IDs, turnout paths, and switch state are authoritative. UE splines may serve as previews only. Build meshes from the same geometry used by physics, map and audio. Procedural turnouts require compatible geometry and validated paths, not arbitrary parameters or fixed premade switches. Support stock rails, blades, frog/check rails and sleeper/fastener assets as development proceeds.

TrackDefinition describes reusable visual/technical profile and material characteristics. TrackRuleDefinition describes operational rules (e.g. speed by direction/interval); it does not clamp train velocity. Track segments refer to both. Use stable network references; topology edits must validate or remap dependent markers. Meterspur (1000 mm) is the first test gauge, not a hardcoded engine-wide limit.

## Route Creation Wizard and georeferencing

Before creating a route level, collect name/ID, geographical origin latitude/longitude, origin elevation and vertical datum, projected CRS, world heading/axis convention, and optional World Partition/Cesium settings. Produce a map, RouteDefinition, GeoDefinition and initial network with a single authoritative transform. Geographic origin, operational route start and player spawn are separate. Protect established origins from accidental edits; migration must transform dependent data coherently.

Start with scale 1:1, DGM/DEM and LiDAR near corridor, KML as approximate reference, optional distant terrain via Cesium. ETRS89/UTM and DHHN2016/NHN are candidates for the German route; choose the correct zone and transformation for source data and verify accuracy. Treat ellipsoidal vs orthometric heights explicitly, along with projection/curvature and axis handedness. Convert SI to UE centimetres at the boundary. Cesium remains optional until compatibility and data licensing are verified.

## Definitions and editor authoring

Use typed UE Primary Data Assets for major reusable definitions, and stable references or appropriate subobjects for instances. Runtime data must be usable without editor dependencies.

- RouteDefinition: metadata, map, GeoDefinition, network, default rules, station references.
- GeoDefinition, TrackDefinition, TrackRuleDefinition, TrackNetworkDefinition, TurnoutDefinition.
- StationDefinition: stable station ID, localized name, type/operational roles, route/location, optional bounds and platform references.
- PlatformDefinition: reusable 3D assets, start/middle/end components, dimensions, snap anchor, default top height over rail and lateral offset, placement policy. PlatformMarker: track range, side, station and optional asset reference. StopMarker: position/direction and stopping constraints.
- VehicleDefinition: stable ID, models, physical properties, PhysikGraph and system graph references, cabs and audio. EngineDefinition, TransmissionDefinition, BrakeDefinition, wheelset/bogie, suspension and coupling definitions as required.
- Later: CabDefinition, ControlDefinition, InputDefinition, InstrumentDefinition, InteractionDefinition, ElectricalDefinition, AudioDefinition, AnimationDefinition; passenger/scenario/timetable/signalling definitions only when those systems enter scope.

Editor design inspired by TSW's workflow, not copied proprietary code/assets. Route Map generated from the shared track network, dark schematic view, layers and selection/camera navigation, later live trains. Network Edit Mode / Edit Ranges selects start/end along one or multiple connected segments. Mark platforms, sidings, destinations, stops and other zones independently of 3D meshes. Reuse TrackRule as the authoritative source for speed restrictions rather than duplicate speed data.

Platform placement: select a PlatformDefinition from a range; auto-align with track geometry. A defined top-edge snap anchor and default height (e.g. 22 cm as an illustrative value, not verified HSB data) determine the model's vertical placement, not vertical scaling. Preserve original width/height and scale; distinguish rigid repeated segments from explicitly deformable components. Validate clearances in curves, handle grade without blindly inheriting cant, and update generated placements on geometry edits. Support manual visual models and marker-only platforms. Later generalize to track attachments.

## Physics and vehicle systems

Own C++ railway physics; UE is the host, not the authority for traction/braking. Start with a simple longitudinal test vehicle before adding complex powertrains. Fixed timestep independent of rendering, explicit state, numerical/energy checks and tests. PhysikGraph (official name since 2026-12-24) describes physical topology; a validator/compiler constructs a runtime representation resolved by coupled solvers, not a one-direction Blueprint execution graph. Physical ports should model conjugate quantities and feedback (torque/angular velocity, force/velocity, pressure/flow, voltage/current, thermal quantities). Control and telemetry ports are distinct. Solver design and time step remain open until validated. C++ custom nodes must remain possible. Visual editor and live debugging follow the runtime/API.

Controls: Enhanced Input and interactive cab objects map to typed commands; stateful buttons, switches, detented/continuous levers and interlocks drive system state, not direct arbitrary force/velocity changes. Instruments, animations and MetaSounds consume typed telemetry. Keep custom C++ extensions and optional Blueprints. Separate system/control graph from physical solver as appropriate; avoid duplicating native UE animation/audio graphs.

## Deferred operations

AI trains, timetable, signalling, dispatcher, passenger and scenario systems are later scope. Preserve extension points through stable track/station/vehicle identities and interfaces, but do not build speculative frameworks during foundation.

## First reference content

HSB Simulator: Selketalbahn and historic T1 (GHE 187 001). Realistic physics and original sounds are priorities. Technical data, gear ratios, brake behavior, dimensions, track rules and recordings require source validation and licensing; examples are not measurements. Start on synthetic test track before real-world terrain. No third-party IP or assets are assumed available.

### Build 002 data contract

The RailwayDefinitions runtime module depends on RailwayCore and UE runtime modules. Create a Data Asset of the desired Railway definition class under `/Game/Railway`. The development host registers 17 Railway primary types (including editor-only GeoSource) there in DefaultGame.ini. Consumers configure scan roots for their own content. Schema 1 uses the first definition class below URailwayDefinition and an author-assigned DefinitionId as the primary asset ID. Keep IDs unique within each type, assign new IDs to duplicates and preserve them when moving assets. DisplayName and route Description use FText.

Schema 2 of the route definition (Build 006.3) adds optional Region and Author and `DefaultGaugeMeters`. The gauge is a preset for new tracks, 0 means not set. It never limits a route: each track keeps its own gauge. Schema 1 assets load with empty values and "not set", are valid without editing, and their files change only when the user saves them. The schema version is always written, so that the field check of an SDK that knows only schema 1 refuses a schema 2 route (by design, not tried with an old build). The version has its own GUID, therefore geo assets are not affected.

Reflected double fields carry explicit units. Distances use metres, speeds m/s, mass kg and grade a dimensionless ratio. Latitude and longitude use degrees. Heading is clockwise in radians from true north to route +X, with +Y right and +Z up. Station positions are local to the geographic origin. Platform anchors are model-local and lateral offset is signed. Turnout angle is a positive magnitude below pi radians.

Call Validate for load-free field checks. It replaces the output errors. Override ValidateFields for additional constraints and call the parent implementation. A network requires a route and a route requires a geographic origin. IsDataValid also resolves these two references in the editor. Node and segment IDs must be unique within their respective lists. Empty networks, stations without platforms and platforms without models are supported. Optional reference arrays reject empty entries. Cross-asset ID collisions and optional target existence are outside the per-object validator.

### Build 003 track geometry (proposed)

The RailwayTrack architecture, mathematics and API are specified in `Docs/RailwayTrack/` (ARCHITECTURE, MATHEMATICS, COORDINATE_SYSTEM, API_SPECIFICATION, VALIDATION_AND_TESTS, IMPLEMENTATION_ROADMAP). Key points, pending owner approval: one runtime module `RailwayTrack` with an engine-independent `Core/` folder; geometry in the Build 002 route-local frame (X forward, Y right, Z up, metres); horizontal station as the canonical parameter with derived 3D distance; straight/arc/clothoid elements with stored start poses; PVI profiles with parabolic vertical curves; signed cant with exact asin conversion and a per-alignment pivot; a gravity-referenced track frame; immutable, thread-safe runtime alignments; Unreal conversion by ×100 without an axis flip. No network topology or turnouts in Build 003.

For compiled alignment ownership, module dependencies and cache layout see the [Build 003.10 implementation review](Docs/RailwayTrack/ARCHITECTURE.md#build-00310-implementation-review).

### Build 004 track rendering (proposed)

The RailwayRendering architecture is specified in `Docs/RailwayRendering/` (start with [ARCHITECTURE](Docs/RailwayRendering/ARCHITECTURE.md); decisions in [DECISIONS](Docs/RailwayRendering/DECISIONS.md)). Key points, pending owner approval: a new runtime module `RailwayRendering` (engine-free `RenderGeometry/` plus `RenderUnreal/` adapter) depending on RailwayTrack, RailwayDefinitions and RailwayCore, with an editor module `RailwayRenderingEditor` from 004.3; RailwayTrack stays the only geometry authority and RailwayPhysics never depends on rendering. Rails and trackbed are extruded from authored 2D cross-sections in the canted RailwayTrack frame, gauge-anchored at the gauge measurement depth, sampled adaptively with an offset-aware measured error bound, chunked by station (200 m default) with bit-identical seams and chunk-local float32 coordinates, and uploaded as transient fast-built static meshes with classic LODs. Sleepers and fasteners use a global 3D reference-distance grid with half-open chunk ownership and instanced static meshes. Nanite applies only to editor-built assets. Five visual Primary Data Assets (rail profile, sleeper, fastener, trackbed, track visual) belong in RailwayDefinitions. A placeable `ARailwayTrackPreviewActor` with a reusable render component comes first in 004.2. No real profile, sleeper or HSB data is included.

Build 004.4 architecture extension (proposed, pending owner approval): rails may alternatively come from an imported, repeatable 3D static mesh segment. An editor conversion in RailwayRenderingEditor turns the mesh's `FMeshDescription` into compiled arrays on a new `URailwayRailMeshDefinition` (RailwayDefinitions); runtime never reads `UStaticMesh` render data. Each vertex is mapped exactly with the same frame formula as procedural rings, on a global segment grid along the 3D reference distance, cut at chunk seams and sampler stations on original edges (bit-identical seams), with inverse-transpose Jacobian normals. Procedural and mesh rails share gauge anchoring, chunking, buffers, the fast-build output path and validation. See [ARCHITECTURE §3a](Docs/RailwayRendering/ARCHITECTURE.md), [CUSTOM_RAIL_MESH_DEFORMATION](Docs/RailwayRendering/CUSTOM_RAIL_MESH_DEFORMATION.md) and [CUSTOM_RAIL_MESH_AUTHORING](Docs/RailwayRendering/CUSTOM_RAIL_MESH_AUTHORING.md); decisions RR-D21…D35, owner questions RR-O17…O24.

### Build 005 RailwayGeo (proposed)

The RailwayGeo architecture is specified in `Docs/RailwayGeo/` (start with [ARCHITECTURE](Docs/RailwayGeo/ARCHITECTURE.md); decisions in [DECISIONS](Docs/RailwayGeo/DECISIONS.md)). Build 005.2 implements the foundation under GEO-O01/O02/O17. The target architecture includes a runtime module `RailwayGeo` (engine-free `GeoCore/` plus `GeoUnreal/`), an UncookedOnly `RailwayGeoImport` for parsers, PROJ-based CRS/datum work and terrain processing, an editor module `RailwayGeoEditor` for Landscape generation, and Cesium only as a separate optional plugin. RailwayTrack, RailwayRendering and RailwayPhysics never depend on RailwayGeo. The route frame keeps its contract and is defined from geography as a local Transverse Mercator projection at the geographic origin (grid north = true north there), rotated by the heading, with Z = physical height minus origin height in one explicit vertical CRS; ENU, UTM and Unreal coordinates are never equated with it. Horizontal and vertical CRS are separate and never guessed. Shipping uses only own, validated geodesy code; PROJ and file parsers stay out of cooked builds. Terrain is a corridor of route-frame tiles with shared borders feeding editor-generated Landscape blocks and runtime streaming; geodata never override track geometry or gradients. `URailwayGeoDefinition` moves to schema 2 with migration; two new definitions (`URailwayGeoSourceDefinition`, `URailwayTerrainDefinition`) carry provenance, licences and terrain settings. No world origin rebasing; LWC plus the single RailwayTrack `RouteToWorld` placement shared by track and terrain (GEO-D21; no separate offset).

### Build 006 RailwayEditor (proposed)

The RailwayEditor architecture is specified in `Docs/RailwayEditor/` (start with [ARCHITECTURE](Docs/RailwayEditor/ARCHITECTURE.md); decisions in [DECISIONS](Docs/RailwayEditor/DECISIONS.md)). Approved in principle on 2026-12-24; key points: editor modules `RailwayEditor` and `RailwayEditorImagery` that use the existing services and are never part of a game target; aerial imagery as an independent overlay on the native Landscape, without any change of materials, geometry or collision; Cesium ion as the standard imagery source, only in the optional plugin `RailwayCesium`; a new asset `URailwayTrackGeometryDefinition` in RailwayTrack as saved owner of track geometry. RailwayEditor does not depend on RailwayMap. Build numbers are in [ROADMAP](ROADMAP.md).

### Build 007 RailwayTurnouts (proposed)

The RailwayTurnouts architecture is specified in `Docs/RailwayTurnouts/` (start with [ARCHITECTURE](Docs/RailwayTurnouts/ARCHITECTURE.md); decisions in [DECISIONS](Docs/RailwayTurnouts/DECISIONS.md)). The owner approved the decisions needed for 007.2 on 2026-12-29. The engine-free mathematics (007.2) and the definitions and saved data (007.3) are merged. Track integration (007.4) is implemented in draft PR #59; the third review (N6, N7) asked to hold the merge; N1–N7 are corrected, but an independent review of the last corrections, a Windows run and owner approval are pending; the other points are proposals for later sub-builds.

- A turnout is an entity of its own with ports and **paths that are normal RailwayTrack alignments**. It replaces an interval of a track. Rails, frog, blades and flangeways are calculated from the paths; the stored paths decide where the track lies.
- New runtime module `RailwayTurnouts` (engine-free `TurnoutCore/` plus `TurnoutUnreal/`) above RailwayTrack. RailwayRendering, RailwayEditor and later RailwayPhysics read its layout and state. RailwayTrack stores the data of placed turnouts in the geometry asset (schema 3) but knows no turnout logic.
- `URailwayTurnoutDefinition` (schema 2) stays the reusable template in RailwayDefinitions.
- Requested position, actual mechanical position and released path are separate. The state lives outside of actors and geometry.
- The network of Build 008 reads segments, ports and connections; nothing of it is brought forward.

### Owner decisions on authoring (2026-12-24)

Binding, documented now, **not implemented**.

| ID | Decision |
|---|---|
| SDK-B01 | Route development is completely no-code |
| SDK-B02 | Vehicle development uses Blueprints, data assets and a visual physics graph. Vehicle developers do not need to write C++ |
| SDK-B03 | The native simulation core stays in C++ |
| SDK-B04 | The visual vehicle physics system is officially named **PhysikGraph** |
| SDK-B05 | PhysikGraph is specified and developed in Build 011 RailwayPhysics |
| SDK-B06 | Vehicle integration and the Blueprint API follow in Build 012 RailwayVehicle |

How this fits the rule that physical computation does not move into Blueprint graphs: PhysikGraph **describes** the model (parts, connections, parameters); the C++ core checks and calculates it with a fixed time step. It is not executed as a Blueprint. Blueprints read state and send typed commands. C++ stays possible for own extensions, but is not required.

Open for the specification in 011.1: node set, units and checks of connections, stored format and versions, order of calculation and loops, how missing data are marked, interface for own C++ nodes (they must stay possible), performance per vehicle. Module and class names are not fixed.
