#include "GeoLandscapeGenerator.h"
#include "GeoLandscapeWriter.h"
#include "GeoVectorImport.h"
#include "GeoUnreal/RailwayGeoSubsystem.h"
#include "GeoUnreal/RailwayGeoTerrainBlockComponent.h"
#include "Subsystems/ActorEditorContextSubsystem.h"
#include "GeoUnreal/RailwayRouteAnchor.h"
#include "GeoUnreal/RasterManifest.h"
#include "RailwayDefinitions.h"
#include "Dom/JsonObject.h"
#include "Editor.h"
#include "EngineUtils.h"
#include "LevelEditorSubsystem.h"
#include "Landscape.h"
#include "Materials/MaterialInterface.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/ScopedSlowTask.h"
#include "Misc/ScopeExit.h"
#include "ActorFolder.h"
#include "Engine/Level.h"
#include "EditorActorFolders.h"
#include "FileHelpers.h"
#include "LandscapeInfo.h"
#include "LandscapeStreamingProxy.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "WorldPartition/Landscape/LandscapeActorDesc.h"
#include "WorldPartition/WorldPartition.h"
#include "WorldPartition/WorldPartitionActorDescInstance.h"
#include "WorldPartition/WorldPartitionHandle.h"
#include "WorldPartition/WorldPartitionHelpers.h"
#include "WorldPartition/WorldPartitionEditorLoaderAdapter.h"
#include "WorldPartition/LoaderAdapter/LoaderAdapterShape.h"

const FName FRailwayLandscapeGenerator::GeneratedLayer(TEXT("RailwayGenerated"));
const FName FRailwayLandscapeGenerator::ConformanceLayer(TEXT("RailwayConformance"));
const FName FRailwayLandscapeGenerator::ArtistLayer(TEXT("Artist"));
int32 FRailwayLandscapeGenerator::ForceFailureAfterBlocks = -1;
FRailwayPlainActorScope::FRailwayPlainActorScope() { if (auto* Context = UActorEditorContextSubsystem::Get()) Context->PushContext(); }
FRailwayPlainActorScope::~FRailwayPlainActorScope() { if (auto* Context = UActorEditorContextSubsystem::Get()) Context->PopContext(); }

bool FRailwayLandscapeGenerator::ForceSaveFailure = false;
bool FRailwayLandscapeGenerator::ForceFailureAfterProxies = false;

