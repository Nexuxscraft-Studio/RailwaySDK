#pragma once

#include "RailwayTrackEditing.h"

/** Part of one track, in stations of the saved track. */
struct FRailwayTrackPart
{
	FName Track;
	double From = 0, To = 0;
	bool operator==(const FRailwayTrackPart&) const = default;
};

/**
 * The range that the panels show and that Track Construction uses. State of the editor, never saved. Unset: the whole track. It belongs to the
 * one selected track and never moves on to another one: a change of the track either carries it along or removes it.
 */
class FRailwayTrackRange
{
public:
	static FRailwayTrackRange& Get();
	FRailwayTrackRange();
	~FRailwayTrackRange();

	/** Unset if there is none, or if its track is not the only selected one. */
	TOptional<FRailwayTrackPart> Now() const;
	/** The only selected track, also if just parts of it are selected. None if there are several or none. */
	FName SelectedTrack() const;

	/** Two stations in any order. From end to end is the whole track, so no range remains. */
	bool Set(FName Track, double A, double B, FText& Error);
	/** What a user types into one of the two fields. The other end stays where that is possible, otherwise it goes to the end of the track. */
	bool Type(bool bFrom, double Station, FText& Error);
	/** From the first to the last selected part, also if it is only one. */
	bool SetFromSelection(FText& Error);
	void Clear();

	uint32 GetVersion() const { return Version; }
	FSimpleMulticastDelegate OnChanged;

private:
	void OnSelectionChanged();
	void OnTracksChanged();
	void OnStationsChanged(const TArray<FRailwayStationChange>& Changes);
	/** Neighbouring selected parts of one track. */
	TOptional<FRailwayTrackPart> OfSelection() const;
	void Put(const TOptional<FRailwayTrackPart>& New, bool bNewFromSelection);
	void Drop();

	TOptional<FRailwayTrackPart> Part;
	bool bFromSelection = false;
	FRailwayAlignmentData Data; // of the track when the range was set
	TArray<FRailwaySelectionItem> Items; // last selection
	mutable FName Single;
	mutable TArray<FRailwaySelectionItem> SingleOf;
	mutable uint32 SingleVersion = MAX_uint32;
	FDelegateHandle TracksHandle, StationsHandle, SelectionHandle;
	uint32 Version = 0;
};
