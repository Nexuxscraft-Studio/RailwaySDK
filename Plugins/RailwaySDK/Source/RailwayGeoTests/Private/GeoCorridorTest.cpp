#if WITH_DEV_AUTOMATION_TESTS
// Build 005.8 corridor workflow. All data below are synthetic. The tests write packages and elevation
// files, so they need a disposable project copy and -RailwayCorridorTest (or -RailwayCorridorPerf).
#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"
#include "CrsTransformer.h"
#include "GeoDataSettings.h"
#include "GeoLandscapeGenerator.h"
#include "GeoLandscapeWriter.h"
#include "GeoTerrainBuild.h"
#include "GeoTerrainCorridor.h"
#include "GeodataImport.h"
#include "GeoTiffReader.h"
#include "GeoUnreal/RailwayGeoSubsystem.h"
#include "GeoUnreal/RailwayGeoTerrainBlockComponent.h"
#include "GeoUnreal/RailwayRouteAnchor.h"
#include "GeoVectorImportService.h"
#include "IGeoAssetWriter.h"
#include "RailwayDefinitions.h"
#include "Editor.h"
#include "EngineUtils.h"
#include "HAL/FileManager.h"
#include "Landscape.h"
#include "LandscapeComponent.h"
#include "LandscapeStreamingProxy.h"
#include "LevelEditorSubsystem.h"
#include "Framework/Application/SlateApplication.h"
#include "ImageUtils.h"
#include "Engine/Texture2D.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Algo/Count.h"
#include "LandscapeInfo.h"
#include "AssetCompilingManager.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Components/SkyLightComponent.h"
#include "DrawDebugHelpers.h"
#include "Engine/DirectionalLight.h"
#include "Engine/SkyLight.h"
#include "Engine/StaticMesh.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Framework/Docking/TabManager.h"
#include "LevelEditor.h"
#include "RenderUnreal/RailwayTrackPreviewActor.h"
#include "StaticMeshResources.h"
#include "TrackUnreal/RailwayTrackConversion.h"
#include "WorldPartition/WorldPartition.h"

namespace RailwayCorridorTest
{
using namespace Railway::Geo;

FRailwayCrsReference Crs(const TCHAR* Code, ERailwayCrsKind Kind, ERailwayHeightKind Height = ERailwayHeightKind::None)
{
	FRailwayCrsReference C;
	C.Authority = TEXT("EPSG");
	C.Code = Code;
	C.Kind = Kind;
	C.HeightKind = Height;
	C.Resolution = ERailwayCrsResolution::AssignedByUser;
	return C;
}

/** Synthetic NHN height over ETRS89 / UTM 32N. */
double Nhn(double E, double N)
{
	return 230 + 25 * FMath::Sin(E / 310) + 18 * FMath::Cos(N / 270) + 0.004 * (E - 648000);
}

/** Minimal uncompressed float32 GeoTIFF, pixel is area. X0/Y0 is the lower left corner. */
bool WriteTiff(const FString& Path, double X0, double Y0, int32 W, int32 H, double Step, uint16 Epsg, bool bVertical,
	TFunctionRef<float(double, double)> Height)
{
	const int32 Rows = 100, Strips = FMath::DivideAndRoundUp(H, Rows);
	TArray<uint8> Out;
	auto Put = [&](auto V) { Out.Append(reinterpret_cast<const uint8*>(&V), sizeof V); };
	TArray<uint32> Offsets, Counts;
	const uint32 DataStart = 8;
	for (int32 S = 0; S < Strips; ++S)
	{
		const int32 N = FMath::Min(Rows, H - S * Rows);
		Offsets.Add(DataStart + uint32(S) * Rows * W * 4);
		Counts.Add(uint32(N) * W * 4);
	}
	const uint32 Extra = DataStart + uint32(W) * H * 4;
	Out.Reserve(Extra + 4096);
	Out.Append({'I', 'I', 42, 0});
	Put(uint32(0)); // patched
	for (int32 J = 0; J < H; ++J)
		for (int32 I = 0; I < W; ++I) Put(Height(X0 + (I + 0.5) * Step, Y0 + (H - J - 0.5) * Step));
	const uint32 OffsetsAt = Out.Num();
	for (const uint32 V : Offsets) Put(V);
	const uint32 CountsAt = Out.Num();
	for (const uint32 V : Counts) Put(V);
	const uint32 ScaleAt = Out.Num();
	Put(Step); Put(Step); Put(0.0);
	const uint32 TieAt = Out.Num();
	Put(0.0); Put(0.0); Put(0.0); Put(X0); Put(Y0 + H * Step); Put(0.0);
	const uint32 KeysAt = Out.Num();
	TArray<uint16> Keys = {1, 1, 0, uint16(bVertical ? 4 : 3), 1024, 0, 1, 1, 1025, 0, 1, 1, 3072, 0, 1, Epsg};
	if (bVertical) Keys.Append({4096, 0, 1, 7837});
	for (const uint16 V : Keys) Put(V);
	const uint32 NoDataAt = Out.Num();
	Out.Append({'-', '9', '9', '9', '9', 0});
	const uint32 Ifd = Out.Num();
	FMemory::Memcpy(Out.GetData() + 4, &Ifd, 4);
	auto Tag = [&](uint16 Id, uint16 Type, uint32 Count, uint32 Value) { Put(Id); Put(Type); Put(Count); Put(Value); };
	Put(uint16(14));
	Tag(256, 4, 1, W); Tag(257, 4, 1, H); Tag(258, 3, 1, 32); Tag(259, 3, 1, 1); Tag(262, 3, 1, 1);
	Tag(273, 4, Strips, Strips == 1 ? Offsets[0] : OffsetsAt); Tag(277, 3, 1, 1); Tag(278, 4, 1, Rows);
	Tag(279, 4, Strips, Strips == 1 ? Counts[0] : CountsAt); Tag(339, 3, 1, 3);
	Tag(33550, 12, 3, ScaleAt); Tag(33922, 12, 6, TieAt); Tag(34735, 3, Keys.Num(), KeysAt); Tag(42113, 2, 6, NoDataAt);
	Put(uint32(0));
	return FFileHelper::SaveArrayToFile(Out, *Path);
}

struct FFixture
{
	FString Folder, DataDir;
	FName Root, RouteId;
	TObjectPtr<const URailwayGeoDefinition> Geo;
	TSharedPtr<const FRailwayGeoFrame> Frame;
	TUniquePtr<ICoordinateOperation> ToUtm32, Utm33To32, Utm32To33;
	TWeakObjectPtr<ARailwayRouteAnchor> Anchor;
	FRailwayCorridorRequest Q;
	/** 1 km DGM tiles by lower left corner in km. */
	TMap<FIntPoint, FString> Tiles;

	~FFixture()
	{
		if (!DataDir.IsEmpty()) IFileManager::Get().DeleteDirectory(*DataDir, false, true);
	}

	URailwayTerrainCorridorAsset& M() const { return *Q.Manifest.LoadSynchronous(); }

	FGeoVec2 Utm(FVector2D P, double* GroundM = nullptr) const
	{
		const auto G = Frame->Frame.ToGeographic({P.X, P.Y, 0}).Value();
		FGeoVec3 V{FMath::RadiansToDegrees(G.LonRad), FMath::RadiansToDegrees(G.LatRad), 0};
		ToUtm32->TransformInPlace({&V, 1});
		if (GroundM) *GroundM = G.HeightM;
		return {V.X, V.Y};
	}

	/** Route height from the analytic surface, independent of rasters and resampling. */
	double Expected(FVector2D P, double Offset = 0) const
	{
		double Ground = 0;
		const auto U = Utm(P, &Ground);
		return Nhn(U.X, U.Y) + Offset - Ground;
	}

	FString Kml(const TArray<TArray<FVector2D>>& Lines) const
	{
		FString Text = TEXT("<?xml version=\"1.0\" encoding=\"UTF-8\"?><kml xmlns=\"http://www.opengis.net/kml/2.2\"><Document>");
		for (int32 L = 0; L < Lines.Num(); ++L)
		{
			Text += FString::Printf(TEXT("<Placemark id=\"line%d\"><name>Line %d</name><LineString><coordinates>"), L, L);
			for (const FVector2D& P : Lines[L])
			{
				const auto G = Frame->Frame.ToGeographic({P.X, P.Y, 0}).Value();
				Text += FString::Printf(TEXT("%.10f,%.10f,0 "), FMath::RadiansToDegrees(G.LonRad), FMath::RadiansToDegrees(G.LatRad));
			}
			Text += TEXT("</coordinates></LineString></Placemark>");
		}
		return Text + TEXT("</Document></kml>");
	}

	/** Writes 1 km tiles that cover the route rectangle. File names carry no location on purpose. */
	bool WriteDgm(FVector2D Lo, FVector2D Hi, double Offset = 0)
	{
		FBox2D Box(ForceInit);
		for (const FVector2D P : {Lo, Hi, FVector2D(Lo.X, Hi.Y), FVector2D(Hi.X, Lo.Y)}) { const auto U = Utm(P); Box += FVector2D(U.X, U.Y); }
		Box = Box.ExpandBy(5);
		int32 Serial = Tiles.Num();
		for (int32 N = FMath::FloorToInt32(Box.Min.Y / 1000); N <= FMath::FloorToInt32(Box.Max.Y / 1000); ++N)
		for (int32 E = FMath::FloorToInt32(Box.Min.X / 1000); E <= FMath::FloorToInt32(Box.Max.X / 1000); ++E)
		{
			if (Tiles.Contains(FIntPoint(E, N))) continue;
			const FString Name = FString::Printf(TEXT("dgm/%08x.tif"), FCrc::StrCrc32(*FString::FromInt(Serial++)));
			if (!WriteTile(Name, E, N, Offset)) return false;
			Tiles.Add(FIntPoint(E, N), Name);
		}
		return true;
	}

