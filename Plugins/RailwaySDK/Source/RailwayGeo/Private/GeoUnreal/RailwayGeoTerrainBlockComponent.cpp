#include "GeoUnreal/RailwayGeoTerrainBlockComponent.h"
#include "GeoUnreal/RailwayGeoSubsystem.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#if WITH_EDITOR
#include "Misc/DataValidation.h"
#endif

FTransform URailwayGeoTerrainBlockComponent::ExpectedRouteLocalCm() const
{
	return FTransform(FVector(MinRouteMeters.X * 100.0, MinRouteMeters.Y * 100.0, SeamLocationZMeters * 100.0));
}

bool URailwayGeoTerrainBlockComponent::ValidatePlacement(const URailwayGeoSubsystem& Registry, FText& OutError) const
{
	const AActor* Owner = GetOwner();
	if (!Owner || RouteDefinitionId.IsNone() || !(CellSizeMeters > 0.0) || !(ScaleZ > 0.0))
	{
		OutError = FText::FromString(TEXT("Incomplete Railway terrain block record."));
		return false;
	}
	const FTransform Actual(Owner->GetActorQuat(), Owner->GetActorLocation());
	if (!Registry.ValidatePlacement(RouteDefinitionId, Actual, ExpectedRouteLocalCm(), OutError))
	{
		return false;
	}
	const FVector Scale = Owner->GetActorScale3D();
	if (!FMath::IsNearlyEqual(Scale.X, CellSizeMeters * 100.0, 1.e-9) || !FMath::IsNearlyEqual(Scale.Y, CellSizeMeters * 100.0, 1.e-9)
		|| Scale.Z != ScaleZ)
	{
		OutError = FText::FromString(TEXT("Landscape scale differs from the recorded cell size or seam-group Scale.Z."));
		return false;
	}
	return true;
}

#if WITH_EDITOR
EDataValidationResult URailwayGeoTerrainBlockComponent::IsDataValid(FDataValidationContext& Context) const
{
	EDataValidationResult Result = Super::IsDataValid(Context);
	if (GeneratorVersion < OldestSupportedGeneratorVersion || GeneratorVersion > CurrentGeneratorVersion || LayoutHash.IsEmpty() || GeneratedHash.IsEmpty())
	{
		Context.AddError(FText::FromString(TEXT("Railway terrain block record is missing or from an unsupported generator.")));
		return EDataValidationResult::Invalid;
	}
	const auto* Registry = UWorld::GetSubsystem<URailwayGeoSubsystem>(GetWorld());
	FText Error;
	// Actor-level check works for external actor packages; without a registered anchor it is unverified.
	if (Registry && Registry->GetRouteToWorld(RouteDefinitionId) && !ValidatePlacement(*Registry, Error))
	{
		Context.AddError(Error);
		return EDataValidationResult::Invalid;
	}
	return Result == EDataValidationResult::Invalid ? Result : EDataValidationResult::Valid;
}
#endif
