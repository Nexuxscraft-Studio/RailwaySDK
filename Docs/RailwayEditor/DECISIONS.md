# RailwayEditor — decision register

**B** = binding owner decision. **P** = proposal, implemented as written after approval of Build 006.1. **O** = open, needs an owner answer.

## 1. Binding

| ID | Decision | Source |
|---|---|---|
| ED-B01 | RailwayEditor (006) comes before RailwayMap (007); numbers 001–015 as in ROADMAP | 006.1 brief §2 |
| ED-B02 | Native Unreal integration; no reinvention of engine functions | §3 |
| ED-B03 | Track is laid by hand by the user | §23 |
| ED-B04 | RailwayTrack is the only geometry authority; no UE spline as source | §5, §11 |
| ED-B05 | KML/KMZ is a reference only | §7 C |
| ED-B06 | Corridor 3000 m on each side by default, adjustable | §7 D, GEO-D26 |
| ED-B07 | No separate track-tile system; native World Partition | §9, GEO-D28 |
| ED-B08 | Cesium/ion is the standard source for aerial imagery | §10 |
| ED-B09 | Imagery is shown directly on the native Landscape surface | §10 |
| ED-B10 | No visible Cesium terrain, no second surface, no floating planes | §10 |
| ED-B11 | Official DGM1 stays the elevation source; imagery never changes heights | §10 |
| ED-B12 | No mandatory Cesium dependency; Shipping works without it | §10.14 |
| ED-B13 | Imagery is an **independent overlay**: no material function, no material exchange, no change of custom materials, no extra geometry, no collision change, opacity 0–100 %, on/off at any time; off shows the original unchanged | owner correction, replaces earlier material proposals |
| ED-B14 | The data root safety check stays | §8 |
| ED-B15 | Route development is completely **no-code**: every step from a new route to finished track works in the editor without C++ and without Blueprints | owner, 2026-12-24 |
| ED-B16 | The overlay must be validated explicitly in the real editor viewport, with World Partition streaming, with Nanite, and for Cesium compatibility. Until then none of these counts as working | owner, 2026-12-24 |
| ED-B17 | The route has place/region, author and a default gauge. The gauge is configurable and only a preset for new tracks, never a limit of the route | owner, 2026-12-25 |
| ED-B18 | RailwaySDK is open source under the MIT License. The Selketalbahn Simulator and its content are separate | owner, 2026-12-25 |
| ED-B19 | KML lines are only shown. No snap to them, no track made from them, no hidden link and no setting for it | 006.7 brief §11 |

## 2. Proposals

| ID | Proposal | Reason | Document |
|---|---|---|---|
| ED-P01 | (approved with ED-O05) Two editor modules `RailwayEditor` and `RailwayEditorImagery` | shader loading phase, clear cut | [MODULE_DEPENDENCIES](MODULE_DEPENDENCIES.md) |
| ED-P02 | Cesium code only in the optional plugin `RailwayCesium` behind a provider interface | ED-B12, other sources later | [CESIUM_INTEGRATION](CESIUM_INTEGRATION.md) |
| ED-P03 | Overlay = scene view extension after tonemapping plus a stencil mask of the Landscape | the only tested way that is independent of the material; measured | [PROJECTION](NATIVE_LANDSCAPE_IMAGERY_PROJECTION.md) |
| ED-P04 | Imagery is reprojected into the route frame (rings around the camera) | one affine map is 0.9 m wrong at 3 km; exact and cheap per pixel | [TRANSFORMATIONS](IMAGERY_COORDINATE_TRANSFORMATIONS.md) |
| ED-P05 | Overlay is unlit | readable at night and in shadow, colours like the source | [PROJECTION](NATIVE_LANDSCAPE_IMAGERY_PROJECTION.md) |
| ED-P06 | Railway Mode (`UEdMode`) plus dockable tabs, one saved layout | native behaviour | [EDITOR_WORKSPACE](EDITOR_WORKSPACE.md) |
| ED-P07 | Edit operations are pure functions without UObjects | testable, usable for undo and preview | [API](API_SPECIFICATION.md) |
| ED-P08 | Wizard writes a draft and a journal; creation can resume | long steps cannot be one transaction | [WIZARD](ROUTE_CREATION_WIZARD.md) |
| ED-P09 | Choosing a folder creates the data root after one confirmation, too wide folders are refused; relative entries are read against the root first; every refusal names its cause | owner test 005.10 | [GEODATA](GEODATA_WORKFLOW.md) |
| ED-P10 | One transaction per finished user action; generation is outside Undo | existing rule of RailwayGeoEditor | [UNDO](UNDO_REDO_AND_TRANSACTIONS.md) |
| ED-P11 | Token is encrypted per Windows user and stored outside the project | not commit-able, not in assets | [CESIUM_INTEGRATION](CESIUM_INTEGRATION.md) |

