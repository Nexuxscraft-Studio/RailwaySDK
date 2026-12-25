# RailwayEditor — ownership and saving of track geometry

Status: own geometry asset and own track actor approved in principle (ED-O03, ED-O04, 2026-12-24). Fields are fixed in 006.7. No schema was changed.

## 1. Today

`FRailwayAlignmentData` (schema 1) can be saved, but only inline in the preview actor. There is no asset for it. RailwayTrack left the container open (O-01). `URailwayTrackNetworkDefinition` holds lists of node and segment names without geometry. `URailwayRouteDefinition` links Geo and Terrain; since schema 2 it also has a default gauge, which 006.7 uses only as the start value of a new track.

## 2. Models

| | A asset `URailwayTrackGeometryDefinition` in RailwayTrack | B inside `URailwayTrackNetworkDefinition` | C in level actors |
|---|---|---|---|
| Module rule | fits: data types are in RailwayTrack | Definitions would need track types: wrong direction | fits |
| Runtime and cook | normal primary asset | same | geometry is only there when the actor is loaded. Physics and map need it always |
| World Partition | independent | independent | conflict with streaming |
| Several people | several assets per route | one file for all | one file per actor |
| Undo size | one asset | whole network | one actor |
| Network in 008 | network refers to segment IDs | mixed | unclear |

**Recommendation A.**

## 3. Proposed asset

```cpp
UCLASS() class RAILWAYTRACK_API URailwayTrackGeometryDefinition : public URailwayDefinition
{
    TSoftObjectPtr<URailwayRouteDefinition> Route;            // required
    TSoftObjectPtr<URailwayTrackNetworkDefinition> Network;   // optional until Build 008
    TArray<FRailwayDrawingBasis> Basis;                       // source, licence, attribution, date; may be empty
    TArray<FRailwayStoredAlignment> Alignments;               // { FText DisplayName; FRailwayAlignmentData Data; }
};
```

- Default: one asset per named line or station area. The user can move alignments between assets; IDs stay.
- `SegmentId` and element IDs are unique within a route; checked over all geometry assets of the route. New IDs are generated (`trk_` plus short GUID); the visible name is separate and is in the wrapper struct, so the schema of `FRailwayAlignmentData` does not change.
- Element IDs are the existing GUIDs.
- The first element has the start pose; the others are derived (`bDeriveStartPoses`). Schema 1 also allows given start poses (`bDeriveStartPoses = false`), so the validator of the asset refuses them; importing inline data converts them and reports the largest movement.
- Values are saved as double, without rounding.
- Size: an element is about 100 bytes. 10,000 elements are about 1 MB per undo step (estimate).

Dependency: RailwayTrack already uses RailwayDefinitions privately. A `UCLASS` that derives from `URailwayDefinition` makes this dependency public. No cycle.

One line in `Config/DefaultGame.ini` registers the type; the count of registered types changes from 17 to 18.

## 4. Showing it in a level

New runtime actor `ARailwayTrackActor` in RailwayRendering with a soft reference to the geometry asset, a segment ID and an optional visual. It owns a `URailwayTrackRenderComponent` (exists) and follows the anchor. It stores no geometry. The preview actor stays as test tool; "Convert preview to track" copies inline data once.

Placement in World Partition: not spatially loaded, as the preview actor today; chunks stream inside the component. Baked chunks (RR-O07) stay open.

## 5. Versions

- `SchemaVersion` of the asset starts at 1. The version of `FRailwayAlignmentData` is separate and stays 1.
- A newer version than the code knows is opened read-only and never saved.
- Changes need a migration with a test file of the old version.

## 6. References from others

Markers, platforms and rules will point to segment ID and station. When an edit changes stations, the operation returns a `FStationMap`. In Build 006 nothing depends on it yet; the validator lists the change. Rule for later modules: move with the map or mark as invalid, never drop silently.

## 7. Failure cases

| Case | Behaviour |
|---|---|
| duplicate ID after copying an asset | error with [Create new IDs for the copy] |
| asset deleted while an actor uses it | actor shows nothing and a validation error |
| file is read-only | edit is refused before the preview starts |
| build error in saved data | data are shown and can be repaired by numbers; nothing is discarded |
| saving fails | asset stays changed and marked; message |

## 8. Acceptance

Create, edit, save, restart, load: bitwise equal data. Cook and Shipping load the asset and build the same alignment. Existing test levels with inline data open unchanged.
