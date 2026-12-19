#pragma once

#include "CoreMinimal.h"
#include "RailwayTrackData.generated.h"

class URailwayTrackDefinition;
class URailwayTrackRuleDefinition;

UENUM()
enum class ERailwayHorizontalElementType : uint8 { Straight = 0, Arc = 1, Clothoid = 2 };

UENUM()
enum class ERailwayCantRampShape : uint8 { Linear = 0 };

UENUM()
enum class ERailwayCantPivot : uint8 { Centerline = 0, LowRail = 1 };

USTRUCT()
struct RAILWAYTRACK_API FRailwayHorizontalElementData
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category="Railway")
	FGuid ElementId;

	UPROPERTY(EditAnywhere, Category="Railway")
	ERailwayHorizontalElementType Type = ERailwayHorizontalElementType::Straight;

	UPROPERTY(EditAnywhere, Category="Railway")
	double LengthMeters = 0;

	UPROPERTY(EditAnywhere, Category="Railway")
	double StartCurvaturePerMeter = 0;

	UPROPERTY(EditAnywhere, Category="Railway")
	double EndCurvaturePerMeter = 0;

	UPROPERTY(EditAnywhere, Category="Railway")
	FVector2D StartPositionMeters = FVector2D::ZeroVector;

	UPROPERTY(EditAnywhere, Category="Railway")
	double StartHeadingRadians = 0;
};

USTRUCT()
struct RAILWAYTRACK_API FRailwayProfilePointData
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category="Railway")
	double StationMeters = 0;

	UPROPERTY(EditAnywhere, Category="Railway")
	double ElevationMeters = 0;

	UPROPERTY(EditAnywhere, Category="Railway")
	double VerticalCurveLengthMeters = 0;
};

USTRUCT()
struct RAILWAYTRACK_API FRailwayCantPointData
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category="Railway")
	double StationMeters = 0;

	UPROPERTY(EditAnywhere, Category="Railway")
	double CantMeters = 0;

	UPROPERTY(EditAnywhere, Category="Railway")
	ERailwayCantRampShape RampToNext = ERailwayCantRampShape::Linear;
};

USTRUCT()
struct RAILWAYTRACK_API FRailwayAlignmentData
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category="Railway")
	FName SegmentId;

	UPROPERTY(VisibleAnywhere, Category="Railway")
	int32 SchemaVersion = 1;

	UPROPERTY(EditAnywhere, Category="Railway")
	double GaugeMeters = 0;

	UPROPERTY(EditAnywhere, Category="Railway")
	double CantReferenceWidthMeters = 0;

	UPROPERTY(EditAnywhere, Category="Railway")
	double GaugeMeasurementDepthMeters = 0;

	UPROPERTY(EditAnywhere, Category="Railway")
	ERailwayCantPivot CantPivot = ERailwayCantPivot::Centerline;

	UPROPERTY(EditAnywhere, Category="Railway")
	bool bDeriveStartPoses = true;

	UPROPERTY(EditAnywhere, Category="Railway")
	FVector2D StartPositionMeters = FVector2D::ZeroVector;

	UPROPERTY(EditAnywhere, Category="Railway")
	double StartHeadingRadians = 0;

	UPROPERTY(EditAnywhere, Category="Railway")
	TArray<FRailwayHorizontalElementData> HorizontalElements;

	UPROPERTY(EditAnywhere, Category="Railway")
	TArray<FRailwayProfilePointData> ProfilePoints;

	UPROPERTY(EditAnywhere, Category="Railway")
	TArray<FRailwayCantPointData> CantPoints;

	UPROPERTY(EditAnywhere, Category="Railway")
	TSoftObjectPtr<URailwayTrackDefinition> Track;

	UPROPERTY(EditAnywhere, Category="Railway")
	TSoftObjectPtr<URailwayTrackRuleDefinition> Rule;
};
