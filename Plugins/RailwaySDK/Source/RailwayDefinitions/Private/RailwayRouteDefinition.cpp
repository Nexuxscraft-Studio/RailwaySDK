#include "RailwayDefinitions.h"
#include "Serialization/CustomVersion.h"

namespace
{
// Own GUID: geo assets keep their version and stay readable for older builds of the SDK.
struct FRailwayRouteCustomVersion
{
	static inline const FGuid Guid{0x5d0e6c1b, 0x3f0a4b57, 0x9c2e81d4, 0x76ab12f9};
	static constexpr int32 RouteSchemaTwo = 2;
};
FCustomVersionRegistration RegisterRouteVersion(FRailwayRouteCustomVersion::Guid,
	FRailwayRouteCustomVersion::RouteSchemaTwo, TEXT("RailwayRouteDefinition"));
}

URailwayRouteDefinition::URailwayRouteDefinition()
{
	SchemaVersion = 2;
}

void URailwayRouteDefinition::Serialize(FArchive& Ar)
{
	Ar.UsingCustomVersion(FRailwayRouteCustomVersion::Guid);
#if WITH_EDITOR
	// Same reason as in URailwayGeoDefinition: SchemaVersion=2 must be on disk although it equals the default. A build
	// that knows only schema 1 then reports the asset instead of dropping the new fields when it saves.
	if (Ar.IsSaving() && Ar.IsPersistent() && !Ar.IsCooking() && !Ar.IsTransacting() && Ar.DoDelta())
	{
		Ar.ArNoDelta = true;
		Super::Serialize(Ar);
		Ar.ArNoDelta = false;
		return;
	}
#endif
	Super::Serialize(Ar);
}

void URailwayRouteDefinition::PostLoad()
{
	Super::PostLoad();
	// Schema 1 has none of the new fields, so they keep their defaults: empty and "not set". Nothing is guessed, and the
	// file changes only when the user saves the asset.
	if (GetLinkerCustomVersion(FRailwayRouteCustomVersion::Guid) < FRailwayRouteCustomVersion::RouteSchemaTwo) SchemaVersion = 2;
}
