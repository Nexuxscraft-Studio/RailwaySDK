#include "RailwayTrackProperties.h"
#include "Algo/BinarySearch.h"
#include "Framework/Notifications/NotificationManager.h"
#include "GeoUnreal/RailwayRouteAnchor.h"
#include "RailwayDefinitions.h"
#include "RailwayEditorSubsystem.h"
#include "RailwayTrackDraft.h"
#include "RailwayTrackLaying.h"
#include "RailwayTrackRange.h"
#include "RailwayTrackSettings.h"
#include "RailwayTrackText.h"
#include "RailwayVisualDefinitions.h"
#include "SceneManagement.h"
#include "Widgets/Notifications/SNotificationList.h"

#define LOCTEXT_NAMESPACE "RailwayEditor"

using namespace Railway::Track;

namespace
{
// Different brightness as well as different hue, for people who do not see all colours.
const FLinearColor ValidColor(0.05f, 1.f, 0.15f), WarningColor(1.f, 0.85f, 0.f), InvalidColor(1.f, 0.03f, 0.02f), SelectedColor(0.05f, 0.35f, 1.f), SnapColor(1.f, 1.f, 1.f), RangeColor(0.f, 0.9f, 1.f);

FRailwaySelectionItem SegmentItem(const FRailwayTrackView& View, int32 Element)
{
	return {RailwaySelection::Segment, View.Data.HorizontalElements[Element].ElementId.ToString()};
}

void DrawPath(FPrimitiveDrawInterface& PDI, const FTransform& World, const TArray<FVector>& Points, const FLinearColor& Color, float Thickness, double Up = 0)
{
	const FVector Lift(0, 0, Up);
	for (int32 I = 1; I < Points.Num(); ++I)
		PDI.DrawLine(World.TransformPosition(Points[I - 1] * 100 + Lift), World.TransformPosition(Points[I] * 100 + Lift), Color, SDPG_Foreground, Thickness, 0, true);
}

/** Direction arrow at the end of a line. */
void DrawArrow(FPrimitiveDrawInterface& PDI, const FTransform& World, const FVector& Tip, const FVector& Forward, const FLinearColor& Color)
{
	const FVector Side = FVector::CrossProduct(FVector::UpVector, Forward).GetSafeNormal();
	for (const double S : {-1., 1.})
		PDI.DrawLine(World.TransformPosition(Tip * 100), World.TransformPosition((Tip - Forward * 1.6 + Side * S * 0.9) * 100), Color, SDPG_Foreground, 4, 0, true);
}
}

bool RailwayTrackSelection::IsTrackItem(const FRailwaySelectionItem& Item)
{
	return Item.Kind == RailwaySelection::Track || Item.Kind == RailwaySelection::Section || Item.Kind == RailwaySelection::Segment;
}

FRailwaySelectionItem RailwayTrackSelection::ItemAt(const FRailwayTrackView& View, int32 Element, ERailwaySelectUnit Unit)
{
	if (Unit == ERailwaySelectUnit::Track) return {RailwaySelection::Track, View.Id.ToString()};
	if (Unit == ERailwaySelectUnit::Section)
		if (const auto* Stored = View.Stored())
			for (const auto& Section : Stored->Sections)
				if (Stored->FindElement(Section.FirstElement) <= Element && Stored->FindElement(Section.LastElement) >= Element)
					return {RailwaySelection::Section, Section.SectionId.ToString()};
	return SegmentItem(View, Element);
}

