# RailwayTurnouts — connection with track

Status: specification of Build 007.1. **Implemented in 007.3: §2 and the data of §3, with `JointAt`** ([report](BUILD007_03_IMPLEMENTATION.md)). **Implemented in 007.4: cutting, inserting, removing and changing track beside turnouts** ([report](BUILD007_04_IMPLEMENTATION.md), differences in its §8). Moving and updating a placed turnout are not implemented (007.9). Code sketches are proposals. B, P and O as in [ARCHITECTURE](ARCHITECTURE.md). Statements about today's behaviour were read in the code (file and function are named), not tested again.

Short names: `Editing` = `RailwayTrackEditing.cpp`, `Changing` = `RailwayTrackChanging.cpp`, `EditCore` = `EditCore/TrackGeometryEdit.cpp`, all in RailwayEditor. `T1`, `T2` = the track before and behind the turnout, in the stations of the old track.

## 1. Approaches

| | For | Against, checked in the code |
|---|---|---|
| **A** entity that replaces an interval | One owner for every metre of track. Each end still has one partner. Neighbours are protected by the check that exists (`BrokenBy`). `CutOut` and `Join` exist. Same model for all later types | The track is cut: a second track ID, stations of `T2` start at 0. Removing must join again. Every place that asks "is this end connected?" must also know ports (§5) |
| **B** overlay on an uncut track, branch starts at a station | Track ID, stations, sections and constructions stay. Removing is trivial. Attractive for crossings | Nothing protects the interval: `Apply`, `Reverse`, `Split`, `Join` and `Delete` change it freely, and listeners of `OnStationsChanged` can follow but not refuse. A new lock would be needed in all of them. The renderer draws the whole track, so rails and sleepers would have to be left out in a range. The branch needs a new kind of connection "end to station" anyway, and `Reverse` exchanges left and right of the stored place |
| **C** paths as entries in `Tracks`, grouped by a record | Building, saving and evaluating exist | Every entry of `Tracks` gets an actor (`Editing: PlaceActors`), so both paths would be drawn over each other: forbidden (B). Both paths start in the same place, but `FRailwayTrackConnection` allows one partner per end. `OpenPairs`, `NearestEnd`, `Pick`, Split, Delete, sections and constructions would all work on single paths and need exceptions |
| **D** node of the network, or connection with three ends | Fits graph search | Describes *that* three tracks meet, not the common track between Toe and frog. Two of the three ends would not fit each other (`WhyNotFitting`). Belongs to Build 008 |
| **E** data in the level actor | Easy to place | Physics and map need the data without a loaded actor; undo would cover two objects. Rejected for tracks already ([TRACK_PERSISTENCE §2](../RailwayEditor/TRACK_PERSISTENCE.md)) |

**Recommendation A (P).** RailwayTrack planned it the same way: "Turnout geometry will consist of alignments for each path" ([ARCHITECTURE](../RailwayTrack/ARCHITECTURE.md)). B is better in one point, the uninterrupted stationing. If a line needs continuous kilometres, that is a task for 008 (kilometre over several segments), because Split already interrupts stations today.

A is not free: the existing protection covers ports only after the changes in §5.

## 2. Ports and connections

**Port (P)** = turnout ID + role, for example `trn_… / Toe`. Roles are names (`Toe`, `Through`, `Diverging`), so later types can add roles.

- The **pose is not stored**. It is the end of a path that names the port in `FromPort` or `ToPort`. A second copy could contradict the paths.
- All paths at one port must agree in position, height, direction, gradient and cant, with the limits below. For the simple turnout both paths start from the same stored numbers.
- **Orientation**: always the direction that *leaves* the turnout, as `FRailwayTrackView::Leaving` does for tracks: the end of a path as it is, its start through `Edit::Reverse(FEnd)`.
- The cant reference width and the pivot must also be equal if there is cant. `FFit` compares neither today, and with a pivot at the low rail equal numbers mean different heights ([MATHEMATICS §8.4](MATHEMATICS.md)). This matters because the branch of a turnout on a gradient has a small cant.
- Curvature belongs to the path, not to the port. At `Toe` the two paths may have different curvature. The warning about a curvature step at the joint is given for each path; the step of the diverging path that comes from the definition is not a warning.

**Connection (P)**: a new array beside the unchanged one. Struct: [DATA_DEFINITIONS §4](DATA_DEFINITIONS.md).

