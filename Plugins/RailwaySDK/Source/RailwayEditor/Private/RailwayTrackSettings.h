#pragma once

#include "UObject/Object.h"
#include "RailwayTrackSettings.generated.h"

class URailwayTrackVisualDefinition;

UENUM()
enum class ERailwayLayGeometry : uint8
{
	Straight,
	Curve,
	/** Transition curve (clothoid) */
	Transition
};

UENUM()
enum class ERailwayLaySide : uint8
{
	/** The side of the mouse pointer. */
	Mouse,
	Left,
	Right
};

UENUM()
enum class ERailwayLayRadius : uint8
{
	/** Use the value of Radius. */
	Fixed UMETA(DisplayName = "Fixed Value"),
	/** The curve passes through the mouse pointer. */
	Mouse UMETA(DisplayName = "Through Mouse")
};

UENUM()
enum class ERailwayLayLength : uint8
{
	Mouse UMETA(DisplayName = "To Mouse"),
	Length UMETA(DisplayName = "Length"),
	Angle UMETA(DisplayName = "Arc Angle")
};

UENUM()
enum class ERailwayLayHeight : uint8
{
	/** The segment ends with the value of Gradient. */
	Gradient,
	/** The segment ends at the value of Elevation plus Elevation Offset. */
	Elevation
};

UENUM()
enum class ERailwayParallelSide : uint8
{
	Right,
	Left,
	/** The number of tracks counts for each side. */
	Both UMETA(DisplayName = "Both Sides")
};

UENUM()
enum class ERailwayConnectMode : uint8
{
	/** Ends that fit are connected when a segment is confirmed. */
	Auto UMETA(DisplayName = "Auto Connect"),
	/** Ends that fit are offered; Connect Ends confirms them. */
	Manual UMETA(DisplayName = "Manual Connect"),
	None UMETA(DisplayName = "No Connect")
};

/** What stays in its place when the length or curvature of laid track changes. */
UENUM()
enum class ERailwayHold : uint8
{
	/** Everything behind the segment moves. */
	Start UMETA(DisplayName = "Start Stays"),
	/** Everything in front of the segment moves. */
	End UMETA(DisplayName = "End Stays"),
	/** Both ends of the track stay; the straights beside the curve take up the change. */
	Both UMETA(DisplayName = "Both Ends Stay")
};

UENUM()
enum class ERailwayChangeHeights : uint8
{
	/** Heights stay and gradients are calculated again. */
	KeepHeights UMETA(DisplayName = "Keep Heights"),
	/** Gradients stay and later heights change. */
	KeepGradients UMETA(DisplayName = "Keep Gradients")
};

UENUM()
enum class ERailwaySelectUnit : uint8 { Segment, Section, Track };

/**
 * Values of the tools Lay Track and Select Track, remembered per user. They are starting values for work, not limits or
 * standards of a railway. Never part of a route.
 */
UCLASS(config = EditorPerProjectUserSettings)
class URailwayTrackSettings : public UObject
{
	GENERATED_BODY()

public:
	UPROPERTY(config, EditAnywhere, Category = "Geometry")
	ERailwayLayGeometry Geometry = ERailwayLayGeometry::Straight;

	/** Side of a curve or transition in the direction of travel. */
	UPROPERTY(config, EditAnywhere, Category = "Geometry", meta = (EditCondition = "Geometry != ERailwayLayGeometry::Straight", EditConditionHides))
	ERailwayLaySide Side = ERailwayLaySide::Mouse;

	UPROPERTY(config, EditAnywhere, Category = "Geometry", meta = (EditCondition = "Geometry == ERailwayLayGeometry::Curve", EditConditionHides))
	ERailwayLayRadius RadiusMode = ERailwayLayRadius::Fixed;

	/** The transition ends straight. If off, it ends with Radius. */
	UPROPERTY(config, EditAnywhere, Category = "Geometry", meta = (EditCondition = "Geometry == ERailwayLayGeometry::Transition", EditConditionHides))
	bool bTransitionToStraight = false;

	/** Ctrl + mouse wheel */
	UPROPERTY(config, EditAnywhere, Category = "Geometry", meta = (DisplayName = "Radius (m)", ClampMin = "1", UIMax = "2000", EditCondition = "Geometry != ERailwayLayGeometry::Straight", EditConditionHides))
	double RadiusMeters = 300;

