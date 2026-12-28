#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
#include "AssetCompilingManager.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "HAL/FileManager.h"
#include "ImageUtils.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "RailwayTrackFixtures.h"
#include "RenderingThread.h"
#include "ShaderCompiler.h"
#include "Misc/App.h"
#include "TrackUnreal/RailwayTrackConversion.h"

using namespace RailwayTrackFixtures;

// Synthetic route for the eye: every construction of the examples with gradient, arc and cant, and joints whose lengths do not fit the
// sleeper spacing. Needs a renderer; the pictures are in Saved/RailwayConstructions.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayConstructionPicturesTest, "RailwayGPU.Constructions.Pictures", TestFlags)
bool FRailwayConstructionPicturesTest::RunTest(const FString&)
{
	if (!FApp::CanEverRender())
	{
		AddInfo(TEXT("NOT RUN: needs a renderer"));
		return true;
	}
	const auto Load = [this](const TCHAR* Name)
	{
		auto* Visual = LoadObject<URailwayTrackVisualDefinition>(nullptr, *FString::Printf(TEXT("/RailwaySDK/Examples/Track/Visuals/DA_SYNTH_TrackVisual_%s.DA_SYNTH_TrackVisual_%s"), Name, Name));
		TestNotNull(Name, Visual);
		return Visual;
	};
	auto* Steel = Load(TEXT("1000_Steel"));
	auto* Timber = Load(TEXT("1000_Timber"));
	auto* Solid = Load(TEXT("1435_Slab_Solid"));
	if (!Steel || !Timber || !Solid) return false;
	auto* Slab = DuplicateObject(Solid, GetTransientPackage());
	Slab->NominalGaugeMeters = 1;

	auto* World = FAutomationEditorCommonUtils::CreateNewMap();
	auto* Asset = NewObject<URailwayTrackGeometryDefinition>();
	const auto Change = [](FRailwayStoredTrack& Track, double Station, URailwayTrackVisualDefinition* Visual, double Blend = 0)
	{
		auto& C = Track.VisualChanges.AddDefaulted_GetRef();
		C.StationMeters = Station;
		C.Visual = Visual;
		C.BlendMeters = Blend;
	};
	{
		auto& Main = AddTrack(*Asset, TEXT("Main"), 0, 100, Steel);
		auto& Arc = Main.Data.HorizontalElements.AddDefaulted_GetRef();
		Arc.ElementId = FGuid::NewGuid();
		Arc.Type = ERailwayHorizontalElementType::Arc;
		Arc.LengthMeters = 120;
		Arc.StartCurvaturePerMeter = Arc.EndCurvaturePerMeter = 1 / 200.;
		Main.Data.ProfilePoints[1].StationMeters = 220;
		Main.Data.ProfilePoints[1].ElevationMeters = 220 * .05;
		Main.Data.CantPoints.SetNum(4);
		for (int32 I = 1; I < 4; ++I)
		{
			Main.Data.CantPoints[I].StationMeters = I == 1 ? 80 : I == 2 ? 110 : 220;
			Main.Data.CantPoints[I].CantMeters = I == 1 ? 0 : .1;
		}
		Change(Main, 40, Timber, 8);
		Change(Main, 70, Slab);
		Change(Main, 100, nullptr);
		Change(Main, 115, Timber);
		Change(Main, 150, Steel, 6);
	}
	// Two tracks that meet at -40 end to end, and a third that starts at the start of the second.
	AddTrack(*Asset, TEXT("A"), -80.14, -40, Timber);
	AddTrack(*Asset, TEXT("B"), -10.3, -40, Timber);
	AddTrack(*Asset, TEXT("C"), -10.3, -4, Steel);
	Connect(*Asset, TEXT("A"), EEnd::End, TEXT("B"), EEnd::End);
	Connect(*Asset, TEXT("B"), EEnd::Start, TEXT("C"), EEnd::Start);
	for (const TCHAR* Id : {TEXT("Main"), TEXT("A"), TEXT("B"), TEXT("C")})
	{
		auto* Actor = Show(*World, *Asset, Id);
		TestTrue(FString(Id) + TEXT(": ") + Actor->GetProblem(), Actor->GetProblem().IsEmpty() && Actor->Render->GetActiveChunkCount() > 0);
	}
	const auto Track = [&](FName Id)
	{
		FString Error;
		return URailwayTrackGeometryDefinition::BuildTrack(Asset->FindTrack(Id)->Data, Error);
	};

	auto* Camera = NewObject<USceneCaptureComponent2D>(GetTransientPackage());
	Camera->bCaptureEveryFrame = Camera->bCaptureOnMovement = false;
	Camera->CaptureSource = SCS_FinalColorLDR;
	Camera->ShowFlags.SetEyeAdaptation(false);
	Camera->ShowFlags.SetFog(false);
	auto* Target = NewObject<UTextureRenderTarget2D>(Camera);
	Target->ClearColor = FLinearColor(.25f, .35f, .45f);
	Target->InitCustomFormat(1600, 900, PF_B8G8R8A8, false);
	Target->UpdateResourceImmediate(true);
	Camera->TextureTarget = Target;
	Camera->RegisterComponentWithWorld(World);
	for (const FRotator Direction : {FRotator(-45, -60, 0), FRotator(-20, 130, 0), FRotator(50, 40, 0)})
	{
		auto* Light = NewObject<UDirectionalLightComponent>(GetTransientPackage());
		Light->SetMobility(EComponentMobility::Movable);
		Light->SetWorldRotation(Direction);
		Light->SetIntensity(Direction.Pitch == -45 ? 6.f : 2.f);
		Light->SetCastShadows(Direction.Pitch == -45);
		Light->RegisterComponentWithWorld(World);
	}
	FAssetCompilingManager::Get().FinishAllCompilation();
	const FString Folder = FPaths::ProjectSavedDir() / TEXT("RailwayConstructions");
	IFileManager::Get().MakeDirectory(*Folder, true);

	/** Looks from Back metres behind, Side metres right and Up metres above the track at Station to that place. */
	const auto Picture = [&](const TCHAR* Name, FName Id, double Station, double Back, double Side, double Up, int32 Lod = 0)
	{
		using namespace Railway::Track;
		const auto Built = Track(Id);
		if (!TestTrue(Name, Built != nullptr)) return;
		const auto Frame = Built->EvaluateTrackFrame(FStation(Station)).Value;
		const FVector At = Unreal::ToUnrealPosition(Frame.Origin) - FVector(0, 0, 40);
		const FVector Eye = At - Unreal::ToUnrealDirection(Frame.Basis.T) * Back * 100 + Unreal::ToUnrealDirection(Frame.Basis.R) * Side * 100 + FVector(0, 0, Up * 100);
		Camera->SetWorldLocationAndRotation(Eye, (At - Eye).Rotation());
		for (TObjectIterator<UStaticMeshComponent> It; It; ++It)
			if (It->GetWorld() == World && It->GetOwner() && It->GetOwner()->IsA<ARailwayTrackActor>() && !It->IsA<UInstancedStaticMeshComponent>()) It->SetForcedLodModel(Lod);
		for (int32 I = 0; I < 4; ++I)
		{
			World->SendAllEndOfFrameUpdates();
			Camera->CaptureScene();
			FlushRenderingCommands();
			FAssetCompilingManager::Get().FinishAllCompilation(); // drawing asks for shaders
			if (GShaderCompilingManager) GShaderCompilingManager->FinishAllCompilation();
			FAssetCompilingManager::Get().ProcessAsyncTasks();
		}
		TArray<FColor> Pixels;
		if (!TestTrue(Name, Target->GameThread_GetRenderTargetResource()->ReadPixels(Pixels) && Pixels.Num() == 1600 * 900)) return;
		TSet<uint32> Colors;
		for (auto& P : Pixels)
		{
			P.A = 255;
			Colors.Add(P.DWColor());
		}
		TestTrue(FString(Name) + TEXT(" shows something"), Colors.Num() > 200);
		TArray64<uint8> Png;
		FImageUtils::PNGCompressImageArray(1600, 900, Pixels, Png);
		TestTrue(Name, FFileHelper::SaveArrayToFile(Png, *(Folder / FString(Name) + TEXT(".png"))));
	};
	Picture(TEXT("01_blend"), TEXT("Main"), 40, 14, 7, 6);
	Picture(TEXT("02_blend_low"), TEXT("Main"), 40, 6, 5, .7);
	Picture(TEXT("03_ballast_slab"), TEXT("Main"), 70, 5, 5, 2.5);
	Picture(TEXT("04_ballast_seen_from_slab"), TEXT("Main"), 70, -5, 5, 2.5);
	Camera->ShowFlags.SetDynamicShadows(false); // a dark place that stays would be a gap
	Picture(TEXT("04_ballast_seen_from_slab_no_shadow"), TEXT("Main"), 70, -5, 5, 2.5);
	Camera->ShowFlags.SetDynamicShadows(true);
	Picture(TEXT("05_slab_end"), TEXT("Main"), 100, -5, 4, 1);
	Picture(TEXT("06_slab_below"), TEXT("Main"), 97, -4, 4, -2);
	Picture(TEXT("07_ballast_starts_on_cant"), TEXT("Main"), 115, 6, -4, 2);
	Picture(TEXT("08_blend_on_arc_and_cant"), TEXT("Main"), 150, 14, -7, 5);
	Picture(TEXT("09_blend_on_arc_far_lod"), TEXT("Main"), 150, 14, -7, 5, 3);
	Picture(TEXT("10_free_start"), TEXT("Main"), 0, 5, 4, 1.5);
	Picture(TEXT("11_joint_end_to_end"), TEXT("A"), 40.14, 7, 3, 4);
	Picture(TEXT("12_joint_start_to_start_other_construction"), TEXT("C"), 0, -7, 3, 4);
	Picture(TEXT("13_overview"), TEXT("Main"), 90, 90, 45, 45);
	return true;
}
#endif
