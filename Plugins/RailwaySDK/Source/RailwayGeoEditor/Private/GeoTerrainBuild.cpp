#include "GeoTerrainBuild.h"
#include "Algo/AllOf.h"
#include "Algo/AnyOf.h"
#include "Algo/Count.h"
#include "Editor.h"
#include "EngineUtils.h"
#include "FileHelpers.h"
#include "GeoLandscapeWriter.h"
#include "GeoRasterOps.h"
#include "GeoUnreal/RailwayGeoSubsystem.h"
#include "GeoUnreal/RailwayGeoTerrainBlockComponent.h"
#include "GeoUnreal/RailwayRouteAnchor.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformFileManager.h"
#include "Landscape.h"
#include "LandscapeStreamingProxy.h"
#include "Materials/Material.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Misc/SecureHash.h"
#include "RailwayDefinitions.h"
#include "WorldPartition/Landscape/LandscapeActorDesc.h"
#include "WorldPartition/WorldPartition.h"
#include "WorldPartition/WorldPartitionActorDescInstance.h"
#include "WorldPartition/WorldPartitionHelpers.h"

#define LOCTEXT_NAMESPACE "RailwayTerrainBuild"

using enum ERailwayGeoDiagnosticSeverity;

TFunction<bool(FName, int32)> FRailwayTerrainBuild::Fault;

namespace
{
constexpr uint64 MiB = 1 << 20;
constexpr int32 TileQuads = 1020;               // GEO-D22
constexpr uint64 DiskPerTile = 8 * MiB;         // Build 006.5: 5.3 MiB with DGM1 heights and no painted layers; the rest is reserve
constexpr uint64 MemoryPerTile = 330 * MiB;     // while a tile is generated, GEO-PB-07
constexpr uint64 MemoryKeptPerTile = 60 * MiB;  // growth of the editor per tile, Build 005.8
constexpr uint64 MemoryReserve = 1024 * MiB;    // for the rest of the editor and the computer
constexpr uint64 DiskReserve = 512 * MiB;
const FName Folders[] = {TEXT("Railway/Terrain"), TEXT("Railway")}; // children first

FString FileOf(const FString& Package) { return FPackageName::LongPackageNameToFilename(Package, FPackageName::GetAssetPackageExtension()); }
URailwayGeoTerrainBlockComponent* RecordOf(const ALandscape* L) { return L ? L->FindComponentByClass<URailwayGeoTerrainBlockComponent>() : nullptr; }
FText Number(int64 Value) { return FText::AsNumber(Value); }
FText Size(uint64 Bytes) { return FText::AsMemory(Bytes, EMemoryUnitStandard::IEC); }

uint64 FreeDisk()
{
	uint64 Whole = 0, Free = 0;
	return FPlatformMisc::GetDiskTotalAndFreeSpace(FPaths::ConvertRelativePathToFull(FPaths::ProjectContentDir()), Whole, Free) ? Free : 0;
}

/** Unsaved packages of the level, without the blocks of a tile whose saving failed: a new run writes them again. */
TArray<FString> UnsavedLevel()
{
	TArray<UPackage*> Packages;
	FEditorFileUtils::GetDirtyWorldPackages(Packages);
	TArray<FString> Names;
	for (const UPackage* Package : Packages) Names.Add(Package->GetName());
	return Names;
}

bool CanCreateIn(const FString& LongPath)
{
	FString Folder = FPackageName::LongPackageNameToFilename(LongPath);
	while (!IFileManager::Get().DirectoryExists(*Folder) && FPaths::GetPath(Folder) != Folder && !Folder.IsEmpty()) Folder = FPaths::GetPath(Folder);
	const FString Probe = Folder / FString::Printf(TEXT("Railway_%s.tmp"), *FGuid::NewGuid().ToString());
	return FFileHelper::SaveStringToFile(TEXT("test"), *Probe) && IFileManager::Get().Delete(*Probe, false, false, true);
}

/** Other Landscapes whose area touches a tile of the corridor. They are never changed. */
int32 CountForeign(UWorld* World, FName RouteId, const URailwayTerrainCorridorAsset& Manifest)
{
	const auto* Registry = World->GetSubsystem<URailwayGeoSubsystem>();
	TSet<FGuid> Own, Other;
	for (const ALandscape* L : FRailwayLandscapeGenerator::FindBlocks(World, RouteId)) Own.Add(L->GetOriginalLandscapeGuid());
	TArray<FBox2D> Tiles;
	for (const auto& Tile : Manifest.Tiles)
	{
		FBox2D Box(ForceInit);
		for (int32 K = 0; K < 4; ++K)
			if (const auto P = Registry->RouteToWorldCm(RouteId, {K & 1 ? Tile.MaxRouteMeters.X : Tile.MinRouteMeters.X, K & 2 ? Tile.MaxRouteMeters.Y : Tile.MinRouteMeters.Y, 0})) Box += FVector2D(*P);
		if (Box.bIsValid) Tiles.Add(Box.ExpandBy(-10));
	}
	const auto Touches = [&Tiles](const FBox& Box) { return Box.IsValid && Tiles.ContainsByPredicate([&Box](const FBox2D& Tile) { return Tile.Intersect(FBox2D(FVector2D(Box.Min), FVector2D(Box.Max))); }); };
	for (TActorIterator<ALandscapeProxy> It(World); It; ++It)
		if (!Own.Contains(It->GetOriginalLandscapeGuid()) && Touches(It->GetComponentsBoundingBox(true))) Other.Add(It->GetOriginalLandscapeGuid());
	if (auto* Partition = World->GetWorldPartition())
	{
		TSet<FString> Orphans;
		for (const auto& Orphan : FRailwayLandscapeGenerator::FindOrphans(World)) Orphans.Add(Orphan.Value);
		FWorldPartitionHelpers::ForEachActorDescInstance<ALandscapeStreamingProxy>(Partition, [&](const FWorldPartitionActorDescInstance* Instance)
		{
			const FGuid Guid = static_cast<const FLandscapeActorDesc*>(Instance->GetActorDesc())->GridGuid;
			if (!Own.Contains(Guid) && !Orphans.Contains(Instance->GetActorPackage().ToString()) && Touches(Instance->GetEditorBounds())) Other.Add(Guid);
			return true;
		});
	}
	return Other.Num();
}
}

FRailwayCorridorLandscapeOptions FRailwayTerrainSettings::Options(bool bGaps) const
{
	FRailwayCorridorLandscapeOptions O;
	O.QuadsPerSection = QuadsPerSection;
	O.SectionsPerComponent = SectionsPerComponent;
	O.ComponentsPerBlock = ComponentsPerBlock;
	O.WorldPartitionGridSize = WorldPartitionGridSize;
	O.VerticalHeadroomMeters = VerticalHeadroomMeters;
	O.NoData = bGaps ? Gaps : ERailwayLandscapeNoData::Refuse;
	O.Material = Material;
	O.RuntimeGrid = RuntimeGrid;
	O.bConfirmLayoutChange = bReplaceBlocks;
	O.MaxTilesPerRun = 1;
	return O;
}

// ------------------------------------------------------------------------------------------------ plan

bool FRailwayTerrainPlan::HasErrors() const { return Issues.ContainsByPredicate([](const auto& I) { return I.Severity == Error; }); }
bool FRailwayTerrainPlan::Has(FName Code) const { return Issues.ContainsByPredicate([Code](const auto& I) { return I.Code == Code; }); }

