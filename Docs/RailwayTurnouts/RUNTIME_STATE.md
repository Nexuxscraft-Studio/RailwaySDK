# RailwayTurnouts — runtime state

Status: Build 007.1, specification. **Nothing here is implemented.** Marks B, P, O as in [ARCHITECTURE](ARCHITECTURE.md); unmarked statements about new behaviour are P. Code sketches are proposals. Position p, openings δ and blade names are those of [MATHEMATICS §5](MATHEMATICS.md). Numbers in examples are synthetic.

## 1. Separate things

**B:** requested position, actual mechanical position and released path are three different things. Two more must not be mixed with them:

| Term | Meaning | Where |
|---|---|---|
| **requested** | end position of the last accepted command | stored |
| **actual** | p ∈ [0, 1], where the blades are now | calculated from the stored record |
| **path set** | the blades of all switches that a path needs are in the needed end position. A geometric fact | calculated (§5) |
| **locked** | the mechanical lock of the drive holds the closed blade | calculated (§3) |
| **secured** | somebody forbids commands to this switch, for example a key lock | stored |
| **path released, reserved** | an interlocking gives the path to a train | not in 007; 008 and later. It reads *path set*, never replaces it |

A path that is set is not released, and a turnout that is locked is not reserved. Nothing in 007 may use the word "released" for *path set*.

All of this exists **per switch**, not per turnout: a three-way turnout has two, a double slip four ([ARCHITECTURE §6](ARCHITECTURE.md)). The key is turnout ID + switch name. The simple turnout has one switch. It is called `Main`, with the positions `Through` (p = 0) and `Diverging` (p = 1) ([ARCHITECTURE §4](ARCHITECTURE.md)). Inside `TurnoutCore` positions are end 0 and end 1; names are translated in the adapter.

## 2. Stored record

```cpp
// proposal, TurnoutCore; standard library only
enum class ESwitchEnd : std::uint8_t { Zero, One };            // p = 0, p = 1
enum class ESwitchStop : std::uint8_t { None, Commanded, Obstacle, NoPower };

struct FSwitchRecord
{
    double StartPosition = 0;      // p when the last movement started, or where it stopped
    std::uint64_t StartStep = 0;   // simulation step of that moment
    ESwitchEnd Target = ESwitchEnd::Zero;     // requested
    ESwitchStop Stop = ESwitchStop::None;     // not None: rests at StartPosition
    bool bSecured = false;
};
```

Everything else is derived by one pure function. No "is moving" flag is stored, because it could contradict the position.

### 2.1 Position at a step

Movement time T = `MovementSeconds` (whole way, end to end), step frequency f, current step n, start step n₀, target e ∈ {0, 1}:

```
t    = (n − n₀) / f
need = |e − p₀| · T
Stop ≠ None        →  p = p₀
t ≥ need           →  p = e, exactly 0 or 1
otherwise          →  p = p₀ + sign(e − p₀) · t / T
```

- **Step number.** `Advance` raises its counter by all steps of a frame before it returns. Step i of `Steps` therefore has n = `GetStepCount() − Steps + i`, i = 1 … `Steps`. Using the counter itself would make events depend on the frame rate. `StartStep > n` is an error (a rebase was forgotten) and is checked before the subtraction, because the numbers are unsigned.
- **Constant rate** (P). Another profile replaces only the last line. Acceleration and slip of a real drive need data that nobody has given.
- **No accumulation.** p is calculated from the start of the movement, not added up step by step. The end is reached exactly, in the first step with t ≥ need: at most one step later than the real-valued time.
- **T = 0**: need = 0, so p = e in the step of the command. No division takes place.
- After a reversal the new way is only |e − p₀|, so it takes the same time back.
- A resting switch costs nothing: only moving switches are looked at in a step.

Why not `p += rate · dt`: in a small calculation outside the repository (Python `double`, seven frequencies from 50 to 1000 Hz, T = 1 to 5000 whole steps) the added form reached the end in a wrong step in 17,842 of 35,000 cases, the form above in none. The case has to be repeated as a C++ test (T-TO-S02).

### 2.2 Clock

