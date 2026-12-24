# RailwayEditor — height profile

Status: specification for 006.8.

## 1. View

Dockable tab for one track: horizontal axis station, vertical axis height, own scale factor (default 10 times), curves:

| Line | Source |
|---|---|
| terrain on the axis | generated height tiles (`LoadTile`, `IHeightField`), not the merged Landscape |
| terrain left and right at 5 m | same, optional |
| track reference line | `EvaluateElevation` |
| grade, cant | bands below |
| straights, arcs | band with radius |
| cut and fill | coloured with hatching |

The cursor position is shown in the viewport and the other way round.

## 2. Widget

Own Slate widget (`SLeafWidget`) for drawing, points and handles. The engine's Curve Editor was considered: its keys and tangents are free curves, but a railway profile has grades and vertical curves with a length. Using it would need a conversion that can lose exactness.

## 3. Editing

- Points are grade changes: station, height, length of the vertical curve (`FRailwayProfilePointData`).
- Drag with mouse, or enter numbers: height, grade in front, grade behind, length or radius of the curve.
- Insert, delete, move several, "constant grade between two points".
- Overlapping vertical curves are an error of the builder and shown at the place.
- Cant: points with station and value; ramp linear. A ramp that does not match a transition curve gives a warning (exists in the builder policy).
- Edits go through the same candidate and transaction path as [TRACK_EDITING](TRACK_EDITING.md).

## 4. Suggestion from terrain

"From terrain" makes a proposal: sample the terrain every 5 m, smooth, reduce to few grade changes, keep the grade limit of the rule and fixed end heights. It is a suggestion that the user must accept (GEO-D11). Without a rule the user enters a limit first.

Method (proposal, not tested): shortest path over candidate points every 20 m. One step joins two candidates of **any** distance with one grade, so the grade is not limited to coarse steps. The state contains the incoming grade class, so that grade changes can be counted. Fixed ends keep their exact height. Afterwards the heights are fitted to the terrain, each grade change gets a vertical curve from a radius that the user enters, and curves must not overlap. The builder checks the result before it is shown. If no solution exists, the tool names the needed grade. A prototype decides in 006.8 whether this is fast enough; without it, the function is dropped and heights are set by hand.

## 5. Missing terrain

Gaps are drawn as gaps. A height is never invented; the track line continues.

## 6. Acceptance

1. Drawn height equals `EvaluateElevation` within 1 mm at all pixels of a 10 km track.
2. A point moved in the profile and the same value typed give equal data.
3. 50 km track: pan and zoom at 30 frames per second or more.
4. Suggested profile never exceeds the entered grade.
