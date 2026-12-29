#include "RailwayProfileTerrain.h"
#include "Async/Async.h"
#include "Misc/ScopeExit.h"
#include "GeoTerrainCorridor.h"
#include "RailwayDefinitions.h"
#include "RailwayTerrainCorridor.h"
#include "Async/TaskGraphInterfaces.h"
#include "GeoDataSettings.h"
#include "HAL/FileManager.h"
#include <atomic>

using namespace Railway::Track;

namespace
{
constexpr int32 KeptGrids = 6; // about 9 MiB each
constexpr double MostSamples = 20000;

bool IsSamePlan(const FTrackAlignmentDesc& A, const FTrackAlignmentDesc& B)
{
	return A.StartPosition.X == B.StartPosition.X && A.StartPosition.Y == B.StartPosition.Y && A.StartHeading == B.StartHeading && A.Horizontal.size() == B.Horizontal.size()
		&& std::equal(A.Horizontal.begin(), A.Horizontal.end(), B.Horizontal.begin(), [](const auto& X, const auto& Y) { return X.Length == Y.Length && X.StartCurvature == Y.StartCurvature && X.EndCurvature == Y.EndCurvature; });
}
/** Content alone is not enough: two flat tiles at one height have the same content in different places. */
FString KeyOf(const FRailwayCorridorTile& Tile) { return Tile.InputHash + TEXT("|") + Tile.ContentHash; }
/** Changes with every new analysis, also if it is written into the same asset. */
uint32 StateOf(const URailwayTerrainCorridorAsset& M)
{
	uint32 State = M.Tiles.Num();
	for (const auto& Tile : M.Tiles) State = HashCombineFast(State, HashCombineFast(GetTypeHash(Tile.InputHash), GetTypeHash(Tile.ContentHash)));
	return State;
}
/** Folders of the sources and the state of the files in them: after an error the user corrects one or the other. */
FString FoldersOf(const URailwayTerrainCorridorAsset& M)
{
	TArray<FName> Names;
	FString All;
	for (const auto& File : M.Files)
		if (!Names.Contains(FName(File.DataRoot)))
		{
			Names.Add(FName(File.DataRoot));
			All += URailwayGeoDataSettings::ResolveDataRoot(File.DataRoot) + TEXT("|");
		}
	for (const auto& File : M.Files)
	{
		const auto State = IFileManager::Get().GetStatData(*(URailwayGeoDataSettings::ResolveDataRoot(File.DataRoot) / File.Entry.RelativePath));
		All += FString::Printf(TEXT("%lld %lld|"), State.FileSize, State.ModificationTime.GetTicks());
	}
	return All;
}
std::atomic<int32> TilesInWork = 0;
double& Value(FRailwayProfileTerrain::FSample& S, int32 Which) { return Which == 0 ? S.Centre : Which == 1 ? S.Left : S.Right; }
}

void FRailwayProfileTerrain::Reset()
{
	Manifest.Reset();
	Geo.Reset();
	Source.Reset();
	Plan = {};
	Heights.Reset();
	Places.Reset();
	Jobs.Reset();
	Grids.Reset();
	Reader.Reset(); // a tile that is still being read keeps its own reference
	Loading = {};
	Error.Reset();
	Side = -1;
	Next = 0;
	++Version;
}

