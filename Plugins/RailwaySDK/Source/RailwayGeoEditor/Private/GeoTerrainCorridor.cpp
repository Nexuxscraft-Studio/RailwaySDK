#include "GeoTerrainCorridor.h"
#include "GeoDataSettings.h"
#include "GeoDataRoots.h"
#include "GeoRasterOps.h"
#include "GeoVectorImport.h"
#include "GeoUnreal/RailwayGeoSubsystem.h"
#include "GeoUnreal/RailwayGeoTerrainBlockComponent.h"
#include "GeoUnreal/RailwayRouteAnchor.h"
#include "ImportCore/CorridorTiles.h"
#include "RailwayDefinitions.h"
#include "UObject/StrongObjectPtr.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Async/ParallelFor.h"
#include "Async/TaskGraphInterfaces.h"
#include "DrawDebugHelpers.h"
#include "Editor.h"
#include "Engine/World.h"
#include "FileHelpers.h"
#include "HAL/FileManager.h"
#include "GeoVectorImportService.h"
#include "Landscape.h"
#include "Misc/Compression.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "WorldPartition/WorldPartition.h"
#include "RenderingThread.h"
#include "RenderTargetPool.h"
#include "RenderGraphBuilder.h"
#include "WorldPartition/RuntimeHashSet/RuntimePartitionLHGrid.h"
#include "WorldPartition/RuntimeHashSet/WorldPartitionRuntimeHashSet.h"

namespace RailwayCorridor
{
using namespace Railway::Geo;

constexpr int32 PlanLevel = 0;            // GEO-D22 L0; coarser levels need an owner decision
constexpr int32 MaxTiles = 20000;
constexpr int64 BytesPerSample = 9;       // decoded double plus validity byte
constexpr uint64 PeakBytesPerVertex = 312; // GEO-PB-07 measurement, see LandscapePlan.cpp
inline const TCHAR* DuplicateFile = TEXT("Same content as an earlier file; ignored");
constexpr double SecondsPerTile = 2.0;    // reference machine, BUILD005_08_VALIDATION

static FString Digest(const FString& Text)
{
	FTCHARToUTF8 Bytes(*Text);
	return Sha256OfBytes({reinterpret_cast<const uint8*>(Bytes.Get()), Bytes.Length()});
}

template <class T> static FString Export(const T& Value)
{
	FString Text;
	T::StaticStruct()->ExportText(Text, &Value, nullptr, nullptr, PPF_None, nullptr);
	return Text;
}

struct FContext
{
	ARailwayRouteAnchor* Anchor = nullptr;
	const URailwayRouteDefinition* Route = nullptr;
	const URailwayGeoDefinition* Geo = nullptr;
	URailwayTerrainCorridorAsset* Manifest = nullptr;
	FString OriginHash;
};

static bool CheckManifest(const URailwayTerrainCorridorAsset& M, FName RouteId, FString& Error)
{
	const bool bVersion = M.FormatVersion == URailwayTerrainCorridorAsset::CurrentFormatVersion;
	if (bVersion && (M.RouteDefinitionId.IsNone() || M.RouteDefinitionId == RouteId)) return true;
	Error = bVersion ? TEXT("This manifest belongs to another route.") : TEXT("Unsupported corridor manifest version.");
	return false;
}

static bool Resolve(const FRailwayCorridorRequest& Q, UWorld* World, FContext& C, FString& Error)
{
	auto Fail = [&](const TCHAR* Why) { Error = Why; return false; };
	if (!World || World->WorldType != EWorldType::Editor) return Fail(TEXT("Open the target level in the editor (no PIE or preview worlds)."));
	C.Anchor = Q.Anchor.Get();
	if (!C.Anchor || C.Anchor->GetWorld() != World) return Fail(TEXT("Select a RailwayRouteAnchor of the current level."));
	C.Route = C.Anchor->Route.LoadSynchronous();
	C.Geo = C.Route ? C.Route->Geo.LoadSynchronous() : nullptr;
	if (!C.Geo) return Fail(TEXT("The anchor has no route with a GeoDefinition."));
	C.Manifest = Q.Manifest.LoadSynchronous();
	if (!C.Manifest) return Fail(TEXT("Create or select a corridor manifest."));
	if (!CheckManifest(*C.Manifest, C.Route->DefinitionId, Error)) return false;
	C.OriginHash = C.Geo->ComputeOriginGroupHash();
	return true;
}

static FString PlanHash(const URailwayTerrainCorridorAsset& M, const FString& OriginHash)
{
	FString Text = FString::Printf(TEXT("RailwayCorridorPlan v1|%s|%d|%.17g|"), *OriginHash, PlanLevel, M.Corridor.HalfWidthMeters);
	TArray<FString> Ids = M.Corridor.FeatureIds;
	Ids.Sort();
	Text += FString::Join(Ids, TEXT("|"));
#if WITH_EDITORONLY_DATA
	if (const auto* Reference = M.Corridor.Reference.LoadSynchronous())
	{
		Text += TEXT("|") + Reference->SettingsHash + Reference->VectorData.OriginGroupHash;
		for (const auto& File : Reference->Files) Text += File.Sha256;
	}
#endif
	return Digest(Text);
}

/** Order, files, CRS, reader options and provenance of all source sets. */
static FString SourcesHash(const URailwayTerrainCorridorAsset& M)
{
	FString Text = TEXT("RailwayTerrainSources v1");
	for (const auto& Set : M.SourceSets) Text += TEXT("|") + Export(Set);
	return Digest(Text);
}

static FRailwayRasterSettings RasterSettings(const FRailwayTerrainSourceSet& Set)
{
	FRailwayRasterSettings S;
	S.XYZColumns = Set.XYZColumns;
	S.bAcceptWgs84Etrs89Approximation = Set.bAcceptWgs84Etrs89Approximation;
	S.GeoidGridDataRoot = Set.GeoidGridDataRoot;
	S.GeoidGridRelativePath = Set.GeoidGridRelativePath;
	S.GeoidGridSha256 = Set.GeoidGridSha256;
	return S;
}

static FString OptionsHash(const FRailwayTerrainSourceSet& Set)
{
	return Digest(FString::Printf(TEXT("RailwayTerrainSource v1|%s|%s|%s|%d|%s"), *Export(Set.HorizontalCrs), *Export(Set.VerticalCrs),
		*Set.XYZColumns.ToString(), Set.bAcceptWgs84Etrs89Approximation ? 1 : 0, *Set.GeoidGridSha256));
}

/** Files with equal keys may complete each other's interpolation stencils. */
static FString OperationKey(const URailwayTerrainCorridorAsset& M, const FRailwayTerrainSourceFile& F)
{
	const auto& Set = M.SourceSets[F.SourceSet];
	return FString::Printf(TEXT("%s|%s|%d|%d|%s"), *F.HorizontalCrs.Code, *F.VerticalCrs.Code, int32(F.VerticalCrs.HeightKind),
		Set.bAcceptWgs84Etrs89Approximation ? 1 : 0, *Set.GeoidGridSha256);
}

static int32 WorkerCount(const FRailwayCorridorLandscapeOptions& O)
{
	const int32 Available = FMath::Max(1, FTaskGraphInterface::Get().GetNumWorkerThreads() + 1);
	return FMath::Clamp(O.Workers > 0 ? O.Workers : FMath::Min(Available, 16), 1, 64);
}

/** Licence, provenance and CRS rules of the 005.5 import, applied to one source set. */
static bool ValidateSet(const URailwayTerrainCorridorAsset& M, int32 SetIndex, FString& Error)
{
#if WITH_EDITORONLY_DATA
	const auto& Set = M.SourceSets[SetIndex];
	auto* Candidate = NewObject<URailwayGeoSourceDefinition>(GetTransientPackage(), NAME_None, RF_Transient);
	Candidate->DefinitionId = TEXT("CorridorSourceSet");
	Candidate->DisplayName = FText::FromString(TEXT("Corridor source set"));
	Candidate->DataRoot = Set.DataRoot;
	Candidate->Provenance = Set.Provenance;
	Candidate->Settings.InitializeAs<FRailwayRasterSettings>(RasterSettings(Set));
	for (const auto& File : M.Files)
	{
		if (File.SourceSet != SetIndex || !File.Error.IsEmpty()) continue;
		Candidate->Files.Add(File.Entry);
		Candidate->HorizontalCrs = File.HorizontalCrs;
		Candidate->VerticalCrs = File.VerticalCrs;
	}
	if (Candidate->Files.IsEmpty()) return true; // contributes nothing
	TArray<FText> Errors;
	if (Candidate->Validate(Errors)) return true;
	Error = FString::Printf(TEXT("Source set %d (%s): %s"), SetIndex + 1, *Set.DataRoot.ToString(),
		*FText::Join(FText::FromString(TEXT(" ")), Errors).ToString());
#endif
	return false;
}

static FString CacheFile(const URailwayTerrainCorridorAsset& M, const FString& InputHash)
{
	return FRailwayTerrainCorridorService::CacheFolder(M.RouteDefinitionId) / InputHash + TEXT(".tile");
}

static FString HashGrid(const FRasterGrid& G)
{
	TArray<uint8> Bytes;
	const int64 N = int64(G.Values.size());
	Bytes.SetNumUninitialized(N * BytesPerSample);
	FMemory::Memcpy(Bytes.GetData(), G.Values.data(), N * 8);
	FMemory::Memcpy(Bytes.GetData() + N * 8, G.Valid.data(), N);
	return Sha256OfBytes(Bytes);
}

struct FCacheHeader { uint32 Magic = 0x31545752, Width = 0, Height = 0, Compressed = 0; };

static bool WriteCache(const FString& Path, const FRasterGrid& G)
{
	const int64 N = int64(G.Values.size());
	TArray<uint8> Raw, Out;
	Raw.SetNumUninitialized(N * BytesPerSample);
	FMemory::Memcpy(Raw.GetData(), G.Values.data(), N * 8);
	FMemory::Memcpy(Raw.GetData() + N * 8, G.Valid.data(), N);
	int32 Size = FCompression::CompressMemoryBound(NAME_Oodle, Raw.Num());
	Out.SetNumUninitialized(sizeof(FCacheHeader) + Size);
	if (!FCompression::CompressMemory(NAME_Oodle, Out.GetData() + sizeof(FCacheHeader), Size, Raw.GetData(), Raw.Num())) return false;
	FCacheHeader Header;
	Header.Width = G.Width; Header.Height = G.Height; Header.Compressed = Size;
	FMemory::Memcpy(Out.GetData(), &Header, sizeof Header);
	Out.SetNum(sizeof(FCacheHeader) + Size, EAllowShrinking::No);
	const FString Temp = Path + TEXT(".") + FGuid::NewGuid().ToString() + TEXT(".tmp"); // two threads may write the same tile
	auto& Files = IFileManager::Get();
	bool bDone = FFileHelper::SaveArrayToFile(Out, *Temp);
	if (bDone && !Files.Move(*Path, *Temp, true, true, false, true)) // first without waiting and without a message
		// The name is the hash of everything the tile is made of. If another thread was faster, its file is as good; reading checks the content.
		bDone = Files.FileExists(*Path) || Files.Move(*Path, *Temp, true, true);
	Files.Delete(*Temp, false, true, true);
	return bDone;
}

static void PrepareGrid(const FRailwayCorridorTile& Tile, FRasterGrid& G)
{
	G = FRasterGrid();
	G.Width = G.Height = Tile.Samples;
	G.Origin = {Tile.MinRouteMeters.X, Tile.MinRouteMeters.Y};
	G.Column = {Tile.CellSizeMeters, 0};
	G.Row = {0, Tile.CellSizeMeters};
}

static bool ReadCache(const FString& Path, const FRailwayCorridorTile& Tile, FRasterGrid& Out)
{
	TArray<uint8> Bytes, Raw;
	if (!IFileManager::Get().FileExists(*Path) || !FFileHelper::LoadFileToArray(Bytes, *Path) || Bytes.Num() < int32(sizeof(FCacheHeader))) return false;
	FCacheHeader Header;
	FMemory::Memcpy(&Header, Bytes.GetData(), sizeof Header);
	const int64 N = int64(Tile.Samples) * Tile.Samples;
	if (Header.Magic != FCacheHeader().Magic || Header.Width != uint32(Tile.Samples) || Header.Height != uint32(Tile.Samples)
		|| int64(Header.Compressed) + int64(sizeof Header) != Bytes.Num()) return false;
	Raw.SetNumUninitialized(N * BytesPerSample);
	if (!FCompression::UncompressMemory(NAME_Oodle, Raw.GetData(), Raw.Num(), Bytes.GetData() + sizeof Header, Header.Compressed)) return false;
	PrepareGrid(Tile, Out);
	Out.Values.resize(N);
	Out.Valid.resize(N);
	FMemory::Memcpy(Out.Values.data(), Raw.GetData(), N * 8);
	FMemory::Memcpy(Out.Valid.data(), Raw.GetData() + N * 8, N);
	return HashGrid(Out) == Tile.ContentHash; // never trust a damaged or foreign cache file
}

/** Folders from the settings of the editor, looked up before the work goes to another thread. */
struct FFixedPaths
{
	TMap<FName, FString> Roots;
	TArray<FString> Geoids; // one for each source set
};

static FString GeoidPath(const FRailwayTerrainSourceSet& Set)
{
	FRailwayVectorSettings Geoid;
	Geoid.GeoidGridDataRoot = Set.GeoidGridDataRoot;
	Geoid.GeoidGridRelativePath = Set.GeoidGridRelativePath;
	return FGeoVectorImportService::ResolveGeoidGrid(Geoid);
}

/** Decodes, caches and resamples the sources of one tile at a time. */
class FEvaluator
{
public:
	FEvaluator(const URailwayTerrainCorridorAsset& InManifest, const URailwayGeoDefinition& InGeo, const FRailwayCorridorLandscapeOptions& O, const FFixedPaths* InPaths = nullptr)
		: M(InManifest), Geo(InGeo), Paths(InPaths), Workers(WorkerCount(O)), Budget(int64(O.SourceBudgetMiB) << 20)
	{
		Operations.SetNum(Workers);
		for (int32 K = 0; K < M.Files.Num(); ++K)
			if (M.Files[K].Error.IsEmpty()) ByHash.Add(M.Files[K].Entry.Sha256, K);
	}

