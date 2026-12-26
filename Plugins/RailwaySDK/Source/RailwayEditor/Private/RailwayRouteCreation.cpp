#include "RailwayRouteCreation.h"
#include "Algo/AllOf.h"
#include "Algo/AnyOf.h"
#include "Algo/Count.h"
#include "Algo/Find.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "Editor.h"
#include "Engine/Level.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "FileHelpers.h"
#include "GeoUnreal/RailwayGeoSubsystem.h"
#include "GeoUnreal/RailwayRouteAnchor.h"
#include "HAL/FileManager.h"
#include "IGeoAssetWriter.h"
#include "JsonObjectConverter.h"
#include "LevelEditorSubsystem.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Misc/SecureHash.h"
#include "ObjectTools.h"
#include "RailwayDefinitions.h"
#include "RailwayEditorLog.h"
#include "RailwayEditorSubsystem.h"
#include "RailwayEnvironment.h"
#include "Serialization/ArchiveUObject.h"
#include "UObject/SoftObjectPtr.h"
#include "UObject/UObjectHash.h"
#include "UObject/UObjectIterator.h"
#include "UObject/StrongObjectPtr.h"
#include "WorldPartition/Landscape/LandscapeActorDesc.h"
#include "WorldPartition/WorldPartitionActorDescUtils.h"

#define LOCTEXT_NAMESPACE "RailwayRouteCreation"

TFunction<bool(ERailwayCreationStep, bool)> FRailwayRouteCreation::Fault;

namespace
{
FString ContentFile(const FString& Relative) { return FPaths::ProjectContentDir() / Relative; }

/** Package names below /Game map to the content folder one to one. */
FString RelativeFile(const FString& Package, bool bMap)
{
	return Package.RightChop(FString(TEXT("/Game/")).Len()) + (bMap ? FPackageName::GetMapPackageExtension() : FPackageName::GetAssetPackageExtension());
}
FString PackageOf(const FString& Relative) { return TEXT("/Game/") + FPaths::GetBaseFilename(Relative, false); }
FString RelativeFolder(const FString& Path) { return Path.RightChop(FString(TEXT("/Game/")).Len()); }

bool FileThere(const FString& Relative) { return IFileManager::Get().FileExists(*ContentFile(Relative)); }
FString HashOf(const FString& Relative) { return LexToString(FMD5Hash::HashFile(*ContentFile(Relative))); }

TArray<FString> FilesIn(const FString& RelativePath, bool bRecursive)
{
	TArray<FString> Files;
	const FString Root = ContentFile(RelativePath);
	if (bRecursive) IFileManager::Get().FindFilesRecursive(Files, *Root, TEXT("*"), true, false);
	else IFileManager::Get().FindFiles(Files, *(Root / TEXT("*")), true, false);
	for (FString& File : Files)
	{
		if (!bRecursive) File = RelativePath / File;
		else
		{
			File.RemoveFromStart(Root);
			File = RelativePath / File;
		}
		FPaths::NormalizeFilename(File);
		FPaths::RemoveDuplicateSlashes(File);
	}
	Files.Sort();
	return Files;
}

/** Folders with one file per actor or object of the level, relative. */
TArray<FString> ExternalFolders(const FString& Level)
{
	TArray<FString> Folders = ULevel::GetExternalActorsPaths(Level);
	for (const FString& Path : ULevel::GetExternalObjectsPaths(Level)) Folders.AddUnique(Path);
	Folders.RemoveAll([](const FString& Path) { return !Path.StartsWith(TEXT("/Game/")); });
	for (FString& Folder : Folders) Folder = RelativeFolder(Folder);
	return Folders;
}

void AddMissingFolders(const FString& Relative, TArray<FString>& Out)
{
	TArray<FString> Parts;
	Relative.ParseIntoArray(Parts, TEXT("/"));
	FString Path;
	for (const FString& Part : Parts)
	{
		Path = Path.IsEmpty() ? Part : Path / Part;
		if (!IFileManager::Get().DirectoryExists(*ContentFile(Path))) Out.AddUnique(Path);
	}
}

/** Deletes folders without any file below them, deepest first. */
void DeleteEmptyTree(const FString& Absolute)
{
	TArray<FString> Folders;
	IFileManager::Get().FindFiles(Folders, *(Absolute / TEXT("*")), false, true);
	for (const FString& Folder : Folders) DeleteEmptyTree(Absolute / Folder);
	TArray<FString> Left;
	IFileManager::Get().FindFiles(Left, *(Absolute / TEXT("*")), true, true);
	if (Left.IsEmpty()) IFileManager::Get().DeleteDirectory(*Absolute, false, false);
}

bool CanWrite(const FString& RelativePath)
{
	FString Folder = ContentFile(RelativePath);
	while (!IFileManager::Get().DirectoryExists(*Folder) && FPaths::GetPath(Folder) != Folder && !Folder.IsEmpty()) Folder = FPaths::GetPath(Folder);
	const FString Probe = Folder / FString::Printf(TEXT("Railway_%s.tmp"), *FGuid::NewGuid().ToString());
	return FFileHelper::SaveStringToFile(TEXT("test"), *Probe) && IFileManager::Get().Delete(*Probe, false, false, true);
}

UWorld* EditorWorld() { return GEditor->GetEditorWorldContext().World(); }
FString OpenLevelPackage() { const UWorld* World = EditorWorld(); return World ? World->GetPackage()->GetName() : FString(); }

bool IsUnsaved(const FString& Package)
{
	const UPackage* Loaded = FindPackage(nullptr, *Package);
	return Loaded && Loaded->IsDirty();
}

bool IsPlaying() { return GEditor->PlayWorld || GEditor->IsPlaySessionInProgress(); }

/** Changing the level would discard its unsaved work, so nothing here runs until the user has decided about it. */
bool IsLevelSafe(FText& Error)
{
	if (IsPlaying()) Error = LOCTEXT("Playing", "This is not possible while the game is running. Stop Play In Editor first.");
	else if (const auto Unsaved = RailwayWizard::UnsavedLevelPackages(); !Unsaved.IsEmpty())
		Error = FText::Format(LOCTEXT("Unsaved", "The open level has unsaved changes ({0}). Save or discard them first."), FText::FromString(FPackageName::GetShortName(Unsaved[0])));
	else return true;
	return false;
}

/** Actor files of a level that a new, empty World Partition level has by itself. Everything else was added by somebody. */
TSet<FString> DefaultActorFiles(const FString& Level)
{
	static const FName Classes[] = {TEXT("WorldDataLayers"), TEXT("WorldPartitionMiniMap")};
	TSet<FString> Files;
	auto& Registry = IAssetRegistry::GetChecked();
	for (const FString& Folder : ULevel::GetExternalActorsPaths(Level))
	{
		TArray<FAssetData> Actors;
		Registry.ScanPathsSynchronous({Folder});
		Registry.GetAssetsByPath(FName(Folder), Actors, true, true);
		for (const FAssetData& Actor : Actors)
			if (Algo::Find(Classes, Actor.AssetClassPath.GetAssetName())) Files.Add(RelativeFile(Actor.PackageName.ToString(), false));
	}
	return Files;
}

/** Notes the packages that the objects of one package refer to. */
class FUsedPackages final : public FArchiveUObject
{
public:
	explicit FUsedPackages(UPackage* Package)
	{
		ArIsObjectReferenceCollector = true;
		SetIsSaving(true);
		SetIsPersistent(true);
		ForEachObjectWithPackage(Package, [this](UObject* Object) { Object->Serialize(*this); return true; });
	}
	virtual FArchive& operator<<(UObject*& Object) override
	{
		if (Object) Names.Add(Object->GetPackage()->GetFName());
		return *this;
	}
	virtual FArchive& operator<<(FSoftObjectPath& Path) override
	{
		Names.Add(Path.GetLongPackageFName());
		return *this;
	}
	virtual FArchive& operator<<(FSoftObjectPtr& Pointer) override { FSoftObjectPath Path = Pointer.ToSoftObjectPath(); return *this << Path; }
	TSet<FName> Names;
};

/**
 * The registry learns about saved files with a delay and never about unsaved changes. So files that were saved after the route
 * was made are read again, and unsaved assets are searched in memory. Returns an unsaved user of the files, or none.
 */
FName FindNewUsers(const TArray<FString>& Files, const TArray<FString>& Ignored)
{
	FDateTime First = FDateTime::MaxValue();
	TSet<FName> Own, Skipped;
	for (const FString& File : Ignored) Skipped.Add(FName(PackageOf(File)));
	for (const FString& File : Files)
	{
		First = FMath::Min(First, IFileManager::Get().GetTimeStamp(*ContentFile(File)));
		Own.Add(FName(PackageOf(File)));
	}
	TArray<FString> Modified;
	FName User;
	for (TObjectIterator<UPackage> It; It; ++It)
	{
		const FString Name = It->GetName();
		if (!Name.StartsWith(TEXT("/Game/")) || Own.Contains(It->GetFName()) || Skipped.Contains(It->GetFName())) continue;
		if (It->IsDirty() && User.IsNone() && !FUsedPackages(*It).Names.Intersect(Own).IsEmpty()) User = It->GetFName();
		FString File;
		if (FPackageName::DoesPackageExist(Name, &File) && IFileManager::Get().GetTimeStamp(*File) >= First) Modified.Add(File);
	}
	if (!Modified.IsEmpty()) IAssetRegistry::GetChecked().ScanModifiedAssetFiles(Modified);
	return User;
}

ARailwayRouteAnchor* FindAnchor(const FSoftObjectPath& Route)
{
	for (TActorIterator<ARailwayRouteAnchor> It(EditorWorld()); It; ++It)
		if (It->Route.ToSoftObjectPath() == Route) return *It;
	return nullptr;
}
}

