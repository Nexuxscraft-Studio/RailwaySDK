// Inserting and removing turnouts, and changing the track beside them. All dimensions are synthetic.
#include "RailwayTurnoutTestTools.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "RailwayTrackRange.h"
#include "RailwayTurnoutPlacement.h"
#include "TrackUnreal/RailwayTrackConversion.h"

namespace RailwayTurnoutEditingTest
{
using namespace RailwayTurnoutTest;
using EEnd = ERailwayTrackEnd;
const FName Toe = RailwayTurnoutNames::Toe, Through = RailwayTurnoutNames::Through, Diverging = RailwayTurnoutNames::Diverging;
constexpr double D0 = 20; // through length of the synthetic turnout

struct FSetup
{
	FAutomationTestBase& Test;
	FBench Bench;
	TStrongObjectPtr<URailwayTurnoutDefinition> Definition;
	TStrongObjectPtr<URailwayTrackGeometryDefinition> A, B;
	TArray<FRailwayStationChange> Moved;
	int32 Broadcasts = 0;
	bool bLoadableVisuals = true;
	FDelegateHandle Handle;

	explicit FSetup(FAutomationTestBase& InTest) : Test(InTest), Bench(InTest), Definition(MakeDefinition()), A(MakeAsset(Bench.Test.Route.Get())), B(MakeAsset(Bench.Test.Route.Get()))
	{
		Handle = Editing().OnStationsChanged.AddLambda([this](const auto& C) { Moved = C; ++Broadcasts; });
		Changed();
		Editing().SettleHistory();
		FTSTicker::GetCoreTicker().Tick(0); // the history listens, as in a running editor
	}
	~FSetup() { Editing().OnStationsChanged.Remove(Handle); }
	void Changed()
	{
		A->MarkChanged();
		B->MarkChanged();
		Editing().Reread();
	}
	/** Straight of these lengths, one element for each. */
	FName Line(URailwayTrackGeometryDefinition& Asset, FVector2D Start, double Heading, double Grade, TArray<double> Lengths, double Z = 12.3)
	{
		FRailwayPortState From;
		From.Leaving.Position = {Start.X, Start.Y};
		From.Leaving.Heading = Heading;
		From.Leaving.Elevation = Z;
		From.Leaving.Grade = Grade;
		From.GaugeMeters = 1;
		From.CantReferenceWidthMeters = 1.065;
		double Total = 0;
		for (const double L : Lengths) Total += L;
		const FName Id = AddTrackAt(Asset, From, Total);
		auto& Track = *Asset.FindTrack(Id);
		Track.DisplayName = FText::Format(INVTEXT("Line {0}"), Asset.Tracks.Num());
		Track.Data.HorizontalElements[0].LengthMeters = Lengths[0];
		for (int32 I = 1; I < Lengths.Num(); ++I)
		{
			auto& E = Track.Data.HorizontalElements.AddDefaulted_GetRef();
			E.ElementId = FGuid::NewGuid();
			E.LengthMeters = Lengths[I];
		}
		return Id;
	}
	void Joint(URailwayTrackGeometryDefinition& Asset, FName X, EEnd EndX, FName Y, EEnd EndY) { Asset.Connections.Add({FGuid::NewGuid(), X, EndX, Y, EndY}); }

	TArray<FString> All() const
	{
		auto Text = Describe(*A);
		Text.Append(Describe(*B));
		return Text;
	}
	FRailwayTurnoutRequest Request(FName Track, double Station, bool bTowardsEnd = true, ERailwayTurnoutHand Hand = ERailwayTurnoutHand::Right) const
	{
		FRailwayTurnoutRequest R;
		R.Definition = Definition.Get();
		R.Track = Track;
		R.ToeStation = Station;
		R.bTowardsEnd = bTowardsEnd;
		R.Hand = Hand;
		return R;
	}
	FName Insert(const FString& What, const FRailwayTurnoutRequest& R)
	{
		const auto Plan = Editing().PlanInsertTurnout(R);
		for (const auto& P : Plan.Problems) Test.AddError(What + TEXT(": ") + P.ToString());
		FText Error;
		FName Id;
		Test.TestTrue(What + TEXT(": ") + Error.ToString(), Editing().InsertTurnout(Plan, Error, &Id));
		if (!Error.IsEmpty()) Test.AddError(What + TEXT(": ") + Error.ToString());
		return Id;
	}
	/** A step with exactly one undo, whose undo and redo give every bit back. Leaves it done. */
	bool Step(const FString& What, TFunctionRef<bool(FText&)> Change)
	{
		const auto Before = All();
		const int32 Steps = UndoSteps(), Sent = Broadcasts;
		FText Error;
		if (!Test.TestTrue(What, Change(Error)))
		{
			Test.AddError(What + TEXT(": ") + Error.ToString());
			return false;
		}
		const auto After = All();
		Test.TestTrue(What + TEXT(": one undo step"), UndoSteps() == Steps + 1 && Broadcasts <= Sent + 1);
		Clean(What);
		Test.TestTrue(What + TEXT(": undo gives every bit back"), Undo() && All() == Before && Bench.Actors() == Editing().Tracks().Num());
		Test.TestTrue(What + TEXT(": redo too"), Redo() && All() == After);
		Editing().SettleHistory();
		Test.TestTrue(What + TEXT(": nothing was refused"), All() == After);
		Clean(What + TEXT(" again"));
		return true;
	}
	void Refused(const FString& What, TFunctionRef<bool(FText&)> Change, const TCHAR* Part)
	{
		const auto Before = All();
		const int32 Steps = UndoSteps(), Actors = Bench.Actors(), Sent = Broadcasts;
		FText Error;
		const bool bDone = Change(Error);
		Test.TestTrue(What + TEXT(" is refused: ") + Error.ToString(), !bDone && Error.ToString().Contains(Part));
		Test.TestTrue(What + TEXT(": nothing changed"), All() == Before && UndoSteps() == Steps && Bench.Actors() == Actors && Broadcasts == Sent);
	}
	/** Every rule of the assets and the route, and one actor for each track. */
	void Clean(const FString& What)
	{
		for (const auto* Asset : {A.Get(), B.Get()})
		{
			TArray<FText> Errors;
			if (!Asset->Validate(Errors)) for (const auto& E : Errors) Test.AddError(What + TEXT(": ") + E.ToString());
		}
		TArray<FRailwayEditorIssue> Issues;
		Editing().Validate(Issues);
		for (const auto& I : Issues)
			if (I.Severity == ERailwayIssueSeverity::Error && (bLoadableVisuals || I.Code != TEXT("Track.Construction"))) Test.AddError(What + TEXT(": ") + I.Code.ToString() + TEXT(" ") + I.What.ToString());
		Test.TestEqual(What + TEXT(": actors"), Bench.Actors(), Editing().Tracks().Num());
	}
	const FRailwayJoint* At(const FRailwayJointEnd& End) const { return Editing().JointAt(End); }
	const FRailwayJoint* At(FName Turnout, FName Port) const { return Editing().JointAt(FRailwayTurnoutPort{Turnout, Port}); }
	bool Joined(FName Turnout, FName Port, FName Track, EEnd End) const
	{
		const auto* J = At(Turnout, Port);
		return J && J->Partner == FRailwayJointEnd(Track, End);
	}
	static const FRailwayTurnoutPath& Path(FName Turnout, FName To) { return *Editing().FindTurnout(Turnout)->Data.Paths.FindByPredicate([To](const auto& P) { return P.ToPort == To; }); }
};

struct FLine
{
	std::shared_ptr<const Railway::Track::FTrackAlignment> Track;
	FName Id;
};
inline FLine LineOf(FName Track) { return {Editing().Find(Track)->Track, Track}; }
inline std::shared_ptr<const Railway::Track::FTrackAlignment> BuildOf(const FRailwayAlignmentData& Data) { FString Error; return URailwayTrackGeometryDefinition::BuildTrack(Data, Error); }

/** Every place of the old track is where the messages say, on a track or on the through path. Returns the largest distance. */
inline double Moves(FAutomationTestBase& Test, const FString& What, const TArray<FRailwayStationChange>& Moved, const FLine& Old, int32* OutLost = nullptr)
{
	using namespace Railway::Track;
	double Worst = 0;
	int32 Lost = 0;
	const double L = Old.Track->GetHorizontalLength();
	for (int32 I = 0; I <= 400; ++I)
	{
		const double S = L * I / 400;
		bool bFound = false;
		for (const auto& M : Moved)
		{
			if (M.From != Old.Id || M.To.IsNone()) continue;
			const auto Now = Railway::Edit::MapStation(std::span(M.Pieces.GetData(), size_t(M.Pieces.Num())), S);
			if (!Now) continue;
			bFound = true;
			std::shared_ptr<const FTrackAlignment> New;
			if (const auto* View = Editing().Find(M.To)) New = View->Track;
			else
				for (const auto& T : Editing().Turnouts())
					for (const auto& P : T.Data.Paths)
						if (P.Data.SegmentId == M.To) New = BuildOf(P.Data);
			if (!Test.TestTrue(What + TEXT(": the target exists"), New != nullptr)) return 1;
			const auto X = Old.Track->EvaluateTrackFrame(FStation(S)).Value.ReferencePoint, Y = New->EvaluateTrackFrame(FStation(*Now), ETrackSide::After, EOutOfRangePolicy::Clamp).Value.ReferencePoint;
			Worst = FMath::Max(Worst, FMath::Sqrt(FMath::Square(X.X - Y.X) + FMath::Square(X.Y - Y.Y) + FMath::Square(X.Z - Y.Z)));
		}
		Lost += !bFound;
	}
	if (OutLost) *OutLost = Lost;
	else Test.TestEqual(What + TEXT(": every place is known"), Lost, 0);
	Test.TestTrue(FString::Printf(TEXT("%s: places stay (%g m)"), *What, Worst), Worst < 1e-8);
	return Worst;
}
}