	int64 PeakBytes = 0;
	int32 Decoded = 0;

	bool Evaluate(const FRailwayCorridorTile& Tile, FRasterGrid& Out, TArray<FString>& Diagnostics, FString& Error)
	{
		PrepareGrid(Tile, Out);
		const size_t N = size_t(Out.Width) * Out.Height;
		Out.Values.assign(N, 0.0);
		Out.Valid.assign(N, 0);
		TArray<int32> Files;
		for (const FString& Sha : Tile.Sources)
		{
			const int32* Index = ByHash.Find(Sha);
			if (!Index) { Error = TEXT("An assigned elevation file is no longer part of the source sets."); return false; }
			Files.Add(*Index);
		}
		if (Files.IsEmpty()) return true;
		if (!Acquire(Files, Error)) return false;
		// Consecutive files of one CRS form a mosaic; the stored order stays the overlap priority.
		std::vector<FRasterGrid> Grids;
		TArray<FString> Keys;
		for (const int32 File : Files)
		{
			Grids.push_back(std::move(Cache[File].Grid));
			Keys.Add(OperationKey(M, M.Files[File]));
		}
		const bool bOk = Combine(Tile, Files, Grids, Keys, Out, Diagnostics, Error);
		for (int32 K = 0; K < Files.Num(); ++K) Cache[Files[K]].Grid = std::move(Grids[size_t(K)]);
		return bOk;
	}

private:
	struct FCached { FRasterGrid Grid; int64 Bytes = 0; uint64 LastUse = 0; };

	const URailwayTerrainCorridorAsset& M;
	const URailwayGeoDefinition& Geo;
	const FFixedPaths* const Paths;
	const int32 Workers;
	const int64 Budget;
	TMap<FString, int32> ByHash;
	TMap<int32, FCached> Cache;
	int64 CachedBytes = 0;
	uint64 Clock = 0;
	TArray<TMap<FString, TUniquePtr<RailwayRaster::FOperations>>> Operations; // [worker][key]

	bool Acquire(const TArray<int32>& Files, FString& Error)
	{
		++Clock;
		int64 Needed = 0, Missing = 0;
		TArray<int32> Load;
		for (const int32 File : Files)
		{
			const auto& F = M.Files[File];
			const int64 Bytes = int64(F.Samples.X) * F.Samples.Y * BytesPerSample;
			Needed += Bytes;
			if (auto* Hit = Cache.Find(File)) Hit->LastUse = Clock;
			else { Load.Add(File); Missing += Bytes; }
		}
		if (Needed > Budget)
		{
			Error = FString::Printf(TEXT("The tile needs %lld MiB of decoded elevation files, above the %lld MiB source budget."), Needed >> 20, Budget >> 20);
			return false;
		}
		while (CachedBytes + Missing > Budget)
		{
			int32 Oldest = INDEX_NONE;
			for (const auto& Pair : Cache)
				if (Pair.Value.LastUse != Clock && (Oldest == INDEX_NONE || Pair.Value.LastUse < Cache[Oldest].LastUse)) Oldest = Pair.Key;
			if (Oldest == INDEX_NONE) break;
			CachedBytes -= Cache[Oldest].Bytes;
			Cache.Remove(Oldest);
		}
		TArray<FCached> Loaded;
		TArray<FString> Errors;
		Loaded.SetNum(Load.Num());
		Errors.SetNum(Load.Num());
		TArray<FString> Roots;
		for (const int32 File : Load) Roots.Add(Paths ? Paths->Roots.FindRef(M.Files[File].DataRoot) : URailwayGeoDataSettings::ResolveDataRoot(M.Files[File].DataRoot));
		ParallelFor(Load.Num(), [&](int32 K)
		{
			const auto& F = M.Files[Load[K]];
			TArray<uint8> Bytes;
			if (Roots[K].IsEmpty() || !FFileHelper::LoadFileToArray(Bytes, *(Roots[K] / F.Entry.RelativePath), FILEREAD_Silent))
				Errors[K] = TEXT("Cannot read ") + F.Entry.RelativePath;
			else if (Sha256OfBytes(Bytes) != F.Entry.Sha256)
				Errors[K] = F.Entry.RelativePath + TEXT(" changed since the analysis. Analyse the coverage again.");
			else if (FString Why; !RailwayRaster::Decode(Bytes, FPaths::GetExtension(F.Entry.RelativePath), M.SourceSets[F.SourceSet].XYZColumns,
				Loaded[K].Grid, Why, [] { return false; }))
				Errors[K] = F.Entry.RelativePath + TEXT(": ") + Why;
			else
			{
				RailwayRaster::ApplyCrs(Loaded[K].Grid, F.HorizontalCrs, F.VerticalCrs);
				Loaded[K].Grid.Source = TCHAR_TO_UTF8(*F.Entry.RelativePath);
				Loaded[K].Bytes = int64(Loaded[K].Grid.Values.size()) * BytesPerSample;
			}
		}, Load.Num() < 2 ? EParallelForFlags::ForceSingleThread : EParallelForFlags::Unbalanced);
		for (const FString& E : Errors) if (!E.IsEmpty()) { Error = E; return false; }
		for (int32 K = 0; K < Load.Num(); ++K)
		{
			Loaded[K].LastUse = Clock;
			CachedBytes += Loaded[K].Bytes;
			Cache.Add(Load[K], MoveTemp(Loaded[K]));
			++Decoded;
		}
		PeakBytes = FMath::Max(PeakBytes, CachedBytes);
		return true;
	}

	bool Resample(const FRailwayCorridorTile& Tile, std::span<const FRasterGrid> Grids, int32 File, const FString& Key,
		const FRasterGrid* Only, FRasterGrid& Out, FString& Error)
	{
		for (int32 W = 0; W < Workers; ++W)
		{
			if (Operations[W].Contains(Key)) continue;
			auto Ops = MakeUnique<RailwayRaster::FOperations>();
			const auto& F = M.Files[File];
			if (!Ops->Create(F.HorizontalCrs, F.VerticalCrs, RasterSettings(M.SourceSets[F.SourceSet]), Geo, Error, Paths ? &Paths->Geoids[F.SourceSet] : nullptr)) return false;
			Operations[W].Add(Key, MoveTemp(Ops));
		}
		const FRasterMosaic Mosaic(Grids);
		PrepareGrid(Tile, Out);
		const size_t Width = size_t(Out.Width);
		Out.Values.assign(Width * Out.Height, 0.0);
		Out.Valid.assign(Width * Out.Height, 0);
		const int32 Strips = FMath::Min(Workers, Out.Height / 2);
		TArray<EGeoStatus> Status;
		Status.Init(EGeoStatus::Ok, Strips);
		ParallelFor(Strips, [&](int32 S)
		{
			const int32 J0 = int32(int64(Out.Height) * S / Strips), J1 = int32(int64(Out.Height) * (S + 1) / Strips);
			const auto& Ops = *Operations[S][Key];
			FRasterGrid Strip;
			Strip.Width = Out.Width;
			Strip.Height = J1 - J0;
			// Exact lattice positions: a border vertex gets the same coordinates in both tiles.
			Strip.Origin = {Out.Origin.X, Out.Origin.Y + J0 * Out.Row.Y};
			Strip.Column = Out.Column;
			Strip.Row = Out.Row;
			std::function<bool(FGeoVec2)> Include;
			if (Only) Include = [&](FGeoVec2 P)
			{
				const size_t I = size_t(FMath::RoundToInt64((P.X - Out.Origin.X) / Out.Column.X));
				const size_t J = size_t(FMath::RoundToInt64((P.Y - Out.Origin.Y) / Out.Row.Y));
				return Only->Valid[J * Width + I] == 0;
			};
			Status[S] = ResampleRoute(Strip, Mosaic, [&](FGeoVec2 P) { return Ops.ToSource(P); },
				[&](FGeoVec2 P, double Z) { return Ops.ToRouteHeight(P, Z); }, Include);
			if (Status[S] != EGeoStatus::Ok) return;
			std::copy(Strip.Values.begin(), Strip.Values.end(), Out.Values.begin() + size_t(J0) * Width);
			std::copy(Strip.Valid.begin(), Strip.Valid.end(), Out.Valid.begin() + size_t(J0) * Width);
		});
		for (const EGeoStatus S : Status)
		{
			if (S == EGeoStatus::Ok) continue;
			Error = S == EGeoStatus::InvalidInput ? TEXT("The assigned files form an invalid mosaic.") : TEXT("A coordinate or height transformation failed.");
			return false;
		}
		return true;
	}

	static bool OverlapsOnOtherLattice(const FRasterGrid& A, const FRasterGrid& B)
	{
		auto Extent = [](const FRasterGrid& G)
		{
			FBox2D Box(ForceInit);
			for (const int32 I : {0, G.Width - 1})
				for (const int32 J : {0, G.Height - 1}) { const auto P = G.Position(I, J); Box += FVector2D(P.X, P.Y); }
			return Box;
		};
		if (!Extent(A).Intersect(Extent(B))) return false;
		auto Near = [](double U, double V) { return FMath::Abs(U - V) <= 1.e-9; };
		if (!Near(A.Column.X, B.Column.X) || !Near(A.Column.Y, B.Column.Y) || !Near(A.Row.X, B.Row.X) || !Near(A.Row.Y, B.Row.Y)) return true;
		const auto Q = B.Index(A.Position(0, 0));
		return FMath::Abs(Q.X - FMath::RoundToDouble(Q.X)) > 1.e-7 || FMath::Abs(Q.Y - FMath::RoundToDouble(Q.Y)) > 1.e-7;
	}

