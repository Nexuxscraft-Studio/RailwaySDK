# Build 006.9 — track visuals

Status: **built as part A.** This document is the approved proposal; the list below names what differs. Basis: [inventory](INVENTORY.md). Extends the existing definitions; no second system. How to use it: [quickstart](../TRACK_VISUALS_QUICKSTART.md) (German). Data: [schema and downgrade](SCHEMA_AND_DOWNGRADE.md). Evidence: [validation](../BUILD006_09_A_VALIDATION.md).

**As built**

| Topic | Built |
|---|---|
| simple trackbed | two forms: *Ballast* (top left/right, height, crown, slopes, depth) and *Slab* (the same top with a thickness, sides, underside and ends). Shoulder is part of the top width |
| skirt below the edge, formation depth, formation function | not built; they belong to terrain fitting (part B) |
| transition | 0.1 m or longer; it keeps 1 mm from the next real change on both sides, so Reverse never drops it. If an edit shrinks one below 0.1 m, it is drawn as a real change |
| joints between different geometry assets | as before; Check Route reports them as `Track.ConnectionAssets` |

## 1. Rules

1. A construction never changes geometry, gauge, heights, cant, IDs or connections.
2. The reference line and the top of rail stay constant over a change of construction. Differences go downwards: rail foot, sleeper, bed.
3. If something cannot be shown, the tool reports track, station and reason. It never corrects the track.

## 2. Several constructions on one track

**Proposal:** a short list of changes in the stored track.

```cpp
USTRUCT() struct FRailwayVisualChange
{
    double StationMeters;                                  // 0 < station < track length
    TSoftObjectPtr<URailwayTrackVisualDefinition> Visual;  // valid from here to the next change
    double BlendMeters = 0;                                // centred on the station; 0: real change
};
// FRailwayStoredTrack: the existing Visual stays valid from station 0
TArray<FRailwayVisualChange> VisualChanges;                // sorted
```

Only starts are stored, so gaps and overlaps cannot exist. An empty list is today's behaviour.

| Way | For | Against |
|---|---|---|
| **changes inside the track** (recommended) | IDs and connections stay; geometry can still be edited; Join can keep both constructions | asset schema 2, larger change in rendering |
| split the track, as today | no schema change | new track ID and connection; the fixed joint limits later changes of geometry; Join refused; seven clicks instead of four |

Split, Join, Reverse, Delete and changes of length use the existing station maps, in the same undo step and before the result is checked. Moving the stations is not enough:

- **Reverse:** the last construction becomes the first one, and each change takes the construction that was in front of it.
- **Split, Delete:** each later piece starts with the construction that was valid at its start.
- **Join:** different constructions create a change at the joint.
- Changes that fall on the start, the end or on each other are merged.
- A stretched element stretches the changes inside it, like heights and cant today.

After Reverse an asymmetric construction follows the track direction, as today; the tooltip says so.

## 3. Boundaries

Stored for every change: a **real change** (default, `BlendMeters = 0`) or a **visual transition**.

| Part | Real change | Visual transition |
|---|---|---|
| Rails | hard step, gauge face and top of rail aligned | the same; rails are never blended |
| Ballast to ballast | each bed ends with an end face | width, height and slopes run linearly over the length |
| Ballast to slab | both with an end face | refused with a reason |
| Slab, no bed | end face | no transition |
| Material | changes at the boundary | changes at the boundary; soft material blending is not in this build |
| Sleepers | see below | see below |

End faces are created at free track ends and where the two cross-sections differ, so no equal faces lie on each other (Z-fighting). A transition needs two beds of the simple form in section 4; free cross-sections with different point counts are refused.

A transition is **centred on its station**, so it stays in place after Reverse. Half of its length must fit into both neighbouring ranges and must not touch another transition; otherwise it is refused and the largest possible value is named. Its two ends are moved with the station map. A Split or Delete inside a transition turns it into a real change, with a message.

**Sleepers.** Every construction uses the same grid of the whole track, `offset + k × spacing`, with its own values. With equal values the grid simply continues. Because the grid does not depend on earlier ranges, a change stays local. No sleeper lies outside the range of its construction.

At borders with another grid, and at connected track ends, one rule applies along the chain of tracks, also when a track is shorter than one spacing:

- The next sleeper is left out when it is nearer than the larger of *half the smaller spacing* and *half of both sleeper widths plus a small gap*.
- One sleeper is added in the middle when the gap is larger than 1.5 times the largest spacing involved. It belongs to the first side.
- The first side is the lower station inside a track, and the first track of the connection at a joint.

A separate calculation with 100,000 random chains of four tracks kept both limits. Closed loops and opposite track directions are still to be tested.

This can move, add or remove single sleepers at joints of existing routes. The renderer needs the neighbours for it, found through `Connections` of the same asset. Today a track is not rebuilt when only its neighbour changes, so the neighbour's end becomes part of that check, of the hash and of the list of assets loaded in the game. For tracks in different assets the joint stays as today and Check Route names it.

## 4. Fields of the definitions

| Definition | New | Default |
|---|---|---|
| Track visual | `NominalGaugeMeters` and tolerance (ED-O17) | 0 = not stated: today's sleeper check stays |
| Trackbed | form *Free* or *Simple*: top width, shoulder and slope left/right, depth, crown | *Free* = today |
| Trackbed | thickness for sides, underside level and end faces of a slab | 0 = today |
| Trackbed | short skirt below the visible edge, so that no gap to the ground shows | 0 = today |
| Trackbed | formation depth for terrain fitting | not set: derived, see [terrain](TERRAIN_FITTING.md) |

The simple form is compiled to the same cross-section as today, so the extrusion does not change.

A stated gauge that does not match is refused. This prevents a wrong look; it never limits the track.

Useful, but **not** proposed for 006.9: alternating sleeper patterns, random displacement, imported 3D trackbeds, collision of the track. The three settings without effect are marked as unused. They are not connected silently: `bUseHierarchicalInstancing` is *true* by default, while ISM is drawn today, so existing constructions would change.

## 5. Rendering

- Every change is a chunk boundary and the chunk knows its construction. Today one compiled visual serves the whole component.
- "End of the track" and "end of a construction" become separate conditions.
- The total length leaves the chunk hash, so chunks in front of a change stay. The division starts at 0 with fixed steps and depends on the length only near the end. Exception: imported rail meshes with *StretchToFit*, whose segment length depends on the whole track.
- Separate hashes for meshes and instances, so that a new sleeper spacing no longer rebuilds the rails.
- One function gives the edge and underside of the formation at a station as 3D points (bed, else sleeper, else rail foot). It uses the same transformation as the mesh, so terrain and mesh agree with cant and steep gradients.
- The validator reports sleeper and fastener materials without the usage flag for instances (and for Nanite where the mesh uses it).

## 6. Later builds

Turnouts (007) need own sleepers, blades and a frog, and must leave out sleepers and bed on a range. Therefore new interfaces do not assume "one track = one component = one construction", and placement still returns a plain list of instances. No switch-specific field or class is added now.
