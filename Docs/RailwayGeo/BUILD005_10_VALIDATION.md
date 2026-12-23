# Build 005.10 validation — real route data at Gernrode

Branch feature/build005-10-real-route-validation, base add59bb (005.8 merged).
UE 5.9 Win64, Ryzen 7 5700X, 64 GB RAM, Radeon RX 9070 XT, D3D12. Workflow:
[quickstart](REAL_ROUTE_QUICKSTART.md). Review:
[BUILD005_10_REVIEW](REVIEWS/BUILD005_10_REVIEW.md). Data for the later route:
[SELKETALBAHN_DATA_REQUIREMENTS](SELKETALBAHN_DATA_REQUIREMENTS.md). No official
geodata and no generated maps are committed.

**Proposed rating: GO WITH CONDITIONS. The validation is not complete.** No
official tile *file* with a neighbour exists locally, and no real KML. What
could be tested with the real data at hand passed, after one defect was fixed.

## Data

All data were already on the build machine. Nothing was downloaded for terrain
in this build. The official tile index was queried as text for six points.

| Files | Extent (EPSG:25832) | Size | Use |
|---|---|---|---|
| NW, NE, SW, SE.tif | E 647872..648128, N 5733872..5734128; 128 x 128 m each | 66,693 B each | main test area |
| Gernrode.tif (005.7, 005.8) | E 648304..648560, N 5733070..5733326 | 263,333 B | repeated 005.7 and 005.8 tests |

