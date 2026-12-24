# RailwayGeo — API specification

Status: Build 005.1 specification (proposed, revised after CORE-REV, GEO-REV and TRK-REV findings). Signatures are design targets for Build 005.2+; names may change in review, semantics are binding once approved. No Blueprint interfaces are introduced (scope rule).

## 0. Conventions

- Engine-free code: namespace `Railway::Geo`, folder `GeoCore/`, standard C++20 only. Fixed-width types `std::int32_t`, `std::uint8_t`, `std::uint64_t` (as in `TrackTypes.h`), Geo-owned value types (`FGeoVec2`, `FGeoVec3`, `FGeoBox2`) so nothing shadows UE typedefs. `GeoCore/GeoCoreApi.h` provides the `RAILWAYGEO_API` fallback macro (TrackCoreApi.h pattern). Allowed RailwayCore headers: `RailwayUnits.h`, `RailwayMath.h`; `RailwayLogging.h` is forbidden in GeoCore.
- `Scripts/Test-GeoCore.ps1` (005.2) compiles GeoCore standalone with `/std:c++20 /fp:precise /W4 /WX` and the Test-TrackCore forbidden-token rules plus `\bFBox\w*`; define `RAILWAYGEO_STANDALONE_TESTS`.
- Units in names: `...Rad`, `...Deg` (I/O only), `...M`, `...Cm` (GeoUnreal only). Degrees from definitions are converted once in GeoUnreal (`Railway::Units` helpers).
- Status: fallible functions return `TGeoResult<T>`; no exceptions; every function validates inputs (finite, ranges) or documents a precondition enforced by a factory.

## 1. Status and result

```cpp
namespace Railway::Geo {
enum class EGeoStatus : std::uint8_t {
  Ok, InvalidInput, OutOfDomain, NoGeographicReference, NoData, OutsideCoverage, NotResident, Cancelled, NotImplemented };

template <class T> class TGeoResult {        // value present only when IsOk(); no default-constructed "invalid" T needed
public:
  static TGeoResult Success(T Value);
  static TGeoResult Failure(EGeoStatus Status);
  bool IsOk() const; EGeoStatus Status() const;
  const T& Value() const;                    // precondition IsOk()
private:
  std::optional<T> Storage; EGeoStatus Code;
};
}
```

Import-side outcomes (`IoError`, `FormatError`, `CrsUnknown`, `VerticalCrsUnknown`, `TransformUnavailable`, `GridUnavailable`, `LicenseMissing`, `LimitExceeded`) live in RailwayGeoImport as `EGeoImportStatus` plus an issue list (`severity, code, message, location`) following the `RenderStatus.h`/`ERenderIssueCode` pattern. Names follow existing modules (`IsOk`, `InvalidInput`).

## 2. GeoCore — geodesy

```cpp
struct FGeoVec2 { double X, Y; };  struct FGeoVec3 { double X, Y, Z; };
struct FGeoBox2 { FGeoVec2 Min, Max; bool IsValid() const; };
class FEllipsoid { public: static FEllipsoid Grs80(); static FEllipsoid Wgs84();
                   static TGeoResult<FEllipsoid> Create(double SemiMajorAxisM, double InverseFlattening);
                   double A() const; double E2() const; double ThirdFlattening() const;
                   double PrimeVerticalRadiusM(double LatRad) const; double MeridianRadiusM(double LatRad) const;
                   double GaussianRadiusM(double LatRad) const; };
struct FGeoPoint { double LatRad, LonRad, HeightM; };   // datum/height kind given by the caller's CRS (see §3 preconditions)
struct FGridFactors { double ConvergenceRad; double PointScale; };  // convergence > 0 east of CM; true azimuth = grid bearing + convergence

TGeoResult<FGeoVec3>  GeodeticToEcef(const FEllipsoid&, const FGeoPoint&);        // InvalidInput: non-finite, |lat| > pi/2
TGeoResult<FGeoPoint> EcefToGeodetic(const FEllipsoid&, const FGeoVec3&);         // OutOfDomain within ~43 km of centre
TGeoResult<FGeoVec3>  EcefToEnu(const FEllipsoid&, const FGeoPoint& Origin, const FGeoVec3& Ecef);
TGeoResult<FGeoVec3>  EnuToEcef(const FEllipsoid&, const FGeoPoint& Origin, const FGeoVec3& Enu);

class FTransverseMercator {               // Krüger order 6, |dLon| <= 10 deg; immutable after Create
public:
  static TGeoResult<FTransverseMercator> Create(const FEllipsoid&, double Lat0Rad, double Lon0Rad,
                                                double K0 /*unitless*/, double FalseEastingM, double FalseNorthingM);
  TGeoResult<FGeoVec2>     Forward(double LatRad, double LonRad) const;
  TGeoResult<FGeoVec2>     Inverse(double EastingM, double NorthingM) const;
  TGeoResult<FGridFactors> Factors(double LatRad, double LonRad) const;   // PointScale includes K0
};
```

