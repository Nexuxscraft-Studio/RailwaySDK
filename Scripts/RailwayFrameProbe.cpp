// Editor-only fixture. Copy to RailwayRendering/Private/Tests in a disposable build.
#if WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS
#include "RenderUnreal/RailwayTrackPreviewActor.h"
#include "RailwayVisualDefinitions.h"
#include "Engine/World.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Materials/MaterialInterface.h"
#include "Tests/AutomationEditorCommon.h"
#include "Misc/AutomationTest.h"
#include "DynamicRHI.h"
#include "RHIStats.h"

class FRailwayFrameProbe : public IAutomationLatentCommand
{
public:
	TStrongObjectPtr<ARailwayTrackPreviewActor> Actor;
	TStrongObjectPtr<USceneCaptureComponent2D> Camera;
	TStrongObjectPtr<UDirectionalLightComponent> Sun;
	int32 Frame = 0;
	double Time = 0, Calls = 0, Primitives = 0;
	bool Update() override
	{
		const int32 Phase = Frame / 90, Tick = Frame % 90;
		if (Tick == 0)
		{
			if (Phase >= 3)
			{
				Actor->bShowFasteners = Actor->bShowSleepers = false;
				const double Distance[] = {12000., 45000., 350000.};
				Camera->SetWorldLocationAndRotation(FVector(5000,0,Distance[Phase%3]),FRotator(-90,0,0));
				Actor->DebugForcedLod = Phase < 6 ? -1 : Phase-6;
			}
			else Actor->DebugForcedLod = Phase == 2 ? 2 : 0;
			Actor->Regenerate();
			if (Phase == 0)
			{
				TInlineComponentArray<UStaticMeshComponent*> Parts(Actor.Get());
				for (auto* Part : Parts)
				{
					if (Part->ComponentHasTag(TEXT("RailwayFastener"))) { Part->EmptyOverrideMaterials(); continue; }
					const bool Tie = Part->ComponentHasTag(TEXT("RailwaySleeper"));
					for (int32 I=0; I<Part->GetNumMaterials(); ++I)
					{
						const TCHAR* Name = Tie ? TEXT("Timber") : I==0 ? TEXT("Crown") : I<4 ? TEXT("Steel") : TEXT("Ballast");
						const FString Path=FString::Printf(TEXT("/RailwaySDK/Examples/Track/Materials/MI_SYNTH_%s.MI_SYNTH_%s"),Name,Name);
						Part->SetMaterial(I,LoadObject<UMaterialInterface>(nullptr,*Path));
					}
				}
			}
			Time=Calls=Primitives=0;
		}
		Camera->CaptureScene();
		if (Tick >= 30)
		{
			Time += FPlatformTime::ToMilliseconds64(RHIGetGPUFrameCycles());
			Calls += GNumDrawCallsRHI[0];
			Primitives += GNumPrimitivesDrawnRHI[0];
		}
		if (Tick == 89)
			UE_LOG(LogTemp,Display,TEXT("RR47 probe phase=%d GPUms=%.5f drawCalls=%.2f primitives=%.2f"),Phase,Time/60.,Calls/60.,Primitives/60.);
		if (++Frame < 810) return false;
		Camera->DestroyComponent();
		Sun->DestroyComponent();
		Actor->Destroy();
		return true;
	}
};
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayProbeTest,"RailwayProbe.Frames",EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRailwayProbeTest::RunTest(const FString&)
{
	auto* World=FAutomationEditorCommonUtils::CreateNewMap();
	auto* A=World->SpawnActor<ARailwayTrackPreviewActor>();
	A->Preset=ERailwayPreviewPreset::GaugeVariants;
	A->GaugeVariant=ERailwaySyntheticGauge::Metre;
	A->bDrawDebugGeometry=false;
	A->Visual=LoadObject<URailwayTrackVisualDefinition>(nullptr,TEXT("/RailwaySDK/Examples/Track/Visuals/DA_SYNTH_TrackVisual_1000_Ballast.DA_SYNTH_TrackVisual_1000_Ballast"));
	if (!A->Visual.IsValid()) return false;
	auto* Camera=NewObject<USceneCaptureComponent2D>(A);
	Camera->bCaptureEveryFrame=false;
	Camera->bCaptureOnMovement=false;
	Camera->CaptureSource=SCS_FinalColorLDR;
	auto* Target=NewObject<UTextureRenderTarget2D>(Camera);
	Target->InitCustomFormat(1600,900,PF_B8G8R8A8,false);
	Target->UpdateResourceImmediate(true);
	Camera->TextureTarget=Target;
	Camera->RegisterComponentWithWorld(World);
	Camera->SetWorldLocationAndRotation(FVector(1125,210,245),FVector(375,-210,-245).Rotation());
	auto* Sun=NewObject<UDirectionalLightComponent>(A);
	Sun->SetMobility(EComponentMobility::Movable);
	Sun->SetWorldRotation(FRotator(-50,-65,0));
	Sun->SetIntensity(8.f);
	Sun->SetCastShadows(false);
	Sun->RegisterComponentWithWorld(World);
	auto Probe=MakeShared<FRailwayFrameProbe>();
	Probe->Actor.Reset(A);
	Probe->Camera.Reset(Camera);
	Probe->Sun.Reset(Sun);
	FAutomationTestFramework::Get().EnqueueLatentCommand(Probe);
	return true;
}
#endif
