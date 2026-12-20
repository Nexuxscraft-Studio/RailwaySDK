#pragma once
#include "RailwayDefinitions.h"

// Editor and native UI helper. Never present an unresolved datum as WGS84.
struct FGeoCoordinateDisplay
{
    static FText Origin(const URailwayGeoDefinition& Geo)
    {
        if (!Geo.bHasGeographicReference)
            return NSLOCTEXT("RailwayGeo", "Local", "Local route");
        const auto Name = [](const FRailwayCrsReference& Crs) -> FString
        {
            if (Crs.Resolution == ERailwayCrsResolution::Unresolved ||
                Crs.Resolution == ERailwayCrsResolution::MigratedFromToken)
                return TEXT("unresolved");
            return Crs.Code.IsEmpty() ? Crs.Wkt2 : Crs.Authority + TEXT(":") + Crs.Code;
        };
        return FText::FromString(FString::Printf(TEXT("%.8f°, %.8f° (%s), H %.3f m (%s)"),
            Geo.LatitudeDegrees, Geo.LongitudeDegrees, *Name(Geo.GeographicCrs),
            Geo.ElevationMeters, *Name(Geo.VerticalCrs)));
    }
};