## 3. GeoCore — route frame

```cpp
enum class ERouteProjectionScaleMode : std::uint8_t { Ellipsoid, GroundAtOrigin };
struct FRouteFrameSpec {
  bool       bHasGeographicReference;
  FEllipsoid Ellipsoid;                 // of GeographicCrs
  double     OriginLatRad, OriginLonRad;
  double     OriginHeightM;             // H0 in the route vertical CRS
  double     HeadingRad;                // clockwise from true north to +X
  double     ProjectionScaleFactor;     // stored K0 (1.0 for Ellipsoid); never derived here
};
class FRouteFrame {                      // value type, immutable, thread-safe; no default constructor
public:
  static TGeoResult<FRouteFrame> Create(const FRouteFrameSpec&);   // validates ranges, 0.999 < K0 < 1.001
  // Precondition: point is in the route's geographic CRS and vertical CRS (import converts beforehand).
  TGeoResult<FGeoVec3>  FromGeographic(const FGeoPoint&) const;    // -> X, Y, Z (m)
  TGeoResult<FGeoPoint> ToGeographic(const FGeoVec3& RouteM) const;
  // DirectionInRouteFrameRad = RailwayTrack psi of a tangent (clockwise from +X). Returns psi_route + theta + gamma.
  TGeoResult<double>       TrueAzimuth(const FGeoVec3& RouteM, double DirectionInRouteFrameRad) const;
  TGeoResult<FGridFactors> Distortion(const FGeoVec3& RouteM) const;
};
```

Unreferenced routes (`bHasGeographicReference = false`) create a frame whose geographic functions return `NoGeographicReference`. Datum and vertical conversions are not inside `FRouteFrame`; in Shipping, data were converted at import; in the editor `ICrsTransformer` handles conversion.

## 4. GeoCore — rasters, height fields, tiles

```cpp
enum class ESampleConvention : std::uint8_t { PixelIsArea, PixelIsPoint };
struct FRasterGridSpec { double OriginEastingM, OriginNorthingM, CellXM, CellYM; std::int32_t Width, Height; ESampleConvention Convention; };
class FRasterView {      // non-owning view over float/int16/uint16 storage + NoData
public:
  static TGeoResult<FRasterView> Create(const FRasterGridSpec&, std::span<const float>, std::optional<double> NoData);
  static TGeoResult<FRasterView> Create(const FRasterGridSpec&, std::span<const std::int16_t>, std::optional<double> NoData);
  static TGeoResult<FRasterView> Create(const FRasterGridSpec&, std::span<const std::uint16_t>, std::optional<double> NoData);
  // storage must outlive the view; size must equal Width*Height (else InvalidInput)
  TGeoResult<double>   SampleBilinear(double EastingM, double NorthingM) const;   // NoData/OutsideCoverage, never extrapolates
  TGeoResult<FGeoVec2> SamplePosition(std::int32_t I, std::int32_t J) const;
};
class FRasterMosaic {   // samples across neighbouring source tiles of one grid (MATHEMATICS §7.1)
public:
  static TGeoResult<FRasterMosaic> Create(std::span<const FRasterView> Tiles);   // same cell size/convention, aligned origins, no overlaps with differing values
  TGeoResult<double> SampleBilinear(double EastingM, double NorthingM) const;
};

struct FTerrainTileKey { std::int32_t Level, Ix, Iy; friend bool operator==(const FTerrainTileKey&, const FTerrainTileKey&) = default;
                         std::uint64_t StableHash() const; };   // FNV-1a 64 over little-endian Level, Ix, Iy; manifest use only
struct FTerrainLevel   { double CellM; std::int32_t TileSamples; };
class FTerrainGrid {
public:
  static TGeoResult<FTerrainGrid> Create(double OriginXM, double OriginYM, std::span<const FTerrainLevel>); // validates: cells > 0, nesting x4, count <= 8
  TGeoResult<FTerrainTileKey> TileForPoint(std::int32_t Level, double XM, double YM) const; // range-checked before the int cast
  TGeoResult<FGeoBox2>        TileBounds(const FTerrainTileKey&) const;                       // incl. shared border
};

struct FHeightSample { double ZM; double AccuracyM; std::uint8_t Level; std::uint8_t Flags; /* Filled, Approximate */ };

// Snapshot model (CORE-REV-3): an IHeightField object never changes after publication.
class IHeightField {
public:
  virtual ~IHeightField() = default;
  virtual TGeoResult<FHeightSample> HeightAt(double XM, double YM) const = 0;   // route frame; thread-safe
  virtual bool Covers(const FGeoBox2& RouteBox, std::int32_t MinLevel) const = 0; // consistent with HeightAt of the same snapshot
  virtual std::uint64_t SnapshotId() const = 0;                                    // new data => new snapshot, new id
};
```

