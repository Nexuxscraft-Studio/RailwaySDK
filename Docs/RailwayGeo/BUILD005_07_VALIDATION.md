# Build 005.7 validation — RailwayGeo Landscape generation

Branch feature/build005-07-landscape-generation, base f120836 (005.5
merged). UE 5.9 Win64, AMD Radeon RX 9070 XT, D3D12. Workflow:
[Landscape quickstart](LANDSCAPE_QUICKSTART.md). Review:
[BUILD005_07_REVIEW.md](REVIEWS/BUILD005_07_REVIEW.md). No official
geodata, derived tiles or generated maps are committed.

Build 005.6 (LiDAR) is deferred. 005.7 depends only on 005.5: it reads the
shared `URailwayTerrainDataAsset` and adds no point-cloud dependency.

## What was implemented

- `GeoCore/LandscapePlan` (engine-free): layout validation, block plan on a
  route-origin lattice, NoData policies (Refuse, SkipIncompleteBlocks,
  FillFlagged with deterministic nearest-valid fill and flags), seam-group
  Z policy, engine-identical height encoding, conformance delta for an
  optional trackbed footprint.
- `URailwayGeoTerrainBlockComponent`: provenance record on every block
  (route, block key, layout, Z policy, hashes, NoData policy, generator
  version), placement validation against the registered `RouteToWorld`.
- `RailwayGeoEditor`: `IRailwayLandscapeWriter` over
  `ULandscapeEditorSubsystem`, `FRailwayLandscapeGenerator` (analyse,
  generate new / in place / layout change, save) and the Slate window
  Tools > Railway > Generate Landscape from Terrain.
- Edit layers per block: `RailwayGenerated` (locked), `RailwayConformance`
  (locked, additive, ≤ 0), `Artist`. World Partition via landscape
  streaming proxies and external actor packages; no custom streaming.

## Results

| Check | Command / evidence | Result |
|---|---|---|
| Development Editor build | `Build.bat RailwaySDKEditor Win64 Development -Project=<uproject>` | Succeeded (final code) |
| Shipping build | `Build.bat RailwaySDK Win64 Shipping -Project=<uproject>` | Succeeded (final code) |
| GeoCore engine-free | `Scripts/Test-GeoCore.ps1` in an x64 MSVC shell | PASS, LandscapePlan.cpp compiles /W4 /WX, 270 round trips |
| `Railway.Geo.Landscape.Plan` | NullRHI and D3D12 | Success |
| `Railway.Geo.Landscape.Generate` | D3D12, `-RailwayLandscapeTest` | Success (see below) |
| `Railway.Geo.Landscape.Gernrode` | D3D12, `-GernrodeLandscape=<tif>` | Success (see below) |
| `Railway.Geo.Landscape.BlockPerformance` | D3D12, `-RailwayLandscapePerf` | Success, GEO-PB-07 measured |
| Full regression `Railway.` | NullRHI, `-RasterSlateTest -GernrodeTest=<tif>` | 87/87 Success (final code) |
| GUI editor test | Real editor, D3D12, screenshots | Done with the final code (see below) |

Opt-in tests create and save disposable packages under /Game. Run them only
in a disposable project copy:

```
UnrealEditor-Cmd <uproject> -unattended -nosound -d3d12 -RailwayLandscapeTest -RailwayLandscapePerf
  -GernrodeLandscape=<DGM1 GeoTIFF> "-ExecCmds=Automation RunTests Railway.Geo.Landscape; Quit"
  "-TestExit=Automation Test Queue Empty"
```

### Synthetic generation (`Railway.Geo.Landscape.Generate`)

World Partition level, anchor at (100 km, −50 km, 123.45 m) with yaw 30°
(Large World Coordinates, rotated route frame). Synthetic 1021² terrain
with a NoData hole.

- NoData inside the region is refused and leaves no landscape (LS-07).
- 4 blocks, 31 quads, 4 components per block, 2 components per proxy:
  placement at the min corner, Scale.XY 100 cm, record and edit layers,
  locks, stored values identical to the engine encoding, proxy counts,
  `IsDataValid`.
- Quantization: maximum error ≤ Scale.Z/256 cm + float32 (step
  Scale.Z/128 cm). The Plan test measured 0.009821 cm at Scale.Z 2.5 against
  0.009766 cm half step. The extra is float32 rounding of the local height
  inside the engine; tolerance Scale.Z/256 + 1e-4 cm.
- Block borders: 376 shared border vertices with identical world heights.
- Collision: 30 vertex line traces against the landscape after latent
  waits, maximum deviation 0.0388 cm (half step at this Scale.Z ≈ 0.05 cm).
- Save, unload and reload with external actor packages; record hashes
  unchanged after reload.
- Forced failure during in-place regeneration: layers restored, record
  hashes unchanged (QA finding 2).
- In-place regeneration with new heights and a trackbed footprint: artist
  layer byte-identical, 910 footprint vertices, 0 above the trackbed
  underside on the layers and 0 above in the merged GPU result (LS-05, LS-06).
