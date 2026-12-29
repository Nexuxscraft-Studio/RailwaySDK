#include "RailwayEditorMode.h"
#include "Editor.h"
#include "Tools/EdModeInteractiveToolsContext.h"
#include "Framework/Commands/UICommandList.h"
#include "GeoUnreal/RailwayRouteAnchor.h"
#include "InteractiveToolManager.h"
#include "RailwayEditorExtensions.h"
#include "RailwayEditorModeToolkit.h"
#include "RailwayEditorSubsystem.h"
#include "RailwayTrackProperties.h"
#include "RailwayTrackTools.h"
#include "RailwayWorkspace.h"
#include "ToolContextInterfaces.h"
#include "Selection.h"
#include "Styling/AppStyle.h"

#define LOCTEXT_NAMESPACE "RailwayEditor"

const FEditorModeID URailwayEditorMode::ModeId = TEXT("EM_Railway");

namespace
{
const FRailwayEditorExtensions& Extensions() { return static_cast<const FRailwayEditorExtensions&>(IRailwayEditorExtensions::Get()); }
}

URailwayEditorMode::URailwayEditorMode()
{
	Info = FEditorModeInfo(ModeId, LOCTEXT("ModeName", "Railway"), FSlateIcon(FAppStyle::GetAppStyleSetName(), "Icons.Layout"), true);
}

void URailwayEditorMode::CreateToolkit()
{
	Toolkit = MakeShared<FRailwayEditorModeToolkit>();
}

void URailwayEditorMode::Enter()
{
	Super::Enter();
	IRailwayEditorExtensions::Get().OnChanged.AddUObject(this, &URailwayEditorMode::SyncTools);
	URailwayEditorSubsystem::Get()->OnChanged.AddUObject(this, &URailwayEditorMode::StopToolIfBlocked);
	SyncTools();
	if (auto* Tools = Cast<UEditorInteractiveToolsContext>(GetInteractiveToolsContext()))
	{
		Tools->OnRender.AddUObject(this, &URailwayEditorMode::DrawSelection);
		Tools->SetDeactivateToolsOnSaveWorld(false); // our tools keep nothing in the level, so saving need not interrupt them
	}
}

void URailwayEditorMode::Exit()
{
	if (auto* Tools = Cast<UEditorInteractiveToolsContext>(GetInteractiveToolsContext())) Tools->OnRender.RemoveAll(this);
	IRailwayEditorExtensions::Get().OnChanged.RemoveAll(this);
	if (auto* Editor = URailwayEditorSubsystem::Get()) Editor->OnChanged.RemoveAll(this);
	Registered.Reset();
	Super::Exit(); // cancels a running tool
}

void URailwayEditorMode::SyncTools()
{
	UInteractiveToolManager* Manager = GetToolManager();
	if (!Manager || !Toolkit) return;
	for (auto It = Registered.CreateIterator(); It; ++It)
	{
		if (Extensions().FindTool(It.Key())) continue;
		if (IsRunning(It.Key())) CancelTool();
		Manager->UnregisterToolType(It.Key().ToString());
		Toolkit->GetToolkitCommands()->UnmapAction(It.Value());
		It.RemoveCurrent();
	}
	for (const auto& Tool : Extensions().AllTools())
	{
		if (!Tool.Builder || Registered.Contains(Tool.Id)) continue;
		RegisterTool(Tool.Command, Tool.Id.ToString(), Tool.Builder(this));
		Registered.Add(Tool.Id, Tool.Command);
	}
}

void URailwayEditorMode::CancelTool()
{
	// Through the context, not the tool manager: the context also restores the viewport settings.
	if (UInteractiveToolsContext* Tools = GetInteractiveToolsContext()) Tools->DeactivateAllActiveTools(EToolShutdownType::Cancel);
}

void URailwayEditorMode::StopToolIfBlocked()
{
	FText WhyNot;
	for (const auto& Entry : Registered)
		if (const auto Tool = Extensions().FindTool(Entry.Key); Tool && IsRunning(Entry.Key) && !CanRun(*Tool, WhyNot))
		{
			CancelTool();
			return;
		}
}

bool URailwayEditorMode::CanRun(const FRailwayToolDescriptor& Tool, FText& WhyNot)
{
	const auto* Editor = URailwayEditorSubsystem::Get();
	return Editor && (Tool.CanRun ? Tool.CanRun(Editor->Context(), WhyNot) : Editor->CanEdit(WhyNot));
}

bool URailwayEditorMode::ShouldToolStartBeAllowed(const FString& ToolIdentifier) const
{
	const auto Tool = Extensions().FindTool(FName(ToolIdentifier));
	FText WhyNot;
	return Super::ShouldToolStartBeAllowed(ToolIdentifier) && Tool && CanRun(*Tool, WhyNot);
}

void URailwayEditorMode::Run(FName ToolId)
{
	const auto Tool = Extensions().FindTool(ToolId);
	FText WhyNot;
	if (!Tool || !CanRun(*Tool, WhyNot)) return;
	if (Tool->Execute) Tool->Execute();
	else if (Toolkit)
	{
		Toolkit->GetToolkitCommands()->TryExecuteAction(Tool->Command.ToSharedRef());
		if (ToolId == RailwayTools::Lay) RailwayWorkspace::BringForward(RailwayWorkspace::PlacementTab);
		else if (ToolId == RailwayTools::Select || ToolId == RailwayTools::Edit) RailwayWorkspace::BringForward(RailwayWorkspace::PropertiesTab);
	}
}

bool URailwayEditorMode::IsRunning(FName ToolId) const
{
	UInteractiveToolManager* Manager = GetToolManager();
	return Manager && Manager->HasActiveTool(EToolSide::Mouse) && FName(Manager->GetActiveToolName(EToolSide::Mouse)) == ToolId;
}

/** Selected track stays visible with every tool, also if it was selected in the outliner. */
void URailwayEditorMode::DrawSelection(IToolsContextRenderAPI* API)
{
	if (const auto* Editor = URailwayEditorSubsystem::Get(); Editor && !Editor->Selection().IsEmpty() && API->GetPrimitiveDrawInterface())
		RailwayTrackSelection::DrawSelected(*API->GetPrimitiveDrawInterface(), Editor->Selection());
	if (API->GetPrimitiveDrawInterface()) RailwayTrackSelection::DrawDraft(*API->GetPrimitiveDrawInterface());
}

TOptional<FBox> URailwayEditorMode::SelectedPlace() const
{
	const auto* Editor = URailwayEditorSubsystem::Get();
	const auto* Context = Editor ? Editor->Context() : nullptr;
	const auto* Anchor = Context ? Context->Anchor() : nullptr;
	if (!Anchor || Editor->Selection().IsEmpty() || GEditor->GetSelectedActorCount() > 0) return {};
	const FBox Track = RailwayTrackSelection::Bounds(Editor->Selection());
	return Track.IsValid ? Track.ExpandBy(500) : FBox::BuildAABB(Anchor->GetActorLocation(), FVector(5000));
}

bool URailwayEditorMode::HasCustomViewportFocus() const
{
	return Super::HasCustomViewportFocus() || SelectedPlace().IsSet();
}

FBox URailwayEditorMode::ComputeCustomViewportFocus() const
{
	if (Super::HasCustomViewportFocus()) return Super::ComputeCustomViewportFocus();
	const auto Place = SelectedPlace();
	return Place ? *Place : FBox(ForceInit);
}

#undef LOCTEXT_NAMESPACE