	UPROPERTY(config, EditAnywhere, Category = "Geometry")
	ERailwayLayLength LengthMode = ERailwayLayLength::Mouse;

	/** Length of the straight, curve or transition itself. An added automatic transition is extra. */
	UPROPERTY(config, EditAnywhere, Category = "Geometry", meta = (DisplayName = "Segment Length (m)", ClampMin = "0.001", UIMin = "1", UIMax = "500", EditCondition = "LengthMode == ERailwayLayLength::Length", EditConditionHides))
	double LengthMeters = 50;

	/** Used for curves; other segments follow the mouse. */
	UPROPERTY(config, EditAnywhere, Category = "Geometry", meta = (DisplayName = "Arc Angle (deg)", ClampMin = "0.001", ClampMax = "359", EditCondition = "LengthMode == ERailwayLayLength::Angle", EditConditionHides))
	double ArcAngleDegrees = 30;

	/** Adds a transition wherever the curvature changes. Confirmed track is not changed. */
	UPROPERTY(config, EditAnywhere, Category = "Geometry", meta = (DisplayName = "Automatic Transition Curves"))
	bool bAutoTransitions = true;

	/** Between a straight and a curve. From curve to counter-curve it is as long as both transitions together. */
	UPROPERTY(config, EditAnywhere, Category = "Geometry", meta = (DisplayName = "Transition Length (m)", ClampMin = "0.001", UIMin = "1", UIMax = "150", EditCondition = "bAutoTransitions", EditConditionHides))
	double TransitionMeters = 30;

	/** Gives a new track its direction before the first segment, so that it can start with a curve. */
	UPROPERTY(config, EditAnywhere, Category = "Geometry", meta = (DisplayName = "Set Start Direction"))
	bool bStartDirection = false;

	/** Clockwise from the north of the map grid. */
	UPROPERTY(config, EditAnywhere, Category = "Geometry", meta = (DisplayName = "Start Direction (deg)", ClampMin = "-360", ClampMax = "360", EditCondition = "bStartDirection", EditConditionHides))
	double StartDirectionDegrees = 90;

	/** The placement points follow the terrain plus Elevation Offset. Between them the track keeps its own even geometry. */
	UPROPERTY(config, EditAnywhere, Category = "Height", meta = (DisplayName = "Snap to Terrain"))
	bool bSnapToTerrain = true;

	/** How the end of a segment gets its height without Snap to Terrain. */
	UPROPERTY(config, EditAnywhere, Category = "Height", meta = (DisplayName = "Height From", EditCondition = "!bSnapToTerrain && !bGradientLock"))
	ERailwayLayHeight HeightMode = ERailwayLayHeight::Gradient;

	/** Absolute height of the top of rail in the height system of the route, before Elevation Offset. A new track without terrain starts here. Alt + mouse wheel */
	UPROPERTY(config, EditAnywhere, Category = "Height", meta = (DisplayName = "Elevation (m)", EditCondition = "!bSnapToTerrain"))
	double ElevationMeters = 0;

	/** Top of rail above the terrain, or above Elevation. */
	UPROPERTY(config, EditAnywhere, Category = "Height", meta = (DisplayName = "Elevation Offset (m)", UIMin = "-20", UIMax = "50"))
	double ElevationOffsetMeters = 0.5;

	/** Gradient at the end of the segment; positive rises in the direction of travel. Shift + mouse wheel */
	UPROPERTY(config, EditAnywhere, Category = "Height", meta = (DisplayName = "Gradient (per mille)", ClampMin = "-499", ClampMax = "499", UIMin = "-80", UIMax = "80"))
	double GradientPermille = 0;

	/** Every segment ends with Gradient. Terrain and Elevation are not used; an end with another height is refused. */
	UPROPERTY(config, EditAnywhere, Category = "Height", meta = (DisplayName = "Gradient Lock"))
	bool bGradientLock = false;

	/** Radius of the vertical curve where the gradient changes. */
	UPROPERTY(config, EditAnywhere, Category = "Height", meta = (DisplayName = "Vertical Curve Radius (m)", ClampMin = "1", UIMax = "10000"))
	double VerticalRadiusMeters = 1000;

