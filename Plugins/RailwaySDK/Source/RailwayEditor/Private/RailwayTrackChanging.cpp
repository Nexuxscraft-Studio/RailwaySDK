// Changes of laid track as undo steps: geometry, split, join and reverse. The mathematics is in EditCore/TrackGeometryEdit.
#include "RailwayTrackEditStep.h"
#include "RailwayTrackText.h"
#include "RailwayVisualDefinitions.h"
#include "TrackUnreal/RailwayTrackConversion.h"

#define LOCTEXT_NAMESPACE "RailwayEditor"

using namespace Railway::Track;
using Railway::Edit::FStationPiece;

namespace
{
FTrackElementId NewChangeId() { return Unreal::ToElementId(FGuid::NewGuid()); }

std::shared_ptr<const FTrackAlignment> BuildDesc(const FTrackAlignmentDesc& Desc)
{
	FTrackBuildReport Report;
	return FTrackAlignmentBuilder::Build(Desc, {}, Report);
}

FText NameOfTrack(const FRailwayTrackView* View)
{
	const auto* Stored = View ? View->Stored() : nullptr;
	return Stored ? Stored->DisplayName : LOCTEXT("MissingTrack", "missing track");
}

TArray<FStationPiece> ToArray(const std::vector<FStationPiece>& Map)
{
	TArray<FStationPiece> Result;
	for (const auto& Piece : Map) Result.Add(Piece);
	return Result;
}

/** Geometry, sections and direction of a turned track. Connections and constructions are not part of it. */
void TurnStored(FRailwayStoredTrack& Track, const FTrackAlignmentDesc& Turned)
{
	Unreal::FromDesc(Turned, Track.Data);
	for (auto& Section : Track.Sections) Swap(Section.FirstElement, Section.LastElement);
	Algo::Reverse(Track.Sections);
}

ERailwayTrackEnd OtherEnd(ERailwayTrackEnd End) { return End == ERailwayTrackEnd::Start ? ERailwayTrackEnd::End : ERailwayTrackEnd::Start; }
}

TArray<FText> URailwayTrackEditing::BrokenBy(const TMap<FName, const FTrackAlignment*>& Changed, TArray<FText>* Warnings)
{
	TArray<FText> Broken;
	Update();
	/** The end with the new geometry. False: nothing of it changes. */
	const auto Renew = [&](FRailwayEndView& View)
	{
		bool bNew = false;
		for (auto& State : View.States)
		{
			const auto* New = Changed.FindRef(State.Path);
			if (!New) continue;
			bNew = true;
			bool bStart = View.End.End == ERailwayTrackEnd::Start;
			if (View.End.IsPort())
			{
				const auto* Path = FindTurnout(View.End.Port.Turnout)->Data.Paths.FindByPredicate([&State](const auto& P) { return P.Data.SegmentId == State.Path; });
				bStart = Path && Path->FromPort == View.End.Port.Port;
			}
			const auto End = Railway::Edit::EndOf(*New, bStart);
			State.Leaving = bStart ? Railway::Edit::Reverse(End) : End;
		}
		return bNew;
	};
	Unreal::ForEachJoint(Loaded(), [&](const auto&, const FGuid&, const FRailwayJointEnd& EndA, const FRailwayJointEnd& EndB)
	{
		const auto IsNew = [&](const FRailwayJointEnd& End) { return End.IsPort() || Changed.Contains(End.Track); };
		if (!IsNew(EndA) && !IsNew(EndB)) return;
		const auto A = LookAt(EndA), B = LookAt(EndB);
		if (!A || !B) return; // broken before, reported by the validation
		auto NewA = *A, NewB = *B;
		const bool bA = Renew(NewA), bB = Renew(NewB);
		if (!bA && !bB) return;
		bool bStep = false, bStepBefore = false;
		const FText Why = WhyNotMeeting(NewA, NewB, &bStep), Before = WhyNotMeeting(*A, *B, &bStepBefore);
		if (Warnings && Why.IsEmpty() && bStep && !bStepBefore)
			Warnings->Add(FText::Format(LOCTEXT("WouldStep", "The curvature would change suddenly at the connection between '{0}' and '{1}'."), A->Name, B->Name));
		if (Why.IsEmpty() || !Before.IsEmpty()) return;
		Broken.Add(FText::Format(LOCTEXT("WouldBreak", "The connection between '{0}' and '{1}' would be torn apart. {2} Keep the connected end in its place, or disconnect the tracks first."), A->Name, B->Name, Why));
	});
	return Broken;
}

