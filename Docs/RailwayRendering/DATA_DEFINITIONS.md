# RailwayRendering — data definitions

Build 004.3 implements the five classes below. See [owner approvals](DECISIONS.md) and [editor instructions](EDITOR_QUICKSTART.md). The Build 004.4 architecture extension adds a sixth class, `URailwayRailMeshDefinition` (§3a), and three additive visual fields (§7); the owner approved both for 004.4. The visual schema remains at 1. Conversion data has a separate format version.

## 1. Placement and layering (RR-D12)

| Layer | Module | Contents |
|---|---|---|
| UE Primary Data Assets (authoring, discovery, field validation) | **RailwayDefinitions** | six `URailwayDefinition` subclasses including the rail mesh |
| Engine-independent descriptors (compile input) | **RailwayRendering** `RenderGeometry/` | `FRailProfileDesc`, `FSleeperLayoutDesc`, `FTrackbedSectionDesc`, … (plain C++20) |
| Compiled immutable snapshot (generation input) | **RailwayRendering** `RenderGeometry/` | `FCompiledTrackVisual` |
| Geometric validation (polygon simplicity, gauge face, LOD deviation) | **RailwayRendering** compiler; editor validator in **RailwayRenderingEditor** | diagnostics with field paths |

RailwayDefinitions must not depend on RailwayRendering (no cycle). Its `ValidateFields` performs load-free field checks only (finite values, counts, ranges, non-empty references). Geometry-dependent checks run in the RailwayRendering profile compiler at generation time and in an editor data validator (`UEditorValidatorBase` subclass in RailwayRenderingEditor, 004.3), both reported by the editor's asset validation (`UEditorValidatorSubsystem`: Validate Assets, on save). The validator requires the DataValidation plugin as a dependency in `RailwaySDK.uplugin` (project-format change, approved in 004.3). Visual definitions also reserve a field in `FTrackVisualRange` for future joint/weld data consumed from RailwayTrack (RR-O11).

Reflected fields follow the Build 002 contract: SI units in field names, metres, radians, `double`, `FText` for display names. Every non-synthetic dataset carries provenance.

## 2. Common provenance block

```cpp
USTRUCT() struct FRailwayDataProvenance {
    UPROPERTY(EditAnywhere) bool bSynthetic = true;        // default: synthetic until a source is recorded
    UPROPERTY(EditAnywhere) FString Source;                // document, drawing or measurement reference
    UPROPERTY(EditAnywhere) FString License;               // usage terms of the source
    UPROPERTY(EditAnywhere) FString ValidityRange;         // e.g. gauge range, wear state, era
    UPROPERTY(EditAnywhere) FString Notes;                 // assumptions, simplifications
};
```

Validation: `bSynthetic == false` requires non-empty `Source` and `License`. Synthetic assets log a one-time info message when compiled. No real rail, sleeper or fastener dimensions are shipped with the SDK; all test assets are synthetic and named `SYNTH_*`.

## 3. Rail profile — `URailwayRailProfileDefinition`

```cpp
UENUM() enum class ERailwayProfileEdge : uint8 { Hard = 0, Soft = 1 };

USTRUCT() struct FRailwayProfileVertex {
    UPROPERTY(EditAnywhere) FVector2D PositionMeters = FVector2D::ZeroVector; // X = u (field side +, authored RIGHT rail), Y = v (up)
    UPROPERTY(EditAnywhere) ERailwayProfileEdge Edge = ERailwayProfileEdge::Hard;
    UPROPERTY(EditAnywhere) uint8 MaterialRegion = 0;                         // index into MaterialRegionNames, applies to the outgoing edge
};

USTRUCT() struct FRailwayRailProfileLod {
    UPROPERTY(EditAnywhere) TArray<FRailwayProfileVertex> Outline;            // closed, counter-clockwise, no repeated first vertex
    UPROPERTY(EditAnywhere) double MaxDeviationMeters = 0;                    // declared Hausdorff deviation from LOD0 (0 for LOD0)
};

UCLASS(BlueprintType) class URailwayRailProfileDefinition : public URailwayDefinition {
    UPROPERTY(EditAnywhere) TArray<FRailwayRailProfileLod> Lods;              // Lods[0] required
    UPROPERTY(EditAnywhere) TArray<FName> MaterialRegionNames;                // e.g. "RunningBand", "Steel"
    UPROPERTY(EditAnywhere) FRailwayDataProvenance Provenance;
};
```

