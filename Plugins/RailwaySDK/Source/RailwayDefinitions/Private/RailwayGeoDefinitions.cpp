#include "RailwayDefinitions.h"
#include "Misc/SecureHash.h"
#include "Serialization/CustomVersion.h"
#include "Serialization/MemoryWriter.h"
#include "UObject/UnrealType.h"

namespace
{
struct FRailwayDefinitionsCustomVersion
{
	static inline const FGuid Guid{0xa2998125, 0x7d7a47e6, 0xad5a6799, 0x2ccc3c0e};
	static constexpr int32 GeoSchemaTwo = 2;
};
FCustomVersionRegistration RegisterGeoVersion(FRailwayDefinitionsCustomVersion::Guid,
	FRailwayDefinitionsCustomVersion::GeoSchemaTwo, TEXT("RailwayDefinitions"));

bool Digits(const FString& Value)
{
	if (Value.IsEmpty()) return false;
	for (TCHAR C : Value)
		if (C < '0' || C > '9') return false;
	return true;
}

bool PositiveCode(const FString& Code)
{
	return Digits(Code) && Code.Len() <= 10 && FCString::Atoi64(*Code) > 0 && FCString::Atoi64(*Code) <= MAX_int32;
}

bool Known(const FRailwayCrsReference& Crs)
{
	return Crs.Resolution == ERailwayCrsResolution::AssignedByUser || Crs.Resolution == ERailwayCrsResolution::Resolved;
}

bool ValidCrs(const FRailwayCrsReference& Crs)
{
	if (!Known(Crs) || Crs.Kind == ERailwayCrsKind::None || Crs.Kind > ERailwayCrsKind::Engineering) return false;
	if (Crs.bHasCoordinateEpoch ? !FMath::IsFinite(Crs.CoordinateEpochYear) || Crs.CoordinateEpochYear <= 0 : Crs.CoordinateEpochYear != 0) return false;
	if (Crs.Kind == ERailwayCrsKind::Vertical)
	{
		if (Crs.HeightKind == ERailwayHeightKind::None || Crs.HeightKind > ERailwayHeightKind::LocalUnspecified) return false;
	}
	else if (Crs.HeightKind != ERailwayHeightKind::None) return false;
	if (Crs.Authority.Equals(TEXT("EPSG"), ESearchCase::IgnoreCase)) return PositiveCode(Crs.Code);
	return Crs.Code.IsEmpty() ? !Crs.Wkt2.TrimStartAndEnd().IsEmpty() :
		!Crs.Authority.TrimStartAndEnd().IsEmpty() && !Crs.Code.TrimStartAndEnd().IsEmpty();
}

FRailwayCrsReference ParseToken(const FString& Text, ERailwayCrsKind Kind)
{
	FRailwayCrsReference Result;
	if (Text.StartsWith(TEXT("EPSG:"), ESearchCase::CaseSensitive) && PositiveCode(Text.Mid(5)))
	{
		Result.Authority = TEXT("EPSG");
		Result.Code = Text.Mid(5);
		Result.Resolution = ERailwayCrsResolution::MigratedFromToken;
		Result.Kind = Kind;
	}
	return Result;
}
}

URailwayGeoDefinition::URailwayGeoDefinition()
{
	SchemaVersion = 2;
}

void URailwayGeoDefinition::Serialize(FArchive& Ar)
{
	Ar.UsingCustomVersion(FRailwayDefinitionsCustomVersion::Guid);
#if WITH_EDITOR
	// A pre-GUID reader only warns on unknown versions. Keep SchemaVersion=2
	// on disk even when equal to our CDO, so its schema-1 validation fails.
	if (Ar.IsSaving() && Ar.IsPersistent() && !Ar.IsCooking() && !Ar.IsTransacting() && Ar.DoDelta())
	{
		Ar.ArNoDelta = true;
		Super::Serialize(Ar);
		Ar.ArNoDelta = false;
		return;
	}
#endif
	Super::Serialize(Ar);
}

void URailwayGeoDefinition::PostLoad()
{
	Super::PostLoad();
	if (GetLinkerCustomVersion(FRailwayDefinitionsCustomVersion::Guid) < FRailwayDefinitionsCustomVersion::GeoSchemaTwo)
		MigrateSchemaOne();
}

void URailwayGeoDefinition::MigrateSchemaOne()
{
	if (bOriginLocked || !OriginGroupHash.IsEmpty()) return;
	LegacyCrsText = CRS_DEPRECATED;
	LegacyVerticalDatumText = VerticalDatum_DEPRECATED;
	ReferenceProjectedCrs = ParseToken(LegacyCrsText, ERailwayCrsKind::None);
	VerticalCrs = ParseToken(LegacyVerticalDatumText, ERailwayCrsKind::Vertical);
	GeographicCrs = {};
	bHasGeographicReference = true;
	ScaleFactorSource = TEXT("schema 1 migration");
	SchemaVersion = 2;
	bOriginLocked = true;
	OriginGroupHash = ComputeOriginGroupHash();
}