| | New array `TurnoutConnections` | Generalised `FRailwayTrackConnection` |
|---|---|---|
| Existing records and meaning | unchanged | new kind field; `TrackA` or `TrackB` may be empty |
| Existing readers (Split, Join, Reverse, Delete, renderer) | stay correct for tracks, do not see ports | must all be changed at once, otherwise they treat an empty name as a track |
| One end used twice | must be checked over **both** arrays | one array |
| Older SDK | does not know the array | would load records that `ValidateFields` calls damaged |

Recommendation: new array, but **only one function answers "what is connected here?"** for ends and ports, and it reads both arrays. Direct use of either array outside of it is not allowed. This removes the only real disadvantage.

Rules:

- Compatibility is `WhyNotFitting`: position and height 1e-6 m, direction 1e-8 rad, gradient 1e-8, cant 1e-6 m, gauge 1e-6 m. It takes `FEnd`, so ports need no new mathematics.
- Port to port is allowed, also two ports of one turnout if they really meet (return loop without track between). Two turnouts can follow each other directly, for example `Through` to `Toe` or `Toe` to `Toe`. The connection is always possible; common sleepers or trimmed beds that would reach into the other turnout are not drawn in 007 (REN-O4).
- `ConnectionId` stays the same when a joint passes from one array to the other (track end becomes port on inserting, and back). It is the same place, and 008 may refer to it.
- Stored in the asset of the first turnout (`A`).
- An open port is allowed, like an open track end.

Today the data check does not notice an end that is used twice, nor a missing track: `ValidateFields` only tests ID, empty names and A = B. Uniqueness exists only in `WhyNotConnected`; the renderer silently ignores a second record (`RailwayAssetTracks::Refresh`). The new check must cover both arrays (P).

## 3. Path IDs

**P:** a path is an `FRailwayAlignmentData`. Its `SegmentId` is an address like that of a track: **segment ID + station**. Markers, rules, network and vehicles then need one kind of address.

| ID | Form | Lives as long as |
|---|---|---|
| turnout | `trn_` + short GUID | the turnout, also when it is moved or updated |
| path | `tpt_` + short GUID | the path |
| elements in paths | GUID | as in tracks |

Made like `NewTrackId`. The prefix is only for people; code never reads the kind from it. Segment IDs and element IDs are unique over tracks **and** paths of all geometry assets of the route.

**Where the code assumes that a segment ID belongs to `Tracks`:**

| Place | Today | Needed |
|---|---|---|
| `URailwayTrackGeometryDefinition::FindTrack`, `ValidateFields` | search and uniqueness only in `Tracks` | additional `FindPath`; uniqueness over both. `FindTrack` stays as it is |
| `Editing: Update` (`Views`, `ById`, `Elements`, `EndGrid`, `Twice`) | one view per entry of `Tracks` | own list of turnout views; the check for copies covers turnout and path IDs. **Paths do not become `Views`**, because of actors, picking and `OpenPairs` |
| `Editing: PlaceActors`, `ActorsAreComplete` | one actor per view | additionally one actor per turnout |
| `FRailwayAssetTracks` (RailwayRendering) | neighbours only from `Connections` | a joint to a port looks like an open end; see [RENDERING](RENDERING.md) |
| `FRailwayTrackRange::OnStationsChanged` | takes over `Change.To` without asking whether this track exists | must drop the range if `To` is a path. `FRailwayTrackDraft` does this already (`RememberMark`) |
| `FRailwayEditorIssue::Track` | "SegmentId, if the issue belongs to one track" | may name a path; the jump to the place must find it |
| `URailwayTrackNetworkDefinition::SegmentIds` | plain names | fits already |

## 4. Inserting

### 4.1 Pure function (P)

```cpp
// proposal, EditCore; standard library and TrackCore only
struct FIntervalCut
{
    std::optional<FTrackAlignmentDesc> Before, After;    // empty: nothing remains there
    FTrackAlignmentDesc Inside;                          // in the direction of the track
    std::vector<FStationPiece> BeforeMap, InsideMap, AfterMap;
    std::vector<FChangeIssue> Issues;
};
FIntervalCut CutInterval(const FTrackAlignmentDesc& Desc, const FTrackAlignment& Track, double S0, double S1, const FNewId& NewId);
```

It uses `Tidy` once and then `CutOut` up to three times **on the original track**. Two `Split` calls would also work, but the second would cut an already evaluated copy, the station maps would have to be chained, and at the level of `URailwayTrackEditing` it would be two undo steps with a connection in between that nobody wants.

