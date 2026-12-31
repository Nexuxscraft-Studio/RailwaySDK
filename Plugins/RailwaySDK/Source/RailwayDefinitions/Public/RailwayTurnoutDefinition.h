#pragma once

#include "RailwayVisualDefinitions.h"
#include "RailwayFindings.h"
#include "RailwayTurnoutDefinition.generated.h"

// Enums are saved by name. New values go to the end: undo and copies use the numbers. An unknown name of a newer SDK is loaded
// as a number behind the last value, so every check asks for "not beyond the last known value".

UENUM(BlueprintType)
enum class ERailwayTurnoutKind : uint8
{
	/** One branch: straight, arc, straight. The through path is straight. */
	Simple
};

UENUM(BlueprintType)
enum class ERailwayBladeHeel : uint8
{
	/** The blade bends in a zone at its heel. */
	Flexible,
	/** The blade turns around a joint. */
	Pivoted
};

UENUM(BlueprintType)
enum class ERailwayFrogType : uint8 { Fixed };

UENUM(BlueprintType)
enum class ERailwayTurnoutTimberMode : uint8 { Generated, List };

UENUM(BlueprintType)
enum class ERailwayTurnoutTimberAngle : uint8 { SquareToThrough, Bisecting };

UENUM(BlueprintType)
enum class ERailwayLongTimberSource : uint8 { Box, Scaled, Imported };

UENUM(BlueprintType)
enum class ERailwayTurnoutDriveType : uint8 { None, Manual, Electric };

UENUM(BlueprintType)
enum class ERailwayTurnoutDriveSide : uint8 { BranchSide, OppositeSide };

/** Check rail of one path. Lengths of the parallel part before and behind the theoretical frog point, along the own path. -1: not set. */
USTRUCT(BlueprintType)
struct RAILWAYDEFINITIONS_API FRailwayCheckRailShape
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "CheckRail", meta = (Units = "m"))
	double LengthBeforeMeters = -1;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "CheckRail", meta = (Units = "m"))
	double LengthAfterMeters = -1;

	/** Length of the flare at both ends. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "CheckRail", meta = (Units = "m"))
	double FlareLengthMeters = -1;

	/** Additional flangeway at the end of the flare. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "CheckRail", meta = (Units = "m"))
	double FlareWidthMeters = -1;
};

/** Both wing rails. They start at the knee, so only the length behind the theoretical frog point is given. -1: not set. */
USTRUCT(BlueprintType)
struct RAILWAYDEFINITIONS_API FRailwayWingRailShape
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WingRail", meta = (Units = "m"))
	double LengthAfterMeters = -1;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WingRail", meta = (Units = "m"))
	double FlareLengthMeters = -1;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "WingRail", meta = (Units = "m"))
	double FlareWidthMeters = -1;
};

/** Lowered top of a rail. 0: not lowered. */
USTRUCT(BlueprintType)
struct RAILWAYDEFINITIONS_API FRailwayTopDrop
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "TopDrop", meta = (Units = "m", ClampMin = "0"))
	double DepthMeters = 0;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "TopDrop", meta = (Units = "m", ClampMin = "0"))
	double LengthMeters = 0;
};

/** One sleeper of a turnout that lists its sleepers. */
USTRUCT(BlueprintType)
struct RAILWAYDEFINITIONS_API FRailwayTurnoutTimber
{
	GENERATED_BODY()

	/** Centre: distance from Toe along the through path. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Timber", meta = (Units = "m"))
	double StationMeters = 0;

	/** Centre: distance from the through path, positive to the side of the branch. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Timber", meta = (Units = "m"))
	double OffsetMeters = 0;

	/** Angle from square to the through path. For a right turnout; positive as the direction of a track, clockwise from above. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Timber")
	double AngleRadians = 0;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Timber", meta = (Units = "m"))
	double LengthMeters = 0;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Timber", meta = (Units = "m"))
	double WidthMeters = 0;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Timber", meta = (Units = "m"))
	double HeightMeters = 0;

	/** Mesh and material. Empty: sleeper of the construction. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Timber")
	TSoftObjectPtr<URailwaySleeperDefinition> Sleeper;
};

/** Where the long sleepers come from. */
USTRUCT(BlueprintType)
struct RAILWAYDEFINITIONS_API FRailwayLongTimbers
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "LongTimbers")
	ERailwayLongTimberSource Source = ERailwayLongTimberSource::Box;

	/** One definition for each available length. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "LongTimbers")
	TArray<TSoftObjectPtr<URailwaySleeperDefinition>> Sleepers;

	/** Largest difference between the wanted and an available length. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "LongTimbers", meta = (Units = "m", ClampMin = "0"))
	double LengthToleranceMeters = 0;

	/** Largest stretch of one mesh, for Scaled. 0: not set. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "LongTimbers", meta = (ClampMin = "0"))
	double LargestScale = 0;
};

USTRUCT(BlueprintType)
struct RAILWAYDEFINITIONS_API FRailwayTurnoutDrive
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Drive")
	ERailwayTurnoutDriveType Type = ERailwayTurnoutDriveType::None;

	/** Usual side. A single turnout can have its drive on the other one. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Drive")
	ERailwayTurnoutDriveSide Side = ERailwayTurnoutDriveSide::OppositeSide;

	/** Station of the drive rod from Toe. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Drive", meta = (Units = "m"))
	double StationMeters = 0;

	/** Distance of the machine from the centre of the track. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Drive", meta = (Units = "m"))
	double OffsetMeters = 0;

	/** More drive rods, only for the look. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Drive")
	TArray<double> FurtherRodStationsMeters;

	/** Time from one end position to the other. Without a drive 0 is allowed: the blades move at once. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Drive", meta = (Units = "s"))
	double MovementSeconds = 0;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Drive")
	TSoftObjectPtr<UStaticMesh> Mesh;
};

/**
 * An own model for one part, instead of the calculated one. A mesh cannot be measured reliably, so its author declares the
 * dimensions and they are compared with the turnout. The turnout is never changed by a mesh. 0: not declared, so not compared.
 */
