#pragma once

#include "GeoTerrainBuild.h"
#include "RailwayEnvironment.h"
#include "Widgets/SCompoundWidget.h"

class SBox;
class SVerticalBox;

/** Settings and extent of the terrain. The route wizard and the later generation use the same panel. */
class SRailwayTerrainPanel final : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SRailwayTerrainPanel) {}
		SLATE_ARGUMENT(FRailwayTerrainSettings*, Settings)
		SLATE_EVENT(FSimpleDelegate, OnChanged)
	SLATE_END_ARGS()

	void Construct(const FArguments& Args);
	/** Shows the result for the present settings. */
	void SetPlan(const FRailwayTerrainPlan& NewPlan);

private:
	template <class T> TSharedRef<SWidget> Choice(FName Id, T FRailwayTerrainSettings::*Member, const TArray<TPair<T, FText>>& Options);
	TSharedRef<SWidget> Row(const FText& Label, const FText& Tip, const TSharedRef<SWidget>& Input) const;
	TSharedRef<SWidget> Check(FName Id, const FText& Text, TFunction<bool()> Get, TFunction<void(bool)> Set);
	void Changed();

	FRailwayTerrainSettings* Settings = nullptr;
	FSimpleDelegate OnChanged;
	FRailwayTerrainPlan Plan;
	FString Headroom;
	TSharedPtr<SVerticalBox> Extent, Gaps;
};

/** Tools > Railway > Generate Landscape: terrain, light and sky for the open route. */
class SRailwayLandscapeWindow final : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SRailwayLandscapeWindow) {}
	SLATE_END_ARGS()

	/** Null if no route is open; the reason is shown to the user. */
	static TSharedPtr<SRailwayLandscapeWindow> Open();
	static TSharedPtr<SRailwayLandscapeWindow> Current();
	static void CloseNow();

	void Construct(const FArguments&, URailwayRouteDefinition* Route);
	/** Reads assets and level again. */
	void Refresh();
	void Generate();
	const FText& Message() const { return Text; }
	const FRailwayTerrainPlan& GetPlan() const { return Plan; }
	bool IsBusy() const { return Build && !Build->IsFinished(); }
	bool HasFailed() const { return bFailed; }

private:
	void Show();
	void RequestClose();
	void RollBack();
	void Run();
	bool Step(float);
	void Finish();
	void AddEnvironment();

	TStrongObjectPtr<URailwayRouteDefinition> Route;
	FRailwayTerrainSettings Settings;
	FRailwayTerrainPlan Plan;
	FRailwayEnvironmentState Sky;
	bool bTerrain = true, bEnvironment = true, bFailed = false;
	TUniquePtr<FRailwayTerrainBuild> Build; // kept after the run for report and rollback
	TSharedPtr<SRailwayTerrainPanel> Panel;
	TSharedPtr<SVerticalBox> Issues, SkyBox, ReportBox;
	FText Text;
};
