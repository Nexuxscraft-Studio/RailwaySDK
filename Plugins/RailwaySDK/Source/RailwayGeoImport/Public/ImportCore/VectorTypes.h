#pragma once
// Engine-free, format-independent vector payload (GEO_DATA_IMPORT §5.2).
// Coordinates stay in the source CRS: X/Y are the normalized horizontal axes
// (longitude/latitude in degrees for geographic CRS, easting/northing in CRS
// units for projected CRS). A missing height is distinct from a height of 0.
#include "ImportCore/GeoImportStatus.h"
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace Railway::Geo
{
enum class EVectorFormat : std::uint8_t { Unknown, Kml, Kmz, GeoJson, Gpx, Csv };
const char* VectorFormatName(EVectorFormat Format);

enum class EVectorGeometryKind : std::uint8_t
{
    Point, MultiPoint, LineString, MultiLineString, Polygon, MultiPolygon, GeometryCollection
};
const char* VectorGeometryKindName(EVectorGeometryKind Kind);

enum class EVectorPartType : std::uint8_t { Point, LineString, Polygon };

// How the third coordinate of a feature must be read. Only the importer that
// knows the format convention assigns it; transformation never guesses.
enum class EVectorHeightMode : std::uint8_t
{
    None,                 // no heights in the source
    Ignored,              // heights present but not meaningful (KML clampTo*/relativeTo*)
    EllipsoidalWgs84,     // GeoJSON RFC 7946 §4 third position element
    Egm96,                // KML altitudeMode absolute: EPSG:5773 (OGC KML 2.2)
    LocalUnspecified,     // GPX <ele>: metres, datum not stated
    AssignedVerticalCrs   // CSV: vertical CRS assigned explicitly by the user
};
const char* VectorHeightModeName(EVectorHeightMode Mode);

struct FGeoVectorCoord
{
    double X = 0, Y = 0;
    std::optional<double> Z{};
};

struct FGeoVectorRing
{
    std::vector<FGeoVectorCoord> Coords;
    std::vector<std::string> Times{}; // empty or one ISO 8601 text per coordinate
};

struct FGeoVectorPart
{
    EVectorPartType Type = EVectorPartType::Point;
    std::vector<FGeoVectorRing> Rings; // Point/LineString: one ring; Polygon: outer then holes
};

struct FGeoVectorFeature
{
    std::string Id;               // unique within one dataset after reading
    std::string SourceId{};       // identifier as written in the file, may be empty or duplicated
    std::string Name, Description, Path;
    EVectorGeometryKind Kind = EVectorGeometryKind::Point;
    EVectorHeightMode HeightMode = EVectorHeightMode::None;
    std::vector<FGeoVectorPart> Parts;
    std::vector<std::pair<std::string, std::string>> Attributes; // file order, keys may repeat
    std::string Location{};       // line/element locator for diagnostics
};

struct FGeoVectorBounds
{
    double MinX = 0, MinY = 0, MaxX = 0, MaxY = 0;
    bool bValid = false;
    void Add(double X, double Y);
};

// What the file itself states about its CRS. Formats with a fixed CRS
// (KML, GPX, GeoJSON per RFC 7946) set bFixedByFormat; CSV states nothing.
struct FGeoVectorSourceCrs
{
    std::string Authority, Code;  // e.g. "EPSG", "4326"; empty when unknown
    bool bFixedByFormat = false;
    bool bGeographic = false;     // X = longitude, Y = latitude in degrees
    std::string Evidence;         // human-readable origin of the statement
};

struct FGeoVectorDataset
{
    EVectorFormat Format = EVectorFormat::Unknown;
    FGeoVectorSourceCrs Crs;
    std::vector<FGeoVectorFeature> Features;
    std::vector<std::pair<std::string, std::string>> Metadata; // document/GPX metadata
    std::vector<std::string> EmbeddedResources;                 // KMZ entries not imported
    FGeoVectorBounds SourceBounds;
    FGeoImportReport Report{EGeoImportStatus::Ok, {}};

    bool HasErrors() const;
    void AddIssue(FGeoImportIssue::ESeverity Severity, EGeoImportStatus Code, std::string Rule,
                  std::string Message, std::string Location = {});
};

struct FGeoVectorReadLimits
{
    std::uint64_t MaxFileBytes = 256ull << 20;          // text formats are read into memory
    std::uint32_t MaxXmlDepth = 64;                     // PERFORMANCE_STRATEGY §3
    std::uint64_t MaxXmlElements = 10'000'000;
    std::uint32_t MaxJsonDepth = 64;
    std::uint64_t MaxStringBytes = 16ull << 20;
    std::uint64_t MaxCoordinates = 20'000'000;
    std::uint64_t MaxFeatures = 1'000'000;
    std::uint64_t MaxKmzUncompressedBytes = 2ull << 30; // 2 GB
    double MaxKmzRatio = 100.0;                         // per entry and in total
    std::uint32_t MaxKmzEntries = 10'000;
    std::uint64_t MaxPolygonCheckVertices = 20'000;     // self-intersection test budget per ring
};

struct FCsvOptions
{
    char Delimiter = ',';
    char DecimalSeparator = '.';
    bool bHasHeader = true;
    std::string XColumn, YColumn;          // header names or "#<1-based index>"
    std::string ZColumn, IdColumn, NameColumn;
    bool bLinesById = false;               // rows sharing IdColumn form one LineString in row order
    bool bGeographic = false;              // X/Y are longitude/latitude degrees (validated ranges)
    bool bHasHeight = false;               // ZColumn is read; requires an assigned vertical CRS
};

struct FGeoVectorReadOptions
{
    FGeoVectorReadLimits Limits;
    FCsvOptions Csv;
    // Invalid features (geometry validation) or CSV rows are dropped and reported
    // as Warnings instead of failing the import. Syntax errors always fail.
    bool bSkipInvalidFeatures = false;
    std::string PathFilter;                // keep features whose Path starts with this prefix
    bool bGeoJsonLegacyCrsConfirmed = false; // accept a legacy GeoJSON 'crs' EPSG member
};
}
