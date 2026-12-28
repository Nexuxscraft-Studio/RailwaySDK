#pragma once

#include "BaseBehaviors/BehaviorTargetInterfaces.h"
#include "InteractiveTool.h"
#include "InteractiveToolBuilder.h"
#include "RailwayTrackHandles.h"
#include "RailwayTrackLaying.h"
#include "RailwayTrackTools.generated.h"

class UMouseHoverBehavior;

namespace RailwayTools
{
	inline const FName Lay = TEXT("Railway.LayTrack");
	inline const FName Select = TEXT("Railway.SelectTrack");
	inline const FName Edit = TEXT("Railway.EditTrack");
	/** Registers the area Tracks, its tools and its checks. */
	void Register(FName Owner);
}

UCLASS()
class URailwayLayTrackToolBuilder : public UInteractiveToolBuilder
{
	GENERATED_BODY()
public:
	virtual bool CanBuildTool(const FToolBuilderState&) const override { return true; }
	virtual UInteractiveTool* BuildTool(const FToolBuilderState& State) const override;
};

UCLASS()
class URailwaySelectTrackToolBuilder : public UInteractiveToolBuilder
{
	GENERATED_BODY()
public:
	virtual bool CanBuildTool(const FToolBuilderState&) const override { return true; }
	virtual UInteractiveTool* BuildTool(const FToolBuilderState& State) const override;
};

UCLASS()
class URailwayEditTrackToolBuilder : public UInteractiveToolBuilder
{
	GENERATED_BODY()
public:
	virtual bool CanBuildTool(const FToolBuilderState&) const override { return true; }
	virtual UInteractiveTool* BuildTool(const FToolBuilderState& State) const override;
};

/** Mouse and keys for FRailwayTrackLaying. Right and middle button, Alt with a button and the plain wheel stay with the camera. */
UCLASS()
class URailwayLayTrackTool : public UInteractiveTool, public IClickBehaviorTarget, public IHoverBehaviorTarget, public IMouseWheelBehaviorTarget, public IKeyInputBehaviorTarget
{
	GENERATED_BODY()

public:
	/** The running tool, or null. */
	static URailwayLayTrackTool* Active();
	FRailwayTrackLaying* Laying() const { return Session.Get(); }

	virtual void Setup() override;
	virtual void Shutdown(EToolShutdownType Type) override;
	virtual void Render(IToolsContextRenderAPI* API) override;
	virtual void DrawHUD(FCanvas* Canvas, IToolsContextRenderAPI* API) override;
	virtual bool HasCancel() const override { return true; }

	virtual void OnUpdateModifierState(int, bool) override {}
	virtual void OnForceEndCapture() override {}
	virtual FInputRayHit IsHitByClick(const FInputDeviceRay&) override { return FInputRayHit(0); }
	virtual void OnClicked(const FInputDeviceRay& Pos) override;
	virtual FInputRayHit BeginHoverSequenceHitTest(const FInputDeviceRay&) override { return FInputRayHit(0); }
	virtual void OnBeginHover(const FInputDeviceRay& Pos) override { OnUpdateHover(Pos); }
	virtual bool OnUpdateHover(const FInputDeviceRay& Pos) override;
	virtual void OnEndHover() override;
	virtual FInputRayHit ShouldRespondToMouseWheel(const FInputDeviceRay&) override { return FInputRayHit(0); }
	virtual void OnMouseWheelScrollUp(const FInputDeviceRay&) override { Wheel(1); }
	virtual void OnMouseWheelScrollDown(const FInputDeviceRay&) override { Wheel(-1); }
	virtual void OnKeyPressed(const FKey& Key) override;

	void Finish();
	void Cancel();

private:
	enum class EWheel : uint8 { Radius, Gradient, Elevation };
	void Wheel(double Steps);

	TSharedPtr<FRailwayTrackLaying> Session;
	EWheel WheelFor = EWheel::Radius;
	FVector2D Mouse = FVector2D::ZeroVector;
};

/** Selecting track in the viewport. The left button selects; the camera uses the other buttons. */
UCLASS()
class URailwaySelectTrackTool : public UInteractiveTool, public IClickDragBehaviorTarget, public IKeyInputBehaviorTarget
{
	GENERATED_BODY()

public:
	virtual void Setup() override;
	virtual void Render(IToolsContextRenderAPI* API) override;
	virtual void DrawHUD(FCanvas* Canvas, IToolsContextRenderAPI* API) override;
	virtual bool HasCancel() const override { return true; }

	virtual void OnUpdateModifierState(int Id, bool bOn) override { (Id == 1 ? bShift : bCtrl) = bOn; }
	virtual void OnForceEndCapture() override {}
	virtual FInputRayHit CanBeginClickDragSequence(const FInputDeviceRay&) override { return FInputRayHit(0); }
	virtual void OnClickPress(const FInputDeviceRay& Pos) override;
	virtual void OnClickDrag(const FInputDeviceRay& Pos) override;
	virtual void OnClickRelease(const FInputDeviceRay& Pos) override;
	virtual void OnTerminateDragSequence() override { bDragging = bPressed = false; }
	virtual void OnKeyPressed(const FKey& Key) override;

protected:
	bool bShift = false, bCtrl = false, bPressed = false, bDragging = false;
	FVector2D From = FVector2D::ZeroVector, To = FVector2D::ZeroVector;
	FMatrix ViewProjection = FMatrix::Identity;
	FIntRect ViewRect;
	FRailwayTrackHit Anchor;
	TArray<FRailwaySelectionItem> Selected; // by this tool
};

/**
 * Selecting and changing track in the viewport. Handles of the selected segment, section or track change the shared draft; Enter applies
 * it and Esc drops it. Everything else is as in Select Track.
 */
UCLASS()
class URailwayEditTrackTool : public URailwaySelectTrackTool, public IHoverBehaviorTarget
{
	GENERATED_BODY()

public:
	virtual void Setup() override;
	virtual void Shutdown(EToolShutdownType Type) override;
	virtual void Render(IToolsContextRenderAPI* API) override;
	virtual void DrawHUD(FCanvas* Canvas, IToolsContextRenderAPI* API) override;

	virtual void OnUpdateModifierState(int Id, bool bOn) override { Super::OnUpdateModifierState(Id, bOn); }
	virtual void OnForceEndCapture() override { OnTerminateDragSequence(); }
	virtual void OnClickPress(const FInputDeviceRay& Pos) override;
	virtual void OnClickDrag(const FInputDeviceRay& Pos) override;
	virtual void OnClickRelease(const FInputDeviceRay& Pos) override;
	virtual void OnTerminateDragSequence() override;
	virtual void OnKeyPressed(const FKey& Key) override;

	virtual FInputRayHit BeginHoverSequenceHitTest(const FInputDeviceRay&) override { return FInputRayHit(0); }
	virtual void OnBeginHover(const FInputDeviceRay& Pos) override { OnUpdateHover(Pos); }
	virtual bool OnUpdateHover(const FInputDeviceRay& Pos) override;
	virtual void OnEndHover() override;

	/** Splits the track under the mouse, or at the marked place. */
	void SplitHere();

private:
	TOptional<FRailwayTrackHandle> HandleAt(const FVector2D& Pixel) const;
	TOptional<FVector> TargetOf(const FRay& World) const;

	TOptional<FRailwayTrackHandle> Held, Near;
	FVector Grabbed = FVector::ZeroVector; // from the mouse to the handle
	FVector Eye = FVector::ZeroVector; // route-local metres
	FVector2D Mouse = FVector2D::ZeroVector;
	bool bMovedHandle = false;
};
