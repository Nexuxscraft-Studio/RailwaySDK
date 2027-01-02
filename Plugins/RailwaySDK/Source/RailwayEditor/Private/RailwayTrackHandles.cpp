#include "RailwayTrackHandles.h"
#include "RailwayTrackProperties.h"
#include "RailwayTrackSettings.h"
#include "RailwayTrackText.h"

#define LOCTEXT_NAMESPACE "RailwayEditor"

using namespace Railway::Track;
using namespace Railway::Edit;
using ETrackHandleKind = FRailwayTrackHandle::EKind;

TArray<FRailwayTrackHandle> RailwayTrackHandles::Of(const TArray<FRailwaySelectionItem>& Selection)
{
	TArray<FRailwayTrackHandle> Result;
	int32 First = 0, Last = 0;
	const auto* View = Selection.Num() == 1 && RailwayTrackSelection::IsTrackItem(Selection[0]) ? URailwayTrackEditing::Get()->FindOwner(Selection[0], First, Last) : nullptr;
	if (!View || !View->Track) return Result;
	const auto* Changed = FRailwayTrackDraft::Get().Find(View->Id);
	const auto& Track = Changed ? *Changed->Track : *View->Track;
	const auto Add = [&](ETrackHandleKind Kind, double Station)
	{
		const auto P = Track.EvaluateReferencePosition(FStation(FMath::Clamp(Station, 0., Track.GetHorizontalLength()))).Value;
		Result.Add({Kind, View->Id, First, Last, FVector(P.X, P.Y, P.Z)});
	};
	const auto A = Track.GetElement(First).Value, B = Track.GetElement(Last).Value;
	const double From = A.StartStation.Value, To = B.StartStation.Value + B.Length;
	Add(ETrackHandleKind::StartHeight, From);
	Add(ETrackHandleKind::EndHeight, To);
	if (Selection[0].Kind == RailwaySelection::Track) Add(ETrackHandleKind::Move, 0);
	if (Selection[0].Kind != RailwaySelection::Segment) return Result;
	Add(ETrackHandleKind::Start, From);
	Add(ETrackHandleKind::End, To);
	if (A.Type == EHorizontalElementType::Arc) Add(ETrackHandleKind::Radius, (From + To) / 2);
	return Result;
}

FVector RailwayTrackHandles::ShownAt(const FRailwayTrackHandle& Handle, double ViewDistance)
{
	return Handle.IsHeight() ? Handle.Place + FVector(0, 0, FMath::Clamp(ViewDistance * 0.08, 1., 200.)) : Handle.Place;
}

FText RailwayTrackHandles::Name(ETrackHandleKind Kind)
{
	switch (Kind)
	{
	case ETrackHandleKind::Start: return LOCTEXT("HandleStart", "Drag: length, the end stays");
	case ETrackHandleKind::End: return LOCTEXT("HandleEnd", "Drag: length, the start stays");
	case ETrackHandleKind::Radius: return LOCTEXT("HandleRadius", "Drag: radius");
	case ETrackHandleKind::StartHeight: return LOCTEXT("HandleStartHeight", "Drag: height at the start");
	case ETrackHandleKind::EndHeight: return LOCTEXT("HandleEndHeight", "Drag: height at the end");
	default: return LOCTEXT("HandleMove", "Drag: move the whole track");
	}
}