## 3. Owner decisions

The owner answered on 2026-12-24. "Approved" means the recommendation in the same row. Everything marked "open" is still a question.

| ID | Question | Options | Recommendation | Needed by | Status 2026-12-24 |
|---|---|---|---|---|---|
| ED-O01 | Workspace design | wireframes in UI_DESIGN as shown / changes | approve the layout, review the look in 006.2 with a real screenshot | 006.2 | approved |
| ED-O02 | How track is placed | A chain of elements with mouse and numbers; B only connect two tangents; C trace a line and fit | A as main tool, B as "Connect" tool, C later | 006.7 | answered by the 006.7 brief: chain of elements with mouse and numbers; reaching another end is part of the same tool; C is excluded for KML (ED-B19) |
| ED-O03 | Owner of saved geometry | A new asset `URailwayTrackGeometryDefinition` in RailwayTrack; B inside the network definition; C in level actors | **A**, several alignments per asset, several assets per route, with a field for the basis of the drawing (source, licence, attribution) | before 006.7 | approved |
| ED-O04 | Runtime host that shows an alignment asset | new `ARailwayTrackActor` in RailwayRendering / extend the preview actor | new actor, preview actor stays a test tool | before 006.7 | approved |
| ED-O05 | Module split | ED-P01 | approve | 006.2 | approved |
| ED-O06 | Cesium split and name | plugin `RailwayCesium` / `RailwayGeoCesium` / module in RailwaySDK | separate plugin `RailwayCesium` | 006.6 | open |
| ED-O07 | Adapter technique | A own pinned cesium-native build; B link through Cesium for Unreal; C own small ion REST client | spike A first; C if A fails, after reading the official API documentation; B only with an official 5.9 release | start of 006.6 | open |
| ED-O08 | Overlay technique | ED-P03 | approve, with the gates in PROJECTION §7 | 006.6 | open |
| ED-O09 | Imagery for laying track | A own/official orthophoto uploaded to the owner's ion account; B commercial global imagery for viewing only; C written permission of a provider | **A**, with B only for viewing | before 006.6 | approved in principle, **only after the licence check** |
| ED-O10 | Project setting `r.CustomDepth=3` for the overlay | permanent project setting / one change per session at the first use | permanent setting in projects that author routes; a change at runtime registers all components again. The SDK never changes the project setting by itself | 006.6 | open |
| ED-O11 | Imagery memory | 512 MiB total, 6 rings of 2048 px from 0.25 m | approve as start values, measure | 006.6 | open |
| ED-O12 | Imagery cache | memory only / disk cache where the licence allows | memory only | 006.6 | open |
| ED-O13 | Terrain conformance | lower only (today) / lower and fill / full cut and fill with slopes | cut and fill with slopes, lower-only stays available | 006.9 | approved 2026-12-28 (E4), for part B; **deferred 2026-12-29** |
| ED-O14 | Embankment form | in the Landscape layer / as mesh of the trackbed | Landscape layer, limited by the 1 m grid; mesh only for walls and later builds | 006.9 | approved 2026-12-28 (E4); **deferred 2026-12-29** |
| ED-O15 | Scope and order 006.2–006.10 | brief order / changes in IMPLEMENTATION_ROADMAP | brief order with two early spikes and the path fix first | 006.2 | approved |
| ED-O16 | Fix the confusing import messages now | small separate fix / wait for 006.3 | separate fix, the manual 005.10 check depends on it | now | approved, own small pull request |
| ED-O18 | Download and local build of cesium-native for the spike (open source, Apache-2.0, with vcpkg packages) | approve / no spike before 006.6 | approve after 006.2; size is stated before the download | after 006.2 | approved, after 006.2 |
| ED-O19 | Imagery uses ETRS89 coordinates as WGS 84, about 1 m uncertainty | accept for display / ask for each source | accept once per source, shown in the panel; never for track or terrain | 006.6 | open |
| ED-O20 | Is a track drawn from an image an adaptation of the image data? | legal advice of the owner | clarify before a route is published; attribution is stored in any case | before publishing | open |
| ED-O17 | Gauge of a visual definition | new field in the asset (schema change) / no check | new optional field | 006.9 | approved 2026-12-28 (E6): a stated gauge that does not match is refused |

## 4. Effects on earlier decisions

| Earlier | Effect |
|---|---|
| GEO-D14 "Cesium: background only" | stays for terrain. For imagery replaced by ED-B08/B09 |
| GEO-D16 Web Mercator for display only | unchanged and respected: the overlay never feeds geometry |
| GEO-O12 start of 005.9 | 005.9 stays deferred; imagery moves to 006.6 |
| GEO-O14 numbering | decided by the owner (ED-B01) |
| RailwayTrack O-01 container | answered by ED-O03, built in 006.7 |
| RR-O07, RR-O16 baked track chunks | open, not touched |

