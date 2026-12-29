#pragma once

#include "RailwayTrackDraft.h"
#include "Widgets/SWidget.h"

namespace RailwayTrackPanels
{
	/** Buttons for the selected track items, for the panel Route Properties. Hidden if there are none. */
	TSharedRef<SWidget> MakeCommands();
	/** What a click selects, the marked place with Split Track Here, and whether two tracks can be joined. */
	TSharedRef<SWidget> MakePlace();
	/** What stays when laid track changes. For the group Geometry of Route Properties. */
	TSharedRef<SWidget> MakeRules();
	/** Part of the selected track that Track Construction applies to. */
	TSharedRef<SWidget> MakeRange();
	/** Preview with Apply, Cancel and messages. Hidden without a draft and messages. bShort: without the list of effects. */
	TSharedRef<SWidget> MakeDraft(bool bShort);
	/** Whether heights or gradients stay. */
	TSharedRef<SWidget> MakeHeightsRule();
	/** Heights, gradients and cant along one track. */
	TSharedRef<SWidget> MakeHeightProfile();
}

/** Commands on the selection and on the marked place. They need a finished draft, because they write at once. */
namespace RailwayTrackCommands
{
	/** The marked place if its track is selected: buttons act only on what the panel shows. */
	TOptional<FRailwayTrackPlace> MarkedPlace();
	bool Split(TOptional<FRailwayTrackPlace> Place, FText& Error);
	/** The two selected tracks. The first selected one keeps its ID and name. */
	bool Join(FText& Error);
	bool Reverse(FText& Error);
	/** For two selected tracks: whether they can be joined, what would be corrected, or what is in the way. */
	FText DescribeJoin();
	/** What the selection means: a whole track, segments, or several tracks; and the range of stations if there is one. */
	FText DescribeScope();
	/** Heading of the preview: which track, and whether it can be applied. */
	FText DescribeDraft();
	/** Why the open change cannot be applied now, if no message says it: for example while the game is running. */
	FText WhyNotApplied();
	FText ApplyTip();
}
