#if WITH_DEV_AUTOMATION_TESTS
// Build 006.9: several constructions on one track. Geometry must not notice them, and they must stay where they are in the world.
// Reference: points on the tracks that remember their construction, found again by their place in the world. Synthetic values.
#include "HAL/FileManager.h"
#include "Interfaces/IPluginManager.h"
#include "Internationalization/Regex.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/ScopeExit.h"
#include "Misc/SecureHash.h"
#include "RailwayTrackDraft.h"
#include "RailwayTrackTestTools.h"
#include "RailwayTrackText.h"
#include "RailwayVisualDefinitions.h"
#include "Tests/TrackVisualEditCases.inl"
#include "TrackUnreal/RailwayTrackConversion.h"
#include "UObject/SavePackage.h"

namespace RailwayTrackVisualTest
{
using namespace RailwayTrackTest;
using namespace Railway::Track;
using FVisual = TSoftObjectPtr<URailwayTrackVisualDefinition>;

const FVisual Wood(FSoftObjectPath(TEXT("/RailwaySDK/Examples/Track/Visuals/DA_SYNTH_TrackVisual_1000_Ballast_Wood.DA_SYNTH_TrackVisual_1000_Ballast_Wood")));

/** Constructions in memory: two with a bed of the form Ballast, one with a free bed, and simple rails. */
struct FLookSet
{
	TArray<TStrongObjectPtr<UObject>> Kept;
	FVisual All[4];
	explicit FLookSet(FAutomationTestBase& Test)
	{
		if (!Test.TestNotNull(TEXT("Example construction"), Wood.LoadSynchronous())) return;
		for (int32 I = 0; I < 3; ++I)
		{
			auto* Copy = DuplicateObject(Wood.Get(), GetTransientPackage());
			auto* Bed = DuplicateObject(Copy->Trackbed.LoadSynchronous(), GetTransientPackage());
			Kept.Emplace(Copy);
			Kept.Emplace(Bed);
			if (I < 2)
			{
				Bed->Form = ERailwayTrackbedForm::Ballast;
				Bed->TopWidthLeftMeters = Bed->TopWidthRightMeters = 1.1 + .2 * I;
				Bed->SideSlopeLeft = Bed->SideSlopeRight = 1.5;
				Bed->DepthMeters = .3;
			}
			Copy->Trackbed = Bed;
			All[I] = Copy;
		}
	}
	URailwayTrackVisualDefinition* Edit(int32 I) const { return CastChecked<URailwayTrackVisualDefinition>(Kept[2 * I].Get()); }
	int32 Of(const FVisual& Visual) const { return int32(std::find(std::begin(All), std::end(All), Visual) - std::begin(All)); }
};

/** Straight, transition, curve, transition, straight with gradients and cant, 1000 mm. */
FName LayBend(FAutomationTestBase& Test, FHand& Hand, URailwayTrackSettings& S, double Y = 0)
{
	S.bSnapToTerrain = false;
	S.Geometry = ERailwayLayGeometry::Straight;
	S.LengthMode = ERailwayLayLength::Length;
	S.LengthMeters = 100;
	S.CantMillimeters = S.GradientPermille = 0;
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
	return Editing().Tracks().IsEmpty() ? NAME_None : Editing().Tracks().Last().Id;
}

/** A number as the messages write it, with the decimal separator of the user. */
FString InWords(double Value, int32 Digits) { return RailwayTrackText::Number(Value, Digits).ToString(); }

double LengthOfTrack(FName Id) { return Editing().Find(Id)->Track->GetHorizontalLength(); }
FVector PlaceOn(const FTrackAlignment& Track, double S)
{
	const auto P = Track.EvaluateReferencePosition(FStation(FMath::Clamp(S, 0., Track.GetHorizontalLength()))).Value;
	return FVector(P.X, P.Y, P.Z);
}
FRailwaySelectionItem ElementOf(FName Track, int32 I) { return {RailwaySelection::Segment, Editing().Find(Track)->Data.HorizontalElements[I].ElementId.ToString()}; }

/** Everything except the constructions, exact. IDs are numbered in their order, because every operation draws new ones. */
FString GeometryDump()
{
	FString Text;
	for (const auto& Asset : Editing().Assets())
	{
		for (FRailwayStoredTrack Track : Asset->Tracks)
		{
			Track.Visual.Reset();
			Track.VisualChanges.Reset();
			FRailwayStoredTrack::StaticStruct()->ExportText(Text, &Track, &Track, Asset.Get(), PPF_None, nullptr);
			for (TPropertyValueIterator<const FDoubleProperty> It(FRailwayStoredTrack::StaticStruct(), &Track); It; ++It)
				Text += FString::Printf(TEXT(" %.17g"), *static_cast<const double*>(It.Value()));
		}
		Asset->GetClass()->FindPropertyByName(TEXT("Connections"))->ExportText_InContainer(0, Text, Asset.Get(), Asset.Get(), Asset.Get(), PPF_None);
	}
	static const FRegexPattern Pattern(TEXT("[0-9A-F]{32}|trk_[A-Za-z0-9_]+"));
	TMap<FString, int32> Numbers;
	FRegexMatcher Matcher(Pattern, Text);
	FString Result;
	int32 From = 0;
	while (Matcher.FindNext())
	{
		const FString Id = Matcher.GetCaptureGroup(0);
		const int32 Known = Numbers.Num();
		Result += Text.Mid(From, Matcher.GetMatchBeginning() - From) + FString::Printf(TEXT("#%d"), Numbers.FindOrAdd(Id, Known));
		From = Matcher.GetMatchEnding();
	}
	return Result + Text.Mid(From);
}

/** Points on all tracks that know their construction. */
struct FPaint
{
	struct FPoint { FVector Place; FVisual Look; FName Track; double Station; };
	TArray<FPoint> Points;

