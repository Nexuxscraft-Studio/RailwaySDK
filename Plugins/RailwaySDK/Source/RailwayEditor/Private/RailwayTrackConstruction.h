#pragma once

#include "RailwayTrackRange.h"
#include "UObject/StrongObjectPtr.h"
#include "RailwayTrackConstruction.generated.h"

class UMaterialInterface;
class URailwayFastenerDefinition;
class URailwayRailMeshDefinition;
class URailwayRailProfileDefinition;
class URailwaySleeperDefinition;
class URailwayTrackbedDefinition;
class URailwayTrackVisualDefinition;

/** Constructions in Route Properties: what they apply to, own copies in the project and changes of their values. Geometry is never changed here. */
namespace RailwayTrackConstruction
{
	using FVisual = TSoftObjectPtr<URailwayTrackVisualDefinition>;

	/** One construction between two stations of the saved track. */
	struct FPlace
	{
		FRailwayTrackPart Part;
		FVisual Visual;
		double BlendMeters = 0; // of the change at Part.From
	};
	TArray<FPlace> PlacesOf(FName Track);

	/** What a new construction applies to: the range, or all selected tracks completely. */
	struct FTarget
	{
		TArray<FName> Tracks;
		TOptional<FRailwayTrackPart> Range;
		TArray<FVisual> Visuals; // the different constructions in it
		FVisual Only() const { return Visuals.Num() == 1 ? Visuals[0] : FVisual(); }
	};
	FTarget Find(const TArray<FRailwaySelectionItem>& Items);
	/** One undo step, or none if everything looks like that already. */
	bool Assign(const FTarget& Target, const FVisual& Visual, FText& Error);

	/** The change of the construction at the start of the range. Its number is only valid until the next change. */
	int32 ChangeAtStart(const FTarget& Target, FText* WhyNot = nullptr);

	/** Gauge and a mark for synthetic examples. */
	FText Describe(const FVisual& Visual);

	using FSave = TFunction<bool(const TArray<UPackage*>&)>;
	/**
	 * Copies the construction and its trackbed into the folder of the route, saves both and uses the copy in Target. Everything that they refer to stays shared.
	 * After a failure nothing is left and the track is unchanged. Undo takes back only the use in the track. Save: for tests.
	 */
	bool MakeOwnCopy(const FTarget& Target, FText& Error, FSave Save = {});

	/** Empty if the values of the construction can be changed. */
	FText WhyNotEditable(const FVisual& Visual);
	/** Tracks of the open route that change with these values, also through a shared trackbed. */
	TArray<FName> UsedBy(const FVisual& Visual);
	/** Set works on copies. Only a result that is valid and fits all tracks of the route is written, in one undo step. True without one if nothing is different. */
	bool Change(const FVisual& Visual, TFunctionRef<bool(URailwayTrackVisualDefinition&, URailwayTrackbedDefinition*, FText&)> Set, const FText& UndoText, FText& Error);
	/** Turns a trackbed that is given by points into ballast with a flat top and two slopes, as close as possible. */
	bool UseSimpleForm(const FVisual& Visual, FText& Error);
}

/**
 * The field Track Construction. There are always two of them with the same value, or with two different ones if the target has several
 * constructions: then the property editor shows its usual text for different values, and any choice is a new value.
 */
UCLASS(Transient)
class URailwayConstructionChoice : public UObject
{
	GENERATED_BODY()

public:
	/** How the track looks in the range above, or along the whole track if there is no range. Geometry and gauge do not change. */
	UPROPERTY(EditAnywhere, Category = "Construction", meta = (DisplayName = "Track Construction"))
	TSoftObjectPtr<URailwayTrackVisualDefinition> Visual;

	TArray<FRailwaySelectionItem> Items;

	static void Read(const TArray<TStrongObjectPtr<URailwayConstructionChoice>>& Pair, const RailwayTrackConstruction::FTarget& Target);
	virtual void PreEditChange(FProperty* Property) override;
	virtual void PostEditChangeProperty(FPropertyChangedEvent& Event) override;
};

