#include "GeodataImport.h"
#include "Async/ParallelFor.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "CrsCatalog.h"
#include "EngineUtils.h"
#include "FileHelpers.h"
#include "GeoUnreal/RailwayRouteAnchor.h"
#include "GeoDataRoots.h"
#include "GeoDataSettings.h"
#include "GeoRasterOps.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "RailwayDefinitions.h"
#include "UObject/UObjectIterator.h"

#define LOCTEXT_NAMESPACE "RailwayGeodata"

using namespace Railway::Geo;
using enum ERailwayGeoDiagnosticSeverity;

namespace
{
const TCHAR* const ElevationTypes[] = {TEXT("tif"), TEXT("tiff"), TEXT("asc"), TEXT("xyz")};
const TCHAR* const VectorTypes[] = {TEXT("kml"), TEXT("kmz"), TEXT("geojson"), TEXT("json"), TEXT("gpx"), TEXT("csv")};

bool IsOneOf(const FString& Path, TConstArrayView<const TCHAR*> Types)
{
	const FString Type = FPaths::GetExtension(Path);
	return Types.ContainsByPredicate([&Type](const TCHAR* T) { return Type.Equals(T, ESearchCase::IgnoreCase); });
}

FText WhyUnsupported(const FString& Path)
{
	const FString Type = FPaths::GetExtension(Path).ToLower();
	if (Type == TEXT("zip") || Type == TEXT("7z") || Type == TEXT("gz")) return LOCTEXT("Archive", "This is an archive. Please unpack it first and choose the folder with the files.");
	if (Type == TEXT("las") || Type == TEXT("laz")) return LOCTEXT("Lidar", "LiDAR point clouds are not supported yet. Choose an elevation grid (GeoTIFF, ASC or XYZ) of the same area.");
	if (IsOneOf(Path, VectorTypes)) return LOCTEXT("VectorAsHeight", "This file contains lines or points, not an elevation grid. Choose it as reference line.");
	return LOCTEXT("OtherType", "This file type is not supported for heights. Use GeoTIFF (.tif), ASC or XYZ.");
}

FString Epsg(const FRailwayCrsReference& Crs) { return Crs.Code.IsEmpty() ? FString() : Crs.Authority + TEXT(":") + Crs.Code; }

template <class T> FString Export(const T& Value)
{
	FString Text;
	T::StaticStruct()->ExportText(Text, &Value, nullptr, nullptr, PPF_None, nullptr);
	return Text;
}

FString KeyOf(FRailwayGeodataInputs Inputs, const URailwayGeoDefinition* Geo, FName RouteId, const URailwayTerrainCorridorAsset* Existing)
{
	Inputs.ReferenceProvenance = {};
	Inputs.ElevationProvenance = {};
	return FString::Printf(TEXT("%s|%s|%s|%s"), *Export(Inputs), Geo ? *((Geo->GetPackage() == GetTransientPackage() ? FString() : Geo->GetPathName()) + Geo->ComputeOriginGroupHash()) : TEXT(""), *RouteId.ToString(),
		Existing ? *(Existing->GetPathName() + Existing->PlanHash + Existing->SourcesHash) : TEXT(""));
}

/** The chosen entries as source sets of the corridor. Files of other types are left out. */
TArray<FRailwayTerrainSourceSet> MakeSets(const FRailwayGeodataInputs& Q)
{
	TArray<FRailwayTerrainSourceSet> Sets;
	TMap<FName, int32> FileSets;
	for (const auto& Entry : Q.Elevation)
	{
		if (!Entry.bFolder && !IsOneOf(Entry.Path, ElevationTypes)) continue;
		int32 Index = Entry.bFolder ? INDEX_NONE : FileSets.FindRef(Entry.DataRoot, INDEX_NONE);
		if (Index == INDEX_NONE)
		{
			Index = Sets.AddDefaulted();
			auto& Set = Sets[Index];
			Set.DataRoot = Entry.DataRoot;
			Set.HorizontalCrs = Q.HorizontalCrs;
			Set.VerticalCrs = Q.VerticalCrs;
			Set.bAcceptWgs84Etrs89Approximation = Q.bAcceptWgs84Etrs89Approximation;
			Set.Provenance = Q.ElevationProvenance;
			if (Entry.bFolder) Set.Directory = Entry.Path;
			else FileSets.Add(Entry.DataRoot, Index);
		}
		if (!Entry.bFolder) Sets[Index].Files.AddUnique(Entry.Path);
	}
	return Sets;
}

double DistanceToSegment(const FVector2D& P, const FVector2D& A, const FVector2D& B)
{
	const FVector2D D = B - A;
	const double L = D.SizeSquared();
	return FVector2D::Distance(P, L > 0 ? A + D * FMath::Clamp(FVector2D::DotProduct(P - A, D) / L, 0.0, 1.0) : A);
}

FString Number(double Value, int32 Digits)
{
	FNumberFormattingOptions Options;
	Options.SetMaximumFractionalDigits(Digits).SetMinimumFractionalDigits(Digits);
	return FText::AsNumber(Value, &Options).ToString();
}

FRailwayGeodataHint ReadMeta(const FString& File)
{
	FRailwayGeodataHint Hint;
	FString Text;
	if (IFileManager::Get().FileSize(*File) > 65536 || !FFileHelper::LoadFileToString(Text, *File)) return Hint;
	TArray<FString> Rows;
	Text.ParseIntoArrayLines(Rows);
	for (const FString& Row : Rows)
	{
		FString Name, Value;
		if (!Row.Split(TEXT(":"), &Name, &Value)) continue;
		Name.TrimStartAndEndInline();
		Value.TrimStartAndEndInline();
		if (Value.IsEmpty() || Value.Len() > 200) continue;
		if (Name == TEXT("Koordinatenreferenzsystem_Lage")) Hint.Horizontal = Value;
		else if (Name == TEXT("Koordinatenreferenzsystem_Hoehe")) Hint.Vertical = Value;
		else if (Name == TEXT("Aktualitaet")) Hint.SurveyDate = Value;
		else if (Name == TEXT("Copyright-Vermerk")) Hint.Copyright = Value;
	}
	if (!Hint.IsEmpty()) Hint.File = FPaths::GetCleanFilename(File);
	return Hint;
}

FString FileOf(const UObject& Asset) { return FPackageName::LongPackageNameToFilename(Asset.GetPackage()->GetName(), FPackageName::GetAssetPackageExtension()); }

bool Save(UObject& Asset)
{
	return UEditorLoadingAndSavingUtils::SavePackages({Asset.GetPackage()}, false) && !Asset.GetPackage()->IsDirty();
}

void CopyValues(const UObject& From, UObject& To)
{
	for (TFieldIterator<FProperty> It(From.GetClass()); It; ++It) It->CopyCompleteValue_InContainer(&To, &From);
}
}

// ------------------------------------------------------------------------------------------------ check

FRailwayGeodataCheck::~FRailwayGeodataCheck() { DropCache(); }

void FRailwayGeodataCheck::DropCache()
{
	// Only a route that was never created leaves a cache that nobody can use.
	if (!OwnCache.IsNone() && UObjectInitialized() && !IsEngineExitRequested() && FRailwayGeodataImport::FindManifests(OwnCache).IsEmpty())
		IFileManager::Get().DeleteDirectory(*FRailwayTerrainCorridorService::CacheFolder(OwnCache), false, true);
	OwnCache = NAME_None;
}

void FRailwayGeodataCheck::Add(ERailwayGeoDiagnosticSeverity Severity, FName Code, bool bReference, FName Field, const FText& What, const FText& Fix)
{
	Issues.Add({Severity, Code, bReference, Field, What, Fix});
}

void FRailwayGeodataCheck::Start(const FRailwayGeodataInputs& Inputs, const URailwayGeoDefinition* Geo, FName RouteId, const URailwayTerrainCorridorAsset* Existing)
{
	check(IsInGameThread());
	if (OwnCache != RouteId) DropCache();
	Key = KeyOf(Inputs, Geo, RouteId, Existing);
	Q = Inputs;
	Route = RouteId;
	Frame.Reset(Geo);
	Base.Reset(Existing);
	Analysis.Reset();
	Line.Reset();
	if (!Probes.IsEmpty()) Earlier = MoveTemp(Probes);
	Probes.Reset();
	const auto* Last = Plan.Get();
	Plan.Reset(FRailwayGeodataImport::MakeManifest(Q, nullptr, Existing, Last));
	Rows.Reset(); Found.Reset(); Issues.Reset(); Candidates.Reset(); Centrelines.Reset(); Listed.Reset();
	Meta = {}; Result = {}; Text.Reset();
	Others = Next = Decoded = 0;
	Nearest = 0;
	bCancelled = bPlanned = false;
	Phase = EPhase::Reference;
}

void FRailwayGeodataCheck::Adopt(const FRailwayGeodataCheck& Other)
{
	Earlier = Other.Probes;
	if (Other.Plan) Plan.Reset(DuplicateObject<URailwayTerrainCorridorAsset>(Other.Plan.Get(), GetTransientPackage()));
}

TArray<FString> FRailwayGeodataCheck::Fingerprint() const
{
	TArray<FString> List;
	for (const auto& Row : Rows) if (!Row.Sha256.IsEmpty() && Row.State != ERailwayGeoFileState::Invalid) List.AddUnique(Row.Sha256);
	List.Sort();
	return List;
}

bool FRailwayGeodataCheck::IsFor(const FRailwayGeodataInputs& Inputs, const URailwayGeoDefinition* Geo, FName RouteId, const URailwayTerrainCorridorAsset* Existing) const
{
	return !Key.IsEmpty() && Key == KeyOf(Inputs, Geo, RouteId, Existing);
}

bool FRailwayGeodataCheck::Step()
{
	check(IsInGameThread());
	switch (Phase)
	{
	case EPhase::Reference: ReadReference(); break;
	case EPhase::List: ListFiles(); break;
	case EPhase::Files: ReadFiles(); break;
	case EPhase::Corridor: PlanCorridor(); break;
	case EPhase::Measure: Measure(); break;
	default: break;
	}
	return IsRunning();
}

