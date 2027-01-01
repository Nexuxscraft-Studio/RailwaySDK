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
	 * twenty times as long as the search took. Not for use while the registry is still searching itself.
	 */
	const TArray<FString>& Unreadable(bool bNow);

private:
	struct FFile { FDateTime Time; int64 Size = 0; };
	TMap<FString, FFile> Tried; // given to the registry once, without success
	TArray<FString> Found;
	double Until = 0;
};
