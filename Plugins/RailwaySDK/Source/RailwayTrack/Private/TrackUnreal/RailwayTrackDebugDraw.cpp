#include "TrackUnreal/RailwayTrackDebugDraw.h"

#if !UE_BUILD_SHIPPING
#include "TrackUnreal/RailwayTrackConversion.h"
#include "TrackCore/TrackAlignment.h"
#include "DrawDebugHelpers.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"

namespace Railway::Track::Unreal
{
namespace
{
TAutoConsoleVariable<int32> ShowCentre(TEXT("Railway.Track.Debug.Centreline"), 1, TEXT("Draw the track centre by element type."));
TAutoConsoleVariable<int32> ShowRails(TEXT("Railway.Track.Debug.Rails"), 1, TEXT("Draw running surfaces."));
TAutoConsoleVariable<int32> ShowBoundaries(TEXT("Railway.Track.Debug.Boundaries"), 1, TEXT("Mark element starts and alignment end."));
TAutoConsoleVariable<int32> ShowFrames(TEXT("Railway.Track.Debug.Frames"), 1, TEXT("Draw forward, right and up in RGB."));
TAutoConsoleVariable<int32> ShowCurvature(TEXT("Railway.Track.Debug.Curvature"), 0, TEXT("Draw curvature comb at 1000 m² scale."));
TAutoConsoleVariable<int32> ShowCant(TEXT("Railway.Track.Debug.Cant"), 0, TEXT("Draw signed cant height along route Z at 20x."));
TAutoConsoleVariable<int32> ShowProjection(TEXT("Railway.Track.Debug.Projection"), 1, TEXT("Connect query to projection candidates."));
TAutoConsoleVariable<float> SampleSpacing(TEXT("Railway.Track.Debug.SampleSpacing"), 5.f, TEXT("Maximum sample spacing in metres."));
TAutoConsoleVariable<float> FrameSpacing(TEXT("Railway.Track.Debug.FrameSpacing"), 20.f, TEXT("Frame and cant spacing in metres."));
TAutoConsoleVariable<float> ChordError(TEXT("Railway.Track.Debug.ChordError"), .01f, TEXT("Maximum chord error in metres."));
TAutoConsoleVariable<float> LineThickness(TEXT("Railway.Track.Debug.Thickness"), 20.f, TEXT("World-space debug line thickness in centimetres."));

FColor ElementColour(EHorizontalElementType Type)
{
	switch (Type)
	{
	case EHorizontalElementType::Arc: return FColor::Yellow;
	case EHorizontalElementType::Clothoid: return FColor::Magenta;
	default: return FColor::Cyan;
	}
}
}

int32 DrawTrackDebug(UWorld* World, const FTrackAlignment& Alignment, const FTransform& RouteToWorld,
	const FTrackVec3* Query, float Lifetime)
{
	if (!IsInGameThread() || !IsValid(World) || !IsValidRouteToWorld(RouteToWorld) || !FMath::IsFinite(Lifetime))
		return 0;

	const float Thickness = FMath::Clamp(LineThickness.GetValueOnGameThread(), 0.f, 64.f);
	int32 Count = 0;
	auto Line = [&](FTrackVec3 A, FTrackVec3 B, FColor Colour)
	{
		DrawDebugLine(World, ToUnrealPosition(A, RouteToWorld), ToUnrealPosition(B, RouteToWorld),
			Colour, false, Lifetime, 0, Thickness);
		++Count;
	};

	const double Length = Alignment.GetHorizontalLength();
	const bool Centre = ShowCentre.GetValueOnGameThread() != 0;
	const bool Rails = ShowRails.GetValueOnGameThread() != 0;
	const bool Boundaries = ShowBoundaries.GetValueOnGameThread() != 0;
	const bool Comb = ShowCurvature.GetValueOnGameThread() != 0;
	if (Centre || Rails || Boundaries || Comb)
	{
		std::vector<FStation> Stations;
		const double Error = FMath::Max(.0001f, ChordError.GetValueOnGameThread());
		const double Spacing = FMath::Max(.1f, SampleSpacing.GetValueOnGameThread());
		if (Alignment.SampleStations(FStation{}, FStation(Length), Error, Spacing, Stations) != ETrackStatus::Ok)
			return 0;

		FTrackCursor Cursor;
		FTrackFrame Previous;
		FTrackVec3 PrevLeft, PrevRight;
		FColor Colour = FColor::White;
		for (FStation S : Stations)
		{
			const auto Result = Alignment.EvaluateTrackFrame(S, ETrackSide::After, EOutOfRangePolicy::Reject, &Cursor);
			if (!Result.IsOk()) return Count;
			const FTrackFrame& Frame = Result.Value;
			const bool HasPrevious = Previous.HorizontalElement >= 0;
			// The chord ending at a joint belongs to the preceding element.
			if (Centre && HasPrevious) Line(Previous.Origin, Frame.Origin, Colour);
			const bool StartsElement = Previous.HorizontalElement != Frame.HorizontalElement;
			if (StartsElement) Colour = ElementColour(Alignment.GetElement(Frame.HorizontalElement).Value.Type);
			if (Boundaries && (StartsElement || S.Value == Length))
				Line(Frame.Origin - Frame.Basis.R * 2, Frame.Origin + Frame.Basis.R * 2, Colour);
			if (Comb && Frame.Curvature.Horizontal != 0)
				Line(Frame.Origin, Frame.Origin + Frame.Basis.R * (1000 * Frame.Curvature.Horizontal), FColor::Orange);
			if (Rails)
			{
				const auto Left = Alignment.EvaluateLeftRail(S);
				const auto Right = Alignment.EvaluateRightRail(S);
				if (!Left.IsOk() || !Right.IsOk()) return Count;
				if (HasPrevious)
				{
					Line(PrevLeft, Left.Value, FColor::White);
					Line(PrevRight, Right.Value, FColor::White);
				}
				PrevLeft = Left.Value;
				PrevRight = Right.Value;
			}
			Previous = Frame;
		}
	}

	const bool Frames = ShowFrames.GetValueOnGameThread() != 0;
	const bool Cant = ShowCant.GetValueOnGameThread() != 0;
	const double Interval = FMath::Max(.1f, FrameSpacing.GetValueOnGameThread());
	if (Frames || Cant)
	{
		for (double S = 0; S <= Length; S += Interval)
		{
			const auto Result = Alignment.EvaluateTrackFrame(FStation(S));
			if (!Result.IsOk()) return Count;
			const FTrackFrame& F = Result.Value;
			if (Frames)
			{
				Line(F.Origin, F.Origin + F.Basis.T * 3, FColor::Red);
				Line(F.Origin, F.Origin + F.Basis.R * 3, FColor::Green);
				Line(F.Origin, F.Origin + F.Basis.U * 3, FColor(60,125,255));
			}
			if (Cant && F.Cant.Height != 0)
				Line(F.Origin, F.Origin + FTrackVec3{0,0,20 * F.Cant.Height}, FColor::Orange);
		}
	}

	if (Query && ShowProjection.GetValueOnGameThread())
	{
		FTrackProjection Candidates[8];
		int32 N = 0;
		const auto Status = Alignment.ProjectPoint(*Query, {}, Candidates, N);
		for (int32 I = 0; I < N; ++I)
		{
			const auto& P = Candidates[I];
			const bool Warning = Status == ETrackStatus::NotConverged || (P.Flags & EProjectionFlags::Ambiguous);
			Line(*Query, P.FootPoint, Warning ? FColor::Orange : FColor::Yellow);
		}
	}
	return Count;
}
}
#endif
