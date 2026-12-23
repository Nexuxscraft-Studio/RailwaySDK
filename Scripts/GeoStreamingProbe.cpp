// Test-only alternative game entry point for a disposable copy (Build 005.8). Never compile into a release.
// Moves the native World Partition streaming source of the player along a line and back like a train and
// records loaded terrain proxies, collision, streaming latency and frame times.
//   -GeoStreamSpeed=50 (m/s) -GeoStreamLength=3000 (m) -GeoStreamAmplitude=300 -GeoStreamWave=900 -GeoStreamShots
//   -GeoStreamStartX=0 -GeoStreamStartY=0 (route position of the start, m)
//   -GeoStreamAway=5000 (m) moves the source away at the turn until all terrain is unloaded; for areas inside one loading range
//   -GeoStreamNoTrack removes the track first, to compare frame times
// The path is y = StartY + Amplitude * sin(x / Wave) at route X = StartX + x in the frame of the first registered RailwayRouteAnchor.
// The first track preview actor in the map is watched as well: it must keep its transform and its meshes while terrain
// streams. With -GeoStreamExpectTrack the run fails when the map has no track or the track has no meshes.
#include "RailwaySDK.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/SkyAtmosphereComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Algo/Count.h"
#include "Containers/Ticker.h"
#include "Engine/DirectionalLight.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/Pawn.h"
#include "GeoUnreal/RailwayGeoSubsystem.h"
#include "GeoUnreal/RailwayRouteAnchor.h"
#include "HAL/PlatformMemory.h"
#include "Landscape.h"
#include "LandscapeComponent.h"
#include "LandscapeStreamingProxy.h"
#include "Engine/Texture2D.h"
#include "RenderingThread.h"
#include "RHICommandList.h"
#include "TextureResource.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "RailwayDefinitions.h"
#include "UnrealClient.h"
#include "WorldPartition/WorldPartition.h"
#include "WorldPartition/WorldPartitionSubsystem.h"

namespace
{
struct FStreamingProbe
{
    enum class EPhase { Find, Settle, Out, Turn, Back, Finish, Seams, Normals } Phase = EPhase::Find;
    FName RouteId;
    double Speed = 50, Length = 3000, Amplitude = 300, Wave = 900, StartX = 0, StartY = 0, Away = 0;
    bool bShots = false, bSeams = false, bNormals = false;
    double X = 0, PhaseTime = 0, Total = 0, PendingSince = -1, LastTime = 0;
    TArray<double> Latencies, Frames;
    FString SlowFrames;
    TMap<int32, double> Heights;
    TSet<FString> Seen;
    TSet<FString> Now;
    int32 MinLoaded = MAX_int32, MaxLoaded = 0, Loads = 0, Unloads = 0, Misses = 0, Traces = 0, Repeats = 0, Different = 0, AnchorMisses = 0;
    int32 ProxyWarnings = 0, NextShot = 0;
    uint64 MaxMemory = 0;
    int32 TrackMeshes = -1, TrackChanges = 0;
    FTransform TrackTransform;
    FVector Reference = FVector::ZeroVector;

    double Y(double AtX) const { return StartY + Amplitude * FMath::Sin(AtX / Wave); }

    static double Percentile(TArray<double> V, double P)
    {
        if (V.IsEmpty()) return 0;
        V.Sort();
        return V[FMath::Clamp(int32(P * (V.Num() - 1)), 0, V.Num() - 1)];
    }

    bool Trace(UWorld& World, const URailwayGeoSubsystem& Registry, double AtX, double& OutZ) const
    {
        const auto Top = Registry.RouteToWorldCm(RouteId, {StartX + AtX, Y(AtX), 1500}), Bottom = Registry.RouteToWorldCm(RouteId, {StartX + AtX, Y(AtX), -1500});
        FHitResult Hit;
        if (!Top || !Bottom || !World.LineTraceSingleByChannel(Hit, *Top, *Bottom, ECC_Visibility) || !Cast<ALandscapeProxy>(Hit.GetActor())) return false;
        OutZ = Registry.WorldCmToRoute(RouteId, Hit.ImpactPoint)->Z;
        return true;
    }

