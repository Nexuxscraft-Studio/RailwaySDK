# RailwayEditor — imagery overlay on the native Landscape

Status: proposal ED-P03, **feasible in a probe on UE 5.9** with the conditions in §7. This document implements the owner correction "Independent Cesium Imagery Overlay" (ED-B13). Material functions and material exchange are not used.

## 1. Requirement

An independent layer in the editor: on the existing Landscape surface, independent of its material, opacity 0–100 %, on and off at any time, no change of materials, geometry or collision, correct position, World Partition compatible. Off means the original image.

## 2. Techniques compared

| Technique | Material independent | Only on Landscape | Accuracy | Result |
|---|---|---|---|---|
| **Scene view extension after tonemapping + stencil mask** | **yes (measured)** | **yes (measured)** | per pixel from depth | **chosen** |
| Decal | no: with "Decal Response: None" the decal has no effect (measured, difference 0.002 of 255) because the project uses DBuffer decals | no: also colours other objects (measured) | per pixel | rejected |
| Landscape tool material (`EditToolRenderData.ToolMaterial`) | yes (source) | yes | exact mesh | rejected: draws only while Landscape Mode is active, and that mode sets the same field for its brushes |
| Scene view extension in the GBuffer after the base pass | partly | needs the same mask | per pixel | rejected: with Substrate the material data format is internal |
| Runtime virtual texture, material function | no | yes | texture | excluded by ED-B13 |
| Second mesh or plane | yes | — | z-fighting | excluded by ED-B10 |

## 3. Design

```mermaid
flowchart LR
    P[Provider tiles] --> R[Reprojection into route frame] --> C[Ring textures around the camera]
    L[Landscape components] -->|mask: stencil value| S[Custom depth and stencil]
    D[Scene depth] --> O[Overlay pass]
    S --> O
    C --> O
    V[Scene colour after tonemapping] --> O --> I[Viewport image]
```

Per pixel: read depth and stencil; if the pixel is not visible Landscape, keep the colour. Otherwise reconstruct the camera-relative position, convert to route metres, read the ring texture, mix with the opacity.

- **Precision:** the camera position is converted to route metres in double precision on the CPU. The shader only gets camera-relative values.
- **Unlit (ED-P05):** the image is drawn after tonemapping, so exposure, sun and shadow do not change it. At less than 100 % the lighting of the Landscape shines through.
- **Off:** no pass is registered. The mask is removed as well.

## 4. Mask without changing assets

Landscape components have the properties "Render Custom Depth" and "Stencil Value". Setting them normally does not mark the package as changed, but the values **would be saved** with the next save (measured: serialised data differ). Therefore:

1. Set both values, rebuild the render state with `RecreateRenderState_Concurrent`, and set the old values back at once. The render proxy keeps the copy, the component is unchanged.
2. Measured: same image as with the normal way, serialised component identical, package not marked.
3. When Unreal rebuilds a render state (streaming, editing), the mask is lost. The overlay checks the visible components once per frame against its list and applies the mask again. **Not tested yet.**
4. A component that already uses the custom stencil keeps its value; the overlay accepts a set of values. If one value is shared with other objects, the depth comparison is the second test.

`r.CustomDepth` must be 3 (with stencil); the project uses the default 1. ED-O10: changed for the session while the overlay is on and restored afterwards.

The functions that would change the proxy directly (`SetCustomDepthEnabled_RenderThread`) are not exported by the engine and are not used.

## 5. Probe results

Throwaway project, UE 5.9.0, D3D12, Substrate on, DBuffer on. Landscape 126 x 126 m with hills, `RouteToWorld` moved by 23 km and 17 km and rotated by 33.7 degrees, a cube above the ground, synthetic image with a position code, 1024 x 768 pixels, 566,843 compared pixels. Reference: CPU ray against the Landscape collision.

| Check | Result |
|---|---|
| position error | median 0.031 m, 99 % below 0.044 m. This is the resolution of the test (texel 0.0625 m, code step 0.031 m), not a measured limit of the method |
| largest error | 3.97 m on 0.005 % of the pixels, at silhouette edges where ray and pixel hit different surfaces |
| material with Decal Response None | same values |
| overlay off against original | **0 of 255 on every pixel** |
| opacity 50 % | mean of both images, at most 1 of 255 difference |
| cube in front of the ground | mean 0.018 of 255; only edge pixels |
| Landscape material reference | unchanged |

Images and source: [Reference/OverlayProbe](Reference/OverlayProbe/README.md).

## 6. Known limits of the technique

| Limit | Consequence |
|---|---|
| translucent objects (water, glass, fog) write no depth | the overlay paints over them. Accepted for authoring, noted in the panel |
| runs after temporal upscaling, while depth has render resolution and jitter | edges may shimmer or be one pixel off when the screen percentage is not 100. Alternative: pass before upscaling with exposure compensation. Decide by measurement |
| wireframe, unlit and buffer views, path tracing | overlay off in these views |
| Landscape grass and foliage | not masked, stays visible in front |
| other extensions after tonemapping | order by priority; documented |

## 7. Gates at the start of 006.6

Not tested in 006.1. Each needs a result before the full implementation:

1. Real editor viewport with temporal upscaling at 100 % and 50 % screen percentage, moving camera.
2. Editor lines, gizmo and selection outline stay visible above the image.
3. World Partition: proxies load and unload, mask follows within one frame.
4. Landscape with Nanite, and with visibility holes. Nanite Landscape uses its own component; if it fails, the overlay reports "not supported".
5. More than one viewport; high-resolution screenshot.
6. GPU time at 2560 x 1440 for all masked components of a loaded corridor ([PERFORMANCE_STRATEGY](PERFORMANCE_STRATEGY.md)).
7. Save all while the overlay is on: no changed Landscape package.

If gate 1 or 3 fails and cannot be solved with public interfaces, work stops and the owner gets the alternatives. The requirement is not changed on our own.

## 8. Runtime

The HSB Simulator uses its own Landscape materials. The overlay module is an editor module; no asset, level or cooked file refers to it.

## 9. Acceptance criteria of 006.6

1. Imagery from Cesium ion appears on the native Landscape.
2. No visible Cesium terrain or second surface exists in the level.
3. Collision and heights have the same hash with and without imagery.
4. Any Landscape material works unchanged, including one with Decal Response None.
5. Off gives the identical image (still camera, no temporal effects).
6. Opacity 0–100 % without steps in brightness.
7. Projection error at most 0.10 m within the corridor in the reference test.
8. Borders between imagery tiles and between rings: position step at most 0.02 m.
9. Rotated and moved anchor gives the same geographic result.
10. Position is right 50 km from the origin (large coordinates).
11. Streaming keeps the memory limits.
12. World Partition loading works without gaps longer than 0.5 s after the proxy is visible.
13. Offline, wrong token and quota: editor stays usable.
14. No token in assets, logs, reports, configuration.
15. No image data in assets, levels or package.
16. Attribution and logo are visible whenever imagery is visible.
17. Everything except imagery works without the plugin; Win64 Shipping contains no Cesium code.