	bool WriteTile(const FString& Name, int32 E, int32 N, double Offset) const
	{
		return WriteTiff(DataDir / Name, E * 1000.0, N * 1000.0, 1000, 1000, 1, 25832, true,
			[Offset](double X, double Y) { return float(Nhn(X, Y) + Offset); });
	}
};

FRailwayGeoDataProvenance Provenance()
{
	FRailwayGeoDataProvenance P;
	P.Provider = TEXT("RailwaySDK tests");
	P.ProductName = TEXT("Synthetic data");
	P.SourceUrl = TEXT("https://example.invalid/synthetic");
	P.LicenseIdScheme = ERailwayLicenseIdScheme::SPDX;
	P.LicenseId = TEXT("CC0-1.0");
	P.LicenseUrl = TEXT("https://creativecommons.org/publicdomain/zero/1.0/");
	P.Attribution = TEXT("Synthetic test data");
	P.bCommercialUseAllowed = P.bRedistributionAllowed = true;
	P.LicenseReviewedBy = TEXT("Automation");
	P.LicenseReviewDate = P.AcquisitionDate = P.DownloadDate = TEXT("2026-01-01");
	return P;
}

UWorld* World() { return GEditor->GetEditorWorldContext().World(); }
URailwayGeoTerrainBlockComponent* Record(const ALandscape* L) { return L->FindComponentByClass<URailwayGeoTerrainBlockComponent>(); }

TSharedPtr<FFixture> Make(FAutomationTestBase& T, const FString& Name, const TArray<TArray<FVector2D>>& Lines, bool bFixedName = false)
{
	auto F = MakeShared<FFixture>();
	const FString Id = bFixedName ? FString(TEXT("Fixed")) : FGuid::NewGuid().ToString().Left(8);
	F->Folder = TEXT("/Game/") + Name + TEXT("_") + Id;
	F->DataDir = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Corridor508") / Id);
	F->Root = *(TEXT("Corridor508") + Id);
	IFileManager::Get().MakeDirectory(*(F->DataDir / TEXT("dgm")), true);
	auto Fail = [&](const FString& Why) { T.AddError(Why); return TSharedPtr<FFixture>(); };
	if (!URailwayGeoDataSettings::SetDataRoot(F->Root, F->DataDir, false)) return Fail(TEXT("Data root"));

	auto* Geo = NewObject<URailwayGeoDefinition>();
	auto* Terrain = NewObject<URailwayTerrainDefinition>();
	auto* Route = NewObject<URailwayRouteDefinition>();
	Geo->DefinitionId = *(TEXT("Geo508_") + Id);
	Terrain->DefinitionId = *(TEXT("Terrain508_") + Id);
	Route->DefinitionId = F->RouteId = *(TEXT("Route508_") + Id);
	Geo->DisplayName = Terrain->DisplayName = Route->DisplayName = FText::FromString(TEXT("Corridor 508"));
	Geo->bHasGeographicReference = true;
	Geo->LatitudeDegrees = 51.73; Geo->LongitudeDegrees = 11.14; Geo->ElevationMeters = 200;
	Geo->OriginHeightSource = ERailwayOriginHeightSource::AssignedByUser;
	Geo->GeographicCrs = Crs(TEXT("4258"), ERailwayCrsKind::Geographic2D);
	Geo->VerticalCrs = Crs(TEXT("7837"), ERailwayCrsKind::Vertical, ERailwayHeightKind::Normal);
	Geo->RouteProjectionScaleMode = ERailwayRouteProjectionScaleMode::Ellipsoid;
	Geo->RouteProjectionScaleFactor = 1;
	FText Reason;
	if (!IGeoAssetWriter::Get().CreateRouteSet(F->Folder, *Geo, *Terrain, *Route, Reason)) return Fail(Reason.ToString());
	const FString GeoName = Geo->DefinitionId.ToString(), RouteName = Route->DefinitionId.ToString();
	F->Geo = LoadObject<URailwayGeoDefinition>(nullptr, *(F->Folder / GeoName + TEXT(".") + GeoName));
	if (!F->Geo) return Fail(TEXT("Geo asset"));
	const_cast<URailwayGeoDefinition*>(F->Geo.Get())->AddToRoot();
	F->Frame = URailwayGeoSubsystem::MakeGeoFrame(*F->Geo, Reason);
	if (!F->Frame) return Fail(Reason.ToString());
	auto Registry = ICrsTransformer::Make();
	const auto Utm32 = Crs(TEXT("25832"), ERailwayCrsKind::Projected), Utm33 = Crs(TEXT("25833"), ERailwayCrsKind::Projected);
	F->ToUtm32 = Registry->Create(F->Geo->GeographicCrs, Utm32).Value;
	F->Utm33To32 = Registry->Create(Utm33, Utm32).Value;
	F->Utm32To33 = Registry->Create(Utm32, Utm33).Value;
	if (!F->ToUtm32 || !F->Utm33To32 || !F->Utm32To33) return Fail(TEXT("Coordinate operations"));

	// Real KML through the 005.4 importer.
	FRailwayVectorImportRequest Import;
	Import.Geo = TSoftObjectPtr<URailwayGeoDefinition>(FSoftObjectPath(F->Geo.Get()));
	Import.File.FilePath = F->DataDir / TEXT("reference.kml");
	Import.DataRoot = F->Root;
	Import.DestinationFolder = F->Folder;
	Import.DefinitionId = *(TEXT("Kml508_") + Id);
	Import.Provenance = Provenance();
	Import.Settings.bAcceptWgs84Etrs89Approximation = true;
	if (!FFileHelper::SaveStringToFile(F->Kml(Lines), *Import.File.FilePath)) return Fail(TEXT("KML"));
	TArray<FRailwayGeoDiagnostic> Diagnostics;
	auto* Reference = FGeoVectorImportService::Import(Import, Diagnostics, Reason);
	if (!Reference) return Fail(Reason.ToString() + FGeoVectorImportService::FormatDiagnostics(Diagnostics));

	auto* Levels = GEditor->GetEditorSubsystem<ULevelEditorSubsystem>();
	if (!Levels->NewLevel(F->Folder / TEXT("Map"), true) || !World()->GetWorldPartition()) return Fail(TEXT("World Partition level"));
	auto* Anchor = World()->SpawnActor<ARailwayRouteAnchor>(FVector(1.0e6, -5.0e5, 1234.0), FRotator(0, 30, 0));
	Anchor->Route = TSoftObjectPtr<URailwayRouteDefinition>(FSoftObjectPath(F->Folder / RouteName + TEXT(".") + RouteName));
	if (!Anchor->RegisterRoute(Reason) || !Levels->SaveCurrentLevel()) return Fail(Reason.ToString());
	F->Anchor = Anchor;
	F->Q.Anchor = Anchor;
	FString Error;
	auto* Manifest = FRailwayTerrainCorridorService::CreateManifest(F->Folder, TEXT("Corridor"), Error);
	if (!Manifest) return Fail(Error);
	T.TestEqual(TEXT("Default corridor half width (owner decision)"), Manifest->Corridor.HalfWidthMeters, 3000.0);
	F->Q.Manifest = Manifest;
	Manifest->Corridor.Reference = TSoftObjectPtr<URailwayGeoSourceDefinition>(FSoftObjectPath(Reference));
	auto& Set = Manifest->SourceSets.AddDefaulted_GetRef();
	Set.DataRoot = F->Root;
	Set.Directory = TEXT("dgm");
	Set.Provenance = Provenance();
	return F;
}

bool Always(double, const FString&) { return true; }

int32 LoadedProxies()
{
	int32 Count = 0;
	for (TActorIterator<ALandscapeStreamingProxy> It(World()); It; ++It) ++Count;
	return Count;
}

/** Curved main line of about 1.6 km and a branch that leaves it towards positive Y. */
TArray<TArray<FVector2D>> Network()
{
	TArray<TArray<FVector2D>> Lines;
	Lines.SetNum(2);
	for (int32 K = 0; K <= 32; ++K) Lines[0].Add(FVector2D(50.0 * K, -1000 + 80 * FMath::Sin(K / 8.0)));
	for (int32 K = 0; K <= 16; ++K) Lines[1].Add(FVector2D(800 + 10.0 * K, Lines[0][16].Y + 60.0 * K));
	return Lines;
}

struct FHeightCheck { int64 Samples = 0; int32 Bad = 0; double Max = 0; };

FHeightCheck CheckTile(const FFixture& F, int32 Index, double Offset, double Tolerance, FString& Error)
{
	FHeightCheck R;
	FRasterGrid G;
	if (!FRailwayTerrainCorridorService::LoadTile(F.M(), *F.Geo, Index, F.Q.Options, G, Error)) { R.Bad = MAX_int32; return R; }
	for (int32 J = 0; J < G.Height; J += 17)
	for (int32 I = 0; I < G.Width; I += 17)
	{
		const size_t K = size_t(J) * G.Width + I;
		if (!G.Valid[K]) continue;
		const double Delta = FMath::Abs(G.Values[K] - F.Expected(FVector2D(G.Origin.X + I, G.Origin.Y + J), Offset));
		R.Max = FMath::Max(R.Max, Delta);
		R.Bad += Delta > Tolerance;
		++R.Samples;
	}
	return R;
}
/** Normals stored for the same vertex by two neighbouring Landscapes. Returns the number of border vertices read. */
int32 BorderNormals(FAutomationTestBase& T, const TArray<ALandscape*>& Blocks)
{
	TMap<FIntPoint, TArray<FVector, TInlineAllocator<4>>> Normals; // route vertex on a block border
	for (ALandscape* L : Blocks)
	{
		const auto* R = Record(L);
		const FIntPoint Origin(FMath::RoundToInt32(R->MinRouteMeters.X), FMath::RoundToInt32(R->MinRouteMeters.Y));
		const int32 Quads = R->ComponentCount.X * R->QuadsPerSection;
		L->GetLandscapeInfo()->ForEachLandscapeProxy([&](ALandscapeProxy* P)
		{
			for (ULandscapeComponent* Component : P->LandscapeComponents)
			{
				UTexture2D* Texture = Component ? Component->GetHeightmap(false) : nullptr;
				TArray64<uint8> Mip;
				if (!Texture || !Texture->Source.GetMipData(Mip, 0)) continue;
				const auto* Texels = reinterpret_cast<const FColor*>(Mip.GetData());
				const int32 Width = Texture->Source.GetSizeX();
				const FIntPoint Offset(FMath::RoundToInt32(Component->HeightmapScaleBias.Z * Width),
					FMath::RoundToInt32(Component->HeightmapScaleBias.W * Texture->Source.GetSizeY()));
				const FIntPoint Base = Component->GetSectionBase() - L->GetSectionBase();
				for (int32 J = 0; J <= Component->ComponentSizeQuads; ++J)
				for (int32 I = 0; I <= Component->ComponentSizeQuads; ++I)
				{
					const FIntPoint V = Base + FIntPoint(I, J);
					// Inner edge vertices only: block corners belong to two edges.
					if (!((V.X == 0 || V.X == Quads) != (V.Y == 0 || V.Y == Quads))) continue;
					const FColor C = Texels[(Offset.Y + J) * Width + Offset.X + I];
					const FVector2D N(C.B / 127.5 - 1, C.A / 127.5 - 1);
					const FVector Normal(N.X, N.Y, FMath::Sqrt(FMath::Max(0.0, 1 - N.SizeSquared())));
					auto& List = Normals.FindOrAdd(Origin + V);
					// Components of one block share the vertex; keep one entry per block.
					if (List.IsEmpty() || !List.Last().Equals(Normal, 1.e-6)) List.Add(Normal);
				}
			}
			return true;
		});
	}
	int32 Shared = 0;
	double MaxAngle = 0, Sum = 0;
	for (const auto& Pair : Normals)
	{
		if (Pair.Value.Num() < 2) continue;
		++Shared;
		const double Angle = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(Pair.Value[0] | Pair.Value[1], -1.0, 1.0)));
		MaxAngle = FMath::Max(MaxAngle, Angle);
		Sum += Angle;
	}
	T.AddInfo(FString::Printf(TEXT("INFO normals: %d border vertices recorded, %d with two different normals, mean %.3f deg, max %.3f deg"),
		Normals.Num(), Shared, Sum / FMath::Max(1, Shared), MaxAngle));
	return Normals.Num();
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayCorridorCoverageTest, "Railway.Geo.Corridor.Coverage",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRailwayCorridorCoverageTest::RunTest(const FString&)
{
	using namespace RailwayCorridorTest;
	if (!FParse::Param(FCommandLine::Get(), TEXT("RailwayCorridorTest")))
	{
		AddInfo(TEXT("Skipped. Use a disposable project copy and -RailwayCorridorTest."));
		return true;
	}
	const auto F = Make(*this, TEXT("CorridorCoverage"), Network());
	if (!F) return false;
	auto& Q = F->Q;
	auto& M = F->M();
	using Service = FRailwayTerrainCorridorService;
	FString Report, Error;
	FRailwayCorridorStats Stats;
	const int32 ActorsBefore = World()->PersistentLevel->Actors.Num();

	// Default width: 3000 m on both sides and around the ends, compared with a dense distance sampling.
	TArray<TArray<FVector2D>> Lines;
	if (!Service::CollectLines(M, *F->Geo, Lines, Error)) { AddError(Error); return false; }
	TestEqual(TEXT("Main line and branch are used"), Lines.Num(), 2);
	auto Distance = [&](FBox2D Box)
	{
		double Best = MAX_dbl;
		for (const auto& Line : Lines)
			for (int32 K = 1; K < Line.Num(); ++K)
				for (int32 S = 0; S <= 50; ++S) Best = FMath::Min(Best, FMath::Sqrt(Box.ComputeSquaredDistanceToPoint(FMath::Lerp(Line[K - 1], Line[K], S / 50.0))));
		return Best;
	};
	auto CheckPlan = [&](double Half)
	{
		TSet<FIntPoint> Keys;
		for (const auto& Tile : M.Tiles) Keys.Add(Tile.Key);
		int32 Wrong = 0;
		for (int32 Y = -8; Y <= 8; ++Y)
		for (int32 X = -8; X <= 8; ++X)
		{
			const double D = Distance(FBox2D(FVector2D(X, Y) * 1020, FVector2D(X + 1, Y + 1) * 1020));
			if (FMath::Abs(D - Half) > 0.01) Wrong += (D <= Half) != Keys.Contains(FIntPoint(X, Y));
		}
		return Wrong + (Keys.Num() != M.Tiles.Num());
	};
	if (!TestTrue(TEXT("Plan with default width"), Service::Plan(Q, World(), Report, &Stats))) { AddError(Report); return false; }
	AddInfo(TEXT("INFO ") + Report);
	TestEqual(TEXT("3000 m selection equals the distance check"), CheckPlan(3000), 0);
	const int32 DefaultTiles = M.Tiles.Num();
	M.Corridor.HalfWidthMeters = 300;
	if (!TestTrue(TEXT("Plan with 300 m"), Service::Plan(Q, World(), Report, &Stats))) { AddError(Report); return false; }
	TestEqual(TEXT("300 m selection equals the distance check"), CheckPlan(300), 0);
	TestTrue(TEXT("Narrow corridor has fewer tiles"), M.Tiles.Num() < DefaultTiles);
	TestEqual(TEXT("Planning creates no actor and no track"), World()->PersistentLevel->Actors.Num(), ActorsBefore);
	TArray<FString> Ids;
	for (const auto& Tile : M.Tiles) Ids.Add(Tile.TileId);
	TestTrue(TEXT("Replan"), Service::Plan(Q, World(), Report));
	bool bSame = Ids.Num() == M.Tiles.Num();
	for (int32 K = 0; bSame && K < Ids.Num(); ++K) bSame = M.Tiles[K].TileId == Ids[K];
	TestTrue(TEXT("Deterministic tile ids and order"), bSame);

	// Full coverage from 1 km files with meaningless names.
	FBox2D Area(ForceInit);
	for (const auto& Tile : M.Tiles) { Area += Tile.MinRouteMeters; Area += Tile.MaxRouteMeters; }
	if (!F->WriteDgm(Area.Min, Area.Max)) { AddError(TEXT("DGM")); return false; }
	const int32 FileCount = F->Tiles.Num();
	Stats = {};
	if (!TestTrue(TEXT("Analyse"), Service::Analyze(Q, World(), Always, Report, &Stats))) { AddError(Report); return false; }
	AddInfo(TEXT("INFO ") + Report);
	int32 Full = 0;
	for (const auto& Tile : M.Tiles) Full += Tile.Coverage == ERailwayTileCoverage::Full;
	TestEqual(TEXT("All tiles fully covered"), Full, M.Tiles.Num());
	TestEqual(TEXT("All files decoded once"), Stats.FilesDecoded, FileCount);
	for (int32 T = 0; T < M.Tiles.Num(); ++T)
	{
		const auto R = CheckTile(*F, T, 0, 0.003, Error);
		TestTrue(FString::Printf(TEXT("%s heights within 3 mm of the analytic surface (max %.5f m) %s"), *M.Tiles[T].TileId, R.Max, *Error), R.Samples > 3000 && R.Bad == 0);
	}
	auto Borders = [&](const TCHAR* What)
	{
		TMap<FIntPoint, FRasterGrid> Grids;
		for (int32 T = 0; T < M.Tiles.Num(); ++T)
			if (M.Tiles[T].ValidSamples) Service::LoadTile(M, *F->Geo, T, Q.Options, Grids.Add(M.Tiles[T].Key), Error);
		int64 Compared = 0, Different = 0;
		for (const auto& Pair : Grids)
		{
			const auto* Right = Grids.Find(Pair.Key + FIntPoint(1, 0));
			const auto* Up = Grids.Find(Pair.Key + FIntPoint(0, 1));
			const auto& A = Pair.Value;
			for (int32 K = 0; K < 1021; ++K)
			{
				auto Compare = [&](const FRasterGrid& B, size_t IA, size_t IB)
				{
					++Compared;
					Different += A.Valid[IA] != B.Valid[IB] || (A.Valid[IA] && A.Values[IA] != B.Values[IB]);
				};
				if (Right) Compare(*Right, size_t(K) * 1021 + 1020, size_t(K) * 1021);
				if (Up) Compare(*Up, size_t(1020) * 1021 + K, K);
			}
		}
		TestTrue(FString::Printf(TEXT("%s: %lld shared border samples compared"), What, Compared), Compared > 0);
		TestEqual(FString::Printf(TEXT("%s: shared border samples bit-identical"), What), Different, int64(0));
	};
	Borders(TEXT("One CRS"));

	// Nothing changed: nothing is processed.
	Stats = {};
	TestTrue(TEXT("Analyse again"), Service::Analyze(Q, World(), Always, Report, &Stats));
	TestTrue(TEXT("Unchanged files and tiles are reused"), Stats.FilesDecoded == 0 && Stats.TilesEvaluated == 0 && Stats.TilesReused == M.Tiles.Num());

	// Another file order without overlaps gives the same heights.
	TMap<FString, FString> Contents;
	for (const auto& Tile : M.Tiles) Contents.Add(Tile.TileId, Tile.ContentHash);
	auto Equal = [&]
	{
		int32 N = 0;
		for (const auto& Tile : M.Tiles) N += Contents.FindRef(Tile.TileId) == Tile.ContentHash;
		return N;
	};
	TArray<FString> Order;
	for (const auto& File : M.Files) Order.Insert(File.Entry.RelativePath, 0);
	M.SourceSets[0].Files = Order;
	TestTrue(TEXT("Analyse reversed order"), Service::Analyze(Q, World(), Always, Report));
	TestEqual(TEXT("Reversed order without overlaps: identical heights"), Equal(), M.Tiles.Num());
	TestTrue(TEXT("Reversed order is stored"), M.Files[0].Entry.RelativePath == Order[0]);
	M.SourceSets[0].Files.Reset();
	TestTrue(TEXT("Back to the folder"), Service::Analyze(Q, World(), Always, Report));

	// A deviating overlap: first file wins, deviation above 1 cm is reported.
	const FIntPoint Probe = [&] { const auto U = F->Utm(FVector2D(510, -510)); return FIntPoint(FMath::FloorToInt32(U.X / 1000), FMath::FloorToInt32(U.Y / 1000)); }();
	if (!F->WriteTile(TEXT("extra.tif"), Probe.X, Probe.Y, 5)) return false;
	auto Extra = M.SourceSets[0];
	Extra.Directory.Reset();
	Extra.Files = {TEXT("extra.tif")};
	M.SourceSets.Add(Extra);
	Stats = {};
	TestTrue(TEXT("Analyse with later overlap"), Service::Analyze(Q, World(), Always, Report, &Stats));
	TestEqual(TEXT("Later overlapping file changes no height"), Equal(), M.Tiles.Num());
	TestTrue(TEXT("Overlap deviation reported"), Report.Contains(TEXT("RAS-OVERLAP")) && Report.Contains(TEXT("5.0000 m")));
	TestTrue(TEXT("Only tiles at the new file are resampled"), Stats.TilesEvaluated > 0 && Stats.TilesEvaluated < M.Tiles.Num() && Stats.FilesDecoded == 1);
	M.SourceSets.Swap(0, 1);
	TestTrue(TEXT("Analyse with prior overlap"), Service::Analyze(Q, World(), Always, Report));
	TestTrue(TEXT("Prior overlapping file wins"), Equal() < M.Tiles.Num());
	M.SourceSets.RemoveAt(0);
	TestTrue(TEXT("Remove overlap"), Service::Analyze(Q, World(), Always, Report));
	TestEqual(TEXT("Original heights again"), Equal(), M.Tiles.Num());

	// Missing file: partial tiles, no invented heights, generation refused.
	const FString Removed = F->DataDir / F->Tiles[Probe];
	IFileManager::Get().Delete(*Removed);
	Stats = {};
	TestTrue(TEXT("Analyse with a missing file"), Service::Analyze(Q, World(), Always, Report, &Stats));
	int32 Partial = 0, Missing = 0;
	for (const auto& Tile : M.Tiles)
	{
		Partial += Tile.Coverage == ERailwayTileCoverage::Partial;
		Missing += Tile.Coverage == ERailwayTileCoverage::Missing;
		TestEqual(TEXT("Sample counts add up"), Tile.ValidSamples + Tile.MissingSamples, int64(1021 * 1021));
	}
	TestTrue(TEXT("Partial tiles are reported"), Partial > 0 && Report.Contains(TEXT("partial")));
	TestTrue(TEXT("Only tiles at the missing file are resampled"), Stats.TilesEvaluated < M.Tiles.Num() && Stats.FilesDecoded == 0);
	Borders(TEXT("Partial coverage"));
	TestFalse(TEXT("Generation refuses incomplete data"), Service::Generate(Q, World(), Always, Report));
	TestTrue(TEXT("Refusal names tiles"), Report.Contains(TEXT("Refused")) && Report.Contains(TEXT("L0_X")));
	TestTrue(TEXT("Refusal creates no Landscape"), FRailwayLandscapeGenerator::FindBlocks(World(), F->RouteId).IsEmpty());
	AddInfo(FString::Printf(TEXT("INFO missing file: %d partial, %d missing of %d tiles"), Partial, Missing, M.Tiles.Num()));

	// The gap is closed by a file in another CRS (UTM 33N), rotated against the first grid.
	FBox2D Box33(ForceInit);
	for (const FVector2D P : {FVector2D(0, 0), FVector2D(1000, 0), FVector2D(0, 1000), FVector2D(1000, 1000)})
	{
		FGeoVec3 V{Probe.X * 1000.0 + P.X, Probe.Y * 1000.0 + P.Y, 0};
		F->Utm32To33->TransformInPlace({&V, 1});
		Box33 += FVector2D(V.X, V.Y);
	}
	const FVector2D Lo33(FMath::FloorToDouble(Box33.Min.X) - 5, FMath::FloorToDouble(Box33.Min.Y) - 5);
	const FIntPoint Size33(FMath::CeilToInt32(Box33.Max.X - Lo33.X) + 5, FMath::CeilToInt32(Box33.Max.Y - Lo33.Y) + 5);
	WriteTiff(F->DataDir / TEXT("zone33.tif"), Lo33.X, Lo33.Y, Size33.X, Size33.Y, 1, 25833, true, [&](double X, double Y)
	{
		FGeoVec3 V{X, Y, 0};
		F->Utm33To32->TransformInPlace({&V, 1});
		return float(Nhn(V.X, V.Y));
	});
	auto Zone = M.SourceSets[0];
	Zone.Directory.Reset();
	Zone.Files = {TEXT("zone33.tif")};
	M.SourceSets.Add(Zone);
	TestTrue(TEXT("Analyse with a second CRS"), Service::Analyze(Q, World(), Always, Report));
	Full = 0;
	for (int32 T = 0; T < M.Tiles.Num(); ++T)
	{
		Full += M.Tiles[T].Coverage == ERailwayTileCoverage::Full;
		TestEqual(TEXT("Second CRS: heights within 3 mm"), CheckTile(*F, T, 0, 0.003, Error).Bad, 0);
	}
	TestEqual(TEXT("Second CRS closes the gap"), Full, M.Tiles.Num());
	TestFalse(TEXT("Consistent CRS overlap below 1 cm is not reported"), Report.Contains(TEXT("RAS-OVERLAP")));
	Borders(TEXT("Two CRS"));
	M.SourceSets.RemoveAt(1);

	// The same gap closed by an ASC file, then by XYZ. Neither embeds a CRS.
	const double CX = Probe.X * 1000.0, CY = Probe.Y * 1000.0;
	FString Asc = FString::Printf(TEXT("ncols 502\nnrows 502\nxllcenter %.1f\nyllcenter %.1f\ncellsize 2\nNODATA_value -9999\n"), CX - 1, CY - 1);
	FString Xyz;
	for (int32 J = 501; J >= 0; --J)
	{
		for (int32 I = 0; I < 502; ++I)
		{
			const double X = CX - 1 + 2 * I, Y = CY - 1 + 2 * J, Z = Nhn(X, Y);
			Asc += FString::Printf(TEXT("%.4f "), Z);
			Xyz += FString::Printf(TEXT("%.1f %.1f %.4f\n"), X, Y, Z);
		}
		Asc += TEXT("\n");
	}
	FFileHelper::SaveStringToFile(Asc, *(F->DataDir / TEXT("gap.asc")));
	FFileHelper::SaveStringToFile(Xyz, *(F->DataDir / TEXT("gap.xyz")));
	for (const TCHAR* Name : {TEXT("gap.asc"), TEXT("gap.xyz")})
	{
		auto Text = M.SourceSets[0];
		Text.Directory.Reset();
		Text.Files = {Name};
		M.SourceSets.Add(Text);
		TestTrue(TEXT("Text grid without CRS"), Service::Analyze(Q, World(), Always, Report));
		TestTrue(TEXT("Missing CRS is reported, file unused"), Report.Contains(TEXT("Missing or conflicting CRS")));
		M.SourceSets[1].HorizontalCrs = Crs(TEXT("25832"), ERailwayCrsKind::Projected);
		M.SourceSets[1].VerticalCrs = Crs(TEXT("7837"), ERailwayCrsKind::Vertical, ERailwayHeightKind::Normal);
		TestTrue(TEXT("Text grid with assigned CRS"), Service::Analyze(Q, World(), Always, Report));
		Full = 0;
		for (int32 T = 0; T < M.Tiles.Num(); ++T)
		{
			Full += M.Tiles[T].Coverage == ERailwayTileCoverage::Full;
			TestEqual(FString(Name) + TEXT(": heights within 5 mm"), CheckTile(*F, T, 0, 0.005, Error).Bad, 0);
		}
		TestEqual(FString(Name) + TEXT(" closes the gap"), Full, M.Tiles.Num());
		M.SourceSets.RemoveAt(1);
	}

	// Cancelled analysis keeps finished tiles and continues later.
	F->WriteTile(F->Tiles[Probe], Probe.X, Probe.Y, 0);
	M.SourceSets[0].bAcceptWgs84Etrs89Approximation = true; // changes every input hash
	TestFalse(TEXT("Cancel"), Service::Analyze(Q, World(), [](double P, const FString&) { return P < 0.6; }, Report, &Stats));
	Stats = {};
	TestTrue(TEXT("Continue"), Service::Analyze(Q, World(), Always, Report, &Stats));
	TestTrue(TEXT("Finished tiles survive cancelling"), Stats.TilesReused > 0 && Stats.TilesEvaluated > 0);
	TestEqual(TEXT("Same heights after continuing"), Equal(), M.Tiles.Num());

	// Licence data are mandatory before generation.
	M.SourceSets[0].Provenance.LicenseId.Reset();
	TestFalse(TEXT("Missing licence blocks generation"), Service::Generate(Q, World(), Always, Report));
	TestTrue(TEXT("Licence refusal"), Report.Contains(TEXT("Refused. Source set 1")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayCorridorLandscapeTest, "Railway.Geo.Corridor.Landscape",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRailwayCorridorLandscapeTest::RunTest(const FString&)
{
	using namespace RailwayCorridorTest;
	if (!FParse::Param(FCommandLine::Get(), TEXT("RailwayCorridorTest")))
	{
		AddInfo(TEXT("Skipped. Use a disposable project copy and -RailwayCorridorTest."));
		return true;
	}
	const auto F = Make(*this, TEXT("CorridorLandscape"), Network());
	if (!F) return false;
	auto& Q = F->Q;
	auto& M = F->M();
	using Service = FRailwayTerrainCorridorService;
	auto& Writer = IRailwayLandscapeWriter::Get();
	FString Report, Error;
	FRailwayCorridorStats Stats;
	auto Blocks = [&] { return FRailwayLandscapeGenerator::FindBlocks(World(), F->RouteId); };
	M.Corridor.HalfWidthMeters = 300;
	const auto* Reference = M.Corridor.Reference.LoadSynchronous();
	M.Corridor.FeatureIds = {Reference->VectorData.Features[0].FeatureId};
	Q.Options.ComponentsPerBlock = 2;
	Q.Options.WorldPartitionGridSize = 1;
	Q.Options.VerticalHeadroomMeters = 50;
	Q.Options.LandscapeBudgetMiB = 700; // two tiles of 326 MiB
	Q.Options.RuntimeGrid = TEXT("RailwayTerrain");
	Q.Options.LoadingRangeMeters = 700;
	if (!F->WriteDgm(FVector2D(-1100, -2100), FVector2D(2100, 1100))) { AddError(TEXT("DGM")); return false; }
	if (!TestTrue(TEXT("Analyse main line"), Service::Analyze(Q, World(), Always, Report))) { AddError(Report); return false; }
	const int32 MainTiles = M.Tiles.Num();
	TestTrue(TEXT("Several tiles"), MainTiles >= 4);
	FRailwayCorridorEstimate Cost;
	TestTrue(TEXT("Estimate"), Service::Estimate(Q, World(), Cost, Report));
	TestTrue(TEXT("Bounded batches"), Cost.TilesPerBatch == 2 && Cost.TilesToGenerate == MainTiles && Cost.PeakLandscapeBytes < Cost.UnboundedPeakBytes);

	// Cancel after three tiles: finished blocks are saved, unloaded and reused.
	int32 Calls = 0;
	TestFalse(TEXT("Cancelled run"), Service::Generate(Q, World(), [&](double, const FString&) { return ++Calls <= 3; }, Report, &Stats));
	AddInfo(TEXT("INFO ") + Report);
	TestEqual(TEXT("Three tiles finished"), Stats.TilesGenerated, 3);
	TestEqual(TEXT("Two batches"), Stats.Batches, 2);
	TestEqual(TEXT("At most two tiles of four blocks held"), Stats.MaxLoadedBlocks, 8);
	TestEqual(TEXT("Twelve blocks"), Blocks().Num(), 12);
	TestEqual(TEXT("Streaming proxies are unloaded after saving"), LoadedProxies(), 0);
	int32 Dirty = 0;
	for (const ALandscape* L : Blocks()) Dirty += !L->IsPackageExternal() || L->GetPackage()->IsDirty();
	TestEqual(TEXT("Blocks saved in external packages"), Dirty, 0);
	Stats = {};
	if (!TestTrue(TEXT("Resume"), Service::Generate(Q, World(), Always, Report, &Stats))) { AddError(Report); return false; }
	AddInfo(TEXT("INFO ") + Report);
	TestTrue(TEXT("Resume generates only the rest"), Stats.TilesUnchanged == 3 && Stats.TilesGenerated == MainTiles - 3);
	Stats = {};
	TestTrue(TEXT("Nothing left"), Service::Generate(Q, World(), Always, Report, &Stats));
	TestTrue(TEXT("Unchanged tiles are not generated"), Stats.TilesGenerated == 0 && Stats.TilesUnchanged == MainTiles);
	TestEqual(TEXT("Recognised without loading proxies"), LoadedProxies(), 0);

	// A lost manifest state is rebuilt from the block records.
	for (auto& Tile : M.Tiles) { Tile.Blocks.Reset(); Tile.Generation = ERailwayTileGeneration::NotGenerated; }
	Stats = {};
	TestTrue(TEXT("Adopt saved blocks"), Service::Generate(Q, World(), Always, Report, &Stats) && Stats.TilesGenerated == 0);

	// Reload the level: everything below works on persisted data.
	auto* Levels = GEditor->GetEditorSubsystem<ULevelEditorSubsystem>();
	auto Reload = [&]
	{
		const FString Map = F->Folder / TEXT("Map");
		if (!Levels->SaveCurrentLevel() || !Levels->NewLevel(F->Folder / TEXT("Blank") + FGuid::NewGuid().ToString().Left(6), false) || !Levels->LoadLevel(Map)) return false;
		for (TActorIterator<ARailwayRouteAnchor> It(World()); It; ++It) F->Anchor = *It;
		Q.Anchor = F->Anchor.Get();
		return F->Anchor.IsValid();
	};
	if (!TestTrue(TEXT("Save and reload"), Reload())) return false;
	TestEqual(TEXT("Blocks after reload"), Blocks().Num(), MainTiles * 4);

	auto* Registry = World()->GetSubsystem<URailwayGeoSubsystem>();
	auto Trace = [&](double X, double Y, double& OutZ, FVector* Normal = nullptr)
	{
		Registry = World()->GetSubsystem<URailwayGeoSubsystem>();
		FHitResult Hit;
		if (!World()->LineTraceSingleByChannel(Hit, *Registry->RouteToWorldCm(F->RouteId, {X, Y, 2000}),
			*Registry->RouteToWorldCm(F->RouteId, {X, Y, -2000}), ECC_Visibility) || !Cast<ALandscapeProxy>(Hit.GetActor())) return false;
		OutZ = Registry->WorldCmToRoute(F->RouteId, Hit.ImpactPoint)->Z;
		if (Normal) *Normal = Hit.ImpactNormal;
		return true;
	};
	// Vertices on block borders (x or y multiple of 510 m), tile borders (1020 m) and inside.
	TArray<FVector2D> Points;
	for (const double X : {5.0, 254.0, 255.0, 509.0, 510.0, 511.0, 765.0, 1019.0, 1020.0, 1021.0, 1530.0})
		for (const double Y : {-1015.0, -766.0, -765.0, -511.0, -510.0, -509.0, -255.0, -5.0}) Points.Add(FVector2D(X, Y));
	auto Collision = [&](const TCHAR* What, double Offset)
	{
		if (!FApp::CanEverRender()) { AddInfo(TEXT("INFO NullRHI: collision not checked")); return; }
		int32 Hits = 0;
		double Max = 0;
		for (const FVector2D& P : Points)
		{
			double Z;
			if (!Trace(P.X, P.Y, Z)) continue;
			++Hits;
			Max = FMath::Max(Max, FMath::Abs(Z - F->Expected(P, Offset)));
		}
		TestEqual(FString::Printf(TEXT("%s: collision at every probe"), What), Hits, Points.Num());
		TestTrue(FString::Printf(TEXT("%s: collision within 1.5 cm of the surface (%.3f cm)"), What, Max * 100), Max < 0.015);
		AddInfo(FString::Printf(TEXT("INFO %s: %d collision probes, max %.3f cm"), What, Hits, Max * 100));
	};
	double Ignored;
	TestFalse(TEXT("No collision while unloaded"), Trace(510, -510, Ignored));
	FRailwayLandscapeGenerator::LoadBlocks(World(), Blocks());
	TestEqual(TEXT("Every streaming proxy is loaded"), LoadedProxies(), MainTiles * 16);
	Collision(TEXT("After reload"), 0);
	// A loaded neighbour region can hold some proxies of the next block; that block is not complete then.
	const FIntPoint Size0 = Writer.Resolution(*Blocks()[0]);
	for (int32 Pass = 0; Pass < 2; ++Pass)
	{
		if (!FRailwayLandscapeGenerator::SaveBlocks(World(), Blocks(), true, Error)) { AddError(Error); return false; }
		TestEqual(TEXT("Every streaming proxy is unloaded"), LoadedProxies(), 0);
		auto Order = Blocks();
		if (Pass) Algo::Reverse(Order);
		FRailwayLandscapeGenerator::LoadBlocks(World(), {Order[0]});
		int32 Partial = 0, Wrong = 0;
		for (ALandscape* L : Order)
		{
			const int32 Loaded = L->GetLandscapeInfo()->XYtoComponentMap.Num(), Total = Record(L)->ComponentCount.X * Record(L)->ComponentCount.Y;
			Partial += Loaded > 0 && Loaded < Total;
			Wrong += Writer.IsFullyLoaded(*L) != (Loaded == Total);
			if (Loaded > 0 && Loaded < Total)
			{
				TArray<double> Heights;
				Heights.Init(0, Size0.X * Size0.Y);
				Wrong += Writer.Read(*L, FRailwayLandscapeGenerator::GeneratedLayer, Heights, Error) || Writer.Write(*L, FRailwayLandscapeGenerator::GeneratedLayer, Heights, Error)
					|| Writer.Delete(*L, Error) || !IsValid(L);
			}
		}
		TestTrue(TEXT("Loading one block loads parts of its neighbours"), Partial > 0);
		TestEqual(TEXT("Partly loaded blocks are not complete and refuse Read, Write and Delete"), Wrong, 0);
		FRailwayLandscapeGenerator::LoadBlocks(World(), Order);
		TestEqual(TEXT("Every streaming proxy is loaded again"), LoadedProxies(), MainTiles * 16);
	}
	{
		// A component deleted by hand is not an unloaded proxy: the block must stay usable.
		ALandscape* L = Blocks()[0];
		auto& Map = L->GetLandscapeInfo()->XYtoComponentMap;
		const FIntPoint Key(0, 0);
		const auto Component = Map.FindRef(Key);
		if (TestTrue(TEXT("Component exists"), Component != nullptr))
		{
			Map.Remove(Key);
			TestTrue(TEXT("Deleted component does not count as unloaded"), Writer.IsFullyLoaded(*L));
			Map.Add(Key, Component);
		}
	}

	// Seams: equal stored heights, one LOD group, equal Z, and the remaining normal difference.
	auto Seams = [&](const TCHAR* What)
	{
		TMap<FIntPoint, ALandscape*> Map;
		TSet<uint32> Groups;
		for (ALandscape* L : Blocks())
		{
			Map.Add(Record(L)->BlockKey, L);
			Groups.Add(L->GetLODGroupKey());
			if (const ULandscapeInfo* Info = L->GetLandscapeInfo())
				Info->ForEachLandscapeProxy([&](ALandscapeProxy* P) { Groups.Add(P->LODGroupKey); return true; });
			TestEqual(TEXT("Generator version"), Record(L)->GeneratorVersion, 508);
		}
		TestTrue(FString(What) + TEXT(": one non-zero LOD group for all blocks and proxies"), Groups.Num() == 1 && !Groups.Contains(0));
		int64 Compared = 0, Different = 0;
		for (const auto& Pair : Map)
		for (const FIntPoint Step : {FIntPoint(1, 0), FIntPoint(0, 1)})
		{
			ALandscape* const* Other = Map.Find(Pair.Key + Step);
			if (!Other) continue;
			TArray<double> A, B;
			if (!Writer.Read(*Pair.Value, FRailwayLandscapeGenerator::GeneratedLayer, A, Error) || !Writer.Read(**Other, FRailwayLandscapeGenerator::GeneratedLayer, B, Error)) { AddError(Error); return; }
			const int32 N = Writer.Resolution(*Pair.Value).X;
			for (int32 K = 0; K < N; ++K)
			{
				++Compared;
				Different += Step.X ? A[K * N + N - 1] != B[K * N] : A[(N - 1) * N + K] != B[K];
			}
		}
		TestTrue(FString(What) + TEXT(": borders compared"), Compared > 1000);
		TestEqual(FString(What) + TEXT(": identical heights on all block borders"), Different, int64(0));
		AddInfo(FString::Printf(TEXT("INFO %s: %lld border vertices, %lld different"), What, Compared, Different));
	};
	Seams(TEXT("Main line"));

	// Lighting at block borders: normals stored for the same vertex in both neighbouring Landscapes.
	if (FApp::CanEverRender())
	{
		TestTrue(TEXT("Border normals read"), BorderNormals(*this, Blocks()) > 1000);
	}

	// Artist edit on one block, saved without the rest of the level.
	ALandscape* Edited = nullptr;
	for (ALandscape* L : Blocks()) if (FRailwayLandscapeGenerator::BlockRouteBox(*L).IsInside(FVector2D(700, -700))) Edited = L;
	if (!TestNotNull(TEXT("Edited block"), Edited)) return false;
	const FIntPoint EditedKey = Record(Edited)->BlockKey;
	const FIntPoint Size = Writer.Resolution(*Edited);
	TArray<double> Artist;
	Artist.Init(Edited->GetActorLocation().Z, Size.X * Size.Y);
	for (int32 J = 200; J < 210; ++J) for (int32 I = 200; I < 210; ++I) Artist[J * Size.X + I] += 150;
	if (!Writer.Write(*Edited, FRailwayLandscapeGenerator::ArtistLayer, Artist, Error)
		|| !FRailwayLandscapeGenerator::SaveBlocks(World(), {Edited}, true, Error)) { AddError(Error); return false; }
	TArray<double> ArtistBefore;
	FRailwayLandscapeGenerator::LoadBlocks(World(), {Edited});
	Writer.Read(*Edited, FRailwayLandscapeGenerator::ArtistLayer, ArtistBefore, Error);
	Stats = {};
	TestTrue(TEXT("Artist edits do not make a tile out of date"), Service::Generate(Q, World(), Always, Report, &Stats) && Stats.TilesGenerated == 0);

	// Extension by the branch: only new tiles are generated.
	TMap<FIntPoint, FString> Hashes;
	for (const ALandscape* L : Blocks()) Hashes.Add(Record(L)->BlockKey, Record(L)->GeneratedHash + Record(L)->GetPathName());
	M.Corridor.FeatureIds.Reset();
	TestFalse(TEXT("Changed corridor needs a new analysis"), Service::Generate(Q, World(), Always, Report));
	Stats = {};
	if (!TestTrue(TEXT("Analyse with branch"), Service::Analyze(Q, World(), Always, Report, &Stats))) { AddError(Report); return false; }
	TestTrue(TEXT("Known tiles are not analysed again"), Stats.TilesReused == MainTiles && Stats.TilesEvaluated == M.Tiles.Num() - MainTiles && Stats.TilesEvaluated > 0);
	Stats = {};
	if (!TestTrue(TEXT("Generate branch"), Service::Generate(Q, World(), Always, Report, &Stats))) { AddError(Report); return false; }
	TestTrue(TEXT("Only new tiles generated"), Stats.TilesUnchanged == MainTiles && Stats.TilesGenerated == M.Tiles.Num() - MainTiles);
	int32 Kept = 0;
	for (const ALandscape* L : Blocks()) Kept += Hashes.FindRef(Record(L)->BlockKey) == Record(L)->GeneratedHash + Record(L)->GetPathName();
	TestEqual(TEXT("Existing blocks untouched by the extension"), Kept, MainTiles * 4);

	// New heights in one file: only its tiles change; artist layers stay.
	const auto U = F->Utm(FVector2D(700, -700));
	const FIntPoint Changed(FMath::FloorToInt32(U.X / 1000), FMath::FloorToInt32(U.Y / 1000));
	F->WriteTile(F->Tiles[Changed], Changed.X, Changed.Y, 0.5);
	Stats = {};
	if (!TestTrue(TEXT("Analyse changed file"), Service::Analyze(Q, World(), Always, Report, &Stats))) { AddError(Report); return false; }
	const int32 Outdated = Algo::CountIf(M.Tiles, [](const auto& T) { return T.Generation == ERailwayTileGeneration::OutOfDate; });
	TestTrue(TEXT("Affected tiles are out of date"), Outdated > 0 && Outdated < M.Tiles.Num() && Stats.FilesDecoded == 1);

	// A forced failure restores the previous layers and reports the tile.
	FRailwayLandscapeGenerator::ForceFailureAfterBlocks = 1;
	TestFalse(TEXT("Forced failure"), Service::Generate(Q, World(), Always, Report));
	FRailwayLandscapeGenerator::ForceFailureAfterBlocks = -1;
	TestTrue(TEXT("Failure is reported with the tile"), Report.Contains(TEXT("Stopped at tile")));
	int32 Restored = 0;
	for (const ALandscape* L : Blocks()) Restored += !Hashes.Contains(Record(L)->BlockKey) || Hashes[Record(L)->BlockKey].StartsWith(Record(L)->GeneratedHash);
	TestEqual(TEXT("Records unchanged after the failure"), Restored, Blocks().Num());
	Stats = {};
	if (!TestTrue(TEXT("Generate changed tiles"), Service::Generate(Q, World(), Always, Report, &Stats))) { AddError(Report); return false; }
	TestEqual(TEXT("Only affected tiles regenerated"), Stats.TilesGenerated, Outdated);
	AddInfo(TEXT("INFO ") + Report);
	if (!TestTrue(TEXT("Second reload"), Reload())) return false;
	FRailwayLandscapeGenerator::LoadBlocks(World(), Blocks());
	TArray<double> ArtistAfter;
	for (ALandscape* L : Blocks()) if (Record(L)->BlockKey == EditedKey) { Edited = L; Writer.Read(*L, FRailwayLandscapeGenerator::ArtistLayer, ArtistAfter, Error); }
	TestTrue(TEXT("Artist layer unchanged after regeneration and reload"), ArtistAfter.Num() > 0 && ArtistAfter == ArtistBefore);
	Seams(TEXT("After regeneration"));
	if (FApp::CanEverRender())
	{
		// Vertex (205,205) of the edited block carries the artist bump of 1.5 m and the new source offset.
		const FVector2D P = Record(Edited)->MinRouteMeters + FVector2D(205, 205);
		const auto UP = F->Utm(P);
		const bool bNewSource = FMath::FloorToInt32(UP.X / 1000) == Changed.X && FMath::FloorToInt32(UP.Y / 1000) == Changed.Y;
		double Z = 0;
		TestTrue(TEXT("Merged artist bump in collision after reload"), Trace(P.X, P.Y, Z) && FMath::Abs(Z - F->Expected(P, bNewSource ? 0.5 : 0) - 1.5) < 0.02);
	}
	// Another layout is refused without confirmation.
	auto Other = Q;
	Other.Options.ComponentsPerBlock = 4;
	TestFalse(TEXT("Layout change needs confirmation"), Service::Generate(Other, World(), Always, Report));
	TestTrue(TEXT("Layout refusal explains"), Report.Contains(TEXT("Confirm Layout Change")));
	TestEqual(TEXT("A refused run changes no tile state"), int32(Algo::CountIf(M.Tiles, [](const auto& T) { return T.Generation == ERailwayTileGeneration::Generated; })), M.Tiles.Num());
	Other.Options.ComponentsPerBlock = 3;
	TestFalse(TEXT("Blocks that do not divide a tile are refused"), Service::Generate(Other, World(), Always, Report));
	auto Conformance = Q;
	Conformance.Options.TrackbedFootprint.FilePath = F->DataDir / TEXT("footprint.json");
	FFileHelper::SaveStringToFile(TEXT("{\"format\":\"RailwayTrackbedFootprint\",\"version\":1,\"units\":\"m\",\"frame\":\"route\",\"polyline\":[[0,-1000,20],[400,-1000,20]],")
		TEXT("\"leftHalfWidth\":2,\"rightHalfWidth\":2,\"undersideOffset\":0.6,\"sourceHash\":\"synthetic\"}"), *Conformance.Options.TrackbedFootprint.FilePath);
	TestTrue(TEXT("Estimate with footprint"), Service::Estimate(Conformance, World(), Cost, Report));
	TestEqual(TEXT("A new footprint makes tiles pending"), Cost.TilesUnchanged, 0);

	// UI: the window with the generated state; the image is evidence for the review.
	FString Shot;
	if (FApp::CanEverRender() && FSlateApplication::IsInitialized() && FParse::Value(FCommandLine::Get(), TEXT("CorridorShot="), Shot))
	{
		Service::Estimate(Q, World(), Cost, Report);
		const TSharedPtr<SWindow> Window = OpenRailwayCorridorWindow(&Q, Report);
		TestTrue(TEXT("Window opens"), Window.IsValid());
		ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(3.f));
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, F, Window, Shot]()
		{
			TArray<FColor> Pixels;
			FIntVector ImageSize;
			if (TestTrue(TEXT("Window screenshot"), FSlateApplication::Get().TakeScreenshot(Window.ToSharedRef(), Pixels, ImageSize)))
			{
				for (FColor& P : Pixels) P.A = 255;
				TArray64<uint8> Png;
				FImageUtils::PNGCompressImageArray(ImageSize.X, ImageSize.Y, TArrayView64<const FColor>(Pixels.GetData(), Pixels.Num()), Png);
				FFileHelper::SaveArrayToFile(Png, *Shot);
			}
			Window->RequestDestroyWindow();
			return true;
		}));
	}
	AddInfo(FString::Printf(TEXT("INFO Disposable packages remain under %s"), *F->Folder));
	return true;
}

