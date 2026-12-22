# RailwayGeo — Unreal Engine 5.9 integration

Status: Build 005.1 specification (proposed). Facts UE-Gxx were checked by reading the installed engine sources at `<UE 5.9 root>/Engine` (Build.version 5.9.0, changelist 61469031). No Unreal build, editor run or packaging was performed for 005.1.

## 1. Verified engine facts

| ID | Fact | Source (relative to Engine/) |
|---|---|---|
| UE-G01 | GeoReferencing plugin (runtime + editor modules, Win64/Linux/Mac/Android/iOS, depends on SQLiteCore) is part of the engine | `Plugins/Runtime/GeoReferencing/GeoReferencing.uplugin` |
| UE-G02 | It bundles PROJ **9.1.1** as static library via vcpkg; PROJ.tps references the PROJ MIT licence; data in `Resources/PROJ` (proj.db plus a few grid folders) | `.../ThirdParty/Proj.Build.cs`, `PROJ.tps`, `vcpkg-installed/*/include/proj.h` |
| UE-G03 | `AGeoReferencingSystem`: `EPlanetShape::FlatPlanet` (default) / `RoundPlanet`; default `ProjectedCRS = EPSG:32631`, `GeographicCRS = EPSG:4326`; flat-planet ENU mapping uses "Northing (Y) is UE World −Y because of left-handed convention" | `GeoReferencing/Public/GeoReferencingSystem.h`, `Private/GeoReferencingSystem.cpp` |
| UE-G04 | proj.db metadata: EPSG v10.076 (2022-08-31), PROJ_DATA 1.12; contains EPSG:7837 DHHN2016 height, EPSG:9925 ETRS89→DHHN2016 (grid `GCG2016.txt`, 0.02 m); no German geoid grid file shipped and no grid alternative for GCG2016 | `vcpkg-installed/overlay-x64-windows/share/proj/proj.db` (read with sqlite) |
| UE-G05 | LWC: `UE_LARGE_WORLD_MAX = 8796093022208.0` cm (comment: ~43,980,465 km from origin); `WORLD_MAX` uses it unless `UE_USE_UE4_WORLD_MAX` | `Runtime/Engine/Public/EngineDefines.h` |
| UE-G06 | `bEnableWorldOriginRebasing` exists but its edit condition is `bEnableWorldComposition` | `Runtime/Engine/Classes/GameFramework/WorldSettings.h` |
| UE-G07 | `ULandscapeEditorSubsystem` (LandscapeEditor, editor module) is `UE_EXPERIMENTAL(6.0, ...)`; `CreateLandscape(Location = landscape centre, Rotation, Scale, ComponentCount, SectionsPerComponent ∈ {1,2}, QuadsPerSection ∈ {7,15,31,63,127,255}, Material, WorldPartitionGridSize 1–16)`; ≤ 8192 vertices per axis; in WP the components per axis are limited by the editor setting `ULandscapeEditorObject::WorldPartitionRegionSize` (default 16, clamp 4–64); heightmap import refuses WP landscapes with unloaded proxies; height range Location.Z ± 256·Scale.Z; stored value 32768 + (H − Location.Z)·128/Scale.Z | `Editor/LandscapeEditor/Public/LandscapeEditorSubsystem.h` |
| UE-G08 | `ALandscapeProxy::Import(...)` is inside a `WITH_EDITOR` block | `Runtime/Landscape/Classes/LandscapeProxy.h` |
| UE-G09 | `LANDSCAPE_ZSCALE = 1/128`, `LandscapeDataAccess::MidValue = 32768`, `MaxValue = 65535` | `Runtime/Landscape/Public/LandscapeDataAccess.h` |
| UE-G10 | `ALandscapeStreamingProxy` exists for World Partition landscapes; `ALandscapeProxy::GetHeightAtLocation` (runtime) samples collision (`EHeightfieldSource`) | `Runtime/Landscape/Classes/LandscapeStreamingProxy.h`, `LandscapeProxy.h` |
| UE-G11 | LWC render tile constant `UE_LWC_RENDER_TILE_SIZE_MIN = 262144.0` | `Runtime/Core/Private/Misc/LargeWorldRenderPosition.cpp` |
| UE-G12 | Landscape HLOD builder and Nanite landscape components exist; Nanite components per proxy are limited (`NaniteComponentMaxSide`); neighbour lookups for normals/edit-layer merging use the per-landscape `ULandscapeInfo` (`XYtoComponentMap`), so separate landscapes do not share normals/LOD | `Runtime/Landscape/Private/LandscapeHLODBuilder.cpp`, `LandscapeNaniteComponent.cpp`, `Classes/LandscapeProxy.h`, `Private/LandscapeEditLayers.cpp` |

