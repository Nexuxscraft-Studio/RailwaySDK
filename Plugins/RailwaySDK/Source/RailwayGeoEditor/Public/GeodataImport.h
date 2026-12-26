#pragma once

#include "CoreMinimal.h"
#include "GeoTerrainCorridor.h"
#include "GeoVectorImportService.h"
#include "UObject/StrongObjectPtr.h"
#include "GeodataImport.generated.h"

class URailwayTerrainDefinition;

/** A file or folder that the user chose. Never an absolute path. */
USTRUCT()
struct RAILWAYGEOEDITOR_API FRailwayGeodataEntry
{
	GENERATED_BODY()

	UPROPERTY() FName DataRoot;
	/** Below the data root; empty for the root itself. */
	UPROPERTY() FString Path;
	UPROPERTY() bool bFolder = false;

	bool IsSet() const { return !DataRoot.IsNone(); }
	bool operator==(const FRailwayGeodataEntry& Other) const { return DataRoot == Other.DataRoot && Path == Other.Path && bFolder == Other.bFolder; }
};

/** Everything the user decides about the geodata of a route. The same for the wizard and for a later import. */
USTRUCT()
struct RAILWAYGEOEDITOR_API FRailwayGeodataInputs
{
	GENERATED_BODY()

	// Reference line
	UPROPERTY() FRailwayGeodataEntry Reference;
	/** Lines that the corridor follows. Always explicit: empty means "not chosen yet". */
	UPROPERTY() TArray<FString> FeatureIds;
	UPROPERTY() FRailwayVectorSettings ReferenceSettings;
	UPROPERTY() FRailwayGeoDataProvenance ReferenceProvenance;

	// Elevation. The CRS is only for files that do not state it; a file that states another one is refused.
	UPROPERTY() TArray<FRailwayGeodataEntry> Elevation;
	UPROPERTY() FRailwayCrsReference HorizontalCrs;
	UPROPERTY() FRailwayCrsReference VerticalCrs;
	UPROPERTY() bool bAcceptWgs84Etrs89Approximation = false;
	UPROPERTY() FRailwayGeoDataProvenance ElevationProvenance;

	UPROPERTY() double HalfWidthMeters = 3000;

	bool IsEmpty() const { return !Reference.IsSet() && Elevation.IsEmpty(); }
};

enum class ERailwayGeoFileState : uint8 { NotChecked, Checking, Valid, Partial, Invalid, NotNeeded };

/** One row of the file list. */
struct FRailwayGeodataFile
{
	FName DataRoot;
	FString Path; // relative
	FString Sha256;
	int64 SizeBytes = 0;
	bool bReference = false;
	ERailwayGeoFileState State = ERailwayGeoFileState::NotChecked;
	FString Format;
	/** EPSG codes in use; empty when unknown. */
	FString Horizontal, Vertical;
	bool bHorizontalFromFile = false, bVerticalFromFile = false;
	/** Grid size, spacing, extent, heights, or lines and points. */
	FText Content;
	FText Message, Fix;
	int32 Tiles = 0; // planned tiles that use the file
};

struct FRailwayGeodataLine
{
	FString Id, Name;
	int32 Points = 0;
	double LengthMeters = 0;
	double DistanceToOriginMeters = 0;
	FBox2D LonLat = FBox2D(ForceInit);
};

/** Text beside the data (AdV ".meta"). Offered to the user, never used by itself. */
struct FRailwayGeodataHint
{
	FString File, Horizontal, Vertical, SurveyDate, Copyright;
	bool IsEmpty() const { return Horizontal.IsEmpty() && Vertical.IsEmpty() && SurveyDate.IsEmpty() && Copyright.IsEmpty(); }
};

struct FRailwayGeodataProblem
{
	ERailwayGeoDiagnosticSeverity Severity = ERailwayGeoDiagnosticSeverity::Error;
	FName Code;
	bool bReference = false; // belongs to the reference line, otherwise to elevation and corridor
	FName Field;
	FText What, Fix;
};

struct FRailwayGeodataCoverage
{
	int32 Full = 0, Partial = 0, Missing = 0, Unknown = 0;
	/** Share of the samples of all planned tiles that have a height. */
	double ValidShare = 0;
	/** The files cover at least this distance on each side of the line; 0 if a part of the line itself is not covered. */
	double CoveredHalfWidthMeters = 0;
	/** Area of all planned tiles in the system of the first usable file. */
	FString Crs;
	FBox2D Needed = FBox2D(ForceInit);
	FRailwayCorridorEstimate Cost;
	int32 Tiles() const { return Full + Partial + Missing + Unknown; }
};

struct FRailwayProvenancePreset
{
	FText Name;
	FRailwayGeoDataProvenance Values; // dates and reviewer stay empty: only the user knows them
};

/**
 * Checks the chosen geodata against a route in small steps: reads every file, lists the lines, plans the corridor and measures the
 * coverage. Works on copies in memory, creates no asset and needs no level. Uses the readers and rules of the later import. Game thread.
 */
