#pragma once

#include "EditCore/TrackGeometryEdit.h"
#include "Containers/Ticker.h"
#include "EditorSubsystem.h"
#include "RailwayEditorTypes.h"
#include "TrackUnreal/RailwayTrackGeometryDefinition.h"
#include "RailwayTrackEditing.generated.h"

class ARailwayTrackActor;

/** One end of a track. */
struct FRailwayTrackEnd
{
	FName Track;
	ERailwayTrackEnd End = ERailwayTrackEnd::End;
	bool operator==(const FRailwayTrackEnd&) const = default;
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
	/** The track with this section or segment. */
	const FRailwayTrackView* FindOwner(const FRailwaySelectionItem& Item, int32& First, int32& Last);
	/** Assets may have changed on disk or in memory. */
	void Reread()
	{
		bAssetsKnown = false;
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

	/** Nearest track end within Distance. Close: how many ends are there. Except: ends in this place are left out. */
	TOptional<FRailwayTrackEnd> NearestEnd(const FVector2D& Plan, double Distance, int32* Close = nullptr, const FVector2D* Except = nullptr);
	/** Track closest to a ray, if it is within Slope times its distance from the start of the ray. */
	TOptional<FRailwayTrackHit> Pick(const FRay& World, double Slope);
	const FRailwayTrackConnection* ConnectionAt(const FRailwayTrackEnd& End);
	/** Why two ends cannot be connected; empty if they fit. Warning: they fit, but the curvature changes in one place. */
	FText WhyNotConnected(const FRailwayTrackEnd& A, const FRailwayTrackEnd& B, FText* Warning = nullptr);
	/** The same for any two ends, both seen in the direction that leaves their track. */
	static FText WhyNotFitting(const Railway::Edit::FEnd& A, const Railway::Edit::FEnd& B, double GaugeA, double GaugeB);
	/** Connections that would not fit any more with this geometry. A connected track is never moved. Warnings: they fit, but the curvature would now change there. */
	TArray<FText> BrokenBy(const TMap<FName, const Railway::Track::FTrackAlignment*>& Changed, TArray<FText>* Warnings = nullptr);
	/** Pairs of ends that lie in the same place, fit and are not connected. Empty Only: all tracks. */
	TArray<TPair<FRailwayTrackEnd, FRailwayTrackEnd>> OpenPairs(const TSet<FName>& Only = {});

	// Changes
	bool CanEdit(FText& WhyNot);
	/** Whether tracks can be placed in the level. Unlike CanEdit, the assets may be write-protected. */
	bool CanShow(FText& WhyNot);
	bool Commit(FRailwayTrackCommit& Commit, FText& Error);
	bool Connect(const TArray<TPair<FRailwayTrackEnd, FRailwayTrackEnd>>& Pairs, FText& Error);
	/** Removes the connections at the ends of these tracks. */
	bool Disconnect(const TArray<FName>& Tracks, FText& Error);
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
	int32 Changing = 0;
	TArray<FText> Notes;
	bool CanChange(FText& WhyNot);
	void ValidateWholeRoute(TArray<FRailwayEditorIssue>& Issues);
	void ValidateTurnouts(TArray<FRailwayEditorIssue>& Issues);
	static bool CanLook(const FRailwayTrackView& View, const TSoftObjectPtr<URailwayTrackVisualDefinition>& Visual, TArray<FText>& Warnings, FText& Error);
	bool ShowTracks(float);
	void Update();
	void Evaluate(FRailwayTrackView& View, const FRailwayStoredTrack& Stored);
	URailwayTrackGeometryDefinition* TargetAsset(FText& Error);
	/** OutStarted: the level may have been changed, also if it fails. */
	bool PlaceActors(FText& Error, bool* OutStarted = nullptr);
	bool ConnectEnds(const TArray<TPair<FRailwayTrackEnd, FRailwayTrackEnd>>& Pairs);
	FText NewName() const;
	const URailwayRouteDefinition* Route() const;

	TArray<TWeakObjectPtr<URailwayTrackGeometryDefinition>> Known;
	TArray<uint32> Revisions;
	TArray<FRailwayTrackView> Views;
	TMap<FName, int32> ById;
	TMultiMap<FIntPoint, FRailwayTrackEnd> EndGrid;
	FSoftObjectPath KnownRoute;
	FString Protected; // package with a write-protected file
	FText Blocked, Twice; // why nothing can be changed: newer file; the same track in two assets
	TMap<FGuid, FIntPoint> Elements; // view and place in it
	struct FChecked { FSoftObjectPath Visual; double Gauge, Depth, Width, OutWidth; FText Why, Warning; bool bMissing; };
	TArray<FChecked> CheckedVisuals;
	FDelegateHandle PropertyHandle, TransactionHandle, FilesHandle;
	uint32 Version = 0;
	FTSTicker::FDelegateHandle Ticker;
	bool bAssetsKnown = false, bUpdating = false;
};
