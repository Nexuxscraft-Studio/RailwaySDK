#pragma once

#include "RailwayRouteWizard.h"
#include "RailwayRouteCreation.generated.h"

enum class ERailwayCreationStep : uint8 { Assets, Level, Anchor, Geodata, Terrain, Environment, Verify, Count };

USTRUCT()
struct FRailwayCreatedFile
{
	GENERATED_BODY()

	UPROPERTY() FString File; // relative to the content folder of the project
	UPROPERTY() FString Hash;
	/** The step was interrupted before the file was noted, so the user may have changed it in between. */
	UPROPERTY() bool bUnverified = false;
	/** Part of the generated Landscape. */
	UPROPERTY() bool bTerrain = false;
};

/**
 * Written before and after each step, so that files of an interrupted creation are known.
 * It lies beside the draft and contains no absolute path.
 */
USTRUCT()
struct FRailwayCreationJournal
{
	GENERATED_BODY()

	/** 2: step Geodata before Verify. 3: steps Terrain and Environment before Verify. Resume converts older step numbers. */
	static constexpr int32 CurrentFormat = 3;

	UPROPERTY() int32 Format = CurrentFormat;
	UPROPERTY() FRailwayRouteDraft Draft;
	/** Steps that were started and steps that were finished. A started step may have left files that are not in Files. */
	UPROPERTY() int32 Started = 0;
	UPROPERTY() int32 Finished = 0;
	UPROPERTY() TArray<FRailwayCreatedFile> Files;
	UPROPERTY() FString AnchorPackage;
	UPROPERTY() FString PreviousLevel; // long package name, empty if it was never saved
	UPROPERTY() TArray<FString> NewFolders; // did not exist before; relative, parents first
	UPROPERTY() TArray<FString> FolderBefore; // files in the target folder before the level was created
	UPROPERTY() TArray<FString> ActorsBefore; // actor and folder files of the level before Terrain or Environment was started
	UPROPERTY() bool bWorking = false; // while files of the level are written that are not in Files yet; stays set only after a crash
	UPROPERTY() TArray<FString> GeodataFiles; // SHA-256 of the files that the user has seen in the check
};

struct FRailwayUndoItem
{
	FString File; // as in FRailwayCreatedFile
	bool bRemove = false;
	bool bUnverified = false; // as in FRailwayCreatedFile
	bool bTerrain = false; // as in FRailwayCreatedFile; the user is asked a second time
	FString Hash; // content that the user confirms
	FText Reason; // why it stays
	FString Label; // name in the Outliner, for files that the user has to check
	bool operator==(const FRailwayUndoItem& Other) const { return File == Other.File && bRemove == Other.bRemove && bUnverified == Other.bUnverified && Hash == Other.Hash; }
};

/**
 * Creates a route from a draft in small steps. Unreal Undo does not cover this; the journal does.
 * After a failed, cancelled or crashed run the object made by Resume can continue, undo or keep the result.
 */
class FRailwayRouteCreation
{
public:
	/** Checks everything again and writes the journal. Creates no asset and no level. Null with a reason if it cannot start. */
	static TSharedPtr<FRailwayRouteCreation> Start(const FRailwayRouteDraft& Draft, FText& Error, const FRailwayGeodataCheck* Checked = nullptr);
	~FRailwayRouteCreation();
	static TSharedPtr<FRailwayRouteCreation> Resume(const FGuid& Id, FText& Error);
	/** Creations that were neither finished nor undone. */
	static TArray<FRailwayCreationJournal> Interrupted(int32* Unreadable = nullptr);

	static FText StepName(ERailwayCreationStep Step);
	ERailwayCreationStep Next() const { return ERailwayCreationStep(Journal.Finished); }
	bool IsFinished() const { return Next() == ERailwayCreationStep::Count; }
	/** Runs the next step. After a failure it can be called again. Geodata and terrain need many calls until the step is finished. */
	bool Run(FText& Error);
	/** The user has stopped. The next Run looks at the level again, because it can change in between. */
	void Pause() { Build.Reset(); }
	/** What a long step is doing and how far it is; empty and 0 for the others. */
	FText Detail() const;
	double Fraction() const;
	/** All steps are done and the user has seen the result: removes journal and draft. */
	void Complete();
	/** Leaves all files as they are and forgets the creation. The draft stays. */
	void Keep();

	/** False while the editor still reads the project: other assets that use the route are not all known then. */
	static bool CanPlanUndo(FText& Error);
	/** Reads only. A group (level, assets) is removed completely or not at all. */
	TArray<FRailwayUndoItem> PlanUndo() const;
	/** Refuses if the situation is no longer the confirmed plan. */
	bool Undo(const TArray<FRailwayUndoItem>& Confirmed, FText& Error);

	const FRailwayCreationJournal& State() const { return Journal; }
	/** Result of the terrain step in this session. */
	const TArray<FText>& TerrainReport() const { return TerrainLines; }
	/** What the environment step has added in this session. */
	const TArray<FText>& EnvironmentReport() const { return EnvironmentLines; }
	URailwayRouteDefinition* LoadRoute() const;

	/** Test hook: return true to stop at this point, before or after the work of the step. Count: between saving the level in the route and noting that. */
	static TFunction<bool(ERailwayCreationStep, bool bAfterWork)> Fault;

private:
	bool Write(FText& Error) const;
	/** False if somebody else has used a name of this step since the check at the start. */
	bool IsStillFree(ERailwayCreationStep Step, FText& Error) const;
	bool CreateAssets(FText& Error);
	bool OpenLevel(FText& Error);
	/** Writes the level into the route asset. Only possible once the level exists. */
	bool LinkLevel(FText& Error);
	bool PlaceAnchor(FText& Error);
	/** One unit of work. bMore: the step is not finished yet. */
	bool ImportGeodata(bool& bMore, FText& Error);
	/** One unit of work, as ImportGeodata. */
	bool GenerateTerrain(bool& bMore, FText& Error);
	bool NoteTerrain(FText& Error);
	bool AddEnvironment(FText& Error);
	bool Verify(FText& Error) const;
	/** Files that a crash in the step Terrain or Environment has left, with their names in the Outliner. Never files of other routes. */
	TMap<FString, FString> UnnotedActors() const;
	/** Before a unit of work that writes files of the level; notes what a crash has left. */
	bool BeginWork(FText& Error);
	void NoteCrash();
	/** Everything that is in the level now and not noted belongs to the user. */
	void NoteUserFiles();
	FString ManifestFile() const;
	/** Files that belong to this creation now: noted ones and those of a step that was interrupted. */
	TArray<FString> AssetFiles() const;
	TArray<FString> LevelFiles() const;
	void NoteFiles(bool bInterrupted);

	FRailwayCreationJournal Journal;
	struct FGeodataJob
	{
		FRailwayGeodataCheck Check;
		TStrongObjectPtr<URailwayTerrainCorridorAsset> Work;
		TUniquePtr<FRailwayCorridorAnalysis> Analysis;
		bool bStarted = false, bInterrupted = false;
	};
	TUniquePtr<FGeodataJob> Job; // only while the step runs
	TUniquePtr<FRailwayTerrainBuild> Build; // the same
	TArray<FText> TerrainLines, EnvironmentLines;
	TSet<FString> Edited; // noted files of a crash that the user has changed since
	TSharedPtr<FRailwayGeodataCheck> Seen; // results of the wizard
};