FString URailwayGeoDefinition::ComputeOriginGroupHash() const
{
	// Explicit order, full precision, no struct padding or cached display names.
	TArray<uint8> Bytes;
	FMemoryWriter Writer(Bytes);
	auto Add = [&Writer](auto Value) { Writer << Value; };
	auto AddCrs = [&Add](const FRailwayCrsReference& C)
	{
		Add(C.Authority);
		Add(C.Code);
		Add(C.Wkt2);
		Add(uint8(C.Kind));
		Add(uint8(C.HeightKind));
		Add(uint8(C.Resolution));
		Add(C.bHasCoordinateEpoch);
		Add(C.CoordinateEpochYear);
	};
	Add(bHasGeographicReference);
	Add(LatitudeDegrees);
	Add(LongitudeDegrees);
	Add(ElevationMeters);
	Add(HeadingRadians);
	AddCrs(GeographicCrs);
	AddCrs(VerticalCrs);
	Add(uint8(RouteProjectionScaleMode));
	Add(RouteProjectionScaleFactor);
	uint8 Digest[20];
	FSHA1::HashBuffer(Bytes.GetData(), Bytes.Num(), Digest);
	return BytesToHex(Digest, UE_ARRAY_COUNT(Digest));
}

bool URailwayGeoDefinition::LockOrigin()
{
	TArray<FText> Errors;
	if (!Validate(Errors)) return false;
	OriginGroupHash = ComputeOriginGroupHash();
	bOriginLocked = true;
	return true;
}

bool URailwayGeoDefinition::ResolveCrs(const FRailwayCrsReference& Horizontal, const FRailwayCrsReference& Vertical)
{
	if (!bHasGeographicReference || (bOriginLocked && OriginGroupHash != ComputeOriginGroupHash())) return false;
	if (!ValidCrs(Horizontal) || !ValidCrs(Vertical) ||
		(Horizontal.Kind != ERailwayCrsKind::Geographic2D && Horizontal.Kind != ERailwayCrsKind::Geographic3D) ||
		Vertical.Kind != ERailwayCrsKind::Vertical || Vertical.HeightKind == ERailwayHeightKind::Ellipsoidal ||
		Vertical.HeightKind == ERailwayHeightKind::LocalUnspecified) return false;
	if (Known(GeographicCrs) && Known(VerticalCrs)) return false;
#if WITH_EDITOR
	Modify();
#endif
	if (!Known(GeographicCrs)) GeographicCrs = Horizontal;
	if (!Known(VerticalCrs)) VerticalCrs = Vertical;
	if (bOriginLocked) OriginGroupHash = ComputeOriginGroupHash();
	return true;
}

#if WITH_EDITOR
bool URailwayGeoDefinition::CanEditChange(const FProperty* Property) const
{
	if (!Super::CanEditChange(Property)) return false;
	if (!bOriginLocked || !Property) return true;
	static const TSet<FName> Protected = {
		TEXT("bHasGeographicReference"), TEXT("LatitudeDegrees"), TEXT("LongitudeDegrees"), TEXT("ElevationMeters"),
		TEXT("HeadingRadians"), TEXT("GeographicCrs"), TEXT("VerticalCrs"), TEXT("RouteProjectionScaleMode"), TEXT("RouteProjectionScaleFactor")
	};
	return !Protected.Contains(Property->GetFName());
}
#endif

