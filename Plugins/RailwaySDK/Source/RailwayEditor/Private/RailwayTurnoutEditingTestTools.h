#pragma once

// A route with two geometry assets for the tests that change turnouts. All dimensions are synthetic.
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
#endif
