#pragma once

#include "EditCore/TrackGeometryEdit.h"
#include "Containers/Ticker.h"
#include "EditorSubsystem.h"
#include "RailwayEditorTypes.h"
#include "TrackUnreal/RailwayTrackGeometryDefinition.h"
#include "TrackUnreal/RailwayTrackJoints.h"
#include "RailwayTrackEditing.generated.h"

class ARailwayTrackActor;

/** End of a track or port of a turnout: whatever can be connected. */
using FRailwayJointEnd = Railway::Track::Unreal::FRailwayJointEnd;
using FRailwayJointPairs = TArray<TPair<FRailwayJointEnd, FRailwayJointEnd>>;

/** One end of a track. */
struct FRailwayTrackEnd
{
	FName Track;
	ERailwayTrackEnd End = ERailwayTrackEnd::End;
	bool operator==(const FRailwayTrackEnd&) const = default;
	operator FRailwayJointEnd() const { return {Track, End}; }
};

/** An end of a track or a port in its present place. All tools use this one, so none of them can treat a port as a free place. */
struct FRailwayEndView
{
	FRailwayJointEnd End;
	TWeakObjectPtr<URailwayTrackGeometryDefinition> Asset;
	FText Name; // of the track, or of the turnout with its port
	/** One for each path at a port, exactly one for a track. Never empty. Only the curvature may differ. */
	TArray<Railway::Track::Unreal::FRailwayPortState> States;

	/** Seen in the direction that leaves the track or turnout. */
	const Railway::Track::FEnd& Leaving() const { return States[0].Leaving; }
	Railway::Track::FTrackGaugeDesc Gauge() const { return {States[0].GaugeMeters, States[0].CantReferenceWidthMeters, States[0].GaugeMeasurementDepthMeters}; }
};

/** A saved track, evaluated for drawing, picking and snapping. Made again after every change, never saved. Route-local metres. */
struct FRailwayTrackView
{
	TWeakObjectPtr<URailwayTrackGeometryDefinition> Asset;
	FName Id;
	std::shared_ptr<const Railway::Track::FTrackAlignment> Track; // null: the data are invalid, see Error
	FString Error;
	FRailwayAlignmentData Data; // as evaluated
	TArray<FVector> Points; // top of rail, centre of the track
	TArray<double> Stations;
	TArray<FBox> Boxes; // of BoxSize lines each
	FBox Bounds = FBox(ForceInit);
	static constexpr int32 BoxSize = 32;

	const FRailwayStoredTrack* Stored() const { return Asset.IsValid() ? Asset->FindTrack(Id) : nullptr; }
	Railway::Edit::FEnd EndAt(ERailwayTrackEnd End) const { return Railway::Edit::EndOf(*Track, End == ERailwayTrackEnd::Start); }
	/** Seen in the direction that leaves the track. */
	Railway::Edit::FEnd Leaving(ERailwayTrackEnd End) const { return End == ERailwayTrackEnd::End ? EndAt(End) : Railway::Edit::Reverse(EndAt(End)); }
	int32 ElementAt(double Station) const;
	/** Stations of an element. */
	FVector2D Range(int32 First, int32 Last) const;
};

/** A saved turnout, evaluated. Its paths are no tracks: they are not in Tracks(), have no actor and cannot be picked. */
struct FRailwayTurnoutView
{
	TWeakObjectPtr<URailwayTrackGeometryDefinition> Asset;
	FName Id;
	FRailwayStoredTurnout Data; // as evaluated
	TArray<FString> Problems; // not empty: the saved data are damaged
	TArray<TPair<FName, TArray<Railway::Track::Unreal::FRailwayPortState>>> Ports; // only those with a valid path

	FText Name() const { return Data.DisplayName.IsEmpty() ? FText::FromName(Id) : Data.DisplayName; }
};

struct FRailwayTrackHit
{
	FName Track;
	int32 Element = INDEX_NONE;
	double Station = 0;
	double Distance = 0; // from the ray, m
};

enum class ERailwayGround : uint8 { Ok, NotLoaded, None };

