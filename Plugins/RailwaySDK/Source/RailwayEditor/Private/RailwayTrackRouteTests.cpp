#if WITH_DEV_AUTOMATION_TESTS
// Build 006.7: tracks of a route on disk, on its terrain, and laid with the real mouse events of the editor.
// Synthetic data; the files of the user only with -RealRouteData=<folder>. No track here is a survey of an existing railway.
#include "RailwayTrackTestTools.h"
#include "EngineUtils.h"
#include "RailwayEditorExtensions.h"
#include "UObject/UObjectIterator.h"
#include "InteractiveToolManager.h"
#include "LandscapeStreamingProxy.h"
#include "RailwayTerrainTestTools.h"
#include "GeoTerrainCorridor.h"
#include "RailwayHeightProfile.h"
#include "GeodataImport.h"
#include "RailwayTerrainCorridor.h"
#include "Camera/CameraActor.h"
#include "GameFramework/PlayerController.h"
#include "TrackUnreal/RailwayTrackConversion.h"
#include "RailwayTrackDraft.h"
#include "RailwayDraftBar.h"
#include "Interfaces/IMainFrameModule.h"
#include "RailwayTrackPanels.h"
#include "RailwayTrackTools.h"
#include "RenderUnreal/RailwayTrackActor.h"
#include "RenderUnreal/RailwayTrackRenderComponent.h"
#include "SceneView.h"
#include "SEditorViewport.h"
#include "Slate/SceneViewport.h"
#include "Tests/AutomationEditorCommon.h"
#include "Tools/EdModeInteractiveToolsContext.h"
#include "WorldPartition/WorldPartition.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Materials/MaterialInterface.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Text/STextBlock.h"

namespace RailwayTrackRouteTest
{
using namespace RailwayTerrainTest;
using namespace RailwayTrackTest;

const TSoftObjectPtr<URailwayTrackVisualDefinition> Ballast(FSoftObjectPath(TEXT("/RailwaySDK/Examples/Track/Visuals/DA_SYNTH_TrackVisual_1000_Ballast_Wood.DA_SYNTH_TrackVisual_1000_Ballast_Wood")));

TArray<UPackage*> Unsaved()
{
	TArray<UPackage*> Packages;
	UEditorLoadingAndSavingUtils::GetDirtyContentPackages(Packages);
	TArray<UPackage*> Maps;
	UEditorLoadingAndSavingUtils::GetDirtyMapPackages(Maps);
	Packages.Append(Maps);
	return Packages;
}
bool SaveAll() { return UEditorLoadingAndSavingUtils::SavePackages(Unsaved(), true); }
int32 Actors()
{
	int32 Count = 0;
	for (TActorIterator<ARailwayTrackActor> It(World()); It; ++It) ++Count;
	return Count;
}
/** Dirty packages that belong to the Landscape. */
int32 ChangedLandscape()
{
	int32 Count = 0;
	for (TActorIterator<ALandscapeProxy> It(World()); It; ++It) Count += It->GetPackage()->IsDirty();
	return Count;
}
double Terrain(double X, double Y)
{
	double Z = NAN;
	return Editing().Ground(FVector2D(X, Y), Z) == ERailwayGround::Ok ? Z : NAN;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayTracksSaveTest, "Railway.Editor.Tracks.Persistence", RailwayWizardTest::WizardTestFlags)
bool FRailwayTracksSaveTest::RunTest(const FString&)
{
	using namespace RailwayTrackRouteTest;
	FScope Scope;
	FSettings Settings;
	auto& S = Settings.S;
	const auto Before = Content();
	FText Error;
	const auto Create = [&](FRailwayRouteDraft& Draft)
	{
		const auto Creation = FRailwayRouteCreation::Start(Draft, Error);
		return TestTrue(TEXT("Create: ") + Error.ToString(), Creation && RunAll(*Creation, Error)) ? Creation->LoadRoute() : nullptr;
	};
	auto First = Gernrode(), Second = Gernrode();
	const auto Load = [this](const FRailwayRouteDraft& Draft) { return TestNotNull(TEXT("Level opens"), UEditorLoadingAndSavingUtils::LoadMap(RailwayWizard::PackageFile(RailwayWizard::LevelPackage(Draft), true))); };
	auto* Route = Create(First);
	if (!Route || !TestTrue(TEXT("Open: ") + Error.ToString(), URailwayEditorSubsystem::Get()->OpenRoute(Route, Error))) return false;
	FGuid Section;
	{
		FHand Hand{*this};
		TestEqual(TEXT("Elevation of the route"), S.ElevationMeters, 204., 1e-6);
		S.Visual = Ballast;
		S.bParallel = true;
		Hand.Click(0, 0);
		Hand.Click(100, 0);
		S.Geometry = ERailwayLayGeometry::Curve;
		S.GradientPermille = 12;
		S.CantMillimeters = 40;
		Hand.Click(200, 30);
		Hand.Lay.Finish();
		S.bParallel = false;
		S.Geometry = ERailwayLayGeometry::Straight;
		S.CantMillimeters = 0;
		Hand.Click(0, 0);
		Hand.Click(-50, 0);
		Hand.Lay.Finish();
		TArray<FRailwaySelectionItem> Items;
		for (int32 I : {0, 1}) Items.Add({RailwaySelection::Segment, Editing().Tracks()[0].Data.HorizontalElements[I].ElementId.ToString()});
		TestTrue(TEXT("Section"), Editing().CreateSection(Items, INVTEXT("Test section"), Error, &Section));
		// A preview is active while the user saves.
		Hand.Click(0, 200);
		Hand.Lay.SetTarget(FVector2D(80, 220));
		TestTrue(TEXT("Preview is shown"), Hand.Lay.Preview().bValid);
		TestTrue(TEXT("Save"), SaveAll() && Unsaved().IsEmpty());
	}
	const FString Data = Dump();
	const int32 Count = Editing().Tracks().Num();
	TestEqual(TEXT("Three tracks"), Count, 3);
	TestEqual(TEXT("One asset beside the route"), Editing().Assets().Num(), 1);
	const auto Asset = Editing().Assets()[0];
	TestEqual(TEXT("Folder of the asset"), FPackageName::GetLongPackagePath(Asset->GetPackage()->GetName()), FPackageName::GetLongPackagePath(Route->GetPackage()->GetName()));
	const FString AssetFile = RailwayWizard::PackageFile(Asset->GetPackage()->GetName(), false);
	TestTrue(TEXT("Asset is on disk"), IFileManager::Get().FileExists(*AssetFile));

	// Load everything again from disk.
	const auto Compare = [&](const TCHAR* When)
	{
		TestTrue(FString(When) + TEXT(": route is open"), URailwayEditorSubsystem::Get()->Context() && URailwayEditorSubsystem::Get()->Context()->Route->DefinitionId == FName(First.RouteId));
		TestEqual(FString(When) + TEXT(": same data and IDs"), Dump(), Data);
		TestEqual(FString(When) + TEXT(": one actor per track, none for the preview"), Actors(), Count);
		TestTrue(FString(When) + TEXT(": complete"), Editing().ActorsAreComplete());
		TArray<FRailwayEditorIssue> Issues;
		Editing().Validate(Issues);
		for (const auto& I : Issues) AddError(FString(When) + TEXT(": ") + I.What.ToString());
		for (TActorIterator<ARailwayTrackActor> It(World()); It; ++It)
		{
			It->Update();
			TestTrue(FString(When) + TEXT(": track can be shown ") + It->GetProblem(), It->GetProblem().IsEmpty() && It->Render->GetAlignment());
		}
		TestTrue(FString(When) + TEXT(": looking changes nothing"), Unsaved().IsEmpty());
	};
	URailwayEditorSubsystem::Get()->CloseRoute();
	if (!Load(First)) return false;
	URailwayEditorSubsystem::Get()->OpenRoute(CastChecked<URailwayRouteDefinition>(FSoftObjectPath(Route->GetPathName()).TryLoad()), Error);
	Compare(TEXT("Opened again"));

	// Another route in another level, and back.
	auto* Other = Create(Second);
	if (!Other) return false;
	URailwayEditorSubsystem::Get()->OpenRoute(Other, Error);
	TestTrue(TEXT("Another route has no tracks"), Editing().Tracks().IsEmpty() && Actors() == 0);
	{
		FHand Hand{*this};
		Hand.Click(0, 0);
		Hand.Click(30, 0);
		Hand.Lay.Finish();
	}
	TestTrue(TEXT("Own asset"), Editing().Assets().Num() == 1 && Editing().Assets()[0]->GetPackage()->GetName().Contains(Second.RouteId));
	TestTrue(TEXT("The first route is not touched"), !Unsaved().ContainsByPredicate([&](const UPackage* P) { return P->GetName().Contains(First.RouteId); }));
	TestTrue(TEXT("Save the second"), SaveAll());
	if (!Load(First)) return false;
	URailwayEditorSubsystem::Get()->OpenRoute(CastChecked<URailwayRouteDefinition>(FSoftObjectPath(Route->GetPathName()).TryLoad()), Error);
	Compare(TEXT("After the other route"));

	// Unsaved work is known to the editor, so that it asks before closing.
	{
		FHand Hand{*this};
		S.bSnapEndpoint = false;
		Hand.Click(0, 400);
		Hand.Click(60, 400);
		Hand.Lay.Finish();
		TestTrue(TEXT("New track is unsaved"), Editing().Assets()[0]->GetPackage()->IsDirty() && Unsaved().Num() >= 2);
		TestTrue(TEXT("Undo"), GEditor->UndoTransaction());
		TestEqual(TEXT("Data as saved"), Dump(), Data);
	}
	// A write-protected file is reported before anything is changed.
	IPlatformFile::GetPlatformPhysical().SetReadOnly(*AssetFile, true);
	{
		FHand Hand{*this};
		FText Why;
		Editing().Reread();
		Hand.Lay.SetTarget(FVector2D(0, 500));
		TestTrue(TEXT("Write-protected"), !Hand.Lay.Click(Why) && Why.ToString().Contains(TEXT("write-protected")));
		// Only the level changes when a missing track is shown again.
		for (TActorIterator<ARailwayTrackActor> It(World()); It; ++It)
		{
			World()->DestroyActor(*It);
			break;
		}
		const auto& Tools = static_cast<const FRailwayEditorExtensions&>(IRailwayEditorExtensions::Get());
		const auto Show = Tools.FindTool(TEXT("Railway.ShowTracks"));
		TestTrue(TEXT("Show Tracks is possible: ") + Why.ToString(), Show && !Editing().ActorsAreComplete() && Show->CanRun(URailwayEditorSubsystem::Get()->Context(), Why));
		TestTrue(TEXT("Shown again: ") + Error.ToString(), Editing().RestoreActors(Error) && Editing().ActorsAreComplete() && Dump() == Data);
	}
	IPlatformFile::GetPlatformPhysical().SetReadOnly(*AssetFile, false);
	Editing().Reread();
	// The file of an actor that would have to be removed counts as well: otherwise the level and the tracks would not fit on disk.
	for (TActorIterator<ARailwayTrackActor> It(World()); It; ++It)
	{
		const FString ActorFile = RailwayWizard::PackageFile(It->GetPackage()->GetName(), false);
		if (!It->IsPackageExternal() || !IFileManager::Get().FileExists(*ActorFile)) continue;
		const int32 Had = Actors(), Steps = UndoSteps();
		IPlatformFile::GetPlatformPhysical().SetReadOnly(*ActorFile, true);
		FText Why;
		TestTrue(TEXT("Actor file is write-protected"), !Editing().Delete({{RailwaySelection::Track, It->TrackId.ToString()}}, Why) && Why.ToString().Contains(TEXT("write-protected")));
		TestTrue(TEXT("Nothing was changed"), Dump() == Data && Actors() == Had && UndoSteps() == Steps && !Editing().Assets()[0]->GetPackage()->IsDirty());
		IPlatformFile::GetPlatformPhysical().SetReadOnly(*ActorFile, false);
		break;
	}
	Purge(Before, First);
	Purge(Before, Second);
	return Same(*this, TEXT("Test content is gone"), Before, Content());
}

/** Needs two starts of the editor: -RailwayTracksRestart=write lays and saves, =read compares in a new process. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayTracksRestartTest, "Railway.Editor.Tracks.Restart", RailwayWizardTest::WizardTestFlags)
bool FRailwayTracksRestartTest::RunTest(const FString&)
{
	using namespace RailwayTrackRouteTest;
	FString Phase;
	if (!FParse::Value(FCommandLine::Get(), TEXT("RailwayTracksRestart="), Phase))
	{
		AddInfo(TEXT("NOT RUN: needs two starts of the editor with -RailwayTracksRestart=write and =read"));
		return true;
	}
	FSettings Settings;
	const FString File = FPaths::ProjectSavedDir() / TEXT("RailwayTracksRestart.txt");
	FText Error;
	if (Phase == TEXT("write"))
	{
		auto Draft = Gernrode();
		const auto Creation = FRailwayRouteCreation::Start(Draft, Error);
		if (!TestTrue(TEXT("Create"), Creation && RunAll(*Creation, Error))) return false;
		TestTrue(TEXT("Open"), URailwayEditorSubsystem::Get()->OpenRoute(Creation->LoadRoute(), Error));
		FHand Hand{*this};
		Settings.S.bParallel = true;
		Hand.Click(0, 0);
		Hand.Click(100, 0);
		Settings.S.Geometry = ERailwayLayGeometry::Curve;
		Settings.S.CantMillimeters = 40;
		Hand.Click(200, 30);
		Hand.Lay.Finish();
		TArray<FName> Laid;
		for (const auto& View : Editing().Tracks()) Laid.Add(View.Id);
		TestTrue(TEXT("Construction of track that is already laid: ") + Error.ToString(), Editing().SetVisual(Laid, Ballast, Error));
		if (HasAnyErrors()) return false;
		// Everything of Build 006.8 leaves its mark: radius, height, vertical curve, cant, split, reversed, joined.
		{
			using namespace Railway::Edit;
			auto& Change = FRailwayTrackDraft::Get();
			const auto& Elements = Editing().Find(Laid[0])->Data.HorizontalElements;
			const int32 Arc = Elements.IndexOfByPredicate([](const auto& E) { return E.Type == ERailwayHorizontalElementType::Arc; });
			if (!TestTrue(TEXT("A curve"), Arc != INDEX_NONE)) return false;
			FElementChange Tighter;
			Tighter.Index = Arc;
			Tighter.StartCurvature = 1.1 * Elements[Arc].StartCurvaturePerMeter;
			TestTrue(TEXT("Radius: ") + Error.ToString(), Change.Change(Laid[0], [=](const auto& D) { return ChangeElement(D, Tighter, {}); }, Error) && Change.Apply(Error));
			TestTrue(TEXT("Height: ") + Error.ToString(), Change.Change(Laid[0], [](const auto& D) { return SetHeightAt(D, 45, ElevationAt(D.Profile, 45) + .8, 20); }, Error) && Change.Change(Laid[0], [](const auto& D) { return InsertCantPoint(D, 30, .02); }, Error) && Change.Apply(Error));
			TArray<FName> Parts;
			TestTrue(TEXT("Split: ") + Error.ToString(), Editing().Split(Laid[0], 70, Error) && Editing().Split(Laid[1], 50, Error));
			for (const auto& View : Editing().Tracks()) if (!Laid.Contains(View.Id)) Parts.Add(View.Id);
			TestTrue(TEXT("Reverse: ") + Error.ToString(), Parts.Num() == 2 && Editing().Reverse({Parts[0]}, Error));
			URailwayEditorSubsystem::Get()->Refresh();
			URailwayEditorSubsystem::Get()->Select({{RailwaySelection::Track, Laid[1].ToString()}, {RailwaySelection::Track, Parts[1].ToString()}});
			TestTrue(TEXT("Join: ") + Error.ToString(), RailwayTrackCommands::Join(Error));
			TestEqual(TEXT("Three tracks"), Editing().Tracks().Num(), 3);
		}
		TestTrue(TEXT("Save"), SaveAll());
		return TestTrue(TEXT("Note"), FFileHelper::SaveStringToFile(RailwayWizard::LevelPackage(Draft) + LINE_TERMINATOR + Creation->LoadRoute()->GetPathName() + LINE_TERMINATOR + Dump(), *File));
	}
	FString Text, Level, Route, Data;
	if (!TestTrue(TEXT("Note"), FFileHelper::LoadFileToString(Text, *File)) || !Text.Split(LINE_TERMINATOR, &Level, &Text) || !Text.Split(LINE_TERMINATOR, &Route, &Data)) return false;
	TestNotNull(TEXT("Level"), UEditorLoadingAndSavingUtils::LoadMap(RailwayWizard::PackageFile(Level, true)));
	TestTrue(TEXT("Open"), URailwayEditorSubsystem::Get()->OpenRoute(Cast<URailwayRouteDefinition>(FSoftObjectPath(Route).TryLoad()), Error));
	if (Data.EndsWith(TEXT(")"))) // written by Build 006.7, without the exact numbers behind the text
	{
		TestTrue(TEXT("Same data as in Build 006.7, six decimals"), Dump().StartsWith(Data, ESearchCase::CaseSensitive));
		AddInfo(TEXT("Route of Build 006.7"));
		Data = Dump();
	}
	TestEqual(TEXT("Same data after the restart"), Dump(), Data);
	TestTrue(TEXT("Actors"), Actors() == Editing().Tracks().Num() && Actors() >= 2 && Editing().ActorsAreComplete());
	for (const auto& View : Editing().Tracks()) TestTrue(TEXT("Construction after the restart"), View.Stored()->Visual == Ballast);
	for (TActorIterator<ARailwayTrackActor> It(World()); It; ++It)
	{
		It->Update();
		TestTrue(TEXT("Shown again"), It->GetProblem().IsEmpty() && It->Render->GetAlignment());
	}
	// What was saved can be changed. Also for a route of Build 006.7, whose files the same phase reads.
	for (const auto& View : TArray<FRailwayTrackView>(Editing().Tracks()))
	{
		auto& Change = FRailwayTrackDraft::Get();
		const int32 Steps = UndoSteps();
		TestTrue(TEXT("Change after the restart: ") + Error.ToString(), Change.Change(View.Id, [](const auto& D) { return Railway::Edit::InsertCantPoint(D, 20, .013); }, Error) && Change.Apply(Error) && Dump() != Data && UndoSteps() == Steps + 1);
		TestTrue(TEXT("Undo after the restart"), Undo() && Dump() == Data);
	}
	AddInfo(TEXT("Compared after a restart of the editor: ") + FString::FromInt(Data.Len()) + TEXT(" characters"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayTracksTerrainTest, "Railway.Editor.Tracks.Terrain", RailwayWizardTest::WizardTestFlags)
bool FRailwayTracksTerrainTest::RunTest(const FString&)
{
	using namespace RailwayTrackRouteTest;
	if (!FApp::CanEverRender())
	{
		AddInfo(TEXT("NOT RUN: the collision of the Landscape needs a renderer"));
		return true;
	}
	FScope Scope;
	FData Data;
	FSettings Settings;
	auto& S = Settings.S;
	const auto Before = Content();
	// Hills, so that a wrong height is noticed: 2.5 m high, 300 m long.
	const auto Hills = [](double E, double N) { return float(250 + 2.5 * FMath::Sin((E - 648000) / 300 * UE_DOUBLE_TWO_PI)); };
	Data.Heights(TEXT("heights/a.tif"), 2500, 2500, 2500, 2500, true, 25832, Hills);
	FMade Made;
	Made.Draft.bTerrain = true;
	if (!Made.Make(*this, Data) || !TestTrue(TEXT("Open"), OpenRoute(Made))) return false;
	FRailwayLandscapeGenerator::LoadBlocks(World(), Blocks(Made));
	const int32 Dirty = ChangedLandscape();
	{
		FHand Hand{*this};
		S.bSnapToTerrain = true;
		S.ElevationOffsetMeters = .6;
		S.VerticalRadiusMeters = 500;
		// Along the reference line, over the borders of tiles at 0 and of proxies at 510.
		Hand.Click(-280, 20);
		for (const double X : {-180., -60., 40., 130., 260., 380., 480., 560., 640.}) Hand.Click(X, 20);
		if (HasAnyErrors()) return false;
		const auto Track = Editing().Tracks()[0];
		double Between = 0;
		for (int32 I = 0; I < Track.Data.HorizontalElements.Num(); ++I)
		{
			const double At = Track.Range(I, I).Y;
			const auto P = Track.Track->EvaluateReferencePosition(Railway::Track::FStation(At)).Value;
			TestEqual(FString::Printf(TEXT("Placement point at X %.0f lies above the terrain"), P.X), P.Z, Terrain(P.X, P.Y) + .6, 1e-4);
		}
		for (double At = 0; At < Track.Track->GetHorizontalLength(); At += 5)
		{
			const auto P = Track.Track->EvaluateReferencePosition(Railway::Track::FStation(At)).Value;
			Between = FMath::Max(Between, FMath::Abs(P.Z - Terrain(P.X, P.Y) - .6));
		}
		AddInfo(FString::Printf(TEXT("Between the placement points the track leaves the terrain by up to %.2f m"), Between));
		TestTrue(TEXT("It does not copy the terrain"), Between > .01);
		double Steepest = 0;
		for (int32 I = 0; I < Track.Data.HorizontalElements.Num(); ++I) Steepest = FMath::Max(Steepest, FMath::Abs(Track.Track->EvaluateTrackFrame(Railway::Track::FStation(Track.Range(I, I).Y), Railway::Track::ETrackSide::Before).Value.Grade));
		// The steepest place of the hills is 2.5 * 2 pi / 300 = 52 per mille.
		TestTrue(FString::Printf(TEXT("The gradients do not swing up: %.1f per mille"), Steepest * 1000), Steepest < .06);
		const FString Laid = Dump();
		S.bSnapToTerrain = false;
		S.Changed();
		TestEqual(TEXT("Switching the snap changes no track"), Dump(), Laid);
		// Bridge: free height above the terrain.
		S.HeightMode = ERailwayLayHeight::Gradient;
		S.GradientPermille = 0;
		Hand.Lay.Finish();

		// The reference line of the KML runs through y = 0. It is no target and no geometry.
		S.ElevationMeters = 250;
		for (const double Off : {0., .2, 1., 2.5})
		{
			Hand.Lay.SetTarget(FVector2D(-100, Off));
			TestTrue(TEXT("The reference line does not attract"), Hand.Lay.Preview().Snaps.IsEmpty() && !Hand.Lay.Preview().Snap && Hand.Lay.Preview().From.Y == Off && Hand.Lay.Preview().From.X == -100);
		}
		TestEqual(TEXT("No track from the reference line"), Editing().Tracks().Num(), 1);
		S.bSnapToTerrain = true;
		Hand.Click(5000, 0, false);
		TestTrue(TEXT("Outside of the terrain"), Hand.Says(ERailwayIssueSeverity::Error, TEXT("no terrain")));
	}
	TestEqual(TEXT("The Landscape is not changed"), ChangedLandscape(), Dirty);
	// Unloaded regions have no height; this is said, and nothing is laid at height 0.
	TestTrue(TEXT("Save tracks"), SaveAll());
	// A level opens without its regions until the user loads them.
	if (!Made.Reload(*this) || !TestTrue(TEXT("Open again"), OpenRoute(Made))) return false;
	{
		FHand Hand{*this};
		S.bSnapToTerrain = true;
		double Z;
		if (Editing().Ground(FVector2D(100, 50), Z) == ERailwayGround::Ok) AddWarning(TEXT("The region is loaded: unloaded terrain NOT CHECKED"));
		else
		{
			Hand.Click(100, 50, false);
			TestTrue(TEXT("Unloaded terrain"), Hand.Says(ERailwayIssueSeverity::Error, TEXT("not loaded")));
		}
		TestEqual(TEXT("Tracks stay visible without the terrain"), Actors(), 1);
	}
	Made.Clean(*this, Before);
	return true;
}

namespace RailwayTrackRouteTest
{
/** Mouse and keys of a user in the level viewport, through Slate. */
struct FMouse
{
	FAutomationTestBase& Test;
	FLevelEditorViewportClient* Client = nullptr;
	FVector2D Last = FVector2D::ZeroVector;