Not verified (must be checked in the named sub-build): HLOD and Nanite behaviour with generated blocks (005.7; existence only, UE-G12), component deletion API for trimming (005.7), UBT `UncookedOnly` target matrix and FMA contraction under `FPSemantics = Precise` on Clang (005.2), Chaos precision of heightfield collision far from the origin (005.8), cooking of PROJ data if any runtime module ever needed it (not planned).

## 2. Editor / runtime / offline split

| Capability | Offline (commandlet/CI) | Editor | Runtime (Shipping) |
|---|---|---|---|
| Read KML/GeoJSON/GPX/CSV/ASC/XYZ/GeoTIFF/LAS/LAZ | ✔ RailwayGeoImport | ✔ | ✖ |
| CRS registry, datum/geoid transforms (PROJ) | ✔ | ✔ | ✖ (GEO-D07) |
| Route frame ↔ geographic (own TM) | ✔ | ✔ | ✔ |
| Terrain tile generation | ✔ | ✔ | ✖ |
| Landscape creation and height import | ✖ (needs editor world) — commandlet with editor modules possible | ✔ (UE-G07/G08) | ✖ |
| Landscape display/streaming (World Partition) | — | ✔ | ✔ |
| Height queries (`IHeightField`) | ✔ | ✔ | ✔ (from cooked tile data) |
| Cesium background | — | optional | optional |

## 3. Large World Coordinates and origin

- Positions double; route lengths ≤ 200 km fit easily (UE-G05).
- No world origin rebasing (GEO-D09): tied to World Composition (UE-G06); World Partition projects use LWC. Rebasing would also move every RailwayTrack/RailwayRendering world-space cache.
- Route placement is the single RailwayTrack `RouteToWorld` transform (GEO-D21); recommendation: translate so the route centroid is near the world origin for long routes.

## 4. GeoReferencing plugin

Use: optional interop and as a convenient, Epic-redistributed PROJ build for the uncooked import module (GEO-O03 option A). Not used as authority because (a) its flat-planet frame is projected-CRS-aligned (+X east, +Y south), not route-heading-aligned; (b) it brings PROJ + SQLite + proj.db into runtime if its runtime module is enabled; (c) PROJ 9.1.1 / EPSG v10.076 are from 2022. Interop conditions: COORDINATE_SYSTEMS §5.

## 5. Module wiring

- `RailwayGeo` (Runtime): `FPSemantics = Precise`, deps Core, CoreUObject, Engine, RailwayCore, RailwayDefinitions; Landscape module only if streaming needs Landscape types at runtime (avoid in GeoCore).
- `RailwayGeoImport` (UncookedOnly): adds third-party modules only after approval; `bEnableExceptions` only inside the third-party wrapper module if PROJ requires it (UE's Proj.Build.cs sets it).
- `RailwayGeoEditor` (Editor): UnrealEd, Landscape, LandscapeEditor, AssetTools, ToolMenus, Slate, DataValidation.
- Shipping test: a fixture similar to `RailwayShippingFixture.cpp` proves that `RailwayGeo` links without editor modules, that `RailwayGeoImport`/`RailwayGeoEditor` and PROJ are absent from the Shipping link, and that cooked tile data load (GEO-T-UE-SHIP-01).
- `UncookedOnly` rationale: parsers and PROJ never enter cooked builds, while editor and uncooked commandlet runs can use them without UnrealEd. "CI" means an editor-target commandlet run; lightweight CI uses the engine-free `ImportCore`/GeoCore standalone scripts.

## 6. World Partition

Generated landscape blocks use World Partition streaming proxies of a configurable number of components (4 × 4 components of 255 quads = 1020 m). Blocks lie on the route-origin lattice (GEO-D25), which is separate from the data tile grid (GEO-D22). Non-landscape terrain chunks (far bands) are spatially loaded actors or runtime-generated components owned by the terrain streamer. Data layers may separate "generated terrain" from authored content.
