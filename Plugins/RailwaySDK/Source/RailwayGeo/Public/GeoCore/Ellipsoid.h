#pragma once
#include "GeoCore/GeoTypes.h"

namespace Railway::Geo
{
class FEllipsoid
{
public:
    static FEllipsoid Grs80() { return {6378137., 298.257222101}; }
    static FEllipsoid Wgs84() { return {6378137., 298.257223563}; }
    static TGeoResult<FEllipsoid> Create(double AxisM, double InvF)
    {
        using Result = TGeoResult<FEllipsoid>;
        if (!std::isfinite(AxisM) || AxisM <= 0 || !std::isfinite(InvF) || InvF <= 1)
            return Result::Failure(EGeoStatus::InvalidInput);
        FEllipsoid Shape(AxisM, InvF);
        return Shape.E2() < 1 ? Result::Success(Shape) : Result::Failure(EGeoStatus::InvalidInput);
    }
    double A() const { return Axis; }
    double E2() const { return F * (2 - F); }
    double ThirdFlattening() const { return F / (2 - F); }
    // Radius queries require a finite geodetic latitude in [-pi/2, pi/2].
    double PrimeVerticalRadiusM(double LatRad) const
    {
        const double S = std::sin(LatRad);
        return Axis / std::sqrt(1 - E2()*S*S);
    }
    double MeridianRadiusM(double LatRad) const
    {
        const double S = std::sin(LatRad);
        return PrimeVerticalRadiusM(LatRad)*(1-E2())/(1-E2()*S*S);
    }
    double GaussianRadiusM(double LatRad) const
    {
        return std::sqrt(PrimeVerticalRadiusM(LatRad)*MeridianRadiusM(LatRad));
    }
private:
    FEllipsoid(double AxisM, double InvF) : Axis(AxisM), F(1/InvF) {}
    double Axis, F;
};
}
