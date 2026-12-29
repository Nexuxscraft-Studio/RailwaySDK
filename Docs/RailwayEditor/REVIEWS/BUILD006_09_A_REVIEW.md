# Review of Build 006.9 part A (track visuals)

2026-12-28. Two independent reviews by separate agents that had written none of the code: a read-only QA review, and a mathematical review with its own programs. Both reviewed `8921f6f..08745bb`, that is data, track operations and rendering. **The editor panel, the fixes below and the crash fix were not reviewed again**; they are covered by tests only. No critical finding.

## Engine integration, data safety, tests

| # | Severity | Finding | Result |
|---|---|---|---|
| 1 | high | 006.8 could not open a track file saved by 006.9 at all | own version number; checked with a real build of 006.8 ([stored data](../Build006_09/SCHEMA_AND_DOWNGRADE.md)) |
| 2 | medium | the joint of a neighbour could stay wrong after a missing construction came back | not kept as known any more; test |
| 3 | medium | connections between tracks in different assets were not reported | note `Track.ConnectionAssets`; test |
| 4 | low | a construction refused only because of a very large mesh is not known to the neighbour; same for `SleeperSpacingOverrideMeters` | known limit |
| 5 | low | a refused construction was matched by its name | matched by the construction |
| 6 | low | a note was lost when nothing changed | shown |
| 7 | low | tracks with several constructions could be skipped in a selection of several tracks | solved in the panel |
| 8 | low | signature of `WatchDefinitions` changed | old signature added |
| 9 | low | the example script could delete a general folder | stops if the folder exists |
| 10 | low | documents out of date | updated |
| 11 | low | some tests proved less than their names say | they check the stored version, and save and load again |

## Mathematics

| # | Severity | Finding | Result |
|---|---|---|---|
| H1 | high | a transition that starts exactly at another change: 100 m of track missing, or a wrong bed shape | a transition belongs only to its two constructions; test |
| M1 | medium | Reverse removed such a transition | same 1 mm distance on both sides; test |
| L1 | low | a turned map with several pieces could lose a construction (no operation makes such a map) | fixed; test |
| L2 | low | a transition below 0.1 m was accepted but not shown | refused |
| L3 | low | an added sleeper can be up to centimetres nearer than the 5 cm rule; 2 of 11.56 million pairs, no overlap | known limit |
| L4 | low | the prediction of the mesh size ignores transitions; no practical case found | known limit |

Checked with random input by the reviewer: 400,000 lists of constructions, 312,416 splits with joining again, 396,044 stretched or turned lists, 2 × 200,000 chains of sleepers, 13,853 mesh chunks, 400 pairs of plans for the change detection. The programs for lists and meshes were run again after the fixes, without a new kind of finding.

## Found by tests afterwards

| Severity | Finding | Result |
|---|---|---|
| **high** | **crash** when the deletion of a track was undone. New in this build. The component came back with its old list of sleepers but without the state that belongs to it. Only the full D3D12 run showed it, neither review nor the earlier runs did | fixed; the new test `Constructions.UndoDelete` crashed before and passes now |
| test only | `Tracks.ConstructionPanel` failed with a renderer: its mouse clicks did not arrive in a window painted by hand | the test uses the keyboard; `Change.Tour` clicks the same panel with the mouse |
