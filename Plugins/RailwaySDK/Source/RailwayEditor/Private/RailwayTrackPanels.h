#pragma once

#include "RailwayTrackDraft.h"
#include "Widgets/SWidget.h"

namespace RailwayTrackPanels
{
	/** Buttons for the selected track items, for the panel Route Properties. Hidden if there are none. */
	TSharedRef<SWidget> MakeCommands();
	/** What stays when laid track changes, and the changes that are not applied yet. */
	TSharedRef<SWidget> MakeChange();
	/** Part of the selected track that Track Construction applies to. */
	TSharedRef<SWidget> MakeRange();
	/** Only effects, messages, Apply and Cancel. Hidden without a draft and messages. */
	TSharedRef<SWidget> MakeDraft();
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
	/** Heading of the preview: which track, and whether it can be applied. */
	FText DescribeDraft();
}
