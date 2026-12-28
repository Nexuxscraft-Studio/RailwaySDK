#include "RailwayVisualDefinitions.h"
#include "Materials/MaterialInterface.h"
#include "Serialization/CustomVersion.h"
#if WITH_EDITOR
#include "UObject/ObjectSaveContext.h"
#endif

namespace
{
bool PositiveVisualValue(double Value)
{
	return FMath::IsFinite(Value) && Value > 0;
}

struct FVisualChecks
{
	TArray<FText>& Errors;

	FVisualChecks(TArray<FText>& InErrors, const FRailwayDataProvenance& Source) : Errors(InErrors)
	{
		Require(Source.bSynthetic || !Source.Source.TrimStartAndEnd().IsEmpty(), TEXT("Provenance.Source required"));
		Require(Source.bSynthetic || !Source.License.TrimStartAndEnd().IsEmpty(), TEXT("Provenance.License required"));
	}

	void Require(bool Condition, const FString& Message) const
	{
		if (!Condition)
		{
			Errors.Add(FText::FromString(Message));
		}
	}

	void Regions(const TArray<FName>& Names) const
	{
		Require(Names.Num() >= 1 && Names.Num() <= 256, TEXT("MaterialRegionNames requires 1..256 slots"));
		TSet<FName> Seen;
		for (FName Name : Names)
		{
			Require(!Name.IsNone() && !Name.ToString().TrimStartAndEnd().IsEmpty() && !Seen.Contains(Name),
				TEXT("MaterialRegionNames requires unique non-empty names"));
			Seen.Add(Name);
		}
	}

	template<class T>
	void Points(const TArray<T>& Vertices, int32 Count, const FString& Path) const
	{
		for (int32 I = 0; I < Vertices.Num(); ++I)
		{
			const auto& P = Vertices[I];
			const FString Field = FString::Printf(TEXT("%s[%d]."), *Path, I);
			Require(!P.PositionMeters.ContainsNaN(), Field + TEXT("PositionMeters must be finite"));
			Require(P.Edge <= ERailwayProfileEdge::Soft, Field + TEXT("Edge invalid"));
			Require(P.MaterialRegion < Count, Field + TEXT("MaterialRegion out of range"));
		}
	}
};
}

namespace
{
// Own GUID, so that rail profiles, sleepers and the other definitions keep their version.
struct FRailwayConstructionVersion
{
	static inline const FGuid Guid{0x31c7be04, 0x9a524d18, 0xa6f3075e, 0xd2089b6c};
	static constexpr int32 SchemaTwo = 2;
};
FCustomVersionRegistration RegisterConstructionVersion(FRailwayConstructionVersion::Guid,
	FRailwayConstructionVersion::SchemaTwo, TEXT("RailwayTrackConstruction"));

template<class Function>
void SerializeConstruction(FArchive& Ar, Function&& Super)
{
	Ar.UsingCustomVersion(FRailwayConstructionVersion::Guid);
#if WITH_EDITOR
	// SchemaVersion must be on disk although it equals the default, see URailwayRouteDefinition.
	if (Ar.IsSaving() && Ar.IsPersistent() && !Ar.IsCooking() && !Ar.IsTransacting() && Ar.DoDelta())
	{
		Ar.ArNoDelta = true;
		Super();
		Ar.ArNoDelta = false;
		return;
	}
#endif
	Super();
}
}

FRailwayTrackRenderSettings::FRailwayTrackRenderSettings()
{
	Lods.SetNum(3);
	Lods[1].ChordErrorMeters = 0.004;
	Lods[1].FrameAngleDegrees = 3;
	Lods[1].MaxSpacingMeters = 16;
	Lods[2].ChordErrorMeters = 0.016;
	Lods[2].FrameAngleDegrees = 6;
	Lods[2].MaxSpacingMeters = 32;
	LodScreenSizes = {1.f, 0.25f, 0.0625f};
}