/** Every place of the interval, both directions and hands, level and in a gradient, with neighbours at both ends. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayTurnoutInsertTest, "Railway.Editor.TurnoutEditing.Insert", RailwayTrackTest::TestFlags)
bool FRailwayTurnoutInsertTest::RunTest(const FString&)
{
	using namespace RailwayTurnoutEditingTest;
	for (const double Grade : {0., 0.02})
		for (const bool bTowardsEnd : {true, false})
			for (const auto Hand : {ERailwayTurnoutHand::Right, ERailwayTurnoutHand::Left})
				for (int32 Where = 0; Where < 4; ++Where) // inside, start, end, whole
				{
					const FString What = FString::Printf(TEXT("Grade %g, %s, hand %d, place %d"), Grade, bTowardsEnd ? TEXT("forward") : TEXT("backward"), int32(Hand), Where);
					FSetup S(*this);
					const double Heading = 0.7, L = Where == 3 ? D0 : 100;
					const FVector2D Dir(FMath::Cos(Heading), FMath::Sin(Heading)), P0(100.0 / 3, -20.0 / 7);
					const FName Before = S.Line(*S.A, P0 - Dir * 30, Heading, Grade, {30}, 12.3 - 30 * Grade);
					const FName Main = S.Line(*S.A, P0, Heading, Grade, {L});
					const FName Behind = S.Line(*S.A, P0 + Dir * L, Heading, Grade, {30}, 12.3 + L * Grade);
					S.Joint(*S.A, Before, EEnd::End, Main, EEnd::Start);
					S.Joint(*S.A, Main, EEnd::End, Behind, EEnd::Start);
					const FGuid IdBefore = S.A->Connections[0].ConnectionId, IdBehind = S.A->Connections[1].ConnectionId;
					S.Changed();
					FText Error;
					Editing().RestoreActors(Error);
					const auto Old = LineOf(Main);
					const FRailwayStoredTrack OldStored = *S.A->FindTrack(Main);
					const auto OldBefore = *S.A->FindTrack(Before), OldBehind = *S.A->FindTrack(Behind);
					const double S0 = Where == 1 || Where == 3 ? 0 : Where == 2 ? L - D0 : 37.3, S1 = S0 + D0;
					const auto Request = S.Request(Main, bTowardsEnd ? S0 : S1, bTowardsEnd, Hand);

					// A preview changes nothing.
					const auto Data = S.All();
					const int32 Steps = UndoSteps();
					const bool bDirty = S.A->GetPackage()->IsDirty();
					const auto Plan = Editing().PlanInsertTurnout(Request);
					for (const auto& P : Plan.Problems) AddError(What + TEXT(": ") + P.ToString());
					TestTrue(What + TEXT(": the plan changes nothing"), S.All() == Data && UndoSteps() == Steps && S.A->GetPackage()->IsDirty() == bDirty && S.Broadcasts == 0);
					TestTrue(What + TEXT(": interval"), FMath::IsNearlyEqual(Plan.From, S0, 1e-9) && FMath::IsNearlyEqual(Plan.To, S1, 1e-9));

					FName T;
					if (!S.Step(What, [&](FText& E) { return Editing().InsertTurnout(Plan, E, &T); })) continue;
					Moves(*this, What, S.Moved, Old);
					const auto* View = Editing().FindTurnout(T);
					if (!TestNotNull(What + TEXT(": turnout"), View)) continue;
					TestTrue(What + TEXT(": in the asset of the track"), View->Asset == S.A.Get() && S.B->Turnouts.IsEmpty() && View->Data.Hand == Hand);
					TestEqual(What + TEXT(": tracks"), Editing().Tracks().Num(), Where == 0 ? 4 : Where == 3 ? 2 : 3);
					// Which port is on which side
					const FName Low = bTowardsEnd ? Toe : Through, High = bTowardsEnd ? Through : Toe;
					TestTrue(What + TEXT(": the branch is open"), !S.At(T, Diverging));
					const auto* AtLow = S.At(T, Low);
					const auto* AtHigh = S.At(T, High);
					if (!TestTrue(What + TEXT(": both sides are connected"), AtLow && AtHigh)) continue;
					if (Where == 0 || Where == 2)
						TestTrue(What + TEXT(": the first rest keeps the ID"), AtLow->Partner == FRailwayJointEnd(Main, EEnd::End) && S.At({Main, EEnd::Start})->ConnectionId == IdBefore && Editing().Find(Main)->Data.StartHeadingRadians == OldStored.Data.StartHeadingRadians);
					else TestTrue(What + TEXT(": the old joint is at the port"), AtLow->ConnectionId == IdBefore && AtLow->Partner == FRailwayJointEnd(Before, EEnd::End));
					if (Where == 0) TestTrue(What + TEXT(": the second rest is new"), AtHigh->Partner.Track != Main && AtHigh->Partner.End == EEnd::Start && S.At({AtHigh->Partner.Track, EEnd::End})->ConnectionId == IdBehind);
					else if (Where == 1) TestTrue(What + TEXT(": the only rest keeps the ID"), AtHigh->Partner == FRailwayJointEnd(Main, EEnd::Start) && S.At({Main, EEnd::End})->ConnectionId == IdBehind);
					else TestTrue(What + TEXT(": the other old joint is at the port"), AtHigh->ConnectionId == IdBehind && AtHigh->Partner == FRailwayJointEnd(Behind, EEnd::Start));
					if (Where == 3) TestNull(What + TEXT(": the track is gone"), Editing().Find(Main));
					TestTrue(What + TEXT(": neighbours are not moved"), FRailwayStoredTrack::StaticStruct()->CompareScriptStruct(&OldBefore, S.A->FindTrack(Before), 0) && FRailwayStoredTrack::StaticStruct()->CompareScriptStruct(&OldBehind, S.A->FindTrack(Behind), 0));
					// Paths: same start bit by bit, and what the definition says.
					const auto &Main0 = S.Path(T, Through).Data, &Branch = S.Path(T, Diverging).Data;
					TestTrue(What + TEXT(": one start"), Main0.StartPositionMeters == Branch.StartPositionMeters && Main0.StartHeadingRadians == Branch.StartHeadingRadians && Main0.ProfilePoints[0].ElevationMeters == Branch.ProfilePoints[0].ElevationMeters);
					FRailwayFindings Findings;
					CheckTurnout(View->Data, Findings);
					for (const auto& F : Findings.Items) if (F.Kind <= ERailwayCheckKind::Unsupported) AddError(What + TEXT(": ") + F.Message.ToString());
					const auto Difference = CompareWithDefinition(View->Data, *S.Definition, Findings);
					TestTrue(What + TEXT(": as defined"), Difference && !Difference->bDiffers);
					// The branch leaves to the hand seen from Toe.
					const auto End = Editing().LookAt(FRailwayTurnoutPort{T, Diverging})->Leaving(), From = Editing().LookAt(FRailwayTurnoutPort{T, Toe})->Leaving();
					const double Travel = From.Heading + UE_DOUBLE_PI, Side = -FMath::Sin(Travel) * (End.Position.X - From.Position.X) + FMath::Cos(Travel) * (End.Position.Y - From.Position.Y);
					const double Expected = Branch.HorizontalElements[1].StartCurvaturePerMeter;
					TestTrue(What + TEXT(": side"), FMath::Abs(Side) > 0.5 && Side * Expected > 0 && (Expected > 0) == (Hand == ERailwayTurnoutHand::Right));
				}
	return true;
}

/** Longer than the track, at its end, behind it, without a track, in a ring, over several assets, one directly behind the other. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayTurnoutInsertMoreTest, "Railway.Editor.TurnoutEditing.InsertMore", RailwayTrackTest::TestFlags)
bool FRailwayTurnoutInsertMoreTest::RunTest(const FString&)
{
	using namespace RailwayTurnoutEditingTest;
	FText Error;
	// Partly or completely behind an open end, both ends, both directions.
	for (const bool bTowardsEnd : {true, false})
		for (const bool bAtEnd : {true, false})
			for (const double Over : {5.5, D0})
			{
				const FString What = FString::Printf(TEXT("%s end, %s, %g m over"), bAtEnd ? TEXT("Behind the") : TEXT("Before the"), bTowardsEnd ? TEXT("forward") : TEXT("backward"), Over);
				FSetup S(*this);
				const FName Main = S.Line(*S.A, {10, 20}, 1.1, -0.015, {40, 60});
				S.Changed();
				Editing().RestoreActors(Error);
				const auto Old = LineOf(Main);
				const auto OldStored = *S.A->FindTrack(Main);
				const double S0 = bAtEnd ? 100 + Over - D0 : -Over;
				const auto Plan = Editing().PlanInsertTurnout(S.Request(Main, bTowardsEnd ? S0 : S0 + D0, bTowardsEnd));
				for (const auto& P : Plan.Problems) AddError(What + TEXT(": ") + P.ToString());
				FName T;
				if (!S.Step(What, [&](FText& E) { return Editing().InsertTurnout(Plan, E, &T); })) continue;
				const FName Near = bAtEnd == bTowardsEnd ? Toe : Through;
				TestTrue(What + TEXT(": one joint"), S.Joined(T, Near, Main, bAtEnd ? EEnd::End : EEnd::Start) && !S.At(T, Near == Toe ? Through : Toe) && Editing().Tracks().Num() == 1);
				if (Over == D0) TestTrue(What + TEXT(": the track stays bit by bit"), Plan.bAtEnd && S.Moved.IsEmpty() && FRailwayStoredTrack::StaticStruct()->CompareScriptStruct(&OldStored, S.A->FindTrack(Main), 0));
				else Moves(*this, What, S.Moved, Old);
				// The new part goes on straight with the same gradient.
				const auto Far = Editing().LookAt(FRailwayTurnoutPort{T, Near == Toe ? Through : Toe})->Leaving();
				const double Reach = bAtEnd ? 100 + Over : -Over;
				TestTrue(What + TEXT(": place of the open port"), FMath::Abs(Far.Position.X - (10 + Reach * FMath::Cos(1.1))) < 1e-9 && FMath::Abs(Far.Position.Y - (20 + Reach * FMath::Sin(1.1))) < 1e-9 && FMath::Abs(Far.Elevation - (12.3 - 0.015 * Reach)) < 1e-9);
			}
	{
		// Longer at both ends: the track disappears in the turnout.
		FSetup S(*this);
		const FName Main = S.Line(*S.A, {0, 0}, 0, 0.01, {12});
		S.Changed();
		Editing().RestoreActors(Error);
		const auto Old = LineOf(Main);
		const auto Plan = Editing().PlanInsertTurnout(S.Request(Main, -3));
		S.Step(TEXT("Longer than the track"), [&](FText& E) { return Editing().InsertTurnout(Plan, E); });
		Moves(*this, TEXT("Longer than the track"), S.Moved, Old);
		TestTrue(TEXT("Only the turnout remains"), Editing().Tracks().IsEmpty() && Editing().Turnouts().Num() == 1 && S.A->TurnoutConnections.IsEmpty());
	}
	{
		// Free, then a branch laid from a port, then the next turnout directly at the first one.
		FSetup S(*this);
		auto R = S.Request(NAME_None, 0);
		R.Place = MakePlace(0.01);
		R.Name = INVTEXT("Named");
		FName T;
		auto Plan = Editing().PlanInsertTurnout(R);
		S.Step(TEXT("Free"), [&](FText& E) { return Editing().InsertTurnout(Plan, E, &T); });
		TestTrue(TEXT("Free: all open"), Editing().Tracks().IsEmpty() && !S.At(T, Toe) && !S.At(T, Through) && !S.At(T, Diverging) && Editing().FindTurnout(T)->Name().ToString() == TEXT("Named"));
		R.Place = {{0, 500}, 0, 1};
		TestTrue(TEXT("Usual width without one"), Editing().PlanInsertTurnout(R).IsValid() && Editing().PlanInsertTurnout(R).Turnout.Paths[0].Data.CantReferenceWidthMeters == URailwayTrackEditing::DefaultRailCentres(1));
		// A track between two turnouts that is used up completely: port to port.
		FSetup S2(*this);
		const FName Main = S2.Line(*S2.A, {0, 0}, 0.3, 0.01, {60});
		S2.Changed();
		Editing().RestoreActors(Error);
		const FName First = S2.Insert(TEXT("First"), S2.Request(Main, 0));
		const auto Second = Editing().PlanInsertTurnout(S2.Request(Main, 20, false));
		S2.Step(TEXT("Directly behind"), [&](FText& E) { return Editing().InsertTurnout(Second, E); });
		const auto* J = S2.At(First, Through);
		TestTrue(TEXT("Port to port"), J && J->Partner == FRailwayJointEnd(FRailwayTurnoutPort{Second.Turnout.TurnoutId, Through}) && S2.Joined(Second.Turnout.TurnoutId, Toe, Main, EEnd::Start));
		const auto Third = Editing().PlanInsertTurnout(S2.Request(Main, 0));
		S2.Step(TEXT("Uses up the rest"), [&](FText& E) { return Editing().InsertTurnout(Third, E); });
		TestTrue(TEXT("Three turnouts without track"), Editing().Tracks().IsEmpty() && S2.At(Second.Turnout.TurnoutId, Toe)->Partner == FRailwayJointEnd(FRailwayTurnoutPort{Third.Turnout.TurnoutId, Toe}));
	}
	for (const double At : {15., 0.})
	{
		// A ring: its joint with itself goes to the second rest, or to the port.
		FSetup S(*this);
		const FName Ring = S.Line(*S.A, {0, 0}, 0, 0, {60});
		auto& Data = S.A->FindTrack(Ring)->Data;
		const double Half = UE_DOUBLE_PI * 50;
		for (const double L : {Half, 60., Half})
		{
			auto& E = Data.HorizontalElements.AddDefaulted_GetRef();
			E.ElementId = FGuid::NewGuid();
			E.LengthMeters = L;
			if (L == Half)
			{
				E.Type = ERailwayHorizontalElementType::Arc;
				E.StartCurvaturePerMeter = E.EndCurvaturePerMeter = 1. / 50;
			}
		}
		Data.ProfilePoints.Last().StationMeters = Data.CantPoints.Last().StationMeters = 60 + Half + 60 + Half;
		S.Joint(*S.A, Ring, EEnd::End, Ring, EEnd::Start);
		const FGuid Id = S.A->Connections[0].ConnectionId;
		S.Changed();
		Editing().RestoreActors(Error);
		S.Clean(TEXT("Ring"));
		const auto Old = LineOf(Ring);
		const auto Before = S.All();
		const auto Plan = Editing().PlanInsertTurnout(S.Request(Ring, At));
		for (const auto& P : Plan.Problems) AddError(P.ToString());
		FName T;
		S.Step(TEXT("Ring"), [&](FText& E) { return Editing().InsertTurnout(Plan, E, &T); });
		Moves(*this, TEXT("Ring"), S.Moved, Old);
		if (At > 0)
		{
			const auto* J = S.At({Ring, EEnd::Start});
			TestTrue(TEXT("Joint between both rests"), J && J->ConnectionId == Id && J->Partner.Track != Ring && J->Partner.End == EEnd::End && S.Joined(T, Through, J->Partner.Track, EEnd::Start) && S.Joined(T, Toe, Ring, EEnd::End));
		}
		else TestTrue(TEXT("Joint at the port"), S.At(T, Toe) && S.At(T, Toe)->ConnectionId == Id && S.Joined(T, Toe, Ring, EEnd::End) && S.Joined(T, Through, Ring, EEnd::Start));
		// Removing it closes the ring again.
		const auto Now = S.Step(TEXT("Remove from the ring"), [&](FText& E) { return Editing().RemoveTurnout(T, E); });
		TestTrue(TEXT("Closed"), Now && Editing().Tracks().Num() == 1 && Editing().Turnouts().IsEmpty() && Editing().Tracks()[0].Id == Ring);
		const auto* J = S.At({Ring, EEnd::Start});
		TestTrue(TEXT("With itself"), J && J->Partner == FRailwayJointEnd(Ring, EEnd::End));
		TestTrue(TEXT("Same length"), FMath::Abs(Editing().Find(Ring)->Track->GetHorizontalLength() - Old.Track->GetHorizontalLength()) < 1e-9);
	}
	{
		// The neighbours and their joints are in another asset.
		FSetup S(*this);
		const FName Before = S.Line(*S.B, {-30, 0}, 0, 0, {30}), Main = S.Line(*S.A, {0, 0}, 0, 0, {D0}), Behind = S.Line(*S.B, {D0, 0}, 0, 0, {30});
		S.Joint(*S.B, Before, EEnd::End, Main, EEnd::Start);
		S.Joint(*S.A, Main, EEnd::End, Behind, EEnd::Start);
		const FGuid X = S.B->Connections[0].ConnectionId, Y = S.A->Connections[0].ConnectionId;
		S.Changed();
		Editing().RestoreActors(Error);
		const auto Plan = Editing().PlanInsertTurnout(S.Request(Main, 0));
		FName T;
		S.Step(TEXT("Several assets"), [&](FText& E) { return Editing().InsertTurnout(Plan, E, &T); });
		TestTrue(TEXT("Joints go to the asset of the turnout"), S.B->Connections.IsEmpty() && S.A->Connections.IsEmpty() && S.A->TurnoutConnections.Num() == 2 && S.At(T, Toe)->ConnectionId == X && S.At(T, Through)->ConnectionId == Y);
		S.Step(TEXT("Remove over several assets"), [&](FText& E) { return Editing().RemoveTurnout(T, E); });
		TestTrue(TEXT("One track in the asset of the first"), Editing().Tracks().Num() == 1 && Editing().Tracks()[0].Id == Before && S.A->Tracks.IsEmpty() && S.B->Tracks.Num() == 1 && FMath::Abs(Editing().Tracks()[0].Track->GetHorizontalLength() - 80) < 1e-9);
	}
	{
		// Far from the origin.
		FSetup S(*this);
		const FName Main = S.Line(*S.A, {350000.123, 560000.456}, 2.2, 0.02, {5000});
		S.Changed();
		Editing().RestoreActors(Error);
		const auto Plan = Editing().PlanInsertTurnout(S.Request(Main, 4321.0123, false, ERailwayTurnoutHand::Left));
		for (const auto& P : Plan.Problems) AddError(P.ToString());
		FName T;
		const auto Old = LineOf(Main);
		S.Step(TEXT("Far away"), [&](FText& E) { return Editing().InsertTurnout(Plan, E, &T); });
		Moves(*this, TEXT("Far away"), S.Moved, Old);
		S.Step(TEXT("Remove far away"), [&](FText& E) { return Editing().RemoveTurnout(T, E); });
	}
	return true;
}

/** What is not possible has a reason and changes nothing. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayTurnoutInsertRefusedTest, "Railway.Editor.TurnoutEditing.InsertRefused", RailwayTrackTest::TestFlags)
bool FRailwayTurnoutInsertRefusedTest::RunTest(const FString&)
{
	using namespace RailwayTurnoutEditingTest;
	FText Error;
	FSetup S(*this);
	const FName Main = S.Line(*S.A, {0, 0}, 0, 0, {100, 50}), Next = S.Line(*S.B, {150, 0}, 0, 0, {40});
	S.Joint(*S.A, Main, EEnd::End, Next, EEnd::Start);
	// Straight, arc, straight; a vertical curve from 20 to 40; cant in the arc.
	const FName Other = S.Line(*S.A, {0, 300}, 0, 0, {80, 30, 60});
	{
		auto& Data = S.A->FindTrack(Other)->Data;
		Data.HorizontalElements[1].Type = ERailwayHorizontalElementType::Arc;
		Data.HorizontalElements[1].StartCurvaturePerMeter = Data.HorizontalElements[1].EndCurvaturePerMeter = 1. / 300;
		Data.ProfilePoints = {{0, 5, 0}, {30, 5, 20}, {170, 5 + 140 * 0.01, 0}};
		Data.CantPoints = {{0, 0}, {80, 0}, {110, 0.02}, {170, 0.02}};
	}
	S.Changed();
	Editing().RestoreActors(Error);
	S.Clean(TEXT("Before"));
	const auto Refused = [&](const TCHAR* What, const FRailwayTurnoutRequest& R, const TCHAR* Part)
	{
		S.Refused(What, [&](FText& E) { return Editing().InsertTurnout(Editing().PlanInsertTurnout(R), E); }, Part);
	};
	Refused(TEXT("Over a joint"), S.Request(Main, 140), TEXT("Join both tracks first"));
	Refused(TEXT("Behind a joint"), S.Request(Main, 150), TEXT("Join both tracks first"));
	Refused(TEXT("Over a joint, turned"), S.Request(Next, 5, false), TEXT("Join both tracks first"));
	Refused(TEXT("Rest too short"), S.Request(Main, 0.0005), TEXT("end of the track"));
	Refused(TEXT("Rest too short behind"), S.Request(Main, 129.9995), TEXT("end of the track"));
	Refused(TEXT("Beside a border"), S.Request(Main, 100.0004), TEXT("1 mm beside"));
	Refused(TEXT("Beside the track"), S.Request(Main, -30), TEXT("not touch"));
	Refused(TEXT("Not a number"), S.Request(Main, std::numeric_limits<double>::quiet_NaN()), TEXT("not a number"));
	Refused(TEXT("Unknown track"), S.Request(TEXT("Other"), 10), TEXT("valid track"));
	Refused(TEXT("In an arc"), S.Request(Other, 85), TEXT("curve or transition"));
	Refused(TEXT("Partly in an arc"), S.Request(Other, 65), TEXT("curve or transition"));
	Refused(TEXT("In a vertical curve"), S.Request(Other, 15), TEXT("gradient is constant"));
	Refused(TEXT("In cant"), S.Request(Other, 130), TEXT("cant"));
	Refused(TEXT("Behind an end with cant"), S.Request(Other, 170), TEXT("cant"));
	{
		auto R = S.Request(Main, 10);
		R.Definition = nullptr;
		Refused(TEXT("No definition"), R, TEXT("definition"));
		R = S.Request(Main, 10);
		R.Hand = ERailwayTurnoutHand(7);
		Refused(TEXT("Unknown hand"), R, TEXT("side of the branch"));
		const TStrongObjectPtr<URailwayTurnoutDefinition> Wide(MakeDefinition());
		Wide->GaugeMeters = 1.435;
		R = S.Request(Main, 10);
		R.Definition = Wide.Get();
		Refused(TEXT("Gauge"), R, TEXT("1435"));
		Wide->GaugeMeters = 1;
		Wide->RadiusMeters = -1;
		R.Definition = Wide.Get();
		TestFalse(TEXT("Invalid definition"), Editing().PlanInsertTurnout(R).IsValid());
	}
	// A vertical curve may end exactly at the border.
	const auto AtCurve = Editing().PlanInsertTurnout(S.Request(Other, 40));
	S.Step(TEXT("Beside a vertical curve"), [&](FText& E) { return Editing().InsertTurnout(AtCurve, E); });

	// A plan is only good for the data it was made from.
	const auto Outdated = [&](const TCHAR* What, TFunctionRef<void()> Change)
	{
		const auto Plan = Editing().PlanInsertTurnout(S.Request(Main, 20));
		TestTrue(TEXT("Possible at first"), Plan.IsValid());
		Change();
		S.Refused(What, [&](FText& E) { return Editing().InsertTurnout(Plan, E); }, TEXT("in the meantime"));
	};
	Outdated(TEXT("Joint removed"), [&] { Editing().Disconnect({Next}, Error); });
	Outdated(TEXT("Joint added"), [&] { Editing().Connect(Editing().OpenPairs(), Error); });
	Outdated(TEXT("Name changed"), [&] { Editing().SetName({RailwaySelection::Track, Main.ToString()}, INVTEXT("New name"), Error); });
	Outdated(TEXT("Definition changed"), [&] { S.Definition->RadiusMeters = 101; });
	Outdated(TEXT("Track cut"), [&] { Editing().Split(Main, 70, Error); });
	Outdated(TEXT("Track deleted"), [&] { Editing().Delete({{RailwaySelection::Track, Main.ToString()}}, Error); });
	Undo();
	const auto Plan = Editing().PlanInsertTurnout(S.Request(Main, 20));
	TestTrue(TEXT("Inserted"), Editing().InsertTurnout(Plan, Error));
	S.Refused(TEXT("The same plan again"), [&](FText& E) { return Editing().InsertTurnout(Plan, E); }, TEXT("in the meantime"));
	S.Refused(TEXT("An empty plan"), [&](FText& E) { return Editing().InsertTurnout({}, E); }, TEXT(""));
	return true;
}

/** A change that fails after the data were touched, in every way it can. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayTurnoutRollbackTest, "Railway.Editor.TurnoutEditing.Rollback", RailwayTrackTest::TestFlags)
bool FRailwayTurnoutRollbackTest::RunTest(const FString&)
{
	using namespace RailwayTurnoutEditingTest;
	FText Error;
	FSetup S(*this);
	const FName Before = S.Line(*S.B, {-30, 0}, 0, 0, {30}), Main = S.Line(*S.A, {0, 0}, 0, 0, {100});
	S.Joint(*S.B, Before, EEnd::End, Main, EEnd::Start);
	S.Changed();
	Editing().RestoreActors(Error);
	S.A->GetPackage()->SetDirtyFlag(false);
	const auto Good = Editing().PlanInsertTurnout(S.Request(Main, 0));
	const auto Damaged = [&](const TCHAR* What, TFunctionRef<void(FRailwayTurnoutInsertPlan&)> Damage, const TCHAR* Part)
	{
		auto Plan = Good;
		Damage(Plan);
		S.Refused(What, [&](FText& E) { return Editing().InsertTurnout(Plan, E); }, Part);
		TestFalse(FString(What) + TEXT(": the package is not dirty"), S.A->GetPackage()->IsDirty());
		S.Clean(What);
	};
	// The plan is a plain struct. Whatever is in it, the last check looks at the result.
	Damaged(TEXT("Moved rest"), [](auto& P) { P.Rests[0].Data.StartPositionMeters.X += 0.01; }, TEXT("not possible"));
	Damaged(TEXT("Moved turnout"), [](auto& P) { for (auto& Path : P.Turnout.Paths) Path.Data.StartPositionMeters.Y += 0.01; }, TEXT("not possible"));
	Damaged(TEXT("Damaged path"), [](auto& P) { P.Turnout.Paths[1].Data.HorizontalElements.Reset(); }, TEXT("not possible"));
	Damaged(TEXT("Paths that do not meet"), [](auto& P) { P.Turnout.Paths[1].Data.StartHeadingRadians += 0.1; }, TEXT("not possible"));
	Damaged(TEXT("Damaged rest"), [](auto& P) { P.Rests[0].Data.HorizontalElements[0].LengthMeters = -1; }, TEXT("not possible"));
	Damaged(TEXT("The same end twice"), [](auto& P) { P.EndAtFrom = P.EndAtTo; }, TEXT("not possible"));
	S.Step(TEXT("The undamaged plan"), [&](FText& E) { return Editing().InsertTurnout(Good, E); });
	const FName T = Good.Turnout.TurnoutId;
	S.Step(TEXT("Remove"), [&](FText& E) { return Editing().RemoveTurnout(T, E); });
	S.Refused(TEXT("Remove again"), [&](FText& E) { return Editing().RemoveTurnout(T, E); }, TEXT("does not exist"));
	S.Refused(TEXT("Delete again"), [&](FText& E) { return Editing().DeleteTurnout(T, E); }, TEXT("does not exist"));
	return true;
}

/** Sections, names, parallel groups, constructions and places in tools. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayTurnoutCarriedTest, "Railway.Editor.TurnoutEditing.Carried", RailwayTrackTest::TestFlags)
bool FRailwayTurnoutCarriedTest::RunTest(const FString&)
{
	using namespace RailwayTurnoutEditingTest;
	FText Error;
	FSetup S(*this);
	S.bLoadableVisuals = false; // only the references count here
	const FName Main = S.Line(*S.A, {0, 0}, 0, 0, {30, 5, 5, 60});
	const TSoftObjectPtr<URailwayTrackVisualDefinition> X(FSoftObjectPath(TEXT("/Game/None/X.X"))), Y(FSoftObjectPath(TEXT("/Game/None/Y.Y"))), Z(FSoftObjectPath(TEXT("/Game/None/Z.Z")));
	FGuid Across = FGuid::NewGuid(), InsideId = FGuid::NewGuid(), BehindId = FGuid::NewGuid();
	{
		auto& T = *S.A->FindTrack(Main);
		const auto& E = T.Data.HorizontalElements;
		T.Sections = {{Across, INVTEXT("Front"), E[0].ElementId, E[0].ElementId}, {InsideId, INVTEXT("Inside"), E[1].ElementId, E[2].ElementId}, {BehindId, INVTEXT("Behind"), E[3].ElementId, E[3].ElementId}};
		T.Visual = X;
		T.VisualChanges.SetNum(2);
		T.VisualChanges[0].StationMeters = 32;
		T.VisualChanges[0].Visual = Y;
		T.VisualChanges[1].StationMeters = 70;
		T.VisualChanges[1].Visual = Z;
		T.ParallelGroup = FGuid::NewGuid();
		T.ParallelOffsetMeters = 4;
		T.DisplayName = INVTEXT("Main");
	}
	S.Changed();
	Editing().RestoreActors(Error);
	const auto Old = *S.A->FindTrack(Main);
	const auto OldLine = LineOf(Main);
	FName T;
	const auto Plan = Editing().PlanInsertTurnout(S.Request(Main, 25));
	const auto Says = [](const TArray<FText>& Notes, const TCHAR* Part) { return Notes.ContainsByPredicate([Part](const auto& N) { return N.ToString().Contains(Part); }); };
	TestTrue(TEXT("Notes"), Says(Plan.Notes, TEXT("'Inside'")) && Says(Plan.Notes, TEXT("construction")));
	S.Step(TEXT("Carried"), [&](FText& E) { return Editing().InsertTurnout(Plan, E, &T); });
	{
		const auto &First = S.A->Tracks[0], &Second = S.A->Tracks[1];
		TestTrue(TEXT("Names"), First.DisplayName.ToString() == TEXT("Main") && Second.DisplayName.ToString() == TEXT("Main (2)"));
		TestTrue(TEXT("Groups"), First.ParallelGroup == Old.ParallelGroup && Second.ParallelGroup == Old.ParallelGroup && Second.ParallelOffsetMeters == 4);
		TestTrue(TEXT("Sections"), First.Sections.Num() == 1 && First.Sections[0].SectionId == Across && Second.Sections.Num() == 1 && Second.Sections[0].SectionId == BehindId);
		TestTrue(TEXT("Constructions"), First.Visual == X && First.VisualChanges.IsEmpty() && Second.Visual == Y && Second.VisualChanges.Num() == 1 && FMath::Abs(Second.VisualChanges[0].StationMeters - 25) < 1e-9 && Second.VisualChanges[0].Visual == Z);
		// A place exactly at a border belongs to the track.
		const auto Place = [&](double Station)
		{
			TPair<FName, double> Found;
			for (const auto& M : S.Moved)
				if (const auto Now = Railway::Edit::MapStation(std::span(M.Pieces.GetData(), size_t(M.Pieces.Num())), Station)) Found = {M.To, *Now};
			return Found;
		};
		TestTrue(TEXT("Borders"), Place(25) == TPair<FName, double>(First.Data.SegmentId, 25) && Place(45) == TPair<FName, double>(Second.Data.SegmentId, 0));
		TestTrue(TEXT("Inside"), Place(35).Key == S.Path(T, Through).Data.SegmentId);
	}
	S.Step(TEXT("Carried and removed"), [&](FText& E) { return Editing().RemoveTurnout(T, E); });
	{
		const auto& Now = S.A->Tracks[0];
		TestTrue(TEXT("One track with its ID, name and group"), S.A->Tracks.Num() == 1 && Now.Data.SegmentId == Main && Now.DisplayName.EqualTo(Old.DisplayName) && Now.ParallelGroup == Old.ParallelGroup && Now.ParallelOffsetMeters == 4);
		TestTrue(TEXT("The middle belongs to no section"), Now.Sections.Num() == 2 && Now.Sections[0].SectionId == Across && Now.Sections[1].SectionId == BehindId && Now.FindElement(Now.Sections[0].LastElement) == 0 && Now.FindElement(Now.Sections[1].FirstElement) == Now.Data.HorizontalElements.Num() - 1 && Now.Data.HorizontalElements.Num() > 2);
		TestTrue(TEXT("The construction before the turnout goes on through it"), Now.Visual == X && Now.VisualChanges.Num() == 2 && FMath::Abs(Now.VisualChanges[0].StationMeters - 45) < 1e-9 && Now.VisualChanges[0].Visual == Y);
	}

	// One section over everything continues on both sides.
	FSetup S2(*this);
	const FName One = S2.Line(*S2.A, {0, 0}, 0, 0, {100});
	auto& Stored = *S2.A->FindTrack(One);
	Stored.Sections = {{Across, INVTEXT("All"), Stored.Data.HorizontalElements[0].ElementId, Stored.Data.HorizontalElements[0].ElementId}};
	S2.Changed();
	Editing().RestoreActors(Error);
	const FName T2 = S2.Insert(TEXT("Section across"), S2.Request(One, 40));
	TestTrue(TEXT("Two sections"), S2.A->Tracks[0].Sections.Num() == 1 && S2.A->Tracks[0].Sections[0].SectionId == Across && S2.A->Tracks[1].Sections.Num() == 1 && S2.A->Tracks[1].Sections[0].SectionId != Across);
	S2.Clean(TEXT("Section across"));
	S2.Step(TEXT("Section across, removed"), [&](FText& E) { return Editing().RemoveTurnout(T2, E); });
	TestEqual(TEXT("Still two"), S2.A->Tracks[0].Sections.Num(), 2);
	return true;
}

/** Everything that changes a track, beside a turnout. */
IMPLEMENT_COMPLEX_AUTOMATION_TEST(FRailwayTurnoutBesideTest, "Railway.Editor.TurnoutEditing.Beside", RailwayTrackTest::TestFlags)
void FRailwayTurnoutBesideTest::GetTests(TArray<FString>& Names, TArray<FString>& Commands) const
{
	Names = {TEXT("Level"), TEXT("Gradient")};
	Commands = {TEXT("0"), TEXT("0.01")};
}
bool FRailwayTurnoutBesideTest::RunTest(const FString& Command)
{
	using namespace RailwayTurnoutEditingTest;
	using namespace Railway::Track;
	const double Grade = FCString::Atod(*Command);
	FText Error;
	FSetup S(*this);
	const FName Main = S.Line(*S.A, {0, 0}, 0.4, Grade, {100});
	S.Changed();
	Editing().RestoreActors(Error);
	const FName T = S.Insert(TEXT("Insert"), S.Request(Main, 40));
	const FName Second = S.At(T, Through)->Partner.Track;
	const auto Turnout = Editing().FindTurnout(T)->Data;
	const auto Untouched = [&](const TCHAR* What) { TestTrue(FString(What) + TEXT(": the turnout stays"), FRailwayStoredTurnout::StaticStruct()->CompareScriptStruct(&Turnout, S.A->FindTurnout(T), 0)); };
	const auto DescOf = [](FName Id) { FTrackAlignmentDesc D; TArray<FText> E; Unreal::ToDesc(Editing().Find(Id)->Data, D, E); return D; };
	const auto Apply = [&](FName Id, const FTrackAlignmentDesc& New, FText& E)
	{
		const double L = Editing().Find(Id)->Track->GetHorizontalLength();
		return Editing().Apply({{Id, Editing().Find(Id)->Data, New, {{0, L, 0, Railway::Edit::LengthOf(New)}}}}, INVTEXT("Change"), E);
	};

	const auto At = Editing().LookAt(FRailwayTurnoutPort{T, Diverging})->Leaving();
	if (Grade == 0)
	{
		// Laying from the branch, as with the mouse: it begins at the port and is connected.
		FHand Hand{*this};
		TestTrue(TEXT("Start at the branch"), Hand.Click(At.Position.X, At.Position.Y));
		const int32 Steps = UndoSteps();
		TestTrue(TEXT("Lay it"), Hand.Click(At.Position.X + 40 * FMath::Cos(At.Heading), At.Position.Y + 40 * FMath::Sin(At.Heading)));
		Hand.Lay.Cancel();
		TestTrue(TEXT("One step"), UndoSteps() == Steps + 1);
	}
	else
	{
		// In a gradient the branch has a small cant. The laying tool asks for a transition there, so this track keeps the cant.
		const FName Id = S.Line(*S.A, {At.Position.X, At.Position.Y}, At.Heading, At.Grade, {40}, At.Elevation);
		for (auto& C : S.A->FindTrack(Id)->Data.CantPoints) C.CantMeters = At.Cant;
		S.Changed();
		Editing().RestoreActors(Error);
		TestTrue(TEXT("Connect the branch: ") + Error.ToString(), Editing().Connect(Editing().OpenPairs({Id}), Error));
	}
	const auto* Branch = S.At(T, Diverging);
	if (!TestTrue(TEXT("The branch is connected"), Branch && Branch->Partner.End == EEnd::Start)) return false;
	const FName Siding = Branch->Partner.Track;
	const FGuid BranchId = Branch->ConnectionId;
	S.Clean(TEXT("Branch"));
	Untouched(TEXT("Laying"));

	// Geometry: the end at the port is fixed, the other one is free.
	auto Longer = DescOf(Main);
	Longer.Horizontal[0].Length += 1;
	Longer.Profile.back().Station += 1;
	Longer.Profile.back().Elevation += Grade;
	Longer.Cant.back().Station += 1;
	S.Refused(TEXT("Longer at the port"), [&](FText& E) { return Apply(Main, Longer, E); }, TEXT("torn apart"));
	auto Height = DescOf(Main);
	Height.Profile.back().Elevation += 0.01;
	S.Refused(TEXT("Height at the port"), [&](FText& E) { return Apply(Main, Height, E); }, TEXT("torn apart"));
	auto Cant = DescOf(Second);
	Cant.Cant.front().Cant = 0.01;
	S.Refused(TEXT("Cant at the port"), [&](FText& E) { return Apply(Second, Cant, E); }, TEXT("torn apart"));
	auto Free = DescOf(Second);
	Free.Horizontal[0].Length += 5;
	Free.Profile.back().Station += 5;
	Free.Profile.back().Elevation += 5 * Grade;
	Free.Cant.back().Station += 5;
	S.Step(TEXT("Longer at the free end"), [&](FText& E) { return Apply(Second, Free, E); });
	auto Ramp = DescOf(Main);
	Ramp.Cant.front().Cant = 0.02;
	S.Step(TEXT("Cant at the free end"), [&](FText& E) { return Apply(Main, Ramp, E); });
	S.Step(TEXT("Cant away"), [&](FText& E) { auto D = DescOf(Main); D.Cant.front().Cant = 0; return Apply(Main, D, E); });

	// Direction: only the name of the end changes, never the turnout.
	const FGuid ToeId = S.At(T, Toe)->ConnectionId;
	S.Step(TEXT("Reverse"), [&](FText& E) { return Editing().Reverse({Main, Siding}, E); });
	TestTrue(TEXT("Reversed ends"), S.Joined(T, Toe, Main, EEnd::Start) && S.Joined(T, Diverging, Siding, EEnd::End) && S.At(T, Toe)->ConnectionId == ToeId && S.At(T, Diverging)->ConnectionId == BranchId);
	S.Step(TEXT("Reverse back"), [&](FText& E) { return Editing().Reverse({Main, Siding}, E); });
	TestTrue(TEXT("And back"), S.Joined(T, Toe, Main, EEnd::End));

	// Cut and join.
	FName Half;
	S.Step(TEXT("Split"), [&](FText& E) { return Editing().Split(Main, 15, E, &Half); });
	TestTrue(TEXT("The joint goes to the second part"), S.Joined(T, Toe, Half, EEnd::End) && S.At(T, Toe)->ConnectionId == ToeId);
	S.Refused(TEXT("Join through the turnout"), [&](FText& E) { return Editing().Join(Half, Second, E); }, TEXT("connected with a turnout"));
	S.Step(TEXT("Join"), [&](FText& E) { return Editing().Join(Main, Half, E); });
	TestTrue(TEXT("The joint goes along"), S.Joined(T, Toe, Main, EEnd::End) && S.At(T, Toe)->ConnectionId == ToeId);

	// Names, sections and constructions do not touch joints.
	const FRailwaySelectionItem Item{RailwaySelection::Track, Main.ToString()};
	S.Step(TEXT("Name"), [&](FText& E) { return Editing().SetName(Item, INVTEXT("Name"), E); });
	FGuid Section;
	S.Step(TEXT("Section"), [&](FText& E) { return Editing().CreateSection({Item}, INVTEXT("Section"), E, &Section); });
	S.Step(TEXT("Section removed"), [&](FText& E) { return Editing().RemoveSections({{RailwaySelection::Section, Section.ToString()}}, E); });

	// Disconnect and connect again.
	S.Step(TEXT("Disconnect"), [&](FText& E) { return Editing().Disconnect({Siding}, E); });
	TestTrue(TEXT("Open"), !S.At(T, Diverging) && S.At(T, Toe));
	S.Step(TEXT("Connect"), [&](FText& E) { return Editing().Connect(Editing().OpenPairs(), E); });
	TestTrue(TEXT("Connected"), S.Joined(T, Diverging, Siding, EEnd::Start));
	S.Refused(TEXT("Connect twice"), [&](FText& E) { return Editing().Connect({{FRailwayJointEnd(FRailwayTurnoutPort{T, Diverging}), FRailwayJointEnd(Siding, EEnd::Start)}}, E); }, TEXT("already connected"));
	S.Step(TEXT("Disconnect a port"), [&](FText& E) { return Editing().DisconnectEnds({FRailwayTurnoutPort{T, Diverging}}, E); });
	Undo();

	// Delete a part and the whole.
	FName Last;
	Editing().Split(Second, 20, Error, &Last);
	const FRailwaySelectionItem Whole{RailwaySelection::Track, Second.ToString()};
	S.Step(TEXT("Delete the neighbour"), [&](FText& E) { return Editing().Delete({Whole}, E); });
	TestTrue(TEXT("The port is open"), !S.At(T, Through) && Editing().FindTurnout(T));
	Untouched(TEXT("Everything"));

	// Two turnouts that share a track, and paths that are no tracks.
	S.Step(TEXT("A second one"), [&](FText& E) { return Editing().InsertTurnout(Editing().PlanInsertTurnout(S.Request(Last, 2)), E); });
	TArray<FName> Paths; // the views are made again by every try to change something
	for (const auto& V : Editing().Turnouts())
		for (const auto& Path : V.Data.Paths) Paths.Add(Path.Data.SegmentId);
	for (const FName Id : Paths) TestTrue(TEXT("A path is no track"), !Editing().Find(Id) && !Editing().Split(Id, 5, Error) && !Editing().Reverse({Id}, Error));
	TestTrue(TEXT("Nor an actor"), S.Bench.Actors() == Editing().Tracks().Num());

	// A turnout whose saved paths are damaged keeps its neighbours in place, but does not block other work.
	auto& Broken = *S.A->FindTurnout(T);
	const auto Good = Broken.Paths;
	for (auto& P : Broken.Paths) P.Data.HorizontalElements[0].LengthMeters = -1;
	S.Changed();
	S.Refused(TEXT("Moving the end at a damaged turnout"), [&](FText& E) { auto D = DescOf(Main); D.Horizontal[0].Length += 1; D.Profile.back().Station += 1; D.Cant.back().Station += 1; return Apply(Main, D, E); }, TEXT("damaged"));
	S.Refused(TEXT("Removing it"), [&](FText& E) { return Editing().RemoveTurnout(T, E); }, TEXT("damaged"));
	const auto WithDamage = S.All();
	const auto Works = [&](const TCHAR* What, TFunctionRef<bool(FText&)> Change)
	{
		FText Why;
		const bool bDone = Change(Why);
		if (TestTrue(FString(What) + TEXT(": ") + Why.ToString(), bDone)) TestTrue(FString(What) + TEXT(": undo"), Undo());
		Editing().SettleHistory();
		return TestTrue(FString(What) + TEXT(": as before"), S.All() == WithDamage);
	};
	if (!Works(TEXT("Work elsewhere"), [&](FText& E) { return Editing().Split(Main, 10, E); })) return false;
	if (!Works(TEXT("It can be deleted"), [&](FText& E) { return Editing().DeleteTurnout(T, E); })) return false;
	S.A->FindTurnout(T)->Paths = Good;
	S.Changed();
	S.Clean(TEXT("Repaired"));

	// The same turnout twice blocks everything.
	S.B->Turnouts.Add(*S.A->FindTurnout(T));
	S.Changed();
	S.Refused(TEXT("Copy"), [&](FText& E) { return Editing().RemoveTurnout(T, E); }, TEXT("same turnout"));
	return true;
}