namespace RailwayLandscape
{
using namespace Railway::Geo;

static FString Digest(const FString& Text)
{
	FTCHARToUTF8 Bytes(*Text);
	return Sha256OfBytes({reinterpret_cast<const uint8*>(Bytes.Get()), Bytes.Length()});
}

static FString DigestStored(const TArray<uint16>& Stored)
{
	return Sha256OfBytes({reinterpret_cast<const uint8*>(Stored.GetData()), Stored.Num() * 2});
}

static FName PolicyName(ELandscapeNoDataPolicy Policy)
{
	switch (Policy)
	{
	case ELandscapeNoDataPolicy::SkipIncompleteBlocks: return TEXT("SkipIncompleteBlocks");
	case ELandscapeNoDataPolicy::FillFlagged: return TEXT("FillFlagged");
	case ELandscapeNoDataPolicy::ClipToValidData: return TEXT("ClipToValidData");
	default: return TEXT("Refuse");
	}
}

static FString LayoutHash(FName RouteId, const FString& OriginHash, const FLandscapePlan& Plan, const FLandscapeBlockPlan& B)
{
	const auto& L = Plan.Layout;
	// Route-lattice position only: independent of the import extent of the height field.
	const int64 MinX = FMath::RoundToInt64(B.MinRouteM.X / Plan.CellM), MinY = FMath::RoundToInt64(B.MinRouteM.Y / Plan.CellM);
	return Digest(FString::Printf(TEXT("RailwayLandscapeLayout v2|%s|%s|%d,%d|%lld,%lld|%d,%d|%d|%d|%d|%.17g"),
		*RouteId.ToString(), *OriginHash, B.Bx, B.By, MinX, MinY, B.ComponentsX, B.ComponentsY,
		L.QuadsPerSection, L.SectionsPerComponent, L.WorldPartitionGridSize, Plan.CellM));
}

static FBox BlockWorldBox(const FTransform& RouteToWorld, FVector2D MinRoute, FVector2D SizeRoute, double ZCm, double HalfZCm)
{
	FBox Box(ForceInit);
	for (int32 K = 0; K < 4; ++K)
	{
		const FVector2D P = MinRoute + FVector2D(K & 1 ? SizeRoute.X : 0, K & 2 ? SizeRoute.Y : 0);
		const FVector W = RouteToWorld.TransformPosition(FVector(P.X * 100, P.Y * 100, 0));
		Box += FVector(W.X, W.Y, ZCm - HalfZCm);
		Box += FVector(W.X, W.Y, ZCm + HalfZCm);
	}
	return Box.ExpandBy(100.0);
}

static URailwayGeoTerrainBlockComponent* Record(const ALandscape* Landscape)
{
	return Landscape ? Landscape->FindComponentByClass<URailwayGeoTerrainBlockComponent>() : nullptr;
}

/** Region adapters created by LoadBlocks, one per block and world. */
/** Emptied packages of replaced blocks; World Partition keeps them until they are saved, i.e. deleted on disk. */
static TArray<TWeakObjectPtr<UPackage>>& DeletedPackages(UWorld* World)
{
	static TArray<TWeakObjectPtr<UPackage>> Packages;
	static TWeakObjectPtr<UWorld> Owner;
	if (Owner != World) Packages.Reset(); // discarded with the level: the old files stay valid
	Owner = World;
	return Packages;
}

static TMap<FString, TWeakObjectPtr<UWorldPartitionEditorLoaderAdapter>>& Adapters()
{
	static TMap<FString, TWeakObjectPtr<UWorldPartitionEditorLoaderAdapter>> Map;
	return Map;
}

static FString AdapterLabel(const URailwayGeoTerrainBlockComponent& R)
{
	return FString::Printf(TEXT("Railway terrain %s %d,%d"), *R.RouteDefinitionId.ToString(), R.BlockKey.X, R.BlockKey.Y);
}

/** Per-block heights in world cm plus the stored values the engine must hold afterwards. */
struct FBlockData
{
	TArray<double> GeneratedCm, ConformanceCm;
	TArray<uint16> GeneratedStored, ConformanceStored;
};

static bool BuildBlock(const FRailwayLandscapeContext& C, const FLandscapeBlockPlan& B, double ActorZ, double ScaleZ,
	FBlockData& Out, FString& Error)
{
	const auto& P = C.Plan;
	const double AnchorZ = C.RouteToWorld.GetLocation().Z;
	const int32 N = B.VerticesX * B.VerticesY;
	Out.GeneratedCm.SetNumUninitialized(N);
	Out.ConformanceCm.SetNumUninitialized(N);
	Out.GeneratedStored.SetNumUninitialized(N);
	Out.ConformanceStored.SetNumUninitialized(N);
	for (int32 J = 0; J < B.VerticesY; ++J)
	for (int32 I = 0; I < B.VerticesX; ++I)
	{
		const int32 K = J * B.VerticesX + I;
		const int32 GI = B.I0 + I, GJ = B.J0 + J;
		if (!P.FlagAt(GI, GJ))
		{
			Error = TEXT("Internal error: unplanned missing vertex");
			return false;
		}
		const double Z = P.HeightAt(GI, GJ);
		const double Delta = C.Footprint ? ConformanceDelta(*C.Footprint, C.Conformance, P.VertexRouteM(GI, GJ), Z) : 0.0;
		Out.GeneratedCm[K] = AnchorZ + 100.0 * Z;
		Out.ConformanceCm[K] = ActorZ + 100.0 * Delta;
		uint16 Merged;
		// The merged surface must fit too: the engine clamps the sum of the layers silently.
		if (!EncodeLandscapeHeight(Out.GeneratedCm[K], ActorZ, ScaleZ, Out.GeneratedStored[K])
			|| !EncodeLandscapeHeight(Out.ConformanceCm[K], ActorZ, ScaleZ, Out.ConformanceStored[K])
			|| !EncodeLandscapeHeight(AnchorZ + 100.0 * (Z + Delta), ActorZ, ScaleZ, Merged))
		{
			Error = FString::Printf(TEXT("Height %.3f m (conformance %.3f m) at grid vertex %d,%d is outside the representable Landscape range"),
				Z, Delta, GI, GJ);
			return false;
		}
	}
	return true;
}

static bool Verify(ALandscape& Landscape, FName Layer, const TArray<uint16>& Expected, FString& Error)
{
	TArray<double> Read;
	if (!IRailwayLandscapeWriter::Get().Read(Landscape, Layer, Read, Error)) return false;
	const double ActorZ = Landscape.GetActorLocation().Z, ScaleZ = Landscape.GetActorScale3D().Z;
	int32 Bad = 0, First = INDEX_NONE;
	for (int32 K = 0; K < Expected.Num(); ++K)
	{
		if (RecoverLandscapeStored(Read[K], ActorZ, ScaleZ) != Expected[K])
		{
			if (!Bad++) First = K;
		}
	}
	if (Bad)
	{
		Error = FString::Printf(TEXT("Read-back of %s differs at %d vertices (first index %d)"), *Layer.ToString(), Bad, First);
		return false;
	}
	return true;
}

static bool WriteBlockLayers(ALandscape& Landscape, const FBlockData& Data, FString& Error)
{
	auto& Writer = IRailwayLandscapeWriter::Get();
	const FName Gen = FRailwayLandscapeGenerator::GeneratedLayer, Conf = FRailwayLandscapeGenerator::ConformanceLayer;
	return Writer.SetLocked(Landscape, Gen, false, Error) && Writer.SetLocked(Landscape, Conf, false, Error)
		&& Writer.Write(Landscape, Gen, Data.GeneratedCm, Error) && Writer.Write(Landscape, Conf, Data.ConformanceCm, Error)
		&& Verify(Landscape, Gen, Data.GeneratedStored, Error) && Verify(Landscape, Conf, Data.ConformanceStored, Error)
		&& Writer.SetLocked(Landscape, Gen, true, Error) && Writer.SetLocked(Landscape, Conf, true, Error);
}

static void FillRecord(URailwayGeoTerrainBlockComponent& R, const FRailwayLandscapeContext& C, const FLandscapeBlockPlan& B,
	const FLandscapeZPolicy& Z, const FString& GeneratedHash)
{
	const auto& L = C.Plan.Layout;
	R.Modify();
	R.RouteDefinitionId = C.RouteId;
	R.BlockKey = FIntPoint(B.Bx, B.By);
	R.MinVertex = FIntPoint(B.I0, B.J0);
	R.ComponentCount = FIntPoint(B.ComponentsX, B.ComponentsY);
	R.QuadsPerSection = L.QuadsPerSection;
	R.SectionsPerComponent = L.SectionsPerComponent;
	R.WorldPartitionGridSize = L.WorldPartitionGridSize;
	R.CellSizeMeters = C.Plan.CellM;
	R.MinRouteMeters = FVector2D(B.MinRouteM.X, B.MinRouteM.Y);
	R.SeamLocationZMeters = Z.LocationZM;
	R.ScaleZ = Z.ScaleZ;
#if WITH_EDITORONLY_DATA
	R.TerrainData = C.Terrain;
#endif
	R.ManifestHash = C.ManifestHash;
	R.OriginGroupHash = C.OriginGroupHash;
	R.FootprintHash = C.FootprintHash;
	R.ConformanceClearanceMeters = C.FootprintHash.IsEmpty() ? 0.0 : C.Conformance.ClearanceM;
	R.ConformanceBlendMeters = C.FootprintHash.IsEmpty() ? 0.0 : C.Conformance.BlendWidthM;
	R.LayoutHash = LayoutHash(C.RouteId, C.OriginGroupHash, C.Plan, B);
	R.GeneratedHash = GeneratedHash;
	R.NoDataPolicy = PolicyName(C.Plan.Policy);
	R.FilledVertices = B.Filled;
	R.GeneratorVersion = URailwayGeoTerrainBlockComponent::CurrentGeneratorVersion;
}

/** Artist height deltas of a replaced block, kept on its old route-frame grid. */
struct FArtistCapture
{
	FName Layer;
	FVector2D MinRoute;
	double Cell = 1;
	FIntPoint Size;
	TArray<double> DeltaCm;
	bool Sample(FVector2D P, double& Out) const
	{
		const double X = (P.X - MinRoute.X) / Cell, Y = (P.Y - MinRoute.Y) / Cell;
		if (!(X >= 0 && Y >= 0 && X <= Size.X - 1 && Y <= Size.Y - 1)) return false;
		const int32 I = FMath::Min(int32(X), Size.X - 2), J = FMath::Min(int32(Y), Size.Y - 2);
		const double A = X - I, B = Y - J;
		auto V = [&](int32 DI, int32 DJ) { return DeltaCm[(J + DJ) * Size.X + I + DI]; };
		Out = FMath::Lerp(FMath::Lerp(V(0, 0), V(1, 0), A), FMath::Lerp(V(0, 1), V(1, 1), A), B);
		return true;
	}
};

static FString Format(const FRailwayLandscapeContext& C)
{
	const auto& P = C.Plan;
	FString R;
	const double NHN = C.Geo->ElevationMeters;
	const FString Vertical = C.Geo->VerticalCrs.Authority + TEXT(":") + C.Geo->VerticalCrs.Code;
	R += FString::Printf(TEXT("Route %s, anchor %s\n"), *C.RouteId.ToString(), *C.Anchor->GetActorNameOrLabel());
	R += FString::Printf(TEXT("Height field %s, %d x %d samples in %d tiles, grid origin (%.3f, %.3f) m\n"), *C.SourceName,
		C.GridSize.X, C.GridSize.Y, C.Terrain ? C.Terrain->Records.Num() : 1, P.GridOrigin.X, P.GridOrigin.Y);
	int32 MinI = MAX_int32, MinJ = MAX_int32, MaxI = MIN_int32, MaxJ = MIN_int32;
	for (const auto& B : P.Blocks)
	{
		if (B.bSkipped) continue;
		MinI = FMath::Min(MinI, B.I0); MinJ = FMath::Min(MinJ, B.J0);
		MaxI = FMath::Max(MaxI, B.I0 + B.VerticesX - 1); MaxJ = FMath::Max(MaxJ, B.J0 + B.VerticesY - 1);
	}
	R += FString::Printf(TEXT("Terrain extent %.1f m x %.1f m, route X %.3f..%.3f m, Y %.3f..%.3f m\n"),
		(MaxI - MinI) * P.CellM, (MaxJ - MinJ) * P.CellM, P.GridOrigin.X + MinI * P.CellM, P.GridOrigin.X + MaxI * P.CellM,
		P.GridOrigin.Y + MinJ * P.CellM, P.GridOrigin.Y + MaxJ * P.CellM);
	R += FString::Printf(TEXT("Raster resolution %.6g m (Landscape Scale.XY %.6g cm)\n"), P.CellM, P.CellM * 100);
	R += FString::Printf(TEXT("Height route Z %.3f..%.3f m = %.3f..%.3f m %s (origin %.3f m)\n"),
		P.MinZ, P.MaxZ, P.MinZ + NHN, P.MaxZ + NHN, *Vertical, NHN);
	R += FString::Printf(TEXT("Layout %d quads x %d sections, %d blocks used of %d, %d components, %lld vertices\n"),
		P.Layout.QuadsPerSection, P.Layout.SectionsPerComponent, P.UsedBlocks, int32(P.Blocks.size()), P.UsedComponents, P.Vertices);
	for (const auto& B : P.Blocks)
	{
		R += FString::Printf(TEXT("  Block %d,%d: %s %d x %d components, min (%.3f, %.3f) m, missing %lld, filled %lld, incomplete components %d"),
			B.Bx, B.By, B.bSkipped ? TEXT("skipped") : TEXT("generate"), B.ComponentsX, B.ComponentsY, B.MinRouteM.X, B.MinRouteM.Y,
			B.Missing, B.Filled, B.IncompleteComponents);
		if (B.ClippedComponents)
			R += FString::Printf(TEXT(", clipped from %d x %d (%d components removed)"), B.PlannedComponentsX, B.PlannedComponentsY, B.ClippedComponents);
		R += TEXT("\n");
	}
	R += FString::Printf(TEXT("Missing heights in used blocks %lld, explicitly filled %lld (policy %s)\n"), P.Missing, P.Filled,
		*PolicyName(P.Policy).ToString());
	if (P.ClippedComponents || P.SkippedIncompleteBlocks || P.UncoveredValid)
		R += FString::Printf(TEXT("Warning: %d components clipped and %d incomplete blocks skipped at data edges; %lld valid height samples of the region are not covered by the landscape\n"),
			P.ClippedComponents, P.SkippedIncompleteBlocks, P.UncoveredValid);
	R += FString::Printf(TEXT("Seam group Location.Z %.4f m route, Scale.Z %.6g, step %.5f cm, max quantization error %.5f cm, range +-%.2f m\n"),
		P.Z.LocationZM, P.Z.ScaleZ, P.Z.StepCm(), P.Z.StepCm() / 2, P.Z.HalfRangeM());
	R += FString::Printf(TEXT("Estimated memory: resident %.1f MiB, peak during generation %.1f MiB\n"),
		P.EstimatedResidentBytes / 1048576.0, P.EstimatedPeakBytes / 1048576.0);
	R += C.Footprint ? FString::Printf(TEXT("Conformance footprint %d vertices, clearance %.3f m, blend %.2f m\n"),
		int32(C.Footprint->Polyline.size()), C.Conformance.ClearanceM, C.Conformance.BlendWidthM) : FString(TEXT("Conformance layer neutral (no footprint)\n"));
	static const TCHAR* Modes[] = {TEXT("new landscape"), TEXT("in-place regeneration (artist layers kept)"), TEXT("layout change (needs confirmation)")};
	R += FString::Printf(TEXT("Existing blocks in this region %d, untouched blocks of the route %d, mode: %s\n"), C.Existing.Num(),
		C.Untouched.Num(), Modes[int32(C.Mode)]);
	for (const auto& Reason : C.LayoutChanges) R += TEXT("  ") + Reason + TEXT("\n");
	for (const auto& Note : C.Notes) R += TEXT("Note: ") + Note + TEXT("\n");
	return R;
}
}

