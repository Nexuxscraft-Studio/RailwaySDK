#pragma once

#include "CoreMinimal.h"

class AActor;
class UWorld;

enum class ERailwayEnvironmentPart : uint8 { Sun, Atmosphere, SkyLight, Clouds, Fog, Count };

/** Light and sky that a level has already. */
struct FRailwayEnvironmentState
{
	/** Names of the actors, by part. */
	TArray<FString> Present[int32(ERailwayEnvironmentPart::Count)];
	/** Own sky or weather systems, for example a Blueprint with sky and light. With one of them nothing is added. */
	TArray<FString> Systems;
	/** The cloud material of the engine is installed. */
	bool bCloudMaterial = true;

	bool Has(ERailwayEnvironmentPart Part) const { return !Present[int32(Part)].IsEmpty(); }
	/** What Create would add. */
	TArray<ERailwayEnvironmentPart> Missing() const;
	TArray<FText> Describe() const;
};

/**
 * Default light and sky from normal engine actors (Build 006.5). They belong to the user afterwards; there is no link to the SDK.
 * Existing actors are never changed and nothing is added twice. Works without terrain.
 */
namespace RailwayEnvironment
{
	inline const FName Folder = TEXT("Environment");

	FText PartName(ERailwayEnvironmentPart Part);
	/** Looks at all actors, also at those that are not loaded. */
	FRailwayEnvironmentState Inspect(UWorld* World);
	/** The same for a level that need not be open. Reads only the asset registry. */
	FRailwayEnvironmentState InspectLevel(const FString& Level);
	/** Adds and saves the missing parts. Removes them again if one fails. Packages: files that were created. */
	bool Create(UWorld* World, TArray<FString>& Packages, FText& Error);

	/** Test hook: return true to fail before this part is added. */
	extern TFunction<bool(ERailwayEnvironmentPart)> Fault;
}
