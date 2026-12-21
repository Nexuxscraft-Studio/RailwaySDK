#include "ImportCore/VectorTypes.h"

namespace Railway::Geo
{
const char* VectorFormatName(EVectorFormat Format)
{
    switch (Format)
    {
        case EVectorFormat::Kml: return "KML";
        case EVectorFormat::Kmz: return "KMZ";
        case EVectorFormat::GeoJson: return "GeoJSON";
        case EVectorFormat::Gpx: return "GPX";
        case EVectorFormat::Csv: return "CSV";
        default: return "Unknown";
    }
}

const char* VectorGeometryKindName(EVectorGeometryKind Kind)
{
    switch (Kind)
    {
        case EVectorGeometryKind::Point: return "Point";
        case EVectorGeometryKind::MultiPoint: return "MultiPoint";
        case EVectorGeometryKind::LineString: return "LineString";
        case EVectorGeometryKind::MultiLineString: return "MultiLineString";
        case EVectorGeometryKind::Polygon: return "Polygon";
        case EVectorGeometryKind::MultiPolygon: return "MultiPolygon";
        default: return "GeometryCollection";
    }
}

const char* VectorHeightModeName(EVectorHeightMode Mode)
{
    switch (Mode)
    {
        case EVectorHeightMode::Ignored: return "Ignored";
        case EVectorHeightMode::EllipsoidalWgs84: return "EllipsoidalWgs84";
        case EVectorHeightMode::Egm96: return "Egm96";
        case EVectorHeightMode::LocalUnspecified: return "LocalUnspecified";
        case EVectorHeightMode::AssignedVerticalCrs: return "AssignedVerticalCrs";
        default: return "None";
    }
}

void FGeoVectorBounds::Add(double X, double Y)
{
    if (!bValid)
    {
        MinX = MaxX = X;
        MinY = MaxY = Y;
        bValid = true;
        return;
    }
    MinX = X < MinX ? X : MinX;
    MaxX = X > MaxX ? X : MaxX;
    MinY = Y < MinY ? Y : MinY;
    MaxY = Y > MaxY ? Y : MaxY;
}

bool FGeoVectorDataset::HasErrors() const
{
    for (const auto& I : Report.Issues)
        if (I.Severity == FGeoImportIssue::ESeverity::Error) return true;
    return false;
}

void FGeoVectorDataset::AddIssue(FGeoImportIssue::ESeverity Severity, EGeoImportStatus Code, std::string Rule,
                              std::string Message, std::string Location)
{
    if (Severity == FGeoImportIssue::ESeverity::Error && Report.Status == EGeoImportStatus::Ok)
        Report.Status = Code == EGeoImportStatus::Ok ? EGeoImportStatus::FormatError : Code;
    Report.Issues.push_back({Severity, Code, std::move(Message), std::move(Location), std::move(Rule)});
}
}
