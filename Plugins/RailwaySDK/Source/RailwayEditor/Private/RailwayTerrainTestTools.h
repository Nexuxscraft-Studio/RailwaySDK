#pragma once

// Routes with terrain on disk, shared by the tests of the terrain and of the tracks.
#if WITH_DEV_AUTOMATION_TESTS
#include "GeoLandscapeGenerator.h"
#include "GeoTerrainBuild.h"
#include "Landscape.h"
#include "RailwayGeodataTestTools.h"

namespace RailwayTerrainTest
{
using namespace RailwayGeodataTest;

inline UWorld* World() { return GEditor->GetEditorWorldContext().World(); }

/** A narrow corridor of four tiles around the origin. */
inline constexpr double CorridorWidth = 200;

struct FMade
{
	FRailwayRouteDraft Draft = Gernrode();
	TSharedPtr<FRailwayRouteCreation> Creation;
	FText Error;

	/** Chooses and checks the data; the gaps are accepted if bAccept is set. */
	bool Start(FAutomationTestBase& Test, const FData& Data, bool bAccept)
	{
		const auto Session = MakeShared<FRailwayGeodataSession>(Draft.Geodata);
		Draft.CorridorMeters = FString::SanitizeFloat(CorridorWidth, 0);
		if (!Test.TestTrue(TEXT("Choose: ") + Error.ToString(), FData::Choose(*Session, Data.Folder, Error, CorridorWidth))) return false;
		RailwayWizard::SyncGeodata(Draft);
		Session->Target = RailwayWizard::GeodataTarget(Draft);
		FData::Run(*Session);
		if (!Test.TestTrue(TEXT("Corridor is checked"), Session->IsCurrent() && Session->Check->Manifest())) return false;
		if (bAccept) Draft.Terrain.AcceptedGaps = FRailwayTerrainBuild::GapKey(*Session->Check->Manifest(), Draft.Terrain.Gaps);
		Creation = FRailwayRouteCreation::Start(Draft, Error, &*Session->Check);
		return Creation.IsValid();
	}
	bool Make(FAutomationTestBase& Test, const FData& Data, bool bAccept = false)
	{
		return Test.TestTrue(TEXT("Start: ") + Error.ToString(), Start(Test, Data, bAccept)) && Test.TestTrue(TEXT("Create: ") + Error.ToString(), RunAll(*Creation, Error));
	}
	URailwayRouteDefinition* Route() const { return Creation->LoadRoute(); }
	bool Reload(FAutomationTestBase& Test) const
	{
		UEditorLoadingAndSavingUtils::NewBlankMap(false);
		return Test.TestNotNull(TEXT("Level opens again"), UEditorLoadingAndSavingUtils::LoadMap(RailwayWizard::PackageFile(RailwayWizard::LevelPackage(Draft), true)));
	}
	void Clean(FAutomationTestBase& Test, const TMap<FString, FString>& Before) const
	{
		IFileManager::Get().DeleteDirectory(*FRailwayTerrainCorridorService::CacheFolder(FName(Draft.RouteId)), false, true);
		Purge(Before, Draft);
		Same(Test, TEXT("Test content is gone"), Before, Content());
	}
};

inline TArray<ALandscape*> Blocks(const FMade& Made) { return FRailwayLandscapeGenerator::FindBlocks(World(), FName(Made.Draft.RouteId)); }

inline bool OpenRoute(const FMade& Made) { FText Error; return URailwayEditorSubsystem::Get()->OpenRoute(Made.Route(), Error); }

/** Data from 2500 m south to North metres north of the origin. */
inline void Source(const FData& Data, double North) { Data.Heights(TEXT("heights/a.tif"), 2500, 2500, 2500, North); }
}
#endif
