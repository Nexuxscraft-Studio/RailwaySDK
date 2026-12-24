// Console workflow for Build 005.4 vector import (scriptable counterpart of the import window).
#include "GeoVectorCommands.h"
#include "GeoDataSettings.h"
#include "GeoVectorImportService.h"
#include "CrsTransformer.h"
#include "RailwayDefinitions.h"
#include "Editor.h"
#include "GeoUnreal/RailwayGeoSubsystem.h"
#include "HAL/IConsoleManager.h"

DEFINE_LOG_CATEGORY_STATIC(LogRailwayGeoVectorCmd, Log, All);

namespace
{
FString Decode(const FString& In)
{
	FString Out;
	for (int32 I = 0; I < In.Len(); ++I)
	{
		if (In[I] == '%' && I + 2 < In.Len() && FChar::IsHexDigit(In[I + 1]) && FChar::IsHexDigit(In[I + 2]))
		{
			Out.AppendChar(static_cast<TCHAR>(FParse::HexDigit(In[I + 1]) * 16 + FParse::HexDigit(In[I + 2])));
			I += 2;
		}
		else Out.AppendChar(In[I]);
	}
	return Out;
}

TMap<FString, FString> Options(const TArray<FString>& Args, int32 First)
{
	TMap<FString, FString> Out;
	for (int32 I = First; I < Args.Num(); ++I)
	{
		FString Key, Value;
		if (Args[I].Split(TEXT("="), &Key, &Value)) Out.Add(Key.ToLower(), Decode(Value));
	}
	return Out;
}

UWorld* EditorWorld() { return GEditor ? GEditor->GetEditorWorldContext().World() : nullptr; }

void Print(const FString& Text, bool bWarning = false)
{
	TArray<FString> Lines;
	Text.ParseIntoArrayLines(Lines);
	for (const FString& L : Lines)
	{
		if (bWarning) { UE_LOG(LogRailwayGeoVectorCmd, Warning, TEXT("%s"), *L); }
		else { UE_LOG(LogRailwayGeoVectorCmd, Display, TEXT("%s"), *L); }
	}
}

URailwayGeoSourceDefinition* LoadSource(const FString& Path)
{
	auto* Source = LoadObject<URailwayGeoSourceDefinition>(nullptr, *Path);
	if (!Source) Print(TEXT("GeoSource not found: ") + Path, true);
	return Source;
}

void RunProbe(const TArray<FString>& Args)
{
	if (Args.Num() < 1)
	{
		Print(TEXT("Railway.Geo.Vector.Probe <AbsoluteFile> [Key=Value ...]"), true);
		return;
	}
	FRailwayVectorImportRequest Request;
	FString Error;
	if (!RailwayGeoVector::ApplyOptions(Options(Args, 1), Request, Error))
	{
		Print(Error, true);
		return;
	}
	Request.File.FilePath = Args[0];
	Print(RailwayGeoVector::DescribeProbe(FGeoVectorImportService::Probe(Request)));
}

void RunImport(const TArray<FString>& Args)
{
	if (Args.Num() < 5)
	{
		Print(TEXT("Railway.Geo.Vector.Import <RouteOrGeoAsset> <DataRootKey> <RelativeFile> <DestinationFolder> <DefinitionId> [Key=Value ...] [Draw=1]"), true);
		return;
	}
	FRailwayVectorImportRequest Request;
	const auto Opts = Options(Args, 5);
	FString Error;
	if (!RailwayGeoVector::ApplyOptions(Opts, Request, Error))
	{
		Print(Error, true);
		return;
	}
	UObject* Target = LoadObject<URailwayDefinition>(nullptr, *Args[0]);
	if (auto* Route = Cast<URailwayRouteDefinition>(Target)) Request.Route = Route;
	else if (auto* Geo = Cast<URailwayGeoDefinition>(Target)) Request.Geo = Geo;
	else
	{
		Print(TEXT("First argument must be a RailwayRouteDefinition or RailwayGeoDefinition."), true);
		return;
	}
	Request.DataRoot = FName(*Args[1]);
	const FString Root = URailwayGeoDataSettings::ResolveDataRoot(Request.DataRoot);
	if (Root.IsEmpty())
	{
		Print(TEXT("Data root is not mapped or its folder does not exist."), true);
		return;
	}
	Request.File.FilePath = Root / Args[2];
	Request.DestinationFolder = Args[3];
	Request.DefinitionId = FName(*Args[4]);
	TArray<FRailwayGeoDiagnostic> Diagnostics;
	FText Failure;
	URailwayGeoSourceDefinition* Source = FGeoVectorImportService::Import(Request, Diagnostics, Failure);
	Print(FGeoVectorImportService::FormatDiagnostics(Diagnostics), !Source);
	if (!Source)
	{
		Print(Failure.ToString(), true);
		return;
	}
	Print(FString::Printf(TEXT("Created %s with %d feature(s)."), *Source->GetPathName(), Source->VectorData.Features.Num()));
	if (Opts.FindRef(TEXT("draw")) == TEXT("1"))
	{
		FText DrawError;
		if (!FGeoVectorImportService::Draw(EditorWorld(), *Source, 0, DrawError)) Print(DrawError.ToString(), true);
	}
}

void RunReimport(const TArray<FString>& Args)
{
	if (Args.Num() < 1)
	{
		Print(TEXT("Railway.Geo.Vector.Reimport <GeoSourceAsset> [Force=1] [Save=1] [Key=Value settings overrides ...]"), true);
		return;
	}
	auto* Source = LoadSource(Args[0]);
	if (!Source) return;
	const auto Opts = Options(Args, 1);
	TOptional<FRailwayVectorSettings> Override;
	TMap<FString, FString> SettingsOpts = Opts;
	SettingsOpts.Remove(TEXT("force"));
	SettingsOpts.Remove(TEXT("save"));
	if (!SettingsOpts.IsEmpty())
	{
		FRailwayVectorImportRequest Request;
		if (const auto* Stored = Source->Settings.GetPtr<FRailwayVectorSettings>()) Request.Settings = *Stored;
		FString Error;
		if (!RailwayGeoVector::ApplyOptions(SettingsOpts, Request, Error))
		{
			Print(Error, true);
			return;
		}
		Override = Request.Settings;
	}
	TArray<FRailwayGeoDiagnostic> Diagnostics;
	FText Failure;
	const auto Result = FGeoVectorImportService::Reimport(*Source, Override.GetPtrOrNull(), Opts.FindRef(TEXT("force")) == TEXT("1"), Diagnostics, Failure);
	Print(FGeoVectorImportService::FormatDiagnostics(Diagnostics), Result == ERailwayVectorReimport::Failed);
	if (Result == ERailwayVectorReimport::Failed)
	{
		Print(Failure.ToString(), true);
		return;
	}
	Print(Result == ERailwayVectorReimport::Unchanged ? TEXT("Unchanged.") : TEXT("Updated (package dirty)."));
	if (Result == ERailwayVectorReimport::Updated && Opts.FindRef(TEXT("save")) == TEXT("1"))
	{
		FText SaveError;
		Print(FGeoVectorImportService::SaveSource(*Source, SaveError) ? TEXT("Saved.") : SaveError.ToString(), !SaveError.IsEmpty());
	}
}

void RunSave(const TArray<FString>& Args)
{
	if (Args.Num() != 1) return Print(TEXT("Railway.Geo.Vector.Save <GeoSourceAsset>"), true);
	if (auto* Source = LoadSource(Args[0]))
	{
		FText Error;
		Print(FGeoVectorImportService::SaveSource(*Source, Error) ? TEXT("Saved.") : Error.ToString(), !Error.IsEmpty());
	}
}

void RunDraw(const TArray<FString>& Args)
{
	if (Args.Num() < 1) return Print(TEXT("Railway.Geo.Vector.Draw <GeoSourceAsset> [Seconds] (0 = until Railway.Geo.Vector.Clear)"), true);
	if (auto* Source = LoadSource(Args[0]))
	{
		FText Error;
		const float Seconds = Args.Num() > 1 ? FCString::Atof(*Args[1]) : 0.f;
		const int32 N = FGeoVectorImportService::Draw(EditorWorld(), *Source, Seconds, Error);
		Print(N ? FString::Printf(TEXT("Drawn for %d route anchor(s)."), N) : Error.ToString(), !N);
	}
}

void RunCorridor(const TArray<FString>& Args)
{
	if (Args.Num() < 3) return Print(TEXT("Railway.Geo.Vector.Corridor <GeoSourceAsset> <FeatureId> <HalfWidthMeters> [Draw=1]"), true);
	auto* Source = LoadSource(Args[0]);
	const URailwayGeoDefinition* Geo = Source ? Source->VectorData.RouteGeo.LoadSynchronous() : nullptr;
	if (!Geo) return Print(TEXT("Source or its GeoDefinition missing."), true);
	FString Error;
	const auto Corridor = Railway::Geo::BuildVectorCorridor(Source->VectorData, Args[1], FCString::Atod(*Args[2]), *Geo, Error);
	if (!Corridor) return Print(Error, true);
	Print(RailwayGeoVector::DescribeCorridor(*Corridor));
	if (Options(Args, 3).FindRef(TEXT("draw")) == TEXT("1"))
	{
		FText DrawError;
		if (!FGeoVectorImportService::DrawCorridor(EditorWorld(), *Source, *Corridor, 0, DrawError)) Print(DrawError.ToString(), true);
	}
}

void RunReport(const TArray<FString>& Args)
{
	if (Args.Num() != 1) return Print(TEXT("Railway.Geo.Vector.Report <GeoSourceAsset>"), true);
	if (auto* Source = LoadSource(Args[0])) Print(RailwayGeoVector::DescribeSource(EditorWorld(), *Source));
}

void RunClear(const TArray<FString>&) { FGeoVectorImportService::ClearDrawing(EditorWorld()); }
void RunWindow(const TArray<FString>&) { RailwayGeoVector::OpenImportWindow(); }

void RunMapRoot(const TArray<FString>& Args)
{
	if (Args.Num() != 2) return Print(TEXT("Railway.Geo.Vector.MapDataRoot <Key> <AbsoluteFolder> (per-user setting)"), true);
	Print(URailwayGeoDataSettings::SetDataRoot(FName(*Args[0]), Args[1]) ? TEXT("Data root mapped.") : TEXT("Invalid key or folder."));
}

#define RAILWAY_VECTOR_COMMAND(Var, Name, Help, Fn) \
	FAutoConsoleCommand Var(TEXT(Name), TEXT(Help), FConsoleCommandWithArgsDelegate::CreateStatic(Fn));
RAILWAY_VECTOR_COMMAND(ProbeCmd, "Railway.Geo.Vector.Probe", "Detect format, CRS and diagnostics of a vector file.", RunProbe)
RAILWAY_VECTOR_COMMAND(ImportCmd, "Railway.Geo.Vector.Import", "Import a vector file into a new GeoSource (atomic, saved).", RunImport)
RAILWAY_VECTOR_COMMAND(ReimportCmd, "Railway.Geo.Vector.Reimport", "Reimport a vector GeoSource if its inputs changed.", RunReimport)
RAILWAY_VECTOR_COMMAND(SaveCmd, "Railway.Geo.Vector.Save", "Save a GeoSource package.", RunSave)
RAILWAY_VECTOR_COMMAND(DrawCmd, "Railway.Geo.Vector.Draw", "Draw reference geometry at every matching route anchor.", RunDraw)
RAILWAY_VECTOR_COMMAND(ClearCmd, "Railway.Geo.Vector.Clear", "Remove debug drawing.", RunClear)
RAILWAY_VECTOR_COMMAND(WindowCmd, "Railway.Geo.Vector.Window", "Open the vector import window.", RunWindow)
RAILWAY_VECTOR_COMMAND(CorridorCmd, "Railway.Geo.Vector.Corridor", "Corridor bounds around an imported line.", RunCorridor)
RAILWAY_VECTOR_COMMAND(ReportCmd, "Railway.Geo.Vector.Report", "Print features with source, route and world positions.", RunReport)
RAILWAY_VECTOR_COMMAND(MapRootCmd, "Railway.Geo.Vector.MapDataRoot", "Map a data root key to a local folder.", RunMapRoot)
#undef RAILWAY_VECTOR_COMMAND
}

