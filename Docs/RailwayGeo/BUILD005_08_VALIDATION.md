# Build 005.8 validation — terrain tiling and World Partition

Branch feature/build005-08-terrain-streaming, base 45c2113 (005.7 merged).
UE 5.9 Win64, Ryzen 7 5700X, 64 GB RAM, Radeon RX 9070 XT, D3D12. Workflow:
[quickstart](TERRAIN_STREAMING_QUICKSTART.md). Review:
[BUILD005_08_REVIEW](REVIEWS/BUILD005_08_REVIEW.md). Decisions: GEO-D26 to
GEO-D28 in [DECISIONS](DECISIONS.md). No official geodata, generated tiles or
generated maps are committed.

Proposed rating: **GO WITH CONDITIONS** (see the end).

## What was implemented

- `ImportCore/CorridorTiles` (engine-free): tiles that intersect the corridor
  around any number of lines, with round ends, stable ids and fixed order.
- `URailwayTerrainCorridorAsset` (editor-only manifest): corridor, source sets
  with provenance, files, tiles with bounds, sources, coverage, hashes, blocks,
  generation state and diagnostics.
- `FRailwayTerrainCorridorService`: plan, analyse, estimate, generate, draw and
  configure streaming. Bounded batches, cancel, resume, extension.
- `RailwayGeoEditor` window *Terrain Corridor* with a tile map.
- Shared LOD group for all blocks of a seam group (GEO-D27).
- The 005.5 decoding and CRS rules moved to `GeoRasterOps` and are shared.

There is no RailwayGeo streaming code at runtime.

## Results

| Check | Result |
|---|---|
| Development Editor build | Succeeded |
| Win64 Shipping build | Succeeded (disposable copy with the test entry point `Scripts/GeoStreamingProbe.cpp`, identical plugin sources) |
| Regression `Railway.` (NullRHI, `-RailwayLandscapeTest`) | 92/92 Success. Corridor tests skip themselves without their switches and are listed separately |
| `Railway.Geo.Landscape.*` of 005.7 (D3D12) | 4/4 Success |
| `Railway.Geo.Corridor.Coverage` (NullRHI) | Success |
| `Railway.Geo.Corridor.Landscape` (D3D12) | Success |
| `Railway.Geo.Corridor.Regeneration` (D3D12) | Success |
| `Railway.Geo.Corridor.Gernrode` (D3D12, real DGM1) | Success |
| `Railway.Geo.Corridor.Performance` (D3D12) | Success |
| `Test-GeoImportCore.ps1`, `Test-RasterGrid.ps1`, `Test-GeoCore.ps1` | PASS (ImportCore 29,089 checks with zlib) |
| Cook and package of a generated World Partition map | Succeeded |
| Shipping run of that map | Success, no missing terrain |

Reproduce the opt-in tests only in a disposable project copy; they save
packages under `/Game`:

```
UnrealEditor-Cmd <uproject> -unattended -nosound -RenderOffscreen -d3d12 -RailwayCorridorTest
  "-ExecCmds=Automation RunTests Railway.Geo.Corridor; Quit" "-TestExit=Automation Test Queue Empty"
```

Further switches: `-GernrodeCorridor=<GeoTIFF>`, `-RailwayCorridorPerf`
(`-CorridorFixed -CorridorLength= -CorridorHalfWidth= -CorridorRange=`).

### Geography (synthetic data)

- Straight, curved, branched and overlapping lines. The selection equals an
  independent distance check for 3000 m and 300 m; ids and order are identical
  after a new plan. Planning creates no actor and no track.
- 1 km GeoTIFFs with meaningless names, ETRS89/UTM 32N. Tile heights within
  3 mm of the analytic surface. Shared border samples of neighbouring tiles are
  bit-identical, also with partial coverage and two CRS.
- A gap is closed by a UTM 33N file, by ASC and by XYZ. Without a CRS the text
  grids are reported and not used.
- Order: reversed order without overlaps gives equal heights. An overlap of 5 m
  is reported and the first file wins. A 5 m grid over a 1 m grid in the same
  CRS is reported too.
- Missing files give partial tiles, a refusal and no Landscape. A missing
  licence blocks generation.

### Generation (synthetic data)

- Cancel after three tiles, resume, reload, adopt a lost manifest state,
  extend by a branch, change one file: only the affected tiles are processed.
  Artist layers stay unchanged.
- Failed save: no record on disk claims current heights; the repeated run
  regenerates the tiles. Replaced blocks leave the disk without a level save.
- 88 collision probes after a reload: at most 0.168 cm from the analytic
  surface.

### Real data (Gernrode DGM1)

One local official file, 256 x 256 m, 1 m, EPSG:25832, © GeoBasis-DE /
LVermGeo ST, dl-de/by-2-0. It fills no 1020 m tile, so the default refuses it.
With blocks of 60 m and *Skip Incomplete Blocks*: 65,292 samples equal the file
to 0.01 mm, 12 blocks, 36 collision probes at most 0.155 cm off. The Selketal
line was **not** generated: the required official tiles are not available
locally.

## Block transitions