- Source: LVermGeo Sachsen-Anhalt, DGM1, WCS responses of 2026-12-22, one request
  per file. [Product page](https://www.lvermgeo.sachsen-anhalt.de/de/gdp-dgm-dom-lsa.html).
- Licence: © GeoBasis-DE / LVermGeo ST, dl-de/by-2-0.
- Heights: 178.85 to 192.31 m NHN (DHHN2016, EPSG:7837), Float32, 1 m,
  PixelIsArea, no NoData cells. The vertical CRS is not in the files and was
  assigned from the official index.
- KML: only the synthetic fixtures of 005.4 exist. The reference line and the
  track of this test are technical geometry, **not** the course of the Selketalbahn.

### What "neighbouring" means here

The four files meet at E 648000 / N 5734000, a corner of the official 2 km tile
grid. Each file lies in another official tile:

| File | Official tile | First survey |
|---|---|---|
| NW | dgm1_32_646_5734_2_st_2024 | 2021-03-24 |
| NE | dgm1_32_648_5734_2_st_2024 | 2021-03-24 |
| SW | dgm1_32_646_5732_2_st_2024 | 2021-04-27 |
| SE | dgm1_32_648_5732_2_st_2024 | 2021-04-27 |

They are real heights on both sides of real tile borders, from two survey dates,
and not cuts of one tile. They are also **not the official tile files**: the WCS
cut them out of the state-wide mosaic. Delivery format (2000 x 2000, LZW, -9999
as NoData) and complete 1020 m data tiles remain untested with real data.

## Results

| Check | Result |
|---|---|
| Development Editor and Win64 Shipping build | Succeeded; Shipping before the review changes, which touch editor and test modules only |
| `Railway.Geo.Corridor.RealRoute` (new, D3D12) | Success |
| Regression `Railway.` (NullRHI) | 92/93 in the final parallel run: the timing test `RR-PERF-48` failed while three other editors were running; repeated alone it passes. 93/93 before the review changes. Opt-in tests skip themselves without their switches |
| `Railway.Geo.Landscape.*` (D3D12) | 4/4 Success; Generate and Gernrode with switches, BlockPerformance skipped |
| `Railway.Geo.Corridor.*` (D3D12) | 6/6 Success; Performance and RealRoute skipped in this run |
| `Railway.Geo.Corridor.Landscape` without the fix | Fails (crash on truncated heights) |
| Runtime streaming in `-game` | Success |

```
UnrealEditor-Cmd <uproject> -unattended -nosound -RenderOffscreen -d3d12 -RealRouteData=<folder> -RealRouteShots=<folder>
  "-ExecCmds=Automation RunTests Railway.Geo.Corridor.RealRoute; Quit" "-TestExit=Automation Test Queue Empty"
```

Use a disposable project copy. The same test runs with complete official tiles:
`-RealRouteQuads=255 -RealRouteHalfWidth=<m> -RealRouteReach=<m>`, and
`-RealRouteTrackZ=<start>,<end>` for the rail level.

### Planning

- Default of 3000 m per side: 41 tiles in 0.1 ms, unique ids, same order after a
  new plan. Coverage: 1 partial, 40 missing. Estimate for complete data: see the
  data requirements. No actor and no track is created.
- Test corridor of 100 m per side: 2 tiles, 1 partial, 1 without data.
- Line ends, overlapping corridors and branches: covered in 005.8, not repeated.

![3000 m plan](Build005_10/plan_3000m.png)
![Test corridor](Build005_10/plan_small.png)

### Tile borders

| Check | Result |
|---|---|
| Samples in the data tile | 65,044, all equal to the raw cells (< 1 µm) |
| Samples interpolated between two files | 508, same accuracy, no gap |
| Heights without source cells | 0 |
| New analysis; reversed file order | identical content hashes |
| Step across the E/W border | mean 0.018 m; inside the files 0.020 to 0.031 m |
| Step across the N/S border | mean 0.066 and 0.121 m; inside the files 0.018 to 0.062 m |

The larger N/S step belongs to a small ditch that continues over several rows on
both sides. No constant offset between the two survey dates was found. The files
do not overlap and hold no NoData, so the first-file-wins rule, the 1 cm warning
and NoData priority were only covered by the synthetic tests of 005.8.

### Accuracy

| Step | Deviation |
|---|---|
| Route position to UTM, own Python implementation without PROJ | max 0.7 µm (916 points) |
| DGM height at these points, same implementation | max 0.5 µm |
| Generated edit layer, 44,652 vertices | mean 0.81 mm, max 1.64 mm (half encoding step 1.63 mm) |
| Collision after save and reload, 916 points, 82 along file borders | mean 0.83 mm, max 1.64 mm (limit 15 mm of 005.8) |
| Block borders, 1037 vertices | 0 different |

No limit was loosened. These figures say how well the terrain reproduces the
**source data**. The survey accuracy is a different matter: LVermGeo states
±0.15 m on flat to slightly inclined ground and ±0.30 m on steep ground with
dense vegetation.

### Landscape

12 blocks of 60 m, 192 components, 48 streaming proxies, scale 1:1, one LOD
group. First run with the two western files: 3 blocks. After adding the eastern
files: 12 blocks; the first three stay the same actors, and an artist edit
survives the extension, the conformance run and the reload.

![Borders](Build005_10/borders.jpg)

Yellow: Landscape blocks. Red: official tile borders. Grid north and the route
axis differ by the meridian convergence. Line gaps are hidden by terrain or track.

![Overview](Build005_10/overview.jpg)

## Track, rendering and terrain together

`ARailwayTrackPreviewActor`, 150 m, straight, clothoids, R 150, 19 ‰, visual
`DA_SYNTH_TrackVisual_1000_Ballast_Wood`. Plan and rail level were entered by hand.

| Check | Result |
|---|---|
| Actor transform | equal to `RouteToWorld` of the anchor, also after reload |
| Rail top against the alignment, measured in the frame of RailwayGeo | < 1 µm |
| Gauge in the rendered mesh | 1.00000 m |
| Sleepers, fasteners | 241, 482 |
| Terrain above the bed bottom without conformance | 150 of 305 points, up to 0.85 m |
| With a trackbed footprint | 0 of 305 points |
| Alignment data after all terrain steps | unchanged |

![Track](Build005_10/track_overview.jpg)
![Track close-up](Build005_10/track_close.jpg)
![About cab height](Build005_10/cab_height.jpg)

Limits:

- The conformance layer only cuts. Where the ground lies below the bed (up to
  0.47 m here) a gap stays open: there is no embankment yet.
- The footprint file was written by the test. The exporter is still open
  (O-507-1), so the owner cannot create it with a button.
- The effect ends with the footprint line. It must reach about 2 m beyond the
  track end; otherwise terrain rose 9 mm above the bed bottom there.
- **GEO-O16:** there are no baked track chunks. The preview actor builds all
  meshes itself when it loads and must be set to *not* spatially loaded.
- **GEO-O09:** track generation (2 ms budget in RailwayRendering) and World
  Partition have separate budgets. 150 m are too short to show a conflict.

## World Partition

- Editor: blocks in external packages. After unloading, no terrain and no
  collision; anchor and track stay. After loading, all 48 proxies return and all
  916 points have the same height.
- Runtime (`-game`, source moving 170 m there and back at 10 m/s, loading range 60 m):

| | |
|---|---|
| Proxies loaded at once | 22 to 45 |
| Load / unload events | 52 / 30 |
| Frames without terrain below the source | 0 of 4,798 |
| Heights after unload and reload | 16 points, 0 different |
| Track or `RouteToWorld` changed | 0 frames |
| Frame time p50 / p99 | 7.0 / 9.3 ms |
| Process memory | 2.82 GiB |

The area is too small for meaningful streaming performance; the 005.8 figures
stay the reference. Four frames took over 50 ms (up to 762 ms); four screenshots
were written during the run.

![World Partition](Build005_10/world_partition.png)
![Runtime streaming](Build005_10/runtime_streaming.jpg)

The dark cell ahead lies beyond the deliberately short loading range.

## Performance

| | West (2 files) | All 4 files | Conformance |
|---|---|---|---|
| Index and coverage | 0.29 s | 0.31 s | reused |
| Generation / saving | 1.35 / 0.42 s | 4.32 / 1.36 s | 0.86 / 1.43 s |
| Blocks afterwards | 3 | 12 | 12 |
| Editor process, maximum | 4459 MiB | 4642 MiB | 4625 MiB |

4 source files, 2 planned data tiles, 1 generated. Process 4398 MiB before, 4623
MiB at the end, peak 4659 MiB. The growth per 1020 m tile (55 to 60 MiB in 005.8)
cannot be checked with this area.

## Defect found and fixed

`IRailwayLandscapeWriter::IsFullyLoaded` took the extent of a block from its
loaded proxies. If a neighbouring region had loaded only some of them, the block
counted as complete. `LoadBlocks` then skipped it: terrain and collision were
missing (4 of 48 proxies), and reading returned too few heights. It appears when
blocks are small or the route is rotated against the world axes.

The engine query behind it has a second gap: an unloaded proxy object lives until
garbage collection and still counts as loaded. The check now looks at every proxy
descriptor of the block and asks whether that proxy is registered, the rule the
engine itself uses in `ForEachUnloadedProxyDesc` (not exported). Components
deleted by hand do not block a tile. The synthetic test
`Railway.Geo.Corridor.Landscape` covers partly loaded blocks and fails without
the fix. Only the editor module changed: no runtime change, so no new packaging.

## Found, not fixed

Four example materials (`Guide`, `Zinc`, `MI_SYNTH_47_Clip`,
`MI_SYNTH_47_Timber`) lack the usage flag for instanced meshes. In `-game`,
sleepers and fasteners therefore use the default material. The same four files
have uncommitted changes in the owner's checkout, so they were left alone.

## NOT RUN

- Complete official tile files, complete 1020 m data tiles, real overlaps, real NoData.
- Import of a real KML.
- Manual use of the editor by a person. All steps ran as automated editor tests.
- Packaging and a Shipping run (no runtime change).
- Runtime sources other than the player, 50 and 100 km tests, LiDAR, Cesium.
- The visual quality of a 3 km corridor cannot be judged from 180 x 240 m.

## Conditions for GO

1. The owner approves and supplies the four official tiles listed in the data
   requirements, and `Railway.Geo.Corridor.RealRoute` passes with them.
2. The owner supplies a KML of the line with a clear licence, or accepts its test later.
3. The owner walks through the quickstart once by hand.

Build 006 (RailwayMap) uses the CRS, bounds and vector interfaces. None of the
open points changes these, so it can start in parallel if the owner agrees.