`FFixedStepSimulation` (RailwayCore, `RailwaySimulation.h`) supplies steps and frequency. Read in the code:

- It is used only by its tests today. **No module drives a simulation clock in a running world.**
- `Advance` drops whole steps beyond `MaxSteps`. Blades therefore move in simulation time, which can fall behind real time after a hitch. This is correct: vehicles use the same time.
- `Configure` and `Reset` set the counter to 0. All records must then be **rebased**: `StartPosition = p(n)`, `StartStep` = new step.

`TurnoutCore` takes the step number from outside and owns no clock. Who owns it: RS-O2.

## 3. Derived state

```cpp
// proposal
struct FSwitchMotion { double MovementSeconds; double FrequencyHz; };
struct FSwitchView
{
    double Position;                 // p
    std::optional<ESwitchEnd> At;    // end position that is reached and closed
    bool bMoving;
    bool bLocked;                    // At && !bMoving in the first version
    ESwitchStop Stop;
};
FSwitchView Derive(const FSwitchRecord&, const FSwitchMotion&, std::uint64_t Step);
```

| State | Condition | Path set |
|---|---|---|
| **moving** | Stop = None, p ≠ e. Checked **first**, so it also holds in the step of the command, when p is still 0 or 1 | none |
| **end A** (`Through`) | not moving, p = 0 | `Through` |
| **end B** (`Diverging`) | not moving, p = 1 | `Diverging` |
| **stopped between** | Stop ≠ None, 0 < p < 1 | none |
| **locked** | in an end position and at rest | as the end position |
| **invalid** | see below | none |

**Invalid** is not a stored state either. Causes and where they come from:

| Cause | 007 | How |
|---|---|---|
| blade gap not closed | yes | 0 < p < 1; the gap is δ at the tip, `D(1−p)` left and `D·p` right |
| record damaged (p not finite or outside [0, 1], unknown target) | yes | checked when loading; reported; the switch returns to its normal position, never a silent repair |
| turnout or definition missing | yes | no layout and no movement time; position stays, commands are refused |
| both blades inconsistent (two drives) | extension | needs p_D and p_T instead of one p ([MATHEMATICS §5.3](MATHEMATICS.md)) |
| trailed open | extension | §5.2 |
| no power, unknown detection | extension | `ESwitchStop::NoPower`; unknown = a separate value of the detection, never "closed" |

**Detection.** A real detector accepts a small gap at the closed blade. This gap is a property of the product, so it is **data**, not a constant of the SDK: optional field `DetectionGapMeters`, 0 = only the exact end counts. With one kinematic p the exact end is always reached, so the value has no effect until faults or wear exist (RS-O4). Numerical tolerances ([MATHEMATICS §10](MATHEMATICS.md)) are never used for it.

**Lock.** A lock that takes its own time, or is tested separately, would be a further phase at the end of the movement. The first version has none: in the end position means locked.

## 4. Commands

```cpp
// proposal
enum class ECommandSource : std::uint8_t { Unknown, Player, Script, Ai, Interlocking, Remote };
enum class ECommandResult : std::uint8_t
{
    Started, Reversed, AlreadyThere, AlreadyMoving,          // accepted
    Secured, Occupied, Refused, UnknownSwitch, NoDefinition  // refused, nothing changed
};
```

| Situation | Command | Result | Effect |
|---|---|---|---|
| end A, target A | A | `AlreadyThere` | none, no event |
| end A | B | `Started` | p₀ = 0, n₀ = n, target B |
| moving to B | B | `AlreadyMoving` | none; the time does **not** start again |
| moving to B | A | `Reversed` | p₀ = p(n), n₀ = n, target A |
| stopped between | A or B | `Started` | p₀ = p, Stop = None. If the cause is still there, the guard refuses |
| stopped in the first step: p = 0, target B (and mirrored: p = 1, target A) | A | `Started` | target A, Stop = None; arrives in the same step. The old wish and the cause are gone |
| the same | B | `Started` | as "stopped between" |
| moving | stop (obstacle, no power, command) | — | p₀ = p(n), Stop = cause. Target stays, so the wish is still visible |
| secured | A or B | `Secured` | none |
| guard says no | A or B | `Occupied` or `Refused`, with the reason | none |
| definition missing | A or B | `NoDefinition` | none |
| unknown turnout, switch or position | any | `UnknownSwitch` | none, logged once |

