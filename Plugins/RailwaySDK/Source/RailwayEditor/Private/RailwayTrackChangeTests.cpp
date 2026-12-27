#if WITH_DEV_AUTOMATION_TESTS
// Build 006.8: changes of laid track in the editor: draft, split, join, reverse, connections, sections and undo. Synthetic values.
#include "RailwayTrackDraft.h"
#include "RailwayTrackHandles.h"
#include "RailwayTrackPanels.h"
#include "RailwayTrackProperties.h"
#include "RailwayVisualDefinitions.h"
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
	TestEqual(TEXT("All later segments move"), Draft().Find(Id)->Moved.Num(), 4);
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

/** Cases found by the independent review. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayChangeReviewTest, "Railway.Editor.Change.Review", TestFlags)
bool FRailwayChangeReviewTest::RunTest(const FString&)
{
	FBench Bench(*this);
	FHand Hand{*this};
	Draft().Cancel();
	const FName Id = LayCurve(*this, Hand, Bench.S);
	FText Error;
	const auto Length = [&](FName Track) { return Editing().Find(Track)->Track->GetHorizontalLength(); };

	// The mark goes along with a change and disappears with undo, which does not say where stations went.
	const double L = Length(Id);
	Draft().SetMarked(FRailwayTrackPlace{Id, 120});
	TestTrue(TEXT("Reverse, the ID given twice"), Editing().Reverse({Id, Id}, Error));
	TestTrue(TEXT("Turned once"), Draft().Marked() && FMath::Abs(Draft().Marked()->Station - (L - 120)) < 1e-9 && Editing().Find(Id)->Data.HorizontalElements[1].EndCurvaturePerMeter < 0);
	TestTrue(TEXT("Undo"), Undo());
	Editing().Tracks();
	TestTrue(TEXT("No mark in a wrong place after undo"), !Draft().Marked());

	// Split at the mark selects both parts, so that Join is offered; the mark survives joining.
	Draft().SetMarked(FRailwayTrackPlace{Id, 60});
	const FString Whole1 = Dump();
	TestTrue(TEXT("Split at the mark: ") + Error.ToString(), RailwayTrackCommands::Split(Draft().Marked(), Error));
	TestTrue(TEXT("Both parts are selected"), URailwayEditorSubsystem::Get()->Selection().Num() == 2 && RailwayTrackCommands::DescribeJoin().ToString().Contains(TEXT("can be joined")));
	const FName Second = Editing().Tracks()[Editing().Tracks()[0].Id == Id ? 1 : 0].Id;
	Draft().SetMarked(FRailwayTrackPlace{Second, 30});
	// Three parts: joining the middle one keeps the connection at its other end.
	FName Third;
	TestTrue(TEXT("Split again: ") + Error.ToString(), Editing().Split(Second, 80, Error, &Third));
	TestTrue(TEXT("Join: ") + Error.ToString(), Editing().Join(Id, Second, Error));
	TestTrue(TEXT("The mark goes to the joined track"), Draft().Marked() && Draft().Marked()->Track == Id && FMath::Abs(Draft().Marked()->Station - 90) < 1e-6);
	const auto* Joint = Editing().ConnectionAt({Third, ERailwayTrackEnd::Start});
	TestTrue(TEXT("The far connection now belongs to the joined track"), Joint && Joint->Has(Id, ERailwayTrackEnd::End));
	TestTrue(TEXT("Back"), Undo() && Undo() && Undo() && Dump() == Whole1);

	// A refused change writes nothing, places no actor and leaves no package dirty.
	{
		auto* Asset = Editing().Find(Id)->Asset.Get();
		const int32 Actors = Bench.Actors(), Steps = UndoSteps();
		Asset->GetPackage()->SetDirtyFlag(false);
		TestFalse(TEXT("Reverse something that does not exist"), Editing().Reverse({Id, TEXT("nothing")}, Error));
		TestFalse(TEXT("Split at the end"), Editing().Split(Id, L, Error));
		TestTrue(TEXT("Nothing changed"), Dump() == Whole1 && !Asset->GetPackage()->IsDirty() && Bench.Actors() == Actors && UndoSteps() == Steps);
	}

	// The preview names its track, also when another one is selected.
	const FName Other = LayCurve(*this, Hand, Bench.S, 400);
	TestTrue(TEXT("Change the first"), Draft().Change(Id, ToLength(0, 130), Error));
	URailwayEditorSubsystem::Get()->Select({Whole(Other)});
	TestTrue(TEXT("The panel names the changed track"), RailwayTrackCommands::DescribeDraft().ToString().Contains(Editing().Find(Id)->Stored()->DisplayName.ToString()));
	Draft().Cancel();

	// Mixed constructions of several tracks, one value for all. The panel follows every change of the tracks, also in the middle of this one.
	{
		const TSoftObjectPtr<URailwayTrackVisualDefinition> Was = Editing().Find(Id)->Stored()->Visual, Ballast(FSoftObjectPath(TEXT("/RailwaySDK/Examples/Track/Visuals/DA_SYNTH_TrackVisual_1000_Ballast_Wood.DA_SYNTH_TrackVisual_1000_Ballast_Wood")));
		TArray<TStrongObjectPtr<URailwayTrackProperties>> Shown;
		TArray<const UObject*> Objects;
		for (const FName Track : {Id, Other})
		{
			Shown.Emplace(NewObject<URailwayTrackProperties>());
			Shown.Last()->Read(Whole(Track));
			Objects.Add(Shown.Last().Get());
		}
		const auto Again = Draft().OnChanged.AddLambda([&Shown] { if (!URailwayTrackProperties::IsInUse()) for (const auto& One : Shown) One->Read(FRailwaySelectionItem(One->Item)); });
		auto* Property = URailwayTrackProperties::StaticClass()->FindPropertyByName(TEXT("Visual"));
		const auto Set = [&](const TArray<int32>& Which, const TSoftObjectPtr<URailwayTrackVisualDefinition>& Value)
		{
			TArray<const UObject*> Edited;
			for (const int32 I : Which) Edited.Add(Objects[I]);
			for (const int32 I : Which) { Shown[I]->PreEditChange(Property); Shown[I]->Visual = Value; }
			for (const int32 I : Which)
			{
				FPropertyChangedEvent Event(Property, EPropertyChangeType::ValueSet, Edited);
				Shown[I]->PostEditChangeProperty(Event);
			}
			Editing().Tracks();
		};
		const auto Of = [](FName Track) { return Editing().Find(Track)->Stored()->Visual; };
		if (Ballast.LoadSynchronous() && Of(Id).IsNull() && Of(Other).IsNull())
		{
			Set({1}, Ballast);
			TestTrue(TEXT("Only the second track has the construction"), Of(Id).IsNull() && Of(Other) == Ballast);
			Set({0, 1}, {});
			TestTrue(TEXT("Both without"), Of(Id).IsNull() && Of(Other).IsNull());
			Set({0}, Ballast);
			Set({0, 1}, {});
			TestTrue(TEXT("Both without, the other way round"), Of(Id).IsNull() && Of(Other).IsNull());
			Set({0, 1}, Ballast);
			TestTrue(TEXT("Both with it"), Of(Id) == Ballast && Of(Other) == Ballast);
			for (int32 I = 0; I < 5; ++I) TestTrue(TEXT("Undo a construction"), Undo());
			Editing().Tracks();
		}
		else AddInfo(TEXT("NOT RUN: construction asset not found or already used"));
		TestTrue(TEXT("Constructions as before"), Of(Id) == Was);
		Draft().OnChanged.Remove(Again);
	}

	// Buttons act on the mark only if its track is selected.
	Draft().SetMarked(FRailwayTrackPlace{Id, 50});
	TestFalse(TEXT("Mark on a track that is not selected"), RailwayTrackCommands::MarkedPlace().IsSet());
	URailwayEditorSubsystem::Get()->Select({Whole(Id)});
	TestTrue(TEXT("Mark on the selected track"), RailwayTrackCommands::MarkedPlace().IsSet());

	// Undo while something is dragged ends the drag; the handle then points to nothing that exists any more.
	{
		TestTrue(TEXT("Split"), Editing().Split(Id, 250, Error));
		TestTrue(TEXT("Join again"), Editing().Join(Id, Editing().Tracks()[1].Id == Id ? Editing().Tracks()[2].Id : Editing().Tracks()[1].Id, Error));
		Draft().BeginDrag();
		TestTrue(TEXT("Drag"), Draft().Change(Id, ToLength(0, 133), Error));
		TestTrue(TEXT("Undo while dragging"), Undo());
		TestFalse(TEXT("The next movement of the same frame"), Draft().Change(Id, ToLength(0, 134), Error)); // nobody has looked at the tracks yet
		TestTrue(TEXT("The drag has ended"), !Draft().IsDragging() && !Draft().IsActive());
		TestTrue(TEXT("Redo"), GEditor->RedoTransaction());
		Editing().Tracks();
		Draft().BeginDrag();
		TestFalse(TEXT("Refused step of a drag"), Draft().Change(Id, ToLength(0, -1), Error));
		TestTrue(TEXT("Undo while a drag has no result yet"), Undo());
		TestFalse(TEXT("The next movement"), Draft().Change(Id, ToLength(0, 134), Error));
		TestTrue(TEXT("This drag has ended as well"), !Draft().IsDragging() && !Draft().IsActive());
		FRailwayTrackHandle Stale;
		Stale.Track = Id;
		Stale.First = Stale.Last = 99;
		TestFalse(TEXT("Old handle"), RailwayTrackHandles::Drag(Stale, FVector::ZeroVector, Error));
		TestTrue(TEXT("Undo the split"), Undo());
		Editing().Tracks();
	}

	// A curvature step that would appear at a connection
	{
		FName Rest;
		const auto View = *Editing().Find(Other);
		const FVector2D Arc = View.Range(2, 2);
		TestTrue(TEXT("Split in the curve: ") + Error.ToString(), Editing().Split(Other, (Arc.X + Arc.Y) / 2, Error, &Rest));
		Bench.S.Hold = ERailwayHold::End;
		TestTrue(TEXT("Radius of one half: ") + Error.ToString(), Draft().Change(Other, ToRadius(2, 230), Error));
		TestTrue(TEXT("The step at the connection is named"), Draft().Messages().ContainsByPredicate([](const auto& M) { return M.Severity == ERailwayIssueSeverity::Warning && M.Text.ToString().Contains(TEXT("at the connection between")); }));
		Draft().Cancel();
		Bench.S.Hold = ERailwayHold::Start;
	}
	return true;
}

/** A closed circle of two tracks: joined, it is connected with itself; split and reversed it stays closed. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayChangeRingTest, "Railway.Editor.Change.Ring", TestFlags)
bool FRailwayChangeRingTest::RunTest(const FString&)
{
	FBench Bench(*this);
	FHand Hand{*this};
	Draft().Cancel();
	const FName Id = LayCurve(*this, Hand, Bench.S);
	FText Error;
	// A closed plan of straights and half circles, written into the laid track.
	{
		auto* Asset = Editing().Find(Id)->Asset.Get();
		FTrackAlignmentDesc D;
		TArray<FText> Errors;
		if (!TestTrue(TEXT("Read"), Unreal::ToDesc(Editing().Find(Id)->Data, D, Errors) && D.Horizontal.size() > 4)) return false;
		D.Horizontal.resize(4);
		for (int32 I = 0; I < 4; ++I)
		{
			auto& E = D.Horizontal[I];
			const bool bArc = I % 2 == 1;
			E.Type = bArc ? EHorizontalElementType::Arc : EHorizontalElementType::Straight;
			E.StartCurvature = E.EndCurvature = bArc ? 1. / 100 : 0;
			E.Length = bArc ? UE_DOUBLE_PI * 100 : 150;
		}
		const double L = Railway::Edit::LengthOf(D);
		D.Profile = {{0, 5, 0}, {L, 5, 0}};
		D.Cant = {{0, 0}, {L, 0}};
		Unreal::FromDesc(D, Asset->FindTrack(Id)->Data);
		Asset->MarkChanged();
		if (!TestTrue(TEXT("Closed plan"), Editing().Find(Id) && Editing().Find(Id)->Track)) return false;
	}
	const auto Closed = [&](const TCHAR* When, int32 Tracks)
	{
		int32 Connections = 0;
		for (const auto& Asset : Editing().Assets()) Connections += Asset->Connections.Num();
		TestEqual(FString(When) + TEXT(": tracks"), Editing().Tracks().Num(), Tracks);
		TestEqual(FString(When) + TEXT(": connections"), Connections, Tracks);
		for (const auto& View : Editing().Tracks())
			for (const auto End : {ERailwayTrackEnd::Start, ERailwayTrackEnd::End}) TestNotNull(FString(When) + TEXT(": every end is connected"), Editing().ConnectionAt({View.Id, End}));
		TArray<FRailwayEditorIssue> Issues;
		Editing().Validate(Issues);
		for (const auto& I : Issues)
			if (I.Severity == ERailwayIssueSeverity::Error) AddError(FString(When) + TEXT(": ") + I.What.ToString());
	};
	FName Second;
	TestTrue(TEXT("Split: ") + Error.ToString(), Editing().Split(Id, 300, Error, &Second));
	TestTrue(TEXT("Close: ") + Error.ToString(), Editing().Connect({TPair<FRailwayTrackEnd, FRailwayTrackEnd>(FRailwayTrackEnd{Id, ERailwayTrackEnd::Start}, FRailwayTrackEnd{Second, ERailwayTrackEnd::End})}, Error));
	Closed(TEXT("Two tracks"), 2);
	const FString Two = Dump();
	TestTrue(TEXT("Join: ") + Error.ToString(), Editing().Join(Id, Second, Error));
	Closed(TEXT("Joined"), 1);
	TestTrue(TEXT("Reverse: ") + Error.ToString(), Editing().Reverse({Id}, Error));
	Closed(TEXT("Reversed"), 1);
	TestTrue(TEXT("Split again: ") + Error.ToString(), Editing().Split(Id, 420, Error));
	Closed(TEXT("Split again"), 2);
	// One end alone cannot move away from its own other end.
	Bench.S.Hold = ERailwayHold::Start;
	TestTrue(TEXT("Longer: ") + Error.ToString(), Draft().Change(Id, ToLength(0, 160), Error));
	TestFalse(TEXT("The ring is not torn"), Draft().Apply(Error));
	Draft().Cancel();
	TestTrue(TEXT("Back"), Undo() && Undo() && Undo() && Dump() == Two);
	return true;
}

/** 100 random steps, then all of them back and forward again. Every state must be exactly the one that was there before. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayChangeSequenceTest, "Railway.Editor.Change.Sequence", TestFlags)
bool FRailwayChangeSequenceTest::RunTest(const FString&)
{
	using namespace Railway::Edit;
	FBench Bench(*this);
	FHand Hand{*this};
	Draft().Cancel();
	LayCurve(*this, Hand, Bench.S);
	LayCurve(*this, Hand, Bench.S, 500);
	if (HasAnyErrors()) return false;
	FRandomStream Random(608);
	TArray<FString> States{Dump()};
	TMap<FString, int32> Done;
	int32 Refused = 0;
	const int32 First = UndoSteps();
	for (int32 Try = 0; Try < 2000 && States.Num() <= 100; ++Try)
	{
		const auto Tracks = Editing().Tracks();
		const auto& View = Tracks[Random.RandHelper(Tracks.Num())];
		const FName Id = View.Id;
		const double Length = View.Track->GetHorizontalLength(), S = Random.FRandRange(0.f, 1.f) * Length;
		const int32 Element = Random.RandHelper(View.Data.HorizontalElements.Num());
		const int32 Steps = UndoSteps();
		FText Error;
		FString What;
		bool bDone = false;
		FRailwayTrackDraft::FChange Change;
		FChangeRules Rules;
		Rules.Hold = EHold(Random.RandHelper(3));
		Rules.Heights = EHeights(Random.RandHelper(2));
		switch (Random.RandHelper(9))
		{
		case 0:
			What = TEXT("length");
			Change = [=, L = View.Data.HorizontalElements[Element].LengthMeters * Random.FRandRange(.7f, 1.4f)](const FTrackAlignmentDesc& D) { FElementChange C{size_t(Element)}; C.Length = L; return ChangeElement(D, C, Rules); };
			break;
		case 1:
			What = TEXT("radius");
			Change = [=, F = Random.FRandRange(.8f, 1.3f)](const FTrackAlignmentDesc& D) { FElementChange C{size_t(Element)}; C.StartCurvature = D.Horizontal[Element].StartCurvature * F; return ChangeElement(D, C, Rules); };
			break;
		case 2:
			What = TEXT("height");
			Change = [=, Rise = Random.FRandRange(-1.f, 1.f)](const FTrackAlignmentDesc& D) { return SetHeightAt(D, S, ElevationAt(D.Profile, S) + Rise, 15, Rules.Heights); };
			break;
		case 3:
			What = TEXT("cant");
			Change = [=, Cant = Random.FRandRange(-.08f, .08f)](const FTrackAlignmentDesc& D) { return InsertCantPoint(D, S, Cant); };
			break;
		case 4:
			What = TEXT("vertical curve");
			Change = [=, Point = size_t(Random.RandHelper(8)), L = Random.FRandRange(1.f, 40.f)](const FTrackAlignmentDesc& D) { return SetVerticalCurves(D, std::span(&Point, 1), L, {}); };
			break;
		case 5:
			What = TEXT("move");
			Change = [=, X = Random.FRandRange(-20.f, 20.f), H = Random.FRandRange(-1.f, 1.f)](const FTrackAlignmentDesc& D) { FTrackMove M; M.X = D.StartPosition.X + X; M.Heading = D.StartHeading + H; return MoveTrack(D, M); };
			break;
		case 6:
			What = TEXT("split");
			bDone = Tracks.Num() < 8 && Editing().Split(Id, S, Error);
			break;
		case 7:
			What = TEXT("join");
			for (const auto& Other : Tracks)
				if (Other.Id != Id && Editing().PlanJoin(Id, Other.Id).Problems.IsEmpty())
				{
					bDone = Editing().Join(Id, Other.Id, Error);
					break;
				}
			break;
		default:
			What = TEXT("reverse");
			bDone = Editing().Reverse({Id}, Error);
		}
		if (Change)
		{
			bDone = Draft().Change(Id, Change, Error) && Draft().Apply(Error);
			if (!bDone) Draft().Cancel();
		}
		const FString Now = Dump();
		if (!bDone || Now == States.Last())
		{
			++Refused;
			if (!TestEqual(What + TEXT(": a refused step changes nothing"), Now, States.Last()) || !TestEqual(What + TEXT(": no undo step"), UndoSteps(), Steps)) return false;
			continue;
		}
		++Done.FindOrAdd(What);
		if (!TestEqual(What + TEXT(": one undo step"), UndoSteps(), Steps + 1)) return false;
		TArray<FRailwayEditorIssue> Issues;
		Editing().Validate(Issues);
		for (const auto& I : Issues)
			if (I.Severity == ERailwayIssueSeverity::Error) { AddError(What + TEXT(": ") + I.What.ToString()); return false; }
		States.Add(Now);
	}
	FString Text;
	for (const auto& [Name, Count] : Done) Text += FString::Printf(TEXT("%s %d, "), *Name, Count);
	AddInfo(FString::Printf(TEXT("%s%d refused"), *Text, Refused));
	TestTrue(TEXT("Every kind of step was done"), Done.Num() == 9 && States.Num() == 101);
	for (int32 I = States.Num() - 2; I >= 0; --I)
		if (!TestTrue(FString::Printf(TEXT("Back to step %d"), I), Undo() && Dump() == States[I])) return false;
	TestEqual(TEXT("As many undo steps as before"), UndoSteps(), First);
	for (int32 I = 1; I < States.Num(); ++I)
		if (!TestTrue(FString::Printf(TEXT("Forward to step %d"), I), Redo() && Dump() == States[I])) return false;
	return true;
}
#endif