	FSceneViewport* Viewport() const
	{
		for (auto* Any : GEditor->GetLevelViewportClients())
			if (Any == Client && Any->GetEditorViewportWidget()) return Any->GetEditorViewportWidget()->GetSceneViewport().Get();
		return nullptr;
	}
	TOptional<FVector2D> Pixel(const FVector& World) const
	{
		FSceneViewFamilyContext Family(FSceneViewFamily::ConstructionValues(Client->Viewport, Client->GetScene(), Client->EngineShowFlags));
		const auto* View = Client->CalcSceneView(&Family);
		FVector2D Result;
		return View && View->WorldToPixel(World, Result) ? Result : TOptional<FVector2D>();
	}
	FVector2D Absolute(const FVector2D& Pixel) const { return FVector2D(Viewport()->GetCachedGeometry().AbsolutePosition) + Pixel; }
	FPointerEvent Event(const FVector2D& At, const FVector2D& From, const TSet<FKey>& Down, FKey Key, float Wheel = 0) const { return FPointerEvent(0, FSlateApplication::CursorPointerIndex, At, From, Down, Key, Wheel, FModifierKeysState()); }
	/** Route-local place in metres. */
	bool Aim(const FVector& Local, const TSet<FKey>& Down = {})
	{
		const auto P = Pixel(Editing().RouteToWorld()->TransformPosition(Local * 100));
		const FIntPoint Size = Client->Viewport->GetSizeXY();
		if (!Test.TestTrue(FString::Printf(TEXT("%.0f, %.0f is on the screen"), Local.X, Local.Y), P && P->X > 0 && P->Y > 0 && P->X < Size.X && P->Y < Size.Y)) return false;
		const FVector2D To = Absolute(*P);
		// Two moves, as a real mouse never jumps.
		for (const FVector2D& At : {To + FVector2D(3, 2), To})
		{
			FSlateApplication::Get().ProcessMouseMoveEvent(Event(At, Last, Down, EKeys::Invalid));
			Last = At;
		}
		return true;
	}
	void Button(bool bDown)
	{
		auto& Slate = FSlateApplication::Get();
		const auto Window = Slate.FindWidgetWindow(Client->GetEditorViewportWidget().ToSharedRef());
		if (bDown) Slate.ProcessMouseButtonDownEvent(Window->GetNativeWindow(), Event(Last, Last, {EKeys::LeftMouseButton}, EKeys::LeftMouseButton));
		else Slate.ProcessMouseButtonUpEvent(Event(Last, Last, {}, EKeys::LeftMouseButton));
	}
	void Click() { Button(true); Button(false); }
	/** The tools ask the keyboard of the computer for Ctrl, Shift and Alt, so these go into the input of the tools directly. */
	bool WheelWith(FKey Modifier, float Delta) const
	{
		FInputDeviceState State;
		State.InputDevice = EInputDevices::Mouse;
		State.SetModifierKeyStates(Modifier == EKeys::LeftShift, Modifier == EKeys::LeftAlt, Modifier == EKeys::LeftControl, false);
		State.Mouse.Position2D = Last - Absolute(FVector2D::ZeroVector);
		State.Mouse.WheelDelta = Delta;
		auto* Router = Cast<URailwayEditorMode>(GLevelEditorModeTools().GetActiveScriptableMode(URailwayEditorMode::ModeId))->GetInteractiveToolsContext()->InputRouter.Get();
		const bool bUsed = Router->PostInputEvent(State);
		State.Mouse.WheelDelta = 0;
		Router->PostInputEvent(State);
		return bUsed;
	}
	void Wheel(float Delta) { FSlateApplication::Get().ProcessMouseWheelOrGestureEvent(Event(Last, Last, {}, EKeys::Invalid, Delta), nullptr); }
	void Key(FKey Which, bool bDown)
	{
		const FKeyEvent E(Which, FModifierKeysState(), 0, false, 0, 0);
		if (bDown) FSlateApplication::Get().ProcessKeyDownEvent(E);
		else FSlateApplication::Get().ProcessKeyUpEvent(E);
	}
	void Press(FKey Which) { Key(Which, true); Key(Which, false); }
};

struct FTrackTour
{
	FWindowRun Run;
	FData Data;
	FMade Made;
	FSettings Settings;
	TUniquePtr<FMouse> Mouse;
	RailwayTrackTest::FOpenGroups Groups; // rarely used groups are closed at first
	FString Real, Saved;
	FVector2D Start = FVector2D::ZeroVector, Along = FVector2D(1, 0);
	int32 Dirty = 0;