- Secure is possible only in an end position; otherwise it is refused. Only the switch stays fixed, the blades are not moved.
- Commands take effect at the start of the next simulation step, in the order of arrival. Two opposite commands in one step: the second one reverses the first at once. No command is lost silently.
- **Refused commands are not queued.** Whoever wants to wait asks again.
- **Manual drive**: the same command with source `Player`. A lever that is moved by hand continuously would set p itself; extension.

**Guard: "may this switch move?"** One hook, asked before a command is accepted, also for a reversal. Proposal for `TurnoutUnreal`: a delegate `FText (Turnout, Switch, Position)`. An empty text means yes. Several guards can be registered; the first refusal counts. Build 007 registers none, because there are no vehicles. Later 011/012 answer "occupied" (a wheelset between tip and the end of the common part) and an interlocking answers "reserved". A movement that has started is **not** stopped if a vehicle arrives; what happens then is physics ([PHYSICS_INTERFACES §2](PHYSICS_INTERFACES.md)).

**Who may command** is not decided in 007. The source is passed on and reported in events, so that a later arbiter (priority of an interlocking over AI, rights of players) can be a guard or a layer above, without a change of records. The source is not stored and grants nothing by itself.

## 5. Paths and switches

### 5.1 Path set

`EvaluatePath(needs, views)` (proposal) gives one of three results: `NotClosed` if any needed switch is in no end position; else `WrongEnd` if any is in the other end position; else `Set`. A path without needs (diamond crossing) is always set. The needs are `FRailwayTurnoutPath::Requires` and stay readable without a definition ([DATA_DEFINITIONS §3](DATA_DEFINITIONS.md)).

### 5.2 Direction of travel

| | Blades in the needed end | Other end | Between |
|---|---|---|---|
| **facing** (from `Toe`) | — | the blades choose: p = 0 `Through`, p = 1 `Diverging`. There is no "wrong" position for the geometry; a wrong route is a matter of 008 | **no path**. Nothing is chosen for the vehicle |
| **trailing** (to `Toe`) | normal | the wheels press against closed blades: event *trailed*, with place and direction | the same, with smaller opening |

Trailing through a wrongly set turnout is **not** corrected silently: the state does not jump to the needed position. In 007 nothing moves over a turnout, so this is only a rule for later. Extension: a type `Trailable` or `Sprung` with own data (force, return time). It then sets p by the same record. Without such data the SDK says "not allowed", not "possible".

## 6. Owner and lifetime

| Owner | For | Against |
|---|---|---|
| actor `ARailwayTurnoutActor` | simple, visible in the level, replication exists for actors | physics and network would need an actor; state is lost if it is removed or not loaded; it lives in RailwayRendering, on which physics must not depend |
| component on the actor | reusable | the same |
| **world subsystem** in `RailwayTurnouts/TurnoutUnreal` (recommended, RS-O1) | one place per world; independent of rendering and streaming; no actor needed; precedent `URailwayGeoSubsystem` | needs an own step for replication; must be told which geometry assets are in use |
| geometry asset | — | state is not geometry; it would change saved data and be shared by all worlds |

**`URailwayTurnoutSubsystem` (P):**

- Exists for worlds of type Game and PIE. `UWorldSubsystem::DoesSupportWorldType` returns true for Editor worlds too (read in the 5.9 source), so it must be overridden.
- **Registration**: `RegisterGeometry(Asset)`, counted, and the opposite. The route asset has no list of its geometry assets; the editor finds them with the Asset Registry (`URailwayTrackEditing::Assets`). In a game the turnout actors register their asset. They are always loaded (`bIsSpatiallyLoaded = false`, [RENDERING §9](RENDERING.md)); a game without them calls the function itself.
- **Start value**: `NormalPositions`, at rest, not secured. No event.
- State lives until the asset is unregistered or the world ends. Loading and unloading of meshes has no influence. A turnout that becomes visible reads the present position; it plays nothing back.
- The same turnout ID in two registered assets: the second is refused and reported, as elsewhere.
- Game thread only for changes. Other threads get an immutable snapshot per step ([PHYSICS_INTERFACES §5](PHYSICS_INTERFACES.md)).
- Rendering asks for p once per frame and may use the fraction of a step that `GetAccumulatorSeconds` gives, for smooth movement. Physics and detection never do.