	static FVisual LookAt(const FRailwayStoredTrack& Track, double S)
	{
		FVisual Look = Track.Visual;
		for (const auto& Change : Track.VisualChanges)
			if (Change.StationMeters <= S) Look = Change.Visual;
		return Look;
	}
	void Take()
	{
		Points.Reset();
		for (const auto& View : Editing().Tracks())
			for (double S = .37; S < View.Track->GetHorizontalLength(); S += 1.13) Points.Add({PlaceOn(*View.Track, S), LookAt(*View.Stored(), S), View.Id, S});
	}
	/** Finds every point again by its place. False if one of them is not on a track. */
	bool Locate()
	{
		for (auto& P : Points)
		{
			double Best = 1e-4;
			P.Track = {};
			for (const auto& View : Editing().Tracks())
			{
				if (!View.Bounds.ExpandBy(1).IsInside(P.Place)) continue;
				FTrackProjectionOptions Options;
				Options.MaxPlanDistance = .01;
				Options.MaxVerticalDistance = .01;
				FTrackProjection Out[8];
				int32 Count = 0;
				View.Track->ProjectPoint({P.Place.X, P.Place.Y, P.Place.Z}, Options, Out, Count);
				for (int32 I = 0; I < FMath::Min(Count, 8); ++I)
					if (Out[I].Distance3D < Best)
					{
						Best = Out[I].Distance3D;
						P.Track = View.Id;
						P.Station = Out[I].Station.Value;
					}
			}
			if (P.Track.IsNone()) return false;
		}
		return true;
	}
	/** Points whose construction is another one than they remember, except beside a change. */
	int32 Wrong(double Beside = 2e-3) const
	{
		int32 Count = 0;
		for (const auto& P : Points)
		{
			const auto& Stored = *Editing().Find(P.Track)->Stored();
			const bool bBeside = Stored.VisualChanges.ContainsByPredicate([&](const auto& C) { return FMath::Abs(C.StationMeters - P.Station) < Beside; });
			Count += !bBeside && LookAt(Stored, P.Station) != P.Look;
		}
		return Count;
	}
};

/** Places in the world where the construction changes inside of a track, with the length of the transition. */
TArray<TPair<FVector, double>> ChangePlaces()
{
	TArray<TPair<FVector, double>> Result;
	for (const auto& View : Editing().Tracks())
		for (const auto& Change : View.Stored()->VisualChanges) Result.Emplace(PlaceOn(*View.Track, Change.StationMeters), Change.BlendMeters);
	return Result;
}

FRailwayTrackDraft::FChange NewLength(int32 Element, double Value, Railway::Edit::EHold Hold = Railway::Edit::EHold::Start)
{
	return [=](const FTrackAlignmentDesc& D)
	{
		Railway::Edit::FElementChange C{size_t(Element)};
		C.Length = Value;
		Railway::Edit::FChangeRules Rules;
		Rules.Hold = Hold;
		return Railway::Edit::ChangeElement(D, C, Rules);
	};
}
bool Applied(FName Track, FRailwayTrackDraft::FChange Change, FText& Error)
{
	auto& Draft = FRailwayTrackDraft::Get();
	Draft.Cancel();
	if (Draft.Change(Track, MoveTemp(Change), Error) && Draft.Apply(Error)) return true;
	Draft.Cancel();
	return false;
}
bool AllValid(FAutomationTestBase& Test, const FString& When)
{
	for (const auto& Asset : Editing().Assets())
	{
		TArray<FText> Errors;
		if (Asset->Validate(Errors)) continue;
		Test.AddError(When + TEXT(": ") + (Errors.IsEmpty() ? FString() : Errors[0].ToString()));
		return false;
	}
	return true;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayTracksVisualCoreTest, "Railway.Editor.Tracks.VisualCore", RailwayTrackTest::TestFlags)
bool FRailwayTracksVisualCoreTest::RunTest(const FString&)
{
	using namespace Railway::Edit::Tests;
	int32 Count = 0;
	int Steps = 0;
	const FCheck Check{[this, &Count](const std::string& What, double Actual, double Expected, double Tolerance)
	{
		++Count;
		if (!(FMath::Abs(Actual - Expected) <= Tolerance)) AddError(FString::Printf(TEXT("%s: %.12g, expected %.12g within %.3g"), UTF8_TO_TCHAR(What.c_str()), Actual, Expected, Tolerance));
	}};
	LooksCarried(Check);
	LooksPainted(Check);
	LooksRandom(Check, 300, &Steps);
	AddInfo(FString::Printf(TEXT("%d checks, %d random operations"), Count, Steps));
	return TestTrue(TEXT("Checks were made"), Count > 200 && Steps == 18000);
}

/** Every operation on the same track with and without constructions. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayTracksVisualOperationsTest, "Railway.Editor.Tracks.VisualOperations", RailwayTrackTest::TestFlags)
bool FRailwayTracksVisualOperationsTest::RunTest(const FString&)
{
	using namespace RailwayTrackVisualTest;
	FBench Bench(*this);
	FHand Hand{*this};
	const FLookSet Looks(*this);
	FText Error;
	const FName Id = LayBend(*this, Hand, Bench.S);
	FName Second;
	TestTrue(TEXT("Section"), Editing().CreateSection({ElementOf(Id, 0), ElementOf(Id, 1), ElementOf(Id, 2)}, INVTEXT("Section"), Error));
	TestTrue(TEXT("Split: ") + Error.ToString(), Editing().Split(Id, 215, Error, &Second));
	if (HasAnyErrors()) return false;
	const double L = LengthOfTrack(Id), M = LengthOfTrack(Second);
	const FString Plain = GeometryDump();
	auto* Asset = Editing().Find(Id)->Asset.Get();
	const auto Bare = Asset->Tracks;

	// Look at the tracks after each assignment: no value of the geometry may be another one.
	const auto Assign = [&]
	{
		const bool bDone = Editing().SetVisual({Id, Second}, Looks.All[2], Error) && Editing().SetVisualRange(Id, 20.25, 60.5, Looks.All[0], Error) && Editing().SetVisualRange(Id, 60.5, 104.125, Looks.All[1], Error)
			&& Editing().SetVisualRange(Id, 180, L, {}, Error) && Editing().SetVisualBlend(Id, 1, 12, Error) && Editing().SetVisualRange(Second, 0, 33.3, Looks.All[1], Error) && Editing().SetVisualRange(Second, 70, 1e9, Looks.All[0], Error);
		return TestTrue(TEXT("Constructions: ") + Error.ToString(), bDone);
	};
	if (!Assign()) return false;
	TestEqual(TEXT("Changes on the first track"), Asset->FindTrack(Id)->VisualChanges.Num(), 4);
	TestEqual(TEXT("Changes on the second track"), Asset->FindTrack(Second)->VisualChanges.Num(), 2);
	TestEqual(TEXT("Constructions change no value of the geometry"), GeometryDump(), Plain);
	for (int32 I = 0; I < Bare.Num(); ++I) TestTrue(TEXT("Geometry bit by bit"), FRailwayAlignmentData::StaticStruct()->CompareScriptStruct(&Bare[I].Data, &Asset->Tracks[I].Data, 0));
	const auto Dressed = Asset->Tracks;

	const auto Put = [&](const TArray<FRailwayStoredTrack>& Tracks)
	{
		Asset->Tracks = Tracks;
		Asset->MarkChanged();
		Editing().Tracks();
	};
	const FString Assigned = Dump();
	const FVector Joint = PlaceOn(*Editing().Find(Id)->Track, L);
	// Moves: the geometry goes elsewhere, so places in the world cannot be compared.
	const auto Compare = [&](const TCHAR* Name, TFunctionRef<bool()> Do, bool bMoves = false, bool bDeletes = false, bool bTurnFirst = false)
	{
		const FString What(Name);
		const auto Prepare = [&] { return !bTurnFirst || Editing().Reverse({Second}, Error); };
		const auto Back = [&] { return !bTurnFirst || Undo(); };
		Put(Bare);
		TestTrue(What + TEXT(": prepared"), Prepare());
		if (!TestTrue(What + TEXT(" without constructions: ") + Error.ToString(), Do())) return;
		const FString Wanted = GeometryDump();
		TestTrue(What + TEXT(": undo"), Undo() && Back());
		Put(Dressed);
		TestEqual(What + TEXT(": as assigned"), Dump(), Assigned);
		TestTrue(What + TEXT(": prepared again"), Prepare());
		const FString Start = Dump();
		FPaint Paint;
		Paint.Take();
		const auto Places = ChangePlaces();
		const int32 Steps = UndoSteps();
		if (!TestTrue(What + TEXT(": ") + Error.ToString(), Do())) return;
		const FString After = Dump();
		TestEqual(What + TEXT(": one undo step"), UndoSteps(), Steps + 1);
		TestEqual(What + TEXT(": geometry, IDs, sections and connections as without constructions"), GeometryDump(), Wanted);
		AllValid(*this, What);
		if (!bMoves)
		{
			if (!bDeletes) TestTrue(What + TEXT(": every point is still on a track"), Paint.Locate());
			else
			{
				Paint.Points.RemoveAll([&](const auto& P) { FPaint One; One.Points.Add(P); return !One.Locate(); });
				Paint.Locate();
			}
			TestEqual(What + TEXT(": points with another construction"), Paint.Wrong(), 0);
			for (const auto& Now : ChangePlaces())
				if (!Places.ContainsByPredicate([&](const auto& Was) { return FVector::Dist(Was.Key, Now.Key) < 1e-3; }))
					TestTrue(What + TEXT(": a new change lies at the joint"), What.StartsWith(TEXT("Join")) && FVector::Dist(Now.Key, Joint) < 1e-3);
		}
		TestTrue(What + TEXT(": undo restores everything"), Undo() && Dump() == Start);
		TestTrue(What + TEXT(": redo"), Redo() && Dump() == After);
		TestTrue(What + TEXT(": back"), Undo() && Back() && Dump() == Assigned);
	};
	const auto Changes = [&](FName Track) { return Editing().Find(Track) ? Editing().Find(Track)->Stored()->VisualChanges : TArray<FRailwayVisualChange>(); };

	Compare(TEXT("Split between changes"), [&] { return Editing().Split(Id, 40, Error); });
	Compare(TEXT("Split at a change"), [&] { return Editing().Split(Id, 20.25, Error); });
	Compare(TEXT("Split inside a transition"), [&] { return Editing().Split(Id, 58, Error); });
	TestTrue(TEXT("The user is told"), Editing().LastNotes().Num() == 1 && Editing().LastNotes()[0].ToString().Contains(InWords(60.5, 2) + TEXT(" m")));
	for (const auto& Note : Editing().LastNotes()) AddInfo(Note.ToString());
	Compare(TEXT("Join"), [&] { return Editing().Join(Id, Second, Error); });
	Compare(TEXT("Join in front"), [&] { return Editing().Join(Second, Id, Error); });
	Compare(TEXT("Join a turned track"), [&] { return Editing().PlanJoin(Id, Second).bReverse && Editing().Join(Id, Second, Error); }, false, false, true);
	Compare(TEXT("Join a turned track in front"), [&] { return Editing().PlanJoin(Second, Id).bReverse && Editing().Join(Second, Id, Error); }, false, false, true);
	Compare(TEXT("Reverse"), [&] { return Editing().Reverse({Id}, Error); });
	Compare(TEXT("Reverse both"), [&] { return Editing().Reverse({Id, Second}, Error); });
	Compare(TEXT("Delete the middle"), [&] { return Editing().Delete({ElementOf(Id, 1)}, Error); }, false, true);
	Compare(TEXT("Delete the start"), [&] { return Editing().Delete({ElementOf(Id, 0)}, Error); }, false, true);
	Compare(TEXT("Delete the end"), [&] { return Editing().Delete({ElementOf(Second, Editing().Find(Second)->Data.HorizontalElements.Num() - 1)}, Error); }, false, true);
	Compare(TEXT("Delete a track"), [&] { return Editing().Delete({{RailwaySelection::Track, Id.ToString()}}, Error); }, false, true);
	Compare(TEXT("Longer element"), [&] { return Applied(Id, NewLength(0, 150, Railway::Edit::EHold::End), Error); }, true);
	Compare(TEXT("Heights"), [&] { return Applied(Id, [](const auto& D) { return Railway::Edit::SetHeightAt(D, 50, Railway::Edit::ElevationAt(D.Profile, 50) + .5, 20); }, Error); }, true);

	// Values that are known: the first straight becomes half as long again. Inside of it in proportion, behind it moved.
	TestTrue(TEXT("Longer: ") + Error.ToString(), Applied(Id, NewLength(0, 150, Railway::Edit::EHold::End), Error));
	auto Now = Changes(Id);
	TestTrue(TEXT("Longer element: stations and transition"), Now.Num() == 4 && FMath::IsNearlyEqual(Now[0].StationMeters, 30.375, 1e-9) && FMath::IsNearlyEqual(Now[1].StationMeters, 90.75, 1e-9) && FMath::IsNearlyEqual(Now[1].BlendMeters, 18, 1e-9)
		&& FMath::IsNearlyEqual(Now[2].StationMeters, 154.125, 1e-9) && FMath::IsNearlyEqual(Now[3].StationMeters, 230, 1e-9));
	Undo();
	TestTrue(TEXT("Heights keep every station exactly"), Applied(Id, [](const auto& D) { return Railway::Edit::InsertCantPoint(D, 50, .01); }, Error) && Changes(Id).Num() == 4 && Changes(Id)[0].StationMeters == 20.25 && Changes(Id)[1].BlendMeters == 12);
	Undo();
	TestTrue(TEXT("Reverse"), Editing().Reverse({Id}, Error));
	Now = Changes(Id);
	TestTrue(TEXT("The last construction is the first one"), Editing().Find(Id)->Stored()->Visual.IsNull() && Now.Num() == 4 && Now.Last().Visual == Looks.All[2] && Now[2].BlendMeters == 12 && Now[2].Visual == Looks.All[0] && FMath::IsNearlyEqual(Now[2].StationMeters, L - 60.5, 1e-9));
	TestTrue(TEXT("Twice reversed"), Editing().Reverse({Id}, Error));
	Now = Changes(Id);
	for (int32 I = 0; I < Now.Num(); ++I) TestEqual(TEXT("Same station again"), Now[I].StationMeters, Dressed[0].VisualChanges[I].StationMeters, 1e-9);
	Undo();
	Undo();
	TestTrue(TEXT("Join"), Editing().Join(Id, Second, Error));
	Now = Changes(Id);
	TestTrue(TEXT("The construction changes at the joint"), Now.Num() == 7 && FMath::IsNearlyEqual(Now[4].StationMeters, L, 1e-9) && Now[4].Visual == Looks.All[1] && FMath::IsNearlyEqual(LengthOfTrack(Id), L + M, 1e-9));
	TestTrue(TEXT("Split at the joint gives both tracks back"), Editing().Split(Id, L, Error, &Second) && Changes(Id).Num() == 4 && Changes(Second).Num() == 2);
	Undo();
	Undo();
	return TestEqual(TEXT("As assigned at the end"), Dump(), Assigned);
}

/** The same random steps with and without constructions. Points that remember their construction are compared after every step. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayTracksVisualRandomTest, "Railway.Editor.Tracks.VisualRandom", RailwayTrackTest::TestFlags)
bool FRailwayTracksVisualRandomTest::RunTest(const FString&)
{
	using namespace RailwayTrackVisualTest;
	const FLookSet Looks(*this);
	const auto Run = [&](bool bLooks)
	{
		TArray<FString> Geometry;
		FBench Bench(*this);
		FHand Hand{*this};
		LayBend(*this, Hand, Bench.S);
		LayBend(*this, Hand, Bench.S, 500);
		if (HasAnyErrors()) return Geometry;
		FRandomStream Random(609);
		FPaint Paint;
		Paint.Take();
		TArray<FString> States{Dump()};
		TMap<FString, int32> Done;
		int32 Compared = 0;
		for (int32 Try = 0; Try < 600; ++Try)
		{
			const auto Tracks = Editing().Tracks();
			const int32 Kind = Random.RandHelper(9), Which = Random.RandHelper(Tracks.Num()), Look = Random.RandHelper(4), Other = Random.RandHelper(Tracks.Num());
			const double U = Random.GetFraction(), V = Random.GetFraction();
			const auto& View = Tracks[Which];
			const FName Id = View.Id;
			const double L = View.Track->GetHorizontalLength();
			const int32 Element = Random.RandHelper(View.Data.HorizontalElements.Num());
			const FVector2D Range = View.Range(Element, Element);
			FText Error;
			FString What;
			bool bDone = false;
			switch (Kind)
			{
			case 0:
			case 1:
			case 2:
			{
				if (!bLooks) break;
				What = TEXT("range");
				const double From = FMath::Min(U, V) * L, To = FMath::Max(U, V) * L;
				bDone = To - From > .01 && Editing().SetVisualRange(Id, From, To, Looks.All[Look], Error);
				if (bDone)
					for (auto& P : Paint.Points)
						if (P.Track == Id && P.Station > From && P.Station < To) P.Look = Looks.All[Look];
				break;
			}
			case 3:
			{
				if (!bLooks) break;
				What = TEXT("transition");
				for (int32 I = 0; I < View.Stored()->VisualChanges.Num() && !bDone; ++I)
					if (const double Most = Editing().LargestVisualBlend(Id, I, Error); Most > .1) bDone = Editing().SetVisualBlend(Id, I, Most * V, Error);
				break;
			}
			case 4:
				What = TEXT("split");
				bDone = Tracks.Num() < 7 && Editing().Split(Id, U * L, Error);
				break;
			case 5:
				What = TEXT("join");
				for (int32 I = 0; I < Tracks.Num() && !bDone; ++I)
					if (const FName Next = Tracks[(Other + I) % Tracks.Num()].Id; Next != Id && Editing().PlanJoin(Id, Next).Problems.IsEmpty()) bDone = Editing().Join(Id, Next, Error);
				break;
			case 6:
				What = TEXT("reverse");
				bDone = Editing().Reverse({Id}, Error);
				break;
			case 7:
			{
				What = TEXT("length");
				const double Old = View.Data.HorizontalElements[Element].LengthMeters, New = Old * (.7 + .7 * V);
				bDone = Old > 5 && Applied(Id, NewLength(Element, New, Look % 2 ? Railway::Edit::EHold::Start : Railway::Edit::EHold::End), Error);
				if (!bDone) break;
				// Points keep their share of the element that they are on.
				const auto& Now = *Editing().Find(Id);
				for (auto& P : Paint.Points)
					if (P.Track == Id) P.Place = PlaceOn(*Now.Track, P.Station <= Range.X ? P.Station : P.Station >= Range.Y ? P.Station + New - Old : Range.X + (P.Station - Range.X) * New / Old);
				break;
			}
			default:
				What = TEXT("delete");
				bDone = V < .35 && Range.Y - Range.X < .3 * L && Editing().Delete({ElementOf(Id, Element)}, Error);
				if (bDone) Paint.Points.RemoveAll([&](const auto& P) { return P.Track == Id && P.Station >= Range.X && P.Station <= Range.Y; });
			}
			if (Kind > 3) Geometry.Add(GeometryDump());
			if (!bDone || !bLooks) continue;
			const FString When = FString::Printf(TEXT("Step %d, %s"), Try, *What);
			++Done.FindOrAdd(What);
			if (const FString Now = Dump(); Now != States.Last()) States.Add(Now);
			if (!AllValid(*this, When) || !TestTrue(When + TEXT(": every point is on a track"), Paint.Locate()) || !TestEqual(When + TEXT(": points with another construction"), Paint.Wrong(), 0)) return Geometry;
			Compared += Paint.Points.Num();
		}
		if (!bLooks) return Geometry;
		FString Text;
		for (const auto& [Name, Count] : Done) Text += FString::Printf(TEXT("%s %d, "), *Name, Count);
		AddInfo(FString::Printf(TEXT("%s%d points compared, %d states"), *Text, Compared, States.Num()));
		TestEqual(TEXT("Every kind of step was done"), Done.Num(), 7);
		for (int32 I = States.Num() - 2; I >= 0; --I)
			if (!TestTrue(FString::Printf(TEXT("Back to state %d"), I), Undo() && Dump() == States[I])) return Geometry;
		for (int32 I = 1; I < States.Num(); ++I)
			if (!TestTrue(FString::Printf(TEXT("Forward to state %d"), I), Redo() && Dump() == States[I])) return Geometry;
		return Geometry;
	};
	const auto With = Run(true), Without = Run(false);
	TestTrue(TEXT("Same steps"), With.Num() == Without.Num() && With.Num() > 100);
	for (int32 I = 0; I < FMath::Min(With.Num(), Without.Num()); ++I)
		if (!TestTrue(FString::Printf(TEXT("Geometry after step %d is the same without constructions"), I), With[I] == Without[I])) break;
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayTracksVisualRangesTest, "Railway.Editor.Tracks.VisualRanges", RailwayTrackTest::TestFlags)
bool FRailwayTracksVisualRangesTest::RunTest(const FString&)
{
	using namespace RailwayTrackVisualTest;
	FBench Bench(*this);
	auto& S = Bench.S;
	FHand Hand{*this};
	const FLookSet Looks(*this);
	FText Error;
	const FName Id = LayBend(*this, Hand, S);
	if (HasAnyErrors()) return false;
	const double L = LengthOfTrack(Id);
	const FString Geometry = GeometryDump();
	const auto Stored = [&]() -> const FRailwayStoredTrack& { return *Editing().Find(Id)->Stored(); };
	/** One undo step, exact undo and redo, valid, same geometry. */
	const auto Step = [&](const TCHAR* Name, TFunctionRef<bool()> Do)
	{
		const FString Before = Dump(), What(Name);
		const int32 Steps = UndoSteps();
		if (!TestTrue(What + TEXT(": ") + Error.ToString(), Do())) return;
		const FString After = Dump();
		TestEqual(What + TEXT(": one undo step"), UndoSteps(), Steps + 1);
		TestEqual(What + TEXT(": geometry"), GeometryDump(), Geometry);
		TestTrue(What + TEXT(": undo and redo"), After != Before && Undo() && Dump() == Before && Redo() && Dump() == After);
		AllValid(*this, What);
	};
	const auto Refused = [&](const TCHAR* Name, TFunctionRef<bool()> Do, const TCHAR* Reason)
	{
		const FString Before = Dump();
		const int32 Steps = UndoSteps();
		Error = {};
		TestFalse(FString(Name) + TEXT(" is refused"), Do());
		TestTrue(FString(Name) + TEXT(" with a reason: ") + Error.ToString(), Error.ToString().Contains(Reason));
		TestTrue(FString(Name) + TEXT(" without a change"), Dump() == Before && UndoSteps() == Steps);
	};

