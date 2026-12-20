#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
#include "RenderUnreal/RailwayTrackPreviewActor.h"
#include "RailwayVisualDefinitions.h"
#include "RenderGeometry/CrossSection.h"
#include "Misc/CommandLine.h"
#include "AssetCompilingManager.h"
#include "Misc/Parse.h"
#include "TrackUnreal/RailwayTrackConversion.h"
#include "TrackUnreal/RailwayTrackDebugDraw.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/StaticMesh.h"
#include "StaticMeshResources.h"
#include "EngineUtils.h"
#include "Camera/CameraActor.h"
#include "GameFramework/PlayerController.h"
#include "DrawDebugHelpers.h"
#include "Editor.h"
#include "FileHelpers.h"
#include "HAL/IConsoleManager.h"
#include "ImageUtils.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "ScopedTransaction.h"
#include "Tests/AutomationCommon.h"
#include "Tests/AutomationEditorCommon.h"

namespace RailwayPreviewTests
{
using FPreview = ARailwayTrackPreviewActor;
using EPreset = ERailwayPreviewPreset;

static UStaticMeshComponent* FirstChunkMesh(FPreview* A)
{
	TInlineComponentArray<UStaticMeshComponent*> Meshes(A);
	Meshes.RemoveAll([](UStaticMeshComponent* Mesh) { return Mesh->IsA<UInstancedStaticMeshComponent>(); });
	if (Meshes.IsEmpty() || Meshes.Num() != A->Render->GetChunks().Num()) return nullptr;
	UStaticMeshComponent* First = nullptr;
	for (auto* Part : Meshes)
	{
		const int32 Index = A->Render->FindChunkForComponent(Part);
		if (Index == INDEX_NONE || !Part->GetStaticMesh()) return nullptr;
		if (Index == 0) First = Part;
	}
	return First;
}

static FPreview* Spawn()
{
	auto* World = FAutomationEditorCommonUtils::CreateNewMap();
	auto* A = World->SpawnActor<FPreview>();
	A->Tick(.2f);
	return A;
}

// Automation only. A preview in an editor viewport never blocks on a worker.
static bool Settle(FPreview* A)
{
	const double Deadline = FPlatformTime::Seconds() + 30;
	do
	{
		A->Tick(.016f);
		if (A->Render->GetState() == ERailwayRenderState::Error) return false;
		if (A->Render->GetState() == ERailwayRenderState::Ready && !A->Render->GetRunningJobCount()) return true;
		FPlatformProcess::Sleep(.001f);
	} while (FPlatformTime::Seconds() < Deadline);
	return false;
}
}

