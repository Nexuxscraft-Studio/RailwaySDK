#pragma once

#include "CoreMinimal.h"

/**
 * Apply and Cancel in the active level viewport as long as a change of the track is not applied yet. It does not depend on
 * Railway Mode or on an open panel, so a pending change can never be out of sight.
 */
namespace RailwayDraftBar
{
	void Start();
	void Stop();
	TSharedRef<class SWidget> Make();
	/** The bar is in a viewport now. */
	bool IsShown();
}
