#include "RailwayEnvironment.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Components/SkyAtmosphereComponent.h"
#include "Components/SkyLightComponent.h"
#include "Components/VolumetricCloudComponent.h"
#include "Editor.h"
#include "Engine/DirectionalLight.h"
#include "Engine/ExponentialHeightFog.h"
#include "Engine/Level.h"
#include "Engine/SkyLight.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "FileHelpers.h"
#include "GeoLandscapeGenerator.h"
#include "Misc/PackageName.h"
#include "WorldPartition/WorldPartition.h"
#include "WorldPartition/WorldPartitionActorDescInstance.h"
#include "WorldPartition/WorldPartitionHelpers.h"

#define LOCTEXT_NAMESPACE "RailwayEnvironment"

using EPart = ERailwayEnvironmentPart;

TFunction<bool(EPart)> RailwayEnvironment::Fault;

namespace
{
constexpr int32 PartCount = int32(EPart::Count);

UClass* ComponentClass(EPart Part)
{
	switch (Part)
	{
	case EPart::Sun: return UDirectionalLightComponent::StaticClass();
	case EPart::Atmosphere: return USkyAtmosphereComponent::StaticClass();
	case EPart::SkyLight: return USkyLightComponent::StaticClass();
	case EPart::Clouds: return UVolumetricCloudComponent::StaticClass();
	default: return UExponentialHeightFogComponent::StaticClass();
	}
}

/** Sky domes, weather and time-of-day systems are often plain meshes with a script, so their class name counts too. */
bool IsSystemName(FString Name)
{
	Name.ReplaceInline(TEXT("Skyscraper"), TEXT(""));
	return Name.Contains(TEXT("Sky"), ESearchCase::CaseSensitive) || Name.Contains(TEXT("Weather")) || Name.Contains(TEXT("TimeOfDay")) || Name.Contains(TEXT("DayNight"));
}

/** Actor may be null if it is not loaded; then the components of its class count. */
void Note(FRailwayEnvironmentState& State, const FTopLevelAssetPath& ClassPath, const AActor* Actor, const FString& Label)
{
	const bool bEngine = ClassPath.GetPackageName() == TEXT("/Script/Engine");
	const UClass* Class = Actor ? Actor->GetClass() : FindObject<UClass>(ClassPath);
	const bool bNamed = !bEngine && IsSystemName(ClassPath.GetAssetName().ToString());
	if (!Class && !bNamed) Class = LoadObject<UClass>(nullptr, *ClassPath.ToString(), nullptr, LOAD_NoWarn | LOAD_Quiet);
	bool bSky = bNamed, bAny = false;
	for (int32 I = 0; I < PartCount; ++I)
	{
		bool bHas = Actor && Actor->FindComponentByClass(ComponentClass(EPart(I)));
		if (!bHas && Class && Class->IsChildOf<AActor>())
		{
			TArray<const UActorComponent*> Components;
			AActor::GetActorClassDefaultComponents(const_cast<UClass*>(Class), ComponentClass(EPart(I)), Components);
			bHas = !Components.IsEmpty();
		}
		if (!bHas) continue;
		bAny = true;
		State.Present[I].AddUnique(Label);
		bSky |= !bEngine && EPart(I) != EPart::Sun && EPart(I) != EPart::Fog;
	}
	if (bSky && !bEngine) State.Systems.AddUnique(Label);
	const FString Path = ClassPath.ToString();
	State.Unsure += !Actor && !bAny && !bSky && (!Path.StartsWith(TEXT("/Script/")) || Path == TEXT("/Script/Engine.Actor") || Path.Contains(TEXT("LevelInstance")));
}

FString CloudMaterial() { return GetDefault<UVolumetricCloudComponent>()->Material.GetLongPackageName(); }

void FinishState(FRailwayEnvironmentState& State)
{
	const FString Material = CloudMaterial();
	State.bCloudMaterial = !Material.IsEmpty() && FPackageName::DoesPackageExist(Material);
}

UClass* ActorClass(EPart Part)
{
	switch (Part)
	{
	case EPart::Sun: return ADirectionalLight::StaticClass();
	case EPart::Atmosphere: return ASkyAtmosphere::StaticClass();
	case EPart::SkyLight: return ASkyLight::StaticClass();
	case EPart::Clouds: return AVolumetricCloud::StaticClass();
	default: return AExponentialHeightFog::StaticClass();
	}
}

/** Values of the engine wherever they fit; all of them can be changed afterwards. */
void Configure(EPart Part, AActor& Actor)
{
	switch (Part)
	{
	case EPart::Sun:
	{
		auto* Light = CastChecked<UDirectionalLightComponent>(Actor.FindComponentByClass<UDirectionalLightComponent>());
		Light->SetMobility(EComponentMobility::Movable);
		Light->SetAtmosphereSunLight(true);
		break;
	}
	case EPart::SkyLight:
	{
		auto* Light = CastChecked<USkyLightComponent>(Actor.FindComponentByClass<USkyLightComponent>());
		Light->SetMobility(EComponentMobility::Movable);
		Light->SetRealTimeCaptureEnabled(true); // follows the sun without a build
		break;
	}
	case EPart::Fog:
		CastChecked<UExponentialHeightFogComponent>(Actor.FindComponentByClass<UExponentialHeightFogComponent>())->SetFogDensity(0.005f); // light haze, a quarter of the engine's value
		break;
	default: break;
	}
	Actor.SetActorLabel(RailwayEnvironment::Label(Part));
}
}