FText FRailwayRouteCreation::StepName(ERailwayCreationStep Step)
{
	switch (Step)
	{
	case ERailwayCreationStep::Assets: return LOCTEXT("StepAssets", "Create route, geo reference and terrain settings");
	case ERailwayCreationStep::Level: return LOCTEXT("StepLevel", "Create or open the level");
	case ERailwayCreationStep::Anchor: return LOCTEXT("StepAnchor", "Place and save the route anchor");
	case ERailwayCreationStep::Geodata: return LOCTEXT("StepGeodata", "Import and assign the geodata");
	case ERailwayCreationStep::Terrain: return LOCTEXT("StepTerrain", "Generate the Landscape");
	case ERailwayCreationStep::Environment: return LOCTEXT("StepEnvironment", "Add light and sky");
	case ERailwayCreationStep::Verify: return LOCTEXT("StepVerify", "Check the result");
	default: return {};
	}
}

bool FRailwayRouteCreation::Write(FText& Error) const
{
	FString Text;
	if (FJsonObjectConverter::UStructToJsonObjectString(Journal, Text) && RailwayDrafts::WriteText(RailwayDrafts::JournalFile(Journal.Draft.Id), Text)) return true;
	Error = LOCTEXT("JournalFailed", "The creation journal could not be saved. Check free space and write access of the project's Saved folder.");
	return false;
}

FRailwayRouteCreation::~FRailwayRouteCreation() = default;

TSharedPtr<FRailwayRouteCreation> FRailwayRouteCreation::Start(const FRailwayRouteDraft& Draft, FText& Error, const FRailwayGeodataCheck* Checked)
{
	if (!IsLevelSafe(Error)) return nullptr;
	if (!Draft.Id.IsValid() || RailwayWizard::HasErrors(RailwayWizard::CheckAll(Draft)))
	{
		Error = LOCTEXT("HasErrors", "The inputs contain errors. Check the page Summary.");
		return nullptr;
	}
	if (RailwayWizard::WantsTerrain(Draft) && Checked && Checked->Manifest())
		for (const auto& Issue : FRailwayTerrainBuild::CheckCorridor(*Checked->Manifest(), Draft.Terrain).Issues)
			if (Issue.Severity == ERailwayGeoDiagnosticSeverity::Error)
			{
				Error = FText::Format(LOCTEXT("GeodataProblem", "{0} {1}"), Issue.What, Issue.Fix);
				return nullptr;
			}
	if (IFileManager::Get().FileExists(*RailwayDrafts::JournalFile(Draft.Id)))
	{
		Error = LOCTEXT("AlreadyStarted", "This route was already started. Open New Route again and continue or undo it.");
		return nullptr;
	}
	const FString Folder = RelativeFolder(Draft.Folder);
	const FString Level = RailwayWizard::LevelPackage(Draft);
	const TArray<FString> External = ExternalFolders(Level);
	TArray<FString> Targets = External;
	Targets.Add(Folder);
	for (const FString& Target : Targets)
		if (!CanWrite(Target))
		{
			Error = FText::Format(LOCTEXT("NotWritable", "Files cannot be written to /Game/{0}. Check the access rights and the free space."), FText::FromString(Target));
			return nullptr;
		}

	auto Creation = MakeShared<FRailwayRouteCreation>();
	auto& Journal = Creation->Journal;
	Journal.Draft = Draft;
	RailwayWizard::SyncGeodata(Journal.Draft);
	if (Checked && !Draft.Geodata.IsEmpty())
	{
		Creation->Seen = MakeShared<FRailwayGeodataCheck>();
		Creation->Seen->Adopt(*Checked);
		Journal.GeodataFiles = Checked->Fingerprint();
	}
	if (const FString Open = OpenLevelPackage(); FPackageName::DoesPackageExist(Open)) Journal.PreviousLevel = Open;
	for (const FString& Target : Targets) AddMissingFolders(Target, Journal.NewFolders);
	return Creation->Write(Error) ? Creation.ToSharedPtr() : nullptr;
}

TSharedPtr<FRailwayRouteCreation> FRailwayRouteCreation::Resume(const FGuid& Id, FText& Error)
{
	FString Text;
	auto Creation = MakeShared<FRailwayRouteCreation>();
	auto& Journal = Creation->Journal;
	Journal.Format = 0;
	const auto IsLocal = [](const FString& Path) { return !Path.IsEmpty() && FPaths::IsRelative(Path) && !Path.Contains(TEXT("..")) && !Path.Contains(TEXT(":")); };
	const bool bRead = FFileHelper::LoadFileToString(Text, *RailwayDrafts::JournalFile(Id)) && FJsonObjectConverter::JsonObjectStringToUStruct(Text, &Journal)
		&& Journal.Format >= 1 && Journal.Format <= FRailwayCreationJournal::CurrentFormat && Journal.Draft.Id == Id && Journal.Finished >= 0 && Journal.Started >= Journal.Finished
		&& Journal.Started <= int32(ERailwayCreationStep::Count) && Journal.Draft.Folder.StartsWith(TEXT("/Game/")) && RailwayWizard::LevelPackage(Journal.Draft).StartsWith(TEXT("/Game/"))
		&& !Journal.Draft.Folder.Contains(TEXT("..")) && !RailwayWizard::LevelPackage(Journal.Draft).Contains(TEXT("..")) && !Journal.AnchorPackage.Contains(TEXT(".."))
		&& (Journal.AnchorPackage.IsEmpty() || Algo::AnyOf(ULevel::GetExternalActorsPaths(RailwayWizard::LevelPackage(Journal.Draft)), [&](const FString& Path) { return Journal.AnchorPackage.StartsWith(Path + TEXT("/")); }))
		&& Algo::AllOf(Journal.Files, [&](const auto& File) { return IsLocal(File.File); }) && Algo::AllOf(Journal.NewFolders, IsLocal);
	if (bRead)
	{
		constexpr int32 BeforeTerrain = int32(ERailwayCreationStep::Terrain);
		if (Journal.Format < 3 && Journal.Started > BeforeTerrain) // Verify came directly after Geodata; it only reads and can run again
			Journal.Started = Journal.Finished = Journal.Finished > BeforeTerrain ? int32(ERailwayCreationStep::Count) : BeforeTerrain;
		Journal.Format = FRailwayCreationJournal::CurrentFormat;
		return Creation;
	}
	Error = LOCTEXT("JournalUnreadable", "The journal of this creation is damaged or was written by another version. The files stay as they are.");
	return nullptr;
}

