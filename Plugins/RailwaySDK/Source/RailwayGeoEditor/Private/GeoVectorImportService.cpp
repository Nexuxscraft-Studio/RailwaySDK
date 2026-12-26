#include "GeoVectorImportService.h"
#include "GeoDataSettings.h"
#include "IGeoAssetWriter.h"
#include "RailwayDefinitions.h"
#include "DrawDebugHelpers.h"
#include "EngineUtils.h"
#include "GeoUnreal/RailwayGeoSubsystem.h"
#include "GeoUnreal/RailwayRouteAnchor.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "ScopedTransaction.h"
#include "UObject/SavePackage.h"

DEFINE_LOG_CATEGORY_STATIC(LogRailwayGeoVector, Log, All);

namespace
{
FRailwayGeoDiagnostic Diagnostic(ERailwayGeoDiagnosticSeverity Severity, const FString& Rule, const FString& Message)
{
	return {Severity, Rule, Message, FString()};
}

bool IsSafeRelative(const FString& Path)
{
	return !Path.IsEmpty() && !Path.StartsWith(TEXT("/")) && !Path.Contains(TEXT(":")) && !Path.Contains(TEXT("\\")) &&
		!Path.Contains(TEXT("//")) && !(TEXT("/") + Path + TEXT("/")).Contains(TEXT("/../"));
}

// Saved-relative report path per target package, so sources with the same id in different folders never share a report.
FString ReportKeyFor(const FString& PackageName)
{
	return TEXT("RailwayGeo/Reports") / PackageName.Replace(TEXT("."), TEXT("_")) + TEXT(".txt");
}

// Written only for assets that exist (after a successful publish or reimport).
void WriteReport(const URailwayGeoSourceDefinition& Source, const TArray<FRailwayGeoDiagnostic>& Diagnostics, FString& OutKey)
{
	OutKey = ReportKeyFor(Source.GetOutermost()->GetName());
	FString Text = FString::Printf(TEXT("RailwayGeo vector import report\nSource %s\nFile %s\nSHA-256 %s\nImporter %d\n\n"),
		*Source.DefinitionId.ToString(), *URailwayGeoDataSettings::Redacted(Source.DataRoot, Source.Files.IsEmpty() ? FString() : Source.Files[0].RelativePath),
		Source.Files.IsEmpty() ? TEXT("") : *Source.Files[0].Sha256, Railway::Geo::VectorImporterVersion);
	Text += FGeoVectorImportService::FormatDiagnostics(Diagnostics);
	if (!FFileHelper::SaveStringToFile(Text, *(FPaths::ProjectSavedDir() / OutKey), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
		OutKey.Reset();
}

// Copies an import result into a GeoSource (template or candidate).
void ApplyOutput(URailwayGeoSourceDefinition& Target, const Railway::Geo::FVectorImportOutput& Out, const FRailwayVectorSettings& Settings,
	FString RelativePath) // by value: callers pass Target.Files[0].RelativePath, which Reset() frees
{
	Target.Kind = ERailwayGeoSourceKind::VectorReference;
	Target.HorizontalCrs = Out.HorizontalCrs;
	Target.VerticalCrs = Out.VerticalCrs;
	Target.Files.Reset();
	Target.Files.Add({MoveTemp(RelativePath), Out.Sha256, Out.SizeBytes});
	Target.Settings.InitializeAs<FRailwayVectorSettings>(Settings);
	Target.BoundsInSourceCrs = Out.SourceBounds;
	Target.SettingsHash = Out.SettingsHash;
	Target.ImporterVersion = Railway::Geo::VectorImporterVersion;
	// Clear an accuracy that a previous approximate import stated, so it cannot outlive the approximation.
	if (Target.VectorData.bApproximate && Target.bHasStatedHorizontalAccuracy &&
		Target.StatedHorizontalAccuracyMeters == Target.VectorData.HorizontalAccuracyMeters)
	{
		Target.bHasStatedHorizontalAccuracy = false;
		Target.StatedHorizontalAccuracyMeters = 0.0;
	}
	Target.VectorData = Out.Data;
	if (Out.Data.bApproximate && !Target.bHasStatedHorizontalAccuracy && Out.Data.HorizontalAccuracyMeters > 0)
	{
		Target.bHasStatedHorizontalAccuracy = true;
		Target.StatedHorizontalAccuracyMeters = Out.Data.HorizontalAccuracyMeters;
	}
}

FVector ToWorld(const URailwayGeoSubsystem& Registry, FName RouteId, const FVector& RouteMeters, bool& bOk)
{
	const TOptional<FVector> W = Registry.RouteToWorldCm(RouteId, {RouteMeters.X, RouteMeters.Y, RouteMeters.Z});
	bOk &= W.IsSet();
	return W.Get(FVector::ZeroVector);
}
}

const URailwayGeoDefinition* FGeoVectorImportService::ResolveGeo(const FRailwayVectorImportRequest& Request, FText& OutError)
{
	const URailwayGeoDefinition* Geo = Request.Geo.LoadSynchronous();
	if (const URailwayRouteDefinition* Route = Request.Route.LoadSynchronous())
	{
		const URailwayGeoDefinition* RouteGeo = Route->Geo.LoadSynchronous();
		if (Geo && RouteGeo != Geo)
		{
			OutError = FText::FromString(TEXT("Route and Geo point to different GeoDefinitions."));
			return nullptr;
		}
		Geo = RouteGeo;
	}
	if (!Geo) OutError = FText::FromString(TEXT("Select a RailwayRouteDefinition or RailwayGeoDefinition."));
	return Geo;
}

FString FGeoVectorImportService::CleanEntry(const FString& Entry)
{
	FString Clean = Entry.TrimStartAndEnd();
	if (Clean.Len() >= 2 && Clean.StartsWith(TEXT("\"")) && Clean.EndsWith(TEXT("\""))) Clean = Clean.Mid(1, Clean.Len() - 2).TrimStartAndEnd();
	return Clean;
}

bool FGeoVectorImportService::ResolveInputFile(FName DataRoot, const FString& Entry, FString& OutAbsolute, FString& OutRelative, FText& OutError)
{
	OutAbsolute.Reset();
	OutRelative.Reset();
	auto Refuse = [&OutError](FString Message) { OutError = FText::FromString(MoveTemp(Message)); return false; };
	const FString Key = DataRoot.ToString();
	const FString Clean = CleanEntry(Entry);
	if (DataRoot.IsNone())
		return Refuse(TEXT("No data root is selected. Enter the key of the folder that contains your files in 'Data Root'. "
			"Keys are set in Editor Preferences > Plugins > Railway Geo Data."));
	// The key is not repeated here: it may be a folder typed into the wrong field.
	if (!URailwayGeoDataSettings::IsValidDataRootKey(DataRoot))
		return Refuse(TEXT("'Data Root' needs a key, not a folder. A key has only letters, digits, '_' and '-'. "
			"Keys are set in Editor Preferences > Plugins > Railway Geo Data."));
	const FString Root = URailwayGeoDataSettings::ResolveDataRoot(DataRoot);
	if (Root.IsEmpty())
	{
		if (URailwayGeoDataSettings::IsMapped(DataRoot))
			return Refuse(FString::Printf(TEXT("The folder of data root '%s' does not exist. Choose it again in Editor Preferences > Plugins > Railway Geo Data "
				"(-RailwayGeoDataRoot on the command line has priority)."), *Key));
		return Refuse(FString::Printf(TEXT("Data root '%s' is not mapped on this machine (Editor Preferences > Plugins > Railway Geo Data "
			"or -RailwayGeoDataRoot=%s=<folder>)."), *Key, *Key));
	}
	if (Clean.IsEmpty()) return Refuse(TEXT("The file entry is empty. Choose a file or remove the entry."));

	IFileManager& Files = IFileManager::Get();
	// The containment rule is the same for every reading of the entry.
	auto Inside = [&Root](FString Full, FString& OutFull, FString& OutBelow)
	{
		Full = FPaths::ConvertRelativePathToFull(Full);
		FPaths::NormalizeFilename(Full);
		FPaths::CollapseRelativeDirectories(Full);
		FString Below = Full;
		if (!FPaths::IsUnderDirectory(Full, Root) || !FPaths::MakePathRelativeTo(Below, *Root) || !IsSafeRelative(Below)) return false;
		OutFull = MoveTemp(Full);
		OutBelow = MoveTemp(Below);
		return true;
	};
	TArray<FString, TInlineAllocator<2>> Readings;
	if (FPaths::IsRelative(Clean)) Readings.Add(Root / Clean);
	Readings.Add(Clean);
	bool bInside = false, bFolder = false;
	for (const FString& Reading : Readings)
	{
		FString Full, Below;
		if (!Inside(Reading, Full, Below))
		{
			bFolder |= FPaths::IsUnderDirectory(Reading, Root) && Files.DirectoryExists(*Reading); // the root itself
			continue;
		}
		if (Files.FileExists(*Full))
		{
			OutAbsolute = MoveTemp(Full);
			OutRelative = MoveTemp(Below);
			return true;
		}
		bInside = true;
		bFolder |= Files.DirectoryExists(*Full);
	}
	FString Name = Clean;
	FPaths::NormalizeFilename(Name);
	Name = FPaths::GetCleanFilename(Name);
	if (bFolder) return Refuse(TEXT("The entry is a folder. Choose a file."));
	if (bInside) return Refuse(FString::Printf(TEXT("'%s' was not found in data root '%s'."), *Name, *Key));
	return Refuse(FString::Printf(TEXT("'%s' is outside data root '%s'. Move the file into that folder or select the data root that contains it."), *Name, *Key));
}

FString FGeoVectorImportService::ResolveSourceFile(const URailwayGeoSourceDefinition& Source, FText& OutError)
{
	const FString Root = URailwayGeoDataSettings::ResolveDataRoot(Source.DataRoot);
	if (Root.IsEmpty() || Source.Files.IsEmpty() || !IsSafeRelative(Source.Files[0].RelativePath))
	{
		OutError = FText::FromString(TEXT("Data not available locally: map the source's data root first."));
		return {};
	}
	const FString Path = Root / Source.Files[0].RelativePath;
	if (!IFileManager::Get().FileExists(*Path))
	{
		OutError = FText::FromString(TEXT("Source file missing: ") + URailwayGeoDataSettings::Redacted(Source.DataRoot, Source.Files[0].RelativePath));
		return {};
	}
	return Path;
}

FString FGeoVectorImportService::ResolveGeoidGrid(const FRailwayVectorSettings& Settings)
{
	if (Settings.GeoidGridDataRoot.IsNone() || !IsSafeRelative(Settings.GeoidGridRelativePath)) return {};
	const FString Root = URailwayGeoDataSettings::ResolveDataRoot(Settings.GeoidGridDataRoot);
	return Root.IsEmpty() ? FString() : Root / Settings.GeoidGridRelativePath;
}

Railway::Geo::FVectorFileProbe FGeoVectorImportService::Probe(const FRailwayVectorImportRequest& Request)
{
	FString Absolute, Relative;
	FText Ignored;
	// A probe is possible before a data root exists; an accepted entry is read by its checked path.
	if (!ResolveInputFile(Request.DataRoot, Request.File.FilePath, Absolute, Relative, Ignored)) Absolute = CleanEntry(Request.File.FilePath);
	return Railway::Geo::ProbeVectorFile(Absolute, Request.Settings);
}

URailwayGeoSourceDefinition* FGeoVectorImportService::Read(const FRailwayVectorImportRequest& Request,
	TArray<FRailwayGeoDiagnostic>& OutDiagnostics, FText& OutError)
{
	OutDiagnostics.Reset();
	const URailwayGeoDefinition* Geo = ResolveGeo(Request, OutError);
	FString Absolute, Relative;
	if (!Geo || !ResolveInputFile(Request.DataRoot, Request.File.FilePath, Absolute, Relative, OutError)) return nullptr;
	const auto Out = Railway::Geo::ImportVectorFile(Absolute, Request.Settings, *Geo, ResolveGeoidGrid(Request.Settings));
	OutDiagnostics = Out.Diagnostics;
	if (Out.Status != Railway::Geo::EGeoImportStatus::Ok)
	{
		OutError = FText::FromString(TEXT("Import refused; see diagnostics. No asset was created."));
		return nullptr;
	}
	auto* Template = NewObject<URailwayGeoSourceDefinition>(GetTransientPackage(), NAME_None, RF_Transient);
	Template->DefinitionId = Request.DefinitionId;
	// The display name defaults to the id so console and window imports need no extra field.
	Template->DisplayName = Request.DisplayName.IsEmptyOrWhitespace() ? FText::FromName(Request.DefinitionId) : Request.DisplayName;
	Template->Provenance = Request.Provenance;
	Template->DataRoot = Request.DataRoot;
	ApplyOutput(*Template, Out, Request.Settings, Relative);
	return Template;
}

URailwayGeoSourceDefinition* FGeoVectorImportService::Import(const FRailwayVectorImportRequest& Request,
	TArray<FRailwayGeoDiagnostic>& OutDiagnostics, FText& OutError)
{
	auto* Template = Read(Request, OutDiagnostics, OutError);
	if (!Template) return nullptr;
	const FString Folder = Request.DestinationFolder.TrimStartAndEnd();
	const FString Relative = Template->Files[0].RelativePath;
	TArray<FText> Errors;
	if (!Template->Validate(Errors))
	{
		const FString Joined = FText::Join(FText::FromString(TEXT(" ")), Errors).ToString();
		const bool bLicense = Joined.Contains(TEXT("Provenance"));
		OutDiagnostics.Add(Diagnostic(ERailwayGeoDiagnosticSeverity::Error, bLicense ? TEXT("VEC-LICENSE") : TEXT("VEC-DEFINITION"), Joined));
		OutError = FText::FromString(bLicense ? TEXT("Provenance and licence are incomplete (LicenseMissing). No asset was created.") :
			TEXT("The GeoSource would be invalid. No asset was created."));
		return nullptr;
	}
	// The key is known before publishing; the file is written only once the asset exists, so a refused
	// import (e.g. an occupied name) never overwrites the report of an existing source.
	Template->ImportReportKey = ReportKeyFor(Folder / Request.DefinitionId.ToString());
	URailwayGeoSourceDefinition* Created = IGeoAssetWriter::Get().CreateGeoSource(Folder, *Template, OutError);
	Template->MarkAsGarbage();
	if (Created)
	{
		FString Written;
		WriteReport(*Created, OutDiagnostics, Written);
		if (Written != Created->ImportReportKey)
			UE_LOG(LogRailwayGeoVector, Warning, TEXT("Import report for %s could not be written."), *Created->GetPathName());
	}
	if (Created)
		UE_LOG(LogRailwayGeoVector, Display, TEXT("Imported %d feature(s) from %s into %s."), Created->VectorData.Features.Num(),
			*URailwayGeoDataSettings::Redacted(Request.DataRoot, Relative), *Created->GetPathName());
	return Created;
}

ERailwayVectorReimport FGeoVectorImportService::Reimport(URailwayGeoSourceDefinition& Source, const FRailwayVectorSettings* NewSettings,
	bool bForce, TArray<FRailwayGeoDiagnostic>& OutDiagnostics, FText& OutError)
{
	OutDiagnostics.Reset();
	if (Source.Kind != ERailwayGeoSourceKind::VectorReference || Source.Files.IsEmpty())
	{
		OutError = FText::FromString(TEXT("Only VectorReference sources with a file manifest can be reimported."));
		return ERailwayVectorReimport::Failed;
	}
	const FRailwayVectorSettings* Stored = Source.Settings.GetPtr<FRailwayVectorSettings>();
	if (!NewSettings && !Stored)
	{
		OutError = FText::FromString(TEXT("The source has no vector settings."));
		return ERailwayVectorReimport::Failed;
	}
	const FRailwayVectorSettings Settings = NewSettings ? *NewSettings : *Stored;
	const URailwayGeoDefinition* Geo = Source.VectorData.RouteGeo.LoadSynchronous();
	if (!Geo)
	{
		OutError = FText::FromString(TEXT("The GeoDefinition of the imported data cannot be loaded."));
		return ERailwayVectorReimport::Failed;
	}
	const FString Path = ResolveSourceFile(Source, OutError);
	if (Path.IsEmpty()) return ERailwayVectorReimport::Failed;
	TArray<uint8> Bytes;
	if (!FFileHelper::LoadFileToArray(Bytes, *Path))
	{
		OutError = FText::FromString(TEXT("Cannot read the source file."));
		return ERailwayVectorReimport::Failed;
	}
	const bool bSame = Railway::Geo::Sha256OfBytes(Bytes).Equals(Source.Files[0].Sha256, ESearchCase::IgnoreCase) &&
		Railway::Geo::HashVectorSettings(Settings) == Source.SettingsHash && Source.ImporterVersion == Railway::Geo::VectorImporterVersion &&
		Geo->ComputeOriginGroupHash() == Source.VectorData.OriginGroupHash;
	if (bSame && !bForce)
	{
		OutDiagnostics.Add(Diagnostic(ERailwayGeoDiagnosticSeverity::Info, TEXT("VEC-REIMPORT-UNCHANGED"),
			TEXT("File hash, settings, importer version and origin group are unchanged; nothing to do.")));
		return ERailwayVectorReimport::Unchanged;
	}
	const auto Out = Railway::Geo::ImportVectorFile(Path, Settings, *Geo, ResolveGeoidGrid(Settings));
	OutDiagnostics = Out.Diagnostics;
	if (Out.Status != Railway::Geo::EGeoImportStatus::Ok)
	{
		OutError = FText::FromString(TEXT("Reimport refused; the asset is unchanged."));
		return ERailwayVectorReimport::Failed;
	}
	auto* Candidate = DuplicateObject<URailwayGeoSourceDefinition>(&Source, GetTransientPackage());
	Candidate->ClearFlags(RF_Public | RF_Standalone | RF_Transactional);
	ApplyOutput(*Candidate, Out, Settings, Source.Files[0].RelativePath);
	TArray<FText> Errors;
	const bool bValid = Candidate->Validate(Errors);
	Candidate->MarkAsGarbage();
	if (!bValid)
	{
		OutDiagnostics.Add(Diagnostic(ERailwayGeoDiagnosticSeverity::Error, TEXT("VEC-DEFINITION"), FText::Join(FText::FromString(TEXT(" ")), Errors).ToString()));
		OutError = FText::FromString(TEXT("Reimport would produce an invalid GeoSource; the asset is unchanged."));
		return ERailwayVectorReimport::Failed;
	}
	FScopedTransaction Transaction(NSLOCTEXT("RailwayGeo", "VectorReimport", "Reimport geo vector source"));
	Source.SetFlags(RF_Transactional);
	Source.Modify();
	ApplyOutput(Source, Out, Settings, Source.Files[0].RelativePath);
	FString ReportKey;
	WriteReport(Source, OutDiagnostics, ReportKey);
	Source.ImportReportKey = ReportKey;
	Source.PostEditChange();
	Source.MarkPackageDirty();
	return ERailwayVectorReimport::Updated;
}

bool FGeoVectorImportService::SaveSource(URailwayGeoSourceDefinition& Source, FText& OutError)
{
	UPackage* Package = Source.GetOutermost();
	const FString File = FPackageName::LongPackageNameToFilename(Package->GetName(), FPackageName::GetAssetPackageExtension());
	FSavePackageArgs Args;
	Args.TopLevelFlags = RF_Public | RF_Standalone;
	if (!UPackage::SavePackage(Package, &Source, *File, Args))
	{
		OutError = FText::FromString(TEXT("Saving the GeoSource package failed."));
		return false;
	}
	return true;
}

bool FGeoVectorImportService::IsOutOfDate(const URailwayGeoSourceDefinition& Source, FText& OutReason)
{
	const URailwayGeoDefinition* Geo = Source.VectorData.RouteGeo.LoadSynchronous();
	if (!Geo) OutReason = FText::FromString(TEXT("GeoDefinition missing."));
	else if (Geo->ComputeOriginGroupHash() != Source.VectorData.OriginGroupHash)
		OutReason = FText::FromString(TEXT("Route origin changed since import (origin group hash); reimport to re-derive reference lines."));
	else if (Source.ImporterVersion != Railway::Geo::VectorImporterVersion)
		OutReason = FText::FromString(TEXT("Imported with another importer version."));
	else return false;
	return true;
}

TArray<FName> FGeoVectorImportService::MatchingRoutes(UWorld* World, const URailwayGeoSourceDefinition& Source)
{
	TArray<FName> Out;
	if (!World) return Out;
	for (TActorIterator<ARailwayRouteAnchor> It(World); It; ++It)
	{
		const URailwayRouteDefinition* Route = It->Route.LoadSynchronous();
		if (Route && !Source.VectorData.RouteGeo.IsNull() && Route->Geo.ToSoftObjectPath() == Source.VectorData.RouteGeo.ToSoftObjectPath())
			Out.AddUnique(Route->DefinitionId);
	}
	return Out;
}

int32 FGeoVectorImportService::Draw(UWorld* World, const URailwayGeoSourceDefinition& Source, float Duration, FText& OutError)
{
	FText Reason;
	if (IsOutOfDate(Source, Reason))
	{
		OutError = Reason;
		return 0;
	}
	const auto* Registry = World ? World->GetSubsystem<URailwayGeoSubsystem>() : nullptr;
	const TArray<FName> Routes = MatchingRoutes(World, Source);
	if (!Registry || Routes.IsEmpty())
	{
		OutError = FText::FromString(TEXT("No route anchor in this world uses the source's GeoDefinition."));
		return 0;
	}
	const bool bPersistent = Duration <= 0;
	const float Life = bPersistent ? -1.f : Duration;
	int32 Drawn = 0;
	for (const FName RouteId : Routes)
	{
		if (!Registry->GetRouteToWorld(RouteId).IsSet()) continue;
		bool bOk = true;
		for (const auto& F : Source.VectorData.Features)
		{
			for (const auto& Part : F.Parts)
			{
				for (int32 R = 0; R < Part.Rings.Num(); ++R)
				{
					const auto& Ring = Part.Rings[R];
					const FColor Color = Part.Type == ERailwayVectorPartType::Point ? FColor::Magenta :
						Part.Type == ERailwayVectorPartType::LineString ? FColor(255, 140, 0) : (R == 0 ? FColor::Green : FColor::Red);
					TArray<FVector> W;
					bool bRing = true;
					for (const FVector& P : Ring.RouteMeters) W.Add(ToWorld(*Registry, RouteId, P, bRing));
					bOk &= bRing;
					// Never draw towards the world origin for vertices that left the domain.
					if (W.IsEmpty() || !bRing) continue;
					if (Part.Type == ERailwayVectorPartType::Point)
					{
						const FVector P = W[0];
						DrawDebugLine(World, P - FVector(300, 0, 0), P + FVector(300, 0, 0), Color, bPersistent, Life, 0, 20.f);
						DrawDebugLine(World, P - FVector(0, 300, 0), P + FVector(0, 300, 0), Color, bPersistent, Life, 0, 20.f);
						DrawDebugLine(World, P, P + FVector(0, 0, 1500), Color, bPersistent, Life, 0, 20.f);
						continue;
					}
					for (int32 I = 1; I < W.Num(); ++I) DrawDebugLine(World, W[I - 1], W[I], Color, bPersistent, Life, 0, 30.f);
				}
			}
			if (!F.Parts.IsEmpty() && !F.Parts[0].Rings.IsEmpty() && !F.Parts[0].Rings[0].RouteMeters.IsEmpty())
			{
				bool bLabel = true;
				const FVector Label = ToWorld(*Registry, RouteId, F.Parts[0].Rings[0].RouteMeters[0], bLabel) + FVector(0, 0, 1800);
				if (bLabel) DrawDebugString(World, Label, F.Name.IsEmpty() ? F.FeatureId : F.Name, nullptr, FColor::White, bPersistent ? 1.0e7f : Duration, true, 1.2f);
			}
		}
		if (bOk) ++Drawn;
	}
	if (!Drawn) OutError = FText::FromString(TEXT("Matching routes are not registered or a vertex left the world domain."));
	return Drawn;
}

int32 FGeoVectorImportService::DrawCorridor(UWorld* World, const URailwayGeoSourceDefinition& Source, const Railway::Geo::FVectorCorridorRegion& Corridor,
	float Duration, FText& OutError)
{
	const auto* Registry = World ? World->GetSubsystem<URailwayGeoSubsystem>() : nullptr;
	const TArray<FName> Routes = MatchingRoutes(World, Source);
	if (!Registry || Routes.IsEmpty())
	{
		OutError = FText::FromString(TEXT("No route anchor in this world uses the source's GeoDefinition."));
		return 0;
	}
	const bool bPersistent = Duration <= 0;
	int32 Drawn = 0;
	for (const FName RouteId : Routes)
	{
		bool bOk = Registry->GetRouteToWorld(RouteId).IsSet();
		auto Line = [&](const FVector2D& A, const FVector2D& B, const FColor& C)
		{
			DrawDebugLine(World, ToWorld(*Registry, RouteId, FVector(A, 0), bOk), ToWorld(*Registry, RouteId, FVector(B, 0), bOk), C, bPersistent,
				bPersistent ? -1.f : Duration, 0, 15.f);
		};
		for (const auto& Quad : Corridor.SegmentQuadsMeters)
			for (int32 I = 1; I < Quad.Num(); ++I) Line(Quad[I - 1], Quad[I], FColor::Cyan);
		const FVector2D Min = Corridor.RouteBoundsMeters.Min, Max = Corridor.RouteBoundsMeters.Max;
		Line(Min, FVector2D(Max.X, Min.Y), FColor::Yellow);
		Line(FVector2D(Max.X, Min.Y), Max, FColor::Yellow);
		Line(Max, FVector2D(Min.X, Max.Y), FColor::Yellow);
		Line(FVector2D(Min.X, Max.Y), Min, FColor::Yellow);
		Drawn += bOk;
	}
	return Drawn;
}

void FGeoVectorImportService::ClearDrawing(UWorld* World)
{
	if (!World) return;
	FlushPersistentDebugLines(World);
	FlushDebugStrings(World);
}

FString FGeoVectorImportService::ReportKey(const FString& PackageName) { return ReportKeyFor(PackageName); }

FString FGeoVectorImportService::FormatDiagnostics(const TArray<FRailwayGeoDiagnostic>& Diagnostics)
{
	FString Text;
	for (const auto& D : Diagnostics)
	{
		const TCHAR* Severity = D.Severity == ERailwayGeoDiagnosticSeverity::Error ? TEXT("Error") :
			D.Severity == ERailwayGeoDiagnosticSeverity::Warning ? TEXT("Warning") : TEXT("Info");
		Text += FString::Printf(TEXT("[%s] %s: %s%s\n"), Severity, *D.Rule, *D.Message, D.Location.IsEmpty() ? TEXT("") : *(TEXT(" (") + D.Location + TEXT(")")));
	}
	return Text;
}