	Step(TEXT("Range"), [&] { return Editing().SetVisualRange(Id, 80, 40, Looks.All[0], Error); });
	TestTrue(TEXT("From 40 to 80"), Stored().Visual.IsNull() && Stored().VisualChanges.Num() == 2 && Stored().VisualChanges[0].StationMeters == 40 && Stored().VisualChanges[1].StationMeters == 80 && Stored().VisualChanges[1].Visual.IsNull());
	Step(TEXT("Range beside it, 0.6 mm away"), [&] { return Editing().SetVisualRange(Id, 80.0006, 120, Looks.All[1], Error); });
	TestTrue(TEXT("Moved to the change"), Stored().VisualChanges.Num() == 3 && Stored().VisualChanges[1].StationMeters == 80);
	Step(TEXT("Range up to 0.5 mm before the end"), [&] { return Editing().SetVisualRange(Id, 200, L - 5e-4, Looks.All[2], Error); });
	TestTrue(TEXT("Up to the end"), Stored().VisualChanges.Num() == 4 && Stored().VisualAt(ERailwayTrackEnd::End) == Looks.All[2] && Stored().VisualAt(ERailwayTrackEnd::Start).IsNull());
	{
		const FString Before = Dump();
		const int32 Steps = UndoSteps();
		TestTrue(TEXT("The same again is no step"), Editing().SetVisualRange(Id, 50, 70, Looks.All[0], Error) && Dump() == Before && UndoSteps() == Steps);
	}
	Refused(TEXT("Range without length"), [&] { return Editing().SetVisualRange(Id, 50, 50.0004, Looks.All[1], Error); }, TEXT("too short"));
	Refused(TEXT("Range behind the end"), [&] { return Editing().SetVisualRange(Id, L + 5, L + 10, Looks.All[1], Error); }, TEXT("not on the track"));
	Refused(TEXT("Not a number"), [&] { return Editing().SetVisualRange(Id, NAN, 10, Looks.All[1], Error); }, TEXT("Enter"));
	Refused(TEXT("Missing track"), [&] { return Editing().SetVisualRange(TEXT("nothing"), 0, 10, Looks.All[1], Error); }, TEXT("valid track"));

