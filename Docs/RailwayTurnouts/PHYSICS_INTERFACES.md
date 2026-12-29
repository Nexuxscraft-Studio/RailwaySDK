# RailwayTurnouts — interfaces for physics

Status: Build 007.1, specification. **Nothing here is implemented, and Build 007 contains no vehicle physics (B).** Marks B, P, O as in [ARCHITECTURE](ARCHITECTURE.md); unmarked statements about new behaviour are P. Symbols are those of [MATHEMATICS §1](MATHEMATICS.md). All numbers belong to the synthetic case SYN-T1.

Readers: RailwayPhysics and PhysikGraph (011), RailwayVehicle (012), RailwayAudio (015). They read the immutable layout and a state snapshot, never meshes, actors or collision.

## 1. Address

```cpp
// proposal
struct FPathAddress
{
    std::int32_t Segment;                       // compiled index of a track or path; the saved form is the segment ID
    Railway::Track::FStation Station;           // on this segment, m
    Railway::Track::ETrackDirection Direction;  // of travel against the stations
};
```

Tracks and paths have the same kind of address ([TRACK_INTEGRATION §3](TRACK_INTEGRATION.md)). **Every wheelset has its own address (P).** A vehicle has none: its bogies can be on different paths, and that is normal while it runs over a turnout. Between vehicles the same holds for couplings.

### 1.1 Over the end of a segment

A joint has two sides ([TRACK_INTEGRATION §8](TRACK_INTEGRATION.md)). Next segment and remaining distance follow from it; the direction may change sign, because ends of either kind can meet.

| Arriving at | Next |
|---|---|
| track end or port with a partner | the partner; a port with one path has only this one |
| port `Toe` from outside | both paths start here. The address is **undecided** until the blade tip (§1.2) |
| open end or open port | status `EndOfTrack` with the remaining distance; never clamped silently |

The function that answers "what is connected here?" (`JointAt`, [TRACK_INTEGRATION §5.1](TRACK_INTEGRATION.md)) is needed by physics, rendering and 008 in a running game too. It is therefore a pure function over the geometry assets in the **runtime** module RailwayTrack, and the editor calls it (PI-O1).

### 1.2 The choice at the blades

The path is chosen **when a wheelset passes the blade tip in facing direction**, with the state of this simulation step, and is then kept by this wheelset. Not when the vehicle enters, and not for all wheelsets together.

| p in this step | Result |
|---|---|
| 0 | `Through` |
| 1 | `Diverging` |
| between | `NoPath`, with both openings: left `D(1−p)`, right `D·p` |

`NoPath` is never replaced by the nearer end position. What a vehicle does then (derail, stop with a message) is decided in 011.

- **Switching under a vehicle** is so represented without a special case: bogie 1 keeps `Through`, bogie 2 finds p = 1 and takes `Diverging`. A wheelset that stands between tip and heel keeps its path, and the contact query (§2) tells that its blade has moved away.
- **Trailing** needs no choice: the port decides the path. At `Toe` both paths end in the same place.
- Turnouts with several switches make one choice at each tip; the table of needs is `Requires`.

**Stations differ between the paths.** The tip has station 1.776525 on `Through` and 1.772669 on `Diverging`, 3.9 mm less. Copying the number would be wrong. Rule: an undecided wheelset is addressed on the first path of the port; when it changes to the other one, its **place in space stays** and station and lateral offset are found by projection (`ProjectPointNear`). At the tip the two centre lines are 3 mm apart (about t), because the arc starts at L0, before the tip. A purely longitudinal vehicle that sits on the centre line would jump by this amount; see PI-O2.

## 2. Contact query

### 2.1 Question and answer

