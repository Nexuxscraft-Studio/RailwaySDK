# RailwayRendering — C++ API specification

Build 004.1 specification, merged in PR #18. See [004.2 implementation scope](BUILD004_02_VALIDATION.md). Signatures are the intended public contract for Codex in 004.2–004.10. Small local adjustments (parameter order, helper names) are allowed and must be recorded in the sub-build's implementation notes. Anything that changes ownership, threading, units or module boundaries needs owner approval.

## 1. Module and folders (RR-D11)

```
Plugins/RailwaySDK/Source/RailwayRendering/            Runtime module "RailwayRendering"
    RailwayRendering.Build.cs
    Public/RenderGeometry/      engine-independent: C++20 std + RailwayTrack TrackCore headers only
        RenderTypes.h  RenderStatus.h  RailProfile.h  CrossSection.h  Sampling.h
        Chunking.h  MeshBuffers.h  Extrusion.h  Placement.h  RenderHash.h  ProfileImport.h
    Public/RenderUnreal/        Unreal adapter
        RailwayRenderingModule.h  RailwayTrackRenderComponent.h  RailwayTrackPreviewActor.h
        RailwayRenderMeshBuilder.h  RailwayVisualCompiler.h  RailwayPreviewPresets.h
    Private/RenderGeometry/  Private/RenderUnreal/  Private/Tests/
Plugins/RailwaySDK/Source/RailwayRenderingEditor/       Editor module (from 004.3): validators, import actions, later bake tools
```

`RailwayRendering.Build.cs`: `FPSemantics = FPSemanticsMode.Precise` (as RailwayTrack), public deps `Core, CoreUObject, Engine, RailwayTrack, RailwayDefinitions` (public headers expose `FRailwayAlignmentData` and visual definition types), private deps `RailwayCore, MeshDescription, StaticMeshDescription`. RailwayRenderingEditor adds `UnrealEd, DataValidation` privately. Runtime modules never depend on RailwayRenderingEditor. `RailwaySDK.uplugin` gains `RailwayRendering` (Runtime) and later `RailwayRenderingEditor` (Editor).

Dependency graph (acyclic):

```
RailwayCore ← RailwayDefinitions ← RailwayTrack ← RailwayRendering ← RailwayRenderingEditor
     ↑______________________________________________|   (RailwayRendering also uses RailwayCore, RailwayDefinitions)
RailwayEditor (Build 005) → RailwayRendering public API;  RailwayPhysics → RailwayTrack only (never RailwayRendering)
```

The `RenderGeometry/` boundary is enforced like TrackCore: a standalone MSVC compile of all `RenderGeometry` sources and tests without UE headers, plus a token scan (`Scripts/Test-RenderCore.ps1`, 004.2).

Namespace: `Railway::Rendering` (core), `Railway::Rendering::Unreal` (adapter free functions). UObject classes use the `URailway`/`ARailway` prefixes.

## 2. Core types (`RenderTypes.h`, `RenderStatus.h`)

```cpp
namespace Railway::Rendering {
using Track::FStation; using Track::FTrackDistance; using Track::FTrackVec3; using Track::FTrackBasis;

enum class ERenderStatus : std::uint8_t {
    Ok, InvalidInput, TrackQueryFailed, ProfileInvalid, BudgetExceeded, Cancelled,
    RailMeshInvalid                       // 004.4: mesh rail failed conversion data checks or compile
};
enum class ERenderIssueSeverity : std::uint8_t { Info, Warning, Error };
enum class ERenderIssueCode : std::uint16_t {
    TooFewVertices, NonFinite, DegenerateEdge, NotCounterClockwise, SelfIntersection,
    NoGaugeFaceAtMeasurementDepth, OriginNotOnOutline, LodDeviationExceeded, RailWidthMismatch,
    GaugeSourceMismatch, ToleranceNotMet, VertexBudgetExceeded, InstanceBudgetExceeded,
    TrackStatus, InvalidSettings, SyntheticData, UnsupportedFormatVersion, ParseError,
    // Build 004.4 extension (appended; existing values keep their numbers):
    RailMeshMissing, RailMeshNotConverted, CompiledDataInvalid, RailMeshOutOfDate, SourceMeshUnavailable,
    InvalidAxisMapping, InvalidScale, MaterialSlotInvalid, RailMeshMaterialKeyUnknown, LodSourceInvalid,
    SegmentLengthInvalid, SegmentLengthMismatch, VertexOutsideSegment,
    SeamPositionMismatch, SeamNormalOrUvMismatch, SeamUvSpanNotInteger, SeamMaterialMismatch, FaceInSeamPlane,
    DegenerateTriangle, WindingNormalMismatch, SourceMeshTooDense, ReferencePointNotOnSurface,
    RunningSurfaceMismatch, SegmentStretchExceeded, InvertedDeformation, DeformationNearSingular,
    ExcessiveLongitudinalStretch, CapUnavailable, PossibleDiscreteFeatures, TangentsComputed,
    ExtraChannelsDropped, HiResSourceIgnored, SyntheticNameMismatch
};
struct FRenderIssue { ERenderIssueSeverity Severity; ERenderIssueCode Code; double Station; double Value, Limit; std::string Field; };
struct FRenderReport { std::vector<FRenderIssue> Issues; bool HasErrors() const; };
}
```

No exceptions. Functions return `ERenderStatus` and append to a caller-owned `FRenderReport`. `TrackStatus` issues carry the failing `Track::ETrackStatus` in `Value`. Errors prevent output; warnings do not.

## 3. Core functions