bool FRailwayLandscapeGenerator::ParseFootprint(const FString& Json, Railway::Geo::FTrackbedFootprint& Out, FString& Error)
{
	TSharedPtr<FJsonObject> Root;
	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Root) || !Root)
	{
		Error = TEXT("Footprint is not valid JSON");
		return false;
	}
	FString Format, Units, Frame;
	int32 Version = 0;
	if (!Root->TryGetStringField(TEXT("format"), Format) || Format != TEXT("RailwayTrackbedFootprint")
		|| !Root->TryGetNumberField(TEXT("version"), Version) || Version != 1
		|| !Root->TryGetStringField(TEXT("units"), Units) || Units != TEXT("m")
		|| !Root->TryGetStringField(TEXT("frame"), Frame) || Frame != TEXT("route"))
	{
		Error = TEXT("Expected format RailwayTrackbedFootprint version 1, units m, frame route");
		return false;
	}
	Railway::Geo::FTrackbedFootprint F;
	const TArray<TSharedPtr<FJsonValue>>* Points = nullptr;
	if (!Root->TryGetArrayField(TEXT("polyline"), Points) || !Root->TryGetNumberField(TEXT("leftHalfWidth"), F.LeftHalfWidthM)
		|| !Root->TryGetNumberField(TEXT("rightHalfWidth"), F.RightHalfWidthM) || !Root->TryGetNumberField(TEXT("undersideOffset"), F.UndersideOffsetM))
	{
		Error = TEXT("Footprint needs polyline, leftHalfWidth, rightHalfWidth and undersideOffset");
		return false;
	}
	FString Source;
	Root->TryGetStringField(TEXT("sourceHash"), Source);
	F.SourceHash = TCHAR_TO_UTF8(*Source);
	for (const auto& Value : *Points)
	{
		const TArray<TSharedPtr<FJsonValue>>* XYZ = nullptr;
		double V[3];
		if (!Value || !Value->TryGetArray(XYZ) || XYZ->Num() != 3 || !(*XYZ)[0] || !(*XYZ)[0]->TryGetNumber(V[0])
			|| !(*XYZ)[1] || !(*XYZ)[1]->TryGetNumber(V[1]) || !(*XYZ)[2] || !(*XYZ)[2]->TryGetNumber(V[2]))
		{
			Error = TEXT("Footprint vertices must be numeric [x, y, z] in route metres");
			return false;
		}
		F.Polyline.push_back({V[0], V[1], V[2]});
	}
	Out = MoveTemp(F);
	return true;
}

TArray<ALandscape*> FRailwayLandscapeGenerator::FindBlocks(UWorld* World, FName RouteId)
{
	TArray<ALandscape*> Blocks;
	if (!World) return Blocks;
	for (TActorIterator<ALandscape> It(World); It; ++It)
	{
		if (const auto* R = RailwayLandscape::Record(*It); R && R->RouteDefinitionId == RouteId && IsValid(*It))
		{
			Blocks.Add(*It);
		}
	}
	Blocks.Sort([](const ALandscape& A, const ALandscape& B)
	{
		const FIntPoint KA = RailwayLandscape::Record(&A)->BlockKey, KB = RailwayLandscape::Record(&B)->BlockKey;
		return KA.Y != KB.Y ? KA.Y < KB.Y : KA.X < KB.X;
	});
	return Blocks;
}

void FRailwayLandscapeGenerator::LoadBlocks(UWorld* World, const TArray<ALandscape*>& Blocks)
{
	UWorldPartition* Partition = World ? World->GetWorldPartition() : nullptr;
	auto* Registry = World ? World->GetSubsystem<URailwayGeoSubsystem>() : nullptr;
	if (!Partition || !Registry) return;
	for (ALandscape* Landscape : Blocks)
	{
		const auto* R = RailwayLandscape::Record(Landscape);
		const auto Placement = R ? Registry->GetRouteToWorld(R->RouteDefinitionId) : TOptional<FTransform>();
		if (!Placement || IRailwayLandscapeWriter::Get().IsFullyLoaded(*Landscape)) continue;
		const double Quads = R->QuadsPerSection * R->SectionsPerComponent * R->CellSizeMeters;
		const FBox Box = RailwayLandscape::BlockWorldBox(*Placement, R->MinRouteMeters,
			FVector2D(R->ComponentCount.X * Quads, R->ComponentCount.Y * Quads), Landscape->GetActorLocation().Z, 256.0 * R->ScaleZ);
		// Registered with the partition like a user-loaded region; the user can unload it later.
		// One adapter per block and world: reused instead of accumulating on every Generate.
		auto& Adapters = RailwayLandscape::Adapters();
		const FString Label = RailwayLandscape::AdapterLabel(*R);
		const FString Key = World->GetPathName() + TEXT("|") + Label;
		UWorldPartitionEditorLoaderAdapter* Adapter = Adapters.FindRef(Key).Get();
		if (Adapter)
		{
			// The key repeats in another block lattice, where it covers another area.
			const auto Loaded = Adapter->GetLoaderAdapter()->GetBoundingBox();
			if (!Loaded || !Loaded->Min.Equals(Box.Min, 1.0) || !Loaded->Max.Equals(Box.Max, 1.0))
			{
				Partition->ReleaseEditorLoaderAdapter(Adapter);
				Adapter = nullptr;
			}
		}
		if (!Adapter)
		{
			Adapter = Partition->CreateEditorLoaderAdapter<FLoaderAdapterShape>(World, Box, Label);
			Adapters.Add(Key, Adapter);
		}
		Adapter->GetLoaderAdapter()->Load();
	}
}

FBox2D FRailwayLandscapeGenerator::BlockRouteBox(const ALandscape& Landscape)
{
	const auto* R = RailwayLandscape::Record(&Landscape);
	if (!R) return FBox2D(ForceInit);
	const double Component = R->QuadsPerSection * R->SectionsPerComponent * R->CellSizeMeters;
	return FBox2D(R->MinRouteMeters, R->MinRouteMeters + FVector2D(R->ComponentCount) * Component);
}

uint32 FRailwayLandscapeGenerator::SeamGroupKey(FName RouteId, const FString& OriginGroupHash,
	const Railway::Geo::FLandscapeLayoutSpec& L, double CellMeters, const Railway::Geo::FLandscapeZPolicy& Z)
{
	const FString Hash = RailwayLandscape::Digest(FString::Printf(TEXT("RailwaySeamGroup v1|%s|%s|%d|%d|%.17g|%.17g|%.17g"),
		*RouteId.ToString(), *OriginGroupHash, L.QuadsPerSection, L.SectionsPerComponent, CellMeters, Z.LocationZM, Z.ScaleZ));
	const uint32 Key = FParse::HexNumber(*Hash.Left(8));
	return Key ? Key : 1u;
}