TArray<FRailwayCreationJournal> FRailwayRouteCreation::Interrupted(int32* Unreadable)
{
	RailwayDrafts::Recover();
	TArray<FString> Files;
	IFileManager::Get().FindFiles(Files, *(RailwayDrafts::Folder() / TEXT("*.journal")), true, false);
	TArray<FRailwayCreationJournal> Journals;
	int32 Damaged = 0;
	for (const FString& File : Files)
	{
		FGuid Id;
		FText Ignored;
		const auto Creation = FGuid::Parse(FPaths::GetBaseFilename(File), Id) ? Resume(Id, Ignored) : nullptr;
		if (Creation) Journals.Add(Creation->Journal);
		else ++Damaged;
	}
	if (Unreadable) *Unreadable = Damaged;
	return Journals;
}

bool FRailwayRouteCreation::IsStillFree(ERailwayCreationStep Step, FText& Error) const
{
	TArray<FString> Taken;
	if (Step == ERailwayCreationStep::Assets)
	{
		for (const FString& Package : RailwayWizard::AssetPackages(Journal.Draft))
			if (const FString File = RelativeFile(Package, false); FileThere(File)) Taken.Add(File);
	}
	else if (Step == ERailwayCreationStep::Geodata)
	{
		for (const FString& Package : RailwayWizard::GeodataPackages(Journal.Draft))
			if (const FString File = RelativeFile(Package, false); FileThere(File)) Taken.Add(File);
	}
	else if (Step == ERailwayCreationStep::Level && Journal.Draft.bNewLevel)
	{
		const FString Level = RailwayWizard::LevelPackage(Journal.Draft);
		if (const FString File = RelativeFile(Level, true); FileThere(File)) Taken.Add(File);
		for (const FString& Folder : ExternalFolders(Level)) Taken.Append(FilesIn(Folder, true));
	}
	if (Taken.IsEmpty()) return true;
	Error = FText::Format(LOCTEXT("TakenMeanwhile", "/Game/{0} was created by somebody else since this route was started. It is not used or changed. Rename or move it to continue, or undo this creation."), FText::FromString(Taken[0]));
	return false;
}

bool FRailwayRouteCreation::Run(FText& Error)
{
	Error = {};
	if (IsFinished()) return true;
	if (!IsLevelSafe(Error)) return false;
	const ERailwayCreationStep Step = Next();
	const auto Stop = [&Error, Step](bool bAfterWork)
	{
		if (!Fault || !Fault(Step, bAfterWork)) return false;
		Error = INVTEXT("Stopped by a test.");
		return true;
	};
	const bool bRunning = Job || Build;
	const bool bInterrupted = Job ? Job->bInterrupted : !Build && Journal.Started > Journal.Finished;
	if (!bRunning && !bInterrupted)
	{
		if (!IsStillFree(Step, Error)) return false;
		if (Step == ERailwayCreationStep::Level) Journal.FolderBefore = FilesIn(RelativeFolder(Journal.Draft.Folder), false);
		if (Step == ERailwayCreationStep::Terrain || Step == ERailwayCreationStep::Environment)
		{
			NoteUserFiles();
		}
		++Journal.Started;
		if (!Write(Error))
		{
			--Journal.Started;
			return false;
		}
	}
	else if (!bRunning && (Step == ERailwayCreationStep::Terrain || Step == ERailwayCreationStep::Environment))
	{
		NoteCrash();
		NoteUserFiles(); // also what the user has made since the interruption
		if (!Write(Error)) return false;
	}
	if (!bRunning && Stop(false)) return false;
	if (Step == ERailwayCreationStep::Geodata && !Job)
	{
		Job = MakeUnique<FGeodataJob>();
		Job->bInterrupted = bInterrupted;
	}
	bool bMore = false;
	const bool bDone = Step == ERailwayCreationStep::Assets ? CreateAssets(Error) : Step == ERailwayCreationStep::Level ? OpenLevel(Error) && LinkLevel(Error)
		: Step == ERailwayCreationStep::Anchor ? PlaceAnchor(Error) : Step == ERailwayCreationStep::Geodata ? ImportGeodata(bMore, Error)
		: Step == ERailwayCreationStep::Terrain ? GenerateTerrain(bMore, Error) : Step == ERailwayCreationStep::Environment ? AddEnvironment(Error) : LinkLevel(Error) && Verify(Error);
	if (bDone && bMore) return true;
	Job.Reset();
	Build.Reset();
	if (!bDone)
	{
		UE_LOG(LogRailwayEditor, Warning, TEXT("Route creation stopped at '%s': %s"), *StepName(Step).ToString(), *Error.ToString());
		return false;
	}
	if (Stop(true)) return false;
	NoteFiles(bInterrupted);
	++Journal.Finished;
	if (Write(Error)) return true;
	--Journal.Finished;
	return false;
}

void FRailwayRouteCreation::NoteFiles(bool bInterrupted)
{
	TArray<FString> Files = AssetFiles();
	Files.Append(LevelFiles());
	// Known files keep their first hash: the user may have changed them before an interrupted run continues.
	for (const FString& File : Files)
		if (!Journal.Files.ContainsByPredicate([&File](const auto& Noted) { return Noted.File == File; })) Journal.Files.Add({File, HashOf(File), bInterrupted, Next() == ERailwayCreationStep::Terrain && File.StartsWith(TEXT("__External"))});
}

URailwayRouteDefinition* FRailwayRouteCreation::LoadRoute() const
{
	const FString Package = RailwayWizard::AssetPackages(Journal.Draft)[2];
	return LoadObject<URailwayRouteDefinition>(nullptr, *(Package + TEXT(".") + Journal.Draft.RouteId), nullptr, LOAD_NoWarn | LOAD_Quiet);
}

bool FRailwayRouteCreation::CreateAssets(FText& Error)
{
	TStrongObjectPtr Geo(NewObject<URailwayGeoDefinition>());
	TStrongObjectPtr Terrain(NewObject<URailwayTerrainDefinition>());
	TStrongObjectPtr Route(NewObject<URailwayRouteDefinition>());
	if (!RailwayWizard::MakeDefinitions(Journal.Draft, *Geo, *Terrain, *Route, Error)) return false;

	const TArray<FString> Packages = RailwayWizard::AssetPackages(Journal.Draft);
	const int32 There = Algo::CountIf(Packages, [](const FString& Package) { return FileThere(RelativeFile(Package, false)); });
	if (There == 0) return IGeoAssetWriter::Get().CreateRouteSet(Journal.Draft.Folder, *Geo, *Terrain, *Route, Error);

	// Only an interrupted run gets here: Start refuses names that are in use.
	const auto* Found = There == Packages.Num() ? LoadRoute() : nullptr;
	const auto* FoundGeo = Found ? Found->Geo.LoadSynchronous() : nullptr;
	const auto* FoundTerrain = Found ? Found->Terrain.LoadSynchronous() : nullptr;
	if (FoundGeo && FoundTerrain && FoundGeo->GetPackage()->GetName() == Packages[0] && FoundTerrain->GetPackage()->GetName() == Packages[1]
		&& FoundTerrain->Geo == Found->Geo && FoundGeo->bOriginLocked && FoundGeo->OriginGroupHash == Geo->ComputeOriginGroupHash() && Found->DefinitionId == Route->DefinitionId) return true;
	Error = LOCTEXT("AssetsPartly", "The assets of the interrupted run are incomplete or were changed. Undo the creation and start again.");
	return false;
}

