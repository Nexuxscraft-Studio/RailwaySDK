#if WITH_DEV_AUTOMATION_TESTS
// Build 006.5: terrain, light and sky of a route. Synthetic data; real files only with -RealRouteData=<folder>.
#include "RailwayGeodataTestTools.h"
#include "Algo/Count.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Components/SkyLightComponent.h"
#include "Engine/DirectionalLight.h"
#include "Engine/ExponentialHeightFog.h"
#include "Engine/SkyLight.h"
#include "GeoTerrainBuild.h"
#include "GeoUnreal/RailwayGeoTerrainBlockComponent.h"
#include "Landscape.h"
#include "LandscapeStreamingProxy.h"
#include "LandscapeSubsystem.h"
#include "Materials/Material.h"
#include "GeoLandscapeWriter.h"
#include "JsonObjectConverter.h"
#include "Misc/FileHelper.h"
#include "RailwayEnvironment.h"
#include "LevelEditor.h"
#include "ScopedTransaction.h"
#include "SRailwayLandscapeWindow.h"
#include "WorldPartition/WorldPartitionHelpers.h"

namespace RailwayTerrainTest
{
using namespace RailwayGeodataTest;

UWorld* World() { return GEditor->GetEditorWorldContext().World(); }

/** A narrow corridor of four tiles around the origin. */
constexpr double CorridorWidth = 200;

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

TArray<ALandscape*> Blocks(const FMade& Made) { return FRailwayLandscapeGenerator::FindBlocks(World(), FName(Made.Draft.RouteId)); }

int32 ProxyCount()
{
	int32 Count = 0;
	FWorldPartitionHelpers::ForEachActorDescInstance<ALandscapeStreamingProxy>(World()->GetWorldPartition(), [&Count](const auto*) { ++Count; return true; });
	return Count;
}

const URailwayGeoTerrainBlockComponent* RecordOf(const ALandscape* L) { return L->FindComponentByClass<URailwayGeoTerrainBlockComponent>(); }

bool RunBuild(FRailwayTerrainBuild& Build)
{
	while (Build.Step()) {}
	return Build.Succeeded();
}

/**
 * Heights where the user finds them: collision in the level, compared with the source at the same place on earth.
 * The projection of the expected value is the one of this test. Tolerance as in the corridor tests, 1 cm.
 */
void CheckHeights(FAutomationTestBase& Test, const FMade& Made, TFunctionRef<bool(double X, double Y)> Covered = [](double, double) { return true; })
{
	if (!FApp::CanEverRender()) { Test.AddInfo(TEXT("NullRHI: heights and collision NOT CHECKED")); return; }
	FRailwayLandscapeGenerator::LoadBlocks(World(), Blocks(Made));
	const auto* Frames = UWorld::GetSubsystem<URailwayGeoSubsystem>(World());
	const FName Id(Made.Draft.RouteId);
	double Worst = 0;
	int32 Hits = 0;
	const auto Trace = [&](double X, double Y, FHitResult& Hit)
	{
		return World()->LineTraceSingleByChannel(Hit, *Frames->RouteToWorldCm(Id, {X, Y, 2000}), *Frames->RouteToWorldCm(Id, {X, Y, -2000}), ECC_Visibility) && Cast<ALandscapeProxy>(Hit.GetActor());
	};
	// On and beside the borders of tiles (0) and proxies (510), and inside.
	for (const double X : {-300., -120.5, -1., 0., 1., 100., 254.5, 509., 510., 511., 600.})
		for (const double Y : {-190., -33.3, -1., 0., 1., 77.7, 190.})
		{
			FHitResult Hit;
			const bool bHit = Trace(X, Y, Hit);
			if (!Test.TestEqual(FString::Printf(TEXT("Terrain at %.1f, %.1f"), X, Y), bHit, Covered(X, Y)) || !bHit) continue;
			const auto Place = Frames->WorldToGeographic(Id, Hit.ImpactPoint);
			if (!Test.TestTrue(TEXT("Place on earth"), Place.IsSet())) return;
			const FVector2D P = Utm(FMath::RadiansToDegrees(Place->Geographic.LatRad), FMath::RadiansToDegrees(Place->Geographic.LonRad));
			Worst = FMath::Max(Worst, FMath::Abs(Place->Geographic.HeightM - Plane(P.X, P.Y)));
			++Hits;
		}
	Test.TestTrue(FString::Printf(TEXT("Largest height difference %.2f mm at %d places"), Worst * 1000, Hits), Hits > 0 && Worst <= .01);
	Test.AddInfo(FString::Printf(TEXT("Largest height difference %.2f mm at %d places"), Worst * 1000, Hits));
	// Unreal centimetres above the anchor, without any function of the SDK.
	const FVector Anchor = RailwayWizard::AnchorLocation(Made.Draft);
	FHitResult Hit;
	if (Covered(0, 0) && Test.TestTrue(TEXT("Hit at the origin"), World()->LineTraceSingleByChannel(Hit, Anchor + FVector(0, 0, 200000), Anchor - FVector(0, 0, 200000), ECC_Visibility)))
		Test.TestEqual(TEXT("Z at the origin in cm"), Hit.ImpactPoint.Z - Anchor.Z, (Plane(OriginUtm().X, 0) - 204.) * 100, 1.);
}

FRailwayTerrainStatus Status(const FMade& Made) { return FRailwayTerrainStatus::Of(*Made.Route(), World()); }
bool RouteHas(FName Code) { return URailwayEditorSubsystem::Get()->Issues().ContainsByPredicate([Code](const auto& I) { return I.Code == Code; }); }
bool OpenRoute(const FMade& Made) { FText Error; return URailwayEditorSubsystem::Get()->OpenRoute(Made.Route(), Error); }

/** Data from 2500 m south to North metres north of the origin. */
void Source(const FData& Data, double North) { Data.Heights(TEXT("heights/a.tif"), 2500, 2500, 2500, North); }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayTerrainRulesTest, "Railway.Editor.Terrain.Rules", RailwayWizardTest::Flags)
bool FRailwayTerrainRulesTest::RunTest(const FString&)
{
	using namespace RailwayTerrainTest;
	FData Data;
	FText Error;
	Data.Session->Target = Target();
	if (!TestTrue(TEXT("Choose"), FData::Choose(*Data.Session, Data.Folder, Error))) return false;
	FData::Run(*Data.Session);
	FRailwayTerrainSettings S;
	const auto Plan = [&] { return FRailwayTerrainBuild::CheckCorridor(*Data.Session->Check->Manifest(), S); };
	TestTrue(TEXT("Without heights nothing is planned"), Plan().Has(TEXT("Terrain.NotChecked")) && Plan().HasErrors());

	Source(Data, 2500);
	FData::Run(*Data.Session);
	auto P = Plan();
	const int32 Tiles = P.Cost.TilesFull;
	TestTrue(TEXT("Complete: no question"), Tiles > 0 && !P.HasErrors() && !P.HasGaps() && P.GapKey.IsEmpty() && P.TilesToGenerate() == Tiles);
	TestTrue(TEXT("One Landscape with four proxies per tile"), P.Landscapes == Tiles && P.Proxies == Tiles * 4 && P.DiskNeeded > 0 && P.MemoryNeeded > 0);
	S.ComponentsPerBlock = 2;
	TestTrue(TEXT("Smaller Landscapes"), Plan().Landscapes == Tiles * 4 && Plan().Proxies == Tiles * 4);
	S.ComponentsPerBlock = 3;
	TestTrue(TEXT("A layout that does not fit a tile"), Plan().Has(TEXT("Terrain.Layout")) && Plan().HasErrors());
	S = {};
	for (const double Bad : {-1., 6000., double(NAN)}) { S.VerticalHeadroomMeters = Bad; TestTrue(TEXT("Height reserve"), Plan().Has(TEXT("Terrain.Headroom"))); }
	S = {};
	S.Material = TSoftObjectPtr<UMaterialInterface>(FSoftObjectPath(TEXT("/Game/RailwayMissing/M.M")));
	AddExpectedMessage(TEXT("RailwayMissing"), ELogVerbosity::Warning, EAutomationExpectedErrorFlags::Contains, -1);
	TestTrue(TEXT("Missing material"), Plan().Has(TEXT("Terrain.Material")) && Plan().HasErrors());
	S.Material = TSoftObjectPtr<UMaterialInterface>(FSoftObjectPath(TEXT("/Engine/EngineMaterials/DefaultMaterial.DefaultMaterial")));
	TestFalse(TEXT("Surface material"), Plan().HasErrors());
	S = {};
	FRailwayTerrainBuild::Fault = [](FName Stage, int32) { return Stage == TEXT("Disk"); };
	TestTrue(TEXT("Full disk"), Plan().Has(TEXT("Terrain.Disk")) && Plan().HasErrors());
	FRailwayTerrainBuild::Fault = nullptr;

	Source(Data, 200);
	FData::Run(*Data.Session);
	P = Plan();
	TestTrue(TEXT("Gaps need a consent and are named"), P.Has(TEXT("Terrain.Gaps")) && P.HasErrors() && P.PartialTiles.Num() + P.MissingTiles.Num() > 0 && !P.GapKey.IsEmpty());
	TestTrue(TEXT("Incomplete tiles are left out"), P.TilesLeftOut == P.Cost.TilesPartial && P.TilesToGenerate() == P.Cost.TilesFull);
	S.AcceptedGaps = P.GapKey;
	TestTrue(TEXT("Accepted"), !Plan().HasErrors() && Plan().Has(TEXT("Terrain.GapsAccepted")));
	S.Gaps = ERailwayLandscapeNoData::ClipToValidData;
	TestTrue(TEXT("Another strategy needs a new consent"), Plan().Has(TEXT("Terrain.Gaps")) && Plan().HasErrors());
	S.AcceptedGaps = Plan().GapKey;
	TestFalse(TEXT("Accepted again"), Plan().HasErrors());
	TestTrue(TEXT("Cut tiles are generated"), Plan().TilesLeftOut == 0 && Plan().TilesToGenerate() == P.Cost.TilesFull + P.Cost.TilesPartial);
	Source(Data, 150);
	FData::Run(*Data.Session);
	TestTrue(TEXT("Other gaps need a new consent"), Plan().Has(TEXT("Terrain.Gaps")) && Plan().GapKey != S.AcceptedGaps);
	Data.Heights(TEXT("heights/a.tif"), 21000, 0, -20000, 1000);
	FData::Run(*Data.Session);
	TestTrue(TEXT("Elsewhere"), Plan().Has(TEXT("Terrain.NoHeights")) && Plan().HasErrors());

	// The settings of a draft survive the way through its file.
	FScope Scope;
	auto Draft = Gernrode();
	Draft.bTerrain = Draft.bEnvironment = true;
	Draft.Terrain.Gaps = ERailwayLandscapeNoData::ClipToValidData;
	Draft.Terrain.AcceptedGaps = TEXT("key");
	Draft.Terrain.ComponentsPerBlock = 2;
	Draft.Terrain.Material = S.Material = TSoftObjectPtr<UMaterialInterface>(FSoftObjectPath(TEXT("/Engine/EngineMaterials/DefaultMaterial.DefaultMaterial")));
	TestTrue(TEXT("Draft is saved: ") + Error.ToString(), RailwayDrafts::Save(Draft, Error));
	FRailwayRouteDraft Read;
	TestTrue(TEXT("Draft is read"), RailwayDrafts::Load(RailwayDrafts::DraftFile(Draft.Id), Read, Error) && Read.bTerrain && Read.bEnvironment && Read.Terrain.Gaps == Draft.Terrain.Gaps && Read.Terrain.AcceptedGaps == TEXT("key") && Read.Terrain.ComponentsPerBlock == 2 && Read.Terrain.Material == Draft.Terrain.Material);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayTerrainCreateTest, "Railway.Editor.Terrain.Create", RailwayWizardTest::Flags)