class RAILWAYGEOEDITOR_API FRailwayGeodataCheck
{
public:
	~FRailwayGeodataCheck();

	/**
	 * Geo may be null while the origin is not known: then files are read, but nothing is planned. Existing is the manifest of a route
	 * that already has geodata: its line and sources count too. Results of an earlier run are reused for unchanged files.
	 */
	void Start(const FRailwayGeodataInputs& Inputs, const URailwayGeoDefinition* Geo, FName RouteId, const URailwayTerrainCorridorAsset* Existing = nullptr);
	/** Results of another check, so that the next Start does not repeat its work. */
	void Adopt(const FRailwayGeodataCheck& Other);
	/** One unit of work. False when nothing is left. */
	bool Step();
	void Cancel();

	/** SHA-256 of all usable files. Shows later whether the same files were used that the user has seen. */
	TArray<FString> Fingerprint() const;
	bool IsRunning() const { return Phase != EPhase::Idle && Phase != EPhase::Done; }
	bool IsDone() const { return Phase == EPhase::Done && !bCancelled; }
	bool WasCancelled() const { return bCancelled; }
	/** The result belongs to exactly these inputs. Provenance does not matter here. */
	bool IsFor(const FRailwayGeodataInputs& Inputs, const URailwayGeoDefinition* Geo, FName RouteId, const URailwayTerrainCorridorAsset* Existing = nullptr) const;
	double Fraction() const;
	FText What() const;

	const TArray<FRailwayGeodataFile>& Files() const { return Rows; }
	const TArray<FRailwayGeodataLine>& Lines() const { return Found; }
	/** Lines the plan follows. A single line in the file is chosen by itself. */
	const TArray<FString>& FeatureIds() const { return Q.FeatureIds; }
	/** Files that had to be read completely; unchanged files are only compared. */
	int32 FilesDecoded() const { return Decoded; }
	const TArray<FRailwayGeodataProblem>& Problems() const { return Issues; }
	const FRailwayGeodataHint& Hint() const { return Meta; }
	/** Vector files in the chosen elevation folders. */
	const TArray<FRailwayGeodataEntry>& ReferenceCandidates() const { return Candidates; }
	int32 OtherFiles() const { return Others; }
	/** Plan and coverage, or null. A copy in memory, not an asset. */
	const URailwayTerrainCorridorAsset* Manifest() const { return bPlanned ? Plan.Get() : nullptr; }
	const TArray<TArray<FVector2D>>& PlannedLines() const { return Centrelines; }
	const FRailwayGeodataCoverage& Coverage() const { return Result; }
	const FString& Report() const { return Text; }

private:
	enum class EPhase : uint8 { Idle, Reference, List, Files, Corridor, Measure, Done };
	void ReadReference();
	void ListFiles();
	void ReadFiles();
	void PlanCorridor();
	void Conclude();
	void Measure();
	void DropCache();
	void Add(ERailwayGeoDiagnosticSeverity Severity, FName Code, bool bReference, FName Field, const FText& What, const FText& Fix);

	EPhase Phase = EPhase::Idle;
	bool bCancelled = false, bPlanned = false;
	FString Key;
	FRailwayGeodataInputs Q;
	FName Route;
	TStrongObjectPtr<const URailwayGeoDefinition> Frame;
	TStrongObjectPtr<const URailwayTerrainCorridorAsset> Base; // manifest the route already has
	TStrongObjectPtr<URailwayTerrainCorridorAsset> Plan;
	TStrongObjectPtr<URailwayGeoSourceDefinition> Line;
	TUniquePtr<FRailwayCorridorAnalysis> Analysis;
	TArray<FRailwayTerrainSourceFile> Listed;
	TArray<FRailwayElevationProbe> Probes, Earlier;
	int32 Decoded = 0;
	double Nearest = 0;
	int32 Next = 0;
	TArray<FRailwayGeodataFile> Rows;
	TArray<FRailwayGeodataLine> Found;
	TArray<FRailwayGeodataProblem> Issues;
	TArray<FRailwayGeodataEntry> Candidates;
	TArray<TArray<FVector2D>> Centrelines;
	FRailwayGeodataHint Meta;
	FRailwayGeodataCoverage Result;
	int32 Others = 0;
	FString Text;
	FName OwnCache; // route whose tile cache exists only because of this check
};

/** The single way from checked inputs to assets. Used by the creation journal of the wizard and by FRailwayGeodataUpdate. */
class RAILWAYGEOEDITOR_API FRailwayGeodataImport
{
public:
	static FName ReferenceId(FName RouteId) { return FName(RouteId.ToString() + TEXT("_Reference")); }
	static FName ManifestName(FName RouteId) { return FName(TEXT("Corridor_") + RouteId.ToString()); }
	/** Corridor manifests of a route. More than one is an error that the user has to solve. */
	static TArray<URailwayTerrainCorridorAsset*> FindManifests(FName RouteId);