using namespace RailwayPreviewTests;

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayPartialTest, "Railway.Rendering.RR-UE-PARTIAL-48",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRailwayPartialTest::RunTest(const FString&)
{
	auto* A = Spawn();
	A->Preset = EPreset::Curve1km;
	A->bDrawDebugGeometry = false;
	A->Regenerate();
	auto Chunk = [A](int32 Index) -> UStaticMeshComponent*
	{
		TInlineComponentArray<UStaticMeshComponent*> Parts(A);
		for (auto* Part : Parts)
			if (!Part->IsA<UInstancedStaticMeshComponent>() && A->Render->FindChunkForComponent(Part) == Index)
				return Part;
		return nullptr;
	};
	auto* First = Chunk(0);
	auto* Middle = Chunk(2);
	auto* Last = Chunk(4);
	if (!TestTrue(A->Status, First && Middle && Last)) return false;
	UStaticMesh* OldMesh = Middle->GetStaticMesh();
	const FRailwayStationRange Range[] = {{450, 470}};
	A->Render->SetHighlightRanges(Range);
	TestTrue(TEXT("Highlight retains mesh"), Chunk(2) == Middle && Middle->GetStaticMesh() == OldMesh);
	A->Render->InvalidateStationRange(450, 470);
	TestTrue(TEXT("Replaced middle mesh"), Chunk(2) && Chunk(2)->GetStaticMesh() != OldMesh);
	TestTrue(TEXT("Retained distant components"), Chunk(0) == First && Chunk(4) == Last);
	const auto Alignment = A->Render->GetAlignment();
	FRailwayPreviewOptions Options;
	Options.StationWindow = Range[0];
	A->Render->SetPreviewOverride(Alignment, Options);
	TestTrue(TEXT("Window settles"), Settle(A));
	A->Render->CancelPreview();
	TestTrue(TEXT("Restore committed route"), Settle(A) && A->Render->GetActiveChunkCount() == 5);
	A->Destroy();
	return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayStreamingPerf, "Railway.Rendering.RR-PERF-48",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRailwayStreamingPerf::RunTest(const FString&)
{
	auto* A = Spawn();
	A->Preset = EPreset::Straight10km;
	A->bDrawDebugGeometry = false;
	A->bAsyncGeneration = A->bUseViewStation = true;
	A->MaxConcurrentJobs = 8;
	A->Visual = LoadObject<URailwayTrackVisualDefinition>(nullptr,
		TEXT("/RailwaySDK/Examples/Track/Visuals/DA_SYNTH_TrackVisual_1000_Ballast.DA_SYNTH_TrackVisual_1000_Ballast"));
	if (!TestTrue(TEXT("Saved ballast visual"), A->Visual.IsValid())) return false;
	const double Start = FPlatformTime::Seconds();
	A->Regenerate();
	// Pace the scheduler at 60 Hz. Do not equate an accelerated polling loop with frame throughput.
	int32 Frames = 0;
	while (A->Render->GetState() == ERailwayRenderState::Building && Frames < 300)
	{
		const double Wait = Start + (++Frames / 60.) - FPlatformTime::Seconds();
		if (Wait > 0) FPlatformProcess::Sleep(float(Wait));
		A->Tick(1.f / 60.f);
	}
	if (!TestTrue(TEXT("Initial async completion"), A->Render->GetState() == ERailwayRenderState::Ready)) return false;
	TestTrue(TEXT("PT06 <= 2 s"), FPlatformTime::Seconds() - Start <= 2.);
	AddInfo(FString::Printf(TEXT("PT06 wallMs=%.3f chunks=%d"), 1000 * (FPlatformTime::Seconds() - Start), A->Render->GetActiveChunkCount()));
	TestEqual(TEXT("All 10 km"), A->Render->GetActiveChunkCount(), 50);
	A->bStreaming = true;
	A->LoadDistanceMeters = 100;
	A->UnloadDistanceMeters = 150;
	A->Regenerate();
	if (!TestTrue(TEXT("Initial window"), Settle(A))) return false;
	for (double Station : {5100., 9100., 1100.})
	{
		A->ViewStationMeters = Station;
		const double Request = FPlatformTime::Seconds();
		double Peak = 0;
		const int32 Index = int32(Station / 200);
		TestFalse(TEXT("Cold destination"), A->Render->IsChunkActive(Index));
		do
		{
			const double Before = FPlatformTime::Seconds();
			A->Tick(.016f);
			Peak = FMath::Max(Peak, FPlatformTime::Seconds() - Before);
			if (A->Render->IsChunkActive(Index)) break;
			FPlatformProcess::Sleep(.016f);
		} while (FPlatformTime::Seconds() - Request < 10);
		AddInfo(FString::Printf(TEXT("PT07 station=%.0f registrationMs=%.3f peakActorTickMs=%.3f"),
			Station, 1000 * (FPlatformTime::Seconds() - Request), 1000 * Peak));
		TestTrue(TEXT("Destination registered"), A->Render->IsChunkActive(Index));
		TestTrue(TEXT("PT07 peak tick <= 2 ms"), Peak <= .002);
	}
	A->Destroy();
	return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayResidencyTest, "Railway.Rendering.RR-SOAK-48",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRailwayResidencyTest::RunTest(const FString&)
{
	auto* A = Spawn();
	A->Preset = EPreset::Straight100km;
	A->bDrawDebugGeometry = false;
	A->bAsyncGeneration = A->bStreaming = A->bUseViewStation = true;
	A->LoadDistanceMeters = 35;
	A->UnloadDistanceMeters = 75;
	A->Visual = LoadObject<URailwayTrackVisualDefinition>(nullptr,
		TEXT("/RailwaySDK/Examples/Track/Visuals/DA_SYNTH_TrackVisual_1000_Ballast.DA_SYNTH_TrackVisual_1000_Ballast"));
	A->Regenerate();
	TArray<TWeakObjectPtr<UObject>> Previous;
	int32 Peak = 0;
	for (int32 Cycle = 0; Cycle < 120; ++Cycle)
	{
		A->ViewStationMeters = Cycle % 2 ? 99900 : 100;
		if (Cycle == 60) { A->bUseHISM = true; A->Regenerate(); }
		if (!Settle(A)) { AddError(A->Status); return false; }
		Peak = FMath::Max(Peak, A->Render->GetActiveChunkCount());
		if (Cycle % 10 == 9)
		{
			CollectGarbage(RF_NoFlags);
			for (const auto& Old : Previous)
				if (Old.IsValid()) { AddError(TEXT("Unloaded component or mesh retained")); return false; }
			Previous.Reset();
		}
		TInlineComponentArray<UStaticMeshComponent*> Live(A);
		for (auto* Part : Live)
		{
			if (A->Render->FindChunkForComponent(Part) == INDEX_NONE) continue;
			Previous.Add(Part);
			if (!Part->IsA<UInstancedStaticMeshComponent>()) Previous.Add(Part->GetStaticMesh().Get());
		}
	}
	AddInfo(FString::Printf(TEXT("RR48 soak 120 jumps peak=%d"), Peak));
	TestTrue(TEXT("Bounded window"), Peak > 0 && Peak <= 4);
	// Replace a live async generation before it can register its results.
	A->Preset = EPreset::GaugeVariants;
	A->ViewStationMeters = 20;
	for (const TCHAR* Variant : {TEXT("1000_Ballast"), TEXT("1435_Ballast"), TEXT("1000_CustomRail"),
		TEXT("1435_CustomRail"), TEXT("1435_Slab"), TEXT("1000_NoBed"), TEXT("1000_Ballast_Wood"), TEXT("1435_Ballast_Concrete")})
	{
		A->Render->InvalidateStationRange(0, 100000);
		const FString Name = FString(TEXT("DA_SYNTH_TrackVisual_")) + Variant;
		const FString Path = TEXT("/RailwaySDK/Examples/Track/Visuals/") + Name + TEXT(".") + Name;
		A->GaugeVariant = Name.Contains(TEXT("1435")) ? ERailwaySyntheticGauge::Standard : ERailwaySyntheticGauge::Metre;
		A->Visual = LoadObject<URailwayTrackVisualDefinition>(nullptr, *Path);
		A->Regenerate();
		TestTrue(Name, A->Visual.IsValid() && Settle(A) && A->Render->GetActiveChunkCount() == 1 &&
			A->Status.Contains(Name) && FirstChunkMesh(A) && FirstChunkMesh(A)->GetStaticMesh()->GetNumLODs() == 3);
	}
	A->Destroy();
	return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayPreviewStreamTest, "Railway.Rendering.RR-UE-STREAM-01",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRailwayPreviewStreamTest::RunTest(const FString&)
{
	auto* A = Spawn();
	A->Preset = EPreset::Straight100km;
	A->bDrawDebugGeometry = false;
	A->bStreaming = A->bAsyncGeneration = A->bUseViewStation = true;
	A->LoadDistanceMeters = 220;
	A->UnloadDistanceMeters = 300;
	A->MaxConcurrentJobs = 2;
	A->Regenerate();
	const auto Track = A->Render->GetAlignment();
	if (!TestTrue(A->Status, Track && Track->GetLength3D().Value >= 99999)) return false;
	for (double Station : {15000., 99900., 200., 70000., 0.})
	{
		A->ViewStationMeters = Station;
		A->Tick(.016f);
		TestTrue(TEXT("Bounded concurrency"), A->Render->GetRunningJobCount() <= 2);
	}
	if (!TestTrue(TEXT("Settled after jumps"), Settle(A))) return false;
	TestTrue(TEXT("Only near chunks"), A->Render->IsChunkActive(0) && A->Render->GetActiveChunkCount() < 8);
	A->ViewStationMeters = 99990;
	if (!TestTrue(TEXT("Tail loaded"), Settle(A))) return false;
	TestTrue(TEXT("Head released"), !A->Render->IsChunkActive(0) &&
		A->Render->IsChunkActive(A->Render->GetChunks().Num() - 1));
	TestTrue(TEXT("Math remains accessible"), Track == A->Render->GetAlignment() &&
		Track->EvaluateTrackFrame(Railway::Track::FStation(0)).IsOk());
	A->ViewStationMeters = 0;
	A->Tick(.016f);
	A->Preset = EPreset::Curve1km;
	A->Regenerate();
	if (!TestTrue(TEXT("Replaced route"), Settle(A))) return false;
	TestEqual(TEXT("No stale partitions"), A->Render->GetChunks().Num(), 5);
	A->InvalidatePreviewRange();
	TestTrue(TEXT("Range refresh"), Settle(A) && A->Render->IsChunkActive(0));
	A->ViewStationMeters = 990;
	A->Tick(.016f);
	A->Destroy();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayRenderingModuleTest, "Railway.Rendering.RR-UE-MODULE-01",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRailwayRenderingModuleTest::RunTest(const FString&)
{
	return TestTrue(TEXT("RailwayRendering loaded"), FModuleManager::Get().IsModuleLoaded(TEXT("RailwayRendering")))
		&& TestFalse(TEXT("Placeable"), FPreview::StaticClass()->HasAnyClassFlags(CLASS_Abstract | CLASS_NotPlaceable));
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayPreviewPresetTest, "Railway.Rendering.RR-UE-ACTOR-01",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRailwayPreviewPresetTest::RunTest(const FString&)
{
	auto* A = Spawn();
	if (!TestTrue(A->Status, A->Render->GetState() == ERailwayRenderState::Ready && FirstChunkMesh(A))) return false;
	TestTrue(TEXT("Chunk origin"), FirstChunkMesh(A)->GetRelativeLocation().Equals(
		Railway::Track::Unreal::ToUnrealPosition(A->Render->GetChunks()[0].Origin)));
	TestEqual(TEXT("290 m station chunks"), A->Render->GetChunks().Num(), 2);
	const uint64 Id = A->Render->GetGenerationId();
	TestEqual(TEXT("First tick builds exactly once"), Id, uint64(1));
	A->SetActorLocationAndRotation(FVector(30, 50, 0), FRotator(0, 60, 0));
	A->Regenerate();
	TestEqual(TEXT("Rigid transform deduplicated"), A->Render->GetGenerationId(), Id);
	for (auto Preset : {EPreset::Straight100m, EPreset::GradeAndCant, EPreset::Curve1km, EPreset::GaugeVariants})
	{
		A->Preset = Preset;
		A->Regenerate();
		TestTrue(A->Status, A->Render->GetState() == ERailwayRenderState::Ready && FirstChunkMesh(A));
	}
	A->bOverrideGauge = true;
	A->GaugeMeters = 1.435;
	A->CopyPresetToInline();
	A->Regenerate();
	TestEqual(TEXT("Synthetic e"), A->Alignment.CantReferenceWidthMeters, 1.5, 1.e-12);
	A->SetActorScale3D(FVector(2));
	A->Regenerate();
	TestTrue(TEXT("Scale rejected"), A->Render->GetState() == ERailwayRenderState::Error && !FirstChunkMesh(A));
	A->Destroy();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayPreviewTransactionTest, "Railway.Rendering.RR-UE-ACTOR-02",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRailwayPreviewTransactionTest::RunTest(const FString&)
{
	auto* A = Spawn();
	{
		FScopedTransaction Transaction(INVTEXT("Preview preset"));
		A->Modify();
		A->Preset = EPreset::Straight100m;
		A->PostEditChange();
	}
	A->Regenerate();
	TestTrue(TEXT("Undo"), GEditor->UndoTransaction() && A->Preset == EPreset::SynthR60);
	A->Tick(.2f);
	TestNotNull(TEXT("Chunk meshes after undo"), FirstChunkMesh(A));
	TestTrue(TEXT("Redo"), GEditor->RedoTransaction() && A->Preset == EPreset::Straight100m);
	A->Tick(.2f);
	if (!TestNotNull(TEXT("Chunk meshes after redo"), FirstChunkMesh(A))) return false;
	const auto Bounds = FirstChunkMesh(A)->GetStaticMesh()->GetBoundingBox();
	const FString Path = FPaths::ProjectContentDir() / (TEXT("RailwayTest_") + FGuid::NewGuid().ToString() + TEXT(".umap"));
	if (!TestTrue(TEXT("Save transient test map"), FEditorFileUtils::SaveMap(A->GetWorld(), Path))) return false;
	FAutomationEditorCommonUtils::CreateNewMap();
	if (!TestTrue(TEXT("Load test map"), FEditorFileUtils::LoadMap(Path, false, false))) return false;
	int32 Actors = 0;
	for (TActorIterator<FPreview> It(GEditor->GetEditorWorldContext().World()); It; ++It)
	{
		++Actors;
		It->Tick(.2f);
		TestTrue(TEXT("Reloaded preset, regenerated once"), It->Preset == EPreset::Straight100m && FirstChunkMesh(*It)
			&& FirstChunkMesh(*It)->GetStaticMesh()->GetBoundingBox() == Bounds);
	}
	TestEqual(TEXT("Reloaded actor count"), Actors, 1);
	FAutomationEditorCommonUtils::CreateNewMap();
	IFileManager::Get().Delete(*Path);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayPreviewCopyTest, "Railway.Rendering.RR-UE-ACTOR-03",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRailwayPreviewCopyTest::RunTest(const FString&)
{
	auto* A = Spawn();
	auto* World = A->GetWorld();
	GEditor->SelectNone(false, true);
	GEditor->SelectActor(A, true, true);
	FString T3D;
	GEditor->edactCopySelected(World, &T3D);
	TestTrue(TEXT("Only authored objects"), T3D.Contains(TEXT("RailwayTrackPreviewActor"))
		&& !T3D.Contains(TEXT("RailwayGenerated")) && !T3D.Contains(TEXT("StaticMeshComponent")));
	GEditor->edactDuplicateSelected(A->GetLevel(), false);
	GEditor->edactPasteSelected(World, false, false, false, &T3D);
	TSet<UStaticMesh*> Meshes;
	for (TActorIterator<FPreview> It(World); It; ++It)
	{
		It->Tick(.2f);
		if (TestNotNull(TEXT("Own generated component"), FirstChunkMesh(*It)))
			Meshes.Add(FirstChunkMesh(*It)->GetStaticMesh());
	}
	TestEqual(TEXT("Three separate meshes"), Meshes.Num(), 3);
	FAutomationEditorCommonUtils::CreateNewMap();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayPreviewMeshTest, "Railway.Rendering.RR-UE-MESH-01",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRailwayPreviewMeshTest::RunTest(const FString&)
{
	auto* A = Spawn();
	auto* C = FirstChunkMesh(A);
	if (!TestNotNull(A->Status, C)) return false;
	UStaticMesh* M = C->GetStaticMesh();
	constexpr EObjectFlags Required = RF_Transient | RF_DuplicateTransient | RF_TextExportTransient;
	TestTrue(TEXT("Generated resources"), M && M->HasAllFlags(Required) && C->HasAllFlags(Required)
		&& !M->HasAnyFlags(RF_Transactional) && !C->HasAnyFlags(RF_Transactional));
	TestTrue(TEXT("No collision"), C->GetCollisionEnabled() == ECollisionEnabled::NoCollision);
	TestTrue(TEXT("One LOD and valid bounds"), M && M->GetNumLODs() == 1 && M->GetBounds().SphereRadius > 0
		&& !M->GetBounds().Origin.ContainsNaN());
	TWeakObjectPtr<UStaticMeshComponent> Old(C);
	A->Destroy();
	TestFalse(TEXT("Generated component released"), Old.IsValid() && Old->IsRegistered());
	return true;
}

DEFINE_LATENT_AUTOMATION_COMMAND_TWO_PARAMETER(FCheckRailwayPIE, FAutomationTestBase*, Test, double, Deadline);
bool FCheckRailwayPIE::Update()
{
	if ((!GEditor->PlayWorld || !GEditor->PlayWorld->HasBegunPlay()) && FPlatformTime::Seconds() < Deadline)
		return false;
	int32 Count = 0;
	if (GEditor->PlayWorld)
		for (TActorIterator<FPreview> It(GEditor->PlayWorld); It; ++It)
		{
			++Count;
			Test->TestTrue(TEXT("PIE BeginPlay ready"), It->HasActorBegunPlay() && FirstChunkMesh(*It)
				&& It->Render->GetState() == ERailwayRenderState::Ready && It->Render->GetGenerationId() == 1);
		}
	Test->TestEqual(TEXT("PIE actor"), Count, 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayPreviewPIETest, "RailwayPIE.Preview.RR-UE-PIE-01",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRailwayPreviewPIETest::RunTest(const FString&)
{
	Spawn();
	ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));

	ADD_LATENT_AUTOMATION_COMMAND(FCheckRailwayPIE(this, FPlatformTime::Seconds() + 30.));
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	return true;
}

class FRailwayFlyThrough final : public IAutomationLatentCommand
{
	FAutomationTestBase* Test;
	double Deadline = FPlatformTime::Seconds() + 75;
	double Start = 0, Requested = 0, Visible = 0;
	TWeakObjectPtr<ACameraActor> Camera;
	bool Swapped = false;
public:
	explicit FRailwayFlyThrough(FAutomationTestBase* InTest) : Test(InTest) {}
	bool Update() override
	{
		const double Now = FPlatformTime::Seconds();
		if (Now > Deadline) { Test->AddError(TEXT("PIE streaming deadline")); return true; }
		UWorld* World = GEditor->PlayWorld;
		if (!World || !World->HasBegunPlay() || !World->GetFirstPlayerController()) return false;
		TActorIterator<FPreview> It(World);
		if (!It) return false;
		auto* A = *It;
		if (!Camera.IsValid())
		{
			Camera = World->SpawnActor<ACameraActor>();
			World->GetFirstPlayerController()->SetViewTarget(Camera.Get());
			return false;
		}
		if (A->Render->GetState() == ERailwayRenderState::Error) { Test->AddError(A->Status); return true; }
		if (!Start)
		{
			if (A->Render->GetState() != ERailwayRenderState::Ready || !A->Render->IsChunkActive(0)) return false;
			Start = Now;
			A->Render->PeakPumpMs = 0;
		}
		const double Station = 10 + 40 * (Now - Start);
		A->ViewStationMeters = Station;
		Camera->SetActorLocationAndRotation(FVector(Station*100, 0, 320), FRotator(-10,0,0));
		if (!Requested && A->Render->IsChunkPending(3)) Requested = Now;
		if (Requested && !Visible && A->Render->IsChunkActive(3))
		{
			TInlineComponentArray<UStaticMeshComponent*> Parts(A);
			for (auto* Part : Parts)
				if (!Part->IsA<UInstancedStaticMeshComponent>() && A->Render->FindChunkForComponent(Part) == 3 &&
					Part->GetLastRenderTimeOnScreen() > 0)
				{
					Visible = Now;
					Test->AddInfo(FString::Printf(TEXT("RR48 fly visibleMs=%.3f"), (Visible-Requested)*1000));
					break;
				}
		}
		if (Station < 1000) return false;
		if (!Swapped)
		{
			Test->AddInfo(FString::Printf(TEXT("RR48 fly peakPumpMs=%.3f"), A->Render->PeakPumpMs));
			Test->TestTrue(TEXT("Window moved"), !A->Render->IsChunkActive(0) && A->Render->IsChunkActive(4));
			Test->TestTrue(TEXT("On-screen within PT07"), Visible > 0 && Visible - Requested <= .250);
			A->Visual = TSoftObjectPtr<URailwayTrackVisualDefinition>(FSoftObjectPath(
				TEXT("/RailwaySDK/Examples/Track/Visuals/DA_SYNTH_TrackVisual_1000_CustomRail.DA_SYNTH_TrackVisual_1000_CustomRail")));
			A->Regenerate();
			Swapped = true;
			return false;
		}
		if (!A->Visual.IsValid() || A->Status.StartsWith(TEXT("Loading")) || A->Render->GetState() != ERailwayRenderState::Ready) return false;
		Test->TestTrue(TEXT("Imported visual loaded"), A->Render->GetActiveChunkCount() > 0);
		A->ViewStationMeters = 9000;
		A->Tick(.016f);
		return true;
	}
};

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayFlyTest, "RailwayPIE.Preview.RR-FLY-48",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRailwayFlyTest::RunTest(const FString&)
{
	auto* A = Spawn();
	A->Preset = EPreset::Straight10km;
	A->bDrawDebugGeometry = false;
	A->bAsyncGeneration = A->bStreaming = A->bUseViewStation = true;
	A->LoadDistanceMeters = 110;
	A->UnloadDistanceMeters = 190;
	A->Visual = TSoftObjectPtr<URailwayTrackVisualDefinition>(FSoftObjectPath(
		TEXT("/RailwaySDK/Examples/Track/Visuals/DA_SYNTH_TrackVisual_1000_Ballast.DA_SYNTH_TrackVisual_1000_Ballast")));
	ADD_LATENT_AUTOMATION_COMMAND(FStartPIECommand(false));
	ADD_LATENT_AUTOMATION_COMMAND(FRailwayFlyThrough(this));
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayPreviewCaptureTest, "RailwayGPU.Capture.RR-GPU-01",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRailwayPreviewCaptureTest::RunTest(const FString&)
{
	using namespace Railway::Track;
	auto* A = Spawn();
	auto* Camera = NewObject<USceneCaptureComponent2D>(GetTransientPackage());
	Camera->bCaptureEveryFrame = false;
	Camera->bCaptureOnMovement = false;
	Camera->CaptureSource = SCS_FinalColorLDR;
	auto* Sun = NewObject<UDirectionalLightComponent>(GetTransientPackage());
	Sun->SetMobility(EComponentMobility::Movable);
	Sun->SetWorldRotation(FRotator(-50, -65, 0));
	Sun->SetIntensity(8.f);
	Sun->SetCastShadows(false);
	Sun->RegisterComponentWithWorld(A->GetWorld());
	Camera->ShowFlags.SetEyeAdaptation(false);
	Camera->ShowFlags.SetFog(false);
	Camera->FOVAngle = 65;
	auto* Target = NewObject<UTextureRenderTarget2D>(Camera);
	Target->ClearColor = FLinearColor(.025f, .045f, .07f);
	Target->InitCustomFormat(1600, 900, PF_B8G8R8A8, false);
	Target->UpdateResourceImmediate(true);
	Camera->TextureTarget = Target;
	Camera->RegisterComponentWithWorld(A->GetWorld());
	const FString Output = FPaths::ProjectSavedDir() / TEXT("RailwayGPU");
	IFileManager::Get().MakeDirectory(*Output, true);
	enum class EBedView { Default, RailHeight, Section, Overview, Gauges, Example };
	bool bMixedLods = false;
	TArray<FColor> UVReference, BeforeHighlight;
	auto Capture = [&](EPreset Preset, double Station, const TCHAR* Name, bool bOverlay = false, bool bClose = false, bool bComparison = false, EBedView View = EBedView::Default)
	{
		A->Preset = Preset;
		const double Started = FPlatformTime::Seconds();
		if (A->bStreaming) A->ViewStationMeters = Station;
		if (!A->bStreaming || A->Preset != EPreset::Straight10km || A->Render->GetChunks().Num() < 10)
			A->Regenerate();
		if (A->bStreaming)
		{
			if (!TestTrue(Name, Settle(A) && A->Render->GetActiveChunkCount() > 0)) return;
			AddInfo(FString::Printf(TEXT("RR48 %s station=%.1f %s"), Name, Station, *A->StreamingStatus));
		}
		const double BuildMs = (FPlatformTime::Seconds() - Started) * 1000;
		if (A->bStreaming)
		{
			uint64 Bytes = 0;
			TInlineComponentArray<UStaticMeshComponent*> Live(A);
			for (auto* Part : Live)
				if (!Part->IsA<UInstancedStaticMeshComponent>() && Part->GetStaticMesh())
					Bytes += Part->GetStaticMesh()->GetResourceSizeBytes(EResourceSizeMode::Exclusive);
			AddInfo(FString::Printf(TEXT("RR48 %s settleMs=%.3f exclusiveStaticMeshBytes=%llu"), Name, BuildMs, (unsigned long long)Bytes));
		}
		if (!A->bStreaming && !TestNotNull(A->Status, FirstChunkMesh(A))) return;
		if (A->Visual.IsValid() && FString(Name).StartsWith(TEXT("DA_SYNTH_TrackVisual_")))
		{
			UStaticMesh* Mesh = FirstChunkMesh(A)->GetStaticMesh();
			const auto* Data = Mesh->GetRenderData();
			TestEqual(TEXT("Saved visual LOD count"), Data->LODResources.Num(), 3);
			for (int32 Level = 0; Level < Data->LODResources.Num(); ++Level)
			{
				const auto& Resource = Data->LODResources[Level];
				TestTrue(TEXT("Full precision per LOD"), Resource.VertexBuffers.StaticMeshVertexBuffer.GetUseFullPrecisionUVs());
				TestEqual(TEXT("Configured screen size"), Data->ScreenSize[Level].Default, A->Visual.Get()->RenderSettings.LodScreenSizes[Level]);
				AddInfo(FString::Printf(TEXT("RR47 %s LOD%d vertices=%u triangles=%u sections=%d slots=%d bytes=%llu regenerateMs=%.3f"),
					Name, Level, Resource.GetNumVertices(), Resource.GetNumTriangles(), Resource.Sections.Num(),
					Mesh->GetStaticMaterials().Num(), (unsigned long long)Mesh->GetResourceSizeBytes(EResourceSizeMode::Exclusive), BuildMs));
			}
		}
		if (bMixedLods)
		{
			const auto Ranges = A->Render->GetChunks();
			if (!TestTrue(TEXT("Adjacent LOD test needs multiple chunks"), Ranges.Num() >= 2)) return;
			Station = Ranges[1].S0.Value;
			TInlineComponentArray<UStaticMeshComponent*> Parts(A);
			for (auto* Part : Parts)
			{
				if (Part->IsA<UInstancedStaticMeshComponent>()) continue;
				const int32 Chunk = A->Render->FindChunkForComponent(Part);
				if (Chunk >= 0) Part->SetForcedLodModel(Chunk % 2 ? 3 : 1);
			}
		}
		auto Track = A->Render->GetAlignment();
		const auto Frame = Track->EvaluateTrackFrame(FStation(Station)).Value;
		const auto Right = Unreal::ToUnrealDirection(Frame.Basis.R);
		FVector Focus = Unreal::ToUnrealPosition(Frame.Origin) + Right*(bClose ? 52.5 : bComparison ? 250. : 0.) - FVector(0,0,bClose ? 7. : 0.);
		FVector Eye = Focus - Unreal::ToUnrealDirection(Frame.Basis.T)*(bClose ? 23. : bComparison ? 820. : 950.)
			+ Right*(bClose ? 24. : bComparison ? 0. : 185.) + FVector(0,0,bClose ? 14. : bComparison ? 240. : 180.);
		Camera->ProjectionType = ECameraProjectionMode::Perspective;
		const FVector Forward = Unreal::ToUnrealDirection(Frame.Basis.T);
		switch (View)
		{
		case EBedView::RailHeight:
			Focus += Right*55. - FVector(0,0,15);
			Eye = Focus - Forward*105. + Right*75. + FVector(0,0,20);
			break;
		case EBedView::Section:
			// Open surface. A shallow downward angle makes the end contour visible.
			Camera->ProjectionType = ECameraProjectionMode::Orthographic;
			Camera->OrthoWidth = 520.f;
			Focus.Z -= 22.;
			Eye = Focus - Forward*600. + FVector(0,0,41);
			break;
		case EBedView::Overview:
			TestTrue(TEXT("Several rendered chunks"), A->Render->GetChunks().Num() > 1);
			Eye = Focus - Forward*9400. + Right*3000. + FVector(0,0,3900);
			if (A->bStreaming && A->bDrawChunkBoundaries)
				{
				// Exaggerate boundary markers for a kilometre-wide capture.
				Eye = Focus + Right*55000. + FVector(0,0,33000);
				for (const auto& C : A->Render->GetChunks())
				{
					const FVector P = Unreal::ToUnrealPosition(C.Origin);
					const FColor Color = A->Render->IsChunkActive(C.Index) ? FColor::Green : FColor::Red;
					DrawDebugLine(A->GetWorld(), P, P + FVector(0,0,5000), Color, true, -1, 0, 450);
				}
			}
			break;
		case EBedView::Example:
			Eye = Focus - Forward*375. + Right*210. + FVector(0,0,245);
			break;
		case EBedView::Gauges:
			Focus += Right*250.;
			Eye = Focus - Forward*550. + FVector(0,0,650);
			break;
		default:
			break;
		}
		Camera->SetWorldLocationAndRotation(Eye, (Focus-Eye).Rotation());
		const bool bUV = A->SurfaceDebug == ERailwaySurfaceDebug::UV;
		Camera->ShowFlags.SetPostProcessing(!bUV);
		Camera->ShowFlags.SetAntiAliasing(!bUV);
		if (bOverlay)
		{
			// Default debug thickness (20 cm) hides the entire synthetic head.
			auto* Thickness = IConsoleManager::Get().FindConsoleVariable(TEXT("Railway.Track.Debug.Thickness"));
			const float Previous = Thickness->GetFloat();
			Thickness->SetWithCurrentPriority(.7f);
			Unreal::DrawTrackDebug(A->GetWorld(), *Track, A->GetActorTransform());
			Thickness->SetWithCurrentPriority(Previous);
		}
		FAssetCompilingManager::Get().FinishAllCompilation();
		if (A->bStreaming || View == EBedView::Example || A->SurfaceDebug != ERailwaySurfaceDebug::Off)
		{
			// Prime the material proxies before reading the first example back.
			A->GetWorld()->SendAllEndOfFrameUpdates();
			Camera->CaptureScene();
			TArray<FColor> Warmup;
			Target->GameThread_GetRenderTargetResource()->ReadPixels(Warmup);
			FAssetCompilingManager::Get().FinishAllCompilation();
		}
		A->GetWorld()->SendAllEndOfFrameUpdates();
		Camera->CaptureScene();
		TArray<FColor> Pixels;
		if (!TestTrue(TEXT("GPU readback"), Target->GameThread_GetRenderTargetResource()->ReadPixels(Pixels) && !Pixels.IsEmpty())) return;
		TestTrue(TEXT("Non-empty frame"), Pixels.ContainsByPredicate([&](FColor P) { return P.R > Pixels[0].R + 20; }));
		if (FString(Name) == TEXT("RR48-Async.png")) BeforeHighlight = Pixels;
		if (FString(Name) == TEXT("RR48-Highlight.png"))
		{
			int32 Changed = 0;
			for (int32 I = 0; I < BeforeHighlight.Num() && I < Pixels.Num(); ++I)
				Changed += int32(Pixels[I].R) > int32(BeforeHighlight[I].R) + 32;
			AddInfo(FString::Printf(TEXT("RR48 highlight pixels=%d"), Changed));
			TestTrue(TEXT("Visible highlight"), Changed > 100);
		}
		if (FString(Name) == TEXT("RR47-UV.png")) UVReference = Pixels;
		if (FString(Name) == TEXT("RR47-UV-Repeat.png") && TestEqual(TEXT("Readback size"), Pixels.Num(), UVReference.Num()))
		{
			int32 Changed = 0;
			for (int32 I = 0; I < Pixels.Num(); ++I)
			{
				const auto& P = Pixels[I];
				const auto& Q = UVReference[I];
				if (FMath::Abs(int32(P.R)-Q.R) > 4 || FMath::Abs(int32(P.G)-Q.G) > 4) ++Changed;
			}
			AddInfo(FString::Printf(TEXT("RR-VIS-05 changed pixels above four codes: %d / %d"), Changed, Pixels.Num()));
			TestTrue(TEXT("UV phase stable after regeneration"), Changed == 0);
		}
		for (auto& Pixel : Pixels) Pixel.A = 255;
		TArray64<uint8> PNG;
		FImageUtils::PNGCompressImageArray(1600, 900, Pixels, PNG);
		TestTrue(Name, FFileHelper::SaveArrayToFile(PNG, *(Output / Name)));
		if (A->bDrawChunkBoundaries) FlushPersistentDebugLines(A->GetWorld());
	};
	if (FParse::Param(FCommandLine::Get(), TEXT("RailwayIsolatedFixture")))
	{
		auto* Procedural = LoadObject<URailwayTrackVisualDefinition>(nullptr, TEXT("/Game/Railway/Test/SYNTH_Procedural.SYNTH_Procedural"));
		auto* Imported = LoadObject<URailwayTrackVisualDefinition>(nullptr, TEXT("/Game/Railway/Test/SYNTH_Custom.SYNTH_Custom"));
		auto* Rail = Imported ? Imported->RailMesh.LoadSynchronous() : nullptr;
		if (TestNotNull(TEXT("Saved profile visual"), Procedural) && TestNotNull(TEXT("Saved converted model"), Rail)
			&& TestTrue(TEXT("Usable imported segment"), Rail->Compiled.SegmentLength >= .05 && Rail->Compiled.SegmentLength <= 50.))
		{
			// Both fixtures share the same 50 mm wide gauge faces at 14 mm depth.
			for (auto* Definition : {Procedural, Imported})
			{
				A->Visual = Definition;
				constexpr double Gauges[] = {.75, 1., 1.435, 1.668};
				for (bool Override : {false, true})
				{
					A->bOverrideGauge = Override;
					A->Preset = Override ? EPreset::Straight100m : EPreset::GaugeVariants;
					for (int32 I = 0; I < 4; ++I)
					{
						A->GaugeVariant = static_cast<ERailwaySyntheticGauge>(I);
						A->GaugeMeters = Gauges[I];
						A->Regenerate();
						Railway::Rendering::FGaugeParams Actual;
						const auto Alignment = A->Render->GetAlignment();
						if (!TestTrue(A->Status, A->Render->GetState() == ERailwayRenderState::Ready &&
							FirstChunkMesh(A) && Alignment && Railway::Rendering::DeriveGaugeParams(*Alignment, Actual)
							== Railway::Rendering::ERenderStatus::Ok)) continue;
						TestEqual(TEXT("Gauge points"), Actual.Gauge, Gauges[I], 1.e-12);
						TestEqual(TEXT("Gauge depth"), Actual.MeasurementDepth, .014, 1.e-12);
						TestEqual(TEXT("Rail centres"), Actual.CantReferenceWidth, Gauges[I] + .05,
							Definition == Imported ? 1.e-8 : 1.e-12);
						TestFalse(TEXT("No width warning"), A->Status.Contains(TEXT("Warning:")));
						AddInfo(FString::Printf(TEXT("Gauge matrix %s %s G=%.9f e=%.9f"), *Definition->GetName(),
							Override ? TEXT("override") : TEXT("preset"), Actual.Gauge, Actual.CantReferenceWidth));
					}
				}
			}
			A->bOverrideGauge = false;
			A->GaugeVariant = ERailwaySyntheticGauge::Metre;
			// Presets use G=1 m, e=1.05 m. Capture before the legacy debug overlay.
			A->Visual = Procedural;
			Capture(EPreset::Straight100m, 15, TEXT("SYNTH_ProceduralStraight.png"));
			Capture(EPreset::SynthR60, 85, TEXT("SYNTH_ProceduralCurve.png"));
			if (FParse::Param(FCommandLine::Get(), TEXT("RailwayInstances")))
			{
				TestNotNull(TEXT("Synthetic ballast"), Procedural->Trackbed.LoadSynchronous());
				Capture(EPreset::Straight100m, 15, TEXT("BED-RailHeight.png"), false, false, false, EBedView::RailHeight);
				Capture(EPreset::Straight100m, 0, TEXT("BED-Section.png"), false, false, false, EBedView::Section);
				Capture(EPreset::SynthR60, 85, TEXT("BED-Curve.png"));
				Capture(EPreset::SynthR60, 112, TEXT("BED-MultiChunk.png"), false, false, false, EBedView::Overview);
				Capture(EPreset::GradeAndCant, 58, TEXT("BED-CantPositive.png"));
				Capture(EPreset::GradeAndCant, 235, TEXT("BED-CantNegative.png"));
				auto* Standard = A->GetWorld()->SpawnActor<FPreview>();
				Standard->SetActorLocation(FVector(0,500,0));
				Standard->Visual = Procedural;
				Standard->Preset = EPreset::GaugeVariants;
				Standard->GaugeVariant = ERailwaySyntheticGauge::Standard;
				Standard->Regenerate();
				if (TestNotNull(Standard->Status, FirstChunkMesh(Standard)))
					Capture(EPreset::GaugeVariants, 15, TEXT("BED-MetreLeft-StandardRight.png"), false, false, false, EBedView::Gauges);
				Standard->Destroy();
				Capture(EPreset::Straight100m, 15, TEXT("RR-VIS-03-Foot.png"), false, true);
				TInlineComponentArray<UInstancedStaticMeshComponent*> Parts(A);
				int32 Ties = 0, Clips = 0;
				for (auto* Part : Parts)
				{
					if (Part->ComponentHasTag(TEXT("RailwaySleeper")))
					{
						Ties += Part->GetInstanceCount();
						TestTrue(TEXT("Nanite resources"), Part->GetStaticMesh()->HasValidNaniteData());
					}
					if (Part->ComponentHasTag(TEXT("RailwayFastener"))) Clips += Part->GetInstanceCount();
				}
				TestEqual(TEXT("100m sleeper count"), Ties, 161);
				TestEqual(TEXT("Paired clip assembly per rail"), Clips, 322);
				auto* Mode = IConsoleManager::Get().FindConsoleVariable(TEXT("r.Nanite.Visualize"));
				if (TestNotNull(TEXT("Nanite visualization"), Mode))
				{
					const FString Old = Mode->GetString();
					Mode->SetWithCurrentPriority(TEXT("Triangles"));
					Camera->ShowFlags.SetVisualizeNanite(true);
					Capture(EPreset::Straight100m, 15, TEXT("RR-GPU-03.png"));
					Camera->ShowFlags.SetVisualizeNanite(false);
					Mode->SetWithCurrentPriority(*Old);
				}
				for (bool Hierarchical : {false, true})
				{
					A->bUseHISM = Hierarchical;
					A->SleeperSpacingOverrideMeters = .7;
					Capture(EPreset::Curve1km, 200, Hierarchical ? TEXT("HISM.png") : TEXT("ISM.png"));
				}
				A->bUseHISM = false;
				A->SleeperSpacingOverrideMeters = 0;
			}
			A->Visual = Imported;
			Capture(EPreset::Straight100m, 15, TEXT("SYNTH_ImportedStraight.png"));
			Capture(EPreset::SynthR60, 85, TEXT("SYNTH_ImportedCurve.png"));
			Capture(EPreset::GradeAndCant, 58, TEXT("SYNTH_ImportedCant.png"));
			if (FParse::Param(FCommandLine::Get(), TEXT("RailwayInstances")))
			{
				Capture(EPreset::GradeAndCant, 100, TEXT("RR-VIS-03-Crest.png"));
				Capture(EPreset::GradeAndCant, 200, TEXT("RR-VIS-03-Sag.png"));
				Capture(EPreset::Curve1km, 250, TEXT("RR-VIS-03-Clothoid.png"));
			}
			const double Length = Rail->Compiled.SegmentLength;
			const double Boundary = FMath::CeilToDouble(12. / Length) * Length;
			Capture(EPreset::Straight100m, Boundary, TEXT("SYNTH_ImportedSegmentSeam.png"), false, true);
			Capture(EPreset::Curve1km, 200, TEXT("SYNTH_ImportedChunkSeam.png"), false, true);
			auto* Other = A->GetWorld()->SpawnActor<FPreview>();
			Other->SetActorLocation(FVector(0,500,0));
			Other->Preset = EPreset::Straight100m;
			Other->Visual = Procedural;
			Other->Regenerate();
			if (TestNotNull(Other->Status, FirstChunkMesh(Other)))
				Capture(EPreset::Straight100m, 15, TEXT("SYNTH_Comparison_CustomLeft_ProfileRight.png"), false, false, true);
			Other->Destroy();
		}
		A->Visual.Reset();
	}
	for (const TCHAR* Variant : {TEXT("1000_Ballast"), TEXT("1435_Ballast"), TEXT("1000_CustomRail"),
		TEXT("1435_CustomRail"), TEXT("1435_Slab"), TEXT("1000_NoBed"), TEXT("1000_Ballast_Wood"), TEXT("1435_Ballast_Concrete")})
	{
		const FString Name = FString(TEXT("DA_SYNTH_TrackVisual_")) + Variant;
		const FString Path = TEXT("/RailwaySDK/Examples/Track/Visuals/") + Name + TEXT(".") + Name;
		auto* Visual = LoadObject<URailwayTrackVisualDefinition>(nullptr, *Path);
		if (!TestNotNull(Path, Visual)) continue;
		const bool Standard = Name.Contains(TEXT("1435"));
		A->GaugeVariant = Standard ? ERailwaySyntheticGauge::Standard : ERailwaySyntheticGauge::Metre;
		A->Visual = Visual;
		Capture(EPreset::GaugeVariants, 15, *(Name + TEXT(".png")), false, false, false, EBedView::Example);
		const auto Alignment = A->Render->GetAlignment();
		Railway::Rendering::FGaugeParams Actual;
		if (!TestTrue(A->Status, A->Status.Contains(Name) && A->Status.StartsWith(TEXT("Ready")) &&
			!A->Status.Contains(TEXT("Warning:")) && Alignment && Railway::Rendering::DeriveGaugeParams(*Alignment, Actual)
			== Railway::Rendering::ERenderStatus::Ok)) continue;
		const double Gauge = Standard ? 1.435 : 1.;
		TestEqual(TEXT("Example gauge"), Actual.Gauge, Gauge, 1.e-12);
		TestEqual(TEXT("Example depth"), Actual.MeasurementDepth, .014, 1.e-12);
		TestEqual(TEXT("Example cant width"), Actual.CantReferenceWidth, Gauge + .05, 1.e-8);
		TestEqual(TEXT("Bed"), A->Status.Contains(TEXT("trackbed visible")), !Name.EndsWith(TEXT("NoBed")));
		TestEqual(TEXT("Rail source"), A->Status.Contains(TEXT("Custom Static Mesh")), Name.EndsWith(TEXT("CustomRail")));
		auto* Tie = Visual->Sleeper.LoadSynchronous();
		auto* Clip = Visual->Fasteners.IsEmpty() ? nullptr : Visual->Fasteners[0].LoadSynchronous();
		if (!TestTrue(TEXT("Assembly references"), Tie && !Tie->Meshes.IsEmpty() && Clip)) continue;
		auto* TieMesh = Tie->Meshes[0].LoadSynchronous();
		auto* ClipMesh = Clip->Mesh.LoadSynchronous();
		TArray<FVector> Ties, Clips;
		for (auto* Part : TInlineComponentArray<UInstancedStaticMeshComponent*>(A))
		{
			if (Part->GetStaticMesh() != TieMesh && Part->GetStaticMesh() != ClipMesh) continue;
			auto& Positions = Part->GetStaticMesh() == TieMesh ? Ties : Clips;
			for (int32 I = 0; I < Part->GetInstanceCount(); ++I)
			{
				FTransform Transform;
				if (TestTrue(TEXT("World transform"), Part->GetInstanceTransform(I, Transform, true)))
					Positions.Add(Transform.GetLocation());
			}
		}
		TestEqual(TEXT("100 m including both endpoints"), Ties.Num(), 161);
		TestEqual(TEXT("Two assemblies per sleeper"), Clips.Num(), 2 * Ties.Num());
		// Straight, level preview. Mesh origins are the seat centres in centimetres.
		auto HasSeat = [](const TArray<FVector>& Positions, FVector Expected)
		{
			return Positions.ContainsByPredicate([Expected](FVector P) { return P.Equals(Expected, .01); });
		};
		for (int32 I = 0; I <= 160; ++I)
		{
			const FVector Centre(I * 62.5, 0, -10);
			const FVector Offset(0, Actual.CantReferenceWidth * 50., 0);
			if (!TestTrue(TEXT("Sleeper and both rail seats"), HasSeat(Ties, Centre) &&
				HasSeat(Clips, Centre - Offset) && HasSeat(Clips, Centre + Offset))) break;
		}
		AddInfo(FString::Printf(TEXT("%s e=%.9f sleepers=%d clips=%d"), *A->Status, Actual.CantReferenceWidth, Ties.Num(), Clips.Num()));
	}
	A->GaugeVariant = ERailwaySyntheticGauge::Metre;
	A->Visual = LoadObject<URailwayTrackVisualDefinition>(nullptr,
		TEXT("/RailwaySDK/Examples/Track/Visuals/DA_SYNTH_TrackVisual_1000_Ballast.DA_SYNTH_TrackVisual_1000_Ballast"));
	A->bStreaming = A->bUseViewStation = true;
	A->LoadDistanceMeters = 150;
	A->UnloadDistanceMeters = 200;
	Capture(EPreset::Straight10km, 200, TEXT("RR48-Sync.png"));
	A->bAsyncGeneration = true;
	A->ViewStationMeters = 5000;
	A->Regenerate();
	Capture(EPreset::Straight10km, 5000, TEXT("RR48-Long.png"), false, false, false, EBedView::Overview);
	Capture(EPreset::Straight10km, 200, TEXT("RR48-Async.png"));
	const FRailwayStationRange Highlight[] = {{198,202}};
	A->Render->SetHighlightRanges(Highlight);
	{
		TInlineComponentArray<UStaticMeshComponent*> Live(A);
		for (auto* Part : Live)
		{
			TestNotNull(TEXT("Overlay loaded"), Part->GetOverlayMaterial());
			if (auto* Instances = Cast<UInstancedStaticMeshComponent>(Part))
				TestEqual(TEXT("Highlight distance per instance"), Instances->NumCustomDataFloats, 1);
		}
	}
	Capture(EPreset::Straight10km, 200, TEXT("RR48-Highlight.png"));
	A->Render->SetHighlightRanges({});
	A->bDebugOnlyWhenSelected = false;
	A->bDrawDebugGeometry = A->bDrawChunkBoundaries = true;
	Capture(EPreset::Straight10km, 400, TEXT("RR48-Debug.png"), false, false, false, EBedView::Overview);
	A->bDrawDebugGeometry = A->bDrawChunkBoundaries = false;
	Capture(EPreset::Straight10km, 850, TEXT("RR48-Move.png"));
	A->CopyPresetToInline();
	TArray<TWeakObjectPtr<UStaticMeshComponent>> BeforeEdit;
	{
		TInlineComponentArray<UStaticMeshComponent*> Parts(A);
		for (auto* Part : Parts)
			if (!Part->IsA<UInstancedStaticMeshComponent>() && A->Render->FindChunkForComponent(Part) >= 0)
				BeforeEdit.Add(Part);
	}
	// Local synthetic cant ramp, with both endpoints inside chunk 4.
	auto& Points = A->Alignment.CantPoints;
	Points.InsertDefaulted(1, 3);
	Points[1].StationMeters = 810;
	Points[2].StationMeters = 850;
	Points[2].CantMeters = .04;
	Points[3].StationMeters = 890;
	A->Regenerate();
	Capture(EPreset::Straight10km, 850, TEXT("RR48-Refresh.png"));
	A->Source = ERailwayPreviewSource::Preset;
	int32 Replaced = 0;
	for (const auto& Part : BeforeEdit)
		if (!Part.IsValid()) ++Replaced;
	AddInfo(FString::Printf(TEXT("RR48 cant edit replaced=%d previous=%d"), Replaced, BeforeEdit.Num()));
	TestEqual(TEXT("Only local cant chunk replaced"), Replaced, 1);
	A->bStreaming = A->bUseViewStation = A->bAsyncGeneration = false;
	Capture(EPreset::GaugeVariants, 15, TEXT("RR47-Assembly.png"), false, false, false, EBedView::RailHeight);
	Capture(EPreset::GaugeVariants, 15, TEXT("RR47-Head.png"), false, true);
	Capture(EPreset::SynthR60, 85, TEXT("RR47-Cant.png"));
	Capture(EPreset::Curve1km, 200, TEXT("RR47-Chunks.png"), false, false, false, EBedView::Overview);
	for (int32 Level = 0; Level < 3; ++Level)
	{
		A->DebugForcedLod = Level;
		Capture(EPreset::Curve1km, 200, *FString::Printf(TEXT("RR47-LOD%d.png"), Level));
	}
	A->DebugForcedLod = -1;
	bMixedLods = true;
	Capture(EPreset::Curve1km, 200, TEXT("RR47-Mixed.png"), false, true);
	bMixedLods = false;
	A->SurfaceDebug = ERailwaySurfaceDebug::UV;
	Capture(EPreset::Curve1km, 200, TEXT("RR47-UV.png"));
	Capture(EPreset::Curve1km, 200, TEXT("RR47-UV-Repeat.png"));
	Capture(EPreset::Curve1km, 15, TEXT("RR47-UV-Start.png"));
	Capture(EPreset::Curve1km, 985, TEXT("RR47-UV-End.png"));
	A->SurfaceDebug = ERailwaySurfaceDebug::Regions;
	Capture(EPreset::GaugeVariants, 15, TEXT("RR47-Regions.png"), false, true);
	A->SurfaceDebug = ERailwaySurfaceDebug::Off;
	A->Visual.Reset();
	A->GaugeVariant = ERailwaySyntheticGauge::Metre;
	Capture(EPreset::Straight100m, 15, TEXT("Straight100m.png"));
	Capture(EPreset::Curve1km, 320, TEXT("Curve1km.png"));
	Capture(EPreset::GradeAndCant, 58, TEXT("GradeAndCant.png"));
	Capture(EPreset::SynthR60, 76, TEXT("SynthR60.png"));
	Capture(EPreset::SynthR60, 76, TEXT("Overlay.png"), true);
	Sun->DestroyComponent();
	Camera->DestroyComponent();
	A->Destroy();
	return true;
}
#endif
