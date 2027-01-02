// Inserting and removing turnouts as undo steps. The mathematics is in EditCore/TrackGeometryEdit and TurnoutCore.
#include "RailwayTurnoutPlacement.h"
#include "RailwayTrackChangeTools.h"
#include "RailwayTrackEditStep.h"
#include "RailwayTrackText.h"
#include "RailwayTurnoutPlanSeal.h"
#include "RailwayVisualDefinitions.h"
#include "TrackUnreal/RailwayTrackJoints.h"

#define LOCTEXT_NAMESPACE "RailwayEditor"

using namespace Railway::Track;
using namespace RailwayTrackChange;
using Railway::Edit::FEnd;
using Railway::Edit::FStationPiece;
using RailwayTrackText::Number;
namespace Turnouts = Railway::Turnouts;

namespace
{
constexpr double SamePlace = 1e-6; // m, as for the borders of EditCore

FText AddErrors(const FRailwayFindings& Findings)
{
	TArray<FText> All;
	for (const auto& F : Findings.Items)
		if (F.Kind <= ERailwayCheckKind::Unsupported) All.Add(F.Message);
	return FText::Join(INVTEXT(" "), All);
}

/** A straight from an end of a track, in the direction that leaves it. */
FTrackAlignmentDesc MakeStraight(const FEnd& From, double Length, const FTrackAlignmentDesc& Like)
{
	FTrackAlignmentDesc D;
	D.GaugeParams = Like.GaugeParams;
	D.CantPivot = Like.CantPivot;
	D.StartPosition = From.Position;
	D.StartHeading = From.Heading;
	FHorizontalElementDesc E;
	E.Id = NewId();
	E.Type = EHorizontalElementType::Straight;
	E.Length = Length;
	D.Horizontal = {E};
	D.Profile = {{0, From.Elevation, 0}, {Length, From.Elevation + From.Grade * Length, 0}};
	D.Cant = {{0, 0}, {Length, 0}};
	return D;
}

/** The end of a track that is not saved yet. */
FRailwayEndView MakeView(const FRailwayStoredTrack& Track, const FTrackAlignment& Built, ERailwayTrackEnd End)
{
	FRailwayEndView View;
	View.End = {Track.Data.SegmentId, End};
	View.Name = Track.DisplayName;
	const FEnd Here = Railway::Edit::EndOf(Built, End == ERailwayTrackEnd::Start);
	View.States.Add({Track.Data.SegmentId, End == ERailwayTrackEnd::Start ? Railway::Edit::Reverse(Here) : Here, Track.Data.GaugeMeters, Track.Data.CantReferenceWidthMeters, Track.Data.CantPivot, Track.Data.GaugeMeasurementDepthMeters});
	return View;
}

FRailwayEndView MakeView(const FRailwayStoredTurnout& Turnout, FName Port)
{
	FRailwayEndView View;
	View.End = FRailwayTurnoutPort{Turnout.TurnoutId, Port};
	View.Name = FText::Format(LOCTEXT("PortName", "{0}, port {1}"), Turnout.DisplayName, FText::FromName(Port));
	View.States = Unreal::PortStates(Turnout, Port);
	return View;
}

bool SameJoint(const TOptional<Unreal::FRailwayJoint>& A, const Unreal::FRailwayJoint* B)
{
	return A.IsSet() == (B != nullptr) && (!B || (A->ConnectionId == B->ConnectionId && A->Partner == B->Partner));
}

bool SameValues(const Turnouts::FTurnoutPathValues& A, const Turnouts::FTurnoutPathValues& B)
{
	return A.Gauge == B.Gauge && A.LeadLength == B.LeadLength && A.Radius == B.Radius && A.Angle == B.Angle && A.ThroughLength == B.ThroughLength && A.DivergingLeg == B.DivergingLeg;
}

const FRailwayTurnoutPath* FindPath(const FRailwayStoredTurnout& Turnout, FName To)
{
	return Turnout.Paths.FindByPredicate([To](const auto& P) { return P.FromPort == RailwayTurnoutNames::Toe && P.ToPort == To; });
}

/** Track that is put together from several ones, with the way of every station. */
struct FJoined
{
	struct FSource { FRailwayStoredTrack Track; double Length = 0; std::vector<FStationPiece> Map; };
	FRailwayStoredTrack Stored;
	FTrackAlignmentDesc Desc;
	std::shared_ptr<const FTrackAlignment> Track;
	TArray<FSource> Sources;

