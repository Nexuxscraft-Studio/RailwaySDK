#include "RailwayTrackConstruction.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "FileHelpers.h"
#include "HAL/FileManager.h"
#include "Materials/MaterialInterface.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/ScopeExit.h"
#include "ObjectTools.h"
#include "RailwayDefinitions.h"
#include "RailwayEditorSubsystem.h"
#include "RailwayTrackProperties.h"
#include "RailwayTrackText.h"
#include "RailwayTrackVisuals.h"
#include "RailwayVisualDefinitions.h"
#include "ScopedTransaction.h"
#include "UObject/UObjectIterator.h"

#define LOCTEXT_NAMESPACE "RailwayEditor"

using RailwayTrackConstruction::FTarget;
using RailwayTrackConstruction::FVisual;

namespace
{
URailwayTrackbedDefinition* BedOf(const URailwayTrackVisualDefinition* Visual) { return Visual ? Visual->Trackbed.LoadSynchronous() : nullptr; }

const URailwayRouteDefinition* OpenRoute()
{
	const auto* Context = URailwayEditorSubsystem::Get()->Context();
	return Context ? Context->Route.Get() : nullptr;
}

/** Content of plugins is part of the program: an update would replace the changes of a user. */
bool IsInProject(const UObject& Asset)
{
	const FString Name = Asset.GetPackage()->GetName();
	const auto* Route = OpenRoute();
	return Asset.GetPackage() == GetTransientPackage() || Name.StartsWith(TEXT("/Game/")) || Name.StartsWith(TEXT("/Temp/")) || (Route && Route->GetPackage() != GetTransientPackage() && FPackageName::GetPackageMountPoint(Name) == FPackageName::GetPackageMountPoint(Route->GetPackage()->GetName()));
}

bool IsWriteProtected(const UObject& Asset)
{
	FString File;
	return FPackageName::DoesPackageExist(Asset.GetPackage()->GetName(), &File) && IFileManager::Get().IsReadOnly(*File);
}

/** Values that a user can understand; Validate only names fields. */
FText ProblemOf(const URailwayTrackVisualDefinition& V, const URailwayTrackbedDefinition* Bed)
{
	const auto Positive = [](double Value) { return FMath::IsFinite(Value) && Value > 0; };
	const auto NotNegative = [](double Value) { return FMath::IsFinite(Value) && Value >= 0; };
	if (!NotNegative(V.NominalGaugeMeters)) return LOCTEXT("ValueGauge", "The gauge must be larger than 0, or 0 if it is not stated.");
	if (V.RailGeometryMode == ERailwayRailGeometryMode::CustomStaticMesh ? V.RailMesh.IsNull() : V.RailProfile.IsNull()) return LOCTEXT("ValueRail", "A construction needs a rail. Choose another one instead of removing it.");
	if (V.Sleeper.IsNull() && !V.Fasteners.IsEmpty()) return LOCTEXT("ValueFastener", "Fasteners need sleepers. Remove the fastener first, or choose a sleeper.");
	if (const auto* Sleeper = V.Sleeper.LoadSynchronous())
	{
		if (!Positive(V.SleeperSpacingMeters)) return LOCTEXT("ValueSpacing", "The sleeper spacing must be larger than 0.");
		if (V.SleeperSpacingMeters < Sleeper->NominalWidthMeters)
			return FText::Format(LOCTEXT("ValueSpacingWidth", "The sleepers are {0} m wide, so they would overlap. Enter a larger sleeper spacing."), RailwayTrackText::Number(Sleeper->NominalWidthMeters, 3));
	}
	if (!Bed || Bed->Form == ERailwayTrackbedForm::Free) return {};
	if (!Positive(Bed->TopWidthLeftMeters) || !Positive(Bed->TopWidthRightMeters)) return LOCTEXT("ValueTop", "Both widths of the trackbed must be larger than 0.");
	if (!FMath::IsFinite(Bed->TopHeightMeters)) return LOCTEXT("ValueHeight", "The height of the trackbed must be a number.");
	if (!NotNegative(Bed->CrownMeters)) return LOCTEXT("ValueCrown", "The crown of the trackbed must not be negative. 0 makes a flat top.");
	if (!Positive(Bed->DepthMeters)) return LOCTEXT("ValueDepth", "The depth of the trackbed must be larger than 0.");
	if (Bed->Form == ERailwayTrackbedForm::Ballast && (!Positive(Bed->SideSlopeLeft) || !Positive(Bed->SideSlopeRight))) return LOCTEXT("ValueSlope", "Both slopes of the trackbed must be larger than 0.");
	return {};
}

/** Properties in which two objects of one class are different. */
TArray<FProperty*> Differences(const UObject& A, const UObject& B)
{
	TArray<FProperty*> Result;
	for (TFieldIterator<FProperty> It(A.GetClass()); It; ++It)
		if (!It->HasAnyPropertyFlags(CPF_Transient) && !It->Identical_InContainer(&A, &B)) Result.Add(*It);
	return Result;
}

/** One notification per asset, so that the tracks are built again only once. */
void CopyValues(const TArray<FProperty*>& Properties, const UObject& From, UObject& To)
{
	if (Properties.IsEmpty()) return;
	FProperty* Single = Properties.Num() == 1 ? Properties[0] : nullptr;
	To.PreEditChange(Single);
	To.Modify();
	for (const auto* Property : Properties) Property->CopyCompleteValue_InContainer(&To, &From);
	FPropertyChangedEvent Event(Single, EPropertyChangeType::ValueSet);
	To.PostEditChangeProperty(Event);
}

/** Regions that the new rail does not have would make the construction invalid. New ones take the material that was in the same place. */
void KeepRailMaterials(URailwayTrackVisualDefinition& V, const URailwayRailProfileDefinition* Before)
{
	const auto* Now = V.RailProfile.LoadSynchronous();
	if (!Now || V.RailMaterials.IsEmpty()) return;
	const auto Old = V.RailMaterials;
	V.RailMaterials.Reset();
	for (int32 I = 0; I < Now->MaterialRegionNames.Num(); ++I)
	{
		const FName Name = Now->MaterialRegionNames[I];
		const auto* Material = Old.Find(Name);
		if (!Material && Before && Before->MaterialRegionNames.IsValidIndex(I)) Material = Old.Find(Before->MaterialRegionNames[I]);
		if (Material && !Material->IsNull()) V.RailMaterials.Add(Name, *Material);
	}
}
}

