# RailwayTurnouts — editor workflow

Status: Build 007.1, specification. **Nothing here is implemented.** B, P and O as in [ARCHITECTURE](ARCHITECTURE.md). Unmarked sentences about new behaviour are proposals (P). Statements about today's behaviour were read in the code (file and function are named), not tested again.

Short names: `Laying` = `RailwayTrackLaying.cpp`, `Editing` = `RailwayTrackEditing.cpp`, `Tools` = `RailwayTrackTools.cpp`, `Panels` = `RailwayTrackPanels.cpp`, all in RailwayEditor/Private.

## 1. Requirements (B)

1. Activate *Lay Track*. 2. Pick a point on an existing track. 3. Drag a diverging track. 4. The editor recognises the intended turnout. 5. It shows a geometrically correct turnout as live preview. 6. The user may change values or choose a definition. 7. Confirming creates it. 8. The diverging track can be continued at once.

Also B: a precise mode for a concrete definition; the surface of 006.10 stays; no code needed; tracks that only cross **never** become a turnout or crossing; the Landscape is never changed; no Cesium.

## 2. Today

| Action in Lay Track | Result | Code |
|---|---|---|
| click near a track end (3 m preset) | the end is held; an open last end is extended, an open first end starts a new connected track | `Laying: FindTarget`, `StartAt` |
| click near a **connected** end | refused: "Branches need a turnout, which is planned for Build 007." Not refused with *No Connect* | `Laying: StartAt`, `PreviewSegment`; `Editing: WhyNotConnected` |
| click in the **middle** of a track | a free, unconnected track starts there. Its height comes from terrain or *Elevation*, not from the track. **No message** | `FindTarget` uses `Pick` only to look for an end |
| chain ends on the middle of a track | the same: no connection, no message (the warning "will touch" exists only for ends) | end of `PreviewSegment` |
| press, drag, release | one click **at the place of the release**, so the start would be there | `USingleClickInputBehavior::UpdateCapture`, read in the source of UE 5.9.0 |
| two tracks above each other | `Pick` takes the one closest to the mouse ray, **not** the one nearest to the camera | `Editing: Pick` |
| pointer goes into a panel | the preview stays at its last place, but it has followed the pointer up to the edge of the viewport | `Tools: OnEndHover` |

## 3. New snap target: Track (branch)

New setting *Track Branch* in the window **Track Snapping**, on at first, saved per user like the others (`bSnapBranch` in `URailwayTrackSettings`).

| Priority | Target of a start | Condition |
|---:|---|---|
| 1 | open track end, open turnout port | *Track Endpoint* on; within *Snap Distance*; as today |
| 2 | **Track (branch)** | *Track Branch* on; no chain active; the **ray** meets the track (`Pick`, slope 0.02 as in `FindTarget`, and at most *Snap Distance* beside it) |
| 3 | grid, then terrain or *Elevation* | as today |

- **Connected ends** no longer refuse the start. They count as a place in the track. The facing direction (§5.2) decides which of the two tracks holds the turnout; its Toe lies exactly on the joint, which [TRACK_INTEGRATION §4.2](TRACK_INTEGRATION.md) allows. With *Track Branch* off the refusal stays, with a new text (§8).
- **Close to an open end** the end wins. A Toe nearer than *Snap Distance* to it is set with *Place Turnout* (§6).
- **Grid** on: the station of the Toe is a multiple of *Grid Size* from the start of the track. The world grid is not used, because it would lead away from the track.
- **Only the ray counts.** For ends there is also a search in the plan, so that a bridge end is found from the ground below. For branches this would catch every bridge above the pointer, so it is not used.
- **Height check.** The track is no target if the terrain at that place is more than *Snap Distance* above it (tunnel). A smaller difference is normal, because terrain is not fitted to track. If the terrain is not loaded, the test is skipped with a note. The turnout always takes its height from the track, never from terrain or *Elevation*.
- **Tracks above each other**: of all tracks within the tolerance, the one nearest to the camera is used, and the tool names track and height. `Pick` needs a variant that returns all hits.

**The same click without a turnout**: hold **Shift**. The track is ignored, the hover marker disappears, and the start behaves as today. Shift + click is "as a click" today, so nothing is lost. Permanently: *Track Branch* off.