	bool Set(const FRailwayStoredTrack& From)
	{
		TArray<FText> Errors;
		Stored = From;
		if (!Unreal::ToDesc(From.Data, Desc, Errors)) return false;
		Track = Build(Desc);
		if (!Track) return false;
		const double Length = Track->GetHorizontalLength();
		Sources = {{From, Length, {{0, Length, 0, Length}}}};
		return true;
	}
	void Move(const std::vector<FStationPiece>& Map)
	{
		for (auto& Source : Sources) Source.Map = Railway::Edit::Chain(Source.Map, Map);
	}
	bool Turn()
	{
		const auto Turned = Railway::Edit::Reverse(Desc, *Track);
		const auto New = Turned.IsValid() ? Build(Turned.Track) : nullptr;
		if (!New) return false;
		RailwayTrackChange::Turn(Stored, Turned.Track);
		Desc = Turned.Track;
		Track = New;
		Move(Turned.Map);
		return true;
	}
	/** Puts Added behind this end. Direction, name and ID of this track stay. Equal elements at the joint become one if no section ends there. */
	bool Add(ERailwayTrackEnd End, FJoined Added, ERailwayTrackEnd AddedEnd, FText& Why)
	{
		if (Stored.Data.Rule != Added.Stored.Data.Rule || Stored.Data.Track != Added.Stored.Data.Track)
		{
			Why = LOCTEXT("JoinRules", "The tracks refer to different definitions or rules.");
			return false;
		}
		if (End == AddedEnd && !Added.Turn())
		{
			Why = LOCTEXT("JoinTurn", "The second track cannot be turned around.");
			return false;
		}
		const bool bInFront = End == ERailwayTrackEnd::Start;
		FJoined &First = bInFront ? Added : *this, &Second = bInFront ? *this : Added;
		const auto Join = Railway::Edit::Join(First.Desc, *First.Track, Second.Desc, *Second.Track);
		if (!Join.IsValid())
		{
			Why = RailwayTrackText::Errors(Join.Issues);
			return false;
		}
		auto New = Join.Track;
		const std::size_t Border = First.Desc.Horizontal.size() - 1;
		// The former turnout belongs to no section. One element for both sides would pull it into the section of its neighbour.
		const auto InSection = [](const FRailwayStoredTrack& T, int32 Element)
		{
			return T.Sections.ContainsByPredicate([&](const auto& S) { return T.FindElement(S.FirstElement) <= Element && T.FindElement(S.LastElement) >= Element; });
		};
		if (!InSection(First.Stored, int32(Border)) && !InSection(Second.Stored, 0))
			if (const auto Merged = Railway::Edit::MergeElements(New, Border); Merged.IsValid()) New = Merged.Track;
		const auto Built = Build(New);
		if (!Built)
		{
			Why = LOCTEXT("ChangeNotBuilt", "The new geometry is not valid. Nothing was changed.");
			return false;
		}
		Second.Move(Join.Map);
		if (bInFront) Stored.Sections.Insert(Added.Stored.Sections, 0);
		else Stored.Sections.Append(Added.Stored.Sections);
		if (Stored.ParallelGroup != Added.Stored.ParallelGroup || Stored.ParallelOffsetMeters != Added.Stored.ParallelOffsetMeters)
		{
			Stored.ParallelGroup.Invalidate();
			Stored.ParallelOffsetMeters = 0;
		}
		Sources.Append(Added.Sources);
		Desc = New;
		Track = Built;
		Unreal::FromDesc(Desc, Stored.Data);
		return true;
	}
};
}

FRailwayTurnoutPort FRailwayTurnoutInsertPlan::PortAt(bool bAtFrom) const
{
	return {Turnout.TurnoutId, bAtFrom == Request.bTowardsEnd ? RailwayTurnoutNames::Toe : RailwayTurnoutNames::Through};
}

FRailwayTurnoutInsertPlan URailwayTrackEditing::PlanInsertTurnout(const FRailwayTurnoutRequest& Request)
{
	auto Plan = CalculateTurnout(Request);
	Plan.Route = Route();
	if (const auto* View = Find(Request.Track)) Plan.Asset = View->Asset.Get();
	FRailwayTurnoutPlanSeal::Set(Plan);
	return Plan;
}