bool URailwayTrackEditing::Apply(const TArray<FRailwayTrackChange>& Changes, const FText& Text, FText& Error)
{
	if (!CanChange(Error)) return false;
	TMap<FName, std::shared_ptr<const FTrackAlignment>> Built;
	TMap<FName, const FTrackAlignment*> New;
	for (const auto& Change : Changes)
	{
		const auto* View = Find(Change.Track);
		if (!View || !View->Stored() || !FRailwayAlignmentData::StaticStruct()->CompareScriptStruct(&View->Stored()->Data, &Change.Base, 0))
		{
			Error = LOCTEXT("ChangeOutdated", "The track was changed in the meantime, so the preview does not fit any more. Nothing was changed.");
			return false;
		}
		auto& Track = Built.Add(Change.Track, BuildDesc(Change.Desc));
		if (!Track)
		{
			Error = LOCTEXT("ChangeNotBuilt", "The new geometry is not valid. Nothing was changed.");
			return false;
		}
		New.Add(Change.Track, Track.get());
	}
	if (New.IsEmpty())
	{
		Error = LOCTEXT("NothingToApply", "There is no change to apply.");
		return false;
	}
	if (const auto Broken = BrokenBy(New); !Broken.IsEmpty())
	{
		Error = Broken[0];
		return false;
	}
	FEdit Edit(*this, Text);
	TArray<FRailwayStationChange> Moved;
	for (const auto& Change : Changes)
	{
		auto* Asset = Find(Change.Track)->Asset.Get();
		Edit.Touch(Asset);
		auto& Stored = *Asset->FindTrack(Change.Track);
		const FRailwayStoredTrack Old = Stored;
		const auto Before = Find(Change.Track)->Track; // null if the saved data are damaged and this change repairs them
		RailwayTrackVisuals::Carry({{Old, Before ? Before->GetHorizontalLength() : TNumericLimits<double>::Max(), Change.Map}}, Stored, Built[Change.Track]->GetHorizontalLength(), Edit.Notes);
		Unreal::FromDesc(Change.Desc, Stored.Data);
		Moved.Add({Change.Track, Change.Track, ToArray(Change.Map)});
	}
	if (!Edit.Finish(Error)) return false;
	OnStationsChanged.Broadcast(Moved);
	return true;
}

