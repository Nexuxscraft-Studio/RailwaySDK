#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace Railway::Geo
{
// Values are appended only; persisted diagnostics store the numeric value.
enum class EGeoImportStatus : std::uint8_t
{
    Ok, IoError, FormatError, CrsUnknown, VerticalCrsUnknown, TransformUnavailable,
    GridUnavailable, LicenseMissing, LimitExceeded,
    Unsupported,     // valid input variant that this importer does not read
    SecurityRejected // unsafe container or document construct (DTD, traversal, ratio)
};
struct FGeoImportIssue
{
    enum class ESeverity : std::uint8_t { Info, Warning, Error };
    ESeverity Severity;
    EGeoImportStatus Code;
    std::string Message, Location;
    std::string Rule{}; // stable identifier such as "KML-NETWORKLINK"; empty for legacy issues
};
struct FGeoImportReport
{
    EGeoImportStatus Status;
    std::vector<FGeoImportIssue> Issues;
};
}