USTRUCT(BlueprintType)
struct RAILWAYDEFINITIONS_API FRailwayTurnoutMesh
{
	GENERATED_BODY()

	/** Name of the part, for example Frog. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Mesh")
	FName Component;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Mesh")
	TSoftObjectPtr<UStaticMesh> Mesh;

	/** For left turnouts. Empty: the other mesh, mirrored. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Mesh")
	TSoftObjectPtr<UStaticMesh> LeftHandMesh;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Mesh")
	FVector AnchorOffsetMeters = FVector::ZeroVector;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Mesh")
	FRotator AssetToTrackRotation = FRotator::ZeroRotator;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Mesh", meta = (Units = "m"))
	double DeclaredGaugeMeters = 0;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Mesh")
	double DeclaredAngleRadians = 0;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Mesh", meta = (Units = "m"))
	double DeclaredFlangewayMeters = 0;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Mesh", meta = (Units = "m"))
	double DeclaredLengthMeters = 0;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Mesh", meta = (Units = "m"))
	double DeclaredTipStationMeters = 0;

	/** Frog: distance from its theoretical point to the ends of its rails. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Mesh", meta = (Units = "m"))
	double DeclaredEndThroughMeters = 0;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Mesh", meta = (Units = "m"))
	double DeclaredEndDivergingMeters = 0;
};

/**
 * Template of a turnout, used for both hands: all values describe the right turnout, the left one is its mirror image. The hand
 * belongs to the placed turnout. Only independent values are saved. Frog, ports and everything else are calculated by
 * RailwayTurnouts, which also decides whether the values are possible together.
 *
 * Metres and radians. A new asset has no dimensions: 0, or -1 where 0 is a real value, means "not set" and is reported.
 */
UCLASS(BlueprintType)
class RAILWAYDEFINITIONS_API URailwayTurnoutDefinition : public URailwayDefinition
{
	GENERATED_BODY()

public:
	// Values that decide the paths

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Paths")
	ERailwayTurnoutKind Kind = ERailwayTurnoutKind::Simple;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Paths", meta = (Units = "m"))
	double GaugeMeters = 0;