	bool Combine(const FRailwayCorridorTile& Tile, TArray<int32>& Files, std::vector<FRasterGrid>& Grids, TArray<FString>& Keys,
		FRasterGrid& Out, TArray<FString>& Diagnostics, FString& Error)
	{
		const size_t N = Out.Values.size();
		TSet<FString> SeenKeys;
		bool bSplit = false;
		for (int32 First = 0; First < Files.Num();)
		{
			int32 End = First + 1;
			while (End < Files.Num() && Keys[End] == Keys[First]) ++End;
			const std::span<const FRasterGrid> Run(Grids.data() + First, size_t(End - First));
			bool bKnown = false;
			SeenKeys.Add(Keys[First], &bKnown);
			bSplit |= bKnown;
			const auto Checked = FRasterMosaic(Run).CheckOverlaps([&](const FRasterGrid& A, const FRasterGrid& B, double Delta)
			{
				Diagnostics.Add(FString::Printf(TEXT("Warning RAS-OVERLAP: %s before %s, max deviation %.4f m (> 0.01 m). First valid sample wins."),
					UTF8_TO_TCHAR(A.Source.c_str()), UTF8_TO_TCHAR(B.Source.c_str()), Delta));
			});
			if (Checked != EGeoStatus::Ok) { Error = TEXT("The assigned files form an invalid mosaic."); return false; }
			FRasterGrid Part;
			if (!Resample(Tile, Run, Files[First], Keys[First], nullptr, Part, Error)) return false;
			// CheckOverlaps compares equal lattices only. Other cell sizes or offsets are compared at the tile samples.
			for (size_t B = 1; B < Run.size(); ++B)
			{
				bool bCompare = false;
				for (size_t A = 0; A < B && !bCompare; ++A) bCompare = OverlapsOnOtherLattice(Run[A], Run[B]);
				if (!bCompare) continue;
				FRasterGrid Single;
				if (!Resample(Tile, Run.subspan(B, 1), Files[First], Keys[First], nullptr, Single, Error)) return false;
				double Deviation = 0;
				for (size_t K = 0; K < N; ++K)
					if (Single.Valid[K] && Part.Valid[K]) Deviation = FMath::Max(Deviation, FMath::Abs(Single.Values[K] - Part.Values[K]));
				if (Deviation > 0.01)
					Diagnostics.Add(FString::Printf(TEXT("Warning RAS-OVERLAP: files with another grid before %s, max deviation %.4f m at tile samples (> 0.01 m). First valid sample wins."),
						UTF8_TO_TCHAR(Run[B].Source.c_str()), Deviation));
			}
			double MaxDelta = 0;
			for (size_t K = 0; K < N; ++K)
			{
				if (!Part.Valid[K]) continue;
				if (Out.Valid[K]) MaxDelta = FMath::Max(MaxDelta, FMath::Abs(Part.Values[K] - Out.Values[K]));
				else { Out.Values[K] = Part.Values[K]; Out.Valid[K] = 1; }
			}
			if (MaxDelta > 0.01)
				Diagnostics.Add(FString::Printf(TEXT("Warning RAS-OVERLAP: files of another reference system before %s, max deviation %.4f m at tile samples (> 0.01 m). First valid sample wins."),
					*M.Files[Files[First]].Entry.RelativePath, MaxDelta));
			First = End;
		}
		if (bSplit)
		{
			// Neighbouring files of one CRS separated by another CRS in the order: complete their shared
			// interpolation cells, so that a border sample does not depend on unrelated files of a tile.
			TArray<int32> Order;
			for (int32 K = 0; K < Files.Num(); ++K) Order.Add(K);
			TArray<FString> KeyOrder;
			for (const FString& Key : Keys) KeyOrder.AddUnique(Key);
			Order.StableSort([&](int32 A, int32 B) { return KeyOrder.Find(Keys[A]) < KeyOrder.Find(Keys[B]); });
			std::vector<FRasterGrid> Sorted;
			TArray<int32> SortedFiles;
			TArray<FString> SortedKeys;
			for (const int32 K : Order) { Sorted.push_back(std::move(Grids[size_t(K)])); SortedFiles.Add(Files[K]); SortedKeys.Add(Keys[K]); }
			Grids = std::move(Sorted);
			Files = MoveTemp(SortedFiles);
			Keys = MoveTemp(SortedKeys);
			for (int32 First = 0; First < Files.Num();)
			{
				int32 End = First + 1;
				while (End < Files.Num() && Keys[End] == Keys[First]) ++End;
				FRasterGrid Part;
				if (End - First > 1)
				{
					if (!Resample(Tile, {Grids.data() + First, size_t(End - First)}, Files[First], Keys[First], &Out, Part, Error)) return false;
					for (size_t K = 0; K < N; ++K) if (Part.Valid[K] && !Out.Valid[K]) { Out.Values[K] = Part.Values[K]; Out.Valid[K] = 1; }
				}
				First = End;
			}
		}
		return true;
	}
};

static FString StatusName(ERailwayTileCoverage C)
{
	switch (C)
	{
	case ERailwayTileCoverage::Full: return TEXT("full");
	case ERailwayTileCoverage::Partial: return TEXT("partial");
	case ERailwayTileCoverage::Missing: return TEXT("missing");
	default: return TEXT("not analysed");
	}
}

static FString StatusName(ERailwayTileGeneration G)
{
	switch (G)
	{
	case ERailwayTileGeneration::Generated: return TEXT("generated");
	case ERailwayTileGeneration::OutOfDate: return TEXT("out of date");
	case ERailwayTileGeneration::Skipped: return TEXT("skipped");
	case ERailwayTileGeneration::Failed: return TEXT("failed");
	default: return TEXT("not generated");
	}
}

/** Ordered file list: explicit lists as given; folders keep the known order and append new files by path. */
static bool ListFiles(const URailwayTerrainCorridorAsset& M, TArray<FRailwayTerrainSourceFile>& Out, TArray<FString>& Notes, FString& Error)
{
	for (int32 S = 0; S < M.SourceSets.Num(); ++S)
	{
		const auto& Set = M.SourceSets[S];
		const FString Root = URailwayGeoDataSettings::ResolveDataRoot(Set.DataRoot);
		if (Root.IsEmpty())
		{
			Error = FString::Printf(TEXT("Source set %d: data root '%s' is not mapped (Editor Preferences > Plugins > Railway Geo Data)."), S + 1, *Set.DataRoot.ToString());
			return false;
		}
		auto Safe = [](const FString& Path)
		{
			return !Path.StartsWith(TEXT("/")) && !Path.Contains(TEXT(":")) && !(TEXT("/") + Path + TEXT("/")).Contains(TEXT("/../"));
		};
		TArray<FString> Paths;
		if (!Set.Files.IsEmpty())
		{
			for (FString Path : Set.Files)
			{
				FPaths::NormalizeFilename(Path);
				if (Path.IsEmpty() || !Safe(Path)) { Error = FString::Printf(TEXT("Source set %d: files must be relative to the data root."), S + 1); return false; }
				Paths.AddUnique(Path);
			}
		}
		else
		{
			FString Directory = Set.Directory;
			FPaths::NormalizeDirectoryName(Directory);
			if (!Safe(Directory)) { Error = FString::Printf(TEXT("Source set %d: the folder must be relative to the data root."), S + 1); return false; }
			const FString Base = Directory.IsEmpty() ? Root.LeftChop(1) : Root / Directory;
			TArray<FString> Found;
			for (const TCHAR* Pattern : {TEXT("*.tif"), TEXT("*.tiff"), TEXT("*.asc"), TEXT("*.xyz")})
			{
				TArray<FString> Matches;
				if (Set.bRecursive) IFileManager::Get().FindFilesRecursive(Matches, *Base, Pattern, true, false);
				else
				{
					IFileManager::Get().FindFiles(Matches, *(Base / Pattern), true, false);
					for (FString& Match : Matches) Match = Base / Match;
				}
				for (FString Match : Matches)
				{
					FPaths::NormalizeFilename(Match);
					if (Match.StartsWith(Root)) Found.AddUnique(Match.Mid(Root.Len()));
				}
			}
			Found.Sort([](const FString& A, const FString& B) { return A.Compare(B, ESearchCase::CaseSensitive) < 0; });
			for (const auto& Known : M.Files)
				if (Known.SourceSet == S && Known.DataRoot == Set.DataRoot && Found.Contains(Known.Entry.RelativePath)) Paths.AddUnique(Known.Entry.RelativePath);
			for (const FString& Path : Found) Paths.AddUnique(Path);
			if (Paths.IsEmpty()) Notes.Add(FString::Printf(TEXT("Source set %d: no .tif, .tiff, .asc or .xyz file found."), S + 1));
		}
		for (const FString& Path : Paths)
		{
			auto& File = Out.AddDefaulted_GetRef();
			if (!FRailwayDataRoots::IsReallyInside(Root, Root / Path)) File.Error = TEXT("The file is a link to a place outside the data folder");
			File.SourceSet = S;
			File.DataRoot = Set.DataRoot;
			File.Entry.RelativePath = Path;
			File.OptionsHash = OptionsHash(Set);
		}
	}
	return true;
}

static void InspectFile(const FString& Path, const FRailwayTerrainSourceSet& Set, const TMap<FString, const FRailwayTerrainSourceFile*>& Known,
	FRailwayTerrainSourceFile& F, bool& bDecoded, FRailwayElevationProbe* Detail = nullptr)
{
	if (!F.Error.IsEmpty()) return; // refused while listing
	const int64 Size = IFileManager::Get().FileSize(*Path);
	TArray<uint8> Bytes;
	if (Size <= 0 || Size > RailwayRaster::MaxFileBytes) { F.Error = TEXT("Missing, empty or larger than 256 MiB"); return; }
	if (!FFileHelper::LoadFileToArray(Bytes, *Path, FILEREAD_Silent)) { F.Error = TEXT("Cannot read the file"); return; }
	F.Entry.SizeBytes = Bytes.Num();
	F.Entry.Sha256 = Sha256OfBytes(Bytes);
	if (const auto* const* Old = Known.Find(F.Entry.Sha256 + F.OptionsHash))
	{
		const auto Entry = F.Entry;
		const int32 SetIndex = F.SourceSet;
		const FName Root = F.DataRoot;
		F = **Old;
		F.Entry = Entry;
		F.SourceSet = SetIndex;
		F.DataRoot = Root;
		return;
	}
	bDecoded = true;
	FRasterGrid Grid;
	if (!RailwayRaster::Decode(Bytes, FPaths::GetExtension(Path), Set.XYZColumns, Grid, F.Error, [] { return false; }))
	{
		if (F.Error.IsEmpty()) F.Error = TEXT("Unreadable elevation grid");
		return;
	}
	const auto Bounds = Grid.Bounds();
	const auto Range = Grid.Range();
	F.BoundsMin = FVector2D(Bounds.Min.X, Bounds.Min.Y);
	F.BoundsMax = FVector2D(Bounds.Max.X, Bounds.Max.Y);
	F.Samples = FIntPoint(Grid.Width, Grid.Height);
	F.CellSize = FMath::Max(std::hypot(Grid.Column.X, Grid.Column.Y), std::hypot(Grid.Row.X, Grid.Row.Y));
	F.ValidSamples = std::count(Grid.Valid.begin(), Grid.Valid.end(), std::uint8_t(1));
	if (Detail)
	{
		const bool bTiff = Bytes.Num() > 4 && ((Bytes[0] == 'I' && Bytes[1] == 'I') || (Bytes[0] == 'M' && Bytes[1] == 'M'));
		Detail->Format = bTiff ? FString(TEXT("GeoTIFF")) : FPaths::GetExtension(Path).ToUpper();
		Detail->EmbeddedHorizontal = UTF8_TO_TCHAR(Grid.HorizontalCrs.c_str());
		Detail->EmbeddedVertical = UTF8_TO_TCHAR(Grid.VerticalCrs.c_str());
		if (Grid.NoData) Detail->NoData = *Grid.NoData;
	}
	F.HorizontalCrs = Set.HorizontalCrs;
	F.VerticalCrs = Set.VerticalCrs;
	if (!RailwayRaster::ResolveCrs(F.HorizontalCrs, Grid.HorizontalCrs, false) || !RailwayRaster::ResolveCrs(F.VerticalCrs, Grid.VerticalCrs, true))
	{
		F.Error = TEXT("Missing or conflicting CRS. Assign the horizontal CRS and the height datum in the source set.");
		return;
	}
	if (!Range) { F.Error = TEXT("All samples are NoData"); return; }
	F.MinHeight = Range->first;
	F.MaxHeight = Range->second;
}

/** Assigns files whose real georeferenced extent touches the tile; file names are never used. */
static bool Assign(const URailwayTerrainCorridorAsset& M, const URailwayGeoDefinition& Geo, TArray<TArray<FString>>& Out, FString& Error)
{
	Out.SetNum(M.Tiles.Num());
	TMap<FString, TArray<int32>> Groups;
	TArray<FString> Order;
	for (int32 K = 0; K < M.Files.Num(); ++K)
	{
		if (!M.Files[K].Error.IsEmpty()) continue;
		const FString Key = OperationKey(M, M.Files[K]);
		Order.AddUnique(Key);
		Groups.FindOrAdd(Key).Add(K);
	}
	TArray<TArray<int32>> Hits;
	Hits.SetNum(M.Tiles.Num());
	for (const FString& Key : Order)
	{
		const auto& Files = Groups[Key];
		const auto& First = M.Files[Files[0]];
		RailwayRaster::FOperations Ops;
		if (!Ops.Create(First.HorizontalCrs, First.VerticalCrs, RasterSettings(M.SourceSets[First.SourceSet]), Geo, Error)) return false;
		for (int32 T = 0; T < M.Tiles.Num(); ++T)
		{
			const auto& Tile = M.Tiles[T];
			// One sample of margin covers the filter footprint of the border samples.
			const FVector2D Lo = Tile.MinRouteMeters - FVector2D(Tile.CellSizeMeters), Hi = Tile.MaxRouteMeters + FVector2D(Tile.CellSizeMeters);
			const FVector2D Corners[4] = {Lo, FVector2D(Hi.X, Lo.Y), Hi, FVector2D(Lo.X, Hi.Y)};
			FPlanarPoint Quad[4];
			bool bInside = true;
			for (int32 K = 0; K < 4 && bInside; ++K)
			{
				const auto P = Ops.ToSource({Corners[K].X, Corners[K].Y});
				bInside = P.IsOk();
				if (bInside) Quad[K] = {P.Value().X, P.Value().Y};
			}
			if (!bInside) { Error = TEXT("Tile ") + Tile.TileId + TEXT(" lies outside the domain of a source CRS."); return false; }
			for (const int32 K : Files)
			{
				const auto& F = M.Files[K];
				// Margin for interpolation stencils and the slight curvature of projected tile edges.
				const double Margin = 4 * F.CellSize;
				const FPlanarBox Box{F.BoundsMin.X - Margin, F.BoundsMin.Y - Margin, F.BoundsMax.X + Margin, F.BoundsMax.Y + Margin, true};
				if (ConvexQuadIntersectsBox(Quad, Box)) Hits[T].Add(K);
			}
		}
	}
	for (int32 T = 0; T < M.Tiles.Num(); ++T)
	{
		Hits[T].Sort();
		for (const int32 K : Hits[T]) Out[T].Add(M.Files[K].Entry.Sha256);
	}
	return true;
}

static FString InputHash(const URailwayTerrainCorridorAsset& M, const FString& OriginHash, const FRailwayCrsReference& Vertical,
	const FRailwayCorridorTile& Tile, const TArray<FString>& Sources, const TMap<FString, const FRailwayTerrainSourceFile*>& ByHash)
{
	FString Text = FString::Printf(TEXT("RailwayCorridorTile v1|%s|%s:%s|%s|%d|%.17g"), *OriginHash, *Vertical.Authority, *Vertical.Code,
		*Tile.TileId, Tile.Samples, Tile.CellSizeMeters);
	for (const FString& Sha : Sources) Text += TEXT("|") + Sha + ByHash[Sha]->OptionsHash;
	return Digest(Text);
}

static void ApplyGrid(FRailwayCorridorTile& Tile, const FRasterGrid& Grid)
{
	Tile.ValidSamples = std::count(Grid.Valid.begin(), Grid.Valid.end(), std::uint8_t(1));
	Tile.MissingSamples = int64(Grid.Valid.size()) - Tile.ValidSamples;
	Tile.Coverage = !Tile.ValidSamples ? ERailwayTileCoverage::Missing : Tile.MissingSamples ? ERailwayTileCoverage::Partial : ERailwayTileCoverage::Full;
	const auto Range = Grid.Range();
	Tile.bHasZRange = Range.has_value();
	Tile.MinZ = Range ? Range->first : 0;
	Tile.MaxZ = Range ? Range->second : 0;
	const FString Hash = HashGrid(Grid);
	if (Tile.Generation == ERailwayTileGeneration::Generated && Hash != Tile.ContentHash) Tile.Generation = ERailwayTileGeneration::OutOfDate;
	if (Tile.Generation == ERailwayTileGeneration::Skipped || Tile.Generation == ERailwayTileGeneration::Failed)
		Tile.Generation = Tile.Blocks.IsEmpty() ? ERailwayTileGeneration::NotGenerated : ERailwayTileGeneration::OutOfDate;
	Tile.ContentHash = Hash;
}

static FLandscapeLayoutSpec Layout(const FRailwayCorridorLandscapeOptions& O)
{
	FLandscapeLayoutSpec L;
	L.QuadsPerSection = O.QuadsPerSection;
	L.SectionsPerComponent = O.SectionsPerComponent;
	L.ComponentsPerBlock = O.ComponentsPerBlock;
	L.WorldPartitionGridSize = O.WorldPartitionGridSize;
	L.bWorldPartition = true;
	return L;
}

static bool CheckLayout(const FRailwayCorridorLandscapeOptions& O, FString& Error)
{
	const auto L = Layout(O);
	std::string Why;
	if (!ValidateLayout(L, Why)) { Error = UTF8_TO_TCHAR(Why.c_str()); return false; }
	if (TerrainTileQuads % L.BlockQuads())
	{
		Error = FString::Printf(TEXT("A block of %d quads does not divide a data tile of %d quads. Use 255 quads with 1, 2 or 4 components per block, or 15 quads."),
			L.BlockQuads(), TerrainTileQuads);
		return false;
	}
	if (O.NoData == ERailwayLandscapeNoData::FillFlagged)
	{
		Error = TEXT("Filling missing heights is not available for corridors. Add elevation data, skip incomplete blocks or clip to valid data.");
		return false;
	}
	return true;
}

static FName PolicyName(ERailwayLandscapeNoData Policy)
{
	return FName(StaticEnum<ERailwayLandscapeNoData>()->GetNameStringByValue(int64(Policy)));
}

using FBlockMap = TMap<FIntPoint, ALandscape*>;

/** Everything that decides whether saved blocks still match a tile, without loading their proxies. */
struct FExpected
{
	FLandscapeLayoutSpec Layout;
	FLandscapeZPolicy Z;
	FString OriginHash, FootprintHash;
	FName Policy, RuntimeGrid;
	double Clearance = 0, Blend = 0;