const TCHAR* RailwayEnvironment::Label(EPart Part)
{
	switch (Part)
	{
	case EPart::Sun: return TEXT("Sun");
	case EPart::Atmosphere: return TEXT("SkyAtmosphere");
	case EPart::SkyLight: return TEXT("SkyLight");
	case EPart::Clouds: return TEXT("VolumetricClouds");
	default: return TEXT("HeightFog");
	}
}

FText RailwayEnvironment::PartName(EPart Part)
{
	switch (Part)
	{
	case EPart::Sun: return LOCTEXT("Sun", "sun (Directional Light)");
	case EPart::Atmosphere: return LOCTEXT("Atmosphere", "Sky Atmosphere");
	case EPart::SkyLight: return LOCTEXT("SkyLight", "Sky Light");
	case EPart::Clouds: return LOCTEXT("Clouds", "Volumetric Clouds");
	default: return LOCTEXT("Fog", "light fog (Exponential Height Fog)");
	}
}

TArray<EPart> FRailwayEnvironmentState::Missing() const
{
	TArray<EPart> Parts;
	if (Systems.IsEmpty())
		for (int32 I = 0; I < PartCount; ++I)
			if (Present[I].IsEmpty() && (EPart(I) != EPart::Clouds || bCloudMaterial)) Parts.Add(EPart(I));
	return Parts;
}

TArray<FText> FRailwayEnvironmentState::DescribePresent() const
{
	TArray<FText> Lines;
	for (int32 I = 0; I < PartCount; ++I)
		if (!Present[I].IsEmpty()) Lines.Add(FText::Format(LOCTEXT("PresentPart", "{0}: {1}"), RailwayEnvironment::PartName(EPart(I)), FText::FromString(FString::Join(Present[I], TEXT(", ")))));
	return Lines;
}

TArray<FText> FRailwayEnvironmentState::Describe() const
{
	TArray<FText> Lines, New;
	const TArray<FText> Old = DescribePresent();
	for (const EPart Part : Missing()) New.Add(RailwayEnvironment::PartName(Part));
	const FText Comma = INVTEXT(", ");
	if (!Systems.IsEmpty())
		Lines.Add(FText::Format(LOCTEXT("Systems", "The level has its own sky or weather system ({0}). Nothing is added."), FText::FromString(FString::Join(Systems, TEXT(", ")))));
	else if (New.IsEmpty()) Lines.Add(LOCTEXT("Complete", "The level has light and sky already. Nothing is added."));
	else Lines.Add(FText::Format(LOCTEXT("WillAdd", "Will be added: {0}"), FText::Join(Comma, New)));
	if (!Old.IsEmpty()) Lines.Add(FText::Format(LOCTEXT("Kept", "Already there and not changed: {0}"), FText::Join(INVTEXT("; "), Old)));
	if (!bCloudMaterial && !Has(EPart::Clouds)) Lines.Add(LOCTEXT("NoCloudMaterial", "Clouds are left out, because the cloud material of the engine is not installed."));
	if (Unsure && !New.IsEmpty()) Lines.Add(FText::Format(LOCTEXT("Unsure", "{0} {0}|plural(one=object is,other=objects are) not loaded, so light inside of them is not recognised. If the level has light of its own that is not listed here, load it first."), Unsure));
	return Lines;
}

FRailwayEnvironmentState RailwayEnvironment::Inspect(UWorld* World)
{
	FRailwayEnvironmentState State;
	FinishState(State);
	if (!World) return State;
	for (TActorIterator<AActor> It(World); It; ++It) Note(State, It->GetClass()->GetClassPathName(), *It, It->GetActorNameOrLabel());
	if (auto* Partition = World->GetWorldPartition())
		FWorldPartitionHelpers::ForEachActorDescInstance<AActor>(Partition, [&State](const FWorldPartitionActorDescInstance* Instance)
		{
			if (Instance->GetActor()) return true;
			const auto Base = Instance->GetBaseClass(); // set for Blueprint classes only
			Note(State, Base.IsValid() ? Base : Instance->GetNativeClass(), nullptr, Instance->GetActorLabelOrName().ToString());
			return true;
		});
	return State;
}