/** One confirmed step: new track behind the ends of Lines. All of it is one undo step. */
struct FRailwayTrackCommit
{
	struct FLine
	{
		FName Extend; // None: a new track
		Railway::Edit::FPart Part;
		double Offset = 0; // from the track laid by hand
		FName Id; // out: the track that contains the part
		/** Only for a new track: the port where it begins. It goes into the asset of the turnout. With bConnect it is connected exactly there, or the whole commit is refused. */
		TOptional<FRailwayJointEnd> From;
	};
	TArray<FLine> Lines;
	FGuid ParallelGroup;
	Railway::Track::FTrackGaugeDesc Gauge; // of new tracks
	TSoftObjectPtr<URailwayTrackVisualDefinition> Visual;
	bool bConnect = true; // ends that fit
};

/** New geometry of an existing track, made from Base. Nothing is written if the track is no longer Base. */
struct FRailwayTrackChange
{
	FName Track;
	FRailwayAlignmentData Base;
	Railway::Track::FTrackAlignmentDesc Desc;
	std::vector<Railway::Edit::FStationPiece> Map;
};

/**
 * Where the stations of a track went. For data that name a place in a track. Pieces that are not listed are gone; To is None if the
 * whole track is gone. Sent inside the undo step, after the tracks have changed. Undo and redo do not send it, because they bring back such data themselves if they are part of the undo step.
 */
struct FRailwayStationChange
{
	FName From, To;
	TArray<Railway::Edit::FStationPiece> Pieces;
};
DECLARE_MULTICAST_DELEGATE_OneParam(FRailwayStationsChanged, const TArray<FRailwayStationChange>&);

struct FRailwayTurnoutRequest;
class URailwayTurnoutDefinition;
struct FRailwayTurnoutInsertPlan;
struct FRailwayTurnoutRemovePlan;

/** What joining two tracks would do. */
struct FRailwayJoinPlan
{
	FName Kept, Added; // the joined track has the ID and name of Kept; both parts keep their constructions
	bool bReverse = false; // Added is turned around first
	bool bAddedFirst = false; // Added lies before the start of Kept
	Railway::Edit::FJoin Join;
	std::vector<Railway::Edit::FStationPiece> KeptMap, AddedMap;
	TArray<FText> Problems; // empty: possible
	TArray<FText> Notes;
};

/**
 * Tracks of the open route: reading, searching and changing them. The geometry assets hold the truth; this only edits them.
 * Every change is one undo step and is refused completely if the result is not valid.
 */
UCLASS()
class RAILWAYEDITOR_API URailwayTrackEditing : public UEditorSubsystem
{
	GENERATED_BODY()

public:
	static URailwayTrackEditing* Get();
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	/** Geometry assets of the open route. */
	const TArray<TWeakObjectPtr<URailwayTrackGeometryDefinition>>& Assets();
	const TArray<FRailwayTrackView>& Tracks();
	const FRailwayTrackView* Find(FName Track);
	const TArray<FRailwayTurnoutView>& Turnouts();
	const FRailwayTurnoutView* FindTurnout(FName Turnout);
	/** The track with this section or segment. */
	const FRailwayTrackView* FindOwner(const FRailwaySelectionItem& Item, int32& First, int32& Last);
	/** Takes back an undo or redo that would have damaged turnouts. Runs by itself with the next frame and before every change. */
	void SettleHistory();
	/** Assets may have changed on disk or in memory. bFiles: also search all content folders for files that cannot be read, even if that was done a moment ago. */
	void Reread(bool bFiles = true)
	{
		bAssetsKnown = false;
		bSearchFiles |= bFiles;
		CheckedVisuals.RemoveAll([](const auto& C) { return C.bMissing; });
	}

	// Places. Plan and height are route-local metres.
	TOptional<FTransform> RouteToWorld() const;
	TOptional<double> ToAbsolute(const FVector& Local) const;
	TOptional<double> ToLocalHeight(const FVector2D& Plan, double Absolute) const;
	/** Height of the Landscape below a place. The Landscape is only read. */
	ERailwayGround Ground(const FVector2D& Plan, double& Height) const;
	/** Where a ray in the world meets the Landscape. */
	TOptional<FVector> GroundUnder(const FRay& World) const;

