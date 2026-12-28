// Test-only alternative game entry point for a disposable copy (Build 006.7). Never compile into a release.
// Copy it over Source/RailwaySDK/RailwaySDK.cpp and add "RailwayRendering", "RailwayTrack", "RailwayDefinitions" to that module.
//   -TrackProbe=<file>  waits until every track of the level is drawn, lists its parts, saves two pictures beside the file, exits
#include "RailwaySDK.h"
#include "Camera/CameraActor.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Containers/Ticker.h"
#include "Engine/DirectionalLight.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "Materials/Material.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "RenderUnreal/RailwayTrackActor.h"
#include "TrackUnreal/RailwayTrackConversion.h"
#include "UnrealClient.h"

namespace
{
struct FTrackProbe
{
	FString File, Text;
	double Time = 0;
	int32 Step = 0;
	TWeakObjectPtr<ACameraActor> Camera;
	TArray<FBox> Boxes;

	void Look(UWorld* World, const FBox& Box, double Back)
	{
		const FVector To = Box.GetCenter(), From = To + FVector(-Back, Back * .7, Back * .6);
		Camera->SetActorLocationAndRotation(From, (To - From).Rotation());
		if (auto* Player = World->GetFirstPlayerController()) Player->SetViewTarget(Camera.Get());
	}
	void Picture(const TCHAR* Name) const { FScreenshotRequest::RequestScreenshot(FPaths::GetPath(File) / Name, false, false); }
	bool Tick(float Delta)
	{
		UWorld* World = GEngine && GEngine->GameViewport ? GEngine->GameViewport->GetWorld() : nullptr;
		if (!World || !World->HasBegunPlay()) return true;
		Time += Delta;
		if (Step == 0)
		{
			Camera = World->SpawnActor<ACameraActor>();
			auto* Sun = World->SpawnActor<ADirectionalLight>(FVector::ZeroVector, FRotator(-45, 30, 0));
			Sun->SetMobility(EComponentMobility::Movable);
			Sun->GetLightComponent()->SetIntensity(6);
			Step = 1;
		}
		if (Step == 1)
		{
			// Track that is more than 2 km away from the player is not loaded.
			for (TActorIterator<ARailwayTrackActor> It(World); It; ++It)
				if (const auto* Track = It->Render->GetAlignment(); Track && Camera->GetActorLocation().IsZero())
				{
					Camera->SetActorLocation(It->GetActorTransform().TransformPosition(Railway::Track::Unreal::ToUnrealPosition(Track->EvaluatePosition(Railway::Track::FStation(0)).Value)));
					if (auto* Player = World->GetFirstPlayerController()) Player->SetViewTarget(Camera.Get());
				}
			int32 Tracks = 0, Ready = 0;
			for (TActorIterator<ARailwayTrackActor> It(World); It; ++It, ++Tracks) Ready += It->Render->GetState() == ERailwayRenderState::Ready && It->Render->GetActiveChunkCount() > 0;
			if ((!Tracks || Ready < Tracks) && Time < 60) return true;
			Text = FString::Printf(TEXT("shipping %d, tracks %d, ready %d, after %.1f s, editor module %d\n"), UE_BUILD_SHIPPING, Tracks, Ready, Time, FModuleManager::Get().IsModuleLoaded(TEXT("RailwayEditor")));
			for (TActorIterator<ARailwayTrackActor> It(World); It; ++It)
			{
				Text += FString::Printf(TEXT("track %s problem '%s' error '%s'\n"), *It->TrackId.ToString(), *It->GetProblem(), *It->Render->GetLastError());
				FBox Box(ForceInit);
				TMap<FString, int32> Parts;
				It->ForEachComponent<UStaticMeshComponent>(true, [&](const UStaticMeshComponent* C)
				{
					if (!C->GetStaticMesh() || !C->IsRegistered() || !C->IsVisible()) return;
					Box += C->Bounds.GetBox();
					const auto* Many = Cast<UInstancedStaticMeshComponent>(C);
					TArray<UMaterialInterface*> Materials;
					C->GetUsedMaterials(Materials);
					for (const auto* M : Materials)
					{
						const bool bUsable = M && (!Many || M->CheckMaterialUsage_Concurrent(MATUSAGE_InstancedStaticMeshes));
						Parts.FindOrAdd(FString::Printf(TEXT("%s %s%s"), Many ? TEXT("instances") : TEXT("meshes"), M ? *M->GetName() : TEXT("none"), bUsable ? TEXT("") : TEXT(" DEFAULT MATERIAL"))) += Many ? Many->GetInstanceCount() : 1;
					}
				});
				for (const auto& [Name, Count] : Parts) Text += FString::Printf(TEXT("  %6d %s\n"), Count, *Name);
				Boxes.Add(Box);
			}
			FBox All(ForceInit);
			for (const auto& Box : Boxes) All += Box;
			if (Boxes.Num()) Look(World, All, 1800);
			Step = 2;
			Time = 0;
		}
		else if (Step == 2 && Time > 6)
		{
			Picture(TEXT("tracks.png"));
			Step = 5;
			Time = 0;
		}
		else if (Step == 5 && Time > 1)
		{
			FBox All(ForceInit);
			for (const auto& Box : Boxes) All += Box;
			if (Boxes.Num()) Look(World, All, 600);
			Step = 3;
			Time = 0;
		}
		else if (Step == 3 && Time > 4)
		{
			Picture(TEXT("near.png"));
			Step = 4;
			Time = 0;
		}
		else if (Step == 4 && Time > 2) // the picture is taken with a later frame
		{
			FFileHelper::SaveStringToFile(Text, *File);
			FPlatformMisc::RequestExit(false);
			return false;
		}
		return true;
	}
};
}

class FTrackProbeModule : public FDefaultGameModuleImpl
{
	void StartupModule() override
	{
		static FTrackProbe Probe;
		if (FParse::Value(FCommandLine::Get(), TEXT("TrackProbe="), Probe.File)) FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateRaw(&Probe, &FTrackProbe::Tick));
	}
};
IMPLEMENT_PRIMARY_GAME_MODULE(FTrackProbeModule, RailwaySDK, "RailwaySDK");