	// Transitions: simple | 40 A | 80 B | 120 simple | 200 free bed
	FText Why;
	TestEqual(TEXT("Room for a transition"), Editing().LargestVisualBlend(Id, 1, Why), 79.998, 1e-9);
	Refused(TEXT("Transition to simple rails"), [&] { return Editing().SetVisualBlend(Id, 0, 5, Error); }, TEXT("simple rails has no trackbed"));
	Refused(TEXT("Too long"), [&] { return Editing().SetVisualBlend(Id, 1, 80, Error); }, *InWords(79.998, 3));
	Refused(TEXT("Too short to be seen"), [&] { return Editing().SetVisualBlend(Id, 1, .05, Error); }, TEXT("Enter 0"));
	Refused(TEXT("Negative"), [&] { return Editing().SetVisualBlend(Id, 1, -1, Error); }, TEXT("Enter"));
	Refused(TEXT("Change that does not exist"), [&] { return Editing().SetVisualBlend(Id, 7, 1, Error); }, TEXT("does not exist"));
	Step(TEXT("Largest transition"), [&] { return Editing().SetVisualBlend(Id, 1, 79.998, Error); });
	Step(TEXT("Transition"), [&] { return Editing().SetVisualBlend(Id, 1, 20, Error); });
	Step(TEXT("Range inside the transition"), [&] { return Editing().SetVisualRange(Id, 85, 95, Looks.All[0], Error); });
	TestTrue(TEXT("The transition became a change, and the user is told"), Stored().VisualChanges[1].BlendMeters == 0 && Editing().LastNotes().Num() == 1);
	Undo();
	Step(TEXT("Free bed beside the transition"), [&] { return Editing().SetVisualRange(Id, 80, 120, Looks.All[2], Error); });
	TestTrue(TEXT("No transition to a free bed, and the user is told"), Stored().VisualChanges[1].BlendMeters == 0 && Editing().LastNotes().Num() == 1);
	Refused(TEXT("Transition to a free bed"), [&] { return Editing().SetVisualBlend(Id, 1, 5, Error); }, TEXT("form Ballast"));
	Undo();
	TestTrue(TEXT("Back to the transition"), Stored().VisualChanges[1].BlendMeters == 20);
	Step(TEXT("No transition"), [&] { return Editing().SetVisualBlend(Id, 1, 0, Error); });
	Undo();
	TestFalse(TEXT("Nothing to report"), HasTrackIssue(TEXT("Track.ConstructionTransition")) || HasTrackIssue(TEXT("Track.Construction")));
	{
		// The bed is edited later.
		auto* Bed = CastChecked<URailwayTrackbedDefinition>(Looks.Kept[1].Get());
		Bed->Form = ERailwayTrackbedForm::Slab;
		TestTrue(TEXT("A transition that is not possible any more is reported"), HasTrackIssue(TEXT("Track.ConstructionTransition")));
		Bed->Form = ERailwayTrackbedForm::Ballast;
	}

