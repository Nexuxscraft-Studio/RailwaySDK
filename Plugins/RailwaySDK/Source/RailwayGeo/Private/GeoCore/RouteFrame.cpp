#include "GeoCore/RouteFrame.h"
#include <numbers>

namespace Railway::Geo
{
namespace
{
constexpr double HalfPi = std::numbers::pi/2;
constexpr double MaxDelta = std::numbers::pi/18;
using PairResult = TGeoResult<FGeoVec2>;
using ScalarResult = TGeoResult<double>;

// Compute successive sin/cos and sinh/cosh harmonics by angle addition.
// Only six steps are needed, with bounded imaginary argument.
struct FHarmonics
{
    const double S1,C1,Sh1,Ch1;
    double S=0,C=1,Sh=0,Ch=1;
    FHarmonics(double Xi, double Eta)
        : S1(std::sin(2*Xi)), C1(std::cos(2*Xi)), Sh1(std::sinh(2*Eta)), Ch1(std::cosh(2*Eta)) {}
    void Advance()
    {
        const double NextS = S*C1+C*S1, NextSh = Sh*Ch1+Ch*Sh1;
        C = C*C1-S*S1;
        Ch = Ch*Ch1+Sh*Sh1;
        S = NextS;
        Sh = NextSh;
    }
};

double ConformalTau(double Tau, double E2)
{
    const double E = std::sqrt(E2);
    const double R = std::sqrt(1+Tau*Tau);
    const double X = E*Tau/R;
    double Sigma;
    if (E<0.09)
    {
        // For terrestrial ellipsoids |X|<0.09, |Y|<0.0082. Remainders after
        // x^13 in atanh and y^5 in sinh contribute < 3e-18 to Sigma.
        const double U = X*X;
        const double Y = E*X*(1+U*(1./3+U*(1./5+U*(1./7+U*(1./9+U*(1./11+U/13))))));
        Sigma = Y*(1+Y*Y*(1./6+Y*Y/120));
    }
    else
        Sigma = std::sinh(E*std::atanh(X));
    return Tau*std::sqrt(1+Sigma*Sigma) - Sigma*R;
}
}

// Karney (2011), sixth-order coefficients from Reference/geo_reference.py.
FTransverseMercator::FTransverseMercator(const FEllipsoid& E, double Lon, double K, double East, double North)
    : Shape(E), Central(Lon), Scale(K), East0(East), North0(North)
{
    const double n = E.ThirdFlattening(), n2 = n*n, n3 = n2*n, n4 = n3*n, n5 = n4*n, n6 = n5*n;
    Radius = E.A()/(1+n)*(1+n2/4+n4/64+n6/256);
    Alpha[0] = n / 2 - 2 * n2 / 3 + 5 * n3 / 16 + 41 * n4 / 180 - 127 * n5 / 288 + 7891 * n6 / 37800;
    Alpha[1] = 13 * n2 / 48 - 3 * n3 / 5 + 557 * n4 / 1440 + 281 * n5 / 630 - 1983433 * n6 / 1935360;
    Alpha[2] = 61 * n3 / 240 - 103 * n4 / 140 + 15061 * n5 / 26880 + 167603 * n6 / 181440;
    Alpha[3] = 49561 * n4 / 161280 - 179 * n5 / 168 + 6601661 * n6 / 7257600;
    Alpha[4] = 34729 * n5 / 80640 - 3418889 * n6 / 1995840;
    Alpha[5] = 212378941 * n6 / 319334400;
    Beta[0] = n / 2 - 2 * n2 / 3 + 37 * n3 / 96 - n4 / 360 - 81 * n5 / 512 + 96199 * n6 / 604800;
    Beta[1] = n2 / 48 + n3 / 15 - 437 * n4 / 1440 + 46 * n5 / 105 - 1118711 * n6 / 3870720;
    Beta[2] = 17 * n3 / 480 - 37 * n4 / 840 - 209 * n5 / 4480 + 5569 * n6 / 90720;
    Beta[3] = 4397 * n4 / 161280 - 11 * n5 / 504 - 830251 * n6 / 7257600;
    Beta[4] = 4583 * n5 / 161280 - 108847 * n6 / 3991680;
    Beta[5] = 20648693 * n6 / 638668800;
}

TGeoResult<FTransverseMercator> FTransverseMercator::Create(const FEllipsoid& E, double Lat, double Lon,
                                                           double K, double East, double North)
{
    using Result = TGeoResult<FTransverseMercator>;
    if (!(std::abs(Lat)<HalfPi && std::abs(Lon)<=std::numbers::pi && K>0 && std::isfinite(K)
        && std::isfinite(East) && std::isfinite(North)))
        return Result::Failure(EGeoStatus::InvalidInput);
    FTransverseMercator T(E,Lon,K,0,0);
    const auto Origin = T.Forward(Lat,Lon);
    if (!Origin.IsOk() || !(T.Radius*K>0))
        return Result::Failure(EGeoStatus::OutOfDomain);
    T.Meridian0 = Origin.Value().Y;
    T.East0 = East;
    T.North0 = North;
    return Result::Success(T);
}

PairResult FTransverseMercator::Project(double Lat, double Lon, FGridFactors* Out) const
{
    if (!(std::abs(Lat)<HalfPi && std::abs(Lon)<=std::numbers::pi))
        return PairResult::Failure(EGeoStatus::InvalidInput);
    const double Delta = std::remainder(Lon-Central,2*std::numbers::pi);
    if (std::abs(Delta)>MaxDelta+1e-15)
        return PairResult::Failure(EGeoStatus::OutOfDomain);
    const double Tau = std::tan(Lat), Tp = ConformalTau(Tau,Shape.E2());
    const double Den = std::hypot(Tp,std::cos(Delta));
    const double Xi = std::atan2(Tp,std::cos(Delta)), Eta = std::asinh(std::sin(Delta)/Den);
    double X = Eta, Y = Xi, P = 1, Q = 0;
    FHarmonics H(Xi,Eta);
    for (int I=0; I<6; ++I)
    {
        H.Advance();
        const double S = Alpha[I]*H.S, C = Alpha[I]*H.C;
        const double Sh = H.Sh, Ch = H.Ch;
        X += C*Sh;
        Y += S*Ch;
        const double J = 2*(I+1);
        P += J*C*Ch;
        Q += J*S*Sh;
    }
    if (Out)
    {
        Out->ConvergenceRad = std::atan(std::tan(Delta)*Tp/std::hypot(1.,Tp))+std::atan2(Q,P);
        Out->PointScale = Scale*(Radius/Shape.PrimeVerticalRadiusM(Lat))*std::sqrt(1+Tau*Tau)/Den*std::hypot(P,Q);
        if (!std::isfinite(Out->PointScale)) return PairResult::Failure(EGeoStatus::OutOfDomain);
    }
    X = East0+Scale*Radius*X;
    Y = North0+(Scale*Radius*Y-Meridian0);
    if (!std::isfinite(X) || !std::isfinite(Y)) return PairResult::Failure(EGeoStatus::OutOfDomain);
    return PairResult::Success({X,Y});
}

PairResult FTransverseMercator::Forward(double Lat, double Lon) const
{
    return Project(Lat,Lon,nullptr);
}

TGeoResult<FGridFactors> FTransverseMercator::Factors(double Lat, double Lon) const
{
    using Result = TGeoResult<FGridFactors>;
    FGridFactors F{};
    const auto XY = Project(Lat,Lon,&F);
    return XY.IsOk() ? Result::Success(F) : Result::Failure(XY.Status());
}

PairResult FTransverseMercator::Inverse(double East, double North) const
{
    if (!std::isfinite(East) || !std::isfinite(North)) return PairResult::Failure(EGeoStatus::InvalidInput);
    const double Xi = (North-North0+Meridian0)/(Scale*Radius), Eta = (East-East0)/(Scale*Radius);
    // Reject periodic aliases and bound hyperbolic functions before evaluating the inverse series.
    if (!(std::abs(Xi)<HalfPi && std::abs(Eta)<1)) return PairResult::Failure(EGeoStatus::OutOfDomain);
    double X = Eta, Y = Xi;
    FHarmonics H(Xi,Eta);
    for (int I=0; I<6; ++I)
    {
        H.Advance();
        X -= Beta[I]*H.C*H.Sh;
        Y -= Beta[I]*H.S*H.Ch;
    }
    const double Delta = std::atan2(std::sinh(X),std::cos(Y));
    if (std::abs(Delta)>MaxDelta+1e-15) return PairResult::Failure(EGeoStatus::OutOfDomain);
    const double Tp = std::sin(Y)/std::hypot(std::sinh(X),std::cos(Y));
    double Tau = Tp/(1-Shape.E2());
    const double D = 1-Shape.E2();
    for (int I=0; I<8; ++I)
    {
        const double T = ConformalTau(Tau,Shape.E2());
        const double Step = (Tp-T)/std::sqrt(1+T*T)*(1+D*Tau*Tau)/(D*std::sqrt(1+Tau*Tau));
        Tau += Step;
        if (std::abs(Step)<=1e-15*std::sqrt(1+Tau*Tau))
            return PairResult::Success({std::atan(Tau),std::remainder(Central+Delta,2*std::numbers::pi)});
    }
    return PairResult::Failure(EGeoStatus::OutOfDomain);
}

ScalarResult ComputeGroundScaleFactor(const FEllipsoid& E, double Lat, double H)
{
    if (!(std::abs(Lat)<HalfPi && std::isfinite(H))) return ScalarResult::Failure(EGeoStatus::InvalidInput);
    const double K = 1+H/E.GaussianRadiusM(Lat);
    return K>0.999 && K<1.001 ? ScalarResult::Success(K) : ScalarResult::Failure(EGeoStatus::OutOfDomain);
}

TGeoResult<FRouteFrame> FRouteFrame::Create(const FRouteFrameSpec& S)
{
    using Result = TGeoResult<FRouteFrame>;
    FRouteFrame Frame(S);
    if (!S.bHasGeographicReference) return Result::Success(Frame);
    const double K = S.ProjectionScaleFactor;
    if (!(K>0.999 && K<1.001 && std::isfinite(S.HeadingRad) && std::isfinite(S.OriginHeightM)))
        return Result::Failure(EGeoStatus::InvalidInput);
    const auto T = FTransverseMercator::Create(S.Ellipsoid,S.OriginLatRad,S.OriginLonRad,K,0,0);
    if (!T.IsOk()) return Result::Failure(T.Status());
    Frame.Projection = T.Value();
    return Result::Success(Frame);
}

TGeoResult<FGeoVec3> FRouteFrame::FromGeographic(const FGeoPoint& G) const
{
    using Result = TGeoResult<FGeoVec3>;
    if (!Projection) return Result::Failure(EGeoStatus::NoGeographicReference);
    const auto EN = Projection->Forward(G.LatRad,G.LonRad);
    if (!EN.IsOk()) return Result::Failure(EN.Status());
    const auto [E,N] = EN.Value();
    const double S = std::sin(Spec.HeadingRad), C = std::cos(Spec.HeadingRad);
    const double Z = G.HeightM-Spec.OriginHeightM;
    if (!std::isfinite(Z)) return Result::Failure(EGeoStatus::InvalidInput);
    return Result::Success({S*E+C*N,C*E-S*N,Z});
}

TGeoResult<FGeoPoint> FRouteFrame::ToGeographic(const FGeoVec3& V) const
{
    using Result = TGeoResult<FGeoPoint>;
    if (!Projection) return Result::Failure(EGeoStatus::NoGeographicReference);
    const double S = std::sin(Spec.HeadingRad), C = std::cos(Spec.HeadingRad);
    const double H = V.Z+Spec.OriginHeightM;
    if (!std::isfinite(H)) return Result::Failure(EGeoStatus::InvalidInput);
    const auto G = Projection->Inverse(S*V.X+C*V.Y,C*V.X-S*V.Y);
    if (!G.IsOk()) return Result::Failure(G.Status());
    return Result::Success({G.Value().X,G.Value().Y,H});
}

TGeoResult<FGridFactors> FRouteFrame::Distortion(const FGeoVec3& V) const
{
    const auto G = ToGeographic(V);
    if (!G.IsOk()) return TGeoResult<FGridFactors>::Failure(G.Status());
    return Projection->Factors(G.Value().LatRad,G.Value().LonRad);
}

ScalarResult FRouteFrame::TrueAzimuth(const FGeoVec3& V, double Angle) const
{
    const auto F = Distortion(V);
    if (!F.IsOk()) return ScalarResult::Failure(F.Status());
    const double Azimuth = Spec.HeadingRad+Angle+F.Value().ConvergenceRad;
    if (!std::isfinite(Azimuth)) return ScalarResult::Failure(EGeoStatus::InvalidInput);
    return ScalarResult::Success(Azimuth);
}
}
