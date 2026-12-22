#include "GeoLandscapeGenerator.h"
#include "GeoLandscapeWriter.h"
#include "GeoVectorImport.h"
#include "GeoUnreal/RailwayGeoSubsystem.h"
#include "GeoUnreal/RailwayGeoTerrainBlockComponent.h"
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
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "WorldPartition/WorldPartition.h"
#include "WorldPartition/WorldPartitionEditorLoaderAdapter.h"
#include "WorldPartition/LoaderAdapter/LoaderAdapterShape.h"

const FName FRailwayLandscapeGenerator::GeneratedLayer(TEXT("RailwayGenerated"));
const FName FRailwayLandscapeGenerator::ConformanceLayer(TEXT("RailwayConformance"));
const FName FRailwayLandscapeGenerator::ArtistLayer(TEXT("Artist"));
int32 FRailwayLandscapeGenerator::ForceFailureAfterBlocks = -1;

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
	default: return TEXT("Refuse");
	}
}

static FString LayoutHash(FName RouteId, const FString& OriginHash, const FLandscapePlan& Plan, const FLandscapeBlockPlan& B)
{
	const auto& L = Plan.Layout;
	return Digest(FString::Printf(TEXT("RailwayLandscapeLayout v1|%s|%s|%d,%d|%d,%d|%d,%d|%d|%d|%d|%.17g|%.17g,%.17g"),
		*RouteId.ToString(), *OriginHash, B.Bx, B.By, B.I0, B.J0, B.ComponentsX, B.ComponentsY,
		L.QuadsPerSection, L.SectionsPerComponent, L.WorldPartitionGridSize, Plan.CellM, Plan.GridOrigin.X, Plan.GridOrigin.Y));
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
		if (!EncodeLandscapeHeight(Out.GeneratedCm[K], ActorZ, ScaleZ, Out.GeneratedStored[K])
			|| !EncodeLandscapeHeight(Out.ConformanceCm[K], ActorZ, ScaleZ, Out.ConformanceStored[K]))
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
	const FLandscapeZPolicy& Z, const FBlockData& Data)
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
	R.TerrainData = C.Terrain;
	R.ManifestHash = C.ManifestHash;
	R.OriginGroupHash = C.OriginGroupHash;
	R.FootprintHash = C.FootprintHash;
	R.LayoutHash = LayoutHash(C.RouteId, C.OriginGroupHash, C.Plan, B);
	R.GeneratedHash = DigestStored(Data.GeneratedStored);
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
	R += FString::Printf(TEXT("Height field %s, %d x %d samples in %d tiles, grid origin (%.3f, %.3f) m\n"), *C.Terrain->GetName(),
		C.GridSize.X, C.GridSize.Y, C.Terrain->Records.Num(), P.GridOrigin.X, P.GridOrigin.Y);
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
		R += FString::Printf(TEXT("  Block %d,%d: %s %d x %d components, min (%.3f, %.3f) m, missing %lld, filled %lld, incomplete components %d\n"),
			B.Bx, B.By, B.bSkipped ? TEXT("skipped") : TEXT("generate"), B.ComponentsX, B.ComponentsY, B.MinRouteM.X, B.MinRouteM.Y,
			B.Missing, B.Filled, B.IncompleteComponents);
	}
	R += FString::Printf(TEXT("Missing heights in used blocks %lld, explicitly filled %lld (policy %s)\n"), P.Missing, P.Filled,
		*PolicyName(P.Policy).ToString());
	R += FString::Printf(TEXT("Seam group Location.Z %.4f m route, Scale.Z %.6g, step %.5f cm, max quantization error %.5f cm, range +-%.2f m\n"),
		P.Z.LocationZM, P.Z.ScaleZ, P.Z.StepCm(), P.Z.StepCm() / 2, P.Z.HalfRangeM());
	R += FString::Printf(TEXT("Estimated memory: resident %.1f MiB, peak during generation %.1f MiB\n"),
		P.EstimatedResidentBytes / 1048576.0, P.EstimatedPeakBytes / 1048576.0);
	R += C.Footprint ? FString::Printf(TEXT("Conformance footprint %d vertices, clearance %.3f m, blend %.2f m\n"),
		int32(C.Footprint->Polyline.size()), C.Conformance.ClearanceM, C.Conformance.BlendWidthM) : FString(TEXT("Conformance layer neutral (no footprint)\n"));
	static const TCHAR* Modes[] = {TEXT("new landscape"), TEXT("in-place regeneration (artist layers kept)"), TEXT("layout change (needs confirmation)")};
	R += FString::Printf(TEXT("Existing blocks %d, mode: %s\n"), C.Existing.Num(), Modes[int32(C.Mode)]);
	for (const auto& Reason : C.LayoutChanges) R += TEXT("  ") + Reason + TEXT("\n");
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
		if (!Value || !Value->TryGetArray(XYZ) || XYZ->Num() != 3)
		{
			Error = TEXT("Footprint vertices must be [x, y, z] in route metres");
			return false;
		}
		F.Polyline.push_back({(*XYZ)[0]->AsNumber(), (*XYZ)[1]->AsNumber(), (*XYZ)[2]->AsNumber()});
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
		auto* Adapter = Partition->CreateEditorLoaderAdapter<FLoaderAdapterShape>(World, Box,
			FString::Printf(TEXT("Railway terrain %s %d,%d"), *R->RouteDefinitionId.ToString(), R->BlockKey.X, R->BlockKey.Y));
		Adapter->GetLoaderAdapter()->Load();
	}
}