FRailwayTurnoutInsertPlan URailwayTrackEditing::CalculateTurnout(const FRailwayTurnoutRequest& Request)
{
	FRailwayTurnoutInsertPlan Plan;
	Plan.Request = Request;
	const auto Refuse = [&Plan](const FText& Why) { Plan.Problems.Add(Why); return Plan; };

	const auto* Definition = Request.Definition.LoadSynchronous();
	if (!Definition) return Refuse(LOCTEXT("TurnoutNoDefinition", "Choose a turnout definition that exists."));
	FRailwayFindings Findings;
	Turnouts::FTurnoutPartValues Parts;
	if (!Turnouts::Unreal::ToValues(*Definition, 0, Plan.Values, Parts, Findings)) return Refuse(AddErrors(Findings));

	auto Place = Request.Place;
	FTrackAlignmentDesc Through; // from Toe
	FRailwayAlignmentData Like;
	TOptional<Railway::Edit::FIntervalCut> Cut;
	std::vector<FStationPiece> Inside;
	double Length = 0;
	if (Request.Track.IsNone())
	{
		Like.GaugeMeters = Plan.Values.Gauge;
		if (Place.CantReferenceWidthMeters == 0) Place.CantReferenceWidthMeters = DefaultRailCentres(Plan.Values.Gauge);
	}
	else
	{
		const auto* View = Find(Request.Track);
		const auto* Stored = View ? View->Stored() : nullptr;
		FTrackAlignmentDesc Desc;
		TArray<FText> Errors;
		if (!Stored || !View->Track || !Unreal::ToDesc(Stored->Data, Desc, Errors)) return Refuse(LOCTEXT("TurnoutNoTrack", "Choose a place on a valid track first."));
		Plan.Base = *Stored;
		for (const auto End : {ERailwayTrackEnd::Start, ERailwayTrackEnd::End})
			if (const auto* Joint = JointAt({Request.Track, End})) Plan.Joints[int32(End)] = *Joint;
		Like = Stored->Data;
		if (!FMath::IsFinite(Request.ToeStation)) return Refuse(LOCTEXT("TurnoutNoStation", "The station of the turnout is not a number."));
		if (FMath::Abs(Like.GaugeMeters - Plan.Values.Gauge) > 1e-6)
			return Refuse(FText::Format(LOCTEXT("TurnoutGauge", "The turnout has a gauge of {0} mm, the track has {1} mm."), Number(Plan.Values.Gauge * 1000, 1), Number(Like.GaugeMeters * 1000, 1)));
		Length = View->Track->GetHorizontalLength();
		const double Needed = Plan.Values.ThroughLength;
		Plan.From = Request.bTowardsEnd ? Request.ToeStation : Request.ToeStation - Needed;
		Plan.To = Plan.From + Needed;
		if (Plan.From > Length + SamePlace || Plan.To < -SamePlace) return Refuse(LOCTEXT("TurnoutOutside", "The turnout would not touch the track. Choose a place on it or at one of its ends."));

		// Only an open end can be made longer. The tool never joins tracks by itself.
		const double InFront = Plan.From < -SamePlace ? -Plan.From : 0, Behind = Plan.To > Length + SamePlace ? Plan.To - Length : 0;
		for (const auto& [Over, End] : {MakeTuple(InFront, ERailwayTrackEnd::Start), MakeTuple(Behind, ERailwayTrackEnd::End)})
			if (const FText Why = Over > 0 ? WhyNotClear({Request.Track, End}) : FText(); !Why.IsEmpty()) return Refuse(Why);
			else if (const auto& Joint = Plan.Joints[int32(End)]; Over > 0 && Joint)
			{
				const auto Partner = LookAt(Joint->Partner);
				return Refuse(FText::Format(LOCTEXT("TurnoutReaches", "The turnout would reach {0} m into '{1}'. Join both tracks first or move it."), Number(Over, 3), Partner ? Partner->Name : FText::FromString(Joint->Partner.ToString())));
			}
		const bool bBehindEnd = Behind > 0 && Plan.From >= Length - SamePlace, bBeforeStart = InFront > 0 && Plan.To <= SamePlace;
		Plan.bAtEnd = bBehindEnd || bBeforeStart;
		if (Plan.bAtEnd)
		{
			const auto End = bBehindEnd ? ERailwayTrackEnd::End : ERailwayTrackEnd::Start;
			(bBehindEnd ? Plan.EndAtFrom : Plan.EndAtTo) = FRailwayTrackEnd{Request.Track, End};
			Through = MakeStraight(View->Leaving(End), Needed, Desc);
			if (bBehindEnd != Request.bTowardsEnd)
			{
				const auto Built = Build(Through);
				const auto Turned = Built ? Railway::Edit::Reverse(Through, *Built) : Railway::Edit::FChanged();
				if (!Built || !Turned.IsValid()) return Refuse(LOCTEXT("ChangeNotBuilt", "The new geometry is not valid. Nothing was changed."));
				Through = Turned.Track;
			}
		}
		else
		{
			Cut = Railway::Edit::CutInterval(Desc, *View->Track, FMath::Max(Plan.From, 0.), FMath::Min(Plan.To, Length), NewId);
			if (!Cut->IsValid()) return Refuse(RailwayTrackText::Errors(Cut->Issues));
			if (InFront == 0) Plan.From = Cut->From;
			if (Behind == 0) Plan.To = Cut->To;
			for (const auto& E : Cut->Inside.Horizontal)
				if (E.Type != EHorizontalElementType::Straight) return Refuse(LOCTEXT("TurnoutCurve", "The turnout would lie in a curve or transition. This version can only insert it in a straight."));
			if (Cut->Inside.Profile.size() != 2) return Refuse(LOCTEXT("TurnoutVertical", "The turnout would lie in a vertical curve. This version can only insert it where the gradient is constant."));
			for (auto& C : Cut->Inside.Cant)
			{
				if (FMath::Abs(C.Cant) > 1e-9) return Refuse(LOCTEXT("TurnoutCant", "The track has cant inside of the turnout. This version can only insert it where there is none."));
				C.Cant = 0;
			}
			Through = Cut->Inside;
			Inside = Cut->InsideMap;
			if (InFront > 0 || Behind > 0)
			{
				const auto Longer = Railway::Edit::Lengthen(Through, InFront, Behind);
				if (!Longer.IsValid()) return Refuse(RailwayTrackText::Errors(Longer.Issues));
				Through = Longer.Track;
				Inside = Railway::Edit::Chain(Inside, Longer.Map);
			}
			if (!Request.bTowardsEnd)
			{
				const auto Built = Build(Through);
				const auto Turned = Built ? Railway::Edit::Reverse(Through, *Built) : Railway::Edit::FChanged();
				if (!Built || !Turned.IsValid()) return Refuse(LOCTEXT("ChangeNotBuilt", "The new geometry is not valid. Nothing was changed."));
				Through = Turned.Track;
				Inside = Railway::Edit::Chain(Inside, Turned.Map);
			}
		}
		if (InFront + Behind > 0) Plan.Notes.Add(FText::Format(LOCTEXT("TurnoutLonger", "The turnout goes {0} m beyond the open end of '{1}'."), Number(InFront + Behind, 3), Stored->DisplayName));
		const auto &Start = Through.Profile.front(), &Last = Through.Profile.back();
		Place = {{Through.StartPosition.X, Through.StartPosition.Y}, Through.StartHeading, Start.Elevation, (Last.Elevation - Start.Elevation) / (Last.Station - Start.Station), Like.CantReferenceWidthMeters, Like.GaugeMeasurementDepthMeters};
	}

	auto& Turnout = Plan.Turnout;
	if (!Turnouts::Unreal::MakeStoredTurnout(*Definition, Request.Hand, Place, Turnout, Findings)) return Refuse(AddErrors(Findings));
	Turnout.DisplayName = Request.Name;
	for (int32 N = TurnoutViews.Num() + 1; Turnout.DisplayName.IsEmptyOrWhitespace(); ++N)
	{
		const FText Name = FText::Format(LOCTEXT("TurnoutName", "Turnout {0}"), FText::AsNumber(N, &FNumberFormattingOptions::DefaultNoGrouping()));
		if (!TurnoutViews.ContainsByPredicate([&Name](const auto& V) { return V.Data.DisplayName.EqualTo(Name); })) Turnout.DisplayName = Name;
	}
	if (Request.Track.IsNone())
	{
		CheckNewTurnout(Plan, *Definition);
		return Plan;
	}

	// The main track decides everything that both paths share. The definition only gives the branch.
	auto& Main = Turnout.Paths[0].Data;
	auto& Branch = Turnout.Paths[1].Data;
	Unreal::FromDesc(Through, Main);
	for (auto* Data : {&Main, &Branch})
	{
		Data->GaugeMeters = Like.GaugeMeters;
		Data->CantReferenceWidthMeters = Like.CantReferenceWidthMeters;
		Data->GaugeMeasurementDepthMeters = Like.GaugeMeasurementDepthMeters;
		Data->Track = Like.Track;
		Data->Rule = Like.Rule;
	}
	// The heights of a branch in a gradient are calculated for the centre line. Without cant the pivot has no effect.
	if (!Branch.CantPoints.ContainsByPredicate([](const auto& C) { return C.CantMeters != 0; })) Branch.CantPivot = Like.CantPivot;
	Branch.StartPositionMeters = Main.StartPositionMeters;
	Branch.StartHeadingRadians = Main.StartHeadingRadians;
	Branch.ProfilePoints[0].ElevationMeters = Main.ProfilePoints[0].ElevationMeters;

	const auto& Old = *Plan.Base;
	if (Cut)
	{
		TSet<FGuid> Used;
		int32 Element = 0;
		const auto AddRest = [&](const FTrackAlignmentDesc& Desc, const std::vector<FStationPiece>& Map, int32 First)
		{
			auto& Rest = Plan.Rests.Add_GetRef(Old);
			Unreal::FromDesc(Desc, Rest.Data);
			RailwayTrackVisuals::Carry({{Old, Length, Map}}, Rest, Railway::Edit::LengthOf(Desc), Plan.Notes);
			if (Plan.Rests.Num() > 1)
			{
				Rest.Data.SegmentId = URailwayTrackGeometryDefinition::NewTrackId();
				Rest.DisplayName = PieceName(Old.DisplayName, Views);
			}
			CutSections(Old, First, Rest, Used);
			return Rest.Data.SegmentId;
		};
		// The rests come last: a place exactly at a border belongs to the track, not to the turnout.
		Plan.Moved.Add({Request.Track, Main.SegmentId, ToArray(Inside)});
		if (Cut->Before)
		{
			const FName Id = AddRest(*Cut->Before, Cut->BeforeMap, 0);
			Plan.EndAtFrom = FRailwayTrackEnd{Id, ERailwayTrackEnd::End};
			Plan.Moved.Add({Request.Track, Id, ToArray(Cut->BeforeMap)});
		}
		if (Cut->After)
		{
			const FName Id = AddRest(*Cut->After, Cut->AfterMap, Old.Data.HorizontalElements.Num() - int32(Cut->After->Horizontal.size()));
			Plan.EndAtTo = FRailwayTrackEnd{Id, ERailwayTrackEnd::Start};
			Plan.Moved.Add({Request.Track, Id, ToArray(Cut->AfterMap)});
		}
		for (const auto& Section : Old.Sections)
			if (!Used.Contains(Section.SectionId)) Plan.Notes.Add(FText::Format(LOCTEXT("TurnoutSection", "The section '{0}' lies completely inside of the turnout and disappears."), Section.DisplayName));
		if (Old.VisualChanges.ContainsByPredicate([&](const auto& C) { return C.StationMeters > Plan.From + FRailwayStoredTrack::MinVisualDistance && C.StationMeters < Plan.To - FRailwayStoredTrack::MinVisualDistance; }))
			Plan.Notes.Add(FText::Format(LOCTEXT("TurnoutVisual", "Changes of the construction of '{0}' inside of the turnout disappear."), Old.DisplayName));
	}
	CheckNewTurnout(Plan, *Definition);
	return Plan;
}

