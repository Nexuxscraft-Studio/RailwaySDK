#include "CoreMinimal.h"
#include "Components/DecalComponent.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Components/StaticMeshComponent.h"
#include "Editor.h"
#include "Engine/DecalActor.h"
#include "Engine/DirectionalLight.h"
#include "Engine/SceneCapture2D.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/Texture2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "FileHelpers.h"
#include "GlobalShader.h"
#include "ImageUtils.h"
#include "Landscape.h"
#include "LandscapeComponent.h"
#include "LandscapeEditLayer.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionConstant3Vector.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "PostProcess/PostProcessMaterialInputs.h"
#include "PrimitiveSceneProxy.h"
#include "Serialization/ObjectWriter.h"
#include "ScreenPass.h"
#include "SceneTexturesConfig.h"
#include "SceneViewExtension.h"
#include "ShaderCompiler.h"
#include "TextureResource.h"
PRAGMA_DISABLE_EXPERIMENTAL_WARNINGS
#include "LandscapeEditorSubsystem.h"
#include "PrimitiveSceneInfo.h"

class FProbeOverlayPS : public FGlobalShader
{
	DECLARE_GLOBAL_SHADER(FProbeOverlayPS);
	SHADER_USE_PARAMETER_STRUCT(FProbeOverlayPS, FGlobalShader);
	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_STRUCT_REF(FViewUniformShaderParameters, View)
		SHADER_PARAMETER_STRUCT_INCLUDE(FSceneTextureShaderParameters, SceneTextures)
		SHADER_PARAMETER_RDG_TEXTURE(Texture2D, SceneColorTexture)
		SHADER_PARAMETER_TEXTURE(Texture2D, ImageryTexture)
		SHADER_PARAMETER_SAMPLER(SamplerState, ImagerySampler)
		SHADER_PARAMETER(FVector3f, RouteAxisX)
		SHADER_PARAMETER(FVector3f, RouteAxisY)
		SHADER_PARAMETER(FVector2f, CameraInDomainM)
		SHADER_PARAMETER(float, DomainSizeM)
		SHADER_PARAMETER(float, Opacity)
		SHADER_PARAMETER(uint32, StencilValue)
		SHADER_PARAMETER(float, DepthTolerance)
		RENDER_TARGET_BINDING_SLOTS()
	END_SHADER_PARAMETER_STRUCT()
	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& P) { return IsFeatureLevelSupported(P.Platform, ERHIFeatureLevel::SM5); }
};
IMPLEMENT_GLOBAL_SHADER(FProbeOverlayPS, "/Probe/Overlay.usf", "MainPS", SF_Pixel);

struct FOverlayState { FTransform RouteToWorld; FVector2D DomainMinM; double DomainM = 0; float Opacity = 0; float Tolerance = 1e-6f; FTextureRHIRef Texture; };
class FProbeOverlay : public FSceneViewExtensionBase
{
public:
	FOverlayState S; // written while the render thread is flushed
	FProbeOverlay(const FAutoRegister& A) : FSceneViewExtensionBase(A) {}
	virtual void SubscribeToPostProcessingPass(EPostProcessingPass Pass, const FSceneView& View, FPostProcessingPassDelegateArray& Out, bool) override
	{
		if (Pass == EPostProcessingPass::Tonemap && S.Texture && S.Opacity > 0)
			Out.Add(FPostProcessingPassDelegate::CreateRaw(this, &FProbeOverlay::Render));
	}
	FScreenPassTexture Render(FRDGBuilder& G, const FSceneView& View, const FPostProcessMaterialInputs& In)
	{
		const FScreenPassTexture Color = FScreenPassTexture::CopyFromSlice(G, In.GetInput(EPostProcessMaterialInput::SceneColor));
		FScreenPassRenderTarget Out = In.OverrideOutput;
		if (!Out.IsValid()) Out = FScreenPassRenderTarget::CreateFromInput(G, Color, View.GetOverwriteLoadAction(), TEXT("ProbeOverlay"));
		auto* P = G.AllocParameters<FProbeOverlayPS::FParameters>();
		P->View = View.ViewUniformBuffer;
		P->SceneTextures = In.SceneTextures;
		P->SceneColorTexture = Color.Texture;
		P->ImageryTexture = S.Texture;
		P->ImagerySampler = TStaticSamplerState<SF_Point, AM_Clamp, AM_Clamp>::GetRHI();
		// Large coordinates cancel here in double precision; the shader only sees camera-relative floats.
		const FVector Cam = S.RouteToWorld.InverseTransformPosition(-View.ViewMatrices.GetPreViewTranslation()) * 0.01;
		P->RouteAxisX = FVector3f(S.RouteToWorld.GetUnitAxis(EAxis::X));
		P->RouteAxisY = FVector3f(S.RouteToWorld.GetUnitAxis(EAxis::Y));
		P->CameraInDomainM = FVector2f(Cam.X - S.DomainMinM.X, Cam.Y - S.DomainMinM.Y);
		P->DomainSizeM = S.DomainM;
		P->Opacity = S.Opacity;
		P->StencilValue = 77;
		P->DepthTolerance = S.Tolerance;
		P->RenderTargets[0] = Out.GetRenderTargetBinding();
		TShaderMapRef<FProbeOverlayPS> PS(GetGlobalShaderMap(View.GetFeatureLevel()));
		AddDrawScreenPass(G, RDG_EVENT_NAME("ProbeOverlay"), View, FScreenPassTextureViewport(Out), FScreenPassTextureViewport(Color), PS, P);
		return MoveTemp(Out);
	}
};