bool FRailwayLandscapeGenerator::SaveBlocks(UWorld* World, const TArray<ALandscape*>& Blocks, bool bUnload, FString& Error)
{
	auto* Partition = World ? World->GetWorldPartition() : nullptr;
	if (!Partition || World->WorldType != EWorldType::Editor || FPackageName::IsTempPackage(World->GetPackage()->GetName()))
	{
		Error = TEXT("Blocks are saved separately only in a saved World Partition level");
		return false;
	}
	auto& Writer = IRailwayLandscapeWriter::Get();
	TArray<UPackage*> Packages, ProxyPackages;
	TArray<FGuid> NewProxies;
	for (ALandscape* L : Blocks)
	{
		if (!IsValid(L)) continue;
		Writer.FinishLayers(*L);
		Packages.AddUnique(L->GetPackage());
		if (const ULandscapeInfo* Info = L->GetLandscapeInfo())
		{
			Info->ForEachLandscapeProxy([&](ALandscapeProxy* Proxy)
			{
				if (Proxy && Proxy != L)
				{
					ProxyPackages.AddUnique(Proxy->GetPackage());
					// The engine pins actors created in the editor. Pins of saved actors belong to the user.
					if (!FPackageName::DoesPackageExist(Proxy->GetPackage()->GetName())) NewProxies.Add(Proxy->GetActorGuid());
				}
				return true;
			});
		}
	}
	// Folder objects created by SetFolderPath live in their own external packages.
	for (const TCHAR* Path : {TEXT("Railway"), TEXT("Railway/Terrain")})
	{
		if (const UObject* Folder = World->PersistentLevel->GetActorFolder(FName(Path)); Folder && Folder->IsPackageExternal())
			Packages.AddUnique(Folder->GetPackage());
	}
	for (const auto* List : {&Packages, &ProxyPackages})
	{
		if (List->Contains(World->GetPackage()))
		{
			Error = TEXT("Landscape blocks are not stored in external actor packages; enable One File Per Actor");
			return false;
		}
	}
	// Proxies hold the heights, ALandscape actors the record that declares them current. The record is
	// written last: after a failed or interrupted save the tile is recognised as out of date.
	auto Save = [](const TArray<UPackage*>& List)
	{
		// Proxies may leave memory during the save, so packages are only observed weakly afterwards.
		TArray<TWeakObjectPtr<UPackage>> Weak(List);
		bool bOk = List.IsEmpty() || UEditorLoadingAndSavingUtils::SavePackages(List, true);
		for (const auto& Package : Weak) bOk &= !Package.IsValid() || !Package->IsDirty();
		return bOk;
	};
	bool bSaved = false;
	{
		// Without this scope the editor would keep every saved proxy loaded.
		UWorldPartition::FDisableNonDirtyActorTrackingScope Scope(Partition, bUnload);
		bSaved = !(ForceSaveFailure) && Save(ProxyPackages);
	}
	// ALandscape actors are always loaded, but a new one is only referenced from the next partition tick on.
	// Normal tracking keeps them until then; released early, the following tiles would not find them.
	if (!bSaved || ForceFailureAfterProxies || !Save(Packages))
	{
		Error = TEXT("Saving the landscape actor packages failed (read-only files, full disk or source control?). ")
			TEXT("Generate again after fixing the cause. If the editor is closed before that, new streaming proxies without a Landscape can remain in the level.");
		return false;
	}
	// Replaced blocks leave the disk only now, when their successors are stored.
	auto& Deleted = RailwayLandscape::DeletedPackages(World);
	TArray<UPackage*> Remove;
	TArray<FString> RemoveNames;
	for (const auto& Weak : Deleted)
	{
		if (!Weak.IsValid() || !UPackage::IsEmptyPackage(Weak.Get()) || !FPackageName::DoesPackageExist(Weak->GetName())) continue;
		Remove.Add(Weak.Get());
		RemoveNames.Add(Weak->GetName());
	}
	if (!Remove.IsEmpty()) UEditorLoadingAndSavingUtils::SavePackages(Remove, true);
	for (const FString& Name : RemoveNames)
	{
		if (!FPackageName::DoesPackageExist(Name)) continue;
		Error = TEXT("Files of replaced landscape blocks could not be deleted (read-only files or source control?). Generate again after fixing the cause.");
		return false;
	}
	Deleted.Reset();
	if (bUnload)
	{
		for (const ALandscape* L : Blocks)
		{
			const auto* R = IsValid(L) ? RailwayLandscape::Record(L) : nullptr;
			if (!R) continue;
			const FString Key = World->GetPathName() + TEXT("|") + RailwayLandscape::AdapterLabel(*R);
			if (auto* Adapter = RailwayLandscape::Adapters().FindRef(Key).Get(); Adapter && Adapter->GetLoaderAdapter()->IsLoaded())
				Adapter->GetLoaderAdapter()->Unload();
		}
		Partition->UnpinActors(NewProxies);
	}
	return true;
}

TArray<FString> FRailwayLandscapeGenerator::BlockPackages(UWorld* World, const ALandscape& Landscape)
{
	TArray<FString> Names;
	if (Landscape.IsPackageExternal()) Names.Add(Landscape.GetPackage()->GetName());
	if (const ULandscapeInfo* Info = Landscape.GetLandscapeInfo())
		Info->ForEachLandscapeProxy([&](ALandscapeProxy* Proxy) { if (Proxy && Proxy->IsPackageExternal()) Names.AddUnique(Proxy->GetPackage()->GetName()); return true; });
	if (auto* Partition = World ? World->GetWorldPartition() : nullptr)
		FWorldPartitionHelpers::ForEachActorDescInstance<ALandscapeProxy>(Partition, [&](const FWorldPartitionActorDescInstance* Instance)
		{
			if (static_cast<const FLandscapeActorDesc*>(Instance->GetActorDesc())->GridGuid == Landscape.GetOriginalLandscapeGuid()) Names.AddUnique(Instance->GetActorPackage().ToString());
			return true;
		});
	return Names;
}

TArray<TPair<FGuid, FString>> FRailwayLandscapeGenerator::FindOrphans(UWorld* World)
{
	TArray<TPair<FGuid, FString>> Orphans;
	auto* Partition = World ? World->GetWorldPartition() : nullptr;
	if (!Partition) return Orphans;
	TSet<FGuid> Known;
	for (TActorIterator<ALandscape> It(World); It; ++It) Known.Add(It->GetOriginalLandscapeGuid());
	FWorldPartitionHelpers::ForEachActorDescInstance<ALandscape>(Partition, [&](const FWorldPartitionActorDescInstance* Instance)
	{
		Known.Add(static_cast<const FLandscapeActorDesc*>(Instance->GetActorDesc())->GridGuid);
		return true;
	});
	FWorldPartitionHelpers::ForEachActorDescInstance<ALandscapeStreamingProxy>(Partition, [&](const FWorldPartitionActorDescInstance* Instance)
	{
		const FString Package = Instance->GetActorPackage().ToString();
		if (!Known.Contains(static_cast<const FLandscapeActorDesc*>(Instance->GetActorDesc())->GridGuid) && FPackageName::DoesPackageExist(Package)) Orphans.Emplace(Instance->GetGuid(), Package);
		return true;
	});
	return Orphans;
}

namespace RailwayLandscape
{
/** Saves emptied packages, which deletes their files. */
static bool DeleteFiles(const TArray<UPackage*>& Packages, FString& Error)
{
	TArray<UPackage*> OnDisk;
	TArray<FString> Names;
	for (UPackage* Package : Packages)
	{
		if (!Package) continue;
		if (!FPackageName::DoesPackageExist(Package->GetName())) { Package->SetDirtyFlag(false); continue; }
		OnDisk.Add(Package);
		Names.Add(Package->GetName());
	}
	if (!OnDisk.IsEmpty()) UEditorLoadingAndSavingUtils::SavePackages(OnDisk, false);
	for (const FString& Name : Names)
		if (FPackageName::DoesPackageExist(Name))
		{
			Error = TEXT("Files of removed landscape actors could not be deleted (read-only files or source control?).");
			return false;
		}
	return true;
}
}

bool FRailwayLandscapeGenerator::RemoveBlocks(UWorld* World, const TArray<ALandscape*>& Blocks, FString& Error)
{
	auto& Writer = IRailwayLandscapeWriter::Get();
	auto* Partition = World ? World->GetWorldPartition() : nullptr;
	LoadBlocks(World, Blocks);
	for (ALandscape* L : Blocks)
	{
		if (!RailwayLandscape::Record(L)) { Error = TEXT("Only generated blocks can be removed."); return false; }
		if (!Writer.IsFullyLoaded(*L)) { Error = L->GetActorNameOrLabel() + TEXT(" could not be loaded completely."); return false; }
	}
	bool bOk = true;
	for (ALandscape* L : Blocks)
	{
		TArray<UPackage*> Packages;
		if (L->IsPackageExternal()) Packages.Add(L->GetPackage());
		if (const ULandscapeInfo* Info = L->GetLandscapeInfo())
			Info->ForEachLandscapeProxy([&](ALandscapeProxy* Proxy) { if (Proxy && Proxy->IsPackageExternal()) Packages.AddUnique(Proxy->GetPackage()); return true; });
		const FString Key = World->GetPathName() + TEXT("|") + RailwayLandscape::AdapterLabel(*RailwayLandscape::Record(L));
		if (!Writer.Delete(*L, Error)) { bOk = false; break; }
		if (auto* Adapter = RailwayLandscape::Adapters().FindRef(Key).Get(); Adapter && Partition) Partition->ReleaseEditorLoaderAdapter(Adapter);
		RailwayLandscape::Adapters().Remove(Key);
		if (!RailwayLandscape::DeleteFiles(Packages, Error)) { bOk = false; break; }
	}
	if (GEditor && !Blocks.IsEmpty()) GEditor->ResetTransaction(FText::FromString(TEXT("Railway landscape removal")));
	return bOk;
}

