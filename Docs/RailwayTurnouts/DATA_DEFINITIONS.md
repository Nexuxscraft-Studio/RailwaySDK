# RailwayTurnouts — definitions and stored data

Status: specification of Build 007.1, **implemented in 007.3** apart from the differences listed in [BUILD007_03_IMPLEMENTATION §3](BUILD007_03_IMPLEMENTATION.md). Structs below are the sketches of 007.1; the headers decide. B, P and O as in [ARCHITECTURE](ARCHITECTURE.md). Existing behaviour was read in the code; file and function are named.

This document contains no real dimensions. Values come from the user with their source. Examples and tests must be marked as synthetic.

## 1. Existing definitions

| Definition | Use for turnouts | Change |
|---|---|---|
| `URailwayTurnoutDefinition` | the template for a turnout | schema 1 → 2 (§2) |
| `URailwayTrackVisualDefinition` | base construction: rail, inclination, sleeper, fasteners, trackbed, materials, mesh settings | none |
| `URailwayRailProfileDefinition`, `URailwayRailMeshDefinition` | through the base construction. The head width is read from the profile | none |
| `URailwaySleeperDefinition` | mesh and material of turnout timbers | none; it has one fixed nominal length, so the length of a timber is in the layout |
| `URailwayFastenerDefinition` | fasteners; also slide plates (mesh, offset, seats) | none |
| `URailwayTrackbedDefinition` | bed under the turnout | none |
| `FRailwayDataProvenance` | source, licence, validity | none |
| `URailwayTrackDefinition` | — | left. It holds only names, and nothing builds from it |
| `URailwayTrackRuleDefinition`, `URailwayTrackNetworkDefinition` | — | left until 008 |
| `URailwayTrackGeometryDefinition` | stored turnouts and their connections | schema 2 → 3 (§5) |

No new asset type (P). `RailwayTurnoutDefinition` is registered in `Config/DefaultGame.ini` already, so no line is needed.

**Header (P):** `FRailwayDataProvenance` is in `RailwayVisualDefinitions.h`, which includes `RailwayDefinitions.h`. A member of this type in the present place of the turnout class would be a circle. The class therefore moves to its own header `RailwayTurnoutDefinition.h` in the same module. Class path and saved files are not affected; `RailwayDefinitionValidation.cpp` (its `ValidateFields`) and `RailwayDefinitionTests.cpp` must include the new header, and so must projects that use the class in C++. This is a small change of the public interface.

## 2. `URailwayTurnoutDefinition`, schema 2 (P)

"Source" says where the value may come from: **D** drawing or standard named in the provenance, **M** derived by the mathematics if left at 0, **U** free choice of the user. A field marked M shows the derived value in the editor and says that it is derived. Meaning and limits of the geometric values are defined in [MATHEMATICS](MATHEMATICS.md); if names differ, that document decides.

### 2.1 Values that decide the paths

| Field | Type, unit | Required | Default | Source |
|---|---|---|---|---|
| `Kind` | enum; first implementation: Simple only | yes | Simple | U |
| `GaugeMeters` | double, m | yes | 0 = not set | D |
| `LeadLengthMeters` | double, m; `Toe` to the start of the arc | yes, may be 0 | −1 = not set | D |
| `RadiusMeters` | double, m; centre line of the diverging path | yes | 0 = not set | D |
| `AngleRadians` | double, rad; direction change of the diverging path | yes | 0 = not set | D |
| `ThroughLengthMeters` | double, m; `Toe` to `Through` | yes | 0 = not set | D |
| `DivergingLegMeters` | double, m; straight behind the arc | yes, may be 0 | −1 = not set | D |

For these two lengths 0 is a real value, so "not set" needs another one. An old or new definition can then never get a length of 0 without a decision of the user.

Name and meaning of `RadiusMeters` and `AngleRadians` stay as in schema 1. The three values lead, radius and angle describe the form *straight – arc – straight*. Later forms (compound curve, transition) can be added with an enum, as `ERailwayTrackbedForm` did for trackbeds; the stored paths can hold them today.

