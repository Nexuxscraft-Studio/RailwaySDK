#include "TrackUnreal/RailwayTrackGeometryDefinition.h"
#include "RailwayVisualDefinitions.h"
#include "Serialization/CustomVersion.h"
#include "TrackUnreal/RailwayTrackConversion.h"
#include "TrackUnreal/RailwayTrackJoints.h"

namespace
{
struct FRailwayTrackGeometryVersion
{
	static inline const FGuid Guid{0x8c41f2a7, 0x1d5e4f60, 0xb37a90e2, 0x4417c9d3};
	static constexpr int32 First = 1;
};
// Own GUID: the engine refuses a file with a higher version of a GUID it knows, so older builds of the SDK would lose sight of the tracks.
// An unknown GUID is only a warning. They open the file, see SchemaVersion and refuse to change it.
struct FRailwayTrackConstructionsVersion
{
	static inline const FGuid Guid{0x6e2f94b1, 0x47c08d3a, 0x91be56f7, 0x2ad3c805};
	static constexpr int32 VisualChanges = 1;
};
// The same again for schema 3.
struct FRailwayTrackTurnoutsVersion
{
	static inline const FGuid Guid{0xd15a7e38, 0x02c94bf6, 0x8e617d2b, 0x5fb0c49a};
	static constexpr int32 Turnouts = 1;
};
FCustomVersionRegistration RegisterTrackGeometryVersion(FRailwayTrackGeometryVersion::Guid, FRailwayTrackGeometryVersion::First, TEXT("RailwayTrackGeometryDefinition"));
FCustomVersionRegistration RegisterTrackConstructionsVersion(FRailwayTrackConstructionsVersion::Guid, FRailwayTrackConstructionsVersion::VisualChanges, TEXT("RailwayTrackGeometryConstructions"));
FCustomVersionRegistration RegisterTrackTurnoutsVersion(FRailwayTrackTurnoutsVersion::Guid, FRailwayTrackTurnoutsVersion::Turnouts, TEXT("RailwayTrackGeometryTurnouts"));

FName NewSegmentId(const TCHAR* Prefix)
{
	return FName(Prefix + FGuid::NewGuid().ToString(EGuidFormats::Short).Replace(TEXT("-"), TEXT("m")));
}
}

TArray<FRailwayVisualRange> FRailwayStoredTrack::GetVisualRanges(double LengthMeters) const
{
	TArray<FRailwayVisualRange> Result{{0, LengthMeters, Visual, 0}};
	for (const auto& Change : VisualChanges)
	{
		Result.Last().ToMeters = Change.StationMeters;
		Result.Add({Change.StationMeters, LengthMeters, Change.Visual, Change.BlendMeters});
	}
	return Result;
}

FString FRailwayStoredTrack::CheckVisualChanges(double LengthMeters) const
{
	// A sum of stations may be a rounding error away from the limit.
	constexpr double Slack = 1e-9;
	double Used = 0; // end of the transition before
	double Free = 0; // from here a transition can begin. Same rule as in front of a change, so that turned track stays valid.
	for (const auto& Change : VisualChanges)
	{
		const double S = Change.StationMeters, Half = Change.BlendMeters / 2;
		if (!FMath::IsFinite(S) || !FMath::IsFinite(Half) || Half < 0) return TEXT("a change of the construction has no valid station or length");
		if ((Half > 0 && S - Half < Free - Slack) || S < Used + MinVisualDistance - Slack)
			return FString::Printf(TEXT("the change of the construction at %.3f m is too close to the one before or to the start"), S);
		if (S + FMath::Max(Half, MinVisualDistance) > LengthMeters + Slack)
			return FString::Printf(TEXT("the change of the construction at %.3f m is too close to the end"), S);
		Used = S + Half;
		Free = FMath::Max(Used, S + MinVisualDistance);
	}
	return {};
}

URailwayTrackGeometryDefinition::URailwayTrackGeometryDefinition()
{
	SchemaVersion = 3;
}

FName URailwayTrackGeometryDefinition::NewTrackId() { return NewSegmentId(TEXT("trk_")); }
FName URailwayTrackGeometryDefinition::NewTurnoutId() { return NewSegmentId(TEXT("trn_")); }
FName URailwayTrackGeometryDefinition::NewPathId() { return NewSegmentId(TEXT("tpt_")); }

const FRailwayTurnoutPath* URailwayTrackGeometryDefinition::FindPath(FName Id, const FRailwayStoredTurnout** OutTurnout) const
{
	for (const auto& Turnout : Turnouts)
		if (const auto* Path = Turnout.Paths.FindByPredicate([Id](const auto& P) { return P.Data.SegmentId == Id; }))
		{
			if (OutTurnout) *OutTurnout = &Turnout;
			return Path;
		}
	return nullptr;
}

