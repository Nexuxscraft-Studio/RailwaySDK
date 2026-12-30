# RailwayTurnouts — architecture

Status: Build 007.1, specification for the owner's approval. **Only the mathematical part `TurnoutCore` is implemented (007.2, [report](BUILD007_02_IMPLEMENTATION.md)); no assets, picture, editor or state.** Class and field names are proposals.

| Mark | Meaning |
|---|---|
| **B** | confirmed requirement: owner brief of 007.1 or an earlier owner decision |
| **P** | proposal of this build, valid after approval |
| **O** | open, needs an answer of the owner |

All marked items are listed in [DECISIONS](DECISIONS.md).

| Document | Content |
|---|---|
| [MATHEMATICS](MATHEMATICS.md) | geometry, formulas, limits, tolerances, reference cases |
| [DATA_DEFINITIONS](DATA_DEFINITIONS.md) | turnout definition, stored turnout, versions |
| [TRACK_INTEGRATION](TRACK_INTEGRATION.md) | ports, inserting into track, removing, undo |
| [RENDERING](RENDERING.md) | rails, frog, blades, sleepers, ballast, streaming |
| [EDITOR_WORKFLOW](EDITOR_WORKFLOW.md) | branching with Lay Track, precise placement, editing |
| [RUNTIME_STATE](RUNTIME_STATE.md) | position, movement, locking, released path |
| [PHYSICS_INTERFACES](PHYSICS_INTERFACES.md) | data for the wheel–rail contact of later builds |
| [VALIDATION_AND_TESTS](VALIDATION_AND_TESTS.md) | tests and acceptance |
| [IMPLEMENTATION_ROADMAP](IMPLEMENTATION_ROADMAP.md) | sub-builds 007.2 and later |
| [DECISIONS](DECISIONS.md) | decision register, open questions |

## 1. Starting point in the code (master `dbbc5d7`)

| Exists | Consequence |
|---|---|
| `FTrackAlignment`: one path without branches, immutable, straight/arc/clothoid, parabolic heights, cant | a path through a turnout can be a normal alignment; no second geometry type |
| `URailwayTrackGeometryDefinition` (schema 2): tracks and connections of a route in one asset | place for the stored turnouts; one undo step covers all |
| `FRailwayTrackConnection`: exactly two track ends; each end is used once | the front of a turnout serves two paths, so ends of tracks alone are not enough: ports are needed |
| A change that would open a connection is refused (`BrokenBy`); connected track never moves | a turnout can protect its neighbours by the same rule, without a second kind of lock. The check must learn about ports first, and so must `Join` and the backup of an edit step ([TRACK_INTEGRATION §5](TRACK_INTEGRATION.md)) |
| `Split`, `Join`, `CutOut`, `OnStationsChanged` | building blocks for inserting and removing a turnout |
| `URailwayTurnoutDefinition` (schema 1): type, length, radius, angle; registered, used only by a test | is extended to schema 2; no new asset type |
| `URailwayTrackVisualDefinition`: rail profile, sleeper, fasteners, trackbed, materials | is referred to, not copied |
| Messages "Branches need a turnout, which is planned for Build 007" in connecting and laying track | the places where the editor gets its new behaviour |
| `URailwayTrackNetworkDefinition`: only lists of names | stays untouched until Build 008 |

## 2. Core idea (P)

**A turnout is an entity of its own.** Normally it replaces an interval of a track; it can also continue a track beyond its end or be placed without track. It consists of

1. **ports**: the places where it is connected to track or to other turnouts. Their place is the end of a path and is not stored a second time;
2. **paths**: normal alignments of RailwayTrack from port to port;
3. **a layout**, calculated from the paths and the definition: rails, blades, frogs, wing and check rails, flangeways, sleepers;
4. **switches**: the movable parts, each with a position, and a table that says which path needs which positions.

The simple turnout has three ports, two paths, one frog and one switch. The other types are other numbers of the same four things (§6). The rails are derived from the paths as offset curves, and frogs are the places where two gauge faces cross. Nothing depends on a fixed list of premade shapes.

The comparison with other approaches is in [TRACK_INTEGRATION](TRACK_INTEGRATION.md).

## 3. Modules (P)

```mermaid
flowchart LR
    RE[RailwayEditor] --> RR[RailwayRendering]
    RE --> TU[RailwayTurnouts]
    RV[RailwayRenderingEditor] --> RR
    RV --> TU
    RR --> TU
    TU --> RT[RailwayTrack]
    TU --> RD[RailwayDefinitions]
    RT --> RD
    RD --> CO[RailwayCore]
    RT --> CO
    PH[RailwayPhysics, Build 011] -.-> TU
    NW[Network, Build 008] -.-> TU
```

| Place | Responsibility |
|---|---|
| `RailwayDefinitions` | `URailwayTurnoutDefinition`, schema 2 |
| `RailwayTrack` | only the **stored data**: `FRailwayStoredTurnout` and `FRailwayTurnoutConnection` in the geometry asset, because tracks and turnouts must be changed, saved and undone together. No turnout logic. In addition the engine-free comparison of two track ends, moved from RailwayEditor, and `JointAt` |
| `RailwayTurnouts` (new, Runtime) | `TurnoutCore/` (engine-free): geometry, layout, validation, state machine. `TurnoutUnreal/`: conversion from the assets, runtime states |
| `RailwayRendering` | meshes and instances from the layout, `ARailwayTurnoutActor` |
| `RailwayRenderingEditor` | data check of a definition with its references |
| `RailwayEditor` | placing, changing and removing; engine-free edit functions in `EditCore` |
| `RailwayPhysics` (later) | reads layout and state, never the rendering |

