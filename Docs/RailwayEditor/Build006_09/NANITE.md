# Build 006.9 — Nanite options

Status: assessment from the source of UE 5.9.0. **No performance was measured; no architecture is decided.**

## 1. Facts from the engine

- Nanite data cannot be built in a packaged game: outside the editor only the fast mesh build is allowed (`StaticMesh.cpp`, `BuildFromMeshDescriptions`), and `NaniteBuilder` belongs to editor targets. Dynamically built rails and beds therefore cannot be Nanite in the game.
- ISM and HISM both draw Nanite meshes. With Nanite, HISM loses its own culling hierarchy.
- Materials: opaque or masked with the Nanite usage flag. One unsuitable material moves the whole component to classic rendering.
- Open edges of separately baked chunks are not locked against simplification. Cracks at chunk borders are possible (RR-O05).
- Spline meshes support Nanite, but would replace our exact shape by the deformation of UE.

**Nanite already works for sleepers and fasteners today:** the example sleeper is a Nanite asset. Only the setting of the asset and its material are needed, no code.

## 2. Options

| | Benefit | Cost and risk |
|---|---|---|
| **A** as now: dynamic rails and bed, classic LOD | exact, never out of date, small package | LODs, building after loading |
| **B** A plus Nanite for sleepers and fasteners | detailed small parts, normal cooking and streaming, usable for turnout parts later | flags and fallback mesh; little use for very simple meshes |
| **C** dynamic preview in the editor, baked chunks in the game | Nanite for all parts, World Partition streaming, HLOD | many assets and disk space; **out of date after each edit**; two ways to draw; extra step before packaging; cracks |
| **D** Nanite for everything | uniform | not possible at runtime; otherwise C without its preview |

| Question | A | B | C |
|---|---|---|---|
| Edit laid track | chunk rebuild | chunk rebuild | rebuild and bake again |
| Memory and streaming | transient meshes | plus Nanite data of few shared assets | data for each chunk on disk, streamed |
| Cook | nothing extra | normal assets | bake check required |

## 3. Recommendation

**B on top of A. No baking in 006.9.** C is considered again only if B misses a budget set by the owner. The chunk hashes would allow it later.

## 4. Measurement before any decision about C

1. Fixed synthetic 10 km route and a station with 8 parallel tracks; fixed resolution and camera path; driver and engine version noted.
2. ISM classic, ISM with Nanite, HISM classic; each with simple and detailed parts.
3. Views at 1.5 m, 30 m, 300 m and from the air.
4. One D3D12 instance. Warm-up, at least 300 frames, three separate runs, median and 95th percentile.
5. GPU total, Nanite, shadows, game and render thread, draw calls, GPU memory, package size.
6. Repeat the best variant in the Shipping package.

This run loads the graphics card for a long time and is announced to the owner first.