### 3.1 Profiles and cross-sections (`RailProfile.h`, `CrossSection.h`, `ProfileImport.h`)

```cpp
struct FGaugeParams { double Gauge = 0, MeasurementDepth = 0, CantReferenceWidth = 0; };   // m

// Recovers G, e, d_G from public FTrackAlignment queries (MATHEMATICS §2.4). Ok or TrackQueryFailed.
ERenderStatus DeriveGaugeParams(const Track::FTrackAlignment&, FGaugeParams& Out, FStation At = FStation(0));

struct FRingEntry { std::uint16_t ProfileVertex; double W, Z; double NU, NV; double DU, DV; double Perimeter; std::uint8_t Region; EAnchor Anchor; };
struct FRingStrip { std::uint16_t Out, In; std::uint8_t Region; };      // ring entry indices of one edge
struct FCompiledSection {                                               // one LOD of one rail side-independent section
    std::vector<FRingEntry> Ring; std::vector<FRingStrip> Strips;
    std::vector<std::array<std::uint16_t,3>> CapTriangles;             // CCW in (u, v); empty for open sections
    bool bClosed = true; double Perimeter = 0; double MaxRadius = 0;    // r_max for sampling
};
struct FCompiledRail { std::vector<FCompiledSection> Lods; double OriginLateral = 0 /*w0*/; double SeatDepth = 0 /*H_seat*/;
                       double FootCentreLateral = 0; };
ERenderStatus CompileRailProfile(const FRailProfileDesc&, const FRailInstallDesc&, const FGaugeParams&,
                                 const std::vector<double>& LodChordTolerance, FCompiledRail& Out, FRenderReport&);
ERenderStatus CompileTrackbed(const FTrackbedSectionDesc&, double SeatDepth, double SleeperHeight,
                              FCompiledSection& Out, FRenderReport&);
ERenderStatus ParseRailProfileCsv(std::string_view Text, FRailProfileDesc& Out, FRenderReport&);
ERenderStatus ParseRailProfileJson(std::string_view Text, FRailProfileDesc& Out, FRenderReport&);
```

`FCompiledSection` stores right-rail (authored) coordinates. Mirroring for the left rail is applied by the extruder (MATHEMATICS §2.4 step 4, §5.4). JSON parsing uses a minimal internal parser in core (no third-party dependency); the adapter may alternatively use UE's `FJsonSerializer` in the editor module and fill the same descriptor.

### 3.1a Rail meshes (`RailMesh.h`, `RailMeshDeform.h`, Build 004.4 extension, RR-O19)

Proposed; signatures may be refined by Codex without changing semantics. Mathematics: CUSTOM_RAIL_MESH_DEFORMATION.md.

```cpp
enum class ERailMeshRepeat : std::uint8_t { ExactClip, StretchToFit };
enum class ERailMeshUv : std::uint8_t { Imported, TrackDistance };
enum class ERailMeshNormals : std::uint8_t { Jacobian, FrameRotation };
struct FRailMeshSection { std::uint32_t FirstIndex = 0, IndexCount = 0; std::uint16_t Slot = 0; };
struct FRailMeshLodDesc {                         // converted segment, (ξ, u, v) metres, right rail, proper orientation
    std::vector<std::array<float,3>> Positions, Normals;
    std::vector<std::array<float,4>> TangentsAndSigns;   // xyz tangent, w binormal sign
    std::vector<std::vector<std::array<float,2>>> Uvs;   // 1..3 channels → buffer UV0, UV1, UV3
    std::vector<std::uint8_t> SeamFlags;                 // 0 interior, 1 start loop, 2 end loop (boundary rule by flag)
    std::vector<std::array<std::uint8_t,4>> Colors;      // empty or one per vertex, linear RGBA8
    std::vector<std::uint32_t> Indices; std::vector<FRailMeshSection> Sections;
};
struct FRailMeshDesc {
    std::string Id; std::vector<FRailMeshLodDesc> Lods;
    double SegmentLength = 0;   // (double)float32(end-loop ξ), CUSTOM_RAIL_MESH_DEFORMATION §3.2
    ERailMeshRepeat Repeat = ERailMeshRepeat::ExactClip; double PhaseOffset = 0, MaxStretch = 0.05;
    ERailMeshUv UvMode = ERailMeshUv::Imported; double TrackDistanceTile = 1; std::int32_t UvSpanTiles = 1;
    ERailMeshNormals NormalMode = ERailMeshNormals::Jacobian;
    bool bGaugeExplicit = false; double GaugeSlice = 0.5, GaugeFaceLateral = 0;
    double MinStretch = 0.5, MaxStretchRatio = 1.5;
    std::vector<float> SourceSlices;                     // distinct ξ values (snapping)
    std::uint64_t SourceHash = 0;
};
struct FCompiledRailMesh {                          // immutable, shared by workers
    FRailMeshDesc Mesh;                             // validated copy, un-inclined (β is applied by the deformation map)
    double OriginLateral = 0 /*w0*/, SeatDepth = 0 /*H_seat*/, FootCentreLateral = 0;
    std::array<double,2> InclinedBoxMin{}, InclinedBoxMax{};   // (u', v') bounding box after inclination
    double Inclination = 0;
};
ERenderStatus CompileRailMesh(const FRailMeshDesc&, const FRailInstallDesc&, const FGaugeParams&,
                              FCompiledRailMesh& Out, FRenderReport&);
// Segment grid for one visual range (d range in metres); evaluated once per range, never per chunk.
struct FRailMeshRepeatPlan { double Anchor = 0, EffectiveLength = 0, Lambda = 1; std::int64_t First = 0, Last = 0;
                             double Boundary(std::int64_t K) const; };
ERenderStatus PlanRailMeshRepeat(const FCompiledRailMesh&, double D0, double D1, FRailMeshRepeatPlan& Out, FRenderReport&);
```

