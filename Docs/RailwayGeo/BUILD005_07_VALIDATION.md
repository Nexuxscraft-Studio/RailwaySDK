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
| GUI editor test | Real editor, D3D12, screenshots | Done on the first implementation (see below) |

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

### GUI editor test (first implementation, commit 7e19e90)

Real editor on the GPU with the saved Gernrode map. Analyze showed the
in-place mode, a GUI Generate regenerated 9 blocks in place in 0.08 s with
artist layers kept, *Query Z* reported height field 210.2500 m NHN and
landscape collision 210.2492 m NHN (−0.08 cm) on a streaming proxy, and
*Save Level* saved the level and external actor packages. Screenshots in
[Build005_07](Build005_07/): analysis window, Query Z, overview, close-up,
wireframe/LOD. These were taken before the QA fixes. The route lattice has
since moved the block borders. The workflow and window are unchanged except
that the Generate dialog now lists layout changes and untouched blocks. The
automated Gernrode run above repeats the numeric checks with the final code.

The wireframe shows different LODs per block and faint lines at block
borders. Separate `ALandscape` actors share neither normals nor LOD
transitions. See limitations.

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

## Known limitations and deferred items

- **Block border shading:** each block is its own `ALandscape`; normals and
  LOD do not blend across block borders. Heights match exactly. Mitigations
  (larger blocks, LOD settings, landscape regions) are an owner decision.
- **No component trimming:** UE 5.9 keeps the component deletion routine
  private to the Landscape editor mode. Corridor and NoData handling works
  per block.
- **Refuse at data edges:** a region whose edge components reach past the
  data is refused by default (QA finding 8). Choose a region inside the
  data, SkipIncompleteBlocks or FillFlagged.
- **Visibility-hole NoData option** (TERRAIN_GENERATION §6 item 4): not
  implemented.
- **16 components per axis** in World Partition is assumed, matching the
  default `WorldPartitionRegionSize`.
- **Trackbed footprint exporter:** 005.7 reads a versioned JSON file. An
  exporter from RailwayTrack is not part of this build.
- **Merged range with artist edits:** generated + conformance is checked;
  artist sculpting made later is not.
- **HLOD/Nanite for landscapes, cook/package of a generated map,
  DataValidation commandlet on generated maps:** NOT RUN.
- **Fault injection** exists for block creation failure only, not for
  restore or delete failures during a layout change.

## Open owner decisions

- O-507-1: who hosts the trackbed footprint exporter (RailwayTrack or
  RailwayGeoEditor).
- O-507-2: mitigation for block border normals/LOD.
- O-507-3: download of neighbouring official DGM1 tiles for a multi-tile
  practical test (licence dl-de/by-2-0, kept outside the repository).
- O-507-4: HLOD/Nanite policy for generated landscapes (with 005.8).
- O-507-5: clamping regions to whole components inside the data instead of
  refusing at data edges.
- O-507-6: block lattice. GEO-D22 asked for blocks aligned to the 1020 m L0
  tiles. 005.5 grids start at the floored import extent, so that alignment
  would make block keys depend on which tiles were imported (QA finding 1).
  005.7 anchors the lattice at the route origin instead. Please confirm, or
  decide to anchor the L0 tiles at the route origin too (a 005.5/005.8 change).