TArray<FText> FRailwayTerrainPlan::Describe(const FRailwayTerrainSettings& Settings) const
{
	TArray<FText> Lines;
	const int32 Tiles = Cost.TilesFull + Cost.TilesPartial + Cost.TilesMissing + Cost.TilesUnknown, Finished = FMath::Max(0, Cost.TilesUnchanged - TilesLeftOutBefore);
	Lines.Add(FText::Format(LOCTEXT("PlanTiles", "{0} of {1} tiles of 1 km get terrain{2}"), TilesToGenerate() + Finished, Tiles,
		Finished ? FText::Format(LOCTEXT("PlanUnchanged", ", {0} of them are finished already"), Finished) : FText()));
	if (HasGaps())
		Lines.Add(FText::Format(LOCTEXT("PlanGaps", "Elevation data: {0} tiles complete, {1} partly covered, {2} without data"), Cost.TilesFull, Cost.TilesPartial, Cost.TilesMissing));
	if (TilesToGenerate()) Lines.Add(FText::Format(LOCTEXT("PlanActors", "Up to {0} new {0}|plural(one=Landscape,other=Landscapes) with {1} streaming proxies, heights every 1 m"), Landscapes, Proxies));
	if (TilesToGenerate()) Lines.Add(FText::Format(LOCTEXT("PlanResources", "About {0} on disk ({1} free) and {2} memory ({3} free)"), Size(DiskNeeded), Size(DiskFree), Size(MemoryNeeded), Size(MemoryFree)));
	Lines.Add(Settings.Material.IsNull() ? LOCTEXT("PlanNoMaterial", "Material: default of the engine, can be changed later") : FText::Format(LOCTEXT("PlanMaterial", "Material: {0}"), FText::FromString(Settings.Material.GetLongPackageName())));
	return Lines;
}

FString FRailwayTerrainBuild::HashOf(const FString& Package) { return LexToString(FMD5Hash::HashFile(*FileOf(Package))); }

FString FRailwayTerrainBuild::GapKey(const URailwayTerrainCorridorAsset& Manifest, ERailwayLandscapeNoData Strategy)
{
	FString Text;
	for (const auto& Tile : Manifest.Tiles)
		if (Tile.Coverage != ERailwayTileCoverage::Full) Text += FString::Printf(TEXT("%s|%d|%lld|%s;"), *Tile.TileId, int32(Tile.Coverage), Tile.MissingSamples, *Tile.ContentHash);
	return Text.IsEmpty() ? Text : FMD5::HashAnsiString(*(Text + FString::FromInt(int32(Strategy))));
}

FRailwayTerrainSettings FRailwayTerrainBuild::SettingsFor(const URailwayRouteDefinition& Route, UWorld* World)
{
	FRailwayTerrainSettings Out;
	if (const auto* Terrain = Route.Terrain.LoadSynchronous())
	{
		const auto& Saved = Terrain->LandscapeSettings;
		FRailwayTerrainSettings Try;
		Try.QuadsPerSection = Saved.QuadsPerSection;
		Try.SectionsPerComponent = Saved.SectionsPerComponent;
		Try.ComponentsPerBlock = Saved.ComponentsPerBlock;
		Try.WorldPartitionGridSize = FMath::Min(Try.WorldPartitionGridSize, Try.ComponentsPerBlock);
		FString Ignored;
		if (FRailwayTerrainCorridorService::CheckOptions(Try.Options(false), Ignored)) Out = Try;
		Out.Material = Saved.Material;
	}
	const auto Blocks = FRailwayLandscapeGenerator::FindBlocks(World, Route.DefinitionId);
	if (Blocks.IsEmpty()) return Out;
	const auto* First = RecordOf(Blocks[0]);
	Out.QuadsPerSection = First->QuadsPerSection;
	Out.SectionsPerComponent = First->SectionsPerComponent;
	Out.WorldPartitionGridSize = First->WorldPartitionGridSize;
	Out.RuntimeGrid = First->RuntimeGrid;
	int32 Largest = 1;
	for (const ALandscape* L : Blocks)
	{
		const auto* R = RecordOf(L);
		Largest = FMath::Max(Largest, R->ComponentCount.GetMax());
		if (R->NoDataPolicy == TEXT("ClipToValidData")) Out.Gaps = ERailwayLandscapeNoData::ClipToValidData;
	}
	// Cut Landscapes are smaller than their layout. Their number on the block lattice tells the size.
	const auto Fits = [&](int32 Size)
	{
		return Size >= Largest && Algo::AllOf(Blocks, [Size](const ALandscape* L)
		{
			const auto* R = RecordOf(L);
			const double Metres = double(R->QuadsPerSection) * R->SectionsPerComponent * R->CellSizeMeters * Size;
			const FVector2D Middle = (R->MinRouteMeters + FVector2D(.5 * Metres / Size)) / Metres; // inside of the first component
			return FMath::FloorToInt32(Middle.X) == R->BlockKey.X && FMath::FloorToInt32(Middle.Y) == R->BlockKey.Y;
		});
	};
	const int32 Saved = Out.ComponentsPerBlock;
	Out.ComponentsPerBlock = Largest;
	if (Out.Gaps == ERailwayLandscapeNoData::ClipToValidData)
		for (const int32 Size : {Saved, 4, 2, 1})
			if (Fits(Size)) { Out.ComponentsPerBlock = Size; break; }
	return Out;
}

