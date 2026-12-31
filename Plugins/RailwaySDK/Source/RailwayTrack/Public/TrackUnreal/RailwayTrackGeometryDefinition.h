#pragma once

#include "RailwayDefinitions.h"
#include "TrackUnreal/RailwayTrackData.h"
#include "TrackCore/TrackAlignmentBuilder.h"
#include "RailwayTrackGeometryDefinition.generated.h"

class URailwayTrackVisualDefinition;
class URailwayTurnoutDefinition;

UENUM()
enum class ERailwayTrackEnd : uint8 { Start, End };

/** A named, continuous range of segments of one track, chosen by the user. Independent of render chunks and World Partition cells. */
USTRUCT()
struct RAILWAYTRACK_API FRailwayTrackSection
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, Category = "Section")
	FGuid SectionId;

	UPROPERTY(EditAnywhere, Category = "Section")
	FText DisplayName;

	/** First and last segment, both included. IDs, so that the section survives new track before or behind it. */
	UPROPERTY(VisibleAnywhere, Category = "Section")
	FGuid FirstElement;

	UPROPERTY(VisibleAnywhere, Category = "Section")
	FGuid LastElement;
};

/** From here on a track looks different. Only the look changes, never the geometry. */
USTRUCT()
struct RAILWAYTRACK_API FRailwayVisualChange
{
	GENERATED_BODY()

	/** Station of the change in metres, between the ends of the track. */
	UPROPERTY(EditAnywhere, Category = "Change", meta = (Units = "m"))
	double StationMeters = 0;

	/** Construction from here to the next change or to the end. Empty: simple rails. */
	UPROPERTY(EditAnywhere, Category = "Change")
	TSoftObjectPtr<URailwayTrackVisualDefinition> Visual;

	/** 0: a real change of the construction. Larger: the ballast changes its shape over this length, half before and half behind the station. */
	UPROPERTY(EditAnywhere, Category = "Change", meta = (Units = "m", ClampMin = "0"))
	double BlendMeters = 0;
};

/** Part of a track with one construction. */
struct FRailwayVisualRange
{
	double FromMeters = 0, ToMeters = 0;
	TSoftObjectPtr<URailwayTrackVisualDefinition> Visual;
	/** Length of the transition at FromMeters, 0 at the start of the track. */
	double BlendMeters = 0;
};

/** One continuous track without branches. */
USTRUCT()
struct RAILWAYTRACK_API FRailwayStoredTrack
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "Track")
	FText DisplayName;

	/** Geometry, with the persistent ID of the track in SegmentId. */
	UPROPERTY(VisibleAnywhere, Category = "Track")
	FRailwayAlignmentData Data;

	/** How the track looks, from its start to the first change. Optional; the geometry does not depend on it. */
	UPROPERTY(EditAnywhere, Category = "Track")
	TSoftObjectPtr<URailwayTrackVisualDefinition> Visual;

	/** Further constructions, ordered by station. Empty: Visual is valid for the whole track. */
	UPROPERTY(VisibleAnywhere, Category = "Track")
	TArray<FRailwayVisualChange> VisualChanges;

	UPROPERTY(VisibleAnywhere, Category = "Track")
	TArray<FRailwayTrackSection> Sections;

	/** Same value for tracks that were laid as parallels in one go. Invalid: none. */
	UPROPERTY(VisibleAnywhere, Category = "Track")
	FGuid ParallelGroup;

	/** Lateral place in its group in metres, positive to the right in the direction in which the group was laid, also after a track was reversed; 0: the track that was laid by hand. */
	UPROPERTY(VisibleAnywhere, Category = "Track")
	double ParallelOffsetMeters = 0;

	/** Construction at one end. Track that is laid on from there continues with it. */
	const TSoftObjectPtr<URailwayTrackVisualDefinition>& VisualAt(ERailwayTrackEnd End) const { return End == ERailwayTrackEnd::Start || VisualChanges.IsEmpty() ? Visual : VisualChanges.Last().Visual; }
	/** All constructions of a track with this length, at least one, without gaps. */
	TArray<FRailwayVisualRange> GetVisualRanges(double LengthMeters) const;
	/** Empty if the changes are valid for this length, otherwise the reason. */
	FString CheckVisualChanges(double LengthMeters) const;
	/** Smallest distance of a change to the ends, to other changes and transitions, and to other places in the track, in metres. */
	static constexpr double MinVisualDistance = 0.001;

	int32 FindElement(const FGuid& Id) const { return Data.HorizontalElements.IndexOfByPredicate([&Id](const auto& E) { return E.ElementId == Id; }); }
};