**Intent rule (B, form P).** A turnout is only created if the user (a) started on a track with *Track Branch*, or pressed C at the end of a chain, or used *Place Turnout*, **and** (b) confirmed the shown preview. There is no search for crossings of tracks, neither while laying nor in *Check Route*, and segments that pass over or through a track are laid as today.

### 3.1 Ending on a track (trailing)

While a chain is active, a track below the pointer is **not** a snap target; otherwise every bridge would be disturbed. If the end of the previewed segment is within *Snap Distance* of the track in plan **and** height, a note offers: "C: end here with a turnout in '{track}'". This is the pattern of *Connect Ends* (`Offered`), and C keeps its meaning.

C starts a turnout preview. The Toe is at the pointer, the frog points to where the chain comes from. `d` and hand follow from §5.2 with the end of the chain instead of the pointer. The last segment is then planned by `MakePlan` with `Join` = port `Diverging`; its refusals exist already (`Laying: Explain`). Segment and turnout are **one** undo step, and the chain ends.

### 3.2 Crossover

By hand: branch from track 1, continue, end on track 2 with C. A later command *Connect with Crossover* for two selected parallel tracks makes both turnouts and the track between them in one step. With track distance `c` and the same definition (symbols in §5) the straight between the ports is `z = (c − 2·Y_D) / sin α`. Possible if `z` is 0 (ports connected directly) or at least 1 mm.

## 4. State machine

One session class `FRailwayTurnoutDraft` (P) holds plan, messages, *Create* and *Cancel*. *Lay Track*, *Place Turnout* and later changes (§10) use it. It has no viewport, like `FRailwayTrackLaying`, so tests can drive it.

| State | Shown | Pointer | Left click | Enter | Esc | Ctrl+Z |
|---|---|---|---|---|---|---|
| **Idle** | marker across the track, "Click to branch from '{track}' at {station} m" | moves the marker | on a branch target: → Aiming; else as today | as today | tool ends | real undo |
| **Aiming** | Toe fixed; turnout follows | sets direction, hand and, if *Automatic*, definition | → Held | creates if valid → Chain | → Idle | real undo, see below |
| **Held** | the same turnout, bar with *Create Turnout* and *Cancel* | nothing | aims again there, stays Held | creates if valid → Chain | → Idle | see below |
| **Chain** | next segment from port `Diverging` | as today | confirms a segment | *Finish Track* | leaves the chain; the turnout stays | undoes the last segment, then the turnout |

- **Dragging**: a press on a branch target sets the Toe, moving aims, the release leads to Held. A release within 5 pixels of the press counts as a click and leads to Aiming (5 pixels is the limit in `Tools: OnClickDrag`). Everywhere else the click stays as it is.
- **Why Held** (EW-O3): on its way to a panel the pointer crosses the viewport and would change direction and hand. So the shape must stand still before values can be changed. Changing a value in the panel during Aiming also leads to Held.
- **Create** is only the button or Enter. An invalid preview creates nothing and says why.
- **Right button, middle button, plain wheel** stay with the camera. Right click does not cancel. The wheel functions for radius, gradient and elevation do nothing in Aiming and Held; the tool says so, as it does today for unused values (`Notice`).
- **Undo during a preview**: the preview is not in the history, so Ctrl+Z undoes the last real step. If the main track is then gone or changed: → Idle with "The track was changed, so the preview that was not applied has been dropped." (existing text). Otherwise the plan is made again.
- **Undo in Chain**: if the first segment is undone, the chain goes back to the open port `Diverging` and stays active. Today `OnTracksChanged` ends a chain as soon as its track is gone, so this is new. If the turnout is gone too, the chain ends. If the port becomes connected in another way, also by redo of that segment, the chain ends too, because its start is no longer free.
- **Saving, playing, changing tool, closing the route** drop the preview (as `URailwayLayTrackTool::Shutdown`).
- An open preview of *Edit Track* must be finished first: "Apply or cancel the preview first." (existing text).

| Existing function | Use |
|---|---|
| `FRailwayTrackLaying::SetTarget`, `Refresh`, `Click`, `Cancel`, `Finish` | get the new states; the text of the summary, values and messages keep their places |
| `FRailwayLayPreview` (curves, messages, snaps, valid) | reused; new: turnout plan and markers |
| `RailwayTrackSelection::DrawPreview`, `DrawHUD` | colours and text beside the pointer |
| `RailwayDraftBar` | now follows only `FRailwayTrackDraft` (`IsNeeded`, `MainMessage`); must also follow the turnout draft |
| `FRailwayTrackDraft` | **not** extended: it holds single tracks and their stations. Both drafts are never open together |
| `URailwayTrackEditing::Commit` | not used for the turnout; new operation of TRACK_INTEGRATION §4.4 with the same plan as the preview |

