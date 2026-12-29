#if WITH_DEV_AUTOMATION_TESTS
// Build 006.8: values, handles and height profile. Synthetic values; no track here is a survey of an existing railway.
#include "RailwayTrackTestTools.h"
#include "Framework/Application/SlateApplication.h"
#include "RailwayHeightProfile.h"
#include "RailwayTerrainTestTools.h"
#include "RailwayTrackHandles.h"
#include "RailwayTrackPanels.h"
#include "Async/Async.h"
#include "GeoTerrainCorridor.h"
#include "Misc/FileHelper.h"
#include "HAL/FileManager.h"
#include "RailwayTrackText.h"
#include "EngineUtils.h"
#include "FileHelpers.h"
#include "GeoLandscapeWriter.h"
#include "Landscape.h"
#include "Materials/Material.h"
#include "Input/HittestGrid.h"
#include "Rendering/DrawElements.h"
#include "SRailwayHeightProfile.h"
#include "TrackUnreal/RailwayTrackConversion.h"
#include "Widgets/SWindow.h"

namespace RailwayProfileTest
{
using namespace RailwayTrackTest;
using namespace Railway::Track;
using EPoints = FRailwayHeightProfile::EPoints;
FRailwayTrackDraft& Preview() { return FRailwayTrackDraft::Get(); }

/** Straight, transition, right curve, transition, straight with two changes of gradient and cant. */
FName LayTrack(FAutomationTestBase& T, FHand& Hand, URailwayTrackSettings& S, double Y = 0)
{
	S.bSnapToTerrain = false;
	S.Geometry = ERailwayLayGeometry::Straight;
	S.LengthMode = ERailwayLayLength::Length;
	S.LengthMeters = 100;
	S.GradientPermille = S.CantMillimeters = 0;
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
	return Editing().Tracks().Last().Id;
}
FRailwaySelectionItem Part(FName Track, int32 Element) { return {RailwaySelection::Segment, Editing().Find(Track)->Data.HorizontalElements[Element].ElementId.ToString()}; }
FRailwaySelectionItem All(FName Track) { return {RailwaySelection::Track, Track.ToString()}; }

using FItem = TStrongObjectPtr<URailwayTrackProperties>;
FItem Values(const FRailwaySelectionItem& Item)
{
	FItem P(NewObject<URailwayTrackProperties>());
	P->Read(Item);
	return P;
}
/** Like the details panel: the value is written into every object, then each of them gets the event. */
template<class T> void Type(const TArray<FItem>& Items, FName Name, T Value)
{
	FProperty* Property = URailwayTrackProperties::StaticClass()->FindPropertyByName(Name);
	TArray<const UObject*> Objects;
	for (const auto& Item : Items)
	{
		*Property->ContainerPtrToValuePtr<T>(Item.Get()) = Value;
		Objects.Add(Item.Get());
	}
	for (const auto& Item : Items)
	{
		FPropertyChangedEvent Event(Property, EPropertyChangeType::ValueSet, MakeArrayView(Objects));
		Item->PostEditChangeProperty(Event);
	}
}
/** A long track with many points; pieces of Element metres. */
FTrackAlignmentDesc LongTrack(double Length, int32 Elements)
{
	FTrackAlignmentDesc D;
	D.GaugeParams.Gauge = 1;
	D.GaugeParams.CantReferenceWidth = 1.065;
	const double One = Length / Elements;
	for (int32 I = 0; I < Elements; ++I)
	{
		FHorizontalElementDesc E;
		E.Id = {uint64(I) + 1, 77};
		E.Length = One;
		if (I % 4)
		{
			const double K = (I / 4 % 2 ? 1 : -1) / 400.;
			E.Type = I % 4 == 2 ? EHorizontalElementType::Arc : EHorizontalElementType::Clothoid;
			E.StartCurvature = I % 4 == 1 ? 0 : K;
			E.EndCurvature = I % 4 == 3 ? 0 : K;
		}
		D.Horizontal.push_back(E);
	}
	const int32 Points = FMath::Max(2, Elements / 5);
	double Z = 0;
	for (int32 I = 0; I <= Points; ++I)
	{
		const double Spacing = Length / Points;
		if (I) Z += Spacing * (I % 2 ? .012 : -.009);
		D.Profile.push_back({I * Spacing, Z, I == 0 || I == Points ? 0 : FMath::Min(40., Spacing / 2)});
	}
	const auto Edges = Railway::Edit::ElementBorders(D);
	for (size_t I = 0; I < Edges.size(); I += 2) D.Cant.push_back({Edges[I], I % 4 ? .05 : 0});
	if (D.Cant.back().Station != Edges.back()) D.Cant.push_back({Edges.back(), 0});
	return D;
}
/** Puts a description into the only track of the route. */
bool Store(FAutomationTestBase& T, FName Id, const FTrackAlignmentDesc& D)
{
	auto* Asset = Editing().Assets()[0].Get();
	for (auto& Track : Asset->Tracks)
		if (Track.Data.SegmentId == Id)
		{
			Railway::Track::Unreal::FromDesc(D, Track.Data);
			for (auto& E : Track.Data.HorizontalElements) if (!E.ElementId.IsValid()) E.ElementId = FGuid::NewGuid();
			Track.Sections.Reset();
		}
	Asset->MarkChanged();
	const auto* View = Editing().Find(Id);
	return T.TestTrue(TEXT("Long track is valid: ") + (View ? View->Error : FString()), View && View->Track);
}
/** Tiles are read by another thread. */
void ReadAll(FRailwayHeightProfile& P)
{
	const double End = FPlatformTime::Seconds() + 30;
	do { P.Tick(); FPlatformProcess::Sleep(.002f); } while (P.Terrain().IsBusy() && FPlatformTime::Seconds() < End);
}
double Milliseconds(TFunctionRef<void()> Do) { const double T = FPlatformTime::Seconds(); Do(); return (FPlatformTime::Seconds() - T) * 1000; }
}
using namespace RailwayProfileTest;

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayChangeValuesTest, "Railway.Editor.Change.Values", RailwayTrackTest::TestFlags)
bool FRailwayChangeValuesTest::RunTest(const FString&)
{
	FBench Bench(*this);
	FHand Hand{*this};
	Preview().Cancel();
	const FName Id = LayTrack(*this, Hand, Bench.S), Other = LayTrack(*this, Hand, Bench.S, 300);
	const FString Laid = Dump();
	const auto* View = Editing().Find(Id);
	const auto Shown = [&] { return Preview().Find(Id)->Track; };
	const auto Near = [&](const TCHAR* What, double A, double B, double E = 1e-6) { TestEqual(What, A, B, E); };

	auto Straight = Values(Part(Id, 0)), Transition = Values(Part(Id, 1)), Arc = Values(Part(Id, 2));
	TestTrue(TEXT("Kinds"), Straight->bSegment && !Straight->bArc && !Straight->bTransition && Transition->bTransition && Arc->bArc && !Arc->bTrack);
	Near(TEXT("Radius"), Arc->RadiusMeters, 200);
	TestTrue(TEXT("Right curve"), Arc->Side == ERailwayCurveSide::Right);
	Near(TEXT("Transition ends in the curve"), Transition->EndCurvaturePerMeter, 1. / 200);
	Near(TEXT("Absolute height"), Straight->StartElevation, *Editing().ToAbsolute(FVector(0, 0, View->Track->EvaluateElevation(FStation(0)).Value)), 1e-3);

	Type<double>({Straight}, TEXT("LengthMeters"), 123.4);
	Near(TEXT("Length"), Preview().Find(Id)->Desc.Horizontal[0].Length, 123.4, 0);
	Near(TEXT("The panel shows the preview"), Straight->LengthMeters, 123.4);
	Type<double>({Arc}, TEXT("RadiusMeters"), 250);
	Near(TEXT("Radius"), Preview().Find(Id)->Desc.Horizontal[2].StartCurvature, 1. / 250, 1e-15);
	Near(TEXT("Transitions follow"), Preview().Find(Id)->Desc.Horizontal[1].EndCurvature, 1. / 250, 1e-15);
	Type<ERailwayCurveSide>({Arc}, TEXT("Side"), ERailwayCurveSide::Left);
	Near(TEXT("Side"), Preview().Find(Id)->Desc.Horizontal[2].StartCurvature, -1. / 250, 1e-15);
	Type<double>({Arc}, TEXT("CurvaturePerMeter"), .002);
	Near(TEXT("Curvature"), Arc->RadiusMeters, 500);
	Type<double>({Arc}, TEXT("ArcAngleDegrees"), 10);
	Near(TEXT("Angle"), Preview().Find(Id)->Desc.Horizontal[2].Length, FMath::DegreesToRadians(10.) * 500, 1e-9);
	Preview().Cancel();
	for (const auto& P : {Straight, Transition, Arc}) P->Read(FRailwaySelectionItem(P->Item));

	// Heights, gradient, cant
	Type<double>({Arc}, TEXT("EndElevation"), 205.25);
	Near(TEXT("End height"), Arc->EndElevation, 205.25, 1e-3);
	Type<double>({Straight}, TEXT("Gradient"), 7.5);
	const auto At = Railway::Edit::ElementBorders(Preview().Find(Id)->Desc);
	Near(TEXT("Constant gradient"), Shown()->EvaluateTrackFrame(FStation(At[1] / 2)).Value.Grade, .0075, 1e-12);
	Near(TEXT("Gradient is shown"), Straight->Gradient, 7.5);
	Type<double>({Arc}, TEXT("StartCantMillimeters"), 45);
	Near(TEXT("Cant"), Shown()->EvaluateCant(FStation(At[2])).Value.Height, .045, 1e-9);
	Type<double>({Arc}, TEXT("EndCantMillimeters"), -20);
	Near(TEXT("Negative cant"), Shown()->EvaluateCant(FStation(At[3])).Value.Height, -.02, 1e-9);
	Preview().Cancel();

	auto Whole = Values(All(Id));
	Type<double>({Whole}, TEXT("StartDirectionDegrees"), 120);
	Near(TEXT("Direction"), Whole->StartDirectionDegrees, 120, 1e-4);
	Near(TEXT("The start stays"), Railway::Edit::Length(Railway::Edit::EndOf(*Shown(), true).Position - Railway::Edit::EndOf(*View->Track, true).Position), 0, 1e-9);
	Preview().Cancel();

	// A field that is only left reports what it shows. That is rounded and must not come back as a change.
	{
		Type<double>({Arc}, TEXT("RadiusMeters"), 150.12345);
		FText Why;
		TestTrue(TEXT("Radius that has no short curvature"), Preview().Apply(Why));
		const FString Now = Dump();
		for (const auto& P : {Straight, Transition, Arc, Whole})
		{
			P->Read(FRailwaySelectionItem(P->Item));
			for (TFieldIterator<FDoubleProperty> It(URailwayTrackProperties::StaticClass()); It; ++It)
			{
				if (!It->HasAnyPropertyFlags(CPF_Edit) || It->HasAnyPropertyFlags(CPF_EditConst)) continue;
				const double Read = FCString::Atod(*FString::Printf(TEXT("%.9f"), It->GetPropertyValue_InContainer(&*P)));
				Type<double>({P}, *It->GetName(), Read);
				TestTrue(TEXT("Only left: ") + It->GetName(), !Preview().IsActive() && Dump() == Now);
				Preview().Cancel();
			}
		}
		TestTrue(TEXT("Undo"), Undo() && Dump() == Laid);
		Editing().Tracks();
		// A refused value beside a valid preview: the preview stays valid and says so.
		Arc->Read(Part(Id, 2));
		Type<double>({Arc}, TEXT("RadiusMeters"), 260);
		Type<double>({Arc}, TEXT("RadiusMeters"), 0);
		TestTrue(TEXT("The valid preview is not shown as wrong"), Preview().IsActive() && !Preview().IsWrong() && Preview().CanApply(Why) && Arc->RadiusMeters == 260 && Preview().Messages()[0].Text.ToString().Contains(TEXT("not used")));
		Preview().Cancel();
	}

	// Refused values: no change, and the old value is back.
	Arc->Read(Part(Id, 2));
	for (const double Bad : {0., -5., double(NAN), double(INFINITY), .3})
	{
		Type<double>({Arc}, TEXT("RadiusMeters"), Bad);
		TestTrue(FString::Printf(TEXT("Radius %g is refused"), Bad), !Preview().IsActive() && Arc->RadiusMeters == 200 && Preview().Has(ERailwayIssueSeverity::Error));
		Type<double>({Arc}, TEXT("LengthMeters"), Bad < 1 && Bad > 0 ? -1. : Bad);
		TestTrue(FString::Printf(TEXT("Length %g is refused"), Bad), !Preview().IsActive());
	}
	TestEqual(TEXT("Nothing was written"), Dump(), Laid);
	Preview().Cancel();

	// Two arcs in two tracks at once; if one is impossible, none.
	const auto ArcB = Values(Part(Other, 2));
	Type<double>({Arc, ArcB}, TEXT("RadiusMeters"), 300);
	TestTrue(TEXT("Both tracks in the draft"), Preview().Changed().Num() == 2 && ArcB->RadiusMeters == 300);
	FText Error;
	const int32 Steps = UndoSteps();
	TestTrue(TEXT("Apply both"), Preview().Apply(Error));
	TestEqual(TEXT("One undo step for both"), UndoSteps(), Steps + 1);
	TestTrue(TEXT("Undo both"), Undo() && Dump() == Laid);
	Editing().Tracks();
	const auto StraightB = Values(Part(Other, 0));
	Type<double>({Straight, StraightB}, TEXT("LengthMeters"), -1);
	TestFalse(TEXT("All or none"), Preview().IsActive());
	Preview().Cancel();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayChangeHandlesTest, "Railway.Editor.Change.Handles", RailwayTrackTest::TestFlags)
