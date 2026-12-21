#pragma once
// Internal helpers shared by the vector readers.
#include "ImportCore/VectorTypes.h"
#include <charconv>
#include <string_view>

namespace Railway::Geo::Detail
{
// Strict locale-independent decimal parsing of the whole token. Rejects
// leading '+', hexadecimal floats, "nan"/"inf" spellings and trailing text.
inline bool ParseNumber(std::string_view Text, double& Out)
{
    if (Text.empty() || Text.size() > 64) return false;
    for (char C : Text)
        if (!((C >= '0' && C <= '9') || C == '-' || C == '.' || C == 'e' || C == 'E' || C == '+')) return false;
    if (Text[0] == '+') return false;
    const auto R = std::from_chars(Text.data(), Text.data() + Text.size(), Out, std::chars_format::general);
    return R.ec == std::errc() && R.ptr == Text.data() + Text.size();
}

inline EVectorGeometryKind KindOf(const std::vector<FGeoVectorPart>& Parts)
{
    if (Parts.empty()) return EVectorGeometryKind::GeometryCollection;
    const EVectorPartType First = Parts[0].Type;
    for (const auto& P : Parts)
        if (P.Type != First) return EVectorGeometryKind::GeometryCollection;
    const bool Multi = Parts.size() > 1;
    switch (First)
    {
        case EVectorPartType::Point: return Multi ? EVectorGeometryKind::MultiPoint : EVectorGeometryKind::Point;
        case EVectorPartType::LineString: return Multi ? EVectorGeometryKind::MultiLineString : EVectorGeometryKind::LineString;
        default: return Multi ? EVectorGeometryKind::MultiPolygon : EVectorGeometryKind::Polygon;
    }
}

inline bool AnyHeight(const FGeoVectorFeature& F)
{
    for (const auto& P : F.Parts)
        for (const auto& R : P.Rings)
            for (const auto& C : R.Coords)
                if (C.Z) return true;
    return false;
}

inline std::string LineLocation(std::uint32_t Line) { return "line " + std::to_string(Line); }

// Accepts the ISO 8601 shapes YYYY-MM-DD and YYYY-MM-DDThh:mm:ss[.f] with Z, +hh:mm or -hh:mm.
inline bool LooksLikeIsoTime(std::string_view T)
{
    auto Digit = [&](std::size_t I) { return I < T.size() && T[I] >= '0' && T[I] <= '9'; };
    if (T.size() < 10) return false;
    for (std::size_t I : {0u, 1u, 2u, 3u, 5u, 6u, 8u, 9u}) if (!Digit(I)) return false;
    if (T[4] != '-' || T[7] != '-') return false;
    if (T.size() == 10) return true;
    if (T[10] != 'T' || T.size() < 19 || T[13] != ':' || T[16] != ':') return false;
    for (std::size_t I : {11u, 12u, 14u, 15u, 17u, 18u}) if (!Digit(I)) return false;
    std::size_t P = 19;
    if (P < T.size() && T[P] == '.') { ++P; if (!Digit(P)) return false; while (Digit(P)) ++P; }
    if (P == T.size()) return true;
    if (T[P] == 'Z') return P + 1 == T.size();
    if ((T[P] == '+' || T[P] == '-') && P + 6 == T.size() && Digit(P + 1) && Digit(P + 2) && T[P + 3] == ':' && Digit(P + 4) && Digit(P + 5))
        return true;
    return false;
}
}