```cpp
// proposal
enum class ERailBody : std::uint8_t { StockRail, Blade, ClosureRail, WingRail, FrogPoint, Rail };
struct FRailContact
{
    ERailBody Carrier;                    // on which body the tread can stand
    std::optional<ERailBody> SecondCarrier;   // inside a transfer zone
    bool bGuided;                         // is there a gauge face for the flange
    double GaugeFaceOffset;               // m from the path centre, + right, at the measuring depth
    double RunningSurfaceDrop;            // m below the running plane of the path, 0 if not lowered
    double BladeOpening;                  // m, δ at this station for the actual p; 0 without blade
    std::optional<double> CheckFaceOffset;    // working face of check or wing rail that guides the back of the wheel
    double FlangewayWidth, FlangewayDepth;    // m, only beside a check rail, wing rail or blade
};
FContactResult QueryContact(const FTurnoutLayout&, std::span<const FSwitchView>, std::int32_t Path, FStation, ERailSide, ETrackSide = After);
```

`Before` and `After` have the meaning of RailwayTrack: value just before or at and behind a border, by default `After`. Orientation in space comes from `FTrackAlignment::EvaluateTrackFrame` of the path; the query gives only offsets in that frame.

### 2.2 Intervals

For each path and side the layout holds a sorted list of intervals, compiled once from the same bodies that rendering draws ([RENDERING §2](RENDERING.md)). Rules:

- **Half-open** `[a, b)`; the last one includes the end of the path. So every station has exactly one owner, without a gap or overlap.
- The list does not depend on p. Only opening and gauge face of a blade are calculated with p.
- Lookup by binary search, or with a cursor as in RailwayTrack.

SYN-T1, right turnout. Frog and check rail ends are data that this case does not contain.

| `Through`, right side | `Diverging`, left side | Carrier | Guided by |
|---|---|---|---|
| [0, 1.776525) | [0, 1.772669) | stock rail | stock rail. Behind L0 its gauge face leaves the path by d(s), up to about t |
| [1.776525, 4.455951) | [1.772669, 4.455646) | **transfer** stock rail → blade | blade |
| [4.455951, 6.776525) | [4.455646, 6.772669) | blade | blade |
| [6.776525, 14.954640) | [6.772669, 14.940219) | closure rail | closure rail |
| [14.954640, 15.413925) | [14.940219, 15.399504) | wing rail | **nothing**: the guidance gap, 0.459285 long |
| [15.413925, end of transfer) | [15.399504, end of transfer) | **transfer** wing rail → frog point | frog point |
| [end of transfer, end of frog) | [end of transfer, end of frog) | frog point | frog point |
| [end of frog, 20] | [end of frog, 21] | rail | rail |

The other side (`Through` left, `Diverging` right) is one stock rail from port to port. It carries the check rail, whose parallel part must cover the guidance gap.

- **Transfer zone of the blade**: from the tip to the full head (d = W). Where in the zone the load really changes depends on the lowered top of the blade and on the wheel profile; the SDK gives the borders and the drop, not a share of load.
- **Transfer zone of the frog**: it begins at the real point, because no frog body exists before it, and ends where the parallel part of the wing rail ends (a value of the definition).
- **Guidance gap and running gap are different.** The tread is wider than the flangeway, so the wing rail normally carries the wheel until the point does. Whether the tread has a gap follows from the width of the tread, a value of the wheel. The query gives geometry for both; it never says "no contact" for the tread by itself.
- **Drop** (`z_top`) of blade and frog point: one function of the layout for picture and physics ([MATHEMATICS §5.5](MATHEMATICS.md), PI-O3).

### 2.3 Blade and actual position

| Blade of the path | Query |
|---|---|
| closed (path set) | δ = 0; gauge face on the exact offset curve |
| partly open | gauge face moves by δ(s) towards the track centre; `bGuided` stays true, `BladeOpening` > 0. The calculated track is narrower, and there is a gap to the stock rail |
| fully open | as before, with δ(tip) = D |

The form S(q) is the one in the layout and the same for rendering: rotation for a pivoted heel, bending zone for a flexible one ([MATHEMATICS §5.3](MATHEMATICS.md), MAT-O2).

