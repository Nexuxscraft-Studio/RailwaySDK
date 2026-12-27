#include "RailwayTrackHandles.h"
#include "RailwayTrackProperties.h"
#include "RailwayTrackSettings.h"

#define LOCTEXT_NAMESPACE "RailwayEditor"

using namespace Railway::Track;
using namespace Railway::Edit;
using EHandle = FRailwayTrackHandle::EKind;

TArray<FRailwayTrackHandle> RailwayTrackHandles::Of(const TArray<FRailwaySelectionItem>& Selection)
{
	TArray<FRailwayTrackHandle> Result;
	int32 First = 0, Last = 0;
	const auto* View = Selection.Num() == 1 && RailwayTrackSelection::IsTrackItem(Selection[0]) ? URailwayTrackEditing::Get()->FindOwner(Selection[0], First, Last) : nullptr;
	if (!View || !View->Track) return Result;
	const auto* Changed = FRailwayTrackDraft::Get().Find(View->Id);
	const auto& Track = Changed ? *Changed->Track : *View->Track;
	const auto Add = [&](EHandle Kind, double Station)
	{
		const auto P = Track.EvaluateReferencePosition(FStation(FMath::Clamp(Station, 0., Track.GetHorizontalLength()))).Value;
		Result.Add({Kind, View->Id, First, Last, FVector(P.X, P.Y, P.Z)});
	};
	const auto A = Track.GetElement(First).Value, B = Track.GetElement(Last).Value;
	const double From = A.StartStation.Value, To = B.StartStation.Value + B.Length;
	Add(EHandle::StartHeight, From);
	Add(EHandle::EndHeight, To);
	if (Selection[0].Kind == RailwaySelection::Track) Add(EHandle::Move, 0);
	if (Selection[0].Kind != RailwaySelection::Segment) return Result;
	Add(EHandle::Start, From);
	Add(EHandle::End, To);
	if (A.Type == EHorizontalElementType::Arc) Add(EHandle::Radius, (From + To) / 2);
	return Result;
}

FVector RailwayTrackHandles::ShownAt(const FRailwayTrackHandle& Handle, double ViewDistance)
{
	return Handle.IsHeight() ? Handle.Place + FVector(0, 0, FMath::Clamp(ViewDistance * 0.08, 1., 200.)) : Handle.Place;
}

FText RailwayTrackHandles::Name(EHandle Kind)
{
	switch (Kind)
	{
	case EHandle::Start: return LOCTEXT("HandleStart", "Drag: length, the end stays");
	case EHandle::End: return LOCTEXT("HandleEnd", "Drag: length, the start stays");
	case EHandle::Radius: return LOCTEXT("HandleRadius", "Drag: radius");
	case EHandle::StartHeight: return LOCTEXT("HandleStartHeight", "Drag: height at the start");
	case EHandle::EndHeight: return LOCTEXT("HandleEndHeight", "Drag: height at the end");
	default: return LOCTEXT("HandleMove", "Drag: move the whole track");
	}
}

bool RailwayTrackHandles::Drag(const FRailwayTrackHandle& H, const FVector& Target, FText& Error)
{
	const auto Rules = FRailwayTrackDraft::Rules();
	FRailwayTrackDraft::FChange Change;
	if (H.IsHeight())
	{
		auto& Editing = *URailwayTrackEditing::Get();
		const double Offset = Editing.ToAbsolute(H.Place).Get(H.Place.Z) - H.Place.Z;
		const double Z = FMath::GridSnap(Target.Z + Offset, 0.01) - Offset;
		Change = [=, Curve = URailwayTrackSettings::Get().NewVerticalCurveMeters](const FTrackAlignmentDesc& D)
		{
			return SetHeightAt(D, ElementBorders(D)[H.Kind == EHandle::StartHeight ? H.First : H.Last + 1], Z, Curve, Rules.Heights);
		};
	}
	else if (H.Kind == EHandle::Move)
		Change = [=](const FTrackAlignmentDesc& D) { FTrackMove M; M.X = Target.X; M.Y = Target.Y; return MoveTrack(D, M); };
	else
		Change = [=](const FTrackAlignmentDesc& D)
		{
			const EGrip Grip = H.Kind == EHandle::Start ? EGrip::Start : H.Kind == EHandle::End ? EGrip::End : EGrip::Middle;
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
