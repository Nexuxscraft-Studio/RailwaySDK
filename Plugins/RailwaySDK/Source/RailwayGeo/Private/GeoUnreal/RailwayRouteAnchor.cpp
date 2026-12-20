#include "GeoUnreal/RailwayRouteAnchor.h"
#include "GeoUnreal/RailwayGeoSubsystem.h"
#include "Components/SceneComponent.h"
#include "Engine/World.h"
#include "RailwayDefinitions.h"
#if WITH_EDITOR
#include "Misc/DataValidation.h"
#endif

ARailwayRouteAnchor::ARailwayRouteAnchor()
{
	SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("RouteOrigin")));
#if WITH_EDITORONLY_DATA
	bIsSpatiallyLoaded = false;
#endif
}

bool ARailwayRouteAnchor::RegisterRoute(FText& OutError)
{
	if (auto* Geo = UWorld::GetSubsystem<URailwayGeoSubsystem>(GetWorld()))
	{
		return Geo->RegisterAnchor(this, OutError);
	}
	OutError = FText::FromString(TEXT("Missing RailwayGeo world subsystem."));
	return false;
}

void ARailwayRouteAnchor::RemoveRoute()
{
	if (auto* Geo = UWorld::GetSubsystem<URailwayGeoSubsystem>(GetWorld()))
	{
		Geo->UnregisterAnchor(this);
	}
}

void ARailwayRouteAnchor::RefreshRoute()
{
	FText Error;
	if (!RegisterRoute(Error))
	{
		UE_LOG(LogTemp, Warning, TEXT("%s: %s"), *GetPathName(), *Error.ToString());
	}
}

void ARailwayRouteAnchor::PostRegisterAllComponents()
{
	Super::PostRegisterAllComponents();
	if (!IsTemplate() && !Route.IsNull() && UWorld::GetSubsystem<URailwayGeoSubsystem>(GetWorld()))
	{
		RefreshRoute();
	}
}

void ARailwayRouteAnchor::PostUnregisterAllComponents()
{
	RemoveRoute();
	Super::PostUnregisterAllComponents();
}

void ARailwayRouteAnchor::BeginPlay()
{
	Super::BeginPlay();
	RefreshRoute();
}

void ARailwayRouteAnchor::EndPlay(const EEndPlayReason::Type Reason)
{
	RemoveRoute();
	Super::EndPlay(Reason);
}

#if WITH_EDITOR
void ARailwayRouteAnchor::PostEditChangeProperty(FPropertyChangedEvent& Event)
{
	Super::PostEditChangeProperty(Event);
	if (!IsTemplate() && Event.GetMemberPropertyName() == GET_MEMBER_NAME_CHECKED(ARailwayRouteAnchor, Route))
	{
		RefreshRoute();
	}
}

EDataValidationResult ARailwayRouteAnchor::IsDataValid(FDataValidationContext& Context) const
{
	const auto Result = Super::IsDataValid(Context);
	FText Error;
	bool bLandscape = false;
	const auto* Definition = Route.LoadSynchronous();
	if (!URailwayGeoSubsystem::ValidateRoute(Definition, GetActorTransform(), bLandscape, Error))
	{
		Context.AddError(Error);
		return EDataValidationResult::Invalid;
	}
	if (const auto* Geo = UWorld::GetSubsystem<URailwayGeoSubsystem>(GetWorld()))
	{
		if (Geo->HasOtherAnchor(Definition->DefinitionId, this))
		{
			Context.AddError(FText::FromString(TEXT("Duplicate route anchor.")));
			return EDataValidationResult::Invalid;
		}
	}
	return Result == EDataValidationResult::Invalid ? Result : EDataValidationResult::Valid;
}
#endif