	/** Straight from Toe to the start of the arc. 0 is allowed, -1: not set. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Paths", meta = (Units = "m"))
	double LeadLengthMeters = -1;

	/** Radius of the centre line of the diverging path. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Paths", meta = (Units = "m"))
	double RadiusMeters = 0;

	/** Change of direction of the diverging path. A ratio 1:n means tan(angle) = 1/n; only the angle is saved. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Paths")
	double AngleRadians = 0;

	/** Toe to Through. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Paths", meta = (Units = "m"))
	double ThroughLengthMeters = 0;

	/** Straight behind the arc. 0 is allowed, -1: not set. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Paths", meta = (Units = "m"))
	double DivergingLegMeters = -1;

	// Rails

	/** Rail, sleeper, fasteners, trackbed and materials of the track around. Empty: simple rails. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Rails")
	TSoftObjectPtr<URailwayTrackVisualDefinition> Construction;

	/** Width of the rail head. 0: from the rail profile. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Rails", meta = (Units = "m"))
	double HeadWidthMeters = 0;

	/** Tip to heel along the own path. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Blades", meta = (Units = "m"))
	double BladeLengthMeters = 0;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Blades")
	ERailwayBladeHeel HeelType = ERailwayBladeHeel::Flexible;

	/** Bending zone in front of the heel of a flexible blade. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Blades", meta = (Units = "m"))
	double HeelLengthMeters = 0;

	/** Distance between the gauge faces of blade and stock rail at the tip of the closed blade. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Blades", meta = (Units = "m"))
	double TipThicknessMeters = 0;

	/** Opening at the tip. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Blades", meta = (Units = "m"))
	double ThrowMeters = 0;

	/** Smallest free width beside the open blade. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Blades", meta = (Units = "m"))
	double BladeFlangewayMeters = 0;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Frog")
	ERailwayFrogType FrogType = ERailwayFrogType::Fixed;

	/** Width of the real frog point. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Frog", meta = (Units = "m"))
	double FrogBluntWidthMeters = 0;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Frog", meta = (Units = "m"))
	double FrogFlangewayMeters = 0;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Frog", meta = (Units = "m"))
	double CheckFlangewayMeters = 0;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Frog", meta = (Units = "m"))
	double FlangewayDepthMeters = 0;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Frog")
	FRailwayWingRailShape WingRail;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Frog")
	FRailwayCheckRailShape CheckRailThrough;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Frog")
	FRailwayCheckRailShape CheckRailDiverging;

	// Optional shape. Empty or 0: not used

	/** Needed only if the construction has imported rails, which cannot be cut. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Shape")
	TSoftObjectPtr<URailwayRailProfileDefinition> RailProfile;

	/** Empty: the rail profile. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Shape")
	TSoftObjectPtr<URailwayRailProfileDefinition> BladeProfile;

	/** Empty: the rail profile. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Shape")
	TSoftObjectPtr<URailwayRailProfileDefinition> CheckRailProfile;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Shape")
	FRailwayTopDrop BladeTopDrop;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Shape")
	FRailwayTopDrop FrogPointDrop;

	/** Height of the check rails above the running plane. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Shape", meta = (Units = "m"))
	double CheckRailRaiseMeters = 0;

	/** Gap at the joint of a pivoted blade. 0: as small as the movement allows. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Shape", meta = (Units = "m"))
	double HeelJointMeters = 0;

	// Sleepers, bed, drive

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Sleepers")
	ERailwayTurnoutTimberMode TimberMode = ERailwayTurnoutTimberMode::Generated;

	/** For Generated. 0: spacing of the construction. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Sleepers", meta = (Units = "m"))
	double TimberSpacingMeters = 0;

	/** For Generated: length of a sleeper beyond the outer rail. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Sleepers", meta = (Units = "m"))
	double TimberOverhangMeters = 0;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Sleepers")
	ERailwayTurnoutTimberAngle TimberAngle = ERailwayTurnoutTimberAngle::SquareToThrough;

	/** For List. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Sleepers")
	TArray<FRailwayTurnoutTimber> Timbers;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Sleepers")
	FRailwayLongTimbers LongTimbers;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Sleepers")
	TSoftObjectPtr<URailwayFastenerDefinition> SlidePlate;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Sleepers")
	TSoftObjectPtr<URailwayFastenerDefinition> FrogPlate;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Sleepers")
	TSoftObjectPtr<URailwayFastenerDefinition> CheckRailChair;

	/** One plate for two rails that lie close together. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Sleepers")
	TSoftObjectPtr<URailwayFastenerDefinition> CommonPlate;

	/** An inner clip with less room is left out. 0: never. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Sleepers", meta = (Units = "m"))
	double MinClipSpaceMeters = 0;

	/** Empty: of the construction. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Sleepers")
	TSoftObjectPtr<URailwayTrackbedDefinition> Trackbed;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Drive")
	FRailwayTurnoutDrive Drive;

	/** By name of the material slot. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Look")
	TMap<FName, TSoftObjectPtr<UMaterialInterface>> Materials;

	/** Own models. Empty: everything is calculated. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Look")
	TArray<FRailwayTurnoutMesh> Meshes;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Identity")
	FRailwayDataProvenance Provenance;

	// Values of schema 1 without a clear meaning. Kept for the user, never used and never converted.

	/** Length in an asset of schema 1, which did not say from where to where it counts. 0: none. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Legacy", meta = (Units = "m"))
	double LegacyLengthMeters = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Legacy")
	FString LegacyTypeText;

	UPROPERTY(meta = (DeprecatedProperty, DeprecationMessage = "Use LegacyLengthMeters"))
	double LengthMeters_DEPRECATED = 0;

	UPROPERTY(meta = (DeprecatedProperty, DeprecationMessage = "Use LegacyTypeText"))
	FName TurnoutType_DEPRECATED;

	URailwayTurnoutDefinition();

	/**
	 * Values of this asset alone: missing, not finite, negative, unknown. Loads nothing. Whether they are possible together is
	 * calculated by RailwayTurnouts (Railway::Turnouts::Unreal::CheckLayout). Validate reports the errors of this list.
	 */
	void Check(FRailwayFindings& Findings) const;

	/** Schema 2 replaced type and length by the values that decide paths, rails and parts. */
	virtual int32 GetCurrentSchemaVersion() const override { return 2; }
	virtual void Serialize(FArchive& Ar) override;
	virtual void PostLoad() override;
#if WITH_EDITOR
	virtual EDataValidationResult IsDataValid(FDataValidationContext& Context) const override;
#endif

protected:
	virtual void ValidateFields(TArray<FText>& Errors) const override;

private:
	void MigrateSchemaOne();

	/** Not a property: a copy starts with false. */
	bool bReadFromFile = false;
};