	URailwayTrackSettings& S() { return Settings.S; }
	FVector2D Plan(double X, double Y) const { return Start + Along * X + FVector2D(-Along.Y, Along.X) * Y; }
	/** On the ground, in the directions of the test track. */
	FVector At(double X, double Y) const { const FVector2D P = Plan(X, Y); const double Z = Terrain(P.X, P.Y); return FVector(P, FMath::IsNaN(Z) ? 0 : Z); }
	void Look(double X, double Y, double Back, double Up) const
	{
		const FTransform W = *Editing().RouteToWorld();
		const FVector To = W.TransformPosition(At(X, Y) * 100), From = W.TransformPosition((At(X, Y) + FVector(Plan(X - Back * .35, Y + Back) - Plan(X, Y), Up)) * 100);
		Mouse->Client->SetViewLocation(From);
		Mouse->Client->SetViewRotation((To - From).Rotation());
		Mouse->Client->Invalidate();
	}
	/** A route with terrain, its Landscapes loaded. Synthetic hills, or the files of the user. */
	bool MakeRoute(FAutomationTestBase& Test)
	{
		FText Error;
		Made.Draft.bTerrain = Made.Draft.bEnvironment = true;
		FParse::Value(FCommandLine::Get(), TEXT("RealRouteData="), Real);
		if (Real.IsEmpty())
		{
			Data.Heights(TEXT("heights/a.tif"), 2500, 2500, 2500, 2500, true, 25832, [](double E, double N) { return float(250 + 3 * FMath::Sin(E / 170) + 2 * FMath::Cos(N / 110)); });
			if (!Made.Make(Test, Data)) return false;
		}
		else
		{ // Only read. The route is a test route of its own.
			auto& Draft = Made.Draft;
			Draft.Latitude = TEXT("51.725000");
			Draft.Longitude = TEXT("11.135000");
			Draft.Height = TEXT("200");
			Draft.CorridorMeters = TEXT("250");
			const auto Session = MakeShared<FRailwayGeodataSession>(Draft.Geodata);
			if (!Test.TestTrue(TEXT("Line"), Session->ChooseReference(Real / TEXT("Testlinie_Gernrode.kml"), Error, false)) || !Test.TestTrue(TEXT("Heights"), Session->AddElevationFolder(Real, Error, false))) return false;
			FData::Fill(Session->Inputs);
			Railway::Geo::MakeCrsReference(TEXT("7837"), Session->Inputs.VerticalCrs);
			Session->Inputs.HalfWidthMeters = 250;
			RailwayWizard::SyncGeodata(Draft);
			Session->Target = RailwayWizard::GeodataTarget(Draft);
			FData::Run(*Session);
			if (!Test.TestTrue(TEXT("Corridor is checked"), Session->IsCurrent() && Session->Check->Manifest())) return false;
			Draft.Terrain.AcceptedGaps = FRailwayTerrainBuild::GapKey(*Session->Check->Manifest(), Draft.Terrain.Gaps);
			Made.Creation = FRailwayRouteCreation::Start(Draft, Error, &*Session->Check);
			if (!Test.TestTrue(TEXT("Create: ") + Error.ToString(), Made.Creation && RunAll(*Made.Creation, Error))) return false;
		}
		if (!Test.TestTrue(TEXT("Open"), OpenRoute(Made))) return false;
		FRailwayLandscapeGenerator::LoadBlocks(World(), Blocks(Made));
		Dirty = ChangedLandscape();
		if (double Steepest; !Real.IsEmpty())
		{
			if (!Test.TestTrue(TEXT("Place on the terrain"), FindPlace(Steepest))) return false;
			Test.AddInfo(FString::Printf(TEXT("Test track at %.0f, %.0f from the origin; the ground there has up to %.0f per mille"), Start.X, Start.Y, Steepest * 1000));
		}
		return true;
	}
	/** The most even place with terrain all around, for real data. */
	bool FindPlace(double& Steepest)
	{
		Steepest = 1;
		FVector2D BestStart = FVector2D::ZeroVector, BestAlong(1, 0);
		for (double R = 0; R < 2000; R += 60)
			for (int32 A = 0; A < 16; ++A)
				for (int32 D = 0; D < 8; ++D)
				{
					Start = R * FVector2D(FMath::Cos(A * UE_DOUBLE_PI / 8), FMath::Sin(A * UE_DOUBLE_PI / 8));
					Along = FVector2D(FMath::Cos(D * UE_DOUBLE_PI / 4), FMath::Sin(D * UE_DOUBLE_PI / 4));
					double Here = 0;
					for (const double Y : {-20., 20., 60., 90.})
						for (double X = -20, Before = NAN; X <= 260 && Here < Steepest; X += 20)
						{
							const FVector2D P = Plan(X, Y);
							const double Z = Terrain(P.X, P.Y);
							if (FMath::IsNaN(Z)) Here = 1;
							else if (!FMath::IsNaN(Before)) Here = FMath::Max(Here, FMath::Abs(Z - Before) / 20);
							Before = Z;
						}
					if (Here < Steepest)
					{
						Steepest = Here;
						BestStart = Start;
						BestAlong = Along;
					}
				}
		Start = BestStart;
		Along = BestAlong;
		return Steepest < 1;
	}
};
}

