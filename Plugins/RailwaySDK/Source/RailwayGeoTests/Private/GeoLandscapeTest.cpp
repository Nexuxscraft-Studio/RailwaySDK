#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"
#include "GeoCore/LandscapePlan.h"
#include "GeoLandscapeGenerator.h"
#include "GeoLandscapeWriter.h"
#include "GeoUnreal/RailwayGeoSubsystem.h"
#include "GeoUnreal/RailwayGeoTerrainBlockComponent.h"
#include "GeoUnreal/RailwayRouteAnchor.h"
#include "GeoUnreal/RasterManifest.h"
#include "IGeoAssetWriter.h"
#include "RailwayDefinitions.h"
#include "Editor.h"
#include "EngineUtils.h"
#include "Landscape.h"
#include "LandscapeDataAccess.h"
#include "LandscapeStreamingProxy.h"
#include "LevelEditorSubsystem.h"
#include "Misc/DataValidation.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "UObject/SavePackage.h"
#include <random>

namespace RailwayLandscapeTest
{
using namespace Railway::Geo;

// Synthetic terrain, route metres. Hole (NoData) at x 150..170, y -20..20.
double Terrain(double X, double Y, double Offset)
{
	return 10.0 + 3.0 * FMath::Sin(X / 37.0) + 0.01 * X + 2.0 * FMath::Cos(Y / 53.0) + Offset;
}

FRasterGrid MakeGrid(double Offset, int32 Side = 1021, double Origin = -510)
{
	FRasterGrid G;
	G.Width = G.Height = Side;
	G.Origin = {Origin, Origin};
	G.Column = {1, 0};
	G.Row = {0, 1};
	G.Values.resize(size_t(Side) * Side);
	G.Valid.resize(G.Values.size(), 1);
	for (int32 J = 0; J < Side; ++J)
	for (int32 I = 0; I < Side; ++I)
	{
		const double X = Origin + I, Y = Origin + J;
		const size_t K = size_t(J) * Side + I;
		G.Values[K] = Terrain(X, Y, Offset);
		if (X >= 150 && X <= 170 && Y >= -20 && Y <= 20) { G.Valid[K] = 0; G.Values[K] = 0; }
	}
	return G;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayLandscapePlanTest, "Railway.Geo.Landscape.Plan",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRailwayLandscapePlanTest::RunTest(const FString&)
{
	using namespace Railway::Geo;
	using namespace RailwayLandscapeTest;
	std::string Why;
	FLandscapeLayoutSpec L;
	L.QuadsPerSection = 64;
	TestFalse(TEXT("Reject quad count"), ValidateLayout(L, Why));
	L.QuadsPerSection = 15;
	L.ComponentsPerBlock = 17;
	L.bWorldPartition = true;
	TestFalse(TEXT("Reject WP block above 16 components"), ValidateLayout(L, Why));
	L.ComponentsPerBlock = 2;
	TestTrue(TEXT("Accept 15 quads, 2 components"), ValidateLayout(L, Why));

	// 129 x 129 grid from -64 m; hole near (40..50, 0..10).
	FRasterGrid G = MakeGrid(0, 129, -64);
	for (int32 J = 64; J <= 74; ++J)
	for (int32 I = 104; I <= 114; ++I) G.Valid[size_t(J) * 129 + I] = 0;
	FLandscapeRegion Region;
	Region.RouteBox = {{-60, -60}, {25, -5}};
	FLandscapePlan P;
	if (!TestTrue(TEXT("Plan without NoData"), PlanLandscape(G, Region, L, ELandscapeNoDataPolicy::Refuse, 0, P, Why)))
	{
		AddError(UTF8_TO_TCHAR(Why.c_str()));
		return false;
	}
	// i 4..89 -> components 0..5 -> blocks 0..2 in X; j 4..59 -> components 0..3 -> blocks 0..1 in Y.
	TestEqual(TEXT("Blocks"), int32(P.Blocks.size()), 6);
	TestEqual(TEXT("Used components"), P.UsedComponents, 24);
	// The lattice is anchored at the route origin: component -4 starts at route -60 m (grid index 4).
	TestEqual(TEXT("First block origin on the route lattice"), P.Blocks[0].MinRouteM.X, -60.0);
	TestEqual(TEXT("First block key"), FIntPoint(P.Blocks[0].Bx, P.Blocks[0].By), FIntPoint(-2, -2));
	TestEqual(TEXT("Block 1 starts on lattice"), P.Blocks[1].I0, 34);
	{
		// Same ground from a differently sized import: identical keys and borders (QA 005.7 finding 1).
		FRasterGrid Wide = MakeGrid(0, 201, -100);
		FLandscapePlan PW;
		bool bSame = PlanLandscape(Wide, Region, L, ELandscapeNoDataPolicy::Refuse, 0, PW, Why) && PW.Blocks.size() == P.Blocks.size();
		for (size_t K = 0; bSame && K < P.Blocks.size(); ++K)
			bSame = PW.Blocks[K].Bx == P.Blocks[K].Bx && PW.Blocks[K].By == P.Blocks[K].By
				&& PW.Blocks[K].MinRouteM.X == P.Blocks[K].MinRouteM.X && PW.Blocks[K].MinRouteM.Y == P.Blocks[K].MinRouteM.Y
				&& PW.Blocks[K].ComponentsX == P.Blocks[K].ComponentsX && PW.Blocks[K].ComponentsY == P.Blocks[K].ComponentsY;
		TestTrue(TEXT("Block keys independent of the import extent"), bSame);
		FRasterGrid Off = MakeGrid(0, 129, -63.5);
		TestFalse(TEXT("Grid origin off the route cell lattice refused"), PlanLandscape(Off, Region, L, ELandscapeNoDataPolicy::Refuse, 0, PW, Why));
	}
	TestEqual(TEXT("Union width"), P.UnionWidth, 91);
	TestTrue(TEXT("Heights equal source"), P.HeightAt(30, 15) == G.Values[15 * 129 + 30] && P.FlagAt(30, 15) == 1);

	Region.RouteBox = {{-60, -60}, {50, 8}};
	TestFalse(TEXT("Refuse NoData by default"), PlanLandscape(G, Region, L, ELandscapeNoDataPolicy::Refuse, 0, P, Why));
	TestTrue(TEXT("Refusal names vertex count"), FString(UTF8_TO_TCHAR(Why.c_str())).Contains(TEXT("have no height")));
	FLandscapePlan Skip, Fill, Fill2;
	TestTrue(TEXT("Skip incomplete blocks"), PlanLandscape(G, Region, L, ELandscapeNoDataPolicy::SkipIncompleteBlocks, 0, Skip, Why));
	TestTrue(TEXT("Skipped block reported"), Skip.UsedBlocks < int32(Skip.Blocks.size()) && Skip.Missing == 0);
	TestTrue(TEXT("Explicit fill"), PlanLandscape(G, Region, L, ELandscapeNoDataPolicy::FillFlagged, 0, Fill, Why)
		&& PlanLandscape(G, Region, L, ELandscapeNoDataPolicy::FillFlagged, 0, Fill2, Why));
	TestEqual(TEXT("Filled vertices counted"), Fill.Filled, int64(11 * 11));
	TestTrue(TEXT("Deterministic fill"), Fill.Heights == Fill2.Heights && Fill.Flags == Fill2.Flags);
	TestTrue(TEXT("Fill from nearest valid sample"), Fill.FlagAt(104, 69) == 2 && Fill.HeightAt(104, 69) == G.Values[69 * 129 + 103]);

	{
		// ClipToValidData (owner decision 005.7): the hole (x 40..50, y 0..10) makes the lower row of
		// block 1,0 (x 30..60, y 0..30) incomplete, and through the shared vertex row y 0 also the upper
		// row of block 1,-1 (y -30..0). Each keeps its other row of two components.
		FLandscapeRegion ClipRegion;
		ClipRegion.RouteBox = {{-60, -60}, {50, 25}};
		FLandscapePlan Clip, Clip2;
		TestFalse(TEXT("Same region refused by default"), PlanLandscape(G, ClipRegion, L, ELandscapeNoDataPolicy::Refuse, 0, Clip, Why));
		TestTrue(TEXT("Clip to valid data"), PlanLandscape(G, ClipRegion, L, ELandscapeNoDataPolicy::ClipToValidData, 0, Clip, Why)
			&& PlanLandscape(G, ClipRegion, L, ELandscapeNoDataPolicy::ClipToValidData, 0, Clip2, Why));
		TestEqual(TEXT("Clipped plan has no missing or filled height"), Clip.Missing + Clip.Filled, int64(0));
		TestEqual(TEXT("Four components clipped"), Clip.ClippedComponents, 4);
		const FLandscapeBlockPlan *B10 = nullptr, *B1m = nullptr;
		for (const auto& B : Clip.Blocks)
		{
			if (B.Bx == 1 && B.By == 0) B10 = &B;
			if (B.Bx == 1 && B.By == -1) B1m = &B;
		}
		TestTrue(TEXT("Block 1,0 clipped to its complete upper row"), B10 && !B10->bSkipped && B10->ComponentsX == 2 && B10->ComponentsY == 1
			&& B10->MinRouteM.X == 30.0 && B10->MinRouteM.Y == 15.0 && B10->Missing == 0);
		TestTrue(TEXT("Block 1,-1 clipped to its complete lower row"), B1m && !B1m->bSkipped && B1m->ComponentsY == 1 && B1m->MinRouteM.Y == -30.0);
		// x 31..60, y -14..14 lose coverage (x 30, y -15 and y 15 stay covered), minus the 11 x 11 hole cells.
		TestEqual(TEXT("Uncovered valid samples reported"), Clip.UncoveredValid, int64(30 * 29 - 121));
		TestTrue(TEXT("Deterministic clip"), Clip.Heights == Clip2.Heights && Clip.UncoveredValid == Clip2.UncoveredValid);
		FLandscapePlan Skip2;
		TestTrue(TEXT("Skip reports uncovered samples too"), PlanLandscape(G, ClipRegion, L, ELandscapeNoDataPolicy::SkipIncompleteBlocks, 0, Skip2, Why)
			&& Skip2.SkippedIncompleteBlocks == 2 && Skip2.UncoveredValid > Clip.UncoveredValid);
	}

	Region.RouteBox = {{40, 40}, {80, 80}};
	TestFalse(TEXT("Vertices outside the grid are missing"), PlanLandscape(G, Region, L, ELandscapeNoDataPolicy::Refuse, 0, P, Why));
	Region.RouteBox = {{-60, -60}, {25, 25}};
	Region.Include = [](FGeoVec2 V) { return FMath::Abs(V.Y + 40) < 3; };
	TestTrue(TEXT("Corridor plan"), PlanLandscape(G, Region, L, ELandscapeNoDataPolicy::Refuse, 0, P, Why));
	TestTrue(TEXT("Blocks outside corridor skipped"), P.UsedBlocks == 3 && P.Blocks.size() == 9);

	FLandscapeZPolicy Z;
	TestTrue(TEXT("Z policy"), ChooseZPolicy(5.89, 18.74, 0, Z));
	TestTrue(TEXT("Z policy fits data"), FitsZPolicy(Z, 5.89, 18.74) && !FitsZPolicy(Z, 5.89, 30));
	TestEqual(TEXT("Seam group centre"), Z.LocationZM, (5.89 + 18.74) / 2);
	TestTrue(TEXT("Scale.Z on 1/1024 grid"), Z.ScaleZ * 1024 == FMath::RoundToDouble(Z.ScaleZ * 1024));
	std::mt19937_64 Random(507);
	std::uniform_real_distribution<double> Height(-600.0, 600.0);
	int32 Mismatch = 0;
	double MaxError = 0;
	for (int32 K = 0; K < 100000; ++K)
	{
		const double H = 123456.0 + Height(Random), Actor = 123456.0, Scale = 2.5;
		uint16 Stored;
		if (!EncodeLandscapeHeight(H, Actor, Scale, Stored)) { ++Mismatch; continue; }
		// Engine formula (UE 5.9 ULandscapeEditorSubsystem::SetHeightmapData).
		const uint16 Engine = LandscapeDataAccess::GetTexHeight(static_cast<float>((H - Actor) / Scale));
		Mismatch += Engine != Stored;
		const double Back = Actor + LandscapeDataAccess::GetLocalHeight(Engine) * Scale;
		MaxError = FMath::Max(MaxError, FMath::Abs(Back - H));
		Mismatch += RecoverLandscapeStored(Back, Actor, Scale) != Stored || DecodeLandscapeHeight(Stored, Actor, Scale) != Back;
	}
	TestEqual(TEXT("Encode matches engine"), Mismatch, 0);
	// Half a step plus float32 rounding of the local height (UE stores via float).
	TestTrue(TEXT("Quantization error <= Scale.Z/256 cm + float"), MaxError <= 2.5 / 256 + 1.e-4);
	AddInfo(FString::Printf(TEXT("Max quantization error %.6f cm at Scale.Z 2.5 (bound %.6f cm)"), MaxError, 2.5 / 256));
	uint16 Ignored;
	TestFalse(TEXT("Out of range is refused, not clamped"), EncodeLandscapeHeight(1000.0, 0.0, 1.0, Ignored));

	FTrackbedFootprint F;
	F.Polyline = {{0, 0, 10}, {100, 0, 10}};
	F.LeftHalfWidthM = F.RightHalfWidthM = 2;
	F.UndersideOffsetM = 0.5;
	FConformanceSpec S;
	S.ClearanceM = 0.1;
	S.BlendWidthM = 5;
	TestTrue(TEXT("Footprint valid"), ValidateFootprint(F, S, Why));
	TestEqual(TEXT("Lower inside right half width"), ConformanceDelta(F, S, {50, 1}, 10), 9.4 - 10, 1.e-12);
	TestEqual(TEXT("Lower inside left half width"), ConformanceDelta(F, S, {50, -1.5}, 10), 9.4 - 10, 1.e-12);
	TestEqual(TEXT("Terrain below underside unchanged"), ConformanceDelta(F, S, {50, 1}, 9), 0.0);
	TestEqual(TEXT("Linear blend"), ConformanceDelta(F, S, {50, 4.5}, 10), 0.5 * (9.4 - 10), 1.e-12);
	TestEqual(TEXT("Outside blend"), ConformanceDelta(F, S, {50, 8}, 10), 0.0);
	TestEqual(TEXT("Before polyline start"), ConformanceDelta(F, S, {-1, 0}, 10), 0.0);
	F.LeftHalfWidthM = -1;
	TestFalse(TEXT("Reject negative half width"), ValidateFootprint(F, S, Why));

	FTrackbedFootprint Parsed;
	FString Error;
	TestTrue(TEXT("Parse footprint JSON"), FRailwayLandscapeGenerator::ParseFootprint(TEXT(
		"{\"format\":\"RailwayTrackbedFootprint\",\"version\":1,\"units\":\"m\",\"frame\":\"route\","
		"\"polyline\":[[0,0,1],[10,0,1.5]],\"leftHalfWidth\":2,\"rightHalfWidth\":2.5,\"undersideOffset\":0.6,\"sourceHash\":\"x\"}"), Parsed, Error)
		&& Parsed.Polyline.size() == 2 && Parsed.RightHalfWidthM == 2.5);
	TestFalse(TEXT("Reject unversioned footprint"), FRailwayLandscapeGenerator::ParseFootprint(TEXT("{\"polyline\":[]}"), Parsed, Error));
	return true;
}

namespace RailwayLandscapeTest
{
struct FState
{
	FString Folder, Map;
	FName RouteId;
	TWeakObjectPtr<ARailwayRouteAnchor> Anchor;
	TSoftObjectPtr<URailwayTerrainDataAsset> Terrain;
	FRailwayLandscapeRequest Request;
	TMap<FIntPoint, FString> Hashes;
	FString FootprintFile;
	double ArtistDeltaCm = 200;
};

UWorld* World() { return GEditor->GetEditorWorldContext().World(); }

URailwayGeoTerrainBlockComponent* Record(ALandscape* L) { return L ? L->FindComponentByClass<URailwayGeoTerrainBlockComponent>() : nullptr; }

bool SaveAsset(UObject* Asset)
{
	FSavePackageArgs Args;
	Args.TopLevelFlags = RF_Public | RF_Standalone;
	UPackage* Package = Asset->GetOutermost();
	return UPackage::SavePackage(Package, Asset, *FPackageName::LongPackageNameToFilename(Package->GetName(),
		FPackageName::GetAssetPackageExtension()), Args);
}

bool WriteTerrain(URailwayTerrainDataAsset& Asset, const URailwayGeoDefinition& Geo, double Offset, FString& Error)
{
	FRasterGrid G = MakeGrid(Offset);
	if (!PackRaster(G, Asset, Error)) return false;
	Asset.OriginGroupHash = Geo.ComputeOriginGroupHash();
	Asset.VerticalCrs = Geo.VerticalCrs;
	Asset.MarkPackageDirty();
	return SaveAsset(&Asset);
}

/** Expected stored value of the generated layer at a block vertex. */
uint16 ExpectedStored(const FState& S, ALandscape& L, int32 I, int32 J, double Offset)
{
	const auto* R = Record(&L);
	const double X = R->MinRouteMeters.X + I * R->CellSizeMeters, Y = R->MinRouteMeters.Y + J * R->CellSizeMeters;
	const double AnchorZ = S.Anchor->GetActorLocation().Z;
	uint16 V = 0;
	EncodeLandscapeHeight(AnchorZ + 100 * Terrain(X, Y, Offset), L.GetActorLocation().Z, L.GetActorScale3D().Z, V);
	return V;
}

bool CheckGenerated(FAutomationTestBase& T, const FState& S, ALandscape& L, double Offset, const TCHAR* What)
{
	TArray<double> H;
	FString Error;
	if (!IRailwayLandscapeWriter::Get().Read(L, FRailwayLandscapeGenerator::GeneratedLayer, H, Error))
	{
		T.AddError(Error);
		return false;
	}
	const FIntPoint Size = IRailwayLandscapeWriter::Get().Resolution(L);
	const auto* R = Record(&L);
	int32 Bad = 0;
	double MaxError = 0;
	for (int32 J = 0; J < Size.Y; ++J)
	for (int32 I = 0; I < Size.X; ++I)
	{
		const uint16 Stored = RecoverLandscapeStored(H[J * Size.X + I], L.GetActorLocation().Z, L.GetActorScale3D().Z);
		Bad += Stored != ExpectedStored(S, L, I, J, Offset);
		const double X = R->MinRouteMeters.X + I * R->CellSizeMeters, Y = R->MinRouteMeters.Y + J * R->CellSizeMeters;
		MaxError = FMath::Max(MaxError, FMath::Abs(H[J * Size.X + I] - (S.Anchor->GetActorLocation().Z + 100 * Terrain(X, Y, Offset))));
	}
	T.TestEqual(FString::Printf(TEXT("%s: stored values of block %d,%d"), What, R->BlockKey.X, R->BlockKey.Y), Bad, 0);
	T.TestTrue(FString::Printf(TEXT("%s: quantization within Scale.Z/256 + float"), What), MaxError <= R->ScaleZ / 256 + 1.e-3);
	return Bad == 0;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayLandscapeGenerateTest, "Railway.Geo.Landscape.Generate",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRailwayLandscapeGenerateTest::RunTest(const FString&)
{
	using namespace Railway::Geo;
	using namespace RailwayLandscapeTest;
	// Explicit opt-in: creates and opens a World Partition level and persists synthetic packages.
	if (!FParse::Param(FCommandLine::Get(), TEXT("RailwayLandscapeTest")))
	{
		AddInfo(TEXT("Skipped. Use a disposable project copy and -RailwayLandscapeTest."));
		return true;
	}
	auto S = MakeShared<FState>();
	const FString Id = FGuid::NewGuid().ToString().Left(8);
	S->Folder = TEXT("/Game/Landscape507_") + Id;
	S->Map = S->Folder / TEXT("Map");
	auto* Levels = GEditor->GetEditorSubsystem<ULevelEditorSubsystem>();
	auto* Geo = NewObject<URailwayGeoDefinition>();
	auto* TerrainDef = NewObject<URailwayTerrainDefinition>();
	auto* Route = NewObject<URailwayRouteDefinition>();
	Geo->DefinitionId = *(TEXT("Geo507_") + Id);
	TerrainDef->DefinitionId = *(TEXT("Terrain507_") + Id);
	Route->DefinitionId = *(TEXT("Route507_") + Id);
	S->RouteId = Route->DefinitionId;
	Geo->DisplayName = TerrainDef->DisplayName = Route->DisplayName = FText::FromString(TEXT("Landscape 507"));
	Geo->bHasGeographicReference = true;
	Geo->LatitudeDegrees = 51.73; Geo->LongitudeDegrees = 11.14; Geo->ElevationMeters = 200;
	Geo->OriginHeightSource = ERailwayOriginHeightSource::AssignedByUser;
	Geo->GeographicCrs.Authority = TEXT("EPSG");
	Geo->GeographicCrs.Code = TEXT("4258");
	Geo->GeographicCrs.Kind = ERailwayCrsKind::Geographic2D;
	Geo->GeographicCrs.Resolution = ERailwayCrsResolution::AssignedByUser;
	Geo->VerticalCrs = Geo->GeographicCrs;
	Geo->VerticalCrs.Code = TEXT("7837");
	Geo->VerticalCrs.Kind = ERailwayCrsKind::Vertical;
	Geo->VerticalCrs.HeightKind = ERailwayHeightKind::Normal;
	Geo->RouteProjectionScaleMode = ERailwayRouteProjectionScaleMode::Ellipsoid;
	Geo->RouteProjectionScaleFactor = 1;
	FText Reason;
	if (!IGeoAssetWriter::Get().CreateRouteSet(S->Folder, *Geo, *TerrainDef, *Route, Reason))
	{
		AddError(Reason.ToString());
		return false;
	}
	const FString GeoId = Geo->DefinitionId.ToString(), RouteName = Route->DefinitionId.ToString();
	const auto* SavedGeo = LoadObject<URailwayGeoDefinition>(nullptr, *(S->Folder / GeoId + TEXT(".") + GeoId));
	if (!SavedGeo) return false;
	auto* Package = CreatePackage(*(S->Folder / TEXT("Height507")));
	auto* Height = NewObject<URailwayTerrainDataAsset>(Package, TEXT("Height507"), RF_Public | RF_Standalone);
	FString Error;
	if (!WriteTerrain(*Height, *SavedGeo, 0, Error)) { AddError(Error); return false; }
	S->Terrain = Height;

	if (!Levels->NewLevel(S->Map, true)) return false;
	UWorld* W = World();
	if (!W->GetWorldPartition()) return false;
	// Large World Coordinates: anchor 100 km east, 50 km south, rotated 30 degrees.
	auto* Anchor = W->SpawnActor<ARailwayRouteAnchor>(FVector(1.0e7, -5.0e6, 12345.0), FRotator(0, 30, 0));
	Anchor->Route = TSoftObjectPtr<URailwayRouteDefinition>(FSoftObjectPath(S->Folder / RouteName + TEXT(".") + RouteName));
	if (!Anchor->RegisterRoute(Reason)) { AddError(Reason.ToString()); return false; }
	S->Anchor = Anchor;
	if (!Levels->SaveCurrentLevel()) return false;

	auto& Q = S->Request;
	Q.Anchor = Anchor;
	Q.TerrainData = S->Terrain;
	Q.Region = ERailwayLandscapeRegion::RouteBounds;
	Q.QuadsPerSection = 31;
	Q.ComponentsPerBlock = 4;
	Q.WorldPartitionGridSize = 2;
	Q.VerticalHeadroomMeters = 20;
	Q.MinRouteMeters = FVector2D(-100, -60);
	Q.MaxRouteMeters = FVector2D(160, 60);
	FRailwayLandscapeResult Result;
	FString Report;
	TestFalse(TEXT("NoData refused (GEO-T-UE-LS-07)"), FRailwayLandscapeGenerator::Generate(Q, W, Result, Report));
	TestTrue(TEXT("Refusal leaves no landscape"), FRailwayLandscapeGenerator::FindBlocks(W, S->RouteId).IsEmpty());
	Q.MaxRouteMeters = FVector2D(100, 60);
	FRailwayLandscapeContext Context;
	if (!FRailwayLandscapeGenerator::Analyze(Q, W, Context, Report)) { AddError(Report); return false; }
	AddInfo(Report);
	TestTrue(TEXT("Analysis lists extent, resolution, heights, components and memory"), Report.Contains(TEXT("Terrain extent"))
		&& Report.Contains(TEXT("Raster resolution 1 m")) && Report.Contains(TEXT("EPSG:7837")) && Report.Contains(TEXT("components"))
		&& Report.Contains(TEXT("Estimated memory")) && Report.Contains(TEXT("Missing heights in used blocks 0")));
	if (!FRailwayLandscapeGenerator::Generate(Q, W, Result, Report)) { AddError(Report); return false; }
	AddInfo(Report);
	auto Blocks = FRailwayLandscapeGenerator::FindBlocks(W, S->RouteId);
	TestEqual(TEXT("Four blocks"), Blocks.Num(), 4);
	auto* Registry = W->GetSubsystem<URailwayGeoSubsystem>();
	auto& Writer = IRailwayLandscapeWriter::Get();
	for (ALandscape* L : Blocks)
	{
		const auto* R = Record(L);
		FText PlacementError;
		TestTrue(TEXT("Block placement equals RouteToWorld + block offset (GEO-T-UE-LS-03)"), R->ValidatePlacement(*Registry, PlacementError));
		TestTrue(TEXT("Edit layer order"), Writer.LayerNames(*L) == TArray<FName>({FRailwayLandscapeGenerator::GeneratedLayer,
			FRailwayLandscapeGenerator::ConformanceLayer, FRailwayLandscapeGenerator::ArtistLayer}));
		TestTrue(TEXT("Generated and conformance locked"), Writer.IsLocked(*L, FRailwayLandscapeGenerator::GeneratedLayer)
			&& Writer.IsLocked(*L, FRailwayLandscapeGenerator::ConformanceLayer) && !Writer.IsLocked(*L, FRailwayLandscapeGenerator::ArtistLayer));
		CheckGenerated(*this, *S, *L, 0, TEXT("Generated"));
		int32 Proxies = 0;
		for (TActorIterator<ALandscapeStreamingProxy> It(W); It; ++It) Proxies += It->GetLandscapeActor() == L;
		const int32 Expected = FMath::DivideAndRoundUp(R->ComponentCount.X, 2) * FMath::DivideAndRoundUp(R->ComponentCount.Y, 2);
		TestEqual(TEXT("World Partition streaming proxies per block"), Proxies, Expected);
		FDataValidationContext Validation;
		TestEqual(TEXT("Block record validates"), R->IsDataValid(Validation), EDataValidationResult::Valid);
		S->Hashes.Add(R->BlockKey, R->GeneratedHash);
	}
	// Shared borders between neighbouring blocks: identical stored values (GEO-T-UE-LS-02).
	int32 SeamVertices = 0, SeamMismatch = 0;
	for (ALandscape* A : Blocks)
	for (ALandscape* B : Blocks)
	{
		const auto* RA = Record(A);
		const auto* RB = Record(B);
		const bool Right = RB->BlockKey == RA->BlockKey + FIntPoint(1, 0), Up = RB->BlockKey == RA->BlockKey + FIntPoint(0, 1);
		if (!Right && !Up) continue;
		TArray<double> HA, HB;
		if (!Writer.Read(*A, FRailwayLandscapeGenerator::GeneratedLayer, HA, Error) || !Writer.Read(*B, FRailwayLandscapeGenerator::GeneratedLayer, HB, Error)) return false;
		const FIntPoint SA = Writer.Resolution(*A), SB = Writer.Resolution(*B);
		const int32 Count = Right ? SA.Y : SA.X;
		for (int32 K = 0; K < Count; ++K)
		{
			const int32 IA = Right ? (SA.X - 1) + K * SA.X : (SA.Y - 1) * SA.X + K;
			const int32 IB = Right ? K * SB.X : K;
			++SeamVertices;
			SeamMismatch += RecoverLandscapeStored(HA[IA], A->GetActorLocation().Z, A->GetActorScale3D().Z)
				!= RecoverLandscapeStored(HB[IB], B->GetActorLocation().Z, B->GetActorScale3D().Z);
		}
	}
	TestTrue(TEXT("Block borders compared"), SeamVertices > 0);
	TestEqual(TEXT("Block borders identical"), SeamMismatch, 0);
	AddInfo(FString::Printf(TEXT("Compared %d shared border vertices between blocks"), SeamVertices));

	// Artist edit: +2 m bump on the block containing the route origin.
	ALandscape* OriginBlock = nullptr;
	for (ALandscape* L : Blocks)
	{
		const auto* R = Record(L);
		const double Size = R->ComponentCount.X * 31.0;
		if (R->MinRouteMeters.X <= 0 && R->MinRouteMeters.Y <= 0 && R->MinRouteMeters.X + Size >= 0 && R->MinRouteMeters.Y + R->ComponentCount.Y * 31.0 >= 0)
			OriginBlock = L;
	}
	if (!TestNotNull(TEXT("Block at route origin"), OriginBlock)) return false;
	{
		const FIntPoint Size = Writer.Resolution(*OriginBlock);
		const auto* R = Record(OriginBlock);
		TArray<double> Artist;
		Artist.Init(OriginBlock->GetActorLocation().Z, Size.X * Size.Y);
		for (int32 J = 0; J < Size.Y; ++J)
		for (int32 I = 0; I < Size.X; ++I)
		{
			const double X = R->MinRouteMeters.X + I, Y = R->MinRouteMeters.Y + J;
			if (FMath::Abs(X - 5) <= 3 && FMath::Abs(Y - 5) <= 3) Artist[J * Size.X + I] += S->ArtistDeltaCm;
		}
		if (!Writer.Write(*OriginBlock, FRailwayLandscapeGenerator::ArtistLayer, Artist, Error)) { AddError(Error); return false; }
	}
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(1.f));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, S]()
	{
		// Collision and merged result need a rendering editor (edit layers merge on the GPU).
		UWorld* W = World();
		if (!FApp::CanEverRender())
		{
			AddInfo(TEXT("NullRHI: merged result and collision checks skipped"));
			return true;
		}
		auto* Registry = W->GetSubsystem<URailwayGeoSubsystem>();
		FString Error;
		for (ALandscape* L : FRailwayLandscapeGenerator::FindBlocks(W, S->RouteId))
		{
			TArray<double> Merged;
			if (!IRailwayLandscapeWriter::Get().Read(*L, NAME_None, Merged, Error)) AddError(Error);
		}
		// Proxy borders every 2 components (62 m) and block borders every 124 m relative to the grid origin -510 m.
		const double Xs[] = {-14, 0, 5, 48, 110 - 124.0 + 0.0, -76, 47.5}, Ys[] = {-14, 0, 5, 17, 48, -45.5};
		double MaxDelta = 0;
		int32 Hits = 0;
		for (double X : Xs)
		for (double Y : Ys)
		{
			const auto Top = Registry->RouteToWorldCm(S->RouteId, {X, Y, 300.0});
			const auto Bottom = Registry->RouteToWorldCm(S->RouteId, {X, Y, -300.0});
			FHitResult Hit;
			if (!W->LineTraceSingleByChannel(Hit, *Top, *Bottom, ECC_Visibility) || !Cast<ALandscapeProxy>(Hit.GetActor())) continue;
			const auto Route3 = Registry->WorldCmToRoute(S->RouteId, Hit.ImpactPoint);
			double Expected = Terrain(X, Y, 0);
			if (FMath::Abs(X - 5) <= 3 && FMath::Abs(Y - 5) <= 3) Expected += S->ArtistDeltaCm / 100.0;
			// Non-vertex positions use the bilinear/triangle surface; compare only at vertices exactly.
			if (X != FMath::RoundToDouble(X) || Y != FMath::RoundToDouble(Y)) continue;
			MaxDelta = FMath::Max(MaxDelta, FMath::Abs(Route3->Z - Expected));
			++Hits;
		}
		TestTrue(TEXT("Collision hits at block and proxy borders"), Hits >= 20);
		TestTrue(TEXT("Collision equals quantized heights within 1 cm"), MaxDelta <= 0.01);
		AddInfo(FString::Printf(TEXT("Landscape collision: %d vertex traces, max deviation %.4f cm"), Hits, MaxDelta * 100));
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, S]()
	{
		// Save, open another level, reload (external actor packages).
		UWorld* W = World();
		FString Report;
		if (!TestTrue(TEXT("Save level and external actors"), FRailwayLandscapeGenerator::Save(W, Report))) { AddError(Report); return true; }
		for (ALandscape* L : FRailwayLandscapeGenerator::FindBlocks(W, S->RouteId))
		{
			TestTrue(TEXT("Landscape uses an external actor package"), L->IsPackageExternal() && !L->GetPackage()->IsDirty());
		}
		for (TActorIterator<ALandscapeStreamingProxy> It(W); It; ++It)
		{
			TestTrue(TEXT("Proxy saved externally"), It->IsPackageExternal() && !It->GetPackage()->IsDirty());
		}
		auto* Levels = GEditor->GetEditorSubsystem<ULevelEditorSubsystem>();
		if (!Levels->NewLevel(S->Folder / TEXT("Blank"), false) || !Levels->SaveCurrentLevel() || !Levels->LoadLevel(S->Map))
		{
			AddError(TEXT("Level switch failed"));
			return true;
		}
		W = World();
		auto Blocks = FRailwayLandscapeGenerator::FindBlocks(W, S->RouteId);
		TestEqual(TEXT("Blocks after reload"), Blocks.Num(), 4);
		FRailwayLandscapeGenerator::LoadBlocks(W, Blocks);
		for (TActorIterator<ARailwayRouteAnchor> It(W); It; ++It) S->Anchor = *It;
		for (ALandscape* L : Blocks)
		{
			const auto* R = Record(L);
			TestTrue(TEXT("Reloaded block fully loaded"), IRailwayLandscapeWriter::Get().IsFullyLoaded(*L));
			TestEqual(TEXT("Reloaded generated hash"), R->GeneratedHash, S->Hashes.FindRef(R->BlockKey));
			TestTrue(TEXT("Reloaded locks"), IRailwayLandscapeWriter::Get().IsLocked(*L, FRailwayLandscapeGenerator::GeneratedLayer));
			CheckGenerated(*this, *S, *L, 0, TEXT("Reloaded"));
		}
		S->Request.Anchor = S->Anchor.Get();
		return true;
	}));
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, S]()
	{
		UWorld* W = World();
		auto& Writer = IRailwayLandscapeWriter::Get();
		FString Error, Report;
		auto ArtistSnapshot = [&](TMap<FIntPoint, TArray<double>>& Out)
		{
			for (ALandscape* L : FRailwayLandscapeGenerator::FindBlocks(W, S->RouteId))
				Writer.Read(*L, FRailwayLandscapeGenerator::ArtistLayer, Out.Add(Record(L)->BlockKey), Error);
		};
		TMap<FIntPoint, TArray<double>> Before, After;
		ArtistSnapshot(Before);
		// Forced failure during in-place regeneration restores the previous generated layers.
		auto* Height = S->Terrain.LoadSynchronous();
		const auto* Route = S->Anchor->Route.LoadSynchronous();
		if (!WriteTerrain(*Height, *Route->Geo.LoadSynchronous(), 0.5, Error)) { AddError(Error); return true; }
		FRailwayLandscapeResult Result;
		FRailwayLandscapeGenerator::ForceFailureAfterBlocks = 1;
		TestFalse(TEXT("Forced in-place failure (GEO-T-UE-LS-08)"), FRailwayLandscapeGenerator::Generate(S->Request, W, Result, Report));
		FRailwayLandscapeGenerator::ForceFailureAfterBlocks = -1;
		for (ALandscape* L : FRailwayLandscapeGenerator::FindBlocks(W, S->RouteId))
		{
			CheckGenerated(*this, *S, *L, 0, TEXT("Restored after forced failure"));
			// QA 005.7 finding 2: records must still describe the restored layers.
			TestEqual(TEXT("Record hash unchanged after forced in-place failure"), Record(L)->GeneratedHash, S->Hashes.FindRef(Record(L)->BlockKey));
		}

		// In-place regeneration with new heights and a trackbed footprint keeps artist layers (GEO-T-UE-LS-05).
		S->FootprintFile = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Landscape507") / FGuid::NewGuid().ToString() + TEXT(".json"));
		FString Json = TEXT("{\"format\":\"RailwayTrackbedFootprint\",\"version\":1,\"units\":\"m\",\"frame\":\"route\",\"polyline\":[");
		for (int32 K = 0; K <= 10; ++K)
		{
			const double X = -90 + 18.0 * K;
			Json += FString::Printf(TEXT("%s[%.1f,-30,%.6f]"), K ? TEXT(",") : TEXT(""), X, Terrain(X, -30, 0.5) + 0.3);
		}
		Json += TEXT("],\"leftHalfWidth\":2.5,\"rightHalfWidth\":2.5,\"undersideOffset\":0.9,\"sourceHash\":\"synthetic\"}");
		if (!FFileHelper::SaveStringToFile(Json, *S->FootprintFile)) { AddError(TEXT("Cannot write footprint")); return true; }
		S->Request.TrackbedFootprint.FilePath = S->FootprintFile;
		S->Request.ClearanceMeters = 0.05;
		S->Request.BlendWidthMeters = 3;
		if (!TestTrue(TEXT("In-place regeneration"), FRailwayLandscapeGenerator::Generate(S->Request, W, Result, Report))) { AddError(Report); return true; }
		TestTrue(TEXT("Mode in-place"), Result.Mode == ERailwayLandscapeMode::InPlace);
		ArtistSnapshot(After);
		bool bSame = Before.Num() == After.Num();
		for (const auto& Pair : Before) bSame &= After.Contains(Pair.Key) && After[Pair.Key] == Pair.Value;
		TestTrue(TEXT("Artist layers unchanged by in-place regeneration"), bSame);
		int32 Above = 0, Inside = 0, MergedChecked = 0, MergedAbove = 0;
		for (ALandscape* L : FRailwayLandscapeGenerator::FindBlocks(W, S->RouteId))
		{
			CheckGenerated(*this, *S, *L, 0.5, TEXT("Regenerated"));
			TArray<double> Gen, Conf, Merged;
			Writer.Read(*L, FRailwayLandscapeGenerator::GeneratedLayer, Gen, Error);
			Writer.Read(*L, FRailwayLandscapeGenerator::ConformanceLayer, Conf, Error);
			const bool bMerged = FApp::CanEverRender() && Writer.Read(*L, NAME_None, Merged, Error);
			const auto* R = Record(L);
			const FIntPoint Size = Writer.Resolution(*L);
			for (int32 J = 0; J < Size.Y; ++J)
			for (int32 I = 0; I < Size.X; ++I)
			{
				const double X = R->MinRouteMeters.X + I, Y = R->MinRouteMeters.Y + J;
				if (FMath::Abs(Y + 30) > 2.5 || X < -90 || X > 90) continue;
				++Inside;
				// Underside = profile line (interpolated between footprint vertices) - 0.9 m; clearance 0.05 m.
				const double K = (X + 90) / 18.0;
				const int32 K0 = FMath::Min(int32(K), 9);
				const double Profile = FMath::Lerp(Terrain(-90 + 18.0 * K0, -30, 0.5), Terrain(-90 + 18.0 * (K0 + 1), -30, 0.5), K - K0) + 0.3;
				const double Underside = S->Anchor->GetActorLocation().Z + 100 * (Profile - 0.9);
				const double Surface = Gen[J * Size.X + I] + Conf[J * Size.X + I] - L->GetActorLocation().Z;
				Above += Surface > Underside + R->ScaleZ / 128;
				if (bMerged)
				{
					++MergedChecked;
					MergedAbove += Merged[J * Size.X + I] > Underside + R->ScaleZ / 128;
				}
			}
		}
		TestTrue(TEXT("Footprint vertices tested"), Inside > 100);
		TestEqual(TEXT("No terrain above trackbed underside at LOD0 (GEO-T-UE-LS-06)"), Above, 0);
		TestEqual(TEXT("Merged GPU result below trackbed underside"), MergedAbove, 0);
		AddInfo(FString::Printf(TEXT("Conformance: %d footprint vertices, %d above underside; merged result checked at %d vertices, %d above"),
			Inside, Above, MergedChecked, MergedAbove));

		// Layout change: refused without confirmation, rolled back on forced failure, then confirmed.
		auto Blocks = FRailwayLandscapeGenerator::FindBlocks(W, S->RouteId);
		TMap<FIntPoint, FString> Previous;
		for (ALandscape* L : Blocks) Previous.Add(Record(L)->BlockKey, Record(L)->GeneratedHash);
		S->Request.QuadsPerSection = 15;
		TestFalse(TEXT("Layout change needs confirmation"), FRailwayLandscapeGenerator::Generate(S->Request, W, Result, Report));
		TestTrue(TEXT("Refusal explains"), Report.Contains(TEXT("Confirm Layout Change")));
		S->Request.bConfirmLayoutChange = true;
		FRailwayLandscapeGenerator::ForceFailureAfterBlocks = 2;
		TestFalse(TEXT("Forced layout-change failure"), FRailwayLandscapeGenerator::Generate(S->Request, W, Result, Report));
		FRailwayLandscapeGenerator::ForceFailureAfterBlocks = -1;
		auto Kept = FRailwayLandscapeGenerator::FindBlocks(W, S->RouteId);
		bool bIntact = Kept.Num() == Blocks.Num();
		for (ALandscape* L : Kept) bIntact &= Previous.FindRef(Record(L)->BlockKey) == Record(L)->GeneratedHash && Record(L)->QuadsPerSection == 31;
		int32 Landscapes = 0;
		for (TActorIterator<ALandscape> It(W); It; ++It) ++Landscapes;
		TestTrue(TEXT("Failed generation leaves previous blocks and no partial landscape"), bIntact && Landscapes == Blocks.Num());
		if (!TestTrue(TEXT("Confirmed layout change"), FRailwayLandscapeGenerator::Generate(S->Request, W, Result, Report))) { AddError(Report); return true; }
		AddInfo(Report);
		TestTrue(TEXT("Artist layer resampled"), Result.RestoredArtistLayers > 0 && !Result.Losses.IsEmpty());
		double Bump = 0;
		for (ALandscape* L : FRailwayLandscapeGenerator::FindBlocks(W, S->RouteId))
		{
			const auto* R = Record(L);
			TestEqual(TEXT("New layout"), R->QuadsPerSection, 15);
			const FIntPoint Size = Writer.Resolution(*L);
			const int32 I = FMath::RoundToInt32(5 - R->MinRouteMeters.X), J = FMath::RoundToInt32(5 - R->MinRouteMeters.Y);
			if (I < 0 || J < 0 || I >= Size.X || J >= Size.Y) continue;
			TArray<double> Artist;
			Writer.Read(*L, FRailwayLandscapeGenerator::ArtistLayer, Artist, Error);
			Bump = Artist[J * Size.X + I] - L->GetActorLocation().Z;
		}
		TestTrue(TEXT("Resampled artist bump at (5,5)"), FMath::Abs(Bump - S->ArtistDeltaCm) <= 1.0);
		int32 After2 = 0;
		for (TActorIterator<ALandscape> It(W); It; ++It) ++After2;
		TestEqual(TEXT("Old blocks deleted"), After2, FRailwayLandscapeGenerator::FindBlocks(W, S->RouteId).Num());

		// Extending the route with a disjoint region leaves the existing blocks untouched (QA 005.7 finding 1).
		TMap<FIntPoint, FString> Existing;
		FLandscapeZPolicy ExistingZ;
		for (ALandscape* L : FRailwayLandscapeGenerator::FindBlocks(W, S->RouteId))
		{
			Existing.Add(Record(L)->BlockKey, Record(L)->GeneratedHash);
			ExistingZ.LocationZM = Record(L)->SeamLocationZMeters;
			ExistingZ.ScaleZ = Record(L)->ScaleZ;
		}
		S->Request.bConfirmLayoutChange = false;
		S->Request.TrackbedFootprint.FilePath.Reset();
		S->Request.MinRouteMeters = FVector2D(-100, 120);
		S->Request.MaxRouteMeters = FVector2D(100, 150);
		if (!TestTrue(TEXT("Disjoint extension without confirmation"), FRailwayLandscapeGenerator::Generate(S->Request, W, Result, Report))) { AddError(Report); return true; }
		TestTrue(TEXT("Extension is a new generation"), Result.Mode == ERailwayLandscapeMode::New && Report.Contains(TEXT("left untouched")));
		const auto All = FRailwayLandscapeGenerator::FindBlocks(W, S->RouteId);
		int32 Unchanged = 0, Joined = 0;
		for (ALandscape* L : All)
		{
			const auto* R = Record(L);
			if (const FString* Hash = Existing.Find(R->BlockKey)) Unchanged += *Hash == R->GeneratedHash;
			else Joined += R->SeamLocationZMeters == ExistingZ.LocationZM && R->ScaleZ == ExistingZ.ScaleZ;
		}
		TestEqual(TEXT("Existing blocks kept"), Unchanged, Existing.Num());
		TestEqual(TEXT("New blocks added and join the seam group"), Joined, All.Num() - Existing.Num());
		TestTrue(TEXT("Extension added blocks"), All.Num() > Existing.Num());
		FRailwayLandscapeGenerator::Save(W, Report);
		IFileManager::Get().Delete(*S->FootprintFile);
		AddInfo(FString::Printf(TEXT("Disposable packages remain under %s"), *S->Folder));
		return true;
	}));
	return true;
}