    void Count(UWorld& World)
    {
        TSet<FString> Loaded;
        for (TActorIterator<ALandscapeStreamingProxy> It(&World); It; ++It) Loaded.Add(It->GetName() + It->GetLevel()->GetPathName());
        for (const FString& Name : Loaded) if (!Now.Contains(Name)) ++Loads;
        for (const FString& Name : Now) if (!Loaded.Contains(Name)) ++Unloads;
        Seen.Append(Loaded);
        Now = MoveTemp(Loaded);
        MinLoaded = FMath::Min(MinLoaded, Now.Num());
        MaxLoaded = FMath::Max(MaxLoaded, Now.Num());
    }

    void WatchTrack(UWorld& World)
    {
        for (TActorIterator<AActor> It(&World); It; ++It)
        {
            if (It->GetClass()->GetName() != TEXT("RailwayTrackPreviewActor")) continue;
            TInlineComponentArray<UStaticMeshComponent*> Parts(*It);
            const int32 Meshes = Algo::CountIf(Parts, [](const UStaticMeshComponent* Part) { return Part->GetStaticMesh() && Part->IsRegistered(); });
            if (TrackMeshes < 0) { TrackMeshes = Meshes; TrackTransform = It->GetActorTransform(); }
            else TrackChanges += Meshes != TrackMeshes || !TrackTransform.Equals(It->GetActorTransform(), 0.0);
            return;
        }
        TrackChanges += TrackMeshes >= 0;
    }

    void Place(UWorld& World, const URailwayGeoSubsystem& Registry, double GroundZ, double Direction)
    {
        APlayerController* Player = World.GetFirstPlayerController();
        if (!Player) return;
        const FVector Here = *Registry.RouteToWorldCm(RouteId, {StartX + X, Y(X), GroundZ + (bShots ? 60 : 5)});
        const double Ahead = X + 100 * Direction;
        const FVector There = *Registry.RouteToWorldCm(RouteId, {StartX + Ahead, Y(Ahead), GroundZ + (bShots ? 45 : 5)});
        const FRotator Look = (There - Here).Rotation();
        if (APawn* Pawn = Player->GetPawn()) Pawn->SetActorLocationAndRotation(Here, Look, false, nullptr, ETeleportType::TeleportPhysics);
        Player->SetControlRotation(Look);
    }