FRailwayTerrainPlan FRailwayTerrainBuild::CheckCorridor(const URailwayTerrainCorridorAsset& M, const FRailwayTerrainSettings& S)
{
	FRailwayTerrainPlan P;
	const auto Add = [&P](ERailwayGeoDiagnosticSeverity Severity, FName Code, FName Field, const FText& What, const FText& Fix) { P.Issues.Add({Severity, Code, false, Field, What, Fix}); };
	for (const auto& Tile : M.Tiles)
		switch (Tile.Coverage)
		{
		case ERailwayTileCoverage::Full: ++P.Cost.TilesFull; break;
		case ERailwayTileCoverage::Partial: ++P.Cost.TilesPartial; P.PartialTiles.Add(Tile.TileId); break;
		case ERailwayTileCoverage::Missing: ++P.Cost.TilesMissing; P.MissingTiles.Add(Tile.TileId); break;
		default: ++P.Cost.TilesUnknown; break;
		}
	P.GapKey = GapKey(M, S.Gaps);
	P.Cost.TilesToGenerate = P.Cost.TilesFull + P.Cost.TilesPartial;
	const auto Options = S.Options(P.HasGaps());
	FString Why;
	if (!FRailwayTerrainCorridorService::CheckOptions(Options, Why))
	{
		Add(Error, TEXT("Terrain.Layout"), TEXT("Layout"), FText::Format(LOCTEXT("LayoutWhat", "The Landscape layout is not usable: {0}"), FText::FromString(Why)), LOCTEXT("LayoutFix", "Use the standard values of the advanced settings."));
		return P;
	}
	if (!FMath::IsFinite(S.VerticalHeadroomMeters) || S.VerticalHeadroomMeters < 0 || S.VerticalHeadroomMeters > 5000)
		Add(Error, TEXT("Terrain.Headroom"), TEXT("Headroom"), LOCTEXT("HeadroomWhat", "The height reserve is not usable."), LOCTEXT("HeadroomFix", "Enter 0 to 5000 m. 100 m is the standard."));
	if (!S.Material.IsNull())
	{
		const auto* Material = S.Material.LoadSynchronous();
		const auto* Base = Material ? Material->GetMaterial() : nullptr;
		if (!Base || Base->MaterialDomain != MD_Surface)
			Add(Error, TEXT("Terrain.Material"), TEXT("Material"), LOCTEXT("MaterialWhat", "The chosen material could not be loaded or is not made for surfaces."), LOCTEXT("MaterialFix", "Choose another Landscape material or none."));
	}
	if (P.Cost.TilesUnknown)
		Add(Error, TEXT("Terrain.NotChecked"), NAME_None, FText::Format(LOCTEXT("UnknownWhat", "The coverage of {0} {0}|plural(one=tile,other=tiles) is not known yet."), P.Cost.TilesUnknown), LOCTEXT("UnknownFix", "Choose the elevation data and let it be checked."));
	else if (P.Cost.TilesToGenerate == 0)
		Add(Error, TEXT("Terrain.NoHeights"), NAME_None, LOCTEXT("NoHeightsWhat", "The elevation data covers no part of the corridor, so there is no terrain to generate."), LOCTEXT("NoHeightsFix", "Add files for the area of the route."));
	const int32 PerAxis = TileQuads / FMath::Max(1, S.QuadsPerSection * S.SectionsPerComponent * S.ComponentsPerBlock);
	if (S.Gaps == ERailwayLandscapeNoData::SkipIncompleteBlocks && PerAxis == 1) P.TilesLeftOut = P.Cost.TilesPartial;
	if (P.HasGaps() && !P.Cost.TilesUnknown && P.Cost.TilesToGenerate)
	{
		if (S.AcceptedGaps != P.GapKey)
			Add(Error, TEXT("Terrain.Gaps"), TEXT("AcceptGaps"), FText::Format(LOCTEXT("GapsWhat", "The elevation data has gaps: {0} {0}|plural(one=tile is,other=tiles are) partly covered, {1} {1}|plural(one=has,other=have) no data."), P.Cost.TilesPartial, P.Cost.TilesMissing),
				LOCTEXT("GapsFix", "Add the missing files, choose a narrower corridor, or accept the gaps. There is no terrain at the gaps; heights are never invented."));
		else if (P.TilesToGenerate() == 0)
			Add(Error, TEXT("Terrain.NothingLeft"), TEXT("Gaps"), LOCTEXT("NothingWhat", "No tile is covered completely, so nothing would be generated."), LOCTEXT("NothingFix", "Choose to cut incomplete tiles, or add the missing files."));
		else
			Add(Warning, TEXT("Terrain.GapsAccepted"), NAME_None, FText::Format(LOCTEXT("AcceptedWhat", "The terrain will have gaps: {0} of {1} tiles get no or not the whole terrain."), P.PartialTiles.Num() + P.MissingTiles.Num(), M.Tiles.Num()), LOCTEXT("AcceptedFix", "You can add files later and generate again. Finished tiles stay."));
	}
	const int32 Tiles = P.TilesToGenerate();
	P.Landscapes = Tiles * PerAxis * PerAxis;
	P.Proxies = P.Landscapes * FMath::Square(FMath::DivideAndRoundUp(S.ComponentsPerBlock, FMath::Max(1, S.WorldPartitionGridSize)));
	P.DiskNeeded = Tiles * DiskPerTile;
	P.DiskFree = FreeDisk();
	P.MemoryNeeded = Tiles ? MemoryPerTile + Tiles * MemoryKeptPerTile : 0;
	P.MemoryFree = FPlatformMemory::GetStats().AvailablePhysical;
	if (Tiles && ((Fault && Fault(TEXT("Disk"), INDEX_NONE)) || P.DiskFree < P.DiskNeeded + DiskReserve))
		Add(Error, TEXT("Terrain.Disk"), NAME_None, FText::Format(LOCTEXT("DiskWhat", "The terrain needs about {0} on the drive of the project, but only {1} are free."), Size(P.DiskNeeded), Size(P.DiskFree)), LOCTEXT("DiskFix", "Free some space or choose a narrower corridor."));
	if (Tiles && P.MemoryFree < P.MemoryNeeded + MemoryReserve)
		Add(Warning, TEXT("Terrain.Memory"), NAME_None, FText::Format(LOCTEXT("MemoryWhat", "The generation can use about {0} memory; {1} are free."), Size(P.MemoryNeeded), Size(P.MemoryFree)),
			LOCTEXT("MemoryFix", "It stops by itself before the memory is used up. Finished tiles are saved, and a new run after a restart of the editor continues."));
	return P;
}