bool FRailwayChangeHandlesTest::RunTest(const FString&)
{
	using EHandle = FRailwayTrackHandle::EKind;
	FBench Bench(*this);
	FHand Hand{*this};
	auto& S = Bench.S;
	Preview().Cancel();
	const FName Id = LayTrack(*this, Hand, S);
	FText Error;
	const auto Get = [&](const FRailwaySelectionItem& Item, EHandle Kind) -> TOptional<FRailwayTrackHandle>
	{
		for (const auto& H : RailwayTrackHandles::Of({Item})) if (H.Kind == Kind) return H;
		return {};
	};
	TestTrue(TEXT("No handles without or with several items"), RailwayTrackHandles::Of({}).IsEmpty() && RailwayTrackHandles::Of({Part(Id, 0), Part(Id, 1)}).IsEmpty());
	TestTrue(TEXT("Only a curve has a radius"), Get(Part(Id, 2), EHandle::Radius) && !Get(Part(Id, 0), EHandle::Radius));
	TestTrue(TEXT("Only a track can be moved"), Get(All(Id), EHandle::Move) && !Get(All(Id), EHandle::End));

	// The dragged value is the same as the typed one.
	const auto End = *Get(Part(Id, 0), EHandle::End);
	Preview().BeginDrag();
	for (double D = 1; D <= 23.456; D += .5) TestTrue(TEXT("Step"), RailwayTrackHandles::Drag(End, End.Place + FVector(D, 0, 0), Error));
	TestTrue(TEXT("Last step"), RailwayTrackHandles::Drag(End, End.Place + FVector(23.456, 0, 0), Error));
	Preview().EndDrag(true);
	const auto Dragged = Preview().Find(Id)->Data;
	TestEqual(TEXT("Rounded to centimetres"), Dragged.HorizontalElements[0].LengthMeters, 123.46, 1e-12);
	Preview().Cancel();
	const auto Typed = Values(Part(Id, 0));
	Type<double>({Typed}, TEXT("LengthMeters"), 123.46);
	TestTrue(TEXT("Dragged and typed give the same data"), FRailwayAlignmentData::StaticStruct()->CompareScriptStruct(&Dragged, &Preview().Find(Id)->Data, 0));
	Preview().Cancel();

	const auto Radius = *Get(Part(Id, 2), EHandle::Radius);
	Preview().BeginDrag();
	TestTrue(TEXT("Radius"), RailwayTrackHandles::Drag(Radius, Radius.Place + FVector(1.5, -1.5, 0), Error));
	Preview().EndDrag(true);
	const double R = 1 / Preview().Find(Id)->Desc.Horizontal[2].StartCurvature;
	TestTrue(FString::Printf(TEXT("Radius %.3f is another one in steps of 0.1 m"), R), FMath::Abs(R - 200) > .05 && FMath::Abs(R * 10 - FMath::RoundToDouble(R * 10)) < 1e-6);
	Preview().Cancel();

	const auto Height = *Get(Part(Id, 2), EHandle::EndHeight);
	Preview().BeginDrag();
	TestTrue(TEXT("Height"), RailwayTrackHandles::Drag(Height, Height.Place + FVector(9, 9, 1.234), Error));
	Preview().EndDrag(true);
	const auto Moved = *Get(Part(Id, 2), EHandle::EndHeight);
	TestTrue(TEXT("Only the height"), FVector::Dist2D(Moved.Place, Height.Place) < 1e-6 && FMath::Abs(Moved.Place.Z - Height.Place.Z - 1.234) < .006);
	Preview().Cancel();

	const auto Move = *Get(All(Id), EHandle::Move);
	Preview().BeginDrag();
	TestTrue(TEXT("Move"), RailwayTrackHandles::Drag(Move, FVector(5, 7, 0), Error));
	Preview().EndDrag(true);
	TestTrue(TEXT("Start is there"), FVector::Dist2D(Get(All(Id), EHandle::Move)->Place, FVector(5, 7, 0)) < 1e-9);
	Preview().Cancel();

	// A straight between fixed ends has no solution, and says so.
	S.Hold = ERailwayHold::Both;
	Preview().BeginDrag();
	TestFalse(TEXT("Not possible"), RailwayTrackHandles::Drag(End, End.Place + FVector(5, 0, 0), Error));
	TestFalse(TEXT("Reason"), Error.IsEmpty());
	Preview().EndDrag(true);
	TestFalse(TEXT("Nothing is left"), Preview().IsActive());
	Preview().Cancel();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayProfileEditTest, "Railway.Editor.Profile.Edit", RailwayTrackTest::TestFlags)