/** The way of a user from the empty route to saved and reloaded track. -RailwayWizardScreenshots=<folder> keeps pictures of the editor. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayTracksTourTest, "Railway.Editor.Tracks.Tour", RailwayWizardTest::WizardTestFlags)
bool FRailwayTracksTourTest::RunTest(const FString&)
{
	using namespace RailwayTrackRouteTest;
	if (!FApp::CanEverRender())
	{
		AddInfo(TEXT("NOT RUN: needs a renderer"));
		return true;
	}
	const auto Tour = MakeShared<FTrackTour>();
	auto& T = *Tour;
	const auto Step = [this](TFunction<void()> Do, float Pause = .25f)
	{
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Do] { if (!HasAnyErrors()) Do(); return true; }));
		ADD_LATENT_AUTOMATION_COMMAND(FEngineWaitLatentCommand(Pause));
	};
	const FUser User{*this};
	const auto Shot = [Step, User](const TCHAR* Name) { Step([User, Name] { User.Shot(Name, true); }, .1f); };
	if (!T.MakeRoute(*this)) return false;
	RailwayWorkspace::Open();
	for (const FName Id : {RailwayWorkspace::OutlinerTab, RailwayWorkspace::PropertiesTab, RailwayWorkspace::PlacementTab}) RailwayWorkspace::ShowPanel(Id);

	const auto Laying = [] { auto* Tool = URailwayLayTrackTool::Active(); return Tool ? Tool->Laying() : nullptr; };
	const auto Mode = [] { return Cast<URailwayEditorMode>(GLevelEditorModeTools().GetActiveScriptableMode(URailwayEditorMode::ModeId)); };
	const auto Click = [Step, Tour](double X, double Y)
	{
		Step([Tour, X, Y] { Tour->Mouse->Aim(Tour->At(X, Y)); });
		Step([Tour] { Tour->Mouse->Click(); });
	};
	const auto Set = [Step, Tour](TFunction<void(URailwayTrackSettings&)> Do) { Step([Tour, Do] { Do(Tour->S()); Tour->S().Changed(); }, .1f); };

	Step([this, Tour]
	{
		for (auto* Client : GEditor->GetLevelViewportClients())
			if (Client->IsPerspective() && Client->GetEditorViewportWidget() && Client->Viewport && Client->Viewport->GetSizeXY().X > 100) { Tour->Mouse = MakeUnique<FMouse>(FMouse{*this, Client}); break; }
		if (!TestTrue(TEXT("Level viewport"), Tour->Mouse.IsValid())) return;
		Tour->Look(110, 25, 150, 110);
	}, 2);
	Step([this, Mode]
	{
		if (!TestNotNull(TEXT("Railway Mode"), Mode())) return;
		Mode()->Run(RailwayTools::Lay);
	});
	Set([](auto& S) { S.bSnapToTerrain = true; S.ElevationOffsetMeters = .5; S.Visual = Ballast; S.VerticalRadiusMeters = 500; });
	Step([this, Laying] { TestNotNull(TEXT("Lay Track runs"), Laying()); });
	Step([Tour] { Tour->Mouse->Aim(Tour->At(0, 0)); });
	Step([this, Laying] { TestTrue(TEXT("The start follows the mouse"), Laying()->Preview().bShown && Laying()->Preview().bValid); });
	Step([Tour] { Tour->Mouse->Click(); });
	Step([this, Laying] { TestTrue(TEXT("Start is set, nothing is laid"), Laying()->IsActive() && Editing().Tracks().IsEmpty()); });
	Step([Tour] { Tour->Mouse->Aim(Tour->At(70, 0)); });
	Step([this, Tour, Laying]
	{
		const auto& P = Laying()->Preview();
		if (!TestTrue(TEXT("Preview of the first straight"), P.bValid && P.Parts.Num() == 1)) return;
		const FVector2D Wanted = Tour->Plan(70, 0);
		TestTrue(TEXT("Within a few pixels"), FVector2D::Distance(Wanted, FVector2D(P.Parts[0].End.Position.X, P.Parts[0].End.Position.Y)) < 1.5);
	});
	Shot(TEXT("01_PreviewStraight"));
	Step([Tour] { Tour->Mouse->Click(); });
	Step([this, Laying] { TestTrue(TEXT("First straight is laid"), Editing().Tracks().Num() == 1 && Laying()->IsActive()); });
	Set([](auto& S) { S.Geometry = ERailwayLayGeometry::Curve; S.RadiusMeters = 150; S.TransitionMeters = 20; });
	Step([Tour] { Tour->Mouse->Aim(Tour->At(140, 12)); });
	Step([this, Tour] { TestTrue(TEXT("Ctrl + wheel is used"), Tour->Mouse->WheelWith(EKeys::LeftControl, 1) && Tour->Mouse->WheelWith(EKeys::LeftControl, 1)); });
	Step([this, Tour] { TestEqual(TEXT("Ctrl + wheel changes the radius"), Tour->S().RadiusMeters, 160.); });
	Step([Tour] { Tour->Mouse->Aim(Tour->At(140, 13)); });
	Shot(TEXT("02_PreviewCurveWithTransitions"));
	Step([Tour] { Tour->Mouse->Click(); });
	Step([this] { TestTrue(TEXT("Curve with transition"), Editing().Tracks().Num() == 1 && Editing().Tracks()[0].Data.HorizontalElements.Num() == 3); });
	// Wrong place: red, with the reason, and a click does nothing.
	Step([Tour] { Tour->Mouse->Aim(Tour->At(60, 10)); });
	Step([this, Laying] { TestTrue(TEXT("Behind the end is invalid"), !Laying()->Preview().bValid && !Laying()->Preview().Messages.IsEmpty()); });
	Shot(TEXT("03_PreviewInvalid"));
	Step([Tour] { Tour->Mouse->Click(); });
	Step([this] { TestEqual(TEXT("Nothing was laid"), Editing().Tracks()[0].Data.HorizontalElements.Num(), 3); });
	Set([](auto& S) { S.bAutoTransitions = false; S.Geometry = ERailwayLayGeometry::Straight; });
	Step([Tour] { Tour->Mouse->Aim(Tour->At(190, 40)); });
	Step([this, Laying] { TestTrue(TEXT("Sudden change is yellow"), Laying()->Preview().bValid && Laying()->Preview().HasWarnings()); });
	Shot(TEXT("04_PreviewWarning"));
	Set([](auto& S) { S.bAutoTransitions = true; });
	Step([Tour] { Tour->Mouse->Aim(Tour->At(190, 40)); });
	Step([Tour] { Tour->Mouse->Click(); });
	// Shift + wheel says that the terrain sets the height; Alt + wheel raises the track.
	Step([this, Tour] { TestTrue(TEXT("Alt + wheel is used"), Tour->Mouse->WheelWith(EKeys::LeftAlt, 1)); });
	Step([this, Tour] { TestEqual(TEXT("Alt + wheel changes the offset"), Tour->S().ElevationOffsetMeters, .6, 1e-9); });
	Step([this, Tour] { Tour->S().GradientPermille = 0; TestTrue(TEXT("Shift + wheel is used"), Tour->Mouse->WheelWith(EKeys::LeftShift, 1)); });
	Step([this, Tour, Laying]
	{
		TestEqual(TEXT("Shift + wheel changes the gradient"), Tour->S().GradientPermille, 1.);
		TestTrue(TEXT("and says that the terrain sets the height"), Laying()->Preview().Messages.ContainsByPredicate([](const auto& M) { return M.Text.ToString().Contains(TEXT("The terrain sets the height")); }));
	});
	Set([](auto& S) { S.Geometry = ERailwayLayGeometry::Curve; S.RadiusMode = ERailwayLayRadius::Mouse; });
	Step([Tour] { Tour->Mouse->Aim(Tour->At(230, 90)); });
	Step([this, Tour, Laying]
	{
		double Shown = 0;
		if (!Laying()->Preview().Parts.IsEmpty())
			for (const auto& E : Laying()->Preview().Parts[0].Elements)
				if (E.Type == Railway::Track::EHorizontalElementType::Arc) Shown = 1 / FMath::Abs(E.StartCurvature);
		TestTrue(TEXT("Radius through the mouse"), Shown > 0);
		TestTrue(TEXT("Ctrl + wheel is used"), Tour->Mouse->WheelWith(EKeys::LeftControl, 1));
		TestEqual(TEXT("The wheel goes on from the shown radius"), Tour->S().RadiusMeters, Shown + Tour->S().RadiusStep, 1e-6);
	});
	Step([this, Laying] { TestTrue(TEXT("The preview stays after the wheel"), Laying()->Preview().bShown); });
	Set([](auto& S) { S.Geometry = ERailwayLayGeometry::Straight; S.RadiusMode = ERailwayLayRadius::Fixed; });
	Step([this, Tour]
	{
		// The plain wheel stays with the camera.
		const FVector Before = Tour->Mouse->Client->GetViewLocation();
		const double Radius = Tour->S().RadiusMeters;
		Tour->Mouse->Wheel(1);
		TestTrue(TEXT("Plain wheel moves the camera only"), !Before.Equals(Tour->Mouse->Client->GetViewLocation(), .1) && Tour->S().RadiusMeters == Radius);
	});
	Step([Tour] { Tour->Mouse->Press(EKeys::Enter); });
	Step([this, Laying]
	{
		TestTrue(TEXT("Enter finishes; the tool stays"), Laying() && !Laying()->IsActive());
		TestTrue(TEXT("The track is selected"), RailwayTrackSelection::Tracks(URailwayEditorSubsystem::Get()->Selection()).Num() == 1);
	}, 1.5f);
	Shot(TEXT("05_FinishedTrackSelected"));

	// Parallel tracks beside it.
	Set([](auto& S) { S.bParallel = true; S.ParallelCount = 2; S.ParallelSpacingMeters = 4.5; S.Geometry = ERailwayLayGeometry::Straight; });
	Step([Tour] { Tour->Look(110, 50, 130, 90); }, 1);
	Click(20, 60);
	Click(80, 60);
	Set([](auto& S) { S.Geometry = ERailwayLayGeometry::Curve; S.Side = ERailwayLaySide::Mouse; });
	Step([Tour] { Tour->Mouse->Aim(Tour->At(150, 45)); });
	Shot(TEXT("06_PreviewParallel"));
	Step([Tour] { Tour->Mouse->Click(); });
	Step([this] { TestEqual(TEXT("Three parallel tracks"), Editing().Tracks().Num(), 4); });
	Step([this]
	{
		TestTrue(TEXT("Undo"), GEditor->UndoTransaction());
		TestTrue(TEXT("Redo"), GEditor->RedoTransaction());
	});
	Step([Tour] { Tour->Mouse->Press(EKeys::Escape); });
	Step([this, Laying] { TestTrue(TEXT("Esc drops the preview, not the tool"), Laying() && !Laying()->IsActive() && Editing().Tracks().Num() == 4); });
	Set([](auto& S) { S.bParallel = false; });
	Step([Tour] { Tour->Mouse->Press(EKeys::Escape); }, .5f);
	Step([this, Mode] { TestFalse(TEXT("Esc again leaves the tool"), Mode()->IsRunning(RailwayTools::Lay)); });

	// Selecting in the viewport and in the outliner.
	Step([Mode] { Mode()->Run(RailwayTools::Select); });
	Step([this, Tour, Mode]
	{
		TestTrue(TEXT("Select Track runs"), Mode()->IsRunning(RailwayTools::Select));
		const auto& View = Editing().Tracks()[1];
		const auto P = View.Track->EvaluateReferencePosition(Railway::Track::FStation(30)).Value;
		Tour->Mouse->Aim(FVector(P.X, P.Y, P.Z));
	});
	Step([Tour] { Tour->Mouse->Click(); });
	Step([this]
	{
		const auto Items = URailwayEditorSubsystem::Get()->Selection();
		TestTrue(TEXT("Clicked segment is selected"), Items.Num() == 1 && Items[0].Kind == RailwaySelection::Segment && Items[0].Id == Editing().Tracks()[1].Data.HorizontalElements[0].ElementId.ToString());
	});
	Shot(TEXT("07_SegmentSelected"));
	Step([Tour] { Tour->Look(110, 55, 170, 130); }, .5f);
	Step([this, Tour]
	{ // rectangle over the parallel tracks
		Tour->Mouse->Aim(Tour->At(15, 80));
		Tour->Mouse->Button(true);
	});
	Step([Tour] { Tour->Mouse->Aim(Tour->At(60, 50), {EKeys::LeftMouseButton}); });
	Step([Tour] { Tour->Mouse->Aim(Tour->At(75, 45), {EKeys::LeftMouseButton}); });
	Shot(TEXT("08_Rectangle"));
	Step([Tour] { Tour->Mouse->Button(false); });
	Step([this]
	{
		TestTrue(FString::Printf(TEXT("Rectangle selects several tracks: %d"), RailwayTrackSelection::Tracks(URailwayEditorSubsystem::Get()->Selection()).Num()), RailwayTrackSelection::Tracks(URailwayEditorSubsystem::Get()->Selection()).Num() == 3);
	});
	Step([] { RailwayWorkspace::ShowPanel(RailwayWorkspace::PropertiesTab); }, .6f);
	Shot(TEXT("09_MultipleValues"));
	Step([this, Tour]
	{
		// Text that is being typed must not end up on the track that is selected next.
		const auto Select = [](int32 I) { URailwayEditorSubsystem::Get()->Select({{RailwaySelection::Track, Editing().Tracks()[I].Id.ToString()}}); };
		const auto Shown = [](int32 I)
		{
			TArray<URailwayTrackProperties*> Found;
			for (TObjectIterator<URailwayTrackProperties> It; It; ++It) if (IsValid(*It) && It->Item.Id == Editing().Tracks()[I].Id.ToString()) Found.Add(*It);
			return Found;
		};
		const auto Before = URailwayEditorSubsystem::Get()->Selection();
		Select(0);
		const auto First = Shown(0);
		if (TestTrue(TEXT("Properties show the first track"), !First.IsEmpty()))
		{
			Select(1);
			TestEqual(TEXT("The object of the first track still belongs to it"), First.Last()->Item.Id, Editing().Tracks()[0].Id.ToString());
			TestTrue(TEXT("The second one has its own"), !Shown(1).IsEmpty());
		}
		URailwayEditorSubsystem::Get()->Select(Before);
	});
	Step([] { RailwayWorkspace::ShowPanel(RailwayWorkspace::SnappingTab); }, .6f);
	Shot(TEXT("10_Snapping"));

	// The meshes are there.
	ADD_LATENT_AUTOMATION_COMMAND(FUntilCommand([this]
	{
		if (HasAnyErrors()) return true;
		for (TActorIterator<ARailwayTrackActor> It(World()); It; ++It)
			if (It->Render->GetState() != ERailwayRenderState::Ready) return false;
		return true;
	}, [this]
	{
		for (TActorIterator<ARailwayTrackActor> It(World()); It; ++It)
			AddInfo(FString::Printf(TEXT("%s: state %d, %d chunks, %d active, %d jobs, problem '%s', error '%s'"), *It->TrackId.ToString(), int32(It->Render->GetState()), It->Render->GetChunks().Num(), It->Render->GetActiveChunkCount(), It->Render->GetRunningJobCount(), *It->GetProblem(), *It->Render->GetLastError()));
		AddError(TEXT("The tracks are not shown after 30 s"));
		return true;
	}, 30));
	Step([this]
	{
		for (TActorIterator<ARailwayTrackActor> It(World()); It; ++It) TestTrue(TEXT("Track is shown: ") + It->GetProblem(), It->GetProblem().IsEmpty());
		URailwayEditorSubsystem::Get()->Select({});
	});
	// Deleted and brought back: the meshes are made again.
	Step([this, Tour]
	{
		FText Error;
		Tour->Saved = Dump();
		TArray<FRailwaySelectionItem> All;
		for (const auto& View : Editing().Tracks()) All.Add({RailwaySelection::Track, View.Id.ToString()});
		TestTrue(TEXT("Delete all: ") + Error.ToString(), Editing().Delete(All, Error) && Actors() == 0);
	}, 1);
	Step([this, Tour] { TestTrue(TEXT("Undo of deleting"), GEditor->UndoTransaction() && Dump() == Tour->Saved && Actors() == 4); });
	Step([Tour] { Tour->Look(100, 30, 45, 25); }, .5f);
	ADD_LATENT_AUTOMATION_COMMAND(FUntilCommand([this]
	{
		if (HasAnyErrors()) return true;
		for (TActorIterator<ARailwayTrackActor> It(World()); It; ++It)
			if (It->Render->GetState() != ERailwayRenderState::Ready || !It->Render->GetActiveChunkCount()) return false;
		return true;
	}, [this] { AddError(TEXT("The meshes do not come back after undo")); return true; }, 30));
	Step([] {}, 1);
	Shot(TEXT("11_Construction"));

	// Save, open again, compare, play.
	Step([this, Tour]
	{
		TestEqual(TEXT("The Landscape is not changed"), ChangedLandscape(), Tour->Dirty);
		Tour->Saved = Dump();
		TestTrue(TEXT("Save"), SaveAll());
	});
	Step([this, Tour]
	{
		FText Why;
		if (!Tour->Made.Reload(*this)) return;
		TestTrue(TEXT("Open again"), OpenRoute(Tour->Made));
		TestEqual(TEXT("Same tracks"), Dump(), Tour->Saved);
		TestTrue(TEXT("Same actors"), Actors() == Editing().Tracks().Num() && Editing().ActorsAreComplete());
	}, 1);
	Step([this, Tour]
	{
		FRailwayLandscapeGenerator::LoadBlocks(World(), Blocks(Tour->Made));
		Tour->Look(100, 30, 45, 25);
		TArray<FRailwayEditorIssue> Issues;
		Editing().Validate(Issues);
		for (const auto& I : Issues) AddError(I.What.ToString());
	}, 4);
	Shot(TEXT("12_OpenedAgain"));
	if (T.Real.IsEmpty())
	{
		ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(true));
		ADD_LATENT_AUTOMATION_COMMAND(FEngineWaitLatentCommand(4));
		Step([this]
		{
			UWorld* Play = GEditor->PlayWorld;
			if (!TestNotNull(TEXT("PIE runs"), Play)) return;
			int32 Shown = 0;
			for (TActorIterator<ARailwayTrackActor> It(Play); It; ++It) Shown += It->GetProblem().IsEmpty() && It->Render->GetState() == ERailwayRenderState::Ready;
			TestEqual(TEXT("Tracks are shown while playing"), Shown, 4);
			FText Why;
			TestTrue(TEXT("No editing while playing"), !Editing().CanEdit(Why) && !Why.IsEmpty());
			// As if the level of the tracks was hidden and shown again.
			for (TActorIterator<ARailwayTrackActor> It(Play); It; ++It)
			{
				It->RouteEndPlay(EEndPlayReason::RemovedFromWorld);
				It->DispatchBeginPlay();
			}
		});
		ADD_LATENT_AUTOMATION_COMMAND(FEngineWaitLatentCommand(3));
		Step([this]
		{
			int32 Shown = 0;
			if (UWorld* Play = GEditor->PlayWorld)
				for (TActorIterator<ARailwayTrackActor> It(Play); It; ++It) Shown += It->Render->GetState() == ERailwayRenderState::Ready && It->Render->GetActiveChunkCount() > 0;
			TestEqual(TEXT("Tracks are shown after hiding the level"), Shown, 4);
		});
		// This viewport draws only on request while the test runs.
		Step([Tour] { Tour->Look(100, 30, 45, 25); }, 2.5f);
		Step([Tour] { Tour->Look(100, 30, 45, 25); }, .1f);
		Step([this]
		{
			int32 Drawn = 0;
			if (UWorld* Play = GEditor->PlayWorld)
				for (TActorIterator<ARailwayTrackActor> It(Play); It; ++It) Drawn += It->WasRecentlyRendered(3);
			TestEqual(TEXT("Tracks are drawn while playing"), Drawn, 4);
		});
		Shot(TEXT("13_Play"));
		ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
		ADD_LATENT_AUTOMATION_COMMAND(FEngineWaitLatentCommand(1));
		Step([this, Tour] { TestEqual(TEXT("Tracks after playing"), Dump(), Tour->Saved); });
	}
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Tour]
	{
		URailwayEditorSubsystem::Get()->CloseRoute();
		Tour->Made.Clean(*this, Tour->Run.Clean);
		return true;
	}));
	return true;
}

namespace RailwayTrackRouteTest
{
/** Widgets as the user sees them: visible, in front, found by their text or type. */
bool Walk(const TSharedRef<SWidget>& Root, TFunctionRef<bool(const TSharedRef<SWidget>&)> Do)
{
	if (!Root->GetVisibility().IsVisible()) return false;
	if (Do(Root)) return true;
	FChildren* Children = Root->GetChildren();
	for (int32 I = 0; Children && I < Children->Num(); ++I)
		if (Walk(Children->GetChildAt(I), Do)) return true;
	return false;
}
TSharedPtr<SWidget> ByText(const FString& Text)
{
	TArray<TSharedRef<SWindow>> Windows;
	FSlateApplication::Get().GetAllVisibleWindowsOrdered(Windows);
	TSharedPtr<SWidget> Found;
	for (int32 I = Windows.Num() - 1; I >= 0 && !Found; --I) // menus lie above the main window
		Walk(Windows[I], [&](const TSharedRef<SWidget>& W)
		{
			if (W->GetType() == TEXT("STextBlock") && StaticCastSharedRef<STextBlock>(W)->GetText().ToString() == Text && W->GetTickSpaceGeometry().GetLocalSize().X > 1) Found = W;
			return Found.IsValid();
		});
	return Found;
}
TSharedPtr<SWidget> ByType(const TSharedRef<SWidget>& Root, FName Type)
{
	TSharedPtr<SWidget> Found;
	Walk(Root, [&](const TSharedRef<SWidget>& W) { if (W->GetType() == Type) Found = W; return Found.IsValid(); });
	return Found;
}
void ClickOn(const TSharedRef<SWidget>& Widget, bool bControl = false)
{
	auto& Slate = FSlateApplication::Get();
	const FGeometry& Place = Widget->GetTickSpaceGeometry();
	const FVector2D Point = Place.LocalToAbsolute(FVector2D(FMath::Min(12., Place.GetLocalSize().X / 2), Place.GetLocalSize().Y / 2));
	const auto Window = Slate.FindWidgetWindow(Widget);
	const auto Event = [&](const TSet<FKey>& Down) { return FPointerEvent(0, FSlateApplication::CursorPointerIndex, Point, Point, Down, EKeys::LeftMouseButton, 0, FModifierKeysState(false, false, bControl, false, false, false, false, false, false)); };
	Slate.ProcessMouseMoveEvent(Event({}));
	Slate.ProcessMouseButtonDownEvent(Window ? Window->GetNativeWindow() : nullptr, Event({EKeys::LeftMouseButton}));
	Slate.ProcessMouseButtonUpEvent(Event({}));
}
bool InFront(FName Panel)
{
	const auto Tab = FModuleManager::GetModuleChecked<FLevelEditorModule>("LevelEditor").GetLevelEditorTabManager()->FindExistingLiveTab(Panel);
	return Tab && Tab->IsForeground();
}

/** What is drawn of a track. */
struct FParts
{
	bool bReady = false, bBed = false;
	int32 Sleepers = 0, Fasteners = 0;
	bool IsWood() const { return bReady && bBed && Sleepers > 20 && Fasteners > Sleepers; }
	bool IsSimple() const { return bReady && !bBed && !Sleepers && !Fasteners; }
	FString ToString() const { return FString::Printf(TEXT("ready %d, bed %d, %d sleepers, %d fasteners"), bReady, bBed, Sleepers, Fasteners); }
};
FParts PartsOf(const UWorld* In, FName Track)
{
	FParts Parts;
	for (TActorIterator<ARailwayTrackActor> It(In); It; ++It)
	{
		if (It->TrackId != Track) continue;
		Parts.bReady = It->GetProblem().IsEmpty() && It->Render->GetState() == ERailwayRenderState::Ready && It->Render->GetActiveChunkCount() > 0;
		It->ForEachComponent<UStaticMeshComponent>(true, [&](const UStaticMeshComponent* C)
		{
			if (!C->IsVisible() || !C->IsRegistered()) return;
			TArray<UMaterialInterface*> Materials;
			C->GetUsedMaterials(Materials);
			const auto Uses = [&](const TCHAR* Name) { return Materials.ContainsByPredicate([Name](const auto* M) { return M && M->GetName().Contains(Name); }); };
			if (const auto* Many = Cast<UInstancedStaticMeshComponent>(C)) (Uses(TEXT("Timber")) ? Parts.Sleepers : Parts.Fasteners) += Many->GetInstanceCount();
			else Parts.bBed |= Uses(TEXT("Brown")) || Uses(TEXT("Grey"));
		});
	}
	return Parts;
}

struct FConstructionRun
{
	RailwayTrackTest::FOpenGroups Groups; // Track Construction is closed at first
	FWindowRun Window;
	FSettings Settings;
	FRailwayRouteDraft Draft = Gernrode();
	TUniquePtr<FMouse> Mouse;
	TArray<FName> Ids;
	FString Geometry, Saved;
	int32 Undo = 0;

	/** Everything of the tracks except the construction. */
	static FString Bare()
	{
		FString Text;
		for (const auto& Asset : Editing().Assets())
		{
			const TStrongObjectPtr<URailwayTrackGeometryDefinition> Copy(NewObject<URailwayTrackGeometryDefinition>());
			Copy->Tracks = Asset->Tracks;
			Copy->Connections = Asset->Connections;
			for (auto& Track : Copy->Tracks) Track.Visual.Reset();
			for (const FName Name : {FName("Tracks"), FName("Connections")})
				Copy->GetClass()->FindPropertyByName(Name)->ExportText_InContainer(0, Text, Copy.Get(), Copy.Get(), Copy.Get(), PPF_None);
		}
		return Text;
	}
};
}