bool FRailwayRouteCreation::OpenLevel(FText& Error)
{
	const FString Level = RailwayWizard::LevelPackage(Journal.Draft);
	auto* Levels = GEditor->GetEditorSubsystem<ULevelEditorSubsystem>();
	const bool bThere = FileThere(RelativeFile(Level, true));
	if (!bThere && !Journal.Draft.bNewLevel) Error = LOCTEXT("LevelGone", "The chosen level no longer exists.");
	else if (OpenLevelPackage() != Level && !(bThere ? Levels->LoadLevel(Level, ELevelEditorUnsavedChangesPolicy::Fail) : Levels->NewLevel(Level, true)))
		Error = bThere ? LOCTEXT("LevelNotOpened", "The level could not be opened. The output log contains the reason.") : LOCTEXT("LevelNotCreated", "The level could not be created. The output log contains the reason.");
	else if (OpenLevelPackage() != Level || !EditorWorld()->IsPartitionedWorld() || !FileThere(RelativeFile(Level, true)))
		Error = LOCTEXT("LevelWrong", "The level is not a saved World Partition level.");
	else return true;
	return false;
}

bool FRailwayRouteCreation::LinkLevel(FText& Error)
{
	auto* Route = LoadRoute();
	if (!Route)
	{
		Error = LOCTEXT("RouteGone", "The route asset could not be loaded.");
		return false;
	}
	const FString Level = RailwayWizard::LevelPackage(Journal.Draft);
	const FString File = RelativeFile(Route->GetPackage()->GetName(), false);
	auto* Note = Journal.Files.FindByPredicate([&File](const auto& Entry) { return Entry.File == File; });
	if (!Route->Level.IsNull())
	{
		if (Route->Level.GetLongPackageName() != Level)
		{
			Error = FText::Format(LOCTEXT("OtherLevel", "The route was assigned to another level in the meantime ({0})."), FText::FromString(Route->Level.GetLongPackageName()));
			return false;
		}
		if (!Note || !Note->Hash.IsEmpty()) return true;
		// Written by a run that crashed before it could note this. The user may have changed the file since then.
		Note->Hash = HashOf(File);
		Note->bUnverified = true;
		return Write(Error);
	}
	if (Route->GetPackage()->IsDirty())
	{
		Error = LOCTEXT("RouteUnsaved", "The route asset has unsaved changes. Save it first.");
		return false;
	}
	// The user may have changed the asset before an interrupted run continues. Then the first hash stays, so that this remains visible.
	const FString Before = HashOf(File);
	const bool bOwn = Note && (Note->Hash == Before || Note->Hash.IsEmpty());
	if (bOwn)
	{
		Note->bUnverified |= Note->Hash.IsEmpty();
		Note->Hash.Reset(); // an empty hash says that the file is being saved
		if (!Write(Error)) { Note->Hash = Before; return false; }
	}
	Route->Level = TSoftObjectPtr<UWorld>(FSoftObjectPath(Level + TEXT(".") + FPackageName::GetShortName(Level)));
	Route->MarkPackageDirty();
	const bool bSaved = UEditorLoadingAndSavingUtils::SavePackages({Route->GetPackage()}, false) && !Route->GetPackage()->IsDirty();
	if (bSaved && Fault && Fault(ERailwayCreationStep::Count, true))
	{
		Error = INVTEXT("Stopped by a test.");
		return false;
	}
	if (bOwn) Note->Hash = HashOf(File);
	if (bSaved) return Write(Error);
	if (FText Ignored; !Write(Ignored)) UE_LOG(LogRailwayEditor, Warning, TEXT("%s"), *Ignored.ToString());
	Route->Level.Reset();
	Route->GetPackage()->SetDirtyFlag(false);
	Error = LOCTEXT("RouteNotSaved", "The level could not be saved in the route asset. Check access rights and free space.");
	return false;
}

bool FRailwayRouteCreation::PlaceAnchor(FText& Error)
{
	const FString Level = RailwayWizard::LevelPackage(Journal.Draft);
	if (OpenLevelPackage() != Level && !OpenLevel(Error)) return false;
	auto* Route = LoadRoute();
	if (!Route)
	{
		Error = LOCTEXT("RouteGone", "The route asset could not be loaded.");
		return false;
	}
	auto* Anchor = FindAnchor(FSoftObjectPath(Route)); // left by an interrupted run
	const bool bNew = !Anchor;
	if (bNew)
	{
		FActorSpawnParameters Args;
		Args.ObjectFlags |= RF_Transactional;
		Args.OverrideLevel = EditorWorld()->PersistentLevel;
		const FRailwayPlainActorScope Plain; // no data layer that happens to be chosen in the editor
		Anchor = EditorWorld()->SpawnActor<ARailwayRouteAnchor>(RailwayWizard::AnchorLocation(Journal.Draft), FRotator::ZeroRotator, Args);
	}
	const auto Discard = [&] { if (bNew && Anchor) EditorWorld()->EditorDestroyActor(Anchor, false); };
	if (!Anchor || !Anchor->GetExternalPackage())
	{
		Discard();
		Error = LOCTEXT("AnchorFailed", "The route anchor could not be placed in the level.");
		return false;
	}
	if (bNew)
	{
		Anchor->Route = Route;
		Anchor->SetActorLabel(TEXT("RailwayRouteAnchor_") + Journal.Draft.RouteId);
	}
	UPackage* Package = Anchor->GetExternalPackage();
	const FString Before = Journal.AnchorPackage;
	Journal.AnchorPackage = Package->GetName();
	if (!Anchor->RegisterRoute(Error) || !Write(Error))
	{
		Journal.AnchorPackage = Before;
		Discard();
		return false;
	}
	// Only the file of this one actor is written. The level file itself does not change.
	if (UEditorLoadingAndSavingUtils::SavePackages({Package}, false) && !Package->IsDirty() && FileThere(RelativeFile(Journal.AnchorPackage, false))) return true;
	Discard();
	Error = LOCTEXT("AnchorNotSaved", "The route anchor could not be saved. Check access rights and free space.");
	return false;
}

FText FRailwayRouteCreation::Detail() const { return Build ? Build->What() : !Job ? FText() : Job->Analysis ? FText::FromString(Job->Analysis->What()) : Job->Check.What(); }
double FRailwayRouteCreation::Fraction() const { return Build ? Build->Fraction() : !Job ? 0 : Job->Analysis ? 0.5 + 0.5 * Job->Analysis->Fraction() : 0.5 * Job->Check.Fraction(); }

