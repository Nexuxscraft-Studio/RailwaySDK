# RailwayEditor — snapping

Status: implemented in Build 006.7. Replaces the proposal in [TRACK_EDITING §4](TRACK_EDITING.md).

| Snap | Effect | Preset |
|---|---|---|
| Terrain | end height from the Landscape + offset ([heights](INTERACTIVE_TRACK_PLACEMENT.md)) | on |
| Track Endpoint | start or end exactly at a track end | on, 3 m |
| Track Direction | takes over its direction; needs Track Endpoint | on |
| Track Gradient | takes over its gradient; needs Track Direction | on |
| Grid | start points on the grid, lengths from the mouse as multiples | off, 5 m |

Each one is switched in the window **Track Snapping**. Active snaps are named beside the mouse and the end is marked.

## Rules

1. A track end wins over the grid; its height wins over the terrain.
2. The nearest end wins. Of ends in the same place a free one wins over a connected one, and the tool names the number of ends.
3. The distance is in metres. If the mouse points at a track, it is measured from the mouse ray; otherwise in the plan, without height. So the end of a bridge is also found from the ground below, and the snap then takes its height. Without a hit on the terrain, the mouse is projected on the plane at the present height.
4. The end where the present segment begins is no target.
5. Ends that cannot be used are refused with the reason: already connected, other gauge, other direction, no solution.

## Reference lines are no target

KML and KMZ lines are display only. There is no snap to them, no setting to turn one on, no track made from them and no stored link. This is an owner decision (ED-B19) and replaces priority 4 of the old proposal. The search knows only the ends of stored tracks; `Railway.Editor.Tracks.Terrain` proves that the result beside a reference line is the same as without one.

## Search

Ends lie in a grid of 64 m cells, tracks and groups of 32 lines have bounding boxes. Nothing scans all tracks for each mouse move. Measured with 100 tracks and 10,000 segments: see [performance](PERFORMANCE_STRATEGY.md).
