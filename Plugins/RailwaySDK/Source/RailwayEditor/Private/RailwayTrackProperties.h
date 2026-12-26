#pragma once

#include "RailwayTrackEditing.h"
#include "RailwayTrackProperties.generated.h"

class FPrimitiveDrawInterface;
class FRailwayTrackLaying;
class URailwayTrackVisualDefinition;
enum class ERailwaySelectUnit : uint8;

/** Rules of selecting track. Without viewport, so that they can be tested. */
namespace RailwayTrackSelection
{
	bool IsTrackItem(const FRailwaySelectionItem& Item);
	/** The item under the mouse. A segment outside of all sections stands for itself. */
	FRailwaySelectionItem ItemAt(const FRailwayTrackView& View, int32 Element, ERailwaySelectUnit Unit);
	/** Click: only this. bToggle (Ctrl): add or remove. bRange (Shift): everything from Anchor to here in the same track. */
	TArray<FRailwaySelectionItem> Click(const TArray<FRailwaySelectionItem>& Selected, const TOptional<FRailwayTrackHit>& Hit, ERailwaySelectUnit Unit, bool bToggle, bool bRange, FRailwayTrackHit& Anchor);
	/** Where a range starts after a selection made elsewhere: at its last item. */
	FRailwayTrackHit AnchorOf(const TArray<FRailwaySelectionItem>& Selected);
	/** Items with a point inside of a screen rectangle. Project returns false behind the camera. */
	TArray<FRailwaySelectionItem> InRectangle(const FBox2D& Screen, const TFunction<bool(const FVector& World, FVector2D& Screen)>& Project, ERailwaySelectUnit Unit);
	/** IDs of the tracks to which the selected items belong. */
	TArray<FName> Tracks(const TArray<FRailwaySelectionItem>& Items);
	/** World box of the track items; invalid if there are none. */
	FBox Bounds(const TArray<FRailwaySelectionItem>& Items);

	/** Items is the selection of the editor. */
	void DrawSelected(FPrimitiveDrawInterface& PDI, const TArray<FRailwaySelectionItem>& Items);
	void DrawPreview(FPrimitiveDrawInterface& PDI, const FRailwayTrackLaying& Laying);
	/** A message in the corner of the editor. */
	void Tell(const FText& Text, bool bError = true);
}

/** Values of a selected track, section or segment for the panel Route Properties. Several at once show shared values; different ones appear as Multiple Values. */
UCLASS(Transient)
class URailwayTrackProperties : public UObject
{
	GENERATED_BODY()

public:
	/** Name of the track or section. A segment has no name. */
	UPROPERTY(EditAnywhere, Category = "Selection", meta = (EditCondition = "bHasName", HideEditConditionToggle))
	FText Name;

	UPROPERTY(VisibleAnywhere, Category = "Selection")
	FText Kind;

	UPROPERTY(VisibleAnywhere, Category = "Selection")
	FText Track;

	/** Applies to the whole track, also if only a segment is selected. */
	UPROPERTY(EditAnywhere, Category = "Construction", meta = (DisplayName = "Track Construction (whole track)"))
	TSoftObjectPtr<URailwayTrackVisualDefinition> Visual;

	UPROPERTY(VisibleAnywhere, Category = "Construction", meta = (DisplayName = "Gauge (mm)"))
	double GaugeMillimeters = 0;

	UPROPERTY(VisibleAnywhere, Category = "Geometry", meta = (DisplayName = "Length (m)"))
	double LengthMeters = 0;

	UPROPERTY(VisibleAnywhere, Category = "Geometry")
	int32 Segments = 0;

	UPROPERTY(VisibleAnywhere, Category = "Geometry", meta = (DisplayName = "Smallest Radius"))
	FText Radius;

	UPROPERTY(VisibleAnywhere, Category = "Height", meta = (DisplayName = "Start Elevation (m)"))
	double StartElevation = 0;

	UPROPERTY(VisibleAnywhere, Category = "Height", meta = (DisplayName = "End Elevation (m)"))
	double EndElevation = 0;

	UPROPERTY(VisibleAnywhere, Category = "Height", meta = (DisplayName = "Start Gradient (per mille)"))
	double StartGradient = 0;

	UPROPERTY(VisibleAnywhere, Category = "Height", meta = (DisplayName = "End Gradient (per mille)"))
	double EndGradient = 0;

	UPROPERTY(VisibleAnywhere, Category = "Height", meta = (DisplayName = "Largest Cant (mm)"))
	double CantMillimeters = 0;

	UPROPERTY(VisibleAnywhere, Category = "Connections", meta = (DisplayName = "At Start"))
	FText StartConnection;

	UPROPERTY(VisibleAnywhere, Category = "Connections", meta = (DisplayName = "At End"))
	FText EndConnection;

	/** Persistent ID in the asset. */
	UPROPERTY(VisibleAnywhere, AdvancedDisplay, Category = "Selection", meta = (DisplayName = "ID"))
	FString Id;

	UPROPERTY()
	bool bHasName = false;

	FRailwaySelectionItem Item;

	/** False if the item does not exist any more. */
	bool Read(const FRailwaySelectionItem& InItem);
	virtual void PostEditChangeProperty(FPropertyChangedEvent& Event) override;
};