The extruder dispatch in `BuildChunkMesh` calls an internal `DeformRailMeshChunk(alignment, compiled, plan, chunk, stations, side, buffers, report)` for each rail side. The mesh path needs, beyond frames, `EvaluateFrameRates` (ω) and `DistanceToStation`/`StationToDistance`. `IFrameSource` (§7) has neither, so in Build 004 the mesh path uses `FTrackAlignment` directly and bypasses `IFrameSource`; Build 007 extends `IFrameSource` with rates and the distance inverse before mesh rails can run on turnout curves. `CompileRailMesh` validates the descriptor again (the editor conversion is not trusted blindly: counts, finiteness, index range, seam loops, segment extent). The RailwayDefinitions asset ↔ descriptor conversion lives in the adapter (`RailwayVisualCompiler`), as for profiles.

### 3.2 Compiled visual snapshot

```cpp
struct FCompiledTrackVisual {                    // immutable after construction, shared across workers
    FGaugeParams Gauge;
    std::optional<FCompiledRail> Rail;           // empty → no rails (procedural profile)
    std::optional<FCompiledRailMesh> RailMesh;   // 004.4: at most one of Rail / RailMesh is set (CompileTrackVisual
                                                 // invariant, tested); two optionals keep 004.3 code compiling
    std::optional<FCompiledSection> Trackbed;    // empty → no trackbed
    std::optional<FSleeperLayoutDesc> Sleepers;  // empty → no sleepers
    std::vector<FFastenerDesc> Fasteners;
    FRenderSettings Settings;                    // core settings, §3.2a
    std::uint64_t ContentHash = 0;               // hash of all fields above (RenderHash.h)
};
using FCompiledTrackVisualPtr = std::shared_ptr<const FCompiledTrackVisual>;
```

### 3.2a Core settings and frame types

```cpp
struct FLodTolerance { double Epsilon; double ThetaMax; double DeltaMax; double DeltaMin; std::int32_t MaxDepth = 12; };
struct FRenderSettings {
    std::vector<FLodTolerance> Lods;            // index = LOD; defaults MATHEMATICS §4.4
    FChunkSettings Chunks;                      // §3.3
    std::uint32_t MaxStationsPerChunk = 20000;  // budget; exceeding → ToleranceNotMet warning, coarser result kept
    double PositionScale = 1.0;                 // MATHEMATICS §7 (adapter passes 100)
    double RailWidthWarn = 0.002, RailWidthError = 0.0;  // 0 → max(0.010, 0.01·e) (MATHEMATICS §2.4)
};
struct FRenderFrame {                           // one evaluated cross-section frame
    double Param = 0, Distance = 0;             // station (or source parameter) and 3D reference distance
    FTrackVec3 Origin, ReferencePoint;          // C, P (route-local m)
    FTrackVec3 T, R, U;                         // canted basis
    double Cant = 0, Curvature = 0, VerticalCurvature = 0;
};
struct FStationRangeClaim { FName AlignmentId; double S0 = 0, S1 = 0; std::uint32_t SuppressMask = 0; };  // bits: Rails, Sleepers, Fasteners, Trackbed
```

UE-side types (RailwayDefinitions / RailwayRendering, `Railway` prefix):

| Type | Kind | Contents |
|---|---|---|
| `FRailwayTrackRenderSettings` | USTRUCT, RailwayDefinitions | `TArray<FRailwayLodTolerance> Lods` (ε, θ_max in degrees with `Units="Degrees"`, Δ_max, Δ_min in metres), `TArray<float> LodScreenSizes`, `ChunkTargetLength`, `ChunkSnapDistance`, `ChunkOriginGrid`, `ERailwayTrackCollisionMode CollisionMode` (None, Simple, Complex), `bCastShadows`, `bUseHierarchicalInstancing`, `MaxStationsPerChunk`, `MaxVerticesPerChunk`. Converted once by the adapter into `FRenderSettings` (degrees → radians at that point only; PositionScale set to 100). |
| `FRailwayResolvedVisualAssets` | USTRUCT, RailwayRendering | `TArray<TObjectPtr<UStaticMesh>>` sleeper variants, fastener meshes; `TArray<TObjectPtr<UMaterialInterface>>` rail, trackbed and section materials. GC roots for the component lifetime. |
| `ERailwayRebuildMode` | UENUM | `Immediate` (synchronous, dirty chunks only), `Deferred` (next tick, full LOD set), `Interactive` (coalesced, LOD1 tolerances) |
| `ERailwayRenderState` | UENUM | `Empty`, `Building`, `Ready`, `Error` |
| `FRailwayStationRange` | USTRUCT | `FName AlignmentId`, `double S0`, `double S1` (metres, station) |
| `ERailwayPreviewPreset` | UENUM | `Straight100m`, `Curve1km`, `SynthR60`, `GradeAndCant`, `Mixed10km`, `Long50km`, `Long100km`, `GaugeVariants` (DATA_DEFINITIONS §10) |

### 3.3 Chunking (`Chunking.h`)