**Editor.** The test position ([EDITOR_WORKFLOW §10](EDITOR_WORKFLOW.md)) uses the same `FSwitchRecord` and `Derive`, held by the editor and advanced with editor time. It is never saved, makes no undo step and is not visible to *Play*, which starts with the normal positions.

### 6.1 Events

| Event | Content | When |
|---|---|---|
| `OnSwitchStarted` | turnout, switch, from p, target, source | accepted command, also a reversal |
| `OnSwitchArrived` | turnout, switch, position | once, in the step in which the end is reached. With T = 0 directly after `Started` |
| `OnSwitchStopped` | turnout, switch, p, cause | stop between |
| `OnCommandRefused` | turnout, switch, position, source, result, reason | refused command |

Several steps in one frame give events in step order. Events are sent after the step is finished; a command from inside an event counts for the next step. Restoring a snapshot sends one `OnStatesRestored` and no single events.

### 6.2 Blueprint (P)

Commands and reading without C++ (consumers of the SDK, [SDK-B02](../../ARCHITECTURE.md)): `RequestSwitch(Turnout, Switch, Position, Source)`, `StopSwitch`, `SetSecured`, `GetSwitchState`, `IsPathSet`, and the events above. An empty switch name means the only switch of a simple turnout; with several it is refused. The calculation stays in C++.

### 6.3 Savegame

`FRailwayTurnoutSnapshot` (proposal): `Version` = 1 and for each switch turnout ID, switch name, name of the requested position, p, stop cause, secured. `MakeSnapshot` and `RestoreSnapshot` only; the game decides about slots and files. No step numbers are saved: restoring is a rebase to the present step, and a movement goes on from p. It may end one step later than without saving, because p was rounded.

| On restoring | Result |
|---|---|
| turnout or switch no longer exists | skipped, listed in the report |
| turnout not in the snapshot | normal position |
| position name unknown, p invalid | normal position, listed |
| newer version | refused as a whole, nothing changed |

### 6.4 Multiplayer and repeatability

Not part of 007. The record is suitable for replication: a client that knows p₀, target, n₀, T and f calculates the whole movement from one message. But step counters of server and client are **not** equal, because `Advance` drops steps on each machine; a common step number is a task of the later network layer. Clients send commands, the server decides.

**Repeatability:** the same commands at the same steps with the same T and f should give the same p, because only `+ − × ÷` on `double` are used, compiled with `/fp:precise`. Tested must be: the same program twice, and 30 against 144 frames per second. Equality between compilers or machines is not claimed.

## 7. Open

| ID | Question | Options | Recommendation |
|---|---|---|---|
| RS-O1 | owner of the state | world subsystem / actor / component | world subsystem |
| RS-O2 | who drives the simulation clock | **A** the turnout subsystem has its own `FFixedStepSimulation` until 011 brings a common one; **B** a common world clock in RailwayCore now; **C** no fixed step, frame time | A, behind one function, so that 011 only replaces the caller. B is cleaner, but it is a decision about all of physics and belongs to 011 |
| RS-O3 | command while secured or occupied | refuse with a reason / remember and carry out later | refuse; a waiting command could move blades at a moment nobody expects |
| RS-O4 | `DetectionGapMeters` | optional field in schema 2 now / with the first fault model | later: it would have no effect in 007. A field without effect misleads |
| RS-O5 | vehicle reaches a turnout that is moving | movement goes on / stops | goes on; the guard only protects the start. Final answer with 011 |
| RS-O6 | names of switch and positions of the simple turnout | `Main`, `Through`, `Diverging` / free names | the fixed names; they are stored in route assets and cannot be changed later without a migration |

**NOT RUN:** no code was compiled. The calculation of §2.1 is a Python experiment, not a test of the SDK.
