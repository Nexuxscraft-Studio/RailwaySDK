#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "GeoCore/GeoTypes.h"
#include "RailwayGeoSubsystem.generated.h"

class ARailwayRouteAnchor;
class URailwayRouteDefinition;

/** World-local, game-thread registry. No second placement is stored for anchored routes. */
UCLASS()
class RAILWAYGEO_API URailwayGeoSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual void Deinitialize() override;

	bool RegisterAnchor(ARailwayRouteAnchor* Anchor, FText& OutError);
	void UnregisterAnchor(ARailwayRouteAnchor* Anchor);
	bool HasOtherAnchor(FName Id, const ARailwayRouteAnchor* Anchor) const;
	static bool ValidateRoute(const URailwayRouteDefinition* Route, const FTransform& Placement,
		bool& bLandscape, FText& OutError);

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
	};

	TMap<FName, FEntry> Routes;
};