TArray<FRailwaySelectionItem> RailwayTrackSelection::Click(const TArray<FRailwaySelectionItem>& Selected, const TOptional<FRailwayTrackHit>& Hit, ERailwaySelectUnit Unit, bool bToggle, bool bRange, FRailwayTrackHit& Anchor)
{
	auto& Editing = *URailwayTrackEditing::Get();
	if (!Hit) return bToggle || bRange ? Selected : TArray<FRailwaySelectionItem>();
	const auto* View = Editing.Find(Hit->Track);
	const auto Item = ItemAt(*View, Hit->Element, Unit);
	// Items of other kinds, such as the route itself, do not mix with track.
	TArray<FRailwaySelectionItem> Result = Selected.FilterByPredicate(&IsTrackItem);
	if (bRange && Anchor.Track == Hit->Track && View->Data.HorizontalElements.IsValidIndex(Anchor.Element))
	{
		if (!bToggle) Result.Reset();
		for (int32 I = FMath::Min(Anchor.Element, Hit->Element); I <= FMath::Max(Anchor.Element, Hit->Element); ++I) Result.AddUnique(ItemAt(*View, I, Unit));
		return Result; // the anchor stays, so that the range can be corrected
	}
	Anchor = *Hit;
	if (bToggle || bRange)
	{
		if (!bToggle || !Result.Remove(Item)) Result.AddUnique(Item);
		return Result;
	}
	return {Item};
}

FRailwayTrackHit RailwayTrackSelection::AnchorOf(const TArray<FRailwaySelectionItem>& Selected)
{
	int32 First = 0, Last = 0;
	const auto* View = !Selected.IsEmpty() && IsTrackItem(Selected.Last()) ? URailwayTrackEditing::Get()->FindOwner(Selected.Last(), First, Last) : nullptr;
	return View ? FRailwayTrackHit{View->Id, First} : FRailwayTrackHit();
}

TArray<FRailwaySelectionItem> RailwayTrackSelection::InRectangle(const FBox2D& Screen, const TFunction<bool(const FVector&, FVector2D&)>& Project, ERailwaySelectUnit Unit)
{
	TArray<FRailwaySelectionItem> Result;
	TSet<FRailwaySelectionItem> Known;
	auto& Editing = *URailwayTrackEditing::Get();
	const auto World = Editing.RouteToWorld();
	if (!World) return Result;
	for (const auto& View : Editing.Tracks())
	{
		if (!View.Track) continue;
		for (int32 Element = 0; Element < View.Data.HorizontalElements.Num(); ++Element)
		{
			// Pieces are short, so that a straight that runs past the camera is found by its visible part.
			const FVector2D Range = View.Range(Element, Element);
			const int32 Pieces = FMath::Clamp(FMath::CeilToInt32((Range.Y - Range.X) / 10), 1, 1000);
			FVector2D Before, Place;
			bool bBefore = false, bFound = false;
			for (int32 I = 0; I <= Pieces && !bFound; ++I)
			{
				const auto P = View.Track->EvaluateReferencePosition(FStation(FMath::Lerp(Range.X, Range.Y, double(I) / Pieces))).Value;
				const bool bNow = Project(World->TransformPosition(FVector(P.X, P.Y, P.Z) * 100), Place);
				bFound = bNow && (bBefore ? FMath::LineBoxIntersection(FBox(FVector(Screen.Min, -1), FVector(Screen.Max, 1)), FVector(Before, 0), FVector(Place, 0), FVector(Place - Before, 0)) : Screen.IsInside(Place));
				Before = Place;
				bBefore = bNow;
			}
			if (!bFound) continue;
			const auto Item = ItemAt(View, Element, Unit);
			bool bKnown = false;
			Known.Add(Item, &bKnown);
			if (!bKnown) Result.Add(Item);
		}
	}
	return Result;
}

TArray<FName> RailwayTrackSelection::Tracks(const TArray<FRailwaySelectionItem>& Items)
{
	TArray<FName> Ids;
	for (const auto& Item : Items)
	{
		int32 First = 0, Last = 0;
		if (const auto* View = IsTrackItem(Item) ? URailwayTrackEditing::Get()->FindOwner(Item, First, Last) : nullptr) Ids.AddUnique(View->Id);
	}
	return Ids;
}