static FColor Pattern(double X, double Y)
{
	auto Frac = [](double V) { return uint8(FMath::Clamp(FMath::FloorToInt((V / 8 - FMath::Floor(V / 8)) * 256), 0, 255)); };
	return FColor(Frac(X), Frac(Y), uint8(((FMath::FloorToInt(X / 8) + 3 * FMath::FloorToInt(Y / 8)) & 7) * 32 + 16));
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRenderProbe, "Probe.Render", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRenderProbe::RunTest(const FString&)
{
	const FString OutDir = FPaths::ProjectSavedDir() / TEXT("ProbeOut");
	auto Set = [](const TCHAR* N, const TCHAR* V) { if (auto* C = IConsoleManager::Get().FindConsoleVariable(N)) C->Set(V, ECVF_SetByConsole); };
	Set(TEXT("r.AntiAliasingMethod"), TEXT("0")); Set(TEXT("r.CustomDepth"), TEXT("3")); Set(TEXT("r.DynamicGlobalIlluminationMethod"), TEXT("0")); Set(TEXT("r.ReflectionMethod"), TEXT("0"));
	UWorld* World = UEditorLoadingAndSavingUtils::NewBlankMap(false);
	auto MakeMaterial = [](FLinearColor Color, EMaterialDomain Domain, EMaterialDecalResponse Response)
	{
		auto* M = NewObject<UMaterial>(GetTransientPackage(), NAME_None, RF_Transient);
		M->MaterialDomain = Domain; M->MaterialDecalResponse = Response;
		if (Domain == MD_DeferredDecal) M->BlendMode = BLEND_Translucent;
		auto* E = NewObject<UMaterialExpressionConstant3Vector>(M); E->Constant = Color;
		M->GetExpressionCollection().AddExpression(E);
		M->GetEditorOnlyData()->BaseColor.Connect(0, E);
		M->PostEditChange();
		return M;
	};
	auto* MatA = MakeMaterial(FLinearColor(.15f, .3f, .1f), MD_Surface, MDR_ColorNormalRoughness);
	auto* MatB = MakeMaterial(FLinearColor(.15f, .3f, .1f), MD_Surface, MDR_None);
	auto* DecalMat = MakeMaterial(FLinearColor(1, 0, 1), MD_DeferredDecal, MDR_ColorNormalRoughness);

	// Route anchor far from the world origin and rotated.
	const FTransform Anchor(FRotator(0, 33.7, 0), FVector(2.3e6, -1.7e6, 12000));
	const int32 Quads = 126; const double Half = 63;
	auto* LE = GEditor->GetEditorSubsystem<ULandscapeEditorSubsystem>();
	const double ScaleZ = 12.8; // 10 cm steps are irrelevant: 0.1 cm per unit
	ALandscape* L = LE->CreateLandscape(Anchor.GetLocation(), Anchor.Rotator(), FVector(100, 100, ScaleZ), FIntPoint(2, 2), 1, 63, MatA, 1);
	if (!TestNotNull(TEXT("landscape"), L)) return false;
	TArray<double> H; H.SetNum((Quads + 1) * (Quads + 1));
	for (int32 J = 0; J <= Quads; ++J) for (int32 I = 0; I <= Quads; ++I)
		H[J * (Quads + 1) + I] = Anchor.GetLocation().Z + 100 * (5 * FMath::Sin(I * .09) * FMath::Cos(J * .07) + .04 * I);
	LE->SetHeightmapData(L, L->GetEditLayers()[0]->GetLayerName(), H);
	L->MaxLODLevel = 0;
	L->ForceUpdateLayersContent(); 
	for (ULandscapeComponent* C : L->LandscapeComponents) C->MarkRenderStateDirty();
	auto* Sun = World->SpawnActor<ADirectionalLight>(FVector::ZeroVector, FRotator(-50, 20, 0)); Sun->SetMobility(EComponentMobility::Movable);
	auto* Box = World->SpawnActor<AStaticMeshActor>(Anchor.TransformPosition(FVector(500, 300, 900)), Anchor.Rotator());
	Box->SetMobility(EComponentMobility::Movable);
	Box->GetStaticMeshComponent()->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube")));
	Box->SetActorScale3D(FVector(8, 8, 8));

	const int32 W = 1024, Hh = 768;
	auto* RT = NewObject<UTextureRenderTarget2D>(); RT->RenderTargetFormat = RTF_RGBA8; RT->bForceLinearGamma = true; RT->InitAutoFormat(W, Hh); RT->UpdateResourceImmediate(true);
	auto* Cap = World->SpawnActor<ASceneCapture2D>(); auto* C = Cap->GetCaptureComponent2D();
	C->bCaptureEveryFrame = false; C->bCaptureOnMovement = false; C->CaptureSource = SCS_FinalColorLDR; C->TextureTarget = RT; C->FOVAngle = 70;
	C->PostProcessSettings.bOverride_AutoExposureMethod = true; C->PostProcessSettings.AutoExposureMethod = AEM_Manual;
	C->PostProcessSettings.bOverride_AutoExposureApplyPhysicalCameraExposure = true; C->PostProcessSettings.AutoExposureApplyPhysicalCameraExposure = false;
	const FVector Eye = Anchor.TransformPosition(FVector(-5200, -4300, 5200));
	const FRotator Look = (Anchor.TransformPosition(FVector(300, 200, 0)) - Eye).Rotation();
	Cap->SetActorLocationAndRotation(Eye, Look);

	const int32 N = 2048; const double DomainM = 128; const FVector2D DomainMin(-64, -64);
	auto* Tex = UTexture2D::CreateTransient(N, N, PF_B8G8R8A8);
	Tex->SRGB = false; Tex->Filter = TF_Nearest; Tex->NeverStream = true;
	{
		auto* D = static_cast<FColor*>(Tex->GetPlatformData()->Mips[0].BulkData.Lock(LOCK_READ_WRITE));
		for (int32 J = 0; J < N; ++J) for (int32 I = 0; I < N; ++I) D[J * N + I] = Pattern(DomainMin.X + (I + .5) * DomainM / N, DomainMin.Y + (J + .5) * DomainM / N);
		Tex->GetPlatformData()->Mips[0].BulkData.Unlock(); Tex->UpdateResource();
	}
	if (GShaderCompilingManager) GShaderCompilingManager->FinishAllCompilation();
	FlushRenderingCommands();
	auto Overlay = FSceneViewExtensions::NewExtension<FProbeOverlay>();
	Overlay->S.RouteToWorld = Anchor; Overlay->S.DomainMinM = DomainMin; Overlay->S.DomainM = DomainM; Overlay->S.Texture = Tex->GetResource()->TextureRHI;
	auto Shot = [&](const TCHAR* Name)
	{
		World->SendAllEndOfFrameUpdates();
		if (GShaderCompilingManager) GShaderCompilingManager->FinishAllCompilation();
		TArray<FColor> Px;
		for (int32 K = 0; K < 3; ++K) { C->CaptureScene(); FlushRenderingCommands(); }
		RT->GameThread_GetRenderTargetResource()->ReadPixels(Px);
		for (FColor& P : Px) P.A = 255;
		TArray64<uint8> Png; FImageUtils::PNGCompressImageArray(W, Hh, Px, Png);
		FFileHelper::SaveArrayToFile(Png, *(OutDir / Name + TEXT(".png")));
		return Px;
	};
	// Ground truth per pixel by CPU deprojection and collision trace.
	enum EHit { None, Ground, BoxHit }; TArray<uint8> Kind; TArray<FVector2D> Route; Kind.SetNumZeroed(W * Hh); Route.SetNum(W * Hh);
	const double T = FMath::Tan(FMath::DegreesToRadians(35.));
	int32 GroundN = 0, BoxN = 0;
	for (int32 Y = 0; Y < Hh; ++Y) for (int32 X = 0; X < W; ++X)
	{
		const FVector Dir = Look.RotateVector(FVector(1, (2 * (X + .5) / W - 1) * T, -(2 * (Y + .5) / Hh - 1) * T * Hh / W)).GetSafeNormal();
		FHitResult Hit;
		if (!World->LineTraceSingleByChannel(Hit, Eye, Eye + Dir * 1e6, ECC_Visibility)) continue;
		const FVector R = Anchor.InverseTransformPosition(Hit.ImpactPoint) * .01;
		Route[Y * W + X] = FVector2D(R.X, R.Y);
		if (Hit.GetActor() == Box) { Kind[Y * W + X] = BoxHit; ++BoxN; } else { Kind[Y * W + X] = Ground; ++GroundN; }
	}
	AddInfo(FString::Printf(TEXT("RENDER landscape pixels %d, box pixels %d, RHI %s, Substrate=1, DBuffer=%d"), GroundN, BoxN, GDynamicRHI->GetName(), IConsoleManager::Get().FindConsoleVariable(TEXT("r.DBuffer"))->GetInt()));
	auto Diff = [&](const TArray<FColor>& A, const TArray<FColor>& B, int32 K) { double S = 0; int64 M = 0; int32 Mx = 0; for (int32 I = 0; I < A.Num(); ++I) if (Kind[I] == K) { const int32 D = FMath::Abs(A[I].R - B[I].R) + FMath::Abs(A[I].G - B[I].G) + FMath::Abs(A[I].B - B[I].B); S += D / 3.; ++M; Mx = FMath::Max(Mx, D); } return FString::Printf(TEXT("mean %.3f max(sum rgb) %d /255"), M ? S / M : 0., Mx); };

	Shot(TEXT("0_warmup"));
	const auto Base = Shot(TEXT("0_base"));
	const auto Base2 = Shot(TEXT("0_base_repeat"));
	AddInfo(TEXT("RENDER repeatability, landscape: ") + Diff(Base, Base2, Ground));
	// Transient mask: component render state only.
	bool bProxyOnly = false;
	auto Mask = [&](bool On)
	{
		World->SendAllEndOfFrameUpdates();
		for (ULandscapeComponent* Lc : L->LandscapeComponents)
		{
			if (!bProxyOnly) { Lc->SetCustomDepthStencilValue(On ? 77 : 0); Lc->SetRenderCustomDepth(On); continue; }
			// The scene proxy copies the values; the component gets its own values back and stays unchanged on disk.
			const bool Old = Lc->bRenderCustomDepth; const int32 OldValue = Lc->CustomDepthStencilValue;
			Lc->bRenderCustomDepth = On; Lc->CustomDepthStencilValue = On ? 77 : 0;
			Lc->RecreateRenderState_Concurrent();
			Lc->bRenderCustomDepth = Old; Lc->CustomDepthStencilValue = OldValue;
		}
		FlushRenderingCommands();
	};
	auto Bytes = [&] { TArray<uint8> B; FObjectWriter W(L->LandscapeComponents[0], B); return B; };
	const auto CleanBytes = Bytes();
	const UMaterialInterface* MatBefore = L->LandscapeMaterial;
	L->GetPackage()->SetDirtyFlag(false);
	Mask(true);
	AddInfo(FString::Printf(TEXT("RENDER package dirty after enabling mask: %d, landscape material unchanged: %d"), L->GetPackage()->IsDirty(), MatBefore == L->LandscapeMaterial));
	auto Accuracy = [&](const TArray<FColor>& Px, const TCHAR* What)
	{
		TArray<double> Err; int32 Painted = 0, Outside = 0;
		for (int32 I = 0; I < Px.Num(); ++I)
		{
			if (Kind[I] != Ground) continue;
			const FVector2D R = Route[I];
			if (R.GetAbsMax() > 62) { ++Outside; continue; }
			const FColor E = Pattern(R.X, R.Y);
			auto Wrap = [](int32 D) { D = FMath::Abs(D); return FMath::Min(D, 256 - D) * 8. / 256; };
			Err.Add(FMath::Sqrt(FMath::Square(Wrap(E.R - Px[I].R)) + FMath::Square(Wrap(E.G - Px[I].G))));
			Painted += FMath::Abs(int32(E.B) - Px[I].B) <= 2;
		}
		Err.Sort();
		AddInfo(FString::Printf(TEXT("RENDER %s position error over %d px: median %.4f m, p99 %.4f m, max %.4f m; coarse cell equal %.3f %%"), What, Err.Num(), Err[Err.Num() / 2], Err[int64(Err.Num()) * 99 / 100], Err.Last(), 100. * Painted / Err.Num()));
	};
	Overlay->S.Opacity = 1; const auto Full = Shot(TEXT("1_overlay_100"));
	Accuracy(Full, TEXT("material A 100%"));
	AddInfo(TEXT("RENDER overlay 100 % change on the box above ground: ") + Diff(Base, Full, BoxHit));
	Overlay->S.Opacity = .5f; const auto HalfShot = Shot(TEXT("1_overlay_50"));
	{
		double S = 0; int32 M = 0, Mx = 0; for (int32 I = 0; I < HalfShot.Num(); ++I) if (Kind[I] == Ground && Route[I].GetAbsMax() < 62) { const int32 D = FMath::Abs(HalfShot[I].G - (Base[I].G + Full[I].G) / 2); S += D; ++M; Mx = FMath::Max(Mx, D); }
		AddInfo(FString::Printf(TEXT("RENDER opacity 50 %% vs average of 0 and 100 %%: mean %.3f max %d /255"), S / M, Mx));
	}
	Overlay->S.Opacity = 0; const auto Off = Shot(TEXT("1_overlay_off"));
	AddInfo(TEXT("RENDER overlay off vs base, landscape: ") + Diff(Base, Off, Ground));
	// Same measurement on a landscape material that ignores decals.
	FlushRenderingCommands();
	auto SetMat = [&](UMaterialInterface* M) { L->LandscapeMaterial = M; FPropertyChangedEvent E(ALandscapeProxy::StaticClass()->FindPropertyByName(TEXT("LandscapeMaterial"))); L->PostEditChangeProperty(E); Mask(true); };
	SetMat(MatB);
	const auto BaseB = Shot(TEXT("2_base_materialB"));
	Overlay->S.Opacity = 1; const auto FullB = Shot(TEXT("2_overlay_materialB"));
	Accuracy(FullB, TEXT("material B (Decal Response None) 100%"));
	Overlay->S.Opacity = 0;
	AddInfo(FString::Printf(TEXT("RENDER component-level mask changes the serialized component: %d"), Bytes() != CleanBytes));
	Mask(false); World->SendAllEndOfFrameUpdates(); FlushRenderingCommands();
	Overlay->S.Opacity = 1; const auto NoMask = Shot(TEXT("4_overlay_mask_off"));
	AddInfo(TEXT("RENDER overlay 100 % without mask, landscape change: ") + Diff(BaseB, NoMask, Ground));
	bProxyOnly = true; const auto Before = Bytes(); L->GetPackage()->SetDirtyFlag(false); Mask(true);
	AddInfo(FString::Printf(TEXT("RENDER package dirty after proxy-only mask: %d"), L->GetPackage()->IsDirty()));
	const auto ProxyShot = Shot(TEXT("4_overlay_proxy_mask"));
	AddInfo(FString::Printf(TEXT("RENDER proxy-only mask changes the serialized component: %d"), Bytes() != Before));
	Accuracy(ProxyShot, TEXT("proxy-only mask 100%"));
	Mask(false); Overlay->S.Opacity = 0;
	AddInfo(TEXT("RENDER mask removed and pass off vs base, landscape: ") + Diff(BaseB, Shot(TEXT("4_real_off")), Ground));
	// Thin plate just above the ground, seen from straight above: must never be painted.
	Mask(true);
	{
		const FVector2D At(12, -9); double Top = -1e9;
		for (int32 I = -8; I <= 8; ++I) for (int32 J = -8; J <= 8; ++J)
		{
			FHitResult Hit; const FVector Q = Anchor.TransformPosition(FVector((At.X + I * .125) * 100, (At.Y + J * .125) * 100, 0));
			FCollisionQueryParams QP; QP.AddIgnoredActor(Box);
			if (World->LineTraceSingleByChannel(Hit, Q + FVector(0, 0, 5e4), Q - FVector(0, 0, 5e4), ECC_Visibility, QP)) Top = FMath::Max(Top, Hit.ImpactPoint.Z);
		}
		for (const double Gap : {.05, .15, .3}) for (const double Dist : {100., 300., 1000., 2000.})
		{
			FVector P = Anchor.TransformPosition(FVector(At.X * 100, At.Y * 100, 0)); P.Z = Top + Gap * 100 - .5;
			Box->SetActorLocation(P); Box->SetActorScale3D(FVector(2, 2, .01));
			C->FOVAngle = FMath::RadiansToDegrees(2 * FMath::Atan(4. / Dist)); // 8 m wide picture
			Cap->SetActorLocationAndRotation(P + FVector(0, 0, Dist * 100), FRotator(-90, 0, 0));
			Overlay->S.Opacity = 0; const auto B0 = Shot(TEXT("5_plate_base"));
			Overlay->S.Opacity = 1;
			FString Line;
			for (const float Tol : {1e-3f, 1e-6f})
			{
				Overlay->S.Tolerance = Tol; const auto O = Shot(TEXT("5_plate"));
				int32 PlateN = 0, PlateHit = 0, GroundAll = 0, GroundHit = 0;
				for (int32 Y = 0; Y < Hh; ++Y) for (int32 X = 0; X < W; ++X)
				{
					const FVector2D M((X + .5 - W / 2.) * 8 / W, (Y + .5 - Hh / 2.) * 8 / W); // m from the picture centre
					const int32 I = Y * W + X; const bool Changed = B0[I] != O[I];
					if (M.Size() < .9) { ++PlateN; PlateHit += Changed; } else if (M.Size() > 1.7) { ++GroundAll; GroundHit += Changed; }
				}
				Line += FString::Printf(TEXT(" | tolerance %g: plate painted %.2f %%, ground painted %.2f %%"), Tol, 100. * PlateHit / PlateN, 100. * GroundHit / GroundAll);
			}
			AddInfo(FString::Printf(TEXT("RENDER plate %.2f m above ground, camera %.0f m%s"), Gap, Dist, *Line));
		}
		Overlay->S.Tolerance = 1e-6f;
		Box->SetActorLocation(Anchor.TransformPosition(FVector(500, 300, 900))); Box->SetActorScale3D(FVector(8, 8, 8));
		C->FOVAngle = 70; Cap->SetActorLocationAndRotation(Eye, Look);
	}
	Mask(false); bProxyOnly = false; Overlay->S.Opacity = 0;
	auto* Decal = World->SpawnActor<ADecalActor>(Anchor.GetLocation(), FRotator(-90, 0, 0));
	Decal->GetDecal()->DecalSize = FVector(6000, 9000, 9000); Decal->SetDecalMaterial(DecalMat); Decal->GetDecal()->SetFadeScreenSize(0);
	const auto DecB = Shot(TEXT("3_decal_materialB"));
	AddInfo(TEXT("RENDER decal on material B (Decal Response None), landscape: ") + Diff(BaseB, DecB, Ground));
	SetMat(MatA);
	const auto DecA = Shot(TEXT("3_decal_materialA"));
	AddInfo(TEXT("RENDER decal on material A, landscape: ") + Diff(Base, DecA, Ground));
	AddInfo(TEXT("RENDER decal on the box above ground: ") + Diff(Base, DecA, BoxHit));
	Decal->Destroy(); Overlay->S.Texture = nullptr;
	return true;
}
PRAGMA_ENABLE_EXPERIMENTAL_WARNINGS