- `Before` keeps start position and direction bit by bit, as `Split` does.
- Starts of `Inside` and `After` are evaluated by RailwayTrack. The rounding measured for Split is 6e-14 m and 2e-16 rad near the origin ([mathematics §1](../RailwayEditor/TRACK_EDITING_MATHEMATICS.md)); far from the origin it grows with the size of the coordinates but stays far below 1e-6 m. To be tested with large coordinates.
- `CutOut` leaves the old ID on **every** piece of a cut element. On a long straight that would be the same ID three times. Rule: the first remaining piece on a track (`Before`, else `After`) keeps the ID, all other pieces get new ones. Whole elements inside the interval keep theirs and move into the path.
- `S0` and `S1` are tested like the station in `Split`: exactly on a border (within 1e-6 m) or at least `K_ShortestElement` (1 mm) from it; at least 0.9 mm (`K_StationGap`) from ends of vertical curves and from cant points. The tests should be shared with `Split`, not copied.

### 4.2 The interval

| Case | Behaviour (P) |
|---|---|
| inside | `T1` keeps the track ID, `T2` gets a new one, as with Split |
| starts at station 0 | no `T1`; `T2` keeps the ID, as with Delete |
| ends at the end of the track | no `T2` |
| whole track | the track disappears; its stations map to the through path |
| remainder shorter than 1 mm | not possible. The tool offers the nearest place where the turnout touches the end exactly. Typed numbers are never moved silently |
| remainder short but valid | allowed. Warning if it is shorter than the sleeper spacing of its construction; a rail made from an imported mesh may not fit such a piece (`FitsTrackLength`) and is then shown as simple rail |
| longer than the remaining track, at its **end** | the end must be open. The rest is added to the through path: it continues straight with the last gradient. `Append` can build this |
| longer than the remaining track, at its **start** | the same, but there is **no function that adds track in front of a start**. Needed: a small one, or `Reverse` – `Append` – `Reverse` |
| reaches over a connection | refused: "The turnout would reach into '…'. Join both tracks first or move it." The tool never joins by itself |
| starts or ends exactly at a connection | allowed. The connection passes to the port with its ID |
| no track at all | the turnout is placed free, by pose. Both paths come from the definition, all ports are open. Same data |
| track closed to a ring | allowed. The connection of the track with itself passes to `T2` as with Split |

Condition of the first implementation ([ARCHITECTURE §7](ARCHITECTURE.md)): the interval lies on straight elements, without cant and without vertical curve; a vertical curve may end exactly at its border. The function itself has no such limit.

### 4.3 Direction

The main track is **never** reversed. Only the path is turned, if necessary.

| Toe | Through path | `Toe` meets | `Through` meets |
|---|---|---|---|
| at `S0`, frog towards larger stations | `Inside` | `T1`, End | `T2`, Start |
| at `S1`, frog towards smaller stations | `Edit::Reverse(Inside)` | `T2`, Start | `T1`, End |

What `Edit::Reverse` does: the start pose is the evaluated end pose (twice reversed returns within 1e-12 m); element IDs stay in opposite order; curvatures and cant change sign; heights stay; stations are subtracted from the length, and the total length may differ in its last bits because the sum runs the other way, so `Settle` puts the last points on the new end. For a straight without cant only the start pose and rounding matter. The result needs its own run of the builder.

The hand (left or right) counts from `Toe`. It does not depend on the direction of the main track, so reversing `T1` or `T2` later does not touch the turnout. This answers question 4 in [FUTURE_TRACK_REFERENCES](../RailwayEditor/FUTURE_TRACK_REFERENCES.md).

### 4.4 Sequence (P)

Everything up to step 6 is calculation without a transaction, as `PlanJoin` does for Join. The preview uses the same plan.

1. Read track, definition, Toe, direction, hand. Check limits, gauge (1e-6 m) and `CanEdit`.
2. Find `S0`, `S1`; extend if needed; `CutInterval`.
3. Through path = `Inside` or its reverse. Gauge, cant reference width, measuring depth, pivot, `Track` and `Rule` come from the main track.
4. Diverging path from the definition; its start is copied from the start of the through path, number by number. Its heights and its small cant follow the common plane ([MATHEMATICS §8](MATHEMATICS.md)).
5. Build all pieces with `FTrackAlignmentBuilder`. Compare ports with their neighbours, and the paths with the definition.
6. Any error: message with its place, nothing was touched.
7. One `FEdit`: touch all assets; replace the track by `T1` and `T2`; store the turnout in the **same asset** as the track; pass on connections; carry sections and constructions; if the user drew a branch, add it in the same step and in the same asset.
8. `FEdit::Finish`, extended by turnouts (§5). If it fails, everything is put back.
9. `OnStationsChanged`, inside the undo step.

