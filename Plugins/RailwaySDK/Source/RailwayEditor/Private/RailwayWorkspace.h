#pragma once

#include "CoreMinimal.h"

class FLayoutExtender;
class SWidget;

/** Panels of the workspace: normal dock tabs of the level editor. */
namespace RailwayWorkspace
{
	inline const FName OutlinerTab = TEXT("RailwayRouteOutliner");
	inline const FName PropertiesTab = TEXT("RailwayProperties");
	inline const FName HeightProfileTab = TEXT("RailwayHeightProfile");
	inline const FName ValidationTab = TEXT("RailwayValidation");

	void RegisterTabs();
	void UnregisterTabs();
	void ExtendLayout(FLayoutExtender& Extender);

	/** Activates Railway Mode and shows all panels. */
	void Open();
	void ShowPanels();
	void ShowPanel(FName Id);
	/** Shows the route wizard. */
	void NewRoute();
	/** Shows the import of geodata for the open route. */
	void ImportGeodata();
	/** Shows the generation of the terrain for the open route. */
	void GenerateLandscape();
	/** Adds light and sky to the open level after a confirmation. Works without a route. */
	void AddEnvironment();
	/** Lets the user save or discard changes of the level. False if they want to stay. */
	bool AskAboutLevelChanges();
	/** Loads the terrain blocks next to a place and shows them. False if there are none. */
	bool ShowTerrain(FName RouteId, const FVector& Place);
	/** Asks for a route asset and opens it. */
	void ChooseRoute();
	/** Moves the level viewport to a place, in cm. */
	void FocusPlace(const FVector& World);

	TSharedRef<SWidget> MakeOutliner();
	TSharedRef<SWidget> MakeProperties();
	TSharedRef<SWidget> MakeHeightProfile();
	TSharedRef<SWidget> MakeValidation();
}