// Failed saves, changing coverage, replaced layouts and changed settings (review findings of Build 005.8).
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayCorridorRegenerationTest, "Railway.Geo.Corridor.Regeneration",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRailwayCorridorRegenerationTest::RunTest(const FString&)
{
	using namespace RailwayCorridorTest;
	using Service = FRailwayTerrainCorridorService;
	if (!FParse::Param(FCommandLine::Get(), TEXT("RailwayCorridorTest")))
	{
		AddInfo(TEXT("Skipped. Use a disposable project copy and -RailwayCorridorTest."));
		return true;
	}
	const auto F = Make(*this, TEXT("CorridorRegeneration"), {{FVector2D(200, 300), FVector2D(1400, 300)}});
	if (!F) return false;
	auto& Q = F->Q;
	auto& M = F->M();
	auto& Writer = IRailwayLandscapeWriter::Get();
	FString Report, Error;
	FRailwayCorridorStats Stats;
	auto Blocks = [&] { return FRailwayLandscapeGenerator::FindBlocks(World(), F->RouteId); };
	auto Block = [&](FIntPoint Key) { ALandscape* Found = nullptr; for (ALandscape* L : Blocks()) if (Record(L)->BlockKey == Key) Found = L; return Found; };
	// A height file over a route rectangle; cell size and offset are free.
	auto Write = [&](const TCHAR* Name, FVector2D Lo, FVector2D Hi, double Step, double Offset)
	{
		FBox2D Box(ForceInit);
		for (const FVector2D P : {Lo, Hi, FVector2D(Lo.X, Hi.Y), FVector2D(Hi.X, Lo.Y)}) { const auto U = F->Utm(P); Box += FVector2D(U.X, U.Y); }
		const FVector2D Min(FMath::FloorToDouble(Box.Min.X), FMath::FloorToDouble(Box.Min.Y));
		return WriteTiff(F->DataDir / Name, Min.X, Min.Y, FMath::CeilToInt32((Box.Max.X - Min.X) / Step), FMath::CeilToInt32((Box.Max.Y - Min.Y) / Step),
			Step, 25832, true, [Offset](double X, double Y) { return float(Nhn(X, Y) + Offset); });
	};
	auto SetFiles = [&](const TArray<FString>& Names) { M.SourceSets[0].Directory.Reset(); M.SourceSets[0].Files = Names; };
	auto Analyze = [&](const TCHAR* What) { const bool bOk = Service::Analyze(Q, World(), Always, Report); if (!TestTrue(What, bOk)) AddError(Report); return bOk; };
	auto Run = [&](const TCHAR* What, bool bExpected = true)
	{
		Stats = {};
		const bool bOk = Service::Generate(Q, World(), Always, Report, &Stats);
		if (!TestEqual(What, bOk, bExpected)) AddError(Report);
		return bOk == bExpected;
	};
	// Tile 0 is complete. Tile 1 is covered up to about x = 1700 m: its left blocks (510 m) are complete.
	if (!Write(TEXT("a.tif"), FVector2D(-60, -60), FVector2D(1700, 1080), 1, 0) || !Write(TEXT("b.tif"), FVector2D(1600, -60), FVector2D(2110, 1080), 1, 0)
		|| !Write(TEXT("coarse.tif"), FVector2D(300, 300), FVector2D(700, 700), 5, 3)) return false;
	SetFiles({TEXT("a.tif")});
	M.Corridor.HalfWidthMeters = 100;
	Q.Options.ComponentsPerBlock = 2;
	Q.Options.WorldPartitionGridSize = 1;
	Q.Options.VerticalHeadroomMeters = 50;
	Q.Options.NoData = ERailwayLandscapeNoData::SkipIncompleteBlocks;
	if (!Analyze(TEXT("Analyse first file")) || !TestEqual(TEXT("Two tiles"), M.Tiles.Num(), 2)) return false;

	// A failed save must not leave a record that claims current heights.
	FRailwayLandscapeGenerator::ForceSaveFailure = true;
	Run(TEXT("Failed save"), false);
	FRailwayLandscapeGenerator::ForceSaveFailure = false;
	int32 OnDisk = 0, Failed = 0;
	for (const ALandscape* L : Blocks()) OnDisk += FPackageName::DoesPackageExist(L->GetPackage()->GetName());
	for (const auto& T : M.Tiles) Failed += T.Generation == ERailwayTileGeneration::Failed;
	TestTrue(TEXT("No record reaches the disk before its heights"), Blocks().Num() == 6 && OnDisk == 0);
	TestEqual(TEXT("Tiles are marked as failed"), Failed, 2);
	if (!Run(TEXT("Repeat after a failed save"))) return false;
	TestEqual(TEXT("Failed tiles are generated again"), Stats.TilesGenerated, 2);
	OnDisk = 0;
	for (const ALandscape* L : Blocks()) OnDisk += FPackageName::DoesPackageExist(L->GetPackage()->GetName());
	TestTrue(TEXT("Six blocks saved, none duplicated"), OnDisk == 6 && Blocks().Num() == 6);
	Run(TEXT("Partial tile settled"));
	TestEqual(TEXT("Partial tile is not generated again"), Stats.TilesGenerated, 0);

	// Artist work on the finished block of the partial tile.
	auto Paint = [&](ALandscape* L)
	{
		const FIntPoint Size = Writer.Resolution(*L);
		TArray<double> H;
		H.Init(L->GetActorLocation().Z, Size.X * Size.Y);
		for (int32 J = 100; J < 110; ++J) for (int32 I = 100; I < 110; ++I) H[J * Size.X + I] += 150;
		return Writer.Write(*L, FRailwayLandscapeGenerator::ArtistLayer, H, Error) && FRailwayLandscapeGenerator::SaveBlocks(World(), {L}, true, Error);
	};
	auto Bump = [&](FIntPoint Key, int32 I, int32 J)
	{
		ALandscape* L = Block(Key);
		TArray<double> H;
		if (!L) return -1.0;
		FRailwayLandscapeGenerator::LoadBlocks(World(), {L});
		if (!Writer.Read(*L, FRailwayLandscapeGenerator::ArtistLayer, H, Error)) return -2.0;
		return H[J * Writer.Resolution(*L).X + I] - L->GetActorLocation().Z;
	};
	const FIntPoint Edited(2, 0);
	FRailwayLandscapeGenerator::LoadBlocks(World(), {Block(Edited)});
	if (!TestTrue(TEXT("Artist edit"), Paint(Block(Edited)))) { AddError(Error); return false; }
	const FString EditedPath = Block(Edited)->GetPathName();

	// More data: neighbours are added without a confirmation and without replacing the edited block.
	SetFiles({TEXT("a.tif"), TEXT("b.tif")});
	Run(TEXT("Changed source set without analysis"), false);
	TestTrue(TEXT("Refusal names the source sets"), Report.Contains(TEXT("source sets changed")));
	if (!Analyze(TEXT("Analyse both files")) || !Run(TEXT("Add blocks"))) return false;
	TestEqual(TEXT("Eight blocks"), Blocks().Num(), 8);
	TestTrue(TEXT("Edited block kept, not replaced"), Block(Edited) && Block(Edited)->GetPathName() == EditedPath && FMath::IsNearlyEqual(Bump(Edited, 105, 105), 150.0, 1.0));

	// Data vanish: the Landscape stays and is reported.
	SetFiles({TEXT("a.tif")});
	if (!Analyze(TEXT("Analyse without second file")) || !Run(TEXT("Keep blocks without data"))) return false;
	TestEqual(TEXT("Nothing deleted"), Blocks().Num(), 8);
	TestTrue(TEXT("Kept blocks are reported"), Report.Contains(TEXT("keeps 2 Landscape block(s)")) && !Report.Contains(TEXT("All tiles are up to date")));
	TestTrue(TEXT("Tile stays out of date"), M.Tiles[1].Generation == ERailwayTileGeneration::OutOfDate);
	Run(TEXT("Kept again"));
	TestTrue(TEXT("Still reported, nothing regenerated"), Stats.TilesGenerated == 0 && Report.Contains(TEXT("keeps 2 Landscape block(s)")));

	{ // The editor names them and does not offer an endless correction of the file.
		const auto* Route = F->Anchor->Route.LoadSynchronous();
		FText Why;
		TestTrue(TEXT("Same settings in the route: ") + Why.ToString(), FRailwayGeodataImport::AlignTerrain(*Route, Why));
		auto S = FRailwayTerrainBuild::SettingsFor(*Route, World());
		S.AcceptedGaps = FRailwayTerrainBuild::GapKey(M, S.Gaps);
		const auto Plan = FRailwayTerrainBuild::Check(*Route, World(), S);
		TestTrue(TEXT("Kept Landscapes are named"), Plan.Has(TEXT("Terrain.Kept")) && !Plan.bRefresh && !Plan.Has(TEXT("Terrain.UpToDate")) && Plan.TilesToGenerate() == 0);
		for (const auto& Issue : Plan.Issues) AddInfo(Issue.Code.ToString() + TEXT(": ") + Issue.What.ToString());
	}

	// Another cell size in the same CRS: deviation is reported, the first file still wins.
	SetFiles({TEXT("a.tif"), TEXT("b.tif")});
	Analyze(TEXT("Analyse complete data"));
	const FString Heights = M.Tiles[0].ContentHash;
	TestFalse(TEXT("No warning for equal heights"), Report.Contains(TEXT("RAS-OVERLAP")));
	SetFiles({TEXT("a.tif"), TEXT("b.tif"), TEXT("coarse.tif")});
	Analyze(TEXT("Analyse with a 5 m file"));
	TestTrue(TEXT("Overlap of two resolutions reported"), Report.Contains(TEXT("another grid before coarse.tif")));
	TestEqual(TEXT("First file wins over another resolution"), M.Tiles[0].ContentHash, Heights);
	const auto Sets = M.SourceSets;
	M.SourceSets.Reset();
	Run(TEXT("No source set"), false);
	TestTrue(TEXT("Refusal without licence data"), Report.Contains(TEXT("no elevation source set")));
	M.SourceSets = Sets;
	SetFiles({TEXT("a.tif"), TEXT("b.tif")});
	if (!Analyze(TEXT("Analyse again")) || !Run(TEXT("Complete tiles"))) return false;
	TestTrue(TEXT("Complete again"), Blocks().Num() == 8 && Report.Contains(TEXT("All tiles are up to date")));
	Q.Options.NoData = ERailwayLandscapeNoData::Refuse;
	Run(TEXT("Other missing-data rule"));
	TestEqual(TEXT("Complete tiles do not depend on the missing-data rule"), Stats.TilesGenerated, 0);

	// Confirmed layout change: old files leave the disk without a level save, memory is released, artist work moves.
	TArray<FString> Old;
	for (ALandscape* L : Blocks()) Old.Add(L->GetPackage()->GetName());
	FRailwayLandscapeGenerator::LoadBlocks(World(), Blocks());
	for (TActorIterator<ALandscapeStreamingProxy> It(World()); It; ++It) Old.Add(It->GetPackage()->GetName());
	TestEqual(TEXT("Eight blocks with four proxies each"), Old.Num(), 40);
	Q.Options.ComponentsPerBlock = 4;
	Run(TEXT("Layout change without confirmation"), false);
	Q.Options.bConfirmLayoutChange = true;
	if (!Run(TEXT("Confirmed layout change"))) return false;
	Q.Options.bConfirmLayoutChange = false;
	int32 Left = 0;
	for (const FString& Name : Old) Left += FPackageName::DoesPackageExist(Name);
	TestEqual(TEXT("Files of replaced blocks are deleted"), Left, 0);
	TestEqual(TEXT("Two blocks"), Blocks().Num(), 2);
	TestEqual(TEXT("Nothing stays loaded after a layout change"), LoadedProxies(), 0);
	TestTrue(TEXT("Artist work moved to the new block"), FMath::IsNearlyEqual(Bump(FIntPoint(1, 0), 105, 105), 150.0, 1.0));

	// Same session, other lattice: the update must load the right area.
	if (!Write(TEXT("a.tif"), FVector2D(-60, -60), FVector2D(1700, 1080), 1, 0.5) || !Analyze(TEXT("Analyse changed heights")) || !Run(TEXT("Update after a layout change"))) return false;
	TestEqual(TEXT("Both tiles updated"), Stats.TilesGenerated, 2);

	// A Z change that is interrupted needs its confirmation again and then finishes.
	if (!Write(TEXT("a.tif"), FVector2D(-60, -60), FVector2D(1700, 1080), 1, 600) || !Analyze(TEXT("Analyse high terrain"))) return false;
	Run(TEXT("New Z range without confirmation"), false);
	Q.Options.bConfirmLayoutChange = true;
	Q.Options.MaxTilesPerRun = 1;
	Run(TEXT("First tile with the new Z range"));
	TestEqual(TEXT("One tile"), Stats.TilesGenerated, 1);
	Q.Options.bConfirmLayoutChange = false;
	Q.Options.MaxTilesPerRun = 0;
	FRailwayCorridorEstimate Cost;
	TestTrue(TEXT("Estimate names the remaining old block"), Service::Estimate(Q, World(), Cost, Report) && Report.Contains(TEXT("1 existing block(s)")));
	Run(TEXT("Rest without confirmation"), false);
	TestTrue(TEXT("Refused before any tile is touched"), Report.Contains(TEXT("Refused: 1 existing block(s)")));
	Q.Options.bConfirmLayoutChange = true;
	Run(TEXT("Rest with confirmation"));
	TSet<double> Scales;
	for (const ALandscape* L : Blocks()) Scales.Add(Record(L)->ScaleZ);
	TestTrue(TEXT("One Z range at the end"), Scales.Num() == 1 && Blocks().Num() == 2);
	return true;
}

