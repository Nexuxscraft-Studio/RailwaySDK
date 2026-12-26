# RailwayEditor — connections of track ends

Status: implemented in Build 006.7. A connection is a **geometric** fact: two ends meet and fit. Nodes, paths, turnouts and rules belong to Builds 008 and 009.

| Mode | Behaviour |
|---|---|
| Auto Connect | ends that fit are connected in the same undo step as the segment |
| Manual Connect | ends that fit are offered; **Connect Ends** or C confirms |
| No Connect | nothing is connected |

**Connect** and **Disconnect** also work on selected tracks. They change no geometry.

## Compatibility

| Value | Limit |
|---|---|
| position, height | 1e-6 m |
| direction (away from the tracks) | 1e-8 rad |
| gradient | 1e-8 |
| cant | 1e-6 m |
| gauge | 1e-6 m |
| curvature | a step is allowed and reported as warning |

Measuring depth, cant reference width and pivot are not compared. Each end has at most one connection. The refusal names the value that does not fit. No existing track is moved to make a connection possible.

## Stored data

`FRailwayTrackConnection` in the geometry asset: `ConnectionId` and two pairs of track ID and end. The network of Build 008 can refer to the ID. A connection disappears in the same undo step when one of its ends is deleted, and validation reports a connection that no longer fits. It is stored in the asset of its first track; the editor itself keeps all tracks of a route in one asset.
