#include "RailwayGeodataSession.h"
#include "CrsCatalog.h"
#include "GeoDataRoots.h"
#include "GeoDataSettings.h"
#include "Misc/Paths.h"
#include "RailwayDefinitions.h"

#define LOCTEXT_NAMESPACE "RailwayGeodataSession"

FRailwayGeodataSession::FRailwayGeodataSession(FRailwayGeodataInputs& InInputs) : Inputs(InInputs), Check(MakeShared<FRailwayGeodataCheck>())
{
	Ticker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateRaw(this, &FRailwayGeodataSession::Tick));
}

FRailwayGeodataSession::~FRailwayGeodataSession() { FTSTicker::RemoveTicker(Ticker); }

bool FRailwayGeodataSession::IsCurrent() const
{
	return !HasWork() || (Check->IsDone() && Check->IsFor(Inputs, Target.Geo.Get(), Target.RouteId, Target.Existing.Get()));
}

void FRailwayGeodataSession::SetTarget(FRailwayGeodataTarget NewTarget)
{
	Target = MoveTemp(NewTarget);
	Changed();
}

void FRailwayGeodataSession::Changed(FName Field)
{
	if (!Field.IsNone()) Edited.Add(Field);
	if (Field == TEXT("LicenseId")) for (auto* P : {&Inputs.ReferenceProvenance, &Inputs.ElevationProvenance}) P->LicenseIdScheme = SchemeOf(P->LicenseId);
	if (!Field.IsNone()) OnField.Broadcast();
	if (!HasWork())
	{
		Due = 0;
		if (Check->IsRunning()) Check->Cancel();
		return;
	}
	if (Check->IsFor(Inputs, Target.Geo.Get(), Target.RouteId, Target.Existing.Get())) return; // running, finished, or stopped by the user
	if (Check->IsRunning()) Check->Cancel();
	Due = FPlatformTime::Seconds() + 0.8;
}

void FRailwayGeodataSession::CheckNow()
{
	Due = 0;
	if (!HasWork()) return;
	Check->Start(Inputs, Target.Geo.Get(), Target.RouteId, Target.Existing.Get());
	OnStep.Broadcast();
}

void FRailwayGeodataSession::Cancel()
{
	Due = 0;
	if (!Check->IsRunning()) return;
	Check->Cancel();
	OnDone.Broadcast();
}

bool FRailwayGeodataSession::Tick(float)
{
	const auto Alive = AsShared(); // a listener may close the window
	if (Due > 0 && FPlatformTime::Seconds() >= Due) CheckNow();
	else if (Check->IsRunning())
	{
		const bool bMore = Check->Step();
		if (!bMore && Check->IsDone() && Inputs.FeatureIds.IsEmpty()) Inputs.FeatureIds = Check->FeatureIds();
		(bMore ? OnStep : OnDone).Broadcast();
	}
	return true;
}

TArray<FRailwayGeodataProblem> FRailwayGeodataSession::Problems() const
{
	const bool bLine = Target.Existing && !Target.Existing->Corridor.Reference.IsNull();
	auto List = FRailwayGeodataImport::CheckInputs(Inputs, bLine);
	if (!HasWork()) return List;
	if (IsCurrent())
	{
		for (const auto& Problem : Check->Problems())
			if (!List.ContainsByPredicate([&Problem](const auto& P) { return P.Code == Problem.Code; })) List.Add(Problem);
	}
	else
		List.Add({ERailwayGeoDiagnosticSeverity::Error, TEXT("Geodata.NotChecked"), Inputs.Elevation.IsEmpty(), NAME_None,
			IsBusy() ? LOCTEXT("Checking", "The files are still being checked.") : LOCTEXT("NotChecked", "The files are not checked yet."),
			IsBusy() ? LOCTEXT("CheckingFix", "Wait until the check is finished.") : LOCTEXT("NotCheckedFix", "Press Check Files.")});
	return List;
}

bool FRailwayGeodataSession::ChooseReference(const FString& File, FText& Error, bool bSave)
{
	FRailwayGeodataEntry Entry;
	const FString Full = FPaths::ConvertRelativePathToFull(File);
	if (!FRailwayDataRoots::FindOrAdd(FPaths::GetPath(Full), Entry.DataRoot, Entry.Path, Error, bSave)) return false;
	Entry.Path = Entry.Path / FPaths::GetCleanFilename(Full);
	if (Entry == Inputs.Reference) return true;
	const FString Reviewer = Inputs.ReferenceProvenance.LicenseReviewedBy;
	Inputs.Reference = Entry;
	// Lines, columns and origin belong to one file.
	Inputs.FeatureIds.Reset();
	Inputs.ReferenceSettings = {};
	Inputs.ReferenceProvenance = {};
	Inputs.ReferenceProvenance.LicenseReviewedBy = Reviewer;
	Changed(TEXT("Reference"));
	OnInputs.Broadcast();
	return true;
}

void FRailwayGeodataSession::RemoveReference()
{
	Inputs.Reference = {};
	Inputs.FeatureIds.Reset();
	if (Target.Existing) Inputs.FeatureIds = Target.Existing->Corridor.FeatureIds;
	Changed(TEXT("Reference"));
	OnInputs.Broadcast();
}