FRailwayTerrainPlan FRailwayTerrainBuild::Check(const URailwayRouteDefinition& Route, UWorld* World, const FRailwayTerrainSettings& S)
{
	FRailwayTerrainPlan P;
	const auto Add = [&P](ERailwayGeoDiagnosticSeverity Severity, FName Code, FName Field, const FText& What, const FText& Fix) { P.Issues.Add({Severity, Code, false, Field, What, Fix}); };
	const auto Manifests = FRailwayGeodataImport::FindManifests(Route.DefinitionId);
	FRailwayCorridorRequest Q;
	FText Why;
	if (!FRailwayGeodataImport::MakeCorridorRequest(Route, World, Q, Why))
	{
		FText Ignored;
		const auto* Geo = Route.Geo.LoadSynchronous();
		const bool bAlign = Manifests.Num() == 1 && Geo && FRailwayTerrainCorridorService::IsCurrent(*Manifests[0], *Geo) && !FRailwayGeodataImport::IsConsistent(Route, *Manifests[0], Ignored);
		if (bAlign) Add(Error, TEXT("Terrain.Inconsistent"), TEXT("Align"), Why, LOCTEXT("AlignFix", "Take the values of the checked elevation data over, or import the geodata once more with the width that you want."));
		else Add(Error, TEXT("Terrain.NotReady"), NAME_None, Why, LOCTEXT("ReadyFix", "Terrain can be generated as soon as this is solved."));
		return P;
	}
	const auto& M = *Manifests[0];
	P = CheckCorridor(M, S);
	P.Request = Q;
	P.Request.Options = S.Options(P.HasGaps());
	if (P.Has(TEXT("Terrain.Layout")) || P.Has(TEXT("Terrain.NotChecked")) || P.Has(TEXT("Terrain.NoHeights"))) return P;
	const auto* Partition = World->GetWorldPartition();
	if (GEditor->PlayWorld || GEditor->IsPlaySessionInProgress()) Add(Error, TEXT("Terrain.Playing"), NAME_None, LOCTEXT("PlayingWhat", "The game is running."), LOCTEXT("PlayingFix", "Stop Play In Editor first."));
	if (!Partition || !Partition->IsStreamingEnabled() || FPackageName::IsTempPackage(World->GetPackage()->GetName()))
	{
		Add(Error, TEXT("Terrain.Level"), NAME_None, LOCTEXT("LevelWhat", "The level is not saved or does not use World Partition with streaming."), LOCTEXT("LevelFix", "Save the level and turn on World Partition streaming in the World Settings."));
		return P;
	}
	if (const auto Unsaved = UnsavedLevel(); !Unsaved.IsEmpty())
		Add(Error, TEXT("Terrain.Unsaved"), NAME_None, FText::Format(LOCTEXT("UnsavedWhat", "The level has unsaved changes ({0})."), FText::FromString(FPackageName::GetShortName(Unsaved[0]))), LOCTEXT("UnsavedFix", "Save or discard them first. The generation clears the Undo history."));
	const FString ManifestName = M.GetPackage()->GetName();
	if (M.GetPackage()->IsDirty()) Add(Error, TEXT("Terrain.ManifestUnsaved"), NAME_None, FText::Format(LOCTEXT("ManifestWhat", "'{0}' has unsaved changes."), FText::FromString(ManifestName)), LOCTEXT("ManifestFix", "Save it first."));

	// Existing terrain
	const auto Blocks = FRailwayLandscapeGenerator::FindBlocks(World, Route.DefinitionId);
	P.ExistingBlocks = Blocks.Num();
	if (Blocks.ContainsByPredicate([](const ALandscape* L) { return !RecordOf(L)->FootprintHash.IsEmpty(); }))
		Add(Error, TEXT("Terrain.Conformed"), NAME_None, LOCTEXT("ConformedWhat", "Existing terrain was adapted to a trackbed. A run from here would remove this adaptation."), LOCTEXT("ConformedFix", "Use Tools > Railway > Terrain Corridor with the same trackbed file."));
	FString Report;
	const int32 LeftOut = P.TilesLeftOut;
	FRailwayCorridorEstimate Cost;
	if (!FRailwayTerrainCorridorService::Estimate(P.Request, World, Cost, Report))
	{
		Add(Error, TEXT("Terrain.Estimate"), NAME_None, FText::FromString(Report.TrimEnd()), LOCTEXT("EstimateFix", "Check the geodata and the advanced settings."));
		return P;
	}
	P.Cost = Cost;
	// Partial tiles that an earlier run has left out count as unchanged.
	P.TilesLeftOut = LeftOut ? FMath::Min<int32>(LeftOut, int32(Algo::CountIf(M.Tiles, [](const auto& T) { return T.Coverage == ERailwayTileCoverage::Partial && T.SkippedHash.IsEmpty(); }))) : 0;
	if (S.Gaps == ERailwayLandscapeNoData::SkipIncompleteBlocks)
		P.TilesLeftOutBefore = FMath::Min<int32>(Cost.TilesUnchanged, int32(Algo::CountIf(M.Tiles, [](const auto& T) { return T.Coverage == ERailwayTileCoverage::Partial && !T.SkippedHash.IsEmpty(); })));
	const int32 Tiles = P.TilesToGenerate(), New = FMath::Max(0, Tiles - Cost.UpdatedTiles.Num());
	const int32 PerTile = FMath::Square(TileQuads / (S.QuadsPerSection * S.SectionsPerComponent * S.ComponentsPerBlock));
	P.Landscapes = New * PerTile;
	P.Proxies = P.Landscapes * FMath::Square(FMath::DivideAndRoundUp(S.ComponentsPerBlock, FMath::Max(1, S.WorldPartitionGridSize)));
	P.DiskNeeded = New * DiskPerTile;
	P.MemoryNeeded = Tiles ? MemoryPerTile + Tiles * MemoryKeptPerTile : 0;
	// Landscapes that belong to no planned block: older heights without data, or two on top of each other after a crash
	TArray<FString> Older, Twice;
	if (Cost.TilesToGenerate == 0)
	{
		const auto Present = FRailwayLandscapeGenerator::FindBlocks(World, Route.DefinitionId);
		for (const auto& T : M.Tiles)
		{
			const bool bFull = T.Coverage == ERailwayTileCoverage::Full;
			const FBox2D Area = FBox2D(T.MinRouteMeters, T.MaxRouteMeters).ExpandBy(-.5 * T.CellSizeMeters);
			const int32 Count = int32(Algo::CountIf(Present, [&Area](const ALandscape* L) { return Area.Intersect(FRailwayLandscapeGenerator::BlockRouteBox(*L)); }));
			const bool bMissing = T.Coverage == ERailwayTileCoverage::Missing;
			if (bFull ? Count > PerTile : bMissing ? Count > 0 : T.Generation == ERailwayTileGeneration::OutOfDate && Count > T.Blocks.Num()) (bFull ? Twice : Older).Add(T.TileId);
			else P.bRefresh |= !bMissing && T.Generation != ERailwayTileGeneration::Generated && T.Generation != ERailwayTileGeneration::Skipped;
		}
	}
	if (!Older.IsEmpty()) Add(Info, TEXT("Terrain.Kept"), NAME_None, FText::Format(LOCTEXT("KeptWhat", "{0} {0}|plural(one=tile keeps,other=tiles keep) Landscapes with older heights, because the elevation data are missing or incomplete now: {1}."), Older.Num(), FText::FromString(FString::Join(Older, TEXT(", ")))), LOCTEXT("KeptFix", "Add the elevation data again, or delete these Landscapes yourself."));
	if (!Twice.IsEmpty()) Add(Warning, TEXT("Terrain.Twice"), NAME_None, FText::Format(LOCTEXT("TwiceWhat", "{0} {0}|plural(one=tile has,other=tiles have) more Landscapes than needed. They lie on top of each other: {1}."), Twice.Num(), FText::FromString(FString::Join(Twice, TEXT(", ")))), LOCTEXT("TwiceFix", "This can remain after an interrupted replacement. Compare the Landscapes in the Outliner and delete the older ones yourself."));
	if (P.bRefresh) Add(Info, TEXT("Terrain.Refresh"), NAME_None, LOCTEXT("RefreshWhat", "All Landscapes have the present heights, but the corridor file does not know it yet."), LOCTEXT("RefreshFix", "Generate corrects the file. No Landscape is changed."));
	else if (!P.HasErrors() && Cost.TilesToGenerate == 0 && Older.IsEmpty() && Twice.IsEmpty()) Add(Info, TEXT("Terrain.UpToDate"), NAME_None, LOCTEXT("UpToDate", "The terrain is up to date. Nothing has to be generated."), {});
	if (!Cost.UpdatedTiles.IsEmpty())
		Add(Info, TEXT("Terrain.Update"), NAME_None, FText::Format(LOCTEXT("UpdateWhat", "{0} existing {0}|plural(one=tile is,other=tiles are) generated again: {1}. Finished tiles without changes are not touched."), Cost.UpdatedTiles.Num(), FText::FromString(FString::Join(Cost.UpdatedTiles, TEXT(", ")))),
			LOCTEXT("UpdateFix", "Your own height layers and painted layers stay. The earlier heights of these tiles cannot be restored by a rollback."));
	if (Cost.BlocksReplaced && !S.bReplaceBlocks)
		Add(Error, TEXT("Terrain.Replace"), TEXT("Replace"), FText::Format(LOCTEXT("ReplaceWhat", "{0} existing {0}|plural(one=Landscape has,other=Landscapes have) another layout, size or height range and must be replaced."), Cost.BlocksReplaced),
			LOCTEXT("ReplaceFix", "Your height layers are transferred. Painted layers, splines and foliage on them are lost, and this cannot be undone. Make a copy of the level first, then confirm."));
	else if (Cost.BlocksReplaced)
		Add(Warning, TEXT("Terrain.Replacing"), NAME_None, FText::Format(LOCTEXT("ReplacingWhat", "{0} existing {0}|plural(one=Landscape is,other=Landscapes are) replaced. Painted layers, splines and foliage on them are lost."), Cost.BlocksReplaced), LOCTEXT("ReplacingFix", "This cannot be undone."));
	if (!M.RetiredTiles.IsEmpty())
		Add(Info, TEXT("Terrain.Retired"), NAME_None, FText::Format(LOCTEXT("RetiredWhat", "{0} {0}|plural(one=tile with terrain lies,other=tiles with terrain lie) outside the present corridor."), M.RetiredTiles.Num()), LOCTEXT("RetiredFix", "They stay as they are. Delete their Landscapes yourself if you do not need them."));
	if (const int32 Foreign = CountForeign(World, Route.DefinitionId, M))
		Add(Warning, TEXT("Terrain.Foreign"), NAME_None, FText::Format(LOCTEXT("ForeignWhat", "{0} other {0}|plural(one=Landscape lies,other=Landscapes lie) in the area of the corridor. The new terrain will overlap it."), Foreign), LOCTEXT("ForeignFix", "It is not changed. Remove or move it if both surfaces are visible."));
	if (const auto Orphans = FRailwayLandscapeGenerator::FindOrphans(World); !Orphans.IsEmpty() && !S.bRemoveOrphans)
		Add(Error, TEXT("Terrain.Orphans"), TEXT("Orphans"), FText::Format(LOCTEXT("OrphansWhat", "The level contains {0} {0}|plural(one=streaming proxy,other=streaming proxies) without a Landscape, probably left by an interrupted save. They would overlap the terrain."), Orphans.Num()), LOCTEXT("OrphansFix", "Confirm that they are deleted."));

	// Write access, before anything is changed
	TArray<FString> Files = {FileOf(ManifestName)};
	for (const ALandscape* L : Blocks)
	{
		const FBox2D Area = FRailwayLandscapeGenerator::BlockRouteBox(*L).ExpandBy(-1);
		if (M.Tiles.ContainsByPredicate([&](const auto& T) { return Cost.UpdatedTiles.Contains(T.TileId) && Area.Intersect(FBox2D(T.MinRouteMeters, T.MaxRouteMeters)); }))
			for (const FString& Package : FRailwayLandscapeGenerator::BlockPackages(World, *L)) Files.Add(FileOf(Package));
	}
	if (const FString* Protected = Files.FindByPredicate([](const FString& File) { return IFileManager::Get().FileExists(*File) && IFileManager::Get().IsReadOnly(*File); }))
		Add(Error, TEXT("Terrain.ReadOnly"), NAME_None, FText::Format(LOCTEXT("ReadOnlyWhat", "'{0}' is write-protected."), FText::FromString(FPaths::GetCleanFilename(*Protected))), LOCTEXT("ReadOnlyFix", "Remove the protection or check the file out. Nothing was changed."));
	if (!CanCreateIn(ULevel::GetExternalActorsPath(World->GetPackage()->GetName())))
		Add(Error, TEXT("Terrain.Folder"), NAME_None, LOCTEXT("FolderWhat", "Files cannot be written to the actor folder of the level."), LOCTEXT("FolderFix", "Check the access rights and the free space."));
	return P;
}