	/** Nearest track end or port within Distance. Close: how many of them are there. Except: ends in this place are left out. */
	TOptional<FRailwayJointEnd> NearestEnd(const FVector2D& Plan, double Distance, int32* Close = nullptr, const FVector2D* Except = nullptr);
	/** Track closest to a ray, if it is within Slope times its distance from the start of the ray. */
	TOptional<FRailwayTrackHit> Pick(const FRay& World, double Slope);
	/** Joints of two tracks only, for tests of older builds. It does not see turnouts: everything else asks JointAt. */
	const FRailwayTrackConnection* ConnectionAt(const FRailwayTrackEnd& End);
	/** What is connected with this end or port; null: it is free. The same answer as Railway::Track::Unreal::JointAt, without a search. Valid until the next change. */
	const Railway::Track::Unreal::FRailwayJoint* JointAt(const FRailwayJointEnd& End);
	/** Empty if it does not exist or its geometry is not valid. */
	TOptional<FRailwayEndView> LookAt(const FRailwayJointEnd& End);
	/** Why two ends cannot be connected; empty if they fit. Warning: they fit, but the curvature changes in one place. */
	FText WhyNotConnected(const FRailwayJointEnd& A, const FRailwayJointEnd& B, FText* Warning = nullptr);
	/** Whether two ends meet, for every path at a port. OutStep: they do, but the curvature changes in one place for each of them. */
	static FText WhyNotMeeting(const FRailwayEndView& A, const FRailwayEndView& B, bool* OutStep = nullptr);
	/** The same for any two ends, both seen in the direction that leaves their track. */
	static FText WhyNotFitting(const Railway::Edit::FEnd& A, const Railway::Edit::FEnd& B, double GaugeA, double GaugeB);
	/** Connections that would not fit any more with this geometry of tracks or paths. A connected track is never moved. Warnings: they fit, but the curvature would now change there. */
	TArray<FText> BrokenBy(const TMap<FName, const Railway::Track::FTrackAlignment*>& Changed, TArray<FText>* Warnings = nullptr);
	/** Pairs of ends and ports that lie in the same place, fit and are not connected. Empty Only: all; otherwise one side is an end of these tracks. */
	FRailwayJointPairs OpenPairs(const TSet<FName>& Only = {});

	// Changes
	bool CanEdit(FText& WhyNot);
	/** Whether tracks can be placed in the level. Unlike CanEdit, the assets may be write-protected. */
	bool CanShow(FText& WhyNot);
	bool Commit(FRailwayTrackCommit& Commit, FText& Error);
	bool Connect(const FRailwayJointPairs& Pairs, FText& Error);
	/** Removes the connections at the ends of these tracks, also with turnouts. */
	bool Disconnect(const TArray<FName>& Tracks, FText& Error);
	/** Removes the connections at these ends and ports. */
	bool DisconnectEnds(const TArray<FRailwayJointEnd>& Ends, FText& Error);
	/** Removes whole tracks and the segments of sections and segments. A track that is cut becomes several tracks. */
	bool Delete(const TArray<FRailwaySelectionItem>& Items, FText& Error);
	/** Writes changed geometry, all of it or nothing. IDs, sections and connections stay; the constructions go along with the stations. */
	bool Apply(const TArray<FRailwayTrackChange>& Changes, const FText& Text, FText& Error);
	/** Two connected tracks in the same place. The first keeps the ID; a section across the cut continues in both. */
	bool Split(FName Track, double Station, FText& Error, FName* OutSecond = nullptr);
	/** Kept is the first of the two. */
	FRailwayJoinPlan PlanJoin(FName Kept, FName Added);
	bool Join(FName Kept, FName Added, FText& Error);
	/** Changes the direction of travel. The track stays in its place. */
	bool Reverse(const TArray<FName>& Tracks, FText& Error);