TArray<RailwayTrackConstruction::FPlace> RailwayTrackConstruction::PlacesOf(FName Track)
{
	TArray<FPlace> Result;
	const auto* View = URailwayTrackEditing::Get()->Find(Track);
	const auto* Stored = View ? View->Stored() : nullptr;
	if (!Stored) return Result;
	// Without geometry there are no stations, but the construction can still be chosen.
	if (!View->Track) return {{{Track, 0, 0}, Stored->Visual, 0}};
	for (const auto& R : Stored->GetVisualRanges(View->Track->GetHorizontalLength())) Result.Add({{Track, R.FromMeters, R.ToMeters}, R.Visual, R.BlendMeters});
	return Result;
}

FTarget RailwayTrackConstruction::Find(const TArray<FRailwaySelectionItem>& Items)
{
	FTarget Target;
	Target.Tracks = RailwayTrackSelection::Tracks(Items);
	if (Target.Tracks.Num() == 1)
		if (const auto Range = FRailwayTrackRange::Get().Now(); Range && Range->Track == Target.Tracks[0]) Target.Range = Range;
	for (const FName Track : Target.Tracks)
		for (const auto& Place : PlacesOf(Track))
			if (!Target.Range || (Place.Part.To > Target.Range->From + FRailwayStoredTrack::MinVisualDistance / 2 && Place.Part.From < Target.Range->To - FRailwayStoredTrack::MinVisualDistance / 2)) Target.Visuals.AddUnique(Place.Visual);
	return Target;
}

bool RailwayTrackConstruction::Assign(const FTarget& Target, const FVisual& Visual, FText& Error)
{
	auto& Editing = *URailwayTrackEditing::Get();
	if (Target.Range) return Editing.SetVisualRange(Target.Range->Track, Target.Range->From, Target.Range->To, Visual, Error);
	TArray<FName> Different;
	for (const FName Track : Target.Tracks)
		if (const auto* View = Editing.Find(Track); View && View->Stored() && (View->Stored()->Visual != Visual || !View->Stored()->VisualChanges.IsEmpty())) Different.Add(Track);
	return Different.IsEmpty() || Editing.SetVisual(Different, Visual, Error);
}

