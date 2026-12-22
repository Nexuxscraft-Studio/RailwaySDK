#pragma once
#include "GeoCore/RasterView.h"
#include "GeoCore/CrsDescriptor.h"
#include <functional>
#include <vector>

namespace Railway::Geo
{
struct RAILWAYGEO_API FRasterGrid
{
    int Width{}, Height{};
    FGeoVec2 Origin{}, Column{}, Row{};
    ESampleConvention Convention{ESampleConvention::PixelIsPoint};
    std::vector<double> Values;
    std::vector<std::uint8_t> Valid;
    std::string HorizontalCrs, VerticalCrs, Source, Hash, Licence, Provenance;
    EHeightKind HeightKind{EHeightKind::None};
    std::optional<double> NoData;

    bool IsValid() const;
    FGeoVec2 Position(double I, double J) const;
    FGeoVec2 Index(FGeoVec2 P) const;
    FGeoBox2 Bounds() const;
    std::optional<std::pair<double,double>> Range() const;
    TGeoResult<double> Sample(double X, double Y, bool Bilinear=true) const;
};

// Non-owning. Keep source buffers immutable throughout resampling.
class RAILWAYGEO_API FRasterMosaic
{
    std::span<const FRasterGrid> Tiles;
public:
    // One diagnostic per aligned file pair, independent of target sampling.
    EGeoStatus CheckOverlaps(const std::function<void(const FRasterGrid&,const FRasterGrid&,double)>& Warn,
                             const std::function<bool()>& Cancel={}) const;
    TGeoResult<double> Filter(FGeoVec2 Centre, const FGeoVec2 (&Corners)[4]) const;
    explicit FRasterMosaic(std::span<const FRasterGrid> Grids) : Tiles(Grids) {}
    TGeoResult<double> Sample(double X, double Y, bool Bilinear=true) const;
};

RAILWAYGEO_API EGeoStatus ResampleRoute(FRasterGrid& Target, const FRasterMosaic& Mosaic,
    const std::function<TGeoResult<FGeoVec2>(FGeoVec2)>& ToSource,
    const std::function<TGeoResult<double>(FGeoVec2,double)>& ToRouteHeight,
    const std::function<bool(FGeoVec2)>& Include={},
    const std::function<bool(int)>& Cancel={});

struct FHeightSample { double ZM, AccuracyM; std::uint8_t Level, Flags; };
class IHeightField
{
public:
    virtual ~IHeightField() = default;
    virtual TGeoResult<FHeightSample> HeightAt(double XM, double YM) const = 0;
    virtual bool Covers(const FGeoBox2& RouteBox, std::int32_t MinLevel) const = 0;
    virtual std::uint64_t SnapshotId() const = 0;
};

class RAILWAYGEO_API FRouteHeightField final : public IHeightField
{
    const FRasterGrid Data;
    const std::uint64_t Id;
    const bool Ready=Data.IsValid();
    const FGeoVec2 First=Data.Position(0,0);
public:
    FRouteHeightField(FRasterGrid Grid, std::uint64_t Snapshot) : Data(std::move(Grid)), Id(Snapshot) {}
    TGeoResult<FHeightSample> HeightAt(double XM, double YM) const override;
    bool Covers(const FGeoBox2& RouteBox, std::int32_t MinLevel) const override;
    std::uint64_t SnapshotId() const override { return Id; }
};
}