bool URailwayTrackEditing::Split(FName TrackId, double Station, FText& Error, FName* OutSecond)
{
	if (!CanChange(Error)) return false;
	const auto* View = Find(TrackId);
	FTrackAlignmentDesc Desc;
	TArray<FText> Errors;
	if (!View || !View->Track || !Unreal::ToDesc(View->Data, Desc, Errors))
	{
		Error = LOCTEXT("SplitInvalid", "Choose a place on a valid track first.");
		return false;
	}
	const auto Cut = Railway::Edit::Split(Desc, *View->Track, Station, NewChangeId);
	Error = RailwayTrackText::Errors(Cut.Issues);
	if (!Cut.IsValid()) return false;

	auto* Asset = View->Asset.Get();
	const FRailwayStoredTrack Old = *Asset->FindTrack(TrackId);
	FEdit Edit(*this, LOCTEXT("SplitUndo", "Split Track"));
	for (const auto& Any : Assets())
		if (Any.IsValid()) Edit.Touch(Any.Get()); // connections may be in any of them
	FRailwayStoredTrack First = Old, Second = Old;
	Unreal::FromDesc(Cut.First, First.Data);
	Unreal::FromDesc(Cut.Second, Second.Data);
	const double Length = View->Track->GetHorizontalLength();
	RailwayTrackVisuals::Carry({{Old, Length, Cut.FirstMap}}, First, Railway::Edit::LengthOf(Cut.First), Edit.Notes);
	RailwayTrackVisuals::Carry({{Old, Length, Cut.SecondMap}}, Second, Railway::Edit::LengthOf(Cut.Second), Edit.Notes);
	Second.Data.SegmentId = URailwayTrackGeometryDefinition::NewTrackId();
	for (int32 N = 2;; ++N)
	{
		Second.DisplayName = FText::Format(LOCTEXT("PieceName", "{0} ({1})"), Old.DisplayName, N);
		if (!Views.ContainsByPredicate([&Second](const auto& V) { const auto* S = V.Stored(); return S && S->DisplayName.EqualTo(Second.DisplayName); })) break;
	}
	First.Sections.Reset();
	Second.Sections.Reset();
	const int32 LastOfFirst = int32(Cut.Element), FirstOfSecond = LastOfFirst + (Cut.bInside ? 0 : 1);
	const auto IdInSecond = [&](int32 Element) { return Second.Data.HorizontalElements[Element - FirstOfSecond].ElementId; };
	for (const auto& Section : Old.Sections)
	{
		const int32 From = Old.FindElement(Section.FirstElement), To = Old.FindElement(Section.LastElement);
		if (From <= LastOfFirst)
		{
			auto& Part = First.Sections.Add_GetRef(Section);
			Part.LastElement = Old.Data.HorizontalElements[FMath::Min(To, LastOfFirst)].ElementId;
		}
		if (To >= FirstOfSecond)
		{
			auto& Part = Second.Sections.Add_GetRef(Section);
			Part.FirstElement = IdInSecond(FMath::Max(From, FirstOfSecond));
			Part.LastElement = IdInSecond(To);
			if (From <= LastOfFirst) Part.SectionId = FGuid::NewGuid(); // the ID stays in the first part
		}
	}
	const int32 Index = Asset->Tracks.IndexOfByPredicate([&](const auto& T) { return T.Data.SegmentId == TrackId; });
	Asset->Tracks[Index] = First;
	Asset->Tracks.Insert(Second, Index + 1);
	Edit.MoveEnds([&](FRailwayJointEnd& End)
	{
		if (End == FRailwayJointEnd(TrackId, ERailwayTrackEnd::End)) End.Track = Second.Data.SegmentId;
		return true;
	});
	Edit.Changed();
	const TPair<FRailwayJointEnd, FRailwayJointEnd> Joint(FRailwayTrackEnd{TrackId, ERailwayTrackEnd::End}, FRailwayTrackEnd{Second.Data.SegmentId, ERailwayTrackEnd::Start});
	Error = WhyNotConnected(Joint.Key, Joint.Value);
	if (!Error.IsEmpty()) return false;
	Edit.Join({Joint});
	if (!Edit.Finish(Error)) return false;
	if (OutSecond) *OutSecond = Second.Data.SegmentId;
	OnStationsChanged.Broadcast({{TrackId, TrackId, ToArray(Cut.FirstMap)}, {TrackId, Second.Data.SegmentId, ToArray(Cut.SecondMap)}});
	return true;
}