int32 RailwayTrackConstruction::ChangeAtStart(const FTarget& Target, FText* WhyNot)
{
	const auto Say = [WhyNot](const FText& Text) { if (WhyNot) *WhyNot = Text; return INDEX_NONE; };
	if (Target.Tracks.Num() != 1) return Say(LOCTEXT("BlendOneTrack", "Select one track."));
	const auto* View = URailwayTrackEditing::Get()->Find(Target.Tracks[0]);
	const auto* Stored = View ? View->Stored() : nullptr;
	if (!Stored || Stored->VisualChanges.IsEmpty()) return Say(LOCTEXT("BlendNoChanges", "This track has only one construction. Set a range and choose another construction for it first."));
	if (!Target.Range) return Say(LOCTEXT("BlendNoRange", "The transition belongs to the start of the range. Click the construction behind the change in the list above."));
	const int32 Index = Stored->VisualChanges.IndexOfByPredicate([&](const auto& C) { return FMath::Abs(C.StationMeters - Target.Range->From) < FRailwayStoredTrack::MinVisualDistance; });
	return Index != INDEX_NONE ? Index : Say(LOCTEXT("BlendNotHere", "The construction does not change at the start of the range. Click the construction behind the change in the list above."));
}

FText RailwayTrackConstruction::Describe(const FVisual& Visual)
{
	const auto* Definition = Visual.LoadSynchronous();
	if (!Definition) return Visual.IsNull() ? LOCTEXT("DescribeSimple", "any gauge") : LOCTEXT("DescribeMissing", "cannot be loaded");
	const FText Gauge = Definition->NominalGaugeMeters > 0 ? FText::Format(LOCTEXT("DescribeGauge", "gauge {0} mm"), RailwayTrackText::Number(Definition->NominalGaugeMeters * 1000, 1)) : LOCTEXT("DescribeNoGauge", "gauge not stated");
	return Definition->Provenance.bSynthetic ? FText::Format(LOCTEXT("DescribeSynthetic", "{0}, synthetic example"), Gauge) : Gauge;
}

