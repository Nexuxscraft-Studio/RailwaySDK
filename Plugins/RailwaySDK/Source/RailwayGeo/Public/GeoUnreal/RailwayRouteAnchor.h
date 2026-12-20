#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "RailwayRouteAnchor.generated.h"

class URailwayRouteDefinition;

/** Non-spatial placement owner. Keep outside switchable data layers. */
UCLASS()
class RAILWAYGEO_API ARailwayRouteAnchor : public AActor
{
	GENERATED_BODY()

public:
	ARailwayRouteAnchor();

	UPROPERTY(EditAnywhere, Category="Railway")
	TSoftObjectPtr<URailwayRouteDefinition> Route;

	/** Call after changing Route in native code. */
	bool RegisterRoute(FText& OutError);
	virtual void PostRegisterAllComponents() override;
	virtual void PostUnregisterAllComponents() override;
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

#if WITH_EDITOR
	virtual bool CanChangeIsSpatiallyLoadedFlag() const override { return false; }
	virtual EDataValidationResult IsDataValid(FDataValidationContext& Context) const override;
	virtual void PostEditChangeProperty(FPropertyChangedEvent& Event) override;
#endif

private:
	void RefreshRoute();
	void RemoveRoute();
};