bool FRailwayRouteCreation::ImportGeodata(bool& bMore, FText& Error)
{
	const auto& Inputs = Journal.Draft.Geodata;
	if (Inputs.IsEmpty()) return true;
	const auto* Route = LoadRoute();
	const auto* Geo = Route ? Route->Geo.LoadSynchronous() : nullptr;
	if (!Geo)
	{
		Error = LOCTEXT("RouteGone", "The route asset could not be loaded.");
		return false;
	}
	const FName Name = FRailwayGeodataImport::ManifestName(Route->DefinitionId);
	const FString Package = Journal.Draft.Folder / Name.ToString();
	const FText Changed = LOCTEXT("GeodataChanged", "The geodata files have changed since they were checked. Restore them to continue, or undo the creation and check them again.");
	if (!Job->bStarted)
	{
		if (FileThere(RelativeFile(Package, false))) // saved by the interrupted run; Verify looks at the content
		{
			const auto* Present = LoadObject<URailwayTerrainCorridorAsset>(nullptr, *(Package + TEXT(".") + Name.ToString()), nullptr, LOAD_NoWarn | LOAD_Quiet);
			if (Present && FRailwayTerrainCorridorService::IsCurrent(*Present, *Geo)) return true;
			Error = LOCTEXT("ManifestPartly", "The corridor of the interrupted run is not usable. Undo the creation and start again.");
			return false;
		}
		// The files are read again, because they may have changed since the user saw the check. Unchanged ones are only compared.
		if (Seen) Job->Check.Adopt(*Seen);
		Job->Check.Start(Inputs, Geo, Route->DefinitionId);
		Job->bStarted = bMore = true;
		return true;
	}
	if (Job->Check.IsRunning())
	{
		Job->Check.Step();
		bMore = true;
		return true;
	}
	if (!Job->Work)
	{
		for (const auto& Problem : Job->Check.Problems())
			if (Problem.Severity == ERailwayGeoDiagnosticSeverity::Error)
			{
				Error = FText::Format(LOCTEXT("GeodataProblem", "{0} {1}"), Problem.What, Problem.Fix);
				return false;
			}
		if (!Journal.GeodataFiles.IsEmpty() && Journal.GeodataFiles != Job->Check.Fingerprint())
		{
			Error = Changed;
			return false;
		}
		{ // the step may have been stopped for a while after the check
			TArray<FRailwayGeoDiagnostic> Notes;
			const auto* Fresh = FGeoVectorImportService::Read(FRailwayGeodataImport::VectorRequest(Inputs, *Geo, Journal.Draft.Folder, FRailwayGeodataImport::ReferenceId(Route->DefinitionId)), Notes, Error);
			if (!Fresh) return false;
			const auto* Row = Job->Check.Files().FindByPredicate([](const auto& File) { return File.bReference; });
			if (!Row || Fresh->Files.IsEmpty() || Fresh->Files[0].Sha256 != Row->Sha256) { Error = Changed; return false; }
		}
		bool bCreated = false;
		auto* Reference = FRailwayGeodataImport::ImportReference(Inputs, *Geo, Journal.Draft.Folder, FRailwayGeodataImport::ReferenceId(Route->DefinitionId), bCreated, Error);
		if (!Reference) return false;
		Job->Work.Reset(FRailwayGeodataImport::MakeManifest(Inputs, Reference, nullptr, Job->Check.Manifest()));
		if (!Job->Work->SourceSets.IsEmpty()) Job->Analysis = MakeUnique<FRailwayCorridorAnalysis>(*Job->Work, *Geo, Route->DefinitionId);
		else if (FString Report; !FRailwayTerrainCorridorService::Plan(*Job->Work, *Geo, Route->DefinitionId, Report))
		{
			Error = FText::FromString(Report);
			return false;
		}
		bMore = true;
		return true;
	}
	if (Job->Analysis && Job->Analysis->Step())
	{
		bMore = true;
		return true;
	}
	if (Job->Analysis && Job->Analysis->Succeeded() && !FRailwayGeodataImport::HasFilesOf(*Job->Work, *Job->Check.Manifest())) { Error = Changed; return false; }
	FString Report;
	if (Job->Analysis && !Job->Analysis->Succeeded()) Report = Job->Analysis->Report();
	else if (FRailwayTerrainCorridorService::CreateManifest(Journal.Draft.Folder, Name, Report, Job->Work.Get())) return true;
	Error = FText::FromString(Report);
	return false;
}

FString FRailwayRouteCreation::ManifestFile() const { return Journal.Draft.Geodata.IsEmpty() ? FString() : RelativeFile(RailwayWizard::GeodataPackages(Journal.Draft)[1], false); }

bool FRailwayRouteCreation::GenerateTerrain(bool& bMore, FText& Error)
{
	if (!RailwayWizard::WantsTerrain(Journal.Draft)) return true;
	const FString Level = RailwayWizard::LevelPackage(Journal.Draft);
	if (!Build)
	{
		if (OpenLevelPackage() != Level && !OpenLevel(Error)) return false;
		const auto* Route = LoadRoute();
		if (!Route)
		{
			Error = LOCTEXT("RouteGone", "The route asset could not be loaded.");
			return false;
		}
		TSet<FString> Own; // streaming proxies of a save that was interrupted
		for (const auto& Orphan : FRailwayLandscapeGenerator::FindOrphans(EditorWorld()))
			if (Journal.Files.ContainsByPredicate([File = RelativeFile(Orphan.Value, false)](const auto& Noted) { return Noted.File == File && Noted.bUnverified; })) Own.Add(Orphan.Value);
		Build = FRailwayTerrainBuild::Start(*Route, EditorWorld(), Journal.Draft.Terrain, Error, Own);
		if (!Build) return false;
		bMore = true;
		return true;
	}
	if (!BeginWork(Error)) return false;
	bMore = Build->Step();
	TerrainLines = Build->Report();
	if (!NoteTerrain(Error)) return false;
	if (bMore) return true;
	Error = Build->GetError();
	return Build->Succeeded();
}

void FRailwayRouteCreation::NoteUserFiles()
{
	Journal.ActorsBefore.Reset();
	for (const FString& Folder : ExternalFolders(RailwayWizard::LevelPackage(Journal.Draft))) Journal.ActorsBefore.Append(FilesIn(Folder, true));
}

void FRailwayRouteCreation::NoteCrash()
{
	const bool bCrashed = Journal.bWorking;
	if (bCrashed)
		for (const auto& File : UnnotedActors()) Journal.Files.Add({File.Key, HashOf(File.Key), true, Next() == ERailwayCreationStep::Terrain});
	// The run changes the manifest. A change that is not known yet comes from a crashed run or from the user.
	if (auto* Note = Journal.Files.FindByPredicate([File = ManifestFile()](const auto& Entry) { return Entry.File == File; }); Note && Next() == ERailwayCreationStep::Terrain && Note->Hash != HashOf(Note->File))
	{
		Note->bUnverified = true;
		if (bCrashed) Note->Hash = HashOf(Note->File); // the crashed run may have written it
	}
	for (const auto& Note : Journal.Files)
		if (Note.bTerrain && Note.bUnverified && FileThere(Note.File) && Note.Hash != HashOf(Note.File)) Edited.Add(Note.File);
	Journal.bWorking = false;
}

bool FRailwayRouteCreation::BeginWork(FText& Error)
{
	NoteCrash();
	Journal.bWorking = true;
	if (Write(Error)) return true;
	Journal.bWorking = false;
	return false;
}

bool FRailwayRouteCreation::NoteTerrain(FText& Error)
{
	for (const auto& File : Build->Created())
	{
		const FString Relative = RelativeFile(File.Package, false);
		if (Journal.Files.ContainsByPredicate([&Relative](const auto& Noted) { return Noted.File == Relative; })) continue;
		Journal.Files.Add({Relative, File.Hash, false, true});
	}
	if (auto* Note = Journal.Files.FindByPredicate([File = ManifestFile()](const auto& Entry) { return Entry.File == File; }))
		Note->Hash = HashOf(Note->File);
	// A failed tile whose files could not be removed either
	if (Build->IsFinished() && !Build->Succeeded())
		for (const auto& File : UnnotedActors()) Journal.Files.Add({File.Key, HashOf(File.Key), true, true});
	// Landscapes of a crashed run are written again by this one. They stay marked for the user.
	for (auto& Note : Journal.Files)
		if (Note.bTerrain && Note.bUnverified && FileThere(Note.File) && !Edited.Contains(Note.File)) Note.Hash = HashOf(Note.File);
	Journal.bWorking = false;
	return Write(Error);
}