bool FRailwayProfileEditTest::RunTest(const FString&)
{
	FBench Bench(*this);
	FHand Hand{*this};
	Preview().Cancel();
	const FName Id = LayTrack(*this, Hand, Bench.S);
	URailwayEditorSubsystem::Get()->Refresh();
	URailwayEditorSubsystem::Get()->Select({All(Id)});
	const FString Laid = Dump();
	FRailwayHeightProfile P;
	P.SetSize(FVector2D(1200, 500));
	FText Error;
	if (!TestTrue(TEXT("Track is shown"), P.Update() && P.Track() == Id)) return false;
	const int32 N = int32(P.Desc().Profile.size());
	TestTrue(TEXT("Two changes of gradient"), N == 4);
	const auto Pixel = [&](int32 I) { return FVector2D(P.X(P.Desc().Profile[I].Station), P.Y(P.Desc().Profile[I].Elevation)); };
	const auto CantPixel = [&](int32 I) { return FVector2D(P.X(P.Desc().Cant[I].Station), P.CantY(P.Desc().Cant[I].Cant)); };
	for (int32 I = 0; I < N; ++I) TestTrue(TEXT("Point is found under the mouse"), P.Pick(Pixel(I)) && P.Pick(Pixel(I))->Index == I && P.Pick(Pixel(I))->Kind == EPoints::Heights);
	TestTrue(TEXT("Cant point"), P.Pick(CantPixel(1)) && P.Pick(CantPixel(1))->Kind == EPoints::Cant);
	TestFalse(TEXT("Nothing between"), P.Pick((Pixel(0) + Pixel(1)) / 2 + FVector2D(0, 30)).IsSet());

	// The line on the screen is the height of the track.
	TArray<FVector2D> Line;
	P.Line(P.Left(), P.Right(), Line);
	double Worst = 0;
	for (const auto& Q : Line) Worst = FMath::Max(Worst, FMath::Abs(P.HeightAt(float(P.Y(Q.Y))) - P.ElevationAt(Q.X)));
	TestTrue(FString::Printf(TEXT("%d pixels, largest error %.6f mm"), Line.Num(), Worst * 1000), Line.Num() > 900 && Worst < 1e-3);

	// Dragged and typed: equal data.
	const FVector2D From = Pixel(1), To = From + FVector2D(31.3, -22.7);
	TestTrue(TEXT("Drag"), P.BeginDrag({EPoints::Heights, 1}, From));
	for (int32 I = 1; I <= 10; ++I) P.DragTo(FMath::Lerp(From, To, I / 10.), false, Error);
	P.EndDrag(true);
	TestTrue(TEXT("Draft"), Preview().IsActive() && Dump() == Laid);
	const FRailwayAlignmentData Dragged = Preview().Find(Id)->Data;
	const double S = *P.SelectedStation(), Z = *P.SelectedValue();
	Preview().Cancel();
	P.Update();
	P.Select(EPoints::Heights, {1});
	TestTrue(TEXT("Typed station and height"), P.SetStation(S, Error) && P.SetValue(Z, Error));
	const auto& Typed = Preview().Find(Id)->Data;
	bool bSame = Typed.ProfilePoints.Num() == Dragged.ProfilePoints.Num();
	double Apart = 0;
	for (int32 I = 0; bSame && I < Typed.ProfilePoints.Num(); ++I)
		Apart = FMath::Max(Apart, FMath::Max3(FMath::Abs(Typed.ProfilePoints[I].StationMeters - Dragged.ProfilePoints[I].StationMeters), FMath::Abs(Typed.ProfilePoints[I].ElevationMeters - Dragged.ProfilePoints[I].ElevationMeters), FMath::Abs(Typed.ProfilePoints[I].VerticalCurveLengthMeters - Dragged.ProfilePoints[I].VerticalCurveLengthMeters)));
	TestTrue(FString::Printf(TEXT("Dragged and typed give the same data (%.3g m)"), Apart), bSame && Apart < 1e-9);
	Preview().Cancel();
	P.Update();

	// Esc in the middle of a drag
	P.BeginDrag({EPoints::Heights, 1}, Pixel(1));
	P.DragTo(Pixel(1) + FVector2D(0, -40), true, Error);
	TestTrue(TEXT("Preview while dragging"), Preview().IsActive());
	P.EndDrag(false);
	TestFalse(TEXT("Dropped"), Preview().IsActive());

	// New point: the shape stays until it is moved. Numbers of a point.
	const double Free = P.Desc().Profile[2].Station + 60, Before = P.ElevationAt(Free);
	TestTrue(TEXT("Insert"), P.Insert(EPoints::Heights, Free, {}, Error) && P.Selected().Num() == 1);
	TestEqual(TEXT("Shape stays"), P.ElevationAt(Free), Before, 1e-9);
	TestTrue(TEXT("Raise it"), P.SetValue(P.ToShown(Before) + .4, Error));
	TestTrue(TEXT("Vertical curve"), P.SetCurves(24., {}, Error));
	TestEqual(TEXT("Length"), *P.SelectedCurve(false), 24., 1e-9);
	const double Break = FMath::Abs(*P.SelectedGrade(false) - *P.SelectedGrade(true));
	TestEqual(TEXT("Radius is length by change of gradient"), *P.SelectedCurve(true), 24 / Break, 1e-6);
	TestTrue(TEXT("Radius"), P.SetCurves({}, 700., Error) && FMath::Abs(*P.SelectedCurve(false) - 700 * Break) < 1e-6);
	TestTrue(TEXT("Gradient before"), P.SetGrade(true, .002, Error) && FMath::Abs(*P.SelectedGrade(true) - .002) < 1e-12);
	TestFalse(TEXT("Curve that is too long"), P.SetCurves(5000., {}, Error));
	TestFalse(TEXT("With a reason"), Error.IsEmpty());
	TestFalse(TEXT("Too steep"), P.SetGrade(false, .7, Error));

	// Several points
	const int32 Last = int32(P.Desc().Profile.size()) - 1;
	P.Click(FRailwayHeightProfile::FHit{EPoints::Heights, 1}, false, false);
	P.Click(FRailwayHeightProfile::FHit{EPoints::Heights, 3}, false, true);
	TestEqual(TEXT("Shift selects between"), P.Selected().Num(), 3);
	TestFalse(TEXT("Different heights are not one value"), P.SelectedValue().IsSet());
	const double H1 = P.Desc().Profile[1].Elevation, H3 = P.Desc().Profile[3].Elevation, H0 = P.Desc().Profile[0].Elevation;
	TestTrue(TEXT("Raise three"), P.Raise(.5, Error));
	TestTrue(TEXT("Only these"), FMath::Abs(P.Desc().Profile[1].Elevation - H1 - .5) < 1e-12 && FMath::Abs(P.Desc().Profile[3].Elevation - H3 - .5) < 1e-12 && P.Desc().Profile[0].Elevation == H0);
	const double S1 = P.Desc().Profile[1].Station, S3 = P.Desc().Profile[3].Station, G = *P.GradeBetween();
	TestTrue(TEXT("Constant gradient"), P.SetGradeBetween({}, Error));
	AddInfo(Error.ToString());
	TestTrue(TEXT("One point less"), int32(P.Desc().Profile.size()) - 1 <= Last - 1);
	TestEqual(TEXT("Gradient in the middle"), P.GradeAt((S1 + S3) / 2), G, 1e-9);
	Preview().Cancel();
	P.Update();

	// Extreme: the grade is zero there.
	int32 Extremes = 0;
	for (const auto& I : P.Infos())
		if (I.Extreme)
		{
			++Extremes;
			TestTrue(TEXT("Highest place"), I.bCrest && FMath::Abs(P.GradeAt(*I.Extreme)) < 1e-12 && FMath::Abs(P.ElevationAt(*I.Extreme) - I.ExtremeElevation) < 1e-9);
		}
	TestEqual(TEXT("One crest"), Extremes, 1);

	// Keep Gradients: later heights move along.
	Bench.S.ChangeHeights = ERailwayChangeHeights::KeepGradients;
	const double EndGrade = P.Infos().back().GradeBefore, EndHeight = P.Desc().Profile.back().Elevation;
	P.Select(EPoints::Heights, {1});
	TestTrue(TEXT("Raise with gradients"), P.SetValue(*P.SelectedValue() + .3, Error));
	TestTrue(TEXT("End follows"), FMath::Abs(P.Desc().Profile.back().Elevation - EndHeight - .3) < 1e-9 && FMath::Abs(P.Infos().back().GradeBefore - EndGrade) < 1e-12);
	Bench.S.ChangeHeights = ERailwayChangeHeights::KeepHeights;
	Preview().Cancel();
	P.Update();

	// Cant
	const auto Plan = P.Desc().Horizontal;
	TestTrue(TEXT("Cant point"), P.Insert(EPoints::Cant, 40, .012, Error) && P.Kind() == EPoints::Cant);
	TestEqual(TEXT("Value"), *P.SelectedValue(), .012, 1e-12);
	TestTrue(TEXT("Negative"), P.SetValue(-.03, Error) && Preview().Find(Id)->Track->EvaluateCant(FStation(20)).Value.Height < 0);
	TestTrue(TEXT("A ramp in the straight is reported"), Preview().Has(ERailwayIssueSeverity::Warning));
	P.BeginDrag({EPoints::Cant, 1}, CantPixel(1));
	P.DragTo(FVector2D(P.X(100) - 3, P.CantY(.02)), false, Error);
	P.EndDrag(true);
	TestTrue(TEXT("Dragged cant holds on to the border of the segment or says why not"), Preview().IsActive());
	TestTrue(TEXT("The plan is unchanged"), Plan.size() == P.Desc().Horizontal.size() && Plan[2].Length == P.Desc().Horizontal[2].Length && Plan[2].StartCurvature == P.Desc().Horizontal[2].StartCurvature);
	P.Select(EPoints::Cant, {1});
	TestTrue(TEXT("Delete it"), P.DeleteSelected(Error));
	Preview().Cancel();
	P.Update();
	P.Select(EPoints::Heights, {0});
	TestFalse(TEXT("The first point cannot be deleted"), P.DeleteSelected(Error));

	// Applied, undone, and the profile follows. Zoom keeps the place under the mouse.
	P.Select(EPoints::Heights, {1});
	P.SetValue(*P.SelectedValue() + .25, Error);
	const double Wanted = P.ElevationAt(150);
	TestTrue(TEXT("Apply"), Preview().Apply(Error) && P.Update());
	TestEqual(TEXT("Saved is what was shown"), Editing().Find(Id)->Track->EvaluateElevation(FStation(150)).Value, Wanted);
	TestTrue(TEXT("Undo"), Undo() && Dump() == Laid && P.Update());
	const double There = P.StationAt(400), Level = P.Y(P.ElevationAt(There));
	P.Zoom(400, 3);
	TestTrue(TEXT("Zoom"), FMath::Abs(P.StationAt(400) - There) < 1e-9 && FMath::Abs(P.Y(P.ElevationAt(There)) - Level) < 1e-6);

	// The same through the panel with its widgets
	const auto Panel = RailwayTrackPanels::MakeHeightProfile();
	const auto Window = SNew(SWindow).ClientSize(FVector2D(1200, 600)).CreateTitleBar(false)[Panel];
	Panel->SlatePrepass();
	TestTrue(TEXT("Panel has its view"), RailwayWizardTest::Find(Panel, TEXT("Profile.View")).IsValid());
	Preview().Cancel();
	return true;
}

