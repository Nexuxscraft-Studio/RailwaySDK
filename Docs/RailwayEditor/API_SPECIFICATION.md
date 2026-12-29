# RailwayEditor — API specification

Status: proposed contracts. Names can change in the sub-build that implements them; the responsibilities should not. Existing functions are marked **exists**.

Implemented in 006.2 (headers in `RailwayEditor/Public` are authoritative): §1 issue, §2 route context, §4 areas, tools and validators. Differences from the sketches below:

- A tool either has `Builder` with `Command` (viewport tool) or `Execute` (runs once). `Panel`, wizard pages and reference sources are added with their first user (006.6).
- `CanRun` gets a pointer that is null while no route is open. Without `CanRun` a tool needs a route that can be edited.
- Selection items are a kind and a stable ID. The task queue follows with the first long task (006.5); the wizard runs one short step per frame.
- `Station` of an issue follows with the tracks (006.7).
- The engine starts a viewport tool with the next viewport tick, and it ends tools with **Accept**, not Cancel, when the level is saved or the game starts. The track tools drop an unfinished input there, and the mode no longer ends tools when a level is saved.

Implemented in 006.7 (headers are authoritative). It replaces the sketch of the edit operations in §3 where they differ; values, split, join and reverse follow in 006.8:

| Interface | Content |
|---|---|
| `RailwayTrack/TrackUnreal/RailwayTrackGeometryDefinition.h` | asset with tracks, sections, connections; 18th primary asset type, schema 1 |
| `RailwayTrackConversion.h` | `FromDesc`, the reverse of `ToDesc` |
| `RailwayRendering/RenderUnreal/RailwayTrackActor.h` | shows one track of an asset, in the editor and in the game |
| `RailwayRendering/RailwayVisualCompiler.h` | `FitsTrackVisual`: does a construction fit a gauge |
| `RailwayTrack/TrackCore/TrackAlignmentBuilder.h` | `EvaluateElementEnd`: end pose of one element |
| `RailwayEditor/EditCore/TrackPlacement.h` | engine-free: `MakePlan`, `MakeProfile`, `MakeCant`, `MakeParallel`, `ToDesc`, `Append`, `Extract`, `Compare` |
| `RailwayEditor/RailwayTrackEditing.h` | editor subsystem: tracks of the open route, search, `Commit`, `Connect`, `Delete`, `CreateSection`, `SetName`, `SetVisual`, `Validate` |

No existing public function was removed or changed.

## 1. Results

```cpp
enum class ERailwayIssueSeverity : uint8 { Info, Warning, Error };

struct FRailwayEditorIssue
{
    ERailwayIssueSeverity Severity;
    FName Code;                 // stable, for tests and documentation
    FText What;                 // what is wrong
    FText Fix;                  // what the user can do
    FSoftObjectPath Asset;      // optional target
    TOptional<FVector> World;   // optional place, cm
    TOptional<double> Station;  // optional, m
    FName Track;                // since 006.10, optional: Go to selects this track
};

template <class T> struct TRailwayEditorResult { TOptional<T> Value; TArray<FRailwayEditorIssue> Issues; };
```

Existing services return report strings. RailwayEditor wraps them; the geodata check of 006.4 reports structured problems (`FRailwayGeodataProblem`) with stable codes. Tokens and absolute paths never enter an issue.

## 2. Route context

```cpp
UCLASS() class URailwayEditorSubsystem : public UEditorSubsystem
{
    bool OpenRoute(URailwayRouteDefinition&, FText& Error);
    const FRailwayRouteContext* Context() const;   // route, geo, terrain, anchor, geometry assets, frame
    FRailwaySelection& Selection();                 // alignment id, element ids, station range, terrain tiles
    FRailwayTaskQueue& Tasks();                     // one writer at a time, progress, cancel
    FOnRailwayContextChanged OnChanged;
};
```

The frame comes from `URailwayGeoSubsystem::GetRouteFrame` and `GetRouteToWorld` (**exists**). Map change, PIE start and editor shutdown cancel tasks and clear previews.

## 3. Edit operations (`EditCore`, engine-free)