void URailwayRailProfileDefinition::ValidateFields(TArray<FText>& Errors) const
{
	FVisualChecks Check(Errors, Provenance);
	Check.Regions(MaterialRegionNames);
	Check.Require(!Lods.IsEmpty(), TEXT("Lods[0] required"));
	double Previous = 0;
	for (int32 I = 0; I < Lods.Num(); ++I)
	{
		const auto& Lod = Lods[I];
		const FString Path = FString::Printf(TEXT("Lods[%d]."), I);
		const double D = Lod.MaxDeviationMeters;
		Check.Require(FMath::IsFinite(D) && D >= Previous && (I || D == 0),
			Path + TEXT("MaxDeviationMeters must start at zero and never decrease"));
		Previous = D;
		Check.Require(Lod.Outline.Num() >= 3, Path + TEXT("Outline requires at least three points"));
		Check.Points(Lod.Outline, MaterialRegionNames.Num(), Path + TEXT("Outline"));
	}
}

void URailwaySleeperDefinition::ValidateFields(TArray<FText>& Errors) const
{
	FVisualChecks Check(Errors, Provenance);
	Check.Require(!Meshes.IsEmpty(), TEXT("Meshes requires a variant"));
	for (int32 I = 0; I < Meshes.Num(); ++I)
	{
		Check.Require(!Meshes[I].IsNull(), FString::Printf(TEXT("Meshes[%d] required"), I));
	}
	Check.Require(!AnchorOffsetMeters.ContainsNaN(), TEXT("AnchorOffsetMeters must be finite"));
	Check.Require(!AssetToTrackRotation.ContainsNaN(), TEXT("AssetToTrackRotation must be finite"));
	Check.Require(PositiveVisualValue(NominalLengthMeters), TEXT("NominalLengthMeters must be positive"));
	Check.Require(PositiveVisualValue(NominalWidthMeters), TEXT("NominalWidthMeters must be positive"));
	Check.Require(PositiveVisualValue(NominalHeightMeters), TEXT("NominalHeightMeters must be positive"));
	Check.Require(Category <= ERailwaySleeperCategory::Other, TEXT("Category invalid"));
}

void URailwayFastenerDefinition::ValidateFields(TArray<FText>& Errors) const
{
	FVisualChecks Check(Errors, Provenance);
	Check.Require(!Mesh.IsNull(), TEXT("Mesh required"));
	Check.Require(!AnchorOffsetMeters.ContainsNaN(), TEXT("AnchorOffsetMeters must be finite"));
	Check.Require(!AssetToTrackRotation.ContainsNaN(), TEXT("AssetToTrackRotation must be finite"));
	Check.Require(!SeatOffsetsMeters.IsEmpty(), TEXT("SeatOffsetsMeters requires at least one entry"));
	for (int32 I = 0; I < SeatOffsetsMeters.Num(); ++I)
	{
		Check.Require(!SeatOffsetsMeters[I].ContainsNaN(), FString::Printf(TEXT("SeatOffsetsMeters[%d] must be finite"), I));
	}
}

URailwayTrackbedDefinition::URailwayTrackbedDefinition()
{
	SchemaVersion = 2;
}

void URailwayTrackbedDefinition::Serialize(FArchive& Ar)
{
	SerializeConstruction(Ar, [&] { Super::Serialize(Ar); });
}

void URailwayTrackbedDefinition::PostLoad()
{
	Super::PostLoad();
	// The new fields keep their defaults, which describe exactly the bed of schema 1. The file changes only when the user saves.
	if (GetLinkerCustomVersion(FRailwayConstructionVersion::Guid) < FRailwayConstructionVersion::SchemaTwo) SchemaVersion = 2;
}

