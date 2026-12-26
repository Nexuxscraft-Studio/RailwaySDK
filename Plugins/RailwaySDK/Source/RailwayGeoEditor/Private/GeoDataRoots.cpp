#include "GeoDataRoots.h"
#include "GeoDataSettings.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformMisc.h"
#include "HAL/PlatformProcess.h"
#include "Misc/Paths.h"
#if PLATFORM_WINDOWS
#include "Windows/AllowWindowsPlatformTypes.h"
#include <windows.h>
#include "Windows/HideWindowsPlatformTypes.h"
#endif

#define LOCTEXT_NAMESPACE "RailwayDataRoots"

namespace
{
/** Absolute, normalised, without a slash at the end. */
FString Clean(const FString& Folder)
{
	FString Full = FPaths::ConvertRelativePathToFull(Folder);
	FPaths::NormalizeDirectoryName(Full);
	FPaths::CollapseRelativeDirectories(Full);
	return Full;
}

bool Contains(const FString& Folder, const FString& Path)
{
	return Path.Equals(Folder, ESearchCase::IgnoreCase) || Path.StartsWith(Folder / TEXT(""), ESearchCase::IgnoreCase);
}

#if PLATFORM_WINDOWS
FString FinalPath(const FString& Path)
{
	const HANDLE Handle = CreateFileW(*Path, 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
	if (Handle == INVALID_HANDLE_VALUE) return {};
	TArray<TCHAR> Buffer;
	Buffer.SetNumZeroed(32768);
	const DWORD Length = GetFinalPathNameByHandleW(Handle, Buffer.GetData(), Buffer.Num(), FILE_NAME_NORMALIZED);
	CloseHandle(Handle);
	if (Length == 0 || Length >= DWORD(Buffer.Num())) return {};
	FString Final(Buffer.GetData());
	FPaths::NormalizeDirectoryName(Final);
	return Final;
}
#endif
}

bool FRailwayDataRoots::IsReallyInside(const FString& Root, const FString& Path)
{
#if PLATFORM_WINDOWS
	const FString Real = FinalPath(Path);
	if (Real.IsEmpty()) return !IFileManager::Get().FileExists(*Path); // a missing file is reported as missing, not as a link
	const FString RealRoot = FinalPath(Root);
	return !RealRoot.IsEmpty() && Contains(RealRoot, Real);
#else
	return true;
#endif
}

bool FRailwayDataRoots::CanBeRoot(const FString& Folder, FText& Why)
{
	const FString Full = Clean(Folder);
	if (Folder.TrimStartAndEnd().IsEmpty() || !IFileManager::Get().DirectoryExists(*Full))
	{
		Why = LOCTEXT("NoFolder", "The folder does not exist.");
		return false;
	}
	TArray<FString> Parts;
	Full.ParseIntoArray(Parts, TEXT("/"));
	bool bWide = Full.StartsWith(TEXT("//")) ? Parts.Num() < 3 : Parts.Num() < 2;
	const FString Home = Clean(FPlatformProcess::UserHomeDir());
	bWide |= Contains(Full, Home);
	for (const TCHAR* Variable : {TEXT("SystemRoot"), TEXT("ProgramFiles"), TEXT("ProgramFiles(x86)"), TEXT("ProgramData")})
		if (const FString System = FPlatformMisc::GetEnvironmentVariable(Variable); !System.IsEmpty())
			bWide |= Contains(Clean(System), Full) || Contains(Full, Clean(System));
	if (bWide) Why = LOCTEXT("TooWide", "This folder is too general for geodata (a whole drive, a network share, the user folder or a system folder). Put the files into a folder of their own and choose that one.");
	return !bWide;
}

bool FRailwayDataRoots::Find(const FString& Folder, FName& OutKey, FString& OutRelative)
{
	const FString Full = Clean(Folder);
	TArray<FName> Keys;
	GetDefault<URailwayGeoDataSettings>()->DataRoots.GetKeys(Keys);
	int32 Best = 0;
	for (const FName Key : Keys)
	{
		FString Root = URailwayGeoDataSettings::ResolveDataRoot(Key);
		FText Ignored;
		if (Root.IsEmpty() || !CanBeRoot(Root, Ignored)) continue;
		Root.LeftChopInline(1);
		if (!Contains(Root, Full) || Root.Len() <= Best) continue;
		Best = Root.Len();
		OutKey = Key;
		OutRelative = Full.Mid(Root.Len() + 1);
	}
	return Best > 0;
}

FName FRailwayDataRoots::SuggestKey(const FString& Folder)
{
	FString Name = TEXT("Geo_");
	for (const TCHAR C : FPaths::GetCleanFilename(Clean(Folder))) Name.AppendChar(C < 128 && FChar::IsAlnum(C) ? C : TEXT('_'));
	Name.LeftInline(48);
	FString Key = Name;
	for (int32 K = 2; URailwayGeoDataSettings::IsMapped(FName(Key)); ++K) Key = FString::Printf(TEXT("%s_%d"), *Name, K);
	return FName(Key);
}

bool FRailwayDataRoots::FindOrAdd(const FString& Folder, FName& OutKey, FString& OutRelative, FText& Error, bool bSave)
{
	if (!IFileManager::Get().DirectoryExists(*Clean(Folder))) return CanBeRoot(Folder, Error);
	if (Find(Folder, OutKey, OutRelative)) return true;
	if (!CanBeRoot(Folder, Error)) return false;
	OutKey = SuggestKey(Folder);
	OutRelative.Reset();
	if (URailwayGeoDataSettings::SetDataRoot(OutKey, Clean(Folder), bSave)) return true;
	Error = LOCTEXT("NotSaved", "The data folder could not be saved in the editor settings.");
	return false;
}

#undef LOCTEXT_NAMESPACE