## 5. Automatic determination

### 5.1 Frame

`s0` is the station of the Toe. The pointer is projected on the height of the track there. `u` is its distance from the Toe along the track in rising stations, `v` its distance to the right. With the facing sign `d = ±1` the pointer in the turnout frame is

`x = d·u`, `y = d·v`, and with the hand `σ`: `ȳ = σ·y`.

Symbols as in [MATHEMATICS §1](MATHEMATICS.md): gauge `G`, lead `L0`, radius `R`, angle `α`, leg behind the arc `T`, through length `L_T`. Port `Diverging`: `X_D = L0 + R sin α + T cos α`, `Y_D = R(1 − cos α) + T sin α` (sideways towards the branch), direction `σα`.

### 5.2 Direction and hand

| Value | First decision | Changes only if |
|---|---|---|
| `d`: facing in or against the stations | `sign(u)` as soon as `abs(u) > G` | `d·u < −G` |
| `σ`: right or left | `sign(y)` as soon as `abs(y) > G/2` | `σ·y < −G/2` |

Inside the dead zone the last value stays, so nothing flickers. Before the first decision no turnout is shown, only the note "Move the pointer along the track and to one side." If the pointer changes from ahead to behind but stays on the same side of the track, a right turnout becomes a left one; this is correct, because the hand counts from the Toe. In the panel both can be fixed (*From Pointer*, or a value); fixed values never follow the pointer.

### 5.3 Which point is clicked

| Anchor for the click | For | Against |
|---|---|---|
| **Toe** (recommended, EW-O2) | track behind the click stays untouched; the point does not move with definition, hand or direction; no geometry needed before the definition is known | the visible branch begins later |
| start of the arc | the curve begins where the user clicked | differs by `L0` between definitions; Toe jumps |
| frog point | near to what people see as "the place" | jumps by many metres with every definition |

The Toe stays where it was clicked while the pointer aims. It moves only by typing the station, by the handle at the Toe in Held (slides along the track, rounded to centimetres), or by the button *Use Nearest Place*. It is **never** moved silently.

**Nearest place.** The free ranges `[a, b]` of the track are its straight parts without cant and vertical curves. The Toe may lie in `[a, b − L_T]` for `d = +1` and in `[a + L_T, b]` for `d = −1`. At an open end the range goes on beyond the track, as far as TRACK_INTEGRATION §4.2 allows. The nearest place is the smallest distance over all ranges; for equal distances the smaller station.

### 5.4 Definition chosen by the pointer

Only if *Definition* is **Automatic**. A definition that the user has chosen is never replaced; if it does not fit, the preview is red with the reason.

1. **Candidates**: definitions without errors, not marked as synthetic (unless the user has allowed examples, §5.6), whose gauge equals that of the track (1e-6 m). They are read when the tool starts and after changes of assets, never during a movement of the mouse.
2. **Filter** for this Toe, direction and hand: the interval is free (§5.3), no other turnout, no connection inside. If the filter removes everything, the best of step 1 is shown red with its reason.
3. **Distance** `q` of the pointer from the diverging path, extended straight behind the port. Behind the port, if `(x − X_D) cos α + (ȳ − Y_D) sin α ≥ 0`: `q = abs(−(x − X_D) sin α + (ȳ − Y_D) cos α)`. Before it: smallest distance to lead, arc and leg.
4. **Order**: `floor(q / 1 cm)`, then larger radius, then shorter through length, then asset path. This is a complete and repeatable order.
5. **Hysteresis**: the shown definition changes only if the best one is at least 0.25 m nearer. What is shown is what gets created. The list in the panel shows the order without hysteresis.

The turnout keeps the exact form of its definition; the pointer never bends it. The panel shows how far the pointer is beside it.

### 5.5 Free values

*Own Values* starts from an existing definition and changes only values that decide the paths. Typed values win; one value may follow the pointer (`x > L0`, `ȳ > 0`):

