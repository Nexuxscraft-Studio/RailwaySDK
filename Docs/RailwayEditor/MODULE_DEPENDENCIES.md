# RailwayEditor — modules and dependencies

Status: module split approved in principle (ED-O05); name of the Cesium plugin open (ED-O06). `RailwayEditor` exists since 006.2 and so far depends only on RailwayDefinitions and RailwayGeo; the other arrows of §2 are added when they are needed.

## 1. New modules

| Module | Type, loading phase | Content |
|---|---|---|
| `RailwayEditor` | Editor, Default | workspace, wizard, Railway Mode, tools, edit operations, validation center |
| `RailwayEditorImagery` | Editor, PostConfigInit | provider interface, reprojection, tile scheduler, overlay renderer. A separate module because global shaders must be registered before the default phase, and because a consumer may leave it out. It registers its panel through the extension interface of RailwayEditor, so RailwayEditor does not know it. The shader part must not need RailwayEditor at load time |
| `RailwayCesiumImagery` in the separate plugin `RailwayCesium` | Editor, Default | adapter for Cesium ion. The only place with Cesium code |

Edit operations live in the engine-free folder `RailwayEditor/Public/EditCore`. They may move into RailwayTrack when Build 008 or 009 needs them at runtime; that is a separate decision.

## 2. Diagram

```mermaid
flowchart LR
    REI[RailwayEditorImagery] --> RE[RailwayEditor]
    RE --> GE[RailwayGeoEditor]
    RE --> RRE[RailwayRenderingEditor]
    RE --> RR[RailwayRendering]
    RE --> RT[RailwayTrack]
    RE --> RG[RailwayGeo]
    REI --> RG
    RC[RailwayCesium plugin] -.optional.-> REI
    RC -.-> CN[cesium-native]
    GE --> GI[RailwayGeoImport] --> RG
    GE --> RG --> RD[RailwayDefinitions] --> CO[RailwayCore]
    RRE --> RR --> RT --> CO
    RR --> RD
    RT --> RD
```

Solid lines are module dependencies, dashed lines are optional. The existing part was read from the `Build.cs` files.

## 3. Rules and how they are checked

| Rule | Check |
|---|---|
| No runtime module depends on an editor module. RailwayRendering links `UnrealEd` for editor automation only, inside an editor condition | Win64 Shipping build of the host in every sub-build |
| RailwayCore, Definitions, Track, Rendering and Geo contain no Cesium reference | text search (a small script, new in 006.6) and a build without the `RailwayCesium` plugin |
| RailwayEditor does not depend on `RailwayCesium`; providers register themselves | the editor starts and all non-imagery tests pass without the plugin |
| No dependency on RailwayMap | `Build.cs` review |
| No cycle | UnrealBuildTool reports cycles as errors |
| RailwayTrack, Rendering and Physics never depend on RailwayGeo (GEO-D04) | `Build.cs` review |

The `RailwaySDK.uplugin` must not list `RailwayCesium` or Cesium, not even as optional: an optional entry would still show a missing-plugin hint to every consumer.

## 4. Engine modules needed

`UnrealEd`, `EditorFramework`, `EditorSubsystem`, `InteractiveToolsFramework`, `ToolMenus`, `Slate`, `SlateCore`, `PropertyEditor`, `LevelEditor`, `WorkspaceMenuStructure`, `DesktopPlatform`; for imagery `RenderCore`, `RHI`, `Renderer`, `Landscape`, `HTTP`, `ImageWrapper`. A probe module with `UEdMode`, an interactive tool with hover and click behaviour, a scene view extension and a global shader compiled and linked on UE 5.9 (measured). `EditorInteractiveToolsFramework` is experimental in 5.9 and is not needed.

## 5. Shipping

`Editor` modules are not part of a game target, so none of the new code reaches the HSB Simulator. The overlay adds no property to any asset or actor that is cooked. The track host actor ([TRACK_PERSISTENCE §4](TRACK_PERSISTENCE.md)) and the geometry asset are runtime classes and belong to RailwayRendering and RailwayTrack.
