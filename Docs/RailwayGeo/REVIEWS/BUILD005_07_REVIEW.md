# Build 005.7 review — RailwayGeo Landscape generation

Branch feature/build005-07-landscape-generation, base f120836.
Reviewer: independent read-only QA agent (`railway-qa`), on the first
implementation (commits aafa886, 7e19e90). The reviewer built and ran
nothing. The lead fixed the findings below and reran the tests listed in
[the validation record](../BUILD005_07_VALIDATION.md).

## Confirmed correct

- `EncodeLandscapeHeight`/`DecodeLandscapeHeight` match UE 5.9
  `SetHeightmapData` (double to float, then `GetTexHeight`, which is
  floor(x+0.5f)) and `GetHeightmapData`.
- Location=centre and the actor at the min corner match `CreateLandscape`.
- `FloorDiv` and the component index range handle negative indices.
- NoData values are replaced only under `FillFlagged`.

## Findings and disposition

| # | Severity | Finding | Disposition |
|---|---|---|---|
| 1 | High | The block lattice was anchored at the import extent (`G.Origin`), not the route. A second asset or a re-import with another extent produced the same keys at different positions. Regenerating could then delete another area's blocks. | **Fixed.** The lattice is now anchored at route (0,0). Grid origins off the route cell lattice are refused. `LayoutHash` v2 uses the route-lattice position instead of the grid origin. Analyze only considers blocks whose key is in the plan. Other blocks of the route are counted as untouched, never modified and never deleted. New blocks join the untouched blocks' seam-group Z when the heights fit; otherwise the report notes the difference. Tests: identical keys from a wider import, an off-lattice origin is refused, and a disjoint extension keeps existing hashes. |
| 2 | High | A failed in-place regeneration left new hashes in the records of blocks that had already been written. | **Fixed.** Records are written only after every block has succeeded. The test checks that the record hashes are unchanged after the forced failure. |
| 3 | High | A layout change deleted the old blocks even when restoring an artist layer failed, and returned success when a delete failed. | **Fixed.** A restore failure or an artist layer that exceeds the new Z range aborts: the new blocks are deleted and the old ones kept. A failed old-block delete now returns false with a "Partial" report naming the blocks. |
| 4 | Medium | The merged range (generated + conformance) was not checked, and resampled artist heights were clamped without a report. | **Fixed.** `BuildBlock` also encodes the merged height and refuses when it is out of range. Resampled artist heights are encoded too; out-of-range values abort. The merged result of generated + conformance + artist is not checked (artist edits made after generation are the artist's responsibility). |
| 5 | Medium | After a failure, undo history could restore partial landscapes. | **Fixed.** `ResetTransaction` runs on every exit once anything was written (`ON_SCOPE_EXIT`). |
| 6 | Medium | Abort ignored its own delete results. | **Fixed.** Abort reports any landscapes it could not remove. |
| 7 | Medium | `bConfirmLayoutChange` stayed set in the window. | **Fixed.** The window analyses before the dialog, lists the layout changes and untouched blocks in it, and clears the flag after each Generate. |
| 8 | Medium | Refuse blocks full-extent use when the grid is not a multiple of the component size. | **Fixed after owner decision O-507-5.** New NoData policy `ClipToValidData` clips blocks to their largest rectangle of complete components, with preview, warning and a count of uncovered valid samples. Refuse stays the default. |
| 9 | Low | The record's `TerrainData` soft pointer would cook the height field. | **Fixed.** Moved under `WITH_EDITORONLY_DATA`. |
| 10 | Low | Loader adapters accumulated on every Generate. | **Fixed.** One adapter per world and block is kept and reused. |
| 11 | Low | Non-numeric footprint coordinates parsed silently as 0. | **Fixed.** `TryGetNumber`; such values are refused. |
| 12 | Low | 16 components per axis is hard-coded; the engine uses `WorldPartitionRegionSize`. | **Open.** Documented limitation; the default engine setting is 16. |
| 13 | Low | Visibility-hole NoData, border seam mitigations and component trimming are not implemented. The accuracy chain wording (Scale.Z/256) differed from the code (step Scale.Z/128, maximum error half a step). | **Per owner decision:** visibility holes and component trimming are documented technical limitations; border normal/LOD transitions are investigated in 005.8. Wording aligned in TERRAIN_GENERATION: step Scale.Z/128 cm, maximum error Scale.Z/256 cm plus float32 rounding. |
| 14 | Low | Duplicate block keys were not detected. | **Fixed.** Analyze refuses when two landscapes in the plan carry the same key. |
| 15 | Low | The Gernrode test checked only the generated layer, at yaw 0 and the world origin, and lives in the editor module. | **Partly fixed.** It now also checks the merged GPU surface and runs a collision trace (information only) at the control point. Rotation and Large World Coordinates are covered by the synthetic test (yaw 30°, anchor 100 km away). The test stays next to the other opt-in Gernrode raster fixture in `GeoRasterWindow.cpp`. |

## Remaining test gaps

- Restore failure and old-block delete failure during a layout change
  have no automated fault injection (only block-creation failure does).
- Undo after a failure is covered by code review, not by a test.
- Merged-range overflow from conformance has no dedicated test; the
  encoder refusal itself is tested in `Railway.Geo.Landscape.Plan`.
