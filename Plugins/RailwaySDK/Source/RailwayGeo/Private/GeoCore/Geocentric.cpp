#include "GeoCore/Geocentric.h"
#include <numbers>

namespace Railway::Geo
{
namespace
{
using Cartesian = TGeoResult<FGeoVec3>;
bool FiniteVector(const FGeoVec3& V)
{
    return std::isfinite(V.X) && std::isfinite(V.Y) && std::isfinite(V.Z);
}
Cartesian CheckedVector(FGeoVec3 V)
{
    return FiniteVector(V) ? Cartesian::Success(V) : Cartesian::Failure(EGeoStatus::OutOfDomain);
}
}

Cartesian GeodeticToEcef(const FEllipsoid& E, const FGeoPoint& P)
{
    if (!std::isfinite(P.LatRad) || std::abs(P.LatRad) > std::numbers::pi/2 ||
        !std::isfinite(P.LonRad) || !std::isfinite(P.HeightM))
        return Cartesian::Failure(EGeoStatus::InvalidInput);
    const double N = E.PrimeVerticalRadiusM(P.LatRad);
    const double R = (N + P.HeightM)*std::cos(P.LatRad);
    return CheckedVector({R*std::cos(P.LonRad), R*std::sin(P.LonRad),
        (N*(1-E.E2()) + P.HeightM)*std::sin(P.LatRad)});
}

TGeoResult<FGeoPoint> EcefToGeodetic(const FEllipsoid& E, const FGeoVec3& P)
{
    using Result = TGeoResult<FGeoPoint>;
    if (!FiniteVector(P)) return Result::Failure(EGeoStatus::InvalidInput);

    // Vermeille (2004), positive-r branch outside the central exclusion region.
    const double A2 = E.A()*E.A(), E2 = E.E2(), E4 = E2*E2;
    const double X = (P.X*P.X + P.Y*P.Y)/A2;
    const double Y = (1-E2)/A2*P.Z*P.Z;
    const double R = (X+Y-E4)/6;
    if (!(R > 0)) return Result::Failure(EGeoStatus::OutOfDomain);
    const double S = E4*X*Y/(4*R*R*R);
    const double T = std::cbrt(1+S+std::sqrt(S*(2+S)));
    const double U = R*(1+T+1/T);
    const double V = std::sqrt(U*U+E4*Y);
    const double W = E2*(U+V-Y)/(2*V);
    const double K = std::sqrt(U+V+W*W)-W;
    const double D = K*std::hypot(P.X,P.Y)/(K+E2);
    const double Length = std::hypot(D,P.Z);
    const double H = (K+E2-1)/K*Length;
    if (!std::isfinite(H)) return Result::Failure(EGeoStatus::OutOfDomain);
    return Result::Success({2*std::atan2(P.Z,D+Length), std::atan2(P.Y,P.X), H});
}

Cartesian EcefToEnu(const FEllipsoid& E, const FGeoPoint& O, const FGeoVec3& P)
{
    const auto Base = GeodeticToEcef(E,O);
    if (!Base.IsOk()) return Base;
    if (!FiniteVector(P)) return Cartesian::Failure(EGeoStatus::InvalidInput);
    const double X = P.X-Base.Value().X, Y = P.Y-Base.Value().Y, Z = P.Z-Base.Value().Z;
    const double C = std::cos(O.LatRad), S = std::sin(O.LatRad);
    const double A = std::cos(O.LonRad), B = std::sin(O.LonRad);
    const double Horizontal = A*X+B*Y;
    return CheckedVector({A*Y-B*X, C*Z-S*Horizontal, S*Z+C*Horizontal});
}

Cartesian EnuToEcef(const FEllipsoid& E, const FGeoPoint& O, const FGeoVec3& P)
{
    const auto Base = GeodeticToEcef(E,O);
    if (!Base.IsOk()) return Base;
    if (!FiniteVector(P)) return Cartesian::Failure(EGeoStatus::InvalidInput);
    const double C = std::cos(O.LatRad), S = std::sin(O.LatRad);
    const double A = std::cos(O.LonRad), B = std::sin(O.LonRad);
    const double Horizontal = C*P.Z-S*P.Y;
    return CheckedVector({Base.Value().X+(A*Horizontal-B*P.X),
        Base.Value().Y+(B*Horizontal+A*P.X), Base.Value().Z+(C*P.Y+S*P.Z)});
}
}
