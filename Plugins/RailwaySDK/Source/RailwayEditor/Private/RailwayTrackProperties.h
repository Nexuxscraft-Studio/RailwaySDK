#pragma once

#include "RailwayTrackEditing.h"
#include "RailwayTrackProperties.generated.h"

class FPrimitiveDrawInterface;
class FRailwayTrackLaying;
enum class ERailwaySelectUnit : uint8;

UENUM()
enum class ERailwayCurveSide : uint8 { Left, Right };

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
	/** Changed geometry that is not applied yet, and the places shown together with the height profile. */
	void DrawDraft(FPrimitiveDrawInterface& PDI);
	/** A message in the corner of the editor. */
	void Tell(const FText& Text, bool bError = true);
}

/** Values of a selected track, section or segment for the panel Route Properties. Several at once show shared values; different ones appear as Multiple Values. */
UCLASS(Transient, meta = (PrioritizeCategories = "Selection Geometry Height Cant Construction Connections Advanced"))
class URailwayTrackProperties : public UObject
{
	GENERATED_BODY()

public:
	/** Name of the track or section. A segment has no name. */
	UPROPERTY(EditAnywhere, Category = "Selection", meta = (EditCondition = "bHasName", HideEditConditionToggle))
	FText Name;

	/** What is selected: a track, a segment or a section. */
	UPROPERTY(VisibleAnywhere, Category = "Selection")
	FText Kind;

	/** The track to which the selection belongs. */
	UPROPERTY(VisibleAnywhere, Category = "Selection")
	FText Track;

	/** Belongs to the geometry of the track. A construction never changes it. FRailwayTrackDetails adds the other rows of this category. */
	UPROPERTY(VisibleAnywhere, Category = "Construction", meta = (DisplayName = "Gauge of Track (mm)"))
	double GaugeMillimeters = 0;

	/** Which end stays is chosen above. The length of a whole track or section follows from its segments. */
	UPROPERTY(EditAnywhere, Category = "Geometry", meta = (DisplayName = "Length (m)", EditCondition = "bSegment", HideEditConditionToggle))
	double LengthMeters = 0;

	/** Number of straights, curves and transitions in the selection. */
	UPROPERTY(VisibleAnywhere, Category = "Geometry")
	int32 Segments = 0;

	/** Of all curves in the selection. */
	UPROPERTY(VisibleAnywhere, Category = "Geometry", meta = (DisplayName = "Smallest Radius", EditCondition = "!bArc", HideEditConditionToggle, EditConditionHides))
	FText Radius;

	/** Radius of the reference line. What stays in place is chosen above. */
	UPROPERTY(EditAnywhere, Category = "Geometry", meta = (DisplayName = "Radius (m)", EditCondition = "bArc", HideEditConditionToggle, EditConditionHides))
	double RadiusMeters = 0;

	/** In the direction of travel. */
	UPROPERTY(EditAnywhere, Category = "Geometry", meta = (EditCondition = "bArc", HideEditConditionToggle, EditConditionHides))
	ERailwayCurveSide Side = ERailwayCurveSide::Right;

	/** Changes the length. */
	UPROPERTY(EditAnywhere, Category = "Geometry", meta = (DisplayName = "Arc Angle (deg)", EditCondition = "bArc", HideEditConditionToggle, EditConditionHides))
	double ArcAngleDegrees = 0;

	/** The same value as the radius: 1 / radius, positive to the right. */
	UPROPERTY(EditAnywhere, Category = "Advanced", meta = (DisplayName = "Curvature (1/m)", MaxFractionalDigits = 9, EditCondition = "bArc", HideEditConditionToggle, EditConditionHides))
	double CurvaturePerMeter = 0;

	/** 1 / radius, positive to the right, 0 is straight. */
	UPROPERTY(EditAnywhere, Category = "Geometry", meta = (DisplayName = "Start Curvature (1/m)", MaxFractionalDigits = 9, EditCondition = "bTransition", HideEditConditionToggle, EditConditionHides))
	double StartCurvaturePerMeter = 0;

	/** 1 / radius, positive to the right, 0 is straight. */
	UPROPERTY(EditAnywhere, Category = "Geometry", meta = (DisplayName = "End Curvature (1/m)", MaxFractionalDigits = 9, EditCondition = "bTransition", HideEditConditionToggle, EditConditionHides))
	double EndCurvaturePerMeter = 0;