bool FRailwayLandscapeGenerator::RemoveOrphans(UWorld* World, const TArray<FGuid>& Proxies, FString& Error)
{
	auto* Partition = World ? World->GetWorldPartition() : nullptr;
	if (!Partition) { Error = TEXT("The level has no World Partition."); return false; }
	const auto Known = FindOrphans(World);
	for (const FGuid& Guid : Proxies)
	{
		if (!Known.ContainsByPredicate([&Guid](const auto& Orphan) { return Orphan.Key == Guid; })) continue;
		UPackage* Package = nullptr;
		{
			FWorldPartitionReference Reference(Partition, Guid);
			AActor* Actor = Reference.IsValid() ? Reference->GetActor() : nullptr;
			if (!Actor || !Actor->IsPackageExternal()) { Error = TEXT("A left-over streaming proxy could not be loaded."); return false; }
			Package = Actor->GetPackage();
			if (!World->EditorDestroyActor(Actor, false)) { Error = TEXT("A left-over streaming proxy could not be removed."); return false; }
		}
		if (!RailwayLandscape::DeleteFiles({Package}, Error)) return false;
	}
	if (GEditor && !Proxies.IsEmpty()) GEditor->ResetTransaction(FText::FromString(TEXT("Railway landscape removal")));
	return true;
}

FString FRailwayLandscapeGenerator::FolderPackage(UWorld* World, FName Path)
{
	const UActorFolder* Folder = World ? World->PersistentLevel->GetActorFolder(Path) : nullptr;
	return Folder && Folder->IsPackageExternal() ? Folder->GetPackage()->GetName() : FString();
}

bool FRailwayLandscapeGenerator::RemoveEmptyFolder(UWorld* World, FName Path, FString& Error)
{
	UActorFolder* Folder = World ? World->PersistentLevel->GetActorFolder(Path) : nullptr;
	if (!Folder || !Folder->IsPackageExternal()) return true;
	const FString Inside = Path.ToString() + TEXT("/");
	const auto IsUsed = [&](FName Other) { return Other == Path || Other.ToString().StartsWith(Inside); };
	for (TActorIterator<AActor> It(World); It; ++It) if (IsUsed(It->GetFolderPath())) return true;
	bool bUsed = false;
	FActorFolders::Get().ForEachFolder(*World, [&](const FFolder& Other) { bUsed |= Other.GetPath() != Path && IsUsed(Other.GetPath()); return !bUsed; });
	if (auto* Partition = World->GetWorldPartition()) // actors that are not loaded
		FWorldPartitionHelpers::ForEachActorDescInstance<AActor>(Partition, [&](const FWorldPartitionActorDescInstance* Instance)
		{
			bUsed |= World->PersistentLevel->GetActorFolder(Instance->GetFolderGuid()) == Folder && FPackageName::DoesPackageExist(Instance->GetActorPackage().ToString());
			return !bUsed;
		});
	if (bUsed) return true;
	UPackage* Package = Folder->GetPackage();
	FActorFolders::Get().DeleteFolder(*World, FFolder(FFolder::GetWorldRootFolder(World).GetRootObject(), Path));
	return RailwayLandscape::DeleteFiles({Package}, Error);
}

