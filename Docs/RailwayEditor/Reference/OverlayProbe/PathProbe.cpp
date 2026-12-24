#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"
#include "Windows/AllowWindowsPlatformTypes.h"
#include <wincrypt.h>
#include "Windows/HideWindowsPlatformTypes.h"
// Verbatim logic of GeoDataSettings::Normalize and FGeoVectorImportService::MakeRelative (c623604).
static FString Normalize(const FString& Directory)
{
	FString Full = FPaths::ConvertRelativePathToFull(Directory);
	FPaths::NormalizeDirectoryName(Full);
	FPaths::CollapseRelativeDirectories(Full);
	return Full.IsEmpty() ? Full : Full + TEXT("/");
}
static bool IsSafeRelative(const FString& Path)
{
	return !Path.IsEmpty() && !Path.StartsWith(TEXT("/")) && !Path.Contains(TEXT(":")) && !Path.Contains(TEXT("\\")) &&
		!Path.Contains(TEXT("//")) && !(TEXT("/") + Path + TEXT("/")).Contains(TEXT("/../"));
}
static bool MakeRelative(const FString& Root, const FString& File, FString& Relative)
{
	FString Full = FPaths::ConvertRelativePathToFull(File);
	FPaths::NormalizeFilename(Full);
	FPaths::CollapseRelativeDirectories(Full);
	Relative = Full;
	return FPaths::IsUnderDirectory(Full, Root) && FPaths::MakePathRelativeTo(Relative, *Root) && IsSafeRelative(Relative);
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPathProbe, "Probe.Path", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPathProbe::RunTest(const FString&)
{
	const FString Dir = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("PathProbe/DGM1"));
	IFileManager::Get().MakeDirectory(*(Dir / TEXT("sub")), true);
	const FString Root = Normalize(Dir), Name = TEXT("dgm1_32_648_5732_2_st_2024.tif");
	const FString Abs = Dir / Name;
	struct FCase { const TCHAR* What; FString Path; };
	const FCase Cases[] = {
		{TEXT("absolute, forward slashes"), Abs}, {TEXT("absolute, backslashes"), Abs.Replace(TEXT("/"), TEXT("\\"))},
		{TEXT("different case"), Abs.ToLower()}, {TEXT("subfolder"), Dir / TEXT("sub") / Name},
		{TEXT("dot segments that stay inside"), Dir / TEXT("sub/../") + Name},
		{TEXT("relative path as returned by the file dialog"), IFileManager::Get().ConvertToRelativePath(*Abs)},
		{TEXT("EMPTY array entry"), FString()}, {TEXT("BARE file name"), Name}, {TEXT("path relative to the data root"), FString(TEXT("sub/")) + Name},
		{TEXT("the data root folder itself"), Dir}, {TEXT("quoted path (Explorer: copy as path)"), TEXT("\"") + Abs.Replace(TEXT("/"), TEXT("\\")) + TEXT("\"")},
		{TEXT("leading space"), TEXT(" ") + Abs}, {TEXT("sibling folder"), Dir + TEXT("_other/") + Name}, {TEXT("parent folder"), Dir / TEXT("..") / Name},
		{TEXT("other drive"), TEXT("C:/data/") + Name}};
	for (const FCase& C : Cases)
	{
		FString Rel;
		const bool Ok = MakeRelative(Root, C.Path, Rel);
		AddInfo(FString::Printf(TEXT("PATH %-45s %s  resolved=%s"), C.What, Ok ? TEXT("accepted") : TEXT("REFUSED 'not inside data root'"), *(Ok ? Rel : FPaths::ConvertRelativePathToFull(C.Path))));
	}
	AddInfo(FString(TEXT("PATH BaseDir=")) + FPlatformProcess::BaseDir());
	// DPAPI round trip in memory; nothing is stored.
	const char Secret[] = "dummy-value";
	DATA_BLOB In{sizeof(Secret), (BYTE*)Secret}, Enc{}, Dec{};
	const bool E1 = !!CryptProtectData(&In, L"probe", nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &Enc);
	const bool E2 = E1 && CryptUnprotectData(&Enc, nullptr, nullptr, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &Dec);
	AddInfo(FString::Printf(TEXT("DPAPI protect=%d unprotect=%d equal=%d"), E1, E2, E2 && Dec.cbData == sizeof(Secret) && !FMemory::Memcmp(Dec.pbData, Secret, sizeof(Secret))));
	if (Enc.pbData) LocalFree(Enc.pbData);
	if (Dec.pbData) LocalFree(Dec.pbData);
	return true;
}