namespace
{
/** Calls Use with the points of each selected item, route-local. */
void ForPoints(const TArray<FRailwaySelectionItem>& Items, TFunctionRef<void(const TArray<FVector>&)> Use)
{
	auto& Editing = *URailwayTrackEditing::Get();
	for (const auto& Item : Items)
	{
		int32 First = 0, Last = 0;
		const auto* View = RailwayTrackSelection::IsTrackItem(Item) ? Editing.FindOwner(Item, First, Last) : nullptr;
		if (!View || !View->Track) continue;
		const FVector2D Range = View->Range(First, Last);
		TArray<FVector> Points;
		const auto At = [&](double S) { const auto P = View->Track->EvaluateReferencePosition(FStation(S)).Value; Points.Emplace(P.X, P.Y, P.Z); };
		At(Range.X);
		for (int32 I = Algo::UpperBound(View->Stations, Range.X + 1e-3); I < View->Points.Num() && View->Stations[I] < Range.Y - 1e-3; ++I) Points.Add(View->Points[I]);
		At(Range.Y);
		Use(Points);
	}
}
}

FBox RailwayTrackSelection::Bounds(const TArray<FRailwaySelectionItem>& Items)
{
	FBox Box(ForceInit);
	if (const auto World = URailwayTrackEditing::Get()->RouteToWorld())
		ForPoints(Items, [&](const TArray<FVector>& Points) { for (const FVector& P : Points) Box += World->TransformPosition(P * 100); });
	return Box;
}

void RailwayTrackSelection::DrawSelected(FPrimitiveDrawInterface& PDI, const TArray<FRailwaySelectionItem>& Items)
{
	const auto World = URailwayTrackEditing::Get()->RouteToWorld();
	if (!World) return;
	// Drawn in every frame, collected only after a change.
	static TArray<TArray<FVector>> Paths;
	static uint32 Version = 0;
	if (const uint32 Now = URailwayTrackEditing::Get()->GetVersion(); Now != Version)
	{
		Version = Now;
		Paths.Reset();
		ForPoints(Items, [](const TArray<FVector>& Points) { Paths.Add(Points); });
	}
	for (const auto& Points : Paths)
	{
		DrawPath(PDI, *World, Points, SelectedColor, 7, 8);
		for (const FVector& End : {Points[0], Points.Last()}) PDI.DrawPoint(World->TransformPosition(End * 100 + FVector(0, 0, 8)), SelectedColor, 12, SDPG_Foreground);
	}
}

void RailwayTrackSelection::DrawPreview(FPrimitiveDrawInterface& PDI, const FRailwayTrackLaying& Laying)
{
	const auto World = URailwayTrackEditing::Get()->RouteToWorld();
	const auto& Now = Laying.Preview();
	if (!World || !Now.bShown) return;
	const FLinearColor Color = !Now.bValid ? InvalidColor : Now.HasWarnings() ? WarningColor : ValidColor;
	for (const auto& Curve : Now.Curves)
	{
		DrawPath(PDI, *World, Curve.Left, Color, 4, 3);
		DrawPath(PDI, *World, Curve.Right, Color, 4, 3);
		DrawPath(PDI, *World, Curve.Centre, Color, 1, 3);
		const int32 N = Curve.Centre.Num();
		if (N > 1) DrawArrow(PDI, *World, Curve.Centre[N - 1], (Curve.Centre[N - 1] - Curve.Centre[N - 2]).GetSafeNormal(), Color);
	}
	if (Now.Curves.IsEmpty() && Laying.IsActive()) PDI.DrawLine(World->TransformPosition(Now.From * 100), World->TransformPosition(Now.To * 100), Color, SDPG_Foreground, 2, 0, true);
	PDI.DrawPoint(World->TransformPosition(Now.From * 100), Color, 14, SDPG_Foreground);
	for (const auto& Part : Now.Parts)
		if (!Part.Elements.empty()) PDI.DrawPoint(World->TransformPosition(FVector(Part.End.Position.X, Part.End.Position.Y, Part.Profile.empty() ? Part.Start.Elevation : Part.End.Elevation) * 100), Color, 14, SDPG_Foreground);
	if (Now.Snap)
		if (const auto* View = URailwayTrackEditing::Get()->Find(Now.Snap->Track); View && View->Track)
		{
			const auto End = View->EndAt(Now.Snap->End);
			DrawCircle(&PDI, World->TransformPosition(FVector(End.Position.X, End.Position.Y, End.Elevation) * 100), FVector::ForwardVector, FVector::RightVector, SnapColor, 150, 32, SDPG_Foreground, 4, 0, true);
		}
}