	/** Rules that need no file access: chosen data, width, provenance. Quick enough for every key press. */
	static TArray<FRailwayGeodataProblem> CheckInputs(const FRailwayGeodataInputs& Inputs, bool bHasReference = false);
	static TArray<FRailwayProvenancePreset> Presets(bool bReference);
	/** Names every missing or invalid field with the date format. */
	static void CheckProvenance(const FRailwayGeoDataProvenance& Provenance, bool bReference, TArray<FRailwayGeodataProblem>& Out);

	static FRailwayVectorImportRequest VectorRequest(const FRailwayGeodataInputs& Inputs, const URailwayGeoDefinition& Geo, const FString& Folder, FName Id);
	/** Existing asset with this name if it holds the same line for the same origin, otherwise a new one. */
	static URailwayGeoSourceDefinition* ImportReference(const FRailwayGeodataInputs& Inputs, const URailwayGeoDefinition& Geo, const FString& Folder, FName Id, bool& bCreated, FText& Error);
	/** Copy in memory with the inputs applied. Checked may provide results; they are used only for unchanged files and tiles. */
	static URailwayTerrainCorridorAsset* MakeManifest(const FRailwayGeodataInputs& Inputs, URailwayGeoSourceDefinition* Reference, const URailwayTerrainCorridorAsset* Existing,
		const URailwayTerrainCorridorAsset* Checked);
	/** False if a file that the check used is missing or changed now. */
	static bool HasFilesOf(const URailwayTerrainCorridorAsset& Work, const URailwayTerrainCorridorAsset& Checked);
	/**
	 * Handover to the terrain generation (Build 006.5): the checked geodata of a route as input of FRailwayTerrainCorridorService, without
	 * asking for files or widths again. False with a reason if they are missing, out of date or not unique.
	 */
	static bool MakeCorridorRequest(const URailwayRouteDefinition& Route, UWorld* World, FRailwayCorridorRequest& Out, FText& Why);
	/**
	 * False if the terrain definition names another line or width than the manifest, for example after an import that ended between the
	 * two saves. Definitions that the import never wrote are not compared.
	 */
	static bool IsConsistent(const URailwayRouteDefinition& Route, const URailwayTerrainCorridorAsset& Manifest, FText& Why);
	/** Finishes such an import: line and width of the checked manifest are written to the terrain definition. Changes nothing if it fails. */
	static bool AlignTerrain(const URailwayRouteDefinition& Route, FText& Error);
	/** Deletes what an undone import left outside the content folder: tile cache and import report. */
	static void RemoveLocalFiles(FName RouteId, const FString& ReferencePackage);
};

/**
 * Adds geodata to an existing route in small steps. The origin is never changed. Either everything is saved or the assets are as before:
 * new assets are removed, changed ones are restored. Assets with unsaved changes or without write access are refused at the start.
 */
class RAILWAYGEOEDITOR_API FRailwayGeodataUpdate
{
public:
	static TUniquePtr<FRailwayGeodataUpdate> Start(URailwayRouteDefinition& Route, const FRailwayGeodataInputs& Inputs, const FRailwayGeodataCheck& Check, FText& Error);
	~FRailwayGeodataUpdate();
	bool Step();
	void Cancel();
	bool IsFinished() const { return Phase == EPhase::Done; }
	bool Succeeded() const { return bSucceeded; }
	double Fraction() const;
	FText What() const;
	const FText& Error() const { return Failure; }
	URailwayTerrainCorridorAsset* Manifest() const { return Saved.Get(); }
	/** Assets that were created or changed, long package names. */
	const TArray<FString>& Changed() const { return Packages; }

	/** Test hook: return true to fail before the named stage ("Reference", "Manifest", "Terrain"). */
	static TFunction<bool(FName)> Fault;

private:
	enum class EPhase : uint8 { Reference, Corridor, Save, Done };
	struct FBackup
	{
		TStrongObjectPtr<UObject> Asset, Copy;
		TArray<uint8> File;
		bool bModified = false; // by this import; others are left alone
	};
	bool IsUntouched(const FBackup& Backup) const;
	void MarkModified(const UObject& Asset);
	FRailwayGeodataUpdate() = default;
	bool Import();
	bool SaveAll();
	void Fail(const FText& Why);
	void RollBack();

	EPhase Phase = EPhase::Reference;
	bool bSucceeded = false;
	FText Failure;
	FRailwayGeodataInputs Q;
	FString Folder;
	FName ReferenceId;
	FString ReferenceSha; // of the file that the user has seen in the check
	TStrongObjectPtr<URailwayRouteDefinition> Route;
	TStrongObjectPtr<URailwayTerrainDefinition> Terrain;
	TStrongObjectPtr<URailwayGeoDefinition> Geo;
	TStrongObjectPtr<URailwayTerrainCorridorAsset> Existing, Checked, Work, Saved;
	TUniquePtr<FRailwayCorridorAnalysis> Analysis;
	TArray<FBackup> Backups;
	TArray<TStrongObjectPtr<UObject>> Created;
	TArray<FString> Packages;
};
