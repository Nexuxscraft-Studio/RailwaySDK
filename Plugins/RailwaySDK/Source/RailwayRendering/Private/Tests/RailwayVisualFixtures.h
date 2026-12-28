#pragma once
#include "Engine/StaticMesh.h"
#include "Misc/AutomationTest.h"
#include "RailwayVisualDefinitions.h"
#include "RenderGeometry/RailProfile.h"

namespace RailwayVisualTests
{
template<class T>
T* Fixture(const TCHAR* Name)
{
	T* Asset = NewObject<T>();
	Asset->DefinitionId = FName(Name);
	Asset->DisplayName = FText::FromString(Name);
	Asset->Provenance.bSynthetic = true;
	return Asset;
}

inline URailwayTrackVisualDefinition* MakeVisual()
{
	using namespace Railway::Rendering;
	auto* Rail = Fixture<URailwayRailProfileDefinition>(TEXT("SYNTH_RailA"));
	const auto Profile = SyntheticRailA();
	Rail->MaterialRegionNames = {TEXT("RunningBand"), TEXT("Steel")};
	for (size_t Index = 0; Index < Profile.Lods.size(); ++Index)
	{
		auto& Lod = Rail->Lods.AddDefaulted_GetRef();
		Lod.MaxDeviationMeters = Profile.LodMaxDeviation.at(Index);
		for (const auto& P : Profile.Lods[Index])
		{
			auto& V = Lod.Outline.AddDefaulted_GetRef();
			V.PositionMeters = FVector2D(P.U, P.V);
			V.Edge = static_cast<ERailwayProfileEdge>(P.Edge);
			V.MaterialRegion = P.Region;
		}
	}
	auto* Bed = Fixture<URailwayTrackbedDefinition>(TEXT("SYNTH_BedA"));
	Bed->MaterialRegionNames = {TEXT("Ballast"), TEXT("Shoulder")};
	Bed->Datum = ERailwayTrackbedDatum::SleeperBottom;
	const auto Section = SyntheticBedA();
	for (const auto& P : Section.TopSurface)
	{
		auto& V = Bed->TopSurface.AddDefaulted_GetRef();
		V.PositionMeters = FVector2D(P.W, P.Anchor == EAnchor::Track ? .075 : -.425);
		V.Anchor = static_cast<ERailwayCrossSectionAnchor>(P.Anchor);
		V.Edge = static_cast<ERailwayProfileEdge>(P.Edge);
		V.MaterialRegion = P.W < -1.5 || P.W >= 1.5 ? 1 : 0;
	}
	const TSoftObjectPtr<UStaticMesh> Cube(FSoftObjectPath(TEXT("/Engine/BasicShapes/Cube.Cube")));
	auto* Sleeper = Fixture<URailwaySleeperDefinition>(TEXT("SYNTH_SleeperA"));
	Sleeper->Meshes.Add(Cube);
	Sleeper->NominalLengthMeters = 2;
	Sleeper->NominalWidthMeters = .22;
	Sleeper->NominalHeightMeters = .15;
	auto* Clip = Fixture<URailwayFastenerDefinition>(TEXT("SYNTH_FastenerA"));
	Clip->Mesh = Cube;
	Clip->SeatOffsetsMeters.Emplace(.06, 0);
	auto* Visual = Fixture<URailwayTrackVisualDefinition>(TEXT("SYNTH_TrackVisualA"));
	Visual->RailProfile = Rail;
	Visual->Trackbed = Bed;
	Visual->Sleeper = Sleeper;
	Visual->Fasteners.Emplace(Clip);
	Visual->RailInclinationRadians = FMath::Atan(.025);
	Visual->SeatPadThicknessMeters = .005;
	Visual->SleeperSpacingMeters = .65;
	return Visual;
}
}