// Opt-in with real data: -GernrodeCorridor=<DGM1 GeoTIFF>. The file stays outside the repository.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayCorridorGernrodeTest, "Railway.Geo.Corridor.Gernrode",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRailwayCorridorGernrodeTest::RunTest(const FString&)
{
	using namespace RailwayCorridorTest;
	using Service = FRailwayTerrainCorridorService;
	FString Tif;
	if (!FParse::Value(FCommandLine::Get(), TEXT("GernrodeCorridor="), Tif))
	{
		AddInfo(TEXT("Skipped. Pass -GernrodeCorridor=<DGM1 GeoTIFF> in a disposable project copy."));
		return true;
	}
	FRasterGrid Source;
	FString Error, Report;
	if (!ReadGeoTiff(Tif, Source, Error, [] { return false; })) { AddError(Error); return false; }
	// Reference line through the data; the route origin of the fixture lies some hundred metres away.
	auto Epsg = ICrsTransformer::Make()->Create(Crs(TEXT("25832"), ERailwayCrsKind::Projected), Crs(TEXT("4258"), ERailwayCrsKind::Geographic2D));
	const auto Middle = Source.Position(Source.Width / 2, Source.Height / 2);
	FGeoVec3 Centre{Middle.X, Middle.Y, 0};
	if (!Epsg.Value || Epsg.Value->TransformInPlace({&Centre, 1}) != EGeoImportStatus::Ok) return false;
	TArray<TArray<FVector2D>> Lines = {{FVector2D::ZeroVector, FVector2D(100, 0)}};
	FVector2D C;
	{
		const auto Probe = Make(*this, TEXT("CorridorGernrodeFrame"), Lines);
		if (!Probe) return false;
		FGeoPoint Geographic;
		Geographic.LonRad = FMath::DegreesToRadians(Centre.X);
		Geographic.LatRad = FMath::DegreesToRadians(Centre.Y);
		Geographic.HeightM = 200;
		const auto R = Probe->Frame->Frame.FromGeographic(Geographic);
		if (!R.IsOk()) { AddError(TEXT("Route position")); return false; }
		C = FVector2D(R.Value().X, R.Value().Y);
	}
	Lines = {{C - FVector2D(100, 40), C, C + FVector2D(100, 40)}};
	const auto F = Make(*this, TEXT("CorridorGernrode"), Lines);
	if (!F) return false;
	auto& Q = F->Q;
	auto& M = F->M();
	if (IFileManager::Get().Copy(*(F->DataDir / TEXT("dgm/real.tif")), *Tif) != COPY_OK) return false;
	auto& Set = M.SourceSets[0];
	Set.HorizontalCrs = Crs(TEXT("25832"), ERailwayCrsKind::Projected);
	Set.VerticalCrs = Crs(TEXT("7837"), ERailwayCrsKind::Vertical, ERailwayHeightKind::Normal);
	Set.Provenance.Provider = TEXT("LVermGeo Sachsen-Anhalt");
	Set.Provenance.ProductName = TEXT("DGM1 (WCS subset)");
	Set.Provenance.LicenseIdScheme = ERailwayLicenseIdScheme::Official;
	Set.Provenance.LicenseId = TEXT("dl-de/by-2-0");
	Set.Provenance.LicenseUrl = TEXT("https://www.govdata.de/dl-de/by-2-0");
	Set.Provenance.Attribution = TEXT("(c) GeoBasis-DE / LVermGeo ST");
	M.Corridor.HalfWidthMeters = 100;
	Q.Options.QuadsPerSection = 15;
	Q.Options.ComponentsPerBlock = 4; // blocks of 60 m, so that the small real file holds several
	Q.Options.WorldPartitionGridSize = 2;
	if (!TestTrue(TEXT("Analyse real DGM1"), Service::Analyze(Q, World(), Always, Report))) { AddError(Report); return false; }
	AddInfo(TEXT("INFO ") + Report);
	int64 Valid = 0;
	double Max = 0;
	for (int32 T = 0; T < M.Tiles.Num(); ++T)
	{
		TestTrue(TEXT("256 m of data never fill a 1020 m tile"), M.Tiles[T].Coverage != ERailwayTileCoverage::Full);
		FRasterGrid G;
		if (!M.Tiles[T].ValidSamples) continue;
		if (!Service::LoadTile(M, *F->Geo, T, Q.Options, G, Error)) { AddError(Error); return false; }
		for (int32 J = 0; J < G.Height; ++J)
		for (int32 I = 0; I < G.Width; ++I)
		{
			const size_t K = size_t(J) * G.Width + I;
			if (!G.Valid[K]) continue;
			++Valid;
			// Independent path: exact inverse projection per vertex and bilinear interpolation of the original file.
			double Ground = 0;
			const auto U = F->Utm(FVector2D(G.Origin.X + I, G.Origin.Y + J), &Ground);
			const auto H = Source.Sample(U.X, U.Y);
			if (!H.IsOk()) { ++Max; continue; }
			Max = FMath::Max(Max, FMath::Abs(G.Values[K] - (H.Value() - Ground)));
		}
	}
	TestTrue(FString::Printf(TEXT("%lld real samples within 5 mm of the file (max %.5f m)"), Valid, Max), Valid > 50000 && Max < 0.005);
	AddInfo(FString::Printf(TEXT("INFO real data: %lld samples, max difference %.5f m"), Valid, Max));
	TestFalse(TEXT("Partial real data are refused by default"), Service::Generate(Q, World(), Always, Report));
	TestTrue(TEXT("No Landscape after the refusal"), FRailwayLandscapeGenerator::FindBlocks(World(), F->RouteId).IsEmpty());
	Q.Options.NoData = ERailwayLandscapeNoData::SkipIncompleteBlocks;
	if (!TestTrue(TEXT("Generate complete blocks"), Service::Generate(Q, World(), Always, Report))) { AddError(Report); return false; }
	AddInfo(TEXT("INFO ") + Report);
	const auto Blocks = FRailwayLandscapeGenerator::FindBlocks(World(), F->RouteId);
	TestTrue(TEXT("Several real blocks"), Blocks.Num() >= 4);
	FRailwayLandscapeGenerator::LoadBlocks(World(), Blocks);
	if (!FApp::CanEverRender()) return true;
	TestTrue(TEXT("Real border normals read"), BorderNormals(*this, Blocks) > 100);
	const auto* Registry = World()->GetSubsystem<URailwayGeoSubsystem>();
	int32 Hits = 0;
	double Collision = 0;
	for (const ALandscape* L : Blocks)
	{
		const FBox2D Box = FRailwayLandscapeGenerator::BlockRouteBox(*L);
		for (const FVector2D P : {Box.GetCenter(), Box.Min + FVector2D(1, 1), Box.Max - FVector2D(1, 1)})
		{
			double Ground = 0;
			const auto U = F->Utm(P, &Ground);
			const auto H = Source.Sample(U.X, U.Y);
			FHitResult Hit;
			if (!H.IsOk() || !World()->LineTraceSingleByChannel(Hit, *Registry->RouteToWorldCm(F->RouteId, {P.X, P.Y, 2000}),
				*Registry->RouteToWorldCm(F->RouteId, {P.X, P.Y, -2000}), ECC_Visibility)) continue;
			++Hits;
			Collision = FMath::Max(Collision, FMath::Abs(Registry->WorldCmToRoute(F->RouteId, Hit.ImpactPoint)->Z - (H.Value() - Ground)));
		}
	}
	TestEqual(TEXT("Collision at every real probe"), Hits, Blocks.Num() * 3);
	TestTrue(FString::Printf(TEXT("Real collision within 1.5 cm of the file (%.3f cm)"), Collision * 100), Collision < 0.015);
	AddInfo(FString::Printf(TEXT("INFO real data: %d blocks, %d collision probes, max %.3f cm"), Blocks.Num(), Hits, Collision * 100));
	return true;
}