bool RailwayTrackConstruction::MakeOwnCopy(const FTarget& Target, FText& Error, FSave Save)
{
	if (Target.Tracks.IsEmpty() || Target.Visuals.Num() != 1)
	{
		Error = LOCTEXT("CopyWhich", "Several constructions are selected. Click one of them in the list, or set a range with only one.");
		return false;
	}
	const auto* Source = Target.Only().LoadSynchronous();
	if (!Source)
	{
		Error = Target.Only().IsNull() ? LOCTEXT("CopyNothing", "Simple rails have no values that could be changed. Choose a construction first.") : FText::Format(LOCTEXT("CopyMissing", "{0} could not be loaded. Choose another construction."), RailwayTrackVisuals::NameOf(Target.Only()));
		return false;
	}
	const auto* SourceBed = BedOf(Source);
	if (!SourceBed && !Source->Trackbed.IsNull())
	{
		Error = FText::Format(LOCTEXT("CopyNoBed", "The trackbed of {0} could not be loaded, so the construction cannot be copied. Choose another construction."), RailwayTrackVisuals::NameOf(Target.Only()));
		return false;
	}
	const auto* Route = OpenRoute();
	URailwayTrackEditing::Get()->Reread();
	if (!URailwayTrackEditing::Get()->CanEdit(Error)) return false;
	if (!Route)
	{
		Error = LOCTEXT("CopyNoRoute", "Open a route first. The copy is stored beside its assets.");
		return false;
	}

	const bool bFiles = Route->GetPackage() != GetTransientPackage();
	const FString Folder = bFiles ? FPackageName::GetLongPackagePath(Route->GetPackage()->GetName()) : FString(TEXT("/Temp"));
	if (bFiles)
	{
		// Looked at before anything is made, because the editor would answer a failed save with a dialog.
		const FString Directory = FPackageName::LongPackageNameToFilename(Folder / FString());
		const FString Probe = Directory / FString::Printf(TEXT("Railway_%s.tmp"), *FGuid::NewGuid().ToString());
		if (!IFileManager::Get().MakeDirectory(*Directory, true) || !FFileHelper::SaveStringToFile(TEXT("test"), *Probe) || !IFileManager::Get().Delete(*Probe, false, false, true))
		{
			Error = FText::Format(LOCTEXT("CopyFolder", "Files cannot be written to {0}. Check the access rights and the free space. The track was not changed."), FText::FromString(Folder));
			return false;
		}
	}

	// Names and IDs of both assets stay together: the same number behind both.
	const FString RouteId = Route->DefinitionId.IsNone() ? Route->GetName() : Route->DefinitionId.ToString();
	const auto BaseName = [&RouteId](const UObject& Of)
	{
		FString Name = Of.GetName();
		Name.RemoveFromStart(TEXT("DA_"));
		// A copy of a copy does not get the route in its name twice.
		return ObjectTools::SanitizeObjectName(Name.StartsWith(RouteId + TEXT("_")) ? Name : RouteId + TEXT("_") + Name);
	};
	const FString VisualBase = BaseName(*Source);
	FString BedBase = SourceBed ? BaseName(*SourceBed) : FString();
	if (BedBase.Equals(VisualBase, ESearchCase::IgnoreCase)) BedBase += TEXT("_Trackbed");
	auto& Registry = IAssetRegistry::GetChecked();
	TSet<FName> Ids;
	const auto Remember = [&](const UClass* Class)
	{
		TArray<FAssetData> Known;
		Registry.GetAssetsByClass(Class->GetClassPathName(), Known);
		for (const auto& Asset : Known) Ids.Add(FName(Asset.GetTagValueRef<FString>(GET_MEMBER_NAME_CHECKED(URailwayDefinition, DefinitionId))));
		for (TObjectIterator<URailwayDefinition> It; It; ++It) if (It->IsA(Class) && !It->IsTemplate()) Ids.Add(It->DefinitionId);
	};
	Remember(URailwayTrackVisualDefinition::StaticClass());
	Remember(URailwayTrackbedDefinition::StaticClass());
	const auto IsFree = [&](const FString& Name)
	{
		if (Name.IsEmpty()) return true;
		const FString Package = Folder / Name;
		return !Ids.Contains(FName(Name)) && !FindPackage(nullptr, *Package) && !FPackageName::DoesPackageExist(Package) && !Registry.GetAssetByObjectPath(FSoftObjectPath(Package + TEXT(".") + Name)).IsValid();
	};
	FString VisualName = VisualBase, BedName = BedBase;
	for (int32 Number = 2; !IsFree(VisualName) || !IsFree(BedName); ++Number)
	{
		VisualName = FString::Printf(TEXT("%s_%d"), *VisualBase, Number);
		if (SourceBed) BedName = FString::Printf(TEXT("%s_%d"), *BedBase, Number);
	}

	TArray<URailwayDefinition*> Made;
	bool bDone = false;
	ON_SCOPE_EXIT
	{
		if (bDone) return;
		TArray<FString> Files;
		for (auto* Asset : Made)
		{
			UPackage* Package = Asset->GetPackage();
			if (bFiles)
				if (const FString File = FPackageName::LongPackageNameToFilename(Package->GetName(), FPackageName::GetAssetPackageExtension()); IFileManager::Get().FileExists(*File))
				{
					ResetLoaders(Package);
					if (!IFileManager::Get().Delete(*File, false, true, true)) Error = FText::Format(LOCTEXT("CopyLeft", "{0} The file {1} could not be removed; delete it by hand."), Error, FText::FromString(File));
					Files.Add(File);
				}
			// The name becomes free at once, not only when the memory is cleaned.
			Asset->DefinitionId = NAME_None;
			Package->SetDirtyFlag(false);
			Asset->ClearFlags(RF_Public | RF_Standalone);
			Package->Rename(*(TEXT("/Temp/RailwayDiscarded_") + FGuid::NewGuid().ToString()), nullptr, REN_DontCreateRedirectors | REN_DoNotDirty | REN_NonTransactional);
			Asset->MarkAsGarbage();
			Package->MarkAsGarbage();
		}
		if (!Files.IsEmpty()) Registry.ScanModifiedAssetFiles(Files);
	};
	const auto Copy = [&]<class T>(const T& From, const FString& Name)
	{
		UPackage* Package = CreatePackage(*(Folder / Name));
		auto* New = DuplicateObject<T>(&From, Package, FName(Name));
		New->ClearFlags(RF_Transient);
		New->SetFlags(RF_Public | RF_Standalone | RF_Transactional);
		New->DefinitionId = FName(Name);
		New->DisplayName = IsInProject(From) ? FText::FromString(Name) : FText::Format(LOCTEXT("CopyName", "{0} (own copy)"), From.DisplayName.IsEmpty() ? FText::FromString(From.GetName()) : From.DisplayName);
		Made.Add(New);
		return New;
	};
	auto* Bed = SourceBed ? Copy(*SourceBed, BedName) : nullptr;
	auto* Visual = Copy(*Source, VisualName);
	if (Bed) Visual->Trackbed = Bed;
	if (bFiles)
	{
		TArray<UPackage*> Packages;
		for (auto* Asset : Made)
		{
			Asset->MarkPackageDirty();
			Packages.Add(Asset->GetPackage());
		}
		const bool bSaved = Save ? Save(Packages) : UEditorLoadingAndSavingUtils::SavePackages(Packages, false);
		if (!bSaved || Packages.ContainsByPredicate([](const UPackage* P) { return P->IsDirty() || !FPackageName::DoesPackageExist(P->GetName()); }))
		{
			Error = FText::Format(LOCTEXT("CopyNotSaved", "The copy could not be saved in {0}. Check the access rights and the free space. The track was not changed."), FText::FromString(Folder));
			return false;
		}
	}
	if (!Assign(Target, FVisual(Visual), Error)) return false;
	bDone = true;
	if (bFiles) for (auto* Asset : Made) FAssetRegistryModule::AssetCreated(Asset);
	return true;
}