bool FRailwayLandscapeGenerator::Analyze(const FRailwayLandscapeRequest& Q, UWorld* World, FRailwayLandscapeContext& C, FString& Report,
	const FRailwayLandscapeSource* Source)
{
	using namespace Railway::Geo;
	auto Fail = [&](const FString& Why) { Report = Why; return false; };
	C = FRailwayLandscapeContext();
	if (!World || World->WorldType != EWorldType::Editor) return Fail(TEXT("Open the target level in the editor (no PIE or preview worlds)"));
	ARailwayRouteAnchor* Anchor = Q.Anchor.Get();
	if (!Anchor || Anchor->GetWorld() != World) return Fail(TEXT("Select a RailwayRouteAnchor of the current level"));
	const URailwayRouteDefinition* Route = Anchor->Route.LoadSynchronous();
	bool bLandscape = false;
	FText Why;
	if (!URailwayGeoSubsystem::ValidateRoute(Route, Anchor->GetActorTransform(), bLandscape, Why)) return Fail(Why.ToString());
	auto* Registry = World->GetSubsystem<URailwayGeoSubsystem>();
	const auto Placement = Registry ? Registry->GetRouteToWorld(Route->DefinitionId) : TOptional<FTransform>();
	if (!Placement || !Placement->Equals(Anchor->GetActorTransform(), 0.0))
		return Fail(TEXT("The route anchor is not registered (duplicate anchor or invalid route)"));
	if ((Placement->GetUnitAxis(EAxis::Z) - FVector::UpVector).Size() > 1.e-9 || Placement->GetScale3D() != FVector::OneVector)
		return Fail(TEXT("Landscape terrain needs a yaw-only RouteToWorld with unit scale"));
	const URailwayGeoDefinition* Geo = Route->Geo.LoadSynchronous();
	URailwayTerrainDataAsset* Terrain = Source ? nullptr : Q.TerrainData.LoadSynchronous();
	if (!Geo || (!Terrain && !Source)) return Fail(TEXT("Select an imported RailwayTerrainDataAsset"));
	C.OriginGroupHash = Geo->ComputeOriginGroupHash();
	if (Terrain && Terrain->OriginGroupHash != C.OriginGroupHash) return Fail(TEXT("Height field was imported for a different route origin; reimport it"));
	if (Terrain && (Terrain->VerticalCrs.Authority != Geo->VerticalCrs.Authority || Terrain->VerticalCrs.Code != Geo->VerticalCrs.Code))
		return Fail(TEXT("Height field vertical CRS differs from the route vertical CRS"));
	FRasterGrid Unpacked;
	FString Error;
	if (Terrain && !UnpackRaster(*Terrain, Unpacked, Error)) return Fail(TEXT("Cannot read height field. ") + Error);
	const FRasterGrid& Grid = Source ? Source->Grid : Unpacked;
	if (!Grid.IsValid()) return Fail(TEXT("Invalid height field"));

	FLandscapeRegion Region;
	TOptional<FVectorCorridorRegion> Corridor;
	switch (Source ? ERailwayLandscapeRegion::FullTerrain : Q.Region)
	{
	case ERailwayLandscapeRegion::FullTerrain:
		Region.RouteBox = Grid.Bounds();
		break;
	case ERailwayLandscapeRegion::RouteBounds:
		Region.RouteBox = {{Q.MinRouteMeters.X, Q.MinRouteMeters.Y}, {Q.MaxRouteMeters.X, Q.MaxRouteMeters.Y}};
		break;
	case ERailwayLandscapeRegion::Corridor:
	{
		const auto* Line = Q.Corridor.LoadSynchronous();
		if (!Line || Line->VectorData.OriginGroupHash != C.OriginGroupHash) return Fail(TEXT("Select a vector corridor source of this route origin"));
		Corridor = BuildVectorCorridor(Line->VectorData, Q.FeatureId, Q.CorridorHalfWidthMeters, *Geo, Error);
		if (!Corridor) return Fail(Error);
		Region.RouteBox = {{Corridor->RouteBoundsMeters.Min.X, Corridor->RouteBoundsMeters.Min.Y},
			{Corridor->RouteBoundsMeters.Max.X, Corridor->RouteBoundsMeters.Max.Y}};
		Region.Include = [&Corridor](FGeoVec2 P) { return Corridor->Contains({P.X, P.Y}); };
		break;
	}
	}
	FLandscapeLayoutSpec Layout;
	Layout.QuadsPerSection = Q.QuadsPerSection;
	Layout.SectionsPerComponent = Q.SectionsPerComponent;
	Layout.ComponentsPerBlock = Q.ComponentsPerBlock;
	Layout.WorldPartitionGridSize = Q.WorldPartitionGridSize;
	Layout.bWorldPartition = World->GetWorldPartition() != nullptr;
	const auto Policy = static_cast<ELandscapeNoDataPolicy>(Q.NoData);
	std::string Planned;
	if (!PlanLandscape(Grid, Region, Layout, Policy, Q.VerticalHeadroomMeters, C.Plan, Planned))
		return Fail(UTF8_TO_TCHAR(Planned.c_str()));

	if (Source && Source->Keys)
		for (auto& B : C.Plan.Blocks) B.bSkipped |= !Source->Keys->Contains(FIntPoint(B.Bx, B.By));

	C.Conformance.ClearanceM = Q.ClearanceMeters;
	C.Conformance.BlendWidthM = Q.BlendWidthMeters;
	if (!Q.TrackbedFootprint.FilePath.IsEmpty())
	{
		TArray<uint8> Bytes;
		FString Json;
		FTrackbedFootprint Footprint;
		if (!FFileHelper::LoadFileToArray(Bytes, *Q.TrackbedFootprint.FilePath) || Bytes.Num() > 64 * 1024 * 1024)
			return Fail(TEXT("Cannot read the trackbed footprint file (max 64 MiB)"));
		FFileHelper::BufferToString(Json, Bytes.GetData(), Bytes.Num());
		if (!ParseFootprint(Json, Footprint, Error) || !ValidateFootprint(Footprint, C.Conformance, Planned))
			return Fail(Error.IsEmpty() ? FString(UTF8_TO_TCHAR(Planned.c_str())) : Error);
		C.FootprintHash = Sha256OfBytes(Bytes);
		C.Footprint = MoveTemp(Footprint);
	}
	FString Hashes;
	if (Terrain) for (const auto& Record : Terrain->Records) Hashes += Record.ContentHash;
	C.ManifestHash = Source ? Source->ContentHash : RailwayLandscape::Digest(Hashes);
	C.SourceName = Source ? Source->Name : Terrain->GetName();
	C.World = World;
	C.Anchor = Anchor;
	C.Route = Route;
	C.Geo = Geo;
	C.Terrain = Terrain;
	C.RouteId = Route->DefinitionId;
	C.RouteToWorld = *Placement;
	C.GridSize = FIntPoint(Grid.Width, Grid.Height);

	// Regeneration mode (EDITOR_INTEGRATION §6). Only blocks whose key is part of this plan are
	// regenerated or replaced; other blocks of the route are never modified or deleted.
	TMap<FIntPoint, const FLandscapeBlockPlan*> Planned2;
	for (const auto& B : C.Plan.Blocks) if (!B.bSkipped) Planned2.Add(FIntPoint(B.Bx, B.By), &B);
	TSet<FIntPoint> Seen;
	TOptional<FLandscapeZPolicy> SharedAll, SharedExisting;
	bool bSameAll = true, bSameExisting = true;
	auto Join = [](TOptional<FLandscapeZPolicy>& Shared, bool& bSame, const FLandscapeZPolicy& Z)
	{
		if (Shared && (Shared->LocationZM != Z.LocationZM || Shared->ScaleZ != Z.ScaleZ)) bSame = false;
		Shared = Z;
	};
	for (ALandscape* L : FindBlocks(World, C.RouteId))
	{
		const auto* R = RailwayLandscape::Record(L);
		const FIntPoint Key = R->BlockKey;
		FLandscapeZPolicy Z;
		Z.LocationZM = R->SeamLocationZMeters;
		Z.ScaleZ = R->ScaleZ;
		Join(SharedAll, bSameAll, Z);
		const auto* const* B = Planned2.Find(Key);
		if (Source)
		{
			// Corridor tiles replace whatever lies inside them, also blocks of another layout whose keys
			// count a different lattice. Equal keys elsewhere are unrelated.
			const FBox2D Area(FVector2D(Region.RouteBox.Min.X, Region.RouteBox.Min.Y), FVector2D(Region.RouteBox.Max.X, Region.RouteBox.Max.Y));
			const FBox2D Box = BlockRouteBox(*L).ExpandBy(-0.5 * R->CellSizeMeters);
			if (!Area.Intersect(Box) || (Source->Keys && !Source->Keys->Contains(Key)))
			{
				C.Untouched.Add(L);
				continue;
			}
			if (!Area.ExpandBy(0.5 * R->CellSizeMeters).IsInside(BlockRouteBox(*L)))
				return Fail(FString::Printf(TEXT("Existing block %d,%d reaches beyond terrain tile %s. Delete it or regenerate it with a layout that fits one tile first."),
					Key.X, Key.Y, *Source->Name));
			if (!B)
			{
				C.Existing.Add(L);
				C.LayoutChanges.Add(FString::Printf(TEXT("Block %d,%d belongs to another layout"), Key.X, Key.Y));
				Join(SharedExisting, bSameExisting, Z);
				continue;
			}
		}
		else if (!B)
		{
			C.Untouched.Add(L);
			continue;
		}
		bool bDuplicate = false;
		Seen.Add(Key, &bDuplicate);
		if (bDuplicate)
			return Fail(FString::Printf(TEXT("Two landscapes carry block %d,%d of route %s. Delete the stale one first."), Key.X, Key.Y,
				*C.RouteId.ToString()));
		C.Existing.Add(L);
		Join(SharedExisting, bSameExisting, Z);
		FText PlacementError;
		if (R->LayoutHash != RailwayLandscape::LayoutHash(C.RouteId, C.OriginGroupHash, C.Plan, **B))
			C.LayoutChanges.Add(FString::Printf(TEXT("Block %d,%d layout differs (components, quads, cell, position or grid)"), Key.X, Key.Y));
		else if (!R->ValidatePlacement(*Registry, PlacementError))
			C.LayoutChanges.Add(FString::Printf(TEXT("Block %d,%d placement: %s"), Key.X, Key.Y, *PlacementError.ToString()));
	}
	if (!C.Existing.IsEmpty())
	{
		for (const auto& Pair : Planned2)
			if (!Seen.Contains(Pair.Key)) C.LayoutChanges.Add(FString::Printf(TEXT("Block %d,%d is new"), Pair.Key.X, Pair.Key.Y));
		if (!bSameExisting) C.LayoutChanges.Add(TEXT("Existing blocks use different seam-group Z settings"));
		else if (!FitsZPolicy(*SharedExisting, C.Plan.MinZ, C.Plan.MaxZ))
			C.LayoutChanges.Add(TEXT("New heights exceed the existing Landscape Z range"));
		else if (Source && (SharedExisting->LocationZM != Source->Z.LocationZM || SharedExisting->ScaleZ != Source->Z.ScaleZ))
			C.LayoutChanges.Add(TEXT("The route uses a new seam-group Z"));
		if (C.LayoutChanges.IsEmpty())
		{
			C.Mode = ERailwayLandscapeMode::InPlace;
			C.Plan.Z = *SharedExisting;
		}
		else C.Mode = ERailwayLandscapeMode::LayoutChange;
	}
	if (Source)
	{
		if (!FitsZPolicy(Source->Z, C.Plan.MinZ, C.Plan.MaxZ)) return Fail(TEXT("Heights exceed the seam-group Z range of the route"));
		C.Plan.Z = Source->Z;
		Report = RailwayLandscape::Format(C);
		return true;
	}
	// Join the seam group of untouched blocks when the heights fit, so shared borders encode alike.
	if (C.Mode != ERailwayLandscapeMode::InPlace && !C.Untouched.IsEmpty())
	{
		if (bSameAll && FitsZPolicy(*SharedAll, C.Plan.MinZ, C.Plan.MaxZ)) C.Plan.Z = *SharedAll;
		else C.Notes.Add(TEXT("The new blocks use a different seam-group Z than untouched blocks of the route; shared border vertices can differ by up to one quantization step"));
	}
	Report = RailwayLandscape::Format(C);
	return true;
}