bool FRailwayGeodataSession::AddElevation(FRailwayGeodataEntry Entry, FText& Error)
{
	const auto Within = [](const FString& Folder, const FString& Path) { return Folder.IsEmpty() || Path.Equals(Folder, ESearchCase::IgnoreCase) || Path.StartsWith(Folder + TEXT("/"), ESearchCase::IgnoreCase); };
	for (const auto& Old : Inputs.Elevation)
		if (Old.DataRoot == Entry.DataRoot && (Old.bFolder ? Within(Old.Path, Entry.Path) : Old.Path.Equals(Entry.Path, ESearchCase::IgnoreCase)))
		{
			Error = FText::Format(LOCTEXT("AlreadyChosen", "'{0}' is already in the list."), FText::FromString(Entry.Path.IsEmpty() ? Entry.DataRoot.ToString() : Entry.Path));
			return false;
		}
	// A wider folder contains the narrower choices.
	if (Entry.bFolder) Inputs.Elevation.RemoveAll([&](const auto& Old) { return Old.DataRoot == Entry.DataRoot && Within(Entry.Path, Old.Path); });
	Inputs.Elevation.Add(MoveTemp(Entry));
	return true;
}

bool FRailwayGeodataSession::AddElevationFiles(const TArray<FString>& Files, FText& Error, bool bSave)
{
	bool bAdded = false;
	for (const FString& File : Files)
	{
		FRailwayGeodataEntry Entry;
		const FString Full = FPaths::ConvertRelativePathToFull(File);
		if (!FRailwayDataRoots::FindOrAdd(FPaths::GetPath(Full), Entry.DataRoot, Entry.Path, Error, bSave)) continue; // the others may fit; the reason is shown
		Entry.Path = Entry.Path / FPaths::GetCleanFilename(Full);
		bAdded |= AddElevation(Entry, Error);
	}
	if (!bAdded) return false;
	Changed(TEXT("Elevation"));
	OnInputs.Broadcast();
	return true;
}

bool FRailwayGeodataSession::AddElevationFolder(const FString& Folder, FText& Error, bool bSave)
{
	FRailwayGeodataEntry Entry;
	Entry.bFolder = true;
	if (!FRailwayDataRoots::FindOrAdd(Folder, Entry.DataRoot, Entry.Path, Error, bSave) || !AddElevation(Entry, Error)) return false;
	Changed(TEXT("Elevation"));
	OnInputs.Broadcast();
	return true;
}

void FRailwayGeodataSession::RemoveElevation(int32 Index)
{
	if (!Inputs.Elevation.IsValidIndex(Index)) return;
	Inputs.Elevation.RemoveAt(Index);
	Changed(TEXT("Elevation"));
	OnInputs.Broadcast();
}

FString FRailwayGeodataSession::CodeOf(const FString& Name)
{
	// Names of the German surveying authorities (AdV). Anything else stays a question to the user.
	static const TPair<const TCHAR*, const TCHAR*> Known[] = {{TEXT("ETRS89_UTM32"), TEXT("25832")}, {TEXT("ETRS89_UTM33"), TEXT("25833")}, {TEXT("DE_DHHN2016_NH"), TEXT("7837")}};
	for (const auto& Entry : Known) if (Name == Entry.Key) return Entry.Value;
	return {};
}

void FRailwayGeodataSession::UseHint()
{
	const auto Hint = Check->Hint();
	FRailwayCrsReference Crs;
	// The horizontal system is only needed when the files themselves are silent.
	const bool bSilent = Check->Files().ContainsByPredicate([](const auto& F) { return !F.bReference && F.Format.Len() && !F.bHorizontalFromFile; });
	if (const FString Code = CodeOf(Hint.Horizontal); bSilent && !Code.IsEmpty() && Railway::Geo::MakeCrsReference(Code, Crs) == Railway::Geo::EGeoImportStatus::Ok) Inputs.HorizontalCrs = Crs;
	if (const FString Code = CodeOf(Hint.Vertical); !Code.IsEmpty() && Railway::Geo::MakeCrsReference(Code, Crs) == Railway::Geo::EGeoImportStatus::Ok) Inputs.VerticalCrs = Crs;
	if (!Hint.SurveyDate.IsEmpty()) Inputs.ElevationProvenance.AcquisitionDate = Hint.SurveyDate;
	Changed(TEXT("Vertical"));
	OnInputs.Broadcast();
}

ERailwayLicenseIdScheme FRailwayGeodataSession::SchemeOf(const FString& LicenseId)
{
	for (const bool bReference : {true, false})
		for (const auto& Preset : FRailwayGeodataImport::Presets(bReference))
			if (Preset.Values.LicenseId == LicenseId) return Preset.Values.LicenseIdScheme;
	for (const TCHAR* Start : {TEXT("CC-"), TEXT("CC0-"), TEXT("ODbL-"), TEXT("ODC-"), TEXT("PDDL-")}) if (LicenseId.StartsWith(Start)) return ERailwayLicenseIdScheme::SPDX;
	return LicenseId.StartsWith(TEXT("dl-de")) ? ERailwayLicenseIdScheme::Official : ERailwayLicenseIdScheme::Proprietary;
}

void FRailwayGeodataSession::UsePreset(bool bReference, int32 Index)
{
	const auto Presets = FRailwayGeodataImport::Presets(bReference);
	if (!Presets.IsValidIndex(Index)) return;
	auto& Values = bReference ? Inputs.ReferenceProvenance : Inputs.ElevationProvenance;
	auto New = Presets[Index].Values;
	New.LicenseReviewedBy = Values.LicenseReviewedBy;
	New.LicenseReviewDate = Values.LicenseReviewDate;
	New.AcquisitionDate = Values.AcquisitionDate;
	New.DownloadDate = Values.DownloadDate;
	New.Notes = Values.Notes;
	Values = New;
	Changed(TEXT("Provider"));
	OnInputs.Broadcast();
}

#undef LOCTEXT_NAMESPACE
