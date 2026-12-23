# Build 005.10 review: real route validation

Reviewer: independent read-only QA agent (`railway-qa`) on commit f8e59a6. The
reviewer built and ran nothing. The lead fixed the findings in the following
commit and reran the tests listed below. The fixes themselves were not reviewed
a second time.

## Findings and disposition

No critical or high findings.

| # | Severity | Finding | Disposition |
|---|---|---|---|
| 1 | Medium | The loaded check compared component counts. A block with a component deleted or added by hand could never be generated or deleted again. | **Fixed.** The check looks at the proxy descriptors instead. The test removes a component from the landscape registration to imitate the deletion; deletion with the Landscape mode was not tested. |
| 2 | Medium | The test for "no overlap" read the wrong diagnostics and could not fail. | **Fixed.** It reads the diagnostics of every tile. The claim that the files do not overlap was removed: overlaps with equal heights give no message. |
| 3 | Medium | Probes without collision were skipped silently. | **Fixed.** Every probe inside a block needs collision. |
| 4 | Low | "Same collision as before" was also reported for the first run. | **Fixed.** |
| 5 | Low | Samples across a file border assumed four files around the centre. | **Fixed.** Derived from the bounds of the files. |
| 6 | Low | "Terrain never changes the track" compared inputs only. | **Fixed.** The rendered track is measured before and after the conformance. |
| 7 | Low | The image step kept raw actor pointers for six seconds. | **Fixed.** Weak pointers; the test fails cleanly. |
| 8 | Low | The streaming probe passed without a track. | **Fixed.** `-GeoStreamExpectTrack`. Only the first track is watched. |
| 9 | Low | The seam view of the probe ignored `StartX`. | **Fixed**, compiled, seam view not run again. |

## What the stricter tests found

The first correction of finding 1 asked the engine for unloaded components in an
unbounded region. The stricter tests failed: 44 of 48 proxies, 94 probes without
collision. The engine query counts a proxy as loaded until its object is garbage
collected. The final check uses the registration state of each proxy.

## Rerun after the fixes

| Check | Result |
|---|---|
| Development Editor build | Succeeded |
| `Railway.Geo.Landscape.*` (D3D12) | 4/4 |
| `Railway.Geo.Corridor.*` (D3D12) | 6/6 |
| `Railway.Geo.Corridor.RealRoute` (D3D12) | Success, heights and collision as before |
| `Railway.` (NullRHI) | 92/93; `RR-PERF-48` exceeded its 2 ms tick limit next to three other editors, Success when repeated alone |
| Runtime streaming in `-game`, track required | OK, 0 of 4432 frames without terrain |
| Shipping build | Built, packaged and run later with the official-tile map; hitches at the terrain edge are open, see the validation |

## Test gaps closed afterwards

- Partly loaded blocks refuse Read, Write and Delete.
- Valid source cells that would get lost in resampling are counted: none.
- Clipped blocks and blocks from Build 005.7 need no case of their own any more: the
  check does not use the component count of the record.
- Rerun: `Railway.Geo.Corridor.*` 6/6, `RealRoute` with the official tiles and with the
  WCS extracts Success, `Railway.` (NullRHI) 93/93.

## Remaining test gap

- Components deleted by hand in the Landscape mode. The engine function is not
  available to tests; it belongs to the manual editor check.