| Follows the pointer | Typed | Formula |
|---|---|---|
| `α`, port behind the arc on the line through the pointer | `L0`, `R` | `w = (x − L0, ȳ − R)`, `ρ = abs(w)`, possible if `ρ > R`: `α = atan2(w_y, w_x) + asin(R/ρ)`. The leg up to the pointer would be `√(ρ² − R²)` |
| `R` and `α`, arc ends at the pointer | `L0`; `T = 0` | `R = ((x − L0)² + ȳ²) / (2ȳ)`, `α = 2 atan(ȳ / (x − L0))` |

Values from the pointer are rounded as if typed (radius to 0.1 m, angle to 0.01 degrees, as for handles), then the form is calculated again from the rounded values. `L_T` stays typed.

Such a turnout needs a definition of its own ([ARCHITECTURE §5](ARCHITECTURE.md)). The preview uses a copy in memory. *Create Turnout* asks for the name and stores the copy in the folder of the route, as `MakeOwnCopy` does for constructions; Undo takes back the turnout, not the file. If creating fails, no file remains.

### 5.6 No definition

If there is no usable definition, the track is marked, but no turnout is shown. The tool says so and offers:

- **New Definition...**: opens an empty definition in the group *Turnout*. Required values are empty and marked. The gauge is taken from the track, nothing else is filled in. *Source* and *Licence* belong to the form. The angle may be entered in degrees or as 1:n with the meaning of n.
- **Show Examples**: also lists definitions marked as synthetic, always with "(synthetic example)" behind the name. They are never chosen without the user's consent.

**Consequence for a new project (EW-O5).** The SDK ships only synthetic definitions, so the first branch needs one decision: *New Definition* or an example. The choice is remembered for this gauge in the user settings, and from then on the turnout appears at once. *Allow Examples in Automatic* does the same for all examples. The gate of 007.6 and check 1 in §12 start after this choice.

## 6. Precise mode: Place Turnout

A tool of its own with the same session, preview, bar and creation. It starts with the last chosen definition and never uses Automatic.

| Field | Meaning |
|---|---|
| Definition | asset field; shows gauge, radius, angle, lengths, source |
| Track | track below the pointer, or chosen from the list; then fixed |
| Station (m) | of the anchor, from the start of the track |
| Anchor | *Toe*, *Frog Point*, *Through End* |
| Hand | *Right*, *Left* |
| Direction | *With Stations*, *Against Stations* |

Toe from the anchor: `s_Toe = s_anchor − d·X`, with `X = 0`, `X = x_F` or `X = L_T`. The theoretical frog point `x_F` comes from MATHEMATICS; with a straight frog and a straight through path `x_F = L0 + R tan(α/2) + (G/2) cot(α/2)`, with a frog in the arc `x_F = L0 + √(2RG)`. Changing the anchor keeps the turnout and changes the number. Changing the definition, hand or direction keeps the anchor point.

The pointer moves the turnout until a click holds it or a station is typed. A typed station is used exactly or refused.

**Free placement** (allowed by TRACK_INTEGRATION §4.2):

- *On open ground*: Toe at the pointer, direction from *Start Direction* or from a second click, height as for the start of a track, one gradient, no cant.
- *At an open track end*: the end is held as today, and the chosen port is put on it. With the end at `p`, direction `h` leaving its track, the direction `ψ` of the turnout is `h` for `Toe`, `h + π` for `Through`, `h + π − σα` for `Diverging`. The origin is `p − Rot(ψ)·(place of the port)`. Height and gradient come from the end. Refused if the end has cant.

## 7. Surface

| Place | Change |
|---|---|
| Toolbar | **one** new button *Place Turnout* behind *Lay Track*. *Cancel Placement* also appears during a turnout preview |
| Track Placement | new group *Turnout*, first in the list, visible in Aiming, Held and *Place Turnout*. Status box above it as today |
| Track Snapping | *Track Branch* |
| Route Properties | groups for a selected turnout (§10) |
| Route Outliner | new row *Turnouts* beside *Tracks* |
| Bar in the viewport | also for turnouts: *Create Turnout* or *Apply*, *Cancel* |
| Route Validation | turnout messages; *Go to* selects the turnout |
| Windows, menus | none new. No window opens by itself (W3 of 006.10); *Place Turnout* only brings Track Placement to the front if it is open |