void FRailwayProfileTerrain::Follow(FName Route, const URailwayTerrainCorridorAsset* InManifest, const URailwayGeoDefinition* InGeo, const FTrackAlignmentDesc& Desc, const std::shared_ptr<const FTrackAlignment>& Track, double InSide)
{
	if (!InManifest || !InGeo || !Track)
	{
		if (Side >= 0) Reset();
		return;
	}
	const FString NewSource = Route.ToString() + TEXT("|") + InManifest->OriginGroupHash + InManifest->PlanHash + InManifest->SourcesHash + TEXT("|") + InGeo->ComputeOriginGroupHash() + FString::Printf(TEXT("|%u"), StateOf(*InManifest));
	// After an error the folders are compared too, because the user may have corrected them in the settings.
	const bool bCorrected = !Error.IsEmpty() && InManifest == Manifest.Get() && FoldersOf(*InManifest) != Folders;
	if (!bCorrected && InManifest == Manifest.Get() && InGeo == Geo.Get() && NewSource == Source && InSide == Side && IsSamePlan(Desc, Plan)) return;
	if (NewSource != Source || bCorrected)
	{
		Grids.Reset();
		Reader.Reset();
		Loading = {};
	}
	Manifest = InManifest;
	Geo = InGeo;
	Folders = FoldersOf(*InManifest);
	Source = NewSource;
	Side = InSide;
	Plan = Desc;
	Heights.Reset();
	Places.Reset();
	Jobs.Reset();
	Error.Reset();
	Next = 0;
	++Version;
	if (!FRailwayTerrainCorridorService::IsCurrent(*InManifest, *InGeo))
	{
		Error = TEXT("The elevation data were changed or not checked yet. Check them in the terrain panel.");
		return;
	}
	const double L = Track->GetHorizontalLength();
	const int32 N = FMath::Max(2, FMath::CeilToInt32(L / FMath::Max(1., L / MostSamples)) + 1);
	StepLength = L / (N - 1);
	const int32 Lines = Side > 0 ? 3 : 1;
	Places.Init(FVector2D(NAN), N * 3);
	Heights.SetNum(N);
	for (int32 I = 0; I < N; ++I)
	{
		const double S = I == N - 1 ? L : I * StepLength;
		Heights[I].Station = S;
		const auto F = Track->EvaluateTrackFrame(FStation(S)).Value;
		const FVector2D P(F.ReferencePoint.X, F.ReferencePoint.Y), R = FVector2D(-std::sin(F.Heading), std::cos(F.Heading)) * Side;
		Places[I * 3] = P;
		if (Lines < 2) continue;
		Places[I * 3 + 1] = P - R;
		Places[I * 3 + 2] = P + R;
	}
	// Fine tiles first; a coarser one only fills what is left.
	TArray<int32> Order;
	for (int32 T = 0; T < InManifest->Tiles.Num(); ++T)
		if (const auto& Tile = InManifest->Tiles[T]; !Tile.InputHash.IsEmpty() && Tile.ValidSamples > 0 && Tile.CellSizeMeters > 0) Order.Add(T);
	Order.StableSort([&](int32 A, int32 B) { return InManifest->Tiles[A].CellSizeMeters < InManifest->Tiles[B].CellSizeMeters; });
	// Runs of samples with their bounds, so that a long track is not compared point by point with every tile.
	constexpr int32 Run = 192;
	TArray<FBox2D> Boxes;
	for (int32 I = 0; I < Places.Num(); I += Run)
	{
		FBox2D Box(ForceInit);
		for (int32 J = I; J < FMath::Min(I + Run, Places.Num()); ++J) if (!Places[J].ContainsNaN()) Box += Places[J];
		Boxes.Add(Box);
	}
	for (const int32 T : Order)
	{
		const auto& Tile = InManifest->Tiles[T];
		const FBox2D Area(Tile.MinRouteMeters, Tile.MinRouteMeters + FVector2D((Tile.Samples - 1) * Tile.CellSizeMeters));
		FJob Job{T};
		for (int32 B = 0; B < Boxes.Num(); ++B)
			if (Boxes[B].bIsValid && Boxes[B].Intersect(Area))
				for (int32 J = B * Run; J < FMath::Min((B + 1) * Run, Places.Num()); ++J)
					if (!Places[J].ContainsNaN() && Area.IsInsideOrOn(Places[J])) Job.Points.Add(J);
		if (!Job.Points.IsEmpty()) Jobs.Add(MoveTemp(Job));
	}
}

void FRailwayProfileTerrain::WaitForAll()
{
	while (TilesInWork.load() > 0) FPlatformProcess::Sleep(0.002f);
	// The copies of the objects that the last tiles used are released there.
	if (IsInGameThread() && FTaskGraphInterface::IsRunning()) FTaskGraphInterface::Get().ProcessThreadUntilIdle(ENamedThreads::GameThread);
}