The editor may accept an angle as 1:n. Stored are radians. Because 1:n is defined in more than one way, the entered text and the chosen meaning belong in the notes of the provenance.

### 2.2 Rails

| Field | Type, unit | Required | Default | Source |
|---|---|---|---|---|
| `Construction` | soft ref to `URailwayTrackVisualDefinition` | yes for showing, no for the paths | empty: simple rails | U |
| `HeadWidthMeters` | double, m | only if the profile gives none (imported rail mesh) | 0 = from the profile | D, M |
| `BladeLengthMeters` | double, m; tip to heel, as difference of stations on the blade's own path | yes | 0 = not set | D |
| `HeelType` | enum: Flexible, Pivoted | yes | Flexible | D |
| `HeelLengthMeters` | double, m; bending zone at the heel, not longer than the blade | yes for Flexible | 0 = not set | D |
| `TipThicknessMeters` | double, m; sideways offset of the blade's gauge face at the tip | yes | 0 = not set | D |
| `ThrowMeters` | double, m; opening at the tip | yes | 0 = not set | D |
| `BladeFlangewayMeters` | double, m; smallest free width beside the open blade | yes | 0 = not set | D |
| `FrogType` | enum: Fixed only | yes | Fixed | D |
| `FrogBluntWidthMeters` | double, m; width of the real point | yes | 0 = not set | D |
| `FrogFlangewayMeters`, `CheckFlangewayMeters` | double, m | yes | 0 = not set | D |
| `FlangewayDepthMeters` | double, m | yes | 0 = not set | D |
| `WingRail`, `CheckRailThrough`, `CheckRailDiverging` | struct: length before and behind the frog point, flare length and flare width, m | yes | not set | D |

Optional values for the shape, each 0 or empty = not used (needed by [RENDERING §12](RENDERING.md)):

| Field | Type, unit | Use |
|---|---|---|
| `RailProfile` | soft ref to `URailwayRailProfileDefinition` | only if the construction has imported rails, which cannot be cut |
| `BladeProfile`, `CheckRailProfile` | the same | own section; empty = rail profile |
| `BladeTopDrop`, `FrogPointDrop` | struct: depth and length, m | lowered top at the blade tip and at the frog point; `z_top(s)` of the layout ([MATHEMATICS §5.5](MATHEMATICS.md)) |
| `CheckRailRaiseMeters` | double, m | height above the running plane |
| `HeelJointMeters` | double, m | joint of a pivoted blade |

Values of a wheelset are **not** in the definition: they belong to the vehicle. The checks of [MATHEMATICS §3.4, §5.4](MATHEMATICS.md) take them as an optional input that is not saved (PI-O5).

There is no second measuring depth: gauge and flangeways are measured at the depth of the track.

### 2.3 Sleepers, bed, drive

| Field | Type, unit | Required | Default | Source |
|---|---|---|---|---|
| `TimberMode` | enum: Generated, List | yes | Generated | U |
| `TimberSpacingMeters`, `TimberOverhangMeters` | double, m; for Generated | yes for Generated | 0 = spacing of the construction / not set | D, U |
| `TimberAngle` | enum: square to through path, bisecting | for Generated | square to through path | D |
| `Timbers` | list; for List | yes for List | empty | D |
| `LongTimbers` | struct: source (Box, Scaled, Imported), list of `URailwaySleeperDefinition` per length, length tolerance, largest scale | no | Box | U |
| `SlidePlate`, `FrogPlate`, `CheckRailChair`, `CommonPlate` | soft refs to `URailwayFastenerDefinition` | no | empty | U |
| `MinClipSpaceMeters` | double, m; an inner clip with less room is left out | no | 0 = never left out | U |
| `Materials` | map from slot name to material | no | empty = [RENDERING §8](RENDERING.md) | U |
| `Trackbed` | soft ref to `URailwayTrackbedDefinition` | no | empty = of the construction | U |
| `Drive` | struct, see below | no | None | U |
| `Meshes` | list of component name, mesh, optional left-hand mesh, transform, declared dimensions | no | empty = procedural | U |
| `Provenance` | `FRailwayDataProvenance` | as elsewhere: source and licence if not synthetic | synthetic | — |

