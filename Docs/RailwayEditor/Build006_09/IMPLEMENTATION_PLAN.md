# Build 006.9 — data, order, tests and risks

Status: **part A is built** ([validation](../BUILD006_09_A_VALIDATION.md), [stored data](SCHEMA_AND_DOWNGRADE.md)); part B is a proposal and waits for its own approval.

## 1. Changes of stored data

| Asset | Change | Old files |
|---|---|---|
| `URailwayTrackGeometryDefinition` | schema 2: `VisualChanges` and terrain ranges in `FRailwayStoredTrack` | upgraded in memory with empty lists, as the route definition does today; the file changes only when the user saves. Older SDK builds show schema 2 but cannot edit it |
| `URailwayTrackVisualDefinition` | optional gauge and tolerance | 0 = not stated |
| `URailwayTrackbedDefinition` | simple form, thickness, skirt, formation depth | defaults = today's picture. Schema 2, because an older build would lose the new fields when saving |
| terrain block record | hash of the fitting layer, hash of its footprints, own version field | empty = not fitted by 006.9 |
| new editor-only asset for applied footprints | one per route | – |

Not changed: `FRailwayAlignmentData`, IDs, connections, gauge, the 003 mathematics. No new module dependency from RailwayGeo to RailwayTrack, no plugin, no Cesium.

## 2. Order

Two parts, each complete and mergeable on its own. S, M, L = relative size.

**Part A — track visuals** (every action can be undone)

| Step | Content | Size |
|---|---|---|
| A1 | reproducible test route (section 4), guard test "geometry unchanged" | S |
| A2 | gauge field, better messages, material flags in the validator, settings without effect | S |
| A3 | simple ballast form, slab thickness, skirt, end faces | M |
| A4 | sleeper rule at connected tracks | M |
| A5 | schema 2, moving of ranges in all editing operations | M |
| A6 | several constructions per track in rendering; hashes | L |
| A7 | ballast transition | M |
| A8 | range, construction values and own copy in the editor | M–L |

**Part B — terrain fitting** (batch, not undoable)

| Step | Content | Size |
|---|---|---|
| B1 | trials in the engine: partial writing, Undo history, LOD; result reported before B4 | S |
| B2 | formation function and footprint from the track | M |
| B3 | calculation core with correction of the gradient defect | M |
| B4 | stored footprints, partial writer, journal, protection of hand edits | L |
| B5 | terrain generation respects the fitting | M |
| B6 | settings, preview, Apply, update, remove | M–L |

**Afterwards:** Nanite measurement ([protocol](NANITE.md)), documentation, independent review, check by the owner.

If the build has to be smaller, A7 and the construction values of A8 can be moved without blocking the rest.

## 3. Acceptance criteria

Values marked * are targets proposed here, not measurements. They apply to the owner's build PC, which is noted with the results.

**Always**

1. After each visual or terrain operation, Undo, Redo, save and reload: `FRailwayAlignmentData`, IDs, sections and connections are bitwise unchanged.
2. A route saved with 006.8 opens without change. Its picture is the same except for sleepers at joints (A4).
3. No new limit for radius or gradient. Tests with 1 m radius, 49 % gradient, large cant and a hairpin end with a correct result or a named report.
4. Development Editor and Win64 Shipping build; Shipping without editor code.

**Visuals**

5. At borders and joints of connected tracks in one asset the two limits of the sleeper rule hold: all four combinations of ends, tracks shorter than one spacing, spacings of ratio above 2, a closed loop.
6. No hole and no equal faces lying on each other at changes ballast/ballast, ballast/slab, bed/none: vertex test and picture.
7. A change of construction or spacing in a range rebuilds only chunks in this range and those next to its borders. A change of length keeps the chunks in front of it (except near the track end and for *StretchToFit* rail meshes).
8. Ranges are correct after Split, Join, Reverse, Delete, change of length, Undo and Redo, including random chains; one Reverse leaves every construction and transition in the same place in the world, within 1 mm.
9. A wrong stated gauge is refused with a reason and the old construction stays.

