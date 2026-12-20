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
		// Synthetic dimensions only. Height is measured from the installed sleeper bottom.
		auto MakeBed = [](const TCHAR* Name, double Embed, double Left, double Right, double Drop)
		{
			auto* Bed = NewAsset<URailwayTrackbedDefinition>(Name);
			if (!Bed) return Bed;
			Bed->Datum = ERailwayTrackbedDatum::SleeperBottom;
			Bed->MaterialRegionNames = {TEXT("Top")};
			if (Drop > 0) Bed->MaterialRegionNames.Add(TEXT("Slope"));
			using EAnchor = ERailwayCrossSectionAnchor;
			auto Point = [Bed](double W, double Z, EAnchor Anchor, uint8 Region)
			{
				auto& Vertex = Bed->TopSurface.AddDefaulted_GetRef();
				Vertex.PositionMeters = FVector2D(W, Z);
				Vertex.Anchor = Anchor;
				Vertex.Edge = ERailwayProfileEdge::Hard;
				Vertex.MaterialRegion = Region;
			};
			if (Drop > 0) Point(-Left - 1.6 * Drop, Embed - Drop, EAnchor::Level, 1);
			Point(-Left, Embed, EAnchor::Track, 0);
			Point(Right, Embed, EAnchor::Track, Drop > 0 ? 1 : 0);
			if (Drop > 0) Point(Right + 1.6 * Drop, Embed - Drop, EAnchor::Level, 1);
			return Save(Bed) ? Bed : nullptr;
		};
		auto* Classic = MakeBed(TEXT("SYNTH_Ballast"), .075, 1.5, 1.5, .5);
		if (!Classic || !MakeBed(TEXT("SYNTH_Flat"), .035, 1.35, 1.35, .22)
			|| !MakeBed(TEXT("SYNTH_Slab"), 0, 1.3, 1.3, 0)
			|| !MakeBed(TEXT("SYNTH_Asymmetric"), .06, 1.25, 1.8, .45)) return false;
		for (auto* V : {Visual, Procedural})
		{
			V->Trackbed = Classic;
			V->Sleeper = Tie;
			V->SleeperSpacingMeters = .625;
			V->Fasteners.Emplace(Clip);
		}
	}
	auto* Bare = NewAsset<URailwayTrackVisualDefinition>(TEXT("SYNTH_NoBed"));
	if (!Bare) return false;
	Bare->RailProfile = Profile;
	Bare->Sleeper = Procedural->Sleeper;
	Bare->SleeperSpacingMeters = Procedural->SleeperSpacingMeters;
	Bare->Fasteners = Procedural->Fasteners;
	if (!Save(Bare)) return false;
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