## 5. GeoUnreal

```cpp
UCLASS() class RAILWAYGEO_API URailwayGeoSubsystem : public UWorldSubsystem {
public:
  bool InitializeFromRoute(const URailwayRouteDefinition* Route, const FTransform& RouteToWorld, FText& OutError);
  TSharedPtr<const Railway::Geo::FRouteFrame, ESPMode::ThreadSafe> GetRouteFrame() const;   // null if unreferenced
  FVector RouteToWorldCm(const Railway::Geo::FGeoVec3& RouteM) const;   // RouteToWorld.TransformPosition(ToUnrealCentimeters(P))
  Railway::Geo::FGeoVec3 WorldCmToRoute(const FVector& WorldCm) const;
  TOptional<FGeoCoordinateDisplay> WorldToGeographicDisplay(const FVector& WorldCm) const;
  TSharedPtr<const Railway::Geo::IHeightField, ESPMode::ThreadSafe> GetHeightField() const; // current snapshot; may be partial
  URailwayTerrainStreamer* GetTerrainStreamer() const;
  uint32 GetGeneration() const;   // increments on re-initialization; in-flight jobs with an older generation are cancelled
};
```

- Caller: `ARailwayRouteAnchor` (GeoUnreal) on registration/BeginPlay with its actor transform ([EDITOR_INTEGRATION §1](EDITOR_INTEGRATION.md)). State is keyed by route `DefinitionId` so several anchors can coexist; from 005.2 the methods take the route id (the single-route form above is a sketch).
- `RouteToWorld` is the same rigid transform the track hosts of that route use (GEO-D21); the subsystem asserts scale 1.
- Terrain consistency (QA-REV-10): if `Route.Terrain.Geo != Route.Geo` or the manifest origin-group hash differs from the GeoDefinition, terrain initialization is refused with `OutError` (route-frame conversion still works).
- Re-initialization is allowed only outside play or with a generation bump that cancels jobs; shared pointers keep old frames/snapshots alive for running workers.
- `ALandscapeProxy::GetHeightAtLocation` is not used for authoritative queries.
- Optional interop helper for Epic's GeoReferencing plugin (compiled only if the project enables it) — COORDINATE_SYSTEMS §5.

## 6. RailwayGeoImport (UncookedOnly)

```cpp
class IGeoReader {
public:
  virtual FName Format() const = 0;
  virtual EGeoDetectConfidence Detect(const FGeoFileProbe& FirstBytesAndExtension) const = 0;
  virtual FGeoImportResult<FGeoFileMetadata> ReadMetadata(const FString& Path, const FGeoReadLimits&) const = 0;
  virtual FGeoImportResult<FGeoImportPayload> Read(const FString& Path, const FGeoImportOptions&, FGeoProgress&, const FGeoCancelToken&) const = 0;
};
class ICrsTransformer {                          // PROJ-backed in 005.3 (GEO-O03)
public:
  virtual FGeoImportResult<FCrsInfo> Describe(const FRailwayCrsReference&) const = 0;
  virtual FGeoImportResult<TUniquePtr<ICoordinateOperation>> Create(const FRailwayCrsReference& Src, const FRailwayCrsReference& Dst,
                                                                   const FCrsOperationPolicy& /*allow null, need grids, area*/) const = 0;
};
class ICoordinateOperation { public: virtual EGeoImportStatus TransformInPlace(TArrayView<Railway::Geo::FGeoVec3>) const = 0;
                                     virtual double AccuracyM() const = 0; virtual FString Description() const = 0; };
```

Parser and processing kernels are engine-free in `ImportCore/` (GEO_DATA_IMPORT §5.2). Payloads: vector features in source CRS, tiled raster access, chunked point-cloud iterators. Services: `ResampleToRouteGrid`, `BuildCorridorTiles`, `GridGroundPoints`, `SimplifyReferenceLine`, each with progress and cancellation.