void RailwayTrackSelection::DrawDraft(FPrimitiveDrawInterface& PDI)
{
	auto& Draft = FRailwayTrackDraft::Get();
	auto& Editing = *URailwayTrackEditing::Get();
	const auto World = Editing.RouteToWorld();
	if (!World) return;
	const FLinearColor Color = Draft.IsWrong() ? InvalidColor : Draft.Has(ERailwayIssueSeverity::Warning) ? WarningColor : ValidColor;
	for (const auto& T : Draft.Changed())
	{
		DrawPath(PDI, *World, T.Left, Color, 4, 6);
		DrawPath(PDI, *World, T.Right, Color, 4, 6);
		DrawPath(PDI, *World, T.Centre, Color, 1, 6);
		if (const int32 N = T.Centre.Num(); N > 1) DrawArrow(PDI, *World, T.Centre[N - 1], (T.Centre[N - 1] - T.Centre[N - 2]).GetSafeNormal(), Color);
	}
	const auto DrawPlace = [&](const TOptional<FRailwayTrackPlace>& Place, const FLinearColor& Tint, float Thickness)
	{
		if (!Place) return;
		const auto* T = Draft.Find(Place->Track);
		const auto* View = Editing.Find(Place->Track);
		const auto* Track = T ? T->Track.get() : View ? View->Track.get() : nullptr;
		if (!Track) return;
		const auto F = Track->EvaluateTrackFrame(FStation(FMath::Clamp(Place->Station, 0., Track->GetHorizontalLength()))).Value;
		const FVector P = FVector(F.ReferencePoint.X, F.ReferencePoint.Y, F.ReferencePoint.Z) * 100, R = FVector(F.Basis.R.X, F.Basis.R.Y, F.Basis.R.Z) * 150;
		PDI.DrawLine(World->TransformPosition(P - R), World->TransformPosition(P + R), Tint, SDPG_Foreground, Thickness, 0, true);
		PDI.DrawLine(World->TransformPosition(P), World->TransformPosition(P + FVector(0, 0, 250)), Tint, SDPG_Foreground, Thickness, 0, true);
	};
	if (const auto Range = FRailwayTrackRange::Get().Now())
	{
		// On the saved track, because a construction is written to it.
		const auto* View = Editing.Find(Range->Track);
		TArray<FVector> Points;
		const auto At = [&](double S) { const auto P = View->Track->EvaluateReferencePosition(FStation(S)).Value; Points.Emplace(P.X, P.Y, P.Z); };
		if (View && View->Track)
		{
			At(Range->From);
			for (int32 I = Algo::UpperBound(View->Stations, Range->From + 1e-3); I < View->Points.Num() && View->Stations[I] < Range->To - 1e-3; ++I) Points.Add(View->Points[I]);
			At(Range->To);
			DrawPath(PDI, *World, Points, RangeColor, 3, 14);
			DrawPlace(FRailwayTrackPlace{Range->Track, Draft.ToShown(Range->Track, Range->From)}, RangeColor, 3);
			DrawPlace(FRailwayTrackPlace{Range->Track, Draft.ToShown(Range->Track, Range->To)}, RangeColor, 3);
		}
	}
	DrawPlace(Draft.Marked(), SnapColor, 4);
	DrawPlace(Draft.Hover(), WarningColor, 2);
}