void FRailwayGeodataCheck::Cancel()
{
	if (!IsRunning()) return;
	if (Analysis) Analysis->Cancel();
	Analysis.Reset();
	bCancelled = true;
	bPlanned = false;
	Phase = EPhase::Done;
	for (auto& Row : Rows) if (Row.State == ERailwayGeoFileState::Checking) Row.State = ERailwayGeoFileState::NotChecked;
}

double FRailwayGeodataCheck::Fraction() const
{
	switch (Phase)
	{
	case EPhase::Files: return 0.05 + 0.35 * Next / FMath::Max(1, Listed.Num());
	case EPhase::Corridor: return 0.4 + (Analysis ? 0.5 * Analysis->Fraction() : 0);
	case EPhase::Measure: return 0.9 + 0.1 * Next / FMath::Max(1, Plan->Tiles.Num());
	case EPhase::Done: return 1;
	default: return 0;
	}
}

FText FRailwayGeodataCheck::What() const
{
	switch (Phase)
	{
	case EPhase::Reference: return LOCTEXT("DoReference", "Reading the reference line");
	case EPhase::List: return LOCTEXT("DoList", "Looking for elevation files");
	case EPhase::Files: return FText::Format(LOCTEXT("DoFiles", "Checking elevation file {0} of {1}"), FMath::Min(Next + 1, Listed.Num()), Listed.Num());
	case EPhase::Corridor: return Analysis && !Analysis->What().IsEmpty() ? FText::FromString(Analysis->What()) : LOCTEXT("DoPlan", "Planning the corridor");
	case EPhase::Measure: return LOCTEXT("DoMeasure", "Measuring the coverage beside the line");
	default: return {};
	}
}

void FRailwayGeodataCheck::ReadReference()
{
	Phase = EPhase::List;
	const URailwayGeoSourceDefinition* Source = Plan->Corridor.Reference.LoadSynchronous();
	if (Q.Reference.IsSet())
	{
		Source = nullptr;
		auto& Row = Rows.AddDefaulted_GetRef();
		Row.DataRoot = Q.Reference.DataRoot;
		Row.Path = Q.Reference.Path;
		Row.bReference = true;
		Row.State = ERailwayGeoFileState::Invalid;
		auto Refuse = [&](FName Code, const FText& What, const FText& Fix)
		{
			Row.Message = What;
			Row.Fix = Fix;
			Add(Error, Code, true, TEXT("Reference"), What, Fix);
		};
		if (!IsOneOf(Q.Reference.Path, VectorTypes))
			return Refuse(TEXT("Reference.Type"), LOCTEXT("ReferenceType", "This file type is not supported for a reference line."), LOCTEXT("ReferenceTypeFix", "Choose a KML, KMZ, GeoJSON, GPX or CSV file."));
		FString Absolute, Relative;
		FText Why;
		if (!FGeoVectorImportService::ResolveInputFile(Q.Reference.DataRoot, Q.Reference.Path, Absolute, Relative, Why))
			return Refuse(TEXT("Reference.File"), Why, LOCTEXT("ReferenceFileFix", "Choose the file again."));
		if (!FRailwayDataRoots::IsReallyInside(URailwayGeoDataSettings::ResolveDataRoot(Q.Reference.DataRoot), Absolute))
			return Refuse(TEXT("Reference.File"), LOCTEXT("ReferenceLink", "The file is a link to a place outside the data folder."), LOCTEXT("ReferenceLinkFix", "Choose the original file."));

		const auto Probe = ProbeVectorFile(Absolute, Q.ReferenceSettings);
		const auto* Format = StaticEnum<ERailwayVectorFormat>();
		Row.Format = Format->GetNameStringByValue(int64(Probe.Format)).ToUpper();
		Row.Sha256 = Probe.Sha256;
		Row.SizeBytes = Probe.SizeBytes;
		Row.Horizontal = Epsg(Probe.EffectiveHorizontalCrs);
		Row.bHorizontalFromFile = !Probe.StatedHorizontalCrs.Code.IsEmpty();
		Row.Vertical = Epsg(Probe.EffectiveVerticalCrs);
		Row.Content = FText::Format(LOCTEXT("VectorContent", "{0} {0}|plural(one=object,other=objects)"), Probe.FeatureCount);
		if (Probe.Status != EGeoImportStatus::Ok || (Probe.EffectiveHorizontalCrs.Code.IsEmpty() && Probe.FeatureCount))
		{
			FString Reason;
			bool bCrs = Probe.Status == EGeoImportStatus::CrsUnknown || Probe.Status == EGeoImportStatus::Ok, bCsv = false;
			for (const auto& D : Probe.Diagnostics)
			{
				if (D.Severity == Error && Reason.IsEmpty()) Reason = D.Message;
				bCsv |= D.Rule == TEXT("CSV-OPTIONS") || D.Rule == TEXT("CSV-MAPPING") || D.Rule == TEXT("CSV-COLUMN");
				bCrs |= D.Rule == TEXT("CRS-REQUIRED");
			}
			if (bCsv) return Refuse(TEXT("Reference.Csv"), FText::Format(LOCTEXT("CsvColumns", "The columns of the table are not known yet. {0}"), FText::FromString(Reason)), LOCTEXT("CsvColumnsFix", "Enter the names of the columns below."));
			if (bCrs) return Refuse(TEXT("Reference.Crs"), LOCTEXT("ReferenceCrs", "The file does not say which coordinate system its positions use."), LOCTEXT("ReferenceCrsFix", "Choose the coordinate system. The provider of the file knows it."));
			return Refuse(TEXT("Reference.Unreadable"), FText::Format(LOCTEXT("Unreadable", "The file cannot be read as {0}. {1}"), FText::FromString(FPaths::GetExtension(Relative).ToUpper()), FText::FromString(Reason)),
				LOCTEXT("UnreadableFix", "Export or download the file again."));
		}
		if (!Frame)
		{
			Row.State = ERailwayGeoFileState::Valid;
			return;
		}
		auto Request = FRailwayGeodataImport::VectorRequest(Q, *Frame, FString(), FRailwayGeodataImport::ReferenceId(Route));
		TArray<FRailwayGeoDiagnostic> Notes;
		auto* Read = FGeoVectorImportService::Read(Request, Notes, Why);
		bool bApproximation = false;
		if (!Read && !Request.Settings.bAcceptWgs84Etrs89Approximation && Notes.ContainsByPredicate([](const auto& D) { return D.Rule == TEXT("VEC-TRANSFORM"); }))
		{
			// Read it anyway, so that the lines can be seen before the decision. The import still needs the consent.
			Request.Settings.bAcceptWgs84Etrs89Approximation = bApproximation = true;
			Read = FGeoVectorImportService::Read(Request, Notes, Why);
		}
		if (!Read)
		{
			FString Reason;
			for (const auto& D : Notes) if (D.Severity == Error && Reason.IsEmpty()) Reason = D.Message;
			return Refuse(TEXT("Reference.Transform"), FText::Format(LOCTEXT("ReferenceTransform", "The positions cannot be converted to the route. {0}"), FText::FromString(Reason)),
				LOCTEXT("ReferenceTransformFix", "Check the coordinate system of the file and the origin of the route."));
		}
		Line.Reset(Read);
		Plan->Corridor.Reference = Read;
		Source = Read;
		Row.State = ERailwayGeoFileState::Valid;
		if (bApproximation)
		{
			Row.State = ERailwayGeoFileState::Partial;
			Row.Message = LOCTEXT("ApproximationWhat", "The file uses WGS 84, the route uses ETRS89. The difference is below about one metre and there is no exact conversion for such files.");
			Row.Fix = LOCTEXT("ApproximationFix", "Confirm the approximation. The line only selects the terrain; it never becomes a track.");
			Add(Error, TEXT("Reference.Approximation"), true, TEXT("Approximation"), Row.Message, Row.Fix);
		}
		for (const auto& D : Notes) if (D.Severity == Warning) Add(Warning, FName(D.Rule), true, NAME_None, FText::FromString(D.Message), {});
	}
	if (!Source) return;
	const bool bLonLat = Source->HorizontalCrs.Kind == ERailwayCrsKind::Geographic2D || Source->HorizontalCrs.Kind == ERailwayCrsKind::Geographic3D;
	for (const auto& Feature : Source->VectorData.Features)
	{
		FRailwayGeodataLine Item{Feature.FeatureId, Feature.Name};
		Item.DistanceToOriginMeters = TNumericLimits<double>::Max();
		for (const auto& Part : Feature.Parts)
		{
			if (Part.Type != ERailwayVectorPartType::LineString || Part.Rings.IsEmpty()) continue;
			const auto& Ring = Part.Rings[0];
			for (int32 K = 0; K < Ring.RouteMeters.Num(); ++K)
			{
				Item.Points += Ring.VertexFlags.IsValidIndex(K) && !(Ring.VertexFlags[K] & FRailwayVectorRing::DensifiedFlag);
				Item.DistanceToOriginMeters = FMath::Min(Item.DistanceToOriginMeters, Ring.RouteMeters[K].Size2D());
				if (K) Item.LengthMeters += FVector::Dist2D(Ring.RouteMeters[K - 1], Ring.RouteMeters[K]);
			}
			if (bLonLat) for (const auto& P : Ring.SourceCoordinates) Item.LonLat += FVector2D(P.X, P.Y);
		}
		if (Item.Points > 1) Found.Add(MoveTemp(Item));
	}
	if (Found.IsEmpty())
	{
		if (Q.Reference.IsSet()) Rows[0].State = ERailwayGeoFileState::Invalid;
		Add(Error, TEXT("Reference.NoLine"), true, TEXT("Reference"), LOCTEXT("NoLine", "The file contains no line."), LOCTEXT("NoLineFix", "Choose a file with the course of the route as a line, not only places."));
		return;
	}
	if (Q.FeatureIds.IsEmpty() && Found.Num() == 1)
	{
		// The caller takes the choice over; its inputs then still belong to this result.
		Q.FeatureIds = {Found[0].Id};
		Key = KeyOf(Q, Frame.Get(), Route, Base.Get());
	}
	Q.FeatureIds.RemoveAll([this](const FString& Id) { return !Found.ContainsByPredicate([&Id](const auto& L) { return L.Id == Id; }); });
	if (Q.FeatureIds.IsEmpty())
		Add(Error, TEXT("Reference.Choose"), true, TEXT("Lines"), LOCTEXT("ChooseLine", "The file contains several lines."), LOCTEXT("ChooseLineFix", "Select the lines that belong to the route."));
	else Plan->Corridor.FeatureIds = Q.FeatureIds;
	double Far = TNumericLimits<double>::Max();
	for (const auto& L : Found) if (Q.FeatureIds.Contains(L.Id)) Far = FMath::Min(Far, L.DistanceToOriginMeters);
	if (Far < 1e30 && Far > 20000)
		Add(Warning, TEXT("Reference.Far"), true, TEXT("Reference"), FText::Format(LOCTEXT("FarLine", "The line starts {0} km away from the origin of the route."), FText::FromString(Number(Far / 1000, 1))),
			LOCTEXT("FarLineFix", "Check that the file belongs to this route."));
}