## 7. Services for the Route Creation Wizard (RailwayEditor, later)

| Wizard input | RailwayGeo service |
|---|---|
| Name, country/region | `SuggestCrsForRegion(lat, lon)` → candidates from the registry's area of use, ranked; never auto-applied |
| Geographic origin | `ValidateOrigin`, `ConvertProjectedToGeographic(E, N, crs)` |
| Horizontal / vertical CRS | `ListCrs(filter)`, `DescribeCrs`, `CheckTransformAvailability(src, dst)` |
| Start height | `OriginHeightFromSource(source, lat, lon)` with accuracy; user confirms; recorded in `OriginHeightSource` (`AssignedByUser` if not from an official source) |
| Projection scale | `ComputeGroundScaleFactor(origin, h0_ell source)` → K0 + source record (refuses without geoid unless the user accepts an approximation) |
| Route heading | `HeadingFromGridBearing(bearing, crs, origin)` (ψ = β + γ_P), `HeadingFromReferenceLine(line)` |
| Terrain sources | `ProbeSourceFolder(path)` → formats, CRS, bounds, licence fields to fill |
| Corridor | `EstimateCorridor(referenceLine, halfWidths)` → tiles, memory and disk estimate (TERRAIN_STREAMING §2) |
| KML reference line | `ImportReferenceLine(file)` → route-frame polyline + accuracy class |
| Result | `CreateGeoDefinition`, `CreateTerrainDefinition` (transactional, undoable) |

## 8. Services for RailwayMap (Build 007)

| Need | API |
|---|---|
| Geographic bounds | `FRouteFrame::ToGeographic` on route bounds corners + densified edges → `FGeoBounds` (handles antimeridian) |
| Map coordinates | `IMapProjection` (`RouteFrameMap` metric, `WebMercatorMap` display, `GeographicMap`): `ToMap(FGeoVec3 route)`, `FromMap(FGeoVec2)` |
| Georeferenced images / orthophotos | `FGeoRasterImage { FRasterGridSpec; FRailwayCrsReference; texture }` + warp to route-frame-aligned texture tiles |
| Vector data, KML lines | vector payloads already in route frame after import |
| Terrain heights | `IHeightField` snapshot |
| Map tiles | `FMapTileKey {Z, X, Y}` (Web Mercator XYZ/WMTS) ↔ route-frame quads via the route frame |
| Coordinate queries | `WorldToGeographicDisplay`, `MapToWorld` |

Web Mercator positions are converted to route frame only for display overlays (GEO-D16).

## 9. Height interface location (GEO-O06)

RailwayCore owner recommendation (CORE-REV-8): keep `IHeightField` in RailwayGeo (default "no" for GEO-O06). The only consumer (RailwayEditor) depends on both modules anyway. Revisit only if a consumer that must not depend on RailwayGeo appears; conditions then: one interface (moved, not duplicated), std types only, Core-owned minimal status, snapshot semantics, `RailwayCore/Public/Contracts/`, standalone test, `FPSemantics = Precise` in RailwayCore.Build.cs if compiled code is added.

## 10. Names declared in later sub-builds

These names are referenced in the specification; their full declaration is part of the named sub-build.

| Name | Module | Content | Sub-build |
|---|---|---|---|
| `FCrsDescriptor` (`CrsDescriptor.h`) | GeoCore | engine-free mirror of `FRailwayCrsReference`: authority, code, kind, ellipsoid, unit, axis order | 005.2 |
| `FGeoCoordinateDisplay` | GeoUnreal | formatted lat/lon/H with CRS names (EDITOR_INTEGRATION §11) | 005.2 |
| `ERailwayLicenseIdScheme` | RailwayDefinitions | {Spdx, DlDe, Custom} for `FRailwayDataProvenance` | 005.2 |
| `FGeoImportResult<T>`, `EGeoDetectConfidence`, `FGeoFileProbe` | RailwayGeoImport | payload + issue list; format-detection confidence; probe summary | 005.4 |
| `FRailwayTerrainSourceUse`, `FRailwayCorridorSpec`, `FRailwayTerrainLevel` | RailwayDefinitions | fields as in DATA_DEFINITIONS §5 | 005.5 |
| `FRailwayLandscapeSettings` | RailwayDefinitions | quads per section, sections, components per block, Z policy per seam group, material | 005.7 |
| `URailwayTerrainStreamer`, `RequestHeights` | GeoUnreal | tile streamer and async batch height query (TERRAIN_STREAMING §5) | 005.8 |

## 005.3 native entry points

