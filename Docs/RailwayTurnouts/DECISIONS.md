# RailwayTurnouts — decisions

Status: Build 007.1. **Section 2 approved by the owner on 2026-12-29. Sections 3 and 4 remain open.**

## Owner approvals — 2026-12-29

All six decisions in section 2 were explicitly approved by the project owner:

| No. | ID | Approved choice |
|---|---|---|
| 1 | TI-O1 | A — own turnout entity replacing a track interval, three ports; downstream local station starts at zero |
| 2 | TO-O1 | A — separate RailwayTurnouts runtime module and proposed builds 007.2–007.10 |
| 3 | DD-O1 | A — shared definition, hand selected at placement |
| 4 | MAT-O1 | A — tan α = 1/n as standard |
| 5 | MAT-O3 | A — exact common inclined plane; derived cross slope, not an arbitrary speed-related cant |
| 6 | MAT-O2, REN-O2 | B — rotation for hinged blades, defined bending zone for flexible blades |

Sections 3 and 4 remain open for their respective builds. Direct angle input and asymmetric imported components are review suggestions, not additional owner approvals. Real HSB dimensions remain unverified.

## 1. Confirmed requirements (B)

From the owner's brief for 007.1, or decided earlier.

| ID | Requirement |
|---|---|
| TO-B01 | The turnout is calculated geometry of the SDK in SI units and `double`. Unreal splines and meshes are never the source |
| TO-B02 | Never two complete track meshes laid over each other |
| TO-B03 | No invented real dimensions. Synthetic values are marked as such; real ones need a source |
| TO-B04 | Different gauges; own turnout models and definitions are possible |
| TO-B05 | Building needs no code. *Lay Track* branches from an existing track in the eight steps of the brief; a precise mode for a concrete definition exists beside it |
| TO-B06 | Tracks that only cross never become a turnout or crossing |
| TO-B07 | The surface of 006.10 stays. The Landscape is never changed. No dependency on Cesium |
| TO-B08 | Geometry, rendering, logical connection and later vehicle physics are separate |
| TO-B09 | Requested position, actual position and released path are three different things |
| TO-B10 | First simple left and right turnouts; the other types must not be excluded |
| TO-B11 | 007 creates only the connection data that turnouts need. The network is Build 008, vehicle physics 011 |
| TO-B12 | Small tests in the order of the brief, no large tours through the user interface as acceptance; GPU rules of [AGENTS.md](../../AGENTS.md) |
| TO-B13 | Connected track never moves and is never changed silently (since 006.8) |

## 2. Needed before 007.2

These answers change the mathematics, the module or the order of work.

| No. | Question | Alternatives | Recommendation | If decided otherwise |
|---|---|---|---|---|
| **1** (TI-O1) | What is a turnout in the data? | **A** own entity that replaces an interval of the track; **B** overlay on an uncut track; **C** its paths as normal tracks in a group; **D** node of the network; **E** data in the level actor. Comparison: [TRACK_INTEGRATION §1](TRACK_INTEGRATION.md) | **A**. Every metre of track has one owner and neighbours stay protected. Price: the main track is cut, and stations behind the turnout start at 0 | almost all documents change |
| **2** (TO-O1) | New runtime module `RailwayTurnouts` and the sub-builds 007.2 to 007.10? | module: own / inside RailwayTrack. Order: [IMPLEMENTATION_ROADMAP](IMPLEMENTATION_ROADMAP.md) / picture first | own module; mathematics, then data, then picture | new plan |
| **3** (DD-O1) | Left and right turnout | one definition, hand chosen when placing / one definition for each hand | one definition; the left one is the mirror image | other fields and a doubled list of definitions |
| **4** (MAT-O1) | Meaning of an entered ratio 1:n | `tan α = 1/n` / centre line measure `2·atan(1/(2n))` / the user chooses | `tan α = 1/n`, with the angle shown beside it | another conversion; a real drawing decides better than we can |
| **5** (MAT-O3) | Turnouts in a gradient | exact common plane, the branch gets a small cant / refuse / ignore the cross slope (3.5 mm and 2.5 mm error at 40 ‰ in the synthetic case) | exact common plane | without gradients 007.2 is smaller, but turnouts on mountain lines are impossible |
| **6** (MAT-O2, REN-O2) | How a flexible blade moves | rotation only / rotation and a bending zone at the heel / clamped beam | rotation for hinged blades, bending zone for flexible ones | rotation only shows a flangeway that is too wide at flexible blades |

