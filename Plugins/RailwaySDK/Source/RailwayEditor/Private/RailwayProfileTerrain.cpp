#include "RailwayProfileTerrain.h"
#include "Misc/ScopeExit.h"
#include "GeoTerrainCorridor.h"
#include "RailwayDefinitions.h"
#include "RailwayTerrainCorridor.h"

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
	const FString NewSource = Route.ToString() + TEXT("|") + InManifest->OriginGroupHash + InManifest->PlanHash + InManifest->SourcesHash;
	if (InManifest == Manifest.Get() && InGeo == Geo.Get() && NewSource == Source && InSide == Side && IsSamePlan(Desc, Plan)) return;
	if (NewSource != Source) Grids.Reset();
	Manifest = InManifest;
	Geo = InGeo;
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

bool FRailwayProfileTerrain::Step()
{
	const double Began = FPlatformTime::Seconds();
	ON_SCOPE_EXIT { LongestStep = FMath::Max(LongestStep, FPlatformTime::Seconds() - Began); };
	const auto* M = Manifest.Get();
	const auto* G = Geo.Get();
	if (!IsBusy() || !M || !G) return false;
	const auto& Job = Jobs[Next++];
	if (!Job.Points.ContainsByPredicate([this](int32 P) { return !FMath::IsFinite(Value(Heights[P / 3], P % 3)); })) return IsBusy();
	if (!M->Tiles.IsValidIndex(Job.Tile)) return IsBusy();
	const FString& Hash = M->Tiles[Job.Tile].InputHash;
	TSharedPtr<Railway::Geo::FRasterGrid> Grid;
	if (const int32 K = Grids.IndexOfByPredicate([&](const FKept& X) { return X.Hash == Hash; }); K != INDEX_NONE)
	{
		FKept Kept = Grids[K];
		Grids.RemoveAt(K);
		Grid = Kept.Grid;
		Grids.Add(MoveTemp(Kept));
	}
	else
	{
		Grid = MakeShared<Railway::Geo::FRasterGrid>();
		FString Why;
		if (!FRailwayTerrainCorridorService::LoadTile(*M, *G, Job.Tile, {}, *Grid, Why))
		{
			Error = Why; // stays a gap
			++Version;
			return IsBusy();
		}
		if (Grids.Num() >= KeptGrids) Grids.RemoveAt(0);
		Grids.Add({Hash, Grid});
	}
	for (const int32 P : Job.Points)
	{
		double& Height = Value(Heights[P / 3], P % 3);
		if (FMath::IsFinite(Height)) continue;
		const auto Read = Grid->Sample(Places[P].X, Places[P].Y);
		if (Read.IsOk()) Height = Read.Value();
	}
	++Version;
	return IsBusy();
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
