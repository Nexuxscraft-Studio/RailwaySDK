#pragma once

#include "CoreMinimal.h"

/**
 * Files of assets that the asset registry does not know although they exist, because their header cannot be read. Nobody can say
 * what was in them, so they may contain tracks of any route. All content folders are searched except those of the engine.
 */
class FRailwayContentFiles
{
public:
	/**
	 * Names of the packages. The search takes longer in a large project, so without bNow an answer is used again for
	 * twenty times as long as the search took. That is only for display: whoever wants to write needs bNow. Not for use while the registry is still searching itself.
	 */
	const TArray<FString>& Unreadable(bool bNow);
	/** Content folders that the last search could not finish, so there may be more files. */
	const TArray<FString>& Unsearched() const { return Partly; }

	/** Whether a package is in memory with content. An attempt to load a damaged file can leave an empty one, which says nothing about the file. */
	static bool IsLoaded(const FString& Package);

private:
	struct FFile { FDateTime Time; int64 Size = 0; };
	TMap<FString, FFile> Tried; // given to the registry once, without success
	TArray<FString> Found, Partly;
	double Until = 0;
};