```cpp
// proposal
USTRUCT() struct FRailwayTurnoutTimber
{
    double StationMeters, OffsetMeters;                 // centre; offset to the right turnout's branch side
    double AngleRadians;                                // from square to the through path
    double LengthMeters, WidthMeters, HeightMeters;
    TSoftObjectPtr<URailwaySleeperDefinition> Sleeper;  // empty: of the construction
};
USTRUCT() struct FRailwayTurnoutDrive
{
    ERailwayTurnoutDriveType Type;                      // None, Manual, Electric
    ERailwayTurnoutDriveSide Side;                      // side of the branch or opposite side
    double StationMeters, OffsetMeters;                 // from Toe, from the track centre
    TArray<double> FurtherRodStationsMeters;            // more drive rods, only for the look
    double MovementSeconds;                             // from end position to end position; > 0 with a drive
    TSoftObjectPtr<UStaticMesh> Mesh;
};
```

`MovementSeconds` is also used with `Type` None, where 0 means that the blades move at once. Its meaning in the state machine is in [RUNTIME_STATE](RUNTIME_STATE.md). A value invented for a preset must be marked as synthetic.

**Common sleepers beyond the ports.** Behind the frog the sleepers of both tracks would still overlap. Generated timbers therefore continue behind the rear ports until two single sleepers have room, and a list may contain such timbers. How far they reach is a result of the layout, not a field. Beyond a port they exist only if its track is connected. If only one rear port is connected, the timbers beside its track are long enough to carry this track too, up to the open port of the other one ([RENDERING §5.3](RENDERING.md)).

Paths and frogs are not listed in the definition; they follow from `Kind` and the values. Speeds are not here: they belong to rules (008).

### 2.4 Left and right

| | One definition, hand chosen when placing | One definition for each hand |
|---|---|---|
| Values | once | twice; both must be kept equal |
| Data check | no difference possible | copies drift apart |
| Imported asymmetric mesh | second mesh or mirrored one | natural |
| Drives and part numbers that differ by hand | needs an own copy | natural |

**Recommendation (O, DD-O1): one definition.** All values are given for the right turnout, the left one is its mirror image (`y → −y`). `FRailwayStoredTurnout` holds the hand. Precedent in the code: `URailwayFastenerDefinition::bMirrorForLeftRail`. Whoever needs two really different turnouts makes two definitions.

### 2.5 Schema 1

Schema 1 has `TurnoutType`, `LengthMeters`, `RadiusMeters`, `AngleRadians`. They cannot become a full turnout:

- With an arc from end to end the values would be **over-determined**: length = R sin α must already hold.
- With straights before or behind the arc they are **not enough**: only the sum of the straights follows, not its division. The code does not say from where to where `LengthMeters` counts.
- The gauge and all rail values are missing.

The only use found in the repository is the automation test `Railway.Definitions.Turnout` (`RailwayDefinitionTests.cpp`) with 2.0 m, 7.0 m and 0.25 rad: R sin α = 1.73 m, so 0.27 m could lie anywhere. No asset of this class was found by a text search in `Content`.

**Migration (P), nothing is guessed:**

| Schema 1 | Schema 2 |
|---|---|
| `RadiusMeters`, `AngleRadians` | same fields |
| `LengthMeters` | `LengthMeters_DEPRECATED` → visible, read-only `LegacyLengthMeters` |
| `TurnoutType` | `TurnoutType_DEPRECATED` → `LegacyTypeText`; `Kind` = Simple |
| everything else | "not set" |

The asset opens, names the missing values as errors and cannot be placed before they are entered. This is the pattern of `URailwayGeoDefinition` (`CRS_DEPRECATED`, `MigrateSchemaOne`). The test must be rewritten in the same build.