bool FRailwayTerrainCreateTest::RunTest(const FString&)
{
	using namespace RailwayTerrainTest;
	FScope Scope;
	FData Data;
	const auto Before = Content();
	Source(Data, 2500);
	{ // complete, with light and own layout
		FMade Made;
		Made.Draft.bTerrain = Made.Draft.bEnvironment = true;
		Made.Draft.Terrain.Material = TSoftObjectPtr<UMaterialInterface>(FSoftObjectPath(TEXT("/Engine/EngineMaterials/DefaultMaterial.DefaultMaterial")));
		if (!Made.Make(*this, Data)) return false;
		for (const FText& Line : Made.Creation->TerrainReport()) AddInfo(Line.ToString());
		TestTrue(TEXT("Report"), Made.Creation->TerrainReport().Num() >= 4);
		TestTrue(TEXT("Generated: ") + Status(Made).Text.ToString(), Status(Made).State == ERailwayTerrainState::Generated && Status(Made).TilesBuilt == 4 && Status(Made).Blocks == 4);
		TestEqual(TEXT("Streaming proxies"), ProxyCount(), 16);
		for (const ALandscape* L : Blocks(Made))
			TestTrue(TEXT("Own material and streaming"), L->LandscapeMaterial == Made.Draft.Terrain.Material.Get() && L->IsPackageExternal());
		TestTrue(TEXT("Everything is saved"), RailwayWizard::UnsavedLevelPackages().IsEmpty());
		TestTrue(TEXT("Light and sky are complete"), RailwayEnvironment::Inspect(World()).Missing().IsEmpty() && RailwayEnvironment::Inspect(World()).Systems.IsEmpty());
		TestTrue(TEXT("Workspace"), OpenRoute(Made) && !RouteHas(TEXT("Terrain.Empty")) && !RouteHas(TEXT("Terrain.Partial")) && !URailwayEditorSubsystem::Get()->Issues().ContainsByPredicate([](const auto& I) { return I.Severity == ERailwayIssueSeverity::Error; }));
		CheckHeights(*this, Made);
		for (const ALandscape* L : Blocks(Made))
			for (TActorIterator<ALandscapeStreamingProxy> It(World()); It; ++It)
				if (It->GetLandscapeActor() == L) TestTrue(TEXT("Proxies agree with their Landscape"), It->GetTargetLayers().Num() == L->GetTargetLayers().Num());
		if (!Made.Reload(*this)) return false;
		TestTrue(TEXT("Generated after opening again"), Status(Made).State == ERailwayTerrainState::Generated && ProxyCount() == 16);
		TestTrue(TEXT("Light and sky after opening again"), RailwayEnvironment::Inspect(World()).Missing().IsEmpty());
		CheckHeights(*this, Made);
		TestTrue(TEXT("Looking changes nothing"), RailwayWizard::UnsavedLevelPackages().IsEmpty());
		{ // the streaming proxies can be unloaded and come back
			FRailwayLandscapeGenerator::LoadBlocks(World(), Blocks(Made));
			TWeakObjectPtr<ALandscapeStreamingProxy> Loaded;
			for (TActorIterator<ALandscapeStreamingProxy> It(World()); It; ++It) Loaded = *It;
			FString Why;
			TestTrue(TEXT("A proxy is loaded"), Loaded.IsValid());
			TestTrue(TEXT("Unload: ") + Why, FRailwayLandscapeGenerator::SaveBlocks(World(), Blocks(Made), true, Why));
			CheckHeights(*this, Made);
		}
		if (!UndoAll(*this, *Made.Creation) || !Same(*this, TEXT("Undo"), Before, Content())) return false;
	}
	{ // gaps: refused without a consent, then only where heights exist
		Source(Data, 100);
		FMade Made;
		Made.Draft.bTerrain = true;
		{
			FMade Silent;
			Silent.Draft.bTerrain = true;
			TestFalse(TEXT("No creation without a consent"), Silent.Start(*this, Data, false));
			TestTrue(TEXT("Reason: ") + Silent.Error.ToString(), Silent.Error.ToString().Contains(TEXT("gaps")));
		}
		Same(*this, TEXT("Refusal"), Before, Content());
		if (!Made.Make(*this, Data, true)) return false;
		TestTrue(TEXT("Partial: ") + Status(Made).Text.ToString(), Status(Made).State == ERailwayTerrainState::Partial && Status(Made).TilesBuilt == 2 && Blocks(Made).Num() == 2);
		TestTrue(TEXT("Workspace says so"), OpenRoute(Made) && RouteHas(TEXT("Terrain.Partial")));
		// Direction 90: +Y points south.
		CheckHeights(*this, Made, [](double, double Y) { return Y >= 0; });
		if (!UndoAll(*this, *Made.Creation) || !Same(*this, TEXT("Undo of the partial terrain"), Before, Content())) return false;
	}
	{ // cut Landscapes are smaller than their layout
		FMade Made;
		Made.Draft.bTerrain = true;
		Made.Draft.Terrain.Gaps = ERailwayLandscapeNoData::ClipToValidData;
		Data.Heights(TEXT("heights/a.tif"), 600, 600, 600, 600);
		if (!Made.Make(*this, Data, true)) return false;
		const auto S = FRailwayTerrainBuild::SettingsFor(*Made.Route(), World());
		TestTrue(TEXT("Every Landscape was cut"), !Blocks(Made).IsEmpty() && !Blocks(Made).ContainsByPredicate([](const ALandscape* L) { return RecordOf(L)->ComponentCount.GetMax() >= 4; }));
		TestTrue(TEXT("Layout of cut Landscapes"), S.ComponentsPerBlock == 4 && S.Gaps == ERailwayLandscapeNoData::ClipToValidData && !FRailwayTerrainBuild::Check(*Made.Route(), World(), S).Has(TEXT("Terrain.Replace")));
		if (!UndoAll(*this, *Made.Creation) || !Same(*this, TEXT("Undo of the cut terrain"), Before, Content())) return false;
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayTerrainInterruptionTest, "Railway.Editor.Terrain.Interruption", RailwayWizardTest::Flags)
bool FRailwayTerrainInterruptionTest::RunTest(const FString&)
{
	using namespace RailwayTerrainTest;
	FScope Scope;
	ON_SCOPE_EXIT { FRailwayTerrainBuild::Fault = nullptr; };
	FData Data;
	const auto Before = Content();
	AddExpectedMessage(TEXT("Route creation stopped"), ELogVerbosity::Warning, EAutomationExpectedErrorFlags::Contains, -1);
	Source(Data, 2500);
	// 0: new process after two tiles, continue; 1: the same, undo; 2: memory runs out, continue; 3: fault before the next tile, undo;
	// 4: fault after the environment, continue; 5: fault before it, undo.
	for (int32 Case = 0; Case < 6; ++Case)
	{
		const FString Name = FString::Printf(TEXT("Case %d: "), Case);
		FMade Made;
		Made.Draft.bTerrain = Made.Draft.bEnvironment = true;
		if (!TestTrue(Name + TEXT("Start ") + Made.Error.ToString(), Made.Start(*this, Data, false))) return false;
		if (Case == 2 || Case == 3) FRailwayTerrainBuild::Fault = [Case](FName Stage, int32 Tile) { return Stage == (Case == 2 ? TEXT("Memory") : TEXT("Tile")) && Tile == 2; };
		if (Case >= 4) FRailwayRouteCreation::Fault = [Case](ERailwayCreationStep Step, bool bAfter) { return Step == ERailwayCreationStep::Environment && bAfter == (Case == 4); };
		if (Case < 2)
		{
			while (Blocks(Made).Num() < 2)
				if (!TestTrue(Name + TEXT("Runs ") + Made.Error.ToString(), Made.Creation->Run(Made.Error) && !Made.Creation->IsFinished())) return false;
		}
		else TestTrue(Name + TEXT("Stops with a reason"), !RunAll(*Made.Creation, Made.Error) && !Made.Error.IsEmpty());
		FRailwayTerrainBuild::Fault = nullptr;
		FRailwayRouteCreation::Fault = nullptr;
		TestEqual(Name + TEXT("Finished tiles stay"), Blocks(Made).Num(), Case < 4 ? 2 : 4);
		// As in a new process: only journal and files are left.
		Made.Creation.Reset();
		UEditorLoadingAndSavingUtils::NewBlankMap(false);
		Made.Creation = FRailwayRouteCreation::Resume(Made.Draft.Id, Made.Error);
		if (!TestTrue(Name + TEXT("Resume ") + Made.Error.ToString(), Made.Creation.IsValid())) return false;
		if (Case % 2 == 0)
		{
			if (!TestTrue(Name + TEXT("Continues ") + Made.Error.ToString(), RunAll(*Made.Creation, Made.Error))) return false;
			TestTrue(Name + TEXT("Complete"), Status(Made).State == ERailwayTerrainState::Generated && Blocks(Made).Num() == 4 && ProxyCount() == 16);
			TestTrue(Name + TEXT("Light once"), RailwayEnvironment::Inspect(World()).Present[0].Num() == 1);
			if (Case == 0) CheckHeights(*this, Made);
		}
		if (!UndoAll(*this, *Made.Creation) || !Same(*this, Name + TEXT("Undo"), Before, Content())) return false;
	}

	{ // A refused start is no crash.
		FMade Made;
		Made.Draft.bTerrain = true;
		if (!TestTrue(TEXT("Start ") + Made.Error.ToString(), Made.Start(*this, Data, false))) return false;
		while (Made.Creation->Next() != ERailwayCreationStep::Terrain)
			if (!TestTrue(TEXT("Runs ") + Made.Error.ToString(), Made.Creation->Run(Made.Error))) return false;
		FRailwayTerrainBuild::Fault = [](FName Stage, int32) { return Stage == TEXT("Disk"); };
		TestTrue(TEXT("Terrain is refused"), !RunAll(*Made.Creation, Made.Error) && Blocks(Made).IsEmpty());
		FRailwayTerrainBuild::Fault = nullptr;
		const FGuid Id = Made.Draft.Id;
		for (const bool bStarted : {false, true})
		{
			Made.Creation.Reset();
			Made.Creation = FRailwayRouteCreation::Resume(Id, Made.Error);
			if (!TestTrue(TEXT("Resume ") + Made.Error.ToString(), Made.Creation.IsValid())) return false;
			TestFalse(bStarted ? TEXT("Stop before the first tile is no crash") : TEXT("Refusal is no crash"), Made.Creation->State().bWorking);
			if (!bStarted) TestTrue(TEXT("Prepares the run"), Made.Creation->Run(Made.Error) && Blocks(Made).IsEmpty());
		}
		if (!UndoAll(*this, *Made.Creation) || !Same(*this, TEXT("Undo after a refusal"), Before, Content())) return false;
	}

	for (const bool bClosed : {false, true}) // the wizard stays open or not
	{ // The user generates in the same level between Stop and Continue, then the run fails.
		FMade Made;
		Made.Draft.bTerrain = true;
		if (!TestTrue(TEXT("Start ") + Made.Error.ToString(), Made.Start(*this, Data, false))) return false;
		while (Blocks(Made).Num() < 2)
			if (!TestTrue(TEXT("Runs ") + Made.Error.ToString(), Made.Creation->Run(Made.Error) && !Made.Creation->IsFinished())) return false;
		if (bClosed) Made.Creation.Reset();
		else Made.Creation->Pause();
		if (!Made.Reload(*this)) return false;
		FString Why;
		ALandscape* Mine = IRailwayLandscapeWriter::Get().Create(*World(), FVector(900000, 900000, 0), FRotator::ZeroRotator, FVector(100, 100, 100), FIntPoint(1, 1), 1, 63, nullptr, 1, Why);
		if (!TestNotNull(TEXT("Landscape of the user ") + Why, Mine)) return false;
		Mine->SetActorLabel(TEXT("RailwayTerrain_") + Made.Draft.RouteId + TEXT("_50_50"));
		TArray<UPackage*> Files = {Mine->GetPackage()};
		for (TActorIterator<ALandscapeStreamingProxy> It(World()); It; ++It) if (It->GetLandscapeActor() == Mine) Files.Add(It->GetPackage());
		TestTrue(TEXT("Save the Landscape of the user"), Files.Num() == 2 && UEditorLoadingAndSavingUtils::SavePackages(Files, false));
		TArray<FString> Names;
		for (const UPackage* File : Files) Names.Add(FPaths::GetBaseFilename(File->GetName()));
		if (bClosed) Made.Creation = FRailwayRouteCreation::Resume(Made.Draft.Id, Made.Error);
		if (!TestTrue(TEXT("Resume ") + Made.Error.ToString(), Made.Creation.IsValid())) return false;
		FRailwayTerrainBuild::Fault = [](FName Stage, int32 Tile) { return Stage == TEXT("Memory") && Tile == 1; };
		TestFalse(TEXT("Fails after Continue"), RunAll(*Made.Creation, Made.Error));
		FRailwayTerrainBuild::Fault = nullptr;
		TestTrue(TEXT("Work of the user is not noted"), !Made.Creation->State().Files.ContainsByPredicate([&Names](const auto& File) { return Names.ContainsByPredicate([&File](const FString& Name) { return File.File.Contains(Name); }); }));
		// The same after a crash of the continued run
		auto Crashed = Made.Creation->State();
		Crashed.bWorking = true;
		Made.Creation.Reset();
		FString Text;
		FJsonObjectConverter::UStructToJsonObjectString(Crashed, Text);
		FFileHelper::SaveStringToFile(Text, *RailwayDrafts::JournalFile(Made.Draft.Id), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
		Made.Creation = FRailwayRouteCreation::Resume(Made.Draft.Id, Made.Error);
		if (!TestTrue(TEXT("Resume again ") + Made.Error.ToString(), Made.Creation.IsValid())) return false;
		TestFalse(TEXT("Work of the user is never offered for deletion"), Made.Creation->PlanUndo().ContainsByPredicate([&Names](const auto& Item) { return Names.ContainsByPredicate([&Item](const FString& Name) { return Item.File.Contains(Name); }); }));
		Made.Creation->Keep();
		Made.Clean(*this, Before);
	}

	// Work of the user between Stop and Undo, and a crash while a tile was saved.
	FMade Made;
	Made.Draft.bTerrain = true;
	if (!TestTrue(TEXT("Start ") + Made.Error.ToString(), Made.Start(*this, Data, false))) return false;
	while (Blocks(Made).Num() < 2)
		if (!TestTrue(TEXT("Runs ") + Made.Error.ToString(), Made.Creation->Run(Made.Error) && !Made.Creation->IsFinished())) return false;
	const auto OwnPlan = Made.Creation->PlanUndo();
	const FString ManifestName = FPaths::GetCleanFilename(RailwayWizard::PackageFile(RailwayWizard::GeodataPackages(Made.Draft)[1], false));
	const auto PlanOf = [](const TArray<FRailwayUndoItem>& Plan, const FString& Part) { return Plan.FindByPredicate([&Part](const auto& Item) { return Item.File.Contains(Part); }); };
	TestTrue(TEXT("Everything can go after Stop"), !OwnPlan.ContainsByPredicate([](const auto& Item) { return !Item.bRemove || Item.bUnverified; }));
	// Another Landscape, as "Generate Landscape" for a second route would make it.
	FString Why;
	auto& Writer = IRailwayLandscapeWriter::Get();
	ALandscape* Foreign = Writer.Create(*World(), FVector(900000, 900000, 0), FRotator::ZeroRotator, FVector(100, 100, 100), FIntPoint(1, 1), 1, 63, nullptr, 1, Why);
	if (!TestNotNull(TEXT("Second Landscape ") + Why, Foreign)) return false;
	Foreign->SetActorLabel(TEXT("RailwayTerrain_") + Made.Draft.RouteId + TEXT("_B_0_0"));
	TArray<UPackage*> ForeignFiles = {Foreign->GetPackage()};
	for (TActorIterator<ALandscapeStreamingProxy> It(World()); It; ++It) if (It->GetLandscapeActor() == Foreign) ForeignFiles.Add(It->GetPackage());
	TestTrue(TEXT("Save the second Landscape"), UEditorLoadingAndSavingUtils::SavePackages(ForeignFiles, false));
	const FString ForeignName = FPaths::GetBaseFilename(Foreign->GetPackage()->GetName());
	auto Plan = Made.Creation->PlanUndo();
	TestTrue(TEXT("After Stop the second Landscape is not ours"), !PlanOf(Plan, ForeignName) && Plan.Num() == OwnPlan.Num() && !Plan.ContainsByPredicate([](const auto& Item) { return Item.bRemove; }));

	auto Crashed = Made.Creation->State();
	Crashed.Files.RemoveAll([](const auto& File) { return File.bTerrain; });
	Crashed.bWorking = true;
	Made.Creation.Reset();
	UEditorLoadingAndSavingUtils::NewBlankMap(false);
	FString Text;
	FJsonObjectConverter::UStructToJsonObjectString(Crashed, Text);
	TestTrue(TEXT("Journal of a crash"), FFileHelper::SaveStringToFile(Text, *RailwayDrafts::JournalFile(Made.Draft.Id), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM));
	Made.Creation = FRailwayRouteCreation::Resume(Made.Draft.Id, Made.Error);
	if (!TestTrue(TEXT("Resume ") + Made.Error.ToString(), Made.Creation.IsValid())) return false;
	Plan = Made.Creation->PlanUndo();
	TestTrue(TEXT("After a crash the second Landscape is not ours either"), !PlanOf(Plan, ForeignName));
	TestEqual(TEXT("The tiles of the crashed run are found"), Plan.Num(), OwnPlan.Num());
	TestTrue(TEXT("They are named for the user"), Plan.ContainsByPredicate([](const auto& Item) { return Item.bUnverified && Item.Label.StartsWith(TEXT("RailwayTerrain_")); }));
	if (!TestTrue(TEXT("Continues after the crash ") + Made.Error.ToString(), RunAll(*Made.Creation, Made.Error))) return false;
	TestTrue(TEXT("Complete after the crash"), Status(Made).State == ERailwayTerrainState::Generated && Blocks(Made).Num() == 4 && ProxyCount() == 17);
	Plan = Made.Creation->PlanUndo();
	TestTrue(TEXT("Still marked, second Landscape still foreign"), !PlanOf(Plan, ForeignName) && Plan.ContainsByPredicate([](const auto& Item) { return Item.bUnverified; }));

	// The user edits the corridor file after a clean end of a step: it stays.
	auto* Edited = ManifestOf(FName(Made.Draft.RouteId));
	Edited->Tiles[0].Diagnostics.Add(TEXT("Note of the user"));
	Edited->MarkPackageDirty();
	UEditorLoadingAndSavingUtils::SavePackages({Edited->GetPackage()}, false);
	Plan = Made.Creation->PlanUndo();
	TestTrue(TEXT("Edited corridor file stays"), PlanOf(Plan, ManifestName) && !PlanOf(Plan, ManifestName)->bRemove);
	Made.Creation->Keep();
	Made.Clean(*this, Before);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayTerrainLaterTest, "Railway.Editor.Terrain.Later", RailwayWizardTest::Flags)
bool FRailwayTerrainLaterTest::RunTest(const FString&)
{
	using namespace RailwayTerrainTest;
	FScope Scope;
	ON_SCOPE_EXIT { FRailwayTerrainBuild::Fault = nullptr; };
	FData Data;
	const auto Clean = Content();
	Source(Data, 2500);
	FMade Made;
	if (!Made.Make(*this, Data)) return false;
	const TStrongObjectPtr Route(Made.Route()); // assets stay in memory when a level is opened
	TestTrue(TEXT("Planned only"), Status(Made).State == ERailwayTerrainState::Planned && Blocks(Made).IsEmpty());
	TestTrue(TEXT("Workspace: no terrain"), OpenRoute(Made) && RouteHas(TEXT("Terrain.Empty")));
	auto S = FRailwayTerrainBuild::SettingsFor(*Route, World());
	const auto Check = [&] { return FRailwayTerrainBuild::Check(*Route, World(), S); };
	FText Error;
	auto Before = Content();
	const auto Refused = [&](const TCHAR* What, FName Code)
	{
		TestTrue(FString(What) + TEXT(": found"), Check().Has(Code) && Check().HasErrors());
		TestFalse(FString(What) + TEXT(": refused"), FRailwayTerrainBuild::Start(*Route, World(), S, Error).IsValid());
		TestFalse(FString(What) + TEXT(": reason"), Error.IsEmpty());
		Same(*this, What, Before, Content());
	};
	TestFalse(TEXT("Ready"), Check().HasErrors());

	// Inputs that must not be used
	const TStrongObjectPtr Terrain(Route->Terrain.LoadSynchronous());
	const TStrongObjectPtr Manifest(ManifestOf(Route->DefinitionId));
	const auto SetWidth = [&](double Value) { Terrain->Corridor.HalfWidthsMeters = {Value}; };
	SetWidth(700);
	Refused(TEXT("Other width"), TEXT("Terrain.Inconsistent"));
	TestTrue(TEXT("Other width in the workspace"), OpenRoute(Made) && RouteHas(TEXT("Geodata.WidthMismatch")) && Status(Made).State == ERailwayTerrainState::OutOfDate);
	TestTrue(TEXT("Repair ") + Error.ToString(), FRailwayGeodataImport::AlignTerrain(*Route, Error) && Terrain->Corridor.HalfWidthsMeters == TArray<double>{CorridorWidth} && !Check().HasErrors());
	Before = Content(); // the repair has saved the terrain settings
	const FName Line = Terrain->Corridor.CentrelineSource;
	Terrain->Corridor.CentrelineSource = NAME_None;
	Refused(TEXT("Other line"), TEXT("Terrain.Inconsistent"));
	Terrain->Corridor.CentrelineSource = Line;
	const FString ManifestFile = RailwayWizard::PackageFile(Manifest->GetPackage()->GetName(), false);
	FPlatformFileManager::Get().GetPlatformFile().SetReadOnly(*ManifestFile, true);
	Refused(TEXT("Write-protected"), TEXT("Terrain.ReadOnly"));
	FPlatformFileManager::Get().GetPlatformFile().SetReadOnly(*ManifestFile, false);
	World()->SpawnActor<AStaticMeshActor>();
	Refused(TEXT("Unsaved level"), TEXT("Terrain.Unsaved"));
	if (!Made.Reload(*this)) return false; // discards the actor

	// Rollback of a complete and of a cancelled run
	for (const bool bCancel : {false, true})
	{
		auto Build = FRailwayTerrainBuild::Start(*Route, World(), S, Error);
		if (!TestTrue(TEXT("Start: ") + Error.ToString(), Build.IsValid())) return false;
		if (bCancel)
		{
			while (Build->TilesDone() < 2 && Build->Step()) {}
			Build->Cancel();
			TestTrue(TEXT("Cancelled"), Build->WasCancelled() && !Build->Succeeded() && Blocks(Made).Num() == 2 && Status(Made).State == ERailwayTerrainState::Partial);
			TestTrue(TEXT("Finished tiles are saved"), RailwayWizard::UnsavedLevelPackages().IsEmpty());
		}
		else
		{
			TestTrue(TEXT("Generate: ") + Build->GetError().ToString(), RunBuild(*Build));
			CheckHeights(*this, Made);
		}
		auto& Tile = Manifest->Tiles[0];
		const FString Hash = Tile.ContentHash;
		Tile.ContentHash = TEXT("newer import"); // while the window is still open
		TestTrue(TEXT("Roll back: ") + Error.ToString(), Build->RollBack(Error));
		RunBuild(*Build);
		TestTrue(TEXT("The newer import stays"), Tile.ContentHash == TEXT("newer import") && Tile.Generation == ERailwayTileGeneration::NotGenerated && Tile.Blocks.IsEmpty());
		Tile.ContentHash = Hash;
		TestTrue(TEXT("Save the manifest"), UEditorLoadingAndSavingUtils::SavePackages({Manifest->GetPackage()}, false));
		TestTrue(TEXT("Rolled back: ") + Build->GetError().ToString(), Build->WasRolledBack() && Blocks(Made).IsEmpty() && ProxyCount() == 0 && Status(Made).State == ERailwayTerrainState::Planned);
		const auto After = Content(); // the manifest is written again, with the same meaning
		for (const auto& File : Before) if (!File.Key.EndsWith(FPaths::GetCleanFilename(ManifestFile))) TestTrue(TEXT("Unchanged ") + File.Key, After.FindRef(File.Key) == File.Value);
		for (const auto& File : After) // Unreal leaves the empty folders of deleted actors
			if (File.Value != TEXT("folder")) TestTrue(TEXT("Nothing is left ") + File.Key, Before.Contains(File.Key));
		if (!Made.Reload(*this)) return false;
		TestTrue(TEXT("Still empty after opening again"), Blocks(Made).IsEmpty() && ProxyCount() == 0);
	}

	// Failure in the middle, retry, no rollback of what the user has changed
	FRailwayTerrainBuild::Fault = [](FName Stage, int32 Tile) { return Stage == TEXT("Tile") && Tile == 1; };
	auto First = FRailwayTerrainBuild::Start(*Route, World(), S, Error);
	TestTrue(TEXT("Fails at the second tile"), First && !RunBuild(*First) && !First->GetError().IsEmpty() && Blocks(Made).Num() == 1);
	FRailwayTerrainBuild::Fault = nullptr;
	auto Second = FRailwayTerrainBuild::Start(*Route, World(), S, Error);
	if (!TestTrue(TEXT("Continues: ") + Error.ToString(), Second && RunBuild(*Second) && Second->TilesTotal() == 3 && Blocks(Made).Num() == 4)) return false;
	ALandscape* Edited = nullptr;
	for (ALandscape* L : Blocks(Made))
		if (Second->Created().ContainsByPredicate([L](const auto& F) { return F.Package == L->GetPackage()->GetName(); })) Edited = L;
	if (!TestNotNull(TEXT("A new Landscape"), Edited)) return false;
	const FGuid EditedGuid = Edited->GetOriginalLandscapeGuid();
	Edited->Tags.Add(TEXT("Edited"));
	Edited->MarkPackageDirty();
	TestTrue(TEXT("The user saves"), UEditorLoadingAndSavingUtils::SavePackages({Edited->GetPackage()}, false));
	TestTrue(TEXT("Roll back the second run"), Second->RollBack(Error));
	RunBuild(*Second);
	TestTrue(TEXT("Edited and older Landscapes stay"), !Second->WasRolledBack() && !Second->GetError().IsEmpty() && Blocks(Made).Num() == 2 && Blocks(Made).ContainsByPredicate([&](const ALandscape* L) { return L->GetOriginalLandscapeGuid() == EditedGuid; }));
	TestTrue(TEXT("The status counts them"), Status(Made).State == ERailwayTerrainState::Partial && Status(Made).TilesBuilt == 2);

	// A proxy without its Landscape, as after a crash between two files
	auto Third = FRailwayTerrainBuild::Start(*Route, World(), S, Error);
	if (!TestTrue(TEXT("Third run: ") + Error.ToString(), Third && RunBuild(*Third) && Status(Made).State == ERailwayTerrainState::Generated)) return false;
	TestTrue(TEXT("Nothing left to do"), Check().Has(TEXT("Terrain.UpToDate")) && Check().TilesToGenerate() == 0);
	const auto Complete = Content();
	auto Idle = FRailwayTerrainBuild::Start(*Route, World(), S, Error);
	TestTrue(TEXT("A further run changes nothing"), Idle && RunBuild(*Idle) && Idle->Created().IsEmpty());
	Same(*this, TEXT("Further run"), Complete, Content());

	// The manifest is older than the Landscapes, as after a crash between the two files.
	Manifest->Tiles[0].Generation = ERailwayTileGeneration::OutOfDate;
	UEditorLoadingAndSavingUtils::SavePackages({Manifest->GetPackage()}, false);
	TestTrue(TEXT("Old note is found"), Status(Made).State == ERailwayTerrainState::OutOfDate && Check().bRefresh && !Check().Has(TEXT("Terrain.UpToDate")));
	auto Note = FRailwayTerrainBuild::Start(*Route, World(), S, Error);
	TestTrue(TEXT("Old note is corrected: ") + Error.ToString(), Note && RunBuild(*Note) && Note->Created().IsEmpty() && Status(Made).State == ERailwayTerrainState::Generated && !Check().bRefresh);

	// A height layer of the user, which has to survive the replacement
	auto& Writer = IRailwayLandscapeWriter::Get();
	const FName Artist = FRailwayLandscapeGenerator::ArtistLayer;
	const FIntPoint Block = RecordOf(Blocks(Made)[0])->BlockKey;
	const auto At = [&] { ALandscape* Found = nullptr; for (ALandscape* L : Blocks(Made)) if (RecordOf(L)->BlockKey == Block) Found = L; return Found; };
	const auto Raised = [&](ALandscape* L)
	{
		TArray<double> Z;
		FString Why;
		FRailwayLandscapeGenerator::LoadBlocks(World(), {L});
		return Writer.Read(*L, Artist, Z, Why) && FMath::IsNearlyEqual(Z[Z.Num() / 2] - L->GetActorLocation().Z, 250., 2.);
	};
	{
		ALandscape* L = At();
		FRailwayLandscapeGenerator::LoadBlocks(World(), {L});
		TArray<double> Heights;
		const FIntPoint Size = Writer.Resolution(*L);
		Heights.Init(L->GetActorLocation().Z + 250, Size.X * Size.Y);
		FString Why;
		TestTrue(TEXT("Own layer: ") + Why, Writer.Write(*L, Artist, Heights, Why) && FRailwayLandscapeGenerator::SaveBlocks(World(), {L}, false, Why) && Raised(L));
	}

	// Another layout needs a confirmation of its own.
	S = FRailwayTerrainBuild::SettingsFor(*Route, World());
	TestTrue(TEXT("Settings of the existing terrain"), S.ComponentsPerBlock == 4 && S.WorldPartitionGridSize == 2);
	S.WorldPartitionGridSize = 1;
	const auto Painted = Content();
	TestTrue(TEXT("Replacing needs a consent"), Check().Has(TEXT("Terrain.Replace")) && !FRailwayTerrainBuild::Start(*Route, World(), S, Error).IsValid());
	Same(*this, TEXT("Refused replacement"), Painted, Content());
	S.bReplaceBlocks = true;
	{ // Nothing can be saved: the new Landscapes hold the only copy of the layer now.
		FRailwayLandscapeGenerator::ForceSaveFailure = true;
		auto Failing = FRailwayTerrainBuild::Start(*Route, World(), S, Error);
		TestTrue(TEXT("Replacement cannot be saved"), Failing && !RunBuild(*Failing) && !Failing->GetError().IsEmpty() && !Failing->RollBack(Error));
		FRailwayLandscapeGenerator::ForceSaveFailure = false;
		TestTrue(TEXT("No Landscape is lost"), Blocks(Made).Num() == 4);
		if (ALandscape* L = At(); TestNotNull(TEXT("Replaced block"), L)) TestTrue(TEXT("The layer is kept"), Raised(L));
		TestTrue(TEXT("Not again before the level is saved"), Check().Has(TEXT("Terrain.Unsaved")) && !FRailwayTerrainBuild::Start(*Route, World(), S, Error).IsValid());
		TestTrue(TEXT("The user saves"), UEditorLoadingAndSavingUtils::SavePackages(RailwayWizard::UnsavedLevelPackages(), true) && RailwayWizard::UnsavedLevelPackages().IsEmpty());
		if (!Made.Reload(*this)) return false;
		if (ALandscape* L = At(); TestNotNull(TEXT("Replaced block after opening again"), L)) TestTrue(TEXT("The layer is in the saved file"), Raised(L));
		TestEqual(TEXT("One tile is replaced (16 proxies), its old files are gone, three are as before (4 each)"), ProxyCount(), 28);
		TestEqual(TEXT("Four Landscapes"), Blocks(Made).Num(), 4);
	}
	TestTrue(TEXT("Confirmed"), !Check().HasErrors() && Check().Has(TEXT("Terrain.Replacing")));
	auto Replace = FRailwayTerrainBuild::Start(*Route, World(), S, Error);
	TestTrue(TEXT("Replaced: ") + Error.ToString(), Replace && RunBuild(*Replace) && Blocks(Made).Num() == 4 && ProxyCount() == 64);
	TestFalse(TEXT("Older Landscapes cannot come back"), Replace && Replace->RollBack(Error));
	if (!Made.Reload(*this)) return false;
	if (ALandscape* L = At(); TestNotNull(TEXT("Block of the layer"), L))
	{
		TestTrue(TEXT("The layer is in the saved level"), Raised(L));
		FString Why;
		TArray<double> Flat;
		const FIntPoint Size = Writer.Resolution(*L);
		Flat.Init(L->GetActorLocation().Z, Size.X * Size.Y);
		TestTrue(TEXT("Layer is flat again: ") + Why, Writer.Write(*L, Artist, Flat, Why) && FRailwayLandscapeGenerator::SaveBlocks(World(), {L}, false, Why));
	}
	S = FRailwayTerrainBuild::SettingsFor(*Route, World());
	CheckHeights(*this, Made);

	// Orphans
	const FString Lost = Blocks(Made)[0]->GetPackage()->GetName();
	UEditorLoadingAndSavingUtils::NewBlankMap(false);
	TestTrue(TEXT("The file of a Landscape is lost"), IFileManager::Get().Delete(*RailwayWizard::PackageFile(Lost, false)));
	IAssetRegistry::GetChecked().ScanModifiedAssetFiles({RailwayWizard::PackageFile(Lost, false)});
	AddExpectedMessage(TEXT("Landscape"), ELogVerbosity::Warning, EAutomationExpectedErrorFlags::Contains, -1);
	if (!Made.Reload(*this)) return false;
	S = FRailwayTerrainBuild::SettingsFor(*Route, World());
	TestTrue(TEXT("Left-over proxies are found"), Status(Made).State == ERailwayTerrainState::OutOfDate && Check().Has(TEXT("Terrain.Orphans")) && Check().HasErrors());
	S.bRemoveOrphans = true;
	auto Repair = FRailwayTerrainBuild::Start(*Route, World(), S, Error);
	TestTrue(TEXT("Repaired: ") + Error.ToString() + (Repair ? Repair->GetError().ToString() : FString()), Repair && RunBuild(*Repair) && Blocks(Made).Num() == 4 && ProxyCount() == 64);
	CheckHeights(*this, Made);
	Made.Clean(*this, Clean);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayEnvironmentTest, "Railway.Editor.Terrain.Environment", RailwayWizardTest::Flags)
bool FRailwayEnvironmentTest::RunTest(const FString&)
{
	using namespace RailwayTerrainTest;
	using EPart = ERailwayEnvironmentPart;
	FScope Scope;
	ON_SCOPE_EXIT { RailwayEnvironment::Fault = nullptr; };
	const auto Clean = Content();
	FMade Made;
	FText Error;
	TArray<FString> Packages;
	TestTrue(TEXT("Not in an unsaved level"), !RailwayEnvironment::Create(World(), Packages, Error) && !Error.IsEmpty());
	Error = {};
	Made.Creation = FRailwayRouteCreation::Start(Made.Draft, Error);
	if (!TestTrue(TEXT("Route: ") + Error.ToString(), Made.Creation && RunAll(*Made.Creation, Error))) return false;
	const FString Level = RailwayWizard::LevelPackage(Made.Draft);
	const auto Empty = Content();
	TestEqual(TEXT("Everything is missing"), RailwayEnvironment::Inspect(World()).Missing().Num(), int32(EPart::Count));

	for (const EPart Part : {EPart::Sun, EPart::Fog})
	{
		RailwayEnvironment::Fault = [Part](EPart At) { return At == Part; };
		TestTrue(TEXT("Fails with a reason"), !RailwayEnvironment::Create(World(), Packages, Error) && !Error.IsEmpty() && Packages.IsEmpty());
		Error = {};
		RailwayEnvironment::Fault = nullptr;
		Same(*this, TEXT("Nothing is left after a failure"), Empty, Content());
		TestTrue(TEXT("Not in the level either"), RailwayEnvironment::Inspect(World()).Missing().Num() == int32(EPart::Count) && RailwayWizard::UnsavedLevelPackages().IsEmpty());
	}

	// The user has a sun of their own.
	auto* Sun = World()->SpawnActor<ADirectionalLight>();
	Sun->GetComponent()->SetIntensity(3.25f);
	Sun->SetActorRotation(FRotator(-12, 34, 0));
	Sun->SetActorLabel(TEXT("My sun"));
	TestTrue(TEXT("Save the sun"), UEditorLoadingAndSavingUtils::SavePackages(RailwayWizard::UnsavedLevelPackages(), true));
	const auto WithSun = Content();
	TestTrue(TEXT("Add the rest: ") + Error.ToString(), RailwayEnvironment::Create(World(), Packages, Error));
	auto Complete = Content();
	for (const auto& File : WithSun) TestTrue(TEXT("Not changed: ") + File.Key, Complete.FindRef(File.Key) == File.Value);
	const auto State = RailwayEnvironment::Inspect(World());
	TestTrue(TEXT("One sun, the one of the user"), State.Present[0] == TArray<FString>{TEXT("My sun")} && State.Missing().IsEmpty() && Sun->GetComponent()->Intensity == 3.25f);
	for (int32 I = 0; I < int32(EPart::Count); ++I) TestEqual(TEXT("Once: ") + RailwayEnvironment::PartName(EPart(I)).ToString(), State.Present[I].Num(), 1);
	int32 Added = 0;
	for (TActorIterator<AActor> It(World()); It; ++It)
		if (It->GetFolderPath() == RailwayEnvironment::Folder)
		{
			++Added;
			TestTrue(TEXT("Normal, always loaded engine actor: ") + It->GetActorLabel(), It->GetClass()->GetOutermost()->GetName() == TEXT("/Script/Engine") && !It->GetIsSpatiallyLoaded());
		}
	TestEqual(TEXT("Folder"), Added, 4);
	{ // as from the menu
		UEditorLoadingAndSavingUtils::SavePackages(RailwayWizard::UnsavedLevelPackages(), true);
		AActor* Fog = nullptr;
		for (TActorIterator<AExponentialHeightFog> It(World()); It; ++It) Fog = *It;
		UPackage* File = Fog->GetPackage();
		World()->EditorDestroyActor(Fog, false);
		UEditorLoadingAndSavingUtils::SavePackages({File}, false);
		{
			const FScopedTransaction Transaction(INVTEXT("Add Light and Sky"));
			TestTrue(TEXT("Fog again"), RailwayEnvironment::Create(World(), Packages, Error) && RailwayEnvironment::Inspect(World()).Missing().IsEmpty());
		}
		TestTrue(TEXT("Ctrl+Z"), GEditor->UndoTransaction() && RailwayEnvironment::Inspect(World()).Missing() == TArray<EPart>{EPart::Fog});
		TestTrue(TEXT("Ctrl+Y"), GEditor->RedoTransaction() && RailwayEnvironment::Inspect(World()).Missing().IsEmpty());
		UEditorLoadingAndSavingUtils::SavePackages(RailwayWizard::UnsavedLevelPackages(), true);
		Complete = Content();
	}
	TestTrue(TEXT("Again: ") + Error.ToString(), RailwayEnvironment::Create(World(), Packages, Error) && Packages.IsEmpty());
	Same(*this, TEXT("Nothing twice"), Complete, Content());

	UEditorLoadingAndSavingUtils::NewBlankMap(false);
	TestTrue(TEXT("Known without opening the level"), RailwayEnvironment::InspectLevel(Level).Missing().IsEmpty());
	if (!Made.Reload(*this)) return false;
	TestTrue(TEXT("Still there after opening again"), RailwayEnvironment::Inspect(World()).Missing().IsEmpty());

	// A sky system of the user: a plain engine actor with a sky component does not count, a class of its own does.
	for (TActorIterator<AActor> It(World()); It; ++It) if (It->GetFolderPath() == RailwayEnvironment::Folder) World()->EditorDestroyActor(*It, false);
	auto* System = NewObject<UClass>(GetTransientPackage(), TEXT("BP_WeatherSystem_C"), RF_Transient);
	System->SetSuperStruct(AActor::StaticClass());
	System->ClassFlags |= CLASS_Transient;
	System->Bind();
	System->StaticLink(true);
	System->AssembleReferenceTokenStream();
	System->GetDefaultObject();
	if (auto* Weather = World()->SpawnActor(System)) TestTrue(TEXT("Nothing is added beside a weather system"), RailwayEnvironment::Inspect(World()).Systems.Num() == 1 && RailwayEnvironment::Inspect(World()).Missing().IsEmpty());
	else TestTrue(TEXT("Weather system of the test"), false);
	Made.Clean(*this, Clean);
	return true;
}

// ---------------------------------------------------------------- windows

namespace RailwayTerrainTest
{
struct FTerrainTour
{
	FWindowRun Run;
	TUniquePtr<FData> Data;
	FString Line, Heights, HalfWidth;
	bool bReal = false;
	double Limit = 120, Started = 0, Last = 0, Longest = 0;
};

/** The way of a user: wizard with terrain and light, workspace, open again, generate again. */
bool TerrainTour(FAutomationTestBase& Test, const TSharedRef<FTerrainTour>& Run)
{
	auto* T = &Test;
	const FUser User{Test};
	FUser Later{Test};
	Later.Root = []() -> TSharedPtr<SWidget> { return SRailwayLandscapeWindow::Current(); };
	using EPhase = SRailwayRouteWizard::EPhase;
	const auto Step = [T, Run](TFunction<void()> Do, float Pause = .3f, bool bAlways = false)
	{
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([T, Run, Do, bAlways] { if (bAlways || !T->HasAnyErrors()) Do(); return true; }));
		ADD_LATENT_AUTOMATION_COMMAND(FEngineWaitLatentCommand(Pause));
	};
	const auto Until = [T, Run](const TCHAR* What, TFunction<bool()> Ready)
	{
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Run] { Run->Started = Run->Last = FPlatformTime::Seconds(); Run->Longest = 0; return true; }));
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([T, Run, What, Ready]
		{
			if (T->HasAnyErrors()) return true;
			const double Now = FPlatformTime::Seconds();
			Run->Longest = FMath::Max(Run->Longest, Now - Run->Last);
			Run->Last = Now;
			const bool bReady = Ready();
			if (!bReady && Now - Run->Started < Run->Limit) return false;
			T->TestTrue(What, bReady);
			T->AddInfo(FString::Printf(TEXT("%s: %.1f s, longest frame %.2f s, memory %.0f MB (peak %.0f MB)"), What, Now - Run->Started, Run->Longest, FPlatformMemory::GetStats().UsedPhysical / 1048576., FPlatformMemory::GetStats().PeakUsedPhysical / 1048576.));
			return true;
		}));
		ADD_LATENT_AUTOMATION_COMMAND(FEngineWaitLatentCommand(.4f));
	};
	const auto Wizard = [] { return SRailwayRouteWizard::Current(); };
	const auto Session = [] { return SRailwayRouteWizard::Current()->GetGeodata(); };
	const auto Go = [User](ERailwayWizardPage Page) { User.Click(FName(TEXT("Wizard.Page"), int32(Page) + 1)); };
	const auto Ready = [Session] { return !Session()->IsBusy() && Session()->IsCurrent(); };
	const FString Suffix = FGuid::NewGuid().ToString().Left(4);

	Step([] { SRailwayRouteWizard::Open(); });
	Step([User, Suffix] { User.Type(TEXT("Name"), TEXT("Terrain Tour ") + Suffix); User.Click(FName(TEXT("Gauge"), 3)); });
	Step([Go] { Go(Origin); });
	Step([User, Run]
	{
		User.Type(TEXT("Latitude"), Run->bReal ? TEXT("51.725000") : TEXT("51.730031"));
		User.Type(TEXT("Longitude"), Run->bReal ? TEXT("11.135000") : TEXT("11.149353"));
		User.Type(TEXT("Height"), Run->bReal ? TEXT("200") : TEXT("204"));
		User.Type(TEXT("Heading"), TEXT("0"));
		User.Click(FName(TEXT("HeightSource"), 3));
	});
	Step([Go] { Go(Reference); });
	// Native file dialogs and the texts of the provenance are covered by Railway.Editor.Geodata.Window.
	Step([T, Run, Session]
	{
		FText Error;
		T->TestTrue(TEXT("Line: ") + Error.ToString(), Session()->ChooseReference(Run->Line, Error, false));
		FData::Fill(Session()->Inputs);
		if (Run->bReal) Railway::Geo::MakeCrsReference(TEXT("7837"), Session()->Inputs.VerticalCrs);
	});
	Until(TEXT("Line is checked"), Ready);
	Step([Go] { Go(Elevation); });
	Step([T, User, Run, Session]
	{
		User.Type(TEXT("CorridorMeters"), Run->HalfWidth);
		FText Error;
		T->TestTrue(TEXT("Folder: ") + Error.ToString(), Session()->AddElevationFolder(Run->Heights, Error, false));
		FData::Fill(Session()->Inputs);
	}, 1.f);
	Until(TEXT("Coverage is known"), Ready);
	Step([T, User, Run, Session]
	{
		for (const auto& Text : RailwayGeodataUi::DescribeCoverage(*Session()->Check)) T->AddInfo(Text.ToString());
		User.Shot(TEXT("40_Coverage"));
		T->TestEqual(TEXT("Consent is asked for only with gaps"), Has(SRailwayRouteWizard::Current()->Issues(), TEXT("Terrain.Gaps")), Session()->Check->Coverage().ValidShare < 1);
		User.Reveal(FName(TEXT("bTerrain"), 1));
	});
	Step([User] { User.Shot(TEXT("41_Landscape_Settings")); User.Reveal(TEXT("Terrain.Material")); });
	Step([User, Session] { User.Shot(TEXT("42_Landscape_Gaps")); if (Session()->Check->Coverage().ValidShare < 1) User.Reveal(TEXT("Terrain.AcceptGaps")); });
	Step([User, Session] { if (Session()->Check->Coverage().ValidShare < 1) User.Click(TEXT("Terrain.AcceptGaps")); });
	Step([T, User, Wizard, Go]
	{
		T->TestFalse(TEXT("The gaps are accepted"), Has(Wizard()->Issues(), TEXT("Terrain.Gaps")));
		User.Shot(TEXT("43_Landscape_Accepted"));
		Go(ERailwayWizardPage::Level);
	});
	Step([User] { User.Reveal(TEXT("bEnvironment")); });
	Step([User, Go] { User.Shot(TEXT("44_Environment")); Go(ERailwayWizardPage::Summary); });
	Step([T, User, Run, Wizard]
	{
		for (const auto& Issue : Wizard()->Issues()) if (Issue.Severity == ERailwayIssueSeverity::Error) T->AddInfo(Issue.What.ToString());
		T->TestFalse(TEXT("Nothing blocks the creation"), RailwayWizard::HasErrors(Wizard()->Issues()));
		User.Shot(TEXT("45_Summary"));
		Run->Run.Made = Wizard()->Draft();
		T->TestTrue(TEXT("Terrain and light are switched on"), Run->Run.Made.bTerrain && Run->Run.Made.bEnvironment);
		Same(*T, TEXT("Nothing is created while configuring"), Run->Run.Clean, Content());
		User.Click(TEXT("Wizard.Create"));
	}, .1f);
	Until(TEXT("First tile"), [Run, Wizard] { return Wizard()->Phase() != EPhase::Running || !FRailwayLandscapeGenerator::FindBlocks(World(), FName(Run->Run.Made.RouteId)).IsEmpty(); });
	Step([T, User, Wizard]
	{
		T->TestTrue(TEXT("Still running"), Wizard()->Phase() == EPhase::Running);
		User.Shot(TEXT("46_Progress"));
		User.Hold(TEXT("Wizard.Stop"), true);
	}, .1f);
	Step([User, Wizard] { if (Wizard()->Phase() == EPhase::Running) User.Hold(TEXT("Wizard.Stop"), false); });
	Until(TEXT("The generation ends"), [Wizard] { return Wizard()->Phase() != EPhase::Running; });
	Step([T, Wizard] { T->TestTrue(TEXT("Stopped during the generation"), Wizard()->Phase() == EPhase::Stopped); });
	Step([User] { User.Shot(TEXT("47_Stopped")); User.Click(TEXT("Wizard.Continue")); });
	Until(TEXT("The creation ends"), [Wizard] { return Wizard()->Phase() != EPhase::Running; });
	Step([T, Wizard] { T->TestTrue(TEXT("Route with terrain is created"), Wizard()->Phase() == EPhase::Done); });
	Step([T, User, Run]
	{
		User.Shot(TEXT("48_Report"));
		const auto* Context = URailwayEditorSubsystem::Get()->Context();
		if (!T->TestTrue(TEXT("Route is open"), Context && Context->Route.IsValid())) return;
		const auto Now = FRailwayTerrainStatus::Of(*Context->Route, World());
		T->AddInfo(TEXT("Terrain: ") + Now.Text.ToString() + FString::Printf(TEXT(", %d proxies"), ProxyCount()));
		T->TestTrue(TEXT("There is terrain"), Now.TilesBuilt > 0 && Now.Blocks >= Now.TilesBuilt);
		for (const auto& Issue : URailwayEditorSubsystem::Get()->Issues()) T->AddInfo(TEXT("Route check: ") + Issue.Code.ToString() + TEXT(" ") + Issue.What.ToString());
		User.Click(TEXT("Wizard.Finish"));
	}, 5.f);
	Step([User] { User.Shot(TEXT("49_Workspace"), true); });
	Step([T, Run]
	{
		URailwayEditorSubsystem::Get()->CloseRoute();
		UEditorLoadingAndSavingUtils::NewBlankMap(false);
		UEditorLoadingAndSavingUtils::LoadMap(RailwayWizard::PackageFile(RailwayWizard::LevelPackage(Run->Run.Made), true));
		FText Error;
		T->TestTrue(TEXT("Opens again: ") + Error.ToString(), URailwayEditorSubsystem::Get()->OpenRoute(LoadObject<URailwayRouteDefinition>(nullptr, *(RailwayWizard::AssetPackages(Run->Run.Made)[2] + TEXT(".") + Run->Run.Made.RouteId)), Error));
		T->TestTrue(TEXT("Terrain can be shown"), RailwayWorkspace::ShowTerrain(FName(Run->Run.Made.RouteId), RailwayWizard::AnchorLocation(Run->Run.Made)));
		T->TestTrue(TEXT("Showing changes nothing"), RailwayWizard::UnsavedLevelPackages().IsEmpty());
	}, 5.f);
	// Heights of the saved level for a comparison with the source files outside of the SDK: easting, northing, height.
	Step([T, Run]
	{
		if (!Run->bReal) return;
		const auto* Frames = UWorld::GetSubsystem<URailwayGeoSubsystem>(World());
		const FName Id(Run->Run.Made.RouteId);
		int32 Hits = 0;
		for (int32 X = -1500; X <= 2500; X += 101)
			for (int32 Y = -1500; Y <= 1500; Y += 97)
			{
				FHitResult Hit; // whole metres are vertices of the Landscape
				if (!World()->LineTraceSingleByChannel(Hit, *Frames->RouteToWorldCm(Id, {double(X), double(Y), 2000}), *Frames->RouteToWorldCm(Id, {double(X), double(Y), -2000}), ECC_Visibility) || !Cast<ALandscapeProxy>(Hit.GetActor())) continue;
				const auto Place = Frames->WorldToGeographic(Id, Hit.ImpactPoint);
				const FVector2D P = Utm(FMath::RadiansToDegrees(Place->Geographic.LatRad), FMath::RadiansToDegrees(Place->Geographic.LonRad));
				UE_LOGF(LogTemp, Display, "SAMPLE %.4f %.4f %.4f %d %d", P.X, P.Y, Place->Geographic.HeightM, X, Y);
				++Hits;
			}
		T->TestTrue(TEXT("Heights of the saved level"), Hits > 100);
	});
	Step([User]
	{
		User.Shot(TEXT("50_Reopened"), true);
		FModuleManager::GetModuleChecked<FLevelEditorModule>("LevelEditor").GetLevelEditorTabManager()->TryInvokeTab(FName("WorldBrowserPartitionEditor"));
	}, 2.f);
	Step([User] { User.Shot(TEXT("56_WorldPartition"), true); static_cast<const FRailwayEditorExtensions&>(IRailwayEditorExtensions::Get()).FindTool(TEXT("Railway.GenerateLandscape"))->Execute(); }, 1.f);
	Step([T, Later]
	{
		const auto Window = SRailwayLandscapeWindow::Current();
		if (!T->TestTrue(TEXT("Window for the later generation"), Window.IsValid())) return;
		T->TestTrue(TEXT("Nothing is left to do or the gaps are asked for again"), Window->GetPlan().Has(TEXT("Terrain.UpToDate")) || Window->GetPlan().Has(TEXT("Terrain.Gaps")));
		Later.Shot(TEXT("51_Later_Window"));
		if (Window->GetPlan().Has(TEXT("Terrain.Gaps"))) Later.Reveal(TEXT("Terrain.AcceptGaps"));
	});
	Step([Later] { if (SRailwayLandscapeWindow::Current()->GetPlan().Has(TEXT("Terrain.Gaps"))) Later.Click(TEXT("Terrain.AcceptGaps")); });
	Step([T, Later]
	{
		const auto& Plan = SRailwayLandscapeWindow::Current()->GetPlan();
		T->TestTrue(TEXT("Finished tiles are not generated again"), !Plan.HasErrors() && Plan.TilesToGenerate() == 0);
		Later.Shot(TEXT("52_Later_UpToDate"));
		Later.Click(TEXT("Landscape.Close"));
	});
	Step([T]
	{
		if (!FApp::CanEverRender()) return;
		const auto Outdated = World()->GetSubsystem<ULandscapeSubsystem>()->GetOutdatedProxyDetails(UE::Landscape::EOutdatedDataFlags::All, false);
		T->TestEqual(TEXT("The engine has nothing to rebuild"), Outdated.Num(), 0);
		for (const auto& Proxy : Outdated) T->AddInfo(FString::Printf(TEXT("Outdated for the engine: %s, flags %d"), *Proxy.Get<0>()->GetActorNameOrLabel(), int32(Proxy.Get<1>())));
	});
	// Delete the terrain like a user and generate it again from the window.
	Step([T, Run]
	{
		FString Why;
		T->TestTrue(TEXT("Remove: ") + Why, FRailwayLandscapeGenerator::RemoveBlocks(World(), FRailwayLandscapeGenerator::FindBlocks(World(), FName(Run->Run.Made.RouteId)), Why));
		URailwayEditorSubsystem::Get()->Refresh();
		T->TestTrue(TEXT("The status notices it"), RouteHas(TEXT("Terrain.OutOfDate")) || RouteHas(TEXT("Terrain.Empty")));
		SRailwayLandscapeWindow::Open();
	}, 1.f);
	Step([Later] { if (SRailwayLandscapeWindow::Current()->GetPlan().Has(TEXT("Terrain.Gaps"))) { Later.Reveal(TEXT("Terrain.AcceptGaps")); } });
	Step([Later] { if (SRailwayLandscapeWindow::Current()->GetPlan().Has(TEXT("Terrain.Gaps"))) Later.Click(TEXT("Terrain.AcceptGaps")); });
	Step([Later] { Later.Shot(TEXT("53_Later_Ready")); Later.Click(TEXT("Landscape.Generate")); }, .1f);
	Until(TEXT("Generated from the window"), [] { const auto Window = SRailwayLandscapeWindow::Current(); return Window && !Window->IsBusy(); });
	Step([T, Later, Run]
	{
		const auto Window = SRailwayLandscapeWindow::Current();
		T->TestFalse(TEXT("Success: ") + Window->Message().ToString(), Window->HasFailed());
		T->TestTrue(TEXT("Terrain is back"), !FRailwayLandscapeGenerator::FindBlocks(World(), FName(Run->Run.Made.RouteId)).IsEmpty() && !RouteHas(TEXT("Terrain.Empty")));
		T->TestTrue(TEXT("Light once"), RailwayEnvironment::Inspect(World()).Present[0].Num() == 1);
		Later.Shot(TEXT("54_Later_Done"));
		Later.Click(TEXT("Landscape.Close"));
	}, 4.f);
	Step([User] { User.Shot(TEXT("55_Workspace_Later"), true); });
	Step([T, Run]
	{
		SRailwayLandscapeWindow::CloseNow();
		SRailwayRouteWizard::CloseNow();
		if (Run->Run.Made.RouteId.IsEmpty()) return;
		IFileManager::Get().DeleteDirectory(*FRailwayTerrainCorridorService::CacheFolder(FName(Run->Run.Made.RouteId)), false, true);
		Purge(Run->Run.Clean, Run->Run.Made);
		Same(*T, TEXT("Test content is gone"), Run->Run.Clean, Content());
	}, .3f, true);
	return true;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayTerrainWindowTest, "Railway.Editor.Terrain.Window", RailwayWizardTest::Flags)
