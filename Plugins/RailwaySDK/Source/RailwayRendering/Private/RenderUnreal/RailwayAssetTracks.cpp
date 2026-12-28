#include "RailwayAssetTracks.h"
#include "PreviewVisualCompiler.h"
#include "RailwayVisualDefinitions.h"
#include "UObject/UObjectGlobals.h"

namespace RailwayAssetTracks
{
using namespace Railway::Rendering;

/** Compiled constructions without their meshes and materials, to describe a track to its neighbours. */
struct FLookCache
{
	struct FLook
	{
		FSoftObjectPath Path;
		FVector3d Gauge;
		TWeakObjectPtr<const URailwayTrackVisualDefinition> Definition;
		FCompiledTrackVisualPtr Visual; // null: does not fit
	};
	TArray<FLook> Looks;
	uint32 Epoch = 1; // grows when a definition changes

	static FLookCache& Get()
	{
		static FLookCache Cache;
#if WITH_EDITOR
		static bool bWatching = false;
		if (!bWatching)
		{
			bWatching = true;
			const auto Changed = [](UObject* Object)
			{
				if (!Object || Object->IsA<URailwayTrackGeometryDefinition>() || !Object->IsA<URailwayDefinition>()) return;
				Cache.Looks.Reset();
				++Cache.Epoch;
			};
			FCoreUObjectDelegates::OnObjectPropertyChanged.AddLambda([Changed](UObject* Object, FPropertyChangedEvent&) { Changed(Object); });
			FCoreUObjectDelegates::OnObjectTransacted.AddLambda([Changed](UObject* Object, const FTransactionObjectEvent&) { Changed(Object); });
		}
#endif
		return Cache;
	}

	FCompiledTrackVisualPtr Find(const TSoftObjectPtr<URailwayTrackVisualDefinition>& Visual, const FGaugeParams& Gauge)
	{
		const FSoftObjectPath Path = Visual.ToSoftObjectPath();
		const FVector3d Key(Gauge.Gauge, Gauge.MeasurementDepth, Gauge.CantReferenceWidth);
		if (Looks.RemoveAll([](const FLook& Look) { return !Look.Definition.IsValid(); })) ++Epoch; // for example reloaded
		if (const auto* Known = Looks.FindByPredicate([&](const FLook& Look) { return Look.Path == Path && Look.Gauge == Key; })) return Known->Visual;
		const auto* Definition = Visual.LoadSynchronous();
		if (!Definition) return nullptr; // it may come later
		FRenderReport Report;
		FRailwayResolvedVisualAssets Assets;
		const auto Compiled = CompilePreviewVisual(Definition, Gauge, Report, Assets, true);
		Looks.Add({Path, Key, Definition, Compiled});
		return Compiled;
	}
};

bool SameChanges(const TArray<FRailwayVisualChange>& A, const TArray<FRailwayVisualChange>& B)
{
	if (A.Num() != B.Num()) return false;
	for (int32 I = 0; I < A.Num(); ++I)
		if (A[I].StationMeters != B[I].StationMeters || A[I].BlendMeters != B[I].BlendMeters || A[I].Visual != B[I].Visual) return false;
	return true;
}

/** Stable, so that all tracks and runs agree about the order. */
uint64 KeyOf(FName Id)
{
	uint64 Hash = 14695981039346656037ull;
	for (const TCHAR C : Id.ToString().ToUpper()) Hash = (Hash ^ uint64(C)) * 1099511628211ull;
	return Hash;
}
}

TArray<URailwayTrackVisualDefinition*> FRailwaySurroundings::Definitions() const
{
	TArray<URailwayTrackVisualDefinition*> Result;
	for (const auto& Visual : Visuals)
		if (auto* Definition = Visual.Get()) Result.AddUnique(Definition);
	return Result;
}