// ------------------------------------------------------------------------------------------------ status

FRailwayTerrainStatus FRailwayTerrainStatus::Of(const URailwayRouteDefinition& Route, UWorld* World)
{
	FRailwayTerrainStatus S;
	const auto Finish = [&S](ERailwayTerrainState State, const FText& Text) { S.State = State; S.Text = Text; return S; };
	const auto Blocks = Route.DefinitionId.IsNone() ? TArray<ALandscape*>() : FRailwayLandscapeGenerator::FindBlocks(World, Route.DefinitionId);
	S.Blocks = Blocks.Num();
	const auto Manifests = FRailwayGeodataImport::FindManifests(Route.DefinitionId);
	const FText Landscapes = FText::Format(LOCTEXT("StatusBlocks", "{0} {0}|plural(one=Landscape,other=Landscapes)"), S.Blocks);
	if (Manifests.Num() > 1) return Finish(ERailwayTerrainState::Error, LOCTEXT("StatusManifests", "error: more than one corridor manifest"));
	if (Manifests.IsEmpty()) return S.Blocks ? Finish(ERailwayTerrainState::Generated, FText::Format(LOCTEXT("StatusByHand", "{0}, made without a corridor"), Landscapes)) : Finish(ERailwayTerrainState::NoGeodata, LOCTEXT("StatusNoData", "no geodata"));
	const auto& M = *Manifests[0];
	const auto* Geo = Route.Geo.LoadSynchronous();
	S.Tiles = M.Tiles.Num();
	bool bAnchor = false;
	if (World) for (TActorIterator<ARailwayRouteAnchor> It(World); It && !bAnchor; ++It) bAnchor = It->Route.ToSoftObjectPath() == FSoftObjectPath(&Route);
	TSet<FIntPoint> Present;
	for (const ALandscape* L : Blocks) Present.Add(RecordOf(L)->BlockKey);
	int32 Failed = 0, Old = 0, Lost = 0, Covered = 0;
	for (const auto& Tile : M.Tiles)
	{
		const bool bBuilt = !Tile.Blocks.IsEmpty() && (!bAnchor || Algo::AllOf(Tile.Blocks, [&Present](const FIntPoint Key) { return Present.Contains(Key); }));
		Covered += Tile.Coverage == ERailwayTileCoverage::Full || Tile.Coverage == ERailwayTileCoverage::Partial;
		S.TilesBuilt += Tile.Generation == ERailwayTileGeneration::Generated && bBuilt;
		S.TilesNoData += Tile.Coverage == ERailwayTileCoverage::Missing || Tile.Generation == ERailwayTileGeneration::Skipped;
		Failed += Tile.Generation == ERailwayTileGeneration::Failed;
		Old += Tile.Generation == ERailwayTileGeneration::OutOfDate;
		S.TilesKept += Tile.Generation == ERailwayTileGeneration::OutOfDate && Tile.Coverage != ERailwayTileCoverage::Full;
		Lost += Tile.Generation == ERailwayTileGeneration::Generated && !bBuilt;
	}
	S.TilesOld = Old;
	FText Why;
	if (!Geo || !FRailwayTerrainCorridorService::IsCurrent(M, *Geo)) return Finish(ERailwayTerrainState::OutOfDate, S.Blocks ? FText::Format(LOCTEXT("StatusOld", "out of date: the geodata changed after its last check, {0}"), Landscapes) : LOCTEXT("StatusOldEmpty", "the geodata changed after its last check"));
	if (!FRailwayGeodataImport::IsConsistent(Route, M, Why)) return Finish(ERailwayTerrainState::OutOfDate, LOCTEXT("StatusInconsistent", "inconsistent: terrain settings and elevation data differ"));
	if (Failed) return Finish(ERailwayTerrainState::Error, FText::Format(LOCTEXT("StatusFailed", "error: {0} of {1} tiles failed"), Failed, S.Tiles));
	if (Old && Old == S.TilesKept) return Finish(ERailwayTerrainState::OutOfDate, FText::Format(LOCTEXT("StatusKept", "out of date: {0} of {1} tiles have Landscapes, but no complete elevation data any more"), Old, S.Tiles));
	if (Old) return Finish(ERailwayTerrainState::OutOfDate, FText::Format(LOCTEXT("StatusTilesOld", "out of date: {0} of {1} tiles have newer elevation data"), Old, S.Tiles));
	if (Lost) return Finish(ERailwayTerrainState::OutOfDate, FText::Format(LOCTEXT("StatusLost", "inconsistent: the Landscapes of {0} tiles are missing in the level"), Lost));
	if (S.TilesBuilt && S.TilesBuilt == S.Tiles) return Finish(ERailwayTerrainState::Generated, FText::Format(LOCTEXT("StatusDone", "generated: {0} {0}|plural(one=tile,other=tiles), {1}"), S.Tiles, Landscapes));
	if (S.TilesBuilt || S.Blocks) return Finish(ERailwayTerrainState::Partial, S.TilesNoData
		? FText::Format(LOCTEXT("StatusGaps", "partly generated: {0} of {1} tiles, {2} without complete elevation data"), S.TilesBuilt, S.Tiles, S.TilesNoData)
		: FText::Format(LOCTEXT("StatusPartly", "partly generated: {0} of {1} tiles"), S.TilesBuilt, S.Tiles));
	if (Covered) return Finish(ERailwayTerrainState::Planned, FText::Format(LOCTEXT("StatusPlanned", "planned, not generated yet: {0} of {1} tiles have elevation data"), Covered, S.Tiles));
	return Finish(ERailwayTerrainState::Geodata, LOCTEXT("StatusGeodata", "geodata present, but no usable elevation data for the corridor"));
}