	FExpected(const FRailwayCorridorLandscapeOptions& O, const FString& Origin, const FString& Footprint)
		: Layout(RailwayCorridor::Layout(O)), OriginHash(Origin), FootprintHash(Footprint), Policy(PolicyName(O.NoData)), RuntimeGrid(O.RuntimeGrid)
	{
		if (!Footprint.IsEmpty()) { Clearance = O.ClearanceMeters; Blend = O.BlendWidthMeters; }
	}

	/** Identifies an attempt that found no complete block. */
	FString SkipHash(const FRailwayCorridorTile& Tile) const
	{
		return Digest(FString::Printf(TEXT("RailwaySkippedTile v1|%s|%s|%d|%d|%d"), *Tile.ContentHash, *Policy.ToString(),
			Layout.QuadsPerSection, Layout.SectionsPerComponent, Layout.ComponentsPerBlock));
	}
};

static bool TileUnchanged(const FRailwayCorridorTile& Tile, const FBlockMap& Blocks, const FExpected& E, const URailwayGeoSubsystem& Registry,
	TArray<FIntPoint>* OutKeys = nullptr)
{
	// The blocks of a failed run may be unsaved although their records in memory look current.
	if (Tile.Generation == ERailwayTileGeneration::Failed) return false;
	if (Tile.Coverage == ERailwayTileCoverage::Partial && !Tile.SkippedHash.IsEmpty() && Tile.SkippedHash == E.SkipHash(Tile))
	{
		if (OutKeys) OutKeys->Reset();
		return true;
	}
	const int32 PerAxis = TerrainTileQuads / E.Layout.BlockQuads();
	TArray<FIntPoint> Keys = Tile.Blocks;
	// The recorded keys may count the lattice of another block size.
	if (Tile.Coverage == ERailwayTileCoverage::Full && Keys.Num() != PerAxis * PerAxis) Keys.Reset();
	// A lost or older manifest: a complete tile must have all its blocks.
	if (Keys.IsEmpty())
	{
		if (Tile.Coverage != ERailwayTileCoverage::Full) return false;
		for (int32 Y = 0; Y < PerAxis; ++Y)
			for (int32 X = 0; X < PerAxis; ++X) Keys.Add(FIntPoint(Tile.Key.X * PerAxis + X, Tile.Key.Y * PerAxis + Y));
	}
	for (const FIntPoint Key : Keys)
	{
		ALandscape* const* L = Blocks.Find(Key);
		const auto* R = L ? (*L)->FindComponentByClass<URailwayGeoTerrainBlockComponent>() : nullptr;
		FText Ignored;
		if (!R || R->GeneratorVersion != URailwayGeoTerrainBlockComponent::CurrentGeneratorVersion || R->ManifestHash != Tile.ContentHash
			|| R->QuadsPerSection != E.Layout.QuadsPerSection || R->SectionsPerComponent != E.Layout.SectionsPerComponent
			|| R->WorldPartitionGridSize != E.Layout.WorldPartitionGridSize || R->CellSizeMeters != Tile.CellSizeMeters
			|| R->SeamLocationZMeters != E.Z.LocationZM || R->ScaleZ != E.Z.ScaleZ || R->OriginGroupHash != E.OriginHash
			|| R->FootprintHash != E.FootprintHash
			|| (Tile.Coverage != ERailwayTileCoverage::Full && R->NoDataPolicy != E.Policy) || R->RuntimeGrid != E.RuntimeGrid
			|| R->ConformanceClearanceMeters != E.Clearance || R->ConformanceBlendMeters != E.Blend
			|| !R->ValidatePlacement(Registry, Ignored)) return false;
		if (Tile.Coverage == ERailwayTileCoverage::Full && R->ComponentCount != FIntPoint(E.Layout.ComponentsPerBlock)) return false;
		const FBox2D Box = FRailwayLandscapeGenerator::BlockRouteBox(**L);
		if (Box.Min.X < Tile.MinRouteMeters.X - 0.01 || Box.Min.Y < Tile.MinRouteMeters.Y - 0.01
			|| Box.Max.X > Tile.MaxRouteMeters.X + 0.01 || Box.Max.Y > Tile.MaxRouteMeters.Y + 0.01) return false;
		// A block must fill or lie inside its own cell of the current block lattice.
		const double Edge = E.Layout.BlockQuads() * Tile.CellSizeMeters;
		const FVector2D Cell = FVector2D(Key) * Edge;
		if (Box.Min.X < Cell.X - 0.01 || Box.Min.Y < Cell.Y - 0.01 || Box.Max.X > Cell.X + Edge + 0.01 || Box.Max.Y > Cell.Y + Edge + 0.01) return false;
	}
	if (OutKeys) *OutKeys = MoveTemp(Keys);
	return true;
}

static bool ChooseZ(const URailwayTerrainCorridorAsset& M, const TArray<ALandscape*>& Blocks, double Headroom, FLandscapeZPolicy& Out,
	bool& bChanges, FString& Error)
{
	bool bRange = false;
	double Lo = 0, Hi = 0;
	for (const auto& Tile : M.Tiles)
	{
		if (!Tile.bHasZRange) continue;
		Lo = bRange ? FMath::Min(Lo, Tile.MinZ) : Tile.MinZ;
		Hi = bRange ? FMath::Max(Hi, Tile.MaxZ) : Tile.MaxZ;
		bRange = true;
	}
	if (!bRange) { Error = TEXT("No tile has a source height."); return false; }
	TOptional<FLandscapeZPolicy> Current;
	if (M.bHasSeamZ) Current = FLandscapeZPolicy{M.SeamLocationZMeters, M.SeamScaleZ};
	else
	{
		// Join blocks that 005.7 generated for this route.
		for (const ALandscape* L : Blocks)
		{
			const auto* R = L->FindComponentByClass<URailwayGeoTerrainBlockComponent>();
			const FLandscapeZPolicy Z{R->SeamLocationZMeters, R->ScaleZ};
			if (Current && (Current->LocationZM != Z.LocationZM || Current->ScaleZ != Z.ScaleZ)) { Current.Reset(); break; }
			Current = Z;
		}
	}
	bChanges = false;
	if (Current && FitsZPolicy(*Current, Lo, Hi)) { Out = *Current; return true; }
	bChanges = !Blocks.IsEmpty();
	if (!ChooseZPolicy(Lo, Hi, Headroom, Out)) { Error = TEXT("Cannot derive a Landscape Z scale for the route height range."); return false; }
	return true;
}

static bool FootprintHash(const FRailwayCorridorLandscapeOptions& O, FString& Out, FString& Error)
{
	Out.Reset();
	if (O.TrackbedFootprint.FilePath.IsEmpty()) return true;
	TArray<uint8> Bytes;
	if (!FFileHelper::LoadFileToArray(Bytes, *O.TrackbedFootprint.FilePath)) { Error = TEXT("Cannot read the trackbed footprint file."); return false; }
	Out = Sha256OfBytes(Bytes);
	return true;
}

/**
 * Edit layer merges and texture uploads allocate from RHI and render target pools, which age by frames.
 * A long editor operation renders no frame, so without this every batch would add to the process.
 */
static void ReleaseRenderMemory()
{
	if (!FApp::CanEverRender()) return;
	for (int32 K = 0; K < 8; ++K)
	{
		ENQUEUE_RENDER_COMMAND(RailwayCorridorEndFrame)([](FRHICommandListImmediate& RHICmdList)
		{
			GRenderTargetPool.TickPoolElements();
			FRDGBuilder::TickPoolElements();
			RHICmdList.EndFrame();
		});
		FlushRenderingCommands();
	}
}

static TArray<ALandscape*> BlocksInTile(const FRailwayCorridorTile& Tile, const TArray<ALandscape*>& Blocks)
{
	const FBox2D Area = FBox2D(Tile.MinRouteMeters, Tile.MaxRouteMeters).ExpandBy(-0.5 * Tile.CellSizeMeters);
	return Blocks.FilterByPredicate([&](const ALandscape* L) { return Area.Intersect(FRailwayLandscapeGenerator::BlockRouteBox(*L)); });
}

/** A block of another lattice, seam-group Z or placement; its whole tile must be replaced. */
static bool IsForeign(const ALandscape& Landscape, const FRailwayCorridorTile& Tile, const FExpected& E, const URailwayGeoSubsystem& Registry)
{
	const auto* R = Landscape.FindComponentByClass<URailwayGeoTerrainBlockComponent>();
	const double Edge = E.Layout.BlockQuads() * Tile.CellSizeMeters;
	const FBox2D Cell(FVector2D(R->BlockKey) * Edge, FVector2D(R->BlockKey + FIntPoint(1, 1)) * Edge);
	FText Ignored;
	return R->QuadsPerSection != E.Layout.QuadsPerSection || R->SectionsPerComponent != E.Layout.SectionsPerComponent
		|| R->WorldPartitionGridSize != E.Layout.WorldPartitionGridSize || R->CellSizeMeters != Tile.CellSizeMeters
		|| !Cell.ExpandBy(0.01).IsInside(FRailwayLandscapeGenerator::BlockRouteBox(Landscape)) || R->OriginGroupHash != E.OriginHash
		|| R->SeamLocationZMeters != E.Z.LocationZM || R->ScaleZ != E.Z.ScaleZ || !R->ValidatePlacement(Registry, Ignored);
}

/** What has to happen to the blocks of one pending tile. */
struct FTileWork
{
	bool bWholeTile = false;               // blocks of another layout: replace everything in the tile
	TSet<FIntPoint> InPlace, New, Replace; // Replace: the block grows, because more data are available
	int32 Kept = 0;                        // existing blocks that lost source data
	int32 Replaced = 0;                    // existing blocks that need a confirmation
};

/** Plan is only needed for partial tiles; a full tile always has all blocks. */
static FTileWork Classify(const FRailwayCorridorTile& Tile, const FLandscapePlan* Plan, const TArray<ALandscape*>& Blocks,
	const FExpected& E, const URailwayGeoSubsystem& Registry)
{
	FTileWork W;
	const auto Existing = BlocksInTile(Tile, Blocks);
	for (const ALandscape* L : Existing) W.bWholeTile |= IsForeign(*L, Tile, E, Registry);
	if (W.bWholeTile) { W.Replaced = Existing.Num(); return W; }
	TMap<FIntPoint, FBox2D> Planned;
	const double Edge = E.Layout.BlockQuads() * Tile.CellSizeMeters, Component = E.Layout.ComponentQuads() * Tile.CellSizeMeters;
	if (Plan)
	{
		for (const auto& B : Plan->Blocks)
		{
			const FVector2D Min(B.MinRouteM.X, B.MinRouteM.Y);
			if (!B.bSkipped) Planned.Add(FIntPoint(B.Bx, B.By), FBox2D(Min, Min + FVector2D(B.ComponentsX, B.ComponentsY) * Component));
		}
	}
	else if (Tile.Coverage == ERailwayTileCoverage::Full)
	{
		const int32 PerAxis = TerrainTileQuads / E.Layout.BlockQuads();
		for (int32 Y = 0; Y < PerAxis; ++Y)
			for (int32 X = 0; X < PerAxis; ++X)
			{
				const FIntPoint Key(Tile.Key.X * PerAxis + X, Tile.Key.Y * PerAxis + Y);
				Planned.Add(Key, FBox2D(FVector2D(Key) * Edge, FVector2D(Key + FIntPoint(1, 1)) * Edge));
			}
	}
	for (const ALandscape* L : Existing)
	{
		const FIntPoint Key = L->FindComponentByClass<URailwayGeoTerrainBlockComponent>()->BlockKey;
		const FBox2D Box = FRailwayLandscapeGenerator::BlockRouteBox(*L);
		const FBox2D* New = Planned.Find(Key);
		if (!New || !New->ExpandBy(0.01).IsInside(Box)) ++W.Kept; // never shrink or delete a Landscape because data vanished
		else if (Box.ExpandBy(0.01).IsInside(*New)) W.InPlace.Add(Key);
		else { W.Replace.Add(Key); ++W.Replaced; }
		Planned.Remove(Key);
	}
	for (const auto& Pair : Planned) W.New.Add(Pair.Key);
	return W;
}

static bool PlanTile(const FRasterGrid& Grid, const FExpected& E, ERailwayLandscapeNoData Policy, FLandscapePlan& Out, FString& Error)
{
	std::string Why;
	FLandscapeRegion Region;
	Region.RouteBox = Grid.Bounds();
	if (PlanLandscape(Grid, Region, E.Layout, static_cast<ELandscapeNoDataPolicy>(Policy), 0, Out, Why)) return true;
	Out = FLandscapePlan();
	Error = UTF8_TO_TCHAR(Why.c_str());
	return false;
}

static FBlockMap MapBlocks(const TArray<ALandscape*>& Blocks)
{
	FBlockMap Map;
	for (ALandscape* L : Blocks) Map.Add(L->FindComponentByClass<URailwayGeoTerrainBlockComponent>()->BlockKey, L);
	return Map;
}
}