	// Turnouts, see RailwayTurnoutPlacement.h. A turnout replaces an interval of the main track, whose direction stays.
	/** Only calculates. */
	FRailwayTurnoutInsertPlan PlanInsertTurnout(const FRailwayTurnoutRequest& Request);
	/** Exactly what was planned, or nothing: refused if track, connections or definition are different now. */
	bool InsertTurnout(const FRailwayTurnoutInsertPlan& Plan, FText& Error, FName* OutTurnout = nullptr);
	FRailwayTurnoutRemovePlan PlanRemoveTurnout(FName Turnout);
	/** The through path becomes track again, joined with its neighbours if that is possible. The branch stays, with an open end. Undo is what brings back the state before inserting. */
	bool RemoveTurnout(FName Turnout, FText& Error, FName* OutTrack = nullptr);
	/** All paths go and leave a gap. Also possible if they are damaged. */
	bool DeleteTurnout(FName Turnout, FText& Error);

	/** From neighbouring segments of one track. */
	bool CreateSection(const TArray<FRailwaySelectionItem>& Items, const FText& Name, FText& Error, FGuid* OutId = nullptr);
	/** Only the grouping; the track stays. */
	bool RemoveSections(const TArray<FRailwaySelectionItem>& Items, FText& Error);
	bool SetName(const FRailwaySelectionItem& Item, const FText& Name, FText& Error);

	// Constructions. They never change geometry, and no change of the geometry is refused because of them.
	/** One construction for whole tracks; other ones inside of them go. Refused if it does not fit the gauge of one of them. */
	bool SetVisual(const TArray<FName>& Tracks, const TSoftObjectPtr<URailwayTrackVisualDefinition>& Visual, FText& Error);
	/**
	 * Construction between two stations of the saved track, in any order; places outside of the track count as its ends. A place closer than
	 * FRailwayStoredTrack::MinVisualDistance to an end or to another change is moved there. From end to end no change remains.
	 * True without an undo step if the range looks like that already.
	 */
	bool SetVisualRange(FName Track, double From, double To, const TSoftObjectPtr<URailwayTrackVisualDefinition>& Visual, FText& Error);
	/** Length of the ballast transition at a change, counted as in VisualChanges and centred on its station. 0 or less than MinVisualDistance: a change in one place, always possible. */
	bool SetVisualBlend(FName Track, int32 Change, double Meters, FText& Error);
	/** Largest length that SetVisualBlend accepts. 0 with a reason if no transition is possible between these constructions, 0 without one if there is no room. */
	double LargestVisualBlend(FName Track, int32 Change, FText& WhyNot);
	/** What the last change did besides what was asked for, and warnings about it. Already shown to the user as messages; empty after a refusal. */
	const TArray<FText>& LastNotes() const { return Notes; }
	/** Every track gets its actor in the open level, once; actors without track are removed. */
	bool RestoreActors(FText& Error);
	bool ActorsAreComplete();

	/** Empty if the construction fits. Width 0: a new track, which takes over OutWidth. */
	static FText CheckVisual(const TSoftObjectPtr<URailwayTrackVisualDefinition>& Visual, double Gauge, double Depth, double Width, double& OutWidth, FText& OutWarning);
	/** The same, remembered until a construction or mesh is changed. For every movement of the mouse. */
	FText CheckVisualAgain(const TSoftObjectPtr<URailwayTrackVisualDefinition>& Visual, double Gauge, double Depth, double Width, double& OutWidth, FText& OutWarning);
	static double DefaultRailCentres(double Gauge) { return Gauge + 0.065; }

	void Validate(TArray<FRailwayEditorIssue>& Issues);
	/** Changes with the tracks and with the selection. */
	uint32 GetVersion() const { return Version; }
	/** An undo step is being made. OnStationsChanged follows if stations changed. */
	bool IsChanging() const { return Changing > 0; }