// GEO-PB-07: one full 4081 x 4081 block (16 components x 255 quads at 1 m) in a World Partition level.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayLandscapePerfTest, "Railway.Geo.Landscape.BlockPerformance",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRailwayLandscapePerfTest::RunTest(const FString&)
{
	using namespace Railway::Geo;
	using namespace RailwayLandscapeTest;
	if (!FParse::Param(FCommandLine::Get(), TEXT("RailwayLandscapePerf")))
	{
		AddInfo(TEXT("Skipped. Use a disposable project copy and -RailwayLandscapePerf."));
		return true;
	}
	const FString Id = FGuid::NewGuid().ToString().Left(8);
	const FString Folder = TEXT("/Game/LandscapePerf507_") + Id;
	auto* Geo = NewObject<URailwayGeoDefinition>();
	auto* TerrainDef = NewObject<URailwayTerrainDefinition>();
	auto* Route = NewObject<URailwayRouteDefinition>();
	Geo->DefinitionId = *(TEXT("PerfGeo_") + Id);
	TerrainDef->DefinitionId = *(TEXT("PerfTerrain_") + Id);
	Route->DefinitionId = *(TEXT("PerfRoute_") + Id);
	const FString GeoId = Geo->DefinitionId.ToString(), RouteName = Route->DefinitionId.ToString();
	Geo->DisplayName = TerrainDef->DisplayName = Route->DisplayName = FText::FromString(TEXT("Perf 507"));
	Geo->bHasGeographicReference = true;
	Geo->LatitudeDegrees = 51.73; Geo->LongitudeDegrees = 11.14; Geo->ElevationMeters = 200;
	Geo->OriginHeightSource = ERailwayOriginHeightSource::AssignedByUser;
	Geo->GeographicCrs.Authority = TEXT("EPSG"); Geo->GeographicCrs.Code = TEXT("4258");
	Geo->GeographicCrs.Kind = ERailwayCrsKind::Geographic2D; Geo->GeographicCrs.Resolution = ERailwayCrsResolution::AssignedByUser;
	Geo->VerticalCrs = Geo->GeographicCrs; Geo->VerticalCrs.Code = TEXT("7837");
	Geo->VerticalCrs.Kind = ERailwayCrsKind::Vertical; Geo->VerticalCrs.HeightKind = ERailwayHeightKind::Normal;
	Geo->RouteProjectionScaleMode = ERailwayRouteProjectionScaleMode::Ellipsoid;
	Geo->RouteProjectionScaleFactor = 1;
	FText Reason;
	if (!IGeoAssetWriter::Get().CreateRouteSet(Folder, *Geo, *TerrainDef, *Route, Reason)) { AddError(Reason.ToString()); return false; }
	const auto* SavedGeo = LoadObject<URailwayGeoDefinition>(nullptr, *(Folder / GeoId + TEXT(".") + GeoId));
	// 4081 x 4081 samples from route (0,0): exactly block 0,0 of the route lattice.
	FRasterGrid G = MakeGrid(0, 4081, 0);
	for (auto& V : G.Valid) V = 1;
	for (int32 J = 0; J < G.Height; ++J)
	for (int32 I = 0; I < G.Width; ++I) G.Values[size_t(J) * G.Width + I] = Terrain(I, J, 0) + 0.002 * I;
	auto* Package = CreatePackage(*(Folder / TEXT("PerfHeight")));
	auto* Height = NewObject<URailwayTerrainDataAsset>(Package, TEXT("PerfHeight"), RF_Public | RF_Standalone);
	FString Error;
	if (!PackRaster(G, *Height, Error)) { AddError(Error); return false; }
	Height->OriginGroupHash = SavedGeo->ComputeOriginGroupHash();
	Height->VerticalCrs = SavedGeo->VerticalCrs;
	G = FRasterGrid();
	if (!SaveAsset(Height)) { AddError(TEXT("Saving the 4081^2 terrain asset failed")); return false; }
	auto* Levels = GEditor->GetEditorSubsystem<ULevelEditorSubsystem>();
	if (!Levels->NewLevel(Folder / TEXT("Map"), true)) return false;
	UWorld* W = World();
	auto* Anchor = W->SpawnActor<ARailwayRouteAnchor>(FVector(2.0e7, 1.0e7, 0.0), FRotator(0, -15, 0));
	Anchor->Route = TSoftObjectPtr<URailwayRouteDefinition>(FSoftObjectPath(Folder / RouteName + TEXT(".") + RouteName));
	if (!Anchor->RegisterRoute(Reason)) { AddError(Reason.ToString()); return false; }
	if (!Levels->SaveCurrentLevel()) return false;
	FRailwayLandscapeRequest Q;
	Q.Anchor = Anchor;
	Q.TerrainData = Height;
	Q.Region = ERailwayLandscapeRegion::FullTerrain;
	Q.QuadsPerSection = 255;
	Q.ComponentsPerBlock = 16;
	Q.WorldPartitionGridSize = 4;
	const uint64 Before = FPlatformMemory::GetStats().UsedPhysical;
	FRailwayLandscapeResult Result;
	FString Report;
	const double Start = FPlatformTime::Seconds();
	if (!FRailwayLandscapeGenerator::Generate(Q, W, Result, Report)) { AddError(Report); return false; }
	const double Seconds = FPlatformTime::Seconds() - Start;
	const auto Stats = FPlatformMemory::GetStats();
	AddInfo(Report);
	TestEqual(TEXT("One full block"), Result.Blocks.Num(), 1);
	ALandscape* L = Result.Blocks[0].Get();
	TestEqual(TEXT("4081 x 4081 vertices"), IRailwayLandscapeWriter::Get().Resolution(*L), FIntPoint(4081, 4081));
	int32 Proxies = 0;
	for (TActorIterator<ALandscapeStreamingProxy> It(W); It; ++It) Proxies += It->GetLandscapeActor() == L;
	TestEqual(TEXT("16 streaming proxies of 4 x 4 components (one L0 tile each)"), Proxies, 16);
	AddInfo(FString::Printf(TEXT("GEO-PB-07: 4081^2 block generated and verified in %.2f s; used physical %.0f MiB before, %.0f MiB after, process peak %.0f MiB"),
		Seconds, Before / 1048576.0, Stats.UsedPhysical / 1048576.0, Stats.PeakUsedPhysical / 1048576.0));
	TestTrue(TEXT("GEO-PB-07 time <= 5 min"), Seconds <= 300);
	const double SaveStart = FPlatformTime::Seconds();
	TestTrue(TEXT("Save 4081^2 block"), FRailwayLandscapeGenerator::Save(W, Report));
	AddInfo(FString::Printf(TEXT("Saved level and %d proxies in %.2f s"), Proxies, FPlatformTime::Seconds() - SaveStart));
	return true;
}
#endif