A plan made for old data is refused, as `Apply` does by comparing `Base`.

Station map for a track `t` of length `L`:

| From | To | Pieces |
|---|---|---|
| `t` | `t` | 0..`S0` → 0..`S0` |
| `t` | through path, length `D` | `S0`..`S1` → 0..`D`, or `D`..0 if it was turned |
| `t` | `T2` | `S1`..`L` → 0..`L`−`S1` |

With an extension the pieces cover only the old part. A place inside the turnout is therefore kept, on the through path. **A place exactly at a border** (`S0` or `S1`) belongs to the track, not to the path: `T1` wins at `S0`, `T2` at `S1`. Today the later piece would win (`TrackGeometryEdit.cpp`), so the pieces are sent in the order path, `T1`, `T2`, with a test.

### 4.5 What the track carries

| Data | Behaviour (P) |
|---|---|
| Sections | as in `Changing: Split`: a section across the turnout continues in `T1` (same ID) and `T2` (new ID). Sections do not include turnouts. A section completely inside disappears, with a note |
| Constructions | `RailwayTrackVisuals::Carry` for `T1` and `T2`, as in Split. `T2` starts with the construction that was valid at `S1`. A ballast transition that is cut is lost, with the existing note. The turnout looks as its definition says; changes inside the interval are lost, with a note |
| Parallel group | `T1` and `T2` keep group and offset; the turnout has none. The group is only used when laying (`RailwayTrackLaying`) and in `Join` |
| Neighbouring parallel tracks | not changed. Laying parallels **through** a turnout in one step is not supported |

## 5. Editing beside a turnout

### 5.1 "Is this end connected?"

`ConnectionAt` returns an `FRailwayTrackConnection*`, so it cannot return a port. **P:** a new function `JointAt(End)` returns the partner (track end or port) or nothing. It is a pure function over the stored data in the **runtime** module RailwayTrack, because rendering, physics and 008 ask the same question in a running game (PI-O1). All callers of `ConnectionAt` in product code change to it. `ConnectionAt` itself stays as a thin function for track–track connections, because existing tests use it; product code must not call it any more:

- `Editing`: `NearestEnd`, `WhyNotConnected`, `OpenPairs`, `Commit`
- `Changing`: `PlanJoin` (two places), `Join` (last check)
- `RailwayHeightProfile.cpp`: `bKeepStartGrade`, `bKeepEndGrade`
- `RailwayTrackLaying.cpp`: six places (start and join messages, `Continues`, end of a chain, `OnTracksChanged`)
- `RailwayTrackProperties.cpp`: names of the neighbours

**Ports need an own type.** `NearestEnd` and `OpenPairs` return `FRailwayTrackEnd`, and laying looks up the track of the held end with `Editing.Find(...)` at six places (`RailwayTrackLaying.cpp`). A turnout has no track view there, so the result would be a null pointer. **P:** a type "track end or port" with one function for pose, gauge, name and partner; all these places use it.

A forgotten caller would treat an end at a turnout as free. A search for `ConnectionAt` in the review and a test per operation are required.

### 5.2 Operations

| Operation | Change needed |
|---|---|
| `FEdit` (`RailwayTrackEditStep.h`) | `FBackup` keeps and restores only `Tracks` and `Connections`. Without `Turnouts` and `TurnoutConnections` a refused step would leave a half turnout behind. `Finish` must also build paths and check ports |
| `BrokenBy` | second loop over `TurnoutConnections`. The map `Changed` may also contain path IDs, so the same function serves "track changed" and "turnout changed". Messages name the turnout |
| `Apply` (values, handles, heights, move) | nothing else. `BrokenBy` refuses a change that would move the end at the port. With "keep both ends" the track beside a turnout can be changed |
| `Commit` (lay, extend) | a new line may start at a port. `Commit` always puts new tracks into the first asset (`TargetAsset`); for a branch it must be the asset of the turnout, otherwise sleepers and ballast are not fitted at the joint (existing message `Track.ConnectionAssets`). The joint start–port is named explicitly and not found by searching near ends |
| `OpenPairs`, `Connect` | pairs of end and port, port and port. `EndGrid` holds ports too |
| `Split` | connections at the end pass to the second part: also for ports |
| `Join` | renaming of the ends: also for ports. A port in the middle is "connected with a third" and refuses |
| `Reverse` | exchange Start and End in both arrays. Turnouts are not turned |
| `Delete` (track beside) | rename or remove records in both arrays. The turnout stays, its port is open |
| `Disconnect` | also the joints to turnouts at the ends of the selected tracks |
| `CreateSection`, `SetVisual…` | none |
| Selection, `Validate`, outline | new kind "turnout"; see [EDITOR_WORKFLOW](EDITOR_WORKFLOW.md) |