```cpp
struct FStationMap { std::string FromSegment, ToSegment; double From0, From1, To0, To1; };  // To1 < To0: reversed
struct FEditedAlignment { Track::FTrackAlignmentDesc Desc; Track::FTrackBuildReport Report;
                          std::shared_ptr<const Track::FTrackAlignment> Built; };
struct FAlignmentEdit { std::vector<FEditedAlignment> Results; std::vector<std::string> RemovedSegments;
                        std::vector<FStationMap> Map; std::string Refusal; };   // 0, 1 or 2 results
using FNewId = std::function<Track::FTrackElementId()>;                       // injected, fixed in tests

FAlignmentEdit AppendElement (const Desc&, EEnd, const FHorizontalElementDesc&);
FAlignmentEdit SplitElement  (const Desc&, FStation, const FNewId&);
FAlignmentEdit SplitAlignment(const Desc&, FStation, const FNewId&);
FAlignmentEdit Join          (const Desc& A, EEnd, const Desc& B, EEnd);
FAlignmentEdit Reverse       (const Desc&);
FAlignmentEdit SetGauge      (const Desc&, const FTrackGaugeDesc&);
FAlignmentEdit RemoveElements(const Desc&, span<const FTrackElementId>);
FAlignmentEdit SetElementValues(const Desc&, FTrackElementId, const FElementValues&);
std::vector<FConnection> Connect(const FEndPose& A, const FEndPose& B, const FConnectOptions&, std::vector<FConnectRefusal>&);
```

- `Built` is set only when `FTrackAlignmentBuilder::Build` (**exists**) reports no error.
- `FStationMap` lists old and new station intervals with segment and direction, so that later markers can be moved (risk K-05 of RailwayTrack).
- `RailwayTrackConversion.h` has `ToDesc` (**exists**); the reverse `FromDesc` exists since 006.7.
- Element IDs stay when an element only changes its values. An element split keeps the ID on the first part and creates a new ID for the second. A track split keeps the segment ID on the first track; Join keeps the ID of the first track and reports the other as removed. Element IDs are unique in the whole route: copying an asset or joining a copy creates new ones, because the builder only checks one alignment.

## 4. Tools

```cpp
struct FRailwayToolDescriptor
{
    FName Id; FText Name; FText Tooltip; FSlateIcon Icon; FName Area; int32 Order;
    TFunction<UInteractiveToolBuilder*(UObject* Outer)> Builder;     // or
    TFunction<TSharedRef<SWidget>(FRailwayRouteContext&)> Panel;
    TFunction<bool(const FRailwayRouteContext&, FText& WhyNot)> CanRun;
    TSharedPtr<FUICommandInfo> Command;      // needed for UEdMode::RegisterTool and own shortcuts
    bool bInMenu = false;                    // since 006.10: in the menu of its area instead of a button in the bar
    bool bHideWhenOff = false;               // since 006.10: only shown while CanRun allows it
};
struct FRailwayExtensionHandle { FName Owner; uint32 Id; };
class IRailwayEditorExtensions   // module interface of RailwayEditor
{
    FRailwayExtensionHandle RegisterArea(FName Owner, FName Id, FText Name, int32 Order);
    FRailwayExtensionHandle RegisterTool(FName Owner, const FRailwayToolDescriptor&);
    FRailwayExtensionHandle RegisterValidator(FName Owner, FName Id, TFunction<void(FRailwayRouteContext&, TArray<FRailwayEditorIssue>&)>);
    FRailwayExtensionHandle RegisterWizardPage(FName Owner, const FRailwayWizardPage&);   // page F comes from the imagery module
    FRailwayExtensionHandle RegisterReferenceSource(FName Owner, TSharedRef<IRailwayReferenceSource>);
    void Unregister(FRailwayExtensionHandle); void UnregisterOwner(FName Owner);
    FSimpleMulticastDelegate OnChanged;
};
```

RailwayMarkers, Turnouts and later modules add their editor parts here. `IRailwayReferenceSource` states name, visible or not, tracing use, licence and attribution of a picture or line that the user can draw from. An area without tools is hidden. A disabled tool shows its `WhyNot` text. Registration works at any time; an open mode rebuilds its toolbar. A module calls `UnregisterOwner` in `ShutdownModule`; a running tool of this owner is cancelled first, so no function of an unloaded module stays.

## 5. Services used

