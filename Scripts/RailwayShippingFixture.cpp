// Copy into RailwayRendering/Private ONLY in the isolated packaging test project.
// This Shipping executable runs the synthetic smoke check and exits automatically.
#if UE_BUILD_SHIPPING
#include "RailwayVisualCompiler.h"
#include "RenderUnreal/RailwayTrackPreviewActor.h"
#include "Engine/World.h"
#include "Camera/CameraActor.h"
#include "GameFramework/PlayerController.h"
#include "Components/StaticMeshComponent.h"
#include "RenderUnreal/RailwayRenderMeshBuilder.h"
#include "RenderUnreal/RailwayTrackRenderComponent.h"
#include "TrackCore/TrackAlignmentBuilder.h"
#include "Engine/StaticMesh.h"
#include "Materials/Material.h"
#include "MeshDescription.h"
#include "Misc/DelayedAutoRegister.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"

namespace RailwayShippingFixture
{
namespace R = Railway::Rendering;
namespace T = Railway::Track;

static bool CheckVisual(const T::FTrackAlignment& Alignment, bool Custom, FString& Evidence)
{
	const TCHAR* Path = Custom ? TEXT("/RailwaySDK/Examples/Track/Visuals/DA_SYNTH_TrackVisual_1000_CustomRail.DA_SYNTH_TrackVisual_1000_CustomRail")
		: TEXT("/RailwaySDK/Examples/Track/Visuals/DA_SYNTH_TrackVisual_1000_Ballast.DA_SYNTH_TrackVisual_1000_Ballast");
	Evidence += FString::Printf(TEXT("asset=%s\n"), Path);
	auto Fail = [&Evidence](const FString& Reason)
	{
		Evidence += TEXT("ERROR ") + Reason + TEXT("\n");
		return false;
	};
	const auto* Asset = LoadObject<URailwayTrackVisualDefinition>(nullptr, Path);
	if (!Asset || !Asset->Provenance.bSynthetic)
		return Fail(TEXT("Expected cooked synthetic track visual"));
	const auto Expected = Custom ? ERailwayRailGeometryMode::CustomStaticMesh : ERailwayRailGeometryMode::ProceduralProfile;
	if (Asset->RailGeometryMode != Expected)
		return Fail(TEXT("Wrong rail geometry mode"));
	if (Custom)
	{
		const auto* Rail = Asset->RailMesh.LoadSynchronous();
		if (!Rail || Rail->Compiled.Lods.IsEmpty() || Rail->CompiledFormatVersion != Rail->CurrentFormatVersion)
			return Fail(TEXT("Missing or unsupported cooked rail payload"));
		const auto& L = Rail->Compiled.Lods[0];
		const int32 N = L.Positions.Num();
		Evidence += FString::Printf(TEXT("format=%d converter=%d hash=%s sourceVertices=%d indices=%d sections=%d slots=%d slices=%d segmentLength=%.9g\n"),
			Rail->CompiledFormatVersion, Rail->ConverterVersion, *Rail->CompiledDataHash, N, L.Indices.Num(),
			L.Sections.Num(), Rail->Compiled.MaterialSlotNames.Num(), Rail->Compiled.SourceSlices.Num(), Rail->Compiled.SegmentLength);
		if (!N || L.Normals.Num() != N || L.TangentsAndSigns.Num() != N || L.SeamFlags.Num() != N ||
			L.UV0.Num() != N || (!L.UV1.IsEmpty() && L.UV1.Num() != N) || (!L.UV2.IsEmpty() && L.UV2.Num() != N) ||
			(!L.Colors.IsEmpty() && L.Colors.Num() != N) || L.Indices.IsEmpty() || L.Indices.Num() % 3 ||
			L.Sections.IsEmpty() || Rail->CompiledDataHash.IsEmpty() || Rail->Compiled.SourceSlices.Num() < 2)
			return Fail(TEXT("Incomplete cooked source arrays"));
	}

	R::FRenderReport Report;
	auto Diagnose = [&Report, &Evidence]()
	{
		for (const auto& Issue : Report.Issues)
			Evidence += FString::Printf(TEXT("issue=%d field=%s station=%g value=%g limit=%g\n"),
				int32(Issue.Code), UTF8_TO_TCHAR(Issue.Field.c_str()), Issue.Station, Issue.Value, Issue.Limit);
	};
	FRailwayResolvedVisualAssets Assets;
	const auto Snapshot = CompileTrackVisual(Asset, {1., .014, 1.05}, Report, Assets);
	if (!Snapshot || Report.HasErrors() || Snapshot->RailMesh.has_value() != Custom || Snapshot->Rail.has_value() == Custom)
	{
		Diagnose();
		return Fail(TEXT("CompileTrackVisual"));
	}
	auto Visual = *Snapshot;
	Visual.Settings.PositionScale = 100;
	std::vector<R::FChunkRange> Ranges;
	if (R::PartitionVisualAlignment(Alignment, Visual, Ranges, Report) != R::ERenderStatus::Ok || Ranges.size() < 2)
	{
		Diagnose();
		return Fail(TEXT("PartitionVisualAlignment"));
	}
	for (const auto& Range : Ranges)
	{
		R::FRenderMeshBuffers Buffers;
		R::FSamplingStats Stats;
		if (R::BuildChunkMesh(Alignment, Visual, {&Range, 0, true, false}, Buffers, Stats, Report) != R::ERenderStatus::Ok ||
			Report.HasErrors() || !Buffers.VertexCount() || Buffers.Indices.empty())
		{
			Diagnose();
			return Fail(TEXT("BuildChunkMesh"));
		}
		FMeshDescription Description;
		TArray<FText> Errors;
		if (!R::Unreal::ToMeshDescription(Buffers, Description, Errors))
			return Fail(Errors.IsEmpty() ? FString(TEXT("ToMeshDescription")) : Errors[0].ToString());
		const FMeshDescription* Lods[] = {&Description};
		int32 Slots = 1;
		for (const auto& Section : Buffers.Sections)
			Slots = FMath::Max(Slots, int32(Section.MaterialSlot) + 1);
		TArray<UMaterialInterface*> Materials;
		Materials.Init(UMaterial::GetDefaultMaterial(MD_Surface), Slots);
		for (int32 I = 0; I < Slots && Assets.Materials.IsValidIndex(I); ++I)
			if (Assets.Materials[I]) Materials[I] = Assets.Materials[I].Get();
		auto* Mesh = R::Unreal::BuildTransientStaticMesh(GetTransientPackage(), Lods, Materials, FRailwayPreviewSampling{}, Errors);
		if (!Mesh || !Mesh->GetRenderData() || Mesh->GetNumLODs() < 1)
			return Fail(Errors.IsEmpty() ? FString(TEXT("BuildTransientStaticMesh")) : Errors[0].ToString());
		Evidence += FString::Printf(TEXT("chunk=%d start=%.9g end=%.9g vertices=%d triangles=%d transientLODs=%d radiusCm=%g\n"),
			Range.Index, Range.S0.Value, Range.S1.Value, int32(Buffers.VertexCount()), Description.Triangles().Num(),
			Mesh->GetNumLODs(), double(Mesh->GetBounds().SphereRadius));
	}
	Diagnose();
	Evidence += TEXT("generated=OK\n");
	return true;
}

static void Run()
{
	if (IsRunningCommandlet()) return;
	const FString File = FPaths::ProjectSavedDir() / TEXT("RailwayShippingFixture.txt");
	IFileManager::Get().MakeDirectory(*FPaths::ProjectSavedDir(), true);
	FString Evidence = TEXT("RailwaySDK Shipping SYNTH 1000mm 250m\n");
	auto Save = [&]() { return FFileHelper::SaveStringToFile(Evidence, *File, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM); };
	Save();
	T::FTrackAlignmentDesc Desc;
	Desc.Id = "SYNTH-Shipping";
	Desc.GaugeParams = {1., 1.05, .014};
	Desc.Horizontal = {{{1,1}, T::EHorizontalElementType::Straight, 250, 0, 0, {}, 0}};
	Desc.Profile = {{0,0,0},{250,0,0}};
	Desc.Cant = {{0,0},{250,0}};
	T::FTrackBuildReport Report;
	const auto Alignment = T::FTrackAlignmentBuilder::Build(Desc, {}, Report);
	if (!Alignment) Evidence += TEXT("ERROR synthetic alignment\n");
	const bool Procedural = Alignment && CheckVisual(*Alignment, false, Evidence);
	Save();
	const bool Custom = Alignment && CheckVisual(*Alignment, true, Evidence);
	Evidence += Procedural && Custom ? TEXT("PASS\n") : TEXT("FAIL\n");
	const bool Saved = Save();
	if (!Saved || !Procedural || !Custom)
	{
		FPlatformMisc::RequestExitWithStatus(false, 1, TEXT("RailwayShippingFixture"));
		return;
	}
	FWorldDelegates::OnWorldPostActorTick.AddLambda([File, Evidence](UWorld* World, ELevelTick, float) mutable
	{
		if (!World->IsGameWorld() || !World->HasBegunPlay() || !World->GetFirstPlayerController()) return;
		static TWeakObjectPtr<ARailwayTrackPreviewActor> Preview;
		static int32 Stage = 0;
		static double Started = FPlatformTime::Seconds();
		if (Stage == 0)
		{
			Preview = World->SpawnActor<ARailwayTrackPreviewActor>();
			Preview->bStreaming = Preview->bAsyncGeneration = Preview->bUseViewStation = true;
			Preview->Preset = ERailwayPreviewPreset::Straight10km;
			Preview->LoadDistanceMeters = 110;
			Preview->UnloadDistanceMeters = 190;
			Preview->Visual = TSoftObjectPtr<URailwayTrackVisualDefinition>(FSoftObjectPath(
				TEXT("/RailwaySDK/Examples/Track/Visuals/DA_SYNTH_TrackVisual_1000_Ballast.DA_SYNTH_TrackVisual_1000_Ballast")));
			Preview->Regenerate();
			auto* Camera = World->SpawnActor<ACameraActor>();
			Camera->SetActorLocationAndRotation(FVector(1000,0,350), FRotator(-10,0,0));
			World->GetFirstPlayerController()->SetViewTarget(Camera);
			Stage = 1;
			return;
		}
		if (Stage != 1) return;
		bool Ready = false;
		if (Preview.IsValid() && Preview->Render->GetState() == ERailwayRenderState::Ready && Preview->Render->IsChunkActive(0))
		{
			TInlineComponentArray<UStaticMeshComponent*> Parts(Preview.Get());
			for (auto* Part : Parts)
				if (Part->GetStaticMesh() && Part->GetStaticMesh()->GetNumLODs() == 3 &&
					(FParse::Param(FCommandLine::Get(), TEXT("NullRHI")) || Part->GetLastRenderTimeOnScreen() > 0))
					Ready = true;
		}
		if (!Ready && FPlatformTime::Seconds() - Started < 45) return;
		Stage = 2;
		Evidence += Ready ? TEXT("streaming=OK\n") : TEXT("streaming=TIMEOUT\n");
		const bool Wrote = FFileHelper::SaveStringToFile(Evidence, *File, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
		FPlatformMisc::RequestExitWithStatus(false, Wrote && Ready ? 0 : 2, TEXT("RailwayShippingFixture"));
	});
}

static FDelayedAutoRegisterHelper Startup(EDelayedRegisterRunPhase::EndOfEngineInit, &Run);
}
#endif