/** The construction of track that is already laid, changed with the mouse in the panels: simple rails to sleepers, fasteners and ballast, and back. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayTracksConstructionTest, "Railway.Editor.Tracks.Construction", RailwayWizardTest::WizardTestFlags)
bool FRailwayTracksConstructionTest::RunTest(const FString&)
{
	using namespace RailwayTrackRouteTest;
	if (!FApp::CanEverRender())
	{
		AddInfo(TEXT("NOT RUN: needs a renderer"));
		return true;
	}
	const auto Run = MakeShared<FConstructionRun>();
	FText Error;
	const auto Creation = FRailwayRouteCreation::Start(Run->Draft, Error);
	if (!TestTrue(TEXT("Create: ") + Error.ToString(), Creation && RunAll(*Creation, Error))) return false;
	if (!TestTrue(TEXT("Open: ") + Error.ToString(), URailwayEditorSubsystem::Get()->OpenRoute(Creation->LoadRoute(), Error))) return false;
	{
		// Simple rails: a chain with gradient and cant, a track connected to it, and one beside them.
		FHand Hand{*this};
		auto& S = Run->Settings.S;
		S.GradientPermille = 12;
		Hand.Click(0, 0);
		Hand.Click(40, 0);
		S.Geometry = ERailwayLayGeometry::Curve;
		S.TransitionMeters = 15;
		S.CantMillimeters = 40;
		Hand.Click(80, 5);
		Hand.Lay.Finish();
		S.Geometry = ERailwayLayGeometry::Straight;
		S.CantMillimeters = 0;
		Hand.Click(0, 0);
		Hand.Click(-30, 0);
		Hand.Lay.Finish();
		Hand.Click(0, 12);
		Hand.Click(60, 12);
		Hand.Lay.Finish();
		for (const auto& View : Editing().Tracks()) Run->Ids.Add(View.Id);
		if (!TestEqual(TEXT("Tracks"), Run->Ids.Num(), 3)) return false;
		TestTrue(TEXT("One of them has cant"), Editing().Tracks()[0].Data.CantPoints.ContainsByPredicate([](const auto& P) { return P.CantMeters != 0; }));
		TestEqual(TEXT("Connected"), Editing().Assets()[0]->Connections.Num(), 1);
	}
	Run->Geometry = FConstructionRun::Bare();
	RailwayWorkspace::Open();

	const FUser User{*this};
	const auto Step = [this](TFunction<void()> Do, float Pause = .4f)
	{
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Do] { if (!HasAnyErrors()) Do(); return true; }));
		ADD_LATENT_AUTOMATION_COMMAND(FEngineWaitLatentCommand(Pause));
	};
	const auto Shot = [Step, User](const TCHAR* Name) { Step([User, Name] { User.Shot(Name, true); }, .1f); };
	/** Waits until each track is drawn as it should be. */
	const auto Expect = [this, Run](const TCHAR* What, TArray<bool> Wood)
	{
		const auto World = [] { return GEditor->PlayWorld ? GEditor->PlayWorld.Get() : GEditor->GetEditorWorldContext().World(); };
		const auto Right = [Run, World](int32 I, bool bWood) { const auto Parts = PartsOf(World(), Run->Ids[I]); return bWood ? Parts.IsWood() : Parts.IsSimple(); };
		ADD_LATENT_AUTOMATION_COMMAND(FUntilCommand([this, Wood, Right] { for (int32 I = 0; I < Wood.Num(); ++I) if (!Right(I, Wood[I])) return HasAnyErrors(); return true; },
			[this, Run, Wood, World, What] { for (int32 I = 0; I < Wood.Num(); ++I) AddError(FString::Printf(TEXT("%s: track %d should have %s: %s; in the asset: %s"), What, I + 1, Wood[I] ? TEXT("sleepers, fasteners and ballast") : TEXT("simple rails"), *PartsOf(World(), Run->Ids[I]).ToString(), *Editing().Find(Run->Ids[I])->Stored()->Visual.ToString())); return true; }, 20));
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Run, Wood, What]
		{
			if (HasAnyErrors()) return true;
			for (int32 I = 0; I < Wood.Num(); ++I)
				TestTrue(FString::Printf(TEXT("%s: construction of track %d in the asset"), What, I + 1), Wood[I] ? Editing().Find(Run->Ids[I])->Stored()->Visual == Ballast : Editing().Find(Run->Ids[I])->Stored()->Visual.IsNull());
			TestEqual(FString(What) + TEXT(": geometry, IDs, heights, cant and connections"), FConstructionRun::Bare(), Run->Geometry);
			return true;
		}));
	};
	const auto Row = [this, Step](const TCHAR* Name, bool bControl = false)
	{
		Step([this, Name, bControl]
		{ // the Outliner of Unreal lists the same names
			const auto Tab = FModuleManager::GetModuleChecked<FLevelEditorModule>("LevelEditor").GetLevelEditorTabManager()->FindExistingLiveTab(RailwayWorkspace::OutlinerTab);
			TSharedPtr<SWidget> Text;
			if (Tab) Walk(Tab->GetContent(), [&](const TSharedRef<SWidget>& W) { if (W->GetType() == TEXT("STextBlock") && StaticCastSharedRef<STextBlock>(W)->GetText().ToString() == Name) Text = W; return Text.IsValid(); });
			if (TestTrue(FString(TEXT("Row in the outliner: ")) + Name, Text.IsValid())) ClickOn(Text.ToSharedRef(), bControl);
		});
	};
	/** Opens the list of Track Construction in Route Properties and clicks an entry. */
	const auto Choose = [this, Run, Step](const FString& Entry)
	{
		Step([this]
		{ // in a low panel a user scrolls first
			const auto Tab = FModuleManager::GetModuleChecked<FLevelEditorModule>("LevelEditor").GetLevelEditorTabManager()->FindExistingLiveTab(RailwayWorkspace::PropertiesTab);
			const auto Scroll = Tab ? StaticCastSharedPtr<SScrollBox>(Find(Tab->GetContent(), TEXT("Properties.Scroll"))) : nullptr;
			const auto Field = Scroll ? ByType(Scroll.ToSharedRef(), TEXT("SPropertyEditorAsset")) : nullptr;
			if (TestTrue(TEXT("Track Construction can be reached"), Field.IsValid())) Scroll->ScrollDescendantIntoView(Field, false, EDescendantScrollDestination::Center);
		});
		Step([this]
		{
			if (!TestTrue(TEXT("Route Properties are in front"), InFront(RailwayWorkspace::PropertiesTab))) return;
			const auto Tab = FModuleManager::GetModuleChecked<FLevelEditorModule>("LevelEditor").GetLevelEditorTabManager()->FindExistingLiveTab(RailwayWorkspace::PropertiesTab);
			const auto Field = ByType(Tab->GetContent(), TEXT("SPropertyEditorAsset"));
			const auto Button = Field ? ByType(Field.ToSharedRef(), TEXT("SComboButton")) : nullptr;
			if (TestTrue(TEXT("Track Construction can be used"), Button && Field->IsEnabled())) ClickOn(Button.ToSharedRef());
		}, 1.5f);
		Step([this, Run, Entry]
		{
			Run->Undo = UndoSteps();
			if (const auto Item = ByText(Entry); TestTrue(TEXT("Offered: ") + Entry, Item.IsValid())) ClickOn(Item.ToSharedRef());
		}, 1);
		Step([this, Run] { TestEqual(TEXT("One undo step"), UndoSteps(), Run->Undo + 1); }, .1f);
	};
	const FString Wood = Ballast.GetAssetName();

	Step([this, Run]
	{
		for (auto* Client : GEditor->GetLevelViewportClients())
			if (Client->IsPerspective() && Client->GetEditorViewportWidget() && Client->Viewport && Client->Viewport->GetSizeXY().X > 100) { Run->Mouse = MakeUnique<FMouse>(FMouse{*this, Client}); break; }
		if (!TestTrue(TEXT("Level viewport"), Run->Mouse.IsValid())) return;
		const FTransform W = *Editing().RouteToWorld();
		const FVector From = W.TransformPosition(FVector(12, 22, 7) * 100), To = W.TransformPosition(FVector(24, 6, 0) * 100);
		Run->Mouse->Client->SetViewLocation(From);
		Run->Mouse->Client->SetViewRotation((To - From).Rotation());
		Run->Mouse->Client->Invalidate();
		RailwayWorkspace::ShowPanel(RailwayWorkspace::PlacementTab);
		// The automation of Unreal opens its log above the viewport, where it would take the clicks.
		if (const auto Log = FGlobalTabmanager::Get()->FindExistingLiveTab(FName(TEXT("MessageLog")))) Log->RequestCloseTab();
	}, 1.5f);
	Step([Run]
	{ // Rows outside of the visible part do not exist in a low panel: like a user, close the other groups.
		RailwayWorkspace::ClosePanel(RailwayWorkspace::PropertiesTab);
		Run->Groups.Only(TEXT("Construction"));
		RailwayWorkspace::ShowPanel(RailwayWorkspace::PropertiesTab);
		RailwayWorkspace::ShowPanel(RailwayWorkspace::PlacementTab);
	}, .5f);
	Expect(TEXT("Before"), {false, false, false});
	Shot(TEXT("19_Before"));

	// Outliner, one track, as after laying: Lay Track is still on, Track Placement is in front and the new track is selected already.
	Step([this, Run]
	{
		Cast<URailwayEditorMode>(GLevelEditorModeTools().GetActiveScriptableMode(URailwayEditorMode::ModeId))->Run(RailwayTools::Lay);
		RailwayWorkspace::ShowPanel(RailwayWorkspace::PlacementTab);
		URailwayEditorSubsystem::Get()->Select({{RailwaySelection::Track, Run->Ids[2].ToString()}});
	});
	Step([this]
	{
		TestTrue(TEXT("Lay Track is on"), URailwayLayTrackTool::Active() && InFront(RailwayWorkspace::PlacementTab));
		TestTrue(TEXT("Note while Lay Track is on"), ByText(TEXT("Change Selected Track")).IsValid());
	});
	Row(TEXT("Track 3"));
	Choose(Wood);
	Expect(TEXT("One track"), {false, false, true});
	Shot(TEXT("20_ConstructionChanged"));
	Step([this] { TestTrue(TEXT("Undo"), GEditor->UndoTransaction()); });
	Expect(TEXT("Undo"), {false, false, false});
	Step([this] { TestTrue(TEXT("Redo"), GEditor->RedoTransaction()); });
	Expect(TEXT("Redo"), {false, false, true});

	// Select Track in the viewport: a segment stands for its whole track. This one has cant.
	Step([this]
	{
		RailwayWorkspace::ShowPanel(RailwayWorkspace::PlacementTab);
		URailwayEditorSubsystem::Get()->Select({});
		Cast<URailwayEditorMode>(GLevelEditorModeTools().GetActiveScriptableMode(URailwayEditorMode::ModeId))->Run(RailwayTools::Select);
	});
	Step([Run]
	{
		const auto P = Editing().Find(Run->Ids[0])->Track->EvaluateReferencePosition(Railway::Track::FStation(25)).Value;
		Run->Mouse->Aim(FVector(P.X, P.Y, P.Z));
	});
	Step([Run] { Run->Mouse->Click(); });
	Step([this, Run]
	{
		const auto Items = URailwayEditorSubsystem::Get()->Selection();
		TestTrue(TEXT("Segment of the first track is selected"), Items.Num() == 1 && Items[0].Kind == RailwaySelection::Segment && RailwayTrackSelection::Tracks(Items) == TArray<FName>{Run->Ids[0]});
	});
	Choose(Wood);
	Expect(TEXT("Segment of a track with cant"), {true, false, true});

	// Several tracks with different constructions: all to simple rails, then all to the construction, one step each.
	Row(TEXT("Track 1"));
	Row(TEXT("Track 2"), true);
	Row(TEXT("Track 3"), true);
	Step([this] { TestEqual(TEXT("Three tracks are selected"), RailwayTrackSelection::Tracks(URailwayEditorSubsystem::Get()->Selection()).Num(), 3); });
	Choose(TEXT("Clear"));
	Expect(TEXT("Several to simple rails"), {false, false, false});
	Choose(Wood);
	Expect(TEXT("Several to the construction"), {true, true, true});
	Shot(TEXT("21_ConstructionOfSeveral"));
	Step([this] { TestTrue(TEXT("Undo of several"), GEditor->UndoTransaction()); });
	Expect(TEXT("Undo of several"), {false, false, false});
	Step([this] { TestTrue(TEXT("Redo of several"), GEditor->RedoTransaction()); });
	Expect(TEXT("Redo of several"), {true, true, true});

	// The settings of new track say that they do not change selected track, and lead to the right place.
	Step([] { RailwayWorkspace::ShowPanel(RailwayWorkspace::PlacementTab); }, .6f);
	Shot(TEXT("22_PlacementIsForNewTrack"));
	Step([this]
	{
		TestTrue(TEXT("Note for selected track"), ByText(TEXT("These settings are for new track. They do not change the selected track.")).IsValid());
		if (const auto Button = ByText(TEXT("Change Selected Track")); TestTrue(TEXT("Button"), Button.IsValid())) ClickOn(Button.ToSharedRef());
	}, .6f);
	Step([this] { TestTrue(TEXT("Leads to Route Properties"), InFront(RailwayWorkspace::PropertiesTab)); });

	Step([this, Run]
	{
		TArray<FRailwayEditorIssue> Issues;
		Editing().Validate(Issues);
		for (const auto& I : Issues) if (I.Severity != ERailwayIssueSeverity::Info) AddError(I.What.ToString());
		Run->Saved = Dump();
		TestTrue(TEXT("Save"), SaveAll());
		UEditorLoadingAndSavingUtils::NewBlankMap(false);
		TestNotNull(TEXT("Level opens again"), UEditorLoadingAndSavingUtils::LoadMap(RailwayWizard::PackageFile(RailwayWizard::LevelPackage(Run->Draft), true)));
		FText Why;
		TestTrue(TEXT("Open again"), URailwayEditorSubsystem::Get()->OpenRoute(LoadObject<URailwayRouteDefinition>(nullptr, *(RailwayWizard::AssetPackages(Run->Draft)[2] + TEXT(".") + Run->Draft.RouteId)), Why));
		TestEqual(TEXT("Same tracks"), Dump(), Run->Saved);
	}, 1);
	Expect(TEXT("Opened again"), {true, true, true});
	ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(true));
	ADD_LATENT_AUTOMATION_COMMAND(FEngineWaitLatentCommand(3));
	Step([this] { TestNotNull(TEXT("PIE runs"), GEditor->PlayWorld.Get()); });
	Expect(TEXT("Playing"), {true, true, true});
	Step([Run] { Run->Mouse->Client->Invalidate(); }, .5f);
	Step([Run] { Run->Mouse->Client->Invalidate(); }, .1f);
	Shot(TEXT("23_ConstructionPlaying"));
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	ADD_LATENT_AUTOMATION_COMMAND(FEngineWaitLatentCommand(1));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Run]
	{
		FSlateApplication::Get().DismissAllMenus();
		URailwayEditorSubsystem::Get()->CloseRoute();
		Purge(Run->Window.Clean, Run->Draft);
		return true;
	}));
	return true;
}