TSharedRef<FRailwayAssetTracks> FRailwayAssetTracks::Of(const URailwayTrackGeometryDefinition& Asset)
{
	check(IsInGameThread());
	// The actors keep it alive.
	static TMap<TWeakObjectPtr<const URailwayTrackGeometryDefinition>, TWeakPtr<FRailwayAssetTracks>> All;
	if (const auto* Known = All.Find(&Asset))
		if (const auto Result = Known->Pin()) return Result.ToSharedRef();
	for (auto It = All.CreateIterator(); It; ++It)
		if (!It->Key.IsValid() || !It->Value.IsValid()) It.RemoveCurrent();
	const auto Result = MakeShared<FRailwayAssetTracks>();
	All.Add(&Asset, Result);
	return Result;
}

void FRailwayAssetTracks::Refresh(const URailwayTrackGeometryDefinition& Asset)
{
	if (Revision == Asset.GetRevision()) return;
	Revision = Asset.GetRevision();
	Indices.Reset();
	for (int32 I = 0; I < Asset.Tracks.Num(); ++I)
		if (!Indices.Contains(Asset.Tracks[I].Data.SegmentId)) Indices.Add(Asset.Tracks[I].Data.SegmentId, I);
	for (auto It = Entries.CreateIterator(); It; ++It)
		if (!Indices.Contains(It->Key)) It.RemoveCurrent();
	Connections.Reset();
	for (int32 I = 0; I < Asset.Connections.Num(); ++I)
	{
		const auto& C = Asset.Connections[I];
		const FEnd A{C.TrackA, C.EndA}, B{C.TrackB, C.EndB};
		// An end has one neighbour. Anything else would give both sides different answers.
		if (A == B || !Indices.Contains(A.Track) || !Indices.Contains(B.Track) || Connections.Contains(A) || Connections.Contains(B)) continue;
		Connections.Add(A, I);
		Connections.Add(B, I);
	}
}

std::shared_ptr<const FRailwayAssetTrack> FRailwayAssetTracks::Find(const URailwayTrackGeometryDefinition& Asset, FName Id)
{
	Refresh(Asset);
	const int32* Index = Indices.Find(Id);
	if (!Index) return nullptr;
	auto& Entry = Entries.FindOrAdd(Id);
	if (Entry.Track && Entry.Revision == Revision) return Entry.Track;
	Entry.Revision = Revision;
	const auto& Stored = Asset.Tracks[*Index];
	const bool bSameData = Entry.Track && FRailwayAlignmentData::StaticStruct()->CompareScriptStruct(&Stored.Data, &Entry.Track->Data, 0);
	if (bSameData && Entry.Track->Visual == Stored.Visual && RailwayAssetTracks::SameChanges(Entry.Track->Changes, Stored.VisualChanges)) return Entry.Track;

	auto Track = std::make_shared<FRailwayAssetTrack>();
	Track->Data = Stored.Data;
	if (bSameData)
	{
		Track->Alignment = Entry.Track->Alignment;
		Track->Error = Entry.Track->Error;
	}
	else Track->Alignment = URailwayTrackGeometryDefinition::BuildTrack(Stored.Data, Track->Error);
	Track->Visual = Stored.Visual;
	Track->Changes = Stored.VisualChanges;
	if (Track->Alignment)
	{
		// The editor keeps the changes in order. Damaged data must not hide the whole track.
		const double Length = Track->Alignment->GetHorizontalLength();
		constexpr double Least = FRailwayStoredTrack::MinVisualDistance / 2;
		for (const auto& Range : Stored.GetVisualRanges(Length))
			if (Track->Ranges.IsEmpty() || (Range.FromMeters >= Track->Ranges.Last().FromMeters + Least && Range.FromMeters <= Length - Least)) Track->Ranges.Add(Range);
		if (const FString Why = Stored.CheckVisualChanges(Length); !Why.IsEmpty()) Track->RangeProblem = Why.Left(1).ToUpper() + Why.Mid(1) + TEXT(".");
	}
	Entry.Track = Track;
	Entry.Joined = nullptr;
	return Entry.Track;
}