void FRailwayGeodataCheck::ListFiles()
{
	Phase = EPhase::Files;
	TArray<FString> Folders;
	for (const auto& Entry : Q.Elevation)
	{
		const FString Root = URailwayGeoDataSettings::ResolveDataRoot(Entry.DataRoot);
		const FString Path = Root / Entry.Path;
		const bool bSafe = !Entry.Path.Contains(TEXT("..")) && !Entry.Path.Contains(TEXT(":")) && !Entry.Path.StartsWith(TEXT("/")); // drafts can be edited by hand
		const FText Name = FText::FromString(Entry.Path.IsEmpty() ? Entry.DataRoot.ToString() : Entry.Path);
		if (Root.IsEmpty() || !bSafe || !(Entry.bFolder ? IFileManager::Get().DirectoryExists(*Path) : IFileManager::Get().FileExists(*Path)))
		{
			Add(Error, TEXT("Elevation.Gone"), false, TEXT("Elevation"), FText::Format(LOCTEXT("EntryGone", "'{0}' was not found on this computer."), Name), LOCTEXT("EntryGoneFix", "Remove it from the list and choose it again."));
			continue;
		}
		if (!Entry.bFolder)
		{
			Folders.AddUnique(FPaths::GetPath(Path));
			if (IsOneOf(Entry.Path, ElevationTypes)) continue;
			auto& Row = Rows.AddDefaulted_GetRef();
			Row.DataRoot = Entry.DataRoot;
			Row.Path = Entry.Path;
			Row.State = ERailwayGeoFileState::Invalid;
			Row.Message = WhyUnsupported(Entry.Path);
			Add(Error, TEXT("Elevation.Type"), false, TEXT("Elevation"), FText::Format(LOCTEXT("TypeWhat", "{0}: {1}"), Name, Row.Message), LOCTEXT("TypeFix", "Remove the file from the list."));
			continue;
		}
		Folders.AddUnique(Path);
		TArray<FString> All;
		IFileManager::Get().FindFilesRecursive(All, *Path, TEXT("*"), true, false);
		All.Sort();
		int32 Packed = 0, Clouds = 0;
		for (FString File : All)
		{
			if (IsOneOf(File, ElevationTypes)) continue;
			FPaths::NormalizeFilename(File);
			const FString Type = FPaths::GetExtension(File).ToLower();
			if (IsOneOf(File, VectorTypes)) Candidates.Add({Entry.DataRoot, File.Mid(Root.Len()), false});
			else ++Others;
			Packed += Type == TEXT("zip");
			Clouds += Type == TEXT("las") || Type == TEXT("laz");
			if (Type == TEXT("meta")) Folders.AddUnique(FPaths::GetPath(File));
		}
		if (Packed) Add(Warning, TEXT("Elevation.Packed"), false, TEXT("Elevation"), FText::Format(LOCTEXT("PackedWhat", "The folder contains {0} packed {0}|plural(one=file,other=files). Archives are not read."), Packed), LOCTEXT("PackedFix", "Please unpack the archives first if they belong to the route."));
		if (Clouds) Add(Info, TEXT("Elevation.Clouds"), false, NAME_None, FText::Format(LOCTEXT("CloudsWhat", "{0} LiDAR {0}|plural(one=file is,other=files are) not used; point clouds are not supported yet."), Clouds), {});
	}
	for (const FString& Folder : Folders)
	{
		TArray<FString> Texts;
		IFileManager::Get().FindFiles(Texts, *(Folder / TEXT("*.meta")), true, false);
		Texts.Sort();
		for (const FString& File : Texts)
		{
			const auto Hint = ReadMeta(Folder / File);
			if (Hint.IsEmpty()) continue;
			if (Meta.IsEmpty()) Meta = Hint;
			// Different statements are no help. The oldest survey date is the careful one.
			if (Meta.Horizontal != Hint.Horizontal) Meta.Horizontal.Reset();
			if (Meta.Vertical != Hint.Vertical) Meta.Vertical.Reset();
			if (Meta.Copyright != Hint.Copyright) Meta.Copyright.Reset();
			if (Hint.SurveyDate < Meta.SurveyDate) Meta.SurveyDate = Hint.SurveyDate;
		}
	}
	FString Why;
	if (!FRailwayTerrainCorridorService::ListSourceFiles(*Plan, Listed, Why))
	{
		Listed.Reset();
		if (!Issues.ContainsByPredicate([](const auto& I) { return I.Code == TEXT("Elevation.Gone"); }))
			Add(Error, TEXT("Elevation.Gone"), false, TEXT("Elevation"), FText::FromString(Why), LOCTEXT("ListFix", "Choose the folder again."));
	}
	for (const auto& File : Listed)
	{
		auto& Row = Rows.AddDefaulted_GetRef();
		Row.DataRoot = File.DataRoot;
		Row.Path = File.Entry.RelativePath;
	}
	Probes.SetNum(Listed.Num());
}