// Default 3000 m corridor with synthetic DGM1. Also produces the map of the streaming and cook tests.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayCorridorPerformanceTest, "Railway.Geo.Corridor.Performance",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRailwayCorridorPerformanceTest::RunTest(const FString&)
{
	using namespace RailwayCorridorTest;
	if (!FParse::Param(FCommandLine::Get(), TEXT("RailwayCorridorPerf")))
	{
		AddInfo(TEXT("Skipped. Use a disposable project copy and -RailwayCorridorPerf."));
		return true;
	}
	double Length = 3000, Half = 3000;
	int32 Limit = 0;
	FString Material;
	FParse::Value(FCommandLine::Get(), TEXT("CorridorLength="), Length);
	FParse::Value(FCommandLine::Get(), TEXT("CorridorHalfWidth="), Half);
	FParse::Value(FCommandLine::Get(), TEXT("CorridorTiles="), Limit);
	FParse::Value(FCommandLine::Get(), TEXT("CorridorMaterial="), Material);
	TArray<TArray<FVector2D>> Lines;
	Lines.SetNum(1);
	for (double X = 0; X <= Length; X += 50) Lines[0].Add(FVector2D(X, 300 * FMath::Sin(X / 900)));
	const auto F = Make(*this, TEXT("CorridorPerf"), Lines, FParse::Param(FCommandLine::Get(), TEXT("CorridorFixed")));
	if (!F) return false;
	auto& Q = F->Q;
	auto& M = F->M();
	M.Corridor.HalfWidthMeters = Half;
	if (!Material.IsEmpty()) Q.Options.Material = TSoftObjectPtr<UMaterialInterface>(FSoftObjectPath(Material));
	Q.Options.MaxTilesPerRun = Limit;
	FParse::Value(FCommandLine::Get(), TEXT("CorridorBudgetMiB="), Q.Options.LandscapeBudgetMiB);
	FString Range;
	if (FParse::Value(FCommandLine::Get(), TEXT("CorridorRange="), Range))
	{
		Q.Options.RuntimeGrid = TEXT("RailwayTerrain");
		Q.Options.LoadingRangeMeters = FCString::Atod(*Range);
	}
	FString Report;
	FRailwayCorridorStats Plan, Analysis, Generation;
	if (!FRailwayTerrainCorridorService::Plan(Q, World(), Report, &Plan)) { AddError(Report); return false; }
	FBox2D Area(ForceInit);
	for (const auto& Tile : M.Tiles) { Area += Tile.MinRouteMeters; Area += Tile.MaxRouteMeters; }
	double Start = FPlatformTime::Seconds();
	if (!F->WriteDgm(Area.Min, Area.Max)) { AddError(TEXT("DGM")); return false; }
	AddInfo(FString::Printf(TEXT("PERF fixture: %d synthetic DGM1 files in %.1f s"), F->Tiles.Num(), FPlatformTime::Seconds() - Start));
	if (!FRailwayTerrainCorridorService::Analyze(Q, World(), Always, Report, &Analysis)) { AddError(Report); return false; }
	AddInfo(FString::Printf(TEXT("PERF planning %.4f s for %d tiles; index %.2f s; assignment %.4f s; coverage %.2f s (%.3f s per tile); decoded cache %lld MiB"),
		Plan.PlanSeconds, M.Tiles.Num(), Analysis.IndexSeconds, Analysis.AssignSeconds, Analysis.AnalyzeSeconds,
		Analysis.AnalyzeSeconds / FMath::Max(1, Analysis.TilesEvaluated), Analysis.PeakSourceBytes >> 20));
	FRailwayCorridorEstimate Cost;
	if (!FRailwayTerrainCorridorService::Estimate(Q, World(), Cost, Report)) { AddError(Report); return false; }
	AddInfo(TEXT("PERF ") + Report);
	if (FParse::Param(FCommandLine::Get(), TEXT("CorridorPlanOnly"))) return true;
	const auto Before = FPlatformMemory::GetStats();
	if (!FRailwayTerrainCorridorService::Generate(Q, World(), Always, Report, &Generation)) { AddError(Report); return false; }
	const auto After = FPlatformMemory::GetStats();
	AddInfo(TEXT("PERF ") + Report);
	AddInfo(FString::Printf(TEXT("PERF generation %.2f s per tile, saving %.2f s per tile; process %.2f GiB before, %.2f GiB max, %.2f GiB retained; process peak %.2f GiB"),
		Generation.GenerateSeconds / FMath::Max(1, Generation.TilesGenerated), Generation.SaveSeconds / FMath::Max(1, Generation.TilesGenerated),
		Before.UsedPhysical / 1073741824.0, Generation.MaxPhysicalBytes / 1073741824.0, Generation.RetainedPhysicalBytes / 1073741824.0, After.PeakUsedPhysical / 1073741824.0));
	// Bounded memory: the landscape budget plus decoded sources, one work copy and the always loaded block actors.
	const uint64 Allowed = Generation.StartPhysicalBytes + (uint64(Q.Options.LandscapeBudgetMiB + Q.Options.SourceBudgetMiB) << 20)
		+ uint64(Generation.TilesGenerated) * (48ull << 20);
	if (FApp::CanEverRender()) TestTrue(TEXT("Process memory stays within budgets plus 48 MiB per block actor"), Generation.MaxPhysicalBytes <= Allowed);
	TestEqual(TEXT("No proxy stays loaded"), LoadedProxies(), 0);
	GEditor->GetEditorSubsystem<ULevelEditorSubsystem>()->SaveCurrentLevel();
	return true;
}