/** The through path becomes track again. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayTurnoutRemoveTest, "Railway.Editor.TurnoutEditing.Remove", RailwayTrackTest::TestFlags)
bool FRailwayTurnoutRemoveTest::RunTest(const FString&)
{
	using namespace RailwayTurnoutEditingTest;
	FText Error;
	const auto Notes = [](const TCHAR* Part) { return Editing().LastNotes().ContainsByPredicate([Part](const auto& N) { return N.ToString().Contains(Part); }); };
	for (const bool bTowardsEnd : {true, false})
		for (int32 Turned = 0; Turned < 4; ++Turned) // neighbours that were reversed after inserting
		{
			const FString What = FString::Printf(TEXT("%s, turned %d"), bTowardsEnd ? TEXT("Forward") : TEXT("Backward"), Turned);
			FSetup S(*this);
			const FName Before = S.Line(*S.A, {-30, 0}, 0, 0.01, {30}, 12), Main = S.Line(*S.A, {0, 0}, 0, 0.01, {100}), Behind = S.Line(*S.A, {100, 0}, 0, 0.01, {30}, 13.3);
			S.Joint(*S.A, Before, EEnd::End, Main, EEnd::Start);
			S.Joint(*S.A, Main, EEnd::End, Behind, EEnd::Start);
			const FGuid IdBefore = S.A->Connections[0].ConnectionId, IdBehind = S.A->Connections[1].ConnectionId, Element = S.A->FindTrack(Main)->Data.HorizontalElements[0].ElementId;
			S.Changed();
			Editing().RestoreActors(Error);
			const auto Old = LineOf(Main);
			const FName T = S.Insert(What, S.Request(Main, bTowardsEnd ? 40 : 60, bTowardsEnd));
			const FName Rest = S.At(T, bTowardsEnd ? Through : Toe)->Partner.Track;
			const auto P = Editing().LookAt(FRailwayTurnoutPort{T, Diverging})->Leaving();
			const FName Siding = S.Line(*S.B, {P.Position.X, P.Position.Y}, P.Heading, P.Grade, {25}, P.Elevation);
			for (auto& C : S.B->FindTrack(Siding)->Data.CantPoints) C.CantMeters = P.Cant;
			S.Changed();
			Editing().RestoreActors(Error);
			TestTrue(What + TEXT(": branch ") + Error.ToString(), Editing().Connect(Editing().OpenPairs({Siding}), Error));
			const auto OldSiding = *S.B->FindTrack(Siding);
			if (Turned & 1) Editing().Reverse({Main}, Error);
			if (Turned & 2) Editing().Reverse({Rest}, Error);
			const auto LineMain = LineOf(Main), LineRest = LineOf(Rest);
			const FLine LinePath{BuildOf(S.Path(T, Through).Data), S.Path(T, Through).Data.SegmentId};
			FName Result;
			const auto Plan = Editing().PlanRemoveTurnout(T);
			if (!S.Step(What, [&](FText& E) { return Editing().RemoveTurnout(T, E, &Result); })) continue;
			// The track that ends at the turnout goes on; if both or none do, the one at Toe.
			const bool bMainEnds = !(Turned & 1), bRestEnds = (Turned & 2) != 0;
			const FName Expected = bMainEnds != bRestEnds ? (bMainEnds ? Main : Rest) : bTowardsEnd ? Main : Rest;
			TestTrue(What + TEXT(": which one goes on"), Result == Expected && !Plan.bIsNew && Editing().Tracks().Num() == 4 && Editing().Turnouts().IsEmpty());
			Moves(*this, What + TEXT(", first"), S.Moved, LineMain);
			Moves(*this, What + TEXT(", second"), S.Moved, LineRest);
			Moves(*this, What + TEXT(", through"), S.Moved, LinePath);
			TestTrue(What + TEXT(": the diverging path is gone"), S.Moved.ContainsByPredicate([](const auto& M) { return M.To.IsNone(); }));
			const auto* View = Editing().Find(Result);
			TestTrue(What + TEXT(": one element again"), View->Data.HorizontalElements.Num() == 1 && FMath::Abs(View->Track->GetHorizontalLength() - 100) < 1e-9);
			const auto *X = S.At({Before, EEnd::End}), *Y = S.At({Behind, EEnd::Start});
			TestTrue(What + TEXT(": the far joints keep their ID"), X && Y && X->ConnectionId == IdBefore && Y->ConnectionId == IdBehind && X->Partner.Track == Result && Y->Partner.Track == Result && X->Partner.End != Y->Partner.End);
			TestTrue(What + TEXT(": the branch stays, open"), !S.At({Siding, EEnd::Start}) && FRailwayStoredTrack::StaticStruct()->CompareScriptStruct(&OldSiding, S.B->FindTrack(Siding), 0) && S.A->TurnoutConnections.IsEmpty());
			if (Turned == 0 && bTowardsEnd) TestTrue(What + TEXT(": the old element"), View->Data.HorizontalElements[0].ElementId == Element);
		}
	{
		// One neighbour, no neighbour, a gap.
		FSetup S(*this);
		const FName Main = S.Line(*S.A, {0, 0}, 0, 0, {50});
		S.Changed();
		Editing().RestoreActors(Error);
		const FName T = S.Insert(TEXT("At the end"), S.Request(Main, 45));
		S.Step(TEXT("One neighbour"), [&](FText& E) { return Editing().RemoveTurnout(T, E); });
		TestTrue(TEXT("The added part stays, and is named"), Notes(TEXT("20")) && Editing().Tracks().Num() == 1 && Editing().Tracks()[0].Id == Main && FMath::Abs(Editing().Tracks()[0].Track->GetHorizontalLength() - 65) < 1e-9);
		auto R = S.Request(NAME_None, 0);
		R.Place = MakePlace(0.02);
		const FName Alone = S.Insert(TEXT("Alone"), R);
		FName New;
		S.Step(TEXT("No neighbour"), [&](FText& E) { return Editing().RemoveTurnout(Alone, E, &New); });
		TestTrue(TEXT("A track of its own"), Editing().Find(New) && !S.At({New, EEnd::Start}) && !S.At({New, EEnd::End}) && Editing().Tracks().Num() == 2);
		const FName Gap = S.Insert(TEXT("Gap"), S.Request(Main, 20));
		S.Step(TEXT("With a gap"), [&](FText& E) { return Editing().DeleteTurnout(Gap, E); });
		TestTrue(TEXT("Two open ends"), Editing().Tracks().Num() == 3 && S.A->Connections.IsEmpty() && S.A->TurnoutConnections.IsEmpty() && FMath::Abs(Editing().Find(Main)->Track->GetHorizontalLength() - 20) < 1e-9);
	}
	{
		// Directly at another turnout: the path stays a track of its own between them.
		FSetup S(*this);
		const FName Main = S.Line(*S.A, {0, 0}, 0, 0, {100});
		S.Changed();
		Editing().RestoreActors(Error);
		const FName First = S.Insert(TEXT("First"), S.Request(Main, 30));
		const FName Rest = S.At(First, Through)->Partner.Track;
		const FName Second = S.Insert(TEXT("Second"), S.Request(Rest, 0));
		const FGuid AtToe = S.At(First, Toe)->ConnectionId, Between = S.At(First, Through)->ConnectionId;
		FName New;
		S.Step(TEXT("Between track and turnout"), [&](FText& E) { return Editing().RemoveTurnout(First, E, &New); });
		TestTrue(TEXT("Its own track, connected on both sides with the old joints"), New != Main && S.At({Main, EEnd::End}) && S.At({Main, EEnd::End})->ConnectionId == AtToe && S.At({Main, EEnd::End})->Partner == FRailwayJointEnd(New, EEnd::Start) && S.Joined(Second, Toe, New, EEnd::End) && S.At(Second, Toe)->ConnectionId == Between);
		// Then they can be joined by hand, and the second one goes the normal way.
		TestTrue(TEXT("Joined by hand"), Editing().Join(Main, New, Error));
		S.Step(TEXT("The second one"), [&](FText& E) { return Editing().RemoveTurnout(Second, E, &New); });
		TestTrue(TEXT("As at first"), New == Main && Editing().Tracks().Num() == 1 && FMath::Abs(Editing().Tracks()[0].Track->GetHorizontalLength() - 100) < 1e-9);
	}
	for (const bool bTurned : {false, true})
	{
		// Tracks with different rules are never joined.
		FSetup S(*this);
		const FName Main = S.Line(*S.A, {0, 0}, 0, 0, {100});
		S.Changed();
		Editing().RestoreActors(Error);
		const FName T = S.Insert(TEXT("Rules"), S.Request(Main, 30));
		const FName Rest = S.At(T, Through)->Partner.Track;
		S.A->FindTrack(Rest)->Data.Rule = TSoftObjectPtr<URailwayTrackRuleDefinition>(FSoftObjectPath(TEXT("/Game/None/R.R")));
		S.Changed();
		if (bTurned) Editing().Reverse({Main, Rest}, Error);
		FName New;
		const auto Path = S.Path(T, Through).Data;
		S.Step(TEXT("Different rules"), [&](FText& E) { return Editing().RemoveTurnout(T, E, &New); });
		const auto Low = bTurned ? EEnd::End : EEnd::Start, High = bTurned ? EEnd::Start : EEnd::End;
		TestTrue(TEXT("Its own track in the direction of its neighbours"), Editing().Tracks().Num() == 3 && New != Main && New != Rest && S.At({New, Low})->Partner == FRailwayJointEnd(Main, High) && S.At({New, High})->Partner == FRailwayJointEnd(Rest, Low));
		Moves(*this, TEXT("Different rules"), S.Moved, {BuildOf(Path), Path.SegmentId});
	}
	return true;
}

/** Several steps one after the other, all the way back and forward again, and what the tools remember. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayTurnoutHistoryTest, "Railway.Editor.TurnoutEditing.History", RailwayTrackTest::TestFlags)
bool FRailwayTurnoutHistoryTest::RunTest(const FString&)
{
	using namespace RailwayTurnoutEditingTest;
	FText Error;
	FSetup S(*this);
	const FName Main = S.Line(*S.A, {0, 0}, 0.2, 0, {200}), Far = S.Line(*S.B, {0, 500}, 0, 0, {50});
	S.Changed();
	Editing().RestoreActors(Error);
	TArray<TArray<FString>> States{S.All()};
	const auto Do = [&](const TCHAR* What, TFunctionRef<bool(FText&)> Change)
	{
		FText Why;
		TestTrue(FString(What) + TEXT(": ") + Why.ToString(), Change(Why));
		if (!Why.IsEmpty()) AddError(FString(What) + TEXT(": ") + Why.ToString());
		S.Clean(What);
		States.Add(S.All());
	};
	FName T, Second, Third;
	Do(TEXT("Split before"), [&](FText& E) { return Editing().Split(Main, 150, E, &Second); });
	Do(TEXT("First turnout"), [&](FText& E) { return Editing().InsertTurnout(Editing().PlanInsertTurnout(S.Request(Main, 40)), E, &T); });
	Do(TEXT("Other asset"), [&](FText& E) { return Editing().Split(Far, 20, E); });
	Do(TEXT("Second turnout"), [&](FText& E) { return Editing().InsertTurnout(Editing().PlanInsertTurnout(S.Request(Second, 25, false)), E, &Third); });
	Do(TEXT("Reverse"), [&](FText& E) { return Editing().Reverse({Main, Second}, E); });
	Do(TEXT("Remove the first"), [&](FText& E) { return Editing().RemoveTurnout(T, E); });
	Do(TEXT("Delete the second"), [&](FText& E) { return Editing().DeleteTurnout(Third, E); });
	for (int32 Round = 0; Round < 2; ++Round)
	{
		for (int32 I = States.Num() - 2; I >= 0; --I)
		{
			TestTrue(FString::Printf(TEXT("Back to %d"), I), Undo() && S.All() == States[I]);
			Editing().SettleHistory();
			TestTrue(FString::Printf(TEXT("%d stays"), I), S.All() == States[I]);
			S.Clean(FString::Printf(TEXT("Back to %d"), I));
		}
		for (int32 I = 1; I < States.Num(); ++I)
		{
			TestTrue(FString::Printf(TEXT("Forward to %d"), I), Redo() && S.All() == States[I]);
			Editing().SettleHistory();
			TestTrue(FString::Printf(TEXT("%d stays again"), I), S.All() == States[I]);
			S.Clean(FString::Printf(TEXT("Forward to %d"), I));
		}
	}

	// The range of the construction panel goes along with the track, but never onto a path of a turnout.
	FSetup S2(*this);
	const FName Line = S2.Line(*S2.A, {0, 0}, 0, 0, {100});
	S2.Changed();
	Editing().RestoreActors(Error);
	auto& Range = FRailwayTrackRange::Get();
	const auto Choose = [&](double From, double To)
	{
		URailwayEditorSubsystem::Get()->Refresh(); // only what the outline shows can be selected
		URailwayEditorSubsystem::Get()->Select({{RailwaySelection::Track, Line.ToString()}});
		TestTrue(TEXT("Range"), Range.Set(Line, From, To, Error) && Range.Now());
	};
	for (const auto& [From, To, bStays] : {MakeTuple(10., 30., true), MakeTuple(10., 40., true), MakeTuple(45., 55., false), MakeTuple(30., 50., false), MakeTuple(40., 60., false)})
	{
		Choose(From, To);
		const FName Inserted = S2.Insert(TEXT("Range"), S2.Request(Line, 40));
		const auto Now = Range.Now();
		TestTrue(FString::Printf(TEXT("Range %g to %g"), From, To), Now.IsSet() == bStays && (!Now || *Now == FRailwayTrackPart{Line, From, To}));
		TestTrue(TEXT("Remove"), Editing().RemoveTurnout(Inserted, Error));
	}
	URailwayEditorSubsystem::Get()->Select({});
	return true;
}

/** Each tolerance of a joint once inside and once outside, at every port with both ends of a track. And damaged data with an end in two joints. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayTurnoutLimitsTest, "Railway.Editor.TurnoutEditing.Limits", RailwayTrackTest::TestFlags)
bool FRailwayTurnoutLimitsTest::RunTest(const FString&)
{
	using namespace RailwayTurnoutEditingTest;
	FText Error;
	FSetup S(*this);
	auto R = S.Request(NAME_None, 0);
	R.Place = MakePlace(0);
	const FName T = S.Insert(TEXT("Free"), R);
	struct FOff { const TCHAR* Name; double Side = 0, Height = 0, Heading = 0, Grade = 0, Cant = 0, Gauge = 0; bool bFits = true; };
	const FOff Offs[] = {
		{TEXT("exact")},
		{TEXT("0.9 um beside"), 0.9e-6}, {TEXT("1.1 um beside"), 1.1e-6, 0, 0, 0, 0, 0, false},
		{TEXT("0.9 um higher"), 0, 0.9e-6}, {TEXT("1.1 um higher"), 0, 1.1e-6, 0, 0, 0, 0, false},
		{TEXT("9 nrad"), 0, 0, 0.9e-8}, {TEXT("11 nrad"), 0, 0, 1.1e-8, 0, 0, 0, false},
		{TEXT("gradient inside"), 0, 0, 0, 0.9e-8}, {TEXT("gradient outside"), 0, 0, 0, 1.1e-8, 0, 0, false},
		{TEXT("0.9 um cant"), 0, 0, 0, 0, 0.9e-6}, {TEXT("1.1 um cant"), 0, 0, 0, 0, 1.1e-6, 0, false},
		{TEXT("0.9 um gauge"), 0, 0, 0, 0, 0, 0.9e-6}, {TEXT("1.1 um gauge"), 0, 0, 0, 0, 0, 1.1e-6, false}};
	int32 Checked = 0;
	for (const FName Port : {Toe, Through, Diverging})
		for (const auto End : {EEnd::Start, EEnd::End})
			for (const auto& Off : Offs)
			{
				const auto P = Editing().LookAt(FRailwayTurnoutPort{T, Port})->Leaving();
				const FVector2D At(P.Position.X - FMath::Sin(P.Heading) * Off.Side, P.Position.Y + FMath::Cos(P.Heading) * Off.Side);
				const double Heading = P.Heading + Off.Heading, L = 30;
				const FVector2D Far = At + FVector2D(FMath::Cos(Heading), FMath::Sin(Heading)) * L;
				const FName Id = End == EEnd::Start ? S.Line(*S.A, At, Heading, Off.Grade, {L}, P.Elevation + Off.Height) : S.Line(*S.A, Far, Heading + UE_DOUBLE_PI, -Off.Grade, {L}, P.Elevation + Off.Height + Off.Grade * L);
				auto& Data = S.A->FindTrack(Id)->Data;
				for (auto& C : Data.CantPoints) C.CantMeters = Off.Cant;
				Data.GaugeMeters += Off.Gauge;
				S.Changed();
				const FText Why = Editing().WhyNotConnected(FRailwayTurnoutPort{T, Port}, {Id, End});
				// Cant at a joint with a port has to refer to the same width and pivot, which is the case here.
				TestTrue(FString::Printf(TEXT("%s, end %d, %s: %s"), *Port.ToString(), int32(End), Off.Name, *Why.ToString()), Why.IsEmpty() == Off.bFits);
				TestEqual(TEXT("Offered only if it fits"), Editing().OpenPairs({Id}).Num(), Off.bFits ? 1 : 0);
				S.A->Tracks.Reset();
				++Checked;
			}
	TestEqual(TEXT("Cases"), Checked, 78);

	// Two tracks at one port, as in damaged data: Disconnect removes both joints.
	const auto P = Editing().LookAt(FRailwayTurnoutPort{T, Diverging})->Leaving();
	for (int32 I = 0; I < 2; ++I) Connect(*S.A, T, Diverging, S.Line(*S.A, {P.Position.X, P.Position.Y}, P.Heading, 0, {30}, P.Elevation));
	S.Changed();
	TArray<FText> Errors;
	TestFalse(TEXT("Not valid"), S.A->Validate(Errors));
	TestTrue(TEXT("Disconnect: ") + Error.ToString(), Editing().DisconnectEnds({FRailwayTurnoutPort{T, Diverging}}, Error));
	TestTrue(TEXT("Both are gone"), S.A->TurnoutConnections.IsEmpty());
	Errors.Reset();
	TestTrue(TEXT("Valid again"), S.A->Validate(Errors));
	return true;
}
#endif