using namespace RailwayCorridor;

URailwayTerrainCorridorAsset* FRailwayTerrainCorridorService::CreateManifest(const FString& Folder, FName Name, FString& Error, const URailwayTerrainCorridorAsset* Template)
{
	const FString Path = Folder / Name.ToString();
	FText Reason;
	if (Name.IsNone() || !FPackageName::IsValidLongPackageName(Path, false, &Reason))
	{
		Error = TEXT("Choose a content folder and a valid asset name. ") + Reason.ToString();
		return nullptr;
	}
	if (FPackageName::DoesPackageExist(Path) || FindPackage(nullptr, *Path))
	{
		Error = TEXT("An asset with this name already exists; select it instead.");
		return nullptr;
	}
	UPackage* Package = CreatePackage(*Path);
	auto* Manifest = Template ? DuplicateObject<URailwayTerrainCorridorAsset>(Template, Package, Name) : NewObject<URailwayTerrainCorridorAsset>(Package, Name);
	Manifest->ClearFlags(RF_Transient);
	Manifest->SetFlags(RF_Public | RF_Standalone | RF_Transactional);
	Manifest->MarkPackageDirty();
	if (SaveManifest(*Manifest, Error))
	{
		FAssetRegistryModule::AssetCreated(Manifest);
		return Manifest;
	}
	// Free the name, so that it can be tried again.
	const FString File = FPackageName::LongPackageNameToFilename(Path, FPackageName::GetAssetPackageExtension());
	IFileManager::Get().Delete(*File, false, false, true);
	Package->SetDirtyFlag(false);
	Manifest->ClearFlags(RF_Public | RF_Standalone);
	Package->Rename(*(TEXT("/Temp/GeoRollback_") + FGuid::NewGuid().ToString()), nullptr, REN_DontCreateRedirectors | REN_DoNotDirty | REN_NonTransactional);
	Manifest->MarkAsGarbage();
	Package->MarkAsGarbage();
	return nullptr;
}

bool FRailwayTerrainCorridorService::SaveManifest(URailwayTerrainCorridorAsset& Manifest, FString& Error)
{
	if (UEditorLoadingAndSavingUtils::SavePackages({Manifest.GetPackage()}, false) && !Manifest.GetPackage()->IsDirty()) return true;
	Error = TEXT("Saving the corridor manifest failed.");
	return false;
}

bool FRailwayTerrainCorridorService::CollectLines(const URailwayTerrainCorridorAsset& M, const URailwayGeoDefinition& Geo,
	TArray<TArray<FVector2D>>& Out, FString& Error)
{
	Out.Reset();
#if WITH_EDITORONLY_DATA
	const auto* Reference = M.Corridor.Reference.LoadSynchronous();
	if (!Reference || Reference->Kind != ERailwayGeoSourceKind::VectorReference)
	{
		Error = TEXT("Select an imported vector reference (Tools > Railway > Import Geo Vector Reference).");
		return false;
	}
	const auto& Data = Reference->VectorData;
	if (Data.RouteGeo.ToSoftObjectPath() != FSoftObjectPath(&Geo) || Data.OriginGroupHash != Geo.ComputeOriginGroupHash())
	{
		Error = TEXT("The vector reference belongs to another or a changed route origin; reimport it first.");
		return false;
	}
	for (const FString& Id : M.Corridor.FeatureIds)
	{
		if (!Data.FindFeature(Id)) { Error = FString::Printf(TEXT("Feature '%s' is not part of the vector reference."), *Id); return false; }
	}
	for (const auto& Feature : Data.Features)
	{
		if (!M.Corridor.FeatureIds.IsEmpty() && !M.Corridor.FeatureIds.Contains(Feature.FeatureId)) continue;
		for (const auto& Part : Feature.Parts)
		{
			if (Part.Type != ERailwayVectorPartType::LineString) continue;
			auto& Line = Out.AddDefaulted_GetRef();
			for (const FVector& P : Part.Rings[0].RouteMeters) Line.Add(FVector2D(P));
		}
	}
	if (Out.IsEmpty()) Error = TEXT("The selected features contain no line.");
#endif
	return !Out.IsEmpty();
}

bool FRailwayTerrainCorridorService::Plan(const FRailwayCorridorRequest& Q, UWorld* World, FString& Report, FRailwayCorridorStats* Stats)
{
	FContext C;
	return Resolve(Q, World, C, Report) && Plan(*C.Manifest, *C.Geo, C.Route->DefinitionId, Report, Stats);
}

bool FRailwayTerrainCorridorService::Plan(URailwayTerrainCorridorAsset& M, const URailwayGeoDefinition& Geo, FName RouteId, FString& Report, FRailwayCorridorStats* Stats)
{
	if (!CheckManifest(M, RouteId, Report)) return false;
	const FString OriginHash = Geo.ComputeOriginGroupHash();
	TArray<TArray<FVector2D>> Lines;
	if (!CollectLines(M, Geo, Lines, Report)) return false;
	const double Start = FPlatformTime::Seconds();
	std::vector<std::vector<FPlanarPoint>> Planar;
	for (const auto& Line : Lines)
	{
		auto& Target = Planar.emplace_back();
		for (const FVector2D& P : Line) Target.push_back({P.X, P.Y});
	}
	FCorridorTilePlan Plan;
	std::string Why;
	if (!PlanCorridorTiles(Planar, M.Corridor.HalfWidthMeters, PlanLevel, MaxTiles, Plan, Why))
	{
		Report = UTF8_TO_TCHAR(Why.c_str());
		return false;
	}
	const double Seconds = FPlatformTime::Seconds() - Start;
	if (Stats) Stats->PlanSeconds = Seconds;

	M.Modify();
	M.Diagnostics.Reset();
	const bool bNewOrigin = !M.OriginGroupHash.IsEmpty() && M.OriginGroupHash != OriginHash;
	TMap<FString, FRailwayCorridorTile> Old;
	if (bNewOrigin) M.Diagnostics.Add(TEXT("The route origin changed: all earlier tile results were discarded."));
	else
	{
		for (auto& Tile : M.RetiredTiles) Old.Add(Tile.TileId, MoveTemp(Tile));
		for (auto& Tile : M.Tiles) Old.Add(Tile.TileId, MoveTemp(Tile));
	}
	M.RetiredTiles.Reset();
	M.Tiles.Reset(int32(Plan.Tiles.size()));
	int32 Kept = 0;
	for (const auto& Key : Plan.Tiles)
	{
		const FString Id = UTF8_TO_TCHAR(TerrainTileId(Key).c_str());
		auto& Tile = M.Tiles.AddDefaulted_GetRef();
		if (FRailwayCorridorTile Previous; Old.RemoveAndCopyValue(Id, Previous))
		{
			Tile = MoveTemp(Previous);
			++Kept;
			continue;
		}
		const auto Box = TerrainTileBounds(Key);
		Tile.TileId = Id;
		Tile.Level = Key.Level;
		Tile.Key = FIntPoint(Key.Ix, Key.Iy);
		Tile.MinRouteMeters = FVector2D(Box.MinX, Box.MinY);
		Tile.MaxRouteMeters = FVector2D(Box.MaxX, Box.MaxY);
		Tile.Samples = TerrainTileQuads + 1;
		Tile.CellSizeMeters = TerrainTileStepM(Key.Level);
	}
	for (auto& Pair : Old) if (!Pair.Value.Blocks.IsEmpty()) M.RetiredTiles.Add(MoveTemp(Pair.Value));
	M.RetiredTiles.Sort([](const FRailwayCorridorTile& A, const FRailwayCorridorTile& B) { return A.Key.Y != B.Key.Y ? A.Key.Y < B.Key.Y : A.Key.X < B.Key.X; });
	if (!M.RetiredTiles.IsEmpty())
		M.Diagnostics.Add(FString::Printf(TEXT("%d generated tile(s) left the corridor. Their Landscape blocks stay in the level."), M.RetiredTiles.Num()));
	M.RouteDefinitionId = RouteId;
	M.OriginGroupHash = OriginHash;
	M.PlanHash = PlanHash(M, OriginHash);
	if (M.SourceSets.IsEmpty()) M.SourcesHash = SourcesHash(M); // no files to analyse: the plan is all there is
	M.CentrelineLengthMeters = Plan.CentrelineLengthM;
	M.MarkPackageDirty();
	Report = FString::Printf(TEXT("Corridor %.0f m on each side of %d line(s), %.3f km of reference.\n%d data tiles of 1020 m (%.1f km2), %d already known. Planned in %.3f s.\n"),
		M.Corridor.HalfWidthMeters, Lines.Num(), Plan.CentrelineLengthM / 1000, M.Tiles.Num(), M.Tiles.Num() * 1.0404, Kept, Seconds);
	for (const FString& D : M.Diagnostics) Report += D + TEXT("\n");
	return true;
}

FString FRailwayTerrainCorridorService::DescribeTile(const URailwayTerrainCorridorAsset& M, const FRailwayCorridorTile& T)
{
	FString Text = FString::Printf(TEXT("%s  X %.0f..%.0f m, Y %.0f..%.0f m, %s, %lld of %lld samples, %d file(s), %s"), *T.TileId,
		T.MinRouteMeters.X, T.MaxRouteMeters.X, T.MinRouteMeters.Y, T.MaxRouteMeters.Y, *StatusName(T.Coverage), T.ValidSamples,
		int64(T.Samples) * T.Samples, T.Sources.Num(), *StatusName(T.Generation));
	if (T.bHasZRange) Text += FString::Printf(TEXT(", route Z %.2f..%.2f m"), T.MinZ, T.MaxZ);
	for (const FString& Sha : T.Sources)
		if (const auto* File = M.Files.FindByPredicate([&](const auto& F) { return F.Entry.Sha256 == Sha; })) Text += TEXT("\n    ") + File->Entry.RelativePath;
	for (const FString& D : T.Diagnostics) Text += TEXT("\n    ") + D;
	return Text;
}

/** Analyze in small steps. The callers decide how to wait: a modal progress bar or one step per editor frame. */
struct FRailwayCorridorAnalysis::FState
{
	enum class EPhase : uint8 { Plan, Index, Assign, Tiles, Done };

	TStrongObjectPtr<URailwayTerrainCorridorAsset> Manifest;
	TStrongObjectPtr<const URailwayGeoDefinition> Geo;
	const FName RouteId;
	const FRailwayCorridorLandscapeOptions Options;
	EPhase Phase = EPhase::Plan;
	bool bSucceeded = false, bCancelled = false;
	FString Report, OriginHash;
	FRailwayCorridorStats Stats;

	TArray<FRailwayTerrainSourceFile> Files, OldFiles;
	TArray<FString> Paths;
	TMap<FString, const FRailwayTerrainSourceFile*> Known;
	int32 NextFile = 0, Unusable = 0;
	TArray<int32> Pending;
	TArray<FString> Hashes;
	int32 NextTile = 0;
	TUniquePtr<FEvaluator> Evaluator;

	FState(URailwayTerrainCorridorAsset& InManifest, const URailwayGeoDefinition& InGeo, FName InRouteId, const FRailwayCorridorLandscapeOptions& InOptions)
		: Manifest(&InManifest), Geo(&InGeo), RouteId(InRouteId), Options(InOptions) {}

	void Fail(const FString& Text)
	{
		if (!Text.IsEmpty()) Report += Text + TEXT("\n");
		Phase = EPhase::Done;
	}

	void Plan()
	{
		auto& M = *Manifest;
		if (!FRailwayTerrainCorridorService::Plan(M, *Geo, RouteId, Report, &Stats)) return Fail({});
		OriginHash = Geo->ComputeOriginGroupHash();
		if (M.SourceSets.IsEmpty()) return Fail(TEXT("Add at least one elevation source set."));
		FString Error;
		if (!ListFiles(M, Files, M.Diagnostics, Error)) return Fail(Error);
		// Files are hashed every time; only new content is decoded.
		OldFiles = M.Files;
		for (const auto& F : OldFiles) if (F.Error.IsEmpty()) Known.Add(F.Entry.Sha256 + F.OptionsHash, &F);
		for (const auto& F : Files) Paths.Add(URailwayGeoDataSettings::ResolveDataRoot(F.DataRoot) / F.Entry.RelativePath);
		Phase = EPhase::Index;
	}

	void Index()
	{
		auto& M = *Manifest;
		const double Start = FPlatformTime::Seconds();
		if (NextFile < Files.Num())
		{
			// Bounded read-ahead. The decoded size is unknown before reading, so assume compressed input.
			const int32 First = NextFile;
			const int64 SourceBudget = int64(Options.SourceBudgetMiB) << 20;
			int64 Bytes = 0;
			while (NextFile < Files.Num() && NextFile - First < FMath::Min(WorkerCount(Options), 8))
			{
				const int64 Size = FMath::Max<int64>(0, IFileManager::Get().FileSize(*Paths[NextFile])) * 6;
				if (NextFile > First && Bytes + Size > SourceBudget) break;
				Bytes += Size;
				++NextFile;
			}
			FThreadSafeCounter Decoded;
			ParallelFor(NextFile - First, [&](int32 K)
			{
				bool bDecoded = false;
				InspectFile(Paths[First + K], M.SourceSets[Files[First + K].SourceSet], Known, Files[First + K], bDecoded);
				if (bDecoded) Decoded.Increment();
			}, EParallelForFlags::Unbalanced);
			Stats.FilesDecoded += Decoded.GetValue();
			Stats.IndexSeconds += FPlatformTime::Seconds() - Start;
			if (NextFile < Files.Num()) return;
		}
		TSet<FString> Unique;
		for (auto& F : Files)
		{
			if (!F.Error.IsEmpty()) continue;
			bool bDuplicate = false;
			Unique.Add(F.Entry.Sha256, &bDuplicate);
			if (bDuplicate) F.Error = DuplicateFile;
		}
		M.SourcesHash.Reset(); // set again when index and assignment are complete
		M.Files = MoveTemp(Files);
		for (const auto& F : M.Files)
		{
			if (F.Error.IsEmpty()) continue;
			++Unusable;
			M.Diagnostics.Add(FString::Printf(TEXT("File %s: %s"), *URailwayGeoDataSettings::Redacted(F.DataRoot, F.Entry.RelativePath), *F.Error));
		}
		FString Error;
		for (int32 S = 0; S < M.SourceSets.Num(); ++S)
			if (!ValidateSet(M, S, Error)) M.Diagnostics.Add(TEXT("Generation blocked. ") + Error);
		Stats.FilesReused = M.Files.Num() - Stats.FilesDecoded;
		Phase = EPhase::Assign;
	}