	/** Clockwise from the north of the map grid. A new value turns the whole track around its start. */
	UPROPERTY(EditAnywhere, Category = "Geometry", meta = (DisplayName = "Start Direction (deg)", EditCondition = "bTrack", HideEditConditionToggle, EditConditionHides))
	double StartDirectionDegrees = 0;

	/** A new value sets the height at this place. Whether later heights or gradients stay is chosen in the group Geometry. */
	UPROPERTY(EditAnywhere, Category = "Height", meta = (DisplayName = "Start Elevation (m)", EditCondition = "bValid", HideEditConditionToggle))
	double StartElevation = 0;

	/** A new value sets the height at this place. Whether later heights or gradients stay is chosen in the group Geometry. */
	UPROPERTY(EditAnywhere, Category = "Height", meta = (DisplayName = "End Elevation (m)", EditCondition = "bValid", HideEditConditionToggle))
	double EndElevation = 0;

	/** In the middle of the selection. A new value makes one constant gradient from start to end, with vertical curves at both ends. */
	UPROPERTY(EditAnywhere, Category = "Height", meta = (DisplayName = "Gradient (per mille)", EditCondition = "bValid", HideEditConditionToggle))
	double Gradient = 0;

	/** Rise in the direction of travel at the start of the selection. Negative: falling. */
	UPROPERTY(VisibleAnywhere, Category = "Height", meta = (DisplayName = "Start Gradient (per mille)"))
	double StartGradient = 0;

	/** Rise in the direction of travel at the end of the selection. Negative: falling. */
	UPROPERTY(VisibleAnywhere, Category = "Height", meta = (DisplayName = "End Gradient (per mille)"))
	double EndGradient = 0;

	/** Vertical curves with their radius are changed in the height profile. */
	UPROPERTY(VisibleAnywhere, Category = "Height", meta = (DisplayName = "Smallest Vertical Radius"))
	FText VerticalRadius;

	/** Positive raises the left rail, negative the right one, seen in the direction of travel. Track Placement asks for the outer rail of the curve instead. */
	UPROPERTY(EditAnywhere, Category = "Cant", meta = (DisplayName = "Start Cant (mm)", EditCondition = "bValid", HideEditConditionToggle))
	double StartCantMillimeters = 0;

	/** Positive raises the left rail, negative the right one, seen in the direction of travel. Track Placement asks for the outer rail of the curve instead. */
	UPROPERTY(EditAnywhere, Category = "Cant", meta = (DisplayName = "End Cant (mm)", EditCondition = "bValid", HideEditConditionToggle))
	double EndCantMillimeters = 0;

	/** Largest height of one rail above the other in the selection. */
	UPROPERTY(VisibleAnywhere, Category = "Cant", meta = (DisplayName = "Largest Cant (mm)"))
	double CantMillimeters = 0;

	/** Track that is connected to the start. */
	UPROPERTY(VisibleAnywhere, Category = "Connections", meta = (DisplayName = "At Start"))
	FText StartConnection;

	/** Track that is connected to the end. */
	UPROPERTY(VisibleAnywhere, Category = "Connections", meta = (DisplayName = "At End"))
	FText EndConnection;

	/** Persistent ID in the asset. */
	UPROPERTY(VisibleAnywhere, Category = "Advanced", meta = (DisplayName = "ID"))
	FString Id;

	UPROPERTY()
	bool bHasName = false;
	UPROPERTY()
	bool bSegment = false;
	UPROPERTY()
	bool bArc = false;
	UPROPERTY()
	bool bTransition = false;
	UPROPERTY()
	bool bTrack = false;
	UPROPERTY()
	bool bValid = false;

	FRailwaySelectionItem Item;
	double ExactCurvature = 0; // of a curve, not rounded for display

	/** False if the item does not exist any more. */
	bool Read(const FRailwaySelectionItem& InItem);
	virtual void PreEditChange(FProperty* Property) override;
	virtual void PostEditChangeProperty(FPropertyChangedEvent& Event) override;
	/** A new value is being used. Reading the objects again now would overwrite it. */
	static bool IsInUse() { return bInUse; }

private:
	static bool bInUse;
	/** The change of the track for a new value of Member. Unset if Member is not a value of the geometry. */
	TFunction<Railway::Edit::FChanged(const Railway::Track::FTrackAlignmentDesc&)> ChangeFor(FName Member, FName& OutTrack) const;
};