bool FRailwayLandscapeGenerator::Analyze(const FRailwayLandscapeRequest& Q, UWorld* World, FRailwayLandscapeContext& C, FString& Report)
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
	URailwayTerrainDataAsset* Terrain = Q.TerrainData.LoadSynchronous();
	if (!Geo || !Terrain) return Fail(TEXT("Select an imported RailwayTerrainDataAsset"));
	C.OriginGroupHash = Geo->ComputeOriginGroupHash();
	if (Terrain->OriginGroupHash != C.OriginGroupHash) return Fail(TEXT("Height field was imported for a different route origin; reimport it"));
	if (Terrain->VerticalCrs.Authority != Geo->VerticalCrs.Authority || Terrain->VerticalCrs.Code != Geo->VerticalCrs.Code)
		return Fail(TEXT("Height field vertical CRS differs from the route vertical CRS"));
	FRasterGrid Grid;
	FString Error;
	if (!UnpackRaster(*Terrain, Grid, Error)) return Fail(TEXT("Cannot read height field. ") + Error);

	FLandscapeRegion Region;
	TOptional<FVectorCorridorRegion> Corridor;
	switch (Q.Region)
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
	for (const auto& Record : Terrain->Records) Hashes += Record.ContentHash;
	C.ManifestHash = RailwayLandscape::Digest(Hashes);
	C.World = World;
	C.Anchor = Anchor;
	C.Route = Route;
	C.Geo = Geo;
	C.Terrain = Terrain;
	C.RouteId = Route->DefinitionId;
	C.RouteToWorld = *Placement;
	C.GridSize = FIntPoint(Grid.Width, Grid.Height);

	// Regeneration mode (EDITOR_INTEGRATION §6).
	TArray<ALandscape*> Existing = FindBlocks(World, C.RouteId);
	for (ALandscape* L : Existing) C.Existing.Add(L);
	if (!Existing.IsEmpty())
	{
		TMap<FIntPoint, const FLandscapeBlockPlan*> Planned2;
		for (const auto& B : C.Plan.Blocks) if (!B.bSkipped) Planned2.Add(FIntPoint(B.Bx, B.By), &B);
		TOptional<FLandscapeZPolicy> Shared;
		bool bSameZ = true;
		for (ALandscape* L : Existing)
		{
			const auto* R = RailwayLandscape::Record(L);
			const FIntPoint Key = R->BlockKey;
			FText PlacementError;
			const auto* const* B = Planned2.Find(Key);
			if (!B) C.LayoutChanges.Add(FString::Printf(TEXT("Block %d,%d is no longer part of the layout"), Key.X, Key.Y));
			else if (R->LayoutHash != RailwayLandscape::LayoutHash(C.RouteId, C.OriginGroupHash, C.Plan, **B))
				C.LayoutChanges.Add(FString::Printf(TEXT("Block %d,%d layout differs (components, quads, cell, origin or grid)"), Key.X, Key.Y));
			else if (!R->ValidatePlacement(*Registry, PlacementError))
				C.LayoutChanges.Add(FString::Printf(TEXT("Block %d,%d placement: %s"), Key.X, Key.Y, *PlacementError.ToString()));
			FLandscapeZPolicy Z;
			Z.LocationZM = R->SeamLocationZMeters;
			Z.ScaleZ = R->ScaleZ;
			if (Shared && (Shared->LocationZM != Z.LocationZM || Shared->ScaleZ != Z.ScaleZ)) bSameZ = false;
			Shared = Z;
		}
		for (const auto& Pair : Planned2)
		{
			if (!Existing.ContainsByPredicate([&](const ALandscape* L) { return RailwayLandscape::Record(L)->BlockKey == Pair.Key; }))
				C.LayoutChanges.Add(FString::Printf(TEXT("Block %d,%d is new"), Pair.Key.X, Pair.Key.Y));
		}
		if (!bSameZ) C.LayoutChanges.Add(TEXT("Existing blocks use different seam-group Z settings"));
		else if (!FitsZPolicy(*Shared, C.Plan.MinZ, C.Plan.MaxZ))
			C.LayoutChanges.Add(TEXT("New heights exceed the existing Landscape Z range"));
		if (C.LayoutChanges.IsEmpty())
		{
			C.Mode = ERailwayLandscapeMode::InPlace;
			C.Plan.Z = *Shared;
		}
		else C.Mode = ERailwayLandscapeMode::LayoutChange;
	}
	Report = RailwayLandscape::Format(C);
	return true;
}