	/** Tracks were changed, also by undo. */
	FSimpleMulticastDelegate OnTracksChanged;
	FRailwayStationsChanged OnStationsChanged;

private:
	struct FEdit;
	struct FHistory; // what undo and redo may do
	struct FJointCheck;
	TSharedPtr<FHistory> History;
	int32 Changing = 0;
	TArray<FText> Notes;
	bool CanChange(FText& WhyNot);
	bool CanBegin(FText& WhyNot) const;
	FRailwayTurnoutInsertPlan CalculateTurnout(const FRailwayTurnoutRequest& Request);
	void CheckNewTurnout(FRailwayTurnoutInsertPlan& Plan, const URailwayTurnoutDefinition& Definition);
	void ValidateWholeRoute(TArray<FRailwayEditorIssue>& Issues);
	void ValidateTurnouts(TArray<FRailwayEditorIssue>& Issues);
	static bool CanLook(const FRailwayTrackView& View, const TSoftObjectPtr<URailwayTrackVisualDefinition>& Visual, TArray<FText>& Warnings, FText& Error);
	bool ShowTracks(float);
	void Update();
	void Evaluate(FRailwayTrackView& View, const FRailwayStoredTrack& Stored);
	/** bNew: it was only made in memory, and FEdit has to keep or discard it. */
	URailwayTrackGeometryDefinition* TargetAsset(FText& Error, bool& bNew);
	/** OutStarted: the level may have been changed, also if it fails. */
	bool PlaceActors(FText& Error, bool* OutStarted = nullptr);
	bool RemoveJoints(TFunctionRef<bool(const FRailwayJointEnd&)> IsAffected, const FText& Nothing, FText& Error);
	/** Damaged connections at this end: several ones, or one without exactly one partner. Whoever wants to change the end must not choose one of them. */
	FText WhyNotClear(const FRailwayJointEnd& End);
	/** Several segments or sections with this ID. */
	FText WhyAmbiguous(const TArray<FRailwaySelectionItem>& Items);
	TArray<const URailwayTrackGeometryDefinition*> Loaded();
	FText NewName() const;
	const URailwayRouteDefinition* Route() const;

	TArray<TWeakObjectPtr<URailwayTrackGeometryDefinition>> Known;
	TArray<uint32> Revisions;
	TArray<FRailwayTrackView> Views;
	TMap<FName, int32> ById;
	TArray<FRailwayTurnoutView> TurnoutViews;
	TMap<FName, int32> TurnoutById;
	Railway::Track::Unreal::FRailwayJointIndex Joints;
	TMap<FRailwayJointEnd, FText> Unclear; // ends with damaged connections
	TMap<FGuid, int32> DoubleIds; // segments, sections and connections that exist more than once in the route, with the number of the further ones
	struct FSpot { FRailwayJointEnd End; Railway::Track::FTrackVec2 Position; };
	TMultiMap<FIntPoint, FSpot> EndGrid;
	FSoftObjectPath KnownRoute;
	FString Protected; // package with a write-protected file
	FText Blocked, Twice; // why nothing can be changed: newer or unreadable file; the same track, turnout or path in two assets
	TSharedPtr<class FRailwayContentFiles> Files;
	using FUnreadable = TArray<TPair<FString, FText>>;
	/** Every geometry asset of a route, loaded if necessary. The route does not have to be open. bNow: search all content folders again. */
	TArray<URailwayTrackGeometryDefinition*> FindAssets(const FSoftObjectPath& Path, bool bNow, FUnreadable& OutUnreadable);
	FUnreadable Unreadable; // files that may contain tracks of the route but cannot be read, with the reason
	TMap<FGuid, FIntPoint> Elements; // view and place in it
	struct FChecked { FSoftObjectPath Visual; double Gauge, Depth, Width, OutWidth; FText Why, Warning; bool bMissing; };
	TArray<FChecked> CheckedVisuals;
	FDelegateHandle PropertyHandle, TransactionHandle, FilesHandle;
	uint32 Version = 0;
	FTSTicker::FDelegateHandle Ticker;
	bool bAssetsKnown = false, bSearchFiles = true, bUpdating = false;
};