```text
+- Track Placement ----------------------+   +- 3D viewport --------------------------------+
| OK - Enter creates the turnout         |   |            ____----  branch                  |
| Toe 412.350 m on 'Track 3'             |   |  ===|=====<=========|=====  main             |
| Snaps: Track (branch)                  |   |    Toe   frog      End                       |
| v Turnout                              |   |                                              |
|   Definition   [Automatic           v] |   | +------------------------------------------+ |
|     used now   <name>   [Keep This]    |   | | Preview of a right turnout, <name>       | |
|   Hand         [Pointer][Left][Right]  |   | | in 'Track 3' at 412.350 m                | |
|   Direction    [Pointer][With][Against]|   | |           [Create Turnout]  [Cancel]     | |
|   Anchor       [Toe v]  412.350 m      |   | +------------------------------------------+ |
|   Pointer is 0.42 m beside this form   |   +----------------------------------------------+
|   [Own Values...] [New Definition...]  |
| > Geometry  > Height  > Construction   |
+----------------------------------------+
```

The angle bracket marks the frog. Without any Railway window the tool still works: text beside the pointer, bar, Enter and Esc.

| Key | Use | Before |
|---|---|---|
| Enter | create in Aiming and Held | *Finish Track*; there is no chain in these states |
| Esc | drop the preview; again: end the tool | same |
| Shift held | ignore *Track Branch* | Shift + click was the same as a click |
| C | end the chain with a turnout, if offered | connect offered ends. If both are offered, the ends win |
| Del | remove the selected turnout | delete selected track |

No new key is taken. 1/2/3, X and Tab stay with Unreal ([EDITOR_KEYBOARD_SHORTCUTS](../RailwayEditor/EDITOR_KEYBOARD_SHORTCUTS.md)).

## 8. Validity and messages

Colours of 006.7: green "OK", yellow `[!]`, red `[X]`, always with text. The interval in the main track is drawn thicker; the place that causes a problem gets its own marker. Every refusal says what is wrong, the value, and what to do (L4 of 006.10). Wording is a proposal.

| Situation | Message | Offered |
|---|---|---|
| connected end, *Track Branch* off | This end of '{0}' is already connected. Switch on Track Branch in Track Snapping to start a turnout here. | switch on |
| curved main track | The track is curved from {0} m to {1} m. A turnout needs {2} m of straight track. | *Use Nearest Place ({3} m)* |
| cant | The track has cant from {0} m to {1} m. A turnout needs track without cant. | nearest place |
| vertical curve | The gradient changes between {0} m and {1} m. A turnout needs one constant gradient. | nearest place |
| too little space | The turnout is {0} m long, but only {1} m of straight track follow. Move it, turn it around or use a shorter definition. | nearest place |
| no place on this track | '{0}' has no straight part of {1} m. Use a shorter definition or change the track first. | — |
| too close to a border | The turnout would leave a piece of {0} mm. Place it exactly at the border or at least 1 mm away. | nearest place |
| connection inside | The turnout would reach into '{0}'. Join both tracks first or move it. | nearest place |
| other turnout | '{0}' already uses the track from {1} m to {2} m. Move the new turnout. | nearest place |
| other gauge | '{0}' is made for a gauge of {1} mm, but '{2}' has {3} mm. Choose another definition. | list for this gauge |
| no definition | There is no turnout definition for a gauge of {0} mm. Create one with the values of your drawing. | *New Definition...*, *Show Examples* |
| definition incomplete | '{0}' cannot be placed: {1} is missing. Enter it in the definition. | open definition |
| no side yet | Move the pointer along the track and to one side. | — (note) |
| pointer too near for own values | The pointer is inside of the curve. Move it further ahead or use a smaller radius. | — |
| parallel laying on | Parallel tracks cannot start at a turnout. Switch off Enable Parallel Track Placement. | switch off |
| track construction does not fit; none given | text of `CheckVisual`; '{0}' has no construction, so the turnout is shown with simple rails. (warning) | choose one |
| parts collide (later: drive, long sleepers with the neighbour track) | {0} of the turnout overlaps '{1}' by {2} m. | change side of the drive (warning) |
| synthetic definition | '{0}' is a synthetic example, not a real turnout. | — (note) |
| branch end not reachable | texts of `Laying: Explain` for the end of another track | — |
| turnout in a gradient | The branch starts with a cant of {0} mm, because both tracks lie in one inclined plane. | — (note) |
| file write-protected, or of a newer SDK | existing texts of `CanEdit` (`Protected`, `Blocked`) | — |
| track changed meanwhile | The track was changed in the meantime, so the preview does not fit any more. Nothing was changed. (existing text) | preview again |

