// Regression tests for the findings H1-H5, M1, M2 and N1-N7 of the Codex reviews of Build 007.4. All dimensions are synthetic.
#include "RailwayTurnoutEditingTestTools.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "AssetRegistry/AssetRegistryModule.h"
#include "Components/SceneComponent.h"
#include "Engine/DirectionalLight.h"
#include "RailwayTurnoutPlanSeal.h"
#if PLATFORM_UNIX
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace RailwayTurnoutFindingTest
{
using namespace RailwayTurnoutEditingTest;
using namespace Railway::Track;

/** Something that has nothing to do with tracks. */
struct FLight
{
	ADirectionalLight* Actor;
	explicit FLight(UWorld* World)
	{
		FActorSpawnParameters Args;
		Args.ObjectFlags |= RF_Transactional;
		Actor = World->SpawnActor<ADirectionalLight>(Args);
		Actor->GetRootComponent()->SetMobility(EComponentMobility::Movable);
	}
	void Move(double X) const
	{
		const FScopedTransaction Transaction(INVTEXT("Move light"));
		Actor->Modify();
		Actor->GetRootComponent()->Modify();
		Actor->SetActorLocation(FVector(X, 0, 0));
	}
	double X() const { return Actor->GetActorLocation().X; }
};

/** Everything about the track actors of a level, with their identity. */
inline TArray<FString> ActorsOf(UWorld* World)
{
	TArray<FString> Out;
	for (TActorIterator<ARailwayTrackActor> It(World); It; ++It)
		Out.Add(FString::Printf(TEXT("%p %s '%s' %s parent %s at %s"), *It, *It->TrackId.ToString(), *It->GetActorLabel(), *It->Geometry.ToString(), *GetNameSafe(It->GetAttachParentActor()), *It->GetActorTransform().ToString()));
	Out.Sort();
	return Out;
}

inline FTrackAlignmentDesc DescOf(FName Id)
{
	FTrackAlignmentDesc D;
	TArray<FText> E;
	Unreal::ToDesc(Editing().Find(Id)->Data, D, E);
	return D;
}
inline bool Apply(FName Id, const FTrackAlignmentDesc& New, FText& E)
{
	const double L = Editing().Find(Id)->Track->GetHorizontalLength();
	return Editing().Apply({{Id, Editing().Find(Id)->Data, New, {{0, L, 0, Railway::Edit::LengthOf(New)}}}}, INVTEXT("Change"), E);
}
/** Lets the spawning of the given actors fail in the way the engine knows: an actor that is destroyed while it is made. */
struct FFailingSpawn
{
	UWorld* World;
	FDelegateHandle Handle;
	int32 Count = 0;
	FFailingSpawn(UWorld* InWorld, int32 From, int32 To = MAX_int32) : World(InWorld)
	{
		Handle = World->AddOnActorPreSpawnInitialization(FOnActorSpawned::FDelegate::CreateLambda([this, From, To](AActor* Actor)
		{
			if (!Actor->IsA<ARailwayTrackActor>()) return;
			++Count;
			if (Count >= From && Count <= To) World->DestroyActor(Actor);
		}));
	}
	~FFailingSpawn() { World->RemoveOnActorPreSpawnInitialization(Handle); }
};
/** Gives the route of the test a package with a file, like a route that was saved. */
struct FSavedRoute
{
	URailwayRouteDefinition* Route;
	FString Name;
	UObject* Outer;
	FSavedRoute(FSetup& S, const FFiles& Files) : Route(S.Bench.Test.Route.Get()), Name(Route->GetName()), Outer(Route->GetOuter())
	{
		Route->Rename(TEXT("Route"), CreatePackage(*(Files.Mount + TEXT("Route"))), REN_DontCreateRedirectors | REN_NonTransactional);
		// The editor may look at this file at any time, and it is no package.
		S.Test.AddExpectedMessagePlain(TEXT("Package is unloadable"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, -1);
		// Without the file it would be a route that was never saved, and the test would prove nothing.
		const FString File = Files.File(TEXT("Route"));
		for (int32 I = 0; I < 50 && !FPackageName::DoesPackageExist(Files.Mount + TEXT("Route")); ++I)
			if (!FFileHelper::SaveStringToFile(TEXT("stands for the saved route"), *File)) FPlatformProcess::Sleep(0.05f);
		S.Test.TestTrue(TEXT("The route has a file"), FPackageName::DoesPackageExist(Files.Mount + TEXT("Route")));
		S.A->Route = S.B->Route = Route;
		S.Changed();
		Route->GetPackage()->SetDirtyFlag(false); // renaming it was no change of the user
	}
	~FSavedRoute() { Route->Rename(*Name, Outer, REN_DontCreateRedirectors | REN_NonTransactional); }
};
/** New track beside everything else. */
inline FRailwayTrackCommit NewTrack(FAutomationTestBase& Test)
{
	FRailwayTrackCommit Commit;
	FHand Hand{Test};
	Hand.Click(300, 300);
	Hand.Lay.SetTarget(FVector2D(400, 300));
	Commit.Lines.Add({NAME_None, Hand.Lay.Preview().Parts[0], 0});
	Commit.Gauge = {1, 1.065, 0.014};
	Hand.Lay.Cancel();
	return Commit;
}
}

/** H1: the engine can carry out several steps before a refused one is taken back. */
IMPLEMENT_COMPLEX_AUTOMATION_TEST(FRailwayFindingStackedTest, "Railway.Editor.TurnoutFindings.H1Stacked", RailwayTrackTest::TestFlags)
void FRailwayFindingStackedTest::GetTests(TArray<FString>& Names, TArray<FString>& Commands) const
{
	Names = {TEXT("UndoThenOther"), TEXT("TwoUndos"), TEXT("RedoThenOther"), TEXT("TwoRedos"), TEXT("UndoRedo"), TEXT("ThreeUndos"), TEXT("ThenNewStep"), TEXT("ThenUndoWithoutRedo")};
	for (int32 I = 0; I < Names.Num(); ++I) Commands.Add(FString::FromInt(I));
}
bool FRailwayFindingStackedTest::RunTest(const FString& Command)
{
	using namespace RailwayTurnoutFindingTest;
	AddExpectedMessagePlain(TEXT("This step cannot be"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, -1);
	const int32 Case = FCString::Atoi(*Command);
	FText Error;
	FSetup S(*this);
	const FName Main = S.Line(*S.A, {0, 0}, 0, 0, {100});
	S.Changed();
	Editing().RestoreActors(Error);
	const FLight Light(S.Bench.Test.World);
	auto Place = MakePlace(0);
	Place.PositionMeters = {500, 500};
	const auto Turnout = Make(*this, *S.Definition, ERailwayTurnoutHand::Right, Place);
	const auto AddOutside = [&] { S.A->Turnouts.Add(Turnout); S.Changed(); };
	const auto Split = [&](double At) { TestTrue(TEXT("Split: ") + Error.ToString(), Editing().Split(Main, At, Error)); };

	TArray<TFunction<void()>> Steps;
	bool bLightToo = true;
	switch (Case)
	{
	case 0: Light.Move(100); Split(50); AddOutside(); Steps = {[] { Undo(); }, [] { Undo(); }}; break;
	case 1: Split(50); Split(20); AddOutside(); Steps = {[] { Undo(); }, [] { Undo(); }}; break;
	case 2: Split(50); Light.Move(100); Undo(); Undo(); AddOutside(); Steps = {[] { Redo(); }, [] { Redo(); }}; break;
	case 3: Split(50); Split(20); Undo(); Undo(); AddOutside(); Steps = {[] { Redo(); }, [] { Redo(); }}; break;
	case 4: Split(50); AddOutside(); Steps = {[] { Undo(); }, [] { Redo(); }}; break;
	case 5: Light.Move(100); Split(50); Light.Move(200); Split(20); AddOutside(); Steps = {[] { Undo(); }, [] { Undo(); }, [] { Undo(); }}; break;
	case 6: Split(50); AddOutside(); Steps = {[] { Undo(); }, [&] { Light.Move(300); }}; bLightToo = false; break;
	default: Light.Move(100); Split(50); AddOutside(); Steps = {[] { Undo(); }, [] { GEditor->UndoTransaction(false); }}; bLightToo = false; break;
	}
	const auto Before = S.All();
	const auto Actors = ActorsOf(S.Bench.Test.World);
	const int32 Done = UndoSteps(), Length = GEditor->Trans->GetQueueLength();
	const double X = Light.X();
	for (const auto& Step : Steps) Step();
	FText Why;
	TestFalse(TEXT("Nothing can be changed in between"), Editing().CanEdit(Why));
	FTSTicker::GetCoreTicker().Tick(0);
	TestTrue(TEXT("Every value is back"), S.All() == Before);
	TestTrue(TEXT("The turnout too"), S.A->FindTurnout(Turnout.TurnoutId) != nullptr);
	TestTrue(TEXT("Every track has its actor"), Editing().ActorsAreComplete());
	TestTrue(TEXT("It goes on: ") + Why.ToString(), Editing().CanEdit(Why));
	if (bLightToo)
	{
		TestEqual(TEXT("The light too"), Light.X(), X);
		TestTrue(TEXT("The same actors"), ActorsOf(S.Bench.Test.World) == Actors);
		TestTrue(TEXT("The history too"), UndoSteps() == Done && GEditor->Trans->GetQueueLength() == Length);
	}
	return true;
}

/** H1: the steps of a route stay in the history when another route of the level is opened. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayFindingOtherRouteTest, "Railway.Editor.TurnoutFindings.H1OtherRoute", RailwayTrackTest::TestFlags)
bool FRailwayFindingOtherRouteTest::RunTest(const FString&)
{
	using namespace RailwayTurnoutFindingTest;
	AddExpectedMessagePlain(TEXT("This step cannot be"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, -1);
	FText Error;
	FSetup S(*this);
	const FName Main = S.Line(*S.A, {0, 0}, 0, 0, {100});
	S.Changed();
	Editing().RestoreActors(Error);
	TestTrue(TEXT("Split"), Editing().Split(Main, 50, Error));
	// The joint of a turnout in the other asset needs the end of the second half.
	auto R = S.Request(NAME_None, 0);
	const FName Half = S.A->Tracks[1].Data.SegmentId;
	const auto End = Editing().LookAt({Half, EEnd::End})->Leaving();
	auto Place = MakePlace(0);
	Place.PositionMeters = {End.Position.X, End.Position.Y};
	Place.HeadingRadians = End.Heading;
	Place.ElevationMeters = End.Elevation;
	const auto Turnout = Make(*this, *S.Definition, ERailwayTurnoutHand::Right, Place);
	S.B->Turnouts.Add(Turnout);
	S.B->TurnoutConnections.Add({FGuid::NewGuid(), {Turnout.TurnoutId, Toe}, Half, EEnd::End, {}});
	S.Changed();
	TestFalse(TEXT("The joint is valid"), HasTrackIssue(TEXT("Turnout.Connection")));
	const auto Before = S.All();

	const TStrongObjectPtr<URailwayRouteDefinition> Other(DuplicateObject(S.Bench.Test.Route.Get(), GetTransientPackage()));
	Other->DefinitionId = TEXT("OtherRoute");
	TestTrue(TEXT("Another route"), URailwayEditorSubsystem::Get()->OpenRoute(Other.Get(), Error));
	TestTrue(TEXT("Without tracks"), Editing().Assets().IsEmpty());
	Undo();
	FTSTicker::GetCoreTicker().Tick(0);
	TestTrue(TEXT("The route that is not open keeps its joint"), S.All() == Before);
	TestTrue(TEXT("Back"), URailwayEditorSubsystem::Get()->OpenRoute(S.Bench.Test.Route.Get(), Error));
	TestFalse(TEXT("Still valid"), HasTrackIssue(TEXT("Turnout.Connection")));
	return true;
}

/** H2: a joint that is damaged already must not get worse. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayFindingWorseTest, "Railway.Editor.TurnoutFindings.H2Worse", RailwayTrackTest::TestFlags)
bool FRailwayFindingWorseTest::RunTest(const FString&)
{
	using namespace RailwayTurnoutFindingTest;
	FText Error;
	FSetup S(*this);
	const FName Main = S.Line(*S.A, {0, 0}, 0, 0, {100}), Alone = S.Line(*S.A, {0, 50}, 0, 0, {100});
	S.Changed();
	Editing().RestoreActors(Error);
	const FName T = S.Insert(TEXT("Insert"), S.Request(Main, 40));
	S.A->FindTrack(Main)->Data.StartPositionMeters.X -= 2e-6; // from outside: 2 micrometres at Toe
	S.Changed();
	TestTrue(TEXT("Damaged"), HasTrackIssue(TEXT("Turnout.Connection")));

	const auto Moved = [&](double X, double Y = 0, double Z = 0) { auto D = DescOf(Main); D.StartPosition.X += X; D.StartPosition.Y += Y; for (auto& P : D.Profile) P.Elevation += Z; return D; };
	S.Refused(TEXT("A metre away"), [&](FText& E) { return Apply(Main, Moved(-1), E); }, TEXT("connect"));
	S.Refused(TEXT("Through the turnout"), [&](FText& E) { return Apply(Main, Moved(1), E); }, TEXT("connect"));
	S.Refused(TEXT("To the side"), [&](FText& E) { return Apply(Main, Moved(0, 0.01), E); }, TEXT("connect"));
	S.Refused(TEXT("Higher"), [&](FText& E) { return Apply(Main, Moved(0, 0, 0.01), E); }, TEXT("connect"));
	// Other work goes on, also at the free end of the same track.
	const auto Works = [&](const TCHAR* What, TFunctionRef<bool(FText&)> Change)
	{
		const auto Before = S.All();
		FText Why;
		const bool bDone = Change(Why);
		TestTrue(FString(What) + TEXT(": ") + Why.ToString(), bDone);
		if (bDone) Undo();
		Editing().SettleHistory();
		TestTrue(FString(What) + TEXT(": undone"), S.All() == Before);
	};
	Works(TEXT("Free end"), [&](FText& E)
	{
		auto D = DescOf(Main);
		D.Horizontal[0].Length += 5;
		D.StartPosition.X -= 5;
		D.Profile.back().Station += 5;
		D.Cant.back().Station += 5;
		return Apply(Main, D, E);
	});
	Works(TEXT("Split"), [&](FText& E) { return Editing().Split(Main, 10, E); });
	Works(TEXT("Reverse"), [&](FText& E) { return Editing().Reverse({Main}, E); });
	Works(TEXT("Another track"), [&](FText& E) { return Editing().Split(Alone, 10, E); });
	Works(TEXT("Another turnout"), [&](FText& E) { return Editing().InsertTurnout(Editing().PlanInsertTurnout(S.Request(Alone, 30)), E); });
	Works(TEXT("Repair"), [&](FText& E) { return Apply(Main, Moved(2e-6), E); });
	TestTrue(TEXT("Repaired"), Apply(Main, Moved(2e-6), Error));
	S.Clean(TEXT("Repaired"));

	// A neighbour whose data cannot be read: the healthy end stays where it will be needed again.
	const FName Second = S.At(T, Through)->Partner.Track;
	FName Third;
	TestTrue(TEXT("Split"), Editing().Split(Second, 20, Error, &Third));
	const auto Good = S.A->FindTrack(Third)->Data;
	S.A->FindTrack(Third)->Data.HorizontalElements[0].LengthMeters = -1;
	S.Changed();
	S.Refused(TEXT("Away from a damaged track"), [&](FText& E)
	{
		auto D = DescOf(Second);
		D.Horizontal[0].Length += 1;
		D.Profile.back().Station += 1;
		D.Cant.back().Station += 1;
		return Apply(Second, D, E);
	}, TEXT("connect"));
	S.A->FindTrack(Third)->Data = Good;
	S.Changed();
	S.Clean(TEXT("Third"));
	return true;
}

/** H2: what was broken before an earlier step does not excuse a later one. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayFindingHistoryDamageTest, "Railway.Editor.TurnoutFindings.H2History", RailwayTrackTest::TestFlags)
bool FRailwayFindingHistoryDamageTest::RunTest(const FString&)
{
	using namespace RailwayTurnoutFindingTest;
	AddExpectedMessagePlain(TEXT("This step cannot be"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, -1);
	FText Error;
	FSetup S(*this);
	const FName Main = S.Line(*S.A, {0, 0}, 0, 0, {100}), Alone = S.Line(*S.A, {0, 50}, 0, 0, {100});
	S.Changed();
	Editing().RestoreActors(Error);
	S.Insert(TEXT("Insert"), S.Request(Main, 40));
	auto& X = S.A->FindTrack(Main)->Data.StartPositionMeters.X;
	X -= 0.5;
	S.Changed();
	// A step while the joint is torn: the editor notes the damage.
	TestTrue(TEXT("Name"), Editing().SetName({RailwaySelection::Track, Alone.ToString()}, INVTEXT("Alone"), Error) && Undo() && Redo());
	Editing().SettleHistory();
	{
		const FScopedTransaction Transaction(INVTEXT("Repair"));
		S.A->Modify();
		S.A->FindTrack(Main)->Data.StartPositionMeters.X += 0.5;
		S.A->MarkChanged();
	}
	S.Clean(TEXT("Repaired"));
	// The step does not fit any more, and undoing it would tear the joint again.
	S.A->FindTrack(Alone)->DisplayName = INVTEXT("Changed outside");
	S.Changed();
	const auto Before = S.All();
	Undo();
	Editing().SettleHistory();
	TestTrue(TEXT("The joint is not torn again"), S.All() == Before && !HasTrackIssue(TEXT("Turnout.Connection")));
	return true;
}

/** H3: a plan belongs to its route and is carried out as it was made. */
IMPLEMENT_COMPLEX_AUTOMATION_TEST(FRailwayFindingPlanTest, "Railway.Editor.TurnoutFindings.H3Plan", RailwayTrackTest::TestFlags)
void FRailwayFindingPlanTest::GetTests(TArray<FString>& Names, TArray<FString>& Commands) const
{
	Names = {TEXT("OtherRoute"), TEXT("LostRests"), TEXT("LostBase"), TEXT("Edited")};
	for (int32 I = 0; I < Names.Num(); ++I) Commands.Add(FString::FromInt(I));
}
bool FRailwayFindingPlanTest::RunTest(const FString& Command)
{
	using namespace RailwayTurnoutFindingTest;
	const int32 Case = FCString::Atoi(*Command);
	FText Error;
	FSetup S(*this);
	const FName Main = S.Line(*S.A, {0, 0}, 0, 0, {100});
	S.Changed();
	Editing().RestoreActors(Error);
	const auto OnTrack = Editing().PlanInsertTurnout(S.Request(Main, 40));
	auto R = S.Request(NAME_None, 0);
	R.Place = MakePlace(0);
	const auto Free = Editing().PlanInsertTurnout(R);
	TestTrue(TEXT("Possible"), OnTrack.IsValid() && Free.IsValid());
	if (Case == 0)
	{
		// Another route in the same level, with a copy of the same track.
		const TStrongObjectPtr<URailwayRouteDefinition> Other(DuplicateObject(S.Bench.Test.Route.Get(), GetTransientPackage()));
		Other->DefinitionId = TEXT("OtherRoute");
		FActorSpawnParameters Args;
		Args.ObjectFlags |= RF_Transactional;
		auto* Anchor = S.Bench.Test.World->SpawnActor<ARailwayRouteAnchor>(FVector::ZeroVector, FRotator::ZeroRotator, Args);
		Anchor->Route = Other.Get();
		const TStrongObjectPtr<URailwayTrackGeometryDefinition> Copy(MakeAsset(Other.Get()));
		Copy->Tracks = S.A->Tracks;
		Copy->MarkChanged();
		TestTrue(TEXT("Another route"), URailwayEditorSubsystem::Get()->OpenRoute(Other.Get(), Error));
		Editing().RestoreActors(Error);
		FText Why;
		TestTrue(TEXT("It can be changed: ") + Why.ToString(), Editing().CanEdit(Why) && Editing().Find(Main));
		const auto Before = Describe(*Copy);
		for (const auto* Plan : {&Free, &OnTrack})
		{
			const int32 Steps = UndoSteps();
			FText Reason;
			TestFalse(TEXT("A plan of another route"), Editing().InsertTurnout(*Plan, Reason));
			TestTrue(TEXT("Nothing changed: ") + Reason.ToString(), Reason.ToString().Contains(TEXT("route")) && Describe(*Copy) == Before && UndoSteps() == Steps);
		}
		for (TActorIterator<ARailwayTrackActor> It(S.Bench.Test.World); It; ++It)
			if (It->Geometry.Get() == Copy.Get()) S.Bench.Test.World->DestroyActor(*It);
		TestTrue(TEXT("Back"), URailwayEditorSubsystem::Get()->OpenRoute(S.Bench.Test.Route.Get(), Error));
		S.Step(TEXT("In its own route"), [&](FText& E) { return Editing().InsertTurnout(OnTrack, E); });
		return true;
	}
	const auto Changed = [&](const TCHAR* What, const FRailwayTurnoutInsertPlan& From, TFunctionRef<void(FRailwayTurnoutInsertPlan&)> Change)
	{
		auto Plan = From;
		Change(Plan);
		S.Refused(What, [&](FText& E) { return Editing().InsertTurnout(Plan, E); }, TEXT("plan"));
	};
	if (Case == 1) Changed(TEXT("Without the rests"), OnTrack, [](auto& P) { P.Rests.Reset(); P.EndAtFrom.Reset(); P.EndAtTo.Reset(); });
	else if (Case == 2) Changed(TEXT("Without the base"), OnTrack, [](auto& P) { P.Base.Reset(); });
	else
	{
		Changed(TEXT("Station messages"), OnTrack, [](auto& P) { P.Moved.Reset(); });
		Changed(TEXT("Track"), OnTrack, [](auto& P) { P.Request.Track = NAME_None; });
		Changed(TEXT("Place at an end"), OnTrack, [](auto& P) { P.bAtEnd = true; });
		Changed(TEXT("Name"), Free, [](auto& P) { P.Turnout.DisplayName = INVTEXT("Another name"); });
		Changed(TEXT("Joint"), OnTrack, [](auto& P) { P.Joints[0] = FRailwayJoint{FGuid::NewGuid(), {}}; });
		Changed(TEXT("Path with the ID of a track"), Free, [&](auto& P) { P.Turnout.Paths[0].Data.SegmentId = Main; });
		auto Copy = OnTrack;
		S.Step(TEXT("An unchanged copy"), [&](FText& E) { return Editing().InsertTurnout(Copy, E); });
	}
	return true;
}

/** H4: a geometry file that nobody can read, anywhere in the project. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayFindingUnreadableTest, "Railway.Editor.TurnoutFindings.H4Unreadable", RailwayTrackTest::TestFlags)
bool FRailwayFindingUnreadableTest::RunTest(const FString&)
{
	using namespace RailwayTurnoutFindingTest;
	for (const TCHAR* Part : {TEXT("RailwayTurnoutFiles"), TEXT("Failed to load"), TEXT("cannot resolve")})
		for (const auto Level : {ELogVerbosity::Error, ELogVerbosity::Warning}) AddExpectedMessagePlain(Part, Level, EAutomationExpectedMessageFlags::Contains, -1);
	FText Error;
	FSetup S(*this);
	FFiles Files(*this), Elsewhere(*this);
	const FName Main = S.Line(*S.A, {0, 0}, 0, 0, {100});
	const FSavedRoute Saved(S, Files);
	Editing().RestoreActors(Error);
	FText Why;
	TestTrue(TEXT("Usable: ") + Why.ToString(), Editing().CanEdit(Why));
	// An own message must not look like one of the expected messages of the engine.
	const auto Check = [this](const FString& What, bool bOk, const FText& Reason = {})
	{
		if (!bOk) AddError(FString::Printf(TEXT("%s (%s)"), *What, *Reason.ToString().Replace(TEXT("RailwayTurnoutFiles"), TEXT("Files"))));
	};
	// The asset registry looks at new files by itself and may hold one for a moment.
	const auto Remove = [&](const FString& File)
	{
		for (int32 I = 0; I < 100 && IFileManager::Get().FileExists(*File); ++I)
			if (!IFileManager::Get().Delete(*File, false, false, true)) FPlatformProcess::Sleep(0.05f);
		Check(TEXT("The file could be deleted"), !IFileManager::Get().FileExists(*File));
	};
	const auto Blocked = [&](const FString& What, const FString& File, const TCHAR* Name)
	{
		// No entry in the registry, no package in memory and no actor: as after a restart of the editor.
		Check(What + TEXT(": the file was written"), FFileHelper::SaveStringToFile(TEXT("no package"), *File));
		const auto Before = S.All();
		Editing().Reread();
		FText Reason;
		const bool bBlocked = !Editing().CanEdit(Reason);
		Check(What + TEXT(" blocks"), bBlocked && Reason.ToString().Contains(Name), Reason);
		FText Refusal;
		const bool bDone = Editing().Split(Main, 50, Refusal);
		Check(What + TEXT(": no change"), !bDone && S.All() == Before, Refusal);
		if (bDone) Undo();
		Editing().SettleHistory();
		Check(What + TEXT(": named by the validation"), HasTrackIssue(TEXT("Track.Unreadable")));
		Remove(File);
		Editing().Reread();
		Reason = {};
		Check(What + TEXT(" is gone"), Editing().CanEdit(Reason), Reason);
	};
	Blocked(TEXT("Beside the route"), Files.File(TEXT("Beside")), TEXT("Beside"));
	Blocked(TEXT("In a folder below"), Files.File(TEXT("Geometry/Turnouts")), TEXT("Geometry/Turnouts"));
	Blocked(TEXT("Deeper"), Files.File(TEXT("Geometry/A/B/Deep")), TEXT("Geometry/A/B/Deep"));
	Blocked(TEXT("In another content folder"), Elsewhere.File(TEXT("Sub/Other")), TEXT("Sub/Other"));

	{
		const double From = FPlatformTime::Seconds();
		for (int32 I = 0; I < 20; ++I)
		{
			Editing().Reread();
			Editing().CanEdit(Why);
		}
		AddInfo(FString::Printf(TEXT("SCALE searching all content folders: %.2f ms"), (FPlatformTime::Seconds() - From) * 1000 / 20));
	}
	// A file that can be read but is not known yet is no damage, and its tracks are found.
	{
		const TStrongObjectPtr<UPackage> Package(CreatePackage(*FString::Printf(TEXT("/Temp/RailwayTurnoutFiles/%s"), *FGuid::NewGuid().ToString())));
		auto* Asset = NewObject<URailwayTrackGeometryDefinition>(Package.Get(), TEXT("Late"), RF_Public | RF_Standalone | RF_Transactional);
		Asset->DefinitionId = TEXT("Late");
		Asset->DisplayName = INVTEXT("Synthetic tracks");
		Asset->Route = TSoftObjectPtr<URailwayRouteDefinition>(FSoftObjectPath(TEXT("/Game/RailwaySchemaFixture/Route.Route")));
		TestTrue(TEXT("Saved"), Files.Save(Asset, TEXT("Geometry/Late")));
		Asset->ClearFlags(RF_Standalone);
		Editing().Reread();
		Why = {};
		Check(TEXT("A readable file does not block"), Editing().CanEdit(Why), Why);
		// Every change searches all files, so the time for many of them matters.
		const FString Late = Files.File(TEXT("Geometry/Late"));
		TArray<FString> Many;
		for (int32 I = 0; I < 3000; ++I) Many.Add(Files.File(*FString::Printf(TEXT("Many/%d/File%d"), I / 100, I)));
		for (const FString& File : Many) IFileManager::Get().Copy(*File, *Late);
		const double First = FPlatformTime::Seconds();
		Editing().Reread();
		Editing().CanEdit(Why);
		const double From = FPlatformTime::Seconds();
		for (int32 I = 0; I < 5; ++I)
		{
			Editing().Reread();
			Editing().CanEdit(Why);
		}
		AddInfo(FString::Printf(TEXT("SCALE searching 3000 more files: first %.0f ms, then %.1f ms"), (From - First) * 1000, (FPlatformTime::Seconds() - From) * 1000 / 5));
	}
	return true;
}

/** H5: a change that fails while the actors are made leaves the level and the assets as they were. */
IMPLEMENT_COMPLEX_AUTOMATION_TEST(FRailwayFindingActorsTest, "Railway.Editor.TurnoutFindings.H5Actors", RailwayTrackTest::TestFlags)
void FRailwayFindingActorsTest::GetTests(TArray<FString>& Names, TArray<FString>& Commands) const
{
	Names = {TEXT("SecondSpawn"), TEXT("AllSpawns"), TEXT("Surplus"), TEXT("Attachment"), TEXT("ShowMissing"), TEXT("NewAsset"), TEXT("ExternalActors")};
	for (int32 I = 0; I < Names.Num(); ++I) Commands.Add(FString::FromInt(I));
}
bool FRailwayFindingActorsTest::RunTest(const FString& Command)
{
	using namespace RailwayTurnoutFindingTest;
	const int32 Case = FCString::Atoi(*Command);
	FText Error;
	FSetup S(*this);
	UWorld* World = S.Bench.Test.World;
	if (Case == 6) World->PersistentLevel->ConvertAllActorsToPackaging(true);
	const FName Main = S.Line(*S.A, {0, 0}, 0, 0, {100}), Missing = S.Line(*S.A, {0, 50}, 0, 0, {100});
	S.Changed();
	Editing().RestoreActors(Error);
	const auto ActorOf = [&](FName Id) -> ARailwayTrackActor* { for (TActorIterator<ARailwayTrackActor> It(World); It; ++It) if (It->TrackId == Id) return *It; return nullptr; };
	if (Case == 5)
	{
		// A route without any asset for tracks.
		S.A->Route.Reset();
		S.B->Route.Reset();
		S.Changed();
		TestTrue(TEXT("No asset"), Editing().Assets().IsEmpty());
	}
	else if (Case == 2)
	{
		auto* Surplus = World->SpawnActor<ARailwayTrackActor>();
		Surplus->SetFlags(RF_Transactional);
		Surplus->Geometry = S.A.Get();
		Surplus->TrackId = TEXT("Gone");
		Surplus->SetActorLabel(TEXT("Surplus actor"));
	}
	else if (Case == 3)
	{
		ActorOf(Main)->DetachFromActor(FDetachmentTransformRules::KeepWorldTransform);
		ActorOf(Main)->SetActorLocation(FVector(100, 200, 300));
		ActorOf(Main)->SetActorLabel(TEXT("Named by hand"));
	}
	else World->DestroyActor(ActorOf(Missing));

	TArray<UPackage*> Packages{World->GetPackage(), S.A->GetPackage()};
	for (TActorIterator<ARailwayTrackActor> It(World); It; ++It) Packages.AddUnique(It->GetPackage());
	for (auto* Package : Packages) Package->SetDirtyFlag(false);
	TSet<UPackage*> DirtyBefore;
	for (TObjectIterator<UPackage> It; It; ++It) if (It->IsDirty()) DirtyBefore.Add(*It);
	const auto Actors = ActorsOf(World);
	const int32 Steps = UndoSteps(), Length = GEditor->Trans->GetQueueLength();
	const auto Before = S.All();
	const auto Listing = [&] { int32 N = 0; for (const AActor* A : World->PersistentLevel->Actors) N += A != nullptr; return N; };
	const int32 Listed = Listing();

	FRailwayTrackCommit Commit;
	if (Case == 5)
	{
		Commit = NewTrack(*this);
	}
	{
		const FFailingSpawn Failing(World, Case == 0 || Case == 6 ? 2 : 1);
		FText Why;
		const bool bDone = Case == 4 ? Editing().RestoreActors(Why) : Case == 5 ? Editing().Commit(Commit, Why) : Editing().Split(Main, 50, Why);
		TestTrue(TEXT("Refused: ") + Why.ToString(), !bDone && Why.ToString().Contains(TEXT("could not be added")));
		TestTrue(TEXT("The actors were reached"), Failing.Count > 0);
	}
	TestTrue(TEXT("Every value is back"), S.All() == Before);
	const auto Now = ActorsOf(World);
	TestTrue(TEXT("The same actors, with their names and places"), Now == Actors);
	if (Now != Actors)
	{
		for (const auto& A : Actors) AddInfo(TEXT("before ") + A);
		for (const auto& A : Now) AddInfo(TEXT("now ") + A);
	}
	TestEqual(TEXT("The list of the level"), Listing(), Listed);
	TestTrue(TEXT("The history"), UndoSteps() == Steps && GEditor->Trans->GetQueueLength() == Length);
	for (TObjectIterator<UPackage> It; It; ++It)
		if (It->IsDirty() && !DirtyBefore.Contains(*It)) AddError(TEXT("Modified now: ") + It->GetName());
	if (Case == 5)
	{
		Editing().Reread();
		TestTrue(TEXT("No empty asset stays"), Editing().Assets().IsEmpty());
		TestTrue(TEXT("The same commit works later: ") + Error.ToString(), Editing().Commit(Commit, Error) && Editing().Assets().Num() == 1);
		return true;
	}
	// Without the fault the same change works, with undo and redo.
	TestTrue(TEXT("Shown: ") + Error.ToString(), Editing().RestoreActors(Error));
	S.Step(TEXT("Afterwards"), [&](FText& E) { return Editing().Split(Main, 50, E); });
	return true;
}

/** H5: a refused first track leaves no asset beside a saved route, and a later one works. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayFindingSavedRouteTest, "Railway.Editor.TurnoutFindings.H5SavedRoute", RailwayTrackTest::TestFlags)
bool FRailwayFindingSavedRouteTest::RunTest(const FString&)
{
	using namespace RailwayTurnoutFindingTest;
	FText Error;
	FSetup S(*this);
	FFiles Files(*this);
	const FSavedRoute Saved(S, Files);
	S.A->Route.Reset();
	S.B->Route.Reset();
	S.Changed();
	auto Commit = NewTrack(*this);
	auto& Registry = IAssetRegistry::GetChecked();
	const auto InFolder = [&]
	{
		TArray<FAssetData> Found;
		Registry.GetAssetsByClass(URailwayTrackGeometryDefinition::StaticClass()->GetClassPathName(), Found);
		Found.RemoveAll([&Files](const auto& A) { return !A.PackageName.ToString().StartsWith(Files.Mount); });
		return Found;
	};
	{
		const FFailingSpawn Failing(S.Bench.Test.World, 1);
		TestFalse(TEXT("Refused"), Editing().Commit(Commit, Error));
	}
	TestTrue(TEXT("No asset"), InFolder().IsEmpty() && Editing().Assets().IsEmpty());
	for (TObjectIterator<UPackage> It; It; ++It)
		if (It->IsDirty() && It->GetName().StartsWith(Files.Mount)) AddError(TEXT("Modified now: ") + FPackageName::GetShortName(It->GetName()));
	TestTrue(TEXT("The same commit works later"), Editing().Commit(Commit, Error));
	const auto Found = InFolder();
	if (TestTrue(TEXT("Exactly one asset, known to the editor and not saved yet"), Found.Num() == 1 && Editing().Assets().Num() == 1))
	{
		auto* Asset = Found[0].GetAsset();
		TestTrue(TEXT("It can be saved"), Asset == Editing().Assets()[0].Get() && Asset->GetPackage()->IsDirty() && Asset->HasAllFlags(RF_Public | RF_Standalone | RF_Transactional));
		TestTrue(TEXT("Undo and redo"), Undo() && Editing().Tracks().IsEmpty() && Redo() && Editing().Tracks().Num() == 1);
		Asset->ClearFlags(RF_Standalone);
		Asset->GetPackage()->SetDirtyFlag(false);
		FAssetRegistryModule::AssetDeleted(Asset);
	}
	return true;
}

/** N1: the engine cannot cancel a part of a step. Inside of a step of somebody else every change is refused before it begins, and that step goes on. */
IMPLEMENT_COMPLEX_AUTOMATION_TEST(FRailwayFindingNestedTest, "Railway.Editor.TurnoutFindings.N1Nested", RailwayTrackTest::TestFlags)
void FRailwayFindingNestedTest::GetTests(TArray<FString>& Names, TArray<FString>& Commands) const
{
	Names = {TEXT("EarlyFailure"), TEXT("SecondSpawn"), TEXT("ShowMissing"), TEXT("EveryCommand")};
	for (int32 I = 0; I < Names.Num(); ++I) Commands.Add(FString::FromInt(I));
}
bool FRailwayFindingNestedTest::RunTest(const FString& Command)
{
	using namespace RailwayTurnoutFindingTest;
	const int32 Case = FCString::Atoi(*Command);
	FText Error;
	FSetup S(*this);
	UWorld* World = S.Bench.Test.World;
	const FName Main = S.Line(*S.A, {0, 0}, 0, 0, {100}), Missing = S.Line(*S.A, {0, 50}, 0, 0, {100}), Next = S.Line(*S.A, {100, 0}, 0, 0, {100});
	S.Changed();
	Editing().RestoreActors(Error);
	const FName T = S.Insert(TEXT("Insert"), S.Request(Next, 40));
	for (TActorIterator<ARailwayTrackActor> It(World); It; ++It)
		if (It->TrackId == Missing) World->DestroyActor(*It);
	const FLight Light(World);
	auto Plan = Editing().PlanInsertTurnout(S.Request(Main, 40));
	Plan.Turnout.Paths[0].Data.HorizontalElements[0].LengthMeters = -1; // fails after writing
	FRailwayTurnoutPlanSeal::Set(Plan);
	const auto Before = S.All();
	const auto Actors = ActorsOf(World);
	TSet<UPackage*> Dirty;
	for (TObjectIterator<UPackage> It; It; ++It)
		if (It->IsDirty()) Dirty.Add(*It);
	const int32 Steps = UndoSteps();
	const auto Same = [&](const TCHAR* When)
	{
		TestTrue(FString(When) + TEXT(": every value is as before"), S.All() == Before);
		TestTrue(FString(When) + TEXT(": the same actors, and the missing one is still missing"), ActorsOf(World) == Actors);
	};
	const auto Refused = [&](const TCHAR* What, TFunctionRef<bool(FText&)> Change)
	{
		FText Why;
		TestFalse(FString(What) + TEXT(" is refused"), Change(Why));
		TestTrue(FString(What) + TEXT(" says why: ") + Why.ToString(), Why.ToString().Contains(TEXT("another step")));
		Same(What);
		TestTrue(FString(What) + TEXT(": the other step is still open"), GEditor->IsTransactionActive() && GUndo);
	};
	{
		const FScopedTransaction Outer(INVTEXT("Somebody else"));
		Light.Move(100);
		if (Case == 0) Refused(TEXT("A plan that fails"), [&](FText& E) { return Editing().InsertTurnout(Plan, E); });
		else if (Case == 1)
		{
			const FFailingSpawn Failing(World, 2);
			Refused(TEXT("Split"), [&](FText& E) { return Editing().Split(Main, 50, E); });
		}
		else if (Case == 2)
		{
			const FFailingSpawn Failing(World, 1);
			Refused(TEXT("Show Missing Tracks"), [&](FText& E) { return Editing().RestoreActors(E); });
		}
		else
		{
			Refused(TEXT("Split"), [&](FText& E) { return Editing().Split(Main, 50, E); });
			Refused(TEXT("Reverse"), [&](FText& E) { return Editing().Reverse({Main}, E); });
			Refused(TEXT("Delete"), [&](FText& E) { return Editing().Delete({{RailwaySelection::Track, Main.ToString()}}, E); });
			Refused(TEXT("Rename"), [&](FText& E) { return Editing().SetName({RailwaySelection::Track, Main.ToString()}, INVTEXT("Other"), E); });
			Refused(TEXT("Disconnect"), [&](FText& E) { return Editing().DisconnectEnds({FRailwayTurnoutPort{T, Toe}}, E); });
			Refused(TEXT("Remove turnout"), [&](FText& E) { return Editing().RemoveTurnout(T, E); });
			Refused(TEXT("Delete turnout"), [&](FText& E) { return Editing().DeleteTurnout(T, E); });
			auto Commit = NewTrack(*this);
			Refused(TEXT("Lay"), [&](FText& E) { return Editing().Commit(Commit, E); });
		}
		Light.Move(200);
	}
	for (TObjectIterator<UPackage> It; It; ++It)
		if (It->IsDirty() && !Dirty.Contains(*It) && *It != Light.Actor->GetPackage()) AddError(TEXT("Modified now: ") + It->GetName());
	TestEqual(TEXT("The other step is one step"), UndoSteps(), Steps + 1);
	TestTrue(TEXT("Undo"), Undo() && Light.X() == 0);
	Editing().SettleHistory();
	Same(TEXT("Undo"));
	TestTrue(TEXT("Redo"), Redo() && Light.X() == 200);
	Editing().SettleHistory();
	Same(TEXT("Redo"));
	TestTrue(TEXT("Afterwards it works: ") + Error.ToString(), Editing().Split(Main, 50, Error));
	S.Clean(TEXT("Afterwards"));
	return true;
}

/** N2: a refused step and the ones after it can belong to different routes. */
IMPLEMENT_COMPLEX_AUTOMATION_TEST(FRailwayFindingTwoRoutesTest, "Railway.Editor.TurnoutFindings.N2TwoRoutes", RailwayTrackTest::TestFlags)
void FRailwayFindingTwoRoutesTest::GetTests(TArray<FString>& Names, TArray<FString>& Commands) const
{
	Names = {TEXT("SecondWithoutRedo"), TEXT("ThenNewStep"), TEXT("Redos"), TEXT("TwiceInTheSecond")};
	for (int32 I = 0; I < Names.Num(); ++I) Commands.Add(FString::FromInt(I));
}
bool FRailwayFindingTwoRoutesTest::RunTest(const FString& Command)
{
	using namespace RailwayTurnoutFindingTest;
	AddExpectedMessagePlain(TEXT("This step cannot be"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, -1);
	const int32 Case = FCString::Atoi(*Command);
	FText Error;
	FSetup S(*this);
	UWorld* World = S.Bench.Test.World;
	auto* First = S.Bench.Test.Route.Get();
	const FName MainA = S.Line(*S.A, {0, 0}, 0, 0, {100});
	S.Changed();
	Editing().RestoreActors(Error);
	const TStrongObjectPtr<URailwayRouteDefinition> Other(DuplicateObject(First, GetTransientPackage()));
	Other->DefinitionId = TEXT("OtherRoute");
	FActorSpawnParameters Args;
	Args.ObjectFlags |= RF_Transactional;
	World->SpawnActor<ARailwayRouteAnchor>(FVector::ZeroVector, FRotator::ZeroRotator, Args)->Route = Other.Get();
	const TStrongObjectPtr<URailwayTrackGeometryDefinition> C(MakeAsset(Other.Get()));
	const FName MainC = S.Line(*C, {0, 200}, 0, 0, {100});
	C->MarkChanged();
	const FLight Light(World);

	const auto Open = [&](URailwayRouteDefinition* Route) { TestTrue(TEXT("Open"), URailwayEditorSubsystem::Get()->OpenRoute(Route, Error)); };
	Open(Other.Get());
	Editing().RestoreActors(Error);
	TestTrue(TEXT("Split the second: ") + Error.ToString(), Editing().Split(MainC, 50, Error));
	if (Case == 3) TestTrue(TEXT("Again: ") + Error.ToString(), Editing().Split(MainC, 20, Error));
	Open(First);
	TestTrue(TEXT("Split the first: ") + Error.ToString(), Editing().Split(MainA, 50, Error));
	if (Case == 2) TestTrue(TEXT("Both undone"), Undo() && Undo());
	Editing().SettleHistory();
	const auto Add = [&](URailwayTrackGeometryDefinition& Asset, double Y)
	{
		auto Place = MakePlace(0);
		Place.PositionMeters = {500, Y};
		const auto Turnout = Make(*this, *S.Definition, ERailwayTurnoutHand::Right, Place);
		Asset.Turnouts.Add(Turnout);
		Asset.MarkChanged();
		return Turnout.TurnoutId;
	};
	const FName TA = Add(*S.A, 500), TC = Add(*C, 700);
	S.Changed();
	const auto BeforeA = S.All(), BeforeC = Describe(*C);
	switch (Case)
	{
	case 0: Undo(); GEditor->UndoTransaction(false); break;
	case 1: Undo(); Undo(); Light.Move(100); break;
	case 2: Redo(); Redo(); Light.Move(100); break;
	default: Undo(); Undo(); Undo(); Light.Move(100); break;
	}
	FTSTicker::GetCoreTicker().Tick(0);
	TestTrue(TEXT("The first route is back"), S.All() == BeforeA && S.A->FindTurnout(TA));
	TestTrue(TEXT("The second route is back"), Describe(*C) == BeforeC && C->FindTurnout(TC));
	if (Case == 1 || Case == 2 || Case == 3) TestEqual(TEXT("The new step stays"), Light.X(), 100.);
	Open(Other.Get());
	TestTrue(TEXT("Its level can be completed: ") + Error.ToString(), Editing().RestoreActors(Error) && Editing().ActorsAreComplete());
	for (TActorIterator<ARailwayTrackActor> It(World); It; ++It)
		if (It->Geometry.Get() == C.Get()) World->DestroyActor(*It);
	Open(First);
	return true;
}

/** N3: an end that got a second connection after the plan was made. */
IMPLEMENT_COMPLEX_AUTOMATION_TEST(FRailwayFindingLateJointTest, "Railway.Editor.TurnoutFindings.N3LateJoint", RailwayTrackTest::TestFlags)
void FRailwayFindingLateJointTest::GetTests(TArray<FString>& Names, TArray<FString>& Commands) const
{
	Names = {TEXT("Start"), TEXT("End"), TEXT("StartTurned"), TEXT("EndTurned"), TEXT("Whole")};
	for (int32 I = 0; I < Names.Num(); ++I) Commands.Add(FString::FromInt(I));
}
bool FRailwayFindingLateJointTest::RunTest(const FString& Command)
{
	using namespace RailwayTurnoutFindingTest;
	const int32 Case = FCString::Atoi(*Command);
	const bool bStart = Case == 0 || Case == 2 || Case == 4, bForward = Case != 2 && Case != 3;
	const double Length = Case == 4 ? D0 : 100;
	FText Error;
	FSetup S(*this);
	const FName Main = S.Line(*S.A, {0, 0}, 0, 0, {Length});
	const double X = bStart ? -50 : Length;
	const FName One = S.Line(*S.A, {X, 0}, 0, 0, {50}), Two = S.Line(*S.B, {X, 0}, 0, 0, {50});
	const EEnd Mine = bStart ? EEnd::Start : EEnd::End, Theirs = bStart ? EEnd::End : EEnd::Start;
	S.Joint(*S.A, One, Theirs, Main, Mine);
	S.Changed();
	Editing().RestoreActors(Error);
	const auto Request = S.Request(Main, bStart == bForward ? (bStart ? 0 : Length) : bStart ? D0 : Length - D0, bForward);
	const auto Plan = Editing().PlanInsertTurnout(Request);
	for (const auto& P : Plan.Problems) AddError(TEXT("Possible: ") + P.ToString());
	S.Joint(*S.B, Two, Theirs, Main, Mine);
	S.Changed();
	TestFalse(TEXT("A new plan is not possible"), Editing().PlanInsertTurnout(Request).IsValid());
	S.Refused(TEXT("The old plan"), [&](FText& E) { return Editing().InsertTurnout(Plan, E); }, TEXT("more than one connection"));
	S.B->Connections.Reset();
	S.Changed();
	S.Step(TEXT("Without the second connection"), [&](FText& E) { return Editing().InsertTurnout(Plan, E); });
	return true;
}

/** N4: a file that turns up right after the last search. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayFindingNewFileTest, "Railway.Editor.TurnoutFindings.N4NewFile", RailwayTrackTest::TestFlags)
bool FRailwayFindingNewFileTest::RunTest(const FString&)
{
	using namespace RailwayTurnoutFindingTest;
	for (const TCHAR* Part : {TEXT("RailwayTurnoutFiles"), TEXT("Failed to load"), TEXT("cannot resolve")})
		for (const auto Level : {ELogVerbosity::Error, ELogVerbosity::Warning}) AddExpectedMessagePlain(Part, Level, EAutomationExpectedMessageFlags::Contains, -1);
	FText Error;
	FSetup S(*this);
	FFiles Files(*this);
	const FName Main = S.Line(*S.A, {0, 0}, 0, 0, {100});
	const FSavedRoute Saved(S, Files);
	Editing().RestoreActors(Error);
	for (int32 I = 0; I < 3; ++I)
	{
		const FString File = Files.File(*FString::Printf(TEXT("Geometry/New%d"), I));
		FText Why;
		Editing().Reread(); // a search without a finding, which the editor may use again for a while
		const bool bFree = Editing().CanEdit(Why);
		const bool bWritten = FFileHelper::SaveStringToFile(TEXT("no package"), *File);
		const auto Before = S.All();
		const bool bDone = Editing().Split(Main, 50, Why);
		if (!bFree || !bWritten) AddError(TEXT("The test could not be prepared"));
		if (bDone || S.All() != Before || !Why.ToString().Contains(FString::Printf(TEXT("Geometry/New%d"), I))) AddError(TEXT("A change was made although a new file cannot be read"));
		if (bDone) Undo();
		for (int32 J = 0; J < 100 && IFileManager::Get().FileExists(*File); ++J)
			if (!IFileManager::Get().Delete(*File, false, false, true)) FPlatformProcess::Sleep(0.05f);
		// It works again at once, too.
		const bool bAgain = Editing().Split(Main, 50, Why);
		if (!bAgain) AddError(TEXT("Still blocked after the file was removed"));
		if (bAgain) Undo();
		Editing().SettleHistory();
	}
	return true;
}

/** N5: an old step must not bring back an ID that somebody else uses now. */
IMPLEMENT_COMPLEX_AUTOMATION_TEST(FRailwayFindingOldIdTest, "Railway.Editor.TurnoutFindings.N5OldId", RailwayTrackTest::TestFlags)
void FRailwayFindingOldIdTest::GetTests(TArray<FString>& Names, TArray<FString>& Commands) const
{
	Names = {TEXT("SegmentUndo"), TEXT("SegmentRedo"), TEXT("SectionUndo"), TEXT("TrackUndo"), TEXT("ConnectionUndo"), TEXT("OldDamage"), TEXT("WithoutTurnout")};
	for (int32 I = 0; I < Names.Num(); ++I) Commands.Add(FString::FromInt(I));
}
bool FRailwayFindingOldIdTest::RunTest(const FString& Command)
{
	using namespace RailwayTurnoutFindingTest;
	const int32 Case = FCString::Atoi(*Command);
	AddExpectedMessagePlain(TEXT("This step cannot be"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, -1);
	FText Error;
	FSetup S(*this);
	const FName Main = S.Line(*S.A, {0, 0}, 0, 0, {100}), Next = S.Line(*S.A, {100, 0}, 0, 0, {100}), Far = S.Line(*S.B, {0, 50}, 0, 0, {60, 40});
	if (Case != 6)
	{
		auto Place = MakePlace(0);
		Place.PositionMeters = {500, 500};
		S.B->Turnouts.Add(Make(*this, *S.Definition, ERailwayTurnoutHand::Right, Place)); // has nothing to do with it
	}
	S.Changed();
	Editing().RestoreActors(Error);
	auto& Foreign = S.B->FindTrack(Far)->Data.HorizontalElements[1].ElementId;
	const auto Old = S.A->FindTrack(Main)->Data.HorizontalElements[0].ElementId;
	const auto New = FGuid::NewGuid();
	const auto Exchange = [&] { auto Other = DescOf(Main); Other.Horizontal[0].Id = DescOf(Far).Horizontal[1].Id; return Other; };
	// Main gets another segment ID by a normal step: borrowed from Far, which gets a new one first.
	const auto Rename = [&]
	{
		const auto D = Exchange();
		Foreign = New;
		S.Changed();
		TestTrue(TEXT("Another ID: ") + Error.ToString(), Apply(Main, D, Error));
	};
	bool bUndo = true;
	switch (Case)
	{
	case 0: case 6: Rename(); Foreign = Old; break;
	case 1:
	{
		const auto Borrowed = Foreign;
		Rename();
		Undo();
		Editing().SettleHistory();
		Foreign = Borrowed;
		bUndo = false;
		break;
	}
	case 2:
	{
		FGuid Section;
		TestTrue(TEXT("Section: ") + Error.ToString(), Editing().CreateSection({{RailwaySelection::Track, Main.ToString()}}, INVTEXT("One"), Error, &Section));
		TestTrue(TEXT("Removed: ") + Error.ToString(), Editing().RemoveSections({{RailwaySelection::Section, Section.ToString()}}, Error));
		S.B->FindTrack(Far)->Sections = {{Section, INVTEXT("Two"), S.B->FindTrack(Far)->Data.HorizontalElements[0].ElementId, Foreign}};
		break;
	}
	case 3:
	{
		const auto Copy = *S.A->FindTrack(Main);
		TestTrue(TEXT("Deleted: ") + Error.ToString(), Editing().Delete({{RailwaySelection::Track, Main.ToString()}}, Error));
		S.B->Tracks.Add(Copy);
		break;
	}
	case 4:
	{
		TestTrue(TEXT("Connect: ") + Error.ToString(), Editing().Connect({{FRailwayJointEnd(Main, EEnd::End), FRailwayJointEnd(Next, EEnd::Start)}}, Error));
		const FGuid Id = S.A->Connections[0].ConnectionId;
		TestTrue(TEXT("Disconnect: ") + Error.ToString(), Editing().DisconnectEnds({FRailwayJointEnd(Main, EEnd::End)}, Error));
		const FName More = S.Line(*S.B, {60, 50}, 0, 0, {10}), Before = S.Line(*S.B, {50, 50}, 0, 0, {10});
		S.B->Connections.Add({Id, Before, EEnd::End, More, EEnd::Start});
		break;
	}
	default:
	{
		// Twice before the step and after it: that is no reason to refuse the undo of something else.
		S.B->FindTrack(Far)->Data.HorizontalElements[0].ElementId = S.A->FindTrack(Next)->Data.HorizontalElements[0].ElementId;
		S.Changed();
		TestTrue(TEXT("Name: ") + Error.ToString(), Editing().SetName({RailwaySelection::Track, Main.ToString()}, INVTEXT("New name"), Error));
		S.B->FindTrack(Far)->DisplayName = INVTEXT("Changed outside");
		S.Changed();
		Undo();
		Editing().SettleHistory();
		TestFalse(TEXT("Undone"), S.A->FindTrack(Main)->DisplayName.EqualTo(INVTEXT("New name")));
		return true;
	}
	}
	S.Changed();
	// Not RestoreActors: for the tracks added above it would be a step of its own, and Undo would only take that one back.
	const auto Issues = [&] { return HasTrackIssue(TEXT("Track.SegmentTwice")) || HasTrackIssue(TEXT("Track.Duplicate")); };
	TestFalse(TEXT("No ID is there twice"), Issues());
	const auto Before = S.All();
	const int32 Steps = UndoSteps();
	TestTrue(TEXT("The engine does it"), bUndo ? Undo() : Redo());
	Editing().SettleHistory();
	TestTrue(TEXT("It was taken back"), S.All() == Before);
	TestEqual(TEXT("The step is still in the history"), UndoSteps(), Steps);
	TestFalse(TEXT("Still no ID twice"), Issues());
	return true;
}

/** N5: a step only contains the files that it changes, so its undo leaves what was added to another file afterwards. */
IMPLEMENT_COMPLEX_AUTOMATION_TEST(FRailwayFindingOtherFileTest, "Railway.Editor.TurnoutFindings.N5OtherFile", RailwayTrackTest::TestFlags)
void FRailwayFindingOtherFileTest::GetTests(TArray<FString>& Names, TArray<FString>& Commands) const
{
	Names = {TEXT("Delete"), TEXT("Split"), TEXT("Join"), TEXT("Reverse")};
	for (int32 I = 0; I < Names.Num(); ++I) Commands.Add(FString::FromInt(I));
}
bool FRailwayFindingOtherFileTest::RunTest(const FString& Command)
{
	using namespace RailwayTurnoutFindingTest;
	const int32 Case = FCString::Atoi(*Command);
	FText Error;
	FSetup S(*this);
	const FName Main = S.Line(*S.A, {0, 0}, 0, 0, {100}), Next = S.Line(*S.A, {100, 0}, 0, 0, {100});
	S.Line(*S.B, {0, 50}, 0, 0, {60});
	S.Joint(*S.A, Main, EEnd::End, Next, EEnd::Start);
	S.Changed();
	Editing().RestoreActors(Error);
	const auto Old = Describe(*S.A);
	bool bDone = false;
	switch (Case)
	{
	case 0: bDone = Editing().Delete({{RailwaySelection::Track, Main.ToString()}}, Error); break;
	case 1: bDone = Editing().Split(Main, 50, Error); break;
	case 2: bDone = Editing().Join(Main, Next, Error); break;
	default: bDone = Editing().Reverse({Main}, Error);
	}
	TestTrue(TEXT("Done: ") + Error.ToString(), bDone);
	const auto New = Describe(*S.A);
	S.Line(*S.B, {0, 80}, 0, 0, {60});
	S.Changed();
	const auto Other = Describe(*S.B);
	TestTrue(TEXT("Undo"), Undo());
	Editing().SettleHistory();
	TestTrue(TEXT("The step is undone"), Describe(*S.A) == Old);
	TestTrue(TEXT("The other file keeps its new track"), Describe(*S.B) == Other);
	TestTrue(TEXT("Redo"), Redo());
	Editing().SettleHistory();
	TestTrue(TEXT("Done again"), Describe(*S.A) == New);
	TestTrue(TEXT("The other file still has it"), Describe(*S.B) == Other);
	return true;
}

/** N6: a step of a route that is not open any more, while a file of that route is not in memory. */
IMPLEMENT_COMPLEX_AUTOMATION_TEST(FRailwayFindingUnloadedTest, "Railway.Editor.TurnoutFindings.N6Unloaded", RailwayTrackTest::TestFlags)
void FRailwayFindingUnloadedTest::GetTests(TArray<FString>& Names, TArray<FString>& Commands) const
{
	Names = {TEXT("Undo"), TEXT("Redo"), TEXT("Fits"), TEXT("FitsWithTurnout"), TEXT("Damaged"), TEXT("DamagedHeader")};
	for (int32 I = 0; I < Names.Num(); ++I) Commands.Add(FString::FromInt(I));
}
bool FRailwayFindingUnloadedTest::RunTest(const FString& Command)
{
	using namespace RailwayTurnoutFindingTest;
	const int32 Case = FCString::Atoi(*Command);
	for (const TCHAR* Part : {TEXT("RailwayTurnoutFiles"), TEXT("Failed to load"), TEXT("cannot resolve"), TEXT("This step cannot be")})
		for (const auto Level : {ELogVerbosity::Error, ELogVerbosity::Warning}) AddExpectedMessagePlain(Part, Level, EAutomationExpectedMessageFlags::Contains, -1);
	// An own message must not look like one of the expected messages.
	const auto Check = [this](const TCHAR* What, bool bOk) { if (!bOk) AddError(What); };
	FText Error;
	FSetup S(*this);
	FFiles Files(*this);
	const FName Main = S.Line(*S.A, {0, 0}, 0, 0, {100}), Far = S.Line(*S.B, {0, 50}, 0, 0, {60, 40});
	const FSavedRoute Saved(S, Files);
	Editing().RestoreActors(Error);
	const FString Package = Files.Mount + TEXT("Third");
	// A third file of the route. Only the file counts: nothing of it stays in memory.
	const auto Write = [&](const FGuid& Segment)
	{
		const TStrongObjectPtr<UPackage> Temp(CreatePackage(*FString::Printf(TEXT("/Temp/RailwayTurnoutFiles/%s"), *FGuid::NewGuid().ToString())));
		auto* Asset = NewObject<URailwayTrackGeometryDefinition>(Temp.Get(), TEXT("Third"), RF_Public | RF_Standalone | RF_Transactional);
		Asset->DefinitionId = TEXT("Third");
		Asset->DisplayName = INVTEXT("Synthetic tracks");
		Asset->Route = Saved.Route;
		const FName Line = S.Line(*Asset, {0, 90}, 0, 0, {60});
		Asset->FindTrack(Line)->Data.HorizontalElements[0].ElementId = Segment;
		Check(TEXT("The third file was written"), Files.Save(Asset, TEXT("Third")));
		Asset->Route.Reset();
		Asset->ClearFlags(RF_Standalone);
	};
	const auto Unload = [&]
	{
		if (auto* Loaded = FindPackage(nullptr, *Package))
		{
			ResetLoaders(Loaded);
			ForEachObjectWithPackage(Loaded, [](UObject* Object) { Object->ClearFlags(RF_Standalone); return true; });
		}
		CollectGarbage(RF_NoFlags);
		Check(TEXT("The third file is not in memory"), !FindPackage(nullptr, *Package));
	};
	const TStrongObjectPtr<URailwayRouteDefinition> Other(DuplicateObject(Saved.Route, GetTransientPackage()));
	Other->DefinitionId = TEXT("OtherRoute");
	const auto Open = [&](URailwayRouteDefinition* Route) { Check(TEXT("Open the route"), URailwayEditorSubsystem::Get()->OpenRoute(Route, Error)); };

	auto& Foreign = S.B->FindTrack(Far)->Data.HorizontalElements[1].ElementId;
	const FGuid Old = S.A->FindTrack(Main)->Data.HorizontalElements[0].ElementId, Borrowed = Foreign;
	const auto First = Describe(*S.A);
	if (Case == 3)
	{
		// The file is known to the step, goes out of memory and comes back. That is no change.
		Write(FGuid::NewGuid());
		Editing().Reread();
		Check(TEXT("The third file is loaded"), Editing().Assets().Num() == 3);
		const auto Plan = Editing().PlanInsertTurnout(S.Request(Main, 40));
		Check(TEXT("Insert"), Editing().InsertTurnout(Plan, Error));
	}
	else
	{
		auto D = DescOf(Main);
		D.Horizontal[0].Id = DescOf(Far).Horizontal[1].Id;
		Foreign = FGuid::NewGuid();
		S.Changed();
		Check(TEXT("Another segment ID"), Apply(Main, D, Error));
	}
	if (Case == 1)
	{
		Undo();
		Editing().SettleHistory();
	}
	Open(Other.Get());
	// Outside of the history the free ID goes to the file that nobody has in memory.
	if (Case != 3) Write(Case == 0 ? Old : Case == 1 ? Borrowed : FGuid::NewGuid());
	if (Case >= 4)
	{
		TArray<uint8> Bytes;
		FFileHelper::LoadFileToArray(Bytes, *Files.File(TEXT("Third")));
		if (Case == 4) IAssetRegistry::GetChecked().ScanFilesSynchronous({Files.File(TEXT("Third"))}, true);
		Bytes.SetNum(Case == 4 ? Bytes.Num() / 2 : 10);
		FFileHelper::SaveArrayToFile(Bytes, *Files.File(TEXT("Third")));
	}
	Unload();
	const auto Before = Describe(*S.A);
	const int32 Steps = UndoSteps();
	Check(TEXT("The engine does it"), Case == 1 ? Redo() : Undo());
	FTSTicker::GetCoreTicker().Tick(0);
	if (Case == 2 || Case == 3) Check(TEXT("A step that fits is done"), Describe(*S.A) == First && UndoSteps() == Steps - 1);
	else Check(TEXT("It was taken back"), Describe(*S.A) == Before && UndoSteps() == Steps);
	Open(Saved.Route);
	if (Case < 4)
	{
		Check(TEXT("The third file is part of the route"), Editing().Assets().Num() == 3);
		Check(TEXT("No ID is there twice"), !HasTrackIssue(TEXT("Track.SegmentTwice")));
	}
	Open(Other.Get());
	Unload();
	Open(Saved.Route);
	return true;
}

#if PLATFORM_UNIX
/** N7: a content folder that exists but cannot be entered or listed. */
IMPLEMENT_COMPLEX_AUTOMATION_TEST(FRailwayFindingNoAccessTest, "Railway.Editor.TurnoutFindings.N7NoAccess", RailwayTrackTest::TestFlags)
void FRailwayFindingNoAccessTest::GetTests(TArray<FString>& Names, TArray<FString>& Commands) const
{
	Names = {TEXT("Missing"), TEXT("ParentClosed"), TEXT("ParentListOnly"), TEXT("RootClosed"), TEXT("RootListOnly"), TEXT("BelowClosed"), TEXT("BelowListOnly")};
	for (int32 I = 0; I < Names.Num(); ++I) Commands.Add(FString::FromInt(I));
}
bool FRailwayFindingNoAccessTest::RunTest(const FString& Command)
{
	using namespace RailwayTurnoutFindingTest;
	const int32 Case = FCString::Atoi(*Command);
	for (const TCHAR* Part : {TEXT("RailwayTurnoutFiles"), TEXT("Failed to load"), TEXT("cannot resolve")})
		for (const auto Level : {ELogVerbosity::Error, ELogVerbosity::Warning}) AddExpectedMessagePlain(Part, Level, EAutomationExpectedMessageFlags::Contains, -1);
	const auto Check = [this](const TCHAR* What, bool bOk) { if (!bOk) AddError(What); };
	FText Error, Why;
	FSetup S(*this);
	FFiles Files(*this), Elsewhere(*this);
	const FName Main = S.Line(*S.A, {0, 0}, 0, 0, {100});
	const FSavedRoute Saved(S, Files);
	Editing().RestoreActors(Error);
	const FString Parent = Elsewhere.Folder / TEXT("Parent"), Root = Parent / TEXT("Content"), Below = Root / TEXT("Geometry");
	const FString Mount = TEXT("/RailwayTurnoutFiles_Closed_") + FGuid::NewGuid().ToString() + TEXT("/");
	Check(TEXT("The folders were made"), IFileManager::Get().MakeDirectory(*(Case == 0 ? Parent : Below), true));
	FPackageName::RegisterMountPoint(Mount, Root + TEXT("/"));
	ON_SCOPE_EXIT { FPackageName::UnRegisterMountPoint(Mount, Root + TEXT("/")); };
	Editing().Reread();
	Check(TEXT("A folder that is empty or missing does not block"), Editing().CanEdit(Why));
	if (Case == 0) return true;
	const FString Closed = Case <= 2 ? Parent : Case <= 4 ? Root : Below;
	// Somebody put a file there that the editor has never seen.
	Check(TEXT("The file was written"), FFileHelper::SaveStringToFile(TEXT("no package"), *(Below / TEXT("Hidden.uasset"))));
	const auto Before = S.All();
	{
		chmod(TCHAR_TO_UTF8(*Closed), Case % 2 ? 0 : S_IRUSR);
		ON_SCOPE_EXIT { chmod(TCHAR_TO_UTF8(*Closed), S_IRWXU); };
		if (access(TCHAR_TO_UTF8(*(Closed / TEXT("."))), X_OK) == 0)
		{
			AddWarning(TEXT("This user or file system ignores access rights, so nothing was tested."));
			return true;
		}
		const bool bDone = Editing().Split(Main, 50, Why);
		Check(TEXT("No change while a content folder cannot be searched"), !bDone && S.All() == Before);
		Check(TEXT("The folder is named"), Why.ToString().Contains(Mount));
		if (bDone) Undo();
		Editing().SettleHistory();
	}
	IFileManager::Get().Delete(*(Below / TEXT("Hidden.uasset")));
	Check(TEXT("It works again at once"), Editing().Split(Main, 50, Why));
	return true;
}
#endif

/** M1: IDs and ends over all assets of the route. */
IMPLEMENT_COMPLEX_AUTOMATION_TEST(FRailwayFindingIdentityTest, "Railway.Editor.TurnoutFindings.M1Identity", RailwayTrackTest::TestFlags)
void FRailwayFindingIdentityTest::GetTests(TArray<FString>& Names, TArray<FString>& Commands) const
{
	Names = {TEXT("SegmentId"), TEXT("SegmentIdKnown"), TEXT("WithoutPartner"), TEXT("RemoveWithoutPartner"), TEXT("TwoAtToe"), TEXT("TwoAtTheNeighbour"), TEXT("JoinAtTwo"), TEXT("TwoPartners"), TEXT("SectionCutTwice"), TEXT("InsertAtHalf")};
	for (int32 I = 0; I < Names.Num(); ++I) Commands.Add(FString::FromInt(I));
}
bool FRailwayFindingIdentityTest::RunTest(const FString& Command)
{
	using namespace RailwayTurnoutFindingTest;
	const int32 Case = FCString::Atoi(*Command);
	FText Error;
	FSetup S(*this);
	const FName Main = S.Line(*S.A, {0, 0}, 0, 0, {100}), Far = S.Line(*S.B, {0, 50}, 0, 0, {60, 40});
	S.Changed();
	Editing().RestoreActors(Error);
	if (Case == 0)
	{
		auto D = DescOf(Main);
		D.Horizontal[0].Id = DescOf(Far).Horizontal[1].Id;
		S.Refused(TEXT("The ID of a segment in another asset"), [&](FText& E) { return Apply(Main, D, E); }, TEXT("ID"));
		TestFalse(TEXT("No segment twice"), HasTrackIssue(TEXT("Track.SegmentTwice")));
		int32 First, Last;
		const auto* Owner = Editing().FindOwner({RailwaySelection::Segment, S.B->FindTrack(Far)->Data.HorizontalElements[1].ElementId.ToString()}, First, Last);
		TestTrue(TEXT("The segment is still found"), Owner && Owner->Id == Far && First == 1);
		return true;
	}
	if (Case == 1)
	{
		// Damaged before: other work goes on, but the segment that is not clear cannot be chosen.
		const FGuid Id = S.B->FindTrack(Far)->Data.HorizontalElements[1].ElementId;
		S.A->FindTrack(Main)->Data.HorizontalElements[0].ElementId = Id;
		S.Changed();
		TestTrue(TEXT("Reported"), HasTrackIssue(TEXT("Track.SegmentTwice")));
		S.Refused(TEXT("Delete one of them"), [&](FText& E) { return Editing().Delete({{RailwaySelection::Segment, Id.ToString()}}, E); }, TEXT("ID"));
		S.Refused(TEXT("A section of one of them"), [&](FText& E) { return Editing().CreateSection({{RailwaySelection::Segment, Id.ToString()}}, {}, E); }, TEXT("ID"));
		TestTrue(TEXT("Other work: ") + Error.ToString(), Editing().Reverse({Far}, Error));
		TestTrue(TEXT("Delete the whole track: ") + Error.ToString(), Editing().Delete({{RailwaySelection::Track, Main.ToString()}}, Error));
		S.Clean(TEXT("Repaired"));
		return true;
	}
	if (Case == 8)
	{
		// Three pieces. The section begins in the second one and goes on in the third one.
		const FName Long = S.Line(*S.B, {0, 80}, 0, 0, {10, 10, 10, 10, 10});
		auto& Stored = *S.B->FindTrack(Long);
		const auto& E = Stored.Data.HorizontalElements;
		const FGuid Section = FGuid::NewGuid();
		Stored.Sections = {{Section, INVTEXT("Cut"), E[2].ElementId, E[4].ElementId}};
		const FString Gone[] = {E[1].ElementId.ToString(), E[3].ElementId.ToString()};
		S.Changed();
		Editing().RestoreActors(Error);
		S.Step(TEXT("Cut"), [&](FText& Why) { return Editing().Delete({{RailwaySelection::Segment, Gone[0]}, {RailwaySelection::Segment, Gone[1]}}, Why); });
		TArray<FGuid> Ids;
		for (const auto& Track : S.B->Tracks)
			for (const auto& Part : Track.Sections) Ids.Add(Part.SectionId);
		TestTrue(TEXT("Two sections with their own IDs"), Ids.Num() == 2 && Ids[0] == Section && Ids[1] != Section);
		return true;
	}
	if (Case == 9)
	{
		// The turnout would take the place of an end with a connection that leads nowhere.
		S.A->Connections.Add({FGuid::NewGuid(), Main, EEnd::Start, NAME_None, EEnd::Start});
		S.Changed();
		S.Refused(TEXT("Insert at a damaged end"), [&](FText& E) { return Editing().InsertTurnout(Editing().PlanInsertTurnout(S.Request(Main, 0)), E); }, TEXT("Disconnect"));
		S.Refused(TEXT("Beyond a damaged end"), [&](FText& E) { return Editing().InsertTurnout(Editing().PlanInsertTurnout(S.Request(Main, -3)), E); }, TEXT("Disconnect"));
		TestTrue(TEXT("In the middle it does not matter: ") + Error.ToString(), Editing().InsertTurnout(Editing().PlanInsertTurnout(S.Request(Main, 40)), Error) && Undo());
		TestTrue(TEXT("Disconnect: ") + Error.ToString(), Editing().DisconnectEnds({FRailwayJointEnd(Main, EEnd::Start)}, Error));
		S.Step(TEXT("Then it can be inserted"), [&](FText& E) { return Editing().InsertTurnout(Editing().PlanInsertTurnout(S.Request(Main, 0)), E); });
		return true;
	}
	const FName T = S.Insert(TEXT("Insert"), S.Request(Main, 40));
	const FRailwayJointEnd AtToe(FRailwayTurnoutPort{T, Toe}), AtThrough(FRailwayTurnoutPort{T, Through}), Branch(FRailwayTurnoutPort{T, Diverging});
	const auto RecordAt = [&](FName Port) -> FRailwayTurnoutConnection& { return *S.A->TurnoutConnections.FindByPredicate([&](const auto& C) { return C.A.Port == Port; }); };
	const auto P = Editing().LookAt(Branch)->Leaving();
	const auto AtBranch = [&] { return S.Line(*S.B, {P.Position.X, P.Position.Y}, P.Heading, 0, {30}, P.Elevation); };
	if (Case == 2)
	{
		S.A->TurnoutConnections.Add({FGuid::NewGuid(), {T, Diverging}, NAME_None, EEnd::Start, {}});
		const FName Siding = AtBranch();
		S.Changed();
		Editing().RestoreActors(Error);
		S.Refused(TEXT("A port with a damaged joint"), [&](FText& E) { return Editing().Connect({{Branch, FRailwayJointEnd(Siding, EEnd::Start)}}, E); }, TEXT("Disconnect"));
		TestTrue(TEXT("Not offered"), Editing().OpenPairs().IsEmpty());
		TestTrue(TEXT("Disconnect: ") + Error.ToString(), Editing().DisconnectEnds({Branch}, Error));
		S.Step(TEXT("Then it can be connected"), [&](FText& E) { return Editing().Connect(Editing().OpenPairs(), E); });
	}
	else if (Case == 3)
	{
		RecordAt(Toe).Track = NAME_None;
		S.Changed();
		S.Refused(TEXT("Remove with a damaged joint"), [&](FText& E) { return Editing().RemoveTurnout(T, E); }, TEXT("Disconnect"));
		TestTrue(TEXT("Work elsewhere: ") + Error.ToString(), Editing().Split(Far, 20, Error));
		TestTrue(TEXT("Disconnect: ") + Error.ToString(), Editing().DisconnectEnds({AtToe}, Error));
		S.Step(TEXT("Then it can be removed"), [&](FText& E) { return Editing().RemoveTurnout(T, E); });
	}
	else if (Case == 4)
	{
		const auto At = Editing().LookAt(AtToe)->Leaving();
		Connect(*S.A, T, Toe, S.Line(*S.B, {At.Position.X, At.Position.Y}, At.Heading, 0, {20}, At.Elevation));
		S.Changed();
		Editing().RestoreActors(Error);
		S.Refused(TEXT("Two tracks at Toe"), [&](FText& E) { return Editing().RemoveTurnout(T, E); }, TEXT("Disconnect"));
		TestTrue(TEXT("Disconnect: ") + Error.ToString(), Editing().DisconnectEnds({AtToe}, Error));
		TestTrue(TEXT("Connect one: ") + Error.ToString(), Editing().Connect({{AtToe, FRailwayJointEnd(Main, EEnd::End)}}, Error));
		S.Step(TEXT("Then it can be removed"), [&](FText& E) { return Editing().RemoveTurnout(T, E); });
	}
	else if (Case == 5)
	{
		// The end of the neighbour is used by a second joint.
		const auto At = Editing().LookAt(AtToe)->Leaving();
		const FName Third = S.Line(*S.B, {At.Position.X, At.Position.Y}, At.Heading + UE_DOUBLE_PI, 0, {20}, At.Elevation);
		S.Joint(*S.B, Main, EEnd::End, Third, EEnd::Start);
		S.Changed();
		Editing().RestoreActors(Error);
		S.Refused(TEXT("The neighbour is connected twice"), [&](FText& E) { return Editing().RemoveTurnout(T, E); }, TEXT("Disconnect"));
	}
	else if (Case == 6)
	{
		FName Half, Rest;
		TestTrue(TEXT("Split"), Editing().Split(Far, 50, Error, &Half));
		const FName Third = S.Line(*S.B, {50, 50}, 0, 0, {20});
		S.Joint(*S.B, Far, EEnd::End, Third, EEnd::Start);
		S.Changed();
		Editing().RestoreActors(Error);
		S.Refused(TEXT("Join where three tracks meet"), [&](FText& E) { return Editing().Join(Far, Half, E); }, TEXT("Disconnect"));
	}
	else
	{
		// One record that names a track and a port.
		auto R = S.Request(NAME_None, 0);
		R.Place = MakePlace(0);
		const FName Free = S.Insert(TEXT("Free"), R);
		const FRailwayJointEnd Used(FRailwayTurnoutPort{Free, Toe});
		RecordAt(Toe).B = {Free, Toe};
		const auto At = Editing().LookAt(Used)->Leaving();
		const FName New = S.Line(*S.B, {At.Position.X, At.Position.Y}, At.Heading, 0, {20}, At.Elevation);
		S.Changed();
		Editing().RestoreActors(Error);
		S.Refused(TEXT("The second partner is not free"), [&](FText& E) { return Editing().Connect({{Used, FRailwayJointEnd(New, EEnd::Start)}}, E); }, TEXT("Disconnect"));
		TestTrue(TEXT("Disconnect: ") + Error.ToString(), Editing().DisconnectEnds({Used}, Error));
		TestTrue(TEXT("Connect: ") + Error.ToString(), Editing().Connect(Editing().OpenPairs(), Error));
		S.Clean(TEXT("Repaired"));
	}
	return true;
}

/** M2: new track begins at the port that was chosen, or not at all. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayFindingStartTest, "Railway.Editor.TurnoutFindings.M2Start", RailwayTrackTest::TestFlags)
bool FRailwayFindingStartTest::RunTest(const FString&)
{
	using namespace RailwayTurnoutFindingTest;
	FText Error;
	FSetup S(*this);
	auto R = S.Request(NAME_None, 0);
	R.Place = MakePlace(0);
	const FName T = S.Insert(TEXT("Free"), R);
	const FRailwayJointEnd Chosen(FRailwayTurnoutPort{T, Diverging});
	const auto P = Editing().LookAt(Chosen)->Leaving();
	FHand Hand{*this};
	Hand.Click(P.Position.X, P.Position.Y);
	Hand.Lay.SetTarget(FVector2D(P.Position.X + 40 * FMath::Cos(P.Heading), P.Position.Y + 40 * FMath::Sin(P.Heading)));
	FRailwayTrackCommit Commit;
	Commit.Lines.Add_GetRef({NAME_None, Hand.Lay.Preview().Parts[0], 0}).From = Chosen;
	Commit.Gauge = {1, 1.065, 0.014};
	Hand.Lay.Cancel();
	TestTrue(TEXT("The preview is valid"), Commit.Lines[0].Part.IsValid());

	// The port is used in the meantime, and another end that fits lies in the same place.
	const FName Used = S.Line(*S.B, {P.Position.X, P.Position.Y}, P.Heading, 0, {30}, P.Elevation);
	Connect(*S.A, T, Diverging, Used);
	const FName Other = S.Line(*S.B, {P.Position.X - 30 * FMath::Cos(P.Heading), P.Position.Y - 30 * FMath::Sin(P.Heading)}, P.Heading, 0, {30}, P.Elevation);
	S.Changed();
	Editing().RestoreActors(Error);
	S.Refused(TEXT("The chosen port is used"), [&](FText& E) { auto C = Commit; return Editing().Commit(C, E); }, TEXT("port Diverging"));
	TestTrue(TEXT("The other end stays open"), !S.At({Other, EEnd::End}));
	// L2: the message names both ends and what to do.
	const FString Says = Editing().WhyNotConnected(Chosen, {Other, EEnd::End}).ToString();
	TestTrue(TEXT("The message: ") + Says, Says.Contains(TEXT("port Diverging")) && Says.Contains(S.B->FindTrack(Used)->DisplayName.ToString()) && Says.Contains(TEXT("Disconnect it first")) && !Says.Contains(TEXT("Build 007")));
	// Without a connection it is only a place.
	{
		auto C = Commit;
		C.bConnect = false;
		TestTrue(TEXT("Not connected on purpose: ") + Error.ToString(), Editing().Commit(C, Error) && !S.At({C.Lines[0].Id, EEnd::Start}) && Undo());
		Editing().SettleHistory();
	}
	TestTrue(TEXT("Free again: ") + Error.ToString(), Editing().DisconnectEnds({Chosen}, Error));
	// A part that does not fit the chosen port is not connected with something else either.
	{
		auto C = Commit;
		C.Gauge.Gauge = 1.1;
		S.Refused(TEXT("Another gauge"), [&](FText& E) { return Editing().Commit(C, E); }, TEXT("gauge"));
	}
	S.Step(TEXT("The chosen one wins"), [&](FText& E) { return Editing().Commit(Commit, E); });
	TestTrue(TEXT("Connected with the port"), S.Joined(T, Diverging, Commit.Lines[0].Id, EEnd::Start) && !S.At({Other, EEnd::End}) && !S.At({Used, EEnd::Start}));
	return true;
}

/** Gaps of the tests named by the review: one damaged path, a branch that comes back, cant that refers to the low rail. */
IMPLEMENT_COMPLEX_AUTOMATION_TEST(FRailwayFindingGapsTest, "Railway.Editor.TurnoutFindings.Gaps", RailwayTrackTest::TestFlags)
void FRailwayFindingGapsTest::GetTests(TArray<FString>& Names, TArray<FString>& Commands) const
{
	Names = {TEXT("DamagedBranch"), TEXT("LoopToToe"), TEXT("LoopToThrough"), TEXT("LoopToToeTurned"), TEXT("LoopToThroughTurned"), TEXT("LowRail"), TEXT("RemovePreview")};
	for (int32 I = 0; I < Names.Num(); ++I) Commands.Add(FString::FromInt(I));
}
bool FRailwayFindingGapsTest::RunTest(const FString& Command)
{
	using namespace RailwayTurnoutFindingTest;
	const int32 Case = FCString::Atoi(*Command);
	FText Error;
	FSetup S(*this);
	if (Case == 0)
	{
		// Only the branch is damaged, so Toe can still be read.
		const FName Main = S.Line(*S.A, {0, 0}, 0, 0, {100});
		S.Changed();
		Editing().RestoreActors(Error);
		const FName T = S.Insert(TEXT("Insert"), S.Request(Main, 40));
		const auto Good = S.A->FindTurnout(T)->Paths;
		for (auto& Path : S.A->FindTurnout(T)->Paths)
			if (Path.ToPort == Diverging) Path.Data.HorizontalElements[0].LengthMeters = -1;
		S.Changed();
		TestTrue(TEXT("Toe can be read"), Editing().LookAt(FRailwayTurnoutPort{T, Toe}).IsSet() && !Editing().FindTurnout(T)->Problems.IsEmpty());
		S.Refused(TEXT("Moving the end at Toe"), [&](FText& E) { auto D = DescOf(Main); D.StartPosition.X -= 1; return Apply(Main, D, E); }, TEXT("torn apart"));
		S.Refused(TEXT("Removing it"), [&](FText& E) { return Editing().RemoveTurnout(T, E); }, TEXT("damaged"));
		TestTrue(TEXT("Disconnect: ") + Error.ToString(), Editing().DisconnectEnds({FRailwayTurnoutPort{T, Toe}}, Error));
		S.Refused(TEXT("No new joint at a damaged turnout"), [&](FText& E) { return Editing().Connect({{FRailwayJointEnd(FRailwayTurnoutPort{T, Toe}), FRailwayJointEnd(Main, EEnd::End)}}, E); }, TEXT("damaged"));
		TestTrue(TEXT("Undo"), Undo());
		Editing().SettleHistory();
		S.A->FindTurnout(T)->Paths = Good;
		S.Changed();
		S.Clean(TEXT("Repaired"));
	}
	else if (Case <= 4)
	{
		// The track from Diverging comes back to Toe or Through: one neighbour is connected with two ports.
		const bool bThrough = Case == 2 || Case == 4, bTurned = Case >= 3;
		auto R = S.Request(NAME_None, 0);
		R.Place = MakePlace(0);
		R.Place.PositionMeters = {0, 0};
		R.Place.HeadingRadians = 0;
		const FName T = S.Insert(TEXT("Free"), R);
		const FRailwayJointEnd Out(FRailwayTurnoutPort{T, Diverging}), In(FRailwayTurnoutPort{T, bThrough ? Through : Toe});
		// Two arcs and straights between both places, calculated by the editor itself.
		FRailwayTrackCommit Commit;
		const auto From = Editing().LookAt(Out)->Leaving(), To = Railway::Track::Reverse(Editing().LookAt(In)->Leaving());
		// Arc, straight, arc: both on the same side as the branch.
		const double Side = From.Heading < 0 ? -1 : 1, Radius = 60, Target = To.Heading;
		FName Loop;
		{
			// Solved for the lengths: turn by A1, straight L, turn by A2 and a last straight M. Towards Through the first arc leads away and the second one back.
			const double Side2 = bThrough ? -Side : Side;
			double Total = FMath::Fmod(Side2 * (Target - From.Heading) + 4 * UE_DOUBLE_PI, 2 * UE_DOUBLE_PI);
			if (Total < 0.1) Total += 2 * UE_DOUBLE_PI;
			const double A1 = bThrough ? UE_DOUBLE_PI / 3 : Total / 2, A2 = bThrough ? Total + A1 : Total - A1;
			const auto Arc = [&](FVector2D P, double H, double A, double Side) { const double C = Side / Radius; return P + FVector2D((FMath::Sin(H + Side * A) - FMath::Sin(H)) / C, (FMath::Cos(H) - FMath::Cos(H + Side * A)) / C); };
			const double H1 = From.Heading + Side * A1, H2 = H1 + Side2 * A2;
			const FVector2D Start(From.Position.X, From.Position.Y), End(To.Position.X, To.Position.Y);
			const FVector2D Rest = End - Arc(Arc(Start, From.Heading, A1, Side), H1, A2, Side2);
			const FVector2D U(FMath::Cos(H1), FMath::Sin(H1)), V(FMath::Cos(H2), FMath::Sin(H2));
			const double Det = U.X * V.Y - U.Y * V.X;
			double L = (Rest.X * V.Y - Rest.Y * V.X) / Det, M = (U.X * Rest.Y - U.Y * Rest.X) / Det;
			double K = 0; // a straight before the first arc gives room if one of the others would be negative
			const FVector2D W(FMath::Cos(From.Heading), FMath::Sin(From.Heading));
			const double dL = -(W.X * V.Y - W.Y * V.X) / Det, dM = -(U.X * W.Y - U.Y * W.X) / Det;
			for (; K < 2000 && (L < 1 || M < 1); K += 1) { L += dL; M += dM; }
			if (!TestTrue(FString::Printf(TEXT("The loop closes: %g %g %g"), K, L, M), L >= 1 && M >= 1)) return false;
			TArray<double> Lengths;
			if (K > 0) Lengths.Add(K);
			Lengths.Append({Radius * A1, L, Radius * A2, M});
			Loop = S.Line(*S.B, Start, From.Heading, 0, Lengths, From.Elevation);
			auto& Elements = S.B->FindTrack(Loop)->Data.HorizontalElements;
			for (const int32 I : {Elements.Num() - 4, Elements.Num() - 2})
			{
				Elements[I].Type = ERailwayHorizontalElementType::Arc;
				Elements[I].StartCurvaturePerMeter = Elements[I].EndCurvaturePerMeter = (I == Elements.Num() - 4 ? Side : Side2) / Radius;
			}
		}
		// A second neighbour at the other port, in the other asset.
		const FRailwayJointEnd Opposite(FRailwayTurnoutPort{T, bThrough ? Toe : Through});
		const auto O = Editing().LookAt(Opposite)->Leaving();
		const FName Other = S.Line(*S.A, {O.Position.X, O.Position.Y}, O.Heading, 0, {30}, O.Elevation);
		S.Changed();
		Editing().RestoreActors(Error);
		if (!TestTrue(TEXT("All three are connected: ") + Error.ToString(), Editing().Connect({{Out, FRailwayJointEnd(Loop, EEnd::Start)}, {In, FRailwayJointEnd(Loop, EEnd::End)}, {Opposite, FRailwayJointEnd(Other, EEnd::Start)}}, Error))) return false;
		if (bTurned) Editing().Reverse({Loop, Other}, Error);
		S.Clean(TEXT("Loop"));
		const auto LineLoop = LineOf(Loop), LineOther = LineOf(Other);
		FName Result;
		S.Step(TEXT("Remove"), [&](FText& E) { return Editing().RemoveTurnout(T, E, &Result); });
		Moves(*this, TEXT("Loop"), S.Moved, LineLoop);
		Moves(*this, TEXT("Other"), S.Moved, LineOther);
		const auto* View = Editing().Find(Result);
		TestTrue(TEXT("One track of everything"), View && Editing().Tracks().Num() == 1 && FMath::Abs(View->Track->GetHorizontalLength() - LineLoop.Track->GetHorizontalLength() - 30 - D0) < 1e-6);
		TestTrue(TEXT("Without a joint with itself"), S.A->Connections.IsEmpty() && S.B->Connections.IsEmpty() && S.A->TurnoutConnections.IsEmpty() && S.B->TurnoutConnections.IsEmpty() && !S.At({Result, EEnd::Start}) && !S.At({Result, EEnd::End}));
		TSet<FGuid> Ids;
		for (const auto& E : View->Data.HorizontalElements) Ids.Add(E.ElementId);
		TestEqual(TEXT("Every segment has its own ID"), Ids.Num(), View->Data.HorizontalElements.Num());
	}
	else if (Case == 5)
	{
		// The main track counts its cant from the low rail. In a gradient the branch has a small cant from the centre line.
		for (const double Grade : {0., 0.01})
			for (const auto Hand : {ERailwayTurnoutHand::Right, ERailwayTurnoutHand::Left})
			{
				const FString What = FString::Printf(TEXT("Grade %g, hand %d"), Grade, int32(Hand));
				FSetup S1(*this);
				const FName Main = S1.Line(*S1.A, {0, 0}, 0.3, Grade, {100});
				S1.A->FindTrack(Main)->Data.CantPivot = ERailwayCantPivot::LowRail;
				S1.Changed();
				Editing().RestoreActors(Error);
				const FName T = S1.Insert(What, S1.Request(Main, 40, true, Hand));
				S1.Clean(What);
				const auto& MainPath = FSetup::Path(T, Through).Data;
				const auto& BranchPath = FSetup::Path(T, Diverging).Data;
				const auto X = BuildOf(MainPath), Y = BuildOf(BranchPath);
				if (!TestTrue(What + TEXT(": both paths"), X && Y)) continue;
				TestTrue(What + TEXT(": the main path keeps its pivot"), MainPath.CantPivot == ERailwayCantPivot::LowRail);
				// Both rails of the branch lie in the running plane of the turnout: the plane through the main path.
				const auto F0 = X->EvaluateTrackFrame(FStation(0)).Value;
				double Worst = 0;
				for (int32 I = 0; I <= 20; ++I)
				{
					const auto F = Y->EvaluateTrackFrame(FStation(Y->GetHorizontalLength() * I / 20)).Value;
					for (const double Side : {-0.5325, 0.5325})
					{
						const double PX = F.ReferencePoint.X + F.Basis.R.X * Side - F0.ReferencePoint.X, PY = F.ReferencePoint.Y + F.Basis.R.Y * Side - F0.ReferencePoint.Y, PZ = F.ReferencePoint.Z + F.Basis.R.Z * Side - F0.ReferencePoint.Z;
						const double Along = PX * FMath::Cos(0.3) + PY * FMath::Sin(0.3);
						Worst = FMath::Max(Worst, FMath::Abs(PZ - Grade * Along));
					}
				}
				TestTrue(FString::Printf(TEXT("%s: both rails of the branch in the plane of the turnout (%g m)"), *What, Worst), Worst < 1e-5);
				// A track whose cant refers to another pivot does not fit a canted branch.
				const auto Port = Editing().LookAt(FRailwayTurnoutPort{T, Diverging});
				const FName Siding = S1.Line(*S1.B, {Port->Leaving().Position.X, Port->Leaving().Position.Y}, Port->Leaving().Heading, Port->Leaving().Grade, {20}, Port->Leaving().Elevation);
				auto& Data = S1.B->FindTrack(Siding)->Data;
				for (auto& C : Data.CantPoints) C.CantMeters = Port->Leaving().Cant;
				const auto Same = Port->States[0].CantPivot;
				for (const auto Pivot : {ERailwayCantPivot::Centerline, ERailwayCantPivot::LowRail})
				{
					Data.CantPivot = Pivot;
					S1.Changed();
					const FText Why = Editing().WhyNotConnected(FRailwayTurnoutPort{T, Diverging}, {Siding, EEnd::Start});
					TestTrue(What + TEXT(": pivot ") + Why.ToString(), Why.IsEmpty() == (Port->Leaving().Cant == 0 || Pivot == Same));
				}
			}
	}
	else
	{
		// RemoveTurnout gets an ID, no plan: it does what is right for the present data.
		const FName Main = S.Line(*S.A, {0, 0}, 0, 0, {100});
		S.Changed();
		Editing().RestoreActors(Error);
		const FName T = S.Insert(TEXT("Insert"), S.Request(Main, 40));
		const FName Rest = S.At(T, Through)->Partner.Track;
		const auto Old = Editing().PlanRemoveTurnout(T);
		TestTrue(TEXT("Both neighbours"), Old.Joined == Rest);
		TestTrue(TEXT("Disconnect"), Editing().DisconnectEnds({FRailwayTurnoutPort{T, Through}}, Error));
		const auto New = Editing().PlanRemoveTurnout(T);
		TestTrue(TEXT("Another plan"), New.Joined.IsNone());
		S.Step(TEXT("Remove"), [&](FText& E) { return Editing().RemoveTurnout(T, E); });
		TestTrue(TEXT("The neighbour that was disconnected stays"), Editing().Tracks().Num() == 2 && Editing().Find(Rest) && FMath::Abs(Editing().Find(Main)->Track->GetHorizontalLength() - 60) < 1e-9);
	}
	return true;
}
#endif
