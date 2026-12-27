# Things that will refer to track — requirements for later builds

Status: questions and requirements, collected in 006.8. **Nothing here is built or approved.** Turnouts (007), Network and TrackRules (008), markers, electrification and tunnels must keep their place on a track when the track is edited.

## What exists since 006.8

| Need | Today |
|---|---|
| identity | track, section, element and connection IDs are stored and survive saving, editing of values and Reverse |
| a place on a track | track ID and station |
| what happened to a place | `URailwayTrackEditing::OnStationsChanged` gives, for each changed track, pieces from old to new stations, also across Split, Join and Reverse. Pieces that are missing no longer exist |
| the same undo step | the message is sent inside the step. Data that call `Modify()` there are undone together with the track |
| connected ends | a change that would open a connection is refused |

The message exists only in the editor. The running game does not change tracks.

## What changes its ID

| Step | Effect |
|---|---|
| Split | the first part keeps the track ID. The second part gets a new one, and so do the second half of a cut element and of a section across the cut |
| Join | the kept track keeps its ID, the other one disappears, and so does the connection between them |
| Reverse | IDs stay; start and end change places, right and left change sides |

## Open before 007

1. **Connection, element and section IDs.** `OnStationsChanged` tells only tracks and stations. If a turnout or network stores one of the other IDs, it needs a message about those too. Proposal: store track ID and station only; otherwise extend the message first.
2. **Refusing.** Listeners can follow a change but not refuse it. Should a turnout lock its part of the track? Proposal: a question that is asked before the change, decided with the design of 007.
3. **Three tracks in one place.** An end has at most one connection today. A turnout needs more. This is a change of the data contract and needs the owner's decision.
4. **Direction and side.** Reverse exchanges left and right. Data with a side or direction must turn with the track. The pieces show it: old stations rise while new ones fall.

## Later

| Build | Requirement |
|---|---|
| Network, TrackRules (008) | intervals of rules follow the pieces; an interval that is cut becomes two. Limits for radius, gradient and cant then replace the values typed today |
| Markers, signals | one place; a rule for places that no longer exist (delete, or report) |
| Electrification | place, side, distance and height from the track axis; follows heights and cant; spacing changes when the length changes |
| Tunnels | interval and cross-section around the axis; track below the terrain can be edited already, openings in the Landscape are a task of their own |

No interface was added for these builds.
