#if WITH_DEV_AUTOMATION_TESTS && !UE_BUILD_SHIPPING
#include "Misc/AutomationTest.h"
#include "AlignmentBuilderTests.inl"
#include "TrackUnreal/RailwayTrackDebugDraw.h"
#include "Components/LineBatchComponent.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "ImageUtils.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/KismetRenderingLibrary.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"

namespace Railway::Track::Tests
{
static bool CaptureJ1(UWorld* World)
{
	constexpr int32 Width = 3200, Height = 1100;
	auto* Target = NewObject<UTextureRenderTarget2D>(World);
	Target->RenderTargetFormat = RTF_RGBA8;
	Target->ClearColor = FLinearColor::Black;
	Target->InitAutoFormat(Width, Height);
	Target->UpdateResourceImmediate();

	auto* Camera = NewObject<USceneCaptureComponent2D>(World);
	Camera->bCaptureEveryFrame = false;
	Camera->bCaptureOnMovement = false;
	Camera->TextureTarget = Target;
	Camera->CaptureSource = SCS_FinalColorLDR;
	Camera->ProjectionType = ECameraProjectionMode::Orthographic;
	Camera->OrthoWidth = 40000.f;
	Camera->ShowFlags.SetAtmosphere(false);
	Camera->ShowFlags.SetFog(false);
	Camera->ShowFlags.SetAntiAliasing(false);
	Camera->ShowFlags.SetPostProcessing(false);
	const FRotator View(-64, -90, 0);
	Camera->SetWorldLocationAndRotation(FVector(17300, 4900, 1370) - View.Vector() * 25000, View);
	Camera->RegisterComponentWithWorld(World);
	ON_SCOPE_EXIT { Camera->UnregisterComponent(); };
	World->SendAllEndOfFrameUpdates();
	Camera->CaptureScene();

	TArray<FColor> Pixels;
	if (!UKismetRenderingLibrary::ReadRenderTarget(World, Target, Pixels) || Pixels.Num() != Width * Height)
		return false;
	int32 Coloured = 0;
	for (FColor& Pixel : Pixels)
	{
		Pixel.A = 255;
		if (FMath::Abs(int32(Pixel.R) - Pixel.G) > 40 ||
			FMath::Abs(int32(Pixel.B) - Pixel.G) > 40) ++Coloured;
	}
	TArray64<uint8> PNG;
	FImageUtils::PNGCompressImageArray(Width, Height, Pixels, PNG);
	return !PNG.IsEmpty() && FFileHelper::SaveArrayToFile(PNG, *(FPaths::ProjectSavedDir() / TEXT("RailwayTrack-J1.png")))
		&& Coloured > 1000;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayDebugJ1, "Railway.Track.Debug.J1",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRailwayDebugJ1::RunTest(const FString&)
{
	using T = EHorizontalElementType;
	auto D = BuilderFixture(370);
	D.Horizontal = {{{1,5},T::Straight,100,0,0,{},0},{{1,4},T::Clothoid,60,0,.005,{},0},
		{{1,3},T::Arc,50,.005,.005,{},0},{{1,2},T::Clothoid,60,.005,0,{},0},{{1,1},T::Straight,100,0,0,{},0}};
	D.Profile = {{0,10,0},{370,17.4,0}};
	D.Cant = {{0,0},{100,0},{160,.055},{210,.055},{270,0},{370,0}};
	FTrackBuildReport Report;
	const auto Alignment = FTrackAlignmentBuilder::Build(D, {}, Report);
	if (!TestTrue(TEXT("J1 builds"), bool(Alignment))) return false;

	UWorld* World = UWorld::CreateWorld(EWorldType::EditorPreview, false);
	if (!TestNotNull(TEXT("Transient preview world"), World)) return false;
	ON_SCOPE_EXIT { World->DestroyWorld(false); };
	const FTrackVec3 Query{185,4,16};
	TArray<IConsoleVariable*> Layers;
	const FName Tag(TEXT("RailwayTrackJ1Test"));
	ON_SCOPE_EXIT
	{
		for (auto* Layer : Layers) Layer->Unset(ECVF_SetByTemp, Tag);
	};
	for (const TCHAR* Name : {TEXT("Centreline"), TEXT("Rails"), TEXT("Boundaries"), TEXT("Frames"),
		TEXT("Projection"), TEXT("Curvature"), TEXT("Cant")})
	{
		const FString Path = FString(TEXT("Railway.Track.Debug.")) + Name;
		auto* Layer = IConsoleManager::Get().FindConsoleVariable(*Path);
		if (!TestNotNull(*Path, Layer)) return false;
		Layers.Add(Layer);
		Layer->Set(Layers.Num() <= 5 ? 1 : 0, ECVF_SetByTemp, Tag);
	}
	FTransform Scaled = FTransform::Identity;
	Scaled.SetScale3D(FVector(1.001,1,1));
	TestEqual(TEXT("Invalid placement suppressed"), Unreal::DrawTrackDebug(World, *Alignment, Scaled), 0);
	const int32 Count = Unreal::DrawTrackDebug(World, *Alignment, FTransform::Identity, &Query, 5.f);
	TestTrue(TEXT("J1 draws debug lines"), Count > 0);
	int32 Buffered = 0;
	for (auto Type : {UWorld::ELineBatcherType::World, UWorld::ELineBatcherType::WorldPersistent})
	{
		if (const auto* Batch = World->GetLineBatcher(Type)) Buffered += Batch->BatchedLines.Num();
	}
	TestEqual(TEXT("World received the requested debug lines"), Buffered, Count);
	if (FParse::Param(FCommandLine::Get(), TEXT("RailwayTrackCapture")))
		TestTrue(TEXT("J1 colour capture"), CaptureJ1(World));
	for (auto* Layer : Layers) Layer->Set(0, ECVF_SetByTemp, Tag);
	TestEqual(TEXT("All layers off"), Unreal::DrawTrackDebug(World, *Alignment, FTransform::Identity, &Query), 0);
	for (auto* Layer : Layers)
	{
		Layer->Set(1, ECVF_SetByTemp, Tag);
		TestTrue(TEXT("Isolated layer draws lines"), Unreal::DrawTrackDebug(World, *Alignment, FTransform::Identity, &Query) > 0);
		Layer->Set(0, ECVF_SetByTemp, Tag);
	}
	return !HasAnyErrors();
}
}
#endif
