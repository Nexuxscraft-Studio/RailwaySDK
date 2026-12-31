#pragma once

#include "RailwayTrackEditing.h"
#include "TrackCore/TrackAlignmentBuilder.h"
#include "TrackUnreal/RailwayTrackConversion.h"

/** Shared by the changes of tracks and turnouts. */
namespace RailwayTrackChange
{
inline Railway::Track::FTrackElementId NewId() { return Railway::Track::Unreal::ToElementId(FGuid::NewGuid()); }

inline std::shared_ptr<const Railway::Track::FTrackAlignment> Build(const Railway::Track::FTrackAlignmentDesc& Desc)
{
	Railway::Track::FTrackBuildReport Report;
	return Railway::Track::FTrackAlignmentBuilder::Build(Desc, {}, Report);
}

inline TArray<Railway::Edit::FStationPiece> ToArray(const std::vector<Railway::Edit::FStationPiece>& Map)
{
	TArray<Railway::Edit::FStationPiece> Result;
	for (const auto& Piece : Map) Result.Add(Piece);
	return Result;
}

inline ERailwayTrackEnd Other(ERailwayTrackEnd End) { return End == ERailwayTrackEnd::Start ? ERailwayTrackEnd::End : ERailwayTrackEnd::Start; }

/** Geometry, sections and direction of a turned track. Connections and constructions are not part of it. */
inline void Turn(FRailwayStoredTrack& Track, const Railway::Track::FTrackAlignmentDesc& Turned)
{
	Railway::Track::Unreal::FromDesc(Turned, Track.Data);
	for (auto& Section : Track.Sections) Swap(Section.FirstElement, Section.LastElement);
	Algo::Reverse(Track.Sections);
}

/** Sections of a piece that was cut out of Old and begins in its element First. The first piece with a part of a section keeps its ID; Used holds those of all pieces so far. */
inline void CutSections(const FRailwayStoredTrack& Old, int32 First, FRailwayStoredTrack& Piece, TSet<FGuid>& Used)
{
	Piece.Sections.Reset();
	const auto& Elements = Piece.Data.HorizontalElements;
	for (auto Section : Old.Sections)
	{
		const int32 From = FMath::Max(Old.FindElement(Section.FirstElement), First), To = FMath::Min(Old.FindElement(Section.LastElement), First + Elements.Num() - 1);
		if (From > To) continue;
		// The new piece of an element that was cut has another ID, so the place counts.
		Section.FirstElement = Elements[From - First].ElementId;
		Section.LastElement = Elements[To - First].ElementId;
		bool bUsed = false;
		Used.Add(Section.SectionId, &bUsed);
		if (bUsed) Section.SectionId = FGuid::NewGuid();
		Piece.Sections.Add(Section);
	}
}

/** Name for a new piece of a track. */
inline FText PieceName(const FText& Name, const TArray<FRailwayTrackView>& Tracks)
{
	for (int32 N = 2;; ++N)
	{
		const FText New = FText::Format(NSLOCTEXT("RailwayEditor", "PieceName", "{0} ({1})"), Name, N);
		if (!Tracks.ContainsByPredicate([&New](const auto& V) { const auto* S = V.Stored(); return S && S->DisplayName.EqualTo(New); })) return New;
	}
}
}
