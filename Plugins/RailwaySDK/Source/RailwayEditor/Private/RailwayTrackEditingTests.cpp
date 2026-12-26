#if WITH_DEV_AUTOMATION_TESTS
// Build 006.7: laying, snapping, connections, parallel tracks, selection and undo, without a viewport. Synthetic values.
#include "RailwayTrackTestTools.h"
#include "EngineUtils.h"
#include "Misc/ScopeExit.h"
#include "RailwayEditorTestTools.h"
#include "RailwayRouteOutline.h"
#include "RenderUnreal/RailwayTrackActor.h"
#include "RailwayVisualDefinitions.h"
#include "ScopedTransaction.h"

namespace RailwayTrackTest
{
constexpr auto TestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter;
constexpr auto Bad = ERailwayIssueSeverity::Error, Warned = ERailwayIssueSeverity::Warning, Noted = ERailwayIssueSeverity::Info;

/** Route in memory, 1000 mm, origin at 200 m. */
struct FBench
{
	RailwayEditorTest::FTestRoute Test;
	FSettings Settings;
	URailwayTrackSettings& S = Settings.S;
	explicit FBench(FAutomationTestBase& T)
	{
		Test.Route->DefaultGaugeMeters = 1;
		Test.Place();
		FText Error;
		T.TestTrue(TEXT("Route opens"), URailwayEditorSubsystem::Get()->OpenRoute(Test.Route.Get(), Error));
		T.AddInfo(Error.ToString());
	}
	int32 Actors() const
	{
		int32 Count = 0;
		for (TActorIterator<ARailwayTrackActor> It(Test.World); It; ++It) ++Count;
		return Count;
	}
};
const FRailwayTrackView& Only() { return Editing().Tracks()[0]; }
double LengthOf(int32 I) { return Editing().Tracks()[I].Track->GetHorizontalLength(); }
void CheckPlace(FAutomationTestBase& T, const TCHAR* What, const Railway::Edit::FEnd& E, double X, double Y, double Tolerance = 1e-6)
{
	T.TestEqual(FString(What) + TEXT(" X"), E.Position.X, X, Tolerance);
	T.TestEqual(FString(What) + TEXT(" Y"), E.Position.Y, Y, Tolerance);
}
bool Undo() { return GEditor->UndoTransaction(); }
bool Redo() { return GEditor->RedoTransaction(); }
bool HasTrackIssue(FName Code)
{
	TArray<FRailwayEditorIssue> Issues;
	Editing().Validate(Issues);
	return Issues.ContainsByPredicate([Code](const auto& I) { return I.Code == Code; });
}
}
using namespace RailwayTrackTest;

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayTracksLayTest, "Railway.Editor.Tracks.Lay", TestFlags)
bool FRailwayTracksLayTest::RunTest(const FString&)
{
	FBench Bench(*this);
	auto& S = Bench.S;
	FHand Hand{*this};
	TestEqual(TEXT("Elevation starts at the route"), S.ElevationMeters, 200., 1e-6);
	const int32 Steps = UndoSteps();

	// Mouse movements and a cancelled start leave nothing behind.
	for (int32 I = 0; I < 50; ++I) Hand.Lay.SetTarget(FVector2D(I, 2 * I));
	Hand.Click(0, 0);
	for (int32 I = 0; I < 50; ++I) Hand.Lay.SetTarget(FVector2D(I + 5, 2 * I));
	TestTrue(TEXT("Preview is valid"), Hand.Lay.Preview().bValid && Hand.Lay.Preview().Curves.Num() == 1);
	TestTrue(TEXT("Cancel"), Hand.Lay.Cancel());
	TestFalse(TEXT("Nothing to cancel twice"), Hand.Lay.Cancel());
	TestTrue(TEXT("Preview made no asset, actor or undo step"), Editing().Assets().IsEmpty() && Bench.Actors() == 0 && UndoSteps() == Steps);

	// 100 m east, then a curve to the right with transitions, then straight.
	Hand.Click(0, 0);
	Hand.Click(100, 0);
	if (!TestEqual(TEXT("One track"), Editing().Tracks().Num(), 1)) return false;
	TestEqual(TEXT("One undo step"), UndoSteps(), Steps + 1);
	TestEqual(TEXT("One actor"), Bench.Actors(), 1);
	TestEqual(TEXT("Length"), LengthOf(0), 100., 1e-9);
	CheckPlace(*this, TEXT("End"), Only().EndAt(ERailwayTrackEnd::End), 100, 0);
	TestEqual(TEXT("Height is Elevation"), Only().EndAt(ERailwayTrackEnd::End).Elevation, 0., 1e-9);

	S.Geometry = ERailwayLayGeometry::Curve;
	S.LengthMode = ERailwayLayLength::Length;
	S.RadiusMeters = 200;
	S.LengthMeters = 60;
	S.Side = ERailwayLaySide::Right;
	Hand.Lay.SetTarget(FVector2D(200, 40));
	const auto Preview = Hand.Lay.Preview();
	Hand.Click(200, 40);
	const auto End = Only().EndAt(ERailwayTrackEnd::End);
	TestEqual(TEXT("Saved end is the preview: X"), End.Position.X, Preview.Parts[0].End.Position.X, 1e-6);
	TestEqual(TEXT("Saved end is the preview: Y"), End.Position.Y, Preview.Parts[0].End.Position.Y, 1e-6);
	TestEqual(TEXT("Straight, transition, arc"), Only().Data.HorizontalElements.Num(), 3);
	// Heading behind a clothoid of 30 m and an arc of 60 m: Ls / 2R + L / R.
	TestEqual(TEXT("Heading"), End.Heading, 30. / 400 + 60. / 200, 1e-9);
	TestEqual(TEXT("Curvature"), End.Curvature, 1. / 200, 1e-12);

	// Without automatic transitions the confirmed part stays as it is.
	const auto Confirmed = Only().Data.HorizontalElements;
	S.bAutoTransitions = false;
	S.Geometry = ERailwayLayGeometry::Straight;
	S.Changed();
	TestTrue(TEXT("Switch changes no confirmed track"), Only().Data.HorizontalElements.Num() == Confirmed.Num() && Only().Data.HorizontalElements.Last().EndCurvaturePerMeter == Confirmed.Last().EndCurvaturePerMeter);
	Hand.Lay.SetTarget(FVector2D(300, 100));
	TestTrue(TEXT("Sudden change is a warning"), Hand.Lay.Preview().bValid && Hand.Says(Warned, TEXT("curvature changes suddenly")));
	Hand.Click(300, 100);
	TestEqual(TEXT("Only the straight was added"), Only().Data.HorizontalElements.Num(), 4);

	// Refused: behind the end.
	const FString Before = Dump();
	const int32 Now = UndoSteps();
	S.LengthMode = ERailwayLayLength::Mouse;
	Hand.Click(-300, -100, false);
	TestTrue(TEXT("A refused click changes nothing"), Dump() == Before && UndoSteps() == Now && Bench.Actors() == 1);
	TestTrue(TEXT("Cancel keeps confirmed track"), Hand.Lay.Cancel() && Dump() == Before);
	Hand.Click(Only().EndAt(ERailwayTrackEnd::End).Position.X, Only().EndAt(ERailwayTrackEnd::End).Position.Y);
	TestTrue(TEXT("Goes on at the end"), Hand.Lay.TrackIds() == TArray<FName>{Only().Id});
	Hand.Lay.Finish();
	TestTrue(TEXT("Finished track is selected"), URailwayEditorSubsystem::Get()->Selection() == TArray<FRailwaySelectionItem>{{RailwaySelection::Track, Only().Id.ToString()}});
	TestFalse(TEXT("Nothing is active"), Hand.Lay.IsActive());
	TestFalse(TEXT("No errors"), HasTrackIssue(TEXT("Track.Data")));

	// A curve as the first segment needs a direction.
	S.Geometry = ERailwayLayGeometry::Curve;
	Hand.Click(0, 500);
	Hand.Click(100, 520, false);
	Hand.Lay.Cancel();
	S.bStartDirection = true;
	S.StartDirectionDegrees = 0;
	Hand.Click(0, 500);
	S.LengthMode = ERailwayLayLength::Angle;
	S.ArcAngleDegrees = 90;
	S.RadiusMeters = 50;
	S.Side = ERailwayLaySide::Left;
	Hand.Click(0, 600);
	// The arc turns left by 90 degrees; its chord lies at 45 degrees to the left of the start direction.
	const auto Track = Editing().Tracks().Last();
	const auto A = Track.EndAt(ERailwayTrackEnd::Start), B = Track.EndAt(ERailwayTrackEnd::End);
	TestEqual(TEXT("Chord"), FMath::Sqrt(FMath::Square(B.Position.X - A.Position.X) + FMath::Square(B.Position.Y - A.Position.Y)), 50 * FMath::Sqrt(2.), 1e-6);
	TestEqual(TEXT("Left turn"), FMath::UnwindRadians(B.Heading - A.Heading), -UE_DOUBLE_PI / 2, 1e-9);
	Hand.Lay.Finish();

	// The wheel.
	S.RadiusMeters = 300;
	Hand.Lay.AdjustRadius(2);
	TestEqual(TEXT("Radius wheel"), S.RadiusMeters, 310.);
	Hand.Lay.AdjustGradient(-3);
	TestEqual(TEXT("Gradient wheel"), S.GradientPermille, -3.);
	const double Elevation = S.ElevationMeters;
	Hand.Lay.AdjustElevation(1);
	TestEqual(TEXT("Elevation wheel"), S.ElevationMeters, Elevation + .1, 1e-9);
	S.bSnapToTerrain = true;
	Hand.Lay.AdjustElevation(1);
	TestTrue(TEXT("With terrain it is the offset"), FMath::IsNearlyEqual(S.ElevationOffsetMeters, .1, 1e-9) && FMath::IsNearlyEqual(S.ElevationMeters, Elevation + .1, 1e-9));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayTracksUndoTest, "Railway.Editor.Tracks.Undo", TestFlags)