std::shared_ptr<const Railway::Track::FTrackAlignment> URailwayTrackGeometryDefinition::BuildTrack(const FRailwayAlignmentData& Data, FString& Error)
{
	using namespace Railway::Track;
	FTrackAlignmentDesc Desc;
	TArray<FText> Errors;
	if (!Unreal::ToDesc(Data, Desc, Errors))
	{
		Error = Errors.IsEmpty() ? TEXT("Invalid data") : Errors[0].ToString();
		return nullptr;
	}
	FTrackBuildReport Report;
	auto Track = FTrackAlignmentBuilder::Build(Desc, {}, Report);
	if (Track) return Track;
	Error = TEXT("The geometry could not be built");
	for (const auto& Issue : Report.Issues)
		if (Issue.Severity == ETrackIssueSeverity::Error)
		{
			Error = FString::Printf(TEXT("%s at %.3f m: %g (limit %g)"), UTF8_TO_TCHAR(Issue.Field.c_str()), Issue.Station, Issue.Value, Issue.Limit);
			break;
		}
	return nullptr;
}

void URailwayTrackGeometryDefinition::Serialize(FArchive& Ar)
{
	Ar.UsingCustomVersion(FRailwayTrackGeometryVersion::Guid);
	Ar.UsingCustomVersion(FRailwayTrackConstructionsVersion::Guid);
	Ar.UsingCustomVersion(FRailwayTrackTurnoutsVersion::Guid);
#if WITH_EDITOR
	// SchemaVersion must be on disk although it equals the default, see URailwayRouteDefinition.
	if (Ar.IsSaving() && Ar.IsPersistent() && !Ar.IsCooking() && !Ar.IsTransacting() && Ar.DoDelta())
	{
		Ar.ArNoDelta = true;
		Super::Serialize(Ar);
		Ar.ArNoDelta = false;
		return;
	}
#endif
	Super::Serialize(Ar);
}

void URailwayTrackGeometryDefinition::PostLoad()
{
	Super::PostLoad();
	// Schema 1 knows one construction for each track, schema 2 no turnouts. The lists stay empty, which means the same; the file
	// changes only when the user saves. A file of a still newer SDK has this version too, so it keeps its higher SchemaVersion.
	if (GetLinkerCustomVersion(FRailwayTrackTurnoutsVersion::Guid) < FRailwayTrackTurnoutsVersion::Turnouts) SchemaVersion = 3;
	MarkChanged();
}

#if WITH_EDITOR
void URailwayTrackGeometryDefinition::PostEditUndo()
{
	Super::PostEditUndo();
	MarkChanged();
}

void URailwayTrackGeometryDefinition::PostEditChangeProperty(FPropertyChangedEvent& Event)
{
	MarkChanged(); // first, because listeners read the data
	Super::PostEditChangeProperty(Event);
}
#endif

