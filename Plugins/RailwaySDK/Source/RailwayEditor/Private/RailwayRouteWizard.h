#pragma once

#include "RailwayEditorTypes.h"
#include "RailwayRouteDraft.h"

/** Pages A to H of ROUTE_CREATION_WIZARD §1. */
enum class ERailwayWizardPage : uint8 { General, Origin, Reference, Elevation, Level, Imagery, Summary, Create, Count };

struct FRailwayWizardIssue : FRailwayEditorIssue
{
	ERailwayWizardPage Page = ERailwayWizardPage::General;
	FName Field; // name of the draft member that the message belongs to
};

/** Coordinate systems that a draft stands for. Codes are empty while they are not decided. */
struct FRailwayDraftSystems
{
	FString Geographic, Vertical, Projected, Name;
};

struct FRailwaySummaryLine
{
	FText Topic; // empty: same topic as the line before
	FText Label, Value;
};

/** Rules of the wizard, free of UI. Everything here only reads; nothing is created. */
namespace RailwayWizard
{
	inline constexpr int32 PageCount = int32(ERailwayWizardPage::Count);
	FText PageName(ERailwayWizardPage Page);

	/** Decimal point only. A comma is refused, because "1,204" could mean two different heights. */
	bool ParseNumber(const FString& Text, double& Out);
	/** Letters, digits and underscore; German umlauts are written out. Empty if nothing is left. */
	FString MakeId(const FString& Name);
	/** Sets the name; ID, folder and level name follow until the user edits them. */
	void SetName(FRailwayRouteDraft& Draft, const FString& Name);
	void SetId(FRailwayRouteDraft& Draft, const FString& Id);
	FRailwayRouteDraft MakeDraft();
	/** Preset for new tracks in metres. 0 if it is not chosen or not a number. */
	double GaugeMeters(const FRailwayRouteDraft& Draft);

	FName GeoId(const FRailwayRouteDraft& Draft);
	FName TerrainId(const FRailwayRouteDraft& Draft);
	/** Long package names of the route set, in the order geo, terrain, route. */
	TArray<FString> AssetPackages(const FRailwayRouteDraft& Draft);
	FString LevelPackage(const FRailwayRouteDraft& Draft);
	FString PackageFile(const FString& Package, bool bMap);

	FRailwayDraftSystems Systems(const FRailwayRouteDraft& Draft);
	TArray<FRailwayWizardIssue> Check(const FRailwayRouteDraft& Draft, ERailwayWizardPage Page);
	/** Issues of all input pages, errors first. */
	TArray<FRailwayWizardIssue> CheckAll(const FRailwayRouteDraft& Draft);
	bool HasErrors(const TArray<FRailwayWizardIssue>& Issues);

	/** Fills templates for the asset writer. The draft must have no errors. */
	bool MakeDefinitions(const FRailwayRouteDraft& Draft, URailwayGeoDefinition& Geo, URailwayTerrainDefinition& Terrain, URailwayRouteDefinition& Route, FText& Error);
	/** Place of the route origin in the level, cm. */
	FVector AnchorLocation(const FRailwayRouteDraft& Draft);

	TArray<FRailwaySummaryLine> Summary(const FRailwayRouteDraft& Draft);
	/** Unsaved packages of the level that is open now. */
	TArray<UPackage*> UnsavedLevelPackages();
	/** Route anchors stored in a level that is not necessarily open. */
	int32 CountAnchors(const FString& LevelPackage);
}