void URailwayGeoDefinition::ValidateFields(TArray<FText>& Errors) const
{
	if (bOriginLocked ? OriginGroupHash != ComputeOriginGroupHash() : !OriginGroupHash.IsEmpty())
		Errors.Add(FText::FromString(TEXT("OriginGroupHash mismatch or origin unlocked.")));
	if (!FMath::IsFinite(HeadingRadians)) Errors.Add(FText::FromString(TEXT("HeadingRadians must be finite.")));
	if (!bHasGeographicReference) return;
	if (!(FMath::Abs(LatitudeDegrees) <= 90)) Errors.Add(FText::FromString(TEXT("Invalid LatitudeDegrees.")));
	if (!(FMath::Abs(LongitudeDegrees) <= 180)) Errors.Add(FText::FromString(TEXT("Invalid LongitudeDegrees.")));
	if (!FMath::IsFinite(ElevationMeters)) Errors.Add(FText::FromString(TEXT("Invalid ElevationMeters.")));
	if (!ValidCrs(GeographicCrs) || (GeographicCrs.Kind != ERailwayCrsKind::Geographic2D && GeographicCrs.Kind != ERailwayCrsKind::Geographic3D))
		Errors.Add(FText::FromString(TEXT("Assign a GeographicCrs.")));
	if (!ValidCrs(VerticalCrs) || VerticalCrs.Kind != ERailwayCrsKind::Vertical ||
		VerticalCrs.HeightKind == ERailwayHeightKind::Ellipsoidal || VerticalCrs.HeightKind == ERailwayHeightKind::LocalUnspecified)
		Errors.Add(FText::FromString(TEXT("Assign a physical VerticalCrs.")));
	if (Known(ReferenceProjectedCrs) && (!ValidCrs(ReferenceProjectedCrs) || ReferenceProjectedCrs.Kind != ERailwayCrsKind::Projected))
		Errors.Add(FText::FromString(TEXT("Invalid ReferenceProjectedCrs.")));
	if ((OriginHeightSource == ERailwayOriginHeightSource::Unknown && ScaleFactorSource != TEXT("schema 1 migration")) ||
		OriginHeightSource > ERailwayOriginHeightSource::AssignedByUser)
		Errors.Add(FText::FromString(TEXT("Specify OriginHeightSource.")));
	if (!(RouteProjectionScaleFactor > 0.999 && RouteProjectionScaleFactor < 1.001) ||
		(RouteProjectionScaleMode == ERailwayRouteProjectionScaleMode::Ellipsoid ? RouteProjectionScaleFactor != 1.0 :
		 RouteProjectionScaleMode != ERailwayRouteProjectionScaleMode::GroundAtOrigin || ScaleFactorSource.TrimStartAndEnd().IsEmpty()))
		Errors.Add(FText::FromString(TEXT("Invalid RouteProjectionScaleFactor or ScaleFactorSource.")));
}

#if WITH_EDITORONLY_DATA
namespace
{
bool RelativeGeoPath(const FString& Path)
{
	return !Path.IsEmpty() && !Path.StartsWith(TEXT("/")) && !Path.EndsWith(TEXT("/")) &&
		!Path.Contains(TEXT(":")) && !Path.Contains(TEXT("\\")) && !Path.Contains(TEXT("//")) &&
		!(TEXT("/") + Path + TEXT("/")).Contains(TEXT("/../"));
}

bool GeoDate(const FString& Date)
{
	FString Full = Date;
	if (Full.Len() == 4) Full += TEXT("-01");
	if (Full.Len() == 7) Full += TEXT("-01");
	FDateTime Parsed;
	return Full.Len() == 10 && Full[4] == '-' && Full[7] == '-' && Digits(Full.Left(4)) &&
		Digits(Full.Mid(5,2)) && Digits(Full.Right(2)) && FDateTime::ParseIso8601(*Full, Parsed);
}
}
#endif

