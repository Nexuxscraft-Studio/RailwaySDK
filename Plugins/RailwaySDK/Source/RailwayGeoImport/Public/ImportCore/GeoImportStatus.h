#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace Railway::Geo
{
enum class EGeoImportStatus : std::uint8_t
{
    Ok, IoError, FormatError, CrsUnknown, VerticalCrsUnknown, TransformUnavailable,
    GridUnavailable, LicenseMissing, LimitExceeded
};
struct FGeoImportIssue
{
    enum class ESeverity : std::uint8_t { Info, Warning, Error };
    ESeverity Severity;
    EGeoImportStatus Code;
    std::string Message, Location;
};
struct FGeoImportReport
{
    EGeoImportStatus Status;
    std::vector<FGeoImportIssue> Issues;
};
}