void RailwayTrackSelection::Tell(const FText& Text, bool bError)
{
	if (Text.IsEmpty() || !FSlateApplication::IsInitialized()) return;
	FNotificationInfo Info(Text);
	Info.ExpireDuration = 6;
	if (const auto Item = FSlateNotificationManager::Get().AddNotification(Info)) Item->SetCompletionState(bError ? SNotificationItem::CS_Fail : SNotificationItem::CS_Success);
}

namespace
{
/** Angle between the X axis of the route and the north of the map grid. */
double GridNorth()
{
	const auto* Context = URailwayEditorSubsystem::Get()->Context();
	return Context && Context->Geo.IsValid() ? Context->Geo->HeadingRadians : 0;
}
std::vector<FProfilePointDesc> ToPoints(const FRailwayAlignmentData& Data)
{
	std::vector<FProfilePointDesc> Points;
	for (const auto& P : Data.ProfilePoints) Points.push_back({P.StationMeters, P.ElevationMeters, P.VerticalCurveLengthMeters});
	return Points;
}
}

bool URailwayTrackProperties::Read(const FRailwaySelectionItem& InItem)
{
	auto& Editing = *URailwayTrackEditing::Get();
	int32 First = 0, Last = 0;
	const auto* View = Editing.FindOwner(InItem, First, Last);
	const auto* Stored = View ? View->Stored() : nullptr;
	if (!Stored) return false;
	Item = InItem;
	Id = InItem.Id;
	Track = Stored->DisplayName;
	Visual = Stored->Visual;
	// A change that is not applied yet is shown as well.
	const auto* Changed = FRailwayTrackDraft::Get().Find(View->Id);
	const FRailwayAlignmentData& Data = Changed ? Changed->Data : Stored->Data;
	const auto Geometry = Changed ? Changed->Track : View->Track;
	GaugeMillimeters = Data.GaugeMeters * 1000;
	Segments = Last - First + 1;
	bHasName = InItem.Kind != RailwaySelection::Segment;
	bSegment = !bHasName && Geometry;
	bTrack = InItem.Kind == RailwaySelection::Track && Geometry;
	bValid = Geometry != nullptr;
	bArc = bSegment && Data.HorizontalElements[First].Type == ERailwayHorizontalElementType::Arc;
	bTransition = bSegment && Data.HorizontalElements[First].Type == ERailwayHorizontalElementType::Clothoid;
	Name = {};
	if (InItem.Kind == RailwaySelection::Track)
	{
		Name = Stored->DisplayName;
		Kind = LOCTEXT("KindTrack", "Track");
	}
	else if (InItem.Kind == RailwaySelection::Section)
	{
		Kind = LOCTEXT("KindSection", "Section");
		for (const auto& Section : Stored->Sections)
			if (Section.SectionId.ToString() == InItem.Id) Name = Section.DisplayName;
	}
	else
	{
		const auto Type = Data.HorizontalElements[First].Type;
		Kind = Type == ERailwayHorizontalElementType::Straight ? LOCTEXT("KindStraight", "Straight") : Type == ERailwayHorizontalElementType::Arc ? LOCTEXT("KindCurve", "Curve") : LOCTEXT("KindTransition", "Transition");
	}
	const auto Connection = [&](ERailwayTrackEnd End)
	{
		if (const auto* C = Editing.ConnectionAt({View->Id, End}))
		{
			const auto* Other = Editing.Find(C->TrackA == View->Id && C->EndA == End ? C->TrackB : C->TrackA);
			return Other && Other->Stored() ? Other->Stored()->DisplayName : LOCTEXT("MissingTrack", "missing track");
		}
		return LOCTEXT("NotConnected", "not connected");
	};
	StartConnection = Connection(ERailwayTrackEnd::Start);
	EndConnection = Connection(ERailwayTrackEnd::End);
	if (!Geometry) return true;
	const auto Begin = Geometry->GetElement(First).Value, Finish = Geometry->GetElement(Last).Value;
	const FVector2D Range(Begin.StartStation.Value, FMath::Min(Finish.StartStation.Value + Finish.Length, Geometry->GetHorizontalLength()));
	const auto Round = [](double Value, double Step) { return FMath::GridSnap(Value, Step); }; // equal values stay equal in a multiple selection
	LengthMeters = Round(Range.Y - Range.X, 1e-4);
	const auto At = [&](double S, ETrackSide Side, double& Height, double& OutGradient, double& OutCant)
	{
		const auto F = Geometry->EvaluateTrackFrame(FStation(S), Side).Value;
		Height = Round(Editing.ToAbsolute(FVector(F.ReferencePoint.X, F.ReferencePoint.Y, F.ReferencePoint.Z)).Get(F.ReferencePoint.Z), 1e-4);
		OutGradient = Round(F.Grade * 1000, 1e-4);
		OutCant = Round(F.Cant.Height * 1000, 1e-3);
	};
	At(Range.X, ETrackSide::After, StartElevation, StartGradient, StartCantMillimeters);
	At(Range.Y, ETrackSide::Before, EndElevation, EndGradient, EndCantMillimeters);
	Gradient = Round(Geometry->EvaluateTrackFrame(FStation((Range.X + Range.Y) / 2)).Value.Grade * 1000, 1e-4);
	double Largest = 0;
	for (int32 I = First; I <= Last; ++I)
		Largest = FMath::Max3(Largest, FMath::Abs(Data.HorizontalElements[I].StartCurvaturePerMeter), FMath::Abs(Data.HorizontalElements[I].EndCurvaturePerMeter));
	Radius = Largest > 0 ? FText::Format(INVTEXT("{0} m"), RailwayTrackText::Number(1 / Largest, 2)) : LOCTEXT("StraightRadius", "straight");
	const auto& FirstElement = Data.HorizontalElements[First];
	StartCurvaturePerMeter = Round(FirstElement.StartCurvaturePerMeter, 1e-9);
	EndCurvaturePerMeter = Round(FirstElement.EndCurvaturePerMeter, 1e-9);
	ExactCurvature = FirstElement.StartCurvaturePerMeter;
	CurvaturePerMeter = StartCurvaturePerMeter;
	RadiusMeters = bArc ? Round(1 / FMath::Abs(ExactCurvature), 1e-4) : 0;
	Side = ExactCurvature < 0 ? ERailwayCurveSide::Left : ERailwayCurveSide::Right;
	ArcAngleDegrees = bArc ? Round(FMath::RadiansToDegrees(FMath::Abs(ExactCurvature) * FirstElement.LengthMeters), 1e-5) : 0;
	StartDirectionDegrees = Round(FMath::Fmod(FMath::RadiansToDegrees(Data.StartHeadingRadians + GridNorth()) + 720, 360), 1e-5);
	double Tightest = TNumericLimits<double>::Max();
	const auto Points = Railway::Edit::Describe(ToPoints(Data));
	for (size_t I = 1; I + 1 < Points.size(); ++I)
		if (Points[I].Radius > 0 && Points[I].End > Range.X + 1e-6 && Points[I].Begin < Range.Y - 1e-6) Tightest = FMath::Min(Tightest, Points[I].Radius);
	VerticalRadius = Tightest < TNumericLimits<double>::Max() ? FText::Format(LOCTEXT("MetresValue", "{0} m"), RailwayTrackText::Number(Tightest, 1)) : LOCTEXT("NoVerticalCurve", "no vertical curve");
	CantMillimeters = 0;
	for (const auto& Point : Data.CantPoints)
		if (Point.StationMeters >= Range.X - 1e-6 && Point.StationMeters <= Range.Y + 1e-6) CantMillimeters = FMath::Max(CantMillimeters, Round(FMath::Abs(Point.CantMeters) * 1000, 1e-3));
	return true;
}

