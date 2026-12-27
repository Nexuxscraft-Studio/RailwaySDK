#if WITH_DEV_AUTOMATION_TESTS
// Build 006.8: changes of laid track in the editor: draft, split, join, reverse, connections, sections and undo. Synthetic values.
#include "RailwayTrackDraft.h"
#include "RailwayTrackTestTools.h"
#include "TrackUnreal/RailwayTrackConversion.h"

using namespace RailwayTrackTest;
using namespace Railway::Track;
using Railway::Edit::FElementChange;

namespace RailwayTrackChangeTest
{
FRailwayTrackDraft& Draft() { return FRailwayTrackDraft::Get(); }

/** Straight, transition, curve, transition, straight with a change of gradient and cant, 1000 mm; starts at 0, 0. */
FName LayCurve(FAutomationTestBase& T, FHand& Hand, URailwayTrackSettings& S, double Y = 0)
{
	const int32 Before = Editing().Tracks().Num();
	S.bSnapToTerrain = false;
	S.Geometry = ERailwayLayGeometry::Straight;
	S.LengthMode = ERailwayLayLength::Length;
	S.LengthMeters = 100;
	S.CantMillimeters = 0;
	S.GradientPermille = 0;
	Hand.Click(0, Y);
	Hand.Click(100, Y);
	S.Geometry = ERailwayLayGeometry::Curve;
	S.Side = ERailwayLaySide::Right;
	S.LengthMode = ERailwayLayLength::Angle;
	S.ArcAngleDegrees = 20;
	S.RadiusMeters = 200;
	S.CantMillimeters = 60;
	S.GradientPermille = 15;
	Hand.Click(200, Y + 40);
	S.Geometry = ERailwayLayGeometry::Straight;
	S.LengthMode = ERailwayLayLength::Length;
	S.LengthMeters = 120;
	S.GradientPermille = -5;
	Hand.Click(400, Y + 150);
	Hand.Lay.Finish();
	T.TestEqual(TEXT("One track was laid"), Editing().Tracks().Num(), Before + 1);
	return Editing().Tracks().Last().Id;
}

FRailwaySelectionItem Segment(FName Track, int32 Element) { return {RailwaySelection::Segment, Editing().Find(Track)->Data.HorizontalElements[Element].ElementId.ToString()}; }
FRailwaySelectionItem Whole(FName Track) { return {RailwaySelection::Track, Track.ToString()}; }
FRailwayTrackDraft::FChange ToLength(int32 Element, double Value)
{
	return [=](const FTrackAlignmentDesc& D) { FElementChange C{size_t(Element)}; C.Length = Value; return Railway::Edit::ChangeElement(D, C, FRailwayTrackDraft::Rules()); };
}
FRailwayTrackDraft::FChange ToRadius(int32 Element, double Value)
{
	return [=](const FTrackAlignmentDesc& D) { FElementChange C{size_t(Element)}; C.StartCurvature = 1 / Value; return Railway::Edit::ChangeElement(D, C, FRailwayTrackDraft::Rules()); };
}
FVector At(const FTrackAlignment& T, double S)
{
	const auto P = T.EvaluateReferencePosition(FStation(FMath::Clamp(S, 0., T.GetHorizontalLength()))).Value;
	return FVector(P.X, P.Y, P.Z);
}
/** Largest distance between the same places before and after. */
double Apart(const FTrackAlignment& Old, const TArray<FRailwayStationChange>& Moved, FName Id)
{
	double Worst = 0;
	for (double S = 0; S <= Old.GetHorizontalLength(); S += 1.7)
	{
		bool bFound = false;
		for (const auto& Change : Moved)
			if (Change.From == Id)
				if (const auto Now = Railway::Edit::MapStation(std::span(Change.Pieces.GetData(), size_t(Change.Pieces.Num())), S))
				{
					bFound = true;
					Worst = FMath::Max(Worst, FVector::Dist(At(Old, S), At(*Editing().Find(Change.To)->Track, *Now)));
				}
		if (!bFound) return 1e9;
	}
	return Worst;
}
struct FListen
{
	TArray<FRailwayStationChange> Last;
	int32 Count = 0;
	FDelegateHandle Handle;
	FListen() { Handle = Editing().OnStationsChanged.AddLambda([this](const auto& C) { Last = C; ++Count; }); }
	~FListen() { Editing().OnStationsChanged.Remove(Handle); }
};
}
using namespace RailwayTrackChangeTest;

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayChangeDraftTest, "Railway.Editor.Change.Draft", TestFlags)
bool FRailwayChangeDraftTest::RunTest(const FString&)
{
	FBench Bench(*this);
	FHand Hand{*this};
	Draft().Cancel();
	const FName Id = LayCurve(*this, Hand, Bench.S);
	const FString Laid = Dump();
	const int32 Steps = UndoSteps();
	const auto Before = Editing().Find(Id)->Track;
	FText Error;

	// A preview writes nothing.
	TestTrue(TEXT("Longer straight"), Draft().Change(Id, ToLength(0, 130), Error));
	TestTrue(TEXT("Draft is active"), Draft().IsActive() && Draft().Changed().Num() == 1);
	TestEqual(TEXT("Nothing is written"), Dump(), Laid);
	TestEqual(TEXT("No undo step"), UndoSteps(), Steps);
	TestEqual(TEXT("Preview has the new length"), Draft().Find(Id)->Track->GetHorizontalLength(), Before->GetHorizontalLength() + 30, 1e-9);
	TestEqual(TEXT("All later segments move"), Draft().Find(Id)->Moved, 4);
	TestTrue(TEXT("Effects are named"), Draft().Effects().Num() >= 2);

	// A second change adds to the first; an impossible one leaves the draft alone.
	TestTrue(TEXT("Other radius"), Draft().Change(Id, ToRadius(2, 260), Error));
	const auto Shown = Draft().Find(Id)->Track;
	TestFalse(TEXT("Length zero is refused"), Draft().Change(Id, ToLength(2, 0), Error));
	TestTrue(TEXT("With a reason"), !Error.IsEmpty() && Draft().Has(ERailwayIssueSeverity::Error) && Draft().IsRefused());
	TestTrue(TEXT("The draft is the same as before"), Draft().Find(Id)->Track == Shown);
	TestFalse(TEXT("Not a number"), Draft().Change(Id, ToLength(2, NAN), Error));
	TestEqual(TEXT("Still nothing is written"), Dump(), Laid);

	// Changes of several segments: all or none.
	TestFalse(TEXT("One of two is impossible"), Draft().Change({{Id, ToLength(0, 90)}, {Id, ToRadius(2, 0.2)}}, Error));
	TestTrue(TEXT("Neither was changed"), Draft().Find(Id)->Track == Shown);

	// What was shown is what is saved, in one undo step, with IDs and sections.
	const auto Wanted = Draft().Find(Id)->Desc;
	TestTrue(TEXT("Section"), Editing().CreateSection({Segment(Id, 1), Segment(Id, 2)}, INVTEXT("Curve"), Error));
	TestTrue(TEXT("A new section does not touch the draft"), Draft().IsActive());
	const FString Sectioned = Dump();
	FListen Listen;
	const int32 Actors = Bench.Actors();
	TestTrue(TEXT("Apply"), Draft().Apply(Error));
	TestEqual(TEXT("One undo step"), UndoSteps(), Steps + 2);
	FTrackAlignmentDesc Saved;
	TArray<FText> Errors;
	TestTrue(TEXT("Saved data are readable"), Railway::Track::Unreal::ToDesc(Editing().Find(Id)->Data, Saved, Errors));
	bool bSame = Saved.Horizontal.size() == Wanted.Horizontal.size() && Saved.Profile.size() == Wanted.Profile.size() && Saved.Cant.size() == Wanted.Cant.size();
	for (size_t I = 0; bSame && I < Saved.Horizontal.size(); ++I) bSame = Saved.Horizontal[I].Length == Wanted.Horizontal[I].Length && Saved.Horizontal[I].StartCurvature == Wanted.Horizontal[I].StartCurvature && Saved.Horizontal[I].Id == Wanted.Horizontal[I].Id;
	for (size_t I = 0; bSame && I < Saved.Profile.size(); ++I) bSame = Saved.Profile[I].Station == Wanted.Profile[I].Station && Saved.Profile[I].Elevation == Wanted.Profile[I].Elevation;
	TestTrue(TEXT("Saved is bit by bit what was shown"), bSame);
	TestTrue(TEXT("The section is still there"), Editing().Find(Id)->Stored()->Sections.Num() == 1);
	TestTrue(TEXT("One message about stations"), Listen.Count == 1 && Listen.Last.Num() == 1 && Listen.Last[0].From == Id);
	TestEqual(TEXT("Same actors"), Bench.Actors(), Actors);
	TestFalse(TEXT("The draft is gone"), Draft().IsActive());
	const FString After = Dump();
	TestTrue(TEXT("Undo"), Undo());
	TestEqual(TEXT("Undo restores everything"), Dump(), Sectioned);
	TestTrue(TEXT("Redo"), Redo());
	TestEqual(TEXT("Redo restores everything"), Dump(), After);

	// Back to the saved value: no change left. Cancel, and undo below a draft.
	TestTrue(TEXT("Change"), Draft().Change(Id, ToLength(0, 140), Error));
	TestTrue(TEXT("And back"), Draft().Change(Id, ToLength(0, 130), Error));
	TestFalse(TEXT("Nothing to apply"), Draft().IsActive() || Draft().CanApply(Error));
	TestTrue(TEXT("Change again"), Draft().Change(Id, ToLength(0, 140), Error));
	TestTrue(TEXT("Cancel"), Draft().Cancel() && !Draft().IsActive() && Dump() == After);
	TestTrue(TEXT("Change below undo"), Draft().Change(Id, ToLength(0, 140), Error));
	TestTrue(TEXT("Undo with a draft"), Undo());
	Editing().Tracks(); // the editor does this at the next refresh
	TestFalse(TEXT("The draft was dropped, because its base is gone"), Draft().IsActive());
	TestTrue(TEXT("Redo with a draft"), Redo());

	// A drag starts again from its beginning at every step.
	Draft().BeginDrag();
	for (int32 I = 1; I <= 30; ++I) Draft().Change(Id, ToLength(0, 130 + I), Error);
	TestEqual(TEXT("Drag shows the last place"), Draft().Find(Id)->Track->GetHorizontalLength(), Editing().Find(Id)->Track->GetHorizontalLength() + 30, 1e-9);
	TestFalse(TEXT("No apply during a drag"), Draft().CanApply(Error));
	Draft().EndDrag(true);
	TestTrue(TEXT("Kept"), Draft().CanApply(Error));
	Draft().BeginDrag();
	Draft().Change(Id, ToLength(0, 200), Error);
	Draft().EndDrag(false);
	TestEqual(TEXT("Dropped drag goes back to the draft before it"), Draft().Find(Id)->Track->GetHorizontalLength(), Editing().Find(Id)->Track->GetHorizontalLength() + 30, 1e-9);
	Draft().BeginDrag();
	Draft().Change(Id, ToLength(0, 135), Error);
	TestFalse(TEXT("Impossible place"), Draft().Change(Id, ToLength(0, -5), Error));
	Draft().EndDrag(true);
	TestTrue(TEXT("Released at an impossible place: back, and the reason stays"), Draft().Has(ERailwayIssueSeverity::Error) && FMath::Abs(Draft().Find(Id)->Track->GetHorizontalLength() - Editing().Find(Id)->Track->GetHorizontalLength() - 30) < 1e-9);
	Draft().Cancel();
	TestEqual(TEXT("Assets are untouched"), Dump(), After);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayChangeConnectedTest, "Railway.Editor.Change.Connections", TestFlags)
