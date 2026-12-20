#pragma once
#include "GeoCore/GeoCoreApi.h"
#include <cmath>
#include <cstdint>
#include <optional>
#include <utility>

namespace Railway::Geo
{
enum class EGeoStatus : std::uint8_t
{
    Ok, InvalidInput, OutOfDomain, NoGeographicReference, NoData,
    OutsideCoverage, NotResident, Cancelled, NotImplemented
};

template<class T> class [[nodiscard]] TGeoResult
{
public:
    static TGeoResult Success(T Item) { return TGeoResult(std::move(Item), EGeoStatus::Ok); }
    static TGeoResult Failure(EGeoStatus Reason)
    {
        return TGeoResult(std::nullopt, Reason == EGeoStatus::Ok ? EGeoStatus::InvalidInput : Reason);
    }
    bool IsOk() const { return Storage.has_value(); }
    EGeoStatus Status() const { return Code; }
    const T& Value() const { return *Storage; } // Requires IsOk().
private:
    TGeoResult(std::optional<T> Item, EGeoStatus Reason) : Storage(std::move(Item)), Code(Reason) {}
    std::optional<T> Storage;
    EGeoStatus Code;
};

struct FGeoVec2 { double X, Y; };
struct FGeoVec3 { double X, Y, Z; };
struct FGeoPoint { double LatRad, LonRad, HeightM; };
struct FProjectedPoint { double EastingM, NorthingM, HeightM; };
struct FGeoBox2
{
    FGeoVec2 Min, Max;
    bool IsValid() const
    {
        return std::isfinite(Min.X) && std::isfinite(Min.Y) && std::isfinite(Max.X)
            && std::isfinite(Max.Y) && Min.X <= Max.X && Min.Y <= Max.Y;
    }
};
}