    /** Normals and heights that the GPU uses for vertices shared by two Landscapes, read back from mip 0. */
    static FString GpuBorders(UWorld& World)
    {
        struct FEntry { FGuid Landscape; FColor Texel; };
        TMap<FInt64Vector2, TArray<FEntry>> Vertices;
        int32 Components = 0, NotResident = 0;
        for (TActorIterator<ALandscapeProxy> It(&World); It; ++It)
        for (ULandscapeComponent* C : It->LandscapeComponents)
        {
            UTexture2D* Texture = C ? C->GetHeightmap(false) : nullptr;
            FTextureResource* Resource = Texture ? Texture->GetResource() : nullptr;
            if (!Resource || Resource->GetSizeX() != uint32(Texture->GetSizeX())) { ++NotResident; continue; }
            ++Components;
            const int32 W = Texture->GetSizeX(), H = Texture->GetSizeY(), N = C->ComponentSizeQuads;
            TArray<FColor> Texels;
            ENQUEUE_RENDER_COMMAND(GeoReadHeightmap)([Resource, W, H, &Texels](FRHICommandListImmediate& RHICmdList)
            {
                RHICmdList.ReadSurfaceData(Resource->TextureRHI, FIntRect(0, 0, W, H), Texels, FReadSurfaceDataFlags(RCM_UNorm));
            });
            FlushRenderingCommands();
            if (Texels.Num() != W * H) { ++NotResident; continue; }
            const int32 X0 = FMath::RoundToInt32(C->HeightmapScaleBias.Z * W), Y0 = FMath::RoundToInt32(C->HeightmapScaleBias.W * H);
            for (int32 J = 0; J <= N; ++J)
            for (int32 I = 0; I <= N; ++I)
            {
                // Edges without corners, one section per component.
                if ((I == 0 || I == N) == (J == 0 || J == N)) continue;
                const FVector P = C->GetComponentTransform().TransformPosition(FVector(I, J, 0));
                Vertices.FindOrAdd(FInt64Vector2(FMath::RoundToInt64(P.X), FMath::RoundToInt64(P.Y))).Add({It->GetLandscapeGuid(), Texels[(Y0 + J) * W + X0 + I]});
            }
        }
        int32 Shared = 0, Different = 0, Heights = 0;
        double Max = 0, Sum = 0;
        auto Normal = [](FColor C) { const FVector2D N(C.B / 127.5 - 1, C.A / 127.5 - 1); return FVector(N.X, N.Y, FMath::Sqrt(FMath::Max(0.0, 1 - N.SizeSquared()))); };
        for (const auto& Pair : Vertices)
        {
            if (Pair.Value.Num() != 2 || Pair.Value[0].Landscape == Pair.Value[1].Landscape) continue;
            const FColor A = Pair.Value[0].Texel, B = Pair.Value[1].Texel;
            const double Angle = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(Normal(A).GetSafeNormal() | Normal(B).GetSafeNormal(), -1.0, 1.0)));
            ++Shared;
            Different += A.B != B.B || A.A != B.A;
            Heights += A.R != B.R || A.G != B.G;
            Max = FMath::Max(Max, Angle);
            Sum += Angle;
        }
        return FString::Printf(TEXT("%d components (%d not resident), %d vertices shared by two Landscapes: %d different normals, mean %.3f deg, max %.3f deg, %d different heights"),
            Components, NotResident, Shared, Different, Sum / FMath::Max(1, Shared), Max, Heights);
    }

    /** -GeoStreamNormals: GPU border data; compare with a run that sets -dpcvars=landscape.PatchEdges=0. */
    bool Normals(UWorld& World)
    {
        APlayerController* Player = World.GetFirstPlayerController();
        FBox Box(ForceInit);
        for (TActorIterator<ALandscape> It(&World); It; ++It) Box += It->GetActorLocation();
        if (APawn* Pawn = Player ? Player->GetPawn() : nullptr) Pawn->SetActorLocation(Box.GetCenter() + FVector(0, 0, 20000));
        for (TActorIterator<ALandscapeProxy> It(&World); It; ++It)
            for (ULandscapeComponent* C : It->LandscapeComponents)
                if (UTexture2D* T = C ? C->GetHeightmap(false) : nullptr) T->SetForceMipLevelsToBeResident(60.f);
        if (PhaseTime < 12) return true;
        FString Text = GpuBorders(World) + LINE_TERMINATOR;
        FFileHelper::SaveStringToFile(Text, *(FPaths::ProjectSavedDir() / TEXT("GeoStreamingNormals.txt")));
        Finish(TEXT("NORMALS"), 0);
        return false;
    }

    /** -GeoStreamSeams: the same view of a tile corner with the shared LOD group and with separate groups. */
    bool Seams(UWorld& World, const URailwayGeoSubsystem& Registry)
    {
        // At most one step per frame, so that a hitch cannot skip a view.
        const int32 Step = FMath::Min(int32(PhaseTime / 3), NextShot + 1);
        double Ground = 0;
        Trace(World, Registry, 940, Ground); // relative to StartX
        const FVector Here = *Registry.RouteToWorldCm(RouteId, {StartX + 940, Y(940) - 60, Ground + 25}), There = *Registry.RouteToWorldCm(RouteId, {StartX + 1100, Y(940) + 60, Ground - 5});
        APlayerController* Player = World.GetFirstPlayerController();
        if (APawn* Pawn = Player->GetPawn()) Pawn->SetActorLocationAndRotation(Here, (There - Here).Rotation());
        Player->SetControlRotation((There - Here).Rotation());
        if (Step == NextShot) return true;
        NextShot = Step;
        static const TCHAR* Names[] = {TEXT(""), TEXT("SharedLit"), TEXT("SharedWire"), TEXT("SeparateLit"), TEXT("SeparateWire")};
        if (Step > 8) { Finish(TEXT("SEAMS"), 0); return false; }
        if (Step % 2) // settle for three seconds, then shoot
        {
            const int32 View = Step / 2;
            // Strong LOD changes with distance make unmatched borders visible.
            Player->ConsoleCommand(TEXT("r.LandscapeLODDistributionScale 0.2"));
            Player->ConsoleCommand(TEXT("r.LandscapeLOD0DistributionScale 0.2"));
            if (auto* View3D = World.GetGameViewport()) View3D->EngineShowFlags.SetWireframe(View % 2 != 0);
            if (View == 2)
            {
                uint32 Key = 1000;
                for (TActorIterator<ALandscape> It(&World); It; ++It) It->SetLODGroupKey(++Key);
            }
        }
        else FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir() / FString::Printf(TEXT("Seam_%s.png"), Names[Step / 2]), false, false);
        return true;
    }

    void Finish(const TCHAR* Status, uint8 Code)
    {
        const bool bCheck = FModuleManager::Get().IsModuleLoaded(TEXT("RailwayGeoEditor")) || FModuleManager::Get().IsModuleLoaded(TEXT("RailwayGeoImport"));
        int32 Slow33 = 0, Slow50 = 0;
        for (const double F : Frames) { Slow33 += F > 33.3; Slow50 += F > 50; }
        FString Text = FString::Printf(TEXT("status %s\nroute %s speed %.0f m/s length %.0f m\n"), Status, *RouteId.ToString(), Speed, Length);
        Text += FString::Printf(TEXT("proxies loaded min %d max %d, distinct %d, load events %d, unload events %d\n"), MinLoaded, MaxLoaded, Seen.Num(), Loads, Unloads);
        Text += FString::Printf(TEXT("ground traces %d, missing terrain %d, revisited %d, different after reload %d, anchor failures %d\n"), Traces, Misses, Repeats, Different, AnchorMisses);
        Text += TrackMeshes < 0 ? FString(TEXT("no track in the map\n")) : FString::Printf(TEXT("track meshes %d, frames with a changed track %d\n"), TrackMeshes, TrackChanges);
        Text += FString::Printf(TEXT("streaming periods %d, latency p50 %.0f ms p95 %.0f ms max %.0f ms\n"), Latencies.Num(), Percentile(Latencies, .5), Percentile(Latencies, .95), Percentile(Latencies, 1));
        Text += FString::Printf(TEXT("frames %d, p50 %.2f ms p95 %.2f ms p99 %.2f ms max %.2f ms, over 33 ms %d, over 50 ms %d\n"), Frames.Num(),
            Percentile(Frames, .5), Percentile(Frames, .95), Percentile(Frames, .99), Percentile(Frames, 1), Slow33, Slow50);
        Text += FString::Printf(TEXT("process memory max %.2f GiB, editor modules loaded %d\n"), MaxMemory / 1073741824.0, bCheck ? 1 : 0);
        if (!SlowFrames.IsEmpty()) Text += TEXT("over 50 ms at") + SlowFrames + TEXT("\n");
        FFileHelper::SaveStringToFile(Text, *(FPaths::ProjectSavedDir() / TEXT("GeoStreamingProbe.txt")));
        FPlatformMisc::RequestExitWithStatus(false, Code, TEXT("GeoStreamingProbe"));
    }

    bool Tick(float)
    {
        const double Time = FPlatformTime::Seconds();
        const double Delta = LastTime > 0 ? Time - LastTime : 0;
        LastTime = Time;
        Total += Delta;
        if (Total > 600) { Finish(TEXT("TIMEOUT"), 42); return false; }
        UWorld* World = nullptr;
        if (GEngine) for (const FWorldContext& Context : GEngine->GetWorldContexts())
            if (UWorld* W = Context.World(); W && W->IsGameWorld() && W->HasBegunPlay()) World = W;
        if (!World || !World->GetWorldPartition()) return true;
        const auto* Registry = World->GetSubsystem<URailwayGeoSubsystem>();
        auto* Streaming = World->GetSubsystem<UWorldPartitionSubsystem>();
        if (!Registry || !Streaming) return true;
        const bool bSettled = Streaming->IsAllStreamingCompleted();
        PhaseTime += Delta;
        double Ground = 0;
        if (Phase == EPhase::Find)
        {
            for (TActorIterator<ARailwayRouteAnchor> It(World); It; ++It)
                if (const auto* Route = It->Route.LoadSynchronous()) RouteId = Route->DefinitionId;
            const auto Origin = Registry->RouteToWorldCm(RouteId, {0, 0, 0});
            if (!Origin) return true;
            Reference = *Origin;
            if (FParse::Param(FCommandLine::Get(), TEXT("GeoStreamNoTrack")))
                for (TActorIterator<AActor> It(World); It; ++It)
                    if (It->GetClass()->GetName() == TEXT("RailwayTrackPreviewActor")) It->Destroy();
            if (!TActorIterator<ADirectionalLight>(World))
            {
                World->SpawnActor<ASkyAtmosphere>();
                auto* Sun = World->SpawnActorDeferred<ADirectionalLight>(ADirectionalLight::StaticClass(), FTransform(FRotator(-25, 60, 0)));
                Sun->GetRootComponent()->SetMobility(EComponentMobility::Movable);
                CastChecked<UDirectionalLightComponent>(Sun->GetLightComponent())->SetAtmosphereSunLight(true);
                Sun->FinishSpawning(FTransform(FRotator(-25, 60, 0)));
            }
            Place(*World, *Registry, 30, 1);
            Phase = EPhase::Settle;
            PhaseTime = 0;
            return true;
        }
        // The anchor must answer independently of which terrain is loaded.
        const auto Origin = Registry->RouteToWorldCm(RouteId, {0, 0, 0});
        AnchorMisses += !Origin || !Origin->Equals(Reference, 0.0);
        const double Direction = Phase == EPhase::Back || Phase == EPhase::Turn ? -1 : 1;
        if (Phase == EPhase::Turn && Away > 0)
        {
            const double Old = X;
            X += Away;
            Place(*World, *Registry, 30, Direction);
            X = Old;
            WatchTrack(*World);
            Count(*World);
            if (PhaseTime >= 2 && bSettled && Now.IsEmpty()) { Away = 0; PhaseTime = 0; }
            return true;
        }
        if (Phase == EPhase::Settle || Phase == EPhase::Turn)
        {
            Trace(*World, *Registry, X, Ground);
            Place(*World, *Registry, Ground, Direction);
            if (PhaseTime < (Phase == EPhase::Settle ? 5 : 2) || !bSettled) return true;
            if (bNormals) { Phase = EPhase::Normals; PhaseTime = 0; return true; }
            if (bSeams) { Phase = EPhase::Seams; PhaseTime = 0; return true; }
            Phase = Phase == EPhase::Settle ? EPhase::Out : EPhase::Back;
            PhaseTime = 0;
            PendingSince = -1;
            Count(*World);
            return true;
        }
        if (Phase == EPhase::Normals) return Normals(*World);
        if (Phase == EPhase::Seams) return Seams(*World, *Registry);
        if (Phase == EPhase::Finish)
        {
            if (PhaseTime < 1) return true;
            Finish(TEXT("OK"), Misses || Different || AnchorMisses || TrackChanges || Unloads == 0
                || (TrackMeshes <= 0 && FParse::Param(FCommandLine::Get(), TEXT("GeoStreamExpectTrack"))) ? 43 : 0);
            return false;
        }
        Frames.Add(Delta * 1000);
        if (Delta > .05) SlowFrames += FString::Printf(TEXT(" %s@%.0fm/%.2fs:%.0fms"), Phase == EPhase::Out ? TEXT("out") : TEXT("back"), X, PhaseTime, Delta * 1000);
        WatchTrack(*World);
        MaxMemory = FMath::Max<uint64>(MaxMemory, FPlatformMemory::GetStats().UsedPhysical);
        if (!bSettled && PendingSince < 0) PendingSince = Time;
        if (bSettled && PendingSince >= 0) { Latencies.Add((Time - PendingSince) * 1000); PendingSince = -1; }
        const int32 Before = FMath::FloorToInt32(X / 10);
        X = FMath::Clamp(X + Direction * Speed * FMath::Min(Delta, 0.1), 0.0, Length);
        const int32 Station = FMath::FloorToInt32(X / 10);
        ++Traces;
        if (!Trace(*World, *Registry, X, Ground)) ++Misses;
        if (Station != Before)
        {
            // Fixed stations every 10 m: the same collision height on the way back, after unload and reload.
            double Z = 0;
            if (Trace(*World, *Registry, Station * 10.0, Z))
            {
                if (const double* Old = Heights.Find(Station)) { ++Repeats; Different += FMath::Abs(*Old - Z) > 1.e-4; }
                else Heights.Add(Station, Z);
            }
        }
        Place(*World, *Registry, Ground, Direction);
        Count(*World);
        if (bShots && Phase == EPhase::Out && X >= NextShot)
        {
            FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir() / FString::Printf(TEXT("Stream_%04d.png"), NextShot), false, false);
            NextShot += Length < 750 ? 50 : 750;
        }
        if (Phase == EPhase::Out && X >= Length) { Phase = EPhase::Turn; PhaseTime = 0; }
        if (Phase == EPhase::Back && X <= 0) { Phase = EPhase::Finish; PhaseTime = 0; }
        return true;
    }
};