## 3. Recommendation applies unless the owner objects

Each one is decided at the latest at the start of the named build. Reasons and alternatives are in the linked document.

Used as recommended by 007.2, without objection so far: DD-O4, MAT-O4, MAT-O5, PI-O3, PI-O5. The others belong to later builds.

**Decided by the owner on 2026-12-30 (TO-O4):** in Build 007 the layout of `TurnoutCore` describes the simple turnout only, with one frog and two paths. Other types (three-way turnout, crossings) are not excluded, but need another interface in a later build. The general crossing search can be used for them.

**Decided by the owner on 2026-12-30 (DD-O5):** the new SDK always saves schema 3, also for routes without turnouts. 006.10 then shows such a route but refuses to change it; the way back is a backup or Git.

**Confirmed by the owner on 2026-12-31, as implemented in 007.3:** DD-O2, DD-O3, TI-O4, PI-O1, RS-O6, REN-O1, REN-O3, REN-O6. The three REN decisions are only data fields so far; nothing is drawn yet.

Used as recommended by 007.3 and not confirmed separately: VT-O1, VT-O4 (test procedure, carried out).

**Confirmed by the owner on 2027-01-02, as implemented in 007.4:** TI-O2 (`RemoveTurnout` makes the track continuous, `DeleteTurnout` leaves a gap). TI-O3: a placed turnout cannot be changed yet; only its rule for the neighbours is in effect, no connected end is moved. The differences E1–E5 of the [report](BUILD007_04_IMPLEMENTATION.md) are accepted too.

Open since the review by Codex: should a route save a list of its geometry packages? Then an unreadable file of another route would not have to block changes. It would change the project format, so nothing was done. Until then every unreadable asset file in the project blocks.