FRailwayJoinPlan URailwayTrackEditing::PlanJoin(FName Kept, FName Added)
{
	FRailwayJoinPlan Plan;
	Plan.Kept = Kept;
	Plan.Added = Added;
	const auto *A = Find(Kept), *B = Find(Added);
	FTrackAlignmentDesc DescA, DescB;
	TArray<FText> Errors;
	if (Kept == Added || !A || !B || !A->Track || !B->Track || !Unreal::ToDesc(A->Data, DescA, Errors) || !Unreal::ToDesc(B->Data, DescB, Errors))
	{
		Plan.Problems.Add(LOCTEXT("JoinTwo", "Select two valid tracks."));
		return Plan;
	}
	// The pair of ends that belongs together: a connection wins, then the nearest ends.
	ERailwayTrackEnd EndA = ERailwayTrackEnd::End, EndB = ERailwayTrackEnd::Start;
	double Least = TNumericLimits<double>::Max();
	for (const auto X : {ERailwayTrackEnd::End, ERailwayTrackEnd::Start})
		for (const auto Y : {ERailwayTrackEnd::Start, ERailwayTrackEnd::End})
		{
			const auto* C = JointAt({Kept, X});
			const auto P = A->EndAt(X), Q = B->EndAt(Y);
			const double Distance = C && C->Partner == FRailwayJointEnd(Added, Y) ? -1 : FMath::Sqrt(FMath::Square(Length(P.Position - Q.Position)) + FMath::Square(P.Elevation - Q.Elevation));
			if (Distance >= Least) continue;
			Least = Distance;
			EndA = X;
			EndB = Y;
		}
	Plan.bReverse = EndA == EndB;
	Plan.bAddedFirst = EndA == ERailwayTrackEnd::Start;
	for (const auto& [Track, End, Other, OtherSide] : {MakeTuple(Kept, EndA, Added, EndB), MakeTuple(Added, EndB, Kept, EndA)})
		if (const auto* C = JointAt({Track, End}); C && !(C->Partner == FRailwayJointEnd(Other, OtherSide)))
			Plan.Problems.Add(FText::Format(C->Partner.IsPort() ? LOCTEXT("JoinTurnout", "The end of '{0}' is connected with a turnout.") : LOCTEXT("JoinUsedEnd", "The end of '{0}' is connected with a third track."), NameOfTrack(Find(Track))));
	const auto *StoredA = A->Stored(), *StoredB = B->Stored();
	if (StoredA->VisualAt(EndA) != StoredB->VisualAt(EndB)) Plan.Notes.Add(LOCTEXT("JoinVisual", "Both parts keep their construction, so it changes at the joint."));
	if (StoredA->Data.Rule != StoredB->Data.Rule || StoredA->Data.Track != StoredB->Data.Track) Plan.Problems.Add(LOCTEXT("JoinRules", "The tracks refer to different definitions or rules."));

	std::shared_ptr<const FTrackAlignment> TrackB = B->Track;
	Plan.AddedMap = {{0, B->Track->GetHorizontalLength(), 0, B->Track->GetHorizontalLength()}};
	if (Plan.bReverse)
	{
		const auto Turned = Railway::Edit::Reverse(DescB, *B->Track);
		TrackB = Turned.IsValid() ? BuildDesc(Turned.Track) : nullptr;
		if (!TrackB)
		{
			Plan.Problems.Add(LOCTEXT("JoinTurn", "The second track cannot be turned around."));
			return Plan;
		}
		DescB = Turned.Track;
		Plan.AddedMap = Turned.Map;
	}
	Plan.Join = Plan.bAddedFirst ? Railway::Edit::Join(DescB, *TrackB, DescA, *A->Track) : Railway::Edit::Join(DescA, *A->Track, DescB, *TrackB);
	for (const auto& Issue : Plan.Join.Issues)
		if (const FText Text = RailwayTrackText::Explain(Issue); !Text.IsEmpty()) (Issue.bError ? Plan.Problems : Plan.Notes).Add(Text);
	if (Plan.Join.IsValid())
	{
		const double LengthA = A->Track->GetHorizontalLength(), LengthFirst = Plan.bAddedFirst ? TrackB->GetHorizontalLength() : LengthA;
		const std::vector<FStationPiece> Front{{0, LengthFirst, 0, LengthFirst}};
		Plan.KeptMap = Plan.bAddedFirst ? Plan.Join.Map : Front;
		Plan.AddedMap = Railway::Edit::Chain(Plan.AddedMap, Plan.bAddedFirst ? Front : Plan.Join.Map);
	}
	return Plan;
}