On the game thread obtain URailwayGeoSubsystem for the correct world and use
GetRouteFrame(DefinitionId). Its shared immutable snapshot contains the route
frame, both CRS references, heading and computed origin-group hash. RegisterRoute
again after native route or definition edits, including referenced asset changes.
A held snapshot describes its registration, even after subsequent edits.
The anchor transform itself is read live. Local and custom unsupported references
retain placement but return no geographic snapshot. Supported geographic EPSG
codes are 4258/4937 (GRS80) and 4326/4979 (WGS84). Only their horizontal
coordinates enter TM. The independent physical vertical CRS always governs Z.

GeographicToWorldCm takes FGeoPoint (radians and route height in metres).
WorldToGeographic returns that point, grid factors and unit vectors in world
axes. Grid north uses route angle −heading, true north uses −heading − γ.
Use Frame.FromGeographic / ToGeographic for route metres. In uncooked code
use ICrsTransformer::Make(), Describe and Create in CrsTransformer.h.
TransformInPlace uses X longitude degrees, Y latitude degrees for normalized
geographic input, or X easting, Y northing in projected units. Convert angles
at this boundary. For example convert 25832+7837 to 4258+7837 before entering
an ETRS89/DHHN2016 frame. Set bRequireHeight for 3D operations. For matching
physical heights a 2D horizontal transform preserves Z. Never pass ellipsoidal
height straight to a physical frame. HeadingFromGridBearing accepts radians
at a base-datum point in ETRS89 or WGS84 UTM or DHDN GK 2–5. Add convergence
once, before storing HeadingRadians. Test availability via Create and inspect
Status before use. See [policy and resources](THIRD_PARTY_DEPENDENCIES.md).

## 005.4 vector import entry points

Implemented in Build 005.4. All of them are editor-only: `RailwayGeoImport` is UncookedOnly and `RailwayGeoEditor` is Editor.
See [VECTOR_IMPORT_QUICKSTART](VECTOR_IMPORT_QUICKSTART.md) for the workflow.

| Layer | Entry point | Notes |
|---|---|---|
| ImportCore (engine-free, `Railway::Geo`) | `ReadVector(bytes, format, options, inflate)`, `ReadKml/Kmz/GeoJson/Gpx/Csv`, `DetectVectorFormat`, `ValidateVectorDataset`, `FPolylineCorridor` | standard C++, returns `FGeoVectorDataset` with `FGeoImportReport` (status + rule-coded issues); limits in `FGeoVectorReadLimits` |
| RailwayGeoImport | `ProbeVectorFile(path, settings)` | format, stated/effective CRS, counts, heights, bounds, SHA-256; no transformation |
| RailwayGeoImport | `ImportVectorFile(path, settings, geo, gridPath)` → `FVectorImportOutput` | CRS via `ICrsTransformer` only; route frame of the GeoDefinition; `Status != Ok` ⇒ empty data plus diagnostics |
| RailwayGeoImport | `BuildVectorCorridor(data, featureId, halfWidthM, geo, error)` → `FVectorCorridorRegion` | `Contains`, `Intersects(routeBox)`, route bounds, segment quads, geographic envelope in the route 2D CRS |
| RailwayGeoImport | `HashVectorSettings`, `Sha256OfBytes`, `VectorImporterVersion` | reimport triggers |
| RailwayGeoEditor | `FGeoVectorImportService::Probe/Import/Reimport/SaveSource/IsOutOfDate/Draw/DrawCorridor/ClearDrawing/MatchingRoutes` | `Import` publishes atomically through `IGeoAssetWriter::CreateGeoSource`; `Reimport` validates a transient copy before a transactional update |
| RailwayGeoEditor | `URailwayGeoDataSettings::ResolveDataRoot/SetDataRoot/Redacted` | per-user data roots; `-RailwayGeoDataRoot=Key=Path` overrides |
| RailwayDefinitions | `FRailwayVectorSettings`, `FRailwayVectorData`, `FRailwayVectorFeature/Part/Ring`, `FRailwayGeoDiagnostic`; `URailwayGeoSourceDefinition::VectorData` | data contract; `VectorData` is editor-only data and is only valid for Kind `VectorReference` |

Ring arrays are parallel: `SourceCoordinates` (source axes, X = lon/E), `VertexFlags`
(`HasSourceHeightFlag`, `DensifiedFlag`), `RouteMeters` (route frame, Z = H − H0 only if
the part has `bHasRouteHeight`) and optional `Times`. World placement always goes through
`URailwayGeoSubsystem::RouteToWorldCm` of each anchor. Imported data never moves an
anchor and never creates track elements (GEO-D11).