**Versions (P):** the class has no `Serialize` or `PostLoad` of its own today. It gets a constructor with `SchemaVersion = 2`, an own **new** custom version GUID, `Serialize` with the `ArNoDelta` rule and `PostLoad`, as in `RailwayRouteDefinition.cpp`. Raising the number of `FRailwayConstructionVersion` instead would make all constructions unreadable for 006.9. `PostLoad` must decide by the custom version: schema 1 files do not contain `SchemaVersion`, because it was equal to the default, so they would load with the new default 2.

| New file in an SDK up to 006.10 | |
|---|---|
| load | expected to work with a warning about an unknown version, as measured for 006.9 in 006.8 |
| check | "Unsupported SchemaVersion." |
| save there | new values are lost. Nothing prevents it; no tool of that SDK uses the asset |

## 3. Stored turnout (P)

```cpp
// proposal, TrackUnreal/RailwayTrackGeometryDefinition.h
UENUM() enum class ERailwayTurnoutHand : uint8 { Right, Left };

USTRUCT() struct FRailwaySwitchSetting { FName Switch, Position; };

USTRUCT() struct FRailwayTurnoutPath
{
    FName FromPort, ToPort;                 // station 0 is at FromPort
    FRailwayAlignmentData Data;             // SegmentId = path ID, unique with the tracks of the route
    TArray<FRailwaySwitchSetting> Requires; // positions that this path needs
};

USTRUCT() struct FRailwayStoredTurnout
{
    FName TurnoutId;                                       // trn_...
    FText DisplayName;
    TSoftObjectPtr<URailwayTurnoutDefinition> Definition;
    ERailwayTurnoutHand Hand;
    TArray<FRailwayTurnoutPath> Paths;                     // the truth for the place
    TArray<FRailwaySwitchSetting> NormalPositions;         // one for each switch
};
```

- Added to `URailwayTrackGeometryDefinition`: `TArray<FRailwayStoredTurnout> Turnouts` and `TArray<FRailwayTurnoutConnection> TurnoutConnections`.
- **Ports have no own list and no stored pose.** They are the names in the paths ([TRACK_INTEGRATION §2](TRACK_INTEGRATION.md)).
- `Requires` is stored although it could be derived from `Kind`: a path then stays usable for the network when the definition is missing. It is written when placing and checked against the definition.
- The current position, movement and locks are not here. They are runtime state.
- Not stored: layout, frog position, meshes, the interval of the old track.
- Ports, switches and positions are names, not enums. The simple turnout uses `Toe`, `Through`, `Diverging`; switch `Main` with positions `Through` and `Diverging`. An unknown enum name is lost when an older SDK loads it (§7), an unknown name is kept.

**Which values count:** radius, angle, lengths and gauge for the layout are read **from the stored paths**, the rest from the definition. Otherwise a changed definition would draw rails that do not lie on the paths.

**Values of one turnout:** an own copy of the definition in the folder of the route ([ARCHITECTURE §5](ARCHITECTURE.md)). One value differs often between equal turnouts: the side of the drive. Options (O, DD-O2): own copy for it, or one field `bDriveOnOtherSide` in the stored turnout. Recommendation: the field, because otherwise most routes would have two copies of every definition.

## 4. Connection (P)

```cpp
// proposal
USTRUCT() struct FRailwayTurnoutPort { FName Turnout, Port; };

USTRUCT() struct FRailwayTurnoutConnection
{
    FGuid ConnectionId;             // unique over both arrays
    FRailwayTurnoutPort A;
    // The other side: either a track end or a port, never both.
    FName Track;
    ERailwayTrackEnd End;           // only with Track
    FRailwayTurnoutPort B;          // only without Track
};
```

Every port and every track end occurs at most once in both arrays together. `FRailwayTrackConnection` does not change.

## 5. Geometry asset, schema 3 (P)

Same procedure as in 006.9 (`RailwayTrackGeometryDefinition.cpp`, [SCHEMA_AND_DOWNGRADE](../RailwayEditor/Build006_09/SCHEMA_AND_DOWNGRADE.md)):

