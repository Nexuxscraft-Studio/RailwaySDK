# RailwayEditor — interactive track placement

Status: implemented in Build 006.7. For users: [quickstart](TRACK_PLACEMENT_QUICKSTART.md) (German). Editing of finished values and the height profile follow in 006.8, terrain fitting in 006.9.

## 1. Principle

The user lays a chain of railway elements by click. RailwayTrack is the only geometry authority; no Unreal spline is involved.

```mermaid
flowchart LR
    M[Mouse, wheel, settings] --> L[FRailwayTrackLaying] --> P[EditCore/TrackPlacement: FPart]
    P --> B[FTrackAlignmentBuilder]
    B -->|valid| V[line preview] -->|click| C[URailwayTrackEditing::Commit, one transaction]
    B -->|invalid| R[red preview with reason, click is refused]
    C --> A[URailwayTrackGeometryDefinition] --> T[ARailwayTrackActor, mesh in chunks]
```

| Part | Task |
|---|---|
| `EditCore/TrackPlacement.*` | formulas, engine-free ([mathematics](TRACK_PLACEMENT_MATHEMATICS.md), [parallels](PARALLEL_TRACK_GEOMETRY.md)) |
| `FRailwayTrackLaying` | state of laying: start, chain, target, snaps, messages. No viewport needed, so tests use it directly |
| `URailwayTrackEditing` | reads, searches and changes the tracks of the open route |
| `RailwayTrackTools`, `RailwayTrackPanels` | mouse, keys, drawing, windows |
| `URailwayTrackSettings` | values of the tools, saved per user, never part of a route |

The click stores exactly the part that the preview shows: both use the same `FPart`. While the mouse moves only lines are drawn; no mesh, asset, actor or transaction is made.

## 2. Workflow

1. **Lay Track**, first click: start. It creates nothing yet. A track needs a direction before it can start with a curve: begin with a straight, at a track end, or with *Set Start Direction*.
2. Move the mouse; the segment is shown with its values. Each further click confirms it, and the next one begins at its end.
3. **Finish Track** or Enter ends the chain and selects the new tracks; the tool stays on. Meeting the end of another track also ends the chain.
4. Esc drops the preview and leaves the chain. Confirmed segments stay. A second Esc ends the tool.

Started at the last end of an existing track, with the snaps to direction and gradient on and *Auto Connect*, the chain **extends** that track. In every other case it is a new track, which is connected if it fits. Another *Track Construction* in the middle of a chain also begins a new, connected track.

| Colour | Meaning |
|---|---|
| green, "OK" | valid |
| yellow, `[!]` | valid with a warning |
| red, `[X]` | not possible, the click is refused; the reason is written beside the mouse and in the window Track Placement |
| blue | selected track |

## 3. Heights

| Term | Meaning |
|---|---|
| Elevation | absolute height of the top of rail in the height system of the route, before the offset |
| Elevation Offset | top of rail above the terrain, or above Elevation |
| stored height | route-local metres of the track reference (top of rail, centre of the track, without cant). Conversion happens only at the interface |
| terrain | height of the Landscape. It is only read |

Which value sets the end of a segment, highest first:

1. the end of another track, if it is snapped,
2. *Gradient Lock*: the segment ends with Gradient; an end with another height is refused,
3. *Snap to Terrain*: terrain + offset,
4. *Height From = Elevation*: Elevation + offset,
5. *Height From = Gradient*.

*Gradient Lock* does not affect the start of a track. If the wheel changes a value that is not in use, the tool says so instead of ignoring it silently.

**Snap to Terrain** puts the placement points on the terrain. In between the track keeps its even geometry, so it can lie above or below the ground (up to 1.12 m in the synthetic test). The gradient at the end follows the mean slope of the ground; if the vertical curves have no room, flatter solutions are tried before the segment is refused. Without loaded terrain the height is unknown, never 0, and the message says whether a region is not loaded or no terrain exists.

## 4. Automatic Transition Curves

On: wherever the curvature changes, a clothoid of *Transition Length* is put in front of the new element. It is part of the new segment; confirmed track is never changed. From a curve into a counter-curve one clothoid of double length is used. Between two radii it is proportional to the change of the curvature, at least 0.1 m. Off: the step of the curvature is accepted and shown as warning. The switch can be used at any time and affects only the next segment.

If the ends of another track leave no room, the segment is refused with the reason. No transition is shortened silently. No rule of a real railway is built in.

## 5. Presets

Radius 300 m, transition 30 m, vertical curve 1000 m, offset 0.5 m, spacing 4 m, snap distance 3 m, measuring depth of the gauge 14 mm. These are starting values for work, not limits and not measured data. The gauge comes from the route.

The cant reference width is the distance of the rail centres. A new track without cant takes it from its construction; without construction it is gauge + 65 mm.

The reference width belongs to the geometry and stays when the construction is changed later. The rails always follow the gauge, so their distance may then differ from it: 1050 mm for the synthetic 1000 mm constructions, 1065 mm for newly laid simple rails. Simple rails of a track laid with a construction keep its width. The angle of the cant stays the same. With 40 mm cant, the height difference between these rails is 39.4 mm instead of 40 mm. The actor of laid track therefore does not report `RailWidthMismatch`, and Route Validation only warns above 5 % of the gauge; the preview actor of RailwayRendering still does ([RR-D07 check](../RailwayRendering/MATHEMATICS.md)).

## 6. Construction

*Track Construction (new track)* in Track Placement is for new track only. Track that is already laid is changed in Route Properties; *Change Selected Track* leads there. If the construction of a track is changed while its chain is still being laid, the next piece keeps the setting for new track and becomes a new, connected track.

*Track Construction* takes an existing `URailwayTrackVisualDefinition`; empty means simple rails. Before use it is compiled and compared with the gauge: a sleeper that does not reach the rails is refused, a very long one gives a warning. There is still no gauge field in the visual (ED-O17). A missing construction does not affect the geometry; validation names it.

## 7. Protection

No editing while playing, without the level of the route, with a write-protected asset, with a file of a newer SDK, while the editor still reads its assets, or while two assets contain the same track. Saving and playing never keep a preview. Every change is refused as a whole if one track in it would be invalid.

## 8. Limits

- Turnouts, crossings and branches: Build 009. A used end cannot be connected again.
- Finished elements cannot be edited, only deleted and laid again: 006.8.
- A track that must reach an end with any direction needs at most one curve or an S-curve with equal radii. Other positions are refused with the reason.
- The first geometry asset of a route is not removed by Undo. It stays empty and unsaved.
- "Convert preview to track" for the old preview actor was not built.