	// The gauge that a construction is made for.
	{
		auto* Made = Looks.Edit(1);
		Made->NominalGaugeMeters = 1.435;
		Refused(TEXT("Wrong gauge, range"), [&] { return Editing().SetVisualRange(Id, 10, 20, Looks.All[1], Error); }, TEXT("1435 mm, but the track has 1000 mm"));
		Refused(TEXT("Wrong gauge, track"), [&] { return Editing().SetVisual({Id}, Looks.All[1], Error); }, TEXT("1435 mm, but the track has 1000 mm"));
		Editing().OnTracksChanged.Broadcast();
		FPropertyChangedEvent Event(nullptr);
		FCoreUObjectDelegates::OnObjectPropertyChanged.Broadcast(Made, Event);
		TArray<FRailwayEditorIssue> Issues;
		Editing().Validate(Issues);
		const auto* Found = Issues.FindByPredicate([](const auto& I) { return I.Code == TEXT("Track.Construction"); });
		TestTrue(TEXT("Check Route finds it in the middle of the track"), Found && Found->What.ToString().Contains(TEXT("from ") + InWords(80, 2) + TEXT(" m")) && Found->What.ToString().Contains(TEXT("1435 mm")));
		if (Found && Found->World) TestTrue(TEXT("and shows the place"), FVector::Dist(*Found->World / 100, PlaceOn(*Editing().Find(Id)->Track, 80)) < 30);
		Made->NominalGaugeMeters = 1.01;
		TestTrue(TEXT("Within the tolerance"), Editing().SetVisualRange(Id, 10, 20, Looks.All[1], Error));
		Undo();
		// A long sleeper is a hint only while no gauge is stated.
		auto* Tie = DuplicateObject(Made->Sleeper.LoadSynchronous(), GetTransientPackage());
		const TStrongObjectPtr<UObject> Keep(Tie);
		const auto Sleeper = Made->Sleeper;
		Tie->NominalLengthMeters = 2.6;
		Made->Sleeper = Tie;
		TestTrue(TEXT("Stated gauge: no hint"), Editing().SetVisual({Id}, Looks.All[1], Error) && Editing().LastNotes().IsEmpty());
		TestTrue(TEXT("Whole track: no changes are left"), Stored().VisualChanges.IsEmpty() && Stored().Visual == Looks.All[1]);
		Undo();
		Made->NominalGaugeMeters = 0;
		TestTrue(TEXT("Not stated: accepted with the warning"), Editing().SetVisual({Id}, Looks.All[1], Error) && Editing().LastNotes().Num() == 1 && Editing().LastNotes()[0].ToString().Contains(InWords(2.6, 2) + TEXT(" m long")));
		Undo();
		Made->Sleeper = Sleeper;
		FCoreUObjectDelegates::OnObjectPropertyChanged.Broadcast(Made, Event);
	}
	{
		// A construction that is missing in the middle of a track
		AddExpectedError(TEXT("DA_Missing"), EAutomationExpectedErrorFlags::Contains, -1);
		auto* Asset = Editing().Find(Id)->Asset.Get();
		const auto Saved = Asset->Tracks;
		Asset->Tracks[0].VisualChanges[1].Visual = FSoftObjectPath(TEXT("/Game/DA_Missing.DA_Missing"));
		Asset->MarkChanged();
		TestTrue(TEXT("Missing construction of a range"), HasTrackIssue(TEXT("Track.Construction")));
		Asset->Tracks = Saved;
		// Damaged changes are reported, and the next change of the track puts them in order.
		Swap(Asset->Tracks[0].VisualChanges[0], Asset->Tracks[0].VisualChanges[2]);
		Asset->MarkChanged();
		TestTrue(TEXT("Wrong order is reported"), HasTrackIssue(TEXT("Track.Data")));
		TestTrue(TEXT("and does not block work"), Editing().Reverse({Id}, Error));
		TestFalse(TEXT("which repairs it"), HasTrackIssue(TEXT("Track.Data")));
		Undo();
		Asset->Tracks = Saved;
		Asset->MarkChanged();
	}

