#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "GeoDataSettings.generated.h"

/**
 * Per-user mapping of GeoSource DataRoot keys to local folders (EDITOR_INTEGRATION §8).
 * Never cooked; absolute paths never enter assets, logs or reports.
 * Commandlets and CI may pass -RailwayGeoDataRoot=Key=Path (repeatable); it takes precedence.
 */
UCLASS(config = EditorPerProjectUserSettings, meta = (DisplayName = "Railway Geo Data"))
class RAILWAYGEOEDITOR_API URailwayGeoDataSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UPROPERTY(config, EditAnywhere, Category = "Data Roots")
	TMap<FName, FDirectoryPath> DataRoots;

	virtual FName GetCategoryName() const override { return TEXT("Plugins"); }

	/** Absolute existing folder with a trailing slash, or empty when unmapped or missing. */
	static FString ResolveDataRoot(FName Key);
	/** Letters, digits, '_' and '-' only. */
	static bool IsValidDataRootKey(FName Key);
	/** A folder is configured for the key, whether it exists or not. */
	static bool IsMapped(FName Key);
	/** Stores the mapping; persists it in the per-user config unless bSave is false (tests, CI). */
	static bool SetDataRoot(FName Key, const FString& AbsoluteDirectory, bool bSave = true);
	/** Display form "<DataRoot:Key>/relative" used instead of absolute paths. */
	static FString Redacted(FName Key, const FString& RelativePath);
};