void URailwayTrackEditing::CheckNewTurnout(FRailwayTurnoutInsertPlan& Plan, const URailwayTurnoutDefinition& Definition)
{
	TArray<FString> Problems;
	Unreal::CheckStoredTurnout(Plan.Turnout, Problems);
	for (const FString& Problem : Problems) Plan.Problems.Add(FText::Format(LOCTEXT("TurnoutInvalid", "The turnout is not possible here: {0}"), FText::FromString(Problem)));
	if (!Plan.IsValid()) return;
	FRailwayFindings Findings;
	const auto Difference = Turnouts::Unreal::CompareWithDefinition(Plan.Turnout, Definition, Findings);
	if (!Difference || Difference->bDiffers)
	{
		TArray<FText> All;
		for (const auto& F : Findings.Items) All.Add(F.Message);
		Plan.Problems.Add(FText::Format(LOCTEXT("TurnoutDiffers", "The turnout would not fit its definition. {0}"), FText::Join(INVTEXT(" "), All)));
		return;
	}
	// Parts do not change the paths, and a definition can be corrected later. So this is no reason to refuse.
	FRailwayFindings Parts;
	Turnouts::Unreal::CheckTurnout(Plan.Turnout, Parts);
	if (Parts.HasErrors()) Plan.Notes.Add(FText::Format(LOCTEXT("TurnoutParts", "The definition of the turnout is not complete: {0}"), AddErrors(Parts)));

	// Every border with its neighbour, before anything is touched.
	const auto Compare = [&](const FRailwayEndView& A, const FRailwayEndView& B)
	{
		if (const FText Why = WhyNotMeeting(A, B); !Why.IsEmpty()) Plan.Problems.Add(FText::Format(LOCTEXT("TurnoutBorder", "'{0}' and '{1}' would not fit together. {2}"), A.Name, B.Name, Why));
	};
	for (const bool bAtFrom : {true, false})
	{
		const auto Port = MakeView(Plan.Turnout, Plan.PortAt(bAtFrom).Port);
		if (const auto& End = bAtFrom ? Plan.EndAtFrom : Plan.EndAtTo)
		{
			const auto* Rest = Plan.bAtEnd ? &*Plan.Base : Plan.Rests.FindByPredicate([&End](const auto& R) { return R.Data.SegmentId == End->Track; });
			FTrackAlignmentDesc Desc;
			TArray<FText> Errors;
			const auto Built = Rest && Unreal::ToDesc(Rest->Data, Desc, Errors) ? Build(Desc) : nullptr;
			if (Built) Compare(Port, MakeView(*Rest, *Built, End->End));
			else Plan.Problems.Add(LOCTEXT("TurnoutRest", "The rest of the track would not be valid."));
		}
		else if (const FText Why = Plan.Base && !Plan.bAtEnd ? WhyNotClear({Plan.Request.Track, bAtFrom ? ERailwayTrackEnd::Start : ERailwayTrackEnd::End}) : FText(); !Why.IsEmpty())
			Plan.Problems.Add(Why); // the turnout would take the place of this end
		else if (Plan.Base && !Plan.bAtEnd)
			if (const auto& Joint = Plan.Joints[int32(bAtFrom ? ERailwayTrackEnd::Start : ERailwayTrackEnd::End)])
			{
				const auto Old = LookAt({Plan.Request.Track, bAtFrom ? ERailwayTrackEnd::Start : ERailwayTrackEnd::End}), Partner = LookAt(Joint->Partner);
				if (Old && Partner && WhyNotMeeting(*Old, *Partner).IsEmpty()) Compare(Port, *Partner);
			}
	}
}