**Continuity.** Along a path the gauge face of a set path is continuous except at the tip (step t inwards) and at the guidance gap. In time it is continuous in p. Tests: T-TO-P02, P03.

## 3. Events

A list for each path, sorted by station, for sound, impacts and logs:

| Kind | Side | Geometry given |
|---|---|---|
| `Joint` | both | port; or the joint at a hinged heel, with its width if it is given |
| `BladeTip` | blade side | lateral step t; drop |
| `TransferBegin`, `TransferEnd` | blade and frog | body before and behind |
| `Heel` | blade side | form of the heel |
| `GuidanceGapBegin`, `GuidanceGapEnd` | frog side | length of the gap; frog angle θ_F; flangeway f_w |
| `CheckBegin`, `CheckParallelBegin`, `CheckParallelEnd`, `CheckEnd` | opposite side; also flare of the wing rail | flangeway at the place; **flare angle** `atan(width/length)` |
| `CurvatureJump` | — | Δκ, from `GetCurvatureJumps` of the path |

Only place, kind and geometry. **No force, energy or loudness:** they need mass, speed and stiffness, and belong to 011 and 015.

**When an event happens.** An event at station e belongs to the `After` side. It fires when a wheelset changes from `s < e` to `s ≥ e` or back. So it fires exactly once for each change of side, at any step length, also when a wheelset stops exactly on e or turns around there. All events of one step are sorted along the way that was travelled, each with its fraction of the step for sound. The event at a port is given by the joint, once, not by both segments.

## 4. Invalid positions and derailment

The layout and state give **preconditions**, no verdict:

| Case | Given |
|---|---|
| facing, position between | `NoPath`, both openings at the tip, end position of the wish |
| blade not closed under a wheelset | δ(s) and its rate `±D·S(q)/T` while moving |
| trailing through a wrong or open position | place where a flange first touches; needed end position; direction of the force |
| back of the wheel at open blade, check rail, wing rail | free width o(s), f_c, f_w, depth of the flangeway |
| guidance gap without cover of the check rail | both intervals (`CheckRailTooShort` as warning when compiling) |
| turnout without layout (definition missing) | the path stays usable as plain track; `ContactUnknown` for every interval, never invented values |

