#pragma once
#include "GeoCore/GeoTypes.h"
#include <algorithm>
#include <span>
#include <type_traits>

namespace Railway::Geo
{
enum class ESampleConvention : std::uint8_t { PixelIsArea, PixelIsPoint };
struct FRasterGridSpec
{
    double OriginEastingM, OriginNorthingM, CellXM, CellYM;
    std::int32_t Width, Height;
    ESampleConvention Convention;
};

// North-up, positive cell sizes. Caller owns the contiguous row-major buffer.
class FRasterView
{
    using Sample = TGeoResult<double>;
    FRasterGridSpec Grid;
    const void* Data;
    double (*Read)(const void*, std::size_t);
    std::optional<double> Missing;
    double Offset() const { return Grid.Convention == ESampleConvention::PixelIsArea ? 0.5 : 0; }
    FRasterView() = default;
public:
    template<class T> requires (std::is_same_v<T,float> || std::is_same_v<T,std::int16_t> || std::is_same_v<T,std::uint16_t>)
    static TGeoResult<FRasterView> Create(const FRasterGridSpec& G, std::span<const T> Values,
                                         std::optional<double> NoData)
    {
        using Result = TGeoResult<FRasterView>;
        if (G.Width < 2 || G.Height < 2 || std::uint64_t(G.Width)*G.Height != Values.size()
            || !std::isfinite(G.OriginEastingM) || !std::isfinite(G.OriginNorthingM)
            || !std::isfinite(G.CellXM) || !std::isfinite(G.CellYM) || G.CellXM <= 0 || G.CellYM <= 0
            || (G.Convention != ESampleConvention::PixelIsArea && G.Convention != ESampleConvention::PixelIsPoint))
            return Result::Failure(EGeoStatus::InvalidInput);
        FRasterView V;
        V.Grid = G;
        V.Data = Values.data();
        V.Read = [](const void* Buffer, std::size_t Index) { return double(static_cast<const T*>(Buffer)[Index]); };
        V.Missing = NoData;
        const auto Last = V.SamplePosition(G.Width-1,G.Height-1).Value();
        if (!std::isfinite(Last.X) || !std::isfinite(Last.Y))
            return Result::Failure(EGeoStatus::OutOfDomain);
        return Result::Success(V);
    }
    TGeoResult<FGeoVec2> SamplePosition(std::int32_t I, std::int32_t J) const
    {
        using Result = TGeoResult<FGeoVec2>;
        if (I < 0 || J < 0 || I >= Grid.Width || J >= Grid.Height)
            return Result::Failure(EGeoStatus::OutsideCoverage);
        return Result::Success({Grid.OriginEastingM+(I+Offset())*Grid.CellXM,
                                Grid.OriginNorthingM-(J+Offset())*Grid.CellYM});
    }
    Sample SampleBilinear(double EastingM, double NorthingM) const
    {
        if (!std::isfinite(EastingM) || !std::isfinite(NorthingM))
            return Sample::Failure(EGeoStatus::InvalidInput);
        const auto First = SamplePosition(0,0).Value();
        const auto Last = SamplePosition(Grid.Width-1,Grid.Height-1).Value();
        if (EastingM < First.X || EastingM > Last.X || NorthingM > First.Y || NorthingM < Last.Y)
            return Sample::Failure(EGeoStatus::OutsideCoverage);
        const double X = std::clamp((EastingM-Grid.OriginEastingM)/Grid.CellXM-Offset(),0.,Grid.Width-1.);
        const double Y = std::clamp((Grid.OriginNorthingM-NorthingM)/Grid.CellYM-Offset(),0.,Grid.Height-1.);
        const int I = std::min(int(X),Grid.Width-2), J = std::min(int(Y),Grid.Height-2);
        double Z[4];
        for (int K=0; K<4; ++K)
        {
            Z[K] = Read(Data, std::size_t(J+K/2)*Grid.Width+I+K%2);
            if (!std::isfinite(Z[K]) || Z[K] == Missing) return Sample::Failure(EGeoStatus::NoData);
        }
        return Sample::Success(std::lerp(std::lerp(Z[0],Z[1],X-I), std::lerp(Z[2],Z[3],X-I), Y-J));
    }
};
}
