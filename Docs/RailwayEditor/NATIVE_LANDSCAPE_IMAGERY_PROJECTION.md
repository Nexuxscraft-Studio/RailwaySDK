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

Per pixel: read depth and stencil; if the pixel is not visible Landscape, keep the colour. Custom depth contains only the Landscape, so the stencil value is also present behind track or buildings. **The comparison of both depths is the occlusion test and must be tight:** relative tolerance 1e-6 on device depth, not 0.1 % (§5). Otherwise reconstruct the camera-relative position, convert to route metres, read the ring texture, mix with the opacity.

- **Precision:** the camera position is converted to route metres in double precision on the CPU. The shader only gets camera-relative values.
- **Unlit (ED-P05):** the image is drawn after tonemapping, so exposure, sun and shadow do not change it. At less than 100 % the lighting of the Landscape shines through.
- **Off:** no pass is registered. The mask is removed as well.
- **Views:** only perspective and orthographic level viewports. Not in PIE, scene captures, thumbnails.

## 4. Mask without changing assets

Landscape components have the properties "Render Custom Depth" and "Stencil Value". Setting them normally does not mark the package as changed, but the values **would be saved** with the next save (measured: serialised data differ). Therefore:

1. Set both values, rebuild the render state with `RecreateRenderState_Concurrent`, and set the old values back at once. The render proxy keeps the copy, the component is unchanged.
2. Measured: same image as with the normal way, serialised component identical, package not marked.
3. When Unreal rebuilds a render state (streaming, editing), the mask is lost. The overlay checks each loaded component once per frame through its current proxy (`ShouldRenderCustomDepth()` and stencil value) and applies the mask again. A list of pointers is not enough, because a proxy can be rebuilt at the same address, and the proxy can be missing while shaders compile. **Not tested yet.**
4. A component that already uses the custom stencil keeps its value; the overlay accepts a set of values and respects the write mask. Objects that share a value and lie in front would be painted; the panel names such a conflict.

`r.CustomDepth` must be 3 (with stencil); the project uses the default 1. Changing it at runtime makes the engine register **all components again** (`SceneUtils.cpp`, source), which can take long in a large level and removes masks. So it must not be switched with every on/off. ED-O10: permanent setting in the project, or one switch per session before the first mask.

The functions that would change the proxy directly (`SetCustomDepthEnabled_RenderThread`) are not exported by the engine and are not used.

## 5. Probe results

Throwaway project, UE 5.9.0, D3D12, Substrate on, DBuffer on. Landscape 126 x 126 m with hills, `RouteToWorld` moved by 23 km and 17 km and rotated by 33.7 degrees, a cube above the ground, synthetic image with a position code, 1024 x 768 pixels, 566,843 compared pixels. Reference: CPU ray against the Landscape collision.

Conditions: image from a **scene capture**, no anti-aliasing, no global illumination and reflections, Landscape fixed to LOD 0, two opaque materials with one colour. So the results prove the principle, not every material or the editor viewport.

| Check | Result |
|---|---|
| position error | median 0.031 m, 99 % below 0.044 m. This is the resolution of the test (texel 0.0625 m, code step 0.031 m), not a measured limit of the method |
| largest error | not determined: the fine code repeats every 8 m (largest value seen 3.97 m). On 0.005 % of the pixels the coarse code (8 m cells) differs; the cause was not examined |
| material with Decal Response None | same values |
| opacity 0 against original; mask removed and pass off against original | **0 of 255 on every Landscape pixel**, both |
| flat plate 0.05, 0.15 and 0.30 m above the ground, camera 100 to 2000 m above | tolerance 0.1 %: plate **fully painted from 1000 m**, partly from 300 m. Tolerance 1e-6: plate never painted, ground 100 % painted |
| opacity 50 % | mean of both images, at most 1 of 255 difference |
| cube in front of the ground | mean 0.018 of 255; single pixels change strongly (largest sum of the three channels 258). Cause not examined |
| Landscape material reference | unchanged |

Images and source: [Reference/OverlayProbe](Reference/OverlayProbe/README.md).

## 6. Known limits of the technique

| Limit | Consequence |
|---|---|
| translucent objects (water, glass, fog) write no depth | the overlay paints over them. Accepted for authoring, noted in the panel |
| runs after temporal anti-aliasing, while depth and stencil still have the jitter of the frame. **This also happens at 100 % screen percentage.** With other percentages the depth has another size and needs an own mapping | edges can shimmer. Options: stable depth like the engine does for the selection outline (`PostProcessSelectionOutline.cpp`), or a pass before upscaling with exposure compensation. Decide by measurement; the probe shader does not solve this |
| wireframe, unlit and buffer views, path tracing | overlay off in these views |
| Landscape grass and foliage | not masked, stays visible in front |
| HLOD meshes of the Landscape are other components | no image on them; distant ground shows its own material |
| other extensions after tonemapping | order by priority; documented |

## 7. Gates at the start of 006.6

Not tested in 006.1. Each needs a result before the full implementation. Gates 1, 3 and 4 and the Cesium compile test are required by the owner (ED-B16):

1. Real editor viewport with temporal anti-aliasing at 100 % and 50 % screen percentage, moving camera. Includes objects of 0.05, 0.15 and 0.30 m height at 0.1 to 2 km, seen flat and from above.
2. Editor lines, gizmo and selection outline stay visible above the image.
3. World Partition: proxies load and unload, mask follows within one frame.
4. Landscape with Nanite, and with visibility holes. Nanite Landscape uses its own component; if it fails, the overlay reports "not supported" and the owner decides.
5. More than one viewport; high-resolution screenshot.
6. GPU time at 2560 x 1440 for all masked components of a loaded corridor ([PERFORMANCE_STRATEGY](PERFORMANCE_STRATEGY.md)).
7. Save all while the overlay is on: no changed Landscape package.
8. Materials with masks, world position offset and pixel depth offset; LOD changes of the Landscape.
9. Time for changing `r.CustomDepth` in a large level, and restoring the old value.

If gate 1, 3 or 4 fails and cannot be solved with public interfaces, work stops and the owner gets the alternatives. The requirement is not changed on our own.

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