/**
 * Two ends that meet in the same place with the same direction, height, grade and cant. A geometric fact for the editor;
 * nodes and routes through them belong to the track network (Build 008), which can refer to ConnectionId. Joints with a turnout: FRailwayTurnoutConnection.
 */
USTRUCT()
struct RAILWAYTRACK_API FRailwayTrackConnection
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, Category = "Connection")
	FGuid ConnectionId;

	UPROPERTY(VisibleAnywhere, Category = "Connection")
	FName TrackA;

	UPROPERTY(VisibleAnywhere, Category = "Connection")
	ERailwayTrackEnd EndA = ERailwayTrackEnd::End;

	UPROPERTY(VisibleAnywhere, Category = "Connection")
	FName TrackB;

	UPROPERTY(VisibleAnywhere, Category = "Connection")
	ERailwayTrackEnd EndB = ERailwayTrackEnd::Start;

	bool Has(FName Track, ERailwayTrackEnd End) const { return (TrackA == Track && EndA == End) || (TrackB == Track && EndB == End); }
};

/** Side of the branch, seen from Toe. The definition describes the right turnout, the left one is its mirror image. */
UENUM()
enum class ERailwayTurnoutHand : uint8 { Right, Left };

/**
 * Names that are saved in routes. They are names and no enums, because an older SDK loses the value of an enum that it does not
 * know, but keeps a name. The simple turnout uses these; further types add others.
 */
namespace RailwayTurnoutNames
{
inline const FName Toe(TEXT("Toe")), Through(TEXT("Through")), Diverging(TEXT("Diverging")); // ports
inline const FName Main(TEXT("Main")); // switch, with the positions Through and Diverging
}

/** One position of one switch. */
USTRUCT()
struct RAILWAYTRACK_API FRailwaySwitchSetting
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, Category = "Switch")
	FName Switch;

	UPROPERTY(VisibleAnywhere, Category = "Switch")
	FName Position;
};

/** One way through a turnout. A segment like a track: other data refer to it by its ID and a station. */
USTRUCT()
struct RAILWAYTRACK_API FRailwayTurnoutPath
{
	GENERATED_BODY()

	/** Station 0 is at this port. */
	UPROPERTY(VisibleAnywhere, Category = "Path")
	FName FromPort;

	UPROPERTY(VisibleAnywhere, Category = "Path")
	FName ToPort;

	/** Geometry, with the persistent ID of the path in SegmentId. Unique together with the tracks of the route. */
	UPROPERTY(VisibleAnywhere, Category = "Path")
	FRailwayAlignmentData Data;

	/** Positions that this path needs. Saved, so that the path can be used without the definition. */
	UPROPERTY(VisibleAnywhere, Category = "Path")
	TArray<FRailwaySwitchSetting> Requires;
};

/**
 * One turnout of the route. It owns its piece of track: its paths are the truth for the place, the definition only gives the
 * parts. Ports have no list and no saved pose, they are the ends of the paths that name them. Layout, meshes and the present
 * position of the blades are never saved here.
 */
USTRUCT()
struct RAILWAYTRACK_API FRailwayStoredTurnout
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, Category = "Turnout")
	FName TurnoutId;

	UPROPERTY(EditAnywhere, Category = "Turnout")
	FText DisplayName;

	UPROPERTY(VisibleAnywhere, Category = "Turnout")
	TSoftObjectPtr<URailwayTurnoutDefinition> Definition;

	UPROPERTY(VisibleAnywhere, Category = "Turnout")
	ERailwayTurnoutHand Hand = ERailwayTurnoutHand::Right;

	UPROPERTY(VisibleAnywhere, Category = "Turnout")
	TArray<FRailwayTurnoutPath> Paths;

	/** One for each switch. */
	UPROPERTY(VisibleAnywhere, Category = "Turnout")
	TArray<FRailwaySwitchSetting> NormalPositions;

	/** The drive stands on the other side than in the definition. */
	UPROPERTY(EditAnywhere, Category = "Turnout")
	bool bDriveOnOtherSide = false;

	bool HasPort(FName Port) const { return !Port.IsNone() && Paths.ContainsByPredicate([Port](const auto& P) { return P.FromPort == Port || P.ToPort == Port; }); }
};

USTRUCT()
struct RAILWAYTRACK_API FRailwayTurnoutPort
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, Category = "Port")
	FName Turnout;

	UPROPERTY(VisibleAnywhere, Category = "Port")
	FName Port;

	bool IsSet() const { return !Turnout.IsNone() || !Port.IsNone(); }
	friend bool operator==(const FRailwayTurnoutPort& A, const FRailwayTurnoutPort& B) { return A.Turnout == B.Turnout && A.Port == B.Port; }
};

/**
 * Joint between a port and a track end or another port. Same meaning as FRailwayTrackConnection. Do not search in one of the
 * two arrays to find out what is connected: Railway::Track::Unreal::JointAt reads both.
 */
