#pragma once

#include "RailwayTrackEditing.h"

/** A place on a track that the panels and the viewport show together. */
struct FRailwayTrackPlace
{
	FName Track;
	double Station = 0;
	bool operator==(const FRailwayTrackPlace&) const = default;
};

/** Rounded to 1 / Steps, exactly the number that a user would type. */
inline double RoundLikeTyped(double Value, double Steps) { return FMath::RoundToDouble(Value * Steps) / Steps; }

/**
 * Changes of laid track that are shown but not saved. Route Properties, the handles in the viewport and the height profile all work on
 * this one draft, so that the same value typed or dragged gives the same data. Only Apply writes, exactly what is shown, in one undo step.
 */
class FRailwayTrackDraft
{
public:
	static FRailwayTrackDraft& Get();
	FRailwayTrackDraft();
	~FRailwayTrackDraft();

	struct FTrack
	{
		FName Id;
		FRailwayAlignmentData Base; // saved values the change starts from
		FRailwayAlignmentData Data; // Desc as it would be saved
		Railway::Track::FTrackAlignmentDesc Desc;
		std::shared_ptr<const Railway::Track::FTrackAlignment> Before, Track;
		std::vector<Railway::Edit::FStationPiece> Map; // from the saved stations
		FVector2D Range = FVector2D::ZeroVector; // stations of the new track between which something is different
		TArray<int32> Moved; // segments that lie elsewhere or have another height, without those whose own values changed
		TArray<FVector> Centre, Left, Right; // of Range, route-local metres
	};
	using FChange = TFunction<Railway::Edit::FChanged(const Railway::Track::FTrackAlignmentDesc&)>;

	/** Something would change. */
	bool IsActive() const { return !Tracks.IsEmpty(); }
	const TArray<FTrack>& Changed() const { return Tracks; }
	const FTrack* Find(FName Track) const { return Tracks.FindByPredicate([Track](const auto& T) { return T.Id == Track; }); }
	/** The geometry to show and to work on: the draft, or what is saved. */
	bool Read(FName Track, Railway::Track::FTrackAlignmentDesc& OutDesc, std::shared_ptr<const Railway::Track::FTrackAlignment>& OutTrack) const;

	/**
	 * Adds changes, one after the other, all or none. If one is not possible, the draft stays as it was, and Error and the messages say why.
	 * During a drag every call starts again from the state at BeginDrag.
	 */
	bool Change(const TArray<TPair<FName, FChange>>& Changes, FText& Error);
	bool Change(FName Track, FChange One, FText& Error) { return Change({{Track, MoveTemp(One)}}, Error); }
	void BeginDrag();
	/** bKeep false, or the last place was not possible: back to the state at BeginDrag. */
	void EndDrag(bool bKeep);
	bool IsDragging() const { return bDragging; }

	bool CanApply(FText& WhyNot) const;
	bool Apply(FText& Error);
	/** Drops the draft. False if there was none. */
	bool Cancel();

	struct FMessage { ERailwayIssueSeverity Severity; FText Text; };
	const TArray<FMessage>& Messages() const { return Said; }
	bool Has(ERailwayIssueSeverity Severity) const { return Said.ContainsByPredicate([Severity](const auto& M) { return M.Severity == Severity; }); }
	/** Effects of the draft in words: length, movement of the end, heights, gradients. */
	const TArray<TPair<FText, FText>>& Effects() const { return Shown; }
	/** The last change was not possible. */
	bool IsRefused() const { return bRefused; }
	/** What is shown now cannot be applied. A refused input outside of a drag leaves the draft as it was, so it does not count here. */
	bool IsWrong() const { return (bDragging && bRefused) || !Broken.IsEmpty(); }

	/** Values of the user for changes of elements and heights. */
	static Railway::Edit::FChangeRules Rules();

	uint32 GetVersion() const { return Version; }
	FSimpleMulticastDelegate OnChanged;

	/** Stations of the saved track and of the one that is shown. */
	double ToShown(FName Track, double Saved) const;
	double ToSaved(FName Track, double Shown) const;

	// Places, as stations of the track that is shown. Hover follows the mouse in the viewport or the profile; Marked is set by a click and used by Split and Insert Point.
	const TOptional<FRailwayTrackPlace>& Hover() const { return Under; }
	const TOptional<FRailwayTrackPlace>& Marked() const { return Mark; }
	void SetHover(const TOptional<FRailwayTrackPlace>& Place);
	void SetMarked(const TOptional<FRailwayTrackPlace>& Place);

private:
	void OnTracksChanged();
	void OnStationsChanged(const TArray<FRailwayStationChange>& Changes);
	bool Complete(FTrack& Track, FText& Error) const;
	void OnSelectionChanged();
	/** A reason for a refused input, in words that do not blame the draft that is still valid. */
	FMessage NotUsed(const FText& Why) const;
	void Judge();
	void RememberMark();
	void Notify();

	TArray<FTrack> Tracks, Saved;
	TArray<FMessage> Said, SavedSaid;
	TArray<TPair<FText, FText>> Shown;
	TArray<FText> Broken;
	TArray<FMessage> Notes;
	TOptional<FRailwayTrackPlace> Under, Mark, SavedMark;
	FRailwayAlignmentData MarkData; // saved track that Mark was set on
	FDelegateHandle TracksHandle, StationsHandle, SelectionHandle;
	uint32 Version = 0;
	bool bDragging = false, bRefused = false, bApplying = false;
};