	/** Spatial assignment by georeferencing, then the list of tiles whose inputs changed. */
	void AssignFiles()
	{
		auto& M = *Manifest;
		const double Start = FPlatformTime::Seconds();
		TArray<TArray<FString>> Sources;
		FString Error;
		if (!Assign(M, *Geo, Sources, Error)) return Fail(Error);
		Stats.AssignSeconds = FPlatformTime::Seconds() - Start;
		M.SourcesHash = SourcesHash(M);
		TMap<FString, const FRailwayTerrainSourceFile*> ByHash;
		for (const auto& F : M.Files) if (F.Error.IsEmpty()) ByHash.Add(F.Entry.Sha256, &F);
		for (int32 T = 0; T < M.Tiles.Num(); ++T)
		{
			auto& Tile = M.Tiles[T];
			Hashes.Add(InputHash(M, OriginHash, Geo->VerticalCrs, Tile, Sources[T], ByHash));
			if (Tile.InputHash == Hashes[T] && Tile.Coverage != ERailwayTileCoverage::Unknown) { ++Stats.TilesReused; continue; }
			Tile.Sources = Sources[T];
			Tile.InputHash.Reset();
			Tile.Coverage = ERailwayTileCoverage::Unknown;
			Pending.Add(T);
		}
		// Neighbouring tiles share files: walk bands of four rows so that few files stay decoded.
		Pending.Sort([&](int32 A, int32 B)
		{
			const FIntPoint KA = M.Tiles[A].Key, KB = M.Tiles[B].Key;
			const int32 BA = FMath::FloorToInt32(KA.Y / 4.0), BB = FMath::FloorToInt32(KB.Y / 4.0);
			return BA != BB ? BA < BB : KA.X != KB.X ? KA.X < KB.X : KA.Y < KB.Y;
		});
		Evaluator = MakeUnique<FEvaluator>(M, *Geo, Options);
		Phase = EPhase::Tiles;
		if (Pending.IsEmpty()) Finish();
	}

	void NextCoverage()
	{
		auto& M = *Manifest;
		const double Start = FPlatformTime::Seconds();
		const int32 Index = Pending[NextTile++];
		auto& Tile = M.Tiles[Index];
		Tile.Diagnostics.Reset();
		FRasterGrid Grid;
		FString Error;
		if (!Evaluator->Evaluate(Tile, Grid, Tile.Diagnostics, Error)) Tile.Diagnostics.Add(Error); // stays "not analysed" and blocks generation
		else
		{
			ApplyGrid(Tile, Grid);
			Tile.InputHash = Hashes[Index];
			if (Tile.ValidSamples && !WriteCache(CacheFile(M, Tile.InputHash), Grid))
				Tile.Diagnostics.Add(TEXT("The local tile cache could not be written; heights are resampled again for the Landscape."));
			++Stats.TilesEvaluated;
		}
		Stats.AnalyzeSeconds += FPlatformTime::Seconds() - Start;
		if (NextTile == Pending.Num()) Finish();
	}

	void Finish()
	{
		auto& M = *Manifest;
		Phase = EPhase::Done;
		Stats.PeakSourceBytes = Evaluator->PeakBytes;
		Evaluator.Reset();
		M.MarkPackageDirty();
		if (!bCancelled)
		{
			// Drop cache files that no tile refers to any more.
			TSet<FString> Used;
			for (const auto& T : M.Tiles) Used.Add(T.InputHash + TEXT(".tile"));
			TArray<FString> Present;
			const FString Folder = FPaths::GetPath(CacheFile(M, TEXT("x")));
			IFileManager::Get().FindFiles(Present, *(Folder / TEXT("*.tile")), true, false);
			for (const FString& Name : Present) if (!Used.Contains(Name)) IFileManager::Get().Delete(*(Folder / Name), false, false, true);
		}
		int32 Full = 0, Partial = 0, Missing = 0, Unknown = 0;
		for (const auto& T : M.Tiles)
		{
			Full += T.Coverage == ERailwayTileCoverage::Full;
			Partial += T.Coverage == ERailwayTileCoverage::Partial;
			Missing += T.Coverage == ERailwayTileCoverage::Missing;
			Unknown += T.Coverage == ERailwayTileCoverage::Unknown;
		}
		Report += FString::Printf(TEXT("%d elevation file(s): %d decoded, %d reused, %d not usable (%.2f s). Assignment %.3f s.\n"),
			M.Files.Num(), Stats.FilesDecoded, Stats.FilesReused, Unusable, Stats.IndexSeconds, Stats.AssignSeconds);
		Report += FString::Printf(TEXT("Coverage: %d full, %d partial, %d missing, %d not analysed. %d tile(s) resampled, %d unchanged (%.2f s, up to %lld MiB of decoded files).\n"),
			Full, Partial, Missing, Unknown, Stats.TilesEvaluated, Stats.TilesReused, Stats.AnalyzeSeconds, Stats.PeakSourceBytes >> 20);
		for (const FString& D : M.Diagnostics) Report += D + TEXT("\n");
		for (const auto& T : M.Tiles)
			if (T.Coverage != ERailwayTileCoverage::Full || !T.Diagnostics.IsEmpty()) Report += FRailwayTerrainCorridorService::DescribeTile(M, T) + TEXT("\n");
		if (bCancelled) Report += TEXT("Cancelled. Finished tiles are kept; analyse again to continue.\n");
		bSucceeded = !bCancelled && !Unknown;
	}
};

FRailwayCorridorAnalysis::FRailwayCorridorAnalysis(URailwayTerrainCorridorAsset& Manifest, const URailwayGeoDefinition& Geo, FName RouteId,
	const FRailwayCorridorLandscapeOptions& Options) : State(MakeUnique<FState>(Manifest, Geo, RouteId, Options)) {}
FRailwayCorridorAnalysis::~FRailwayCorridorAnalysis() = default;

bool FRailwayCorridorAnalysis::Step()
{
	check(IsInGameThread());
	switch (State->Phase)
	{
	case FState::EPhase::Plan: State->Plan(); break;
	case FState::EPhase::Index: State->Index(); break;
	case FState::EPhase::Assign: State->AssignFiles(); break;
	case FState::EPhase::Tiles: State->NextCoverage(); break;
	default: break;
	}
	return !IsFinished();
}

void FRailwayCorridorAnalysis::Cancel()
{
	if (IsFinished()) return;
	State->bCancelled = true;
	if (State->Phase == FState::EPhase::Tiles) State->Finish();
	else State->Fail(TEXT("Cancelled. The previous file index is unchanged."));
}

bool FRailwayCorridorAnalysis::IsFinished() const { return State->Phase == FState::EPhase::Done; }
bool FRailwayCorridorAnalysis::Succeeded() const { return State->bSucceeded; }
bool FRailwayCorridorAnalysis::WasCancelled() const { return State->bCancelled; }
const FString& FRailwayCorridorAnalysis::Report() const { return State->Report; }
const FRailwayCorridorStats& FRailwayCorridorAnalysis::Stats() const { return State->Stats; }

double FRailwayCorridorAnalysis::Fraction() const
{
	return IsFinished() ? 1 : State->Phase == FState::EPhase::Index ? 0.3 * State->NextFile / FMath::Max(1, State->Files.Num())
		: State->Phase == FState::EPhase::Tiles ? 0.3 + 0.7 * State->NextTile / State->Pending.Num() : State->Phase == FState::EPhase::Assign ? 0.3 : 0;
}

FString FRailwayCorridorAnalysis::What() const
{
	if (State->Phase == FState::EPhase::Index && !State->Files.IsEmpty())
		return FString::Printf(TEXT("Indexing elevation file %d of %d"), FMath::Min(State->NextFile + 1, State->Files.Num()), State->Files.Num());
	if (State->Phase == FState::EPhase::Tiles)
		return FString::Printf(TEXT("Coverage of tile %s (%d of %d)"), *State->Manifest->Tiles[State->Pending[State->NextTile]].TileId, State->NextTile + 1, State->Pending.Num());
	return {}; // too short to be shown
}

bool FRailwayTerrainCorridorService::Analyze(const FRailwayCorridorRequest& Q, UWorld* World, const FRailwayCorridorProgress& Progress,
	FString& Report, FRailwayCorridorStats* OutStats)
{
	FContext C;
	if (!Resolve(Q, World, C, Report)) return false;
	FRailwayCorridorAnalysis Analysis(*C.Manifest, *C.Geo, C.Route->DefinitionId, Q.Options);
	while (!Analysis.IsFinished())
	{
		const FString What = Analysis.What();
		if (!What.IsEmpty() && Progress && !Progress(Analysis.Fraction(), What)) Analysis.Cancel();
		else Analysis.Step();
	}
	Report = Analysis.Report();
	if (OutStats) *OutStats = Analysis.Stats();
	return Analysis.Succeeded();
}

FRailwayElevationProbe FRailwayTerrainCorridorService::ProbeFile(const FRailwayTerrainSourceFile& Listed, const FRailwayTerrainSourceSet& Set,
	const TArray<FRailwayElevationProbe>& Known)
{
	TMap<FString, const FRailwayTerrainSourceFile*> Usable;
	for (const auto& P : Known) if (P.File.Error.IsEmpty()) Usable.Add(P.File.Entry.Sha256 + P.File.OptionsHash, &P.File);
	FRailwayElevationProbe Probe;
	Probe.File = Listed;
	InspectFile(URailwayGeoDataSettings::ResolveDataRoot(Listed.DataRoot) / Listed.Entry.RelativePath, Set, Usable, Probe.File, Probe.bDecoded, &Probe);
	if (Probe.bDecoded || !Probe.File.Error.IsEmpty()) return Probe;
	const auto* Same = Known.FindByPredicate([&Probe](const auto& P) { return P.File.Error.IsEmpty() && P.File.Entry.Sha256 == Probe.File.Entry.Sha256; });
	Probe.Format = Same->Format;
	Probe.EmbeddedHorizontal = Same->EmbeddedHorizontal;
	Probe.EmbeddedVertical = Same->EmbeddedVertical;
	Probe.NoData = Same->NoData;
	return Probe;
}

bool FRailwayTerrainCorridorService::ListSourceFiles(const URailwayTerrainCorridorAsset& Manifest, TArray<FRailwayTerrainSourceFile>& Out, FString& Error)
{
	TArray<FString> Notes;
	return ListFiles(Manifest, Out, Notes, Error);
}

bool FRailwayTerrainCorridorService::IsDuplicate(const FRailwayTerrainSourceFile& File) { return File.Error == DuplicateFile; }

bool FRailwayTerrainCorridorService::IsCurrent(const URailwayTerrainCorridorAsset& M, const URailwayGeoDefinition& Geo)
{
	const FString OriginHash = Geo.ComputeOriginGroupHash();
	return M.OriginGroupHash == OriginHash && M.PlanHash == PlanHash(M, OriginHash) && M.SourcesHash == SourcesHash(M);
}

FString FRailwayTerrainCorridorService::CacheFolder(FName RouteId)
{
	FString Name = FPaths::MakeValidFileName(RouteId.ToString(), '_');
	Name.ReplaceCharInline('.', '_'); // never a parent folder: the cache is deleted with its content
	return FPaths::ProjectSavedDir() / TEXT("RailwayGeo/TileCache") / Name;
}

/** Reads only its arguments and files, so it can run on every thread as long as nobody changes the two objects. */
static bool LoadAnalysed(const URailwayTerrainCorridorAsset& M, const URailwayGeoDefinition& Geo, int32 Index, const FRailwayCorridorLandscapeOptions& Options,
	const FFixedPaths* Paths, FRasterGrid& Out, FString& Error)
{
	if (!M.Tiles.IsValidIndex(Index) || M.Tiles[Index].InputHash.IsEmpty()) { Error = TEXT("Analyse the coverage first."); return false; }
	const auto& Tile = M.Tiles[Index];
	if (ReadCache(CacheFile(M, Tile.InputHash), Tile, Out)) return true;
	FEvaluator Evaluator(M, Geo, Options, Paths);
	TArray<FString> Ignored;
	if (!Evaluator.Evaluate(Tile, Out, Ignored, Error)) return false;
	if (HashGrid(Out) != Tile.ContentHash) { Error = TEXT("Resampled heights differ from the analysis. Analyse the coverage again."); return false; }
	WriteCache(CacheFile(M, Tile.InputHash), Out);
	return true;
}

bool FRailwayTerrainCorridorService::LoadTile(const URailwayTerrainCorridorAsset& M, const URailwayGeoDefinition& Geo, int32 Index,
	const FRailwayCorridorLandscapeOptions& Options, FRasterGrid& Out, FString& Error)
{
	if (M.Tiles.IsValidIndex(Index) && M.SourcesHash != SourcesHash(M)) { Error = TEXT("The elevation source sets changed. Analyse the coverage again."); return false; }
	return LoadAnalysed(M, Geo, Index, Options, nullptr, Out, Error);
}

struct FRailwayTileReader::FData
{
	TStrongObjectPtr<URailwayTerrainCorridorAsset> Manifest;
	TStrongObjectPtr<URailwayGeoDefinition> Geo;
	FFixedPaths Paths;
};