TFunction<Railway::Edit::FChanged(const FTrackAlignmentDesc&)> URailwayTrackProperties::ChangeFor(FName Member, FName& OutTrack) const
{
	using namespace Railway::Edit;
	auto& Editing = *URailwayTrackEditing::Get();
	int32 First = 0, Last = 0;
	const auto* View = Editing.FindOwner(Item, First, Last);
	if (!View || !View->Track) return {};
	OutTrack = View->Id;
	const auto Is = [Member](FName Name) { return Member == Name; };
	const auto Rules = FRailwayTrackDraft::Rules();
	const double Vertical = URailwayTrackSettings::Get().NewVerticalCurveMeters;
	const auto Element = [First, Rules](TFunction<void(FElementChange&)> Set)
	{
		return [=](const FTrackAlignmentDesc& D) { FElementChange C{size_t(First)}; Set(C); return ChangeElement(D, C, Rules); };
	};
#define MEMBER(Name) GET_MEMBER_NAME_CHECKED(URailwayTrackProperties, Name)
	if (Is(MEMBER(LengthMeters))) return Element([L = LengthMeters](auto& C) { C.Length = L; });
	const double Sign = Side == ERailwayCurveSide::Left ? -1 : 1;
	if (Is(MEMBER(RadiusMeters)) || Is(MEMBER(Side)))
	{
		// The curvature is not read back from the rounded radius if only the side changes.
		const double K = Is(MEMBER(Side)) ? FMath::Abs(ExactCurvature) : 1 / RadiusMeters;
		return Element([K = K * Sign, bPositive = RadiusMeters > 0](auto& C) { C.StartCurvature = bPositive ? K : NAN; });
	}
	if (Is(MEMBER(CurvaturePerMeter))) return Element([K = CurvaturePerMeter](auto& C) { C.StartCurvature = K; });
	if (Is(MEMBER(ArcAngleDegrees))) return Element([L = FMath::DegreesToRadians(ArcAngleDegrees) / FMath::Abs(ExactCurvature)](auto& C) { C.Length = L; });
	if (Is(MEMBER(StartCurvaturePerMeter))) return Element([K = StartCurvaturePerMeter](auto& C) { C.StartCurvature = K; });
	if (Is(MEMBER(EndCurvaturePerMeter))) return Element([K = EndCurvaturePerMeter](auto& C) { C.EndCurvature = K; });
	if (Is(MEMBER(StartDirectionDegrees))) return [H = FMath::DegreesToRadians(StartDirectionDegrees) - GridNorth()](const FTrackAlignmentDesc& D) { FTrackMove M; M.Heading = H; return MoveTrack(D, M); };

	const bool bStart = Is(MEMBER(StartElevation)) || Is(MEMBER(StartCantMillimeters));
	const auto Station = [bStart, First, Last](const FTrackAlignmentDesc& D) { return ElementBorders(D)[bStart ? First : Last + 1]; };
	if (Is(MEMBER(StartElevation)) || Is(MEMBER(EndElevation)))
	{
		const auto Place = View->Track->EvaluateReferencePosition(FStation(bStart ? View->Range(First, Last).X : View->Range(First, Last).Y)).Value;
		const double Offset = Editing.ToAbsolute(FVector(Place.X, Place.Y, Place.Z)).Get(Place.Z) - Place.Z;
		return [=, Z = (bStart ? StartElevation : EndElevation) - Offset](const FTrackAlignmentDesc& D) { return SetHeightAt(D, Station(D), Z, Vertical, Rules.Heights); };
	}
	if (Is(MEMBER(Gradient)))
		return [=, G = Gradient / 1000](const FTrackAlignmentDesc& D) { const auto At = ElementBorders(D); return SetGradeBetween(D, At[First], At[Last + 1], G, Vertical, Rules.Heights); };
	if (Is(MEMBER(StartCantMillimeters)) || Is(MEMBER(EndCantMillimeters)))
		return [=, H = (bStart ? StartCantMillimeters : EndCantMillimeters) / 1000](const FTrackAlignmentDesc& D)
		{
			const double S = Station(D);
			for (size_t I = 0; I < D.Cant.size(); ++I)
				if (FMath::Abs(D.Cant[I].Station - S) < 1e-6) return MoveCantPoint(D, I, {}, H);
			return InsertCantPoint(D, S, H);
		};
#undef MEMBER
	return {};
}