**Terrain**

10. Grid points of the formation: target within half a height step at 0, 2, 20 and 49 % gradient and with cant.
11. The ground between grid points is nowhere above the drawn underside of the bed (LOD 0), for all directions of the track.
12. Slopes on a plane as entered; toe within one grid cell.
13. Other order of tracks: identical values. Second run without change: no changed package.
14. `RailwayGenerated` and `Artist` bitwise identical after Apply, update and Remove. Remove restores the earlier fitting layer exactly.
15. Fitting one track leaves unaffected blocks and foreign Landscapes unchanged (package hash). Common borders of blocks are identical.
16. *Keep Terrain* changes nothing under a bridge and above a tunnel, except the run-out shown in the preview with end type *Slope*. No unreported step at borders of ranges, modes or slopes. No fitted track buried or undermined, for all pairs of modes and height differences of 0.3, 1 and 5 m.
17. Forced failure at each stage and a stopped editor: old state restored, or the affected block is named.
18. New elevation data: 10 and 11 still hold. Terrain lowered earlier with a JSON file does not change by itself.
19. Preview of 1 km in at most 1 s*. *Apply* at most 3 s per tile* and no single frame above 2.5 s*.

**Game and regression**

20. Constructions and fitted ground are the same in Play and in the Shipping package; the asset with the applied footprints is not in the package.
21. *Apply* is refused with a reason during Play, with read-only files and with unsaved changes it needs.
22. Rebuild time while dragging is not worse than in 006.8, measured on the same PC. The regression of 006.7 and 006.8 passes on the final code.

**Editor**

23. Click numbers of [the workflow](EDITOR_WORKFLOW.md) are reached; usable in low windows; accepted by the owner by hand.

## 4. Test route

Generated by a test from fixed numbers, in its own test folder; no user data. Synthetic heights: plane, cross slope, hill, valley, one area without data.

Contents: straight, clothoids and arcs; 0, 2, 5, 20 and 49 % gradient; cant to both sides; cut and fill; three parallel tracks at different heights; crossing at another level (bridge and tunnel with *Keep Terrain*); ballast, slab and no bed; joints of all four combinations; a course over a tile and Landscape border and over the edge of the data.

Also a file saved with 006.8, a hand edit on a slope before a second *Apply*, and recovery from the journal while the level is closed.

A second test reads the official DGM1 files in `B510-Data` without changing them. They do not go into Git.

## 5. Test strategy

| Level | Content |
|---|---|
| standalone, no Unreal | ranges, sleepers, cross-sections, fitting calculation |
| NullRHI | assets, undo, single layers, failures, refusals, most editor tests |
| D3D12, one instance at a time | merged Landscape, collision, seams, pictures, two tours |
| package | one Shipping run at the end of each part |

After each step only the affected tests. One full regression per part, on its final code.

## 6. Risks

| Risk | Answer |
|---|---|
| partial writing does not work as expected | B1 first; fallback: write the whole block as today, more changed packages |
| *Apply* deletes the Undo history of track edits | trial in B1; otherwise clear notice before the start |
| ranges touch storage, editing and rendering | A5 before A6, random operation chains |
| experimental Landscape interface of UE | stays behind the existing `IRailwayLandscapeWriter` |
| distant LODs of the Landscape show through the ballast | measure in B1; larger margin if needed |
| 1 m grid: ditches and narrow shoulders not sharp | visible ballast edge is mesh; documented limit |
| no walls, overhangs or two ground levels in a height field | reported, never forced |
| changing a shared construction changes other tracks | note with the number of tracks |
| detailed fasteners make building chunks slower | measure; targets of 004 were already missed |

## 7. Still to be examined

Look of the joint defects in the editor; partial merge and Undo (B1); collision, Nanite Landscape and LOD after fitting; GPU time and memory on long routes; Nanite flag of the `Timber` material.
