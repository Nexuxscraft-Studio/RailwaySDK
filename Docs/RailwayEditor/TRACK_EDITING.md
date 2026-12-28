# RailwayEditor — track editing

Status: specification. Built in 006.7: place, extend, straight, arc, transition, connect, delete ([as built](INTERACTIVE_TRACK_PLACEMENT.md), [snapping](SNAPPING.md), [connections](TRACK_CONNECTIONS.md)). Built in 006.8: editing of values and with handles, heights, vertical curves, cant, split, join, reverse ([quickstart](TRACK_GEOMETRY_EDITING_QUICKSTART.md), [validation](BUILD006_08_VALIDATION.md)). Still open: list of proposals for connecting two ends (§5), inserting an element border without splitting the track, rule limits (they come with TrackRules), units typed into the field. Where they differ, the documents of 006.7 are valid. Math: [TRACK_EDITING_MATHEMATICS](TRACK_EDITING_MATHEMATICS.md).

## 1. Principle

The user works with railway elements: straight, arc, transition curve. The tool builds a candidate, RailwayTrack checks it, RailwayRendering shows it. Only "accept" changes stored data.

```mermaid
flowchart LR
    I[Mouse or number] --> S[Snap] --> C[Candidate data] --> B[FTrackAlignmentBuilder]
    B -->|ok| P[Preview: SetPreviewOverride]
    B -->|error| E[Red element with reason]
    P -->|accept| T[Transaction on the asset] --> F[Final mesh]
    P -->|Esc| X[CancelPreview, nothing changed]
```

## 2. Operations

| Operation | Input | Result |
|---|---|---|
| Place | start point, end point | new alignment with one element |
| Extend | end of a track, element type | new element at the end or at the start |
| Straight | length by mouse or number | heading of the previous element is kept |
| Arc | radius and length, or end point | tangent to the previous element |
| Transition | length, end curvature | clothoid between neighbour curvatures |
| Edit numbers | any value of one element | following elements move with it, or the change is refused when the end is fixed |
| Insert point / split element | station | two elements, geometry identical |
| Split track | station | two alignments, end poses equal |
| Join | two ends with equal position, heading, height, cant and gauge | one alignment; rules in MATHEMATICS §6a |
| Connect | two free ends | proposals, see §5 |
| Delete | elements at an end; elements in the middle | shorter track; two tracks |
| Reverse | alignment | same geometry and bank, opposite station; curvature and cant change sign |
| Gauge | alignment | whole alignment only; changes only at nodes (O-09 of RailwayTrack) |

Moving an element in the middle changes everything behind it. The tool shows before accepting which part moves and by how much. Default: the start is fixed, the end moves. When the end is connected, the operation needs a solution that keeps it, otherwise it is refused. No silent change of other tracks.

## 3. Mouse to route

Cursor ray -> hit on the Landscape (engine line trace on Landscape only) -> `WorldCmToRoute`. The ray hit gives only X, Y and a height suggestion. Without terrain a plane at the height of the last point is used and the status bar says so. Track heights come from the profile, not from the click.

## 4. Snapping

| Priority | Target | Radius |
|---|---|---|
| 1 | free track end (position and heading) | 12 px |
| 2 | point on a track (projection) | 10 px |
| 3 | tangent direction, parallel with fixed distance | 8 px |
| — | reference line (KML): **rejected by the owner** (ED-B19), never a target | — |
| 5 | round values: radius, length, angle | setting |

The active snap is named beside the cursor. `Alt` belongs to the camera and to the wheel for the elevation; snaps are switched in the window Track Snapping. A snap never creates a topological connection; that is Build 008. Ends that meet exactly are stored as two ends with equal pose.

## 5. Connect two ends (006.8)

Search order: one straight; one curve with transitions; S-curve with two curves; curve pair with different radii (later). Each proposal lists radius, transition length, total length, and rule warnings. Sorting: no rule breach, then largest radius, then shortest length.

| Case | Reaction |
|---|---|
| one clear solution | preview, accept |
| several | list of up to five, first one in preview |
| none | reason: "Radius would be 74 m, the rule needs 100 m", "Not enough space for transitions of 40 m", "Ends point away from each other" |
| ends already meet, heading differs | kink angle is shown; no automatic repair |
| gap below 1 mm | "Join" is offered. Three values of the last elements are solved again; positions are not only rounded |
| different gauge | refused |

Connecting never moves the other track. Only Join may move it by the remaining gap, at most 0.01 mm, and shows the value.

## 6. Numbers

Units in the field: m, mm (gauge, cant), km+m (station), ‰ or % (grade), degrees (heading). Stored values are SI. Radius is shown, curvature is stored. Input accepts "180", "180 m", "0.18 km".

| Value | Hard limit (error) | Rule limit (warning) |
|---|---|---|
| length | > 0, finite | — |
| radius | not 0; sanity limit of the builder | `MinRadiusMeters` |
| transition | heading change at most 64 rad per element | rule of a later build |
| grade | sanity limit of the builder | `MaxGradeRatio` |
| cant | below the reference width | `MaxCantMeters` |
| gauge | > 0 | `GaugeMeters` of the rule |

Rule limits come from `URailwayTrackRuleDefinition`. Without a rule there is no limit and the tool says "No rule selected". No value is presented as real HSB data.

## 7. Tolerances

The limits of Build 003 stay: position gap 1e-6 m, heading 1e-9 rad. The tool never loosens them to accept an edit. Rounded values are for display only.

## 8. Live preview

While dragging: the candidate **line** (axis and rails) from RailwayTrack, drawn by the tool. It is always possible, also when no mesh is. After release or a short pause: `SetPreviewOverride` for the changed station range. Limits of the existing API (source): the old chunk stays only until the new one is ready, not until the edit is accepted; a forced LOD changes only what is shown, all LODs are still built; the override has no parameter for another visual. A cheaper preview (one LOD, simple visual) therefore needs a second preview component or an extension of RailwayRendering; decided by measurement in 006.7.

## 9. Acceptance

1. Straight, transition, arc, transition, straight by mouse and by numbers gives the same data.
2. 100 random edits, then 100 times Undo: data hash equals the start; 100 times Redo: equals the end.
3. Esc at any moment: no transaction, no changed package.
4. Every refusal shows a reason from the list.
5. Reverse, reverse again: equal data hash, for left and right curves, transitions, ramps and both pivots. Rail positions after one reverse are equal within 1e-9 m, left and right exchanged.
6. Split inside a vertical curve and on a cant ramp, then join: same heights and cant within 1e-9 m.
7. Splitting and joining: positions at 1000 stations differ by at most 1e-9 m relative to local coordinates of a 10 km track.
8. Reload after save: bitwise equal alignment data.