std::shared_ptr<const Railway::Rendering::FJoinedTrack> FRailwayAssetTracks::Describe(FName Id, FEntry& Entry)
{
	using namespace RailwayAssetTracks;
	auto& Cache = FLookCache::Get();
	if (Entry.Joined && Entry.Epoch == Cache.Epoch) return Entry.Joined;
	const auto& Track = *Entry.Track;
	bool bMissing = false;
	const FGaugeParams Gauge{Track.Data.GaugeMeters, Track.Data.GaugeMeasurementDepthMeters, Track.Data.CantReferenceWidthMeters};
	auto Simple = std::make_shared<FCompiledTrackVisual>();
	Simple->Gauge = Gauge;
	std::vector<FVisualSpan> Spans;
	for (const auto& Range : Track.Ranges)
	{
		FCompiledTrackVisualPtr Visual = Range.Visual.IsNull() ? nullptr : Cache.Find(Range.Visual, Gauge);
		bMissing |= !Range.Visual.IsNull() && !Range.Visual.Get();
		FRenderReport Report;
		if (!Visual || !FitsTrackLength(*Track.Alignment, *Visual, Report)) Visual = Simple;
		Spans.push_back({Range.FromMeters, 0, Visual});
	}
	Entry.Epoch = bMissing ? 0 : Cache.Epoch; // a missing definition can be restored without an event
	auto Joined = std::make_shared<const FJoinedTrack>(DescribeTrack(*Track.Alignment, Spans, KeyOf(Id)));
	// Keep the object if a change of a definition had no influence.
	if (!Entry.Joined || !(*Entry.Joined == *Joined)) Entry.Joined = MoveTemp(Joined);
	return Entry.Joined;
}

FRailwaySurroundings FRailwayAssetTracks::Surround(const URailwayTrackGeometryDefinition& Asset, FName Id, const TSet<FSoftObjectPath>* Requested, TArray<FSoftObjectPath>* Missing)
{
	using namespace Railway::Rendering;
	FRailwaySurroundings Result;
	TArray<FName> Ids{Id};
	for (int32 I = 0; I < Ids.Num(); ++I)
	{
		const auto Track = Find(Asset, Ids[I]);
		if (!Track || !Track->Alignment)
		{
			Result.Values.Tracks.emplace_back(); // nothing is shown there
			Result.Tracks.Add(nullptr);
			continue;
		}
		bool bReady = true;
		for (const auto& Range : Track->Ranges)
		{
			if (Range.Visual.IsNull()) continue;
			Result.Visuals.AddUnique(Range.Visual);
			if (!Missing) continue;
			TArray<FSoftObjectPath> Needed;
			AddVisualDependencies(Range.Visual, Needed);
			for (const auto& Path : Needed)
				if (!Requested->Contains(Path))
				{
					Missing->AddUnique(Path);
					bReady = false;
				}
		}
		const FEnd Start{Ids[I], ERailwayTrackEnd::Start}, End{Ids[I], ERailwayTrackEnd::End};
		// A track without neighbours needs no description for the others.
		if (I == 0 && !Connections.Contains(Start) && !Connections.Contains(End)) break;
		if (!bReady)
		{
			if (I == 0) continue; // its own constructions come first
			Result.Values.Tracks.emplace_back();
			Result.Tracks.Add(nullptr);
			continue;
		}
		const auto Joined = Describe(Ids[I], Entries.FindChecked(Ids[I]));
		Result.Values.Tracks.push_back(*Joined);
		Result.Tracks.Add(Joined);
		bool bEnds = I > 0;
		if (bEnds)
		{
			bEnds = false;
			for (size_t P = 0; P < Joined->Parts.size(); ++P) bEnds |= SeparatesJoints(Joined->Parts[P], P + 1 == Joined->Parts.size());
		}
		if (bEnds) continue; // what lies behind it has no influence
		for (const auto& From : {Start, End})
		{
			const int32* Index = Connections.Find(From);
			if (!Index) continue;
			const auto& C = Asset.Connections[*Index];
			FTrackJoint Joint;
			Joint.First = Ids.AddUnique(C.TrackA);
			Joint.Second = Ids.AddUnique(C.TrackB);
			Joint.bFirstAtEnd = C.EndA == ERailwayTrackEnd::End;
			Joint.bSecondAtEnd = C.EndB == ERailwayTrackEnd::End;
			if (std::find(Result.Values.Joints.begin(), Result.Values.Joints.end(), Joint) == Result.Values.Joints.end()) Result.Values.Joints.push_back(Joint);
		}
	}
	return Result;
}
