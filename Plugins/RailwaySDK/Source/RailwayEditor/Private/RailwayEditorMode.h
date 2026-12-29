#pragma once

#include "Tools/UEdMode.h"
#include "RailwayEditorMode.generated.h"

struct FRailwayToolDescriptor;

/**
 * Railway Mode. Actor selection, gizmo and camera work as in Selection Mode; only a running railway tool takes viewport input.
 * Tools come from IRailwayEditorExtensions.
 */
UCLASS()
class URailwayEditorMode : public UEdMode
{
	GENERATED_BODY()

public:
	static const FEditorModeID ModeId;
	URailwayEditorMode();

	virtual void Enter() override;
	virtual void Exit() override;
	virtual void CreateToolkit() override;
	virtual void ModeTick(float DeltaTime) override { StopToolIfBlocked(); }
	virtual bool IsCompatibleWith(FEditorModeID Other) const override { return false; }
	virtual bool ShouldToolStartBeAllowed(const FString& ToolIdentifier) const override;
	/** F frames the route if a part of it is selected and no actor is. */
	virtual bool HasCustomViewportFocus() const override;
	virtual FBox ComputeCustomViewportFocus() const override;

	static bool CanRun(const FRailwayToolDescriptor& Tool, FText& WhyNot);
	/** A viewport tool starts with the next tick of the viewport. */
	void Run(FName ToolId);
	bool IsRunning(FName ToolId) const;
	/** Ends the running tool. Not from inside of its own input. */
	void StopTool() { CancelTool(); }
	/** False after the engine has really ended the mode, which is later than IsModeActive says. */
	bool HasToolkit() const { return Toolkit.IsValid(); }

private:
	void SyncTools();
	void CancelTool();
	void StopToolIfBlocked();
	TOptional<FBox> SelectedPlace() const;
	void DrawSelection(class IToolsContextRenderAPI* API);

	TMap<FName, TSharedPtr<FUICommandInfo>> Registered;
};
