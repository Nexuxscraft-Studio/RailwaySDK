#include "GeoDataSettings.h"
#include "HAL/FileManager.h"
#include "Misc/CommandLine.h"
#include "Misc/Paths.h"

namespace
{
bool IsValidKey(FName Key)
{
	const FString K = Key.ToString();
	if (Key.IsNone() || K.IsEmpty()) return false;
	for (TCHAR C : K)
		if (!FChar::IsAlnum(C) && C != '_' && C != '-') return false;
	return true;
}

FString Normalize(const FString& Directory)
{
	FString Full = FPaths::ConvertRelativePathToFull(Directory);
	FPaths::NormalizeDirectoryName(Full);
	FPaths::CollapseRelativeDirectories(Full);
	return Full.IsEmpty() ? Full : Full + TEXT("/");
}

// Configured folder as written, or empty. The command line takes precedence.
FString FindFolder(FName Key)
{
	if (!IsValidKey(Key)) return {};
	FString Found;
	const TCHAR* Cursor = FCommandLine::Get();
	FString Token;
	const FString Prefix = TEXT("-RailwayGeoDataRoot=") + Key.ToString() + TEXT("=");
	while (FParse::Token(Cursor, Token, false))
	{
		Token.TrimQuotesInline();
		if (Token.StartsWith(Prefix, ESearchCase::IgnoreCase)) Found = Token.Mid(Prefix.Len());
	}
	if (Found.IsEmpty())
	{
		if (const FDirectoryPath* Path = GetDefault<URailwayGeoDataSettings>()->DataRoots.Find(Key)) Found = Path->Path;
	}
	return Found;
}
}

FString URailwayGeoDataSettings::ResolveDataRoot(FName Key)
{
	const FString Found = FindFolder(Key);
	if (Found.IsEmpty()) return {};
	const FString Full = Normalize(Found);
	return IFileManager::Get().DirectoryExists(*Full) ? Full : FString();
}

bool URailwayGeoDataSettings::IsValidDataRootKey(FName Key)
{
	return IsValidKey(Key);
}

bool URailwayGeoDataSettings::IsMapped(FName Key)
{
	return !FindFolder(Key).IsEmpty();
}

bool URailwayGeoDataSettings::SetDataRoot(FName Key, const FString& AbsoluteDirectory, bool bSave)
{
	// An empty folder would become the folder of the editor executable.
	if (AbsoluteDirectory.TrimStartAndEnd().IsEmpty()) return false;
	const FString Full = Normalize(AbsoluteDirectory);
	if (!IsValidKey(Key) || !IFileManager::Get().DirectoryExists(*Full)) return false;
	auto* Settings = GetMutableDefault<URailwayGeoDataSettings>();
	Settings->DataRoots.FindOrAdd(Key).Path = Full;
	if (bSave) Settings->SaveConfig(); // Saved/Config/.../EditorPerProjectUserSettings.ini, never the shared defaults
	return true;
}

FString URailwayGeoDataSettings::Redacted(FName Key, const FString& RelativePath)
{
	return FString::Printf(TEXT("<DataRoot:%s>/%s"), *Key.ToString(), *RelativePath);
}
