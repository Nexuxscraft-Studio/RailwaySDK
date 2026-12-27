#pragma once

#include "RailwayTrackDraft.h"

/** Places in the viewport that change the selected track when they are dragged. Without viewport, so that they can be tested. */
struct FRailwayTrackHandle
{
	enum class EKind : uint8
	{
		Start, End, // length of the segment
		Radius, // middle of a curve
		StartHeight, EndHeight, // at the ends of the selection
		Move // start of a selected track: moves all of it
	};
	EKind Kind = EKind::End;
	FName Track;
	int32 First = 0, Last = 0; // segments of the selected item
	FVector Place = FVector::ZeroVector; // top of rail, route-local metres
	bool IsHeight() const { return Kind == EKind::StartHeight || Kind == EKind::EndHeight; }
	bool operator==(const FRailwayTrackHandle& Other) const { return Kind == Other.Kind && Track == Other.Track && First == Other.First && Last == Other.Last; }
};

namespace RailwayTrackHandles
{
	/** Handles of the selection. Only a single selected item has any. */
	TArray<FRailwayTrackHandle> Of(const TArray<FRailwaySelectionItem>& Selection);
	/** Heights are taken above the track, so that they do not cover the other handles. ViewDistance in metres. */
	FVector ShownAt(const FRailwayTrackHandle& Handle, double ViewDistance);
	FText Name(FRailwayTrackHandle::EKind Kind);
	/** The value that the handle changes, saved and in the draft. Empty if nothing is different. */
	FText Value(const FRailwayTrackHandle& Handle);
	/**
	 * One step of a drag, between FRailwayTrackDraft::BeginDrag and EndDrag. Target: where the handle should go, route-local metres;
	 * a height only uses Z. Values are rounded to centimetres, radii to decimetres.
	 */
	bool Drag(const FRailwayTrackHandle& Handle, const FVector& Target, FText& Error);
}
