# Build 005.8 review — terrain tiling and World Partition

Reviewer: independent read-only QA agent (`railway-qa`) on commit 93dd450. The
reviewer built and ran nothing. The lead fixed the findings in 5633240 and
reran the tests listed in the [validation record](../BUILD005_08_VALIDATION.md).
The fixes themselves were not reviewed a second time.

## Findings and disposition

| # | Severity | Finding | Disposition |
|---|---|---|---|
| H1 | High | Block records were saved before the heights. After a failed or interrupted save a stale tile counted as generated. | **Fixed.** Proxies first, records last. A failed tile is always generated again. Tested with a simulated save failure. |
| H2 | High | Blocks replaced by a layout change stayed on disk until a level save, although the report said "saved", and stayed in memory. | **Fixed.** Their emptied packages are saved after the new blocks. Tested: all 40 old files are gone, no proxy stays loaded. |
| H3 | High | Changed source sets were not noticed by Generate: old heights, skipped licence check, possible invalid index. | **Fixed.** Hash over all source sets; generation and tile loading refuse until a new analysis. Tested. |
| H4 | High | New data for a partial tile counted as a layout change, stopped the run, and a confirmation replaced all blocks. Artist heights outside new blocks were lost silently. | **Fixed.** Matching blocks are updated in place, others added, only growing blocks replaced. Blocks without data are kept. A corridor run aborts before artist heights would be lost. Tested, except the abort. |
| M1 | Medium | Editor loading regions kept the old box after a layout change. | **Fixed**, tested in the same session. |
| M2 | Medium | No 1 cm warning for different grids in one CRS. | **Fixed.** Compared at the tile samples. Tested with 1 m and 5 m. |
| M3 | Medium | An interrupted Z change could not be continued clearly. | **Fixed.** Estimate and the check before the run name the remaining blocks. Tested. |
| M4 | Medium | "All tiles are up to date" although blocks were stale. | **Fixed.** Such tiles are named and stay out of date. Tested. |
| L1 | Low | Changing the missing-data rule regenerated complete tiles. | **Fixed**, tested. |
| L2 | Low | Partial tiles without a complete block were tried again in every run. | **Fixed.** Not covered by a test of its own. |
| L3 | Low | The tile map was mirrored. | **Fixed**, checked in the screenshot. |
| L4 | Low | Pins set by the user were removed. | **Fixed.** Only actors that were never saved before are unpinned. Not covered by a test. |

## Confirmed correct by the reviewer

Tile selection with negative indices, exact borders and branches; KML never
touches track; corner cache of `ResampleRoute`; assignment by georeferencing;
first valid file wins; tile cache checked by content hash; block lattice;
render memory release (by reading); no editor data in cooked content (by
reading); module rules.

## Remaining test gaps

- The corridor tests skip themselves without their switches. A green default
  run is no evidence for 005.8.
- Real write failures, an editor crash during a save, and the abort for artist
  heights outside new blocks.
- See also "NOT RUN and open" in the validation record.