void FRailwayProfileTerrain::Start(int32 Tile, const FString& Hash)
{
	++TilesInWork;
	Loading = Async(EAsyncExecution::ThreadPool, [Reader = Reader, Tile, Hash]() mutable
	{
		FLoaded Out{Hash, {}, MakeShared<Railway::Geo::FRasterGrid>()};
		if (!Reader->Load(Tile, {}, *Out.Grid, Out.Error))
		{
			Out.Grid.Reset();
			if (Out.Error.IsEmpty()) Out.Error = TEXT("An elevation tile could not be read. Check the elevation data in the terrain panel.");
		}
		// The copies of the objects are released on the game thread, also if the panel is closed already.
		AsyncTask(ENamedThreads::GameThread, [Last = MoveTemp(Reader)] {});
		--TilesInWork;
		return Out;
	}).Share();
}

void FRailwayProfileTerrain::Fill(const FJob& Job, const Railway::Geo::FRasterGrid& Grid)
{
	for (const int32 P : Job.Points)
	{
		double& Height = Value(Heights[P / 3], P % 3);
		if (FMath::IsFinite(Height)) continue;
		const auto Read = Grid.Sample(Places[P].X, Places[P].Y);
		if (Read.IsOk()) Height = Read.Value();
	}
	++Version;
}

bool FRailwayProfileTerrain::Step()
{
	const double Began = FPlatformTime::Seconds();
	ON_SCOPE_EXIT { LongestStep = FMath::Max(LongestStep, FPlatformTime::Seconds() - Began); };
	const auto* M = Manifest.Get();
	const auto* G = Geo.Get();
	if (!IsBusy() || !M || !G) return false;
	FString Failed, FailedHash;
	if (Loading.IsValid())
	{
		if (!Loading.IsReady()) return true;
		const FLoaded Done = Loading.Get();
		Loading = {};
		if (Done.Grid)
		{
			// Also useful if the plan changed since: tiles are found by their content.
			if (Grids.Num() >= KeptGrids) Grids.RemoveAt(0);
			Grids.Add({Done.Hash, Done.Grid});
		}
		else Failed = Done.Error, FailedHash = Done.Hash;
	}
	while (IsBusy())
	{
		const auto& Job = Jobs[Next];
		if (!M->Tiles.IsValidIndex(Job.Tile) || !Job.Points.ContainsByPredicate([this](int32 P) { return !FMath::IsFinite(Value(Heights[P / 3], P % 3)); }))
		{
			++Next;
			continue;
		}
		// The present state of the tile. A result for another one is never used here.
		const FString Hash = KeyOf(M->Tiles[Job.Tile]);
		if (const int32 K = Grids.IndexOfByPredicate([&](const FKept& X) { return X.Hash == Hash; }); K != INDEX_NONE)
		{
			FKept Kept = Grids[K];
			Grids.RemoveAt(K);
			Grids.Add(Kept);
			Fill(Job, *Kept.Grid);
			++Next;
			return IsBusy(); // one tile per frame
		}
		if (!Failed.IsEmpty() && FailedHash == Hash)
		{
			Error = Failed; // stays a gap
			Failed.Reset();
			++Version;
			++Next;
			continue;
		}
		// The copy is made again if the data were analysed again since.
		if (!Reader || !Reader->Has(Job.Tile, M->Tiles[Job.Tile].ContentHash)) Reader = FRailwayTileReader::Make(*M, *G, Error);
		if (!Reader)
		{
			Next = Jobs.Num();
			++Version;
			return false;
		}
		Start(Job.Tile, Hash);
		return true;
	}
	return false;
}

TOptional<double> FRailwayProfileTerrain::At(double Station) const
{
	if (Heights.Num() < 2 || !(Station >= 0) || Station > Heights.Last().Station) return {};
	const int32 I = FMath::Clamp(FMath::FloorToInt32(Station / StepLength), 0, Heights.Num() - 2);
	const double T = FMath::Clamp((Station - Heights[I].Station) / (Heights[I + 1].Station - Heights[I].Station), 0., 1.);
	const double H = T <= 0 ? Heights[I].Centre : T >= 1 ? Heights[I + 1].Centre : FMath::Lerp(Heights[I].Centre, Heights[I + 1].Centre, T);
	return FMath::IsFinite(H) ? H : TOptional<double>();
}

double FRailwayProfileTerrain::Missing() const
{
	double Sum = 0;
	for (int32 I = 0; I + 1 < Heights.Num(); ++I)
		if (!FMath::IsFinite(Heights[I].Centre) || !FMath::IsFinite(Heights[I + 1].Centre)) Sum += Heights[I + 1].Station - Heights[I].Station;
	return Sum;
}