FText RailwayTrackHandles::Value(const FRailwayTrackHandle& H)
{
	const auto* T = FRailwayTrackDraft::Get().Find(H.Track);
	if (!T || H.Kind == ETrackHandleKind::Move || !T->Base.HorizontalElements.IsValidIndex(H.Last) || size_t(H.Last) >= T->Desc.Horizontal.size()) return {};
	using RailwayTrackText::Number;
	if (H.IsHeight())
	{
		auto& Editing = *URailwayTrackEditing::Get();
		const double Offset = Editing.ToAbsolute(H.Place).Get(H.Place.Z) - H.Place.Z;
		const auto Height = [&](const FTrackAlignment& Track)
		{
			const auto E = Track.GetElement(H.Kind == ETrackHandleKind::StartHeight ? H.First : H.Last).Value;
			return Number(Track.EvaluateElevation(FStation(FMath::Min(E.StartStation.Value + (H.Kind == ETrackHandleKind::StartHeight ? 0 : E.Length), Track.GetHorizontalLength()))).Value + Offset, 2);
		};
		return FText::Format(LOCTEXT("ValueHeight", "Height: {0} to {1} m"), Height(*T->Before), Height(*T->Track));
	}
	const auto& Old = T->Base.HorizontalElements[H.First];
	const auto& New = T->Desc.Horizontal[H.First];
	if (H.Kind == ETrackHandleKind::Radius)
		return New.StartCurvature != 0 && Old.StartCurvaturePerMeter != 0 ? FText::Format(LOCTEXT("ValueRadius", "Radius: {0} to {1} m"), Number(1 / FMath::Abs(Old.StartCurvaturePerMeter), 1), Number(1 / FMath::Abs(New.StartCurvature), 1)) : FText();
	return FText::Format(LOCTEXT("ValueLength", "Length of the segment: {0} to {1} m"), Number(Old.LengthMeters, 2), Number(New.Length, 2));
}

bool RailwayTrackHandles::Drag(const FRailwayTrackHandle& H, const FVector& Target, FText& Error)
{
	URailwayTrackEditing::Get()->Tracks(); // notices undo, which drops the draft
	const auto Rules = FRailwayTrackDraft::Rules();
	FTrackAlignmentDesc Now;
	std::shared_ptr<const FTrackAlignment> Track;
	if (!FRailwayTrackDraft::Get().Read(H.Track, Now, Track) || H.First < 0 || size_t(H.Last) >= Now.Horizontal.size())
	{
		Error = LOCTEXT("HandleGone", "The track was changed in the meantime.");
		return false;
	}
	FRailwayTrackDraft::FChange Change;
	if (H.IsHeight())
	{
		auto& Editing = *URailwayTrackEditing::Get();
		const double Offset = Editing.ToAbsolute(H.Place).Get(H.Place.Z) - H.Place.Z;
		const double Z = RoundLikeTyped(Target.Z + Offset, 100) - Offset;
		Change = [=, Curve = URailwayTrackSettings::Get().NewVerticalCurveMeters](const FTrackAlignmentDesc& D)
		{
			return SetHeightAt(D, ElementBorders(D)[H.Kind == ETrackHandleKind::StartHeight ? H.First : H.Last + 1], Z, Curve, Rules.Heights);
		};
	}
	else if (H.Kind == ETrackHandleKind::Move)
		Change = [=](const FTrackAlignmentDesc& D) { FTrackMove M; M.X = Target.X; M.Y = Target.Y; return MoveTrack(D, M); };
	else
		Change = [=](const FTrackAlignmentDesc& D)
		{
			const EGrip Grip = H.Kind == ETrackHandleKind::Start ? EGrip::Start : H.Kind == ETrackHandleKind::End ? EGrip::End : EGrip::Middle;
			const auto Of = RulesOf(Grip, Rules);
			if (const auto Found = Railway::Edit::Drag(D, H.First, Grip, {Target.X, Target.Y}, Rules, Grip == EGrip::Middle ? 0.1 : 0.01)) return ChangeElement(D, *Found, Of);
			// Not possible at all, for example a straight between fixed ends: a small change tells why.
			FElementChange Small{size_t(H.First)};
			Small.Length = D.Horizontal[H.First].Length * 1.01;
			return ChangeElement(D, Small, Of);
		};
	return FRailwayTrackDraft::Get().Change(H.Track, MoveTemp(Change), Error);
}

#undef LOCTEXT_NAMESPACE