```cpp
struct FChunkSettings { double TargetLength = 200; double SnapDistance = 0.05; double OriginGrid = 1; std::uint32_t MaxVerticesPerChunk = 500000; };
struct FChunkRange {
    std::int32_t Index = -1; FStation S0, S1; FTrackDistance D0, D1;   // D = StationToDistance(S), cached once
    bool bFirst = false, bLast = false; FTrackVec3 Origin;            // route-local m, MATHEMATICS §7
    std::uint64_t GeometryHash = 0; // §3.7
    double AlignmentDistance = 0; // total 3D metres for StretchToFit invalidation
};
ERenderStatus PartitionAlignment(const Track::FTrackAlignment&, const FChunkSettings&,
                                 std::vector<FChunkRange>& Out, FRenderReport&);
ERenderStatus PartitionVisualAlignment(const Track::FTrackAlignment&, const FCompiledTrackVisual&,
                                       std::vector<FChunkRange>& Out, FRenderReport&);
// Indices of chunks intersecting [S0, S1] (closed). Used by editor invalidation.
void FindChunks(std::span<const FChunkRange>, FStation S0, FStation S1, std::vector<std::int32_t>& Out);
```

Boundaries: nominal `S_c = c·TargetLength`, snapped to breakpoints within `SnapDistance`, final chunk ends at L; a final remainder shorter than `SnapDistance` merges into the previous chunk. For a fixed partition the indices follow station order. Budget splits can shift later indices even if alignment length is unchanged. The settings-only call estimates 28 ring entries and 16 cap vertices per reference rail. Use `PartitionVisualAlignment` in the renderer to include the actual compiled profile strips, cap size, diagonal checks and sampling tolerances. For custom meshes, the predictor counts longitudinal source edges including diagonals and estimates cut density from breakpoint rates before sampling. An over-budget range splits at its snapped midpoint, down to 25 m or four levels. A failed partition leaves the output empty.

### 3.4 Sampling (`Sampling.h`)

```cpp
struct FCrossSectionPoint { double W, Z; EAnchor Anchor; };
struct FLodTolerance { double ChordError = 0.001; double FrameAngle = 0.01745; double MaxSpacing = 8; double MinSpacing = 0.05; std::int32_t MaxDepth = 20; };
struct FSamplingStats { std::int32_t ToleranceNotMet = 0; std::int64_t FrameEvaluations = 0; };
ERenderStatus SampleRenderStations(const Track::FTrackAlignment&, FStation S0, FStation S1,
                                   std::span<const FCrossSectionPoint> Points, const FLodTolerance&,
                                   std::vector<FStation>& Out, FSamplingStats&, FRenderReport&);
```

Algorithm: MATHEMATICS §4.2. Uses a local `FTrackCursor`. Allocates only into `Out`.

### 3.5 Mesh buffers and extrusion (`MeshBuffers.h`, `Extrusion.h`)

```cpp
struct FMeshSection { std::uint32_t FirstIndex = 0, IndexCount = 0; std::uint16_t MaterialSlot = 0; };
struct FRenderMeshBuffers {
    FTrackVec3 Origin;                         // route-local metres (double)
    std::vector<float> Positions;              // xyz, metres relative to Origin, route axes
    std::vector<float> Normals, Tangents;      // xyz unit vectors
    std::vector<float> BinormalSigns;          // ±1
    std::vector<float> UV0;                    // uv, MATHEMATICS §6
    std::vector<float> UV1;                    // uv: (material region id, perimeter fraction) for single-material masking
    std::vector<float> UV3;                    // 004.4 optional: third imported channel of mesh rails; empty otherwise
                                               // LocalDistance stores UV2.x in metres relative to D0 for highlighting (§6)
    std::vector<std::uint8_t> Colors;          // 004.4 optional: linear RGBA8 per vertex; empty otherwise
    std::vector<std::uint32_t> Indices;        // triangle list, Unreal winding (MATHEMATICS §5.4)
    std::vector<FMeshSection> Sections;        // contiguous index ranges per material slot
    std::uint32_t VertexCount() const;
};
struct FChunkMeshRequest { const FChunkRange* Chunk; std::int32_t Lod; bool bRails = true, bTrackbed = true; };
ERenderStatus BuildChunkMesh(const Track::FTrackAlignment&, const FCompiledTrackVisual&, const FChunkMeshRequest&,
                             FRenderMeshBuffers& Out, FSamplingStats&, FRenderReport&,
                             const std::atomic<bool>* Cancel = nullptr);
```

One station list per (chunk, LOD) is shared by both rails and the trackbed. With a mesh rail the station point set is the 8 inclined bounding-box corners of both rails plus the trackbed points (CUSTOM_RAIL_MESH_DEFORMATION §6.1); cut planes inside segments are taken from that list. Optional channels: a buffer either has the channel for every vertex or leaves it empty; `ToMeshDescription` writes local 3D distance in UV2.x for all generated meshes. UV3 and vertex colours remain optional. End caps are generated only on `bFirst`/`bLast` chunks (and later at explicit rail breaks). Material slot assignment: rails slot 0 (single rail material with UV1 region mask, RR-D14) or one slot per region if `Settings.bRailSectionPerRegion`; trackbed slots follow its regions.

### 3.6 Instances (`Placement.h`)

```cpp
struct FRenderInstance { FTrackVec3 Position; FTrackBasis Basis; std::uint32_t AssetSlot = 0; std::int64_t GridIndex = 0; std::uint8_t Rail = 0; };
// Sleepers whose grid distance lies in [Chunk.D0, Chunk.D1) (closed at the alignment end), MATHEMATICS §8.
ERenderStatus PlaceSleepers(const Track::FTrackAlignment&, const FCompiledTrackVisual&, const FChunkRange&,
                            std::vector<FRenderInstance>& Out, FRenderReport&);
ERenderStatus PlaceFasteners(const FCompiledTrackVisual&, std::span<const FRenderInstance> Sleepers,
                             std::vector<FRenderInstance>& Out, FRenderReport&);
```

