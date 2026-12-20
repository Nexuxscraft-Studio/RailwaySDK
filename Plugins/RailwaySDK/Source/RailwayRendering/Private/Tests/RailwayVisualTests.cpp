#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
#include "RailwayVisualCompiler.h"
#include "RenderGeometry/Placement.h"
#include "TrackUnreal/RailwayTrackConversion.h"
#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "RailwayVisualDefinitions.h"
#include "RenderUnreal/RailwayTrackPreviewActor.h"
#include "Engine/AssetManager.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Materials/Material.h"
#include "Misc/AutomationTest.h"
#include "Serialization/ObjectReader.h"
#include "Serialization/ObjectWriter.h"
#include "Tests/AutomationEditorCommon.h"

namespace RailwayVisualTests
{
template<class T>
T* Fixture(const TCHAR* Name)
{
	T* Asset = NewObject<T>();
	Asset->DefinitionId = FName(Name);
	Asset->DisplayName = FText::FromString(Name);
	Asset->Provenance.bSynthetic = true;
	return Asset;
}

static URailwayTrackVisualDefinition* MakeVisual()
{
	using namespace Railway::Rendering;
	auto* Rail = Fixture<URailwayRailProfileDefinition>(TEXT("SYNTH_RailA"));
	const auto Profile = SyntheticRailA();
	Rail->MaterialRegionNames = {TEXT("RunningBand"), TEXT("Steel")};
	for (size_t Index = 0; Index < Profile.Lods.size(); ++Index)
	{
		auto& Lod = Rail->Lods.AddDefaulted_GetRef();
		Lod.MaxDeviationMeters = Profile.LodMaxDeviation.at(Index);
		for (const auto& P : Profile.Lods[Index])
		{
			auto& V = Lod.Outline.AddDefaulted_GetRef();
			V.PositionMeters = FVector2D(P.U, P.V);
			V.Edge = static_cast<ERailwayProfileEdge>(P.Edge);
			V.MaterialRegion = P.Region;
		}
	}
	auto* Bed = Fixture<URailwayTrackbedDefinition>(TEXT("SYNTH_BedA"));
	Bed->MaterialRegionNames = {TEXT("Ballast"), TEXT("Shoulder")};
	Bed->Datum = ERailwayTrackbedDatum::SleeperBottom;
	const auto Section = SyntheticBedA();
	for (const auto& P : Section.TopSurface)
	{
		auto& V = Bed->TopSurface.AddDefaulted_GetRef();
		V.PositionMeters = FVector2D(P.W, P.Anchor == EAnchor::Track ? .075 : -.425);
		V.Anchor = static_cast<ERailwayCrossSectionAnchor>(P.Anchor);
		V.Edge = static_cast<ERailwayProfileEdge>(P.Edge);
		V.MaterialRegion = P.W < -1.5 || P.W >= 1.5 ? 1 : 0;
	}
	const TSoftObjectPtr<UStaticMesh> Cube(FSoftObjectPath(TEXT("/Engine/BasicShapes/Cube.Cube")));
	auto* Sleeper = Fixture<URailwaySleeperDefinition>(TEXT("SYNTH_SleeperA"));
	Sleeper->Meshes.Add(Cube);
	Sleeper->NominalLengthMeters = 2;
	Sleeper->NominalWidthMeters = .22;
	Sleeper->NominalHeightMeters = .15;
	auto* Clip = Fixture<URailwayFastenerDefinition>(TEXT("SYNTH_FastenerA"));
	Clip->Mesh = Cube;
	Clip->SeatOffsetsMeters.Emplace(.06, 0);
	auto* Visual = Fixture<URailwayTrackVisualDefinition>(TEXT("SYNTH_TrackVisualA"));
	Visual->RailProfile = Rail;
	Visual->Trackbed = Bed;
	Visual->Sleeper = Sleeper;
	Visual->Fasteners.Emplace(Clip);
	Visual->RailInclinationRadians = FMath::Atan(.025);
	Visual->SeatPadThicknessMeters = .005;
	Visual->SleeperSpacingMeters = .65;

	return Visual;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayBedTest, "Railway.Rendering.RR-UE-BED-01",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRailwayBedTest::RunTest(const FString&)
{
	auto* World = FAutomationEditorCommonUtils::CreateNewMap();
	auto* Actor = World->SpawnActor<ARailwayTrackPreviewActor>();
	auto* Visual = RailwayVisualTests::MakeVisual();
	Actor->Visual = Visual;
	auto Check = [&](bool bRails, bool bBed, bool bExpectBed)
	{
		Actor->bShowRails = bRails;
		Actor->bShowTrackbed = bBed;
		Actor->Regenerate();
		if (!TestTrue(Actor->Status, Actor->Render->GetState() == ERailwayRenderState::Ready)) return;
		TInlineComponentArray<UStaticMeshComponent*> Parts(Actor);
		int32 Count = 0;
		for (auto* Part : Parts)
		{
			if (Part->IsA<UInstancedStaticMeshComponent>()) continue;
			++Count;
			TestEqual(TEXT("Chunk visibility"), Part->IsVisible(), bRails || bExpectBed);
			TestEqual(TEXT("Bed regions follow two profile slots"), Part->GetNumMaterials() == 4, bExpectBed);
			TestTrue(TEXT("No collision"), Part->GetCollisionEnabled() == ECollisionEnabled::NoCollision);
		}
		TestTrue(TEXT("One combined mesh per chunk"), Count > 0 && Count == Actor->Render->GetChunks().Num());
	};
	Check(true, true, true);
	Check(false, true, true);
	Check(true, false, false);
	Check(false, false, false);
	Visual->Trackbed.Reset();
	Check(true, true, false);
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayInstanceTest, "Railway.Rendering.RR-UE-ISM-01",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRailwayInstanceTest::RunTest(const FString&)
{
	using namespace Railway::Rendering;
	auto* World = FAutomationEditorCommonUtils::CreateNewMap();
	auto* Actor = World->SpawnActor<ARailwayTrackPreviewActor>();
	auto* Visual = RailwayVisualTests::MakeVisual();
	auto* Sleeper = Visual->Sleeper.Get();
	auto* Clip = Visual->Fasteners[0].Get();
	auto* Source = Clip->Mesh.LoadSynchronous();
	if (!Source || Source->GetStaticMaterials().IsEmpty()) return false;
	auto* OverrideMaterial = UMaterial::GetDefaultMaterial(MD_Surface);
	Clip->MaterialOverrides.Add(Source->GetStaticMaterials()[0].MaterialSlotName, TSoftObjectPtr<UMaterialInterface>(OverrideMaterial));
	Visual->RailTileAlongMeters = 2.75;
	Visual->RailTileAcrossMeters = .375;
	Sleeper->AnchorOffsetMeters = FVector(.01, .02, .075);
	Sleeper->AssetToTrackRotation = FRotator(0, 90, 0);
	Actor->Visual = Visual;
	Actor->Preset = ERailwayPreviewPreset::Curve1km;
	FRenderReport Report;
	FRailwayResolvedVisualAssets Assets;
	const auto Snapshot = CompileTrackVisual(Visual, {1, .014, 1.05}, Report, Assets);
	if (!Snapshot) return false;
	TestEqual(TEXT("Rail longitudinal tile"), Snapshot->RailTileAlong, 2.75);
	TestEqual(TEXT("Rail transverse tile"), Snapshot->RailTileAcross, .375);
	for (bool bHierarchy : {false, true})
	{
		Actor->bUseHISM = bHierarchy;
		Actor->Regenerate();
		auto* Render = Actor->Render.Get();
		if (!TestTrue(Actor->Status, Render->GetState() == ERailwayRenderState::Ready)) return false;
		TInlineComponentArray<UInstancedStaticMeshComponent*> Parts(Actor);
		const auto Chunks = Render->GetChunks();
		TestEqual(TEXT("Two batches per chunk"), Parts.Num(), 2 * Chunks.Num());
		for (auto* Part : Parts)
		{
			TestEqual(TEXT("Hierarchy"), Part->IsA<UHierarchicalInstancedStaticMeshComponent>(), bHierarchy);
			const int32 Index = Render->FindChunkForComponent(Part);
			if (!Chunks.IsValidIndex(Index)) return false;
			std::vector<FRenderInstance> Items, Clips;
			if (PlaceSleepers(*Render->GetAlignment(), *Snapshot, Chunks[Index], Items, Report) != ERenderStatus::Ok) return false;
			const bool bSleeper = Part->ComponentHasTag(TEXT("RailwaySleeper"));
			TestTrue(TEXT("Independent material on shared cube"), Part->GetMaterial(0) ==
				(bSleeper ? Source->GetMaterial(0) : OverrideMaterial));
			if (!bSleeper && PlaceFasteners(*Snapshot, Items, Clips, Report) != ERenderStatus::Ok) return false;
			const auto& Reference = bSleeper ? Items : Clips;
			if (!TestEqual(TEXT("Count"), Part->GetInstanceCount(), int32(Reference.size()))) return false;
			for (int32 I = 0; I < Part->GetInstanceCount(); ++I)
			{
				FTransform Local;
				if (!Part->GetInstanceTransform(I, Local)) return false;
				const FTransform Route = Local * Part->GetRelativeTransform();
				const FVector Anchor = bSleeper ? Sleeper->AnchorOffsetMeters * 100. : FVector::ZeroVector;
				const FQuat Orientation = bSleeper ? Sleeper->AssetToTrackRotation.Quaternion() : FQuat::Identity;
				if (!TestTrue(TEXT("Anchor position"), Route.TransformPosition(Anchor).Equals(
						Railway::Track::Unreal::ToUnrealPosition(Reference[I].Position), 1.e-3)) ||
					!TestTrue(TEXT("Asset axes"), Route.GetRotation().Equals(
						Railway::Track::Unreal::ToUnrealRotation(Reference[I].Basis) * Orientation, 1.e-6))) return false;
			}
		}
	}
	Actor->bShowSleepers = false;
	Actor->Regenerate();
	TInlineComponentArray<UInstancedStaticMeshComponent*> Remaining(Actor);
	return TestEqual(TEXT("Fasteners only"), Remaining.Num(), Actor->Render->GetChunks().Num());
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayVisualTest, "Railway.Rendering.RR-UE-DEF-01",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRailwayVisualTest::RunTest(const FString&)
{
	using namespace Railway::Rendering;
	using namespace RailwayVisualTests;
	auto* World = FAutomationEditorCommonUtils::CreateNewMap();
	auto* Actor = World->SpawnActor<ARailwayTrackPreviewActor>();
	auto* Visual = RailwayVisualTests::MakeVisual();
	auto* Rail = Visual->RailProfile.Get();
	auto* Bed = Visual->Trackbed.Get();
	auto* Sleeper = Visual->Sleeper.Get();
	auto* Clip = Visual->Fasteners[0].Get();
	URailwayDefinition* Assets[] = {Rail, Sleeper, Clip, Bed, Visual};
	for (auto* Asset : Assets)
	{
		TArray<FText> Errors;
		const FPrimaryAssetId Id = Asset->GetPrimaryAssetId();
		TestTrue(TEXT("Stable ID"), Id.IsValid() && Id.PrimaryAssetName == Asset->DefinitionId);
		FPrimaryAssetTypeInfo Info;
		TestTrue(Id.ToString(), UAssetManager::Get().GetPrimaryAssetTypeInfo(Id.PrimaryAssetType, Info)
			&& Info.AssetBaseClassLoaded == Asset->GetClass());
		TArray<uint8> Bytes;
		FObjectWriter Writer(Asset, Bytes);
		auto* Copy = NewObject<URailwayDefinition>(GetTransientPackage(), Asset->GetClass());
		FObjectReader Reader(Copy, Bytes);
		TestTrue(TEXT("Archive round trip"), !Writer.IsError() && !Reader.IsError()
			&& Copy->GetPrimaryAssetId() == Id && Copy->Validate(Errors));
		for (const FText& Error : Errors) AddError(Error.ToString());
		for (TFieldIterator<FProperty> Field(Asset->GetClass()); Field; ++Field)
			if (Field->HasAnyPropertyFlags(CPF_Edit))
				TestTrue(Field->GetName(), Field->Identical_InContainer(Asset, Copy));
		Copy->DefinitionId = NAME_None;
		TestFalse(TEXT("Reject empty ID"), Copy->Validate(Errors));
	}
	FRenderReport Report;
	FRailwayResolvedVisualAssets Resolved;
	const auto Result = CompileTrackVisual(Visual, {1, .014, 1.05}, Report, Resolved);
	for (const auto& Issue : Report.Issues)
		if (Issue.Severity == ERenderIssueSeverity::Error) AddError(UTF8_TO_TCHAR(Issue.Field.c_str()));
	if (!TestTrue(TEXT("Complete snapshot"), Result && Result->Rail && Result->Trackbed &&
		Result->Sleepers && Result->Fasteners.size() == 1)) return false;
	const auto* Cube = Clip->Mesh.LoadSynchronous();
	if (!Cube || Cube->GetStaticMaterials().IsEmpty()) return false;
	const FName SlotName = Cube->GetStaticMaterials()[0].MaterialSlotName;
	auto* Material = UMaterial::GetDefaultMaterial(MD_Surface);
	Clip->MaterialOverrides.Add(SlotName, TSoftObjectPtr<UMaterialInterface>(Material));
	FRailwayResolvedVisualAssets Overrides;
	const auto Modified = CompileTrackVisual(Visual, {1, .014, 1.05}, Report, Overrides);
	if (!TestTrue(TEXT("Compile named fastener override"), Modified && Overrides.FastenerOverrides.Num() == 1)) return false;
	const auto* Slots = Overrides.FastenerOverrides.Find(Modified->Fasteners.front().Asset.AssetSlot);
	TestTrue(TEXT("Override resolves to slot zero"), Slots && Slots->Contains(0)
		&& Overrides.Materials.IsValidIndex((*Slots)[0]) && Overrides.Materials[(*Slots)[0]] == Material);
	Clip->MaterialOverrides.Add(TEXT("UnknownSlot"), TSoftObjectPtr<UMaterialInterface>(Material));
	TestFalse(TEXT("Reject unknown fastener slot"), bool(CompileTrackVisual(Visual, {1, .014, 1.05}, Report, Overrides)));
	Clip->MaterialOverrides.Reset();
	TestTrue(TEXT("Python gauge anchor"), FMath::Abs(Result->Rail->OriginLateral - .5246578112796781) < 1e-12);
	Actor->Visual = Visual;
	Actor->Regenerate();
	TestTrue(Actor->Status, Actor->Render->GetState() == ERailwayRenderState::Ready && Actor->Status.Contains(TEXT("compiled")));
	Actor->Preset = ERailwayPreviewPreset::GaugeVariants;
	Actor->Regenerate();
	TestTrue(TEXT("Inclined profile derives preview width"), Actor->Render->GetState() == ERailwayRenderState::Ready);
	Actor->CopyPresetToInline();
	TestEqual(TEXT("Copied LOD0 width"), Actor->Alignment.CantReferenceWidthMeters, 2 * Result->Rail->OriginLateral, 1.e-12);
	Actor->Alignment.CantReferenceWidthMeters = 1.065;
	Actor->Regenerate();
	TestTrue(TEXT("Width mismatch retains geometry"), Actor->Render->GetState() == ERailwayRenderState::Error &&
		Actor->Render->GetLastError().Contains(TEXT("RailWidthMismatch")) && !Actor->Render->GetChunks().IsEmpty());
	Visual->RailProfile.Reset();
	Actor->Regenerate();
	TestTrue(Actor->Status, Actor->Render->GetState() == ERailwayRenderState::Error && Actor->Status.Contains(TEXT("RailProfile")));
	Actor->Visual.Reset();
	Actor->Regenerate();
	TestTrue(TEXT("Legacy preview restored"), Actor->Render->GetState() == ERailwayRenderState::Ready);
	return true;
}
#endif