FRailwayEnvironmentState RailwayEnvironment::InspectLevel(const FString& Level)
{
	UWorld* Open = GEditor->GetEditorWorldContext().World();
	if (Open && Open->GetPackage()->GetName() == Level) return Inspect(Open);
	FRailwayEnvironmentState State;
	FinishState(State);
	auto& Registry = IAssetRegistry::GetChecked();
	for (const FString& Path : ULevel::GetExternalActorsPaths(Level))
	{
		TArray<FAssetData> Actors;
		Registry.ScanPathsSynchronous({Path});
		Registry.GetAssetsByPath(FName(Path), Actors, true, true);
		TSet<FTopLevelAssetPath> Known; // many actors, few classes
		for (const FAssetData& Actor : Actors)
		{
			if (Known.Contains(Actor.AssetClassPath)) continue;
			Known.Add(Actor.AssetClassPath);
			Note(State, Actor.AssetClassPath, nullptr, Actor.AssetClassPath.GetAssetName().ToString());
		}
	}
	return State;
}

bool RailwayEnvironment::Create(UWorld* World, TArray<FString>& Packages, FText& Error)
{
	Packages.Reset();
	if (!World || World->WorldType != EWorldType::Editor || !World->GetWorldPartition() || !World->PersistentLevel->IsUsingExternalActors() || !FPackageName::DoesPackageExist(World->GetPackage()->GetName()))
	{
		Error = LOCTEXT("NoLevel", "Light and sky can only be added to a saved level with World Partition.");
		return false;
	}
	const FRailwayPlainActorScope Plain; // no data layer that happens to be chosen in the editor
	const auto Parts = Inspect(World).Missing();
	const bool bNewFolder = FRailwayLandscapeGenerator::FolderPackage(World, Folder).IsEmpty();
	TArray<AActor*> Made;
	TArray<UPackage*> Save;
	for (const EPart Part : Parts)
	{
		AActor* Actor = nullptr;
		if (!Fault || !Fault(Part))
		{
			FActorSpawnParameters Args;
			Args.ObjectFlags |= RF_Transactional;
			Args.OverrideLevel = World->PersistentLevel;
			const FRotator Rotation = Part == EPart::Sun ? FRotator(-40, 45, 0) : FRotator::ZeroRotator; // afternoon light if X points north
			Actor = World->SpawnActor<AActor>(ActorClass(Part), FVector::ZeroVector, Rotation, Args);
		}
		if (!Actor || !Actor->IsPackageExternal())
		{
			if (Actor) World->EditorDestroyActor(Actor, false);
			Error = FText::Format(LOCTEXT("NotAdded", "'{0}' could not be added."), PartName(Part));
			break;
		}
		Made.Add(Actor);
		Configure(Part, *Actor);
		// Light and sky belong to the whole route, so they are loaded wherever the camera is.
		if (Actor->GetIsSpatiallyLoaded() && Actor->CanChangeIsSpatiallyLoadedFlag()) Actor->SetIsSpatiallyLoaded(false);
		Actor->SetFolderPath(Folder);
		Actor->MarkPackageDirty();
		Save.Add(Actor->GetPackage());
	}
	const FString FolderFile = FRailwayLandscapeGenerator::FolderPackage(World, Folder);
	if (bNewFolder && !FolderFile.IsEmpty()) Save.Add(FindPackage(nullptr, *FolderFile));
	const auto IsSaved = [](const UPackage* Package) { return Package && !Package->IsDirty() && FPackageName::DoesPackageExist(Package->GetName()); };
	if (Error.IsEmpty() && !Save.IsEmpty())
	{
		UEditorLoadingAndSavingUtils::SavePackages(Save, false);
		for (const UPackage* Package : Save)
			if (!IsSaved(Package)) Error = LOCTEXT("NotSaved", "Light and sky could not be saved. Check access rights and free space.");
	}
	if (Error.IsEmpty())
	{
		for (const UPackage* Package : Save) Packages.Add(Package->GetName());
		return true;
	}
	// Only what this call has made
	TArray<UPackage*> Emptied;
	for (AActor* Actor : Made)
	{
		UPackage* Package = Actor->GetPackage();
		World->EditorDestroyActor(Actor, false);
		if (FPackageName::DoesPackageExist(Package->GetName())) Emptied.Add(Package);
		else Package->SetDirtyFlag(false);
	}
	if (!Emptied.IsEmpty()) UEditorLoadingAndSavingUtils::SavePackages(Emptied, false);
	FString Ignored;
	if (bNewFolder) FRailwayLandscapeGenerator::RemoveEmptyFolder(World, Folder, Ignored);
	return false;
}

#undef LOCTEXT_NAMESPACE