If several things are wrong, the first one in the order file, definition, gauge, place, collision is shown in the bar; all of them are in Track Placement.

## 9. Continuing the branch

After *Create Turnout* the chain is active at port `Diverging`: place, direction, curvature, height, gradient and cant come from the port, gauge and construction from the main track at the Toe. *Set Start Direction* and the wheel have no effect on this start.

- **Undo**: the turnout is one step, each following segment another one. Only a segment that ends on a track (§3.1) shares the step with its turnout. The first segment makes a new track in the asset of the turnout and is joined to the port explicitly, in every *Connection* mode (TRACK_INTEGRATION §5.2, `Commit`).
- **Transitions**: *Automatic Transition Curves* works as today. If the definition ends in the arc (`T = 0`), a following straight begins with a transition; with the switch off there is the warning about the curvature. The turnout itself is never changed.
- **Height**: `MakeProfile` puts the vertical curve completely behind the start, so the port keeps its height. With *Snap to Terrain* the branch leads to the terrain within the first segment, or is refused with the existing reason.
- **Cant**: on level track the port has none. In a gradient `g` the common running plane gives the port the cant `e·g·sin α / √(1 + g²)` ([MATHEMATICS §8](MATHEMATICS.md), MAT-O3). Today's laying cannot go on from there with a straight or an arc: `MakeCant` changes cant only on transitions and refuses everything else (`EIssue::CantNeedsTransition`, limit 1e-9 m). The same happens when a chain ends at such a port. Needed (P): a **ramp on the first straight** behind the port, with a length typed by the user, and a text that explains the cant. Without it requirement 8 fails for every turnout in a gradient (EW-O6).
- **Finish Track** without a segment leaves the port open. *Check Route* reports it as information. Later, *Lay Track* snaps to the open port like to an end.

## 10. Later changes

**Selection.** `FRailwaySelectionItem` (kind and text ID) is enough. New kinds: `Turnout` (ID `trn_…`) and `TurnoutPart` (`trn_…/Frog`, `trn_…/Switch`, `trn_…/Diverging`). A click in the viewport always takes the whole turnout; parts are chosen in the outliner and only show their values and light up. `RailwayTrackSelection::IsTrackItem` must stay false for turnouts, because its callers go on with track functions. These places need turnouts as well: Del in `Tools` and `RailwayPanels.cpp`, `RailwayWorkspace::ShowSelected`, `Bounds`, `DrawSelected`, `InRectangle`, `DescribeScope`, `Pick`, *Go to*. A selection of track and turnouts deletes both in one undo step.

```text
Route Outliner                     Route Properties: Turnout 2
v Tracks                             v Selection     Name, main track, neighbours
  > Track 3                          v Turnout       Definition, Hand, Direction, Move by (m)
v Turnouts   2 turnouts              > Position      Normal position, Test: [Through][Diverging]
  v Turnout 2   right, R 000 m       > Construction  values that do not change the paths
      Through / Diverging            > Connections   Toe, Through, Diverging: what is there
      Switch                         > Advanced      IDs, radius, angle, lengths as stored
      Frog                           [Update Turnout] [Turn Around] [Remove]
```

| Change | Behaviour |
|---|---|
| definition, hand, turn around, move | preview, then *Apply*; rules and refusals of [TRACK_INTEGRATION §5.3](TRACK_INTEGRATION.md). With a connected branch: "The connection with '{0}' would be torn apart." and *Disconnect Branch and Continue* |
| move | handle at the Toe with *Edit Track*, or *Move by (m)*, positive from Toe towards the frog. A station is not offered here, because the stations of the track behind the turnout begin at 0 |
| normal position | written at once, one undo step |
| **test position** | only in memory: never saved, no undo step, the level is not marked as changed. Moves the blades with the time of the definition. Ends with another selection, saving, playing, or after a change of the turnout. The text says "Test only, not saved" |
| definition changed | *Update Turnout* if the paths differ ([DATA_DEFINITIONS §6.1](DATA_DEFINITIONS.md)); *Update All* for all turnouts of this definition with a list of the refused ones |
| values of a definition | the panel says how many turnouts use it, and offers *Make Own Copy* |
| remove (Del) | continuous track again, the branch stays with an open end (TI-O2). *Remove with Gap* is a second command |
| undo, redo | one step each; IDs return. Selection follows (`URailwayEditorSubsystem::Refresh` drops what no longer exists) |
| missing actor | *Show Missing Tracks* also restores turnouts |