bool FRailwayChangeConnectedTest::RunTest(const FString&)
{
	FBench Bench(*this);
	FHand Hand{*this};
	auto& S = Bench.S;
	Draft().Cancel();
	const FName Id = LayCurve(*this, Hand, S);
	FText Error;
	FName Second;
	TestTrue(TEXT("Split makes two connected tracks"), Editing().Split(Id, 300, Error, &Second));
	const FString Two = Dump();
	const auto Free = Editing().Find(Second)->Track;

	// The end that is connected must not move, and the neighbour is never moved with it.
	TestTrue(TEXT("The preview is shown"), Draft().Change(Id, ToLength(0, 110), Error));
	TestTrue(TEXT("But cannot be applied"), !Draft().CanApply(Error) && Error.ToString().Contains(TEXT("torn apart")));
	TestFalse(TEXT("Apply refuses"), Draft().Apply(Error));
	TestEqual(TEXT("Nothing was written"), Dump(), Two);
	Draft().Cancel();
	S.Hold = ERailwayHold::End;
	TestTrue(TEXT("The other side may move"), Draft().Change(Id, ToLength(0, 110), Error) && Draft().Apply(Error));
	TestTrue(TEXT("Neighbour has not moved"), Editing().Find(Second)->Track == Free);
	TestNotNull(TEXT("Still connected"), Editing().ConnectionAt({Id, ERailwayTrackEnd::End}));
	S.Hold = ERailwayHold::Both;
	TestTrue(TEXT("Both ends stay"), Draft().Change(Id, ToRadius(2, 190), Error));
	const auto& T = *Draft().Find(Id);
	TestEqual(TEXT("Start stays"), FVector::Dist(At(*T.Before, 0), At(*T.Track, 0)), 0., 1e-9);
	TestEqual(TEXT("End stays in plan"), FVector::Dist2D(At(*T.Before, 1e9), At(*T.Track, 1e9)), 0., 1e-7);
	TestTrue(TEXT("Applied with both ends fixed"), Draft().Apply(Error));
	AddInfo(Error.ToString());
	TestNotNull(TEXT("Connected after a fixed change"), Editing().ConnectionAt({Id, ERailwayTrackEnd::End}));
	TestFalse(TEXT("No tension at the connection"), HasTrackIssue(TEXT("Track.Connection")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayChangeSplitTest, "Railway.Editor.Change.SplitJoin", TestFlags)
bool FRailwayChangeSplitTest::RunTest(const FString&)
{
	FBench Bench(*this);
	FHand Hand{*this};
	Draft().Cancel();
	FText Error;
	for (const double Gauge : {750., 1000., 1435., 1067.})
	{
		Bench.S.bGaugeFromRoute = false;
		Bench.S.GaugeMillimeters = Gauge;
		const FName Id = LayCurve(*this, Hand, Bench.S, Gauge);
		TestEqual(TEXT("Gauge"), Editing().Find(Id)->Data.GaugeMeters, Gauge / 1000, 1e-12);
		TestTrue(TEXT("Section across the cut"), Editing().CreateSection({Segment(Id, 0), Segment(Id, 1), Segment(Id, 2)}, INVTEXT("Whole curve"), Error));
		const FGuid Section = Editing().Find(Id)->Stored()->Sections[0].SectionId;
		const FString Laid = Dump();
		const auto Before = Editing().Find(Id)->Track;
		const auto Borders = [&] { TArray<double> R; for (int32 I = 0; I < Before->GetElementCount(); ++I) R.Add(Before->GetElement(I).Value.StartStation.Value); return R; }();
		// Inside of the straight, transition, curve; on a border
		for (const double Place : {50., Borders[1] + 13.3, Borders[2] + 21.7, Borders[3]})
		{
			const int32 Steps = UndoSteps(), Tracks = Editing().Tracks().Num();
			FName Second;
			FListen Listen;
			if (!TestTrue(FString::Printf(TEXT("Split at %.1f"), Place), Editing().Split(Id, Place, Error, &Second))) { AddError(Error.ToString()); return false; }
			TestEqual(TEXT("One undo step"), UndoSteps(), Steps + 1);
			TestEqual(TEXT("One more track"), Editing().Tracks().Num(), Tracks + 1);
			TestEqual(TEXT("One actor for each"), Bench.Actors(), Tracks + 1);
			TestTrue(TEXT("Same place everywhere"), Apart(*Before, Listen.Last, Id) < 1e-6);
			TestTrue(TEXT("The halves are connected"), Editing().ConnectionAt({Id, ERailwayTrackEnd::End}) && Editing().ConnectionAt({Id, ERailwayTrackEnd::End})->Has(Second, ERailwayTrackEnd::Start));
			const auto *A = Editing().Find(Id)->Stored(), *B = Editing().Find(Second)->Stored();
			TestTrue(TEXT("Section in both or in the first"), A->Sections.Num() == 1 && A->Sections[0].SectionId == Section && B->Sections.Num() == (Place < Borders[3] - 1 ? 1 : 0));
			TestEqual(TEXT("Construction and gauge stay"), B->Data.GaugeMeters, A->Data.GaugeMeters);
			TArray<FText> Problems;
			TestTrue(TEXT("The asset is valid"), Editing().Assets()[0]->Validate(Problems));

			// A connected neighbour at the far end, then join again from both sides.
			const FString Split = Dump();
			TestTrue(TEXT("Join"), Editing().Join(Id, Second, Error));
			AddInfo(Error.ToString());
			TestEqual(TEXT("One track less"), Editing().Tracks().Num(), Tracks);
			TestTrue(TEXT("Joined lies where it was"), FMath::Abs(Editing().Find(Id)->Track->GetHorizontalLength() - Before->GetHorizontalLength()) < 1e-9 && FVector::Dist(At(*Editing().Find(Id)->Track, 170), At(*Before, 170)) < 1e-6);
			TestNull(TEXT("The connection in the middle is gone"), Editing().ConnectionAt({Id, ERailwayTrackEnd::End}));
			TestTrue(TEXT("Undo join"), Undo() && Dump() == Split);
			TestTrue(TEXT("Join from the other side"), Editing().Join(Second, Id, Error));
			TestTrue(TEXT("Keeps the other ID"), Editing().Find(Second) && !Editing().Find(Id));
			TestTrue(TEXT("Undo both"), Undo() && Undo());
			TestEqual(TEXT("As laid"), Dump(), Laid);
			TestEqual(TEXT("Actors as before"), Bench.Actors(), Tracks);

			// Turned halves
			TestTrue(TEXT("Split again"), Redo());
			TestTrue(TEXT("Reverse the second half"), Editing().Reverse({Second}, Error));
			TestTrue(TEXT("The connection follows"), Editing().ConnectionAt({Id, ERailwayTrackEnd::End})->Has(Second, ERailwayTrackEnd::End));
			TestFalse(TEXT("And still fits"), HasTrackIssue(TEXT("Track.Connection")));
			const auto Plan = Editing().PlanJoin(Id, Second);
			TestTrue(TEXT("Plan turns it"), Plan.bReverse && !Plan.bAddedFirst && Plan.Problems.IsEmpty() && Plan.Join.Shift < 1e-6);
			TestTrue(TEXT("Join a turned half"), Editing().Join(Id, Second, Error));
			TestTrue(TEXT("In the same place"), FVector::Dist(At(*Editing().Find(Id)->Track, 1e9), At(*Before, 1e9)) < 1e-6);
			TestTrue(TEXT("Undo all"), Undo() && Undo() && Undo());
			TestEqual(TEXT("As laid again"), Dump(), Laid);
		}
		// Places that are refused
		for (const double Place : {0., 1e-4, Before->GetHorizontalLength(), Borders[1] + 5e-4, -3., 1e6, double(NAN)})
			TestTrue(FString::Printf(TEXT("No split at %g"), Place), !Editing().Split(Id, Place, Error) && !Error.IsEmpty());
		TestEqual(TEXT("Refused splits change nothing"), Dump(), Laid);
	}
	// Different gauges, and tracks far apart
	const FName A = Editing().Tracks()[0].Id, B = Editing().Tracks()[1].Id;
	const FString Laid = Dump();
	const auto Plan = Editing().PlanJoin(A, B);
	TestTrue(TEXT("Several reasons"), Plan.Problems.Num() >= 2);
	TestTrue(TEXT("No forced join"), !Editing().Join(A, B, Error) && Dump() == Laid);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayChangeReverseTest, "Railway.Editor.Change.Reverse", TestFlags)
bool FRailwayChangeReverseTest::RunTest(const FString&)
{
	FBench Bench(*this);
	FHand Hand{*this};
	Draft().Cancel();
	const FName Id = LayCurve(*this, Hand, Bench.S);
	FText Error;
	FName Second;
	TestTrue(TEXT("Sections"), Editing().CreateSection({Segment(Id, 0)}, INVTEXT("A"), Error) && Editing().CreateSection({Segment(Id, 2), Segment(Id, 3)}, INVTEXT("B"), Error));
	TestTrue(TEXT("Split"), Editing().Split(Id, 330, Error, &Second));
	const auto Before = Editing().Find(Id)->Track;
	const FRailwayAlignmentData Data = Editing().Find(Id)->Data;
	const FString Old = Dump();
	const int32 Steps = UndoSteps();
	FListen Listen;
	Draft().SetMarked(FRailwayTrackPlace{Id, 120});
	const FVector Marked = At(*Before, 120);
	TestTrue(TEXT("Reverse"), Editing().Reverse({Id}, Error));
	TestEqual(TEXT("One undo step"), UndoSteps(), Steps + 1);
	TestTrue(TEXT("Same place everywhere"), Apart(*Before, Listen.Last, Id) < 1e-6);
	TestTrue(TEXT("The marked place stays in the world"), Draft().Marked() && FVector::Dist(At(*Editing().Find(Id)->Track, Draft().Marked()->Station), Marked) < 1e-6);
	const auto* Stored = Editing().Find(Id)->Stored();
	TestTrue(TEXT("Sections follow in the new order"), Stored->Sections.Num() == 2 && Stored->Sections[0].DisplayName.ToString() == TEXT("B") && Stored->FindElement(Stored->Sections[0].FirstElement) <= Stored->FindElement(Stored->Sections[0].LastElement));
	TestTrue(TEXT("The connection is at the start now"), Editing().ConnectionAt({Id, ERailwayTrackEnd::Start}) && !Editing().ConnectionAt({Id, ERailwayTrackEnd::End}));
	TArray<FText> Problems;
	TestTrue(TEXT("The asset is valid"), Editing().Assets()[0]->Validate(Problems));
	TestFalse(TEXT("The connection fits"), HasTrackIssue(TEXT("Track.Connection")));
	TestTrue(TEXT("Again"), Editing().Reverse({Id}, Error));
	const auto& Back = Editing().Find(Id)->Data;
	double Worst = FVector2D::Distance(Back.StartPositionMeters, Data.StartPositionMeters);
	bool bExact = Back.HorizontalElements.Num() == Data.HorizontalElements.Num() && Back.ProfilePoints.Num() == Data.ProfilePoints.Num() && Back.CantPoints.Num() == Data.CantPoints.Num();
	for (int32 I = 0; bExact && I < Back.HorizontalElements.Num(); ++I)
		bExact = Back.HorizontalElements[I].LengthMeters == Data.HorizontalElements[I].LengthMeters && Back.HorizontalElements[I].ElementId == Data.HorizontalElements[I].ElementId && Back.HorizontalElements[I].StartCurvaturePerMeter == Data.HorizontalElements[I].StartCurvaturePerMeter;
	for (int32 I = 0; bExact && I < Back.ProfilePoints.Num(); ++I) Worst = FMath::Max(Worst, FMath::Abs(Back.ProfilePoints[I].StationMeters - Data.ProfilePoints[I].StationMeters));
	TestTrue(TEXT("Twice: elements bit by bit, places within a picometre"), bExact && Worst < 1e-9);
	TestTrue(TEXT("Undo twice"), Undo() && Undo());
	TestEqual(TEXT("As before"), Dump(), Old);
	TestFalse(TEXT("Nothing selected"), Editing().Reverse({}, Error));
	Draft().SetMarked({});
	return true;
}
#endif
