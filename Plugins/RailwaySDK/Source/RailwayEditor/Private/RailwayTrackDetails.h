#pragma once

#include "IDetailCustomization.h"
#include "RailwayTrackConstruction.h"
#include "Widgets/Views/SListView.h"

class IDetailCategoryBuilder;
class IPropertyUtilities;

/** The category Construction of Route Properties: choice for the range or the tracks, transition, own copy and the values of the construction. */
class FRailwayTrackDetails final : public IDetailCustomization
{
public:
	virtual ~FRailwayTrackDetails() override;
	virtual void CustomizeDetails(IDetailLayoutBuilder& Builder) override;

private:
	using FPlacePtr = TSharedPtr<RailwayTrackConstruction::FPlace>;

	void Update();
	void OnObjectChanged(UObject* Object);
	/** What decides about the rows. If it changes, they are made again. */
	FString Layout() const;
	void AddValues(IDetailCategoryBuilder& Category);
	TSharedRef<ITableRow> MakePlace(FPlacePtr Place, const TSharedRef<STableViewBase>& Owner) const;
	FText AppliesTo() const;
	/** Stations of the track that is shown. */
	static FText Stations(const FRailwayTrackPart& Part);
	bool CanChangeTracks() const;

	TArray<FRailwaySelectionItem> Items;
	RailwayTrackConstruction::FTarget Target;
	TArray<TStrongObjectPtr<URailwayConstructionChoice>> Choice;
	TStrongObjectPtr<URailwayConstructionValues> Values;
	TArray<FPlacePtr> Places;
	TSharedPtr<SListView<FPlacePtr>> List;
	TWeakPtr<IPropertyUtilities> Utilities;
	FString Shown;
	FText Info, Used, WhyNoBlend;
	double Blend = 0;
	bool bUpdating = false;
};