	// Laying on from the end continues with the construction at the end and keeps the changes.
	const auto Before = Stored().VisualChanges;
	const auto End = Editing().Find(Id)->EndAt(ERailwayTrackEnd::End).Position;
	Hand.Click(End.X, End.Y);
	TestTrue(TEXT("The construction at the end is taken over"), S.Visual == Looks.All[2]);
	S.Geometry = ERailwayLayGeometry::Straight;
	S.LengthMode = ERailwayLayLength::Length;
	S.LengthMeters = 40;
	Hand.Click(End.X + 40, End.Y + 20);
	TestTrue(TEXT("The track became longer"), Editing().Tracks().Num() == 1 && FMath::IsNearlyEqual(LengthOfTrack(Id), L + 40, 1e-6));
	bool bSame = Before.Num() == Stored().VisualChanges.Num();
	for (int32 I = 0; bSame && I < Before.Num(); ++I) bSame = Before[I].StationMeters == Stored().VisualChanges[I].StationMeters && Before[I].Visual == Stored().VisualChanges[I].Visual && Before[I].BlendMeters == Stored().VisualChanges[I].BlendMeters;
	TestTrue(TEXT("With all its changes"), bSame);
	S.Visual = Looks.All[0];
	S.Changed();
	Hand.Click(End.X + 90, End.Y + 40);
	TestTrue(TEXT("Another construction begins a new track"), Editing().Tracks().Num() == 2 && Editing().Tracks().Last().Stored()->Visual == Looks.All[0]);
	Hand.Lay.Finish();
	TestTrue(TEXT("Undo laying"), Undo() && Undo() && Editing().Tracks().Num() == 1);
	S.Visual = nullptr;
	const auto Start = Editing().Find(Id)->EndAt(ERailwayTrackEnd::Start).Position;
	Editing().SetVisualRange(Id, 0, 10, Looks.All[1], Error);
	Hand.Click(Start.X, Start.Y);
	TestTrue(TEXT("At the start it is the first construction"), S.Visual == Looks.All[1]);
	Hand.Lay.Cancel();
	Hand.Lay.Finish();
	S.Visual = nullptr;
	return true;
}