namespace RailwayCorridorTest
{
/** Bilinear height straight from the raw cells of all files; independent of FRasterGrid::Sample and FRasterMosaic. */
TOptional<double> RawHeight(const TArray<FRasterGrid>& Files, FGeoVec2 P)
{
	auto Cell = [&](double X, double Y) -> TOptional<double>
	{
		for (const FRasterGrid& G : Files)
		{
			const auto First = G.Position(0, 0);
			const int32 I = FMath::RoundToInt32(X - First.X), J = FMath::RoundToInt32(First.Y - Y);
			if (I < 0 || J < 0 || I >= G.Width || J >= G.Height) continue;
			const size_t K = size_t(J) * G.Width + I;
			if (G.Valid[K]) return G.Values[K];
		}
		return {};
	};
	// 1 m DGM, PixelIsArea: cell centres at .5
	const double X = FMath::Floor(P.X - .5) + .5, Y = FMath::Floor(P.Y - .5) + .5, U = P.X - X, V = P.Y - Y;
	const auto A = Cell(X, Y), B = Cell(X + 1, Y), C = Cell(X, Y + 1), D = Cell(X + 1, Y + 1);
	if (!A || !B || !C || !D) return {};
	return (1 - V) * ((1 - U) * *A + U * *B) + V * ((1 - U) * *C + U * *D);
}

bool SavePng(TArray<FColor>& Pixels, FIntPoint Size, const FString& Path)
{
	for (FColor& P : Pixels) P.A = 255;
	TArray64<uint8> Png;
	FImageUtils::PNGCompressImageArray(Size.X, Size.Y, TArrayView64<const FColor>(Pixels.GetData(), Pixels.Num()), Png);
	return FFileHelper::SaveArrayToFile(Png, *Path);
}

bool ShootWidget(const TSharedRef<SWidget>& Widget, const FString& Path)
{
	TArray<FColor> Pixels;
	FIntVector Size;
	return FSlateApplication::Get().TakeScreenshot(Widget, Pixels, Size) && SavePng(Pixels, FIntPoint(Size.X, Size.Y), Path);
}
}