TArray<FRailwayTrackbedVertex> URailwayTrackbedDefinition::MakeTopSurface() const
{
	if (Form == ERailwayTrackbedForm::Free) return TopSurface;
	TArray<FRailwayTrackbedVertex> Result;
	const auto Add = [&Result](double W, double Z, uint8 Region, ERailwayCrossSectionAnchor Anchor)
	{
		auto& P = Result.AddDefaulted_GetRef();
		P.PositionMeters = {W, Z};
		P.MaterialRegion = Region;
		P.Anchor = Anchor;
	};
	const bool bBallast = Form == ERailwayTrackbedForm::Ballast;
	const uint8 Side = MaterialRegionNames.Num() > 1 ? 1 : 0;
	// The region of a point is the one of the edge that starts there.
	if (bBallast) Add(-TopWidthLeftMeters - SideSlopeLeft * DepthMeters, TopHeightMeters - DepthMeters, Side, ERailwayCrossSectionAnchor::Level);
	Add(-TopWidthLeftMeters, TopHeightMeters, 0, ERailwayCrossSectionAnchor::Track);
	Add(0, TopHeightMeters + CrownMeters, 0, ERailwayCrossSectionAnchor::Track);
	Add(TopWidthRightMeters, TopHeightMeters, Side, ERailwayCrossSectionAnchor::Track); // ballast: the slope; slab: its sides
	if (bBallast) Add(TopWidthRightMeters + SideSlopeRight * DepthMeters, TopHeightMeters - DepthMeters, Side, ERailwayCrossSectionAnchor::Level);
	return Result;
}

void URailwayTrackbedDefinition::ValidateFields(TArray<FText>& Errors) const
{
	FVisualChecks Check(Errors, Provenance);
	Check.Regions(MaterialRegionNames);
	Check.Require(Form <= ERailwayTrackbedForm::Slab, TEXT("Form invalid"));
	Check.Require(FMath::IsFinite(DepthMeters) && DepthMeters >= 0, TEXT("DepthMeters must not be negative"));
	if (Form == ERailwayTrackbedForm::Free)
	{
		Check.Require(TopSurface.Num() >= 2, TEXT("TopSurface requires at least two points"));
		Check.Points(TopSurface, MaterialRegionNames.Num(), TEXT("TopSurface"));
		for (int32 I = 0; I < TopSurface.Num(); ++I)
		{
			Check.Require(TopSurface[I].Anchor <= ERailwayCrossSectionAnchor::Level,
				FString::Printf(TEXT("TopSurface[%d].Anchor invalid"), I));
		}
	}
	else
	{
		Check.Require(PositiveVisualValue(TopWidthLeftMeters) && PositiveVisualValue(TopWidthRightMeters), TEXT("TopWidthLeftMeters and TopWidthRightMeters must be larger than 0"));
		Check.Require(FMath::IsFinite(TopHeightMeters), TEXT("TopHeightMeters must be a number"));
		Check.Require(FMath::IsFinite(CrownMeters) && CrownMeters >= 0, TEXT("CrownMeters must not be negative"));
		Check.Require(PositiveVisualValue(DepthMeters), TEXT("DepthMeters must be larger than 0"));
		if (Form == ERailwayTrackbedForm::Ballast)
			Check.Require(PositiveVisualValue(SideSlopeLeft) && PositiveVisualValue(SideSlopeRight), TEXT("SideSlopeLeft and SideSlopeRight must be larger than 0"));
	}
	Check.Require(Materials.IsEmpty() || Materials.Num() == MaterialRegionNames.Num(), TEXT("Materials slot count mismatch"));
	Check.Require(Datum <= ERailwayTrackbedDatum::SleeperBottom, TEXT("Datum invalid"));
	Check.Require(PositiveVisualValue(TileLengthAlongMeters), TEXT("TileLengthAlongMeters must be positive"));
	Check.Require(PositiveVisualValue(TileLengthAcrossMeters), TEXT("TileLengthAcrossMeters must be positive"));
}

URailwayTrackVisualDefinition::URailwayTrackVisualDefinition()
{
	SchemaVersion = 2;
}

void URailwayTrackVisualDefinition::Serialize(FArchive& Ar)
{
	SerializeConstruction(Ar, [&] { Super::Serialize(Ar); });
}

void URailwayTrackVisualDefinition::PostLoad()
{
	Super::PostLoad();
	// Schema 1 states no gauge, and nothing is guessed.
	if (GetLinkerCustomVersion(FRailwayConstructionVersion::Guid) < FRailwayConstructionVersion::SchemaTwo) SchemaVersion = 2;
}

