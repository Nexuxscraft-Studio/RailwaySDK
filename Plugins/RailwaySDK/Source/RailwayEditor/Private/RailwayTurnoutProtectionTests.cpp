// What the tools must know before a route with turnouts may be changed: ends and ports, unreadable files, old undo steps.
#include "RailwayTurnoutTestTools.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "AssetRegistry/IAssetRegistry.h"
#include "Misc/ScopeExit.h"

/** Every question about a joint gives the same answer for track ends and ports. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayTurnoutEndsTest, "Railway.Editor.Turnouts.Ends", RailwayTrackTest::TestFlags)
bool FRailwayTurnoutEndsTest::RunTest(const FString&)
{
	using namespace RailwayTurnoutTest;
	FBench Bench(*this);
	const TStrongObjectPtr<URailwayTurnoutDefinition> D(MakeDefinition());
	const TStrongObjectPtr<URailwayTrackGeometryDefinition> A(MakeAsset(Bench.Test.Route.Get())), B(MakeAsset(Bench.Test.Route.Get()));
	const FName Id = AddConnectedTurnout(*this, *A, *D, ERailwayTurnoutHand::Right, MakePlace(0));
	// A second one, free, with its Toe at the Toe of a third one in another asset, and a track that ends nowhere.
	auto Place = MakePlace(0);
	Place.PositionMeters = {500, 500};
	const auto Free = Make(*this, *D, ERailwayTurnoutHand::Left, Place);
	Place.HeadingRadians += UE_DOUBLE_PI;
	const auto Opposite = Make(*this, *D, ERailwayTurnoutHand::Right, Place);
	A->Turnouts.Add(Free);
	B->Turnouts.Add(Opposite);
	const FName Loose = AddTrackAt(*B, PortStates(Free, RailwayTurnoutNames::Diverging)[0]);
	A->MarkChanged();
	B->MarkChanged();
	Editing().Reread();
	const FRailwayJointEnd FreeToe(FRailwayTurnoutPort{Free.TurnoutId, RailwayTurnoutNames::Toe}), OppositeToe(FRailwayTurnoutPort{Opposite.TurnoutId, RailwayTurnoutNames::Toe});
	const FRailwayJointEnd Branch(FRailwayTurnoutPort{Free.TurnoutId, RailwayTurnoutNames::Diverging}), LooseStart(Loose, ERailwayTrackEnd::Start);

	TestEqual(TEXT("Paths are no tracks"), Editing().Tracks().Num(), 4);
	TestEqual(TEXT("Turnouts"), Editing().Turnouts().Num(), 3);
	for (const auto& T : Editing().Turnouts())
	{
		TestTrue(TEXT("Three ports, no problems"), T.Ports.Num() == 3 && T.Problems.IsEmpty() && Editing().FindTurnout(T.Id) == &T);
		for (const auto& P : T.Data.Paths) TestNull(TEXT("A path is not found as a track"), Editing().Find(P.Data.SegmentId));
	}
	// The indexed answer is the one of the search.
	const URailwayTrackGeometryDefinition* Assets[] = {Editing().Assets()[0].Get(), Editing().Assets()[1].Get()};
	int32 Found = 0;
	const auto Agree = [&](const FRailwayJointEnd& End)
	{
		const auto* Now = Editing().JointAt(End);
		const auto Searched = JointAt(Assets, End);
		if (TestEqual(TEXT("Joint"), Now != nullptr, Searched.IsSet()) && Now) TestTrue(TEXT("Partner"), Now->ConnectionId == Searched->ConnectionId && Now->Partner == Searched->Partner);
		Found += Now != nullptr;
		const auto Here = Editing().LookAt(End);
		TestTrue(TEXT("Its place is known"), Here && Here->End == End && !Here->Name.IsEmpty() && !Here->States.IsEmpty());
	};
	for (const auto& Track : Editing().Tracks())
		for (const auto End : {ERailwayTrackEnd::Start, ERailwayTrackEnd::End}) Agree({Track.Id, End});
	for (const auto& T : Editing().Turnouts())
		for (const auto& P : T.Ports) Agree(FRailwayTurnoutPort{T.Id, P.Key});
	TestEqual(TEXT("Three joints with two sides"), Found, 6);
	TestTrue(TEXT("Unknown"), !Editing().LookAt(FRailwayTurnoutPort{Id, TEXT("Other")}) && !Editing().LookAt({TEXT("Other"), ERailwayTrackEnd::End}) && !Editing().JointAt(FRailwayJointEnd()));

	// A place with a track end and a port: the free one wins, then the track.
	const auto At = [](const FRailwayJointEnd& End) { const auto P = Editing().LookAt(End)->Leaving().Position; return FVector2D(P.X, P.Y); };
	int32 Close = 0;
	auto Near = Editing().NearestEnd(At(FreeToe) + FVector2D(0.3, 0), 1, &Close);
	TestTrue(TEXT("A port is found"), Near && Near->IsPort() && Close == 2);
	Near = Editing().NearestEnd(At(Branch), 1, &Close);
	TestTrue(TEXT("The track before the port"), Near && *Near == LooseStart && Close == 2);

	// End with port, port with port. A connected end is never offered.
	const auto Pairs = Editing().OpenPairs();
	const auto Has = [&Pairs](const FRailwayJointEnd& X, const FRailwayJointEnd& Y) { return Pairs.ContainsByPredicate([&](const auto& P) { return (P.Key == X && P.Value == Y) || (P.Key == Y && P.Value == X); }); };
	TestTrue(TEXT("End and port, port and port"), Pairs.Num() == 2 && Has(LooseStart, Branch) && Has(FreeToe, OppositeToe));
	TestTrue(TEXT("Only of one track"), Editing().OpenPairs({Loose}).Num() == 1 && Editing().OpenPairs({A->Tracks[0].Data.SegmentId}).IsEmpty());
	TestTrue(TEXT("They fit"), Editing().WhyNotConnected(LooseStart, Branch).IsEmpty() && Editing().WhyNotConnected(FreeToe, OppositeToe).IsEmpty());
	const FRailwayJointEnd Joined(A->TurnoutConnections[0].Track, A->TurnoutConnections[0].End);
	for (const auto& Other : {LooseStart, Branch, FreeToe}) TestTrue(TEXT("Connected already"), Editing().WhyNotConnected(Joined, Other).ToString().Contains(TEXT("already connected")) && Editing().WhyNotConnected(Other, FRailwayJointEnd(A->TurnoutConnections[1].A)).ToString().Contains(TEXT("already connected")));
	TestFalse(TEXT("Other places"), Editing().WhyNotConnected(LooseStart, FreeToe).IsEmpty());
	TestTrue(TEXT("Not with itself"), Editing().WhyNotConnected(Branch, Branch).ToString().Contains(TEXT("same end")));

	// A neighbour of a turnout that would move tears the joint, whether the track or the path has the new geometry.
	const auto* View = Editing().Find(Joined.Track);
	auto Moved = View->Data;
	Moved.StartPositionMeters.X += 0.01;
	FString Error;
	const auto New = URailwayTrackGeometryDefinition::BuildTrack(Moved, Error);
	const auto Torn = Editing().BrokenBy({{Joined.Track, New.get()}});
	TestTrue(TEXT("Torn at the port"), Torn.Num() == 1 && Torn[0].ToString().Contains(TEXT("port")));
	TestTrue(TEXT("Same geometry"), Editing().BrokenBy({{Joined.Track, View->Track.get()}}).IsEmpty());
	auto Path = A->Turnouts[0].Paths[0].Data;
	Path.ProfilePoints[0].ElevationMeters += 0.01;
	const auto NewPath = URailwayTrackGeometryDefinition::BuildTrack(Path, Error);
	TestTrue(TEXT("Torn by a path"), NewPath && !Editing().BrokenBy({{Path.SegmentId, NewPath.get()}}).IsEmpty());

	// The same turnout twice blocks every change, as with tracks.
	FText Why;
	TestTrue(TEXT("No copy"), Editing().CanEdit(Why));
	B->Turnouts.Add(A->Turnouts[0]);
	B->MarkChanged();
	TestTrue(TEXT("A copy"), !Editing().CanEdit(Why) && Why.ToString().Contains(TEXT("same turnout")));
	return true;
}

/** Tracks that cannot be read are not known to the tools. Changing the others could tear joints that nobody sees. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayTurnoutUnreadableTest, "Railway.Editor.Turnouts.Unreadable", RailwayTrackTest::TestFlags)
bool FRailwayTurnoutUnreadableTest::RunTest(const FString&)
{
	using namespace RailwayTurnoutTest;
	for (const TCHAR* Part : {TEXT("RailwayTurnoutFiles"), TEXT("Failed to load"), TEXT("cannot resolve")})
		for (const auto Level : {ELogVerbosity::Error, ELogVerbosity::Warning}) AddExpectedMessagePlain(Part, Level, EAutomationExpectedMessageFlags::Contains, -1);
	FBench Bench(*this);
	FFiles Files(*this);
	auto& Registry = IAssetRegistry::GetChecked();
	FRailwayPortState From;
	From.GaugeMeters = 1;
	From.CantReferenceWidthMeters = 1.065;
	const TStrongObjectPtr<URailwayTrackGeometryDefinition> Good(MakeAsset(Bench.Test.Route.Get()));
	const FName Track = AddTrackAt(*Good, From);
	Good->MarkChanged();
	Editing().Reread();
	FText Why;
	TestTrue(TEXT("Usable at first: ") + Why.ToString(), Editing().CanEdit(Why));

	const auto SaveTracks = [&](const TCHAR* Name, const FSoftObjectPath& Route)
	{
		const TStrongObjectPtr<UPackage> Package(CreatePackage(*FString::Printf(TEXT("/Temp/RailwayTurnoutFiles/%s_%s"), *FGuid::NewGuid().ToString(), Name)));
		auto* Asset = NewObject<URailwayTrackGeometryDefinition>(Package.Get(), Name, RF_Public | RF_Standalone | RF_Transactional);
		Asset->DefinitionId = FName(Name);
		Asset->DisplayName = INVTEXT("Synthetic tracks");
		Asset->Route = TSoftObjectPtr<URailwayRouteDefinition>(Route);
		AddTrackAt(*Asset, From);
		const bool bSaved = Files.Save(Asset, Name);
		Asset->Route.Reset(); // only the file counts
		Asset->ClearFlags(RF_Standalone);
		return bSaved;
	};
	const auto Damage = [&](const TCHAR* Name, int32 Keep)
	{
		TArray<uint8> Bytes;
		FFileHelper::LoadFileToArray(Bytes, *Files.File(Name));
		Bytes.SetNum(Keep < 0 ? FMath::Max(0, Bytes.Num() + Keep) : FMath::Min(Keep, Bytes.Num()));
		FFileHelper::SaveArrayToFile(Bytes, *Files.File(Name));
	};
	const auto Blocked = [&](const TCHAR* What, const TCHAR* Name)
	{
		const auto Before = Describe(*Good);
		const int32 Steps = UndoSteps();
		Editing().Reread();
		FText Reason;
		TestTrue(FString(What) + TEXT(": ") + Reason.ToString(), !Editing().CanEdit(Reason) && Reason.ToString().Contains(Name));
		AddInfo(Reason.ToString());
		FText Refusal;
		TestTrue(TEXT("No change"), !Editing().Split(Track, 10, Refusal) && !Refusal.IsEmpty() && Describe(*Good) == Before && UndoSteps() == Steps);
		TestTrue(TEXT("Named by the validation"), HasTrackIssue(TEXT("Track.Unreadable")));
	};

	// Known to the asset registry as a part of this route, but the content is gone.
	const FSoftObjectPath Route(Bench.Test.Route.Get());
	if (!SaveTracks(TEXT("Own"), Route) || !SaveTracks(TEXT("Foreign"), FSoftObjectPath(TEXT("/Game/RailwaySchemaFixture/Route.Route")))) return false;
	Registry.ScanFilesSynchronous({Files.File(TEXT("Own")), Files.File(TEXT("Foreign"))}, true);
	Damage(TEXT("Own"), 1500);
	Damage(TEXT("Foreign"), -16); // from the end: its header must stay readable, or nobody could tell that it belongs to another route
	Blocked(TEXT("Damaged content"), TEXT("Own"));
	const auto Remove = [&](const TCHAR* Name)
	{
		IFileManager::Get().Delete(*Files.File(Name));
		Registry.ScanFilesSynchronous({Files.File(Name)}, true);
		Registry.ScanPathsSynchronous({Files.Mount}, true);
		Editing().Reread();
	};
	Remove(TEXT("Own"));
	TestTrue(TEXT("Without it, and with a damaged file of another route: ") + Why.ToString(), Editing().CanEdit(Why));

	// Nothing of the file can be read, so the asset registry does not know it. An actor of the level needs it.
	FFileHelper::SaveStringToFile(TEXT("no package"), *Files.File(TEXT("Garbage")));
	auto* Actor = Bench.Test.World->SpawnActor<ARailwayTrackActor>();
	Actor->Geometry = TSoftObjectPtr<URailwayTrackGeometryDefinition>(FSoftObjectPath(Files.Mount + TEXT("Garbage.Garbage")));
	Blocked(TEXT("Damaged header, used in the level"), TEXT("Garbage"));
	{
		const TStrongObjectPtr<UPackage> Empty(CreatePackage(*(Files.Mount + TEXT("Garbage")))); // what an attempt to load it can leave behind
		Blocked(TEXT("Also after an attempt to load it"), TEXT("Garbage"));
	}
	Bench.Test.World->EditorDestroyActor(Actor, false);
	Editing().Reread();
	TestTrue(TEXT("Nobody needs it: ") + Why.ToString(), Editing().CanEdit(Why));

	// The same beside the saved route.
	auto* RouteAsset = Bench.Test.Route.Get();
	UPackage* Home = CreatePackage(*(Files.Mount + TEXT("Route")));
	const FString OldName = RouteAsset->GetName();
	UObject* OldOuter = RouteAsset->GetOuter();
	RouteAsset->Rename(TEXT("Route"), Home, REN_DontCreateRedirectors | REN_NonTransactional);
	ON_SCOPE_EXIT { RouteAsset->Rename(*OldName, OldOuter, REN_DontCreateRedirectors | REN_NonTransactional); };
	RouteAsset->SetFlags(RF_Public | RF_Standalone);
	FFileHelper::SaveStringToFile(TEXT("stands for the saved route"), *Files.File(TEXT("Route")));
	Good->Route = RouteAsset;
	Blocked(TEXT("Damaged header beside the route"), TEXT("Garbage"));
	IFileManager::Get().Delete(*Files.File(TEXT("Garbage")));
	Editing().Reread();
	TestTrue(TEXT("Restored: ") + Why.ToString(), Editing().CanEdit(Why) && Editing().Split(Track, 10, Why));
	RouteAsset->ClearFlags(RF_Standalone);
	return true;
}

/** Undo exchanges whole assets. A step from before a turnout must not remove it, nor tear its joints. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayTurnoutOldStepsTest, "Railway.Editor.Turnouts.OldSteps", RailwayTrackTest::TestFlags)
bool FRailwayTurnoutOldStepsTest::RunTest(const FString&)
{
	using namespace RailwayTurnoutTest;
	AddExpectedMessagePlain(TEXT("This step cannot be"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, -1);
	FBench Bench(*this);
	const TStrongObjectPtr<URailwayTurnoutDefinition> D(MakeDefinition());
	const TStrongObjectPtr<URailwayTrackGeometryDefinition> A(MakeAsset(Bench.Test.Route.Get())), B(MakeAsset(Bench.Test.Route.Get()));
	FRailwayPortState From;
	From.GaugeMeters = 1;
	From.CantReferenceWidthMeters = 1.065;
	const FName Track = AddTrackAt(*A, From);
	A->MarkChanged();
	Editing().Reread();
	Editing().SettleHistory();
	(*URailwayTrackEditing::Get()).Tracks();
	FTSTicker::GetCoreTicker().Tick(0); // begins to listen, as in a running editor
	FText Error;

	const auto All = [&] { auto Text = Describe(*A); Text.Append(Describe(*B)); return Text; };
	const auto Start = All();
	TestTrue(TEXT("Split: ") + Error.ToString(), Editing().Split(Track, 10, Error));
	const auto Halves = All();
	TestTrue(TEXT("Undo and redo without turnouts"), Undo() && All() == Start && Redo() && All() == Halves);

	// Added by a script, without a step.
	auto Place = MakePlace(0);
	Place.PositionMeters = {500, 500};
	const auto Turnout = Make(*this, *D, ERailwayTurnoutHand::Right, Place);
	const auto AddOutside = [&] { A->Turnouts.Add(Turnout); A->MarkChanged(); };
	const auto RemoveOutside = [&] { A->Turnouts.Reset(); A->TurnoutConnections.Reset(); A->MarkChanged(); };
	const auto IsRefused = [&](const TCHAR* What, TFunctionRef<bool()> Step)
	{
		const auto Before = All();
		const int32 Steps = UndoSteps(), Actors = Bench.Actors(), Length = GEditor->Trans->GetQueueLength();
		Step();
		FText Why;
		TestTrue(FString(What) + TEXT(": nothing can be changed in between"), !Editing().CanEdit(Why) && Why.ToString().Contains(TEXT("taken back")));
		Editing().SettleHistory();
		TestTrue(FString(What) + TEXT(": every value is back"), All() == Before);
		TestTrue(FString(What) + TEXT(": actors and history too"), Bench.Actors() == Actors && UndoSteps() == Steps && GEditor->Trans->GetQueueLength() == Length);
		TestFalse(FString(What) + TEXT(": no longer in between"), !Editing().CanEdit(Why) && Why.ToString().Contains(TEXT("taken back")));
	};
	AddOutside();
	IsRefused(TEXT("Undo"), [] { return Undo(); });
	IsRefused(TEXT("Undo again"), [] { return Undo(); });
	// Without the turnout the same step works: the history was not cleared.
	RemoveOutside();
	TestTrue(TEXT("Undo works again"), Undo() && All() == Start);
	AddOutside();
	IsRefused(TEXT("Redo"), [] { return Redo(); });
	RemoveOutside();
	TestTrue(TEXT("Redo works again"), Redo() && All() == Halves);

	// The ticker of the editor does the same.
	AddOutside();
	const auto WithTurnout = All();
	Undo();
	TestTrue(TEXT("Taken away for a moment"), A->Turnouts.IsEmpty());
	FTSTicker::GetCoreTicker().Tick(0);
	TestTrue(TEXT("Back with the next frame"), All() == WithTurnout);
	// An undo that cannot be repeated has nothing to go back to, so the values are put back.
	GEditor->UndoTransaction(false);
	Editing().SettleHistory();
	TestTrue(TEXT("Undo without redo"), All() == WithTurnout);

	// The joint lies in another asset than the step.
	RemoveOutside();
	{
		const FScopedTransaction Transaction(INVTEXT("New track"));
		B->Modify();
		AddTrackAt(*B, PortStates(Turnout, RailwayTurnoutNames::Through)[0]);
		B->MarkChanged();
	}
	AddOutside();
	Connect(*A, Turnout.TurnoutId, RailwayTurnoutNames::Through, B->Tracks[0].Data.SegmentId);
	A->MarkChanged();
	TestFalse(TEXT("Joint is valid"), HasTrackIssue(TEXT("Turnout.Connection")));
	const auto Before = All();
	Undo();
	TestTrue(TEXT("The track is away"), B->Tracks.IsEmpty() && HasTrackIssue(TEXT("Turnout.Connection")));
	Editing().SettleHistory();
	TestTrue(TEXT("Joint and track are back"), All() == Before && !HasTrackIssue(TEXT("Turnout.Connection")));

	// A step that knows the turnout, although an older one does not.
	{
		const FScopedTransaction Transaction(INVTEXT("Rename"));
		A->Modify();
		A->Turnouts[0].DisplayName = INVTEXT("Renamed");
		A->MarkChanged();
	}
	const auto Renamed = All();
	TestTrue(TEXT("Its undo and redo"), Undo() && All() == Before && Redo() && All() == Renamed && Undo());
	Editing().SettleHistory();
	TestTrue(TEXT("Still undone"), All() == Before);
	IsRefused(TEXT("The older one after it"), [] { return Undo(); });
	return true;
}
#endif
