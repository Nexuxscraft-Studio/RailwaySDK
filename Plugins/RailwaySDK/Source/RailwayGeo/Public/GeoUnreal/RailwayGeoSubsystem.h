#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "GeoCore/RouteFrame.h"
#include "RailwayGeoDefinitionTypes.h"
#include "RailwayGeoSubsystem.generated.h"

class ARailwayRouteAnchor;
class URailwayRouteDefinition;
class URailwayGeoDefinition;

/** Snapshot of the registered origin group. Input heights are always in VerticalCrs. */
struct FRailwayGeoFrame
{
	Railway::Geo::FRouteFrame Frame;
	FRailwayCrsReference GeographicCrs;
	FRailwayCrsReference VerticalCrs;
	FString OriginGroupHash;
	double HeadingRad;
};

struct FRailwayWorldGeography
{
	Railway::Geo::FGeoPoint Geographic;
	Railway::Geo::FGridFactors Factors;
	FVector TrueNorthWorld;
	FVector GridNorthWorld;
};
/** World-local, game-thread registry. No second placement is stored for anchored routes. */
UCLASS()
class RAILWAYGEO_API URailwayGeoSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	TSharedPtr<const FRailwayGeoFrame> GetRouteFrame(FName Id) const;
	TOptional<FVector> GeographicToWorldCm(FName Id, const Railway::Geo::FGeoPoint& Point) const;
	TOptional<FRailwayWorldGeography> WorldToGeographic(FName Id, const FVector& WorldCm) const;

	virtual void Deinitialize() override;

	bool RegisterAnchor(ARailwayRouteAnchor* Anchor, FText& OutError);
	void UnregisterAnchor(ARailwayRouteAnchor* Anchor);
	bool HasOtherAnchor(FName Id, const ARailwayRouteAnchor* Anchor) const;
	static bool ValidateRoute(const URailwayRouteDefinition* Route, const FTransform& Placement,
		bool& bLandscape, FText& OutError);
	/** World-independent snapshot (EDITOR_INTEGRATION §2 MakeRouteFrame). Null for local, custom or unsupported CRS. */
	static TSharedPtr<const FRailwayGeoFrame> MakeGeoFrame(const URailwayGeoDefinition& Geo, FText& OutError);

	TOptional<FTransform> GetRouteToWorld(FName Id) const;
	TOptional<FVector> RouteToWorldCm(FName Id, const Railway::Geo::FGeoVec3& RouteM) const;
	TOptional<Railway::Geo::FGeoVec3> WorldCmToRoute(FName Id, const FVector& WorldCm) const;
	bool ValidatePlacement(FName Id, const FTransform& ActualWorld,
		const FTransform& ExpectedRouteLocalCm, FText& OutError) const;

private:
	struct FEntry
	{
		TWeakObjectPtr<ARailwayRouteAnchor> Anchor;
		FSoftObjectPath RoutePath;
		bool bLandscape;
		TSharedPtr<const FRailwayGeoFrame> Geography;
	};

	TMap<FName, FEntry> Routes;
};
