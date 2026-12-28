#pragma once

#include "RailwayHeightProfile.h"
#include "Widgets/SLeafWidget.h"

/** Draws FRailwayHeightProfile and works on it with mouse and keys. */
class SRailwayHeightProfile final : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SRailwayHeightProfile) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& Args, const TSharedRef<FRailwayHeightProfile>& InProfile);

	virtual void Tick(const FGeometry& Geometry, const double Time, const float Delta) override;
	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& Cull, FSlateWindowElementList& Out, int32 Layer, const FWidgetStyle& Style, bool bEnabled) const override;
	static constexpr float LeastHeight = 200;
	virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D(400, 260); }
	virtual bool SupportsKeyboardFocus() const override { return true; }

	virtual FReply OnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event) override;
	virtual FReply OnMouseButtonUp(const FGeometry& Geometry, const FPointerEvent& Event) override;
	virtual FReply OnMouseMove(const FGeometry& Geometry, const FPointerEvent& Event) override;
	virtual FReply OnMouseButtonDoubleClick(const FGeometry& Geometry, const FPointerEvent& Event) override;
	virtual FReply OnMouseWheel(const FGeometry& Geometry, const FPointerEvent& Event) override;
	virtual FReply OnKeyDown(const FGeometry& Geometry, const FKeyEvent& Event) override;
	virtual void OnMouseLeave(const FPointerEvent& Event) override;
	virtual void OnMouseCaptureLost(const FCaptureLostEvent& Event) override;
	virtual FCursorReply OnCursorQuery(const FGeometry& Geometry, const FPointerEvent& Event) const override;

private:
	/** In the row of stations. Points are not picked there, so dragging with the left button sets the range. */
	bool IsInStations(const FVector2D& At) const;
	/** Station of the track that is shown: a border close to the mouse, otherwise a round value. */
	double RangeStation(double PixelX) const;
	void SetRange();

	TSharedPtr<FRailwayHeightProfile> Profile;
	TOptional<FVector2D> Ranging; // both ends of a range while it is dragged
	bool bOverStations = false;
	TOptional<FRailwayHeightProfile::FHit> Pressed;
	FVector2D From = FVector2D::ZeroVector;
	bool bMoved = false, bPanning = false;
};
