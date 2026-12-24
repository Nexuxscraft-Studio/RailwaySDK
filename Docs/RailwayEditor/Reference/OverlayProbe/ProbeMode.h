#pragma once
#include "CoreMinimal.h"
#include "Tools/UEdMode.h"
#include "InteractiveTool.h"
#include "InteractiveToolBuilder.h"
#include "BaseBehaviors/ClickDragBehavior.h"
#include "BaseBehaviors/MouseHoverBehavior.h"
#include "ProbeMode.generated.h"
// Compile check only: base types proposed for RailwayEditor.
UCLASS()
class UProbeTool : public UInteractiveTool, public IHoverBehaviorTarget, public IClickBehaviorTarget
{
	GENERATED_BODY()
public:
	virtual void Setup() override;
	virtual FInputRayHit BeginHoverSequenceHitTest(const FInputDeviceRay&) override { return FInputRayHit(0.f); }
	virtual void OnBeginHover(const FInputDeviceRay&) override {}
	virtual bool OnUpdateHover(const FInputDeviceRay&) override { return true; }
	virtual void OnEndHover() override {}
	virtual FInputRayHit IsHitByClick(const FInputDeviceRay&) override { return FInputRayHit(0.f); }
	virtual void OnClicked(const FInputDeviceRay&) override {}
};
UCLASS()
class UProbeEdMode : public UEdMode
{
	GENERATED_BODY()
public:
	UProbeEdMode();
	virtual TMap<FName, TArray<TSharedPtr<FUICommandInfo>>> GetModeCommands() const override { return {}; }
};