void FRailwayGeodataCheck::ReadFiles()
{
	const int32 FirstRow = Rows.Num() - Listed.Num();
	if (Next < Listed.Num())
	{
		// Small batches keep the editor alive and bound the memory for decoded grids.
		const int32 First = Next;
		int64 Bytes = 0;
		while (Next < Listed.Num() && Next - First < 4)
		{
			const int64 Size = FMath::Max<int64>(0, IFileManager::Get().FileSize(*(URailwayGeoDataSettings::ResolveDataRoot(Listed[Next].DataRoot) / Listed[Next].Entry.RelativePath)));
			if (Next > First && Bytes + Size > (int64(96) << 20)) break;
			Bytes += Size;
			++Next;
		}
		ParallelFor(Next - First, [&](int32 K)
		{
			const auto& File = Listed[First + K];
			Probes[First + K] = FRailwayTerrainCorridorService::ProbeFile(File, Plan->SourceSets[File.SourceSet], Earlier);
		}, EParallelForFlags::Unbalanced);
		for (int32 K = First; K < Next; ++K)
		{
			const auto& Probe = Probes[K];
			const auto& File = Probe.File;
			auto& Row = Rows[FirstRow + K];
			Decoded += Probe.bDecoded;
			Row.Sha256 = File.Entry.Sha256;
			Row.SizeBytes = File.Entry.SizeBytes;
			Row.Format = Probe.Format;
			Row.bHorizontalFromFile = !Probe.EmbeddedHorizontal.IsEmpty();
			Row.bVerticalFromFile = !Probe.EmbeddedVertical.IsEmpty();
			Row.Horizontal = Row.bHorizontalFromFile ? Probe.EmbeddedHorizontal : Epsg(File.HorizontalCrs);
			Row.Vertical = Row.bVerticalFromFile ? Probe.EmbeddedVertical : Epsg(File.VerticalCrs);
			if (File.Samples.X > 0)
				Row.Content = FText::Format(LOCTEXT("GridContent", "{0} x {1} heights, spacing {2}, X {3} to {4}, Y {5} to {6}{7}"), File.Samples.X, File.Samples.Y, FText::FromString(Number(File.CellSize, File.CellSize < 0.1 ? 6 : 1)),
					FText::FromString(Number(File.BoundsMin.X, 0)), FText::FromString(Number(File.BoundsMax.X, 0)), FText::FromString(Number(File.BoundsMin.Y, 0)), FText::FromString(Number(File.BoundsMax.Y, 0)),
					File.Error.IsEmpty() ? FText::Format(LOCTEXT("GridRange", ", heights {0} to {1} m"), FText::FromString(Number(File.MinHeight, 1)), FText::FromString(Number(File.MaxHeight, 1))) : FText());
			const auto* Same = File.Error.IsEmpty() ? Probes.FindByPredicate([&](const auto& P) { return &P < &Probe && P.File.Error.IsEmpty() && P.File.Entry.Sha256 == File.Entry.Sha256; }) : nullptr;
			Row.State = !File.Error.IsEmpty() ? ERailwayGeoFileState::Invalid : Same ? ERailwayGeoFileState::NotNeeded : ERailwayGeoFileState::Valid;
			if (Same) Row.Message = FText::Format(LOCTEXT("SameContent", "Same content as {0}. It is used only once."), FText::FromString(Same->File.Entry.RelativePath));
			else if (File.Error.IsEmpty() && File.ValidSamples < int64(File.Samples.X) * File.Samples.Y)
			{
				Row.State = ERailwayGeoFileState::Partial;
				Row.Message = FText::Format(LOCTEXT("Gaps", "{0} % of the file has no heights. These places stay empty."), FText::FromString(Number(100.0 - 100.0 * File.ValidSamples / (double(File.Samples.X) * File.Samples.Y), 1)));
			}
			else if (!File.Error.IsEmpty() && File.Samples.X > 0)
			{
				const auto& Set = Plan->SourceSets[File.SourceSet];
				const FString H = Epsg(Set.HorizontalCrs), V = Epsg(Set.VerticalCrs);
				if ((Row.bHorizontalFromFile && !H.IsEmpty() && H != Probe.EmbeddedHorizontal) || (Row.bVerticalFromFile && !V.IsEmpty() && V != Probe.EmbeddedVertical))
				{
					Row.Message = FText::Format(LOCTEXT("Contradiction", "The file states {0}, but {1} was entered."), FText::FromString(Probe.EmbeddedHorizontal + (Row.bVerticalFromFile ? TEXT(" + ") + Probe.EmbeddedVertical : FString())), FText::FromString(H + (V.IsEmpty() ? FString() : TEXT(" + ") + V)));
					Row.Fix = LOCTEXT("ContradictionFix", "Clear the entered system, or remove files that do not belong together.");
				}
				else if (Row.Horizontal.IsEmpty())
				{
					Row.Message = LOCTEXT("NoHorizontal", "The file does not say which coordinate system its positions use.");
					Row.Fix = LOCTEXT("NoHorizontalFix", "Choose the coordinate system of the heights below. The provider states it.");
				}
				else if (Row.Vertical.IsEmpty())
				{
					Row.Message = LOCTEXT("NoVertical", "The file does not say which height system its heights use.");
					Row.Fix = LOCTEXT("NoVerticalFix", "Choose the height system below. The provider states it, often in a text file beside the data.");
				}
				else Row.Message = FText::FromString(File.Error);
			}
			else if (!File.Error.IsEmpty())
			{
				Row.Message = FText::FromString(File.Error);
				Row.Fix = LOCTEXT("DamagedFix", "Download the file again or remove it.");
			}
		}
	}
	for (int32 K = Next; K < FMath::Min(Next + 4, Listed.Num()); ++K) Rows[FirstRow + K].State = ERailwayGeoFileState::Checking;
	if (Next < Listed.Num()) return;

	int32 Usable = 0, Damaged = 0, NoHorizontal = 0, NoVertical = 0, Conflicts = 0;
	for (int32 K = 0; K < Listed.Num(); ++K)
	{
		const auto& Row = Rows[FirstRow + K];
		const auto& Probe = Probes[K];
		if (Probe.File.Error.IsEmpty()) ++Usable;
		else if (Probe.File.Samples.X <= 0 || (!Row.Horizontal.IsEmpty() && !Row.Vertical.IsEmpty() && Row.Fix.IsEmpty())) ++Damaged;
		else if (Row.Horizontal.IsEmpty()) ++NoHorizontal;
		else if (Row.Vertical.IsEmpty()) ++NoVertical;
		else ++Conflicts;
	}
	if (NoHorizontal) Add(Error, TEXT("Elevation.Crs"), false, TEXT("Horizontal"), FText::Format(LOCTEXT("NoHorizontalAll", "{0} {0}|plural(one=file does,other=files do) not state a coordinate system."), NoHorizontal), LOCTEXT("NoHorizontalAllFix", "Choose the coordinate system that the provider states."));
	if (NoVertical) Add(Error, TEXT("Elevation.HeightSystem"), false, TEXT("Vertical"), FText::Format(LOCTEXT("NoVerticalAll", "{0} {0}|plural(one=file does,other=files do) not state a height system. A wrong one would shift the terrain."), NoVertical), LOCTEXT("NoVerticalAllFix", "Choose the height system that the provider states."));
	if (Conflicts) Add(Error, TEXT("Elevation.Conflict"), false, TEXT("Horizontal"), FText::Format(LOCTEXT("ConflictAll", "{0} {0}|plural(one=file states,other=files state) another system than the entered one."), Conflicts), LOCTEXT("ConflictAllFix", "Clear the entered system, or remove the files that do not belong to it."));
	if (Damaged) Add(Warning, TEXT("Elevation.Damaged"), false, TEXT("Elevation"), FText::Format(LOCTEXT("DamagedAll", "{0} {0}|plural(one=file,other=files) cannot be used and will be ignored. The list shows the reason."), Damaged), LOCTEXT("DamagedAllFix", "Download the files again if their area is needed."));
	if (!Q.Elevation.IsEmpty() && !Usable && !NoHorizontal && !NoVertical && !Conflicts)
		Add(Error, TEXT("Elevation.None"), false, TEXT("Elevation"), LOCTEXT("NothingUsable", "No usable elevation file was found."), LOCTEXT("NothingUsableFix", "Choose GeoTIFF (.tif), ASC or XYZ files, or the folder that contains them."));
	Phase = EPhase::Corridor;
}

void FRailwayGeodataCheck::PlanCorridor()
{
	const bool bBlocked = Issues.ContainsByPredicate([](const auto& I) { return I.bReference && I.Severity == Error && I.Code != TEXT("Reference.Approximation"); });
	const bool bLine = !Plan->Corridor.Reference.IsNull() && !Found.IsEmpty() && !Q.FeatureIds.IsEmpty();
	if (!Frame || !bLine || bBlocked || !FMath::IsFinite(Q.HalfWidthMeters) || Q.HalfWidthMeters < 1 || Q.HalfWidthMeters > 50000) return Conclude();
	if (!Analysis)
	{
		FString Report;
		if (!FRailwayTerrainCorridorService::Plan(*Plan, *Frame, Route, Report) || !FRailwayTerrainCorridorService::CollectLines(*Plan, *Frame, Centrelines, Report))
		{
			Add(Error, TEXT("Corridor.Plan"), false, TEXT("CorridorMeters"), FText::FromString(Report), LOCTEXT("PlanFix", "Check the reference line and the corridor width."));
			return Conclude();
		}
		bPlanned = true;
		Text = Report;
		// Without an analysis nothing is known about the heights, whatever an earlier check with other files has found.
		const auto WithoutHeights = [this]
		{
			for (auto& Tile : Plan->Tiles)
			{
				Tile.Coverage = ERailwayTileCoverage::Unknown;
				Tile.ValidSamples = Tile.MissingSamples = 0;
				Tile.Sources.Reset();
				Tile.InputHash.Reset();
				Tile.bHasZRange = false;
				Tile.Diagnostics.Reset();
			}
			Conclude();
		};
		if (!Probes.ContainsByPredicate([](const auto& P) { return P.File.Error.IsEmpty(); })) return WithoutHeights();
		RailwayRaster::FOperations Ops;
		FRailwayRasterSettings Raster;
		Raster.bAcceptWgs84Etrs89Approximation = true;
		const bool bAsk = !Q.bAcceptWgs84Etrs89Approximation && Probes.ContainsByPredicate([&](const auto& P)
		{
			FString Ignored;
			return P.File.Error.IsEmpty() && !Ops.Create(P.File.HorizontalCrs, P.File.VerticalCrs, {}, *Frame, Ignored) && Ops.Create(P.File.HorizontalCrs, P.File.VerticalCrs, Raster, *Frame, Ignored);
		});
		if (bAsk)
		{
			Add(Error, TEXT("Elevation.Approximation"), false, TEXT("HeightApproximation"), LOCTEXT("HeightApproximation", "The route uses WGS 84 and the heights use ETRS89, or the other way round. The difference is below about one metre and there is no exact conversion."),
				LOCTEXT("HeightApproximationFix", "Confirm the approximation. For an exact position, create the route with ETRS89 (4258)."));
			return WithoutHeights();
		}
		// The analysis reuses what was just decoded.
		for (const auto& Probe : Probes)
			if (Probe.File.Error.IsEmpty() && !Plan->Files.ContainsByPredicate([&Probe](const auto& F) { return F.Error.IsEmpty() && F.Entry.Sha256 == Probe.File.Entry.Sha256 && F.OptionsHash == Probe.File.OptionsHash; }))
				Plan->Files.Add(Probe.File);
		if (!IFileManager::Get().DirectoryExists(*FRailwayTerrainCorridorService::CacheFolder(Route)) && FRailwayGeodataImport::FindManifests(Route).IsEmpty()) OwnCache = Route;
		Analysis = MakeUnique<FRailwayCorridorAnalysis>(*Plan, *Frame, Route);
		return;
	}
	if (Analysis->Step()) return;
	Text = Analysis->Report();
	if (!Analysis->Succeeded())
	{
		TArray<FString> Reasons = Plan->Diagnostics;
		for (const auto& File : Plan->Files) if (!File.Error.IsEmpty()) Reasons.AddUnique(File.Entry.RelativePath + TEXT(": ") + File.Error);
		for (const auto& Tile : Plan->Tiles) if (Tile.Coverage == ERailwayTileCoverage::Unknown) for (const FString& D : Tile.Diagnostics) Reasons.AddUnique(D);
		if (Reasons.IsEmpty()) Reasons.Add(Text.TrimStartAndEnd().Left(600));
		if (Reasons.Num() > 5) Reasons.SetNum(5);
		Add(Error, TEXT("Corridor.Analysis"), false, TEXT("Elevation"), FText::Format(LOCTEXT("AnalysisWhat", "The coverage could not be determined for every tile. {0}"), FText::FromString(FString::Join(Reasons, TEXT("\n")))), LOCTEXT("AnalysisFix", "Check the listed files and systems."));
	}
	Analysis.Reset();
	Next = 0;
	Nearest = TNumericLimits<double>::Max();
	Phase = EPhase::Measure;
}