| Topic | Finding |
|---|---|
| Heights | 26,572 shared border vertices, 0 different |
| Cause of the 005.7 lines | Each `ALandscape` was its own engine Landscape group: separate LOD selection and one-sided normals at the border |
| Fix | One non-zero LOD group key on all blocks and proxies (`ALandscape::SetLODGroupKey`). The engine then selects LODs together and patches border heights and normals on the GPU, also for streamed mips. Equal Scale.Z is required and given by the seam group |
| Normals, stored in the source textures | Still one-sided: Gernrode mean 2.0°, max 29.9° |
| Normals, read back from the GPU (Gernrode, 952 vertices shared by two Landscapes) | **0 different** with the engine patching, 861 different (mean 1.85°, max 29.9°) with `landscape.PatchEdges=0` |
| Same readback in packaged Shipping (synthetic map, 26,924 shared vertices) | 0 different normals, 0 different heights |
| Collision | Continuous across borders, same height after unload and reload |

Limits: a border whose neighbour is not loaded is the open edge of the
Landscape, and its normals are one-sided until the neighbour arrives. Tools that
read the source heightmaps see the unpatched normals. LOD transitions themselves
were not measured numerically; screenshots on the smooth synthetic terrain show
no border, but they show none without the shared group either and prove nothing.

## World Partition streaming

Generated map with 59 tiles (3 km line, 6 km wide), runtime grid
`RailwayTerrain`, loading range 1500 m. The player streaming source runs along
the line and back at 50 m/s (180 km/h), 1920 x 1080, no frame limit.

| | Editor `-game` | Packaged Shipping |
|---|---|---|
| Streaming proxies loaded at once | 60 to 79 of 236 | 60 to 79 of 236 |
| Load / unload events | 179 / 116 | 179 / 116 |
| Frames with terrain missing below the source | 0 of 24,126 | 0 of 27,633 |
| Heights at 299 revisited points after unload and reload | 0 different | 299 points, 0 different |
| `RouteToWorld` of the anchor lost or changed | 0 | 0 |
| Streaming period p50 / p95 / max | 120 / 149 / 256 ms | 26 / 34 / 36 ms |
| Frame time p50 / p99 / max | 4.8 / 8.5 / 67 ms | 4.3 / 5.5 / 12.8 ms |
| Process memory | 3.6 GiB | 1.13 GiB |

The points lie on the source's own path. Behaviour at a distance follows from
the loading range. At 100 m/s in `-game` no terrain was missing either.

![Generated corridor](Build005_08/corridor_landscape.jpg)

## Performance

| | 3 km line, 59 tiles | 10 km line, 111 tiles |
|---|---|---|
| Tile planning | 0.0005 s | 0.0016 s |
| Index of all DGM files | 0.47 s (80 files) | 1.04 s (162 files) |
| Assignment | 0.008 s | 0.009 s |
| Coverage (decode and resample) | 28.1 s (0.48 s per tile) | 72.8 s (0.66 s per tile, other tests running) |
| Generation | 73.6 s (1.25 s per tile) | NOT RUN |
| Saving | 15.8 s (0.27 s per tile) | NOT RUN |
| Blocks held at once | 13 | 13 (estimate) |
| Process memory before / maximum / after | 4.3 / 7.8 / 7.7 GiB | NOT RUN |

Repeated 59-tile runs took 73.6 to 95.3 s for generation. The window estimates
2 s per tile.

**Memory.** Landscape objects are released after every batch, and the pools of
the renderer are aged explicitly (first version: 14.0 GiB instead of 7.8 GiB).
The process still grows: 0.87 GiB after 16 tiles, 3.5 GiB after 59 tiles, about
55 to 60 MiB per tile. The always loaded block actors and their material
instances are part of it; the rest is not attributed. The batches limit the
Landscape data, not the total process size.

| Target | Status |
|---|---|
| GEO-PB-05 | Unchanged kernel benchmark passes (0.8 s on 8 workers earlier in this build). The corridor analysis is a different, larger task |
| GEO-PB-07 | Not repeated; 005.7 result stands |
| GEO-PB-08 | **Partly.** No RailwayGeo code runs per frame and no frame lacked terrain on 2 x 3 km. The 50 km replay with track and terrain together is NOT RUN |
| GEO-PB-09 | NOT RUN (100 km corridor with track) |

No limit was loosened.

## NOT RUN and open

- Real multi-tile corridor with official neighbouring tiles (005.10).
- Generation of corridors above 59 tiles, and the 10 km line beyond planning.
- Track and terrain together: GEO-PB-08, GEO-PB-09, GEO-O09, GEO-O16.
- Manual use of the window by a person. It was opened and captured by a test;
  the buttons call the services that the tests cover.
- Interrupted editor process (kill, power loss) during a save. After a failed
  save of new blocks and a restart, streaming proxies without a Landscape can
  remain and must be deleted by hand.
- Read-only files and source control: only a simulated save failure was tested.
- Runtime streaming with several sources and `WorldPartitionStreamingSourceComponent`.
- Occasional engine warning "Heightmap contains no miplevels" while saving; no
  effect was found.
- HLOD, Nanite, LiDAR, Cesium, far bands: out of scope.

## Conditions for GO

1. The owner accepts the memory growth of about 60 MiB per tile and the
   restart workflow, or schedules further work on it.
2. Real neighbouring DGM1 tiles are tested in 005.10.
3. Track and terrain are measured together once GEO-O09 and GEO-O16 are decided.