`Position`/`Basis` describe the track-side reference (sleeper-top centre / seat point and canted frame). The adapter applies `AssetToTrack` and `AnchorOffset` (MATHEMATICS §8.2) and converts to Unreal once.

### 3.7 Hashing (`RenderHash.h`)

```cpp
std::uint64_t HashAlignmentRange(const Track::FTrackAlignment&, FStation S0, FStation S1);
std::uint64_t HashChunk(const FChunkRange&, const FCompiledTrackVisual&, std::int32_t Lod);
```

`HashAlignmentRange` uses only the public RailwayTrack API (no private element descriptors). Input set, in this order:

1. The breakpoint list from `SampleStations(S0, S1, 1e300, 1e300)` (MATHEMATICS §4.2 step 1), including S0 and S1.
2. For every station in that list, the frames from `EvaluateTrackFrame(s, Before)` and `EvaluateTrackFrame(s, After)`: Station, Origin, ReferencePoint, Basis (T, R, U), Heading, Grade, Curvature, Cant, Distance. At S0 only After, at S1 only Before, unless S1 = L.
3. `GetHorizontalLength()` and gauge parameters from `DeriveGaugeParams` at S0. The current public Track API exposes the effect of the pivot through Origin and ReferencePoint. With zero cant throughout the range, different pivot settings can therefore hash identically.

Between consecutive breakpoints every quantity is an analytic function fixed by the element type and the end frames, so equal hash inputs imply equal geometry within the range up to hash collisions. Stable 64-bit hash (xxHash64 or FNV-1a 64) over IEEE bit patterns in a fixed field order. `FCompiledTrackVisual::ContentHash` includes, for mesh rails, the mesh `SourceHash`, all deformation parameters and the converter version, so a re-converted mesh invalidates every chunk. Not used for security. Used to skip regeneration of unchanged chunks (CHUNKING_AND_STREAMING §5).

### 3.8 Thread-safety contract

All core functions are reentrant, take inputs by const reference and write only to caller-owned outputs. Callers keep the `std::shared_ptr<const FTrackAlignment>` and `FCompiledTrackVisualPtr` alive for the duration of all jobs (RailwayTrack 003.10 ownership rule). Each job uses its own cursors and output buffers.

## 4. Unreal adapter

### 4.1 Mesh builder (`RailwayRenderMeshBuilder.h`)

```cpp
namespace Railway::Rendering::Unreal {
// Positions ×100 to cm; normals/tangents unchanged (route axes = component axes). One polygon group per FMeshSection.
RAILWAYRENDERING_API bool ToMeshDescription(const FRenderMeshBuffers& In, FMeshDescription& Out, TArray<FText>& OutErrors);
// Game thread. Transient UStaticMesh from 1..N LOD descriptions (fast build). Materials in slot order.
RAILWAYRENDERING_API UStaticMesh* BuildTransientStaticMesh(UObject* Outer, TConstArrayView<const FMeshDescription*> Lods,
    TConstArrayView<UMaterialInterface*> Materials, const FRailwayTrackRenderSettings& Settings, TArray<FText>& OutErrors);
RAILWAYRENDERING_API FTransform ToInstanceTransform(const FRenderInstance& I, const FQuat& AssetToTrack,
    const FVector& AnchorOffsetCm);   // relative to the owning component (route frame)
}
```

### 4.2 Visual compiler (`RailwayVisualCompiler.h`)

```cpp
// Game thread. Loads (or requires loaded) soft references, converts UE definitions to core descriptors, compiles.
RAILWAYRENDERING_API Railway::Rendering::FCompiledTrackVisualPtr CompileTrackVisual(
    const URailwayTrackVisualDefinition* Visual, const Railway::Rendering::FGaugeParams& Gauge,
    Railway::Rendering::FRenderReport& OutReport, FRailwayResolvedVisualAssets& OutAssets);
```

In mesh mode the compiler loads `RailMesh` (soft reference) and converts its `CompiledLods` into `FRailMeshDesc`; it never touches the source `UStaticMesh`. Mesh material slots map to sections in slot order; `RailMeshMaterials` overrides by slot name.

`FRailwayResolvedVisualAssets` holds hard pointers (`TObjectPtr`) to meshes/materials for the component's lifetime so they are not garbage-collected while referenced by generated components.

### 4.3 Render component (`RailwayTrackRenderComponent.h`)

`URailwayTrackRenderComponent : USceneComponent` owns all generated chunk components. It is reusable by the preview actor, RailwayEditor and later chunk actors.

