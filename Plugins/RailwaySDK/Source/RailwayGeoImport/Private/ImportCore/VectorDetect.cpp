#include "ImportCore/VectorReaders.h"
#include <cctype>
#include <string>

namespace Railway::Geo
{
namespace
{
std::string LowerExt(std::string_view E)
{
    std::string Out;
    for (char C : E) Out += static_cast<char>(std::tolower(static_cast<unsigned char>(C)));
    if (!Out.empty() && Out[0] != '.') Out.insert(Out.begin(), '.');
    return Out;
}
}

// GEO_DATA_IMPORT §2: magic bytes and root element decide; the extension only
// distinguishes text formats without a signature (CSV).
EVectorFormat DetectVectorFormat(std::string_view B, std::string_view Extension)
{
    if (B.size() >= 4 && B.substr(0, 4) == std::string_view("PK\x03\x04", 4)) return EVectorFormat::Kmz;
    std::size_t P = 0;
    if (B.size() >= 3 && static_cast<unsigned char>(B[0]) == 0xEF && static_cast<unsigned char>(B[1]) == 0xBB &&
        static_cast<unsigned char>(B[2]) == 0xBF)
        P = 3;
    while (P < B.size() && std::isspace(static_cast<unsigned char>(B[P]))) ++P;
    if (P < B.size() && B[P] == '{') return EVectorFormat::GeoJson;
    while (P < B.size() && B[P] == '<')
    {
        if (B.substr(P, 2) == "<?" || B.substr(P, 4) == "<!--")
        {
            const std::size_t End = B.find(B.substr(P, 2) == "<?" ? "?>" : "-->", P);
            if (End == std::string_view::npos) break;
            P = End + (B.substr(P, 2) == "<?" ? 2 : 3);
            while (P < B.size() && std::isspace(static_cast<unsigned char>(B[P]))) ++P;
            continue;
        }
        if (B.substr(P, 2) == "<!") break; // DOCTYPE: let the XML reader reject it by extension
        std::size_t E = P + 1;
        while (E < B.size() && (std::isalnum(static_cast<unsigned char>(B[E])) || B[E] == ':' || B[E] == '_' || B[E] == '-')) ++E;
        std::string Name(B.substr(P + 1, E - P - 1));
        const std::size_t Colon = Name.rfind(':');
        if (Colon != std::string::npos) Name = Name.substr(Colon + 1);
        if (Name == "kml") return EVectorFormat::Kml;
        if (Name == "gpx") return EVectorFormat::Gpx;
        return EVectorFormat::Unknown;
    }
    const std::string Ext = LowerExt(Extension);
    if (Ext == ".kml") return EVectorFormat::Kml;
    if (Ext == ".gpx") return EVectorFormat::Gpx;
    if (Ext == ".csv" || Ext == ".tsv" || Ext == ".txt") return EVectorFormat::Csv;
    return EVectorFormat::Unknown;
}

FGeoVectorDataset ReadVector(EVectorFormat Format, std::string_view Bytes, const FGeoVectorReadOptions& Options, const FInflateRaw& Inflate)
{
    switch (Format)
    {
        case EVectorFormat::Kml: return ReadKml(Bytes, Options);
        case EVectorFormat::Kmz: return ReadKmz(Bytes, Options, Inflate);
        case EVectorFormat::GeoJson: return ReadGeoJson(Bytes, Options);
        case EVectorFormat::Gpx: return ReadGpx(Bytes, Options);
        case EVectorFormat::Csv: return ReadCsv(Bytes, Options);
        default:
        {
            FGeoVectorDataset Data;
            Data.AddIssue(FGeoImportIssue::ESeverity::Error, EGeoImportStatus::Unsupported, "VEC-FORMAT",
                          "Unrecognized vector format (supported: KML, KMZ, GeoJSON, GPX, CSV).");
            return Data;
        }
    }
}
}