bool FRailwayLandscapeGenerator::Generate(const FRailwayLandscapeRequest& Q, UWorld* World, FRailwayLandscapeResult& Out, FString& Report,
	const FRailwayLandscapeSource* Source)
{
	using namespace Railway::Geo;
	using namespace RailwayLandscape;
	Out = FRailwayLandscapeResult();
	FRailwayLandscapeContext C;
	if (!Analyze(Q, World, C, Report, Source)) return false;
	Out.Mode = C.Mode;
	if (C.Mode == ERailwayLandscapeMode::LayoutChange && !Q.bConfirmLayoutChange)
	{
		Report += TEXT("Refused: the layout changed. Enable Confirm Layout Change to replace the blocks; artist height layers are resampled, other content is lost.\n");
		return false;
	}
	auto& Writer = IRailwayLandscapeWriter::Get();
	{
		// Only the affected blocks: a long route never loads completely (Build 005.8).
		TArray<ALandscape*> Affected;
		for (const auto& Weak : C.Existing) if (ALandscape* L = Weak.Get()) Affected.Add(L);
		LoadBlocks(World, Affected);
	}
	for (const auto& Weak : C.Existing)
	{
		if (!Weak.IsValid() || !Writer.IsFullyLoaded(*Weak.Get()))
		{
			Report += TEXT("Refused: an existing block is not fully loaded. Load its World Partition region first.\n");
			return false;
		}
	}
	UMaterialInterface* Material = Q.Material.LoadSynchronous();
	if (!Q.Material.IsNull() && !Material)
	{
		Report += TEXT("Cannot load the selected landscape material.\n");
		return false;
	}
	TArray<const FLandscapeBlockPlan*> Blocks;
	for (const auto& B : C.Plan.Blocks) if (!B.bSkipped) Blocks.Add(&B);
	const auto& Z = C.Plan.Z;
	const uint32 SeamKey = SeamGroupKey(C.RouteId, C.OriginGroupHash, C.Plan.Layout, C.Plan.CellM, Z);
	auto AssignGrid = [&](ALandscape& L)
	{
		if (!Source) return;
		if (const ULandscapeInfo* Info = L.GetLandscapeInfo())
		{
			Info->ForEachLandscapeProxy([&](ALandscapeProxy* Proxy)
			{
				if (Proxy && Proxy != &L && Proxy->GetRuntimeGrid() != Source->RuntimeGrid)
				{
					Proxy->Modify();
					Proxy->SetRuntimeGrid(Source->RuntimeGrid);
				}
				return true;
			});
		}
	};
	FScopedSlowTask Task(float(Blocks.Num() + 1), FText::FromString(TEXT("Generating Railway landscape")));
	Task.MakeDialog(false);
	const double StartTime = FPlatformTime::Seconds();
	int32 Written = 0;
	auto Forced = [&]() { return ForceFailureAfterBlocks >= 0 && Written >= ForceFailureAfterBlocks; };
	FString Error;
	// The batch is not undoable: once anything was written, clear the history on every exit so
	// Ctrl+Z cannot bring back partial landscapes or writes that no longer match the records.
	bool bTouched = false;
	ON_SCOPE_EXIT
	{
		if (bTouched && GEditor) GEditor->ResetTransaction(FText::FromString(TEXT("Railway landscape generation")));
	};

	if (C.Mode == ERailwayLandscapeMode::InPlace)
	{
		struct FSnapshot { ALandscape* Landscape; TArray<double> Generated, Conformance; };
		TArray<FSnapshot> Snapshots;
		auto Restore = [&]()
		{
			TArray<FString> Failed;
			for (auto& S : Snapshots)
			{
				FString Why;
				if (!(Writer.SetLocked(*S.Landscape, GeneratedLayer, false, Why) && Writer.SetLocked(*S.Landscape, ConformanceLayer, false, Why)
					&& Writer.Write(*S.Landscape, GeneratedLayer, S.Generated, Why) && Writer.Write(*S.Landscape, ConformanceLayer, S.Conformance, Why)
					&& Writer.SetLocked(*S.Landscape, GeneratedLayer, true, Why) && Writer.SetLocked(*S.Landscape, ConformanceLayer, true, Why)))
				{
					Failed.Add(FString::Printf(TEXT("%s (%s)"), *S.Landscape->GetActorNameOrLabel(), *Why));
				}
			}
			return Failed.IsEmpty() ? FString(TEXT("Previous generated and conformance layers restored; artist layers untouched."))
				: TEXT("Restoring failed for ") + FString::Join(Failed, TEXT(", ")) + TEXT(". Reload the level without saving.");
		};
		struct FDone { ALandscape* Landscape; const FLandscapeBlockPlan* Block; FString Hash; };
		TArray<FDone> Done;
		for (const auto* B : Blocks)
		{
			Task.EnterProgressFrame();
			ALandscape* L = nullptr;
			for (const auto& Weak : C.Existing)
				if (Record(Weak.Get())->BlockKey == FIntPoint(B->Bx, B->By)) L = Weak.Get();
			FBlockData Data;
			FSnapshot& S = Snapshots.AddDefaulted_GetRef();
			S.Landscape = L;
			bool bOk = L && Writer.Read(*L, GeneratedLayer, S.Generated, Error) && Writer.Read(*L, ConformanceLayer, S.Conformance, Error);
			if (!bOk) Snapshots.Pop();
			bOk = bOk && !Forced() && BuildBlock(C, *B, L->GetActorLocation().Z, L->GetActorScale3D().Z, Data, Error);
			bTouched |= bOk;
			bOk = bOk && WriteBlockLayers(*L, Data, Error) && Writer.SetSeamGroup(*L, SeamKey, Error);
			if (!bOk)
			{
				// Records were not touched yet: they still describe the restored layers.
				Report += FString::Printf(TEXT("Failed at block %d,%d: %s. %s\n"), B->Bx, B->By,
					Forced() ? TEXT("forced test failure") : *Error, *Restore());
				return false;
			}
			Done.Add({L, B, DigestStored(Data.GeneratedStored)});
			++Written;
		}
		for (const auto& D : Done)
		{
			FillRecord(*Record(D.Landscape), C, *D.Block, Z, D.Hash);
			AssignGrid(*D.Landscape);
			if (Source) Record(D.Landscape)->RuntimeGrid = Source->RuntimeGrid;
			D.Landscape->MarkPackageDirty();
			Out.Blocks.Add(D.Landscape);
		}
	}
	else
	{
		// Capture artist height layers of replaced blocks before anything is created.
		TArray<FArtistCapture> Captures;
		for (const auto& Weak : C.Existing)
		{
			ALandscape* L = Weak.Get();
			const auto* R = Record(L);
			const FIntPoint Size = Writer.Resolution(*L);
			const double Base = L->GetActorLocation().Z;
			for (const FName Layer : Writer.LayerNames(*L))
			{
				if (Layer == GeneratedLayer || Layer == ConformanceLayer) continue;
				FArtistCapture& A = Captures.AddDefaulted_GetRef();
				A.Layer = Layer;
				A.MinRoute = R->MinRouteMeters;
				A.Cell = R->CellSizeMeters;
				A.Size = Size;
				if (!Writer.Read(*L, Layer, A.DeltaCm, Error))
				{
					Report += TEXT("Cannot export artist layer before replacement: ") + Error + TEXT("\n");
					return false;
				}
				for (double& V : A.DeltaCm) V -= Base;
			}
			Out.Losses.Add(FString::Printf(TEXT("Block %d,%d: weightmaps, target layers, landscape splines and foliage are not transferred"),
				R->BlockKey.X, R->BlockKey.Y));
		}
		TArray<ALandscape*> Created;
		auto Abort = [&](const FString& Why)
		{
			TArray<FString> Left;
			for (ALandscape* L : Created)
			{
				FString DeleteError;
				if (IsValid(L) && !Writer.Delete(*L, DeleteError)) Left.Add(L->GetActorNameOrLabel() + TEXT(" (") + DeleteError + TEXT(")"));
			}
			Report += Why + (Left.IsEmpty() ? FString(TEXT(" New landscapes were removed; existing blocks are unchanged.\n"))
				: TEXT(" Existing blocks are unchanged, but these new landscapes could not be removed: ") + FString::Join(Left, TEXT(", "))
					+ TEXT(". Reload the level without saving.\n"));
			Out.Blocks.Reset();
			return false;
		};
		const FRotator Rotation(0.0, C.RouteToWorld.Rotator().Yaw, 0.0);
		const double Cell = C.Plan.CellM;
		const int32 CQ = C.Plan.Layout.ComponentQuads();
		for (const auto* B : Blocks)
		{
			Task.EnterProgressFrame();
			if (Forced()) return Abort(FString::Printf(TEXT("Failed at block %d,%d: forced test failure."), B->Bx, B->By));
			const FVector2D Min(B->MinRouteM.X, B->MinRouteM.Y);
			const FVector2D Half(B->ComponentsX * CQ * Cell / 2, B->ComponentsY * CQ * Cell / 2);
			const FVector Centre = C.RouteToWorld.TransformPosition(FVector((Min.X + Half.X) * 100, (Min.Y + Half.Y) * 100, Z.LocationZM * 100));
			const FVector Corner = C.RouteToWorld.TransformPosition(FVector(Min.X * 100, Min.Y * 100, Z.LocationZM * 100));
			bTouched = true;
			ALandscape* L = Writer.Create(*World, Centre, Rotation, FVector(Cell * 100, Cell * 100, Z.ScaleZ),
				FIntPoint(B->ComponentsX, B->ComponentsY), C.Plan.Layout.SectionsPerComponent, C.Plan.Layout.QuadsPerSection,
				Material, C.Plan.Layout.WorldPartitionGridSize, Error);
			if (!L) return Abort(FString::Printf(TEXT("Block %d,%d: %s."), B->Bx, B->By, *Error));
			Created.Add(L);
			// GEO-T-UE-LS-03: Location is the centre, the actor sits at the min corner.
			if (FVector::Dist(L->GetActorLocation(), Corner) > 1.e-3 || Writer.Resolution(*L) != FIntPoint(B->VerticesX, B->VerticesY))
				return Abort(FString::Printf(TEXT("Block %d,%d placement or resolution check failed."), B->Bx, B->By));
			L->SetActorLabel(FString::Printf(TEXT("RailwayTerrain_%s_%d_%d"), *C.RouteId.ToString(), B->Bx, B->By));
			L->SetFolderPath(TEXT("Railway/Terrain"));
			FBlockData Data;
			if (!Writer.EnsureLayers(*L, {GeneratedLayer, ConformanceLayer, ArtistLayer}, Error)
				|| !BuildBlock(C, *B, L->GetActorLocation().Z, L->GetActorScale3D().Z, Data, Error) || !WriteBlockLayers(*L, Data, Error)
				|| !Writer.SetSeamGroup(*L, SeamKey, Error))
				return Abort(FString::Printf(TEXT("Block %d,%d: %s."), B->Bx, B->By, *Error));
			auto* R = NewObject<URailwayGeoTerrainBlockComponent>(L, TEXT("RailwayTerrainBlock"), RF_Transactional);
			L->AddInstanceComponent(R);
			R->RegisterComponent();
			FillRecord(*R, C, *B, Z, DigestStored(Data.GeneratedStored));
			FText PlacementError;
			if (!R->ValidatePlacement(*World->GetSubsystem<URailwayGeoSubsystem>(), PlacementError))
				return Abort(FString::Printf(TEXT("Block %d,%d: %s"), B->Bx, B->By, *PlacementError.ToString()));
			AssignGrid(*L);
			if (Source) R->RuntimeGrid = Source->RuntimeGrid;
			L->MarkPackageDirty();
			++Written;
		}
		// Resample captured artist deltas onto the new layout. Any failure aborts: the captures
		// exist only in memory, so the old blocks must stay until they are transferred.
		for (ALandscape* L : Created)
		{
			const auto* R = Record(L);
			const FIntPoint Size = Writer.Resolution(*L);
			const double BlockZ = L->GetActorLocation().Z, BlockScaleZ = L->GetActorScale3D().Z;
			TArray<FName> Names;
			for (const auto& A : Captures) Names.AddUnique(A.Layer);
			for (const FName Layer : Names)
			{
				TArray<double> Heights;
				Heights.SetNumUninitialized(Size.X * Size.Y);
				bool bAny = false;
				int32 OutOfRange = 0;
				for (int32 J = 0; J < Size.Y; ++J)
				for (int32 I = 0; I < Size.X; ++I)
				{
					const FVector2D P = R->MinRouteMeters + FVector2D(I, J) * R->CellSizeMeters;
					double Delta = 0, Sampled;
					for (const auto& A : Captures)
						if (A.Layer == Layer && A.Sample(P, Sampled)) { Delta = Sampled; bAny = true; }
					uint16 Stored;
					Heights[J * Size.X + I] = BlockZ + Delta;
					OutOfRange += !EncodeLandscapeHeight(BlockZ + Delta, BlockZ, BlockScaleZ, Stored);
				}
				if (!bAny) continue;
				if (OutOfRange)
					return Abort(FString::Printf(TEXT("Artist layer %s exceeds the new Landscape Z range at %d vertices of block %d,%d."),
						*Layer.ToString(), OutOfRange, R->BlockKey.X, R->BlockKey.Y));
				TArray<FName> Order = {GeneratedLayer, ConformanceLayer};
				for (const FName N : Names) Order.Add(N);
				if (!Writer.EnsureLayers(*L, Order, Error) || !Writer.Write(*L, Layer, Heights, Error))
					return Abort(FString::Printf(TEXT("Artist layer %s could not be restored: %s."), *Layer.ToString(), *Error));
				++Out.RestoredArtistLayers;
			}
		}
		// Artist heights that no new block covers would disappear with the old block.
		int64 Lost = 0;
		for (const auto& A : Captures)
		{
			for (int32 K = 0; K < A.DeltaCm.Num(); ++K)
			{
				if (FMath::Abs(A.DeltaCm[K]) < 1.e-3) continue;
				const FVector2D P = A.MinRoute + FVector2D(K % A.Size.X, K / A.Size.X) * A.Cell;
				Lost += !Created.ContainsByPredicate([&](const ALandscape* L) { return BlockRouteBox(*L).ExpandBy(1.e-3).IsInside(P); });
			}
		}
		if (Lost && Source) return Abort(FString::Printf(TEXT("%lld artist height samples lie outside the new blocks and would be lost."), Lost));
		if (Lost) Out.Losses.Add(FString::Printf(TEXT("%lld artist height samples lie outside the new blocks"), Lost));
		for (ALandscape* L : Created) Out.Blocks.Add(L);
		TArray<FString> OldAdapters;
		// Deleted external actors stay on disk until their emptied packages are saved, see SaveBlocks.
		for (const auto& Weak : C.Existing)
		{
			ALandscape* L = Weak.Get();
			if (!L) continue;
			if (L->IsPackageExternal()) DeletedPackages(World).AddUnique(L->GetPackage());
			if (const ULandscapeInfo* Info = L->GetLandscapeInfo())
			{
				Info->ForEachLandscapeProxy([&](ALandscapeProxy* Proxy)
				{
					if (Proxy && Proxy->IsPackageExternal()) DeletedPackages(World).AddUnique(Proxy->GetPackage());
					return true;
				});
			}
			OldAdapters.Add(World->GetPathName() + TEXT("|") + AdapterLabel(*Record(L)));
		}
		TArray<FString> NotDeleted;
		for (const auto& Weak : C.Existing)
		{
			if (Weak.IsValid() && !Writer.Delete(*Weak.Get(), Error)) NotDeleted.Add(Weak->GetActorNameOrLabel() + TEXT(" (") + Error + TEXT(")"));
		}
		for (const FString& Key : OldAdapters)
		{
			if (auto* Adapter = Adapters().FindRef(Key).Get(); Adapter && World->GetWorldPartition())
				World->GetWorldPartition()->ReleaseEditorLoaderAdapter(Adapter);
			Adapters().Remove(Key);
		}
		if (!NotDeleted.IsEmpty())
		{
			Report += TEXT("Partial: the new blocks were generated, but these old blocks could not be deleted and overlap them: ")
				+ FString::Join(NotDeleted, TEXT(", ")) + TEXT(". Delete them manually, then save.\n");
			return false;
		}
	}
	Task.EnterProgressFrame();
	Report += FString::Printf(TEXT("Generated %d block(s) in %.2f s. %s\n"), Out.Blocks.Num(), FPlatformTime::Seconds() - StartTime,
		C.Mode == ERailwayLandscapeMode::InPlace ? TEXT("Artist layers kept.") : TEXT(""));
	if (!C.Untouched.IsEmpty()) Report += FString::Printf(TEXT("%d block(s) of the route outside this region were left untouched.\n"), C.Untouched.Num());
	if (C.Plan.ClippedComponents || C.Plan.SkippedIncompleteBlocks || C.Plan.UncoveredValid)
		Report += FString::Printf(TEXT("Warning: %d components clipped, %d incomplete blocks skipped, %lld valid height samples not covered.\n"),
			C.Plan.ClippedComponents, C.Plan.SkippedIncompleteBlocks, C.Plan.UncoveredValid);
	if (Out.RestoredArtistLayers) Report += FString::Printf(TEXT("Resampled %d artist layer(s).\n"), Out.RestoredArtistLayers);
	for (const auto& Loss : Out.Losses) Report += TEXT("Loss: ") + Loss + TEXT("\n");
	Report += TEXT("Undo history was cleared. Save the level to persist the landscape.\n");
	return true;
}

bool FRailwayLandscapeGenerator::Save(UWorld* World, FString& Report)
{
	if (!World || World->WorldType != EWorldType::Editor || FPackageName::IsTempPackage(World->GetPackage()->GetName()))
	{
		Report = TEXT("Save the level under /Game first (File > Save Current Level As)");
		return false;
	}
	auto* Levels = GEditor ? GEditor->GetEditorSubsystem<ULevelEditorSubsystem>() : nullptr;
	if (!Levels || World != GEditor->GetEditorWorldContext().World() || !Levels->SaveCurrentLevel())
	{
		Report = TEXT("Saving the level or its external actor packages failed");
		return false;
	}
	Report = TEXT("Saved level and external actor packages.");
	return true;
}