void FRailwayGeodataCheck::Measure()
{
	// Distance from the line to the nearest place without a height, sampled every 10 m on the evaluated tiles themselves.
	while (Next < Plan->Tiles.Num() && Plan->Tiles[Next].Coverage == ERailwayTileCoverage::Full) ++Next;
	if (Next >= Plan->Tiles.Num()) return Conclude();
	const int32 Index = Next++;
	const auto& Tile = Plan->Tiles[Index];
	FRasterGrid Grid;
	if (Tile.Coverage == ERailwayTileCoverage::Partial)
	{
		FString Ignored;
		if (!FRailwayTerrainCorridorService::LoadTile(*Plan, *Frame, Index, {}, Grid, Ignored)) Grid = {}; // count it as not covered
	}
	const FBox2D Area(Tile.MinRouteMeters, Tile.MaxRouteMeters);
	TArray<TPair<FVector2D, FVector2D>> Near;
	for (const auto& L : Centrelines)
		for (int32 K = 1; K < L.Num(); ++K)
		{
			FBox2D Box(ForceInit);
			Box += L[K - 1];
			Box += L[K];
			if (Box.ExpandBy(FMath::Min(Nearest, Q.HalfWidthMeters)).Intersect(Area)) Near.Emplace(L[K - 1], L[K]);
		}
	const int32 Stride = FMath::Max(1, FMath::RoundToInt32(10 / Tile.CellSizeMeters));
	const int32 N = Tile.Samples;
	const auto IsValidAt = [&Grid, N](int32 X, int32 Y) { return !Grid.Valid.empty() && Grid.Valid[size_t(Y) * N + X] != 0; };
	for (int32 Y = 0; Y < N; ++Y)
		for (int32 X = 0; X < N; ++X)
		{
			// Tile grids run with X along the columns and Y along the rows of the route frame.
			if (IsValidAt(X, Y)) continue;
			// Inside large gaps every tenth metre is enough; the edges count completely, so that no small hole is missed.
			const bool bEdge = !Grid.Valid.empty() && ((X > 0 && IsValidAt(X - 1, Y)) || (X + 1 < N && IsValidAt(X + 1, Y)) || (Y > 0 && IsValidAt(X, Y - 1)) || (Y + 1 < N && IsValidAt(X, Y + 1)));
			if (!bEdge && (X % Stride || Y % Stride)) continue;
			const FVector2D P = Tile.MinRouteMeters + FVector2D(X, Y) * Tile.CellSizeMeters;
			for (const auto& S : Near) Nearest = FMath::Min(Nearest, DistanceToSegment(P, S.Key, S.Value));
		}
}

void FRailwayGeodataCheck::Conclude()
{
	Phase = EPhase::Done;
	const int32 FirstRow = Rows.Num() - Listed.Num();
	if (!Q.Elevation.IsEmpty() && Plan->Corridor.Reference.IsNull() && !Q.Reference.IsSet())
		Add(Error, TEXT("Reference.Needed"), false, TEXT("Reference"), LOCTEXT("NeedLine", "The heights are selected along a reference line, but no line is chosen."), LOCTEXT("NeedLineFix", "Choose a reference line, or remove the elevation data."));
	if (!Frame && !Q.IsEmpty())
		Add(Info, TEXT("Corridor.NoOrigin"), false, NAME_None, LOCTEXT("NoOrigin", "Corridor and coverage can be shown as soon as the origin of the route is complete."), {});
	if (!bPlanned) return;

	int64 Valid = 0, All = 0;
	for (const auto& Tile : Plan->Tiles)
	{
		Result.Full += Tile.Coverage == ERailwayTileCoverage::Full;
		Result.Partial += Tile.Coverage == ERailwayTileCoverage::Partial;
		Result.Missing += Tile.Coverage == ERailwayTileCoverage::Missing;
		Result.Unknown += Tile.Coverage == ERailwayTileCoverage::Unknown;
		Valid += Tile.ValidSamples;
		All += int64(Tile.Samples) * Tile.Samples;
	}
	Result.ValidShare = All ? double(Valid) / All : 0;
	const bool bAnalysed = Result.Unknown < Result.Tiles();
	if (bAnalysed) Result.CoveredHalfWidthMeters = Nearest > Q.HalfWidthMeters ? Q.HalfWidthMeters : FMath::Max(0.0, FMath::FloorToDouble((Nearest - 10) / 10) * 10);
	Result.Cost.TilesFull = Result.Full;
	Result.Cost.TilesPartial = Result.Partial;
	Result.Cost.TilesMissing = Result.Missing;
	Result.Cost.TilesUnknown = Result.Unknown;
	Result.Cost.TilesToGenerate = Result.Full + Result.Partial;
	FRailwayTerrainCorridorService::EstimateCost({}, Result.Cost);

	// Needed area in the system of the files, so that it can be compared with the overview map of the provider.
	const auto* First = Probes.FindByPredicate([](const auto& P) { return P.File.Error.IsEmpty(); });
	const auto Horizontal = First ? First->File.HorizontalCrs : !Q.HorizontalCrs.Code.IsEmpty() ? Q.HorizontalCrs : Frame->GeographicCrs;
	RailwayRaster::FOperations Ops;
	FRailwayRasterSettings Raster;
	Raster.bAcceptWgs84Etrs89Approximation = Q.bAcceptWgs84Etrs89Approximation;
	FString Ignored;
	if (Frame->bHasGeographicReference && Ops.Create(Horizontal, First ? First->File.VerticalCrs : Frame->VerticalCrs, Raster, *Frame, Ignored))
	{
		Result.Crs = Epsg(Horizontal);
		for (const auto& Tile : Plan->Tiles)
			for (const FVector2D& P : {Tile.MinRouteMeters, Tile.MaxRouteMeters, FVector2D(Tile.MinRouteMeters.X, Tile.MaxRouteMeters.Y), FVector2D(Tile.MaxRouteMeters.X, Tile.MinRouteMeters.Y)})
				if (const auto S = Ops.ToSource({P.X, P.Y}); S.IsOk()) Result.Needed += FVector2D(S.Value().X, S.Value().Y);
	}
	if (!bAnalysed)
	{
		Add(Info, TEXT("Corridor.NoHeights"), false, NAME_None, FText::Format(Listed.IsEmpty() ? LOCTEXT("NoHeights", "The corridor needs {0} tiles of 1 km. No elevation data is chosen for them yet.") : LOCTEXT("NoUsableHeights", "The corridor needs {0} tiles of 1 km. The coverage is shown as soon as an elevation file is usable."), Result.Tiles()), {});
		return;
	}
	TMap<FString, int32> Uses;
	for (const auto& Tile : Plan->Tiles) for (const FString& Sha : Tile.Sources) ++Uses.FindOrAdd(Sha);
	for (int32 K = 0; K < Listed.Num(); ++K)
	{
		auto& Row = Rows[FirstRow + K];
		if (Row.State != ERailwayGeoFileState::Valid && Row.State != ERailwayGeoFileState::Partial) continue;
		Row.Tiles = Uses.FindRef(Row.Sha256);
		if (Row.Tiles) continue;
		Row.State = ERailwayGeoFileState::NotNeeded;
		Row.Message = LOCTEXT("Outside", "The file lies outside the corridor. It stays in the folder and is not used.");
	}
	if (Result.Full + Result.Partial == 0)
		Add(Error, TEXT("Corridor.Elsewhere"), false, TEXT("Elevation"), LOCTEXT("Elsewhere", "The elevation files do not cover any part of the corridor."), LOCTEXT("ElsewhereFix", "Compare the needed area with the area of the files. Origin, reference line and heights must belong to the same region."));
	else if (Result.Partial + Result.Missing > 0)
		Add(Warning, TEXT("Corridor.Gaps"), false, TEXT("Elevation"),
			FText::Format(LOCTEXT("GapsWhat", "Only {0} of {1} tiles are complete: {2} are partly covered and {3} have no heights. Nothing is invented for the missing places."), Result.Full, Result.Tiles(), Result.Partial, Result.Missing),
			Result.CoveredHalfWidthMeters >= 10 ? FText::Format(LOCTEXT("GapsNarrow", "Add files for the missing area. The present files are complete up to {0} m on each side of the line."), FText::FromString(Number(Result.CoveredHalfWidthMeters, 0)))
				: LOCTEXT("GapsLine", "Add files for the missing area. A part of the line itself has no heights."));
}

// ------------------------------------------------------------------------------------------------ import

TArray<URailwayTerrainCorridorAsset*> FRailwayGeodataImport::FindManifests(FName RouteId)
{
	TArray<FAssetData> Assets;
	IAssetRegistry::GetChecked().GetAssetsByClass(URailwayTerrainCorridorAsset::StaticClass()->GetClassPathName(), Assets);
	TArray<URailwayTerrainCorridorAsset*> Result;
	for (const auto& Asset : Assets)
		if (auto* Manifest = Cast<URailwayTerrainCorridorAsset>(Asset.GetAsset()); Manifest && Manifest->RouteDefinitionId == RouteId) Result.AddUnique(Manifest);
	return Result;
}

TArray<FRailwayProvenancePreset> FRailwayGeodataImport::Presets(bool bReference)
{
	TArray<FRailwayProvenancePreset> List;
	if (bReference)
	{
		FRailwayGeoDataProvenance Own;
		Own.Provider = TEXT("Own work");
		Own.ProductName = TEXT("Self-drawn reference line");
		Own.LicenseIdScheme = ERailwayLicenseIdScheme::Proprietary;
		Own.LicenseId = TEXT("Own work");
		Own.bCommercialUseAllowed = Own.bRedistributionAllowed = true;
		List.Add({LOCTEXT("OwnLine", "I drew the line myself"), Own});
		FRailwayGeoDataProvenance Osm;
		Osm.Provider = TEXT("OpenStreetMap contributors");
		Osm.ProductName = TEXT("OpenStreetMap");
		Osm.SourceUrl = TEXT("https://www.openstreetmap.org/copyright");
		Osm.LicenseId = TEXT("ODbL-1.0");
		Osm.LicenseUrl = TEXT("https://opendatacommons.org/licenses/odbl/1-0/");
		Osm.Attribution = TEXT("\u00A9 OpenStreetMap contributors");
		Osm.bCommercialUseAllowed = Osm.bRedistributionAllowed = true;
		List.Add({LOCTEXT("OsmLine", "OpenStreetMap"), Osm});
	}
	else
	{
		// Checked on 2026-12-23 against the terms of use 5.0 (2024-03-01) delivered with the data.
		FRailwayGeoDataProvenance Lsa;
		Lsa.Provider = TEXT("LVermGeo Sachsen-Anhalt");
		Lsa.ProductName = TEXT("DGM1");
		Lsa.SourceUrl = TEXT("https://www.lvermgeo.sachsen-anhalt.de/de/gdp-dgm-dom-lsa.html");
		Lsa.LicenseIdScheme = ERailwayLicenseIdScheme::Official;
		Lsa.LicenseId = TEXT("dl-de/by-2-0");
		Lsa.LicenseUrl = TEXT("https://www.govdata.de/dl-de/by-2-0");
		Lsa.Attribution = TEXT("\u00A9 GeoBasis-DE / LVermGeo ST");
		Lsa.bCommercialUseAllowed = Lsa.bRedistributionAllowed = true;
		List.Add({LOCTEXT("LsaHeights", "DGM1 of Saxony-Anhalt"), Lsa});
	}
	return List;
}