```cpp
UCLASS(ClassGroup=Railway, meta=(BlueprintSpawnableComponent))
class RAILWAYRENDERING_API URailwayTrackRenderComponent : public USceneComponent {
public:
    // C++ API (primary). Game thread.
    void SetAlignment(std::shared_ptr<const Railway::Track::FTrackAlignment> Alignment, const FRailwayAlignmentData* SourceData);
    void SetVisual(URailwayTrackVisualDefinition* Visual);
    // Live edit. Shows Temporary inside Options.StationWindow (whole alignment if empty) without touching committed chunks outside it.
    void SetPreviewOverride(std::shared_ptr<const Railway::Track::FTrackAlignment> Temporary, const FRailwayPreviewOptions& Options);
    void CommitPreview();   // Temporary becomes the committed alignment; downstream chunks whose hash changed regenerate
    void CancelPreview();   // restore committed chunks; no regeneration if unchanged
    void InvalidateStationRange(double S0Meters, double S1Meters);                              // partial regeneration
    void RequestRebuild(ERailwayRebuildMode Mode);   // Immediate | Deferred | Interactive
    ERailwayRenderState GetState() const;            // Empty | Building | Ready | Error
    const Railway::Rendering::FRenderReport& GetLastReport() const;
    DECLARE_MULTICAST_DELEGATE_OneParam(FOnChunksRebuilt, TConstArrayView<int32> /*ChunkIndices*/);
    FOnChunksRebuilt OnChunksRebuilt;
    DECLARE_MULTICAST_DELEGATE_OneParam(FOnRenderStateChanged, ERailwayRenderState); FOnRenderStateChanged OnStateChanged;
    DECLARE_MULTICAST_DELEGATE_OneParam(FOnRebuildFailed, const Railway::Rendering::FRenderReport&); FOnRebuildFailed OnRebuildFailed;
    // Query hooks for editor tools.
    std::shared_ptr<const Railway::Track::FTrackAlignment> GetAlignment() const;
    TConstArrayView<Railway::Rendering::FChunkRange> GetChunks() const;
    int32 FindChunkForComponent(const UPrimitiveComponent* Component) const;    // INDEX_NONE if not generated by this component
    bool ProjectWorldPoint(const FVector& WorldCm, double& OutStation, double& OutLateralMeters) const;  // via RailwayTrack projection (003.8)
    void SetHighlightRanges(TConstArrayView<FRailwayStationRange> Ranges);      // 004.8
    void AddContributor(TSharedRef<Railway::Rendering::IRailwayTrackRenderContributor>);
    void RemoveContributor(TSharedRef<Railway::Rendering::IRailwayTrackRenderContributor>);
    void InvalidateContributor(const Railway::Rendering::IRailwayTrackRenderContributor&);

    UPROPERTY(EditAnywhere, Category="Railway|Rendering") FRailwayTrackRenderSettings SettingsOverride;
    UPROPERTY(EditAnywhere, Category="Railway|Rendering") bool bUseSettingsOverride = false;
    UPROPERTY(EditAnywhere, Category="Railway|Rendering") bool bShowRails = true;
    UPROPERTY(EditAnywhere, Category="Railway|Rendering") bool bShowSleepers = true;
    UPROPERTY(EditAnywhere, Category="Railway|Rendering") bool bShowFasteners = true;
    UPROPERTY(EditAnywhere, Category="Railway|Rendering") bool bShowTrackbed = true;
private:
    UPROPERTY(Transient, DuplicateTransient, NonTransactional) TArray<TObjectPtr<UStaticMeshComponent>> ChunkMeshComponents;
    UPROPERTY(Transient, DuplicateTransient, NonTransactional) TArray<TObjectPtr<UInstancedStaticMeshComponent>> InstanceComponents;
    UPROPERTY(Transient, DuplicateTransient, NonTransactional) FRailwayResolvedVisualAssets ResolvedAssets;
};

USTRUCT() struct FRailwayPreviewOptions {
    UPROPERTY() FRailwayStationRange StationWindow;      // empty range → whole alignment
    UPROPERTY() int32 Lod = 1;
    UPROPERTY() TObjectPtr<UMaterialInterface> MaterialOverride;   // e.g. translucent "preview" material; null → normal materials
    UPROPERTY() ERailwayStaleChunkPolicy StaleChunkPolicy = ERailwayStaleChunkPolicy::KeepVisible;  // KeepVisible | Hide
    UPROPERTY() int32 MaxChunksPerFrame = 2;
};
```

**Source contract.** The component pulls its input from an `IRailwayRenderSource` (implemented by the preview actor, later by RailwayEditor objects) or from `SetAlignment`. `SetAlignment` takes shared ownership of the alignment and **copies** `SourceData` if given; it never keeps a raw pointer into another object. Sources call `NotifySourceChanged(Reason)` instead of the component polling.

**Generated objects (normative).**

- Flags `RF_Transient | RF_TextExportTransient | RF_DuplicateTransient`. Outer of each transient `UStaticMesh` is its chunk component (or `GetTransientPackage()`), never the actor or the level. Generated components carry the tag `RailwayGenerated` and an idempotent generation id.
- Generated components are created and destroyed **outside transactions**: in a deferred editor tick, or under `TGuardValue<ITransaction*>(GUndo, nullptr)` for `Immediate` rebuilds and `Regenerate()`. Never in `OnConstruction`.
- Chunk components: `SetCanEverAffectNavigation(false)`, excluded from HLOD (`bEnableAutoLODGeneration = false`), mobility equal to the host root (Static in editor previews unless the actor is Movable).
- Copy/paste (T3D) and Ctrl+D duplicate produce no generated objects; the copy regenerates on its own (RR-UE-ACTOR-03).
- Rebuilds create **new** mesh objects for changed chunks rather than rebuilding a mesh that is rendering (avoids render-thread fence stalls). `Immediate` rebuilds touch dirty chunks only.

**Tick.** `bCanEverTick = true`, `bTickInEditor = true`, tick starts disabled and is enabled only while a deferred/interactive rebuild or debug drawing is pending. Under `IsRunningCommandlet()` no geometry is generated (cook, resave, validation commandlets).

Chunk components attach to the render component with relative location `100·Chunk.Origin` (cm) and identity rotation; the owning actor's transform is the route-to-world transform and must pass `Railway::Track::Unreal::IsValidRouteToWorld` (rigid, unit scale), otherwise state `Error` and no geometry.

## 5. Preview actor (`RailwayTrackPreviewActor.h`, 004.2)