**Trailing contact.** On the way from the heel to the tip the flange runs between the stock rail and the back of the blade that is closed for the other path. The free width there is `o(s) = max(0, d(s) − W)` ([MATHEMATICS §5.4](MATHEMATICS.md)) and becomes 0 at the full head. A flange of thickness d_f touches where o(s) = d_f. For SYN-T1 with an assumed d_f of 0.025: a vehicle on `Through`, while the left blade is closed (p = 1), touches the left blade at station 5.1325 of `Through`, 1.67 m past the heel. A vehicle on `Diverging`, while the right blade is closed (p = 0), touches the right blade at station 5.1320 of `Diverging` (5.1137 on the blade's own path). The force acts **towards the end position that the path needs**. Whether the blade gives way, is damaged, or the wheel climbs is a matter of type and physics; the needed force is missing data.

Wheel wear, climbing (friction, contact angle), breaking parts: not in this interface.

## 5. Threads, precision, order

- **Layout**: `std::shared_ptr<const FTurnoutLayout>`, immutable, readable by any thread, like `FTrackAlignment`. A changed definition makes a new one; the old one lives as long as somebody holds it. A running game does not change geometry.
- **State**: an immutable array of `FSwitchView` for each simulation step.
- **Order in a step** n: 1. commands accepted, 2. positions for n, 3. all vehicles calculate with snapshot n, 4. occupancy and forces on blades are collected and count for step n + 1. This is a delay of one step, stated here, and it makes the result independent of the order of vehicles.
- **Units**: metres, radians, seconds, `double`; +right, as in RailwayTrack. Unreal types and centimetres only in the adapter.
- **Numbers**: borders of intervals have the accuracy of the layout (compared below 1e-10 m, far less than any manufacturing tolerance). Queries are relative to the path, so large route coordinates do not enter. Stations outside the path: status `OutOfRange` with the tolerance of RailwayTrack.
- **Independence**: no part of `TurnoutCore` or `RailwayPhysics` includes RailwayRendering; checked by the module rules. Works without actors, meshes and graphics card.
- No allocation in a query. Target, not measured: below 1 µs for each query.

## 6. Missing data

None of these exist in the repository. Without them there are no invented defaults; the calculation that needs them is not made.

| Data | Belongs to | Needed for |
|---|---|---|
| wheel profile, tread width, flange height and thickness, back-to-back distance, with tolerances and measuring depth | vehicle (012) | contact, guidance, all checks of §4 |
| rail profile in the zone of blade and frog, drop of blade and frog point | turnout definition, with source | transfer of the load |
| friction rail–wheel, also on worn or wet rail | physics (011) | climbing, adhesion |
| stiffness and damping of blade, frog, sleepers and bed | turnout, track (011) | impacts, vibration |
| force and way of the drive; holding force of the lock; whether trailing is allowed | turnout definition, with source | trailing |
| gauge widening, wear, tolerances | track, turnout | real clearances |
| allowed speed for each path | rules (008) | not physics |

**Wheelset values belong to the vehicle, not to the turnout.** For the checks `NoseUnprotected`, `WheelsetJams` and `OpenBladeTouched` they are an optional input of the check function, with the source given by the user. A result without them is "not checked", never "passed".

## 7. What 007 must supply

| Needed so that later builds change no saved format | Where |
|---|---|
| segment IDs unique over tracks and paths; `FromPort`, `ToPort`, `Requires` | stored turnout, schema 3 |
| gauge, measuring depth and reference width in every path | `FRailwayAlignmentData` |
| all blade, frog, wing, check rail and flangeway values, with depth | definition, schema 2 |
| drop of blade and frog point; height of the check rail | definition, schema 2, optional fields |
| switch and position names that never change | RS-O6 |

| In code | Build |
|---|---|
| layout with bodies, stations and the functions d, δ, o | 007, needed by rendering and checks anyway |
| interval lists of §2.2, `QueryContact`, choice at the tip as pure functions with tests | 007 (PI-O4) |
| state snapshot, guard hook | 007 |
| wheelsets that move, events when passing, forces, derailment, occupancy | 011, 012 |

**Decisions left for 011**: model of the contact (longitudinal only, or with lateral motion); step length for passing a gap of some decimetres, or division of steps at borders; reaction to `NoPath`; common simulation clock (RS-O2); how PhysikGraph receives the contact (it describes a vehicle, the track is an input). **For 012**: wheelset data in the vehicle definition with source; what Blueprints may read. Nothing of this is anticipated here.

## 8. Open

| ID | Question | Options | Recommendation |
|---|---|---|---|
| PI-O1 | place of the function "what is connected here?" | RailwayTrack, runtime / RailwayTurnouts, runtime / editor and a second one later | RailwayTrack: it needs only stored data and no turnout logic. One function for editor, rendering, physics and 008 |
| PI-O2 | place of the choice | blade tip, with projection / start of the arc L0, where both paths are identical | blade tip, as in reality. A simple longitudinal vehicle may hide the 3 mm step; this is a matter of 011 |
| PI-O3 | drop of blade and frog point | optional values in definition and one function in the layout / only in rendering / not in 007 | first one, 0 = not lowered. Otherwise picture and physics get two truths |
| PI-O4 | contact query in 007 | intervals and query now / only the layout, query with 011 | now: small, without vehicle data, and it proves that the layout is complete. Passing events (§3) are only specified |
| PI-O5 | wheelset values for checks in the editor | input of the check, not saved / saved in the definition / wait for 012 | input, not saved, until vehicles exist |

**Not verified:** no code was compiled. The numbers of §2.2 and §4 follow from the reference values of [MATHEMATICS §11](MATHEMATICS.md); the split of steps and all times are proposals.