/** Whole Track and zoom for all kinds of tracks and panels. Only the picture changes. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayProfileViewTest, "Railway.Editor.Profile.View", RailwayTrackTest::TestFlags)
bool FRailwayProfileViewTest::RunTest(const FString&)
{
	FBench Bench(*this);
	FHand Hand{*this};
	Preview().Cancel();
	const FName Id = LayTrack(*this, Hand, Bench.S);
	const auto Straight = [](double L, double Grade)
	{
		FTrackAlignmentDesc D;
		D.GaugeParams.Gauge = 1;
		D.GaugeParams.CantReferenceWidth = 1.065;
		FHorizontalElementDesc E;
		E.Id = {1, 78};
		E.Length = L;
		D.Horizontal.push_back(E);
		D.Profile = {{0, 0}, {L, Grade * L}};
		D.Cant = {{0, 0}, {L, 0}};
		return D;
	};
	struct FCase { const TCHAR* Name; FTrackAlignmentDesc Desc; };
	for (const auto& C : {FCase{TEXT("0.5 m"), Straight(.5, 0)}, FCase{TEXT("120 m"), Straight(120, .01)}, FCase{TEXT("Steep, 450 per mille"), Straight(800, .45)}, FCase{TEXT("Falling, 450 per mille"), Straight(20000, -.45)},
		FCase{TEXT("100 km"), LongTrack(100000, 1000)}})
	{
		if (!Store(*this, Id, C.Desc)) return false;
		URailwayEditorSubsystem::Get()->Refresh();
		URailwayEditorSubsystem::Get()->Select({All(Id)});
		const FString Saved = Dump();
		for (const double Exaggeration : {1., 10., 1000.})
			for (const FVector2D Size : {FVector2D(1900, 600), FVector2D(700, 110), FVector2D(220, 90)})
			{
				Bench.S.VerticalExaggeration = Exaggeration;
				FRailwayHeightProfile P;
				P.SetSize(Size);
				P.Update();
				const FString Name = FString::Printf(TEXT("%s, x%.0f, %.0f x %.0f"), C.Name, Exaggeration, Size.X, Size.Y);
				const auto IsWhole = [&]
				{
					double Low = 1e9, High = -1e9;
					for (int32 I = 0; I <= 400; ++I)
					{
						const double At = P.Y(P.ElevationAt(P.Length() * I / 400));
						Low = FMath::Min(Low, At);
						High = FMath::Max(High, At);
					}
					return FMath::Abs(P.X(0) - P.Left()) < .01 && FMath::Abs(P.X(P.Length()) - P.Right()) < .01 && Low >= 0 && High <= P.Bottom() + .01;
				};
				TestTrue(Name + TEXT(": whole at first"), IsWhole());
				TestTrue(Name + TEXT(": not more stretched than asked for"), P.Exaggeration() <= Exaggeration * (1 + 1e-9));
				for (int32 I = 0; I < 60; ++I) P.Zoom(I % 3 * Size.X / 3 + 40, .6);
				const double Shown = P.StationAt(P.Right()) - P.StationAt(P.Left());
				TestTrue(FString::Printf(TEXT("%s: zoomed out shows %.2f lengths"), *Name, Shown / P.Length()), Shown <= P.Length() * 2.0001 && Shown >= P.Length() * 1.99);
				TestTrue(Name + TEXT(": the track is in sight after zooming out"), P.X(0) < P.Right() && P.X(P.Length()) > P.Left() && P.X(P.Length()) - P.X(0) > (P.Right() - P.Left()) * .49);
				for (int32 I = 0; I < 40; ++I) P.Pan(FVector2D(900, 700));
				TestTrue(Name + TEXT(": the track cannot be moved out of sight"), P.X(0) < P.Right() && P.X(P.Length()) > P.Left());
				for (int32 I = 0; I < 80; ++I) P.Zoom(Size.X / 2, 1.7);
				TestTrue(Name + TEXT(": zoomed in"), FMath::IsFinite(P.StationAt(100)) && P.StationAt(P.Right()) - P.StationAt(P.Left()) <= P.Length() * 1.001);
				for (int32 I = 0; I < 40; ++I) P.Pan(FVector2D(-5000, -5000));
				P.Fit();
				TestTrue(Name + TEXT(": Whole Track brings it back"), IsWhole());
				P.SetSize(Size * .8);
				P.Update();
				TestTrue(Name + TEXT(": and it follows the size of the panel"), IsWhole());
			}
		TestTrue(FString(C.Name) + TEXT(": looking changes nothing"), Dump() == Saved && !Preview().IsActive());
	}
	return true;
}

/** Every reason of the geometry has words, a place and something to do; no name of a field from the code. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayTrackMessagesTest, "Railway.Editor.Change.Messages", RailwayTrackTest::TestFlags)
bool FRailwayTrackMessagesTest::RunTest(const FString&)
{
	TSet<FString> Different;
	for (int32 Code = 0; Code <= int32(ETrackIssueCode::UnsupportedType); ++Code)
	{
		FTrackBuildReport Report;
		Report.Issues.push_back({ETrackIssueSeverity::Error, ETrackIssueCode(Code), {}, 12.5, 0, 0, "Profile.VerticalCurveLength"});
		const FString Text = RailwayTrackText::WhyNotBuilt(Report).ToString();
		Different.Add(Text);
		TestTrue(FString::Printf(TEXT("Reason %d: %s"), Code, *Text), Text.Contains(RailwayTrackText::Number(12.5, 2).ToString() + TEXT(" m")) && !Text.Contains(TEXT("Profile.")) && !Text.Contains(TEXT("VerticalCurveLength")));
		int32 Sentences = 0;
		for (int32 I = 0; I + 1 <= Text.Len(); ++I) Sentences += Text[I] == '.' && (I + 1 == Text.Len() || Text[I + 1] == ' ');
		TestTrue(FString::Printf(TEXT("Reason %d says what to do"), Code), Sentences >= 2);
	}
	TestTrue(TEXT("Different reasons have different words"), Different.Num() >= 17);
	TestFalse(TEXT("An unknown reason too"), RailwayTrackText::WhyNotBuilt({}).IsEmpty());

	// Through the preview, as a user gets there.
	FBench Bench(*this);
	FHand Hand{*this};
	Preview().Cancel();
	const FName Id = LayTrack(*this, Hand, Bench.S);
	const FString Before = Dump();
	FText Error;
	TestFalse(TEXT("Impossible gradient"), Preview().Change(Id, [](const FTrackAlignmentDesc& D) { Railway::Edit::FChanged R; R.Track = D; R.Track.Profile.back().Elevation += 1000; return R; }, Error));
	TestTrue(TEXT("Reason: ") + Error.ToString(), Error.ToString().Contains(TEXT("500 per mille")) && !Error.ToString().Contains(TEXT("Profile.")));
	TestTrue(TEXT("Nothing was corrected or saved"), Dump() == Before && !Preview().IsActive());
	Preview().Cancel();
	return true;
}

/** Limits of the specification: 1 mm at every pixel for 10 km, 30 pictures per second for 50 km. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayProfileSpeedTest, "Railway.Editor.Profile.Performance", RailwayTrackTest::TestFlags)
bool FRailwayProfileSpeedTest::RunTest(const FString&)
{
	FBench Bench(*this);
	FHand Hand{*this};
	Preview().Cancel();
	const FName Id = LayTrack(*this, Hand, Bench.S);
	FText Error;
	struct FCase { double Length; int32 Elements; };
	for (const FCase C : {FCase{5000, 100}, FCase{10000, 1000}, FCase{50000, 1000}, FCase{100000, 10000}})
	{
		if (!Store(*this, Id, LongTrack(C.Length, C.Elements))) return false;
		URailwayEditorSubsystem::Get()->Refresh();
		URailwayEditorSubsystem::Get()->Select({All(Id)});
		const auto P = MakeShared<FRailwayHeightProfile>();
		const FString Name = FString::Printf(TEXT("%.0f km, %d segments"), C.Length / 1000, C.Elements);
		const FVector2D Size(1900, 600);
		P->SetSize(Size);
		AddInfo(FString::Printf(TEXT("%s: opened in %.1f ms"), *Name, Milliseconds([&] { P->Update(); })));
		TArray<FVector2D> Line;
		double Worst = 0;
		int32 Count = 0;
		for (const double Zoom : {1., 4., 10., 10.})
		{
			P->Zoom(900, Zoom);
			P->Line(P->Left(), P->Right(), Line);
			Count += Line.Num();
			for (const auto& Q : Line) Worst = FMath::Max(Worst, FMath::Abs(P->HeightAt(float(P->Y(Q.Y))) - Editing().Find(Id)->Track->EvaluateElevation(FStation(Q.X)).Value));
		}
		TestTrue(FString::Printf(TEXT("%s: %d pixels, largest error %.6f mm"), *Name, Count, Worst * 1000), Worst < 1e-3 && Count > 6000);
		P->Fit();

		// One picture: follow the data and make all drawing elements, as Slate does it. The graphics card is not part of it.
		const auto Widget = SNew(SRailwayHeightProfile, P);
		const auto Window = SNew(SWindow).ClientSize(Size)[Widget];
		const FGeometry Geometry = FGeometry::MakeRoot(FVector2f(Size), FSlateLayoutTransform());
		TArray<double> Times;
		for (int32 I = 0; I < 200; ++I)
		{
			if (I % 20 == 0) P->Fit();
			else if (I % 2) P->Zoom(300 + 5 * I, 1.4);
			else P->Pan(FVector2D(-120, 3));
			Times.Add(Milliseconds([&]
			{
				Widget->Tick(Geometry, 0, 0.016f);
				FSlateWindowElementList Elements(Window);
				FHittestGrid Grid;
				Widget->OnPaint(FPaintArgs(nullptr, Grid, FVector2f::ZeroVector, 0, .016f), Geometry, FSlateRect(0, 0, Size.X, Size.Y), Elements, 0, FWidgetStyle(), true);
			}));
		}
		Times.Sort();
		const FString Text = FString::Printf(TEXT("%s: one picture median %.2f ms, 95%% %.2f ms, largest %.2f ms, limit 33 ms"), *Name, Times[100], Times[190], Times.Last());
		AddInfo(Text);
		TestTrue(Text, Times[190] < 33);

		// Dragging a point
		P->Fit();
		const int32 Point = int32(P->Desc().Profile.size() / 2);
		const FVector2D At(P->X(P->Desc().Profile[Point].Station), P->Y(P->Desc().Profile[Point].Elevation));
		P->BeginDrag({EPoints::Heights, Point}, At);
		TArray<double> Drags;
		for (int32 I = 0; I < 30; ++I) Drags.Add(Milliseconds([&] { P->DragTo(At + FVector2D(0, -.1 * I), true, Error); }));
		P->EndDrag(true);
		Drags.Sort();
		double Apply = 0, Back = 0;
		if (Preview().IsActive())
		{
			Apply = Milliseconds([&] { TestTrue(TEXT("Apply"), Preview().Apply(Error)); });
			Back = Milliseconds([] { Undo(); });
		}
		AddInfo(FString::Printf(TEXT("%s: step of a drag median %.1f ms, largest %.1f ms; apply %.1f ms, undo %.1f ms"), *Name, Drags[15], Drags.Last(), Apply, Back));
		if (Drags[15] > 33) AddWarning(Name + TEXT(": a drag is slower than 30 steps per second"));
		Preview().Cancel();
	}
	return true;
}

/** Tracks above and below the terrain: laying, changing and saving them never changes a Landscape, its layers or its material. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayTracksLeaveTerrainTest, "Railway.Editor.Terrain.TracksLeaveIt", RailwayTrackTest::TestFlags)
bool FRailwayTracksLeaveTerrainTest::RunTest(const FString&)
{
	using namespace RailwayTerrainTest;
	FScope Scope;
	FData Data;
	FSettings Settings;
	Preview().Cancel();
	Source(Data, 2500);
	const auto Clean = Content();
	FMade Made;
	FText Error;
	if (!Made.Make(*this, Data) || !TestTrue(TEXT("Open"), OpenRoute(Made))) return false;
	auto Build = FRailwayTerrainBuild::Start(*Made.Route(), World(), FRailwayTerrainBuild::SettingsFor(*Made.Route(), World()), Error);
	if (!TestTrue(TEXT("Terrain: ") + Error.ToString(), Build.IsValid())) return false;
	while (Build->Step()) {}
	if (!TestTrue(TEXT("Four Landscapes: ") + Build->GetError().ToString(), Build->Succeeded() && Blocks(Made).Num() == 4)) return false;

	// The user shapes one of them by hand in the layer Artist and gives it another material.
	auto& Writer = IRailwayLandscapeWriter::Get();
	FRailwayLandscapeGenerator::LoadBlocks(World(), Blocks(Made));
	const FString Shaped = Blocks(Made)[0]->GetPackage()->GetName();
	{
		ALandscape* L = Blocks(Made)[0];
		const FIntPoint Size = Writer.Resolution(*L);
		TArray<double> Z;
		FString Why;
		Z.Init(L->GetActorLocation().Z, Size.X * Size.Y);
		for (int32 J = 40; J < 80; ++J) for (int32 I = 40; I < 80; ++I) Z[J * Size.X + I] += 300;
		TestTrue(TEXT("Shape: ") + Why, Writer.Write(*L, FRailwayLandscapeGenerator::ArtistLayer, Z, Why));
		L->LandscapeMaterial = UMaterial::GetDefaultMaterial(MD_Surface);
		L->MarkPackageDirty();
		TestTrue(TEXT("Save the shape: ") + Why, FRailwayLandscapeGenerator::SaveBlocks(World(), {L}, false, Why));
	}
	// Unreal writes the proxies again the first time the level itself is saved, with or without a track. Not part of the comparison.
	World()->GetPackage()->MarkPackageDirty();
	TestTrue(TEXT("Save the level"), UEditorLoadingAndSavingUtils::SavePackages(RailwayWizard::UnsavedLevelPackages(), true));
	struct FState { TArray<double> Layers[3]; FString Material; };
	const auto Read = [&]
	{
		TMap<FString, FState> All;
		FRailwayLandscapeGenerator::LoadBlocks(World(), Blocks(Made));
		for (ALandscape* L : Blocks(Made))
		{
			auto& One = All.Add(L->GetPackage()->GetName());
			const FName Names[] = {FRailwayLandscapeGenerator::GeneratedLayer, FRailwayLandscapeGenerator::ConformanceLayer, FRailwayLandscapeGenerator::ArtistLayer};
			FString Why;
			for (int32 I = 0; I < 3; ++I) TestTrue(TEXT("Layer ") + Names[I].ToString() + Why, Writer.Read(*L, Names[I], One.Layers[I], Why) && One.Layers[I].Num() > 1000);
			One.Material = GetPathNameSafe(L->LandscapeMaterial);
		}
		return All;
	};
	const auto Files = [&]
	{
		TMap<FString, FString> All;
		const auto Everything = Content();
		for (TActorIterator<ALandscapeProxy> It(World()); It; ++It)
			for (const auto& File : Everything)
				if (File.Key.Contains(FPackageName::GetShortName(It->GetPackage()))) All.Add(File.Key, File.Value);
		return All;
	};
	const auto Before = Read();
	const auto FilesBefore = Files();
	TestTrue(FString::Printf(TEXT("%d files of Landscapes"), FilesBefore.Num()), FilesBefore.Num() >= 4);
	double Highest = 0;
	for (const double Z : Before[Shaped].Layers[2]) Highest = FMath::Max(Highest, Z);
	const auto Check = [&](const TCHAR* When)
	{
		const auto Now = Read();
		TestEqual(FString(When) + TEXT(": Landscapes"), Now.Num(), Before.Num());
		for (const auto& One : Before)
		{
			const auto* Same = Now.Find(One.Key);
			if (!TestNotNull(FString(When) + TEXT(": ") + One.Key, Same)) continue;
			for (int32 I = 0; I < 3; ++I) TestTrue(FString::Printf(TEXT("%s: layer %d is the same to the last bit"), When, I), Same->Layers[I] == One.Value.Layers[I]);
			TestEqual(FString(When) + TEXT(": material"), Same->Material, One.Value.Material);
		}
		for (TActorIterator<ALandscapeProxy> It(World()); It; ++It) TestFalse(FString(When) + TEXT(": marked as changed ") + It->GetName(), It->GetPackage()->IsDirty());
	};

	FHand Hand{*this};
	const FName Id = LayTrack(*this, Hand, Settings.S, 40);
	Check(TEXT("After laying"));
	URailwayEditorSubsystem::Get()->Refresh();
	URailwayEditorSubsystem::Get()->Select({All(Id)});
	const auto Heights = [&](double Above)
	{ // the whole track above or below the terrain
		FRailwayHeightProfile P;
		P.Update();
		ReadAll(P);
		const auto Ground = P.Terrain().At(0);
		if (!TestTrue(TEXT("Height of the terrain ") + P.Terrain().Problem(), Ground.IsSet())) return;
		TArray<int32> Points;
		for (int32 I = 0; I < int32(P.Desc().Profile.size()); ++I) Points.Add(I);
		P.Select(EPoints::Heights, Points);
		TestTrue(TEXT("Raise: ") + Error.ToString(), P.Raise(*Ground + Above - P.Desc().Profile[0].Elevation, Error));
		TestTrue(TEXT("Apply: ") + Error.ToString(), Preview().Apply(Error));
		P.Update();
		TestTrue(TEXT("Where it should be"), FMath::Abs(P.ElevationAt(0) - *Ground - Above) < 1e-6);
	};
	Heights(6);
	Check(TEXT("Track 6 m above the terrain"));
	Heights(-6);
	Check(TEXT("Track 6 m below the terrain"));
	TestTrue(TEXT("Undo"), Undo());
	Check(TEXT("After undo"));

	TArray<UPackage*> Packages = RailwayWizard::UnsavedLevelPackages();
	for (const auto& Asset : Editing().Assets()) Packages.AddUnique(Asset->GetPackage());
	TestTrue(TEXT("Save All"), UEditorLoadingAndSavingUtils::SavePackages(Packages, true));
	if (!Made.Reload(*this) || !TestTrue(TEXT("Open again"), OpenRoute(Made))) return false;
	Check(TEXT("After saving and opening again"));
	TestTrue(TEXT("The shape is still there"), Highest > Before[Shaped].Layers[2][0] + 299 && Before[Shaped].Material == GetPathNameSafe(UMaterial::GetDefaultMaterial(MD_Surface)));
	const auto FilesAfter = Content(); // also of proxies that are not loaded now
	for (const auto& File : FilesBefore) TestTrue(TEXT("File is the same: ") + File.Key, FilesAfter.FindRef(File.Key) == File.Value);
	TestTrue(TEXT("The track is there"), Editing().Tracks().Num() == 1);
	Made.Clean(*this, Clean);
	return true;
}

/** Tiles with the same heights in different places, and a drag beyond the range that is shown. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayProfileFlatTest, "Railway.Editor.Profile.FlatTerrain", RailwayTrackTest::TestFlags)
bool FRailwayProfileFlatTest::RunTest(const FString&)
{
	using namespace RailwayTerrainTest;
	FScope Scope;
	FData Data;
	FSettings Settings;
	Preview().Cancel();
	const auto Before = Content();
	Data.Heights(TEXT("heights/a.tif"), 2500, 2500, 2500, 2500, true, 25832, [](double, double) { return 250.f; });
	FMade Made;
	if (!Made.Make(*this, Data, true) || !TestTrue(TEXT("Open"), OpenRoute(Made))) return false;
	{
		FHand Hand{*this};
		Settings.S.bSnapToTerrain = false;
		Hand.Click(-900, 30);
		Hand.Click(900, 30);
		Hand.Lay.Finish();
		if (HasAnyErrors()) return false;
	}
	URailwayEditorSubsystem::Get()->Refresh();
	URailwayEditorSubsystem::Get()->Select({All(Editing().Tracks()[0].Id)});
	const auto* Manifest = FRailwayGeodataImport::FindManifests(FName(Made.Draft.RouteId))[0];
	TMap<FString, int32> Same;
	int32 Most = 0;
	for (const auto& T : Manifest->Tiles) if (T.ValidSamples) Most = FMath::Max(Most, ++Same.FindOrAdd(T.ContentHash));
	TestTrue(FString::Printf(TEXT("%d tiles have the same content"), Most), Most > 1);
	FRailwayHeightProfile P;
	P.SetSize({900, 500});
	P.Update();
	ReadAll(P);
	TestTrue(FString::Printf(TEXT("%.0f m of %.0f m without heights %s"), P.Terrain().Missing(), P.Length(), *P.Terrain().Problem()), P.Terrain().Problem().IsEmpty() && P.Terrain().Samples().Num() > 1700 && P.Terrain().Missing() < 1);
	// Where the mouse is decides, not how often it was moved.
	const auto Drag = [&](int32 Moves)
	{
		FRailwayHeightProfile Q;
		Q.SetSize({900, 500});
		Q.Update();
		FText Error;
		const FVector2D From(Q.X(0), Q.Y(Q.Desc().Profile[0].Elevation));
		const auto Hit = Q.Pick(From);
		if (!TestTrue(TEXT("Point"), Hit.IsSet())) return 0.;
		Q.Click(Hit, false, false);
		TestTrue(TEXT("Drag"), Q.BeginDrag(*Hit, From));
		for (int32 I = 1; I <= Moves; ++I)
		{
			if (Moves > 1) Q.SetSize({900, I % 2 ? 480. : 500.}); // a text beside it wraps
			Q.DragTo(From + FVector2D(0, -60. * I / Moves), true, Error);
			Q.Update();
		}
		Q.EndDrag(true);
		const double Height = Q.Desc().Profile[0].Elevation;
		Preview().Cancel();
		return Height;
	};
	const double Once = Drag(1), Often = Drag(20);
	TestTrue(FString::Printf(TEXT("Same height with 1 and 20 moves: %.4f and %.4f m, before %.4f m"), Once, Often, P.Desc().Profile[0].Elevation), FMath::Abs(Once - Often) < 1e-6 && Once > P.Desc().Profile[0].Elevation);
	Made.Clean(*this, Before);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayProfileTerrainTest, "Railway.Editor.Profile.Terrain", RailwayTrackTest::TestFlags)
bool FRailwayProfileTerrainTest::RunTest(const FString&)
{
	using namespace RailwayTerrainTest;
	FScope Scope;
	FData Data;
	FSettings Settings;
	Preview().Cancel();
	const auto Before = Content();
	const auto Hills = [](double E, double N) { return float(250 + 2.5 * FMath::Sin((E - 648000) / 300 * UE_DOUBLE_TWO_PI)); };
	Source(Data, 120); // no data further north
	Data.Heights(TEXT("heights/a.tif"), 2500, 2500, 2500, 120, true, 25832, Hills);
	FMade Made;
	if (!Made.Make(*this, Data, true) || !TestTrue(TEXT("Open"), OpenRoute(Made))) return false;
	{
		FHand Hand{*this};
		Settings.S.bSnapToTerrain = false;
		Hand.Click(-250, 30);
		Hand.Click(250, 30);
		Hand.Lay.Finish();
		if (HasAnyErrors()) return false;
	}
	const FName Id = Editing().Tracks()[0].Id;
	const FString Files = Dump();
	const auto Clean = Content();
	URailwayEditorSubsystem::Get()->Refresh();
	URailwayEditorSubsystem::Get()->Select({All(Id)});
	Settings.S.bProfileSideTerrain = true;
	FRailwayHeightProfile P;
	P.Update();
	TestTrue(TEXT("There are data"), P.HasTerrainData());
	ReadAll(P);
	TestTrue(TEXT("Read to the end: ") + P.Terrain().Problem(), !P.Terrain().IsBusy() && P.Terrain().Problem().IsEmpty() && P.Terrain().Samples().Num() == 501);

	// Without cache files every tile is calculated. The editor goes on meanwhile, and the heights are the same.
	{
		TArray<FRailwayProfileTerrain::FSample> First = P.Terrain().Samples();
		const auto* Tiles = FRailwayGeodataImport::FindManifests(FName(Made.Draft.RouteId))[0];
		const auto Forget = [&] { for (const auto& T : Tiles->Tiles) IFileManager::Get().Delete(*(FRailwayTerrainCorridorService::CacheFolder(Tiles->RouteDefinitionId) / T.InputHash + TEXT(".tile")), false, true, true); };
		const auto Equal = [&](const FRailwayHeightProfile& Q)
		{
			if (Q.Terrain().Samples().Num() != First.Num()) return false;
			for (int32 I = 0; I < First.Num(); ++I) if (FMemory::Memcmp(&First[I], &Q.Terrain().Samples()[I], sizeof(First[I]))) return false;
			return true;
		};
		Forget();
		FRailwayHeightProfile Q;
		Q.Update();
		Q.Tick();
		FText Error;
		TestTrue(TEXT("It says that it is reading"), Q.Terrain().IsBusy());
		TestFalse(TEXT("No suggestion with half of the heights"), Q.Suggest(Error));
		Preview().Cancel();
		CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS); // while the other thread works
		ReadAll(Q);
		TestTrue(FString::Printf(TEXT("Same heights to the last bit; longest wait of the editor %.2f ms"), Q.Terrain().GetLongestStep() * 1000), Equal(Q) && Q.Terrain().Problem().IsEmpty());
		AddInfo(FString::Printf(TEXT("Elevation tiles without cache: longest wait of the editor %.2f ms"), Q.Terrain().GetLongestStep() * 1000));
		TestTrue(TEXT("The editor does not wait for a tile"), Q.Terrain().GetLongestStep() < .1);
		const auto Copies = [Tiles]
		{
			TSet<const URailwayTerrainCorridorAsset*> All;
			for (TObjectIterator<URailwayTerrainCorridorAsset> It; It; ++It) if (It->GetOutermost() == GetTransientPackage() && It->RouteDefinitionId == Tiles->RouteDefinitionId) All.Add(*It);
			return All;
		};
		FRailwayProfileTerrain::WaitForAll();
		CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
		const auto Used = Copies(); // by the profiles above
		for (int32 I = 0; I < 6; ++I)
		{ // closed while a tile is being read
			Forget();
			auto Short = MakeUnique<FRailwayHeightProfile>();
			Short->Update();
			Short->Tick();
			FPlatformProcess::Sleep(.003f * I);
			Short.Reset();
		}
		FRailwayProfileTerrain::WaitForAll();
		CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
		{ // several threads read the same tile that is not in the cache
			const auto* Origin = Made.Route()->Geo.LoadSynchronous();
			const int32 WithData = Tiles->Tiles.IndexOfByPredicate([](const auto& T) { return T.ValidSamples > 0; });
			FString Why;
			const auto Reader = FRailwayTileReader::Make(*Tiles, *Origin, Why);
			for (int32 Round = 0; Reader && Round < 3; ++Round)
			{
				Forget();
				TArray<TFuture<bool>> Reads;
				for (int32 I = 0; I < 4; ++I) Reads.Add(Async(EAsyncExecution::Thread, [Reader, WithData] { Railway::Geo::FRasterGrid Grid; FString E; return Reader->Load(WithData, {}, Grid, E); }));
				for (auto& Read : Reads) TestTrue(TEXT("Read at the same time"), Read.Get());
			}
			TArray<FString> Left;
			IFileManager::Get().FindFiles(Left, *(FRailwayTerrainCorridorService::CacheFolder(Tiles->RouteDefinitionId) / TEXT("*.tmp")), true, false);
			TestTrue(TEXT("Nothing half written is left"), Reader && Left.IsEmpty());
		}
		CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
		// The copies that the other thread read from are gone.
		TestEqual(TEXT("Copies that nothing deletes"), Copies().Difference(Used).Num(), 0);
		// A side distance typed while a tile is on its way: the heights belong to the new one.
		Forget();
		FRailwayHeightProfile Other;
		Other.Update();
		Other.Tick();
		const double Side = Settings.S.ProfileSideMeters;
		Settings.S.ProfileSideMeters = 9;
		Other.Update();
		Other.Tick();
		Settings.S.ProfileSideMeters = Side;
		Other.Update();
		ReadAll(Other);
		TestTrue(TEXT("Same heights after a change on the way"), Equal(Other));
		// A source file that was changed since the analysis is an error, not another height.
		Forget();
		const FString File = Data.Folder / TEXT("heights/a.tif"), Kept = File + TEXT(".kept");
		TArray<uint8> Bytes;
		if (TestTrue(TEXT("Source file"), FFileHelper::LoadFileToArray(Bytes, *File)))
		{
			TArray<uint8> Damaged = Bytes;
			Damaged.Last() ^= 1;
			FFileHelper::SaveArrayToFile(Damaged, *File);
			FRailwayHeightProfile Bad;
			Bad.Update();
			ReadAll(Bad);
			TestTrue(TEXT("The reason is shown: ") + Bad.Terrain().Problem(), !Bad.Terrain().IsBusy() && Bad.Terrain().Problem().Contains(TEXT("changed since the analysis")));
			TestTrue(TEXT("No height is made up"), Bad.Terrain().Missing() > 499);
			FFileHelper::SaveArrayToFile(Bytes, *File);
			IFileManager::Get().SetTimeStamp(*File, FDateTime::UtcNow() + FTimespan::FromSeconds(5)); // Unreal reads whole seconds
			Bad.Update();
			ReadAll(Bad);
			TestTrue(TEXT("Read again after the file is restored: ") + Bad.Terrain().Problem(), Equal(Bad) && Bad.Terrain().Problem().IsEmpty());
		}
	}

	// The same tiles, read directly: centre and both sides.
	const auto* Manifest = FRailwayGeodataImport::FindManifests(FName(Made.Draft.RouteId))[0];
	const auto* Geo = Made.Route()->Geo.LoadSynchronous();
	double Worst = 0, Low = 1e9, High = -1e9;
	int32 Compared = 0;
	for (int32 T = 0; T < Manifest->Tiles.Num(); ++T)
	{
		Railway::Geo::FRasterGrid Grid;
		FString Why;
		if (!Manifest->Tiles[T].ValidSamples || !FRailwayTerrainCorridorService::LoadTile(*Manifest, *Geo, T, {}, Grid, Why)) continue;
		for (const auto& S : P.Terrain().Samples())
		{
			const auto Place = Editing().Find(Id)->Track->EvaluateReferencePosition(FStation(S.Station)).Value;
			for (const auto& Side : {TPair<double, double>(0, S.Centre), TPair<double, double>(-5, S.Left), TPair<double, double>(5, S.Right)})
				if (const auto H = Grid.Sample(Place.X, Place.Y + Side.Key); H.IsOk() && FMath::IsFinite(Side.Value))
				{
					++Compared;
					Worst = FMath::Max(Worst, FMath::Abs(H.Value() - Side.Value));
					Low = FMath::Min(Low, Side.Value);
					High = FMath::Max(High, Side.Value);
				}
		}
	}
	TestTrue(FString::Printf(TEXT("%d heights as in the tiles, largest difference %.6f m, hills of %.2f m"), Compared, Worst, High - Low), Compared >= 1500 && Worst < 1e-6 && High - Low > 4);

	// Heights from the terrain: only a preview, inside the limits that were entered, and applied in one step.
	{
		FText Error;
		auto& S = Settings.S;
		S.SuggestGradePerMille = S.SuggestRadiusMeters = 0;
		TestFalse(TEXT("No suggestion without limits"), P.Suggest(Error));
		TestFalse(TEXT("The reason is given"), Error.IsEmpty());
		Preview().Cancel();
		P.Update();
		S.SuggestGradePerMille = 60;
		S.SuggestRadiusMeters = 300;
		S.SuggestAboveMeters = .4;
		for (const int32 End : {0, 1}) // the ends stay, so they have to be near the terrain
		{
			P.Select(FRailwayHeightProfile::EPoints::Heights, {End ? int32(P.Desc().Profile.size()) - 1 : 0});
			TestTrue(TEXT("Height of an end"), P.SetValue(P.ToShown(P.Terrain().At(End ? P.Length() : 0).Get(0) + .4), Error));
		}
		P.Select(FRailwayHeightProfile::EPoints::Heights, {});
		const int32 Steps = UndoSteps();
		TestTrue(TEXT("Suggestion: ") + Error.ToString(), P.Suggest(Error));
		TestTrue(TEXT("Only a preview"), Preview().IsActive() && Dump() == Files && UndoSteps() == Steps);
		double Steepest = 0, Sum = 0;
		for (const auto& I : P.Infos()) Steepest = FMath::Max3(Steepest, FMath::Abs(I.GradeBefore), FMath::Abs(I.GradeAfter));
		for (const auto& T : P.Terrain().Samples()) Sum += FMath::Square(P.ElevationAt(T.Station) - T.Centre - .4);
		TestTrue(FString::Printf(TEXT("Steepest suggested gradient %.4f per mille"), Steepest * 1000), Steepest <= .06);
		TestTrue(FString::Printf(TEXT("Mean deviation from the terrain %.3f m"), FMath::Sqrt(Sum / P.Terrain().Samples().Num())), Sum / P.Terrain().Samples().Num() < FMath::Square(.6));
		TestTrue(TEXT("Apply: ") + Error.ToString(), Preview().Apply(Error) && UndoSteps() == Steps + 1);
		TestTrue(TEXT("Undo"), Undo() && Dump() == Files);
		S.SuggestGradePerMille = S.SuggestRadiusMeters = 0;
		P.Update();
	}

	// Across the edge of the data: a gap, and no height is made up. The track itself is there.
	{
		FHand Hand{*this};
		Settings.S.StartDirectionDegrees = 0;
		Settings.S.Geometry = ERailwayLayGeometry::Straight;
		Hand.Click(0, 60);
		Hand.Click(0, -170); // the data end at -120
		Hand.Lay.Finish();
		if (Editing().Tracks().Num() < 2) return false;
	}
	const FName Across = Editing().Tracks().Last().Id == Id ? Editing().Tracks()[0].Id : Editing().Tracks().Last().Id;
	URailwayEditorSubsystem::Get()->Refresh();
	URailwayEditorSubsystem::Get()->Select({All(Across)});
	P.Update();
	ReadAll(P);
	TestTrue(TEXT("Profile shows the other track"), P.Track() == Across);
	int32 Gaps = 0;
	for (const auto& S : P.Terrain().Samples()) Gaps += !FMath::IsFinite(S.Centre);
	AddInfo(FString::Printf(TEXT("%d of %d places without data, %.1f m"), Gaps, P.Terrain().Samples().Num(), P.Terrain().Missing()));
	TestTrue(TEXT("The gap is where the data end"), FMath::Abs(P.Terrain().Missing() - 50) < 8 && !P.Terrain().At(225) && P.Terrain().At(100));
	TestTrue(TEXT("The track goes on"), FMath::IsFinite(P.ElevationAt(P.Length())));
	{
		FText Error;
		Settings.S.SuggestGradePerMille = 60;
		Settings.S.SuggestRadiusMeters = 300;
		TestFalse(TEXT("No suggestion across a gap"), P.Suggest(Error));
		TestTrue(TEXT("The place of the gap is named: ") + Error.ToString(), Error.ToString().Contains(TEXT("no elevation data at")));
		Preview().Cancel();
		Settings.S.SuggestGradePerMille = Settings.S.SuggestRadiusMeters = 0;
	}
	Same(*this, TEXT("Reading the terrain writes no content"), Clean, Content());
	Preview().Cancel();
	Made.Clean(*this, Before);
	return true;
}
#endif