// ------------------------------------------------------------------------------------------------ run

TUniquePtr<FRailwayTerrainBuild> FRailwayTerrainBuild::Start(const URailwayRouteDefinition& InRoute, UWorld* InWorld, const FRailwayTerrainSettings& InSettings, FText& OutError, const TSet<FString>& OwnOrphans)
{
	auto Accepted = InSettings;
	TArray<FGuid> Remove;
	const auto Found = FRailwayLandscapeGenerator::FindOrphans(InWorld);
	for (const auto& Orphan : Found) if (InSettings.bRemoveOrphans || OwnOrphans.Contains(Orphan.Value)) Remove.Add(Orphan.Key);
	if (!Found.IsEmpty() && Remove.Num() == Found.Num()) Accepted.bRemoveOrphans = true;
	auto Plan = Check(InRoute, InWorld, Accepted);
	for (const auto& Issue : Plan.Issues)
		if (Issue.Severity == ERailwayGeoDiagnosticSeverity::Error) { OutError = FText::Format(LOCTEXT("Blocked", "{0} {1}"), Issue.What, Issue.Fix); return nullptr; }
	auto* Manifest = Plan.Request.Manifest.Get();
	TUniquePtr<FRailwayTerrainBuild> Build(new FRailwayTerrainBuild);
	Build->Route.Reset(&InRoute);
	Build->World = InWorld;
	Build->Settings = Accepted;
	Build->Orphans = MoveTemp(Remove);
	Build->Total = Plan.Cost.TilesToGenerate;
	Build->Before = MoveTemp(Plan);
	Build->OldManifest.Reset(DuplicateObject<URailwayTerrainCorridorAsset>(Manifest, GetTransientPackage()));
	for (ALandscape* L : FRailwayLandscapeGenerator::FindBlocks(InWorld, InRoute.DefinitionId)) Build->OldBlocks.Add(L);
	for (const FName Path : Folders) if (const FString Package = FRailwayLandscapeGenerator::FolderPackage(InWorld, Path); !Package.IsEmpty()) Build->OldPackages.Add(Package);
	Build->Started = FPlatformTime::Seconds();
	Build->FreeBefore = FreeDisk();
	Build->Figures.StartPhysicalBytes = FPlatformMemory::GetStats().UsedPhysical;
	return Build;
}

bool FRailwayTerrainBuild::Step()
{
	if (Phase == EPhase::Done) return false;
	UWorld* Level = World.Get();
	if (Phase == EPhase::RollBack)
	{
		if (GEditor->PlayWorld || GEditor->IsPlaySessionInProgress()) return true; // goes on when the game has ended
		if (!Level || Level != GEditor->GetEditorWorldContext().World())
		{
			Kept.Add(LOCTEXT("RollBackRest", "the rest of the new terrain, because another level was opened").ToString());
			RestoreManifest();
			FinishRollBack(FText::Format(LOCTEXT("RollBackPartly", "Not everything could be removed: {0}"), FText::FromString(FString::Join(Kept, TEXT(", ")))));
			return false;
		}
	}
	if (!Level || Level != GEditor->GetEditorWorldContext().World())
	{
		Finish(LOCTEXT("LevelClosed", "Another level was opened. Finished tiles are saved."));
		return false;
	}
	if (GEditor->PlayWorld || GEditor->IsPlaySessionInProgress())
	{
		Finish(LOCTEXT("PlayStarted", "The game was started. Finished tiles are saved; generate again to continue."));
		return false;
	}
	switch (Phase)
	{
	case EPhase::Orphans:
	{
		FString Why;
		if (!FRailwayLandscapeGenerator::RemoveOrphans(Level, Orphans, Why)) { Finish(FText::FromString(Why)); return false; }
		Phase = Total || Before.bRefresh ? EPhase::Tiles : EPhase::Verify;
		return true;
	}
	case EPhase::Tiles: return Generate();
	case EPhase::Verify: return Verify();
	default: return RemoveNext();
	}
}

bool FRailwayTerrainBuild::Generate()
{
	const auto Stop = [this](const FText& Why) { Finish(Why); return false; };
	if ((Fault && Fault(TEXT("Memory"), Done)) || FPlatformMemory::GetStats().AvailablePhysical < MemoryPerTile + MemoryReserve)
		return Stop(LOCTEXT("OutOfMemory", "There is not enough free memory for the next tile. Finished tiles are saved. Restart the editor and generate again to continue."));
	if ((Done && Fault && Fault(TEXT("Disk"), Done)) || FreeDisk() < DiskPerTile + DiskReserve)
		return Stop(LOCTEXT("OutOfDisk", "There is not enough free space for the next tile. Finished tiles are saved. Free some space and generate again to continue."));
	// Everything is looked up again: assets and level may have been changed between two frames.
	FRailwayCorridorRequest Q;
	FText Why;
	if (!FRailwayGeodataImport::MakeCorridorRequest(*Route, World.Get(), Q, Why)) return Stop(Why);
	if (GapKey(*Q.Manifest.Get(), Settings.Gaps) != Before.GapKey) return Stop(LOCTEXT("CorridorChanged", "The corridor was changed during the generation. Finished tiles are saved; look at the new coverage and generate again."));
	Q.Options = Settings.Options(Before.HasGaps());
	if (Fault && Fault(TEXT("Tile"), Done)) return Stop(LOCTEXT("TestFault", "Test fault"));

	FRailwayCorridorStats One;
	const int32 GoneBefore = (int32)Algo::CountIf(OldBlocks, [](const auto& Old) { return !Old.IsValid(); });
	bool bOk = false;
	{
		const FRailwayPlainActorScope Plain; // no data layer that happens to be chosen in the editor
		bOk = FRailwayTerrainCorridorService::Generate(Q, World.Get(), {}, LastReport, &One);
	}
	Figures.GenerateSeconds += One.GenerateSeconds;
	Figures.SaveSeconds += One.SaveSeconds;
	Figures.TilesGenerated += One.TilesGenerated;
	Figures.Batches += One.Batches;
	Figures.MaxLoadedBlocks = FMath::Max(Figures.MaxLoadedBlocks, One.MaxLoadedBlocks);
	Figures.MaxPhysicalBytes = FMath::Max(Figures.MaxPhysicalBytes, One.MaxPhysicalBytes);
	Figures.RetainedPhysicalBytes = One.RetainedPhysicalBytes;
	const int32 Gone = (int32)Algo::CountIf(OldBlocks, [](const auto& Old) { return !Old.IsValid(); });
	bReplaced |= Gone > 0;
	if (!bOk && Gone > GoneBefore)
	{
		// The new Landscapes hold the only copy of the user's height layers now.
		return Stop(FText::Format(LOCTEXT("ReplacedUnsaved", "{0}\nExisting Landscapes were replaced, but not everything could be saved. The new ones contain your height layers and stay in the open level. Do not discard them: solve the cause, save the level with Save All, then generate again."), FText::FromString(LastReport.TrimStartAndEnd())));
	}
	if (!bOk)
	{
		RemoveUnsaved();
		return Stop(FText::FromString(LastReport.TrimStartAndEnd()));
	}
	NoteFiles();
	Done = FMath::Clamp(Total - One.TilesRemaining, Done, Total);
	if (Fault && Fault(TEXT("Tiled"), Done)) return Stop(LOCTEXT("TestFault", "Test fault"));
	if (One.TilesRemaining == 0) Phase = EPhase::Verify;
	return true;
}