- Layout change: refused without confirmation; forced failure leaves the
  old blocks intact and no partial landscape; confirmed change resamples
  the artist bump (within 1 cm) and deletes the old blocks.
- Disjoint extension of the same route: generated without confirmation,
  existing blocks untouched (hashes equal), new blocks join the seam-group
  Z (QA finding 1).

### Practical test with official DGM1 (Gernrode)

Local file, not committed: Sachsen-Anhalt DGM1 GeoTIFF, 256 × 256, 1 m,
205.89–218.74 m NHN. Source © GeoBasis-DE / LVermGeo ST, dl-de/by-2-0.
Route origin height 200 m NHN; control point 210.25 m NHN, expected
10.25 m route-local.

Only one official tile was available locally. Neighbouring tiles were not
downloaded (that needs the owner's approval). To exercise the 005.5 overlap
rule, the test splits the real tile into four overlapping 136 × 136 ASC
tiles in `Saved/` and adds 2 cm to the last one.

- 005.5 import: three RAS-OVERLAP warnings (max deviation 0.02 m > 0.01 m,
  first valid file wins), imported route Z at the control point
  10.250000000 m. The generator adds no overlap logic.
- Region ±150 m reaches past the rotated tile: refused with 31696 missing
  vertices.
- Region −60..80 m: 9 blocks, 25 components, 24964 vertices, Scale.Z
  21.1572, step 0.165 cm, generated in about 1 s.
- Control point: generated layer 210.25005 m NHN, merged GPU surface
  210.25005 m NHN, immediate collision trace 210.25005 m NHN. The
  difference of +0.05 mm is within the half step of 0.083 cm. The control
  point lies on the corner of four blocks; all four hold the same value.

### GEO-PB-07: one full 4081² block

`Railway.Geo.Landscape.BlockPerformance`: one block of 16 × 16 components ×
255 quads (4081² = 16.65 M vertices, 4 × 4 components per proxy), World
Partition, D3D12.

- Generation including write, read-back verification and locks: 23.2 s and
  27.5 s in two runs (target ≤ 5 min). Saving the level and 16 proxies: 3.9 s.
- Editor process memory: physical use grew from 4596 MiB to 8876 MiB
  (first run), peak 9495 MiB. That is about 270 B retained and 310 B peak
  per vertex, including engine render and collision resources. The analysis
  estimate now uses these figures. Earlier constants (24 / 62 B) covered
  only height data and underestimated the editor by a factor of about 5.
- One machine, two runs: an indication, not a bound.

### Regression

Full `Automation RunTests Railway.` under NullRHI with the 005.5 opt-in
raster fixtures: 87/87 Success on the final code (86 earlier tests plus
BlockPerformance; the 005.7 opt-in tests skip themselves without their
flags and ran separately on D3D12 as listed above). The GCG/BKG control part needs `-GeoGcgControls=<dir>` and was NOT RUN in this
build.

### Shipping

Win64 Shipping succeeded on the first implementation. After the QA fixes,
`URailwayGeoTerrainBlockComponent::TerrainData` is editor-only; the
Shipping rebuild on the final code succeeded as well. A cooked/packaged
map with a generated landscape was NOT RUN.

### GUI editor test, final code (2026-12-22)

Real editor (D3D12) on the Gernrode map, driven through the Slate window,
with the final QA-corrected code including `ClipToValidData`.

- Region ±150 m, 31 quads, 2 components per block, headroom 50 m, NoData
  *Clip to Valid Data*.
- *Analyze* listed every clipped block (planned and kept components) and
  warned: 52 components clipped, 18369 valid height samples not covered.
  These are the same figures as the automated test. Mode: layout change.
- *Generate* with *Confirm Layout Change*: the dialog listed the 3 changed and
  9 new blocks and repeated the data-edge warning. Generation replaced the
  blocks, resampled 16 artist layers and reported the lost weightmaps,
  splines and foliage per old block.
- The viewport shows the clipped staircase outline at the data edges. Lights
  were added only temporarily for the screenshot and not saved.

![Analyze with clip preview](Build005_07/analyze_clip_final.jpg)
![Generate confirmation](Build005_07/generate_dialog_final.jpg)
![Clipped Gernrode landscape](Build005_07/gernrode_clipped_final.jpg)

### GUI editor test (first implementation, commit 7e19e90)

Before the QA fixes: Analyze showed the in-place mode, and a GUI Generate
regenerated 9 blocks in place in 0.08 s with artist layers kept. *Query Z*
reported height field 210.2500 m NHN and landscape collision 210.2492 m NHN
(−0.08 cm) on a streaming proxy. *Save Level* saved the level and external
actor packages. Older screenshots in [Build005_07](Build005_07/): analysis
window, Query Z, overview, close-up, wireframe/LOD. The wireframe shows
different LODs per block and faint lines at block borders: separate
`ALandscape` actors share neither normals nor LOD transitions (investigated
in 005.8).

## Requirement coverage

| Requirement | Status |
|---|---|
| Native landscape from the 005.5 height field, 1:1, existing route frame and anchor, NHN → local, cm only at the UE boundary, no second georeference | Implemented, tested (synthetic LWC + rotation, Gernrode) |
| Component/section sizes, automatic block split, quantization, shared Z per generation, placement | Implemented, tested |
| Seamless borders | Heights identical on shared vertices (tested); visual normal/LOD seams between blocks remain (limitation) |
| Collision | Tested with line traces |
| Save / reload | Tested with external actor packages |
| Native edit layers, safe regeneration, artist layers preserved, layout change needs confirmation, failures leave no corrupt state | Implemented, tested including forced failures |
| Multiple DGM tiles with the 005.5 overlap rule | Uses 005.5 unchanged; tested with split real tile |
| World Partition: streaming proxies, external packages, anchor association | Tested; full streaming is 005.8 |
| Corridor limiting | Implemented through 005.4 `BuildVectorCorridor`; blocks without a corridor vertex skipped (Plan test). Components inside a kept block are not trimmed (limitation) |
| Editor workflow with preview data | Implemented, GUI tested |
| Development Editor and Shipping builds | Built |

## Owner decision (2026-12-22)

Provisional **GO WITH CONDITIONS**. Decisions (recorded in
[DECISIONS.md](DECISIONS.md), GEO-D25):

| ID | Decision | Status |
|---|---|---|
| O-507-6 | Block lattice permanently anchored at the route origin; data tile grid (GEO-D22) and block lattice are separate concepts | Implemented; GEO-D22 harmonized, GEO-D25 added |
| O-507-1 | Trackbed footprint exporter later in RailwayTrack/RailwayRendering | Deferred; 005.7 reads the JSON format |
| O-507-2 | Visible block borders and normal/LOD transitions | Investigated in 005.8 |
| O-507-3 | Official neighbouring DGM1 tiles | Tested in the Real Route Validation (005.10) |
| O-507-4 | HLOD and Nanite | Deferred |
| O-507-5 | Clip data edges to fully valid, supported Landscape areas, with preview and warning, no invented heights, no silent loss | Implemented as `ClipToValidData` (below) |
| — | Missing NoData visibility holes and component trimming | Documented technical limitations |
| — | Cook/package of a generated World Partition map | Moved to 005.8 |

### ClipToValidData

New NoData policy. Landscape actors are rectangles of components, so
each block with missing data shrinks to its largest rectangle of components
whose vertices all hold source heights. The rule is deterministic: the first
maximum in scan order wins. Blocks without a complete component are left
out.

- **Preview:** for each clipped block, *Analyze* lists the planned and kept
  component count. It also warns with the total of clipped components,
  skipped blocks, and valid height samples of the region that the
  landscape will not cover.
- **Warning:** the Generate confirmation and the result report repeat
  these figures. `SkipIncompleteBlocks` now reports uncovered samples too.
- **Heights:** no height is invented. Clipped plans contain neither missing
  nor filled vertices.

Tests:

- `Railway.Geo.Landscape.Plan`: with the synthetic hole, the region that
  Refuse rejects is clipped in two blocks to one component row each. That
  is 4 components removed and 749 uncovered valid samples, both computed by
  hand. The result is deterministic.
- `Railway.Geo.Landscape.Gernrode` (D3D12, real tile): the ±150 m region
  that Refuse rejects is clipped. The analysis has no missing height and
  warns about 52 clipped components and 18369 valid samples not covered.

## Known limitations and deferred items

- **Block border shading:** each block is its own `ALandscape`; normals and
  LOD do not blend across block borders. Heights match exactly. Investigated
  in 005.8 (owner decision).
- **Technical limitation: no component trimming.** UE 5.9 keeps the
  component deletion routine private to the Landscape editor mode.
  Corridor handling skips whole blocks; `ClipToValidData` shrinks blocks to
  rectangles.
- **Technical limitation: no NoData visibility holes**
  (TERRAIN_GENERATION §6 item 4).
- **Data edges:** Refuse stays the default. `ClipToValidData` clips to
  complete components with preview and warning.
- **16 components per axis** in World Partition is assumed, matching the
  default `WorldPartitionRegionSize`.
- **Trackbed footprint exporter:** 005.7 reads a versioned JSON file. The
  exporter follows later in RailwayTrack/RailwayRendering (owner decision).
- **Merged range with artist edits:** generated + conformance is checked;
  artist sculpting made later is not.
- **HLOD/Nanite:** deferred by the owner, NOT RUN.
- **Cook/package of a generated World Partition map:** NOT RUN, moved to
  005.8 by the owner. DataValidation commandlet on generated maps: NOT RUN.
- **Fault injection** exists for block creation failure only, not for
  restore or delete failures during a layout change.
