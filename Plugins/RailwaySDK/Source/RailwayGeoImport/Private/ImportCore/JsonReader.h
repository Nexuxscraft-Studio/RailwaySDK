#pragma once
// Strict RFC 8259 JSON reader with depth and size limits. Numbers are parsed
// locale-independently; duplicate object keys are reported by the caller.
#include "ImportCore/VectorTypes.h"
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Railway::Geo::Json
{
enum class EType : std::uint8_t { Null, Bool, Number, String, Array, Object };

struct FValue
{
    EType Type = EType::Null;
    bool Bool = false;
    double Number = 0;
    std::string String;                                   // also the raw number text
    std::vector<FValue> Items;                            // Array
    std::vector<std::pair<std::string, FValue>> Members;  // Object, file order
    std::uint32_t Line = 0;

    const FValue* Find(std::string_view Key) const;      // first member with Key
    std::size_t Count(std::string_view Key) const;
};

bool Parse(std::string_view Bytes, const FGeoVectorReadLimits& Limits, FValue& Out, FGeoVectorDataset& Report);
// Compact serialization used to store nested properties as attribute text.
std::string Serialize(const FValue& Value);
}