// Build 005.10. Opt-in with real neighbouring files in a disposable project copy:
//   -RealRouteData=<folder of 1 m EPSG:25832 GeoTIFFs> [-RealRouteShots=<folder>] [-CorridorFixed]
//   [-RealRouteQuads=15] [-RealRouteComponents=4] [-RealRouteHalfWidth=100] [-RealRouteReach=120] [-RealRouteTrackZ=<start>,<end>]
//   [-RealRouteSouthFirst] starts the extension with the southern instead of the western files; blocks need complete data
// The reference line and the track are technical test geometry, not the course of any railway.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayCorridorRealRouteTest, "Railway.Geo.Corridor.RealRoute",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRailwayCorridorRealRouteTest::RunTest(const FString&)
{
	using namespace RailwayCorridorTest;
	using Service = FRailwayTerrainCorridorService;
	const TCHAR* Line = FCommandLine::Get();
	FString Folder, Shots, Error, Report;
	if (!FParse::Value(Line, TEXT("RealRouteData="), Folder))
	{
		AddInfo(TEXT("Skipped. Pass -RealRouteData=<folder with DGM1 GeoTIFFs> in a disposable project copy."));
		return true;
	}
	FParse::Value(Line, TEXT("RealRouteShots="), Shots);
	double Half = 100, Reach = 120;
	int32 Quads = 15, BlockComponents = 4;
	FParse::Value(Line, TEXT("RealRouteHalfWidth="), Half);
	FParse::Value(Line, TEXT("RealRouteReach="), Reach);
	FParse::Value(Line, TEXT("RealRouteQuads="), Quads);
	FParse::Value(Line, TEXT("RealRouteComponents="), BlockComponents);
	// Rail level at both ends, route metres. Set by hand for the junction north-west of Gernrode station; never read from the DGM.
	FVector2D TrackZ(-15.5, -18.4);
	FString Text, Right;
	if (FParse::Value(Line, TEXT("RealRouteTrackZ="), Text, false) && Text.Split(TEXT(","), &Text, &Right))
		TrackZ = FVector2D(FCString::Atod(*Text), FCString::Atod(*Right));

	// 1. Source files: metadata and common edges.
	TArray<FString> Names;
	IFileManager::Get().FindFiles(Names, *(Folder / TEXT("*.tif")), true, false);
	Names.Sort();
	if (!TestTrue(TEXT("At least two real files"), Names.Num() >= 2)) return false;
	TArray<FRasterGrid> Files;
	FBox2D Extent(ForceInit);
	for (const FString& Name : Names)
	{
		auto& G = Files.AddDefaulted_GetRef();
		if (!ReadGeoTiff(Folder / Name, G, Error, [] { return false; })) { AddError(Name + TEXT(": ") + Error); return false; }
		TestTrue(Name + TEXT(": EPSG:25832, PixelIsArea"), G.HorizontalCrs == "EPSG:25832" && G.Convention == ESampleConvention::PixelIsArea);
		const auto B = G.Bounds();
		const auto Range = G.Range();
		const int64 Valid = Algo::CountIf(MakeArrayView(G.Valid.data(), int32(G.Valid.size())), [](uint8 V) { return V != 0; });
		Extent += FVector2D(B.Min.X, B.Min.Y);
		Extent += FVector2D(B.Max.X, B.Max.Y);
		AddInfo(FString::Printf(TEXT("INFO file %s: %d x %d, E %.1f..%.1f N %.1f..%.1f, %.3f..%.3f m NHN, %lld NoData"), *Name, G.Width, G.Height,
			B.Min.X, B.Max.X, B.Min.Y, B.Max.Y, Range ? Range->first : 0, Range ? Range->second : 0, int64(G.Valid.size()) - Valid));
	}
	const FVector2D Junction = Extent.GetCenter();

	// 2. Route position of the junction, then a technical reference line across it.
	auto ToGeographic = ICrsTransformer::Make()->Create(Crs(TEXT("25832"), ERailwayCrsKind::Projected), Crs(TEXT("4258"), ERailwayCrsKind::Geographic2D));
	FGeoVec3 Centre{Junction.X, Junction.Y, 0};
	if (!ToGeographic.Value || ToGeographic.Value->TransformInPlace({&Centre, 1}) != EGeoImportStatus::Ok) return false;
	FVector2D C;
	{
		const auto Probe = Make(*this, TEXT("RealRouteFrame"), {{FVector2D::ZeroVector, FVector2D(100, 0)}});
		if (!Probe) return false;
		FGeoPoint P;
		P.LonRad = FMath::DegreesToRadians(Centre.X);
		P.LatRad = FMath::DegreesToRadians(Centre.Y);
		P.HeightM = 200;
		const auto R = Probe->Frame->Frame.FromGeographic(P);
		if (!R.IsOk()) { AddError(TEXT("Route position")); return false; }
		C = FVector2D(R.Value().X, R.Value().Y);
	}
	const auto F = Make(*this, TEXT("RealRoute"), {{C - FVector2D(Reach, 12), C, C + FVector2D(Reach, 12)}}, FParse::Param(Line, TEXT("CorridorFixed")));
	if (!F) return false;
	auto& Q = F->Q;
	auto& M = F->M();
	for (const FString& Name : Names)
		if (IFileManager::Get().Copy(*(F->DataDir / TEXT("dgm") / Name), *(Folder / Name)) != COPY_OK) return false;
	auto& Set = M.SourceSets[0];
	Set.HorizontalCrs = Crs(TEXT("25832"), ERailwayCrsKind::Projected);
	Set.VerticalCrs = Crs(TEXT("7837"), ERailwayCrsKind::Vertical, ERailwayHeightKind::Normal);
	Set.Provenance.Provider = TEXT("LVermGeo Sachsen-Anhalt");
	Set.Provenance.ProductName = TEXT("DGM1");
	Set.Provenance.SourceUrl = TEXT("https://www.lvermgeo.sachsen-anhalt.de/de/gdp-dgm-dom-lsa.html");
	Set.Provenance.LicenseIdScheme = ERailwayLicenseIdScheme::Official;
	Set.Provenance.LicenseId = TEXT("dl-de/by-2-0");
	Set.Provenance.LicenseUrl = TEXT("https://www.govdata.de/dl-de/by-2-0");
	Set.Provenance.Attribution = TEXT("(c) GeoBasis-DE / LVermGeo ST");
	Q.Options.QuadsPerSection = Quads;
	Q.Options.ComponentsPerBlock = BlockComponents;
	Q.Options.WorldPartitionGridSize = 2;
	Q.Options.NoData = ERailwayLandscapeNoData::SkipIncompleteBlocks;
	Q.Options.RuntimeGrid = TEXT("RailwayTerrain");
	Q.Options.LoadingRangeMeters = Quads < 100 ? 60 : 700;
	AddInfo(FString::Printf(TEXT("INFO junction E %.1f N %.1f = route %.3f, %.3f"), Junction.X, Junction.Y, C.X, C.Y));

	// 3. Owner default of 3000 m per side: planning and coverage only.
	const int32 ActorsBefore = World()->GetCurrentLevel()->Actors.Num();
	auto Ids = [&] { TArray<FString> R; for (const auto& T : M.Tiles) R.Add(T.TileId); return R; };
	FRailwayCorridorStats Stats;
	if (!TestTrue(TEXT("Plan 3000 m"), Service::Plan(Q, World(), Report, &Stats))) { AddError(Report); return false; }
	const auto First = Ids();
	Service::Plan(Q, World(), Report);
	TestTrue(TEXT("Same tiles in the same order"), First == Ids() && TSet<FString>(First).Num() == First.Num());
	if (!TestTrue(TEXT("Coverage of the default corridor"), Service::Analyze(Q, World(), Always, Report))) { AddError(Report); return false; }
	FRailwayCorridorEstimate Cost;
	Service::Estimate(Q, World(), Cost, Report);
	AddInfo(FString::Printf(TEXT("INFO 3000 m plan: %d tiles in %.4f s; %d full, %d partial, %d missing. %s"), M.Tiles.Num(), Stats.PlanSeconds,
		Cost.TilesFull, Cost.TilesPartial, Cost.TilesMissing, *Report.Replace(LINE_TERMINATOR, TEXT(" | "))));
	TestTrue(TEXT("Missing tiles are reported"), Cost.TilesMissing > 0);
	TestEqual(TEXT("Planning adds no actor and no track"), World()->GetCurrentLevel()->Actors.Num(), ActorsBefore);
	const bool bShoot = !Shots.IsEmpty() && FApp::CanEverRender() && FSlateApplication::IsInitialized();
	if (bShoot)
	{
		IFileManager::Get().MakeDirectory(*Shots, true);
		if (const auto Window = OpenRailwayCorridorWindow(&Q, Report))
		{
			for (int32 K = 0; K < 5; ++K) FSlateApplication::Get().Tick();
			TestTrue(TEXT("Planner image"), ShootWidget(Window.ToSharedRef(), Shots / TEXT("plan_3000m.png")));
			Window->RequestDestroyWindow();
		}
	}

	// 4. Small corridor. First only the western (or southern) files, then all: a real extension.
	const bool bSouth = FParse::Param(Line, TEXT("RealRouteSouthFirst"));
	M.Corridor.HalfWidthMeters = Half;
	TArray<FString> West;
	for (int32 K = 0; K < Files.Num(); ++K) if (bSouth ? Files[K].Bounds().Min.Y < Junction.Y - 1 : Files[K].Bounds().Min.X < Junction.X - 1) West.Add(TEXT("dgm") / Names[K]);
	Set.Files = West;
	TestTrue(TEXT("First part is a real subset"), West.Num() > 0 && West.Num() < Names.Num());
	const uint64 MemoryBefore = FPlatformMemory::GetStats().UsedPhysical;
	auto Blocks = [&] { return FRailwayLandscapeGenerator::FindBlocks(World(), F->RouteId); };
	auto Run = [&](const TCHAR* What)
	{
		FRailwayCorridorStats A, G;
		if (!TestTrue(FString(What) + TEXT(": analyse"), Service::Analyze(Q, World(), Always, Report, &A))) { AddError(Report); return false; }
		if (!TestTrue(FString(What) + TEXT(": generate"), Service::Generate(Q, World(), Always, Report, &G))) { AddError(Report); return false; }
		AddInfo(FString::Printf(TEXT("PERF %s: index %.3f s, coverage %.3f s (%d tiles), generation %.2f s, saving %.2f s, %d tiles generated, %d blocks; process %.0f MiB before, %.0f MiB max, %.0f MiB after"),
			What, A.IndexSeconds, A.AnalyzeSeconds, A.TilesEvaluated, G.GenerateSeconds, G.SaveSeconds, G.TilesGenerated, Blocks().Num(),
			G.StartPhysicalBytes / 1048576.0, G.MaxPhysicalBytes / 1048576.0, G.RetainedPhysicalBytes / 1048576.0));
		return true;
	};
	if (!Run(bSouth ? TEXT("south") : TEXT("west"))) return false;
	const int32 WestBlocks = Blocks().Num();
	if (!TestTrue(TEXT("Blocks from the first files"), WestBlocks > 0)) return false;
	auto& Writer = IRailwayLandscapeWriter::Get();
	// Artist edit at the outer edge of the first block, saved.
	ALandscape* Edited = Blocks()[0];
	const FIntPoint EditedKey = Record(Edited)->BlockKey;
	FRailwayLandscapeGenerator::LoadBlocks(World(), {Edited});
	const FIntPoint Size = Writer.Resolution(*Edited);
	TArray<double> Artist, ArtistAfter;
	Artist.Init(Edited->GetActorLocation().Z, Size.X * Size.Y);
	for (int32 J = 5; J < 9; ++J) for (int32 I = 5; I < 9; ++I) Artist[J * Size.X + I] += 50;
	if (!Writer.Write(*Edited, FRailwayLandscapeGenerator::ArtistLayer, Artist, Error)) { AddError(Error); return false; }
	Writer.Read(*Edited, FRailwayLandscapeGenerator::ArtistLayer, Artist, Error);
	if (!FRailwayLandscapeGenerator::SaveBlocks(World(), {Edited}, true, Error)) { AddError(Error); return false; }
	const FBox2D Bump(Record(Edited)->MinRouteMeters + FVector2D(4, 4), Record(Edited)->MinRouteMeters + FVector2D(9, 9));
	TMap<FIntPoint, FString> Paths;
	for (const ALandscape* L : Blocks()) Paths.Add(Record(L)->BlockKey, L->GetPathName());

	Set.Files.Reset();
	for (const FString& Name : Names) Set.Files.Add(TEXT("dgm") / Name);
	TestFalse(TEXT("New files need a new analysis"), Service::Generate(Q, World(), Always, Report));
	if (!Run(TEXT("all files"))) return false;
	TestTrue(TEXT("Extension adds blocks"), Blocks().Num() > WestBlocks);
	int32 Kept = 0;
	for (const ALandscape* L : Blocks()) Kept += Paths.FindRef(Record(L)->BlockKey) == L->GetPathName();
	TestEqual(TEXT("Existing blocks stay"), Kept, WestBlocks);

	// 5. Repeatability: forced new analysis, then the reversed file order.
	auto Hashes = [&] { TArray<FString> R; for (const auto& T : M.Tiles) R.Add(T.TileId + T.ContentHash); return R; };
	const auto Expected = Hashes();
	for (auto& T : M.Tiles) T.InputHash.Reset();
	TestTrue(TEXT("Repeated analysis gives identical heights"), Service::Analyze(Q, World(), Always, Report) && Hashes() == Expected);
	const auto Ordered = Set.Files;
	Algo::Reverse(Set.Files);
	TestTrue(TEXT("Reversed order gives identical heights"), Service::Analyze(Q, World(), Always, Report) && Hashes() == Expected);
	for (const auto& T : M.Tiles)
		TestFalse(TEXT("No contradicting overlap reported"), FString::Join(T.Diagnostics, TEXT("\n")).Contains(TEXT("RAS-OVERLAP")));
	Set.Files = Ordered;
	if (!Service::Analyze(Q, World(), Always, Report)) { AddError(Report); return false; }
	for (const auto& T : M.Tiles)
		AddInfo(FString::Printf(TEXT("INFO tile %s: %d sources, %lld valid, %lld missing, %d blocks"), *T.TileId, T.Sources.Num(), T.ValidSamples, T.MissingSamples, T.Blocks.Num()));

	// 6. Resampled tiles against the raw cells.
	// Between the outermost cell centres of one file no other file contributes.
	auto Across = [&](FGeoVec2 U)
	{
		for (const FRasterGrid& G : Files)
		{
			const auto B = G.Bounds();
			if (U.X >= B.Min.X && U.X <= B.Max.X && U.Y >= B.Min.Y && U.Y <= B.Max.Y) return false; // bounds are cell centres
		}
		return true;
	};
	int64 Samples = 0, Invented = 0, NearEdge = 0, Lost = 0;
	double Worst = 0, WorstEdge = 0;
	for (int32 T = 0; T < M.Tiles.Num(); ++T)
	{
		FRasterGrid G;
		if (!M.Tiles[T].ValidSamples) continue;
		if (!Service::LoadTile(M, *F->Geo, T, Q.Options, G, Error)) { AddError(Error); return false; }
		for (size_t K = 0; K < G.Valid.size(); ++K)
		{
			double Ground = 0;
			const auto U = F->Utm(FVector2D(G.Origin.X + double(K % G.Width), G.Origin.Y + double(K / G.Width)), &Ground);
			const auto H = RawHeight(Files, U);
			if (!G.Valid[K]) { Lost += H.IsSet(); continue; }
			++Samples;
			if (!H) { ++Invented; continue; }
			const double D = FMath::Abs(G.Values[K] - (*H - Ground));
			Worst = FMath::Max(Worst, D);
			if (Across(U)) { ++NearEdge; WorstEdge = FMath::Max(WorstEdge, D); }
		}
	}
	TestTrue(TEXT("Many real samples"), Samples > 30000 && NearEdge > 100);
	TestEqual(TEXT("No height without source cells"), Invented, int64(0));
	TestEqual(TEXT("No gap where source cells exist"), Lost, int64(0));
	TestTrue(TEXT("Resampled heights within 5 mm of the raw cells"), Worst < .005 && WorstEdge < .005);
	AddInfo(FString::Printf(TEXT("INFO samples: %lld, max %.6f m; %lld interpolated across a file border, max %.6f m; %lld without source"), Samples, Worst, NearEdge, WorstEdge, Invented));
	if (!FApp::CanEverRender()) return true;

	// 7. Test track, placed by hand. Its actor transform is the RouteToWorld of the anchor.
	auto* Track = World()->SpawnActor<ARailwayTrackPreviewActor>();
	Track->SetActorLabel(TEXT("TechnicalTestTrack"));
	Track->SetIsSpatiallyLoaded(false);
	Track->SetActorTransform(*World()->GetSubsystem<URailwayGeoSubsystem>()->GetRouteToWorld(F->RouteId));
	Track->Source = ERailwayPreviewSource::Inline;
	Track->bDrawDebugGeometry = false;
	Track->Visual = TSoftObjectPtr<URailwayTrackVisualDefinition>(FSoftObjectPath(
		TEXT("/RailwaySDK/Examples/Track/Visuals/DA_SYNTH_TrackVisual_1000_Ballast_Wood.DA_SYNTH_TrackVisual_1000_Ballast_Wood")));
	auto& D = Track->Alignment;
	D.SegmentId = TEXT("TechnicalTest510");
	D.GaugeMeters = 1;
	D.StartPositionMeters = C + FVector2D(-75, -4);
	D.StartHeadingRadians = 0;
	D.HorizontalElements.Reset();
	auto Element = [&](ERailwayHorizontalElementType Type, double Length, double K0, double K1)
	{
		auto& E = D.HorizontalElements.AddDefaulted_GetRef();
		E.ElementId = FGuid(0x510, 0, 0, D.HorizontalElements.Num());
		E.Type = Type; E.LengthMeters = Length; E.StartCurvaturePerMeter = K0; E.EndCurvaturePerMeter = K1;
	};
	constexpr double K = 1. / 150;
	Element(ERailwayHorizontalElementType::Straight, 60, 0, 0);
	Element(ERailwayHorizontalElementType::Clothoid, 20, 0, K);
	Element(ERailwayHorizontalElementType::Arc, 40, K, K);
	Element(ERailwayHorizontalElementType::Clothoid, 20, K, 0);
	Element(ERailwayHorizontalElementType::Straight, 10, 0, 0);
	D.ProfilePoints.Reset();
	for (const FVector2D P : {FVector2D(0, TrackZ.X), FVector2D(150, TrackZ.Y)})
	{
		auto& V = D.ProfilePoints.AddDefaulted_GetRef();
		V.StationMeters = P.X; V.ElevationMeters = P.Y;
	}
	D.CantPoints.Reset();
	for (const double S : {0., 150.}) D.CantPoints.AddDefaulted_GetRef().StationMeters = S;
	auto Settle = [](ARailwayTrackPreviewActor* A)
	{
		const double Deadline = FPlatformTime::Seconds() + 30;
		while (FPlatformTime::Seconds() < Deadline && A->Render->GetState() != ERailwayRenderState::Error)
		{
			A->Tick(.2f);
			if (A->Render->GetState() == ERailwayRenderState::Ready && !A->Render->GetRunningJobCount()) return true;
			FPlatformProcess::Sleep(.005f);
		}
		return false;
	};
	Track->Regenerate();
	if (!TestTrue(TEXT("Track builds"), Settle(Track))) { AddError(Track->Status + Track->Render->GetLastError()); return false; }

	// Rendered cross-section on the straight, measured in the route frame of RailwayGeo.
	struct FSection { double Gauge = 1.e9, Top = -1.e9, Bottom = 1.e9, HalfWidth = 0; int32 Sleepers = 0, Fasteners = 0, Vertices = 0; };
	auto Measure = [&](ARailwayTrackPreviewActor* A)
	{
		using namespace Railway::Track;
		FSection R;
		const auto* Registry = World()->GetSubsystem<URailwayGeoSubsystem>();
		const auto Frame = A->Render->GetAlignment()->EvaluateTrackFrame(FStation(20)).Value;
		TInlineComponentArray<UStaticMeshComponent*> Parts(A);
		for (auto* Part : Parts)
		{
			if (const auto* Instances = Cast<UInstancedStaticMeshComponent>(Part))
			{
				(Instances->GetStaticMesh()->GetName().Contains(TEXT("Sleeper")) ? R.Sleepers : R.Fasteners) += Instances->GetInstanceCount();
				continue;
			}
			const auto& Positions = Part->GetStaticMesh()->GetRenderData()->LODResources[0].VertexBuffers.PositionVertexBuffer;
			for (uint32 V = 0; V < Positions.GetNumVertices(); ++V)
			{
				const auto P = *Registry->WorldCmToRoute(F->RouteId, Part->GetComponentTransform().TransformPosition(FVector(Positions.VertexPosition(V))));
				const double DX = P.X - Frame.Origin.X, DY = P.Y - Frame.Origin.Y, DZ = P.Z - Frame.Origin.Z;
				const double Along = DX * Frame.Basis.T.X + DY * Frame.Basis.T.Y + DZ * Frame.Basis.T.Z;
				const double Side = FMath::Abs(DX * Frame.Basis.R.X + DY * Frame.Basis.R.Y + DZ * Frame.Basis.R.Z);
				const double Up = DX * Frame.Basis.U.X + DY * Frame.Basis.U.Y + DZ * Frame.Basis.U.Z;
				if (Along < -19 || Along > 38) continue;
				++R.Vertices;
				R.Top = FMath::Max(R.Top, Up);
				R.Bottom = FMath::Min(R.Bottom, Up);
				R.HalfWidth = FMath::Max(R.HalfWidth, Side);
				if (Up > -.0145) R.Gauge = FMath::Min(R.Gauge, 2 * Side);
			}
		}
		return R;
	};
	const FSection Built = Measure(Track);
	AddInfo(FString::Printf(TEXT("INFO track: gauge %.5f m, rail top %.6f m, bed bottom %.3f m, half width %.3f m, %d sleepers, %d fasteners, %d vertices"),
		Built.Gauge, Built.Top, Built.Bottom, Built.HalfWidth, Built.Sleepers, Built.Fasteners, Built.Vertices));
	TestTrue(TEXT("1000 mm gauge in the rendered mesh"), FMath::Abs(Built.Gauge - 1) < .001);
	TestTrue(TEXT("Rail top on the alignment in the shared route frame"), FMath::Abs(Built.Top) < .001);
	TestTrue(TEXT("Sleepers, fasteners and bed exist"), Built.Sleepers > 100 && Built.Fasteners > 200 && Built.Bottom < -.2);

	// 8. Terrain below the bed, without and with the conformance layer.
	auto Trace = [&](FVector2D P) -> TOptional<double>
	{
		const auto* Registry = World()->GetSubsystem<URailwayGeoSubsystem>();
		TArray<FHitResult> Hits;
		World()->LineTraceMultiByObjectType(Hits, *Registry->RouteToWorldCm(F->RouteId, {P.X, P.Y, 500}), *Registry->RouteToWorldCm(F->RouteId, {P.X, P.Y, -500}),
			FCollisionObjectQueryParams(FCollisionObjectQueryParams::AllObjects));
		for (const auto& Hit : Hits) if (Cast<ALandscapeProxy>(Hit.GetActor())) return Registry->WorldCmToRoute(F->RouteId, Hit.ImpactPoint)->Z;
		return {};
	};
	auto Clearance = [&](const TCHAR* What, ARailwayTrackPreviewActor* A)
	{
		int32 Points = 0, Above = 0, NoTerrain = 0;
		double Highest = -1.e9, Lowest = 1.e9;
		for (double S = 0; S <= 150; S += 2.5)
		{
			const auto Frame = A->Render->GetAlignment()->EvaluateTrackFrame(Railway::Track::FStation(S)).Value;
			for (const double Side : {-1., -.5, 0., .5, 1.})
			{
				const double Y = Side * Built.HalfWidth;
				const auto Z = Trace(FVector2D(Frame.Origin.X + Y * Frame.Basis.R.X, Frame.Origin.Y + Y * Frame.Basis.R.Y));
				if (!Z) { ++NoTerrain; continue; }
				const double Gap = *Z - (Frame.Origin.Z + Built.Bottom);
				++Points;
				Above += Gap > 0;
				if (Gap > 0 && FCString::Strstr(What, TEXT("with conformance")) == What) AddInfo(FString::Printf(TEXT("INFO above the bed bottom: station %.1f m, side %.2f m, %.4f m"), S, Y, Gap));
				Highest = FMath::Max(Highest, Gap);
				Lowest = FMath::Min(Lowest, Gap);
			}
		}
		AddInfo(FString::Printf(TEXT("INFO %s: terrain relative to the bed bottom %.3f..%.3f m, %d of %d points above it, %d without terrain"), What, Lowest, Highest, Above, Points, NoTerrain));
		TestEqual(FString(What) + TEXT(": terrain below the whole test track"), NoTerrain, 0);
		return Above;
	};
	FRailwayLandscapeGenerator::LoadBlocks(World(), Blocks());
	const int32 AboveBefore = Clearance(TEXT("without conformance"), Track);
	const auto Before = Track->Alignment;
	const FString Footprint = F->DataDir / TEXT("footprint.json");
	{
		// The conformance ends with the polyline, so it reaches two cells beyond the track on both sides.
		FString Polyline;
		for (double S = -2; S <= 152; S += 2)
		{
			const auto Frame = Track->Render->GetAlignment()->EvaluateTrackFrame(Railway::Track::FStation(FMath::Clamp(S, 0., 150.))).Value;
			const double Over = S - FMath::Clamp(S, 0., 150.);
			Polyline += FString::Printf(TEXT("%s[%.6f,%.6f,%.6f]"), S > -2 ? TEXT(",") : TEXT(""), Frame.Origin.X + Over * Frame.Basis.T.X,
				Frame.Origin.Y + Over * Frame.Basis.T.Y, Frame.Origin.Z + Over * Frame.Basis.T.Z);
		}
		FFileHelper::SaveStringToFile(FString::Printf(TEXT("{\"format\":\"RailwayTrackbedFootprint\",\"version\":1,\"units\":\"m\",\"frame\":\"route\",\"polyline\":[%s],\"leftHalfWidth\":%.4f,\"rightHalfWidth\":%.4f,\"undersideOffset\":%.4f,\"sourceHash\":\"TechnicalTest510\"}"),
			*Polyline, Built.HalfWidth + 1, Built.HalfWidth + 1, -Built.Bottom), *Footprint);
	}
	Q.Options.TrackbedFootprint.FilePath = Footprint;
	if (!Run(TEXT("conformance"))) return false;
	FRailwayLandscapeGenerator::LoadBlocks(World(), Blocks());
	TestEqual(TEXT("No terrain above the bed bottom with conformance"), Clearance(TEXT("with conformance"), Track), 0);
	TestTrue(TEXT("Conformance had something to do"), AboveBefore > 0);
	const FSection Conformed = Measure(Track);
	TestTrue(TEXT("Terrain never changes the rendered track"), Conformed.Vertices == Built.Vertices && Conformed.Gauge == Built.Gauge && Conformed.Top == Built.Top
		&& Conformed.Bottom == Built.Bottom && Conformed.Sleepers == Built.Sleepers && Conformed.Fasteners == Built.Fasteners);
	TestTrue(TEXT("Terrain never changes the track"), Track->Alignment.ProfilePoints[0].ElevationMeters == Before.ProfilePoints[0].ElevationMeters
		&& Track->Alignment.ProfilePoints[1].ElevationMeters == Before.ProfilePoints[1].ElevationMeters && Track->Alignment.StartPositionMeters == Before.StartPositionMeters);

	// 9. Lights for the images and the runtime run, then save and reload.
	auto* Sun = World()->SpawnActor<ADirectionalLight>(FVector::ZeroVector, FRotator(-12, 75, 0));
	Sun->GetLightComponent()->SetMobility(EComponentMobility::Movable);
	Sun->GetLightComponent()->SetIntensity(3);
	Sun->SetIsSpatiallyLoaded(false);
	auto* Sky = World()->SpawnActor<ASkyLight>();
	Sky->GetLightComponent()->SetMobility(EComponentMobility::Movable);
	Sky->SetIsSpatiallyLoaded(false);
	const FTransform RouteToWorld = *World()->GetSubsystem<URailwayGeoSubsystem>()->GetRouteToWorld(F->RouteId);
	auto* Levels = GEditor->GetEditorSubsystem<ULevelEditorSubsystem>();
	const FString Map = F->Folder / TEXT("Map");
	if (!TestTrue(TEXT("Save and reload"), Levels->SaveCurrentLevel() && Levels->NewLevel(F->Folder / TEXT("Blank"), false) && Levels->LoadLevel(Map))) return false;
	for (TActorIterator<ARailwayRouteAnchor> It(World()); It; ++It) F->Anchor = *It;
	Q.Anchor = F->Anchor.Get();
	Track = nullptr;
	for (TActorIterator<ARailwayTrackPreviewActor> It(World()); It; ++It) Track = *It;
	if (!TestTrue(TEXT("Anchor and track after reload"), F->Anchor.IsValid() && Track)) return false;
	const auto* Registry = World()->GetSubsystem<URailwayGeoSubsystem>();
	TestTrue(TEXT("RouteToWorld unchanged"), Registry->GetRouteToWorld(F->RouteId)->Equals(RouteToWorld, 0) && Track->GetActorTransform().Equals(RouteToWorld, 1.e-6));
	if (TestTrue(TEXT("Track rebuilds after reload"), Settle(Track)))
	{
		const FSection Again = Measure(Track);
		TestTrue(TEXT("Same track after reload"), FMath::Abs(Again.Gauge - Built.Gauge) < 1.e-6 && FMath::Abs(Again.Top - Built.Top) < 1.e-6 && Again.Sleepers == Built.Sleepers && Again.Fasteners == Built.Fasteners);
	}

	// 10. Persisted Landscape against the raw cells: layer, collision, borders.
	const auto All = Blocks();
	FRailwayLandscapeGenerator::LoadBlocks(World(), All);
	TMap<FIntPoint, TArray<double>> Layers;
	int64 Vertices = 0;
	double LayerWorst = 0, LayerSum = 0, HalfStep = 0;
	int32 N = 0, Proxies = LoadedProxies(), Components = 0;
	for (ALandscape* L : All)
	{
		auto& Z = Layers.Add(Record(L)->BlockKey);
		if (!Writer.Read(*L, FRailwayLandscapeGenerator::GeneratedLayer, Z, Error)) { AddError(Error); return false; }
		N = Writer.Resolution(*L).X;
		Components += Record(L)->ComponentCount.X * Record(L)->ComponentCount.Y;
		HalfStep = Record(L)->ScaleZ / 256 / 100;
		TestTrue(TEXT("Scale 1:1"), L->GetActorScale3D().X == 100 && L->GetActorScale3D().Y == 100);
		for (int32 I = 0; I < Z.Num(); ++I)
		{
			double Ground = 0;
			const auto U = F->Utm(Record(L)->MinRouteMeters + FVector2D(I % N, I / N), &Ground);
			const auto H = RawHeight(Files, U);
			if (!H) { AddError(TEXT("Landscape vertex without source height")); return false; }
			// Heights are world centimetres; the anchor only yaws and translates.
			const double Delta = FMath::Abs((Z[I] - RouteToWorld.GetLocation().Z) / 100 - (*H - Ground));
			LayerWorst = FMath::Max(LayerWorst, Delta);
			LayerSum += Delta;
			++Vertices;
		}
	}
	TestTrue(TEXT("Generated layer within the encoding step and 1 mm resampling"), LayerWorst <= HalfStep + 1.e-6 + .001);
	AddInfo(FString::Printf(TEXT("INFO landscape: %d blocks, %d components, %d proxies, %lld vertices, generated layer mean %.5f m max %.5f m (half step %.5f m)"),
		All.Num(), Components, Proxies, Vertices, LayerSum / FMath::Max<int64>(1, Vertices), LayerWorst, HalfStep));
	int64 Compared = 0, Different = 0;
	for (const auto& Pair : Layers)
	for (const FIntPoint Step : {FIntPoint(1, 0), FIntPoint(0, 1)})
		if (const auto* Other = Layers.Find(Pair.Key + Step))
			for (int32 I = 0; I < N; ++I)
			{
				++Compared;
				Different += Step.X ? Pair.Value[I * N + N - 1] != (*Other)[I * N] : Pair.Value[(N - 1) * N + I] != (*Other)[I];
			}
	TestTrue(TEXT("Identical heights on real block borders"), Compared > 100 && Different == 0);
	AddInfo(FString::Printf(TEXT("INFO block borders: %lld vertices, %lld different"), Compared, Different));
	BorderNormals(*this, All);

	// Collision away from the track bed and the artist bump, on a 7 m raster plus points on the file borders.
	TArray<FVector2D> Probes;
	FBox2D Area(ForceInit);
	for (const ALandscape* L : All) Area += FRailwayLandscapeGenerator::BlockRouteBox(*L);
	for (double X = Area.Min.X + 1; X < Area.Max.X; X += 7) for (double Y = Area.Min.Y + 1; Y < Area.Max.Y; Y += 7) Probes.Add(FVector2D(X, Y));
	const int32 Regular = Probes.Num();
	// The files meet at whole UTM metres; the nearest route vertices lie within one cell.
	for (double T = -Reach; T <= Reach; T += 3) { Probes.Add(FVector2D(FMath::RoundToDouble(C.X + T), FMath::RoundToDouble(C.Y))); Probes.Add(FVector2D(FMath::RoundToDouble(C.X), FMath::RoundToDouble(C.Y + T))); }
	TArray<double> Traced;
	FString Csv = TEXT("route_x,route_y,utm_e,utm_n,ground,dgm_nhn,collision_nhn\n");
	auto Probe = [&](const TCHAR* What, bool bKeep)
	{
		int32 Hits = 0, Changed = 0, Edge = 0, Holes = 0;
		double Max = 0, Sum = 0;
		TArray<double> Now;
		for (int32 I = 0; I < Probes.Num(); ++I)
		{
			const FVector2D P = Probes[I];
			const auto Z = Trace(P);
			Now.Add(Z.Get(-1.e9));
			// Every probe inside a block needs collision; the outermost vertices are left out.
			auto Covered = [&](FVector2D Q) { return All.ContainsByPredicate([&](const ALandscape* L) { return FRailwayLandscapeGenerator::BlockRouteBox(*L).IsInsideOrOn(Q); }); };
			Holes += !Z && Covered(P + FVector2D(.5, .5)) && Covered(P + FVector2D(-.5, .5)) && Covered(P + FVector2D(.5, -.5)) && Covered(P + FVector2D(-.5, -.5));
			if (!Z || Bump.ExpandBy(1.5).IsInside(P)) continue;
			bool bTrack = false;
			for (double S = 0; S <= 150 && !bTrack; S += 2)
			{
				const auto O = Track->Render->GetAlignment()->EvaluatePosition(Railway::Track::FStation(S)).Value;
				bTrack = FVector2D::Distance(P, FVector2D(O.X, O.Y)) < Built.HalfWidth + 9;
			}
			double Ground = 0;
			const auto U = F->Utm(P, &Ground);
			const auto H = RawHeight(Files, U);
			if (bTrack || !H) continue;
			++Hits;
			Edge += I >= Regular;
			const double Delta = FMath::Abs(*Z - (*H - Ground));
			Max = FMath::Max(Max, Delta);
			Sum += Delta;
			if (bKeep) Csv += FString::Printf(TEXT("%.3f,%.3f,%.6f,%.6f,%.6f,%.6f,%.6f\n"), P.X, P.Y, U.X, U.Y, Ground, *H, *Z + Ground);
		}
		if (bKeep) Traced = Now;
		else for (int32 I = 0; I < Now.Num(); ++I)
		{
			if (FMath::Abs(Now[I] - Traced[I]) <= 1.e-4) continue;
			++Changed;
			if (Changed <= 12 || Changed % 10 == 0) AddInfo(FString::Printf(TEXT("INFO changed probe %.0f, %.0f: %.5f -> %.5f"), Probes[I].X, Probes[I].Y, Traced[I], Now[I]));
		}
		TestTrue(FString::Printf(TEXT("%s: collision within 1.5 cm (max %.4f m)"), What, Max), Hits > 200 && Edge > 10 && Max < .015);
		TestEqual(FString(What) + TEXT(": collision at every probe inside a block"), Holes, 0);
		if (!bKeep) TestEqual(FString(What) + TEXT(": same collision as before"), Changed, 0);
		AddInfo(FString::Printf(TEXT("INFO %s: %d collision probes (%d along file borders), mean %.5f m, max %.5f m"), What, Hits, Edge, Sum / FMath::Max(1, Hits), Max));
	};
	Probe(TEXT("After reload"), true);
	if (!Shots.IsEmpty()) FFileHelper::SaveStringToFile(Csv, *(Shots / TEXT("control_points.csv")));

	// 11. World Partition in the editor: external packages, unload, load.
	int32 External = 0;
	for (const ALandscape* L : All) External += L->IsPackageExternal();
	TestEqual(TEXT("External actor packages"), External, All.Num());
	if (!FRailwayLandscapeGenerator::SaveBlocks(World(), All, true, Error)) { AddError(Error); return false; }
	TestEqual(TEXT("All proxies unloaded"), LoadedProxies(), 0);
	TestFalse(TEXT("No terrain while unloaded"), Trace(C).IsSet());
	TestTrue(TEXT("Track and RouteToWorld stay without terrain"), IsValid(Track) && Track->Render->GetActiveChunkCount() > 0
		&& World()->GetSubsystem<URailwayGeoSubsystem>()->GetRouteToWorld(F->RouteId)->Equals(RouteToWorld, 0));
	FRailwayLandscapeGenerator::LoadBlocks(World(), All);
	TestEqual(TEXT("Every proxy is back after unload and load"), LoadedProxies(), Proxies);
	Probe(TEXT("After unload and load"), false);
	for (ALandscape* L : All) if (Record(L)->BlockKey == EditedKey) Writer.Read(*L, FRailwayLandscapeGenerator::ArtistLayer, ArtistAfter, Error);
	TestTrue(TEXT("Artist layer survives extension, conformance and reload"), ArtistAfter.Num() > 0 && ArtistAfter == Artist);
	const auto Memory = FPlatformMemory::GetStats();
	AddInfo(FString::Printf(TEXT("PERF process: %.0f MiB before generation, %.0f MiB now, peak %.0f MiB"), MemoryBefore / 1048576.0, Memory.UsedPhysical / 1048576.0, Memory.PeakUsedPhysical / 1048576.0));
	Service::Estimate(Q, World(), Cost, Report);
	AddInfo(FString::Printf(TEXT("INFO Map %s, junction route %.3f %.3f"), *Map, C.X, C.Y));
	if (!bShoot) return true;

	// 12. Images.
	Service::Draw(Q, World(), 600.f, Text);
	const auto Window = OpenRailwayCorridorWindow(&Q, Report);
	auto& LevelEditor = FModuleManager::GetModuleChecked<FLevelEditorModule>(TEXT("LevelEditor"));
	const TSharedPtr<SDockTab> Partition = LevelEditor.GetLevelEditorTabManager() ? LevelEditor.GetLevelEditorTabManager()->TryInvokeTab(FTabId(TEXT("WorldBrowserPartitionEditor"))) : nullptr;
	ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(6.f));
	const TWeakObjectPtr<ARailwayTrackPreviewActor> WeakTrack = Track;
	TArray<TWeakObjectPtr<ALandscape>> WeakBlocks;
	for (ALandscape* L : All) WeakBlocks.Add(L);
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, F, Window, Partition, Shots, C, WeakBlocks, WeakTrack]()
	{
		const auto Track = WeakTrack.Get();
		if (!TestTrue(TEXT("Track and anchor exist for the images"), Track && F->Anchor.IsValid())) return true;
		if (Window) { TestTrue(TEXT("Small corridor image"), ShootWidget(Window.ToSharedRef(), Shots / TEXT("plan_small.png"))); Window->RequestDestroyWindow(); }
		if (Partition) AddInfo(FString::Printf(TEXT("INFO World Partition image %d"), ShootWidget(Partition->GetContent(), Shots / TEXT("world_partition.png"))));
		FAssetCompilingManager::Get().FinishAllCompilation();
		const auto* Registry = World()->GetSubsystem<URailwayGeoSubsystem>();
		auto At = [&](double X, double Y, double Z) { return *Registry->RouteToWorldCm(F->RouteId, {X, Y, Z}); };
		auto* Camera = NewObject<USceneCaptureComponent2D>(GetTransientPackage());
		Camera->bCaptureEveryFrame = Camera->bCaptureOnMovement = false;
		Camera->CaptureSource = SCS_FinalColorLDR;
		Camera->ShowFlags.SetFog(false);
		Camera->PostProcessSettings.bOverride_AutoExposureMethod = true;
		Camera->PostProcessSettings.AutoExposureMethod = AEM_Manual;
		Camera->PostProcessSettings.bOverride_AutoExposureApplyPhysicalCameraExposure = true;
		Camera->PostProcessSettings.AutoExposureApplyPhysicalCameraExposure = false;
		Camera->PostProcessSettings.bOverride_AutoExposureBias = true;
		Camera->PostProcessSettings.AutoExposureBias = -1;
		auto* Target = NewObject<UTextureRenderTarget2D>(Camera);
		Target->ClearColor = FLinearColor(.25f, .4f, .6f);
		Target->InitCustomFormat(1600, 900, PF_B8G8R8A8, false);
		Target->UpdateResourceImmediate(true);
		Camera->TextureTarget = Target;
		Camera->RegisterComponentWithWorld(World());
		for (TActorIterator<ALandscapeProxy> It(World()); It; ++It)
			for (ULandscapeComponent* Component : It->LandscapeComponents)
				if (UTexture2D* Texture = Component ? Component->GetHeightmap(false) : nullptr) { Texture->SetForceMipLevelsToBeResident(60.f); Texture->WaitForStreaming(); }
		auto Shoot = [&](const TCHAR* Name, FVector Eye, FVector Focus, double Ortho = 0, float Fov = 60)
		{
			Camera->ProjectionType = Ortho > 0 ? ECameraProjectionMode::Orthographic : ECameraProjectionMode::Perspective;
			Camera->OrthoWidth = Ortho * 100;
			Camera->FOVAngle = Fov;
			Camera->SetWorldLocationAndRotation(Eye, (Focus - Eye).Rotation());
			for (int32 I = 0; I < 6; ++I) Camera->CaptureScene();
			TArray<FColor> Pixels;
			TestTrue(Name, Target->GameThread_GetRenderTargetResource()->ReadPixels(Pixels) && SavePng(Pixels, FIntPoint(1600, 900), Shots / Name));
		};
		FlushPersistentDebugLines(World());
		Shoot(TEXT("overview.png"), At(C.X - 190, C.Y - 130, 85), At(C.X, C.Y, -18));
		Shoot(TEXT("birds_eye.png"), At(C.X - .5, C.Y, 400), At(C.X, C.Y, -18), 420);
		auto Along = [&](double S, double Side, double Up)
		{
			const auto Frame = Track->Render->GetAlignment()->EvaluateTrackFrame(Railway::Track::FStation(S)).Value;
			return At(Frame.Origin.X + Side * Frame.Basis.R.X, Frame.Origin.Y + Side * Frame.Basis.R.Y, Frame.Origin.Z + Up);
		};
		Shoot(TEXT("track_overview.png"), Along(20, -22, 11), Along(75, 0, 0));
		Shoot(TEXT("track_close.png"), Along(30, 2.6, 1.7), Along(36, 0, -.1));
		Shoot(TEXT("cab_height.png"), Along(4, 0, 2.6), Along(45, 0, 1.2));
		// Block borders in yellow, source file borders in red.
		for (const auto& Weak : WeakBlocks)
		{
			const ALandscape* L = Weak.Get();
			if (!TestNotNull(TEXT("Block exists for the images"), L)) continue;
			const FBox2D B = FRailwayLandscapeGenerator::BlockRouteBox(*L);
			const FVector2D P[] = {B.Min, {B.Max.X, B.Min.Y}, B.Max, {B.Min.X, B.Max.Y}};
			for (int32 I = 0; I < 4; ++I)
				for (int32 S = 0; S < 60; ++S)
				{
					const FVector2D A = FMath::Lerp(P[I], P[(I + 1) % 4], S / 60.), E = FMath::Lerp(P[I], P[(I + 1) % 4], (S + 1) / 60.);
					FHitResult HA, HE;
					if (World()->LineTraceSingleByChannel(HA, At(A.X, A.Y, 300), At(A.X, A.Y, -300), ECC_Visibility) && World()->LineTraceSingleByChannel(HE, At(E.X, E.Y, 300), At(E.X, E.Y, -300), ECC_Visibility))
						DrawDebugLine(World(), HA.ImpactPoint + FVector(0, 0, 25), HE.ImpactPoint + FVector(0, 0, 25), FColor::Yellow, true, -1, 0, 25);
				}
		}
		// Grid north differs from the route axis by the meridian convergence (about 1.7 degrees here).
		const auto U0 = F->Utm(C), UX = F->Utm(C + FVector2D(100, 0));
		const double Turn = FMath::Atan2(UX.X - U0.X, UX.Y - U0.Y);
		for (const double Angle : {-Turn, UE_DOUBLE_HALF_PI - Turn})
		{
			const FVector2D Way(FMath::Cos(Angle), FMath::Sin(Angle));
			const FVector2D A = C - 128 * Way, E = C + 128 * Way;
			DrawDebugLine(World(), At(A.X, A.Y, -5), At(E.X, E.Y, -5), FColor::Red, true, -1, 0, 60);
		}
		World()->SendAllEndOfFrameUpdates();
		Shoot(TEXT("borders.png"), At(C.X - .5, C.Y, 400), At(C.X, C.Y, -18), 420);
		Camera->ShowFlags.SetWireframe(true);
		Shoot(TEXT("borders_wire.png"), At(C.X - 60, C.Y - 40, 25), At(C.X, C.Y, -18));
		Camera->DestroyComponent();
		return true;
	}));
	return true;
}
#endif