FText RailwayTrackConstruction::WhyNotEditable(const FVisual& Visual)
{
	const auto* Definition = Visual.LoadSynchronous();
	if (!Definition) return Visual.IsNull() ? LOCTEXT("EditSimple", "Simple rails have no values. Choose a construction first.") : FText::Format(LOCTEXT("CopyMissing", "{0} could not be loaded. Choose another construction."), RailwayTrackVisuals::NameOf(Visual));
	const auto* Bed = BedOf(Definition);
	const UObject* Assets[] = {Definition, Bed};
	for (const auto* Asset : Assets)
		if (Asset && !IsInProject(*Asset)) return FText::Format(LOCTEXT("EditPlugin", "'{0}' belongs to the plugin. Press Make Own Copy."), FText::FromString(Asset->GetName()));
	for (const auto* Asset : Assets)
		if (Asset && IsWriteProtected(*Asset)) return FText::Format(LOCTEXT("EditProtected", "The file of '{0}' is write-protected. Check it out or remove the protection, or press Make Own Copy."), FText::FromString(Asset->GetName()));
	return {};
}

TArray<FName> RailwayTrackConstruction::UsedBy(const FVisual& Visual)
{
	TArray<FName> Result;
	if (Visual.IsNull()) return Result;
	const auto* Definition = Visual.LoadSynchronous();
	const auto Bed = Definition ? Definition->Trackbed : TSoftObjectPtr<URailwayTrackbedDefinition>();
	TMap<FVisual, bool> Known; // each construction is looked at once
	const auto Uses = [&](const FVisual& Other)
	{
		if (const bool* Answer = Known.Find(Other)) return *Answer;
		const auto* Loaded = Other == Visual || Bed.IsNull() ? nullptr : Other.LoadSynchronous();
		return Known.Add(Other, Other == Visual || (Loaded && Loaded->Trackbed == Bed));
	};
	for (const auto& View : URailwayTrackEditing::Get()->Tracks())
		if (const auto* Stored = View.Stored(); Stored && (Uses(Stored->Visual) || Stored->VisualChanges.ContainsByPredicate([&](const auto& C) { return Uses(C.Visual); }))) Result.Add(View.Id);
	return Result;
}