namespace RailwayGeoVector
{
bool ParseCrs(const FString& Text, bool bVertical, FRailwayCrsReference& Out, FString& Error)
{
	FString Authority, Code;
	if (!Text.Split(TEXT(":"), &Authority, &Code) || !Authority.Equals(TEXT("EPSG"), ESearchCase::IgnoreCase) || Code.IsEmpty())
	{
		Error = TEXT("CRS must be written as EPSG:<code>: ") + Text;
		return false;
	}
	Out = {};
	Out.Authority = TEXT("EPSG");
	Out.Code = Code;
	Out.Resolution = ERailwayCrsResolution::AssignedByUser;
	const auto Info = Railway::Geo::ICrsTransformer::Make()->Describe(Out);
	if (Info.Status != Railway::Geo::EGeoImportStatus::Ok)
	{
		Error = TEXT("Unknown CRS ") + Text;
		return false;
	}
	const FString Kind = UTF8_TO_TCHAR(Info.Value.Descriptor.Kind.c_str());
	if (bVertical)
	{
		if (Kind != TEXT("Vertical"))
		{
			Error = Text + TEXT(" is not a vertical CRS.");
			return false;
		}
		Out.Kind = ERailwayCrsKind::Vertical;
		// Same enumerator order as Railway::Geo::EHeightKind; unknown kinds stay unspecified.
		const auto H = Info.Value.Descriptor.HeightKind;
		Out.HeightKind = H == Railway::Geo::EHeightKind::None ? ERailwayHeightKind::LocalUnspecified : static_cast<ERailwayHeightKind>(H);
	}
	else
	{
		Out.Kind = Kind == TEXT("Projected") ? ERailwayCrsKind::Projected : Kind == TEXT("Geographic2D") ? ERailwayCrsKind::Geographic2D : ERailwayCrsKind::None;
		if (Out.Kind == ERailwayCrsKind::None)
		{
			Error = Text + TEXT(" must be a 2D geographic or projected CRS.");
			return false;
		}
	}
	Out.CachedName = Info.Value.Name;
	return true;
}

bool ApplyOptions(const TMap<FString, FString>& O, FRailwayVectorImportRequest& R, FString& Error)
{
	auto& S = R.Settings;
	auto& P = R.Provenance;
	for (const auto& [Key, Value] : O)
	{
		const bool bOn = Value == TEXT("1") || Value.Equals(TEXT("true"), ESearchCase::IgnoreCase);
		if (Key == TEXT("format"))
		{
			const UEnum* E = StaticEnum<ERailwayVectorFormat>();
			const int64 V = E->GetValueByNameString(Value);
			if (V == INDEX_NONE) { Error = TEXT("Unknown format ") + Value; return false; }
			S.Format = static_cast<ERailwayVectorFormat>(V);
		}
		else if (Key == TEXT("crs")) { if (!ParseCrs(Value, false, S.HorizontalCrs, Error)) return false; }
		else if (Key == TEXT("vertical")) { if (!ParseCrs(Value, true, S.VerticalCrs, Error)) return false; }
		else if (Key == TEXT("acceptapprox")) S.bAcceptWgs84Etrs89Approximation = bOn;
		else if (Key == TEXT("accuracy")) S.ApproximationAccuracyMeters = FCString::Atod(*Value);
		else if (Key == TEXT("legacycrs")) S.bConfirmLegacyGeoJsonCrs = bOn;
		else if (Key == TEXT("skip")) S.bSkipInvalidFeatures = bOn;
		else if (Key == TEXT("path")) S.PathFilter = Value;
		else if (Key == TEXT("densify")) S.DensifyStepMeters = FCString::Atod(*Value);
		else if (Key == TEXT("delimiter")) S.CsvDelimiter = Value;
		else if (Key == TEXT("decimal")) S.CsvDecimalSeparator = Value;
		else if (Key == TEXT("header")) S.bCsvHasHeader = bOn;
		else if (Key == TEXT("x")) S.CsvXColumn = Value;
		else if (Key == TEXT("y")) S.CsvYColumn = Value;
		else if (Key == TEXT("z")) S.CsvZColumn = Value;
		else if (Key == TEXT("id")) S.CsvIdColumn = Value;
		else if (Key == TEXT("name")) S.CsvNameColumn = Value;
		else if (Key == TEXT("lines")) S.bCsvLinesById = bOn;
		else if (Key == TEXT("grid"))
		{
			FString Root, Rel;
			if (!Value.Split(TEXT("/"), &Root, &Rel)) { Error = TEXT("Grid=<DataRootKey>/<relative path>"); return false; }
			S.GeoidGridDataRoot = FName(*Root);
			S.GeoidGridRelativePath = Rel;
		}
		else if (Key == TEXT("gridsha")) S.GeoidGridSha256 = Value;
		else if (Key == TEXT("displayname")) R.DisplayName = FText::FromString(Value);
		else if (Key == TEXT("provider")) P.Provider = Value;
		else if (Key == TEXT("product")) P.ProductName = Value;
		else if (Key == TEXT("url")) P.SourceUrl = Value;
		else if (Key == TEXT("licensescheme"))
		{
			const int64 V = StaticEnum<ERailwayLicenseIdScheme>()->GetValueByNameString(Value);
			if (V == INDEX_NONE) { Error = TEXT("Unknown licence scheme ") + Value; return false; }
			P.LicenseIdScheme = static_cast<ERailwayLicenseIdScheme>(V);
		}
		else if (Key == TEXT("license")) P.LicenseId = Value;
		else if (Key == TEXT("licenseurl")) P.LicenseUrl = Value;
		else if (Key == TEXT("attribution")) P.Attribution = Value;
		else if (Key == TEXT("reviewer")) P.LicenseReviewedBy = Value;
		else if (Key == TEXT("reviewdate")) P.LicenseReviewDate = Value;
		else if (Key == TEXT("acquired")) P.AcquisitionDate = Value;
		else if (Key == TEXT("downloaded")) P.DownloadDate = Value;
		else if (Key == TEXT("commercial")) P.bCommercialUseAllowed = bOn;
		else if (Key == TEXT("redistribution")) P.bRedistributionAllowed = bOn;
		else if (Key == TEXT("notes")) P.Notes = Value;
		else if (Key == TEXT("draw") || Key == TEXT("force") || Key == TEXT("save")) {}
		else { Error = TEXT("Unknown option ") + Key; return false; }
	}
	return true;
}

FString DescribeProbe(const Railway::Geo::FVectorFileProbe& P)
{
	FString Kinds;
	for (const auto& [Kind, Count] : P.KindCounts)
		Kinds += FString::Printf(TEXT(" %s=%d"), *StaticEnum<ERailwayVectorGeometryKind>()->GetNameStringByValue(static_cast<int64>(Kind)), Count);
	auto Crs = [](const FRailwayCrsReference& C) { return C.Code.IsEmpty() ? FString(TEXT("(none)")) : C.Authority + TEXT(":") + C.Code; };
	FString Text = FString::Printf(TEXT("Status %d, format %s, %lld bytes, SHA-256 %s\nStated CRS %s (%s)\nEffective horizontal %s, vertical %s\n"
		"%d feature(s):%s; %d with heights\nSource bounds %s\n"),
		static_cast<int32>(P.Status), *StaticEnum<ERailwayVectorFormat>()->GetNameStringByValue(static_cast<int64>(P.Format)), P.SizeBytes, *P.Sha256,
		*Crs(P.StatedHorizontalCrs), *P.CrsEvidence, *Crs(P.EffectiveHorizontalCrs), *Crs(P.EffectiveVerticalCrs),
		P.FeatureCount, *Kinds, P.FeaturesWithHeights, P.SourceBounds.bIsValid ? *P.SourceBounds.ToString() : TEXT("(none)"));
	return Text + FGeoVectorImportService::FormatDiagnostics(P.Diagnostics);
}

FString DescribeCorridor(const Railway::Geo::FVectorCorridorRegion& C)
{
	return FString::Printf(TEXT("Corridor %s half width %.3f m, centreline %.3f m\nRoute bounds m Min(%.3f, %.3f) Max(%.3f, %.3f)\n"
		"Geographic bounds deg (EPSG:%s) lon %.9f..%.9f lat %.9f..%.9f, envelope %d vertices"),
		*C.FeatureId, C.HalfWidthMeters, C.CentrelineLengthMeters, C.RouteBoundsMeters.Min.X, C.RouteBoundsMeters.Min.Y,
		C.RouteBoundsMeters.Max.X, C.RouteBoundsMeters.Max.Y, *C.GeographicCrs.Code, C.GeographicBoundsDegrees.Min.X, C.GeographicBoundsDegrees.Max.X,
		C.GeographicBoundsDegrees.Min.Y, C.GeographicBoundsDegrees.Max.Y, C.GeographicEnvelopeDegrees.Num());
}

FString DescribeSource(UWorld* World, const URailwayGeoSourceDefinition& S)
{
	const auto& D = S.VectorData;
	FText Reason;
	const bool bStale = FGeoVectorImportService::IsOutOfDate(S, Reason);
	FString Text = FString::Printf(TEXT("%s: %d feature(s), format %s, H %s:%s, V %s:%s\nHorizontal: %s (accuracy %s)%s\nVertical: %s\nRoute bounds m %s%s\n"),
		*S.DefinitionId.ToString(), D.Features.Num(), *StaticEnum<ERailwayVectorFormat>()->GetNameStringByValue(static_cast<int64>(D.Format)),
		*S.HorizontalCrs.Authority, *S.HorizontalCrs.Code, *S.VerticalCrs.Authority, *S.VerticalCrs.Code, *D.HorizontalTransform,
		D.HorizontalAccuracyMeters < 0 ? TEXT("unknown") : *FString::Printf(TEXT("%.3f m"), D.HorizontalAccuracyMeters),
		D.bApproximate ? TEXT(", approximate") : TEXT(""), *D.VerticalTransform, *D.RouteBoundsMeters.ToString(),
		bStale ? *(TEXT("\nOUT OF DATE: ") + Reason.ToString()) : TEXT(""));
	const auto* Registry = World ? World->GetSubsystem<URailwayGeoSubsystem>() : nullptr;
	const TArray<FName> Routes = FGeoVectorImportService::MatchingRoutes(World, S);
	for (const auto& F : D.Features)
	{
		int32 Vertices = 0;
		for (const auto& P : F.Parts) for (const auto& R : P.Rings) Vertices += R.RouteMeters.Num();
		Text += FString::Printf(TEXT("- %s '%s' %s parts=%d vertices=%d path='%s' height=%s\n"), *F.FeatureId, *F.Name,
			*StaticEnum<ERailwayVectorGeometryKind>()->GetNameStringByValue(static_cast<int64>(F.Kind)), F.Parts.Num(), Vertices, *F.Path,
			*StaticEnum<ERailwayVectorHeightMode>()->GetNameStringByValue(static_cast<int64>(F.HeightMode)));
		if (F.Parts.IsEmpty() || F.Parts[0].Rings.IsEmpty()) continue;
		const auto& Ring = F.Parts[0].Rings[0];
		const FVector Src = Ring.SourceCoordinates[0], Route = Ring.RouteMeters[0];
		Text += FString::Printf(TEXT("    first vertex source (%.9f, %.9f%s) route m (%.6f, %.6f, %.6f)%s\n"), Src.X, Src.Y,
			(Ring.VertexFlags[0] & FRailwayVectorRing::HasSourceHeightFlag) ? *FString::Printf(TEXT(", %.3f"), Src.Z) : TEXT(", no height"),
			Route.X, Route.Y, Route.Z, F.Parts[0].bHasRouteHeight ? TEXT("") : TEXT(" (2D: Z at route origin height)"));
		for (const FName Id : Routes)
		{
			if (!Registry) break;
			const auto W = Registry->RouteToWorldCm(Id, {Route.X, Route.Y, Route.Z});
			if (!W) continue;
			const auto Back = Registry->WorldToGeographic(Id, *W);
			Text += FString::Printf(TEXT("    route %s world cm %s"), *Id.ToString(), *W->ToString());
			if (Back)
				Text += FString::Printf(TEXT(" -> lat %.9f lon %.9f"), FMath::RadiansToDegrees(Back->Geographic.LatRad), FMath::RadiansToDegrees(Back->Geographic.LonRad));
			Text += TEXT("\n");
		}
	}
	return Text + FGeoVectorImportService::FormatDiagnostics(D.Diagnostics);
}
}