void URailwayTrackVisualDefinition::ValidateFields(TArray<FText>& Errors) const
{
	FVisualChecks Check(Errors, Provenance);
	Check.Require(FMath::IsFinite(NominalGaugeMeters) && NominalGaugeMeters >= 0, TEXT("NominalGaugeMeters must not be negative"));
	Check.Require(FMath::IsFinite(GaugeToleranceMeters) && GaugeToleranceMeters >= 0, TEXT("GaugeToleranceMeters must not be negative"));
	Check.Require(RailGeometryMode <= ERailwayRailGeometryMode::CustomStaticMesh, TEXT("RailGeometryMode invalid"));
	if (RailGeometryMode == ERailwayRailGeometryMode::CustomStaticMesh)
		Check.Require(!RailMesh.IsNull(), TEXT("RailMesh required for CustomStaticMesh"));
	else
		Check.Require(!RailProfile.IsNull(), TEXT("RailProfile required"));
	Check.Require(FMath::IsFinite(RailInclinationRadians), TEXT("RailInclinationRadians must be finite"));
	if (RailGeometryMode == ERailwayRailGeometryMode::ProceduralProfile)
		Check.Require(RailTileAlongMeters > 0 && RailTileAcrossMeters > 0 && FMath::IsFinite(RailTileAlongMeters + RailTileAcrossMeters),
			TEXT("Rail tile lengths must be finite and positive"));
	Check.Require(FMath::IsFinite(SeatPadThicknessMeters) && SeatPadThicknessMeters >= 0, TEXT("SeatPadThicknessMeters invalid"));
	Check.Require(FMath::IsFinite(SleeperSpacingMeters) && (Sleeper.IsNull() ? SleeperSpacingMeters >= 0 : SleeperSpacingMeters > 0),
		TEXT("SleeperSpacingMeters must be positive for sleepers"));
	Check.Require(FMath::IsFinite(SleeperGridOffsetMeters), TEXT("SleeperGridOffsetMeters must be finite"));
	Check.Require(!Sleeper.IsNull() || Fasteners.IsEmpty(), TEXT("Fasteners require Sleeper"));
	for (int32 I = 0; I < Fasteners.Num(); ++I)
	{
		Check.Require(!Fasteners[I].IsNull(), FString::Printf(TEXT("Fasteners[%d] required"), I));
	}
	Check.Require(FMath::IsFinite(MaxRailWidthMismatchMeters) && MaxRailWidthMismatchMeters >= 0,
		TEXT("MaxRailWidthMismatchMeters invalid"));
	Check.Require(FMath::IsFinite(MaxRailWidthErrorMeters) && (MaxRailWidthErrorMeters == 0 ||
		MaxRailWidthErrorMeters >= MaxRailWidthMismatchMeters), TEXT("MaxRailWidthErrorMeters invalid"));
	const auto& S = RenderSettings;
	Check.Require(S.CollisionMode <= ERailwayTrackCollisionMode::Complex, TEXT("RenderSettings.CollisionMode invalid"));
	Check.Require(PositiveVisualValue(S.ChunkTargetLength) && PositiveVisualValue(S.ChunkOriginGrid) &&
		FMath::IsFinite(S.ChunkSnapDistance) && S.ChunkSnapDistance >= 0, TEXT("RenderSettings.Chunk dimensions invalid"));
	Check.Require(S.MaxStationsPerChunk >= 2 && S.MaxVerticesPerChunk >= 3, TEXT("RenderSettings chunk budgets too small"));
	Check.Require(!S.Lods.IsEmpty() && S.Lods.Num() == S.LodScreenSizes.Num(), TEXT("RenderSettings.Lods and LodScreenSizes counts invalid"));
	for (int32 I = 0; I < S.Lods.Num(); ++I)
	{
		const auto& L = S.Lods[I];
		Check.Require(PositiveVisualValue(L.ChordErrorMeters) && PositiveVisualValue(L.FrameAngleDegrees) &&
			L.FrameAngleDegrees <= 180 && PositiveVisualValue(L.MaxSpacingMeters) && PositiveVisualValue(L.MinSpacingMeters) &&
			L.MinSpacingMeters <= L.MaxSpacingMeters && L.MaxDepth >= 0 && L.MaxDepth <= 30,
			FString::Printf(TEXT("RenderSettings.Lods[%d] invalid tolerances"), I));
	}
	for (int32 I = 0; I < S.LodScreenSizes.Num(); ++I)
	{
		const float Size = S.LodScreenSizes[I];
		Check.Require(Size > 0 && Size <= 1 && (!I || Size < S.LodScreenSizes[I-1]),
			FString::Printf(TEXT("RenderSettings.LodScreenSizes[%d] must decrease in (0,1]"), I));
	}
}

