# RailwayEditor — API specification

Status: proposed contracts. Names can change in the sub-build that implements them; the responsibilities should not. Existing functions are marked **exists**.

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
};

template <class T> struct TRailwayEditorResult { TOptional<T> Value; TArray<FRailwayEditorIssue> Issues; };
```

Existing services return report strings. RailwayEditor wraps them; structured issues are added to the corridor service in 006.4. Tokens and absolute paths never enter an issue.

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
struct FAlignmentEdit { Track::FTrackAlignmentDesc Desc; Track::FTrackBuildReport Report;
                        std::shared_ptr<const Track::FTrackAlignment> Built; std::vector<FStationMap> Map; };

FAlignmentEdit AppendElement (const Desc&, EEnd, const FHorizontalElementDesc&);
FAlignmentEdit SplitAlignment(const Desc&, FStation, Desc& OutSecond);
FAlignmentEdit RemoveElements(const Desc&, span<const FTrackElementId>);
FAlignmentEdit SetElementValues(const Desc&, FTrackElementId, const FElementValues&);
std::vector<FConnection> Connect(const FEndPose& A, const FEndPose& B, const FConnectOptions&, std::vector<FConnectRefusal>&);
```

- `Built` is set only when `FTrackAlignmentBuilder::Build` (**exists**) reports no error.
- `FStationMap` lists old and new station intervals, so that later markers can be moved (risk K-05 of RailwayTrack).
- `RailwayTrackConversion.h` has `ToDesc` (**exists**); the reverse `FromDesc` is missing and is added in 006.7.
- Element IDs stay when an element only changes its values. A split keeps the ID on the first part and creates a new ID for the second.

## 4. Tools

```cpp
struct FRailwayToolDescriptor
{
    FName Id; FText Name; FText Tooltip; FSlateIcon Icon; FName Area; int32 Order;
    TFunction<UInteractiveToolBuilder*(UObject* Outer)> Builder;     // or
    TFunction<TSharedRef<SWidget>(FRailwayRouteContext&)> Panel;
    TFunction<bool(const FRailwayRouteContext&, FText& WhyNot)> CanRun;
};
class IRailwayEditorExtensions   // module interface of RailwayEditor
{
    void RegisterArea(FName Id, FText Name, int32 Order);
    void RegisterTool(const FRailwayToolDescriptor&);
    void RegisterValidator(FName Id, TFunction<void(FRailwayRouteContext&, TArray<FRailwayEditorIssue>&)>);
    void Unregister(FName Id);
};
```

RailwayMarkers, Turnouts and later modules add their editor parts here. An area without tools is hidden. A disabled tool shows its `WhyNot` text.

## 5. Services used

| Need | Service |
|---|---|
| Create route assets | `IGeoAssetWriter::CreateRouteSet` (**exists**) |
| Import a reference line | `FGeoVectorImportService::Probe/Import` (**exists**) |
| Tiles, coverage, estimate, generation | `FRailwayTerrainCorridorService` (**exists**) |
| CRS search and origin check | `SuggestCrs`, `ListCrs`, `ValidateOrigin` (new in RailwayGeoImport, 006.3) |
| Index a folder without a manifest | `ProbeElevationFolder` (new in RailwayGeoEditor, 006.4) |
| Height at one point from source files | `SampleSourceHeight` (new, 006.4) |
| Data root for a folder | `FRailwayDataRoots::FindOrAdd(Folder, Consent)` (moved out of the corridor window, 006.4) |
| Level and anchor | `FRailwayLevelService::CreateOrOpen`, `PlaceAnchor` (new in RailwayEditor, 006.3) |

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