bool FRailwayTerrainBuild::Verify()
{
	const auto Status = FRailwayTerrainStatus::Of(*Route, World.Get());
	const bool bFiles = Algo::AllOf(Files, [](const auto& File) { return FPackageName::DoesPackageExist(File.Package); });
	const bool bSaved = UnsavedLevel().IsEmpty();
	const bool bState = Status.State == ERailwayTerrainState::Generated || (Before.HasGaps() && (Status.State == ERailwayTerrainState::Partial
		|| (Status.State == ERailwayTerrainState::OutOfDate && Status.TilesOld && Status.TilesOld == Status.TilesKept))); // older heights stay where the data are gone
	if (!bFiles) Finish(LOCTEXT("VerifyFiles", "Not all files of the terrain were found after saving."));
	else if (!bState) Finish(FText::Format(LOCTEXT("VerifyState", "The generation ended, but the terrain is not complete: {0}."), Status.Text));
	else if (!bSaved) Finish(LOCTEXT("VerifySaved", "The terrain is generated, but the level has unsaved changes. Save it before you close the editor."));
	else Finish({});
	return false;
}

void FRailwayTerrainBuild::NoteFiles()
{
	UWorld* Level = World.Get();
	for (ALandscape* L : FRailwayLandscapeGenerator::FindBlocks(Level, Route->DefinitionId))
	{
		if (OldBlocks.Contains(L) || NewBlocks.Contains(L)) continue;
		NewBlocks.Add(L);
		for (const FString& Package : FRailwayLandscapeGenerator::BlockPackages(Level, *L)) Files.Add({Package, HashOf(Package)});
	}
	for (const FName Path : Folders)
		if (const FString Package = FRailwayLandscapeGenerator::FolderPackage(Level, Path); !Package.IsEmpty() && !OldPackages.Contains(Package) && FPackageName::DoesPackageExist(Package)
			&& !Files.ContainsByPredicate([&Package](const auto& File) { return File.Package == Package; })) Files.Add({Package, HashOf(Package)});
}

void FRailwayTerrainBuild::RemoveUnsaved()
{
	UWorld* Level = World.Get();
	TSet<FIntPoint> Keys;
	FString Why;
	for (ALandscape* L : FRailwayLandscapeGenerator::FindBlocks(Level, Route->DefinitionId))
	{
		if (OldBlocks.Contains(L) || NewBlocks.Contains(L)) continue;
		const FIntPoint Key = RecordOf(L)->BlockKey;
		FString Error;
		if (FRailwayLandscapeGenerator::RemoveBlocks(Level, {L}, Error)) Keys.Add(Key);
		else Why += TEXT("\n") + Error;
	}
	for (const FName Path : Folders)
		if (const FString Package = FRailwayLandscapeGenerator::FolderPackage(Level, Path); !Package.IsEmpty() && !OldPackages.Contains(Package))
			if (FString Error; !FRailwayLandscapeGenerator::RemoveEmptyFolder(Level, Path, Error)) Why += TEXT("\n") + Error;
	if (!Why.IsEmpty()) LastReport += Why;
	auto* Manifest = Before.Request.Manifest.Get();
	if (!Manifest || Keys.IsEmpty()) return;
	for (auto& Tile : Manifest->Tiles)
		if (Tile.Blocks.ContainsByPredicate([&Keys](const FIntPoint Key) { return Keys.Contains(Key); }))
		{
			Tile.Blocks.Reset();
			Tile.Generation = ERailwayTileGeneration::Failed;
		}
	Manifest->MarkPackageDirty();
	FRailwayTerrainCorridorService::SaveManifest(*Manifest, Why);
}

void FRailwayTerrainBuild::Finish(const FText& Why)
{
	Failure = Why;
	bSucceeded = Why.IsEmpty();
	Phase = EPhase::Done;
	Ended = FPlatformTime::Seconds();
	FreeAfter = FreeDisk();
}

void FRailwayTerrainBuild::Cancel()
{
	if (Phase == EPhase::Done || Phase == EPhase::RollBack) return; // a rollback runs to its end
	bCancelled = true;
	Finish(FText::Format(LOCTEXT("Cancelled", "Stopped. {0} of {1} tiles are done and saved. Generate again to continue."), Done, Total));
}

double FRailwayTerrainBuild::Fraction() const { return Total ? double(Done) / Total : Phase == EPhase::Done ? 1 : 0; }
double FRailwayTerrainBuild::ElapsedSeconds() const { return (Phase == EPhase::Done ? Ended : FPlatformTime::Seconds()) - Started; }

FText FRailwayTerrainBuild::What() const
{
	switch (Phase)
	{
	case EPhase::Orphans: return LOCTEXT("PhasePrepare", "Preparing the terrain");
	case EPhase::Tiles: return FText::Format(LOCTEXT("PhaseTiles", "Terrain: tile {0} of {1}. Heights, Landscape and collision are created, checked and saved"), FMath::Min(Done + 1, Total), Total);
	case EPhase::Verify: return LOCTEXT("PhaseVerify", "Checking the terrain");
	case EPhase::RollBack: return FText::Format(LOCTEXT("PhaseRollBack", "Removing the new terrain: Landscape {0} of {1}"), FMath::Min(Done + 1, Total), Total);
	default: return {};
	}
}