void URailwayGeoSourceDefinition::ValidateFields(TArray<FText>& Errors) const
{
#if WITH_EDITORONLY_DATA
	if (DataRoot.IsNone() || !RelativeGeoPath(DataRoot.ToString()) || Files.IsEmpty() ||
		(!ImportReportKey.IsEmpty() && !RelativeGeoPath(ImportReportKey)))
		Errors.Add(FText::FromString(TEXT("Missing files or invalid DataRoot/ImportReportKey.")));
	for (const auto& Entry : Files)
	{
		bool Valid = RelativeGeoPath(Entry.RelativePath) && Entry.Sha256.Len() == 64 && Entry.SizeBytes >= 0;
		for (TCHAR C : Entry.Sha256) Valid &= FChar::IsHexDigit(C);
		if (!Valid) Errors.Add(FText::FromString(TEXT("Invalid RelativePath, Sha256 or SizeBytes.")));
	}
	// A vector source without used heights has no vertical CRS (Kind None, nothing else set).
	const bool bNoVertical = Kind == ERailwayGeoSourceKind::VectorReference && VerticalCrs.Kind == ERailwayCrsKind::None &&
		VerticalCrs.Authority.IsEmpty() && VerticalCrs.Code.IsEmpty() && VerticalCrs.Wkt2.IsEmpty();
	if (!ValidCrs(HorizontalCrs) || HorizontalCrs.Kind == ERailwayCrsKind::Vertical ||
		(!bNoVertical && (!ValidCrs(VerticalCrs) || VerticalCrs.Kind != ERailwayCrsKind::Vertical)))
		Errors.Add(FText::FromString(TEXT("Invalid source CRS.")));
	if (Kind != ERailwayGeoSourceKind::VectorReference && !VectorData.IsEmpty())
		Errors.Add(FText::FromString(TEXT("VectorData requires Kind VectorReference.")));
	if (Kind == ERailwayGeoSourceKind::VectorReference)
	{
		const auto& V = VectorData;
		if (V.IsEmpty() || V.RouteGeo.IsNull() || V.OriginGroupHash.IsEmpty())
			Errors.Add(FText::FromString(TEXT("VectorReference needs imported features, RouteGeo and OriginGroupHash.")));
		TSet<FString> Ids;
		bool bShape = true, bFinite = true;
		for (const auto& F : V.Features)
		{
			bool bDuplicate = false;
			Ids.Add(F.FeatureId, &bDuplicate);
			bShape &= !F.FeatureId.IsEmpty() && !bDuplicate && !F.Parts.IsEmpty();
			for (const auto& Part : F.Parts)
			{
				bShape &= !Part.Rings.IsEmpty() && (Part.Type == ERailwayVectorPartType::Polygon || Part.Rings.Num() == 1);
				for (const auto& Ring : Part.Rings)
				{
					const int32 N = Ring.SourceCoordinates.Num();
					bShape &= N > 0 && Ring.VertexFlags.Num() == N && Ring.RouteMeters.Num() == N &&
						(Ring.Times.IsEmpty() || Ring.Times.Num() == N) && (Part.Type != ERailwayVectorPartType::Point || N == 1);
					for (int32 I = 0; I < N && bFinite; ++I)
						bFinite = !Ring.SourceCoordinates[I].ContainsNaN() && !Ring.RouteMeters[I].ContainsNaN() &&
							FMath::IsFinite(Ring.SourceCoordinates[I].GetAbsMax()) && FMath::IsFinite(Ring.RouteMeters[I].GetAbsMax());
				}
			}
		}
		if (!bShape) Errors.Add(FText::FromString(TEXT("VectorData has empty, duplicate or inconsistent features.")));
		if (!bFinite) Errors.Add(FText::FromString(TEXT("VectorData contains non-finite coordinates.")));
	}
	const auto& P = Provenance;
	if (P.Provider.IsEmpty() || P.ProductName.IsEmpty() || P.LicenseId.IsEmpty() || P.Attribution.IsEmpty() ||
		P.LicenseIdScheme > ERailwayLicenseIdScheme::Proprietary || P.SourceUrl.Contains(TEXT("@")) ||
		P.SourceUrl.Contains(TEXT("token=")) || P.LicenseReviewedBy.IsEmpty() || !GeoDate(P.LicenseReviewDate) ||
		!GeoDate(P.AcquisitionDate) || !GeoDate(P.DownloadDate))
		Errors.Add(FText::FromString(TEXT("Incomplete or unsafe Provenance.")));
	const auto* Expected = Kind == ERailwayGeoSourceKind::PointCloud ? FRailwayPointCloudSettings::StaticStruct() :
		Kind == ERailwayGeoSourceKind::VectorReference ? FRailwayVectorSettings::StaticStruct() : FRailwayRasterSettings::StaticStruct();
	if (Kind > ERailwayGeoSourceKind::GeoidGrid || Settings.GetScriptStruct() != Expected)
		Errors.Add(FText::FromString(TEXT("Settings must match source Kind.")));
	if ((bHasNominalResolution && (!FMath::IsFinite(NominalResolutionMeters) || NominalResolutionMeters <= 0)) ||
		(bHasStatedHorizontalAccuracy && (!FMath::IsFinite(StatedHorizontalAccuracyMeters) || StatedHorizontalAccuracyMeters < 0)) ||
		(bHasStatedVerticalAccuracy && (!FMath::IsFinite(StatedVerticalAccuracyMeters) || StatedVerticalAccuracyMeters < 0)))
		Errors.Add(FText::FromString(TEXT("Invalid resolution or accuracy.")));
#endif
}

void URailwayTerrainDefinition::ValidateFields(TArray<FText>& Errors) const
{
	if (Geo.IsNull()) Errors.Add(FText::FromString(TEXT("Geo is required.")));
	if (TileOriginRouteMeters.ContainsNaN()) Errors.Add(FText::FromString(TEXT("Invalid TileOriginRouteMeters.")));
	double Previous = 0;
	double Outer = 0;
	for (const auto& Level : Levels)
	{
		if (!FMath::IsFinite(Level.CellSizeMeters) || Level.CellSizeMeters <= Previous || Level.TileSamples < 2 ||
			(Previous > 0 && FMath::Fmod(Level.CellSizeMeters, Previous) != 0) ||
			(Level.bHasOuterDistance && (!FMath::IsFinite(Level.OuterDistanceMeters) || Level.OuterDistanceMeters <= Outer)))
			Errors.Add(FText::FromString(TEXT("Terrain levels must be nested and increasing.")));
		Previous = Level.CellSizeMeters;
		Outer = Level.bHasOuterDistance ? Level.OuterDistanceMeters : MAX_dbl;
	}
#if WITH_EDITORONLY_DATA
	for (const auto& Use : Sources)
		if (Use.Source.IsNull()) Errors.Add(FText::FromString(TEXT("Missing terrain source.")));
#endif
}