```cpp
UENUM() enum class ERailwayPreviewSource : uint8 { Preset, Inline };

UCLASS(ClassGroup=Railway, hidecategories=(Rendering, Physics, Collision, Input, LOD, Cooking))
class RAILWAYRENDERING_API ARailwayTrackPreviewActor : public AActor {
    UPROPERTY(VisibleAnywhere) TObjectPtr<URailwayTrackRenderComponent> Render;          // root component
    UPROPERTY(EditAnywhere, Category="Railway|Alignment") ERailwayPreviewSource Source = ERailwayPreviewSource::Preset;
    UPROPERTY(EditAnywhere, Category="Railway|Alignment", meta=(EditCondition="Source==ERailwayPreviewSource::Preset"))
        ERailwayPreviewPreset Preset = ERailwayPreviewPreset::SynthR60;
    UPROPERTY(EditAnywhere, Category="Railway|Alignment", meta=(EditCondition="Source==ERailwayPreviewSource::Inline"))
        FRailwayAlignmentData Alignment;                                                  // existing schema-1 struct (RailwayTrack)
    UPROPERTY(EditAnywhere, Category="Railway|Alignment") bool bOverrideGauge = false;
    UPROPERTY(EditAnywhere, Category="Railway|Alignment", meta=(EditCondition="bOverrideGauge"))
        double GaugeMeters = 1.0;   // synthetic preview value, see "Gauge override" below
    UPROPERTY(EditAnywhere, Category="Railway|Visual") TSoftObjectPtr<URailwayTrackVisualDefinition> Visual; // null → built-in SYNTH visual
    UPROPERTY(EditAnywhere, Category="Railway|Debug") bool bDrawDebugGeometry = true;   // non-Shipping; stations cached per alignment
    UPROPERTY(EditAnywhere, Category="Railway|Debug") bool bDebugOnlyWhenSelected = true;
    UPROPERTY(EditAnywhere, Category="Railway|Debug") bool bAutoRegenerate = true;
    UPROPERTY(VisibleAnywhere, Transient, Category="Railway|Status") FString Status;      // last build summary / first error
    UFUNCTION(CallInEditor, Category="Railway") void Regenerate();
    UFUNCTION(CallInEditor, Category="Railway") void CopyPresetToInline();               // turn a preset into editable inline data
};
```

Behaviour (normative):

**Single entry point.** `AActor::PostEditChangeProperty` always reruns the construction script, so `OnConstruction` is the only place that reacts to inputs. It computes an input hash over the authored properties (excluding the actor transform), rebuilds the `FTrackAlignment` only when that hash changed, and calls `Render->MarkDirty(Reason)`. The derived `PostEditChangeProperty` only records the `EPropertyChangeType` before calling `Super`; it never starts a rebuild itself.

| Event | Rebuild mode (precedence top to bottom) |
|---|---|
| Interactive drag (`EPropertyChangeType::Interactive` recorded) | `Interactive`: coalesced, at most one rebuild per 100 ms, LOD1 tolerances |
| ValueSet, `PostEditUndo`, `PostLoad`, `PostDuplicate` | `Deferred`: next tick, full LOD set |
| `PostEditUndo` additionally | reconcile: destroy every attached component tagged `RailwayGenerated` that is not in the current generated arrays |
| Transform-only change (move/rotate/scale gizmo) | validity check only (`IsValidRouteToWorld`); no geometry rebuild because geometry is relative to the actor |
| `BeginPlay` (PIE, Shipping) | generate if state is Empty (fast build path; no editor dependency) |
| `Destroyed` / `EndPlay` | cancel jobs, release transient meshes |
| Tick (non-Shipping) | `DrawTrackDebug` with cached stations when `bDrawDebugGeometry` (only when selected if `bDebugOnlyWhenSelected`) |

Until asynchronous generation (004.8), Interactive rebuilds are limited to dirty chunks and a per-event time budget; tracks of about 10 km are documented as not interactive before 004.8. Synchronous visual loading at BeginPlay is replaced by `FStreamableManager` async loads in 004.8.

`bAutoRegenerate = false` gates property edits only; load, undo and duplicate still rebuild so the actor never shows stale geometry.

**Serialization and undo.** Only authored properties are saved and transacted. Generated objects follow §4.3 (transient flags, created outside transactions, reconciled after undo); they are never part of a transaction record. Rebuild failure keeps state `Error`, clears generated geometry, keeps debug drawing if the alignment built, and writes `Status` plus `LogRailwayRendering` messages with field paths.

**Inline data.** In `PostEditChangeChainProperty` (ArrayAdd, Duplicate, Paste) the actor assigns fresh GUIDs to new inline elements and fills valid defaults (non-zero length, finite values, valid `SegmentId` and gauge). The chain event's array index selects the affected element so only its station range is invalidated (`InvalidateStationRange`). `CopyPresetToInline` calls `Modify()`, writes the preset into `Alignment`, sets `Source = Inline` and applies the gauge override.

**Gauge override and GaugeVariants.** Build a copy with the requested gauge and 14 mm measurement depth. When a visual is selected directly or through Alignment.Track, derive the cant reference width from twice the installed rail origin lateral distance before building the alignment. Use LOD0 for the procedural profile and the converted gauge anchor for the mesh. The visual hash, width checks and alignment use this same width. Only the synthetic box without a visual uses G + 65 mm. Copy Preset To Inline persists the resolved width. Without an override, explicit inline alignment widths remain authoritative.