bool FRailwayTracksUndoTest::RunTest(const FString&)
{
	FBench Bench(*this);
	auto& S = Bench.S;
	FHand Hand{*this};
	const auto Consistent = [&](const TCHAR* When)
	{
		TestEqual(FString(When) + TEXT(": one actor per track"), Bench.Actors(), Editing().Tracks().Num());
		TestTrue(FString(When) + TEXT(": actors are complete"), Editing().ActorsAreComplete());
		for (TActorIterator<ARailwayTrackActor> It(Bench.Test.World); It; ++It)
			if (!Editing().ActorsAreComplete()) AddInfo(FString::Printf(TEXT("%s parent %s at %s"), *It->TrackId.ToString(), *GetNameSafe(It->GetAttachParentActor()), *It->GetRootComponent()->GetRelativeTransform().ToString()));
		TestFalse(FString(When) + TEXT(": valid"), HasTrackIssue(TEXT("Track.Data")) || HasTrackIssue(TEXT("Track.Connection")) || HasTrackIssue(TEXT("Track.Actors")));
	};
	/** Undo and redo of one step give exactly the same data again. */
	const auto RoundTrip = [&](const TCHAR* Name, TFunctionRef<bool()> Do)
	{
		const FString Before = Dump();
		const int32 Steps = UndoSteps();
		TestTrue(FString(Name) + TEXT(" works"), Do());
		const FString After = Dump();
		TestEqual(FString(Name) + TEXT(" is one step"), UndoSteps(), Steps + 1);
		TestNotEqual(FString(Name) + TEXT(" changes the data"), After, Before);
		TestTrue(FString(Name) + TEXT(" undo"), Undo());
		TestEqual(FString(Name) + TEXT(" is undone"), Dump(), Before);
		Consistent(Name);
		TestTrue(FString(Name) + TEXT(" redo"), Redo());
		TestEqual(FString(Name) + TEXT(" is redone"), Dump(), After);
		Consistent(Name);
	};
	FText Error;
	Hand.Click(0, 0);
	RoundTrip(TEXT("First segment"), [&] { return Hand.Click(100, 0); });
	TestTrue(TEXT("Undo of the first segment ended the chain"), !Hand.Lay.IsActive());
	Hand.Click(100, 0);
	RoundTrip(TEXT("Second segment"), [&] { return Hand.Click(150, 0); });
	Hand.Click(200, 0);
	Undo();
	Hand.Lay.Refresh(); // the next movement of the mouse
	TestEqual(TEXT("After undo the preview starts at the real end"), Hand.Lay.Preview().Parts.IsEmpty() ? -1 : Hand.Lay.Preview().Parts[0].Start.Position.X, 150., 1e-6);
	Hand.Click(180, 0);
	TestEqual(TEXT("Goes on from there"), LengthOf(0), 180., 1e-6);
	TestTrue(TEXT("No duplicate segment IDs"), Only().Data.HorizontalElements.Num() == 3);
	Hand.Lay.Finish();
	const FName First = Only().Id;

	const auto Segment = [&](int32 I) { return FRailwaySelectionItem{RailwaySelection::Segment, Editing().Find(First)->Data.HorizontalElements[I].ElementId.ToString()}; };
	FGuid Section;
	RoundTrip(TEXT("Create section"), [&] { return Editing().CreateSection({Segment(1), Segment(2)}, INVTEXT("Station"), Error, &Section); });
	TestFalse(TEXT("Overlapping section"), Editing().CreateSection({Segment(0), Segment(1)}, {}, Error));
	TestFalse(TEXT("Section with a gap"), Editing().CreateSection({Segment(0), Segment(2)}, {}, Error));
	RoundTrip(TEXT("Rename"), [&] { return Editing().SetName({RailwaySelection::Section, Section.ToString()}, INVTEXT("Yard"), Error); });
	const TSoftObjectPtr<URailwayTrackVisualDefinition> Visual(FSoftObjectPath(TEXT("/RailwaySDK/Examples/Track/Visuals/DA_SYNTH_TrackVisual_1000_Ballast.DA_SYNTH_TrackVisual_1000_Ballast")));
	RoundTrip(TEXT("Construction"), [&] { const bool bDone = Editing().SetVisual({First}, Visual, Error); AddInfo(TEXT("Construction: ") + Error.ToString()); return bDone; });
	const TSoftObjectPtr<URailwayTrackVisualDefinition> Wide(FSoftObjectPath(TEXT("/RailwaySDK/Examples/Track/Visuals/DA_SYNTH_TrackVisual_1435_CustomRail.DA_SYNTH_TrackVisual_1435_CustomRail")));
	const TSoftObjectPtr<URailwayTrackVisualDefinition> Missing(FSoftObjectPath(TEXT("/RailwaySDK/Examples/Track/Visuals/DA_Missing.DA_Missing")));
	{
		const FString Before = Dump();
		AddExpectedError(TEXT("DA_Missing"), EAutomationExpectedErrorFlags::Contains, -1);
		TestFalse(TEXT("Missing construction is refused"), Editing().SetVisual({First}, Missing, Error));
		TestTrue(TEXT("with a reason, without a change"), !Error.IsEmpty() && Dump() == Before);
		Error = {};
		const bool bWide = Editing().SetVisual({First}, Wide, Error);
		AddInfo(FString::Printf(TEXT("1435 construction on 1000 mm: %s %s"), bWide ? TEXT("accepted") : TEXT("refused"), *Error.ToString()));
		if (bWide) Undo();
	}
	{
		// A track with cant keeps its geometry bit by bit, also with a construction with another rail distance.
		auto* Asset = Editing().Find(First)->Asset.Get();
		const auto Saved = *Asset->FindTrack(First);
		for (auto& P : Asset->FindTrack(First)->Data.CantPoints) P.CantMeters = .02;
		Asset->FindTrack(First)->Data.CantReferenceWidthMeters = 1.065;
		Asset->MarkChanged();
		const auto Canted = Asset->FindTrack(First)->Data;
		for (const auto& Next : {TSoftObjectPtr<URailwayTrackVisualDefinition>(), Visual})
		{
			TestTrue(TEXT("Construction on cant: ") + Error.ToString(), Editing().SetVisual({First}, Next, Error) && Asset->FindTrack(First)->Visual == Next);
			TestTrue(TEXT("The geometry is the same"), FRailwayAlignmentData::StaticStruct()->CompareScriptStruct(&Asset->FindTrack(First)->Data, &Canted, 0));
			Undo();
		}
		const auto Warns = [&]
		{
			TArray<FRailwayEditorIssue> Issues;
			Editing().Validate(Issues);
			return Issues.ContainsByPredicate([](const auto& I) { return I.What.ToString().Contains(TEXT("the cant refers to")); });
		};
		TestFalse(TEXT("Rails 15 mm nearer are no problem"), Warns());
		Asset->FindTrack(First)->Data.CantReferenceWidthMeters = 2.065;
		Asset->MarkChanged();
		TestTrue(TEXT("A wrong reference width is reported"), Warns());
		*Asset->FindTrack(First) = Saved;
		Asset->MarkChanged();
	}
	RoundTrip(TEXT("Remove section"), [&] { return Editing().RemoveSections({{RailwaySelection::Section, Section.ToString()}}, Error); });

	// New track with a construction takes over the distance of its rails.
	S.Visual = Visual;
	Hand.Click(0, -100);
	Hand.Click(50, -100);
	Hand.Lay.Finish();
	TestTrue(TEXT("Laid with construction"), Editing().Tracks().Last().Stored()->Visual == Visual);
	TestEqual(TEXT("Rail distance"), Editing().Tracks().Last().Data.CantReferenceWidthMeters, 1.05, 1e-6);
	{ // Constructions do not name their gauge (ED-O17); the length of the sleeper is the only hint.
		const TStrongObjectPtr<URailwayTrackVisualDefinition> Copy(DuplicateObject(Visual.LoadSynchronous(), GetTransientPackage()));
		const TStrongObjectPtr<URailwaySleeperDefinition> Tie(DuplicateObject(Copy->Sleeper.LoadSynchronous(), GetTransientPackage()));
		Copy->Sleeper = Tie.Get();
		double Width;
		FText Warn;
		for (const double Size : {.9, 1.8, 2.6})
		{
			Tie->NominalLengthMeters = Size;
			const FText Why = URailwayTrackEditing::CheckVisual(Copy.Get(), 1, .014, 0, Width, Warn);
			TestEqual(FString::Printf(TEXT("Sleeper of %.1f m is too short"), Size), !Why.IsEmpty(), Size < 1);
			TestEqual(FString::Printf(TEXT("Sleeper of %.1f m is for another gauge"), Size), !Warn.IsEmpty(), Size > 2);
		}
	}
	S.Visual = nullptr;
	Undo();

	// Parallel tracks are one step.
	S.bParallel = true;
	S.ParallelSide = ERailwayParallelSide::Both;
	Hand.Click(0, 100);
	RoundTrip(TEXT("Parallel tracks"), [&] { return Hand.Click(100, 100); });
	TestEqual(TEXT("Three new tracks"), Editing().Tracks().Num(), 4);
	Hand.Lay.Finish();
	S.bParallel = false;

	// Cutting the middle out of a track.
	RoundTrip(TEXT("Delete segment"), [&] { return Editing().Delete({Segment(1)}, Error); });
	TestEqual(TEXT("Two pieces"), Editing().Tracks().Num(), 5);
	TestEqual(TEXT("First piece keeps the ID"), Editing().Find(First)->Track->GetHorizontalLength(), 100., 1e-9);
	RoundTrip(TEXT("Delete track"), [&] { return Editing().Delete({{RailwaySelection::Track, First.ToString()}}, Error); });

	// Connection
	S.Connect = ERailwayConnectMode::None;
	Hand.Click(0, 300);
	Hand.Click(50, 300);
	Hand.Lay.Finish();
	Hand.Click(50, 300);
	Hand.Click(90, 300);
	Hand.Lay.Finish();
	const auto Pairs = Editing().OpenPairs();
	TestEqual(TEXT("One pair of ends"), Pairs.Num(), 1);
	RoundTrip(TEXT("Connect"), [&] { return Editing().Connect(Pairs, Error); });
	RoundTrip(TEXT("Disconnect"), [&] { return Editing().Disconnect({Pairs[0].Key.Track}, Error); });

	// All the way back and forth again.
	const FString Last = Dump();
	int32 Count = 0;
	while (Editing().Tracks().Num() && Count < 100 && Undo()) ++Count;
	TestTrue(TEXT("Everything is undone"), Editing().Tracks().IsEmpty() && Bench.Actors() == 0);
	for (int32 I = 0; I < Count; ++I) Redo();
	TestEqual(TEXT("Everything is redone"), Dump(), Last);
	Consistent(TEXT("At last"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayTracksConnectTest, "Railway.Editor.Tracks.Connect", TestFlags)
bool FRailwayTracksConnectTest::RunTest(const FString&)
{
	FBench Bench(*this);
	auto& S = Bench.S;
	FHand Hand{*this};
	FText Error;
	const auto Connections = [] { int32 N = 0; for (const auto& A : Editing().Assets()) N += A->Connections.Num(); return N; };

	// Target track from (400, 100) to the east, with height 201 and 10 per mille.
	S.ElevationMeters = 201;
	S.GradientPermille = 0;
	Hand.Click(400, 100);
	Hand.Click(500, 100);
	Hand.Lay.Finish();
	const FName Goal = Only().Id;
	const FString GoalData = Dump();

	S.ElevationMeters = 200;
	Hand.Click(0, 0);
	Hand.Click(50, 0);
	const FName Mine = Hand.Lay.TrackIds()[0];
	S.Geometry = ERailwayLayGeometry::Curve;
	S.RadiusMeters = 150;
	Hand.Lay.SetTarget(FVector2D(399, 101));
	TestTrue(TEXT("The end is held"), Hand.Lay.Preview().Snap && *Hand.Lay.Preview().Snap == FRailwayTrackEnd{Goal, ERailwayTrackEnd::Start});
	const auto Preview = Hand.Lay.Preview();
	if (!TestTrue(TEXT("Curve and counter-curve reach the end"), Preview.bValid))
	{
		for (const auto& M : Preview.Messages) AddInfo(M.Text.ToString());
		return false;
	}
	Hand.Click(399, 101);
	TestEqual(TEXT("Connected automatically"), Connections(), 1);
	TestFalse(TEXT("The chain ends at the other track"), Hand.Lay.IsActive());
	const auto* Joined = Editing().Find(Mine);
	const auto Fit = Railway::Edit::Compare(Joined->EndAt(ERailwayTrackEnd::End), Railway::Edit::Reverse(Editing().Find(Goal)->EndAt(ERailwayTrackEnd::Start)));
	TestTrue(TEXT("Position, direction, height, gradient and cant fit"), Fit.IsContinuous() && !Fit.HasCurvatureStep());
	TestEqual(TEXT("The other track was not changed"), Editing().Find(Goal)->Track->GetHorizontalLength(), 100., 1e-9);
	TestTrue(TEXT("Other data are the same"), Dump().Contains(GoalData.Mid(2, 200)));

	// Used ends are refused with the reason.
	S.Geometry = ERailwayLayGeometry::Straight;
	Hand.Click(400, 100, false);
	TestTrue(TEXT("Branch needs a turnout"), Hand.Says(Bad, TEXT("turnout")));

	// A track that starts at a start runs the other way and is a new one.
	Hand.Click(0, 0);
	Hand.Click(-60, 0);
	TestTrue(TEXT("New track"), Hand.Lay.TrackIds()[0] != Mine);
	TestEqual(TEXT("Connected at the start"), Connections(), 2);
	Hand.Lay.Finish();

	// Manual: only offered. None: nothing.
	for (const auto Mode : {ERailwayConnectMode::Manual, ERailwayConnectMode::None})
	{
		const double Y = Mode == ERailwayConnectMode::Manual ? 300 : 400;
		S.Connect = Mode;
		Hand.Click(0, Y);
		Hand.Click(50, Y);
		Hand.Lay.Finish();
		const int32 Before = Connections();
		Hand.Click(50, Y);
		Hand.Click(100, Y);
		TestEqual(TEXT("Not connected yet"), Connections(), Before);
		TestEqual(TEXT("Offer"), Hand.Lay.Offered().Num(), Mode == ERailwayConnectMode::Manual ? 1 : 0);
		if (Mode == ERailwayConnectMode::Manual)
		{
			TestTrue(TEXT("Confirm"), Hand.Lay.ConnectOffered(Error));
			TestTrue(TEXT("Connected after the confirmation"), Connections() == Before + 1 && Hand.Lay.Offered().IsEmpty());
		}
		Hand.Lay.Finish();
	}
	S.Connect = ERailwayConnectMode::Auto;

	// Kink, height and gauge do not fit.
	Hand.Click(0, 500);
	Hand.Click(50, 500);
	Hand.Lay.Finish();
	const int32 Before = Connections();
	S.bSnapDirection = false;
	Hand.Click(100, 540);
	Hand.Click(50, 500);
	TestEqual(TEXT("Kink is not connected"), Connections(), Before);
	Hand.Lay.Finish();
	S.bSnapDirection = true;
	S.bGaugeFromRoute = false;
	S.GaugeMillimeters = 1435;
	Hand.Click(-100, 500);
	Hand.Lay.SetTarget(FVector2D(0, 500));
	TestTrue(TEXT("Other gauge is refused"), !Hand.Lay.Preview().bValid && Hand.Says(Bad, TEXT("gauge")));
	Hand.Lay.Cancel();
	S.bGaugeFromRoute = true;

	// Two ends close to each other: the nearest wins; a free end wins in the same place.
	Hand.Click(0, 700);
	Hand.Click(50, 700);
	Hand.Lay.Finish();
	S.bSnapEndpoint = false;
	Hand.Click(52, 700);
	Hand.Click(100, 700);
	Hand.Lay.Finish();
	S.bSnapEndpoint = true;
	Hand.Lay.SetTarget(FVector2D(51.4, 700));
	TestTrue(TEXT("Nearest end"), Hand.Lay.Preview().Snap && Hand.Lay.Preview().Snap->End == ERailwayTrackEnd::Start && Hand.Lay.Preview().From.X > 51.9);
	TestTrue(TEXT("Several ends are named"), Hand.Says(Noted, TEXT("close to each other")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayTracksHeightTest, "Railway.Editor.Tracks.Height", TestFlags)
bool FRailwayTracksHeightTest::RunTest(const FString&)
{
	FBench Bench(*this);
	auto& S = Bench.S;
	FHand Hand{*this};
	const auto EndHeight = [&] { return Hand.Lay.Preview().Parts.IsEmpty() ? -1 : Hand.Lay.Preview().Parts[0].End.Elevation; };

	// No terrain: understandable, and not height 0.
	S.bSnapToTerrain = true;
	Hand.Click(0, 0, false);
	TestTrue(TEXT("Missing terrain is an error"), Hand.Says(Bad, TEXT("no terrain")));
	S.bSnapToTerrain = false;

	S.ElevationMeters = 210;
	S.ElevationOffsetMeters = 2;
	Hand.Click(0, 0);
	Hand.Click(100, 0);
	TestEqual(TEXT("Start = Elevation + Offset"), Only().EndAt(ERailwayTrackEnd::Start).Elevation, 12., 1e-5);
	const auto Absolute = Editing().ToAbsolute(FVector(0, 0, Only().EndAt(ERailwayTrackEnd::Start).Elevation));
	TestTrue(TEXT("Absolute height"), Absolute && FMath::IsNearlyEqual(*Absolute, 212., 1e-5));

	// Gradient 20 per mille: vertical curve R 1000 needs 20 m and loses 10 m of the gradient.
	S.GradientPermille = 20;
	S.LengthMode = ERailwayLayLength::Length;
	S.LengthMeters = 100;
	Hand.Click(200, 0);
	TestEqual(TEXT("End gradient"), Only().EndAt(ERailwayTrackEnd::End).Grade, .02, 1e-9);
	TestEqual(TEXT("Rise = g (L - T)"), Only().EndAt(ERailwayTrackEnd::End).Elevation - 12, .02 * (100 - 10), 1e-6);

	// Numeric height.
	S.HeightMode = ERailwayLayHeight::Elevation;
	S.ElevationMeters = 213;
	S.ElevationOffsetMeters = 1;
	Hand.Lay.SetTarget(FVector2D(300, 0));
	const double Local = *Editing().ToLocalHeight(FVector2D(300, 0), 214);
	TestEqual(TEXT("Numeric height"), EndHeight(), Local, 1e-5);
	S.ElevationMeters = 260;
	Hand.Lay.SetTarget(FVector2D(300, 0));
	TestTrue(TEXT("Too high is refused with the limit"), !Hand.Lay.Preview().bValid && (Hand.Says(Bad, TEXT("cannot be reached")) || Hand.Says(Bad, TEXT("not possible"))));

	// Gradient Lock wins over Elevation, and over the terrain.
	S.bGradientLock = true;
	S.GradientPermille = 20;
	Hand.Lay.SetTarget(FVector2D(300, 0));
	TestEqual(TEXT("Locked gradient"), EndHeight(), Only().EndAt(ERailwayTrackEnd::End).Elevation + 2, 1e-9);
	S.bSnapToTerrain = true;
	Hand.Lay.SetTarget(FVector2D(300, 0));
	TestTrue(TEXT("Lock wins over terrain and says so"), Hand.Lay.Preview().bValid && Hand.Says(Noted, TEXT("terrain does not set")));
	S.bSnapToTerrain = false;
	Hand.Lay.Finish();

	// Lock against the height of another end.
	S.bGradientLock = false;
	S.HeightMode = ERailwayLayHeight::Gradient;
	S.LengthMode = ERailwayLayLength::Mouse;
	S.ElevationOffsetMeters = 0;
	S.GradientPermille = 0;
	S.ElevationMeters = 203;
	Hand.Click(200, 300);
	Hand.Click(300, 300);
	Hand.Lay.Finish();
	S.ElevationMeters = 200;
	Hand.Click(0, 300);
	Hand.Click(50, 300);
	S.bGradientLock = true;
	Hand.Lay.SetTarget(FVector2D(200, 300));
	TestTrue(TEXT("Lock against another height is refused"), !Hand.Lay.Preview().bValid && Hand.Says(Bad, TEXT("locked gradient")));
	S.bGradientLock = false;
	Hand.Click(200, 300);
	const auto Pair = Editing().Tracks().Last();
	TestTrue(TEXT("Height and gradient of the end"), FMath::IsNearlyEqual(Pair.EndAt(ERailwayTrackEnd::End).Elevation, 3., 1e-4) && FMath::Abs(Pair.EndAt(ERailwayTrackEnd::End).Grade) < 1e-9);

	// Cant: the right curve raises the left rail. Without a transition it is refused.
	S.LengthMode = ERailwayLayLength::Length;
	S.LengthMeters = 40;
	S.Side = ERailwayLaySide::Right;
	S.Geometry = ERailwayLayGeometry::Straight;
	Hand.Click(0, 600);
	Hand.Click(50, 600);
	S.Geometry = ERailwayLayGeometry::Curve;
	S.CantMillimeters = 50;
	S.bAutoTransitions = false;
	Hand.Click(100, 610, false);
	S.bAutoTransitions = true;
	Hand.Click(100, 610);
	const auto Curved = Editing().Tracks().Last();
	TestEqual(TEXT("Cant"), Curved.EndAt(ERailwayTrackEnd::End).Cant, .05, 1e-9);
	const double L = Curved.Track->GetHorizontalLength();
	TestTrue(TEXT("Outer rail is higher"), Curved.Track->EvaluateLeftRail(Railway::Track::FStation(L)).Value.Z > Curved.Track->EvaluateRightRail(Railway::Track::FStation(L)).Value.Z + .04);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayTracksParallelTest, "Railway.Editor.Tracks.Parallel", TestFlags)
bool FRailwayTracksParallelTest::RunTest(const FString&)
{
	FBench Bench(*this);
	auto& S = Bench.S;
	FHand Hand{*this};
	S.bParallel = true;
	S.ParallelCount = 2;
	S.ParallelSide = ERailwayParallelSide::Both;
	S.ParallelSpacingMeters = 4.5;
	Hand.Click(0, 0);
	Hand.Click(80, 0);
	S.Geometry = ERailwayLayGeometry::Curve;
	S.LengthMode = ERailwayLayLength::Length;
	S.LengthMeters = 100;
	S.RadiusMeters = 200;
	S.Side = ERailwayLaySide::Right;
	S.GradientPermille = 10;
	Hand.Lay.SetTarget(FVector2D(200, 50));
	TestTrue(TEXT("Preview shows all tracks"), Hand.Lay.Preview().bValid && Hand.Lay.Preview().Curves.Num() == 5);
	const int32 Steps = UndoSteps();
	Hand.Click(200, 50);
	TestEqual(TEXT("One step"), UndoSteps(), Steps + 1);
	S.Geometry = ERailwayLayGeometry::Straight;
	Hand.Click(260, 160);
	if (!TestEqual(TEXT("Five tracks"), Editing().Tracks().Num(), 5)) return false;
	const auto Main = Editing().Tracks()[0];
	const double L = Main.Track->GetHorizontalLength();
	for (const auto& View : Editing().Tracks())
	{
		const double Offset = View.Stored()->ParallelOffsetMeters;
		// The turning angle A changes the length of a parallel by -Offset * A, whatever the shape is (Steiner).
		const double Angle = FMath::UnwindRadians(Main.EndAt(ERailwayTrackEnd::End).Heading);
		TestEqual(FString::Printf(TEXT("Length at %.1f"), Offset), View.Track->GetHorizontalLength(), L - Offset * Angle, 2e-3);
		TestTrue(TEXT("Same group"), View.Stored()->ParallelGroup.IsValid() && View.Stored()->ParallelGroup == Main.Stored()->ParallelGroup);
		// Every point of the parallel has its distance to the reference, measured to a dense polyline of it.
		double Worst = 0;
		for (double At = 0; At <= View.Track->GetHorizontalLength(); At += 3.7)
		{
			const auto P = View.Track->EvaluateReferencePosition(Railway::Track::FStation(At)).Value;
			double Best = 1e9;
			for (double M = 0; M <= L; M += .05)
			{
				const auto Q = Main.Track->EvaluateReferencePosition(Railway::Track::FStation(M)).Value;
				Best = FMath::Min(Best, FMath::Square(P.X - Q.X) + FMath::Square(P.Y - Q.Y));
			}
			Worst = FMath::Max(Worst, FMath::Abs(FMath::Sqrt(Best) - FMath::Abs(Offset)));
		}
		if (Offset) TestTrue(FString::Printf(TEXT("Spacing at %.1f: largest error %.3f mm"), Offset, Worst * 1000), Worst < 3e-4);
		double Smallest = 1e9;
		for (const auto& E : View.Data.HorizontalElements)
			if (E.Type == ERailwayHorizontalElementType::Arc) Smallest = FMath::Min(Smallest, 1 / FMath::Abs(E.StartCurvaturePerMeter));
		TestEqual(FString::Printf(TEXT("Radius at %.1f"), Offset), Smallest, 200 - Offset, 1e-6);
		TestEqual(TEXT("Same height at the end"), View.EndAt(ERailwayTrackEnd::End).Elevation, Main.EndAt(ERailwayTrackEnd::End).Elevation, 1e-6);
		// The same rise on another length: the gradient differs by the ratio of the lengths, below 0.1 per mille here.
		TestEqual(TEXT("Nearly the same gradient at the end"), View.EndAt(ERailwayTrackEnd::End).Grade, Main.EndAt(ERailwayTrackEnd::End).Grade, 1e-4);
	}
	// Changed settings do not touch the running chain, and say so.
	S.ParallelSpacingMeters = 6;
	Hand.Lay.SetTarget(FVector2D(280, 220));
	TestTrue(TEXT("Later"), Hand.Says(Noted, TEXT("next track")));
	Hand.Lay.Finish();
	// The chain goes on with all tracks at its end.
	S.ParallelSpacingMeters = 4.5;
	const auto End = Editing().Tracks()[0].EndAt(ERailwayTrackEnd::End);
	Hand.Click(End.Position.X, End.Position.Y);
	for (const auto& View : Editing().Tracks())
	{
		const auto F = Railway::Edit::Compare(View.EndAt(ERailwayTrackEnd::End), Railway::Edit::Reverse(Railway::Edit::Beside(End, View.Stored()->ParallelOffsetMeters)));
		AddInfo(FString::Printf(TEXT("Fit d %.3g h %.3g dir %.3g k %.3g g %.3g c %.3g"), F.Distance, F.Height, F.Heading, F.Curvature, F.Grade, F.Cant));
	}
	TestEqual(TEXT("All five go on"), Hand.Lay.TrackIds().Num(), 5);
	Hand.Lay.Finish();

	// An inner radius that does not exist is refused; no track is left out silently.
	S.ParallelSpacingMeters = 6;
	Hand.Click(0, 1000);
	Hand.Click(80, 1000);
	const FString Before = Dump();
	S.Geometry = ERailwayLayGeometry::Curve;
	S.bAutoTransitions = false;
	S.RadiusMeters = 11;
	S.LengthMeters = 10;
	Hand.Click(90, 1010, false);
	TestTrue(TEXT("The track is named"), Hand.Says(Bad, TEXT("Parallel track")));
	TestEqual(TEXT("Nothing was laid"), Dump(), Before);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayTracksGridTest, "Railway.Editor.Tracks.Snapping", TestFlags)
bool FRailwayTracksGridTest::RunTest(const FString&)
{
	FBench Bench(*this);
	auto& S = Bench.S;
	FHand Hand{*this};
	S.bSnapGrid = true;
	S.GridMeters = 10;
	Hand.Click(12, -17);
	Hand.Click(59, -20);
	CheckPlace(*this, TEXT("Start on the grid"), Only().EndAt(ERailwayTrackEnd::Start), 10, -20);
	TestEqual(TEXT("Length on the grid"), LengthOf(0), 50., 1e-9);
	Hand.Lay.Finish();
	// The end wins over the grid; each snap can be switched off.
	Hand.Lay.SetTarget(FVector2D(61.5, -21));
	TestTrue(TEXT("End wins over grid"), Hand.Lay.Preview().Snap.IsSet());
	S.bSnapEndpoint = false;
	Hand.Lay.SetTarget(FVector2D(61.5, -21));
	TestTrue(TEXT("Endpoint off"), !Hand.Lay.Preview().Snap && Hand.Lay.Preview().Snaps.Num() == 1);
	S.bSnapGrid = false;
	Hand.Lay.SetTarget(FVector2D(61.5, -21));
	TestTrue(TEXT("Everything off"), Hand.Lay.Preview().Snaps.IsEmpty() && FMath::IsNearlyEqual(Hand.Lay.Preview().From.X, 61.5));
	S.bSnapEndpoint = true;
	S.SnapDistanceMeters = 1;
	Hand.Lay.SetTarget(FVector2D(61.5, -20));
	TestFalse(TEXT("Snap distance"), Hand.Lay.Preview().Snap.IsSet());
	S.SnapDistanceMeters = 3;
	S.bSnapGradient = false;
	Hand.Click(60, -20);
	TestTrue(TEXT("Without gradient a new track starts"), Hand.Lay.IsActive() && Hand.Lay.TrackIds().IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayTracksSelectTest, "Railway.Editor.Tracks.Select", TestFlags)
bool FRailwayTracksSelectTest::RunTest(const FString&)
{
	FBench Bench(*this);
	auto& S = Bench.S;
	FHand Hand{*this};
	auto& Editor = *URailwayEditorSubsystem::Get();
	Hand.Click(0, 0);
	for (int32 I = 1; I <= 6; ++I) Hand.Click(20 * I, 0);
	Hand.Lay.Finish();
	Hand.Click(0, 50);
	Hand.Click(100, 50);
	Hand.Lay.Finish();
	Editor.Refresh();
	const FName A = Editing().Tracks()[0].Id, B = Editing().Tracks()[1].Id;
	const FTransform World = *Editing().RouteToWorld();
	const auto Pick = [&](double X, double Y) { return Editing().Pick(FRay(World.TransformPosition(FVector(X, Y, 100) * 100), World.TransformVectorNoScale(FVector::DownVector), true), .012); };
	TestTrue(TEXT("Hit the third segment"), Pick(50, .5) && Pick(50, .5)->Track == A && Pick(50, .5)->Element == 2);
	TestFalse(TEXT("Nothing between the tracks"), Pick(50, 25).IsSet());

	FRailwayTrackHit Anchor;
	const auto Click = [&](double X, double Y, bool bCtrl, bool bShift) { Editor.Select(RailwayTrackSelection::Click(Editor.Selection(), Pick(X, Y), S.SelectUnit, bCtrl, bShift, Anchor)); return Editor.Selection().Num(); };
	TestEqual(TEXT("Click"), Click(30, 0, false, false), 1);
	TestEqual(TEXT("Shift selects up to here"), Click(90, 0, false, true), 4);
	TestEqual(TEXT("Shift again from the same anchor"), Click(50, 0, false, true), 2);
	TestEqual(TEXT("Ctrl adds"), Click(50, 50, true, false), 3);
	TestEqual(TEXT("Ctrl removes"), Click(50, 50, true, false), 2);
	Click(30, 0, false, false);
	TestEqual(TEXT("Shift in another track adds"), Click(50, 50, false, true), 2);
	TestEqual(TEXT("Click selects one again"), Click(10, 0, false, false), 1);
	TestEqual(TEXT("Click beside selects nothing"), Click(50, 25, false, false), 0);

	// Sections
	FText Error;
	FGuid Id;
	const auto Segments = [&](int32 From, int32 To) { TArray<FRailwaySelectionItem> R; for (int32 I = From; I <= To; ++I) R.Add({RailwaySelection::Segment, Editing().Find(A)->Data.HorizontalElements[I].ElementId.ToString()}); return R; };
	TestTrue(TEXT("Section"), Editing().CreateSection(Segments(1, 3), INVTEXT("Platform"), Error, &Id));
	Editor.Refresh();
	S.SelectUnit = ERailwaySelectUnit::Section;
	Click(50, 0, false, false);
	TestTrue(TEXT("Section is selected"), Editor.Selection() == TArray<FRailwaySelectionItem>{{RailwaySelection::Section, Id.ToString()}});
	Click(110, 0, false, true);
	TestEqual(TEXT("Section and the segments behind it"), Editor.Selection().Num(), 3);
	S.SelectUnit = ERailwaySelectUnit::Track;
	Click(50, 0, false, false);
	Click(50, 50, true, false);
	TestEqual(TEXT("Two tracks"), RailwayTrackSelection::Tracks(Editor.Selection()).Num(), 2);

	// The outline has the same hierarchy: tracks, sections, segments.
	const auto Row = RailwayRouteOutline::Find(Editor.Outline(), {RailwaySelection::Track, A.ToString()});
	if (TestTrue(TEXT("Track in the outline"), Row && Row->Item.Id == A.ToString()))
	{
		TestEqual(TEXT("Segment, section, two segments"), Row->Children.Num(), 4);
		TestTrue(TEXT("Section has its segments"), Row->Children.IsValidIndex(1) && Row->Children[1]->Item.Kind == RailwaySelection::Section && Row->Children[1]->Children.Num() == 3);
	}

	// Rectangle in a top view: 1 pixel = 1 m.
	const auto Project = [&](const FVector& P, FVector2D& Screen) { Screen = FVector2D(World.InverseTransformPosition(P) / 100); return true; };
	S.SelectUnit = ERailwaySelectUnit::Segment;
	TestEqual(TEXT("Rectangle over two segments"), RailwayTrackSelection::InRectangle(FBox2D(FVector2D(21, -5), FVector2D(59, 5)), Project, S.SelectUnit).Num(), 2);
	S.SelectUnit = ERailwaySelectUnit::Track;
	TestEqual(TEXT("Rectangle over both tracks"), RailwayTrackSelection::InRectangle(FBox2D(FVector2D(-5, -5), FVector2D(200, 60)), Project, S.SelectUnit).Num(), 2);

	// Properties of several items: shared changes go to all of them.
	TArray<TStrongObjectPtr<URailwayTrackProperties>> Items;
	for (const FName Track : {A, B}) TestTrue(TEXT("Values"), Items.Emplace_GetRef(NewObject<URailwayTrackProperties>())->Read({RailwaySelection::Track, Track.ToString()}));
	TestTrue(TEXT("Values are correct"), FMath::IsNearlyEqual(Items[0]->LengthMeters, 120.) && FMath::IsNearlyEqual(Items[1]->LengthMeters, 100.) && Items[0]->Segments == 6 && Items[0]->GaugeMillimeters == 1000);

	// Undo removes selected track: the selection follows.
	Editor.Select({{RailwaySelection::Track, B.ToString()}});
	TestTrue(TEXT("Delete"), Editing().Delete(Editor.Selection(), Error));
	Editor.Refresh();
	TestTrue(TEXT("Deleted track is not selected"), Editor.Selection().IsEmpty());
	Undo();
	Editor.Refresh();
	Editor.Select({{RailwaySelection::Track, B.ToString()}});
	TestEqual(TEXT("It can be selected after undo"), Editor.Selection().Num(), 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayTracksValidationTest, "Railway.Editor.Tracks.Validation", TestFlags)
bool FRailwayTracksValidationTest::RunTest(const FString&)
{
	FBench Bench(*this);
	FHand Hand{*this};
	FText Error;
	Hand.Click(0, 0);
	Hand.Click(50, 0);
	Hand.Click(100, 0);
	Hand.Lay.Finish();
	Hand.Click(0, 0);
	Hand.Click(-50, 0);
	Hand.Lay.Finish();
	TArray<FRailwayEditorIssue> Issues;
	Editing().Validate(Issues);
	TestTrue(TEXT("No issue"), Issues.IsEmpty());
	for (const auto& I : Issues) AddInfo(TEXT("Issue: ") + I.What.ToString());
	auto* Asset = Editing().Assets()[0].Get();
	/** Damage as only a bug or an edited file could cause it, and back. */
	const auto Break = [&](const TCHAR* What, FName Code, TFunctionRef<void()> Do)
	{
		const auto Tracks = Asset->Tracks;
		const auto Connections = Asset->Connections;
		Do();
		Asset->MarkChanged();
		TestTrue(What, HasTrackIssue(Code));
		Asset->Tracks = Tracks;
		Asset->Connections = Connections;
		Asset->MarkChanged();
		TestFalse(FString(What) + TEXT(", repaired"), HasTrackIssue(Code));
	};
	Break(TEXT("Not a number"), TEXT("Track.Data"), [&] { Asset->Tracks[0].Data.HorizontalElements[0].LengthMeters = NAN; });
	Break(TEXT("Length zero"), TEXT("Track.Data"), [&] { Asset->Tracks[0].Data.HorizontalElements[0].LengthMeters = 0; });
	Break(TEXT("Gauge zero"), TEXT("Track.Data"), [&] { Asset->Tracks[0].Data.GaugeMeters = 0; });
	Break(TEXT("Same track twice"), TEXT("Track.Data"), [&] { Asset->Tracks.Add(FRailwayStoredTrack(Asset->Tracks[0])); });
	Break(TEXT("Connection to nothing"), TEXT("Track.Connection"), [&] { Asset->Connections[0].TrackB = TEXT("Gone"); });
	Break(TEXT("Connection of ends that moved"), TEXT("Track.Connection"), [&] { Asset->Tracks[1].Data.StartPositionMeters.Y += 1; });
	AddExpectedError(TEXT("DA_Missing"), EAutomationExpectedErrorFlags::Contains, -1);
	Break(TEXT("Missing construction"), TEXT("Track.Construction"), [&] { Asset->Tracks[0].Visual = FSoftObjectPath(TEXT("/Game/DA_Missing.DA_Missing")); });

	// A deleted actor does not delete the track.
	for (TActorIterator<ARailwayTrackActor> It(Bench.Test.World); It; ++It)
	{
		const FScopedTransaction Transaction(INVTEXT("Delete actor"));
		Bench.Test.World->EditorDestroyActor(*It, true);
		break;
	}
	TestTrue(TEXT("Missing actor is reported"), HasTrackIssue(TEXT("Track.Actors")) && Editing().Tracks().Num() == 2);
	TestTrue(TEXT("Show Tracks"), Editing().RestoreActors(Error) && Bench.Actors() == 2);
	TestFalse(TEXT("Repaired"), HasTrackIssue(TEXT("Track.Actors")));

	// Another route: its tracks are neither visible nor changed. Back again: everything is there.
	const FString Before = Dump();
	{
		TStrongObjectPtr<URailwayRouteDefinition> Other(NewObject<URailwayRouteDefinition>(GetTransientPackage(), NAME_None, RF_Transactional));
		Other->DefinitionId = TEXT("OtherRoute");
		Other->Geo = Bench.Test.Geo.Get();
		URailwayEditorSubsystem::Get()->OpenRoute(Other.Get(), Error);
		TestTrue(TEXT("No track of the first route"), Editing().Tracks().IsEmpty());
		FText Why;
		Hand.Lay.SetTarget(FVector2D(0, 0));
		TestTrue(TEXT("Wrong level: nothing can be laid"), !Hand.Lay.Click(Why) && !Why.IsEmpty());
	}
	URailwayEditorSubsystem::Get()->OpenRoute(Bench.Test.Route.Get(), Error);
	TestEqual(TEXT("First route again"), Dump(), Before);
	URailwayEditorSubsystem::Get()->CloseRoute();
	FText Why;
	TestTrue(TEXT("Without a route"), !Editing().CanEdit(Why) && !Why.IsEmpty() && Editing().Tracks().IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayTracksSpeedTest, "Railway.Editor.Tracks.Performance", TestFlags)
bool FRailwayTracksSpeedTest::RunTest(const FString&)
{
	FBench Bench(*this);
	auto& S = Bench.S;
	FHand Hand{*this};
	// 100 tracks with 100 segments each.
	Hand.Click(0, 0);
	Hand.Click(10, 0);
	Hand.Lay.Finish();
	auto* Asset = Editing().Assets()[0].Get();
	const auto One = Asset->Tracks[0];
	Asset->Tracks.Reset();
	for (int32 I = 0; I < 100; ++I)
	{
		auto& Track = Asset->Tracks.Add_GetRef(One);
		Track.Data.SegmentId = URailwayTrackGeometryDefinition::NewTrackId();
		Track.Data.StartPositionMeters.Y = 10 * I;
		const auto Element = Track.Data.HorizontalElements[0];
		Track.Data.HorizontalElements.Reset();
		for (int32 J = 0; J < 100; ++J) Track.Data.HorizontalElements.Add_GetRef(Element).ElementId = FGuid::NewGuid();
		Track.Data.ProfilePoints.Last().StationMeters = Track.Data.CantPoints.Last().StationMeters = 1000;
	}
	const auto Time = [](TFunctionRef<void()> Do) { const double T = FPlatformTime::Seconds(); Do(); return (FPlatformTime::Seconds() - T) * 1000; };
	Asset->MarkChanged();
	AddInfo(FString::Printf(TEXT("First evaluation of 10,000 segments: %.1f ms"), Time([] { Editing().Tracks(); })));
	TestTrue(TEXT("Tracks are valid"), Editing().Tracks().Num() == 100 && Editing().Tracks()[99].Track);
	FText Error;
	AddInfo(FString::Printf(TEXT("Actors for 100 tracks: %.1f ms"), Time([&] { Editing().RestoreActors(Error); })));

	/** Median and largest value of many mouse positions. */
	const auto Many = [&](const TCHAR* Name, double Limit, TFunctionRef<void(int32)> Do)
	{
		TArray<double> All;
		for (int32 I = 0; I < 300; ++I) All.Add(Time([&] { Do(I); }));
		All.Sort();
		const FString Text = FString::Printf(TEXT("%s: median %.3f ms, 95%% %.3f ms, largest %.3f ms, target %.0f ms"), Name, All[150], All[285], All.Last(), Limit);
		AddInfo(Text);
		TestTrue(Text, All[285] <= Limit);
	};
	const FTransform World = *Editing().RouteToWorld();
	const auto RayAt = [&](int32 I) { const FVector To = World.TransformPosition(FVector(37 * I % 1000, 17 * I % 990, 0) * 100), From = To + FVector(-30000, 20000, 25000); return FRay(From, To - From, false); };
	Many(TEXT("Search a track under the mouse"), 2, [&](int32 I) { Editing().Pick(RayAt(I), .012); });
	Many(TEXT("Search track ends"), 2, [&](int32 I) { Editing().NearestEnd(FVector2D(I % 3 ? 1000 : 0, 10 * (I % 100)), 3); });
	S.bSnapEndpoint = false;
	Hand.Click(-500, -500);
	Hand.Click(-400, -500);
	S.bSnapEndpoint = true;
	S.Geometry = ERailwayLayGeometry::Curve;
	Many(TEXT("Mouse movement: search and preview of a curve"), 33, [&](int32 I) { Hand.Lay.SetTarget(FRay(World.TransformPosition(FVector(-300 + I * .5, -480 + I * .3, 200) * 100), FVector::DownVector)); });
	Hand.Lay.Finish();
	S.Visual = TSoftObjectPtr<URailwayTrackVisualDefinition>(FSoftObjectPath(TEXT("/RailwaySDK/Examples/Track/Visuals/DA_SYNTH_TrackVisual_1435_CustomRail.DA_SYNTH_TrackVisual_1435_CustomRail")));
	Hand.Lay.SetTarget(FVector2D(-900, -500)); // loads the construction
	Many(TEXT("Mouse movement: start of a track with a construction"), 33, [&](int32 I) { Hand.Lay.SetTarget(FVector2D(-900 + I, -500)); });
	S.Visual = nullptr;
	S.bParallel = true;
	S.ParallelCount = 4;
	S.ParallelSide = ERailwayParallelSide::Both;
	S.Geometry = ERailwayLayGeometry::Straight;
	Hand.Click(-900, -900);
	Hand.Click(-800, -900);
	S.Geometry = ERailwayLayGeometry::Curve;
	Many(TEXT("Mouse movement: preview of a curve with 8 parallel tracks"), 33, [&](int32 I) { Hand.Lay.SetTarget(FVector2D(-700 + I * .5, -870 + I * .3)); });
	double T = Time([&] { Hand.Click(-600, -850); });
	AddInfo(FString::Printf(TEXT("Confirm 9 tracks beside 10,000 segments: %.1f ms"), T));
	T = Time([] { Undo(); });
	AddInfo(FString::Printf(TEXT("Undo of it: %.1f ms"), T));
	Hand.Lay.Finish();
	S.bParallel = false;

	// A long track goes on; the rest is not calculated again.
	S.Geometry = ERailwayLayGeometry::Straight;
	Hand.Click(1000, 990);
	T = Time([&] { Hand.Click(1050, 990); });
	AddInfo(FString::Printf(TEXT("Confirm a segment of a track with 100 segments: %.1f ms"), T));
	T = Time([] { Undo(); });
	AddInfo(FString::Printf(TEXT("Undo of it: %.1f ms"), T));
	AddInfo(FString::Printf(TEXT("Refresh of outline and validation: %.1f ms"), Time([] { URailwayEditorSubsystem::Get()->Refresh(); })));
	TArray<FRailwaySelectionItem> All;
	for (const auto& View : Editing().Tracks())
		for (const auto& E : View.Data.HorizontalElements) All.Add({RailwaySelection::Segment, E.ElementId.ToString()});
	AddInfo(FString::Printf(TEXT("Select %d segments: %.1f ms"), All.Num(), Time([&] { URailwayEditorSubsystem::Get()->Select(All); })));
	// The target of the performance strategy is a track geometry with 1000 segments.
	URailwayEditorSubsystem::Get()->Select({});
	Asset->Tracks.SetNum(10);
	Asset->MarkChanged();
	Editing().RestoreActors(Error);
	TArray<double> Confirm, Back;
	for (int32 I = 0; I < 9; ++I)
	{
		Hand.Lay.Finish();
		Hand.Click(1000, 10 * I);
		Confirm.Add(Time([&] { Hand.Click(1050, 10 * I); }));
		Back.Add(Time([] { Undo(); }));
	}
	Confirm.Sort();
	Back.Sort();
	AddInfo(FString::Printf(TEXT("1000 segments in the asset: confirm median %.1f ms, largest %.1f ms; undo median %.1f ms, largest %.1f ms; target 50 ms"), Confirm[4], Confirm.Last(), Back[4], Back.Last()));
	if (Confirm[4] > 50 || Back[4] > 50) AddWarning(TEXT("Target of 50 ms missed"));
	TestTrue(TEXT("No step takes longer than 250 ms"), Confirm.Last() < 250 && Back.Last() < 250);
	return true;
}

/** Findings of the review of Build 006.7. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayTracksReviewTest, "Railway.Editor.Tracks.Review", TestFlags)
bool FRailwayTracksReviewTest::RunTest(const FString&)
{
	FBench Bench(*this);
	auto& S = Bench.S;
	FHand Hand{*this};
	FText Error;
	const FTransform World = *Editing().RouteToWorld();

	// A track that meets the start of another one by the grid, without the snap to ends, is connected and must not go on.
	Hand.Click(50, 0);
	Hand.Click(100, 0);
	Hand.Lay.Finish();
	S.bSnapEndpoint = false;
	S.bSnapGrid = true;
	Hand.Click(0, 0);
	Hand.Click(50, 0);
	TestEqual(TEXT("Connected"), Editing().Assets()[0]->Connections.Num(), 1);
	TestFalse(TEXT("The chain ends there"), Hand.Lay.IsActive());
	{
		FRailwayTrackCommit More;
		const auto* View = Editing().Find(Editing().Tracks()[1].Id);
		Railway::Edit::FPlanRequest Q;
		Q.Start = View->EndAt(ERailwayTrackEnd::End);
		Q.Length = 30;
		auto Part = Railway::Edit::MakePlan(Q);
		Railway::Edit::MakeProfile(Part, {});
		Railway::Edit::MakeCant(Part, 0);
		More.Lines.Add({View->Id, Part});
		const FString Before = Dump();
		TestTrue(TEXT("A connected end cannot be extended"), !Editing().Commit(More, Error) && !Error.IsEmpty() && Dump() == Before);
	}
	S.bSnapGrid = false;
	S.bSnapEndpoint = true;

	// Snap Distance also counts sideways: 4.5 m beside an end, seen from 300 m.
	const auto RayTo = [&](const FVector& Local) { const FVector To = World.TransformPosition(Local * 100), From = To + FVector(0, -15000, 26000); return FRay(From, To - From, false); };
	S.ElevationMeters = 200;
	Hand.Lay.SetTarget(RayTo(FVector(100, 4.5, 0)));
	TestFalse(TEXT("4.5 m beside an end does not snap at 3 m"), Hand.Lay.Preview().Snap.IsSet());
	Hand.Lay.SetTarget(RayTo(FVector(100, 1.5, 0)));
	TestTrue(TEXT("1.5 m beside it does"), Hand.Lay.Preview().Snap.IsSet());

	// Settings changed after the first click
	S.Geometry = ERailwayLayGeometry::Curve;
	Hand.Click(0, 300);
	Hand.Click(100, 320, false);
	S.bStartDirection = true;
	S.StartDirectionDegrees = 0;
	S.Changed();
	Hand.Lay.SetTarget(FVector2D(100, 320));
	TestTrue(TEXT("Set Start Direction helps at once"), Hand.Lay.Preview().bValid);
	S.bParallel = true;
	S.Changed();
	TestEqual(TEXT("Parallels before the first segment"), Hand.Lay.Preview().Parts.Num(), 2);
	const FVector Begin = Hand.Lay.Preview().From;
	S.bSnapGrid = true;
	S.GridMeters = 7;
	S.Changed();
	TestTrue(TEXT("The grid does not move a start"), Hand.Lay.Preview().From.Equals(Begin, 1e-9));
	S.bSnapGrid = false;
	S.bGaugeFromRoute = false;
	S.GaugeMillimeters = 750;
	S.Changed();
	Hand.Click(100, 320);
	TestTrue(TEXT("Both have the new gauge"), Editing().Tracks().Num() == 4 && Editing().Tracks()[2].Data.GaugeMeters == .75 && Editing().Tracks()[3].Data.GaugeMeters == .75);
	S.GaugeMillimeters = 600;
	S.Changed();
	Hand.Lay.SetTarget(FVector2D(180, 360));
	TestTrue(TEXT("Later changes are explained"), Hand.Says(Noted, TEXT("changed gauge")));
	Hand.Lay.Finish();
	S.bParallel = S.bStartDirection = false;
	S.bGaugeFromRoute = true;
	S.Geometry = ERailwayLayGeometry::Straight;

	// The message of the wheel stays while the mouse stands still.
	const FRay Still = RayTo(FVector(0, 600, 0));
	Hand.Lay.SetTarget(Still);
	S.HeightMode = ERailwayLayHeight::Elevation;
	Hand.Lay.AdjustGradient(1);
	Hand.Lay.SetTarget(Still);
	TestTrue(TEXT("Message stays"), Hand.Says(Noted, TEXT("Height From is now Gradient")));
	Hand.Lay.SetTarget(RayTo(FVector(5, 600, 0)));
	TestFalse(TEXT("until the mouse moves"), Hand.Says(Noted, TEXT("Height From is now Gradient")));

	// A preview names a construction that does not fit, before the click.
	Hand.Click(0, 700);
	Hand.Click(50, 700);
	AddExpectedError(TEXT("DA_Missing"), EAutomationExpectedErrorFlags::Contains, -1);
	S.Visual = TSoftObjectPtr<URailwayTrackVisualDefinition>(FSoftObjectPath(TEXT("/RailwaySDK/Examples/Track/Visuals/DA_Missing.DA_Missing")));
	Hand.Lay.SetTarget(FVector2D(90, 700));
	TestFalse(TEXT("Missing construction is red"), Hand.Lay.Preview().bValid);
	S.Visual = nullptr;
	Hand.Lay.Finish();

	// Shift after a selection made elsewhere starts there.
	const auto& Track = Editing().Tracks()[0];
	const auto Anchor = RailwayTrackSelection::AnchorOf({{RailwaySelection::Segment, Track.Data.HorizontalElements[0].ElementId.ToString()}});
	TestTrue(TEXT("Anchor of a selection"), Anchor.Track == Track.Id && Anchor.Element == 0 && RailwayTrackSelection::AnchorOf({}).Track.IsNone());

	// The construction of several tracks changes together or not at all: the gauge of the second one is too wide for the sleepers.
	{
		auto* Asset = Editing().Assets()[0].Get();
		const auto Saved = Asset->Tracks;
		Asset->Tracks[1].Data.GaugeMeters = 2;
		Asset->Tracks[1].Data.CantReferenceWidthMeters = 2.065;
		Asset->MarkChanged();
		const FString Before = Dump();
		TArray<TStrongObjectPtr<URailwayTrackProperties>> Both;
		TArray<const UObject*> Objects;
		for (int32 I = 0; I < 2; ++I)
		{
			Both.Emplace(NewObject<URailwayTrackProperties>());
			Both[I]->Read({RailwaySelection::Track, Asset->Tracks[I].Data.SegmentId.ToString()});
			Both[I]->Visual = FSoftObjectPath(TEXT("/RailwaySDK/Examples/Track/Visuals/DA_SYNTH_TrackVisual_1000_Ballast.DA_SYNTH_TrackVisual_1000_Ballast"));
			Objects.Add(Both[I].Get());
		}
		for (int32 I = 0; I < 2; ++I)
		{
			FPropertyChangedEvent Event(URailwayTrackProperties::StaticClass()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(URailwayTrackProperties, Visual)), EPropertyChangeType::ValueSet, Objects);
			Both[I]->PostEditChangeProperty(Event);
		}
		TestEqual(TEXT("None of them was changed"), Dump(), Before);
		TestTrue(TEXT("The refused value is gone"), Both[0]->Visual.IsNull() && Both[1]->Visual.IsNull());
		Asset->Tracks = Saved;
		Asset->MarkChanged();
	}

	// Rollback leaves the asset as it was, also not marked as changed.
	auto* Asset = Editing().Assets()[0].Get();
	FString Data = Dump();
	Asset->GetPackage()->SetDirtyFlag(false);
	TestFalse(TEXT("Refused section"), Editing().CreateSection({}, {}, Error));
	TestFalse(TEXT("Not marked as changed"), Asset->GetPackage()->IsDirty());

	// Values of a newer version are not touched.
	const int32 Schema = Asset->SchemaVersion;
	Asset->SchemaVersion = Schema + 1;
	Editing().Reread();
	TestTrue(TEXT("Newer file is read-only"), !Editing().CanEdit(Error) && Error.ToString().Contains(TEXT("newer")));
	Asset->SchemaVersion = Schema;
	Editing().Reread();
	TestTrue(TEXT("Editable again"), Editing().CanEdit(Error));

	// A copy of the asset: reported, and nothing is changed until it is gone.
	{
		const TStrongObjectPtr<URailwayTrackGeometryDefinition> Copy(DuplicateObject(Asset, GetTransientPackage()));
		Copy->SetFlags(RF_Transactional);
		URailwayEditorSubsystem::Get()->Refresh();
		TestTrue(TEXT("Copy is reported at once"), URailwayEditorSubsystem::Get()->Issues().ContainsByPredicate([](const auto& I) { return I.Code == TEXT("Track.TwoAssets"); }));
		TestTrue(TEXT("and blocks changes: ") + Error.ToString(), !Editing().CanEdit(Error) && !Error.IsEmpty() && !Editing().Delete({{RailwaySelection::Track, Track.Id.ToString()}}, Error));
		TestTrue(TEXT("Search still works"), Editing().NearestEnd(FVector2D(100, 0), 1).IsSet());
		Copy->Route = nullptr;
		Editing().Reread();
		TestTrue(TEXT("Without the copy it goes on"), Editing().CanEdit(Error) && Dump() == Data);
	}

	// A missing asset is tried once, not in every frame.
	for (TActorIterator<ARailwayTrackActor> It(Bench.Test.World); It; ++It)
	{
		AddExpectedError(TEXT("could not be loaded"), EAutomationExpectedErrorFlags::Contains, -1);
		AddExpectedError(TEXT("Gone"), EAutomationExpectedErrorFlags::Contains, -1);
		It->Geometry = FSoftObjectPath(TEXT("/Game/Gone.Gone"));
		It->Update();
		TestFalse(TEXT("The problem is named"), It->GetProblem().IsEmpty());
		const double T = FPlatformTime::Seconds();
		for (int32 I = 0; I < 1000; ++I) It->Update();
		TestTrue(TEXT("1000 further frames cost nothing"), FPlatformTime::Seconds() - T < .05);
		It->Geometry = Asset;
		It->Update();
		TestTrue(TEXT("Back again: ") + It->GetProblem(), It->GetProblem().IsEmpty());
		break;
	}
	return true;
}
#endif