/** TrackSchema1.uasset was saved by the SDK at commit 8921f6f (Build 006.8) with the write phase of Railway.Editor.Tracks.Restart. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayTracksVisualFilesTest, "Railway.Editor.Tracks.VisualFiles", RailwayTrackTest::TestFlags)
bool FRailwayTracksVisualFilesTest::RunTest(const FString&)
{
	using namespace RailwayTrackVisualTest;
	const FString Id = FGuid::NewGuid().ToString(), Fixture = IPluginManager::Get().FindPlugin(TEXT("RailwaySDK"))->GetBaseDir() / TEXT("Tests/TrackSchema/TrackSchema1.uasset");
	const FString Folder = FPaths::ConvertRelativePathToFull(FPaths::AutomationTransientDir() / TEXT("RailwayTrackSchema") / Id) + TEXT("/"), Mount = TEXT("/RailwayTrackSchemaTest_") + Id + TEXT("/");
	FPackageName::RegisterMountPoint(Mount, Folder); // the editor does not validate files that are saved in this folder
	TArray<UPackage*> Loaded;
	ON_SCOPE_EXIT
	{
		for (UPackage* Package : Loaded) ResetLoaders(Package); // releases the files
		FPackageName::UnRegisterMountPoint(Mount, Folder);
		IFileManager::Get().DeleteDirectory(*Folder, false, true);
	};
	// The route of the file is left out on purpose.
	AddExpectedMessagePlain(TEXT("cannot resolve /Game/Railway/Routes/"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, -1);
	const auto Load = [&](const FString& Source, const TCHAR* Name) -> URailwayTrackGeometryDefinition*
	{
		if (!TestTrue(TEXT("Copy the file (Git LFS content must be present)"), IFileManager::Get().Copy(*(Folder / Name + TEXT(".uasset")), *Source) == COPY_OK)) return nullptr;
		UPackage* Package = LoadPackage(nullptr, *(Mount + Name), LOAD_None);
		if (!TestNotNull(TEXT("Package loads"), Package)) return nullptr;
		Loaded.Add(Package);
		URailwayTrackGeometryDefinition* Asset = nullptr;
		ForEachObjectWithPackage(Package, [&](UObject* Object) { Asset = Cast<URailwayTrackGeometryDefinition>(Object); return !Asset; }, EGetObjectsFlags::None);
		TestNotNull(TEXT("Tracks in the package"), Asset);
		return Asset;
	};
	TArray<uint8> Bytes;
	const auto Contains = [&Bytes](const ANSICHAR* Text)
	{
		const int32 Length = FCStringAnsi::Strlen(Text);
		for (int32 I = 0; I + Length <= Bytes.Num(); ++I)
			if (FMemory::Memcmp(Bytes.GetData() + I, Text, Length) == 0) return true;
		return false;
	};
	FFileHelper::LoadFileToArray(Bytes, *Fixture);
	TestTrue(TEXT("The test file has the old schema"), !Bytes.IsEmpty() && !Contains("VisualChanges"));

	FBench Bench(*this);
	const FLookSet Looks(*this);
	const TStrongObjectPtr<URailwayTrackGeometryDefinition> Old(Load(Fixture, TEXT("Old")));
	if (!Old) return false;
	const FString OldFile = Folder / TEXT("Old.uasset");
	TArray<FText> Errors;
	TestTrue(TEXT("Valid, with the current schema"), Old->Validate(Errors) && Old->SchemaVersion == 3);
	for (const auto& E : Errors) AddError(E.ToString());
	TestTrue(TEXT("Three tracks, one construction each"), Old->Tracks.Num() == 3 && !Old->Tracks.ContainsByPredicate([](const auto& T) { return !T.VisualChanges.IsEmpty() || T.Visual != Wood; }));
	TestTrue(TEXT("Loading changes neither asset nor file"), !Old->GetPackage()->IsDirty() && FMD5Hash::HashFile(*OldFile) == FMD5Hash::HashFile(*Fixture));

	// It becomes a part of the route in memory, so that the editor can work on it.
	const auto OldRoute = Old->Route;
	Old->Route = Bench.Test.Route.Get();
	Old->SetFlags(RF_Transactional);
	URailwayEditorSubsystem::Get()->Refresh();
	Editing().Reread();
	FText Error;
	if (!TestEqual(TEXT("The editor finds the tracks"), Editing().Tracks().Num(), 3)) return false;
	const FString Before = Dump(), Geometry = GeometryDump();
	const FName Track = Editing().Tracks()[0].Id;
	TestTrue(TEXT("Range: ") + Error.ToString(), Editing().SetVisualRange(Track, 10, 20, {}, Error));
	TestEqual(TEXT("Geometry"), GeometryDump(), Geometry);
	TestTrue(TEXT("Split: ") + Error.ToString(), Editing().Split(Track, 15, Error));
	TestTrue(TEXT("Undo"), Undo() && Undo() && Dump() == Before);
	TestTrue(TEXT("Again"), Redo() && Editing().Find(Track)->Stored()->VisualChanges.Num() == 2);

	// Saved and loaded again: every value, also a transition.
	TestTrue(TEXT("Second range"), Editing().SetVisualRange(Track, 1. / 3, 20. / 3, {}, Error));
	Old->FindTrack(Track)->VisualChanges[1].BlendMeters = 1.1;
	auto& Named = Old->FindTrack(Track)->Sections.AddDefaulted_GetRef();
	Named.SectionId = FGuid::NewGuid();
	Named.DisplayName = INVTEXT("Section");
	Named.FirstElement = Named.LastElement = Old->FindTrack(Track)->Data.HorizontalElements[0].ElementId;
	const auto Tracks = Old->Tracks;
	const auto Connections = Old->Connections;
	TestFalse(TEXT("The file has a connection"), Connections.IsEmpty());
	const auto Same = [this](const TCHAR* What, const auto& A, const auto& B)
	{
		TestEqual(What, B.Num(), A.Num());
		for (int32 I = 0; I < FMath::Min(A.Num(), B.Num()); ++I) TestTrue(What, std::decay_t<decltype(A[I])>::StaticStruct()->CompareScriptStruct(&A[I], &B[I], 0));
	};
	const auto Save = [&]
	{
		FSavePackageArgs Args;
		Args.TopLevelFlags = RF_Public | RF_Standalone;
		return TestTrue(TEXT("Save"), UPackage::SavePackage(Old->GetPackage(), nullptr, *OldFile, Args));
	};
	Old->Route = OldRoute;
	Editing().Reread();
	if (!Save()) return false;
	const TStrongObjectPtr<URailwayTrackGeometryDefinition> New(Load(OldFile, TEXT("New")));
	if (!New) return false;
	TestTrue(TEXT("Schema"), New->SchemaVersion == 3 && New->Tracks.Num() == Tracks.Num());
	for (int32 I = 0; I < FMath::Min(Tracks.Num(), New->Tracks.Num()); ++I)
	{
		const auto &A = Tracks[I], &B = New->Tracks[I];
		TestTrue(TEXT("Saved and loaded: geometry"), FRailwayAlignmentData::StaticStruct()->CompareScriptStruct(&A.Data, &B.Data, 0));
		Same(TEXT("Saved and loaded: sections"), A.Sections, B.Sections);
		TestTrue(TEXT("Saved and loaded: constructions"), A.Visual == B.Visual && A.VisualChanges.Num() == B.VisualChanges.Num());
		for (int32 J = 0; J < FMath::Min(A.VisualChanges.Num(), B.VisualChanges.Num()); ++J)
			TestTrue(TEXT("Saved and loaded: change bit by bit"), FRailwayVisualChange::StaticStruct()->CompareScriptStruct(&A.VisualChanges[J], &B.VisualChanges[J], 0));
	}
	Same(TEXT("Saved and loaded: connections"), Connections, New->Connections);
	// Without changes the file still states its schema, so that older builds report it.
	for (auto& T : Old->Tracks) T.VisualChanges.Reset();
	if (!Save()) return false;
	FFileHelper::LoadFileToArray(Bytes, *OldFile);
	TestTrue(TEXT("Schema version is in the file"), Contains("SchemaVersion"));
	return true;
}
#endif