namespace
{
const FGuid RailMeshVersionId(0x5A494151, 0xD6B24BAB, 0x97FB5BB4, 0x53E06CE8);
const FCustomVersionRegistration RailMeshVersionRegistration(
	RailMeshVersionId, URailwayRailMeshDefinition::CurrentFormatVersion, TEXT("RailwayCompiledRailMesh"));
}

bool FRailwayCompiledRailMesh::Serialize(FArchive& Ar)
{
	Ar.UsingCustomVersion(RailMeshVersionId);
	if (Ar.IsLoading() && Ar.IsPersistent() && Ar.CustomVer(RailMeshVersionId) > URailwayRailMeshDefinition::CurrentFormatVersion)
	{
		Ar.SetError();
		return true;
	}
	Ar << MaterialSlotNames << MaterialSlotDefaults << SegmentLength << UvSpanTiles << BoundsMin << BoundsMax;
	SourceSlices.BulkSerialize(Ar);
	int32 Count = Lods.Num();
	Ar << Count;
	if (Ar.IsLoading())
	{
		if (Count < 0 || Count > 64)
		{
			Ar.SetError();
			return true;
		}
		Lods.SetNum(Count);
	}
	for (auto& Lod : Lods)
	{
		Lod.Positions.BulkSerialize(Ar);
		Lod.Normals.BulkSerialize(Ar);
		Lod.TangentsAndSigns.BulkSerialize(Ar);
		Lod.UV0.BulkSerialize(Ar);
		Lod.UV1.BulkSerialize(Ar);
		Lod.UV2.BulkSerialize(Ar);
		Lod.Colors.BulkSerialize(Ar);
		Lod.SeamFlags.BulkSerialize(Ar);
		Lod.Indices.BulkSerialize(Ar);
		Lod.Sections.BulkSerialize(Ar);
	}
	return true;
}

void URailwayRailMeshDefinition::UpdateSummary()
{
	ConversionSummary.Reset();
	for (int32 I = 0; I < Compiled.Lods.Num(); ++I)
	{
		const auto& Lod = Compiled.Lods[I];
		ConversionSummary.Add(FString::Printf(TEXT("LOD %d: %d vertices, %d triangles, %d sections"), I,
			Lod.Positions.Num(), Lod.Indices.Num() / 3, Lod.Sections.Num()));
	}
	ConversionSummary.Add(FString::Printf(TEXT("Length %.8g m, bounds %s to %s"), Compiled.SegmentLength,
		*Compiled.BoundsMin.ToString(), *Compiled.BoundsMax.ToString()));
	for (FName Name : Compiled.MaterialSlotNames)
		ConversionSummary.Add(Name.ToString());
}

#if WITH_EDITOR
void URailwayRailMeshDefinition::PreSave(FObjectPreSaveContext SaveContext)
{
	Super::PreSave(SaveContext);
	if (SaveContext.IsCooking() && (Compiled.Lods.IsEmpty() || ConverterVersion < CurrentConverterVersion ||
		CompiledFormatVersion != CurrentFormatVersion))
	{
		UE_LOG(LogTemp, Warning, TEXT("%s: missing or outdated compiled rail mesh. Run Convert before cooking."), *GetPathName());
	}
}
#endif