	/** Height of the outer rail above the inner one in curves, whatever side the curve turns to. The ramp lies on the transition. In Route Properties and Height Profile, positive means the left rail. */
	UPROPERTY(config, EditAnywhere, Category = "Height", meta = (DisplayName = "Cant (mm)", ClampMin = "0", UIMax = "150"))
	double CantMillimeters = 0;

	/** How new track looks. Empty: simple rails. Track that is already laid is changed in Route Properties. */
	UPROPERTY(config, EditAnywhere, Category = "Construction", meta = (DisplayName = "Track Construction (new track)"))
	TSoftObjectPtr<URailwayTrackVisualDefinition> Visual;

	/** Uses the default gauge of the route. */
	UPROPERTY(config, EditAnywhere, Category = "Construction", meta = (DisplayName = "Gauge of Route"))
	bool bGaugeFromRoute = true;

	UPROPERTY(config, EditAnywhere, Category = "Construction", meta = (DisplayName = "Gauge (mm)", ClampMin = "0", UIMin = "600", UIMax = "1700", EditCondition = "!bGaugeFromRoute", EditConditionHides))
	double GaugeMillimeters = 1000;

	/** Can be changed before a track is started. */
	UPROPERTY(config, EditAnywhere, Category = "Parallel Tracks", meta = (DisplayName = "Enable Parallel Track Placement"))
	bool bParallel = false;

	/** Additional tracks beside the one that is laid by hand. */
	UPROPERTY(config, EditAnywhere, Category = "Parallel Tracks", meta = (DisplayName = "Number of Tracks", ClampMin = "1", ClampMax = "16", EditCondition = "bParallel", EditConditionHides))
	int32 ParallelCount = 1;

	/** Horizontal distance between the centres of neighbouring tracks. */
	UPROPERTY(config, EditAnywhere, Category = "Parallel Tracks", meta = (DisplayName = "Track Spacing (m)", ClampMin = "0.1", UIMin = "2", UIMax = "12", EditCondition = "bParallel", EditConditionHides))
	double ParallelSpacingMeters = 4;

	/** Side in the direction of travel. */
	UPROPERTY(config, EditAnywhere, Category = "Parallel Tracks", meta = (DisplayName = "Side", EditCondition = "bParallel", EditConditionHides))
	ERailwayParallelSide ParallelSide = ERailwayParallelSide::Right;

	/** Start and finish exactly at the end of an existing track. */
	UPROPERTY(config, EditAnywhere, Category = "Snapping", meta = (DisplayName = "Track Endpoint"))
	bool bSnapEndpoint = true;

	/** Take over the direction of the track at that end. */
	UPROPERTY(config, EditAnywhere, Category = "Snapping", meta = (DisplayName = "Track Direction", EditCondition = "bSnapEndpoint"))
	bool bSnapDirection = true;

	/** Take over the gradient of the track at that end. Needs Track Direction. */
	UPROPERTY(config, EditAnywhere, Category = "Snapping", meta = (DisplayName = "Track Gradient", EditCondition = "bSnapEndpoint && bSnapDirection"))
	bool bSnapGradient = true;

	/** An end is used if the mouse pointer is closer than this. The nearest one wins. */
	UPROPERTY(config, EditAnywhere, Category = "Snapping", meta = (DisplayName = "Snap Distance (m)", ClampMin = "0.01", UIMax = "20", EditCondition = "bSnapEndpoint"))
	double SnapDistanceMeters = 3;

	/** Start points lie on the grid; lengths that follow the mouse are multiples of it. Track ends win over the grid. */
	UPROPERTY(config, EditAnywhere, Category = "Snapping", meta = (DisplayName = "Grid"))
	bool bSnapGrid = false;

	UPROPERTY(config, EditAnywhere, Category = "Snapping", meta = (DisplayName = "Grid Size (m)", ClampMin = "0.01", UIMax = "100", EditCondition = "bSnapGrid"))
	double GridMeters = 5;

	UPROPERTY(config, EditAnywhere, Category = "Connection", meta = (DisplayName = "Connection"))
	ERailwayConnectMode Connect = ERailwayConnectMode::Auto;

