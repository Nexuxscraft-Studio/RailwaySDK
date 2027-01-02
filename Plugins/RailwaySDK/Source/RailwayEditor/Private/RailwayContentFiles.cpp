#include "RailwayContentFiles.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "HAL/FileManager.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "RailwayEditorLog.h"
#include "UObject/Package.h"
#include "UObject/UObjectHash.h"

namespace
{
/** Whether a folder is really not there. Without the right to look at it the engine says the same as for a missing one, so the folder above is asked. */
bool IsMissing(const FString& Folder)
{
	auto& Files = IFileManager::Get();
	if (Files.FileExists(*Folder)) return true;
	FString Child = Folder, Parent = FPaths::GetPath(Child);
	while (!Parent.IsEmpty() && !Files.DirectoryExists(*Parent))
	{
		Child = Parent;
		Parent = FPaths::GetPath(Child);
	}
	if (Parent.IsEmpty())
	{
		if (!Child.StartsWith(TEXT("/"))) return false; // for example a drive that is not connected
		Parent = TEXT("/");
	}
	const FString Name = FPaths::GetCleanFilename(Child);
	bool bNamed = false;
	const bool bListed = Files.IterateDirectory(*Parent, [&](const TCHAR* Path, bool)
	{
		bNamed |= FPaths::GetCleanFilename(FString(Path)).Equals(Name, PLATFORM_WINDOWS ? ESearchCase::IgnoreCase : ESearchCase::CaseSensitive);
		return true;
	});
	return bListed && !bNamed;
}
/** On Unix a folder may be listed but not entered. The engine then leaves out everything in it and reports no failure. */
bool CanEnter(const FString& Folder) { return IFileManager::Get().DirectoryExists(*(Folder + TEXT("/."))); }
}

bool FRailwayContentFiles::IsLoaded(const FString& Package)
{
	bool bContent = false;
	if (UPackage* Loaded = FindPackage(nullptr, *Package)) ForEachObjectWithPackage(Loaded, [&bContent](UObject*) { bContent = true; return false; }, EGetObjectsFlags::None);
	return bContent;
}

const TArray<FString>& FRailwayContentFiles::Unreadable(bool bNow)
{
	const double Start = FPlatformTime::Seconds();
	if (!bNow && Start < Until) return Found;
	auto& Registry = IAssetRegistry::GetChecked();
	struct FUnknown { FString Package, File; FFile Info; };
	TArray<FUnknown> Unknown;
	int32 Count = 0;
	const auto IsKnown = [&Registry](const FString& Package) { return Registry.DoesPackageExistOnDisk(FName(Package)) || IsLoaded(Package); };
	const FString Engine = FPaths::ConvertRelativePathToFull(FPaths::EngineDir());
	const FString Extension = FPackageName::GetAssetPackageExtension();
	TArray<FString> Roots;
	Partly.Reset();
	FPackageName::QueryRootContentPaths(Roots);
	for (const FString& Root : Roots)
	{
		FString Folder;
		if (Root.StartsWith(TEXT("/Temp/")) || Root.StartsWith(TEXT("/Engine/")) || !FPackageName::TryConvertLongPackageNameToFilename(Root, Folder)) continue;
		Folder = FPaths::ConvertRelativePathToFull(Folder);
		FPaths::NormalizeDirectoryName(Folder);
		if (FPaths::IsUnderDirectory(Folder, Engine)) continue;
		if (!IFileManager::Get().DirectoryExists(*Folder))
		{
			if (!IsMissing(Folder)) Partly.Add(Root);
			continue;
		}
		bool bEntered = CanEnter(Folder);
		const bool bAll = IFileManager::Get().IterateDirectoryStatRecursively(*Folder, [&](const TCHAR* Path, const FFileStatData& Data)
		{
			const FStringView Name(Path);
			if (Data.bIsDirectory) bEntered &= CanEnter(Path);
			if (Data.bIsDirectory || !Name.EndsWith(Extension)) return true;
			FString Package = Root + FString(Name.Mid(Folder.Len() + 1).LeftChop(Extension.Len()));
			Package.ReplaceCharInline(TEXT('\\'), TEXT('/'));
			// Files of single actors contain no asset. The engine never loads a name such as "Tracks - Copy", so that file is only a backup.
			if (Package.Contains(TEXT("/__ExternalActors__/")) || Package.Contains(TEXT("/__ExternalObjects__/")) || !FPackageName::IsValidLongPackageName(Package, true)) return true;
			++Count;
			if (!IsKnown(Package)) Unknown.Add({Package, Path, {Data.ModificationTime, Data.FileSize}});
			return true;
		});
		if (!bAll || !bEntered) Partly.Add(Root);
	}
	// A new file may only be unknown because nobody has told the registry yet.
	TArray<FString> New;
	for (const auto& U : Unknown)
		if (const auto* Before = Tried.Find(U.Package); !Before || Before->Time != U.Info.Time || Before->Size != U.Info.Size) New.Add(U.File);
	if (!New.IsEmpty()) Registry.ScanFilesSynchronous(New, true);
	Tried.Reset();
	Found.Reset();
	for (const auto& U : Unknown)
	{
		if (IsKnown(U.Package)) continue;
		Tried.Add(U.Package, U.Info);
		Found.Add(U.Package);
	}
	Found.Sort();
	const double End = FPlatformTime::Seconds();
	Until = End + 20 * (End - Start);
	UE_LOG(LogRailwayEditor, Verbose, TEXT("Searched %d asset files in %.1f ms, %d of them cannot be read."), Count, (End - Start) * 1000, Found.Num());
	return Found;
}