bool FRailwayTerrainWindowTest::RunTest(const FString&)
{
	using namespace RailwayTerrainTest;
	const auto Run = MakeShared<FTerrainTour>();
	Run->Data = MakeUnique<FData>();
	Source(*Run->Data, 100);
	Run->Line = Run->Data->Folder / TEXT("line.kml");
	Run->Heights = Run->Data->Folder / TEXT("heights");
	Run->HalfWidth = TEXT("1100"); // enough tiles to stop between them
	return TerrainTour(*this, Run);
}

/** Needs the files of the user: -RealRouteData=<folder>, optional -RealRouteWidth=<m>. They are only read. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayTerrainRealTest, "Railway.Editor.Terrain.RealRoute", RailwayWizardTest::Flags)
bool FRailwayTerrainRealTest::RunTest(const FString&)
{
	using namespace RailwayTerrainTest;
	const auto Run = MakeShared<FTerrainTour>();
	if (!FParse::Value(FCommandLine::Get(), TEXT("RealRouteData="), Run->Heights))
	{
		AddInfo(TEXT("NOT RUN: needs -RealRouteData=<folder>"));
		return true;
	}
	Run->bReal = true;
	Run->Limit = 300;
	Run->Line = Run->Heights / TEXT("Testlinie_Gernrode.kml");
	Run->HalfWidth = TEXT("250");
	FParse::Value(FCommandLine::Get(), TEXT("RealRouteWidth="), Run->HalfWidth);
	return TerrainTour(*this, Run);
}
#endif