bool URailwayTrackEditing::InsertTurnout(const FRailwayTurnoutInsertPlan& Plan, FText& Error, FName* OutTurnout)
{
	if (!CanChange(Error)) return false;
	if (!Plan.IsValid())
	{
		Error = FText::Format(LOCTEXT("InsertRefused", "The turnout cannot be inserted. {0}"), FText::Join(INVTEXT(" "), Plan.Problems));
		return false;
	}
	if (!Plan.Route.IsValid() || Plan.Route.Get() != Route())
	{
		Error = LOCTEXT("InsertOtherRoute", "This plan was made for another route, so it was not carried out. Plan the turnout again in the open route.");
		return false;
	}
	if (!FRailwayTurnoutPlanSeal::IsIntact(Plan))
	{
		Error = LOCTEXT("InsertChanged", "This plan is not what was calculated, so it was not carried out. Plan the turnout again with the new values.");
		return false;
	}
	const FName Track = Plan.Request.Track;
	const auto IsCurrent = [&]
	{
		const auto* Definition = Plan.Request.Definition.LoadSynchronous();
		FRailwayFindings Findings;
		Turnouts::FTurnoutPathValues Values;
		Turnouts::FTurnoutPartValues Parts;
		if (!Definition || !Turnouts::Unreal::ToValues(*Definition, 0, Values, Parts, Findings) || !SameValues(Values, Plan.Values)) return false;
		if (FindTurnout(Plan.Turnout.TurnoutId)) return false; // carried out already
		if (Track.IsNone()) return true;
		const auto* View = Find(Track);
		const auto* Stored = View ? View->Stored() : nullptr;
		return Stored && Plan.Base && View->Asset.Get() == Plan.Asset.Get() && FRailwayStoredTrack::StaticStruct()->CompareScriptStruct(Stored, &*Plan.Base, 0)
			&& SameJoint(Plan.Joints[0], JointAt({Track, ERailwayTrackEnd::Start})) && SameJoint(Plan.Joints[1], JointAt({Track, ERailwayTrackEnd::End}));
	};
	if (Plan.Turnout.TurnoutId.IsNone() || !IsCurrent())
	{
		Error = LOCTEXT("InsertOutdated", "The track, its connections or the turnout definition were changed in the meantime, so the preview does not fit any more. Nothing was changed.");
		return false;
	}
	// The comparison only sees what the plan knows. What else would forbid a new plan now forbids this one too, for example a second connection.
	if (const auto Now = CalculateTurnout(Plan.Request); !Now.IsValid())
	{
		Error = FText::Format(LOCTEXT("InsertRefused", "The turnout cannot be inserted. {0}"), FText::Join(INVTEXT(" "), Now.Problems));
		return false;
	}
	bool bNew = false;
	auto* Asset = Track.IsNone() ? TargetAsset(Error, bNew) : Find(Track)->Asset.Get();
	if (!Asset) return false;

	FEdit Edit(*this, LOCTEXT("InsertTurnoutUndo", "Insert Turnout"));
	if (bNew) Edit.Created = Asset;
	Edit.Notes = Plan.Notes;
	Edit.Touch(Asset);
	Asset->Turnouts.Add(Plan.Turnout);
	if (!Track.IsNone() && !Plan.bAtEnd)
	{
		const int32 Index = Asset->Tracks.IndexOfByPredicate([Track](const auto& T) { return T.Data.SegmentId == Track; });
		Asset->Tracks.RemoveAt(Index);
		Asset->Tracks.Insert(Plan.Rests, Index);
		Edit.MoveEnds([&](FRailwayJointEnd& End)
		{
			if (End.IsPort() || End.Track != Track) return true;
			const bool bStart = End.End == ERailwayTrackEnd::Start;
			// With a rest on this side its far end is the old one. Without a rest the port is in its place.
			if (!(bStart ? Plan.EndAtFrom : Plan.EndAtTo)) End = Plan.PortAt(bStart);
			else if (!bStart) End.Track = Plan.EndAtTo->Track;
			return true;
		});
	}
	FRailwayJointPairs New;
	if (Plan.EndAtFrom) New.Emplace(*Plan.EndAtFrom, Plan.PortAt(true));
	if (Plan.EndAtTo) New.Emplace(*Plan.EndAtTo, Plan.PortAt(false));
	Edit.Join(New);
	if (!Edit.Finish(Error)) return false;
	if (OutTurnout) *OutTurnout = Plan.Turnout.TurnoutId;
	if (!Plan.Moved.IsEmpty()) OnStationsChanged.Broadcast(Plan.Moved);
	return true;
}

