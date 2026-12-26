#if WITH_DEV_AUTOMATION_TESTS
#include "HAL/FileManager.h"
#include "Interfaces/IPluginManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Misc/SecureHash.h"
#include "RailwayDefinitions.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"
#include "UObject/StrongObjectPtr.h"

/** RouteSchema1.uasset was saved by the SDK at commit 88fc466, RouteSchema2.uasset at commit 09240a2. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayRouteSchemaTest, "Railway.Editor.RouteSchemaMigration", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRailwayRouteSchemaTest::RunTest(const FString&)
{
	// The linked assets are left out on purpose; the editor may report that when the test saves the route.
	for (const TCHAR* Name : {TEXT("SYNTH_LegacyRoute"), TEXT("SYNTH_SchemaTwo"), TEXT("SYNTH_Level")})
		AddExpectedMessagePlain(FString::Printf(TEXT("cannot resolve /Game/Railway/Routes/%s/"), Name), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, -1);
	const FString Fixture = IPluginManager::Get().FindPlugin(TEXT("RailwaySDK"))->GetBaseDir() / TEXT("Tests/RouteSchema/RouteSchema1.uasset");
	const FString Id = FGuid::NewGuid().ToString();
	const FString Folder = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("RailwayEditor/SchemaTest") / Id) + TEXT("/");
	const FString Mount = TEXT("/RailwaySchemaTest_") + Id + TEXT("/");
	FPackageName::RegisterMountPoint(Mount, Folder);
	TArray<UPackage*> Loaded;
	ON_SCOPE_EXIT
	{
		for (UPackage* Package : Loaded) ResetLoaders(Package); // releases the files
		FPackageName::UnRegisterMountPoint(Mount, Folder);
		IFileManager::Get().DeleteDirectory(*Folder, false, true);
	};
	const auto Load = [&](const FString& Source, const TCHAR* Name) -> URailwayRouteDefinition*
	{
		if (!TestTrue(TEXT("Copy the file (Git LFS content must be present)"), IFileManager::Get().Copy(*(Folder / Name + TEXT(".uasset")), *Source) == COPY_OK)) return nullptr;
		UPackage* Package = LoadPackage(nullptr, *(Mount + Name), LOAD_None);
		if (!TestNotNull(TEXT("Package loads"), Package)) return nullptr;
		Loaded.Add(Package);
		URailwayRouteDefinition* Route = nullptr;
		ForEachObjectWithPackage(Package, [&](UObject* Object) { Route = Cast<URailwayRouteDefinition>(Object); return !Route; }, EGetObjectsFlags::None);
		TestNotNull(TEXT("Route in the package"), Route);
		return Route;
	};
	const auto HasOldContent = [this](const URailwayRouteDefinition& Route)
	{
		TestEqual(TEXT("ID"), Route.DefinitionId, FName(TEXT("SYNTH_LegacyRoute")));
		TestEqual(TEXT("Name"), Route.DisplayName.ToString(), FString(TEXT("SYNTH LegacyRoute")));
		TestEqual(TEXT("Description"), Route.Description.ToString(), FString(TEXT("Synthetic route saved with schema 1")));
		const FString Base = TEXT("/Game/Railway/Routes/SYNTH_LegacyRoute/SYNTH_LegacyRoute");
		TestEqual(TEXT("Geo link"), Route.Geo.ToSoftObjectPath().GetLongPackageName(), Base + TEXT("_Geo"));
		TestEqual(TEXT("Terrain link"), Route.Terrain.ToSoftObjectPath().GetLongPackageName(), Base + TEXT("_Terrain"));
		TArray<FText> Errors;
		TestTrue(TEXT("Valid"), Route.Validate(Errors));
		TestEqual(TEXT("Current schema"), Route.SchemaVersion, 3);
	};

	TArray<uint8> Bytes;
	FFileHelper::LoadFileToArray(Bytes, *Fixture);
	const auto Contains = [&Bytes](const ANSICHAR* Text)
	{
		const int32 Length = FCStringAnsi::Strlen(Text);
		for (int32 I = 0; I + Length <= Bytes.Num(); ++I)
			if (FMemory::Memcmp(Bytes.GetData() + I, Text, Length) == 0) return true;
		return false;
	};
	TestFalse(TEXT("The test file has the old schema"), Contains("DefaultGaugeMeters"));

	const TStrongObjectPtr<URailwayRouteDefinition> Old(Load(Fixture, TEXT("Old")));
	if (!Old) return false;
	const FString OldFile = Folder / TEXT("Old.uasset");
	HasOldContent(*Old);
	TestTrue(TEXT("Nothing is guessed"), Old->Level.IsNull() && Old->Region.IsEmpty() && Old->Author.IsEmpty() && Old->DefaultGaugeMeters == 0);
	TestFalse(TEXT("Loading does not mark the asset as changed"), Old->GetPackage()->IsDirty());
	TestTrue(TEXT("Loading does not change the file"), FMD5Hash::HashFile(*OldFile) == FMD5Hash::HashFile(*Fixture));

	// The user fills in the new fields and saves.
	const auto Save = [&]
	{
		FSavePackageArgs Args;
		Args.TopLevelFlags = RF_Public | RF_Standalone;
		return TestTrue(TEXT("Save"), UPackage::SavePackage(Old->GetPackage(), nullptr, *OldFile, Args)) && FFileHelper::LoadFileToArray(Bytes, *OldFile);
	};
	Old->Region = FText::FromString(TEXT("Synthetic region"));
	Old->Author = TEXT("Synthetic author");
	Old->DefaultGaugeMeters = 0.76;
	if (!Save()) return false;
	const TStrongObjectPtr<URailwayRouteDefinition> New(Load(OldFile, TEXT("New")));
	if (!New) return false;
	HasOldContent(*New);
	TestTrue(TEXT("New fields return"), New->Region.ToString() == TEXT("Synthetic region") && New->Author == TEXT("Synthetic author") && New->DefaultGaugeMeters == 0.76);

	// Saved without filling them in: the file still states its schema, so that older builds report it.
	Old->Region = {};
	Old->Author.Reset();
	Old->DefaultGaugeMeters = 0;
	if (!Save()) return false;
	TestTrue(TEXT("Schema version is in the file"), Contains("SchemaVersion"));
	const TStrongObjectPtr<URailwayRouteDefinition> Unset(Load(OldFile, TEXT("Unset")));
	if (!Unset) return false;
	HasOldContent(*Unset);
	TestEqual(TEXT("Not set stays not set"), Unset->DefaultGaugeMeters, 0.);

	// Schema 2 has everything but the level.
	const FString SecondFixture = FPaths::GetPath(Fixture) / TEXT("RouteSchema2.uasset");
	FFileHelper::LoadFileToArray(Bytes, *SecondFixture);
	TestTrue(TEXT("The second test file has schema 2"), Contains("DefaultGaugeMeters") && !Contains("Level"));
	const TStrongObjectPtr<URailwayRouteDefinition> Two(Load(SecondFixture, TEXT("Two")));
	if (!Two) return false;
	const auto HasSchemaTwo = [this](const URailwayRouteDefinition& Route)
	{
		TestTrue(TEXT("Schema 2 keeps its values"), Route.DefinitionId == TEXT("SYNTH_SchemaTwo") && Route.Region.ToString() == TEXT("Synthetic region") && Route.Author == TEXT("Synthetic author")
			&& Route.DefaultGaugeMeters == 1.0 && Route.Geo.GetAssetName() == TEXT("SYNTH_SchemaTwo_Geo") && Route.Terrain.GetAssetName() == TEXT("SYNTH_SchemaTwo_Terrain"));
		TArray<FText> Errors;
		TestTrue(TEXT("Schema 2 becomes schema 3"), Route.SchemaVersion == 3 && Route.Validate(Errors));
	};
	const FString TwoFile = Folder / TEXT("Two.uasset");
	HasSchemaTwo(*Two);
	TestTrue(TEXT("Schema 2 has no level, and loading changes nothing"), Two->Level.IsNull() && !Two->GetPackage()->IsDirty() && FMD5Hash::HashFile(*TwoFile) == FMD5Hash::HashFile(*SecondFixture));
	const FSoftObjectPath Level(TEXT("/Game/Railway/Routes/SYNTH_Level/L_SYNTH.L_SYNTH"));
	Two->Level = TSoftObjectPtr<UWorld>(Level);
	FSavePackageArgs Args;
	Args.TopLevelFlags = RF_Public | RF_Standalone;
	if (!TestTrue(TEXT("Save schema 3"), UPackage::SavePackage(Two->GetPackage(), nullptr, *TwoFile, Args))) return false;
	const TStrongObjectPtr<URailwayRouteDefinition> Three(Load(TwoFile, TEXT("Three")));
	if (!Three) return false;
	HasSchemaTwo(*Three);
	TestTrue(TEXT("The level returns as a reference only"), Three->Level.ToSoftObjectPath() == Level && !Three->Level.IsValid());
	return true;
}
#endif
