#pragma once
// Uncooked vector import (Build 005.4): reads KML/KMZ/GeoJSON/GPX/CSV through the
// engine-free ImportCore, transforms with ICrsTransformer (005.3) and the route
// frame of a GeoDefinition, and returns RailwayDefinitions payloads. Never
// creates or modifies assets (EDITOR_INTEGRATION §2); RailwayGeoEditor does.
#include "CoreMinimal.h"
#include "RailwayGeoDefinitionTypes.h"
#include "ImportCore/GeoImportStatus.h"

class URailwayGeoDefinition;

namespace Railway::Geo
{
/** Bump when the produced VectorData changes for identical input (reimport trigger). */
constexpr int32 VectorImporterVersion = 1;

struct FVectorFileProbe
{
    EGeoImportStatus Status = EGeoImportStatus::Ok;
    ERailwayVectorFormat Format = ERailwayVectorFormat::Auto;
    /** What the file or its format states; empty Authority when nothing (CSV). */
    FRailwayCrsReference StatedHorizontalCrs;
    FString CrsEvidence;
    /** CRS that an import with the given settings would use; Kind None when unresolved. */
    FRailwayCrsReference EffectiveHorizontalCrs;
    FRailwayCrsReference EffectiveVerticalCrs;
    int32 FeatureCount = 0;
    TMap<ERailwayVectorGeometryKind, int32> KindCounts;
    int32 FeaturesWithHeights = 0;
    FBox2D SourceBounds = FBox2D(ForceInit);
    TArray<FRailwayGeoDiagnostic> Diagnostics;
    FString Sha256;
    int64 SizeBytes = 0;
};

struct FVectorImportOutput
{
    EGeoImportStatus Status = EGeoImportStatus::Ok;
    FRailwayVectorData Data;
    FRailwayCrsReference HorizontalCrs;
    FRailwayCrsReference VerticalCrs;
    FBox2D SourceBounds = FBox2D(ForceInit);
    FString Sha256;
    int64 SizeBytes = 0;
    FString SettingsHash;
    /** Same list as Data.Diagnostics; also filled on failure. */
    TArray<FRailwayGeoDiagnostic> Diagnostics;
};

/** Reads and validates a file without transforming it. */
RAILWAYGEOIMPORT_API FVectorFileProbe ProbeVectorFile(const FString& AbsolutePath, const FRailwayVectorSettings& Settings);

/**
 * Full import into the route frame of Geo. GeoidGridAbsolutePath is the resolved file of
 * Settings.GeoidGrid* (empty when not configured). Deterministic for identical inputs.
 */
RAILWAYGEOIMPORT_API FVectorImportOutput ImportVectorFile(const FString& AbsolutePath, const FRailwayVectorSettings& Settings,
    const URailwayGeoDefinition& Geo, const FString& GeoidGridAbsolutePath = FString());

/** SHA-256 of the canonical text export of the settings (reimport trigger). */
RAILWAYGEOIMPORT_API FString HashVectorSettings(const FRailwayVectorSettings& Settings);
RAILWAYGEOIMPORT_API FString Sha256OfBytes(TConstArrayView<uint8> Bytes);

/**
 * Spatial import region around one imported line for later DGM, GeoTIFF and LiDAR imports
 * (005.5/005.6). Route-frame capsule union plus its geographic envelope.
 */
struct RAILWAYGEOIMPORT_API FVectorCorridorRegion
{
    FString FeatureId;
    double HalfWidthMeters = 0;
    double CentrelineLengthMeters = 0;
    FBox2D RouteBoundsMeters = FBox2D(ForceInit);
    /** Route-frame centrelines (one per LineString part, m). */
    TArray<TArray<FVector2D>> CentrelinesMeters;
    /** Closed route-frame outline of every segment rectangle (m). */
    TArray<TArray<FVector2D>> SegmentQuadsMeters;
    /** Longitude/latitude in degrees of RouteBoundsMeters with densified edges, in the route geographic CRS. */
    TArray<FVector2D> GeographicEnvelopeDegrees;
    FBox2D GeographicBoundsDegrees = FBox2D(ForceInit);
    FRailwayCrsReference GeographicCrs;

    /** Distance to the nearest centreline <= HalfWidthMeters. */
    bool Contains(const FVector2D& RouteMeters) const;
    /** Any part of the route-frame box lies inside the corridor (tile selection). */
    bool Intersects(const FBox2D& RouteBox) const;
};

/** Builds the corridor around all LineString parts of FeatureId (parts joined in order). */
RAILWAYGEOIMPORT_API TOptional<FVectorCorridorRegion> BuildVectorCorridor(const FRailwayVectorData& Data, const FString& FeatureId,
    double HalfWidthMeters, const URailwayGeoDefinition& Geo, FString& OutError);
}