1. The two existing custom versions keep their numbers. A **third, new GUID** `RailwayTrackGeometryTurnouts` = 1 is registered. It is generated when it is implemented.
2. Constructor and `GetCurrentSchemaVersion` say 3; `Serialize` also calls `UsingCustomVersion` for the new GUID and keeps the `ArNoDelta` rule.
3. `PostLoad`: if the new custom version is missing, `SchemaVersion = 3`. This one line covers files of schema 1 and 2, whose arrays are empty. The present line that sets 2 is replaced. A file from a still newer SDK contains the GUID, keeps its higher number and is therefore blocked.
4. `FRailwayAlignmentData` stays at its schema 1.

| File | Result |
|---|---|
| schema 1 or 2 in the new SDK | opens without a question; no turnouts; the file changes only when the user saves |
| schema 3 in 006.9 or 006.10 | tracks are visible, **with a gap at each turnout**; `Editing: Assets` blocks every change of tracks of the whole route: "was saved by a newer RailwaySDK…" |
| schema 3 saved in the asset window of an old SDK | turnouts and their connections are lost; the tracks remain in pieces. Cannot be prevented; must be in the release notes |
| route without turnouts, saved by the new SDK | also schema 3, so also blocked in 006.9 |

There is no command that writes the old format. The Content Browser of an older SDK may not list the asset before it is loaded, as measured in 006.9. Measured in 007.3 with a real 006.10: tracks visible with equal values, change refused, turnouts lost if the file is saved by hand there. 006.9 was not tried.

## 6. Checks

Level 1 and 2 never load other assets, as `Validate` today. `IsDataValid` may load references.

| Level | Errors | Warnings |
|---|---|---|
| **1 Definition alone** (`Validate`) | a required value not set, not finite or negative; angle outside (0, π/2); kind, heel or frog type not known; blade longer than its path; throw ≤ 0; flangeways that leave no rail; other limits as in [MATHEMATICS §9](MATHEMATICS.md), which decides; empty timber list with mode List; drive electric or manual with movement time ≤ 0; source or licence missing if not synthetic | construction not set (simple rails); value derived because it is 0; `LegacyLengthMeters` still set |
| **1b with references** (editor) | in `IsDataValid`: reference cannot be loaded; construction does not accept the gauge (`AcceptsGauge`). In an editor validator (see below): no head width; layout cannot be calculated; feet of the inner rails overlap at a rear port (`RailFeetAtPort`) | timbers too short for both tracks; imported mesh does not match the values |
| **2 Stored turnout alone** (asset `Validate`) | ID missing or used twice, also against tracks; path cannot be built (`BuildTrack`); own start poses (`bDeriveStartPoses` false), as for tracks; paths disagree at a common port; gauges of the paths differ; path without ports; `Requires` names an unknown switch or contradicts itself | — |
| **3 Turnout with definition** | definition missing or invalid; ports, paths or switches do not belong to `Kind`; gauge differs by more than 1e-6 m; layout cannot be calculated for the stored paths | stored paths differ from the definition (§6.1) |
| **4 Connections** | ID missing or used twice in both arrays; unknown track, turnout or port; end or port used twice; both or no partner given; `WhyNotFitting` is not empty | curvature step at a joint, for each path (as today); partners in different geometry assets (information, as today) |
| **5 Whole route** | same turnout or path ID in two assets | actor missing; turnouts overlap or lie too close; neighbour track shorter than one sleeper spacing; port `Toe` or `Through` open (information) |