class FGeoStreamingProbeModule final : public FDefaultGameModuleImpl
{
public:
    void StartupModule() override
    {
        FDefaultGameModuleImpl::StartupModule();
        if (IsRunningCommandlet() || GIsEditor) return;
        auto Probe = MakeShared<FStreamingProbe>();
        const TCHAR* Line = FCommandLine::Get();
        FParse::Value(Line, TEXT("GeoStreamSpeed="), Probe->Speed);
        FParse::Value(Line, TEXT("GeoStreamLength="), Probe->Length);
        FParse::Value(Line, TEXT("GeoStreamAmplitude="), Probe->Amplitude);
        FParse::Value(Line, TEXT("GeoStreamWave="), Probe->Wave);
        FParse::Value(Line, TEXT("GeoStreamStartX="), Probe->StartX);
        FParse::Value(Line, TEXT("GeoStreamStartY="), Probe->StartY);
        FParse::Value(Line, TEXT("GeoStreamAway="), Probe->Away);
        Probe->bShots = FParse::Param(Line, TEXT("GeoStreamShots"));
        Probe->bSeams = FParse::Param(Line, TEXT("GeoStreamSeams"));
        Probe->bNormals = FParse::Param(Line, TEXT("GeoStreamNormals"));
        FTSTicker::GetCoreTicker().AddTicker(TEXT("GeoStreamingProbe"), 0.f, [Probe](float D) { return Probe->Tick(D); });
    }
};
}

IMPLEMENT_PRIMARY_GAME_MODULE(FGeoStreamingProbeModule, RailwaySDK, "RailwaySDK");
