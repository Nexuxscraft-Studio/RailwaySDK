#pragma once

#include "CoreMinimal.h"

/**
 * Finds or creates the per-user data root of a folder (GEODATA_WORKFLOW §3 and §4). Assets keep only the key and a relative path.
 * No user interface: the caller shows the folder and asks before a new root is added.
 */
class RAILWAYGEOEDITOR_API FRailwayDataRoots
{
public:
	/** Root that already contains the folder, the most specific one first. OutRelative is empty for the root itself. */
	static bool Find(const FString& Folder, FName& OutKey, FString& OutRelative);
	/** Unused key made from the folder name. */
	static FName SuggestKey(const FString& Folder);
	/** False for a missing folder and for places that are too wide to protect anything: a drive, a share, the user profile, system folders. */
	static bool CanBeRoot(const FString& Folder, FText& Why);
	/** Find, or a new root with the suggested key. bSave = false keeps the mapping for this session only (tests). */
	static bool FindOrAdd(const FString& Folder, FName& OutKey, FString& OutRelative, FText& Error, bool bSave = true);
	/** False if the path is a link, junction or similar that leads out of the root. Both must exist. */
	static bool IsReallyInside(const FString& Root, const FString& Path);
};