| ID | Question | Recommendation | Build |
|---|---|---|---|
| DD-O2 | side of the drive | field of the placed turnout | 007.3 |
| DD-O3 | old turnout definitions (schema 1) | keep their values as information, never guess the missing ones | 007.3 |
| DD-O4 | form of the branch | straight – arc – straight now, others later | 007.2 |
| DD-O5 | route without turnouts saved by the new SDK | always schema 3. **Effect: 006.10 and older then refuse to change such a route** | 007.3 |
| TI-O2 | Delete on a turnout | track becomes continuous again; leaving a gap is a second command | 007.4 |
| TI-O3 | change of a turnout with a connected branch | refuse and offer "disconnect and continue" | 007.4 |
| TI-O4 | joint between turnout and track | second array and only one query function | 007.3 |
| MAT-O4 | lengths in a gradient | plan lengths, as everywhere in RailwayTrack | 007.2 |
| MAT-O5 | tracks with the pivot at the low rail | refuse if there is cant | 007.2 |
| REN-O1 | shape of the blade | rail profile, cut; an own profile is optional | 007.3 |
| REN-O3 | long sleepers | procedural box; imported meshes have priority | 007.3 |
| REN-O4 | two turnouts port to port | connection allowed; common sleepers into the other turnout not drawn in 007 | 007.7 |
| REN-O5 | trackbeds behind the ports | both are trimmed; lowering one is the fallback | 007.7 |
| REN-O6 | construction with imported rails | extra rail profile in the definition | 007.3 |
| REN-O7 | recess in the stock rail for the tip | none in 007 | 007.5 |
| REN-O8 | sleepers beyond the ports | belong to the turnout | 007.7 |
| EW-O1 | place of branching | in *Lay Track*; precise mode as a second button | 007.6 |
| EW-O2 | clicked point | start of the turnout (`Toe`) | 007.6 |
| EW-O3 | confirming | the second click holds the shape, Enter or *Create Turnout* creates it. One action more than creating at once, but no track is cut by accident | 007.6 |
| EW-O4 | end a chain on a track | with the key C, never automatically | 007.9 |
| EW-O5 | synthetic examples | the user chooses a definition or an example once for each gauge; it is remembered. **Effect: in a new project the very first branch asks for this choice**, because the SDK has no real definitions. Alternative: use a labelled example at once if nothing else exists | 007.6 |
| EW-O6 | track behind a branch in a gradient | cant ramp on the straight | 007.6 |
| EW-O7 | crossover as one command | later; by hand it is possible | after 007 |
| EW-O8 | own values with the pointer | typed values first | 007.6 |
| EW-O9 | press–drag–release | both gestures | 007.6 |
| RS-O1 | owner of the state | world subsystem, not the actor | 007.8 |
| RS-O2 | simulation clock | own fixed step until 011 brings a common one | 007.8 |
| RS-O3 | command while secured or occupied | refuse with a reason, never carry out later | 007.8 |
| RS-O4 | detection gap | with the first fault model, not now | after 007 |
| RS-O5 | vehicle reaches a moving turnout | the movement goes on; final answer in 011 | 011 |
| RS-O6 | names of switch and positions | fixed: `Main`, `Through`, `Diverging` | 007.3 |
| PI-O1 | "what is connected here?" | one function in the runtime module RailwayTrack | 007.3 |
| PI-O2 | place where a wheelset chooses its path | blade tip | 007.8 |
| PI-O3 | lowered blade tip and frog point | optional values and one function for picture and physics | 007.2 |
| PI-O4 | contact query | already in 007, as pure functions | 007.8 |
| PI-O5 | wheelset values for checks | typed for the check, not saved; they belong to the vehicle | 007.2 |
| VT-O1 | test files of the old format | first step of 007.3 | 007.3 |
| VT-O2 | reference values for clothoids | later | after 007 |
| VT-O3 | pictures | looked at by a person | 007.5 |
| VT-O4 | test of new files in a real 006.10 | once for each schema | 007.3 |

## 4. Open without a recommendation

| ID | Question | When |
|---|---|---|
| TO-O2 | Which other type comes first: curved, symmetrical, three-way, crossing or slip? | after 007.10 |
| TO-O3 | Is there a drawing of a real turnout with source and permission? Without one there is no real definition, only synthetic examples | any time; useful before 007.3 |

## 5. Effect on earlier decisions

These changes become valid only with the approval. The older documents are not edited in 007.1.

| Earlier decision | Change |
|---|---|
| [RR-D20](../RailwayRendering/DECISIONS.md) contributor interface `IRailwayTrackRenderContributor` with claims on an alignment, planned for "Build 009" | not needed for turnouts: the turnout owns its interval and draws it itself. `IFrameSource` stays internal. The number 009 is from the old order; turnouts are 007 |
| [FUTURE_TRACK_REFERENCES](../RailwayEditor/FUTURE_TRACK_REFERENCES.md), question 1, IDs | turnouts store no ID of elements or sections; the station map is enough |
| question 2, refusing | no question before a change; `BrokenBy` protects the joint after its extension to ports |
| question 3, three tracks in one place | ports; an end still has one partner |
| question 4, direction and side | the hand counts from `Toe` and does not depend on the direction of the track |
| schema of `URailwayTrackGeometryDefinition` | 2 → 3 |
| schema of `URailwayTurnoutDefinition` | 1 → 2; the class gets its own header |
| `ConnectionAt` in RailwayEditor | replaced by `JointAt` in RailwayTrack in product code; it stays for existing tests |
| `FEnd`, `FFit`, `Compare`, `EndOf`, `Reverse` in RailwayEditor `EditCore` | move to TrackCore, old names stay |
| header of `URailwayTurnoutDefinition` | C++ projects that use the class must include the new header |
| message "Branches need a turnout, which is planned for Build 007" | replaced in 007.6 |

No new dependency on other software and no new asset type.