| Need | Service |
|---|---|
| Create route assets | `IGeoAssetWriter::CreateRouteSet` (**exists**) |
| Import a reference line | `FGeoVectorImportService::Probe/Import` (**exists**) |
| Tiles, coverage, estimate, generation | `FRailwayTerrainCorridorService` (**exists**) |
| CRS search and origin check | `SuggestCrs`, `ListCrs`, `CrsPresets`, `MakeCrsReference`, `ValidateOrigin` in `CrsCatalog.h` of RailwayGeoImport (**exists** since 006.3) |
| Check files, plan, coverage and estimate without assets and level | `FRailwayGeodataCheck` in `GeodataImport.h` of RailwayGeoEditor (**exists** since 006.4). It replaces the planned `ProbeElevationFolder` and `FRailwayTerrainPreflight` |
| Assets from checked geodata, new or existing route | `FRailwayGeodataImport`, `FRailwayGeodataUpdate` (**exist** since 006.4) |
| Checked geodata for the terrain generation | `FRailwayGeodataImport::MakeCorridorRequest` (**exists** since 006.4, for 006.5; [handover](GEODATA_WORKFLOW.md)) |
| Terrain with check, consent, progress, stop, rollback and status | `FRailwayTerrainBuild` in `GeoTerrainBuild.h` of RailwayGeoEditor (**exists** since 006.5). One instance is one run; the owner calls `Step()` once per frame |
| Light and sky | `RailwayEnvironment` (**exists** since 006.5, private to RailwayEditor) |
| New actors without the current data layer | `FRailwayPlainActorScope` in `GeoLandscapeGenerator.h` (**exists** since 006.5) |
| Height at one point from source files | `SampleSourceHeight` (planned) |
| Data root for a folder | `FRailwayDataRoots::Find/FindOrAdd` (**exists** since 006.4). The caller shows the folder and asks |
| Place, author, default gauge | `Region`, `Author`, `DefaultGaugeMeters` in `URailwayRouteDefinition`, schema 2 (**exists** since 006.3). 0 m: not set. Track tools take it as the start value of a new track and must also work without it |
| Level of a route | `Level`, a soft reference to the `UWorld`, in `URailwayRouteDefinition`, schema 3 (**exists** since 006.5). Empty in older assets until the user assigns it. `URailwayEditorSubsystem::OpenRouteWithLevel`, `AssignOpenLevel`, `CanAssignOpenLevel`, `LevelOf` and `FindLevels` work with it. A cook that includes the route follows this reference to its level |
| Level and anchor, journal, undo | `FRailwayRouteCreation` (**exists** since 006.3, private to RailwayEditor). It replaces the planned `FRailwayLevelService`, because level, anchor and journal belong to one run |

## 6. Imagery

```cpp
struct FRailwayImageryTileKey { int32 Z, X, Y; };          // XYZ, row 0 = north
struct FRailwayImageryTile { FRailwayImageryTileKey Key; int32 Width, Height; TArray64<FColor> Pixels; FString Attribution; };
enum class ERailwayTracingUse : uint8 { Unknown, Allowed, Forbidden };

class IRailwayImageryProvider
{
public:
    virtual FRailwayImageryInfo Info() const = 0;           // name, projection, levels, tile size, attribution, logo, tracing use
    virtual void Connect(TFunction<void(ERailwayImageryState, FText)>) = 0;
    virtual FRailwayImageryRequest Request(const FRailwayImageryTileKey&, float Priority,
        TFunction<void(TSharedPtr<FRailwayImageryTile>, ERailwayImageryError)>) = 0;
    virtual void Cancel(FRailwayImageryRequest) = 0;
};

class IRailwayImageryOverlay
{
    void SetProvider(TSharedPtr<IRailwayImageryProvider>);
    void SetVisible(bool); void SetOpacity(float);          // 0..1
    void SetBudget(const FRailwayImageryBudget&);
    FRailwayImageryStatus Status() const;                   // loading, tiles, memory, last error, attribution
};
```

Providers register by name with `RailwayEditorImagery`. Callbacks arrive on the game thread. `Unknown` and `Forbidden` tracing use blocks the track tools' "trace" hint and shows a warning, see [IMAGERY_LICENSING](IMAGERY_LICENSING.md). No interface carries a token; the plugin reads it from its own store.

## 7. Compatibility

These are editor interfaces: no promise of binary stability before 006.10. No Blueprint interface is planned in Build 006 (brief §22).