namespace RailwayTrackRouteTest
{
/** Mouse and keys in the height profile, through Slate. The places come from a second profile of the same size. */
struct FProfileHand
{
	FAutomationTestBase& Test;
	FRailwayHeightProfile Copy;
	FVector2D Last = FVector2D::ZeroVector;

	static TSharedPtr<SWidget> Panel()
	{
		const auto Tab = FModuleManager::GetModuleChecked<FLevelEditorModule>("LevelEditor").GetLevelEditorTabManager()->FindExistingLiveTab(RailwayWorkspace::HeightProfileTab);
		return Tab ? TSharedPtr<SWidget>(Tab->GetContent()) : nullptr;
	}
	TSharedPtr<SWidget> View() const { const auto P = Panel(); return P ? Find(P.ToSharedRef(), TEXT("Profile.View")) : nullptr; }
	bool Follow()
	{
		const auto W = View();
		if (!Test.TestTrue(TEXT("Height profile is shown"), W && W->GetTickSpaceGeometry().GetLocalSize().X > 200)) return false;
		Copy.SetSize(FVector2D(W->GetTickSpaceGeometry().GetLocalSize()));
		return Copy.Update();
	}
	/** Scrolls like a user if the window is too low for the whole drawing. The next frame shows it. */
	void Reach(double LocalY)
	{
		const auto Scroll = StaticCastSharedPtr<SScrollBox>(Find(Panel().ToSharedRef(), TEXT("Profile.Scroll")));
		if (!Test.TestTrue(TEXT("Every band has its place"), Scroll && View()->GetTickSpaceGeometry().GetLocalSize().Y >= 199 && Copy.CantBand().Bottom <= View()->GetTickSpaceGeometry().GetLocalSize().Y)) return;
		Scroll->SetScrollOffset(FMath::Clamp(float(LocalY - Scroll->GetTickSpaceGeometry().GetLocalSize().Y / 2), 0.f, Scroll->GetScrollOffsetOfEnd()));
	}
	void Move(const FVector2D& Local, const TSet<FKey>& Down = {})
	{
		const FVector2D To(View()->GetTickSpaceGeometry().LocalToAbsolute(Local));
		FSlateApplication::Get().ProcessMouseMoveEvent(FPointerEvent(0, FSlateApplication::CursorPointerIndex, To, Last, Down, EKeys::Invalid, 0, FModifierKeysState()));
		Last = To;
	}
	void Button(bool bDown, bool bTwice = false, bool bCtrl = false)
	{
		auto& Slate = FSlateApplication::Get();
		const auto Window = Slate.FindWidgetWindow(View().ToSharedRef())->GetNativeWindow();
		const FPointerEvent E(0, FSlateApplication::CursorPointerIndex, Last, Last, bDown ? TSet<FKey>{EKeys::LeftMouseButton} : TSet<FKey>{}, EKeys::LeftMouseButton, 0, FModifierKeysState(false, false, bCtrl, false, false, false, false, false, false));
		if (bTwice) Slate.ProcessMouseButtonDoubleClickEvent(Window, E);
		else if (bDown) Slate.ProcessMouseButtonDownEvent(Window, E);
		else Slate.ProcessMouseButtonUpEvent(E);
	}
	FVector2D Height(int32 I) const { return FVector2D(Copy.X(Copy.Desc().Profile[I].Station), Copy.Y(Copy.Desc().Profile[I].Elevation)); }
};
}