bool FRailwayLandscapeGenerator::Generate(const FRailwayLandscapeRequest& Q, UWorld* World, FRailwayLandscapeResult& Out, FString& Report)
{
	using namespace Railway::Geo;
	using namespace RailwayLandscape;
	Out = FRailwayLandscapeResult();
	if (const ARailwayRouteAnchor* Anchor = Q.Anchor.Get())
	{
		if (const URailwayRouteDefinition* Route = Anchor->Route.LoadSynchronous())
		{
			LoadBlocks(World, FindBlocks(World, Route->DefinitionId));
		}
	}
	FRailwayLandscapeContext C;
	if (!Analyze(Q, World, C, Report)) return false;
	Out.Mode = C.Mode;
	if (C.Mode == ERailwayLandscapeMode::LayoutChange && !Q.bConfirmLayoutChange)
	{
		Report += TEXT("Refused: the layout changed. Enable Confirm Layout Change to replace the blocks; artist height layers are resampled, other content is lost.\n");
		return false;
	}
	auto& Writer = IRailwayLandscapeWriter::Get();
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
	const double ActorZ = C.RouteToWorld.GetLocation().Z + 100.0 * Z.LocationZM;
	FScopedSlowTask Task(float(Blocks.Num() + 1), FText::FromString(TEXT("Generating Railway landscape")));
	Task.MakeDialog(false);
	const double StartTime = FPlatformTime::Seconds();
	int32 Written = 0;
	auto Forced = [&]() { return ForceFailureAfterBlocks >= 0 && Written >= ForceFailureAfterBlocks; };
	FString Error;

	if (C.Mode == ERailwayLandscapeMode::InPlace)
	{
		struct FSnapshot { ALandscape* Landscape; TArray<double> Generated, Conformance; };
		TArray<FSnapshot> Snapshots;
		auto Restore = [&]()
		{
			for (auto& S : Snapshots)
			{
				FString Ignored;
				Writer.SetLocked(*S.Landscape, GeneratedLayer, false, Ignored);
				Writer.SetLocked(*S.Landscape, ConformanceLayer, false, Ignored);
				Writer.Write(*S.Landscape, GeneratedLayer, S.Generated, Ignored);
				Writer.Write(*S.Landscape, ConformanceLayer, S.Conformance, Ignored);
				Writer.SetLocked(*S.Landscape, GeneratedLayer, true, Ignored);
				Writer.SetLocked(*S.Landscape, ConformanceLayer, true, Ignored);
			}
		};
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
			bOk = bOk && !Forced() && BuildBlock(C, *B, L->GetActorLocation().Z, L->GetActorScale3D().Z, Data, Error)
				&& WriteBlockLayers(*L, Data, Error);
			if (!bOk)
			{
				Restore();
				Report += FString::Printf(TEXT("Failed at block %d,%d: %s. Previous generated and conformance layers restored; artist layers untouched.\n"),
					B->Bx, B->By, Forced() ? TEXT("forced test failure") : *Error);
				return false;
			}
			FillRecord(*Record(L), C, *B, Z, Data);
			L->MarkPackageDirty();
			Out.Blocks.Add(L);
			++Written;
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
			for (ALandscape* L : Created)
			{
				FString Ignored;
				if (IsValid(L)) Writer.Delete(*L, Ignored);
			}
			Report += Why + TEXT(" New landscapes were removed; existing blocks are unchanged.\n");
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
				|| !BuildBlock(C, *B, L->GetActorLocation().Z, L->GetActorScale3D().Z, Data, Error) || !WriteBlockLayers(*L, Data, Error))
				return Abort(FString::Printf(TEXT("Block %d,%d: %s."), B->Bx, B->By, *Error));
			auto* R = NewObject<URailwayGeoTerrainBlockComponent>(L, TEXT("RailwayTerrainBlock"), RF_Transactional);
			L->AddInstanceComponent(R);
			R->RegisterComponent();
			FillRecord(*R, C, *B, Z, Data);
			FText PlacementError;
			if (!R->ValidatePlacement(*World->GetSubsystem<URailwayGeoSubsystem>(), PlacementError))
				return Abort(FString::Printf(TEXT("Block %d,%d: %s"), B->Bx, B->By, *PlacementError.ToString()));
			L->MarkPackageDirty();
			++Written;
		}
		// Resample captured artist deltas onto the new layout.
		for (ALandscape* L : Created)
		{
			const auto* R = Record(L);
			const FIntPoint Size = Writer.Resolution(*L);
			TArray<FName> Names;
			for (const auto& A : Captures) Names.AddUnique(A.Layer);
			for (const FName Layer : Names)
			{
				TArray<double> Heights;
				Heights.SetNumUninitialized(Size.X * Size.Y);
				bool bAny = false;
				for (int32 J = 0; J < Size.Y; ++J)
				for (int32 I = 0; I < Size.X; ++I)
				{
					const FVector2D P = R->MinRouteMeters + FVector2D(I, J) * R->CellSizeMeters;
					double Delta = 0, Sampled;
					for (const auto& A : Captures)
						if (A.Layer == Layer && A.Sample(P, Sampled)) { Delta = Sampled; bAny = true; }
					Heights[J * Size.X + I] = L->GetActorLocation().Z + Delta;
				}
				if (!bAny) continue;
				TArray<FName> Order = {GeneratedLayer, ConformanceLayer};
				for (const FName N : Names) Order.Add(N);
				if (!Writer.EnsureLayers(*L, Order, Error) || !Writer.Write(*L, Layer, Heights, Error))
				{
					Out.Losses.Add(FString::Printf(TEXT("Artist layer %s could not be restored: %s"), *Layer.ToString(), *Error));
					continue;
				}
				++Out.RestoredArtistLayers;
			}
		}
		for (const auto& Weak : C.Existing)
		{
			if (Weak.IsValid() && !Writer.Delete(*Weak.Get(), Error))
				Out.Losses.Add(TEXT("Old block could not be deleted: ") + Error);
		}
		for (ALandscape* L : Created) Out.Blocks.Add(L);
	}
	Task.EnterProgressFrame();
	if (GEditor) GEditor->ResetTransaction(FText::FromString(TEXT("Railway landscape generation")));
	Report += FString::Printf(TEXT("Generated %d block(s) in %.2f s. %s\n"), Out.Blocks.Num(), FPlatformTime::Seconds() - StartTime,
		C.Mode == ERailwayLandscapeMode::InPlace ? TEXT("Artist layers kept.") : TEXT(""));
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
