#pragma once

#include "GeoTerrainBuild.h"
#include "RailwayRouteDraft.generated.h"

UENUM()
enum class ERailwayDraftHeightSource : uint8 { NotChosen, OfficialSurvey, Map, Estimate };

/** Only a note for Build 006.6. Nothing is connected or downloaded. */
UENUM()
enum class ERailwayDraftImagery : uint8 { None, OwnOrthophotos, CesiumIon, OtherProvider };

/** Common gauges in mm, or an own value. Stored by name in drafts, so do not rename. */
UENUM()
enum class ERailwayDraftGauge : uint8 { NotChosen, Mm750, Mm900, Mm1000, Mm1435, Custom };

/** A file that a draft of Build 006.3 only noted. Its folder is not known, so it cannot be imported. */
USTRUCT()
struct FRailwayDraftFile
{
	GENERATED_BODY()

	UPROPERTY() FString Name;
	UPROPERTY() int64 SizeBytes = 0;
};

/**
 * All inputs of the route wizard. Numbers stay as typed, so that a wrong input is shown again and never corrected silently.
 * Never add tokens or absolute paths here: the draft is a plain file.
 */
USTRUCT()
struct FRailwayRouteDraft
{
	GENERATED_BODY()

	static constexpr int32 CurrentFormat = 1;

	UPROPERTY() int32 Format = CurrentFormat;
	UPROPERTY() FGuid Id;
	UPROPERTY() int64 Saved = 0; // milliseconds since 1970, UTC
	UPROPERTY() int32 Page = 0;
	/** Bit per page that the user has left once. Missing inputs of other pages are not shown as errors yet. */
	UPROPERTY() int32 VisitedPages = 0;

	// General
	UPROPERTY() FString Name;
	UPROPERTY() FString RouteId;
	UPROPERTY() FString Description;
	UPROPERTY() FString Place;
	UPROPERTY() FString Author;
	UPROPERTY() ERailwayDraftGauge Gauge = ERailwayDraftGauge::NotChosen;
	UPROPERTY() FString CustomGauge; // mm
	UPROPERTY() FString Folder;
	UPROPERTY() bool bGeographic = true;
	/** False: the value follows the route name. */
	UPROPERTY() bool bIdEdited = false;
	UPROPERTY() bool bFolderEdited = false;
	UPROPERTY() bool bLevelEdited = false;

	// Origin
	UPROPERTY() FString Latitude;
	UPROPERTY() FString Longitude;
	UPROPERTY() FString Height;
	UPROPERTY() FString Heading = TEXT("0");
	UPROPERTY() ERailwayDraftHeightSource HeightSource = ERailwayDraftHeightSource::NotChosen;
	UPROPERTY() FString HeightNote;
	/** True: systems come from the reviewed preset for the position. False: the three codes below. */
	UPROPERTY() bool bUsePreset = true;
	UPROPERTY() FString GeographicCode = TEXT("4258");
	UPROPERTY() FString VerticalCode;
	UPROPERTY() FString ProjectedCode;
	UPROPERTY() bool bGroundScale = false;
	UPROPERTY() FString EllipsoidalHeight;
	UPROPERTY() FString EllipsoidalHeightSource;

	// Reference and elevation
	/** Chosen files with data root and relative path, systems and provenance. HalfWidthMeters follows CorridorMeters. */
	UPROPERTY() FRailwayGeodataInputs Geodata;
	UPROPERTY() TArray<FRailwayDraftFile> ReferenceFiles;
	UPROPERTY() TArray<FRailwayDraftFile> ElevationFiles;
	UPROPERTY() FString CorridorMeters = TEXT("3000");
	/** Terrain level of RailwayGeo: sample spacing 4^level m. */
	UPROPERTY() int32 TerrainLevel = 0;
	/** Generate the Landscape while the route is created. New drafts set it; older drafts and journals do not have it. */
	UPROPERTY() bool bTerrain = false;
	UPROPERTY() FRailwayTerrainSettings Terrain;

	// Level
	UPROPERTY() bool bNewLevel = true;
	UPROPERTY() FString LevelName;
	UPROPERTY() FString ExistingLevel; // long package name
	UPROPERTY() bool bExistingConfirmed = false;
	UPROPERTY() FString WorldX = TEXT("0"); // m
	UPROPERTY() FString WorldY = TEXT("0");
	UPROPERTY() FString WorldZ = TEXT("0");
	/** Add the parts of the default light and sky that the level does not have. As bTerrain. */
	UPROPERTY() bool bEnvironment = false;

	// Imagery
	UPROPERTY() ERailwayDraftImagery Imagery = ERailwayDraftImagery::None;
};

/** Files below Saved/RailwayEditor/Drafts: per user, ignored by Git. */
namespace RailwayDrafts
{
	FString Folder();
	/** Used by tests; empty restores the normal folder. */
	void SetFolder(const FString& Folder);
	FString DraftFile(const FGuid& Id);
	FString JournalFile(const FGuid& Id);

	/** Replaces the file as a whole. A crash leaves the old file, the new one, or only "<file>.tmp" with the new content (see Recover). */
	bool WriteText(const FString& File, const FString& Text);
	/** Takes over complete "<file>.tmp" whose file is missing. */
	void Recover();
	void DeleteFile(const FString& File);
	bool Save(FRailwayRouteDraft& Draft, FText& Error);
	bool Load(const FString& File, FRailwayRouteDraft& Out, FText& Error);
	/** Readable drafts, newest first. Damaged files are counted and left alone. */
	TArray<FRailwayRouteDraft> List(int32* Unreadable = nullptr);
	void Delete(const FGuid& Id);
}