/** Build 006.8 as a user does it: handles, values, height profile, split, join, reverse, save, open again, play. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayChangeTourTest, "Railway.Editor.Change.Tour", RailwayWizardTest::WizardTestFlags)
bool FRailwayChangeTourTest::RunTest(const FString&)
{
	using namespace RailwayTrackRouteTest;
	using EHandle = FRailwayTrackHandle::EKind;
	if (!FApp::CanEverRender())
	{
		AddInfo(TEXT("NOT RUN: needs a renderer"));
		return true;
	}
	const auto Tour = MakeShared<FTrackTour>();
	RailwayWorkspace::ClosePanel(RailwayWorkspace::HeightProfileTab); // of an older arrangement; opened again it has the groups of this test
	const TSharedRef<FProfileHand> Profile = MakeShareable(new FProfileHand{*this});
	auto& T = *Tour;
	const auto Step = [this](TFunction<void()> Do, float Pause = .25f)
	{
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Do] { if (!HasAnyErrors()) Do(); return true; }));
		ADD_LATENT_AUTOMATION_COMMAND(FEngineWaitLatentCommand(Pause));
	};
	const FUser User{*this, &FProfileHand::Panel};
	// The size of the panels depends on the arrangement, so every control is scrolled into view first, and the test waits until a click would hit it.
	const auto Ready = [this, Step](const FUser& Of, FName Tag)
	{
		Step([Of, Tag] { Of.Reveal(Tag); }, .1f);
		ADD_LATENT_AUTOMATION_COMMAND(FUntilCommand([this, Of, Tag] { return HasAnyErrors() || Of.Reaches(Tag); }, [this, Tag] { AddError(TEXT("A click would not reach ") + Tag.ToString()); return true; }, 10));
	};
	const auto Until = [this](const TCHAR* What, TFunction<bool()> Done)
	{
		ADD_LATENT_AUTOMATION_COMMAND(FUntilCommand([this, Done] { return HasAnyErrors() || Done(); }, [this, What] { AddError(FString(TEXT("Waited too long: ")) + What); return true; }, 30));
	};
	const auto Shot = [Step, User](const TCHAR* Name) { Step([User, Name] { User.Shot(Name, true); }, .1f); };
	const auto Draft = []() -> FRailwayTrackDraft& { return FRailwayTrackDraft::Get(); };
	Draft().Cancel();
	if (!T.MakeRoute(*this)) return false;
	{ // The track itself is laid without the mouse; the tour of Build 006.7 does that.
		FHand Hand{*this};
		auto& S = T.S();
		S.Visual = Ballast;
		S.bSnapToTerrain = true;
		S.ElevationOffsetMeters = .5;
		S.VerticalRadiusMeters = 500;
		const auto Click = [&](double X, double Y) { const FVector2D P = T.Plan(X, Y); return Hand.Click(P.X, P.Y); };
		Click(0, 0);
		Click(80, 0);
		S.Geometry = ERailwayLayGeometry::Curve;
		S.RadiusMeters = 150;
		S.TransitionMeters = 20;
		S.CantMillimeters = 40;
		Click(160, 18);
		S.Geometry = ERailwayLayGeometry::Straight;
		S.CantMillimeters = 0;
		Click(230, 60);
		Hand.Lay.Finish();
		if (HasAnyErrors()) return false;
	}
	const FName Id = Editing().Tracks()[0].Id;
	const int32 Arc = Editing().Tracks()[0].Data.HorizontalElements.IndexOfByPredicate([](const auto& E) { return E.Type == ERailwayHorizontalElementType::Arc; });
	if (!TestTrue(TEXT("There is a curve"), Arc > 0)) return false;
	for (const auto& P : Editing().Tracks()[0].Data.ProfilePoints) AddInfo(FString::Printf(TEXT("Laid: height %.4f at %.4f m, vertical curve %.4f m"), P.ElevationMeters, P.StationMeters, P.VerticalCurveLengthMeters));
	const auto Item = [Id](int32 I) { return FRailwaySelectionItem{RailwaySelection::Segment, Editing().Find(Id)->Data.HorizontalElements[I].ElementId.ToString()}; };
	RailwayWorkspace::Open();
	for (const FName Tab : {RailwayWorkspace::OutlinerTab, RailwayWorkspace::HeightProfileTab, RailwayWorkspace::PropertiesTab}) RailwayWorkspace::ShowPanel(Tab);
	const auto Mode = [] { return Cast<URailwayEditorMode>(GLevelEditorModeTools().GetActiveScriptableMode(URailwayEditorMode::ModeId)); };
	const auto Shown = [this](const TCHAR* When)
	{
		ADD_LATENT_AUTOMATION_COMMAND(FUntilCommand([this]
		{
			if (HasAnyErrors()) return true;
			for (TActorIterator<ARailwayTrackActor> It(World()); It; ++It)
			{
				const auto* View = Editing().Find(It->TrackId);
				if (!View || It->Render->GetState() != ERailwayRenderState::Ready || !It->Render->GetActiveChunkCount() || !It->Render->GetAlignment() || FMath::Abs(It->Render->GetAlignment()->GetHorizontalLength() - View->Track->GetHorizontalLength()) > 1e-9) return false;
				if (!PartsOf(World(), It->TrackId).IsWood()) return false;
			}
			return true;
		}, [this, When] { AddError(FString::Printf(TEXT("The meshes do not follow the geometry: %s"), When)); return true; }, 30));
	};

	Step([]
	{ // always the same room, whatever ran before
		if (const auto Window = FGlobalTabmanager::Get()->GetRootWindow()) { Window->Restore(); Window->Resize(FVector2D(1920, 1080)); }
		// The arrangement of the engine puts the Outliner above this panel; in the one for Railway it is on the left.
		if (const auto Above = FModuleManager::GetModuleChecked<FLevelEditorModule>("LevelEditor").GetLevelEditorTabManager()->FindExistingLiveTab(FName("LevelEditorSceneOutliner"))) Above->RequestCloseTab();
	}, 1);
	Step([this, Tour, Mode]
	{
		for (auto* Client : GEditor->GetLevelViewportClients())
			if (Client->IsPerspective() && Client->GetEditorViewportWidget() && Client->Viewport && Client->Viewport->GetSizeXY().X > 100) { Tour->Mouse = MakeUnique<FMouse>(FMouse{*this, Client}); break; }
		if (!TestTrue(TEXT("Level viewport"), Tour->Mouse.IsValid()) || !TestNotNull(TEXT("Railway Mode"), Mode())) return;
		Tour->Look(120, 15, 110, 80);
		Mode()->Run(RailwayTools::Edit);
	}, 2);
	Shown(TEXT("first time"));
	const auto Handle = [Id](EHandle Kind) -> TOptional<FRailwayTrackHandle>
	{
		for (const auto& H : RailwayTrackHandles::Of(URailwayEditorSubsystem::Get()->Selection())) if (H.Kind == Kind) return H;
		return {};
	};
	const auto Grab = [this, Step, Tour, Handle](EHandle Kind)
	{
		Step([this, Tour, Handle, Kind]
		{
			const auto H = Handle(Kind);
			if (!TestTrue(TEXT("Handle"), H.IsSet())) return;
			const FVector Eye = Editing().RouteToWorld()->InverseTransformPosition(Tour->Mouse->Client->GetViewLocation()) / 100;
			Tour->Mouse->Aim(RailwayTrackHandles::ShownAt(*H, FVector::Dist(Eye, H->Place)));
			Tour->Mouse->Button(true);
		});
	};
	const auto Pull = [Step, Tour, Handle](EHandle Kind, FVector By)
	{
		Step([Tour, Handle, Kind, By]
		{
			const auto H = Handle(Kind);
			if (!H) return;
			const FVector Eye = Editing().RouteToWorld()->InverseTransformPosition(Tour->Mouse->Client->GetViewLocation()) / 100;
			Tour->Mouse->Aim(RailwayTrackHandles::ShownAt(*H, FVector::Dist(Eye, H->Place)) + By, {EKeys::LeftMouseButton});
		});
	};

	// Click a curve in the viewport
	Step([this, Tour, Mode, Id, Arc]
	{
		TestTrue(TEXT("Edit Track runs"), Mode()->IsRunning(RailwayTools::Edit));
		const auto Range = Editing().Find(Id)->Range(Arc, Arc);
		const auto P = Editing().Find(Id)->Track->EvaluateReferencePosition(Railway::Track::FStation(Range.X + (Range.Y - Range.X) * .3)).Value;
		Tour->Mouse->Aim(FVector(P.X, P.Y, P.Z));
	});
	Step([this, Draft, Id] { TestTrue(TEXT("The place under the mouse is known to the panels"), Draft().Hover() && Draft().Hover()->Track == Id); });
	Step([Tour] { Tour->Mouse->Click(); }, .6f);
	Step([this, Item, Arc, Draft]
	{
		TestTrue(TEXT("The curve is selected"), URailwayEditorSubsystem::Get()->Selection() == TArray<FRailwaySelectionItem>{Item(Arc)});
		TestTrue(TEXT("The place is marked"), Draft().Marked().IsSet());
	}, .6f);
	Shot(TEXT("20_CurveSelectedWithHandles"));

	// Radius with the mouse; Enter applies.
	const auto Before = MakeShared<FString>();
	const auto Steps = MakeShared<int32>();
	Step([Before, Steps] { *Before = Dump(); *Steps = UndoSteps(); });
	Grab(EHandle::Radius);
	Pull(EHandle::Radius, FVector(.6, -.6, 0));
	Pull(EHandle::Radius, FVector(.6, -.6, 0));
	Step([this, Draft, Before] { TestTrue(TEXT("Preview while dragging, nothing is written"), Draft().IsDragging() && Draft().IsActive() && Dump() == *Before); });
	Shot(TEXT("21_DragRadius"));
	Step([Tour] { Tour->Mouse->Button(false); });
	Step([this, Draft] { TestTrue(TEXT("The preview stays after the drag"), !Draft().IsDragging() && Draft().IsActive()); });
	Step([Tour] { Tour->Mouse->Press(EKeys::Enter); }, .6f);
	Step([this, Draft, Before, Steps] { TestTrue(TEXT("Enter applies it in one undo step"), !Draft().IsActive() && Dump() != *Before && UndoSteps() == *Steps + 1); });
	Shown(TEXT("after another radius"));

	// Height with the mouse; Esc drops it. Then an impossible length.
	Step([Before] { *Before = Dump(); });
	Grab(EHandle::EndHeight);
	Pull(EHandle::EndHeight, FVector(0, 0, 1.5));
	Shot(TEXT("22_DragHeight"));
	Step([Tour] { Tour->Mouse->Button(false); });
	Step([this, Draft, Tour] { TestTrue(TEXT("Height preview"), Draft().IsActive()); Tour->Mouse->Press(EKeys::Escape); });
	Step([this, Draft, Before] { TestTrue(TEXT("Esc drops it"), !Draft().IsActive() && Dump() == *Before); });
	Step([Tour] { Tour->S().Hold = ERailwayHold::Both; Tour->S().Changed(); });
	Step([Item] { URailwayEditorSubsystem::Get()->Select({Item(0)}); });
	Grab(EHandle::End);
	Pull(EHandle::End, FVector(6, 0, 0));
	Step([this, Draft] { TestTrue(TEXT("A straight between fixed ends is refused with a reason"), Draft().IsRefused() && Draft().Has(ERailwayIssueSeverity::Error)); });
	Shot(TEXT("23_DragRefused"));
	Step([Tour] { Tour->Mouse->Button(false); }, .4f);
	Step([this, Draft] { TestTrue(TEXT("The reason stays in the viewport after the mouse is released"), !Draft().IsActive() && Draft().Has(ERailwayIssueSeverity::Error) && RailwayDraftBar::IsShown()); });
	Step([User] { User.Shot(TEXT("23_RefusedInBar"), true); }, .1f);
	Step([Tour] { Tour->Mouse->Press(EKeys::Escape); Tour->S().Hold = ERailwayHold::Start; Tour->S().Changed(); });
	Step([this, Before] { TestEqual(TEXT("Nothing changed"), Dump(), *Before); });

	// Height profile: drag a point, type values, add cant. Both ways of the cursor.
	Step([Id] { URailwayEditorSubsystem::Get()->Select({{RailwaySelection::Track, Id.ToString()}}); }, 1.5f);
	// The size of docked panels depends on the saved layout, so low and high windows are checked on their own.
	struct FCase { const TCHAR* Name; TSharedRef<SWidget> (*Make)(); FName Scroll, Part; float Wide, High, Least; };
	for (const FCase& C : {
		FCase{TEXT("Height Profile, low"), &RailwayTrackPanels::MakeHeightProfile, TEXT("Profile.Scroll"), TEXT("Profile.View"), 900, 110, 200},
		FCase{TEXT("Height Profile, high"), &RailwayTrackPanels::MakeHeightProfile, TEXT("Profile.Scroll"), TEXT("Profile.View"), 900, 620, 200},
		FCase{TEXT("Route Properties, low"), &RailwayWorkspace::MakeProperties, TEXT("Properties.Scroll"), TEXT("Properties.Values"), 260, 300, 300},
		FCase{TEXT("Route Properties, high"), &RailwayWorkspace::MakeProperties, TEXT("Properties.Scroll"), TEXT("Properties.Values"), 400, 900, 300}})
	{
		const auto Window = MakeShared<TSharedPtr<SWindow>>();
		Step([Window, C]
		{
			*Window = SNew(SWindow).ClientSize(FVector2D(C.Wide, C.High)).AutoCenter(EAutoCenter::None)[C.Make()];
			FSlateApplication::Get().AddWindow(Window->ToSharedRef());
		}, .6f);
		Step([this, Window, C]
		{
			const auto Part = Find(Window->ToSharedRef(), C.Part);
			const auto Scroll = StaticCastSharedPtr<SScrollBox>(Find(Window->ToSharedRef(), C.Scroll));
			if (!TestTrue(FString(C.Name) + TEXT(": panel in its own window"), Part && Scroll)) return;
			const double Whole = Part->GetTickSpaceGeometry().GetLocalSize().Y, Seen = Scroll->GetTickSpaceGeometry().GetLocalSize().Y, More = Scroll->GetScrollOffsetOfEnd();
			AddInfo(FString::Printf(TEXT("%s: part %.1f, visible %.1f, scrolls by %.1f"), C.Name, Whole, Seen, More));
			TestTrue(FString(C.Name) + TEXT(": the part keeps its height"), Whole >= C.Least - 1);
			if (C.Part == TEXT("Properties.Values")) TestTrue(FString(C.Name) + TEXT(": the buttons for the selected track are above the values"), Find(Window->ToSharedRef(), TEXT("Track.Connect")).IsValid() && Part->GetTickSpaceGeometry().GetAbsolutePosition().Y > Find(Window->ToSharedRef(), TEXT("Track.Connect"))->GetTickSpaceGeometry().GetAbsolutePosition().Y);
			if (C.High <= 300) TestTrue(FString(C.Name) + TEXT(": everything can be reached by scrolling"), Seen < C.High && Seen + More >= Whole - 2);
			else TestTrue(FString(C.Name) + TEXT(": nothing to scroll"), More < .05);
		});
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([Window] // also after an error
		{
			if (*Window) (*Window)->RequestDestroyWindow();
			Window->Reset();
			return true;
		}));
	}
	Step([Profile] { if (Profile->Follow()) Profile->Reach(0); });
	Step([this, Profile, Draft, Id]
	{
		if (!Profile->Follow()) return;
		TestTrue(TEXT("Several points of heights"), Profile->Copy.Desc().Profile.size() >= 3);
		Profile->Move(FVector2D(Profile->Copy.X(100), 60));
		TestTrue(TEXT("The place in the profile is shown in the viewport"), Draft().Hover() && Draft().Hover()->Track == Id && FMath::Abs(Draft().Hover()->Station - 100) < 1);
	});
	Shot(TEXT("24_HeightProfile"));
	// Delete with the focus on a button of a panel must not reach the level editor.
	const auto DeleteOn = [this, Step, Ready, Id](FName Panel, FName Button)
	{
		const FUser User{*this, [Panel]() -> TSharedPtr<SWidget>
		{
			const auto Tab = FModuleManager::GetModuleChecked<FLevelEditorModule>("LevelEditor").GetLevelEditorTabManager()->FindExistingLiveTab(Panel);
			return Tab ? Tab->GetContent().ToSharedPtr() : nullptr;
		}};
		Step([User, Button, Id]
		{
			GEditor->SelectNone(false, true);
			GEditor->SelectActor(const_cast<ARailwayRouteAnchor*>(URailwayEditorSubsystem::Get()->Context()->Anchor()), true, true);
			URailwayEditorSubsystem::Get()->Select({{RailwaySelection::Track, Id.ToString()}});
		}, .5f);
		Ready(User, Button); // a click beside the panel would rightly give the key to the level editor
		Step([this, User, Button]
		{
			TestTrue(TEXT("An actor is selected in the level"), GEditor->GetSelectedActorCount() == 1);
			User.Click(Button);
		}, .3f);
		Step([this, User, Button]
		{
			const auto Panel = User.Root();
			const auto Focus = FSlateApplication::Get().GetKeyboardFocusedWidget();
			AddInfo(FString::Printf(TEXT("Focus after %s: %s"), *Button.ToString(), Focus ? *Focus->GetTypeAsString() : TEXT("none")));
			TestTrue(TEXT("The panel has the focus after a click on ") + Button.ToString(), Panel && (Panel->HasAnyUserFocus() || Panel->HasFocusedDescendants()));
		}, .05f);
		Step([] { FSlateApplication::Get().ProcessKeyDownEvent(FKeyEvent(EKeys::Delete, FModifierKeysState(), 0, false, 0, 0)); }, .5f);
		Step([this, Button, Id]
		{
			const auto* Context = URailwayEditorSubsystem::Get()->Context();
			TestTrue(FString::Printf(TEXT("Delete after %s leaves the selected actor"), *Button.ToString()), Context && IsValid(Context->Anchor()));
			GEditor->SelectNone(true, true);
			URailwayEditorSubsystem::Get()->Select({{RailwaySelection::Track, Id.ToString()}});
		}, .5f);
	};
	DeleteOn(TEXT("RailwayTrackProfile"), TEXT("Profile.Fit"));
	DeleteOn(TEXT("RailwayTrackProfile"), TEXT("Profile.Selected")); // a text: the click goes to the panel
	Step([] { RailwayWorkspace::ShowPanel(RailwayWorkspace::PropertiesTab); }, .5f);
	DeleteOn(RailwayWorkspace::PropertiesTab, TEXT("Track.Connect"));
	DeleteOn(RailwayWorkspace::PropertiesTab, TEXT("Properties.Title"));
	Step([Profile] { if (Profile->Follow()) Profile->Reach(Profile->Height(1).Y); });
	Step([Profile] { if (!Profile->Follow()) return; Profile->Move(Profile->Height(1)); Profile->Button(true); });
	Step([Profile] { Profile->Move(FVector2D(Profile->Height(1)) + FVector2D(12, -14), {EKeys::LeftMouseButton}); });
	Step([this, Draft] { TestTrue(TEXT("The point follows the mouse"), Draft().IsDragging() && Draft().IsActive()); });
	Shot(TEXT("25_HeightProfileDrag"));
	Step([Profile] { Profile->Button(false); }, .6f);
	Ready(User, TEXT("Profile.Curve"));
	Step([User] { User.Type(TEXT("Profile.Curve"), TEXT("18")); FSlateApplication::Get().ProcessKeyDownEvent(FKeyEvent(EKeys::Enter, FModifierKeysState(), 0, false, 0, 0)); }, .4f);
	Step([this, Draft, Id]
	{
		const auto* D = Draft().Find(Id);
		if (TestNotNull(TEXT("Draft"), D)) TestTrue(FString::Printf(TEXT("Typed vertical curve: %.3f m"), D->Desc.Profile[1].VerticalCurveLength), FMath::Abs(D->Desc.Profile[1].VerticalCurveLength - 18) < .01 || Draft().Has(ERailwayIssueSeverity::Error));
	});
	Step([Profile] { if (Profile->Follow()) Profile->Reach(Profile->Copy.CantBand().Top); });
	Step([this, Profile]
	{
		if (!Profile->Follow()) return;
		const auto Band = Profile->Copy.CantBand();
		AddInfo(FString::Printf(TEXT("Double-click at %.1f, %.1f in %s, band %.1f to %.1f, frame %llu"), Profile->Copy.X(40), (Band.Top + Band.Bottom) / 2 - 12, *Profile->View()->GetTickSpaceGeometry().GetLocalSize().ToString(), Band.Top, Band.Bottom, GFrameCounter));
		Profile->Move(FVector2D(Profile->Copy.X(40), (Band.Top + Band.Bottom) / 2 - 12));
		Profile->Button(true, true);
		Profile->Button(false);
	}, .4f);
	Step([this, User, Draft, Id]
	{
		const auto Text = StaticCastSharedPtr<STextBlock>(User.Get(TEXT("Profile.Selected")));
		const auto* D = Draft().Find(Id);
		FString Said;
		for (const auto& M : Draft().Messages()) Said += TEXT(" | ") + M.Text.ToString();
		const auto Focus = FSlateApplication::Get().GetKeyboardFocusedWidget();
		AddInfo(FString::Printf(TEXT("After the double-click: '%s', %d cant points, dragging %d, frame %llu, focus %s%s"), Text ? *Text->GetText().ToString() : TEXT("-"), D ? int32(D->Desc.Cant.size()) : -1, Draft().IsDragging(), GFrameCounter, Focus ? *Focus->GetTypeAsString() : TEXT("none"), *Said));
	}, 0);
	Ready(User, TEXT("Profile.Cant"));
	Step([User] { User.Type(TEXT("Profile.Cant"), TEXT("15")); FSlateApplication::Get().ProcessKeyDownEvent(FKeyEvent(EKeys::Enter, FModifierKeysState(), 0, false, 0, 0)); }, .4f);
	Step([this, Draft, Id]
	{
		const auto* D = Draft().Find(Id);
		if (TestNotNull(TEXT("Draft with cant"), D)) TestEqual(TEXT("Typed cant"), D->Track->EvaluateCant(Railway::Track::FStation(40)).Value.Height, .015, 1e-3);
	});
	Shot(TEXT("26_CantAndWarnings"));
	// Only leaving a field must not write its value to a point that is added to the selection.
	Ready(User, TEXT("Profile.Cant"));
	Step([User] { User.Click(TEXT("Profile.Cant")); }, .3f);
	Step([Profile] { if (Profile->Follow()) Profile->Reach(Profile->Copy.CantBand().Top); }); // messages may have changed the height of the drawing
	Step([this, Profile]
	{
		if (!Profile->Follow()) return;
		const auto& C = Profile->Copy.Desc().Cant[2];
		Profile->Move(FVector2D(Profile->Copy.X(C.Station), Profile->Copy.CantY(C.Cant)));
		Profile->Button(true, false, true);
		Profile->Button(false, false, true);
	}, .4f);
	Step([this, Draft, Id]
	{
		const auto* D = Draft().Find(Id);
		if (TestNotNull(TEXT("Draft with cant"), D)) TestTrue(TEXT("Leaving a field by Ctrl + click changes nothing"), FMath::IsNearlyEqual(D->Desc.Cant[1].Cant, .015, 1e-9) && FMath::Abs(D->Desc.Cant[2].Cant) < 1e-9);
	});
	Ready(User, TEXT("Change.Apply"));
	Step([User] { User.Click(TEXT("Change.Apply")); }, .6f);
	Step([this, Draft] { FString Said; for (const auto& M : Draft().Messages()) Said += TEXT(" | ") + M.Text.ToString(); AddInfo(FString::Printf(TEXT("After Apply: active %d, dragging %d, state '%s'%s"), Draft().IsActive(), Draft().IsDragging(), *RailwayTrackCommands::DescribeDraft().ToString(), *Said)); });
	Step([this, Draft, Before] { TestTrue(TEXT("Apply button"), !Draft().IsActive() && Dump() != *Before); });
	Shown(TEXT("after heights and cant"));

	// Heights from the terrain, with limits typed by the user
	const auto Enter = [] { FSlateApplication::Get().ProcessKeyDownEvent(FKeyEvent(EKeys::Enter, FModifierKeysState(), 0, false, 0, 0)); };
	Step([Before] { *Before = Dump(); });
	Ready(User, TEXT("Profile.SuggestGrade"));
	Step([User, Enter] { User.Type(TEXT("Profile.SuggestGrade"), TEXT("60")); Enter(); });
	Ready(User, TEXT("Profile.SuggestRadius"));
	Step([User, Enter] { User.Type(TEXT("Profile.SuggestRadius"), TEXT("400")); Enter(); });
	Step([this, Tour] { TestTrue(TEXT("Limits typed"), Tour->S().SuggestGradePerMille == 60 && Tour->S().SuggestRadiusMeters == 400); });
	// While the panel reads, it says so and Suggest is refused; a user waits for it.
	Until(TEXT("elevation data in the panel"), [User]
	{
		const auto State = User.Get(TEXT("Profile.Ground"));
		return State && !StaticCastSharedPtr<STextBlock>(State)->GetText().ToString().StartsWith(TEXT("Reading"));
	});
	Ready(User, TEXT("Profile.Suggest"));
	Step([User] { User.Click(TEXT("Profile.Suggest")); }, .5f);
	Step([this, Draft, Before] { TestTrue(TEXT("The suggestion is only a preview"), Draft().IsActive() && !Draft().IsRefused() && Dump() == *Before); });
	Shot(TEXT("30_FromTerrain"));
	// The profile reads one tile per frame. A tile without its cache file has to be calculated once.
	Step([this]
	{
		const auto* Context = URailwayEditorSubsystem::Get()->Context();
		const auto Found = FRailwayGeodataImport::FindManifests(Context->Route->DefinitionId);
		if (Found.Num() != 1 || !Context->Geo.IsValid()) return;
		TArray<double> Cached, Fresh;
		for (int32 T = 0; T < Found[0]->Tiles.Num() && Cached.Num() < 4; ++T)
		{
			const FString File = FRailwayTerrainCorridorService::CacheFolder(Found[0]->RouteDefinitionId) / Found[0]->Tiles[T].InputHash + TEXT(".tile");
			if (Found[0]->Tiles[T].InputHash.IsEmpty()) continue;
			{ // makes sure that the file exists
				Railway::Geo::FRasterGrid Grid;
				FString Why;
				FRailwayTerrainCorridorService::LoadTile(*Found[0], *Context->Geo, T, {}, Grid, Why);
			}
			for (auto* Times : {&Cached, &Fresh})
			{
				Railway::Geo::FRasterGrid Grid;
				FString Why;
				const double Began = FPlatformTime::Seconds();
				TestTrue(TEXT("Tile: ") + Why, FRailwayTerrainCorridorService::LoadTile(*Found[0], *Context->Geo, T, {}, Grid, Why));
				Times->Add((FPlatformTime::Seconds() - Began) * 1000);
				if (Times == &Cached) IFileManager::Get().Delete(*File);
			}
		}
		Cached.Sort();
		Fresh.Sort();
		AddInfo(Cached.IsEmpty() ? FString(TEXT("NOT RUN: no cache file of a tile found")) : FString::Printf(TEXT("%d elevation tiles: largest time from the cache %.1f ms, without it %.1f ms"), Cached.Num(), Cached.Last(), Fresh.Last()));
	});
	Step([this, Draft, Before] { TestTrue(TEXT("Dropped again"), Draft().Cancel() && Dump() == *Before); });

	// Apply and Cancel do not need an open panel: they are in the viewport as long as something is not applied.
	const FUser Whole{*this, []() -> TSharedPtr<SWidget> { return FModuleManager::LoadModuleChecked<IMainFrameModule>("MainFrame").GetParentWindow(); }};
	const auto Longer = [this, Draft, Id]
	{
		FText Error;
		TestTrue(TEXT("Change without a panel"), Draft().Change(Id, [](const Railway::Track::FTrackAlignmentDesc& D) { Railway::Edit::FElementChange C{0}; C.Length = D.Horizontal[0].Length + 5; return Railway::Edit::ChangeElement(D, C, FRailwayTrackDraft::Rules()); }, Error));
	};
	const auto Closed = [this] { TestTrue(TEXT("Closed panels stay closed"), !RailwayWorkspace::FindPanel(RailwayWorkspace::PropertiesTab) && !RailwayWorkspace::FindPanel(RailwayWorkspace::HeightProfileTab)); };
	Step([this, Before]
	{
		*Before = Dump();
		TestFalse(TEXT("No bar without a change"), RailwayDraftBar::IsShown());
		RailwayWorkspace::ClosePanel(RailwayWorkspace::PropertiesTab);
		RailwayWorkspace::ClosePanel(RailwayWorkspace::HeightProfileTab);
	}, .5f);
	Step(Longer, .5f);
	Step([this, Closed, Whole] { TestTrue(TEXT("Bar in the viewport"), RailwayDraftBar::IsShown() && Whole.Get(TEXT("DraftBar.Apply"))->IsEnabled()); Closed(); });
	Step([User = FUser{*this, Whole.Root}] { User.Shot(TEXT("31_BarInViewport"), true); }, .1f);
	Ready(Whole, TEXT("DraftBar.Cancel"));
	Step([Whole] { Whole.Click(TEXT("DraftBar.Cancel")); }, .5f);
	Step([this, Draft, Before, Closed] { TestTrue(TEXT("Cancel in the bar"), !Draft().IsActive() && !RailwayDraftBar::IsShown() && Dump() == *Before); Closed(); });
	Step(Longer, .5f);
	Ready(Whole, TEXT("DraftBar.Apply"));
	Step([Whole] { Whole.Click(TEXT("DraftBar.Apply")); }, .6f);
	Step([this, Draft, Before, Closed]
	{
		TestTrue(TEXT("Apply in the bar"), !Draft().IsActive() && !RailwayDraftBar::IsShown() && Dump() != *Before);
		TestTrue(TEXT("One undo step"), Undo() && Dump() == *Before);
		Closed();
		for (const FName Tab : {RailwayWorkspace::HeightProfileTab, RailwayWorkspace::PropertiesTab}) RailwayWorkspace::ShowPanel(Tab);
	}, .8f);

	// Split with S under the mouse, join and reverse with the commands.
	Step([Before] { *Before = Dump(); });
	Step([Tour, Id]
	{
		const auto P = Editing().Find(Id)->Track->EvaluateReferencePosition(Railway::Track::FStation(110)).Value;
		Tour->Mouse->Aim(FVector(P.X, P.Y, P.Z));
	});
	Step([Tour] { Tour->Mouse->Click(); }); // the keyboard goes to the viewport again
	Step([Tour] { Tour->Mouse->Press(EKeys::S); }, 1);
	Step([this] { TestTrue(TEXT("Two tracks, two actors, both selected"), Editing().Tracks().Num() == 2 && Actors() == 2 && URailwayEditorSubsystem::Get()->Selection().Num() == 2); });
	Step([this] { TestTrue(TEXT("The panel says that they can be joined: ") + RailwayTrackCommands::DescribeJoin().ToString(), RailwayTrackCommands::DescribeJoin().ToString().Contains(TEXT("can be joined"))); }, .5f);
	Shown(TEXT("after splitting"));
	Shot(TEXT("27_Split"));
	Step([this] { FText Error; TestTrue(TEXT("Join"), RailwayTrackCommands::Join(Error)); }, 1);
	Step([this] { TestTrue(TEXT("One track again"), Editing().Tracks().Num() == 1 && Actors() == 1); });
	Shown(TEXT("after joining"));
	Shot(TEXT("28_Joined"));
	Step([this] { FText Error; TestTrue(TEXT("Reverse"), RailwayTrackCommands::Reverse(Error)); }, 1);
	Shown(TEXT("after reversing"));
	Shot(TEXT("29_Reversed"));
	Step([this, Before]
	{
		TestTrue(TEXT("Undo all three"), Undo() && Undo() && Undo());
		TestEqual(TEXT("As before splitting"), Dump(), *Before);
	}, .5f);
	Shown(TEXT("after undo"));
	Step([this] { TestTrue(TEXT("Redo split and join"), Redo() && Redo()); }, .5f);
	Shown(TEXT("after redo"));

	// Build 006.9: another construction in a range, an own copy of it, a part with simple rails, and a joint to a neighbour.
	const FUser Values{*this, []() -> TSharedPtr<SWidget>
	{
		const auto Tab = FModuleManager::GetModuleChecked<FLevelEditorModule>("LevelEditor").GetLevelEditorTabManager()->FindExistingLiveTab(RailwayWorkspace::PropertiesTab);
		return Tab ? Tab->GetContent().ToSharedPtr() : nullptr;
	}};
	const auto Target = [] { return RailwayTrackConstruction::Find(URailwayEditorSubsystem::Get()->Selection()); };
	const auto Bare = [] { FString Text; for (const auto& V : Editing().Tracks()) FRailwayAlignmentData::StaticStruct()->ExportText(Text, &V.Data, nullptr, nullptr, PPF_None, nullptr); return Text; };
	const auto Geometry = MakeShared<FString>();
	Step([this, Tour, Geometry, Bare, Id]
	{
		RailwayWorkspace::ClosePanel(RailwayWorkspace::PropertiesTab);
		Tour->Groups.Only(TEXT("Construction")); // and room for all of its rows
		*Geometry = Bare();
		FText Error; // its bed has the form Ballast, which a transition needs
		TestTrue(TEXT("Timber: ") + Error.ToString(), Editing().SetVisual({Id}, TSoftObjectPtr<URailwayTrackVisualDefinition>(FSoftObjectPath(TEXT("/RailwaySDK/Examples/Track/Visuals/DA_SYNTH_TrackVisual_1000_Timber.DA_SYNTH_TrackVisual_1000_Timber"))), Error));
		URailwayEditorSubsystem::Get()->Select({{RailwaySelection::Track, Id.ToString()}});
		RailwayWorkspace::ShowPanel(RailwayWorkspace::PropertiesTab);
	}, .6f);
	Ready(Values, TEXT("Range.From"));
	Step([Values, Enter] { Values.Type(TEXT("Range.From"), TEXT("60")); Enter(); }, .4f);
	Ready(Values, TEXT("Range.To"));
	Step([Values, Enter] { Values.Type(TEXT("Range.To"), TEXT("130")); Enter(); }, .4f);
	Step([this, Target, Steps]
	{
		if (!TestTrue(TEXT("Range"), Target().Range && Target().Range->From == 60 && Target().Range->To == 130)) return;
		*Steps = UndoSteps();
		FText Error;
		TestTrue(TEXT("Steel in the range: ") + Error.ToString(), RailwayTrackConstruction::Assign(Target(), TSoftObjectPtr<URailwayTrackVisualDefinition>(FSoftObjectPath(TEXT("/RailwaySDK/Examples/Track/Visuals/DA_SYNTH_TrackVisual_1000_Steel.DA_SYNTH_TrackVisual_1000_Steel"))), Error));
		TestTrue(TEXT("One undo step"), UndoSteps() == *Steps + 1);
	}, 1);
	Shown(TEXT("with another construction"));
	Shot(TEXT("31_ConstructionInRange"));
	Ready(Values, TEXT("Construction.Copy"));
	Step([Values] { Values.Click(TEXT("Construction.Copy")); }, 1);
	Step([this, Target]
	{
		if (!TestTrue(TEXT("Own copy"), RailwayTrackConstruction::WhyNotEditable(Target().Only()).IsEmpty())) return;
		FText Error;
		TestTrue(TEXT("Another spacing: ") + Error.ToString(), RailwayTrackConstruction::Change(Target().Only(), [](auto& Visual, auto*, FText&) { Visual.SleeperSpacingMeters = .8; return true; }, INVTEXT("Spacing"), Error));
	}, .5f);
	Ready(Values, TEXT("Construction.Transition"));
	Step([Values, Enter] { Values.Type(TEXT("Construction.Transition"), TEXT("5")); Enter(); }, .5f);
	Step([this, Id]
	{
		const auto& Changes = Editing().Find(Id)->Stored()->VisualChanges;
		TestTrue(TEXT("Transition of 5 m"), Changes.Num() == 2 && Changes[0].BlendMeters == 5);
		FText Error;
		TestTrue(TEXT("Simple rails in a part: ") + Error.ToString(), Editing().SetVisualRange(Id, 160, 175, {}, Error));
	}, 1);
	Shown(TEXT("with four parts"));
	Shot(TEXT("32_OwnCopyAndTransition"));
	Step([this, Id, Geometry, Bare]
	{
		TestEqual(TEXT("Constructions do not change the geometry"), Bare(), *Geometry);
		FText Error;
		TestTrue(TEXT("Split where the construction changes: ") + Error.ToString(), Editing().Split(Id, 130, Error));
		TestTrue(TEXT("Connected neighbours"), Editing().Tracks().Num() == 2 && Editing().Assets()[0]->Connections.Num() == 1);
	}, 1);
	Shown(TEXT("with a joint"));
	Step([Tour] { Tour->Look(130, 15, 40, 25); }, 1);
	Shot(TEXT("33_JointOfConstructions"));

	// Save, open again, play
	Step([this, Tour]
	{
		TestEqual(TEXT("The Landscape is not changed"), ChangedLandscape(), Tour->Dirty);
		Tour->Saved = Dump();
		TestTrue(TEXT("Save"), SaveAll());
	});
	Step([this, Tour]
	{
		if (!Tour->Made.Reload(*this)) return;
		TestTrue(TEXT("Open again"), OpenRoute(Tour->Made));
		TestEqual(TEXT("Same tracks"), Dump(), Tour->Saved);
		TestTrue(TEXT("Same actors"), Actors() == 2 && Editing().ActorsAreComplete());
		TArray<FRailwayEditorIssue> Issues;
		Editing().Validate(Issues);
		for (const auto& I : Issues) if (I.Severity == ERailwayIssueSeverity::Error) AddError(I.What.ToString());
	}, 2);
	Shown(TEXT("after opening again"));
	ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(true));
	ADD_LATENT_AUTOMATION_COMMAND(FEngineWaitLatentCommand(2));
	Step([this]
	{
		// The player starts at the origin of the level, about 2 km away. From there a track is not loaded.
		UWorld* Play = GEditor->PlayWorld;
		auto* Player = Play ? Play->GetFirstPlayerController() : nullptr;
		const TActorIterator<ARailwayTrackActor> Track(Play);
		if (!Player || !Track || !Track->Render->GetAlignment()) return;
		const FVector Place = Track->GetActorTransform().TransformPosition(Railway::Track::Unreal::ToUnrealPosition(Track->Render->GetAlignment()->EvaluatePosition(Railway::Track::FStation(0)).Value));
		Player->SetViewTarget(Play->SpawnActor<ACameraActor>(Place + FVector(0, 0, 500), FRotator::ZeroRotator));
	}, 3);
	Step([this, Draft, Id]
	{
		UWorld* Play = GEditor->PlayWorld;
		if (!TestNotNull(TEXT("PIE runs"), Play)) return;
		for (TActorIterator<ARailwayTrackActor> It(Play); It; ++It) TestTrue(FString::Printf(TEXT("Changed track is shown while playing: %s, state %d, problem '%s'"), *PartsOf(Play, It->TrackId).ToString(), int32(It->Render->GetState()), *It->GetProblem()), PartsOf(Play, It->TrackId).IsWood());
		FText Error;
		TestFalse(TEXT("No change while playing"), Draft().Change(Id, [](const Railway::Track::FTrackAlignmentDesc& D) { return Railway::Edit::MoveTrack(D, {}); }, Error));
		TestFalse(TEXT("No split while playing"), Editing().Split(Id, 50, Error));
		TestFalse(TEXT("No reverse while playing"), Editing().Reverse({Id}, Error));
		Draft().Cancel();
	});
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	ADD_LATENT_AUTOMATION_COMMAND(FEngineWaitLatentCommand(1));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Tour, Draft]
	{
		if (!HasAnyErrors()) TestEqual(TEXT("Tracks after playing"), Dump(), Tour->Saved);
		Draft().Cancel();
		URailwayEditorSubsystem::Get()->CloseRoute();
		// For the package check: the saved route stays in this disposable copy.
		if (FParse::Param(FCommandLine::Get(), TEXT("RailwayKeepRoute"))) AddInfo(TEXT("Kept: ") + RailwayWizard::LevelPackage(Tour->Made.Draft));
		else Tour->Made.Clean(*this, Tour->Run.Clean);
		return true;
	}));
	return true;
}
#endif