void FRailwayGeodataImport::CheckProvenance(const FRailwayGeoDataProvenance& P, bool bReference, TArray<FRailwayGeodataProblem>& Out)
{
	auto Refuse = [&](const TCHAR* Field, const FText& What, const FText& Fix) { Out.Add({Error, FName(FString(TEXT("Provenance.")) + Field), bReference, Field, What, Fix}); };
	const FText Known = LOCTEXT("FieldFix", "The provider states it on the download page or in a text beside the data.");
	const TTuple<const TCHAR*, const FString*, FText> Needed[] = {
		{TEXT("Provider"), &P.Provider, LOCTEXT("NoProvider", "The provider of the data is missing.")},
		{TEXT("ProductName"), &P.ProductName, LOCTEXT("NoProduct", "The name of the data set is missing.")},
		{TEXT("LicenseId"), &P.LicenseId, LOCTEXT("NoLicense", "The licence is missing.")},
		{TEXT("Attribution"), &P.Attribution, LOCTEXT("NoAttribution", "The source note is missing. It has to be shown with the finished route.")},
		{TEXT("LicenseReviewedBy"), &P.LicenseReviewedBy, LOCTEXT("NoReviewer", "The person who checked the licence is missing.")}};
	for (const auto& [Field, Value, What] : Needed)
		if (Value->TrimStartAndEnd().IsEmpty()) Refuse(Field, What, FCString::Strcmp(Field, TEXT("LicenseReviewedBy")) ? Known : LOCTEXT("ReviewerFix", "Read the licence and enter your name or pseudonym."));
	if (P.SourceUrl.Contains(TEXT("@")) || P.SourceUrl.Contains(TEXT("token="))) Refuse(TEXT("SourceUrl"), LOCTEXT("UrlSecret", "The address contains personal access data."), LOCTEXT("UrlSecretFix", "Enter the public address of the download page."));
	auto IsDate = [](FString Date)
	{
		if (Date.Len() == 4) Date += TEXT("-01");
		if (Date.Len() == 7) Date += TEXT("-01");
		FDateTime Parsed;
		return Date.Len() == 10 && Date[4] == '-' && Date[7] == '-' && FDateTime::ParseIso8601(*Date, Parsed);
	};
	const TTuple<const TCHAR*, const FString*, FText> Dates[] = {
		{TEXT("AcquisitionDate"), &P.AcquisitionDate, bReference ? LOCTEXT("DrawnDate", "The date of the line") : LOCTEXT("SurveyDate", "The date of the survey")},
		{TEXT("DownloadDate"), &P.DownloadDate, LOCTEXT("GotDate", "The date of the download")},
		{TEXT("LicenseReviewDate"), &P.LicenseReviewDate, LOCTEXT("ReviewDate", "The date of the licence check")}};
	for (const auto& [Field, Value, What] : Dates)
		if (!IsDate(*Value)) Refuse(Field, FText::Format(Value->IsEmpty() ? LOCTEXT("DateMissing", "{0} is missing.") : LOCTEXT("DateWrong", "{0} is not a valid date."), What),
			LOCTEXT("DateFix", "Write year, month and day like 2024-08-13. A year alone (2024) or year and month (2024-08) also work."));
}

TArray<FRailwayGeodataProblem> FRailwayGeodataImport::CheckInputs(const FRailwayGeodataInputs& Q, bool bHasReference)
{
	TArray<FRailwayGeodataProblem> Out;
	if (Q.Reference.IsSet()) CheckProvenance(Q.ReferenceProvenance, true, Out);
	if (!Q.Elevation.IsEmpty())
	{
		CheckProvenance(Q.ElevationProvenance, false, Out);
		if (!Q.Reference.IsSet() && !bHasReference)
			Out.Add({Error, TEXT("Reference.Needed"), false, TEXT("Elevation"), LOCTEXT("NeedLine", "The heights are selected along a reference line, but no line is chosen."), LOCTEXT("NeedLineFix", "Choose a reference line, or remove the elevation data.")});
	}
	if ((!Q.IsEmpty() || bHasReference) && (!FMath::IsFinite(Q.HalfWidthMeters) || Q.HalfWidthMeters < 1 || Q.HalfWidthMeters > 50000))
		Out.Add({Error, TEXT("Corridor.Width"), false, TEXT("CorridorMeters"), LOCTEXT("WidthWhat", "The corridor width is not usable."), LOCTEXT("WidthFix", "Enter 1 to 50000 m on each side of the line.")});
	return Out;
}

FRailwayVectorImportRequest FRailwayGeodataImport::VectorRequest(const FRailwayGeodataInputs& Q, const URailwayGeoDefinition& Geo, const FString& Folder, FName Id)
{
	FRailwayVectorImportRequest Request;
	Request.Geo = const_cast<URailwayGeoDefinition*>(&Geo);
	Request.File.FilePath = Q.Reference.Path;
	Request.DataRoot = Q.Reference.DataRoot;
	Request.DestinationFolder = Folder;
	Request.DefinitionId = Id;
	Request.DisplayName = FText::FromString(FPaths::GetBaseFilename(Q.Reference.Path));
	Request.Provenance = Q.ReferenceProvenance;
	Request.Settings = Q.ReferenceSettings;
	return Request;
}

URailwayGeoSourceDefinition* FRailwayGeodataImport::ImportReference(const FRailwayGeodataInputs& Q, const URailwayGeoDefinition& Geo, const FString& Folder, FName Id, bool& bCreated, FText& Error)
{
	bCreated = false;
	const auto Request = VectorRequest(Q, Geo, Folder, Id);
	TArray<FRailwayGeoDiagnostic> Notes;
	const FString Package = Folder / Id.ToString();
	URailwayGeoSourceDefinition* Result = nullptr;
	if (FPackageName::DoesPackageExist(Package) || FindPackage(nullptr, *Package))
	{
		// After an interruption the line may be there already.
		auto* Present = LoadObject<URailwayGeoSourceDefinition>(nullptr, *(Package + TEXT(".") + Id.ToString()), nullptr, LOAD_NoWarn | LOAD_Quiet);
		const auto* Fresh = FGeoVectorImportService::Read(Request, Notes, Error);
		if (Present && Fresh && Present->Files.Num() == 1 && Present->Files[0].Sha256 == Fresh->Files[0].Sha256 && Present->SettingsHash == Fresh->SettingsHash &&
			Present->VectorData.OriginGroupHash == Fresh->VectorData.OriginGroupHash && Present->VectorData.RouteGeo.ToSoftObjectPath() == Fresh->VectorData.RouteGeo.ToSoftObjectPath()) return Present;
		if (Fresh) Error = FText::Format(LOCTEXT("NameTaken", "'{0}' exists already and contains something else. It was not changed."), FText::FromString(Package));
	}
	else Result = FGeoVectorImportService::Import(Request, Notes, Error);
	bCreated = Result != nullptr;
	if (!Result)
		for (const auto& D : Notes) if (D.Severity == ERailwayGeoDiagnosticSeverity::Error) Error = FText::Format(LOCTEXT("ErrorDetail", "{0}\n{1}"), Error, FText::FromString(D.Message));
	return Result;
}

URailwayTerrainCorridorAsset* FRailwayGeodataImport::MakeManifest(const FRailwayGeodataInputs& Q, URailwayGeoSourceDefinition* Reference, const URailwayTerrainCorridorAsset* Existing, const URailwayTerrainCorridorAsset* Checked)
{
	auto* Work = Existing ? DuplicateObject<URailwayTerrainCorridorAsset>(Existing, GetTransientPackage()) : NewObject<URailwayTerrainCorridorAsset>(GetTransientPackage());
	Work->ClearFlags(RF_Public | RF_Standalone | RF_Transactional);
	Work->SetFlags(RF_Transient);
	if (Reference) Work->Corridor.Reference = Reference;
	if (!Q.FeatureIds.IsEmpty()) Work->Corridor.FeatureIds = Q.FeatureIds;
	else if (Q.Reference.IsSet()) Work->Corridor.FeatureIds.Reset();
	Work->Corridor.HalfWidthMeters = Q.HalfWidthMeters;
	for (auto& Set : MakeSets(Q))
	{
		// The same folder again means new settings, not a second copy.
		auto* Same = Work->SourceSets.FindByPredicate([&Set](const auto& S)
		{
			return S.DataRoot == Set.DataRoot && S.Files.IsEmpty() == Set.Files.IsEmpty() && (Set.Files.IsEmpty() ? S.Directory.Equals(Set.Directory, ESearchCase::IgnoreCase) : S.Files == Set.Files);
		});
		if (Same)
		{
			// Columns, recursion and geoid grid are set elsewhere and stay.
			Same->HorizontalCrs = Set.HorizontalCrs;
			Same->VerticalCrs = Set.VerticalCrs;
			Same->bAcceptWgs84Etrs89Approximation = Set.bAcceptWgs84Etrs89Approximation;
			Same->Provenance = Set.Provenance;
		}
		else Work->SourceSets.Add(MoveTemp(Set));
	}
	if (Q.bAcceptWgs84Etrs89Approximation) for (auto& Set : Work->SourceSets) Set.bAcceptWgs84Etrs89Approximation = true; // the consent counts for the route
	if (!Checked || Work->SourceSets.IsEmpty()) return Work; // no sources: results of an earlier check with files do not apply
	for (const auto& File : Checked->Files)
		if (File.Error.IsEmpty() && !Work->Files.ContainsByPredicate([&File](const auto& F) { return F.Error.IsEmpty() && F.Entry.Sha256 == File.Entry.Sha256 && F.OptionsHash == File.OptionsHash; })) Work->Files.Add(File);
	for (const auto& Tile : Checked->Tiles)
	{
		auto* Mine = Work->Tiles.FindByPredicate([&Tile](const auto& T) { return T.Level == Tile.Level && T.Key == Tile.Key; });
		if (!Mine) Work->Tiles.Add(Tile);
		else if (Mine->InputHash != Tile.InputHash && Tile.Generation == Mine->Generation && Tile.Blocks == Mine->Blocks) *Mine = Tile;
	}
	return Work;
}