bool FRailwayRouteCreation::AddEnvironment(FText& Error)
{
	if (!Journal.Draft.bEnvironment) return true;
	if (OpenLevelPackage() != RailwayWizard::LevelPackage(Journal.Draft) && !OpenLevel(Error)) return false;
	TArray<FString> Packages;
	if (!BeginWork(Error)) return false;
	const auto Before = RailwayEnvironment::Inspect(EditorWorld());
	const bool bAdded = RailwayEnvironment::Create(EditorWorld(), Packages, Error); // removes its actors if it fails
	Journal.bWorking = false;
	if (!bAdded)
	{
		if (FText Ignored; !Write(Ignored)) UE_LOG(LogRailwayEditor, Warning, TEXT("%s"), *Ignored.ToString());
		return false;
	}
	TArray<FText> Added;
	for (const auto Part : Before.Missing()) Added.Add(RailwayEnvironment::PartName(Part));
	EnvironmentLines = {Added.IsEmpty() ? LOCTEXT("NoLightAdded", "Nothing was added.") : FText::Format(LOCTEXT("LightAdded", "Added: {0}"), FText::Join(INVTEXT(", "), Added))};
	if (const auto Old = Before.DescribePresent(); !Old.IsEmpty()) EnvironmentLines.Add(FText::Format(LOCTEXT("LightKept", "Already there and not changed: {0}"), FText::Join(INVTEXT("; "), Old)));
	for (const FString& Package : Packages) Journal.Files.Add({RelativeFile(Package, false), HashOf(RelativeFile(Package, false))});
	return true;
}

bool FRailwayRouteCreation::Verify(FText& Error) const
{
	const auto Fail = [&Error](const FText& Text) { Error = Text; return false; };
	FText Ignored;
	const FString Level = RailwayWizard::LevelPackage(Journal.Draft);
	if (OpenLevelPackage() != Level && !GEditor->GetEditorSubsystem<ULevelEditorSubsystem>()->LoadLevel(Level, ELevelEditorUnsavedChangesPolicy::Fail))
		return Fail(LOCTEXT("VerifyLevel", "The level could not be opened for the check."));
	auto* Route = LoadRoute();
	const auto* Geo = Route ? Route->Geo.LoadSynchronous() : nullptr;
	const auto* Terrain = Route ? Route->Terrain.LoadSynchronous() : nullptr;
	if (!Geo || !Terrain || Terrain->Geo != Route->Geo || Route->Level.GetLongPackageName() != Level) return Fail(LOCTEXT("VerifyLinks", "The assets of the route are not linked correctly."));
	if (!Geo->bOriginLocked || Geo->OriginGroupHash != Geo->ComputeOriginGroupHash()) return Fail(LOCTEXT("VerifyLock", "The origin of the route is not locked."));
	if (!Journal.Draft.Geodata.IsEmpty())
	{
		const auto Manifests = FRailwayGeodataImport::FindManifests(Route->DefinitionId);
		const auto* Line = Manifests.Num() == 1 ? Manifests[0]->Corridor.Reference.LoadSynchronous() : nullptr;
		if (!Line || Line->DefinitionId != Terrain->Corridor.CentrelineSource || !FRailwayTerrainCorridorService::IsCurrent(*Manifests[0], *Geo))
			return Fail(LOCTEXT("VerifyGeodata", "The geodata is not linked correctly with the route."));
	}
	if (RailwayWizard::WantsTerrain(Journal.Draft))
		if (const auto Status = FRailwayTerrainStatus::Of(*Route, EditorWorld()); Status.State != ERailwayTerrainState::Generated && Status.State != ERailwayTerrainState::Partial)
			return Fail(FText::Format(LOCTEXT("VerifyTerrain", "The terrain is not complete: {0}."), Status.Text));
	if (Journal.Draft.bEnvironment && !RailwayEnvironment::Inspect(EditorWorld()).Missing().IsEmpty())
		return Fail(LOCTEXT("VerifyEnvironment", "Light and sky are not complete."));
	auto* Anchor = FindAnchor(FSoftObjectPath(Route));
	if (!Anchor || !Anchor->RegisterRoute(Error)) return Anchor ? false : Fail(LOCTEXT("VerifyAnchor", "The level does not contain the route anchor."));

	const auto* Frames = UWorld::GetSubsystem<URailwayGeoSubsystem>(EditorWorld());
	if (!Frames || !Frames->GetRouteToWorld(Route->DefinitionId)) return Fail(LOCTEXT("VerifyFrame", "The route has no valid place in the level."));
	if (!Geo->bHasGeographicReference) return true;
	const auto Place = Frames->WorldToGeographic(Route->DefinitionId, Anchor->GetActorLocation());
	constexpr double ToleranceDegrees = 1.e-9, ToleranceMeters = 1.e-4;
	if (!Place || FMath::Abs(FMath::RadiansToDegrees(Place->Geographic.LatRad) - Geo->LatitudeDegrees) > ToleranceDegrees
		|| FMath::Abs(FMath::RadiansToDegrees(Place->Geographic.LonRad) - Geo->LongitudeDegrees) > ToleranceDegrees
		|| FMath::Abs(Place->Geographic.HeightM - Geo->ElevationMeters) > ToleranceMeters)
		return Fail(LOCTEXT("VerifyPosition", "The position of the anchor does not match the origin."));
	return true;
}

TArray<FString> FRailwayRouteCreation::AssetFiles() const
{
	TArray<FString> Files;
	if (Journal.Started <= int32(ERailwayCreationStep::Assets)) return Files;
	TArray<FString> Packages = RailwayWizard::AssetPackages(Journal.Draft);
	if (Journal.Started > int32(ERailwayCreationStep::Geodata)) Packages.Append(RailwayWizard::GeodataPackages(Journal.Draft));
	for (const FString& Package : Packages)
	{
		const FString File = RelativeFile(Package, false);
		if (FileThere(File)) Files.Add(File);
		// Staged files of the asset writer: "<file>.<guid>.tmp".
		for (const FString& Other : FilesIn(FPaths::GetPath(File), false))
		{
			FGuid Guid;
			if (Other.StartsWith(File + TEXT(".")) && Other.EndsWith(TEXT(".tmp")) && FGuid::Parse(Other.Mid(File.Len() + 1).LeftChop(4), Guid)) Files.Add(Other);
		}
	}
	return Files;
}

TMap<FString, FString> FRailwayRouteCreation::UnnotedActors() const
{
	TMap<FString, FString> Files;
	if (!Journal.bWorking) return Files;
	const bool bTerrain = Next() == ERailwayCreationStep::Terrain;
	TArray<FString> Folders = {TEXT("Railway"), TEXT("Terrain")}, Lights;
	if (!bTerrain)
	{
		Folders = {RailwayEnvironment::Folder.ToString()};
		for (int32 I = 0; I < int32(ERailwayEnvironmentPart::Count); ++I) Lights.Add(RailwayEnvironment::Label(ERailwayEnvironmentPart(I)));
	}
	// "RailwayTerrain_<route>_<x>_<y>", as the generator names its blocks
	const auto IsBlock = [Prefix = TEXT("RailwayTerrain_") + Journal.Draft.RouteId + TEXT("_")](const FString& Label)
	{
		TArray<FString> Key;
		if (Label.StartsWith(Prefix, ESearchCase::CaseSensitive)) Label.Mid(Prefix.Len()).ParseIntoArray(Key, TEXT("_"), false);
		return Key.Num() == 2 && Key[0].IsNumeric() && Key[1].IsNumeric();
	};
	const auto Add = [&](const FString& File, const FString& Label)
	{
		if (!Journal.ActorsBefore.Contains(File) && FileThere(File) && !Journal.Files.ContainsByPredicate([&File](const auto& Noted) { return Noted.File == File; })) Files.Add(File, Label);
	};
	TSet<FGuid> Own, Others;
	TArray<TTuple<FString, FString, FGuid>> Proxies;
	auto& Registry = IAssetRegistry::GetChecked();
	for (const FString& Folder : ExternalFolders(RailwayWizard::LevelPackage(Journal.Draft)))
	{
		TArray<FAssetData> Actors;
		Registry.ScanPathsSynchronous({TEXT("/Game/") + Folder}, true);
		Registry.GetAssetsByPath(FName(TEXT("/Game/") + Folder), Actors, true, true);
		for (const FAssetData& Actor : Actors)
		{
			const FString File = RelativeFile(Actor.PackageName.ToString(), false);
			const FName Class = Actor.AssetClassPath.GetAssetName();
			if (Class == TEXT("ActorFolder"))
			{
				if (const FString Label = Actor.GetTagValueRef<FString>(TEXT("FolderLabel")); Folders.Contains(Label)) Add(File, Label);
				continue;
			}
			const bool bBlock = Class == TEXT("Landscape"), bProxy = Class == TEXT("LandscapeStreamingProxy");
			if (bTerrain ? !bBlock && !bProxy : Actor.AssetClassPath.GetPackageName() != TEXT("/Script/Engine")) continue;
			const auto Desc = FWorldPartitionActorDescUtils::GetActorDescriptorFromAssetData(Actor);
			if (!Desc) continue;
			const FString Label = Desc->GetActorLabelOrName().ToString();
			if (!bTerrain)
			{
				if (Lights.Contains(Label)) Add(File, Label);
				continue;
			}
			const FGuid Guid = static_cast<const FLandscapeActorDesc*>(Desc.Get())->GridGuid;
			if (bProxy) Proxies.Emplace(File, Label, Guid);
			else if (IsBlock(Label))
			{
				Own.Add(Guid);
				Add(File, Label);
			}
			else Others.Add(Guid);
		}
	}
	// Proxies are saved before their Landscape, so a crash can leave them alone.
	for (const auto& [File, Label, Guid] : Proxies)
		if (!Others.Contains(Guid)) Add(File, Label);
	return Files;
}