Conventions: origin = running-surface reference point on the crown (the point that RailwayTrack's running-surface rail point represents); u positive towards the field side of the authored right rail; v up; metres; outline vertex 0 must be a hard vertex (UV seam). The profile has no inclination, gauge or position: those belong to the track visual definition and the alignment.

Field validation (RailwayDefinitions): at least one LOD; each outline ≥ 3 vertices; finite; region indices < region count; LOD deviation ≥ 0 and non-decreasing.

Compile validation (RailwayRendering), error codes used in tests: `TooFewVertices`, `NonFinite`, `DegenerateEdge` (< 1e-6 m), `NotCounterClockwise` (signed area ≤ 0), `SelfIntersection`, `NoGaugeFaceAtMeasurementDepth`, `OriginNotOnOutline` (warning if the origin is > 1e-4 m from the outline), `LodDeviationExceeded` (measured Hausdorff deviation > declared, or > ε of that LOD), `RailWidthMismatch` (warning, MATHEMATICS §2.4).

### 3.1 Import formats (004.3)

Parsing lives in the engine-independent core (testable standalone); editor actions in RailwayRenderingEditor call it.

CSV (UTF-8, comma, header required, `#` comments, metres):

```
# railway-rail-profile v1
lod,u_m,v_m,edge,region
0,0.050,-0.100,hard,1
0,0.050,-0.092,hard,1
...
```

JSON:

```json
{ "format": "railway-rail-profile", "version": 1, "units": "m",
  "provenance": { "synthetic": true, "source": "", "license": "", "validity": "", "notes": "" },
  "regions": ["RunningBand", "Steel"],
  "lods": [ { "maxDeviation_m": 0.0, "outline": [ { "u": 0.05, "v": -0.1, "edge": "hard", "region": 1 } ] } ] }
```

CAD exports (DXF, STEP) are not parsed by the SDK. They are converted externally to CSV/JSON, keeping provenance. Unknown `version` values are rejected.

## 3a. Rail mesh — `URailwayRailMeshDefinition` (Build 004.4 extension)

Imported 3D rail segment, converted in the editor into compiled arrays. Full field list, authoring contract, conversion steps and validation codes: [CUSTOM_RAIL_MESH_AUTHORING.md](CUSTOM_RAIL_MESH_AUTHORING.md) §2.3–§6. Summary:

- Direct `URailwayDefinition` subclass, own primary asset type (RR-O17), `SchemaVersion = 1`.
- Editor-only `SourceMesh` (`TSoftObjectPtr<UStaticMesh>`, `WITH_EDITORONLY_DATA`); cooked builds contain only the compiled arrays.
- Converted frame = profile frame: ξ forward, u field side of the right rail, v up, metres, origin at the running-surface reference point of the segment start.
- Field validation in RailwayDefinitions stays load-free: distinct axes, finite positive scale, segment length range only when overridden, tolerances > 0, `MaxSegmentStretchRatio` in (0, 0.5] (default 0.05), stretch ratios `0 < min < 1 < max`, material slot names unique and non-`None`, provenance rule (§2).
- Compiled data is bulk-serialized with a `CompiledFormatVersion`; the mesh origin follows the profile crown convention (§3); the asset is visual-only and never a contact profile (RR-O14).

## 4. Sleeper — `URailwaySleeperDefinition`

| Field | Type | Unit / meaning |
|---|---|---|
| `Meshes` | `TArray<TSoftObjectPtr<UStaticMesh>>` | ≥ 1 visual variants; variant chosen deterministically (§8) |
| `AnchorOffsetMeters` | `FVector` | asset-local position of the sleeper-top centre (asset pivot may be anywhere) |
| `AssetToTrackRotation` | `FRotator` | fixed rotation for assets not authored X forward, Y right, Z up; display-only Euler, converted once to a quaternion |
| `NominalLengthMeters`, `NominalWidthMeters`, `NominalHeightMeters` | `double` | validation, bounds and trackbed datum; never used to scale the mesh |
| `MaterialOverride` | `TSoftObjectPtr<UMaterialInterface>` | optional |
| `bIncludesFasteners` | `bool` | fasteners are part of the sleeper mesh; separate fastener instances are suppressed |
| `Category` | `ERailwaySleeperCategory` (`Timber`, `Concrete`, `Steel`, `Other`) | metadata for later rules |
| `Provenance` | `FRailwayDataProvenance` | |

## 5. Fastener — `URailwayFastenerDefinition`

| Field | Type | Unit / meaning |
|---|---|---|
| `Mesh` | `TSoftObjectPtr<UStaticMesh>` | one fastening component (clip, chair, screw, plate) |
| `AnchorOffsetMeters` | `FVector` | asset-local point placed at the seat point |
| `AssetToTrackRotation` | `FRotator` | as sleeper |
| `SeatOffsetsMeters` | `TArray<FVector2D>` | (lateral, vertical) offsets from the rail seat point, X positive towards the field side; one instance per entry per rail per sleeper |
| `bMirrorForLeftRail` | `bool` | mirror lateral offsets and rotate 180° about U for the left rail (default true) |
| `Provenance` | `FRailwayDataProvenance` | |

A track visual definition references an array of fastener definitions, so chairs, baseplates, screws and clips can be combined without one mesh per combination.

## 6. Trackbed — `URailwayTrackbedDefinition`

```cpp
UENUM() enum class ERailwayCrossSectionAnchor : uint8 { Track = 0, Level = 1 };
UENUM() enum class ERailwayTrackbedDatum : uint8 { RunningSurface = 0, SleeperBottom = 1 };

USTRUCT() struct FRailwayTrackbedVertex {
    UPROPERTY(EditAnywhere) FVector2D PositionMeters;            // X = w (right +), Y = z (up +), relative to the datum
    UPROPERTY(EditAnywhere) ERailwayCrossSectionAnchor Anchor = ERailwayCrossSectionAnchor::Track;
    UPROPERTY(EditAnywhere) ERailwayProfileEdge Edge = ERailwayProfileEdge::Hard;
    UPROPERTY(EditAnywhere) uint8 MaterialRegion = 0;
};
```

| Field | Meaning |
|---|---|
| `TopSurface` | open polyline, ≥ 2 vertices, strictly increasing w (left → right) |
| `Datum` | vertical datum of `TopSurface` (MATHEMATICS §10) |
| `MaterialRegionNames`, `Materials` | per-region material slots |
| `TileLengthAlongMeters`, `TileLengthAcrossMeters` | UV tile lengths |
| `Provenance` | |

Supported concepts: ballast bed with shoulders and slopes (track-attached shoulders, level-attached toes), cess/banquettes (level-attached flat segments), slab track (a flat track-attached slab polyline, optionally `bIncludesFasteners` sleepers suppressed), no separate trackbed (`Trackbed = null` in the visual definition), street track (later: paved surface polyline with rail grooves needs a groove-rail profile and a road surface; not in Build 004).

## 7. Track visual — `URailwayTrackVisualDefinition`

| Field | Type | Meaning |
|---|---|---|
| `RailProfile` | `TSoftObjectPtr<URailwayRailProfileDefinition>` | required in `ProceduralProfile` mode (004.4: ignored but kept in `CustomStaticMesh` mode) |
| `RailMaterials` | `TMap<FName, TSoftObjectPtr<UMaterialInterface>>` | by profile region name |
| `RailInclinationRadians` | `double` | β, MATHEMATICS §2.4. No built-in default. The synthetic visual with `SYNTH_RailA` uses β = atan(1/40), t_pad = 5 mm, matching the Python reference (RR-O04 decides other presets) |
| `SeatPadThicknessMeters` | `double` | t_pad |
| `Sleeper` | `TSoftObjectPtr<URailwaySleeperDefinition>` | optional (none → no sleepers) |
| `SleeperSpacingMeters` | `double` | Δ along the 3D reference line, > 0 |
| `SleeperGridOffsetMeters` | `double` | d_anchor relative to the visual range start |
| `Fasteners` | `TArray<TSoftObjectPtr<URailwayFastenerDefinition>>` | optional |
| `Trackbed` | `TSoftObjectPtr<URailwayTrackbedDefinition>` | optional |
| `RenderSettings` | `FRailwayTrackRenderSettings` | field list API_SPECIFICATION §3.2a |
| `MaxRailWidthMismatchMeters` | `double` | τ_e warning, default 0.002 |
| `MaxRailWidthErrorMeters` | `double` | τ_e,err error, 0 → max(0.010, 0.01·e) (MATHEMATICS §2.4) |
| `Provenance` | `FRailwayDataProvenance` | |
| `RailGeometryMode` (004.4) | `ERailwayRailGeometryMode` | `ProceduralProfile` (default, existing behaviour) or `CustomStaticMesh` |
| `RailMesh` (004.4) | `TSoftObjectPtr<URailwayRailMeshDefinition>` | required in `CustomStaticMesh` mode |
| `RailMeshMaterials` (004.4) | `TMap<FName, TSoftObjectPtr<UMaterialInterface>>` | override by mesh material slot name |

The three 004.4 fields are additive with defaults that reproduce the existing behaviour; `SchemaVersion` stays 1 and existing assets need no resave (RR-D22, owner approval RR-O18). In mesh mode `RailProfile` and `RailMaterials` are ignored but kept.

`FRailwayTrackRenderSettings` defaults are MATHEMATICS §4.4 and CHUNKING_AND_STREAMING §2.

### 7.1 Link from the existing track definition (owner decision RR-O02)

**Existing** `URailwayTrackDefinition` holds `FName TrackType, RailProfile, SleeperType, Superstructure` (metadata). Additive field (no schema break, existing assets load with a null reference):

```cpp
UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Track")
TSoftObjectPtr<URailwayTrackVisualDefinition> VisualDefinition;
```

**Existing** `FRailwayAlignmentData::Track` (`TSoftObjectPtr<URailwayTrackDefinition>`) then resolves alignment → track definition → visual definition. The preview actor additionally allows a direct visual override (API_SPECIFICATION §5).

### 7.2 Registration

Add five primary asset types to the development host's `Config/DefaultGame.ini` under `/Game/Railway`, as Build 002 did for its nine types. This is a project-format change and was approved in 004.3 (RR-O03). The 004.4 extension needs a sixth entry for `RailwayRailMeshDefinition`; that is a new project-format change and requires owner approval (RR-O17).

## 8. Determinism of variants and future visual ranges

- Sleeper variant index = `SplitMix64(seed ⊕ k) mod VariantCount`, where k is the global sleeper grid index and seed is a per-alignment value stored with the visual range. Independent of chunking and generation order.
- Future visual ranges (TrackRules era, Build 008+): an alignment carries an ordered, non-overlapping list `FTrackVisualRange { FStation S0, S1; TSoftObjectPtr<URailwayTrackVisualDefinition> Visual; uint64 Seed; bool bSuppressRails, bSuppressSleepers, bSuppressTrackbed; }`. Each range restarts the sleeper grid at its own start distance (+ offset). Range boundaries become mandatory sampling stations and chunk split points. Transitions follow MATHEMATICS §10. Build 004 uses exactly one implicit range covering the alignment.

## 9. Engine-independent descriptors (compile input)

```cpp
namespace Railway::Rendering {
enum class EProfileEdge : std::uint8_t { Hard, Soft };
enum class EAnchor : std::uint8_t { Track, Level };
struct FProfileVertex { double U = 0, V = 0; EProfileEdge Edge = EProfileEdge::Hard; std::uint8_t Region = 0; };
struct FRailProfileDesc { std::string Id; std::vector<std::vector<FProfileVertex>> Lods; std::vector<double> LodMaxDeviation; };
struct FRailInstallDesc { double Inclination = 0; double SeatPadThickness = 0; double MaxWidthMismatch = 0.002; };
struct FSectionVertex { double W = 0, Z = 0; EAnchor Anchor = EAnchor::Track; EProfileEdge Edge = EProfileEdge::Hard; std::uint8_t Region = 0; };
struct FTrackbedSectionDesc { std::vector<FSectionVertex> TopSurface; bool bSleeperBottomDatum = false; double TileAlong = 1, TileAcross = 1; };
struct FInstanceAssetDesc { std::uint32_t AssetSlot = 0; std::array<double,3> AnchorOffset{}; std::array<double,4> AssetToTrack{0,0,0,1}; };
struct FSleeperLayoutDesc { double Spacing = 0, GridOffset = 0, Height = 0; std::uint64_t Seed = 0; std::vector<FInstanceAssetDesc> Variants; };
struct FFastenerDesc { FInstanceAssetDesc Asset; std::vector<std::array<double,2>> SeatOffsets; bool bMirrorLeft = true; };
}
```

Build 004.4 adds `FRailMeshDesc` / `FRailMeshLodDesc` (API_SPECIFICATION §3.1a). The adapter fills these from the UE assets on the game thread (meters stay meters; asset-local centimetre offsets in meshes are converted with `Railway::Units::ToMeters`).

## 10. Synthetic presets (004.2)

`ERailwayPreviewPreset` generates `FRailwayAlignmentData` in C++, all values synthetic and labelled as such: `Straight100m`, `Curve1km` (straight–clothoid–arc–clothoid–straight), `SynthR60` (the Python reference fixture SYNTH-R60: 290 m, R = 60/120 m arcs, 2.5 %/−1.5 % grades, 55 mm cant; this is **not** RailwayTrack's J1 fixture, which is 370 m with R = 200 m), `Mixed10km`, `Long50km`, `Long100km` (benchmark scenes), `GradeAndCant` (crest/sag with cant ramps both signs), `Gauge` variants (synthetic 0.75/1.0/1.435/1.668 m nominal gauges with synthetic e and d_G for visual comparison only). The synthetic rail profile `SYNTH_RailA` and trackbed `SYNTH_BedA` reproduce the Python reference so C++ and Python fixtures agree.

**Synthetic test assets.** The plugin keeps `CanContainContent: false`. RR-UE-DEF-01 constructs five transient definitions and uses the Engine BasicShapes Cube for the sleeper and fastener. The synthetic sleeper measures 2 × 0.22 × 0.15 m with 0.65 m spacing. The clip offset of 0.06 m is a test choice. See [import](PROFILE_IMPORT.md) for a profile example. No dimensions represent a real railway.