/** Values of one construction and its trackbed. The assets are only written if the result is valid. */
UCLASS(Transient)
class URailwayConstructionValues : public UObject
{
	GENERATED_BODY()

public:
	/** Gauge of the tracks that this construction is made for, in millimetres. 0: not stated. It never changes a track; a track with another gauge cannot use the construction. */
	UPROPERTY(EditAnywhere, Category = "Construction", meta = (DisplayName = "Made for Gauge (mm)"))
	double GaugeMillimeters = 0;

	/** Distance from sleeper to sleeper in metres. */
	UPROPERTY(EditAnywhere, Category = "Construction", meta = (DisplayName = "Sleeper Spacing (m)"))
	double SleeperSpacingMeters = 0;

	/** Shape of the rails. The gauge stays. */
	UPROPERTY(EditAnywhere, Category = "Construction", meta = (DisplayName = "Rail"))
	TSoftObjectPtr<URailwayRailProfileDefinition> RailProfile;

	/** Repeated piece of rail. The gauge stays. */
	UPROPERTY(EditAnywhere, Category = "Construction", meta = (DisplayName = "Rail"))
	TSoftObjectPtr<URailwayRailMeshDefinition> RailMesh;

	/** Sleepers below the rails. Empty: none. Fasteners need sleepers. */
	UPROPERTY(EditAnywhere, Category = "Construction")
	TSoftObjectPtr<URailwaySleeperDefinition> Sleeper;

	/** Holds the rails on every sleeper. Empty: none. */
	UPROPERTY(EditAnywhere, Category = "Construction")
	TSoftObjectPtr<URailwayFastenerDefinition> Fastener;

	/** Width of the flat top in metres, from the middle of the track to its left edge. */
	UPROPERTY(EditAnywhere, Category = "Construction", meta = (DisplayName = "Trackbed Top Left (m)"))
	double TopWidthLeftMeters = 0;

	/** Width of the flat top in metres, from the middle of the track to its right edge. */
	UPROPERTY(EditAnywhere, Category = "Construction", meta = (DisplayName = "Trackbed Top Right (m)"))
	double TopWidthRightMeters = 0;

	/** Height of the edges of the top in metres. What it is measured from is written beside the group. */
	UPROPERTY(EditAnywhere, Category = "Construction", meta = (DisplayName = "Trackbed Top Height (m)"))
	double TopHeightMeters = 0;

	/** How much the middle of the top is higher than its edges, in metres. 0: flat. */
	UPROPERTY(EditAnywhere, Category = "Construction", meta = (DisplayName = "Trackbed Crown (m)"))
	double CrownMeters = 0;

	/** Metres outwards for one metre down, on the left side. A larger value makes the side flatter. */
	UPROPERTY(EditAnywhere, Category = "Construction", meta = (DisplayName = "Trackbed Slope Left (1 : n)"))
	double SideSlopeLeft = 0;

	/** Metres outwards for one metre down, on the right side. A larger value makes the side flatter. */
	UPROPERTY(EditAnywhere, Category = "Construction", meta = (DisplayName = "Trackbed Slope Right (1 : n)"))
	double SideSlopeRight = 0;

	/** From the edges of the top down to the bottom of the trackbed, in metres. */
	UPROPERTY(EditAnywhere, Category = "Construction", meta = (DisplayName = "Trackbed Depth (m)"))
	double DepthMeters = 0;

	/** Material of each part of the surface. Empty: the standard material of the engine. */
	UPROPERTY(EditAnywhere, EditFixedSize, Category = "Construction", meta = (DisplayName = "Trackbed Materials", ReadOnlyKeys))
	TMap<FName, TSoftObjectPtr<UMaterialInterface>> TrackbedMaterials;

	RailwayTrackConstruction::FVisual Source;

	/** False if the construction cannot be loaded. */
	bool Read(const RailwayTrackConstruction::FVisual& Visual);
	virtual void PostEditChangeProperty(FPropertyChangedEvent& Event) override;
};
