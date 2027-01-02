#include "RailwayContentFiles.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "HAL/FileManager.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "RailwayEditorLog.h"
#include "UObject/Package.h"
#include "UObject/UObjectHash.h"

const TArray<FString>& FRailwayContentFiles::Unreadable(bool bNow)
{
	const double Start = FPlatformTime::Seconds();
	if (!bNow && Start < Until) return Found;
	auto& Registry = IAssetRegistry::GetChecked();
	struct FUnknown { FString Package, File; FFile Info; };
	TArray<FUnknown> Unknown;
	int32 Count = 0;
	const auto IsKnown = [&Registry](const FString& Package)
	{
		if (Registry.DoesPackageExistOnDisk(FName(Package))) return true;
		// An attempt to load a damaged file leaves an empty package in memory. That one says nothing about the file.
		bool bContent = false;
		if (UPackage* Loaded = FindPackage(nullptr, *Package)) ForEachObjectWithPackage(Loaded, [&bContent](UObject*) { bContent = true; return false; }, EGetObjectsFlags::None);
		return bContent;
	};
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
		if (FPaths::IsUnderDirectory(Folder, Engine) || !IFileManager::Get().DirectoryExists(*Folder)) continue;
		const bool bAll = IFileManager::Get().IterateDirectoryStatRecursively(*Folder, [&](const TCHAR* Path, const FFileStatData& Data)
		{
			const FStringView Name(Path);
			if (Data.bIsDirectory || !Name.EndsWith(Extension)) return true;
			FString Package = Root + FString(Name.Mid(Folder.Len() + 1).LeftChop(Extension.Len()));
			Package.ReplaceCharInline(TEXT('\\'), TEXT('/'));
			// Files of single actors contain no asset. The engine never loads a name such as "Tracks - Copy", so that file is only a backup.
			if (Package.Contains(TEXT("/__ExternalActors__/")) || Package.Contains(TEXT("/__ExternalObjects__/")) || !FPackageName::IsValidLongPackageName(Package, true)) return true;
			++Count;
			if (!IsKnown(Package)) Unknown.Add({Package, Path, {Data.ModificationTime, Data.FileSize}});
			return true;
		});
		if (!bAll) Partly.Add(Root);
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
