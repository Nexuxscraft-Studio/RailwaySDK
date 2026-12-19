#include "RailwayDefinitions.h"

#include "RailwayUnits.h"
#if WITH_EDITOR
#include "Misc/DataValidation.h"
#include "Misc/PackageName.h"
#endif

namespace
{
using namespace Railway::Units;

struct FDefinitionChecks
{
	TArray<FText>& Errors;

	void Require(bool Condition, const TCHAR* Message) const
	{
		if (!Condition)
		{
			Errors.Add(FText::FromString(Message));
		}
	}

	void Name(const TCHAR* Field, FName Value) const
	{
		if (Value.IsNone() || Value.ToString().TrimStartAndEnd().IsEmpty())
		{
			Errors.Add(FText::FromString(FString(Field) + TEXT(" is required.")));
		}
	}

	template<typename Tag>
	void Positive(const TCHAR* Field, TQuantity<Tag> Quantity) const
	{
		if (!FMath::IsFinite(Quantity.Value) || Quantity.Value <= 0)
		{
			Errors.Add(FText::FromString(FString(Field) + TEXT(" must be finite and positive.")));
		}
	}

	void Ids(const TCHAR* Field, const TArray<FName>& Values) const
	{
		TSet<FName> Seen;
		for (int32 Index = 0; Index < Values.Num(); ++Index)
		{
			const FName Value = Values[Index];
			if (Value.IsNone() || Value.ToString().TrimStartAndEnd().IsEmpty() || Seen.Contains(Value))
			{
				Errors.Add(FText::FromString(FString::Printf(TEXT("%s[%d] requires a non-empty, unique ID."), Field, Index)));
			}
			Seen.Add(Value);
		}
	}

	template<typename T>
	void References(const TCHAR* Field, const TArray<TSoftObjectPtr<T>>& Values) const
	{
		for (int32 Index = 0; Index < Values.Num(); ++Index)
		{
			if (Values[Index].IsNull())
			{
				Errors.Add(FText::FromString(FString::Printf(TEXT("%s[%d] requires an asset reference."), Field, Index)));
			}
		}
	}
};
}

FPrimaryAssetId URailwayDefinition::GetPrimaryAssetId() const
{
	if (DefinitionId.IsNone())
	{
		return {};
	}
	const UClass* Type = GetClass();
	while (Type->GetSuperClass() != URailwayDefinition::StaticClass() && Type != URailwayDefinition::StaticClass())
	{
		Type = Type->GetSuperClass();
	}
	return FPrimaryAssetId(Type->GetFName(), DefinitionId);
}

bool URailwayDefinition::Validate(TArray<FText>& Errors) const
{
	Errors.Reset();
	const FDefinitionChecks Check{Errors};
	Check.Name(TEXT("DefinitionId"), DefinitionId);
	Check.Require(!DisplayName.IsEmptyOrWhitespace(), TEXT("DisplayName is required."));
	Check.Require(SchemaVersion == 1, TEXT("SchemaVersion must be 1."));
	ValidateFields(Errors);
	return Errors.IsEmpty();
}

void URailwayDefinition::ValidateFields(TArray<FText>& Errors) const
{
}

#if WITH_EDITOR
EDataValidationResult URailwayDefinition::IsDataValid(FDataValidationContext& Context) const
{
	const EDataValidationResult Parent = Super::IsDataValid(Context);
	TArray<FText> Errors;
	Validate(Errors);
	auto CheckTarget = [&Errors](const auto& Reference, const TCHAR* Field)
	{
		if (!Reference.IsNull() && !Reference.IsValid() &&
			(!FPackageName::DoesPackageExist(Reference.ToSoftObjectPath().GetLongPackageName()) || !Reference.LoadSynchronous()))
		{
			Errors.Add(FText::FromString(FString::Printf(TEXT("%s cannot resolve %s."), Field, *Reference.ToString())));
		}
	};
	if (const auto* RouteAsset = Cast<URailwayRouteDefinition>(this))
	{
		CheckTarget(RouteAsset->Geo, TEXT("Geo"));
	}
	if (const auto* Network = Cast<URailwayTrackNetworkDefinition>(this))
	{
		CheckTarget(Network->Route, TEXT("Route"));
	}
	if (!Errors.IsEmpty())
	{
		for (const FText& Error : Errors)
		{
			Context.AddError(Error);
		}
		return EDataValidationResult::Invalid;
	}
	return Parent == EDataValidationResult::Invalid ? Parent : EDataValidationResult::Valid;
}
#endif

void URailwayRouteDefinition::ValidateFields(TArray<FText>& Errors) const
{
	const FDefinitionChecks Check{Errors};
	Check.Require(!Geo.IsNull(), TEXT("Geo is required."));
}