**Other rules.** `URailwayTrackRenderComponent::ForceActorNonSpatiallyLoaded()` is overridden under `WITH_EDITOR` to return true, because `bIsSpatiallyLoaded` is editor-only, user-editable data that a constructor default cannot guarantee. The actor overrides `ShouldTickIfViewportsOnly()` to return true for debug drawing. Scale gizmo changes are warned about and reset to unit scale. `PostDuplicate` and `BeginPlay` requests are deduplicated by generation id. An editor billboard is shown when no geometry exists. Packed Level Actors and Merge Actors are unsupported for preview actors (generated geometry is transient). Units in the Details panel use `meta=(Units="Meters")`/`"Degrees"`; a details customization is optional (004.9). All editor-only code is under `WITH_EDITOR`.

The preview actor is not partitioned for World Partition streaming (`bIsSpatiallyLoaded = false` by default) and is intended for tracks up to ~10 km. Long routes use chunk actors (Build 005+).

## 6. Interfaces for RailwayEditor (Build 005+, contract only)

| Need | Provided by |
|---|---|
| Live preview while laying track | `SetPreviewOverride(Temp, Options)` with station window, LOD, preview material and stale-chunk policy; `CommitPreview` / `CancelPreview` |
| Partial update after editing elements | `InvalidateStationRange` → `FindChunks` → per-chunk hash compare → regenerate changed chunks only |
| Segment selection highlight | `SetHighlightRanges(TArray<FRailwayStationRange>)` (004.8): custom primitive data on chunk components / overlay material |
| Undo/Redo | editor transacts alignment data only; component rebuilds and reconciles on `PostEditUndo` of its owner (§5) |
| Picking and inspection | `FindChunkForComponent`, `ProjectWorldPoint`, `GetChunks`, `GetAlignment`, `OnStateChanged`, `OnRebuildFailed` |
| Highlight rendering | chunk-local distance in UV2 plus per-chunk base distance in custom primitive data; per-instance custom data for sleepers (004.8) |
| Asset validation | `UEditorValidatorBase` validators run by `UEditorValidatorSubsystem`; requires the DataValidation plugin as a RailwaySDK plugin dependency (editor module only) |
| Asset assignment, visual type switch | `SetVisual`, later per-range visual list (DATA_DEFINITIONS §8) |
| Edit ranges / Network Edit Mode | station ranges map to chunks through `FindChunks`; network topology lives in RailwayTrack (Build 006) |
| Turnout preview | `IRailwayTrackRenderContributor` (§7) |

## 7. Extension points for turnouts and custom geometry (contract only)

```cpp
namespace Railway::Rendering {
// Any frame provider can be extruded: alignments, turnout blade paths, check-rail offset curves.
class IFrameSource {
public:
    virtual ~IFrameSource() = default;
    virtual FName SourceId() const = 0;                                                  // alignment id / turnout path id
    virtual double Length() const = 0;                                                   // parameter range [0, Length]
    virtual ERenderStatus Evaluate(std::span<const double> Params, Track::ETrackSide Side,
                                   std::span<FRenderFrame> Out) const = 0;               // batch; side resolves breakpoints
    virtual void Breakpoints(double P0, double P1, std::vector<double>& Out) const = 0;  // mandatory stations incl. P0, P1
    virtual ERenderStatus Distance(std::span<const double> Params, std::span<double> Out) const = 0;
};
// A contributor owns geometry in station ranges and suppresses default rails/sleepers there.
class IRailwayTrackRenderContributor {
public:
    virtual ~IRailwayTrackRenderContributor() = default;
    virtual void GetOwnedRanges(std::vector<FStationRangeClaim>& Out) const = 0;         // what default generation must skip
    virtual ERenderStatus BuildChunk(const FChunkRange&, std::int32_t Lod, FRenderMeshBuffers& Mesh,
                                     std::vector<FRenderInstance>& Instances, FRenderReport&) const = 0;
};
// Extrusion inputs that a contributor or turnout path controls explicitly.
struct FExtrusionRequest { double P0, P1; bool bCapStart = true, bCapEnd = true; double SleeperAnchorDistance = 0; double UvPhaseDistance = 0; };
}
```

Contract rules: claims are keyed by `AlignmentId`; claim boundaries become mandatory stations **and** chunk cuts, so default and contributed geometry never share a chunk interval; default generation emits caps at claim boundaries only if `bCapStart`/`bCapEnd` request them. Whether turnout insertion splits an alignment into separate alignments or claims a range of one is a RailwayTrack network decision for Build 006/007 (DECISIONS RR-O15).
Build 004 implements `IFrameSource` only through an internal `FAlignmentFrameSource` wrapping `FTrackAlignment`, and keeps `BuildChunkMesh` expressed in terms of it. No turnout contributor is implemented. This keeps blades, frogs, check rails, longer turnout sleepers and moving parts possible without redesigning sampling, extrusion or chunking.

## 8. Logging

`DECLARE_LOG_CATEGORY_EXTERN(LogRailwayRendering, Log, All)` in `RailwayRenderingModule.h`. Errors carry the asset path, field path, station and value. Per-chunk statistics (stations, vertices, triangles, instances, milliseconds) are logged at `Verbose` and summarized at `Log` after each full rebuild.

### 004.4 synchronous diagnostics

`PartitionVisualAlignment` uses the peak count of source edges intersected by one plane, including diagonals, in its mesh vertex prediction. A rejected mesh interval contributes a station-specific error and is omitted. Inspect `Report.HasErrors()` even when other intervals could be emitted. With no remaining intervals the result is `BudgetExceeded`. On `FChunkMeshRequest`, `DebugSamplerCuts` optionally receives one copy of the interior cut stations for a synchronous call. The caller owns that vector and must provide distinct storage for concurrent requests.