**Where the checks run (P).** RailwayDefinitions lies below RailwayTurnouts, so `IsDataValid` cannot calculate a layout. That part of level 1b is an own `UEditorValidatorBase` in RailwayRenderingEditor, like `RailwayVisualValidator.cpp`. Head and foot width come from one pure function over the outline of the profile in RailwayTurnouts; the compiler of rail profiles is in RailwayRendering, on which physics must not depend. Rendering uses the same function or is compared with it by a test. Level 2 needs the comparison of two ends (`FEnd`, `FFit`, `Compare`, `EndOf`, `Reverse`), which is engine-free but belongs to RailwayEditor today; it moves to TrackCore in 007.3, with the old names kept in the editor. Level 4 and 5 run in the editor's `Validate`, where `WhyNotFitting` is.

An error in level 1 to 3 never changes or hides connected track. Only the turnout itself is not shown, or shown as simple rails along its paths ([RENDERING](RENDERING.md)). Placing refuses errors of level 1 to 4. Messages use words of the user, not field names, as `PartOf` does for constructions.

### 6.1 Definition changed after placing

| Way | For | Against |
|---|---|---|
| hash of the deciding values, stored in the turnout | fast; works without loading paths | says only *that* something changed, not what or how much; rounding and new SDK versions change it; one more value that can be wrong |
| copy of the values in the turnout | shows old and new values | second kind of definition, which the contract excludes |
| **direct comparison**: calculate the paths again from the definition at the stored `Toe` with the stored hand and gradient, compare with the stored paths | needs no stored data; gives the difference in metres; finds also damaged data | costs a calculation, only when definition or turnout changed |

**P: direct comparison.** Compared are gauge (1e-6 m), total length and form of the through path, and type, length and curvature of each element of the diverging path, not the start poses. Tolerance for lengths 2e-6 m, because both borders of the interval may be taken from element borders that lie within 1e-6 m; for curvature 1e-9 1/m, as `K_SameCurvature`. The through path may consist of several straights and is compared as a whole.

Result: warning *"'…' was placed with other values of the definition …. The branch would move by … m."* with the command **Update turnout** ([TRACK_INTEGRATION §5.3](TRACK_INTEGRATION.md)). It can be used for all turnouts of a definition; each one is checked by itself, and the message lists those that were refused. Without the command nothing moves, also after a restart.

Values that do not decide the paths take effect at once in all turnouts that use the definition, as with track constructions today. The editor should say how many turnouts use it before a change.

## 7. Saving

- **Numbers:** `double` in tagged properties, not rounded. Metres and radians. Save, load and undo must give bitwise equal data, as for tracks.
- **Copy of Toe:** both paths of a simple turnout store the same start numbers. They are not two sources of truth: level 2 compares them.
- **Enums** are saved by name. In the engine source of 5.9.0 (`TryLoadEnumValueByName` in `EnumProperty.cpp`) an unknown name becomes the largest value of the enum (`GetMaxEnumValue`). Checks must refuse values beyond the last known one, as `RailGeometryMode <= CustomStaticMesh` does now. New enum values must not be inserted before existing ones, because binary copies use numbers.
- **Newer files:** `SchemaVersion` larger than known: shown as far as possible, no change (B, existing rule).
- **Cooking:** `Turnouts` are runtime data and are cooked with the asset. Only import notes would be editor-only.
- **Size (estimate from the member types, not measured):** a simple turnout with two paths and about five elements has 1 to 2 kB in memory; 100 turnouts add 0.1 to 0.2 MB to each undo step, because the whole asset is recorded. On disk tagged properties need several times more. To be measured.

## 8. Open

| ID | Question | Options | Recommendation |
|---|---|---|---|
| DD-O1 | left and right | one definition with hand when placing / one for each hand | one definition |
| DD-O2 | side of the drive | own copy of the definition / field in the stored turnout | field |
| DD-O3 | schema 1 | keep old values as information, asset incomplete / drop them / guess a lead length | keep; never guess |
| DD-O4 | diverging form | lead, radius, angle / free list of elements | three values now, other forms later through an enum |
| DD-O5 | route without turnouts saved by the new SDK | always schema 3 / stay at 2 while there is no turnout | always 3, as in 006.9: one simple rule |

Assumptions: `LengthMeters` of schema 1 has no documented meaning beyond its name; projects outside of this repository may contain such assets and were not examined.
