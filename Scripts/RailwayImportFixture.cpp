#if WITH_DEV_AUTOMATION_TESTS
#include "RailMeshConversion.h"
#include "RailwayVisualCompiler.h"
#include "RenderUnreal/RailwayTrackPreviewActor.h"
#include "AssetImportTask.h"
#include "AssetToolsModule.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Tests/AutomationEditorCommon.h"
#include "Misc/AutomationTest.h"
#include "UObject/SavePackage.h"

namespace RailwayImportFixture
{
template<class T> T* NewAsset(const FString& Name)
{
	const FString Path = TEXT("/Game/Railway/Test/") + Name;
	if (FPackageName::DoesPackageExist(Path)) return nullptr;
	auto* Asset = NewObject<T>(CreatePackage(*Path), FName(Name), RF_Public | RF_Standalone);
	Asset->DefinitionId = FName(Name);
	Asset->DisplayName = FText::FromString(Name);
	Asset->Provenance.bSynthetic = true;
	return Asset;
}
bool Save(UObject* Asset)
{
	FAssetRegistryModule::AssetCreated(Asset);
	auto* Package = Asset->GetOutermost();
	const FString File = FPackageName::LongPackageNameToFilename(Package->GetName(), FPackageName::GetAssetPackageExtension());
	FSavePackageArgs Args;
	Args.TopLevelFlags = RF_Public | RF_Standalone;
	return UPackage::SavePackage(Package, Asset, *File, Args);
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayImportFixture, "RailwayFixture.Import",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRailwayImportFixture::RunTest(const FString&)
{
	using namespace RailwayImportFixture;
	if (!FParse::Param(FCommandLine::Get(), TEXT("RailwayIsolatedFixture"))) return false;
	auto* Task = NewObject<UAssetImportTask>();
	Task->Filename = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / TEXT("SYNTH_RailA.gltf"));
	Task->DestinationPath = TEXT("/Game/Railway/Test/Import");
	Task->bAutomated = true;
	Task->bSave = true;
	TArray<UAssetImportTask*> Tasks{Task};
	FAssetToolsModule::GetModule().Get().ImportAssetTasks(Tasks);
	UStaticMesh* Mesh = nullptr;
	for (auto* Object : Task->GetObjects())
		if (auto* Imported = Cast<UStaticMesh>(Object)) Mesh = Imported;
	if (!TestNotNull(TEXT("Imported SYNTH glTF"), Mesh)) return false;
	auto* Rail = NewAsset<URailwayRailMeshDefinition>(TEXT("SYNTH_Converted"));
	auto* Profile = NewAsset<URailwayRailProfileDefinition>(TEXT("SYNTH_Profile"));
	auto* Visual = NewAsset<URailwayTrackVisualDefinition>(TEXT("SYNTH_Custom"));
	auto* Procedural = NewAsset<URailwayTrackVisualDefinition>(TEXT("SYNTH_Procedural"));
	if (!Rail || !Profile || !Visual || !Procedural) return false;
	Rail->SourceMesh = Mesh;
	const FVector Size = Mesh->GetBoundingBox().GetSize();
	AddInfo(FString::Printf(TEXT("Source size %s"), *Size.ToString()));
	if (Size.Y > Size.X)
	{
		Rail->LongitudinalAxis = ERailwaySignedAxis::PosY;
		Rail->LateralFieldAxis = ERailwaySignedAxis::PosX;
	}
	using Lib = URailwayRailMeshConversionLibrary;
	if (!Lib::DetectReferencePoint(*Rail) || !Lib::ConvertRailMesh(*Rail))
	{
		for (auto& Message : Rail->ConversionReport) AddError(Message);
		return false;
	}
	TArray<FText> Errors;
	Rail->Validate(Errors);
	for (auto& Message : Errors) AddError(Message.ToString());
	Profile->MaterialRegionNames = {TEXT("RunningBand"), TEXT("Steel")};
	const auto P = Railway::Rendering::SyntheticRailA();
	for (size_t I = 0; I < P.Lods.size(); ++I)
	{
		auto& Lod = Profile->Lods.AddDefaulted_GetRef();
		Lod.MaxDeviationMeters = P.LodMaxDeviation[I];
		for (const auto& Point : P.Lods[I])
		{
			auto& V = Lod.Outline.AddDefaulted_GetRef();
			V.PositionMeters = FVector2D(Point.U, Point.V);
			V.Edge = static_cast<ERailwayProfileEdge>(Point.Edge);
			V.MaterialRegion = Point.Region;
		}
	}
	Visual->RailGeometryMode = ERailwayRailGeometryMode::CustomStaticMesh;
	Visual->RailMesh = Rail;
	Procedural->RailProfile = Profile;
	if (FParse::Param(FCommandLine::Get(), TEXT("RailwayInstances")))
	{
		auto ImportPart = [](const FString& Name) -> UStaticMesh*
		{
			auto* Box = NewObject<UAssetImportTask>();
			Box->Filename = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / (Name + TEXT(".gltf")));
			Box->DestinationPath = TEXT("/Game/Railway/Test/Import");
			Box->bAutomated = true;
			Box->bSave = true;
			TArray<UAssetImportTask*> Batch{Box};
			FAssetToolsModule::GetModule().Get().ImportAssetTasks(Batch);
			for (auto* Item : Box->GetObjects())
				if (auto* Result = Cast<UStaticMesh>(Item)) return Result;
			return nullptr;
		};
		auto* Timber = ImportPart(TEXT("SYNTH_Sleeper"));
		auto* Assembly = ImportPart(TEXT("SYNTH_Clip"));
		auto* Tie = NewAsset<URailwaySleeperDefinition>(TEXT("SYNTH_TieDef"));
		auto* Clip = NewAsset<URailwayFastenerDefinition>(TEXT("SYNTH_ClipDef"));
		if (!Timber || !Assembly || !Tie || !Clip) return false;
		Timber->GetNaniteSettings().bEnabled = true;
		Timber->PostEditChange();
		if (!Save(Timber)) return false;
		Tie->Meshes.Emplace(Timber);
		Tie->NominalLengthMeters = 2;
		Tie->NominalWidthMeters = .22;
		Tie->NominalHeightMeters = .15;
		if (Timber->GetBoundingBox().GetSize().X > 100) Tie->AssetToTrackRotation.Yaw = 90;
		Assembly->GetNaniteSettings().bEnabled = false;
		Assembly->PostEditChange();
		if (!Save(Assembly)) return false;
		Clip->Mesh = Assembly;
		if (Assembly->GetBoundingBox().GetSize().X > 20) Clip->AssetToTrackRotation.Yaw = 90;
		Clip->SeatOffsetsMeters = {FVector2D(0, 0)};
		if (!Save(Tie) || !Save(Clip)) return false;
		for (auto* V : {Visual, Procedural})
		{
			V->Sleeper = Tie;
			V->SleeperSpacingMeters = .625;
			V->Fasteners.Emplace(Clip);
		}
	}
	if (!Save(Rail) || !Save(Profile) || !Save(Visual) || !Save(Procedural)) return false;
	auto* World = FAutomationEditorCommonUtils::CreateNewMap();
	auto* Actor = World->SpawnActor<ARailwayTrackPreviewActor>();
	for (auto Preset : {ERailwayPreviewPreset::Straight100m, ERailwayPreviewPreset::Curve1km, ERailwayPreviewPreset::GradeAndCant})
		for (auto* Asset : {Visual, Procedural})
		{
			Actor->Preset = Preset;
			Actor->Visual = Asset;
			Actor->Regenerate();
			TestTrue(Actor->Status, Actor->Render->GetState() == ERailwayRenderState::Ready);
		}
	return !HasAnyErrors();
}
#endif
