#include "ProbeMode.h"
#include "BaseBehaviors/SingleClickBehavior.h"
void UProbeTool::Setup()
{
	UInteractiveTool::Setup();
	auto* Hover = NewObject<UMouseHoverBehavior>(this); Hover->Initialize(this); AddInputBehavior(Hover);
	auto* Click = NewObject<USingleClickInputBehavior>(this); Click->Initialize(this); AddInputBehavior(Click);
}
UProbeEdMode::UProbeEdMode() { Info = FEditorModeInfo(TEXT("EM_RailwayProbe"), NSLOCTEXT("Probe", "Mode", "Railway Probe"), FSlateIcon(), true); }
