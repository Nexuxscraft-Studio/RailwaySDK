#include "RailwayDefinitions.h"

#include "RailwayUnits.h"
#if WITH_EDITOR
#include "Misc/DataValidation.h"
#include "Misc/PackageName.h"

DEFINE_LOG_CATEGORY_STATIC(LogRailwayDefinitions, Log, All);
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

void URailwayDefinition::Serialize(FArchive& Ar)
{
	Super::Serialize(Ar);
#if WITH_EDITOR
	// Copies in memory, undo and cooking do not write the source file.
	if (!Ar.IsSaving() || !Ar.IsPersistent() || Ar.IsTransacting() || Ar.IsCooking() || (Ar.GetPortFlags() & PPF_Duplicate) || SchemaVersion <= GetCurrentSchemaVersion()) return;
	if (Ar.GetLinker()) // once, not for the passes that only collect references
		UE_LOG(LogRailwayDefinitions, Error, TEXT("%s was saved by a newer RailwaySDK (SchemaVersion %d, this SDK knows %d). It is not saved, because newer values would be lost. The file is unchanged."), *GetPathName(), SchemaVersion, GetCurrentSchemaVersion());
	Ar.SetError();
#endif
}

bool URailwayDefinition::Validate(TArray<FText>& Errors) const
{
	Errors.Reset();
	const FDefinitionChecks Check{Errors};
	Check.Name(TEXT("DefinitionId"), DefinitionId);
	Check.Require(!DisplayName.IsEmptyOrWhitespace(), TEXT("DisplayName is required."));
	Check.Require(SchemaVersion == GetCurrentSchemaVersion(), TEXT("Unsupported SchemaVersion."));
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
	if (const auto* Geo = Cast<URailwayGeoDefinition>(this))
	{
		if (Geo->OriginHeightSource == ERailwayOriginHeightSource::Unknown && Geo->ScaleFactorSource == TEXT("schema 1 migration"))
			Context.AddWarning(FText::FromString(TEXT("Schema 1 migration: confirm CRS, document the origin height and resave explicitly.")));
		if (Geo->ReferenceProjectedCrs.Resolution == ERailwayCrsResolution::MigratedFromToken)
			Context.AddWarning(FText::FromString(TEXT("Verify the migrated projected CRS token before import.")));
	}
	if (const auto* RouteAsset = Cast<URailwayRouteDefinition>(this))
	{
		CheckTarget(RouteAsset->Geo, TEXT("Geo"));
		CheckTarget(RouteAsset->Terrain, TEXT("Terrain"));
		if (RouteAsset->Terrain.IsValid() && RouteAsset->Terrain->Geo != RouteAsset->Geo)
			Errors.Add(FText::FromString(TEXT("Terrain.Geo differs from Route.Geo.")));
	}
	if (const auto* Terrain = Cast<URailwayTerrainDefinition>(this))
	{
		CheckTarget(Terrain->Geo, TEXT("Geo"));
		CheckTarget(Terrain->RuntimeData, TEXT("RuntimeData"));
		for (const auto& Use : Terrain->Sources)
			CheckTarget(Use.Source, TEXT("Source"));
		if (Terrain->Geo.IsValid() && Terrain->RuntimeData.IsValid() &&
			(Terrain->RuntimeData->FormatVersion != 1 || Terrain->RuntimeData->OriginGroupHash != Terrain->Geo->ComputeOriginGroupHash()))
			Errors.Add(FText::FromString(TEXT("Terrain out of date.")));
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
	Check.Require(DefaultGaugeMeters == 0 || (DefaultGaugeMeters >= MinGaugeMeters && DefaultGaugeMeters <= MaxGaugeMeters),
		TEXT("DefaultGaugeMeters must be 0 (not set) or between 0.1 and 3 metres."));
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