bool FRailwayGeodataImport::HasFilesOf(const URailwayTerrainCorridorAsset& Work, const URailwayTerrainCorridorAsset& Checked)
{
	for (const auto& File : Checked.Files)
		if (File.Error.IsEmpty() && !Work.Files.ContainsByPredicate([&File](const auto& F) { return F.Error.IsEmpty() && F.Entry.Sha256 == File.Entry.Sha256; })) return false;
	return true;
}

bool FRailwayGeodataImport::MakeCorridorRequest(const URailwayRouteDefinition& Route, UWorld* World, FRailwayCorridorRequest& Out, FText& Why)
{
	const auto Manifests = FindManifests(Route.DefinitionId);
	const auto* Geo = Route.Geo.LoadSynchronous();
	if (Manifests.IsEmpty()) { Why = LOCTEXT("NoManifest", "The route has no geodata yet. Use Tools > Railway > Import Geodata."); return false; }
	if (Manifests.Num() > 1) { Why = LOCTEXT("TwoManifests", "The route has more than one corridor manifest. Delete the ones that are not needed."); return false; }
	const auto& Manifest = *Manifests[0];
	if (!Geo || !FRailwayTerrainCorridorService::IsCurrent(Manifest, *Geo)) { Why = LOCTEXT("OldManifest", "Origin, line, width or sources changed since the last check. Check the geodata again."); return false; }
	if (!Manifest.Tiles.ContainsByPredicate([](const auto& T) { return T.Coverage == ERailwayTileCoverage::Full || T.Coverage == ERailwayTileCoverage::Partial; })) { Why = LOCTEXT("NoHeightData", "The route has no elevation data for its corridor yet."); return false; }
	if (!IsConsistent(Route, Manifest, Why)) return false;
	ARailwayRouteAnchor* Anchor = nullptr;
	int32 Anchors = 0;
	if (World) for (TActorIterator<ARailwayRouteAnchor> It(World); It; ++It) if (It->Route.ToSoftObjectPath() == FSoftObjectPath(&Route)) { Anchor = *It; ++Anchors; }
	if (Anchors != 1) { Why = LOCTEXT("NoAnchor", "Open the level of the route. It must contain exactly one route anchor."); return false; }
	Out.Anchor = Anchor;
	Out.Manifest = Manifests[0];
	Why = {};
	return true;
}

bool FRailwayGeodataImport::IsConsistent(const URailwayRouteDefinition& Route, const URailwayTerrainCorridorAsset& Manifest, FText& Why)
{
	const auto* Terrain = Route.Terrain.LoadSynchronous();
	const auto* Line = Manifest.Corridor.Reference.LoadSynchronous();
	if (!Terrain || !Line) return true;
	const auto& Spec = Terrain->Corridor;
	// The corridor window never sets the line in the definition. Only the geodata import does.
	const bool bImported = !Spec.CentrelineSource.IsNone() || Line->DefinitionId.ToString().StartsWith(ReferenceId(Route.DefinitionId).ToString());
	if (!bImported) return true;
	if (Spec.CentrelineSource != Line->DefinitionId)
		Why = LOCTEXT("LineDiffers", "Terrain settings and elevation data name different reference lines, for example after an interrupted import.");
	else if (Spec.HalfWidthsMeters.Num() == 1 && !FMath::IsNearlyEqual(Spec.HalfWidthsMeters[0], Manifest.Corridor.HalfWidthMeters, 1.e-6))
		Why = FText::Format(LOCTEXT("WidthDiffers", "Terrain settings and elevation data have different corridor widths ({0} m and {1} m on each side), for example after an interrupted import."),
			FText::FromString(FString::SanitizeFloat(Spec.HalfWidthsMeters[0], 0)), FText::FromString(FString::SanitizeFloat(Manifest.Corridor.HalfWidthMeters, 0)));
	else return true;
	return false;
}

bool FRailwayGeodataImport::AlignTerrain(const URailwayRouteDefinition& Route, FText& Error)
{
	auto* Terrain = Route.Terrain.LoadSynchronous();
	const auto* Geo = Route.Geo.LoadSynchronous();
	const auto Manifests = FindManifests(Route.DefinitionId);
	const auto* Line = Manifests.Num() == 1 ? Manifests[0]->Corridor.Reference.LoadSynchronous() : nullptr;
	if (!Terrain || !Geo || !Line || !FRailwayTerrainCorridorService::IsCurrent(*Manifests[0], *Geo))
	{
		Error = LOCTEXT("CannotAlign", "The elevation data of the route is not checked or not unique. Use Import Geodata.");
		return false;
	}
	const FText Name = FText::FromString(Terrain->GetPackage()->GetName());
	if (Terrain->GetPackage()->IsDirty()) { Error = FText::Format(LOCTEXT("AlignUnsaved", "'{0}' has unsaved changes. Save it first."), Name); return false; }
	if (IFileManager::Get().IsReadOnly(*FileOf(*Terrain))) { Error = FText::Format(LOCTEXT("ReadOnly", "'{0}' is write-protected. Nothing was changed. Remove the protection or check the file out first."), Name); return false; }
	const FRailwayCorridorSpec Before = Terrain->Corridor;
	Terrain->Modify();
	Terrain->Corridor.CentrelineSource = Line->DefinitionId;
	if (Terrain->Corridor.HalfWidthsMeters.Num() <= 1) Terrain->Corridor.HalfWidthsMeters = {Manifests[0]->Corridor.HalfWidthMeters};
	Terrain->MarkPackageDirty();
	TArray<FText> Errors;
	if (Terrain->Validate(Errors) && Save(*Terrain)) return true;
	Terrain->Corridor = Before;
	Terrain->GetPackage()->SetDirtyFlag(false);
	Error = Errors.IsEmpty() ? LOCTEXT("TerrainNotSaved", "The terrain definition could not be saved.") : FText::Join(FText::FromString(TEXT(" ")), Errors);
	return false;
}

void FRailwayGeodataImport::RemoveLocalFiles(FName RouteId, const FString& ReferencePackage)
{
	if (!RouteId.IsNone() && FindManifests(RouteId).IsEmpty()) IFileManager::Get().DeleteDirectory(*FRailwayTerrainCorridorService::CacheFolder(RouteId), false, true);
	if (!ReferencePackage.IsEmpty() && !FPackageName::DoesPackageExist(ReferencePackage))
		IFileManager::Get().Delete(*(FPaths::ProjectSavedDir() / FGeoVectorImportService::ReportKey(ReferencePackage)), false, false, true);
}

// ------------------------------------------------------------------------------------------------ later import

TFunction<bool(FName)> FRailwayGeodataUpdate::Fault;

FRailwayGeodataUpdate::~FRailwayGeodataUpdate() { if (!IsFinished()) Cancel(); }

TUniquePtr<FRailwayGeodataUpdate> FRailwayGeodataUpdate::Start(URailwayRouteDefinition& InRoute, const FRailwayGeodataInputs& Inputs, const FRailwayGeodataCheck& Check, FText& Error)
{
	auto* InGeo = InRoute.Geo.LoadSynchronous();
	if (!InGeo) { Error = LOCTEXT("NoGeo", "The route has no geo reference."); return nullptr; }
	const auto Manifests = FRailwayGeodataImport::FindManifests(InRoute.DefinitionId);
	if (Manifests.Num() > 1) { Error = LOCTEXT("TwoManifests", "The route has more than one corridor manifest. Delete the ones that are not needed."); return nullptr; }
	auto* Present = Manifests.IsEmpty() ? nullptr : Manifests[0];
	if (Inputs.IsEmpty() && !Present) { Error = LOCTEXT("Nothing", "No geodata is chosen."); return nullptr; }
	if (!Check.IsDone() || !Check.IsFor(Inputs, InGeo, InRoute.DefinitionId, Present) || !Check.Manifest()) { Error = LOCTEXT("NotChecked", "Check the files again first; something has changed since the last check."); return nullptr; }
	auto All = FRailwayGeodataImport::CheckInputs(Inputs, Present && !Present->Corridor.Reference.IsNull());
	All.Append(Check.Problems());
	for (const auto& Problem : All)
		if (Problem.Severity == ERailwayGeoDiagnosticSeverity::Error) { Error = FText::Format(LOCTEXT("Blocked", "{0} {1}"), Problem.What, Problem.Fix); return nullptr; }

	TUniquePtr<FRailwayGeodataUpdate> Update(new FRailwayGeodataUpdate);
	Update->Phase = EPhase::Done; // nothing to undo until everything below is accepted
	Update->Terrain.Reset(InRoute.Terrain.LoadSynchronous());
	Update->Existing.Reset(Present);
	for (UObject* Asset : TArray<UObject*>{Present, Update->Terrain.Get()})
	{
		if (!Asset) continue;
		const FString File = FileOf(*Asset);
		const FText Name = FText::FromString(Asset->GetPackage()->GetName());
		if (Asset->GetPackage()->IsDirty()) { Error = FText::Format(LOCTEXT("Unsaved", "'{0}' has unsaved changes. Save it first, so that an interrupted import can restore it."), Name); return nullptr; }
		FBackup Backup;
		if (IFileManager::Get().IsReadOnly(*File)) { Error = FText::Format(LOCTEXT("ReadOnly", "'{0}' is write-protected. Nothing was changed. Remove the protection or check the file out first."), Name); return nullptr; }
		if (!FFileHelper::LoadFileToArray(Backup.File, *File)) { Error = FText::Format(LOCTEXT("NoBackup", "'{0}' could not be read."), Name); return nullptr; }
		Backup.Asset.Reset(Asset);
		Backup.Copy.Reset(DuplicateObject<UObject>(Asset, GetTransientPackage()));
		Update->Backups.Add(MoveTemp(Backup));
	}
	Update->Q = Inputs;
	for (const auto& File : Check.Files()) if (File.bReference) Update->ReferenceSha = File.Sha256;
	Update->Route.Reset(&InRoute);
	Update->Geo.Reset(InGeo);
	Update->Folder = FPackageName::GetLongPackagePath(InRoute.GetPackage()->GetName());
	Update->Checked.Reset(DuplicateObject<URailwayTerrainCorridorAsset>(Check.Manifest(), GetTransientPackage()));
	const FName Base = FRailwayGeodataImport::ReferenceId(InRoute.DefinitionId);
	Update->ReferenceId = Base;
	for (int32 K = 2; FPackageName::DoesPackageExist(Update->Folder / Update->ReferenceId.ToString()) || FindPackage(nullptr, *(Update->Folder / Update->ReferenceId.ToString())); ++K)
		Update->ReferenceId = FName(FString::Printf(TEXT("%s_%d"), *Base.ToString(), K));
	Update->Phase = EPhase::Reference;
	return Update;
}