bool URailwayTrackEditing::Join(FName Kept, FName Added, FText& Error)
{
	if (!CanChange(Error)) return false;
	const auto Plan = PlanJoin(Kept, Added);
	if (!Plan.Problems.IsEmpty())
	{
		Error = FText::Format(LOCTEXT("JoinRefused", "The tracks cannot be joined. {0}"), FText::Join(INVTEXT(" "), Plan.Problems));
		return false;
	}
	FEdit Edit(*this, LOCTEXT("JoinUndo", "Join Tracks"));
	for (const auto& Any : Assets())
		if (Any.IsValid()) Edit.Touch(Any.Get());
	const auto *A = Find(Kept), *B = Find(Added);
	auto *AssetA = A->Asset.Get(), *AssetB = B->Asset.Get();
	FRailwayStoredTrack Old = *AssetB->FindTrack(Added);
	if (Plan.bReverse)
	{
		for (auto& Section : Old.Sections) Swap(Section.FirstElement, Section.LastElement);
		Algo::Reverse(Old.Sections);
	}
	// Connections of the other ends go along; the one in the middle disappears.
	const ERailwayTrackEnd Joint = Plan.bAddedFirst ? ERailwayTrackEnd::Start : ERailwayTrackEnd::End, AddedJoint = Plan.bReverse ? Joint : OtherEnd(Joint);
	Edit.MoveEnds([&](FRailwayJointEnd& End)
	{
		if (End == FRailwayJointEnd(Kept, Joint) || End == FRailwayJointEnd(Added, AddedJoint)) return false;
		if (End.Track == Added) End = {Kept, Joint}; // the joined track ends there now
		return true;
	});
	auto& Stored = *AssetA->FindTrack(Kept);
	const FRailwayStoredTrack OldKept = Stored;
	RailwayTrackVisuals::Carry({{OldKept, A->Track->GetHorizontalLength(), Plan.KeptMap}, {Old, B->Track->GetHorizontalLength(), Plan.AddedMap}}, Stored, Railway::Edit::LengthOf(Plan.Join.Track), Edit.Notes);
	Unreal::FromDesc(Plan.Join.Track, Stored.Data);
	if (Plan.bAddedFirst) Stored.Sections.Insert(Old.Sections, 0);
	else Stored.Sections.Append(Old.Sections);
	if (Stored.ParallelGroup != Old.ParallelGroup || Stored.ParallelOffsetMeters != Old.ParallelOffsetMeters)
	{
		Stored.ParallelGroup.Invalidate();
		Stored.ParallelOffsetMeters = 0;
	}
	AssetB->Tracks.RemoveAll([&](const auto& T) { return T.Data.SegmentId == Added; });
	Edit.Changed();
	// The added track may have moved by some micrometres. That must not open its other connection.
	for (const auto End : {ERailwayTrackEnd::Start, ERailwayTrackEnd::End})
		if (const auto* C = JointAt({Kept, End}))
		{
			const auto X = LookAt({Kept, End}), Y = LookAt(C->Partner);
			if (!X || !Y) continue;
			if (Error = WhyNotMeeting(*X, *Y); !Error.IsEmpty()) return false;
		}
	if (!Edit.Finish(Error)) return false;
	OnStationsChanged.Broadcast({{Kept, Kept, ToArray(Plan.KeptMap)}, {Added, Kept, ToArray(Plan.AddedMap)}});
	return true;
}

bool URailwayTrackEditing::Reverse(const TArray<FName>& TrackIds, FText& Error)
{
	if (!CanChange(Error)) return false;
	TArray<FRailwayStationChange> Moved;
	FEdit Edit(*this, LOCTEXT("ReverseUndo", "Reverse Track"));
	for (const auto& Any : Assets())
		if (Any.IsValid()) Edit.Touch(Any.Get());
	for (const FName Id : TSet<FName>(TrackIds)) // turning a track twice would mix up its sections
	{
		const auto* View = Find(Id);
		FTrackAlignmentDesc Desc;
		TArray<FText> Errors;
		if (!View || !View->Track || !Unreal::ToDesc(View->Data, Desc, Errors))
		{
			Error = LOCTEXT("ReverseInvalid", "Select valid tracks first.");
			return false;
		}
		const auto Turned = Railway::Edit::Reverse(Desc, *View->Track);
		Error = RailwayTrackText::Errors(Turned.Issues);
		if (!Turned.IsValid()) return false;
		auto& Stored = *View->Asset->FindTrack(Id);
		const FRailwayStoredTrack Old = Stored;
		RailwayTrackVisuals::Carry({{Old, View->Track->GetHorizontalLength(), Turned.Map}}, Stored, Railway::Edit::LengthOf(Turned.Track), Edit.Notes);
		TurnStored(Stored, Turned.Track);
		// A turnout is not turned with its neighbour: only the name of the end changes.
		Edit.MoveEnds([&](FRailwayJointEnd& End)
		{
			if (!End.IsPort() && End.Track == Id) End.End = OtherEnd(End.End);
			return true;
		});
		Moved.Add({Id, Id, ToArray(Turned.Map)});
	}
	if (Moved.IsEmpty())
	{
		Error = LOCTEXT("ReverseNothing", "Select a track first.");
		return false;
	}
	if (!Edit.Finish(Error)) return false;
	OnStationsChanged.Broadcast(Moved);
	return true;
}

#undef LOCTEXT_NAMESPACE