TArray<FText> FRailwayTerrainBuild::Report() const
{
	TArray<FText> Lines;
	int32 Landscapes = 0;
	int64 Bytes = 0;
	for (const auto& Block : NewBlocks) Landscapes += Block.IsValid();
	for (const auto& File : Files) Bytes += FMath::Max<int64>(0, IFileManager::Get().FileSize(*FileOf(File.Package)));
	const int32 Other = (int32)Algo::CountIf(Files, [this](const auto& File) { return Algo::AnyOf(Folders, [&](const FName Path) { return FRailwayLandscapeGenerator::FolderPackage(World.Get(), Path) == File.Package; }); });
	const auto Seconds = [](double Value) { return FText::FromString(FString::Printf(TEXT("%.1f s"), Value)); };
	if (Route && World.IsValid()) Lines.Add(FText::Format(LOCTEXT("ReportState", "Terrain: {0}"), FRailwayTerrainStatus::Of(*Route, World.Get()).Text));
	Lines.Add(FText::Format(LOCTEXT("ReportTiles", "This run: {0} {0}|plural(one=tile,other=tiles) with terrain, {1} unchanged, {2} left out because of missing heights"), Figures.TilesGenerated, Before.Cost.TilesUnchanged - Before.TilesLeftOutBefore, FMath::Max(0, Done - Figures.TilesGenerated) + Before.TilesLeftOutBefore + Before.Cost.TilesMissing));
	Lines.Add(FText::Format(LOCTEXT("ReportActors", "{0} new {0}|plural(one=Landscape,other=Landscapes) with {1} streaming proxies, {2} on disk"), Landscapes, FMath::Max(0, Files.Num() - Landscapes - Other), Size(Bytes)));
	Lines.Add(FText::Format(LOCTEXT("ReportTime", "Time {0}: Landscape with collision {1}, saving {2}. Editor memory {3} before, {4} at most"), Seconds(ElapsedSeconds()), Seconds(Figures.GenerateSeconds), Seconds(Figures.SaveSeconds),
		Size(Figures.StartPhysicalBytes), Size(FMath::Max(Figures.MaxPhysicalBytes, Figures.StartPhysicalBytes))));
	if (bRolledBack) Lines.Add(LOCTEXT("ReportRolledBack", "The new terrain was removed again."));
	for (const FString& Name : Kept) Lines.Add(FText::Format(LOCTEXT("ReportKept", "{0} stays, because it was changed after the generation or could not be deleted."), FText::FromString(Name)));
	return Lines;
}

// ------------------------------------------------------------------------------------------------ rollback

bool FRailwayTerrainBuild::CanRollBack(FText& Why) const
{
	if (Phase != EPhase::Done || bRolledBack || (NewBlocks.IsEmpty() && Files.IsEmpty())) Why = LOCTEXT("NothingToRemove", "This run has created nothing that could be removed.");
	else if (bReplaced) Why = LOCTEXT("WasReplaced", "This run has replaced older Landscapes. They cannot be brought back, so the new ones stay.");
	else if (!World.IsValid() || World != GEditor->GetEditorWorldContext().World()) Why = LOCTEXT("OtherLevel", "The level is not open any more.");
	else if (GEditor->PlayWorld || GEditor->IsPlaySessionInProgress()) Why = LOCTEXT("StopPlaying", "Stop Play In Editor first.");
	else return true;
	return false;
}

bool FRailwayTerrainBuild::RollBack(FText& Why)
{
	if (!CanRollBack(Why)) return false;
	Phase = EPhase::RollBack;
	Kept.Reset();
	Done = 0;
	Total = NewBlocks.Num();
	return true;
}

bool FRailwayTerrainBuild::RemoveNext()
{
	if (Done < Total)
	{
		ALandscape* L = NewBlocks[Done++].Get();
		if (!L) return true; // deleted by the user
		const TArray<FString> Packages = FRailwayLandscapeGenerator::BlockPackages(World.Get(), *L);
		// Everything that was edited since stays, also an actor that was added to this Landscape.
		const bool bUntouched = Algo::AllOf(Packages, [this](const FString& Package)
		{
			const auto* File = Files.FindByPredicate([&Package](const auto& F) { return F.Package == Package; });
			const UPackage* Loaded = FindPackage(nullptr, *Package);
			return File && File->Hash == HashOf(Package) && !(Loaded && Loaded->IsDirty());
		});
		const FString Name = L->GetActorNameOrLabel();
		const FIntPoint Key = RecordOf(L)->BlockKey;
		FString Error;
		if (!bUntouched || !FRailwayLandscapeGenerator::RemoveBlocks(World.Get(), {L}, Error)) Kept.Add(Error.IsEmpty() ? Name : Name + TEXT(": ") + Error);
		else
		{
			Files.RemoveAll([&Packages](const auto& File) { return Packages.Contains(File.Package); });
			Removed.Add(Key);
		}
		return true;
	}
	FString Error;
	for (const FName Path : Folders)
	{
		const FString Package = FRailwayLandscapeGenerator::FolderPackage(World.Get(), Path);
		if (Package.IsEmpty() || OldPackages.Contains(Package)) continue;
		if (!FRailwayLandscapeGenerator::RemoveEmptyFolder(World.Get(), Path, Error)) Kept.Add(Path.ToString() + TEXT(": ") + Error);
		else if (!FPackageName::DoesPackageExist(Package)) Files.RemoveAll([&Package](const auto& File) { return File.Package == Package; });
	}
	RestoreManifest();
	FinishRollBack(Kept.IsEmpty() ? FText() : FText::Format(LOCTEXT("RollBackPartly", "Not everything could be removed: {0}"), FText::FromString(FString::Join(Kept, TEXT(", ")))));
	return false;
}

/** Only what the run has noted about blocks that are gone. Coverage and sources may come from a newer import. */
void FRailwayTerrainBuild::RestoreManifest()
{
	auto* Manifest = Before.Request.Manifest.Get();
	if (!Manifest) return;
	bool bAny = false;
	for (auto& Tile : Manifest->Tiles)
	{
		const auto* Old = OldManifest->Tiles.FindByPredicate([&Tile](const auto& T) { return T.TileId == Tile.TileId; });
		const bool bGone = Algo::AllOf(Tile.Blocks, [this](const FIntPoint Key) { return Removed.Contains(Key); });
		bAny |= !bGone;
		if (!Old || Before.Cost.UpdatedTiles.Contains(Tile.TileId) || !bGone) continue; // tiles that were updated in place keep their new state
		const bool bSame = Old->ContentHash == Tile.ContentHash;
		Tile.Generation = bSame ? Old->Generation : ERailwayTileGeneration::NotGenerated;
		Tile.SkippedHash = bSame ? Old->SkippedHash : FString();
		Tile.Blocks = Old->Blocks;
		if (bSame) Tile.Diagnostics = Old->Diagnostics;
	}
	if (!bAny)
	{
		Manifest->bHasSeamZ = OldManifest->bHasSeamZ;
		Manifest->SeamLocationZMeters = OldManifest->SeamLocationZMeters;
		Manifest->SeamScaleZ = OldManifest->SeamScaleZ;
	}
	Manifest->MarkPackageDirty();
	if (FString Error; !FRailwayTerrainCorridorService::SaveManifest(*Manifest, Error)) Kept.Add(Error);
}

void FRailwayTerrainBuild::FinishRollBack(const FText& Why)
{
	Phase = EPhase::Done;
	NewBlocks.RemoveAll([](const auto& Block) { return !Block.IsValid(); });
	bRolledBack = Kept.IsEmpty();
	bSucceeded = false;
	Failure = Why;
	Ended = FPlatformTime::Seconds();
}

#undef LOCTEXT_NAMESPACE