TSharedPtr<const FRailwayTileReader> FRailwayTileReader::Make(const URailwayTerrainCorridorAsset& M, const URailwayGeoDefinition& Geo, FString& Error)
{
	check(IsInGameThread());
	if (M.SourcesHash != SourcesHash(M)) { Error = TEXT("The elevation source sets changed. Analyse the coverage again."); return nullptr; }
	const TSharedRef<FRailwayTileReader> Reader = MakeShareable(new FRailwayTileReader);
	Reader->Data = MakeUnique<FData>();
	Reader->Data->Manifest.Reset(DuplicateObject<URailwayTerrainCorridorAsset>(&M, GetTransientPackage()));
	Reader->Data->Geo.Reset(DuplicateObject<URailwayGeoDefinition>(&Geo, GetTransientPackage()));
	// A copy of an asset keeps the flags that protect it from the garbage collector.
	for (UObject* Copy : {static_cast<UObject*>(Reader->Data->Manifest.Get()), static_cast<UObject*>(Reader->Data->Geo.Get())})
	{
		Copy->ClearFlags(RF_Public | RF_Standalone | RF_Transactional);
		Copy->SetFlags(RF_Transient);
	}
	for (const auto& File : M.Files)
		if (!Reader->Data->Paths.Roots.Contains(File.DataRoot)) Reader->Data->Paths.Roots.Add(File.DataRoot, URailwayGeoDataSettings::ResolveDataRoot(File.DataRoot));
	for (const auto& Set : M.SourceSets) Reader->Data->Paths.Geoids.Add(GeoidPath(Set));
	return Reader;
}

bool FRailwayTileReader::Has(int32 Index, const FString& ContentHash) const
{
	return Data->Manifest->Tiles.IsValidIndex(Index) && Data->Manifest->Tiles[Index].ContentHash == ContentHash;
}

FRailwayTileReader::FRailwayTileReader() = default;
FRailwayTileReader::~FRailwayTileReader() = default;

bool FRailwayTileReader::Load(int32 Index, const FRailwayCorridorLandscapeOptions& Options, FRasterGrid& Out, FString& Error) const
{
	return LoadAnalysed(*Data->Manifest, *Data->Geo, Index, Options, &Data->Paths, Out, Error);
}

bool FRailwayTerrainCorridorService::CheckOptions(const FRailwayCorridorLandscapeOptions& Options, FString& Error) { return CheckLayout(Options, Error); }

void FRailwayTerrainCorridorService::EstimateCost(const FRailwayCorridorLandscapeOptions& Options, FRailwayCorridorEstimate& Out)
{
	const auto Spec = Layout(Options);
	const int64 PerAxis = TerrainTileQuads / Spec.BlockQuads();
	const int64 VerticesPerTile = PerAxis * PerAxis * FMath::Square<int64>(Spec.BlockQuads() + 1);
	const uint64 PerTile = uint64(VerticesPerTile) * PeakBytesPerVertex;
	Out.Vertices = VerticesPerTile * Out.TilesToGenerate;
	Out.TilesPerBatch = int32(FMath::Min<uint64>((uint64(Options.LandscapeBudgetMiB) << 20) / PerTile, 64));
	if (Options.bKeepLoaded) Out.TilesPerBatch = FMath::Min(Out.TilesPerBatch, 1);
	Out.UnboundedPeakBytes = PerTile * Out.TilesToGenerate;
	Out.PeakLandscapeBytes = Options.bKeepLoaded ? Out.UnboundedPeakBytes : PerTile * FMath::Min(Out.TilesPerBatch, Out.TilesToGenerate);
	Out.Seconds = SecondsPerTile * Out.TilesToGenerate;
}

bool FRailwayTerrainCorridorService::Estimate(const FRailwayCorridorRequest& Q, UWorld* World, FRailwayCorridorEstimate& Out, FString& Report)
{
	Out = FRailwayCorridorEstimate();
	FContext C;
	FString Footprint;
	if (!Resolve(Q, World, C, Report) || !CheckLayout(Q.Options, Report) || !FootprintHash(Q.Options, Footprint, Report)) return false;
	FExpected E(Q.Options, C.OriginHash, Footprint);
	const auto& M = *C.Manifest;
	if (M.Tiles.IsEmpty()) { Report = TEXT("Plan the corridor tiles first."); return false; }
	const auto* Registry = World->GetSubsystem<URailwayGeoSubsystem>();
	const auto Existing = FRailwayLandscapeGenerator::FindBlocks(World, C.Route->DefinitionId);
	const auto Blocks = MapBlocks(Existing);
	bool bNewZ = false;
	FString ZError;
	const bool bZ = ChooseZ(M, Existing, Q.Options.VerticalHeadroomMeters, E.Z, bNewZ, ZError);
	int32 Foreign = 0;
	for (int32 T = 0; T < M.Tiles.Num(); ++T)
	{
		const auto& Tile = M.Tiles[T];
		Out.TilesFull += Tile.Coverage == ERailwayTileCoverage::Full;
		Out.TilesPartial += Tile.Coverage == ERailwayTileCoverage::Partial;
		Out.TilesMissing += Tile.Coverage == ERailwayTileCoverage::Missing;
		Out.TilesUnknown += Tile.Coverage == ERailwayTileCoverage::Unknown;
		if (Tile.Coverage == ERailwayTileCoverage::Missing) continue;
		if (bZ && Tile.Coverage != ERailwayTileCoverage::Unknown && TileUnchanged(Tile, Blocks, E, *Registry)) ++Out.TilesUnchanged;
		else
		{
			++Out.TilesToGenerate;
			if (!bZ || BlocksInTile(Tile, Existing).IsEmpty()) continue;
			Out.UpdatedTiles.Add(Tile.TileId);
			// The same rule as Generate: a block that grows because more data are available is replaced too.
			FLandscapePlan Plan;
			const bool bPartial = Tile.Coverage == ERailwayTileCoverage::Partial;
			if (bPartial)
			{
				FRasterGrid Grid;
				FString Ignored;
				if (LoadTile(M, *C.Geo, T, Q.Options, Grid, Ignored)) PlanTile(Grid, E, Q.Options.NoData, Plan, Ignored);
			}
			Foreign += Classify(Tile, bPartial ? &Plan : nullptr, Existing, E, *Registry).Replaced;
		}
	}
	Out.BlocksReplaced = Foreign;
	EstimateCost(Q.Options, Out);
	Report = FString::Printf(TEXT("Tiles: %d full, %d partial, %d missing, %d not analysed. To generate: %d, unchanged: %d.\n"),
		Out.TilesFull, Out.TilesPartial, Out.TilesMissing, Out.TilesUnknown, Out.TilesToGenerate, Out.TilesUnchanged);
	Report += FString::Printf(TEXT("%.1f million vertices, %d tile(s) per batch, about %.1f GiB peak Landscape memory (%.1f GiB without batches).\n"),
		Out.Vertices / 1.0e6, Out.TilesPerBatch, Out.PeakLandscapeBytes / 1073741824.0, Out.UnboundedPeakBytes / 1073741824.0);
	Report += FString::Printf(TEXT("About %.0f s generation time, extrapolated from the 005.8 reference measurement; other machines differ.\n"), Out.Seconds);
	if (bZ) Report += FString::Printf(TEXT("Seam group: Location.Z %.3f m, Scale.Z %.4f, height step %.3f cm%s\n"), E.Z.LocationZM, E.Z.ScaleZ,
		E.Z.StepCm(), bNewZ ? TEXT(". The existing blocks use another Z range and must be replaced (Confirm Layout Change).") : TEXT("."));
	else Report += ZError + TEXT("\n");
	if (Foreign) Report += FString::Printf(TEXT("%d existing block(s) have another layout or Z range and must be replaced (Confirm Layout Change).\n"), Foreign);
	if (M.SourcesHash != SourcesHash(M)) Report += TEXT("The elevation source sets changed. Analyse the coverage before generating.\n");
	if (Out.TilesPerBatch < 1)
	{
		Report += TEXT("The Landscape budget is smaller than one tile.\n");
		return false;
	}
	return true;
}

bool FRailwayTerrainCorridorService::ConfigureStreaming(UWorld* World, const FRailwayCorridorLandscapeOptions& O, FString& Report)
{
	if (O.RuntimeGrid.IsNone() && O.LoadingRangeMeters <= 0) return true;
	auto* Partition = World ? World->GetWorldPartition() : nullptr;
	auto* Hash = Partition ? Cast<UWorldPartitionRuntimeHashSet>(Partition->RuntimeHash) : nullptr;
	if (!Hash)
	{
		Report += TEXT("This level has no Runtime Hash Set. Set the grid and loading range in World Settings > World Partition.\n");
		return false;
	}
	const auto Names = Hash->GetRuntimePartitionNames();
	const FName Name = O.RuntimeGrid.IsNone() && !Names.IsEmpty() ? Names[0] : O.RuntimeGrid;
	URuntimePartition* Grid = Hash->GetRuntimePartition(Name);
	if (!Grid)
	{
		FText Why;
		if (!Hash->CanAddRuntimePartition(Name, URuntimePartitionLHGrid::StaticClass(), Why))
		{
			Report += TEXT("Runtime grid: ") + Why.ToString() + TEXT("\n");
			return false;
		}
		Grid = Hash->AddRuntimePartition(Name, URuntimePartitionLHGrid::StaticClass());
		if (!Grid) { Report += TEXT("The runtime grid could not be added.\n"); return false; }
		World->GetPackage()->MarkPackageDirty();
	}
	const int32 Range = FMath::RoundToInt32(FMath::Min(O.LoadingRangeMeters, 100000.0) * 100);
	if (Range > 0 && Grid->LoadingRange != Range)
	{
		Grid->Modify();
		Grid->LoadingRange = Range;
		Hash->OnRuntimePartitionChanged(Grid);
		World->GetPackage()->MarkPackageDirty();
	}
	Report += FString::Printf(TEXT("World Partition runtime grid %s: loading range %.0f m.%s\n"), *Name.ToString(), Grid->LoadingRange / 100.0,
		World->GetPackage()->IsDirty() ? TEXT(" Save the level to keep this setting.") : TEXT(""));
	return true;
}

