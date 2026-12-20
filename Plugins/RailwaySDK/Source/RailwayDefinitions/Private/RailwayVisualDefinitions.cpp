#include "RailwayVisualDefinitions.h"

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

void URailwayTrackbedDefinition::ValidateFields(TArray<FText>& Errors) const
{
	FVisualChecks Check(Errors, Provenance);
	Check.Regions(MaterialRegionNames);
	Check.Require(TopSurface.Num() >= 2, TEXT("TopSurface requires at least two points"));
	Check.Points(TopSurface, MaterialRegionNames.Num(), TEXT("TopSurface"));
	for (int32 I = 0; I < TopSurface.Num(); ++I)
	{
		Check.Require(TopSurface[I].Anchor <= ERailwayCrossSectionAnchor::Level,
			FString::Printf(TEXT("TopSurface[%d].Anchor invalid"), I));
	}
	Check.Require(Materials.IsEmpty() || Materials.Num() == MaterialRegionNames.Num(), TEXT("Materials slot count mismatch"));
	Check.Require(Datum <= ERailwayTrackbedDatum::SleeperBottom, TEXT("Datum invalid"));
	Check.Require(PositiveVisualValue(TileLengthAlongMeters), TEXT("TileLengthAlongMeters must be positive"));
	Check.Require(PositiveVisualValue(TileLengthAcrossMeters), TEXT("TileLengthAcrossMeters must be positive"));
}

void URailwayTrackVisualDefinition::ValidateFields(TArray<FText>& Errors) const
{
	FVisualChecks Check(Errors, Provenance);
	Check.Require(!RailProfile.IsNull(), TEXT("RailProfile required"));
	Check.Require(FMath::IsFinite(RailInclinationRadians), TEXT("RailInclinationRadians must be finite"));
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
