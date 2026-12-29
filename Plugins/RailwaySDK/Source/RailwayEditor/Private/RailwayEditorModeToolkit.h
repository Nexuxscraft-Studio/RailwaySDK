#pragma once

#include "Toolkits/BaseToolkit.h"

/** Toolbar below the main toolbar and status text in the viewport. The mode has no toolbox panel. */
class FRailwayEditorModeToolkit final : public FModeToolkit
{
public:
	virtual ~FRailwayEditorModeToolkit() override;
	virtual void Init(const TSharedPtr<IToolkitHost>& Host, TWeakObjectPtr<UEdMode> Mode) override;
	virtual FName GetToolkitFName() const override { return TEXT("RailwayEditorMode"); }
	virtual FText GetBaseToolkitName() const override;
	virtual void InvokeUI() override {}
	virtual void RequestModeUITabs() override {}
	virtual void ExtendSecondaryModeToolbar(UToolMenu* Menu) override;

	/** Route, camera position and the reason why editing is off. */
	static FText StatusText();
	/** One check mark for each panel, Show All and Reset Railway Layout. */
	static void FillPanelMenu(UToolMenu* Menu);
	/** Checked while the panel is open; a click opens or closes this one only. */
	static FUIAction PanelAction(FName Id);

private:
	void RefreshToolbar();
	void OnActiveViewport(TSharedPtr<IAssetViewport> Old, TSharedPtr<IAssetViewport> New);

	TSharedPtr<SWidget> Status;
	FName ToolbarName;
};