Vehicle development and PhysikGraph are decisions for the whole SDK: [ARCHITECTURE, owner decisions](../../ARCHITECTURE.md#owner-decisions-on-authoring-2026-12-24).

## 5. Decisions made while building 006.7

Within the brief; the owner can change them.

| Topic | Decision | Document |
|---|---|---|
| order of height sources | snapped end, Gradient Lock, terrain, Elevation, Gradient | [placement §3](INTERACTIVE_TRACK_PLACEMENT.md) |
| Elevation Offset | top of rail above terrain or Elevation | same |
| parallel of a clothoid | chain of clothoids, at most 0.1 mm beside the exact parallel, stored as normal segments | [parallels](PARALLEL_TRACK_GEOMETRY.md) |
| connection | geometric fact with an own ID in the geometry asset; no network node | [connections](TRACK_CONNECTIONS.md) |
| extending or new track | a chain that starts at a free last end extends that track; everything else is a new track | [placement §2](INTERACTIVE_TRACK_PLACEMENT.md) |
| nearly equal stations | at least 1 mm between vertical curves, borders exactly equal | [mathematics §4](TRACK_PLACEMENT_MATHEMATICS.md) |
| changing the construction of laid track | only the look changes; the cant reference width stays, although the rails may be some millimetres nearer | [placement §5](INTERACTIVE_TRACK_PLACEMENT.md) |
| tolerances of 003 | unchanged | — |

## 6. Decisions made while building 006.8

Within the brief; the owner can change them.

| Topic | Decision | Document |
|---|---|---|
| preview | one unsaved preview for all inputs (number, handle, profile); Apply writes exactly that | [quickstart](TRACK_GEOMETRY_EDITING_QUICKSTART.md) |
| connected ends | a change that would open a connection is refused; the other track never moves | [connections](TRACK_CONNECTIONS.md) |
| both ends fixed | only straight – curve – straight, and not with one single gradient from end to end | [mathematics §9](TRACK_EDITING_MATHEMATICS.md) |
| places close together | equal or at least 0.9 mm apart; a split that is nearer to a vertical curve is refused | [mathematics §10](TRACK_EDITING_MATHEMATICS.md) |
| Join | equal gradient needed; moves at most 0.01 mm | [mathematics §6a](TRACK_EDITING_MATHEMATICS.md) |
| Heights from Terrain | limits are always entered by the user, no preset; gaps are never bridged | [mathematics §11](TRACK_EDITING_MATHEMATICS.md) |
| parallel offset after Reverse | stays, counted in the direction in which the group was laid | asset header |
| data of later builds | open questions, nothing built | [requirements](FUTURE_TRACK_REFERENCES.md) |

## 7. Decisions made while building 006.9 part A

Within the approval of 2026-12-28 (E1 to E3, E6 to E8); the owner can change them.

| Topic | Decision | Document |
|---|---|---|
| custom version of the geometry asset | a new one beside the old one, so that 006.8 still opens the file | [schema](Build006_09/SCHEMA_AND_DOWNGRADE.md) |
| Join of different constructions | allowed, the change stays at the joint | [track visuals](Build006_09/TRACK_VISUALS.md) |
| construction that does not fit in one part | simple rails in this part with a message; the rest of the track stays | [validation](BUILD006_09_A_VALIDATION.md) |
| own copies | saved at once in the folder of the route; Undo takes back the use, not the file | [quickstart](TRACK_VISUALS_QUICKSTART.md) |
| tolerance of a stated gauge | value of the definition, 20 mm at first | asset tooltip |

## 8. Decisions for 006.10

The owner approved the [layout](Build006_10/LAYOUT_PROPOSAL.md) on 2026-12-29 with two changes; the rest was decided while building.

| Topic | Decision | By |
|---|---|---|
| Height Profile | closed in the standard layout | owner |
| *Apply* and *Cancel* | always in view while a change is not confirmed: a bar in the 3D viewport | owner |
| automatic terrain conformance | deferred; track never changes terrain | owner |
| existing layouts of users | never changed; the new one comes only with *Reset Railway Layout...* after a question | builder |
| unit of a click (segment, section, track) | moved from Track Snapping to Route Properties | builder |
| public editor interface | only additions: `bInMenu`, `bHideWhenOff` in `FRailwayToolDescriptor`, `Track` in `FRailwayEditorIssue` | builder |
| elevation tiles | read on another thread; the profile shows that heights are missing until they are there | builder |