No question before a change and no lock on the track is needed (question 2 in FUTURE_TRACK_REFERENCES): the interval belongs to the turnout, and outside of it only the joint matters. A turnout stores no element, section or connection ID of other track, so the station map is enough (question 1).

### 5.3 Changing the turnout (P)

All of these are one operation: calculate new paths, new `T1` and `T2`, check with `BrokenBy`, write once. Turnout ID and path IDs stay.

| Change | Effect | Refused if |
|---|---|---|
| move along the main track by `d` | `T1` and `T2` become longer and shorter by `d`, see below | a neighbour is shorter than `d`, is not suitable, or another turnout follows directly; **or the branch is connected** |
| other definition or values, `Toe` stays | the new through length is taken from `T2` or given back | branch connected and its port would move; no room |
| other hand, turn around | same interval, new diverging path | branch connected |
| values that do not decide the paths (flangeways, sleepers, drive, look) | only the layout is calculated again | never because of connections |

**Moving is an operation of its own**, not "remove and insert again". That would give released track the construction of the wrong side and leave a new element border at each move.

- Track released in front continues `T1` with the construction at its end; track released behind continues `T2` with the construction at its start. So `+d` and then `−d` gives the first look again, except for changes that the turnout passed over.
- Changes of construction and sections in the part that the turnout newly covers are lost, with a note before *Apply*.
- Equal elements that meet at the old border of the turnout are merged; the first one keeps its ID. A border that the user had made exactly there is lost too.

**Stations after a move** (`OnStationsChanged`, one map per old segment; the same for a definition with another through length). A place on the main line stays **where it is on the ground**; it does not move with the turnout.

| Old place | New place |
|---|---|
| `T1`, `T2`, still outside the turnout | same track; `T2` is shifted by the change of its start |
| `T1`, `T2`, now covered by the turnout | through path, at the station of the same place |
| through path, now released | `T1` or `T2` |
| through path, still inside | through path, shifted |
| diverging path | same station on the path, so it moves with the turnout; beyond the end of a shorter path: `To` = none |

| Neighbour | Move or longer, shorter definition |
|---|---|
| only one of `T1`, `T2` is missing and its port is open; the turnout moves **away** from this side | new track with a new ID is created there and connected. It takes name and construction from the other side |
| both are missing (free turnout) | only the place of the turnout changes; no track is made |
| it is missing and the turnout moves **towards** this side | allowed like the extension in §4.2; the open end moves |
| a neighbour is used up exactly | it disappears. What was connected at its far end is then connected to the port, with the ID of that connection |
| less than 1 mm of it would remain | refused; the nearest valid place is offered |
| another turnout is connected directly | refused |

"Branch connected" is not a special rule: `BrokenBy` finds that the joint would open. The message offers **Disconnect branch and continue**, which is one undo step. Connected track is never moved. An automatic solution that adapts the branch is not part of 007.

The height of a turnout follows its paths. The gradient at its ports is fixed for the neighbours. To change it in 007, remove the turnout, change the track and insert it again.

## 6. Removing

**Remove (P):** the turnout goes, the main track is continuous again.

1. Through path becomes a temporary track, turned if needed. It takes parallel group and offset from its neighbours, because `Join` drops them if they differ.
2. `Edit::Join` of `T1` + path + `T2`. The new joint tolerance is the existing one: 1e-5 m for the shift of the joined part, and 1e-6 m at its other connection.
3. The track that **ends** at the turnout keeps ID, name and direction. If both or none do, it is the one at `Toe`. After a normal insertion this gives the old ID back without storing it.
4. The diverging path disappears. **The branch stays** where it is, with an open end.
5. Construction inside: that of the kept track up to the old `Through` or `Toe` joint, then that of the other one. The old changes inside the interval are not restored.

