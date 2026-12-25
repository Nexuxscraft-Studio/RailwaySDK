#pragma once

#include "CrsTransformer.h"

/** Choice and check of coordinate systems for a new route. Game thread only; read from the offline PROJ registry. */
namespace Railway::Geo
{
struct FCrsListEntry
{
	FString Code, Name, Area;
	ERailwayCrsKind Kind = ERailwayCrsKind::None;
	bool bSupported = true; // false for height systems whose kind of height the SDK does not know yet
};

/** Current EPSG systems of one kind (Geographic2D, Projected or Vertical) whose code, name or area contains the text. Sorted by code. */
RAILWAYGEOIMPORT_API FGeoImportResult<TArray<FCrsListEntry>> ListCrs(ERailwayCrsKind Kind, const FString& Search, int32 MaxResults = 100);

/** Reviewed combination of systems for one zone. A suggestion only: the caller shows it and the user decides. */
struct FCrsPreset
{
	const TCHAR* Region;
	const TCHAR* Name;
	const TCHAR* GeographicCode;
	const TCHAR* ProjectedCode;
	const TCHAR* VerticalCode;
	FGeoBox2 AreaDegrees; // X = longitude, Y = latitude; bounding box, so it also covers parts of neighbouring countries
	const TCHAR* Source;
	const TCHAR* CheckDate;
};

RAILWAYGEOIMPORT_API TConstArrayView<FCrsPreset> CrsPresets();
/** Preset for a position in degrees, or null. A position on a zone border belongs to the eastern zone. */
RAILWAYGEOIMPORT_API const FCrsPreset* SuggestCrs(double LatitudeDegrees, double LongitudeDegrees);

/** Fills a reference from an EPSG code. It is marked as assigned by the user. */
RAILWAYGEOIMPORT_API EGeoImportStatus MakeCrsReference(const FString& Code, FRailwayCrsReference& Out);

enum class EOriginProblem : uint8
{
	LatitudeInvalid, LongitudeInvalid, HeightInvalid,
	RegistryUnavailable,
	GeographicUnknown,
	GeographicUnsupported, // the route frame has no ellipsoid for this system, positions could not be shown
	VerticalUnknown,
	VerticalNotPhysical, // ellipsoidal
	VerticalUnsupported, // the kind of height is not known to the SDK yet
	ProjectedUnknown,
	ProjectedOtherDatum,
	OutsideGeographicArea, OutsideProjectedArea, OutsideVerticalArea
};

/** Nothing is corrected or replaced. ProjectedCode may be empty. */
RAILWAYGEOIMPORT_API TArray<EOriginProblem> ValidateOrigin(double LatitudeDegrees, double LongitudeDegrees, double HeightMeters,
	const FString& GeographicCode, const FString& VerticalCode, const FString& ProjectedCode);
}
