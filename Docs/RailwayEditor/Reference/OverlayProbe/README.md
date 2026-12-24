# Overlay and path probe (UE 5.9.0, 2026-12-24)

Throwaway editor module. It is **not** part of the SDK and is not compiled by it. The files are kept so that the measurement can be repeated.

| File | Content |
|---|---|
| `RenderProbe.cpp`, `Overlay.usf` | Landscape in code, overlay pass, mask, decal comparison, CPU reference by line trace |
| `PathProbe.cpp` | copy of the path check of `FGeoVectorImportService::MakeRelative` with 15 inputs; DPAPI round trip |
| `ProbeMode.h`, `ProbeMode.cpp`, `OverlayProbe.cpp` | `UEdMode` and interactive tool (compile check), module start |
| `results.txt` | all log lines of the last runs, local folders replaced |
| `0_base.png` | original, also the image with the overlay switched off (file identical) |
| `1_overlay_50.png` | overlay 50 %, coded test pattern, 8 m cells |
| `3_decal_materialA.png` | decal for comparison: also colours the cube |

## Repeat

1. New C++ project with one editor module `OverlayProbe`, loading phase `PostConfigInit`. Copy the `.cpp` and `.h` files, put `Overlay.usf` into `<Project>/Shaders`, and map that folder to `/Probe` in `StartupModule` with `AddShaderSourceDirectoryMapping`.
2. Modules: Core, CoreUObject, Engine, UnrealEd, RenderCore, RHI, Renderer, Projects, Landscape, LandscapeEditor, InputCore, ImageCore, EditorSubsystem; library `crypt32.lib`.
3. `DefaultEngine.ini`: Substrate on, `r.CustomDepth=3`, D3D12 with SM6.
4. `UnrealEditor-Cmd <Project> -ExecCmds="Automation RunTests Probe; Quit" -unattended -RenderOffscreen -log`

Results are in the log lines `RENDER`, `PATH` and `DPAPI`. The first image of a session is thrown away: it differed from all later ones.

## Output

```text
RENDER landscape pixels 569939, box pixels 8290, RHI D3D12, Substrate=1, DBuffer=1
RENDER repeatability, landscape: mean 0.000 max(sum rgb) 0 /255
RENDER package dirty after enabling mask: 0, landscape material unchanged: 1
RENDER material A 100% position error over 566843 px: median 0.0312 m, p99 0.0442 m, max 3.9688 m; coarse cell equal 99.995 %
RENDER overlay 100 % change on the box above ground: mean 0.018 max(sum rgb) 258 /255
RENDER opacity 50 % vs average of 0 and 100 %: mean 0.004 max 1 /255
RENDER overlay off vs base, landscape: mean 0.000 max(sum rgb) 0 /255
RENDER material B (Decal Response None) 100% position error over 566843 px: median 0.0312 m, p99 0.0442 m, max 3.9688 m; coarse cell equal 99.995 %
RENDER component-level mask changes the serialized component: 1
RENDER overlay 100 % without mask, landscape change: mean 0.000 max(sum rgb) 0 /255
RENDER package dirty after proxy-only mask: 0
RENDER proxy-only mask changes the serialized component: 0
RENDER proxy-only mask 100% position error over 566843 px: median 0.0312 m, p99 0.0442 m, max 3.9688 m; coarse cell equal 99.995 %
RENDER mask removed and pass off vs base, landscape: mean 0.000 max(sum rgb) 0 /255
RENDER plate 0.05 m above ground, camera 300 m | tolerance 0.001: plate painted 24.01 %, ground painted 100.00 % | tolerance 1e-06: plate painted 0.00 %, ground painted 100.00 %
RENDER plate 0.15 m above ground, camera 300 m | tolerance 0.001: plate painted 5.40 %, ground painted 100.00 % | tolerance 1e-06: plate painted 0.00 %, ground painted 100.00 %
RENDER plate 0.30 m above ground, camera 1000 m | tolerance 0.001: plate painted 100.00 %, ground painted 100.00 % | tolerance 1e-06: plate painted 0.00 %, ground painted 100.00 %
RENDER plate 0.30 m above ground, camera 2000 m | tolerance 0.001: plate painted 100.00 %, ground painted 100.00 % | tolerance 1e-06: plate painted 0.00 %, ground painted 100.00 %
RENDER decal on material B (Decal Response None), landscape: mean 0.002 max(sum rgb) 4 /255
RENDER decal on material A, landscape: mean 99.564 max(sum rgb) 457 /255
RENDER decal on the box above ground: mean 42.868 max(sum rgb) 379 /255
```

Four of twelve plate lines are shown here, all are in `results.txt`; with 1e-06 all twelve give 0.00 % and 100.00 %. The script file is the second version, with the tight depth comparison (review finding).

The position code repeats every 8 m, so errors above 4 m would appear smaller. The second code (coarse cell) repeats every 64 m along each axis and agrees on 99.995 % of the pixels.