bool RailwayTrackConstruction::Change(const FVisual& Visual, TFunctionRef<bool(URailwayTrackVisualDefinition&, URailwayTrackbedDefinition*, FText&)> Set, const FText& UndoText, FText& Error)
{
	Error = WhyNotEditable(Visual);
	if (!Error.IsEmpty()) return false;
	auto* Asset = Visual.Get();
	auto* Bed = BedOf(Asset);
	// With the same names, because they are part of messages.
	UPackage* Trials = CreatePackage(*(TEXT("/Temp/RailwayTrial_") + FGuid::NewGuid().ToString()));
	Trials->SetFlags(RF_Transient);
	const TStrongObjectPtr<URailwayTrackVisualDefinition> New(DuplicateObject(Asset, Trials, Asset->GetFName()));
	const TStrongObjectPtr<URailwayTrackbedDefinition> NewBed(Bed ? DuplicateObject(Bed, Trials, Bed->GetName() == Asset->GetName() ? NAME_None : Bed->GetFName()) : nullptr);
	if (!Set(*New, NewBed.Get(), Error)) return false;
	const auto Visuals = Differences(*Asset, *New);
	const auto Beds = Bed ? Differences(*Bed, *NewBed) : TArray<FProperty*>();
	if (Visuals.IsEmpty() && Beds.IsEmpty()) return true;
	Error = ProblemOf(*New, NewBed.Get());
	if (!Error.IsEmpty()) return false;
	TArray<FText> Errors;
	New->Validate(Errors);
	if (NewBed) NewBed->Validate(Errors);
	if (!Errors.IsEmpty())
	{
		Error = FText::Format(LOCTEXT("ValueInvalid", "The construction would be invalid: {0}. The value was not changed."), FText::Join(INVTEXT(", "), Errors));
		return false;
	}
	if (NewBed) New->Trackbed = NewBed.Get();
	auto& Editing = *URailwayTrackEditing::Get();
	TArray<double> Gauges;
	for (const FName Track : UsedBy(Visual))
	{
		const auto* View = Editing.Find(Track);
		const auto* Stored = View ? View->Stored() : nullptr;
		if (!Stored || Gauges.Contains(View->Data.GaugeMeters) || (Stored->Visual != Visual && !Stored->VisualChanges.ContainsByPredicate([&](const auto& C) { return C.Visual == Visual; }))) continue;
		Gauges.Add(View->Data.GaugeMeters);
		double Width;
		FText Warning;
		const FText Why = URailwayTrackEditing::CheckVisual(FVisual(New.Get()), View->Data.GaugeMeters, View->Data.GaugeMeasurementDepthMeters, View->Data.CantReferenceWidthMeters, Width, Warning);
		if (Why.IsEmpty()) continue;
		Error = FText::Format(LOCTEXT("ValueUnfit", "The value was not changed, because '{0}' uses this construction. {1}"), Stored->DisplayName, Why);
		return false;
	}
	const FScopedTransaction Transaction(UndoText);
	CopyValues(Beds, *NewBed, *Bed);
	CopyValues(Visuals, *New, *Asset);
	return true;
}