FRailwayTurnoutRemovePlan URailwayTrackEditing::PlanRemoveTurnout(FName TurnoutId)
{
	FRailwayTurnoutRemovePlan Plan;
	Plan.Turnout = TurnoutId;
	const auto Refuse = [&Plan](const FText& Why) { Plan.Problems.Add(Why); return Plan; };
	const auto* View = FindTurnout(TurnoutId);
	if (!View) return Refuse(LOCTEXT("TurnoutGone", "The turnout does not exist."));
	const auto* Path = FindPath(View->Data, RailwayTurnoutNames::Through);
	FRailwayStoredTrack Main;
	FJoined Middle;
	if (Path)
	{
		Main.Data = Path->Data;
		Main.Data.SegmentId = URailwayTrackGeometryDefinition::NewTrackId();
		Main.DisplayName = NewName();
	}
	if (!Path || !View->Problems.IsEmpty() || !Middle.Set(Main)) return Refuse(FText::Format(LOCTEXT("TurnoutDamaged", "The saved paths of '{0}' are damaged or of a type that this version does not know, so they cannot become track again. It can only be deleted with a gap."), View->Name()));
	const double Length = Middle.Track->GetHorizontalLength();
	const auto PortOf = [&](FName Name) { return FRailwayJointEnd(FRailwayTurnoutPort{TurnoutId, Name}); };

	/** What lies behind Toe and Through. */
	struct FSide { FRailwayJointEnd Port; TOptional<FRailwayTrackEnd> End; FJoined Track; bool bOther = false; };
	FSide Sides[2];
	for (int32 I = 0; I < 2; ++I)
	{
		auto& Side = Sides[I];
		Side.Port = PortOf(I == 0 ? RailwayTurnoutNames::Toe : RailwayTurnoutNames::Through);
		// With damaged connections nobody can say which track goes on here.
		if (const FText Why = WhyNotClear(Side.Port); !Why.IsEmpty()) return Refuse(Why);
		const auto* Joint = JointAt(Side.Port);
		if (!Joint) continue;
		if (const FText Why = WhyNotClear(Joint->Partner); !Why.IsEmpty()) return Refuse(Why);
		const auto* Neighbour = Joint->Partner.IsPort() ? nullptr : Find(Joint->Partner.Track);
		const auto* Stored = Neighbour ? Neighbour->Stored() : nullptr;
		if (Stored && Side.Track.Set(*Stored)) Side.End = FRailwayTrackEnd{Joint->Partner.Track, Joint->Partner.End};
		else Side.bOther = true; // another turnout, or a track that is not valid
	}
	// The track that ends at the turnout goes on. If both or none do, it is the one at Toe.
	const auto Ends = [](const FSide& S) { return S.End && S.End->End == ERailwayTrackEnd::End; };
	const int32 KeptSide = !Sides[0].End || (Sides[1].End && !Ends(Sides[0]) && Ends(Sides[1])) ? 1 : 0;
	FSide &Kept = Sides[KeptSide], &Far = Sides[1 - KeptSide];
	const bool bRing = Kept.End && Far.End && Kept.End->Track == Far.End->Track;

	const auto Rename = [&](const FRailwayJointEnd& From, const TOptional<FRailwayJointEnd>& To) { Plan.Ends.Emplace(From, To); };
	const auto Renamed = [&](const FRailwayJointEnd& End) -> TOptional<FRailwayJointEnd>
	{
		const auto* New = Plan.Ends.FindByPredicate([&End](const auto& E) { return E.Key == End; });
		return New ? New->Value : TOptional<FRailwayJointEnd>(End);
	};
	const auto SetVisuals = [&](const FJoined& Source, FRailwayStoredTrack& Track)
	{
		const auto& S = Source.Sources;
		const double NewLength = Source.Track->GetHorizontalLength();
		if (S.Num() == 1) RailwayTrackVisuals::Carry({{S[0].Track, S[0].Length, S[0].Map}}, Track, NewLength, Plan.Notes);
		else if (S.Num() == 2) RailwayTrackVisuals::Carry({{S[0].Track, S[0].Length, S[0].Map}, {S[1].Track, S[1].Length, S[1].Map}}, Track, NewLength, Plan.Notes);
		else RailwayTrackVisuals::Carry({{S[0].Track, S[0].Length, S[0].Map}, {S[1].Track, S[1].Length, S[1].Map}, {S[2].Track, S[2].Length, S[2].Map}}, Track, NewLength, Plan.Notes);
	};
	const auto AddMoved = [&](const FJoined& Source)
	{
		for (const auto& S : Source.Sources)
			Plan.Moved.Add({S.Track.Data.SegmentId == Main.Data.SegmentId ? Path->Data.SegmentId : S.Track.Data.SegmentId, Source.Stored.Data.SegmentId, ToArray(S.Map)});
		for (const auto& P : View->Data.Paths)
			if (&P != Path) Plan.Moved.Add({P.Data.SegmentId});
	};

	FText Why;
	const auto TryJoin = [&]
	{
		FJoined New = Kept.Track;
		const auto End = Kept.End->End;
		// The construction beside the turnout goes on, and the parallel group must not get lost.
		for (auto* T : {&Middle.Stored, &Middle.Sources[0].Track})
		{
			T->Visual = Kept.Track.Stored.VisualAt(End);
			T->ParallelGroup = Kept.Track.Stored.ParallelGroup;
			T->ParallelOffsetMeters = Kept.Track.Stored.ParallelOffsetMeters;
		}
		// Seen from the path: its start is at Toe.
		if (!New.Add(End, Middle, KeptSide == 0 ? ERailwayTrackEnd::Start : ERailwayTrackEnd::End, Why)) return false;
		if (Far.End && !bRing && !New.Add(End, Far.Track, Far.End->End, Why)) return false;
		const FRailwayJointEnd NewEnd(Kept.End->Track, End);
		Plan.Ends.Reset();
		Rename(Kept.Port, {});
		if (bRing) Rename(Far.Port, NewEnd); // its partner is the other end of the same track
		else
		{
			Rename(NewEnd, {});
			if (Far.End)
			{
				Rename(Far.Port, {});
				Rename(*Far.End, {});
				Rename({Far.End->Track, Other(Far.End->End)}, NewEnd);
			}
		}
		if (bRing) Rename(NewEnd, {});
		for (const auto& P : View->Ports)
			if (!Plan.Ends.ContainsByPredicate([&](const auto& E) { return E.Key == PortOf(P.Key); })) Rename(PortOf(P.Key), {});
		// The added track may have moved by some micrometres. That must not open its other connection.
		TArray<const URailwayTrackGeometryDefinition*> All = Loaded();
		bool bFits = true;
		Unreal::ForEachJoint(All, [&](const auto&, const FGuid&, const FRailwayJointEnd& A, const FRailwayJointEnd& B)
		{
			const auto NewA = Renamed(A), NewB = Renamed(B);
			if (!NewA || !NewB) return;
			const auto IsNew = [&](const FRailwayJointEnd& E) { return !E.IsPort() && E.Track == Kept.End->Track; };
			if (!IsNew(*NewA) && !IsNew(*NewB)) return;
			const auto Now = [&](const FRailwayJointEnd& E) { return IsNew(E) ? TOptional<FRailwayEndView>(MakeView(New.Stored, *New.Track, E.End)) : LookAt(E); };
			const auto OldA = LookAt(A), OldB = LookAt(B), X = Now(*NewA), Y = Now(*NewB);
			if (!OldA || !OldB || !X || !Y || !WhyNotMeeting(*OldA, *OldB).IsEmpty()) return;
			if (const FText Torn = WhyNotMeeting(*X, *Y); !Torn.IsEmpty())
			{
				Why = Torn;
				bFits = false;
			}
		});
		if (!bFits) return false;
		Plan.Track = New.Stored;
		SetVisuals(New, Plan.Track);
		if (Far.End && !bRing) Plan.Joined = Far.End->Track;
		AddMoved(New);
		return true;
	};
	if (Kept.End && !Sides[0].bOther && !Sides[1].bOther && TryJoin())
	{
		const FText Name = Plan.Track.DisplayName;
		if (bRing) Plan.Notes.Add(FText::Format(LOCTEXT("RemovedRing", "'{0}' is a ring again. Its ends are connected at the place of the turnout."), Name));
		else if (Far.End) Plan.Notes.Add(FText::Format(LOCTEXT("RemovedBoth", "'{0}' goes through the place of the turnout again. '{1}' is now a part of it."), Name, Far.Track.Stored.DisplayName));
		else Plan.Notes.Add(FText::Format(LOCTEXT("RemovedOne", "'{0}' has the track of the turnout as a part now, {1} m long, and ends there."), Name, Number(Length, 3)));
		return Plan;
	}

	// The through path stays a track of its own, in the direction of its neighbours.
	const bool bNeighbours = Sides[0].End || Sides[1].End || Sides[0].bOther || Sides[1].bOther;
	Plan.Ends.Reset();
	Plan.Moved.Reset();
	Plan.bOwnTrack = Plan.bIsNew = true;
	Middle.Set(Main);
	const bool bTurn = Sides[0].End ? !Ends(Sides[0]) : Ends(Sides[1]);
	if (bTurn && !Middle.Turn()) return Refuse(LOCTEXT("JoinTurn", "The second track cannot be turned around."));
	if (Kept.End)
	{
		const auto& Beside = Kept.Track.Stored;
		for (auto* T : {&Middle.Stored, &Middle.Sources[0].Track}) T->Visual = Beside.VisualAt(Kept.End->End);
		if (!Far.End || (Far.Track.Stored.ParallelGroup == Beside.ParallelGroup && Far.Track.Stored.ParallelOffsetMeters == Beside.ParallelOffsetMeters))
		{
			Middle.Stored.ParallelGroup = Beside.ParallelGroup;
			Middle.Stored.ParallelOffsetMeters = Beside.ParallelOffsetMeters;
		}
	}
	Plan.Track = Middle.Stored;
	SetVisuals(Middle, Plan.Track);
	for (const auto& P : View->Ports) Rename(PortOf(P.Key), {});
	for (auto& E : Plan.Ends)
		if (E.Key == Sides[0].Port || E.Key == Sides[1].Port) E.Value = FRailwayJointEnd(Main.Data.SegmentId, (E.Key == Sides[0].Port) != bTurn ? ERailwayTrackEnd::Start : ERailwayTrackEnd::End);
	AddMoved(Middle);
	if (!Why.IsEmpty()) Plan.Notes.Add(FText::Format(LOCTEXT("RemovedOwnWhy", "The main track of the turnout is now the track '{0}', connected with its neighbours. They cannot be joined: {1}"), Main.DisplayName, Why));
	else Plan.Notes.Add(FText::Format(bNeighbours ? LOCTEXT("RemovedOwn", "The main track of the turnout is now the track '{0}', connected with its neighbours.") : LOCTEXT("RemovedFree", "The main track of the turnout is now the track '{0}'."), Main.DisplayName));
	return Plan;
}