bool URailwayTrackProperties::bInUse = false;

void URailwayTrackProperties::PreEditChange(FProperty* Property)
{
	URailwayTrackEditing::Get()->Tracks(); // news arrive before the new values are set, not between them
	Super::PreEditChange(Property);
}

void URailwayTrackProperties::PostEditChangeProperty(FPropertyChangedEvent& Event)
{
	TGuardValue Guard(bInUse, true);
	Super::PostEditChangeProperty(Event);
	if (Event.ChangeType == EPropertyChangeType::Interactive) return;
	auto& Editing = *URailwayTrackEditing::Get();
	const FName Member = Event.GetMemberPropertyName();
	FText Error;
	int32 First = 0, Last = 0;
	const auto* View = Editing.FindOwner(Item, First, Last);
	if (!View) return;
	// Several selected objects get one event each; the last one changes all of them together, or none.
	const auto Edited = [this](const FPropertyChangedEvent& Of)
	{
		TArray<URailwayTrackProperties*> All;
		for (int32 I = 0; I < Of.GetNumObjectsBeingEdited(); ++I)
			if (auto* Other = Cast<URailwayTrackProperties>(const_cast<UObject*>(Of.GetObjectBeingEdited(I)))) All.AddUnique(Other);
		if (All.Num() < 2) All = {this};
		return All;
	};
	if (Member == GET_MEMBER_NAME_CHECKED(URailwayTrackProperties, Name)) Editing.SetName(Item, Name, Error);
	else if (Member == GET_MEMBER_NAME_CHECKED(URailwayTrackProperties, Visual))
	{
		const auto All = Edited(Event);
		if (All.Last() != this) return;
		TArray<FName> Ids;
		for (const auto* Other : All)
			if (const auto* Of = Editing.FindOwner(Other->Item, First, Last); Of && Of->Stored()->Visual != Visual) Ids.AddUnique(Of->Id);
		if (!Ids.IsEmpty() && !Editing.SetVisual(Ids, Visual, Error)) RailwayTrackSelection::Tell(Error);
		for (auto* Other : All) Other->Read(FRailwaySelectionItem(Other->Item));
		return;
	}
	else if (FName Of; ChangeFor(Member, Of))
	{
		const auto All = Edited(Event);
		if (All.Last() != this) return;
		// A number field also reports a value when it is only left. What is shown is rounded, so writing it back would change the track.
		const auto IsShown = [&Event](const URailwayTrackProperties* Edited)
		{
			const auto* Number = CastField<FDoubleProperty>(Event.MemberProperty);
			auto* Shown = Number ? NewObject<URailwayTrackProperties>() : nullptr;
			return Shown && Shown->Read(Edited->Item) && FMath::Abs(Number->GetPropertyValue_InContainer(Edited) - Number->GetPropertyValue_InContainer(Shown)) < 1e-10;
		};
		TArray<TPair<FName, FRailwayTrackDraft::FChange>> Changes;
		for (const auto* Other : All)
			if (IsShown(Other)) continue;
			else if (auto Change = Other->ChangeFor(Member, Of)) Changes.Emplace(Of, MoveTemp(Change));
		const bool bDone = Changes.IsEmpty() || FRailwayTrackDraft::Get().Change(Changes, Error);
		if (!bDone) RailwayTrackSelection::Tell(Error);
		for (auto* Other : All) Other->Read(FRailwaySelectionItem(Other->Item)); // shows the values that count now
		return;
	}
	if (Error.IsEmpty()) return;
	RailwayTrackSelection::Tell(Error);
	Read(FRailwaySelectionItem(Item)); // the refused value disappears again
}

#undef LOCTEXT_NAMESPACE