double FRailwayGeodataUpdate::Fraction() const { return Phase == EPhase::Corridor && Analysis ? 0.1 + 0.8 * Analysis->Fraction() : Phase == EPhase::Reference ? 0 : Phase == EPhase::Save ? 0.9 : 1; }

FText FRailwayGeodataUpdate::What() const
{
	return Phase == EPhase::Reference ? LOCTEXT("ImportLine", "Importing the reference line") : Phase == EPhase::Corridor ? (Analysis && !Analysis->What().IsEmpty() ? FText::FromString(Analysis->What()) : LOCTEXT("ImportHeights", "Assigning the elevation files"))
		: Phase == EPhase::Save ? LOCTEXT("SaveAll", "Saving the assets of the route") : FText();
}

bool FRailwayGeodataUpdate::Step()
{
	if (Phase == EPhase::Reference)
	{
		if (Import()) Phase = EPhase::Corridor;
	}
	else if (Phase == EPhase::Corridor)
	{
		if (Analysis && Analysis->Step()) return true;
		if (Analysis && !Analysis->Succeeded()) Fail(FText::FromString(Analysis->Report()));
		else if (Analysis && !FRailwayGeodataImport::HasFilesOf(*Work, *Checked)) Fail(LOCTEXT("FilesChanged", "The files have changed since they were checked. Check them again."));
		else Phase = EPhase::Save;
	}
	else if (Phase == EPhase::Save)
	{
		if (SaveAll())
		{
			bSucceeded = true;
			Phase = EPhase::Done;
		}
	}
	return !IsFinished();
}

bool FRailwayGeodataUpdate::Import()
{
	URailwayGeoSourceDefinition* Reference = nullptr;
	if (Q.Reference.IsSet())
	{
		FText Why = LOCTEXT("TestFault", "Test fault");
		bool bCreated = false;
		if (!Fault || !Fault(TEXT("Reference"))) Reference = FRailwayGeodataImport::ImportReference(Q, *Geo, Folder, ReferenceId, bCreated, Why);
		if (!Reference) { Fail(Why); return false; }
		if (bCreated) Created.Emplace(Reference);
		if (Reference->Files.IsEmpty() || Reference->Files[0].Sha256 != ReferenceSha) { Fail(LOCTEXT("LineChanged", "The file with the reference line has changed since it was checked. Check it again.")); return false; }
		Packages.Add(Reference->GetPackage()->GetName());
	}
	Work.Reset(FRailwayGeodataImport::MakeManifest(Q, Reference, Existing.Get(), Checked.Get()));
	if (!Work->SourceSets.IsEmpty()) Analysis = MakeUnique<FRailwayCorridorAnalysis>(*Work, *Geo, Route->DefinitionId);
	else if (FString Why; !FRailwayTerrainCorridorService::Plan(*Work, *Geo, Route->DefinitionId, Why)) { Fail(FText::FromString(Why)); return false; }
	return true;
}

bool FRailwayGeodataUpdate::SaveAll()
{
	FString Why;
	// The import ran over many frames, in which the user could work on.
	for (const auto& Backup : Backups)
		if (!IsUntouched(Backup))
		{
			Fail(FText::Format(LOCTEXT("EditedMeanwhile", "'{0}' was changed during the import. Your change is kept and nothing was imported. Save it and import again."), FText::FromString(Backup.Asset->GetPackage()->GetName())));
			return false;
		}
	if (Fault && Fault(TEXT("Manifest"))) { Fail(LOCTEXT("TestFault", "Test fault")); return false; }
	if (Existing)
	{
		MarkModified(*Existing);
		Existing->Modify();
		CopyValues(*Work, *Existing);
		Existing->MarkPackageDirty();
		if (!FRailwayTerrainCorridorService::SaveManifest(*Existing, Why)) { Fail(FText::FromString(Why)); return false; }
		Saved.Reset(Existing.Get());
	}
	else
	{
		FName Name = FRailwayGeodataImport::ManifestName(Route->DefinitionId);
		Saved.Reset(FRailwayTerrainCorridorService::CreateManifest(Folder, Name, Why, Work.Get()));
		if (!Saved) { Fail(FText::FromString(Why)); return false; }
		Created.Emplace(Saved.Get());
	}
	Packages.Add(Saved->GetPackage()->GetName());
	if (Fault && Fault(TEXT("Terrain"))) { Fail(LOCTEXT("TestFault", "Test fault")); return false; }
	if (Terrain)
	{
		// The outliner and the validation of the route read the line from here.
		const auto* Reference = Saved->Corridor.Reference.LoadSynchronous();
		MarkModified(*Terrain);
		Terrain->Modify();
		Terrain->Corridor.CentrelineSource = Reference ? Reference->DefinitionId : NAME_None;
		if (auto& Widths = Terrain->Corridor.HalfWidthsMeters; Widths.Num() == 1 || (Widths.IsEmpty() && Terrain->Levels.IsEmpty())) Terrain->Corridor.HalfWidthsMeters = {Q.HalfWidthMeters};
		Terrain->MarkPackageDirty();
		TArray<FText> Errors;
		if (!Terrain->Validate(Errors) || !Save(*Terrain))
		{
			Fail(Errors.IsEmpty() ? LOCTEXT("TerrainNotSaved", "The terrain definition could not be saved.") : FText::Join(FText::FromString(TEXT(" ")), Errors));
			return false;
		}
		Packages.Add(Terrain->GetPackage()->GetName());
	}
	return true;
}

bool FRailwayGeodataUpdate::IsUntouched(const FBackup& Backup) const
{
	TArray<uint8> Now;
	return !Backup.Asset->GetPackage()->IsDirty() && FFileHelper::LoadFileToArray(Now, *FileOf(*Backup.Asset), FILEREAD_Silent) && Now == Backup.File;
}

void FRailwayGeodataUpdate::MarkModified(const UObject& Asset)
{
	for (auto& Backup : Backups) if (Backup.Asset.Get() == &Asset) Backup.bModified = true;
}

void FRailwayGeodataUpdate::Cancel()
{
	if (IsFinished()) return;
	if (Analysis) Analysis->Cancel();
	Fail(LOCTEXT("Cancelled", "The import was cancelled. The route is as before."));
}

void FRailwayGeodataUpdate::Fail(const FText& Why)
{
	Failure = Why;
	Phase = EPhase::Done;
	RollBack();
}

void FRailwayGeodataUpdate::RollBack()
{
	Analysis.Reset();
	Saved.Reset();
	Packages.Reset();
	auto Report = [this](const UObject& Asset) { Failure = FText::Format(LOCTEXT("NotRestored", "{0}\n'{1}' could not be restored. Its file needs a look."), Failure, FText::FromString(Asset.GetPackage()->GetName())); };
	for (const auto& Backup : Backups)
	{
		if (!Backup.bModified) continue;
		CopyValues(*Backup.Copy, *Backup.Asset);
		const FString File = FileOf(*Backup.Asset);
		TArray<uint8> Now;
		if (FFileHelper::LoadFileToArray(Now, *File, FILEREAD_Silent) && Now == Backup.File) Backup.Asset->GetPackage()->SetDirtyFlag(false);
		else if (Save(*Backup.Asset)) {}
		else Report(*Backup.Asset);
	}
	for (const auto& Asset : Created)
	{
		UPackage* Package = Asset->GetPackage();
		const FString Name = Package->GetName(), File = FileOf(*Asset);
		if (!IFileManager::Get().Delete(*File, false, false, true) && IFileManager::Get().FileExists(*File)) { Report(*Asset); continue; }
		FAssetRegistryModule::AssetDeleted(Asset.Get());
		Package->SetDirtyFlag(false);
		Asset->ClearFlags(RF_Public | RF_Standalone);
		Package->Rename(*(TEXT("/Temp/GeoRollback_") + FGuid::NewGuid().ToString()), nullptr, REN_DontCreateRedirectors | REN_DoNotDirty | REN_NonTransactional);
		Asset->MarkAsGarbage();
		Package->MarkAsGarbage();
		FRailwayGeodataImport::RemoveLocalFiles(NAME_None, Name);
	}
	Created.Reset();
}

#undef LOCTEXT_NAMESPACE
