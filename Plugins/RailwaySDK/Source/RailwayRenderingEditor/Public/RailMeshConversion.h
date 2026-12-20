#pragma once
#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "RailMeshConversion.generated.h"

class URailwayRailMeshDefinition;
enum class ERailwayConversionState : uint8 { NotConverted, UpToDate, OutOfDate, Failed };

/** Native editor authoring commands. No Blueprint or runtime dependency. */
UCLASS()
class RAILWAYRENDERINGEDITOR_API URailwayRailMeshConversionLibrary final : public UObject
{
	GENERATED_BODY()
public:
	static bool ConvertRailMesh(URailwayRailMeshDefinition& Definition);
	static bool DetectReferencePoint(URailwayRailMeshDefinition& Definition);
	static ERailwayConversionState GetConversionState(const URailwayRailMeshDefinition& Definition, bool Full = false);
};