void URailwayGeoDefinition::ValidateFields(TArray<FText>& Errors) const
{
	const FDefinitionChecks Check{Errors};
	Check.Require(FMath::IsFinite(LatitudeDegrees) && FMath::Abs(LatitudeDegrees) <= 90, TEXT("LatitudeDegrees must be in [-90, 90]."));
	Check.Require(FMath::IsFinite(LongitudeDegrees) && FMath::Abs(LongitudeDegrees) <= 180, TEXT("LongitudeDegrees must be in [-180, 180]."));
	Check.Require(FMath::IsFinite(ElevationMeters), TEXT("ElevationMeters must be finite."));
	Check.Require(FMath::IsFinite(HeadingRadians), TEXT("HeadingRadians must be finite."));
	Check.Require(!CRS.TrimStartAndEnd().IsEmpty(), TEXT("CRS is required."));
	Check.Require(!VerticalDatum.TrimStartAndEnd().IsEmpty(), TEXT("VerticalDatum is required."));
}

void URailwayTrackDefinition::ValidateFields(TArray<FText>& Errors) const
{
	const FDefinitionChecks Check{Errors};
	Check.Name(TEXT("TrackType"), TrackType);
	Check.Name(TEXT("RailProfile"), RailProfile);
	Check.Name(TEXT("SleeperType"), SleeperType);
	Check.Name(TEXT("Superstructure"), Superstructure);
}

void URailwayTrackRuleDefinition::ValidateFields(TArray<FText>& Errors) const
{
	const FDefinitionChecks Check{Errors};
	Check.Positive(TEXT("GaugeMeters"), FMeters(GaugeMeters));
	Check.Require(FMath::IsFinite(MinSpeedMetersPerSecond) && MinSpeedMetersPerSecond >= 0, TEXT("MinSpeedMetersPerSecond must be finite and non-negative."));
	Check.Positive(TEXT("MaxSpeedMetersPerSecond"), FMetersPerSecond(MaxSpeedMetersPerSecond));
	Check.Positive(TEXT("MinRadiusMeters"), FMeters(MinRadiusMeters));
	Check.Require(FMath::IsFinite(MaxGradeRatio) && MaxGradeRatio >= 0, TEXT("MaxGradeRatio must be finite and non-negative."));
	Check.Require(FMath::IsFinite(MaxCantMeters) && MaxCantMeters >= 0, TEXT("MaxCantMeters must be finite and non-negative."));
	Check.Require(MinSpeedMetersPerSecond <= MaxSpeedMetersPerSecond, TEXT("MinSpeedMetersPerSecond cannot exceed MaxSpeedMetersPerSecond."));
}

void URailwayTrackNetworkDefinition::ValidateFields(TArray<FText>& Errors) const
{
	const FDefinitionChecks Check{Errors};
	Check.Require(!Route.IsNull(), TEXT("Route is required."));
	Check.Ids(TEXT("NodeIds"), NodeIds);
	Check.Ids(TEXT("SegmentIds"), SegmentIds);
}

void URailwayTurnoutDefinition::ValidateFields(TArray<FText>& Errors) const
{
	const FDefinitionChecks Check{Errors};
	Check.Name(TEXT("TurnoutType"), TurnoutType);
	Check.Positive(TEXT("LengthMeters"), FMeters(LengthMeters));
	Check.Positive(TEXT("RadiusMeters"), FMeters(RadiusMeters));
	Check.Require(AngleRadians > 0 && AngleRadians < UE_DOUBLE_PI, TEXT("AngleRadians must be between zero and pi (exclusive)."));
}

void URailwayStationDefinition::ValidateFields(TArray<FText>& Errors) const
{
	const FDefinitionChecks Check{Errors};
	Check.Require(!PositionMeters.ContainsNaN(), TEXT("PositionMeters must have finite coordinates."));
	Check.References(TEXT("Platforms"), Platforms);
}

void URailwayPlatformDefinition::ValidateFields(TArray<FText>& Errors) const
{
	const FDefinitionChecks Check{Errors};
	Check.Positive(TEXT("LengthMeters"), FMeters(LengthMeters));
	Check.Positive(TEXT("WidthMeters"), FMeters(WidthMeters));
	Check.Positive(TEXT("HeightMeters"), FMeters(HeightMeters));
	Check.Require(FMath::IsFinite(LateralOffsetMeters), TEXT("LateralOffsetMeters must be finite."));
	Check.References(TEXT("Models"), Models);
	for (int32 Index = 0; Index < AnchorPointsMeters.Num(); ++Index)
	{
		if (AnchorPointsMeters[Index].ContainsNaN())
		{
			Errors.Add(FText::FromString(FString::Printf(TEXT("AnchorPointsMeters[%d] must have finite coordinates."), Index)));
		}
	}
}

void URailwayVehicleDefinition::ValidateFields(TArray<FText>& Errors) const
{
	const FDefinitionChecks Check{Errors};
	Check.Name(TEXT("VehicleType"), VehicleType);
	Check.Positive(TEXT("MassKilograms"), FKilograms(MassKilograms));
	Check.Positive(TEXT("LengthMeters"), FMeters(LengthMeters));
	Check.Positive(TEXT("WidthMeters"), FMeters(WidthMeters));
	Check.Positive(TEXT("HeightMeters"), FMeters(HeightMeters));
	Check.Positive(TEXT("GaugeMeters"), FMeters(GaugeMeters));
}