bool RailwayTrackConstruction::UseSimpleForm(const FVisual& Visual, FText& Error)
{
	return Change(Visual, [](URailwayTrackVisualDefinition&, URailwayTrackbedDefinition* Bed, FText& Why)
	{
		if (!Bed || Bed->Form != ERailwayTrackbedForm::Free || Bed->TopSurface.Num() < 2) return true;
		const auto& Points = Bed->TopSurface; // from left to right
		const FVector2D Left = Points[0].PositionMeters, Right = Points.Last().PositionMeters;
		double Top = -MAX_dbl;
		for (const auto& P : Points) Top = FMath::Max(Top, P.PositionMeters.Y);
		// Edges of the top: the outermost points in the upper fifth, so that a crown belongs to the top.
		const double Limit = Top - .2 * (Top - FMath::Min(Left.Y, Right.Y)) - 1e-9;
		const FVector2D EdgeLeft = Points.FindByPredicate([Limit](const auto& P) { return P.PositionMeters.Y >= Limit; })->PositionMeters;
		const FVector2D EdgeRight = Points[Points.FindLastByPredicate([Limit](const auto& P) { return P.PositionMeters.Y >= Limit; })].PositionMeters;
		const double FallLeft = EdgeLeft.Y - Left.Y, FallRight = EdgeRight.Y - Right.Y;
		if (!(EdgeLeft.X < 0 && EdgeRight.X > 0 && FallLeft > 1e-3 && FallRight > 1e-3 && EdgeLeft.X - Left.X > 1e-3 && Right.X - EdgeRight.X > 1e-3))
		{
			Why = LOCTEXT("SimpleNot", "This trackbed has no flat top with a slope on each side, so the simple form cannot describe it. Choose a construction with ballast and copy that one.");
			return false;
		}
		Bed->Form = ERailwayTrackbedForm::Ballast;
		Bed->TopWidthLeftMeters = RoundLikeTyped(-EdgeLeft.X, 1e4);
		Bed->TopWidthRightMeters = RoundLikeTyped(EdgeRight.X, 1e4);
		Bed->TopHeightMeters = RoundLikeTyped((EdgeLeft.Y + EdgeRight.Y) / 2, 1e4);
		Bed->CrownMeters = RoundLikeTyped(FMath::Max(0., Top - (EdgeLeft.Y + EdgeRight.Y) / 2), 1e4);
		Bed->SideSlopeLeft = RoundLikeTyped((EdgeLeft.X - Left.X) / FallLeft, 1e4);
		Bed->SideSlopeRight = RoundLikeTyped((Right.X - EdgeRight.X) / FallRight, 1e4);
		Bed->DepthMeters = RoundLikeTyped(FMath::Max(FallLeft, FallRight), 1e4);
		return true;
	}, LOCTEXT("SimpleUndo", "Use Simple Ballast Form"), Error);
}

void URailwayConstructionChoice::Read(const TArray<TStrongObjectPtr<URailwayConstructionChoice>>& Pair, const FTarget& Target)
{
	for (int32 I = 0; I < Pair.Num(); ++I) Pair[I]->Visual = Target.Visuals.IsEmpty() ? FVisual() : Target.Visuals[FMath::Min(I, Target.Visuals.Num() - 1)];
}

void URailwayConstructionChoice::PreEditChange(FProperty* Property)
{
	URailwayTrackEditing::Get()->Tracks(); // news arrive before the new values are set, not between them
	Super::PreEditChange(Property);
}

void URailwayConstructionChoice::PostEditChangeProperty(FPropertyChangedEvent& Event)
{
	Super::PostEditChangeProperty(Event);
	if (Event.ChangeType == EPropertyChangeType::Interactive) return;
	// Both get an event; the last one acts once.
	if (const int32 Count = Event.GetNumObjectsBeingEdited(); Count > 1 && Event.GetObjectBeingEdited(Count - 1) != this) return;
	FText Error;
	const auto New = Visual;
	if (!RailwayTrackConstruction::Assign(RailwayTrackConstruction::Find(Items), New, Error)) RailwayTrackSelection::Tell(Error);
	// Shows what counts now. After a refusal the old construction is there again.
	const auto Target = RailwayTrackConstruction::Find(Items);
	TArray<TStrongObjectPtr<URailwayConstructionChoice>> Pair;
	for (int32 I = 0; I < Event.GetNumObjectsBeingEdited(); ++I)
		if (auto* One = Cast<URailwayConstructionChoice>(const_cast<UObject*>(Event.GetObjectBeingEdited(I)))) Pair.Emplace(One);
	if (Pair.IsEmpty()) Pair.Emplace(this);
	Read(Pair, Target);
}

bool URailwayConstructionValues::Read(const FVisual& Visual)
{
	Source = Visual;
	const auto* V = Visual.LoadSynchronous();
	if (!V) return false;
	const auto Round = [](double Value) { return RoundLikeTyped(Value, 1e6); }; // no more digits than the fields show
	GaugeMillimeters = Round(V->NominalGaugeMeters * 1000);
	SleeperSpacingMeters = Round(V->SleeperSpacingMeters);
	RailProfile = V->RailProfile;
	RailMesh = V->RailMesh;
	Sleeper = V->Sleeper;
	Fastener = V->Fasteners.IsEmpty() ? TSoftObjectPtr<URailwayFastenerDefinition>() : V->Fasteners[0];
	TrackbedMaterials.Reset();
	const auto* Bed = BedOf(V);
	if (!Bed) return true;
	TopWidthLeftMeters = Round(Bed->TopWidthLeftMeters);
	TopWidthRightMeters = Round(Bed->TopWidthRightMeters);
	TopHeightMeters = Round(Bed->TopHeightMeters);
	CrownMeters = Round(Bed->CrownMeters);
	SideSlopeLeft = Round(Bed->SideSlopeLeft);
	SideSlopeRight = Round(Bed->SideSlopeRight);
	DepthMeters = Round(Bed->DepthMeters);
	for (int32 I = 0; I < Bed->MaterialRegionNames.Num(); ++I) TrackbedMaterials.Add(Bed->MaterialRegionNames[I], Bed->Materials.IsValidIndex(I) ? Bed->Materials[I] : TSoftObjectPtr<UMaterialInterface>());
	return true;
}