bool FRailwayTerrainCorridorService::Generate(const FRailwayCorridorRequest& Q, UWorld* World, const FRailwayCorridorProgress& Progress,
	FString& Report, FRailwayCorridorStats* OutStats)
{
	FRailwayCorridorStats Local;
	auto& Stats = OutStats ? *OutStats : Local;
	FContext C;
	FRailwayCorridorEstimate Cost;
	if (!Resolve(Q, World, C, Report)) return false;
	auto& M = *C.Manifest;
	auto Fail = [&](const FString& Why) { Report = Why + TEXT("\n"); return false; };
	if (!World->GetWorldPartition() || !World->GetWorldPartition()->IsStreamingEnabled())
		return Fail(TEXT("Corridor terrain needs a World Partition level with streaming enabled."));
	if (FPackageName::IsTempPackage(World->GetPackage()->GetName())) return Fail(TEXT("Save the level under /Game first."));
	if (M.Tiles.IsEmpty() || M.PlanHash != PlanHash(M, C.OriginHash)) return Fail(TEXT("The corridor changed. Plan the tiles and analyse the coverage first."));
	if (!Estimate(Q, World, Cost, Report)) return false;
	if (Cost.TilesUnknown) return Fail(FString::Printf(TEXT("%d tile(s) are not analysed. Analyse the coverage first."), Cost.TilesUnknown));
	FString Error;
	if (M.SourceSets.IsEmpty()) return Fail(TEXT("Refused. The manifest has no elevation source set."));
	for (int32 S = 0; S < M.SourceSets.Num(); ++S) if (!ValidateSet(M, S, Error)) return Fail(TEXT("Refused. ") + Error);
	if (M.SourcesHash != SourcesHash(M)) return Fail(TEXT("Refused. The elevation source sets changed. Analyse the coverage again."));
	if (Q.Options.NoData == ERailwayLandscapeNoData::Refuse && Cost.TilesPartial + Cost.TilesMissing)
	{
		Report = FString::Printf(TEXT("Refused: %d tile(s) have incomplete and %d have no elevation data. Add data, or choose Skip Incomplete Blocks or Clip To Valid Data.\n"),
			Cost.TilesPartial, Cost.TilesMissing);
		for (const auto& T : M.Tiles) if (T.Coverage != ERailwayTileCoverage::Full) Report += DescribeTile(M, T) + TEXT("\n");
		return false;
	}
	auto* Registry = World->GetSubsystem<URailwayGeoSubsystem>();
	const auto Existing = FRailwayLandscapeGenerator::FindBlocks(World, C.Route->DefinitionId);
	FString Footprint;
	if (!FootprintHash(Q.Options, Footprint, Error)) return Fail(Error);
	FExpected E(Q.Options, C.OriginHash, Footprint);
	bool bNewZ = false;
	if (!ChooseZ(M, Existing, Q.Options.VerticalHeadroomMeters, E.Z, bNewZ, Error)) return Fail(Error);
	if (bNewZ && !Q.Options.bConfirmLayoutChange)
		return Fail(TEXT("Refused: the new heights exceed the Landscape Z range of the existing blocks. Enable Confirm Layout Change to replace them; artist height layers are resampled, other content is lost."));
	FString Notes;
	if (!ConfigureStreaming(World, Q.Options, Notes)) return Fail(Notes);

	// Tiles to do. Blocks that already match are recognised from their records without loading them.
	const auto BlockMap = MapBlocks(Existing);
	if (!Q.Options.bConfirmLayoutChange)
	{
		int32 Replaced = 0;
		for (int32 T = 0; T < M.Tiles.Num(); ++T)
		{
			const auto& Tile = M.Tiles[T];
			if (Tile.Coverage == ERailwayTileCoverage::Missing || BlocksInTile(Tile, Existing).IsEmpty() || TileUnchanged(Tile, BlockMap, E, *Registry)) continue;
			FLandscapePlan Plan;
			const bool bPartial = Tile.Coverage == ERailwayTileCoverage::Partial;
			if (bPartial)
			{
				FRasterGrid Grid;
				FString Why;
				if (!LoadTile(M, *C.Geo, T, Q.Options, Grid, Error)) return Fail(Error);
				PlanTile(Grid, E, Q.Options.NoData, Plan, Why);
			}
			Replaced += Classify(Tile, bPartial ? &Plan : nullptr, Existing, E, *Registry).Replaced;
		}
		if (Replaced)
			return Fail(FString::Printf(TEXT("Refused: %d existing block(s) have another layout, Z range or size. Use the previous settings, or enable Confirm Layout Change to replace them; artist height layers are resampled, weightmaps, splines and foliage are lost."), Replaced));
	}
	M.Modify();
	TArray<int32> Pending;
	TMap<int32, int32> Kept; // tile index: blocks whose source data are gone
	for (int32 T = 0; T < M.Tiles.Num(); ++T)
	{
		auto& Tile = M.Tiles[T];
		const int32 Present = BlocksInTile(Tile, Existing).Num();
		if (Tile.Coverage == ERailwayTileCoverage::Missing)
		{
			if (Present) Kept.Add(T, Present);
			Tile.Generation = Present ? ERailwayTileGeneration::OutOfDate : ERailwayTileGeneration::Skipped;
			++Stats.TilesSkipped;
			continue;
		}
		TArray<FIntPoint> Keys;
		if (TileUnchanged(Tile, BlockMap, E, *Registry, &Keys))
		{
			if (Present > Keys.Num()) Kept.Add(T, Present - Keys.Num());
			Tile.Generation = Present > Keys.Num() ? ERailwayTileGeneration::OutOfDate
				: Keys.IsEmpty() ? ERailwayTileGeneration::Skipped : ERailwayTileGeneration::Generated;
			++(Keys.IsEmpty() ? Stats.TilesSkipped : Stats.TilesUnchanged);
			Tile.Blocks = MoveTemp(Keys);
		}
		else Pending.Add(T);
	}
	M.bHasSeamZ = true;
	M.SeamLocationZMeters = E.Z.LocationZM;
	M.SeamScaleZ = E.Z.ScaleZ;
	M.MarkPackageDirty();

	auto Physical = [&]
	{
		const uint64 Used = FPlatformMemory::GetStats().UsedPhysical;
		Stats.MaxPhysicalBytes = FMath::Max(Stats.MaxPhysicalBytes, Used);
		return Used;
	};
	Stats.StartPhysicalBytes = Physical();
	TArray<TWeakObjectPtr<ALandscape>> Batch;
	TArray<int32> BatchTiles;
	int32 Restored = 0;
	TArray<FString> Losses;
	auto Flush = [&]() -> bool
	{
		bool bOk = true;
		if (!BatchTiles.IsEmpty())
		{
			const double SaveStart = FPlatformTime::Seconds();
			TArray<ALandscape*> Blocks;
			for (const auto& Weak : Batch) if (ALandscape* L = Weak.Get()) Blocks.Add(L);
			Stats.MaxLoadedBlocks = FMath::Max(Stats.MaxLoadedBlocks, Blocks.Num());
			bOk = FRailwayLandscapeGenerator::SaveBlocks(World, Blocks, !Q.Options.bKeepLoaded, Error);
			for (const int32 T : BatchTiles) M.Tiles[T].Generation = !bOk ? ERailwayTileGeneration::Failed
				: Kept.Contains(T) ? ERailwayTileGeneration::OutOfDate : ERailwayTileGeneration::Generated;
			Batch.Reset();
			BatchTiles.Reset();
			Physical();
			if (!Q.Options.bKeepLoaded) CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
			ReleaseRenderMemory();
			Stats.RetainedPhysicalBytes = Physical();
			++Stats.Batches;
			Stats.SaveSeconds += FPlatformTime::Seconds() - SaveStart;
		}
		FString ManifestError;
		if (!SaveManifest(M, ManifestError)) { Error = bOk ? ManifestError : Error + TEXT(" ") + ManifestError; bOk = false; }
		return bOk;
	};
	auto Summary = [&](const FString& End)
	{
		Report = FString::Printf(TEXT("%d tile(s) generated in %d batch(es), %d unchanged, %d without data. Generation %.1f s, saving %.1f s.\n"),
			Stats.TilesGenerated, Stats.Batches, Stats.TilesUnchanged, Stats.TilesSkipped, Stats.GenerateSeconds, Stats.SaveSeconds);
		Report += FString::Printf(TEXT("At most %d Landscape block(s) held at once, editor memory %.1f GiB before, %.1f GiB at most, %.1f GiB after the last batch.\n"),
			Stats.MaxLoadedBlocks, Stats.StartPhysicalBytes / 1073741824.0, Stats.MaxPhysicalBytes / 1073741824.0, Stats.RetainedPhysicalBytes / 1073741824.0);
		if (Restored) Report += FString::Printf(TEXT("%d artist layer(s) resampled to the new layout.\n"), Restored);
		for (const FString& Loss : Losses) Report += TEXT("Loss: ") + Loss + TEXT("\n");
		for (const auto& Pair : Kept)
			Report += FString::Printf(TEXT("Warning: tile %s keeps %d Landscape block(s) with older heights, because their elevation data are missing or incomplete now.\n"),
				*M.Tiles[Pair.Key].TileId, Pair.Value);
		Report += Notes + End;
	};
	const int32 Limit = Q.Options.MaxTilesPerRun > 0 ? Q.Options.MaxTilesPerRun : MAX_int32;
	for (int32 K = 0; K < Pending.Num(); ++K)
	{
		auto& Tile = M.Tiles[Pending[K]];
		const bool bLimit = Stats.TilesGenerated >= Limit;
		if (bLimit || (Progress && !Progress(double(K) / Pending.Num(), FString::Printf(TEXT("Landscape for tile %s (%d of %d)"), *Tile.TileId, K + 1, Pending.Num()))))
		{
			Stats.TilesRemaining = Pending.Num() - K;
			const bool bSaved = Flush();
			Summary(FString::Printf(TEXT("%s %d tile(s) remain; generate again to continue.%s\n"), bLimit ? TEXT("Run limit reached.") : TEXT("Cancelled."),
				Pending.Num() - K, bSaved ? TEXT("") : *(TEXT(" Saving failed: ") + Error)));
			return bLimit && bSaved;
		}
		const double TileStart = FPlatformTime::Seconds();
		FRailwayLandscapeSource Source;
		Source.Name = Tile.TileId;
		Source.ContentHash = Tile.ContentHash;
		Source.Z = E.Z;
		Source.RuntimeGrid = Q.Options.RuntimeGrid;
		bool bOk = LoadTile(M, *C.Geo, Pending[K], Q.Options, Source.Grid, Error);
		Tile.Diagnostics.RemoveAll([](const FString& D) { return D.StartsWith(TEXT("Landscape: ")); });
		const bool bPartial = Tile.Coverage == ERailwayTileCoverage::Partial;
		FTileWork Work;
		if (bOk && bPartial)
		{
			FLandscapePlan Trial;
			FString Why;
			const bool bPlanned = PlanTile(Source.Grid, E, Q.Options.NoData, Trial, Why);
			// Earlier batches may have replaced blocks: always look at the current level.
			Work = Classify(Tile, &Trial, FRailwayLandscapeGenerator::FindBlocks(World, C.Route->DefinitionId), E, *Registry);
			if (Work.Kept) Kept.Add(Pending[K], Work.Kept);
			if (!bPlanned)
			{
				const int32 Present = Work.Kept + Work.Replaced;
				if (Present) Kept.Add(Pending[K], Present);
				Tile.Diagnostics.Add(TEXT("Landscape: left out, ") + Why);
				Tile.Generation = Present ? ERailwayTileGeneration::OutOfDate : ERailwayTileGeneration::Skipped;
				Tile.SkippedHash = E.SkipHash(Tile);
				Tile.Blocks.Reset();
				++Stats.TilesSkipped;
				continue;
			}
			Tile.Diagnostics.Add(FString::Printf(TEXT("Landscape: %d incomplete block(s) left out, %d component(s) clipped, %lld valid samples not covered"),
				Trial.SkippedIncompleteBlocks, Trial.ClippedComponents, Trial.UncoveredValid));
		}
		else if (bOk) Work = Classify(Tile, nullptr, FRailwayLandscapeGenerator::FindBlocks(World, C.Route->DefinitionId), E, *Registry);
		FRailwayLandscapeRequest R;
		R.Anchor = Q.Anchor;
		R.QuadsPerSection = Q.Options.QuadsPerSection;
		R.SectionsPerComponent = Q.Options.SectionsPerComponent;
		R.ComponentsPerBlock = Q.Options.ComponentsPerBlock;
		R.WorldPartitionGridSize = Q.Options.WorldPartitionGridSize;
		R.VerticalHeadroomMeters = Q.Options.VerticalHeadroomMeters;
		R.NoData = Q.Options.NoData;
		R.Material = Q.Options.Material;
		R.TrackbedFootprint = Q.Options.TrackbedFootprint;
		R.ClearanceMeters = Q.Options.ClearanceMeters;
		R.BlendWidthMeters = Q.Options.BlendWidthMeters;
		R.bConfirmLayoutChange = Q.Options.bConfirmLayoutChange;
		// Matching blocks are updated in place and additional ones created, so new data never replace a neighbour.
		TArray<TOptional<TSet<FIntPoint>>> Runs;
		if (Work.bWholeTile) Runs.AddDefaulted();
		else for (const auto* Keys : {&Work.InPlace, &Work.New, &Work.Replace}) if (!Keys->IsEmpty()) Runs.Emplace(*Keys);
		TArray<TWeakObjectPtr<ALandscape>> TileBlocks;
		for (int32 Run = 0; bOk && Run < Runs.Num(); ++Run)
		{
			Source.Keys = Runs[Run];
			FRailwayLandscapeResult Result;
			FString TileReport;
			bOk = FRailwayLandscapeGenerator::Generate(R, World, Result, TileReport, &Source);
			if (!bOk) Error = TileReport;
			TileBlocks.Append(Result.Blocks);
			Restored += Result.RestoredArtistLayers;
			Losses.Append(Result.Losses);
		}
		Stats.GenerateSeconds += FPlatformTime::Seconds() - TileStart;
		Physical();
		if (!bOk)
		{
			const FString TileError = Error;
			Stats.TilesRemaining = Pending.Num() - K;
			Tile.Generation = ERailwayTileGeneration::Failed;
			Tile.Diagnostics.Add(TEXT("Landscape: failed, see the report of the last run"));
			const bool bSaved = Flush();
			Summary(FString::Printf(TEXT("Stopped at tile %s. Finished tiles are %s.\n%s\n"), *Tile.TileId, bSaved ? TEXT("saved") : TEXT("NOT saved"), *TileError));
			return false;
		}
		Tile.Blocks.Reset();
		Tile.SkippedHash.Reset();
		for (const auto& Weak : TileBlocks)
		{
			if (ALandscape* L = Weak.Get()) Tile.Blocks.Add(L->FindComponentByClass<URailwayGeoTerrainBlockComponent>()->BlockKey);
			Batch.Add(Weak);
		}
		BatchTiles.Add(Pending[K]);
		++Stats.TilesGenerated;
		if (BatchTiles.Num() >= Cost.TilesPerBatch && !Flush())
		{
			Stats.TilesRemaining = Pending.Num() - K;
			Summary(TEXT("Stopped. ") + Error + TEXT("\n"));
			return false;
		}
	}
	const bool bSaved = Flush();
	Summary(bSaved ? Kept.IsEmpty() ? TEXT("All tiles are up to date and saved.\n") : TEXT("Finished and saved. The tiles named above need more elevation data.\n") : *(Error + TEXT("\n")));
	return bSaved;
}

int32 FRailwayTerrainCorridorService::Draw(const FRailwayCorridorRequest& Q, UWorld* World, float Duration, FString& Report)
{
	FContext C;
	if (!Resolve(Q, World, C, Report)) return 0;
	const auto* Registry = World->GetSubsystem<URailwayGeoSubsystem>();
	const FName Id = C.Route->DefinitionId;
	if (!Registry || !Registry->GetRouteToWorld(Id)) { Report = TEXT("The route anchor is not registered."); return 0; }
	auto Line = [&](FVector2D A, FVector2D B, double Z, FColor Color, float Width)
	{
		const auto P = Registry->RouteToWorldCm(Id, {A.X, A.Y, Z}), R = Registry->RouteToWorldCm(Id, {B.X, B.Y, Z});
		if (P && R) DrawDebugLine(World, *P, *R, Color, Duration <= 0, Duration <= 0 ? -1.f : Duration, 0, Width);
	};
	for (const auto& T : C.Manifest->Tiles)
	{
		const FColor Color = T.Generation == ERailwayTileGeneration::Generated ? FColor(70, 130, 255) : T.Coverage == ERailwayTileCoverage::Full ? FColor::Green :
			T.Coverage == ERailwayTileCoverage::Partial ? FColor::Yellow : T.Coverage == ERailwayTileCoverage::Missing ? FColor::Red : FColor::White;
		const double Z = T.bHasZRange ? T.MaxZ + 5 : 5;
		const FVector2D A = T.MinRouteMeters + FVector2D(4, 4), B = T.MaxRouteMeters - FVector2D(4, 4);
		Line(A, FVector2D(B.X, A.Y), Z, Color, 200);
		Line(FVector2D(B.X, A.Y), B, Z, Color, 200);
		Line(B, FVector2D(A.X, B.Y), Z, Color, 200);
		Line(FVector2D(A.X, B.Y), A, Z, Color, 200);
	}
	Report = FString::Printf(TEXT("%d tiles drawn: green full, yellow partial, red missing, blue generated, white not analysed."), C.Manifest->Tiles.Num());
	return C.Manifest->Tiles.Num();
}
