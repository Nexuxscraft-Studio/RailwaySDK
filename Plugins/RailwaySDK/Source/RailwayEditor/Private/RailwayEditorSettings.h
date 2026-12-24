#pragma once

#include "Engine/DeveloperSettings.h"
#include "RailwayEditorSettings.generated.h"

/** Per-user options of the Railway workspace. Never cooked, never part of a route. */
UCLASS(config = EditorPerProjectUserSettings, meta = (DisplayName = "Railway Editor"))
class URailwayEditorSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	/** Open the route of a level together with the level, if the level contains exactly one route. */
	UPROPERTY(config, EditAnywhere, Category = "Workspace")
	bool bOpenRouteOfLevel = true;

	/** Show route name and camera position in the viewport while Railway Mode is active. */
	UPROPERTY(config, EditAnywhere, Category = "Workspace")
	bool bShowStatusInViewport = true;

	virtual FName GetCategoryName() const override { return TEXT("Plugins"); }
};