## 11. Preview: what is made and how fast

Aiming draws lines only: rails of both paths, Toe, frog point and ports. In Held a mesh of the turnout may be built in the background with the normal builder ([RENDERING](RENDERING.md)). **Nothing is written**: no asset, no transaction, no actor that is saved, no level marked as changed.

| Targets (not measured; PC and method of [PERFORMANCE_STRATEGY](../RailwayEditor/PERFORMANCE_STRATEGY.md)) | |
|---|---|
| search below the pointer, 100 tracks with 10,000 segments | 2 ms per movement, as today |
| plan and lines for one definition | 2 ms |
| *Automatic* with 50 definitions of the same gauge | 5 ms; the order needs only §5.4, a full plan is made for the shown one |
| whole movement of the pointer | 33 ms in 95 % of cases, as today |
| mesh in Held | 300 ms, in the background |
| *Create Turnout* and undo, 1000 segments | 50 ms, without the mesh |
| loading definitions | never inside a movement of the mouse |

## 12. Checks

**Few integration tests** (NullRHI, session class without viewport): 1. branch right, left, with and against the stations, level and in a gradient with a straight behind it: the stored paths equal the preview; undo and redo return equal data. 2. Preview, Held, Esc: assets, level and undo history unchanged. 3. A track laid across another one, at the same height and above it, with a click exactly on it: no turnout. 4. Shift and *Track Branch* off: result as in 006.10. 5. Pointer path with small movements around the dead zones and between two definitions: no flicker, chosen definition never replaced. 6. Create, continue, undo and redo step by step. 7. End on a track with C. Formulas of §5 and §6 are pure functions with tests of their own. No large UI tour.

**Check by hand by the owner** (copy of a route):

| No. | Do | Expect |
|---:|---|---|
| 1 | *Lay Track*, choose a definition or example once (§5.6), click on a straight track, move ahead to the right, then left, then behind the click | turnout follows calmly; hand and direction are right |
| 2 | the same by pressing, dragging, releasing | same result |
| 3 | go to Track Placement, choose another definition | preview stands still and changes only this |
| 4 | *Create Turnout*, continue with a curve | branch joins without a gap |
| 5 | Ctrl+Z several times, Ctrl+Y | segment, turnout, original track; and back |
| 6 | try on a curve and near a connection | clear reason; *Use Nearest Place* works |
| 7 | lay a bridge over a track, with a click right above it | no turnout |
| 8 | *Place Turnout* with a typed station, change the anchor | turnout stays, number changes |
| 9 | select the turnout, remove it; from 007.8 also test the position; from 007.9 also move it | track is continuous again; blades move |
| 10 | close all Railway windows and repeat 1 and 4 | works with bar and keys |
| 11 | save, restart the editor, *Play* | turnout is there, Landscape unchanged |

## 13. Alternatives and open points

| ID | Question | Options | Recommendation |
|---|---|---|---|
| EW-O1 | where branching lives | **A** in *Lay Track*, precise mode as second button; **B** only a separate tool; **C** *Edit Track* | A: required (B) for branching; the second button is easier to find than a switch in a panel. Costs one place in the toolbar |
| EW-O2 | point that is clicked | Toe; start of the arc; frog point | Toe; other anchors in *Place Turnout* |
| EW-O3 | confirming | second click creates at once; second click holds, then Enter or button | hold: one more action, but values can be changed and existing track is cut only on purpose |
| EW-O4 | end on a track (trailing) | part of 007 with C; automatic snap; later | 007, as a separate step after branching works. No automatic snap because of bridges |
| EW-O5 | *Automatic* and synthetic examples | never; only if nothing else exists; always | not in *Automatic* unless the user allows it (§5.6) |
| EW-O6 | branch behind a turnout in a gradient | cant ramp on a straight, length typed; only a transition may follow; only level turnouts at first | ramp on the straight, built before turnouts in gradients are allowed |
| EW-O7 | crossover command | 007; later | later; possible by hand with EW-O4 |
| EW-O8 | *Own Values* with the pointer (§5.5) | 007; typed values only | typed values first, pointer afterwards |
| EW-O9 | keep the mouse gesture press–drag–release | both gestures; click–move–click only | both: "drag" is in the owner's brief, and today a drag would start at the wrong place |

**Not verified:** nothing was compiled, started or measured. Dead zones, 0.25 m hysteresis and all times are starting values that need use by hand.