	UPROPERTY(config, EditAnywhere, Category = "Mouse Wheel", meta = (DisplayName = "Radius Step (m)", ClampMin = "0.1"))
	double RadiusStep = 5;

	UPROPERTY(config, EditAnywhere, Category = "Mouse Wheel", meta = (DisplayName = "Gradient Step (per mille)", ClampMin = "0.01"))
	double GradientStep = 1;

	UPROPERTY(config, EditAnywhere, Category = "Mouse Wheel", meta = (DisplayName = "Elevation Step (m)", ClampMin = "0.001"))
	double ElevationStep = 0.1;

	/** What a click in Select Track selects. */
	UPROPERTY(config, EditAnywhere, Category = "Selection")
	ERailwaySelectUnit SelectUnit = ERailwaySelectUnit::Segment;

	/** Which end stays when a segment gets another length or radius. */
	UPROPERTY(config, EditAnywhere, Category = "Changing Track", meta = (DisplayName = "Fixed Ends"))
	ERailwayHold Hold = ERailwayHold::Start;

	/** Whether heights or gradients stay when lengths, heights or gradients change. */
	UPROPERTY(config, EditAnywhere, Category = "Changing Track", meta = (DisplayName = "Heights"))
	ERailwayChangeHeights ChangeHeights = ERailwayChangeHeights::KeepHeights;

	/** Transitions beside a curve take over its new curvature. */
	UPROPERTY(config, EditAnywhere, Category = "Changing Track", meta = (DisplayName = "Transitions Follow"))
	bool bTransitionsFollow = true;

	/** Vertical curve of new points in the height profile. It becomes shorter where there is less room. */
	UPROPERTY(config, EditAnywhere, Category = "Changing Track", meta = (DisplayName = "New Vertical Curve (m)", ClampMin = "0.01", UIMin = "5", UIMax = "300"))
	double NewVerticalCurveMeters = 30;

	/** How much the height profile stretches heights against lengths. */
	UPROPERTY(config, EditAnywhere, Category = "Height Profile", meta = (ClampMin = "0.1", ClampMax = "1000"))
	double VerticalExaggeration = 10;

	UPROPERTY(config, EditAnywhere, Category = "Height Profile")
	bool bProfileTerrain = true;

	/** Terrain beside the track as thin lines. */
	UPROPERTY(config, EditAnywhere, Category = "Height Profile")
	bool bProfileSideTerrain = false;

	UPROPERTY(config, EditAnywhere, Category = "Height Profile", meta = (DisplayName = "Side Distance (m)", ClampMin = "0.5", ClampMax = "100"))
	double ProfileSideMeters = 5;

	/** Limits for heights suggested from the terrain. 0: not entered yet. There is no built-in value, because it depends on the railway. */
	UPROPERTY(config, EditAnywhere, Category = "Height Profile", meta = (DisplayName = "Suggestion: Largest Gradient (per mille)", ClampMin = "0", ClampMax = "499"))
	double SuggestGradePerMille = 0;

	UPROPERTY(config, EditAnywhere, Category = "Height Profile", meta = (DisplayName = "Suggestion: Vertical Radius (m)", ClampMin = "0"))
	double SuggestRadiusMeters = 0;

	UPROPERTY(config, EditAnywhere, Category = "Height Profile", meta = (DisplayName = "Suggestion: Height above Terrain (m)"))
	double SuggestAboveMeters = 0.5;

	/** Groups of the height profile that are open. */
	UPROPERTY(config)
	bool bProfileShowSuggest = true;

	UPROPERTY(config)
	bool bProfileShowView = false;

	/** Route for which ElevationMeters was set. Another route starts with its own height. */
	UPROPERTY(config)
	FName ElevationRoute;

	static URailwayTrackSettings& Get() { return *GetMutableDefault<URailwayTrackSettings>(); }
	/** After a change in code: panels and preview follow. The tool saves the values when it ends. */
	void Changed() { OnChanged.Broadcast(); }
	FSimpleMulticastDelegate OnChanged;

	virtual void PostEditChangeProperty(FPropertyChangedEvent& Event) override
	{
		Super::PostEditChangeProperty(Event);
		if (Event.ChangeType != EPropertyChangeType::Interactive) SaveConfig();
		OnChanged.Broadcast();
	}
};