TArray<FString> FRailwayRouteCreation::LevelFiles() const
{
	TArray<FString> Files;
	if (Journal.Started <= int32(ERailwayCreationStep::Level)) return Files;
	const FString Level = RailwayWizard::LevelPackage(Journal.Draft);
	const FString Anchor = Journal.AnchorPackage.IsEmpty() ? FString() : RelativeFile(Journal.AnchorPackage, false);
	if (!Journal.Draft.bNewLevel)
	{
		if (!Anchor.IsEmpty() && FileThere(Anchor)) Files.Add(Anchor);
		for (const FString& Folder : ExternalFolders(Level))
			for (const auto& Noted : Journal.Files)
				if (Noted.File.StartsWith(Folder + TEXT("/")) && FileThere(Noted.File)) Files.AddUnique(Noted.File);
		for (const auto& File : UnnotedActors()) Files.AddUnique(File.Key);
		return Files;
	}
	// While the level step runs, or after it was interrupted, the files of an empty level are its result. Actors of the user never are.
	// Once the step is finished, only noted files and the anchor count.
	const bool bRunning = Journal.Finished <= int32(ERailwayCreationStep::Level);
	const auto IsOwn = [&](const FString& File) { return bRunning || File == Anchor || Journal.Files.ContainsByPredicate([&File](const auto& Noted) { return Noted.File == File; }); };
	const TSet<FString> Defaults = bRunning ? DefaultActorFiles(Level) : TSet<FString>();
	const FString Name = FPaths::GetBaseFilename(Level);
	for (const FString& File : FilesIn(RelativeFolder(Journal.Draft.Folder), false))
		if (const FString Base = FPaths::GetBaseFilename(File); (Base == Name || Base.StartsWith(Name + TEXT("_HLOD"))) && !Journal.FolderBefore.Contains(File) && IsOwn(File)) Files.Add(File);
	for (const FString& Folder : ExternalFolders(Level))
		for (const FString& File : FilesIn(Folder, true))
			if (IsOwn(File) && (!bRunning || Defaults.Contains(File))) Files.Add(File);
	for (const auto& File : UnnotedActors()) Files.AddUnique(File.Key);
	return Files;
}

bool FRailwayRouteCreation::CanPlanUndo(FText& Error)
{
	if (!IAssetRegistry::GetChecked().IsLoadingAssets()) return true;
	Error = LOCTEXT("StillLoading", "The editor is still reading the project, so it is not known yet whether other assets use this route. Wait a moment and try again.");
	return false;
}

TArray<FRailwayUndoItem> FRailwayRouteCreation::PlanUndo() const
{
	TArray<FRailwayUndoItem> Plan;
	const TArray<FString> Assets = AssetFiles(), Level = LevelFiles();
	const FString LevelPackage = RailwayWizard::LevelPackage(Journal.Draft);
	const bool bInTerrain = Journal.bWorking && Journal.Finished == int32(ERailwayCreationStep::Terrain); // crashed
	const auto Unnoted = UnnotedActors();
	const FString Manifest = ManifestFile(), RouteFile = RelativeFile(RailwayWizard::AssetPackages(Journal.Draft)[2], false);

	/** Returns why the files stay, or nothing. */
	const auto Judge = [&](const TArray<FString>& Files, FText Reason, TArray<FRailwayUndoItem>& Group)
	{
		for (const FString& File : Files)
		{
			const auto* Noted = Journal.Files.FindByPredicate([&File](const auto& Entry) { return Entry.File == File; });
			const FText Name = FText::FromString(FPaths::GetCleanFilename(File));
			const FString Hash = HashOf(File);
			// Each tile is noted in the manifest before the journal knows it, so an interrupted run leaves a newer one.
			// The same holds for the route asset between saving its level and noting that.
			const bool bByRun = Noted && Noted->Hash != Hash && ((bInTerrain && File == Manifest)
				|| (File == RouteFile && Noted->Hash.IsEmpty()));
			if (Reason.IsEmpty() && Noted && Noted->Hash != Hash && !bByRun) Reason = FText::Format(LOCTEXT("Changed", "{0} was changed after the creation."), Name);
			if (Reason.IsEmpty() && !File.EndsWith(TEXT(".tmp")) && IsUnsaved(PackageOf(File))) Reason = FText::Format(LOCTEXT("OpenChanges", "{0} has unsaved changes."), Name);
			Group.Add({File, false, !Noted || Noted->bUnverified || bByRun, Noted ? Noted->bTerrain : bInTerrain && File.StartsWith(TEXT("__External")), Hash, {}, Unnoted.FindRef(File)});
		}
		return Reason;
	};
	const auto AddGroup = [&Plan](TArray<FRailwayUndoItem>& Group, const FText& Reason)
	{
		for (auto& Item : Group)
		{
			Item.bRemove = Reason.IsEmpty();
			Item.Reason = Reason;
		}
		Plan.Append(Group);
	};
	const auto UsedByOthers = [&](const TArray<FString>& Files, const TArray<FString>& Removed) -> FText
	{
		if (const FName User = FindNewUsers(Files, Removed); !User.IsNone())
			return FText::Format(LOCTEXT("UsedUnsaved", "It is used by {0}, which has unsaved changes."), FText::FromName(User));
		for (const FString& File : Files)
		{
			TArray<FName> Users;
			IAssetRegistry::GetChecked().GetReferencers(FName(PackageOf(File)), Users);
			for (const FName User : Users)
			{
				const FString Name = User.ToString();
				const auto IsUser = [&Name](const FString& Own) { return PackageOf(Own) == Name; };
				if (Name.StartsWith(TEXT("/Game/")) && !Files.ContainsByPredicate(IsUser) && !Removed.ContainsByPredicate(IsUser) && FPackageName::DoesPackageExist(Name))
					return FText::Format(LOCTEXT("Used", "It is used by {0}."), FText::FromString(Name));
			}
		}
		return {};
	};

	FText Reason;
	if (Journal.Draft.bNewLevel && !Level.IsEmpty())
	{
		for (const FString& Folder : ExternalFolders(LevelPackage))
			for (const FString& File : FilesIn(Folder, true))
				if (!Level.Contains(File)) Reason = LOCTEXT("ForeignActors", "The level contains objects that the wizard did not create.");
		if (FileThere(RelativeFile(LevelPackage + TEXT("_BuiltData"), false))) Reason = LOCTEXT("BuiltData", "Lighting or other data was built for the level.");
	}
	if (Reason.IsEmpty()) Reason = UsedByOthers(Level, Assets); // the route of this run points to its level
	TArray<FRailwayUndoItem> LevelGroup, AssetGroup;
	Reason = Judge(Level, Reason, LevelGroup);
	FText AssetReason = Judge(Assets, Reason.IsEmpty() ? UsedByOthers(Assets, Level) : LOCTEXT("LevelStays", "The level that uses it stays."), AssetGroup);
	// A route that stays must not lose its level.
	if (Reason.IsEmpty() && Journal.Draft.bNewLevel && !AssetReason.IsEmpty() && Assets.Contains(RouteFile)) Reason = LOCTEXT("RouteStays", "The route that refers to it stays.");
	AddGroup(LevelGroup, Reason);
	AddGroup(AssetGroup, AssetReason);
	return Plan;
}