void URailwayTrackGeometryDefinition::ValidateFields(TArray<FText>& Errors) const
{
	const auto Fail = [&Errors](const FString& Text) { Errors.Add(FText::FromString(Text)); };
	if (Route.IsNull()) Fail(TEXT("Route is required."));
	TSet<FName> Ids;
	TSet<FGuid> Elements, SectionIds;
	for (const auto& Track : Tracks)
	{
		const FString Name = Track.Data.SegmentId.ToString();
		bool bUsed = false;
		Ids.Add(Track.Data.SegmentId, &bUsed);
		if (bUsed) Fail(FString::Printf(TEXT("Track ID %s is used twice."), *Name));
		for (const auto& Element : Track.Data.HorizontalElements)
		{
			Elements.Add(Element.ElementId, &bUsed);
			if (bUsed) Fail(FString::Printf(TEXT("Track %s: a segment ID is used twice."), *Name));
		}
		if (!Track.Data.bDeriveStartPoses) Fail(FString::Printf(TEXT("Track %s: segments with own start poses are not supported in this asset."), *Name));
		FString Error;
		if (const auto Built = BuildTrack(Track.Data, Error); !Built) Fail(FString::Printf(TEXT("Track %s: %s."), *Name, *Error));
		else if (const FString Why = Track.CheckVisualChanges(Built->GetHorizontalLength()); !Why.IsEmpty()) Fail(FString::Printf(TEXT("Track %s: %s."), *Name, *Why));
		TArray<TPair<int32, int32>> Ranges;
		for (const auto& Section : Track.Sections)
		{
			SectionIds.Add(Section.SectionId, &bUsed);
			const int32 First = Track.FindElement(Section.FirstElement), Last = Track.FindElement(Section.LastElement);
			if (bUsed || !Section.SectionId.IsValid()) Fail(FString::Printf(TEXT("Track %s: a section ID is missing or used twice."), *Name));
			if (First == INDEX_NONE || Last < First || Ranges.ContainsByPredicate([&](const auto& R) { return First <= R.Value && Last >= R.Key; }))
				Fail(FString::Printf(TEXT("Track %s: section '%s' has no valid range or overlaps another one."), *Name, *Section.DisplayName.ToString()));
			Ranges.Emplace(First, Last);
		}
	}
	TMap<FName, const FRailwayStoredTurnout*> ById;
	for (const auto& Turnout : Turnouts)
	{
		if (!ById.Contains(Turnout.TurnoutId)) ById.Add(Turnout.TurnoutId, &Turnout);
		const FString Name = TEXT("Turnout ") + Turnout.TurnoutId.ToString();
		bool bUsed = false;
		Ids.Add(Turnout.TurnoutId, &bUsed);
		if (Turnout.TurnoutId.IsNone()) Fail(TEXT("A turnout has no ID."));
		else if (bUsed) Fail(Name + TEXT(": the ID is used twice."));
		if (Turnout.Hand > ERailwayTurnoutHand::Left) Fail(Name + TEXT(": the side of the branch is not known to this version of the SDK."));
		TArray<FString> Problems;
		Railway::Track::Unreal::CheckStoredTurnout(Turnout, Problems);
		for (const FString& Problem : Problems) Fail(Name + TEXT(": ") + Problem);
		for (const auto& Path : Turnout.Paths)
		{
			Ids.Add(Path.Data.SegmentId, &bUsed);
			if (bUsed && !Path.Data.SegmentId.IsNone()) Fail(FString::Printf(TEXT("%s: the path ID %s is used twice."), *Name, *Path.Data.SegmentId.ToString()));
			for (const auto& Element : Path.Data.HorizontalElements)
			{
				Elements.Add(Element.ElementId, &bUsed);
				if (bUsed) Fail(Name + TEXT(": a segment ID is used twice."));
			}
		}
	}
	// An end or a port has one partner at most, over both arrays.
	TSet<FGuid> Connected;
	TSet<Railway::Track::Unreal::FRailwayJointEnd> Used;
	const auto Use = [&](const Railway::Track::Unreal::FRailwayJointEnd& End)
	{
		bool bUsed = false;
		Used.Add(End, &bUsed);
		if (bUsed) Fail(End.ToString() + TEXT(" is connected twice."));
	};
	for (const auto& C : Connections)
	{
		bool bUsed = false;
		Connected.Add(C.ConnectionId, &bUsed);
		if (bUsed || !C.ConnectionId.IsValid() || C.TrackA.IsNone() || C.TrackB.IsNone() || (C.TrackA == C.TrackB && C.EndA == C.EndB))
		{
			Fail(TEXT("A connection has no valid ID or ends."));
			continue;
		}
		if (C.EndA > ERailwayTrackEnd::End || C.EndB > ERailwayTrackEnd::End) Fail(TEXT("A connection names an end of a track that this version of the SDK does not know."));
		Use({C.TrackA, C.EndA});
		Use({C.TrackB, C.EndB});
	}
	for (const auto& C : TurnoutConnections)
	{
		bool bUsed = false;
		Connected.Add(C.ConnectionId, &bUsed);
		if (bUsed || !C.ConnectionId.IsValid()) Fail(TEXT("A connection of a turnout has no valid ID, or one that is used twice."));
		const auto* Turnout = ById.FindRef(C.A.Turnout);
		if (!Turnout || !Turnout->HasPort(C.A.Port)) Fail(FString::Printf(TEXT("A connection names the port %s of the turnout %s, which does not exist in this asset."), *C.A.Port.ToString(), *C.A.Turnout.ToString()));
		if (C.Track.IsNone() == !C.B.IsSet())
		{
			Fail(FString::Printf(TEXT("The connection at the port %s of the turnout %s has %s partner."), *C.A.Port.ToString(), *C.A.Turnout.ToString(), C.Track.IsNone() ? TEXT("no") : TEXT("more than one")));
			continue;
		}
		if (C.End > ERailwayTrackEnd::End) Fail(TEXT("A connection of a turnout names an end of a track that this version of the SDK does not know."));
		if (C.A == C.B) Fail(FString::Printf(TEXT("The port %s of the turnout %s is connected with itself."), *C.A.Port.ToString(), *C.A.Turnout.ToString()));
		Use(C.A);
		if (!C.Track.IsNone()) Use({C.Track, C.End});
		else if (!(C.A == C.B)) Use(C.B);
	}
}