void URailwayRailMeshDefinition::ValidateFields(TArray<FText>& Errors) const
{
	FVisualChecks Check(Errors, Provenance);
	auto Axis = [](ERailwaySignedAxis Value) { return static_cast<int32>(Value) / 2; };
	const int32 X = Axis(LongitudinalAxis), Y = Axis(LateralFieldAxis), Z = Axis(VerticalAxis);
	Check.Require(X < 3 && Y < 3 && Z < 3 && X != Y && X != Z && Y != Z,
		TEXT("LongitudinalAxis, LateralFieldAxis and VerticalAxis must use three different axes"));
	Check.Require(SourceLodIndex >= 0, TEXT("SourceLodIndex invalid"));
#if WITH_EDITORONLY_DATA
	for (const auto& Lod : AdditionalSourceLods)
		Check.Require(Lod.SourceLodIndex >= 0, TEXT("AdditionalSourceLods.SourceLodIndex invalid"));
#endif
	Check.Require(PositiveVisualValue(SourceUnitsToMeters) && PositiveVisualValue(UniformScale) &&
		PositiveVisualValue(SourceUnitsToMeters * UniformScale), TEXT("SourceUnitsToMeters or UniformScale invalid"));
	Check.Require(!ReferencePointMeters.ContainsNaN(), TEXT("ReferencePointMeters invalid"));
	Check.Require(PositiveVisualValue(DetectReferenceDepthMeters), TEXT("DetectReferenceDepthMeters invalid"));
	Check.Require(!bOverrideSegmentStart || FMath::IsFinite(SegmentStartMeters), TEXT("SegmentStartMeters invalid"));
	Check.Require(!bOverrideSegmentLength || (SegmentLengthMeters >= .05 && SegmentLengthMeters <= 50),
		TEXT("SegmentLengthMeters must be in [0.05,50]"));
	Check.Require(PositiveVisualValue(SeamToleranceMeters) && PositiveVisualValue(SeamNormalToleranceRadians),
		TEXT("SeamToleranceMeters and SeamNormalToleranceRadians must be positive"));
	Check.Require(GaugeAnchorMode <= ERailwayRailMeshGaugeAnchor::Explicit && FMath::IsFinite(GaugeFaceLateralMeters),
		TEXT("GaugeAnchorMode or GaugeFaceLateralMeters invalid"));
	Check.Require(GaugeReferenceSliceFraction > 0 && GaugeReferenceSliceFraction < 1,
		TEXT("GaugeReferenceSliceFraction must be in (0,1)"));
	Check.Require(RepeatMode <= ERailwayRailMeshRepeat::StretchToFit && FMath::IsFinite(SegmentPhaseOffsetMeters),
		TEXT("RepeatMode or SegmentPhaseOffsetMeters invalid"));
	Check.Require(MaxSegmentStretchRatio > 0 && MaxSegmentStretchRatio <= .5,
		TEXT("MaxSegmentStretchRatio must be in (0,0.5]"));
	Check.Require(UvMode <= ERailwayRailMeshUv::TrackDistance && PositiveVisualValue(TrackDistanceTileLengthMeters),
		TEXT("UvMode or TrackDistanceTileLengthMeters invalid"));
	Check.Require(NormalMode <= ERailwayRailMeshNormals::FrameRotation, TEXT("NormalMode invalid"));
	Check.Require(MinLongitudinalStretchRatio > 0 && MinLongitudinalStretchRatio < 1 &&
		MaxLongitudinalStretchRatio > 1 && FMath::IsFinite(MaxLongitudinalStretchRatio),
		TEXT("Longitudinal stretch limits must satisfy 0 < min < 1 < max"));
	const auto& Slots = Compiled.MaterialSlotNames;
	Check.Require(Slots.Num() == Compiled.MaterialSlotDefaults.Num(), TEXT("MaterialSlotDefaults count mismatch"));
	TSet<FName> Seen;
	for (FName Name : Slots)
	{
		Check.Require(!Name.IsNone() && !Seen.Contains(Name), TEXT("MaterialSlotNames must be unique and non-empty"));
		Seen.Add(Name);
	}
	for (const auto& Lod : Compiled.Lods)
		for (const auto& Section : Lod.Sections)
			Check.Require(Section.SlotIndex < static_cast<uint32>(Slots.Num()), TEXT("Sections.SlotIndex out of range"));
}
