# Build 005.4 review

**QA recommendation: draft for owner review.** All five formats were imported and verified
in automation, standalone and in the editor ([validation](../BUILD005_04_VALIDATION.md)).
Imported lines are approximate reference data. They never become track geometry
(GEO-D11), and no accuracy beyond the stated transformation accuracy is claimed.

## Independent QA (read-only, railway-qa)

No critical or high findings. Confirmed without issue:
- XML: DTD and entity rejection, predefined and numeric entities only, depth, element and string limits.
- ZIP: bounds checks, traversal and drive paths, duplicates, encryption, ZIP64 and multi-volume refusal, ratio limits, exact-size inflate plus CRC.
- Heights: missing and zero heights kept apart end to end.
- CRS: fixed-format CRS conflicts, explicit CSV CRS, explicit EPSG:1149 approval.
- Geometry: no silent repair.
- Aliasing: the fixed reimport and corridor cases.
- Publishing: atomic publish and rollback.
- Separation: runtime/editor separation and the engine-free ImportCore.

| # | Finding | Resolution |
|---|---|---|
| M1 | Densification had no total vertex budget | Fixed: `VEC-LIMIT` once all segments exceed `MaxCoordinates` (20 M). No UE test (allocation cost) |
| M2 | Readers parse the whole file before feature/coordinate limits, so memory can reach GB | Documented limitation. Streaming, progress and cancellation are deferred |
| M3 | A ring with a repeated consecutive vertex was refused as self-intersecting | Fixed: `VEC-DUPLICATE-VERTEX` warning. Data kept unchanged. Standalone test added |
| M4 | A refused import overwrote an existing report; the same id in different folders shared one report | Fixed: report keyed by package path and written after publish. UE test added |
| L5 | Legacy GeoJSON `crs` read only at the root | Open. RFC 7946 removed `crs`; a nested member is ignored, the file is treated as RFC 7946 WGS 84 |
| L6 | JSON underflow such as `1e-400` refused as non-finite | Open, refusal is safe |
| L7 | Output CRS 4979 even when ellipsoidal heights were unused; probe counted ignored heights | Fixed |
| L8 | A stale accuracy from an earlier approximate import survived reimport | Fixed |
| L9 | Draw could index an empty ring or draw to the origin on failure | Fixed |
| L10 | Console `%XX` decoding is per byte, not UTF-8 | Open, ASCII keys and paths work. Use the window for non-ASCII paths |
| L11 | Path filter matched text prefixes (`Strecke2`) | Fixed: whole folders. Standalone test added |

QA also asked whether the standalone run used zlib. Confirmed: built with
`RAILWAY_TEST_ZLIB=1`, and the output has no "deflate NOT RUN" note.

## Lead review and practical test

The practical editor run found two problems that automation had missed.
`UE 5.9` deprecates `exec`. A console import without `DisplayName` was
refused, so the display name now defaults to the id. Automation had found three
real defects: TArray self-aliasing in the corridor, a dangling `RelativePath`
reference in reimport, and `RF_Transient` copied from the template, which blocked the save.

The new data types do not add Blueprint exposure (no `BlueprintType` or `BlueprintReadOnly`
on 005.4 additions), as required by the build scope.

## Owner decisions

- Keep MultiGeometry as one multi-part feature (deviation from GEO_DATA_IMPORT §5 "flatten with group id")?
- Real reference data and licence review for a first non-synthetic import (e.g. Selketalbahn KML).
- EGM96 grid supply for KML absolute altitudes (currently 2D with a warning).
- Whether the WGS 84 ↔ ETRS89 1 m null transformation stays an explicit per-import acceptance.
- Whether streaming readers with bounded memory are required before 005.5 or can follow later.