Rules: `RailwayTrack` never depends on `RailwayTurnouts`. No dependency on RailwayGeo, Landscape or Cesium. The game contains no editor code. `TurnoutCore` follows the rules of `TrackCore`: standard library and TrackCore only, `/fp:precise`, metres and radians, `double`.

## 4. Conventions

- **Turnout frame**: origin at the port `Toe` on the track centre line; X in the direction from `Toe` to `Through`, Y to the right, Z up. The same handedness as RailwayTrack; curvature is positive to the right.
- **Hand** σ: +1 right turnout, −1 left turnout, seen from `Toe` towards the frog. A left turnout is the mirror image `y → −y`.
- **Facing** movement runs from `Toe` to the frog, **trailing** movement towards `Toe`.
- **Gauge** is measured between the gauge faces at the measuring depth below the running surface, as in RailwayTrack.
- Station along a path is the horizontal station of its alignment, 0 at its `From` port.

| Port (simple turnout) | German | Paths |
|---|---|---|
| `Toe` | Weichenanfang | `Through`, `Diverging` |
| `Through` | Weichenende, Stammgleis | `Through` |
| `Diverging` | Weichenende, Zweiggleis | `Diverging` |

The simple turnout has one switch, `Main`, with the positions `Through` (p = 0) and `Diverging` (p = 1). Names of ports, switches and positions are saved in routes, so they are fixed from 007.3 on (RS-O6).

| English term | German | English term | German |
|---|---|---|---|
| stock rail | Backenschiene | wing rail | Flügelschiene |
| switch blade | Zungenschiene, Zunge | check rail | Radlenker |
| blade tip, heel | Zungenspitze, Zungenwurzel | flangeway | Rille |
| closure rail | Zwischenschiene | slide plate | Gleitplatte |
| frog, crossing | Herzstück | drive rod, lock | Stellstange, Verschluss |
| frog point | Herzstückspitze | point machine | Weichenantrieb |

## 5. Data flow

```mermaid
flowchart TD
    D["URailwayTurnoutDefinition: reusable values"] --> S["Editor: place and check"]
    M["Track at the chosen place"] --> S
    S --> I["FRailwayStoredTurnout: stored paths, hand, definition"]
    I --> C["TurnoutCore: compile"]
    D --> C
    C --> L["FTurnoutLayout, immutable"]
    L --> R["Rendering"]
    L --> P["Physics, later"]
    Q["Runtime state: requested, actual, locked"] --> R
    Q --> P
```

1. **The stored paths are the truth** for the place of the track. They are written once when the turnout is placed. Editing the definition later never moves existing track.
2. **The definition is the template** for new turnouts and the source of the parts that do not decide the place of the track (blades, flangeways, sleepers, look). For a placed turnout, gauge, radius, angle and lengths are always read from the stored paths, never from the definition.
3. If a definition is changed so that it no longer matches the stored paths, validation reports it, and the user decides whether to update the turnout.
4. **Layout and meshes are never saved**; they are calculated. **The state is not geometry**: the asset stores only the normal position, the running game holds the actual one.
5. Other values of one single turnout are an own copy of the definition in the folder of the route, as for track constructions since 006.9. There is no second, inline kind of definition. The stored turnout itself holds only what differs by nature from place to place: hand, normal position and, if approved (DD-O2), the side of the drive.

## 6. Other types on the same model (P)

Only simple turnouts are part of Build 007. This table is the check that the model does not exclude the others.

| Type | Ports | Paths | Frogs | Switches | Needed in addition |
|---|---:|---:|---:|---:|---|
| simple left, right | 3 | 2 | 1 | 1 | — |
| symmetrical | 3 | 2 | 1 | 1 | no path is the straight one; which port is "through" is a convention |
| curved, inside or outside | 3 | 2 | 1 | 1 | curved through path, later cant |
| three-way | 4 | 3 | 3 | 2 | second switch behind or inside the first; overlapping blades |
| diamond crossing | 4 | 2 | 4 (2 common, 2 obtuse) | 0 | obtuse frogs with check rails |
| single slip | 4 | 3 | 4 | 2 | blades inside the crossing |
| double slip | 4 | 4 | 4 | 4 | as before |
| crossover between parallel tracks | — | — | — | — | not an entity: two turnouts and a track between them, made in one step by an editor command |

The numbers of switches count independently movable groups of blades; real drives may couple them. Movable frogs are an additional switch of the same kind.

## 7. Limits of the first implementation (P)

- one straight through path without cant and without vertical curve. The gradient may differ from zero; the diverging path then gets the matching heights and a small cant, so that both tracks lie in one plane ([MATHEMATICS §8](MATHEMATICS.md));
- the diverging path is a chain of straights and arcs that starts tangentially;
- fixed frog; one gauge; no dual gauge;
- two end positions and the movement between them, no interlocking.

The mathematics takes any path that RailwayTrack can describe. The limits are checked in one place, so later builds can remove them one after another.

## 8. What Build 007 does not contain

Routing over several turnouts, speeds and rules (008), signals, interlocking, AI, multiplayer, vehicle physics (011, 012), sound (015), changes of the Landscape, a new design of the editor surface.