bool FRailwayRouteCreation::Undo(const TArray<FRailwayUndoItem>& Confirmed, FText& Error)
{
	if (!IsLevelSafe(Error) || !CanPlanUndo(Error)) return false;
	if (PlanUndo() != Confirmed)
	{
		Error = LOCTEXT("PlanChanged", "The files have changed since the list was shown. Check the new list.");
		return false;
	}
	Job.Reset(); // a stopped import holds the geo asset, which would stay in memory
	Build.Reset();
	const FString Level = RailwayWizard::LevelPackage(Journal.Draft);
	const FString Anchor = Journal.AnchorPackage.IsEmpty() ? FString() : RelativeFile(Journal.AnchorPackage, false);
	const auto Goes = [&Confirmed](const FString& File) { return Confirmed.ContainsByPredicate([&File](const auto& Item) { return Item.File == File && Item.bRemove; }); };
	const bool bLevelFileGoes = Journal.Draft.bNewLevel && Goes(RelativeFile(Level, true));

	URailwayEditorSubsystem* Workspace = URailwayEditorSubsystem::Get();
	if (const auto* Open = Workspace->Context(); Open && Open->Route.IsValid() && Goes(RelativeFile(Open->Route->GetPackage()->GetName(), false))) Workspace->CloseRoute();
	const bool bWasOpen = OpenLevelPackage() == Level;
	// Landscapes, light and sky of an existing level: the level is closed, loses these files and is opened again.
	const bool bReopen = !Journal.Draft.bNewLevel && bWasOpen && Confirmed.ContainsByPredicate([&Anchor](const auto& Item) { return Item.bRemove && Item.File.StartsWith(TEXT("__External")) && Item.File != Anchor; });
	if ((bLevelFileGoes && bWasOpen) || bReopen)
	{
		UEditorLoadingAndSavingUtils::NewBlankMap(false);
		if (OpenLevelPackage() == Level)
		{
			Error = LOCTEXT("LevelNotClosed", "The level could not be closed. Nothing was deleted.");
			return false;
		}
	}
	else if (!Journal.Draft.bNewLevel && bWasOpen && !Anchor.IsEmpty() && Goes(Anchor))
		for (TActorIterator<ARailwayRouteAnchor> It(EditorWorld()); It; ++It)
			if (UPackage* Package = It->GetExternalPackage(); Package && Package->GetName() == Journal.AnchorPackage)
			{
				EditorWorld()->EditorDestroyActor(*It, false);
				if (UEditorLoadingAndSavingUtils::SavePackages({Package}, false)) break; // deletes the file of an empty actor package
				// The removed anchor is the only unsaved change, see IsLevelSafe.
				GEditor->GetEditorSubsystem<ULevelEditorSubsystem>()->LoadLevel(Level, ELevelEditorUnsavedChangesPolicy::Discard);
				Error = LOCTEXT("AnchorStays", "The route anchor could not be removed from the level. Nothing was deleted.");
				return false;
			}

	TArray<UObject*> Loaded;
	for (const auto& Item : Confirmed)
		if (Item.bRemove && !Item.File.EndsWith(TEXT(".tmp")) && !Item.File.EndsWith(FPackageName::GetMapPackageExtension()) && !Item.File.StartsWith(TEXT("__External")))
			if (UPackage* Package = FindPackage(nullptr, *PackageOf(Item.File)))
				if (UObject* Asset = Package->FindAssetInPackage(); Asset && !Asset->IsA<AActor>()) Loaded.Add(Asset);
	if (!Loaded.IsEmpty()) ObjectTools::DeleteObjectsUnchecked(Loaded);

	TArray<FString> Rescan;
	TArray<FString> Left;
	for (const auto& Item : Confirmed)
	{
		if (!Item.bRemove) continue;
		const FString File = ContentFile(Item.File);
		if (FileThere(Item.File) && !IFileManager::Get().Delete(*File, false, false, true)) Left.Add(FPaths::GetCleanFilename(File));
		if (!File.EndsWith(TEXT(".tmp"))) Rescan.Add(File); // the registry accepts only packages
	}
	IAssetRegistry::GetChecked().ScanModifiedAssetFiles(Rescan);
	if (!Journal.Draft.Geodata.IsEmpty()) FRailwayGeodataImport::RemoveLocalFiles(FName(Journal.Draft.RouteId), RailwayWizard::GeodataPackages(Journal.Draft)[0]);
	if (bLevelFileGoes)
	{
		for (const FString& Folder : ExternalFolders(Level))
			if (IFileManager::Get().DirectoryExists(*ContentFile(Folder))) DeleteEmptyTree(ContentFile(Folder));
	}
	else // the engine keeps each actor two folders deep
		for (const auto& Item : Confirmed)
			if (Item.bRemove && Item.File.StartsWith(TEXT("__External")))
				for (const FString& Parent : {FPaths::GetPath(Item.File), FPaths::GetPath(FPaths::GetPath(Item.File))})
					IFileManager::Get().DeleteDirectory(*ContentFile(Parent), false, false); // only works while it is empty
	for (int32 I = Journal.NewFolders.Num() - 1; I >= 0; --I)
	{
		const FString Folder = ContentFile(Journal.NewFolders[I]);
		TArray<FString> Content;
		IFileManager::Get().FindFiles(Content, *(Folder / TEXT("*")), true, true);
		if (Content.IsEmpty() && IFileManager::Get().DirectoryExists(*Folder) && IFileManager::Get().DeleteDirectory(*Folder, false, false))
			IAssetRegistry::GetChecked().RemovePath(TEXT("/Game/") + Journal.NewFolders[I]);
	}
	if (bWasOpen && bLevelFileGoes && FPackageName::DoesPackageExist(Journal.PreviousLevel))
		GEditor->GetEditorSubsystem<ULevelEditorSubsystem>()->LoadLevel(Journal.PreviousLevel, ELevelEditorUnsavedChangesPolicy::Fail);
	if (bReopen) GEditor->GetEditorSubsystem<ULevelEditorSubsystem>()->LoadLevel(Level, ELevelEditorUnsavedChangesPolicy::Fail);
	Workspace->Refresh();

	if (!Left.IsEmpty()) // the journal stays, so that it can be tried again
	{
		Error = FText::Format(LOCTEXT("NotRemoved", "These files could not be removed: {0}. Close programs that use them and try again."), FText::FromString(FString::Join(Left, TEXT(", "))));
		return false;
	}
	Keep();
	return true;
}

void FRailwayRouteCreation::Keep() { RailwayDrafts::DeleteFile(RailwayDrafts::JournalFile(Journal.Draft.Id)); }

void FRailwayRouteCreation::Complete()
{
	if (!IsFinished()) return;
	RailwayDrafts::Delete(Journal.Draft.Id);
	Keep();
}

#undef LOCTEXT_NAMESPACE