Not identical to the state before inserting (only Undo restores that):

- `Join` does not merge elements today. Remove merges equal elements at the two old borders of the turnout, as in §5.3; otherwise repeated work would collect borders, and places closer than 1 mm to a border are refused (`NextToBorder`). A border that the user had made exactly there is lost.
- Track that the turnout had added behind an open end (§4.2) stays. The note names the length.
- A section across the turnout stays two sections; the middle belongs to none.
- Stations continue: `T1` unchanged, path and `T2` shifted by the maps of `Join`. The diverging path is sent with `To` = none.

| Neighbours | Result |
|---|---|
| one side missing | path joined to the other one |
| both missing | path becomes a track of its own |
| `Join` refuses (other rule, reference width, pivot, another turnout directly at the port) | path becomes a track of its own and is connected to its neighbours |
| both sides are the same track (ring) | joined on one side, connected on the other |

So removing never fails for geometric reasons. The user gets a note which case applied. **Delete with gap** (all paths go, `T1` and `T2` end open) is a second command if the owner wants it (O, TI-O2).

## 7. Undo, saving, assets

- **One undo step** for each command, including the branch and the actors. Tracks, turnouts and connections are in one asset; other assets are touched only if they hold connections. Undo restores all IDs. No message about stations is sent on undo, as today.
- **Preview** makes no transaction and changes no data.
- **Several assets per route:** a turnout may connect tracks of different assets, as tracks can. Records go to the asset of turnout `A`. A copied asset with the same IDs blocks changes, as for tracks today.
- **Write protection:** `CanEdit` refuses if any geometry asset is read-only; the level is tested in `PlaceActors`. Both also before a turnout is placed.
- **World Partition:** the data are complete without the level. The actor refers to asset and turnout ID, stores no geometry and is not spatially loaded, like the track actor.
- **Existing assets:** schema 2 opens unchanged; both new arrays are empty; the file changes only when the user saves ([DATA_DEFINITIONS §5](DATA_DEFINITIONS.md)).

## 8. Boundary to Build 008

| 008 can read | Not brought forward |
|---|---|
| segments: IDs, lengths and geometry of tracks and paths | nodes, edges, graph search |
| for each path: `FromPort`, `ToPort` and the needed switch positions | routes over several turnouts, locking of routes |
| joints: end–end, end–port, port–port, each with a stable ID | speeds and limits for each path |
| normal position | direction of traffic, signals, kilometres over several segments |

Rule for 008: a joint has exactly two sides; branching happens only **inside** a turnout. A move from `Through` to `Diverging` is not a path, so it needs a change of direction at `Toe`. `URailwayTrackNetworkDefinition` stays untouched.

## 9. Failures

| Case | Result |
|---|---|
| gauge differs from the definition | refused with both values |
| curve, cant or vertical curve in the interval | refused with the station and the nearest suitable place, if there is one |
| place too close to a border or grade point | nearest valid place is offered |
| interval reaches over a connection or into another turnout | refused with the name |
| builder rejects a piece | refused with the station; nothing changed |
| track changed after the preview | refused, preview is made again |
| branch connected, port would move | refused; "Disconnect branch and continue" |
| definition missing or not loadable | paths stay valid and connected; error in validation; no layout; no change except removing |
| stored paths are damaged | turnout is not shown, error; removing with gap stays possible |
| same turnout or path ID twice | no change until the copy is deleted |
| end or port in two connections | validation error; "Disconnect" removes both |
| asset from a newer SDK | shown as far as known, no change |
| actor missing | "Show Missing Tracks" makes it again |
| step fails after writing | `FEdit` puts back all arrays and actors |

## 10. Open

| ID | Question | Options | Recommendation |
|---|---|---|---|
| TI-O1 | approach | A, B, C, D | A |
| TI-O2 | meaning of the Delete key on a turnout | continuous track again / gap / ask | continuous track; gap as a second command |
| TI-O3 | branch is connected and the turnout changes | refuse with "disconnect and continue" / adapt the branch | refuse in 007 |
| TI-O4 | joint between turnout and track | second array / generalised struct | second array and one query function |

**NOT RUN:** no code was compiled or executed. Rounding of `CutInterval` at large coordinates, ring cases and turnouts that follow each other directly need tests in the implementation builds.
