#pragma once

#include "CoreMinimal.h"
#include "Framework/Docking/TabManager.h"

class FLayoutExtender;
class SWidget;
class URailwayRouteDefinition;

/** Panels of the workspace: normal dock tabs of the level editor. */
namespace RailwayWorkspace
{
	inline const FName OutlinerTab = TEXT("RailwayRouteOutliner");
	inline const FName PropertiesTab = TEXT("RailwayProperties");
	inline const FName HeightProfileTab = TEXT("RailwayTrackProfile"); // not the ID of the empty panel of Build 006.4, whose saved place is too low
	inline const FName ValidationTab = TEXT("RailwayValidation");
	inline const FName PlacementTab = TEXT("RailwayTrackPlacement");
	inline const FName SnappingTab = TEXT("RailwayTrackSnapping");

	void RegisterTabs();
	void UnregisterTabs();
	void ExtendLayout(FLayoutExtender& Extender);

	struct FPanelInfo { FName Id; FText Name, Tooltip; FName Icon; };
	/** All panels in the order of the menu Panels. */
	TArray<FPanelInfo> AllPanels();

	/** Activates Railway Mode. The panels stay as the user left them; only if none is open, the usual ones are shown. */
	void Open();
	void ShowPanels();
	/** Opens the panel if necessary. Only for buttons that name it. */
	void ShowPanel(FName Id);
	void ClosePanel(FName Id);
	/** In front of its neighbours if it is open. A closed panel stays closed, and the keyboard stays where it is. */
	void BringForward(FName Id);
	/** Wherever the panel is docked, also in a window of its own. Null if it is closed. */
	TSharedPtr<class SDockTab> FindPanel(FName Id);
	/** Asks, and then arranges the windows of the level editor for work on routes. The only way in which a saved arrangement is replaced. */
	void AskToResetLayout();
	/** In the next frames, because the main window is built again. False while the game is running or a preview is open. */
	bool ResetLayout(FText& Error);
	/** What Window > Load Layout of the engine does. That function is not open to plugins, but its steps are. */
	using FMakeLayout = TFunction<TSharedRef<FTabManager::FLayout>(FName LayoutName)>;
	/** Takes a few frames, because Railway Mode has to end first and starts again in the new window. */
	void ApplyLayout(FMakeLayout Make);
	/** The user selected track: its values come to the front, unless the panel is closed or track is being laid. */
	void ShowSelected();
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
	/**
	 * Opens a route together with its level, after asking about unsaved changes. A route without a level is offered the level
	 * that contains it. False if the user cancelled.
	 */
	bool OpenRoute(URailwayRouteDefinition* Route);
	/** Tests answer questions with this. */
	extern TFunction<EAppReturnType::Type(const FText& Question)> Answer;
	/** Tests press the buttons of the save dialog with this. False: cancel. */
	extern TFunction<bool()> SaveDialog;
	/** Asks for a route asset and opens it. */
	void ChooseRoute();
	/** Moves the level viewport to a place, in cm. */
	void FocusPlace(const FVector& World);

	TSharedRef<SWidget> MakeOutliner();
	TSharedRef<SWidget> MakeProperties();
	TSharedRef<SWidget> MakeHeightProfile();
	TSharedRef<SWidget> MakeValidation();
	TSharedRef<SWidget> MakePlacement();
	TSharedRef<SWidget> MakeSnapping();
}