bool URailwayTrackEditing::RemoveTurnout(FName TurnoutId, FText& Error, FName* OutTrack)
{
	if (!CanChange(Error)) return false;
	const auto Plan = PlanRemoveTurnout(TurnoutId);
	if (!Plan.IsValid())
	{
		Error = FText::Join(INVTEXT(" "), Plan.Problems);
		return false;
	}
	const FName Id = Plan.Track.Data.SegmentId;
	auto* Asset = FindTurnout(TurnoutId)->Asset.Get();
	auto* Target = Plan.bIsNew ? Asset : Find(Id)->Asset.Get();
	auto* Second = Plan.Joined.IsNone() ? nullptr : Find(Plan.Joined)->Asset.Get();
	FEdit Edit(*this, LOCTEXT("RemoveTurnoutUndo", "Remove Turnout"));
	Edit.Notes = Plan.Notes;
	Edit.Touch(Asset);
	Edit.Touch(Target);
	if (Plan.bIsNew) Target->Tracks.Add(Plan.Track);
	else *Target->FindTrack(Id) = Plan.Track;
	// Joints first: they are looked up in the assets of tracks and turnouts that go.
	Edit.MoveEnds([&](FRailwayJointEnd& End)
	{
		if (const auto* New = Plan.Ends.FindByPredicate([&End](const auto& E) { return E.Key == End; }))
		{
			if (!New->Value) return false;
			End = *New->Value;
		}
		return !(End.IsPort() && End.Port.Turnout == TurnoutId);
	});
	if (Second)
	{
		Edit.Touch(Second);
		Second->Tracks.RemoveAll([&](const auto& T) { return T.Data.SegmentId == Plan.Joined; });
	}
	Asset->Turnouts.RemoveAll([&](const auto& T) { return T.TurnoutId == TurnoutId; });
	if (!Edit.Finish(Error)) return false;
	if (OutTrack) *OutTrack = Id;
	OnStationsChanged.Broadcast(Plan.Moved);
	return true;
}

bool URailwayTrackEditing::DeleteTurnout(FName TurnoutId, FText& Error)
{
	if (!CanChange(Error)) return false;
	const auto* View = FindTurnout(TurnoutId);
	if (!View)
	{
		Error = LOCTEXT("TurnoutGone", "The turnout does not exist.");
		return false;
	}
	TArray<FRailwayStationChange> Moved;
	for (const auto& Path : View->Data.Paths) Moved.Add({Path.Data.SegmentId});
	auto* Asset = View->Asset.Get();
	FEdit Edit(*this, LOCTEXT("DeleteTurnoutUndo", "Delete Turnout"));
	Edit.Touch(Asset);
	Edit.MoveEnds([TurnoutId](FRailwayJointEnd& End) { return !(End.IsPort() && End.Port.Turnout == TurnoutId); });
	Asset->Turnouts.RemoveAll([&](const auto& T) { return T.TurnoutId == TurnoutId; });
	if (!Edit.Finish(Error)) return false;
	OnStationsChanged.Broadcast(Moved);
	return true;
}

#undef LOCTEXT_NAMESPACE