void URailwayConstructionValues::PostEditChangeProperty(FPropertyChangedEvent& Event)
{
	Super::PostEditChangeProperty(Event);
	if (Event.ChangeType == EPropertyChangeType::Interactive) return;
	const FName Member = Event.GetMemberPropertyName();
	// A number field also reports a value when it is only left. What is shown is rounded, so writing it back would change the asset.
	if (const auto* Number = CastField<FDoubleProperty>(Event.MemberProperty))
	{
		const auto* Shown = [this] { auto* Fresh = NewObject<URailwayConstructionValues>(); Fresh->Read(Source); return Fresh; }();
		if (FMath::Abs(Number->GetPropertyValue_InContainer(this) - Number->GetPropertyValue_InContainer(Shown)) < 1e-10) return;
	}
	FText Error;
#define VALUE(Name) GET_MEMBER_NAME_CHECKED(URailwayConstructionValues, Name)
	const bool bDone = RailwayTrackConstruction::Change(Source, [&](URailwayTrackVisualDefinition& V, URailwayTrackbedDefinition* Bed, FText&)
	{
		if (Member == VALUE(GaugeMillimeters)) V.NominalGaugeMeters = GaugeMillimeters / 1000;
		else if (Member == VALUE(SleeperSpacingMeters)) V.SleeperSpacingMeters = SleeperSpacingMeters;
		else if (Member == VALUE(RailProfile))
		{
			const auto* Before = V.RailProfile.LoadSynchronous();
			V.RailProfile = RailProfile;
			KeepRailMaterials(V, Before);
		}
		else if (Member == VALUE(RailMesh)) V.RailMesh = RailMesh;
		else if (Member == VALUE(Sleeper)) V.Sleeper = Sleeper;
		else if (Member == VALUE(Fastener))
		{
			V.Fasteners.Reset();
			if (!Fastener.IsNull()) V.Fasteners.Add(Fastener);
		}
		else if (!Bed) return true;
		else if (Member == VALUE(TopWidthLeftMeters)) Bed->TopWidthLeftMeters = TopWidthLeftMeters;
		else if (Member == VALUE(TopWidthRightMeters)) Bed->TopWidthRightMeters = TopWidthRightMeters;
		else if (Member == VALUE(TopHeightMeters)) Bed->TopHeightMeters = TopHeightMeters;
		else if (Member == VALUE(CrownMeters)) Bed->CrownMeters = CrownMeters;
		else if (Member == VALUE(SideSlopeLeft)) Bed->SideSlopeLeft = SideSlopeLeft;
		else if (Member == VALUE(SideSlopeRight)) Bed->SideSlopeRight = SideSlopeRight;
		else if (Member == VALUE(DepthMeters)) Bed->DepthMeters = DepthMeters;
		else if (Member == VALUE(TrackbedMaterials))
		{
			Bed->Materials.SetNum(Bed->MaterialRegionNames.Num());
			for (int32 I = 0; I < Bed->Materials.Num(); ++I) Bed->Materials[I] = TrackbedMaterials.FindRef(Bed->MaterialRegionNames[I]);
		}
		return true;
	}, FText::Format(LOCTEXT("ValueUndo", "Change {0}"), Event.MemberProperty ? Event.MemberProperty->GetDisplayNameText() : FText()), Error);
#undef VALUE
	if (!bDone) RailwayTrackSelection::Tell(Error);
	Read(FVisual(Source)); // a refused value disappears again
}

#undef LOCTEXT_NAMESPACE
