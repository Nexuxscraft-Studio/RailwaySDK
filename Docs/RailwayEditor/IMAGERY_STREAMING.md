# RailwayEditor — imagery streaming

Status: proposal for 006.6. Start values, to be confirmed by measurement (ED-O11, ED-O12).

## 1. Variants

| Variant | For | Against |
|---|---|---|
| draw source tiles directly, one lookup per tile | no resampling | many textures per pixel, exact Mercator math in the shader |
| texture array of source tiles with index | simple updates | same math, wasted memory at borders |
| virtual texture with own producer (`IVirtualTexture`, public) | elegant paging | feedback for a screen pass is own work; higher risk |
| **rings (clipmap) in the route frame** | fixed memory, simple shader, exact position | resampling cost, needs careful update at the border |

Rings are proposed. A virtual texture stays an option if rings are too coarse from high altitude.

## 2. Rings

Six textures of 2048 x 2048, first ring 0.25 m per pixel, each next ring twice as coarse. The last ring covers 16.4 km, more than the 6 km corridor. Memory: 96 MiB as RGBA8 or 12 MiB as BC1. Quality "High" adds a ring with 0.125 m.

- Ring centre is near the camera, moved in view direction by at most a quarter of the ring width, snapped to 64 pixels. Following the point where the view hits the ground would leave the foreground coarse in flat views, and there is no such point at the horizon. Texture addressing wraps, so only new stripes are filled.
- The shader uses the finest ring that contains valid data and blends to the next over 10 % of the width.
- A pixel without data in any ring shows the Landscape.
- Several viewports share one set of rings; the active viewport leads.

## 3. Pipeline

1. **Plan** (game thread, at most every 100 ms): needed stripes -> source tiles, sorted by ring, distance and view direction.
2. **Request**: at most 8 at the same time, same key only once, cancel when the tile is no longer needed for 1 s.
3. **Decode** (worker): JPEG, PNG through `ImageWrapper` or by the adapter; limits 1024 x 1024 pixels and 8 MiB file per tile. The decoded size (4 MiB) is reserved in the budget **before** decoding; without space the request waits.
4. **Resample** (worker, CPU first): exact transform at 64 m grid nodes, bilinear in between. GPU compute is an optimisation if the CPU misses the target.
5. **Upload** (render thread): at most 2 ms per frame.

## 4. Budget

| Limit | Medium |
|---|---|
| ring textures | 96 MiB |
| decoded source tiles in memory | 256 MiB, least recently used is removed |
| total hard limit | 512 MiB |
| requests at the same time | 8 |
| download per session | 1 GB, then ask |

The panel shows the used values. Imagery never takes memory from terrain or track; when free physical memory falls below 10 %, the source tile cache is emptied first and then the finest ring is dropped.

## 5. World Partition

The rings depend on the camera, not on cells. When a Landscape proxy appears, its mask is set ([PROJECTION §4](NATIVE_LANDSCAPE_IMAGERY_PROJECTION.md)) and the image is there if the ring is filled. No imagery is stored per cell. Downloads are limited to the corridor plus 500 m where a corridor exists; there is no bulk download and no pre-loading of the whole route, also because providers forbid it.

## 6. Cache (ED-O12)

Memory only. It ends with the editor session. A disk cache would need permission per source; HTTP cache headers of the server are respected. Own official data that are read from a local folder need no cache.

## 7. Errors

Retry with growing delay, at most five times per tile, then the coarser ring is shown. A tile error never stops the plan. After a network break the plan starts again by itself.

## 8. Acceptance

1. Fast flight along 20 km: memory stays below the hard limit, no tile is requested twice while it is in memory.
2. No visible hole after 3 s standing still with a local test server and 50 ms delay.
3. Game thread cost at most 0.5 ms on average, 2 ms at most.
4. Cancel on off: no new request after 100 ms.
5. Fake server returns errors, timeouts, damaged and oversized images: no crash, no freeze.
