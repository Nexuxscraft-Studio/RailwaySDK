#pragma once
#include <cstdint>

namespace Railway::Geo
{
struct FTerrainTileKey
{
    std::int32_t Level, Ix, Iy;
    friend bool operator==(const FTerrainTileKey&, const FTerrainTileKey&) = default;
    std::uint64_t StableHash() const
    {
        std::uint64_t Hash = 14695981039346656037ULL;
        const std::int32_t Values[] = {Level, Ix, Iy};
        for (auto Value : Values)
            for (int Shift = 0; Shift < 32; Shift += 8)
                Hash = (Hash ^ ((static_cast<std::uint32_t>(Value) >> Shift) & 255U))*1099511628211ULL;
        return Hash;
    }
};
}