USTRUCT()
struct RAILWAYTRACK_API FRailwayTurnoutConnection
{
	GENERATED_BODY()

	/** Unique over both arrays. It stays the same when a track end becomes a port or the other way round. */
	UPROPERTY(VisibleAnywhere, Category = "Connection")
	FGuid ConnectionId;

	/** Belongs to a turnout of the same asset. */
	UPROPERTY(VisibleAnywhere, Category = "Connection")
	FRailwayTurnoutPort A;

	/** The other side is this track end or port B, never both. */
	UPROPERTY(VisibleAnywhere, Category = "Connection")
	FName Track;

	/** Only with Track. */
	UPROPERTY(VisibleAnywhere, Category = "Connection")
	ERailwayTrackEnd End = ERailwayTrackEnd::Start;

	/** Only without Track. */
	UPROPERTY(VisibleAnywhere, Category = "Connection")
	FRailwayTurnoutPort B;
};

/** Where a track was drawn from, if it was. */
USTRUCT()
struct RAILWAYTRACK_API FRailwayDrawingBasis
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "Basis")
	FString Source;

	UPROPERTY(EditAnywhere, Category = "Basis")
	FString License;

	UPROPERTY(EditAnywhere, Category = "Basis")
	FString Attribution;

	UPROPERTY(EditAnywhere, Category = "Basis")
	FString Date;
};

/** Tracks and turnouts of a route: the authoritative geometry. A route may have several of these assets. */
UCLASS()
class RAILWAYTRACK_API URailwayTrackGeometryDefinition : public URailwayDefinition
{
	GENERATED_BODY()

public:
	UPROPERTY(VisibleAnywhere, AssetRegistrySearchable, Category = "Tracks")
	TSoftObjectPtr<URailwayRouteDefinition> Route;

	/** Optional until Build 008. */
	UPROPERTY(EditAnywhere, Category = "Tracks")
	TSoftObjectPtr<URailwayTrackNetworkDefinition> Network;

	UPROPERTY(EditAnywhere, Category = "Tracks")
	TArray<FRailwayDrawingBasis> Basis;

	UPROPERTY(VisibleAnywhere, Category = "Tracks")
	TArray<FRailwayStoredTrack> Tracks;

	UPROPERTY(VisibleAnywhere, Category = "Tracks")
	TArray<FRailwayTrackConnection> Connections;

	UPROPERTY(VisibleAnywhere, Category = "Tracks")
	TArray<FRailwayStoredTurnout> Turnouts;

	UPROPERTY(VisibleAnywhere, Category = "Tracks")
	TArray<FRailwayTurnoutConnection> TurnoutConnections;

	static FName NewTrackId();
	static FName NewTurnoutId();
	static FName NewPathId();
	const FRailwayStoredTrack* FindTrack(FName Id) const { return Tracks.FindByPredicate([Id](const auto& T) { return T.Data.SegmentId == Id; }); }
	FRailwayStoredTrack* FindTrack(FName Id) { return Tracks.FindByPredicate([Id](const auto& T) { return T.Data.SegmentId == Id; }); }

	const FRailwayStoredTurnout* FindTurnout(FName Id) const { return Turnouts.FindByPredicate([Id](const auto& T) { return T.TurnoutId == Id; }); }
	FRailwayStoredTurnout* FindTurnout(FName Id) { return Turnouts.FindByPredicate([Id](const auto& T) { return T.TurnoutId == Id; }); }
	/** FindTrack knows only tracks, this one only paths of turnouts. */
	const FRailwayTurnoutPath* FindPath(FName Id, const FRailwayStoredTurnout** OutTurnout = nullptr) const;

	/** Null with a message if the saved values do not describe a track. */
	static std::shared_ptr<const Railway::Track::FTrackAlignment> BuildTrack(const FRailwayAlignmentData& Data, FString& Error);

	/** Changes with every edit, undo and reload. Not saved. */
	uint32 GetRevision() const { return Revision; }
	/** Call after changing data in native code. */
	void MarkChanged() { ++Revision; }

	URailwayTrackGeometryDefinition();

	/** Schema 2 added VisualChanges, schema 3 turnouts and their connections. */
	virtual int32 GetCurrentSchemaVersion() const override { return 3; }
	virtual void Serialize(FArchive& Ar) override;
	virtual void PostLoad() override;
#if WITH_EDITOR
	virtual void PostEditUndo() override;
	virtual void PostEditChangeProperty(FPropertyChangedEvent& Event) override;
#endif

protected:
	virtual void ValidateFields(TArray<FText>& Errors) const override;

private:
	uint32 Revision = 1;
};
