#include "RenderGeometry/RailProfile.h"
#include <algorithm>
#include <cmath>
#include <numeric>

namespace Railway::Rendering
{
namespace Profile
{
using V = FSectionVertex;
using Path = std::vector<V>;
using Code = ERenderIssueCode;
using Index = std::uint16_t;

ERenderStatus Fail(FRenderReport &R, Code C, const std::string &Field)
{
    R.Issues.push_back({ERenderIssueSeverity::Error, C, 0, 0, 0, Field});
    return ERenderStatus::ProfileInvalid;
}

V Delta(V A, V B)
{
    return {A.W - B.W, A.Z - B.Z};
}
double Dot(V A, V B)
{
    return A.W * B.W + A.Z * B.Z;
}
double Cross2(V A, V B)
{
    return A.W * B.Z - A.Z * B.W;
}
double Turn(V A, V B, V C)
{
    return Cross2(Delta(B, A), Delta(C, A));
}
double Length(V A)
{
    return std::hypot(A.W, A.Z);
}
V Unit(V D)
{
    const double L = Length(D);
    return {D.W / L, D.Z / L};
}
double Distance(V P, V A, V B)
{
    const V D = Delta(B, A), Q = Delta(P, A);
    const double T = std::clamp(Dot(Q, D) / Dot(D, D), 0., 1.);
    return Length({Q.W - T * D.W, Q.Z - T * D.Z});
}

bool Intersects(V A, V B, V C, V D)
{
    const double X = Turn(A, B, C), Y = Turn(A, B, D), Z = Turn(C, D, A), W = Turn(C, D, B);
    auto Between = [](V P, V L, V R) { return Dot(Delta(P, L), Delta(P, R)) <= 0; };
    return (X == 0 && Between(C, A, B)) || (Y == 0 && Between(D, A, B)) || (Z == 0 && Between(A, C, D)) ||
           (W == 0 && Between(B, C, D)) || (X * Y < 0 && Z * W < 0);
}

// A directed Hausdorff bound holds iff each source segment is covered by
// target edge capsules. Intersect each capsule as two discs and a rectangle.
bool Covered(const Path &Source, const Path &Target, double Radius)
{
    for (size_t I = 0; I < Source.size(); ++I)
    {
        const V A = Source[I], D = Delta(Source[(I + 1) % Source.size()], A);
        std::vector<std::pair<double, double>> Ranges;
        for (size_t J = 0; J < Target.size(); ++J)
        {
            const V B = Target[J], E = Delta(Target[(J + 1) % Target.size()], B), Q = Delta(A, B);
            const double T = -Dot(Q, D) / Dot(D, D);
            const double Gap = Radius * Radius - std::pow(Cross2(Q, D), 2) / Dot(D, D);
            if (Gap >= 0)
            {
                const double H = std::sqrt(Gap / Dot(D, D));
                Ranges.emplace_back(T - H, T + H);
            }
            double L = 0, R = 1;
            auto Clip = [&](double X, double S, double Low, double High) {
                if (S == 0)
                    return X >= Low && X <= High;
                const double U = (Low - X) / S, W = (High - X) / S;
                L = std::max(L, std::min(U, W));
                R = std::min(R, std::max(U, W));
                return L <= R;
            };
            const double Margin = Radius * Length(E);
            if (Clip(Dot(Q, E), Dot(D, E), 0, Dot(E, E)) && Clip(Cross2(Q, E), Cross2(D, E), -Margin, Margin))
                Ranges.emplace_back(L, R);
        }
        std::sort(Ranges.begin(), Ranges.end());
        double End = 0;
        for (auto [L, R] : Ranges)
        {
            if (L > End + 1e-14)
                break;
            End = std::max(End, R);
        }
        if (End < 1 - 1e-14)
            return false;
    }
    return true;
}

bool Triangulate(const Path &P, FCompiledSection &Section)
{
    std::vector<Index> Ids(P.size());
    std::iota(Ids.begin(), Ids.end(), Index{0});
    while (Ids.size() >= 3)
    {
        const auto N = Ids.size();
        for (size_t I = 0; I < N; ++I)
        {
            const Index A = Ids[(I + N - 1) % N], B = Ids[I], C = Ids[(I + 1) % N];
            if (Turn(P[A], P[B], P[C]) <= 0)
                continue;
            if (std::any_of(Ids.begin(), Ids.end(), [&](Index K) {
                    return K != A && K != B && K != C && Turn(P[A], P[B], P[K]) >= 0 && Turn(P[B], P[C], P[K]) >= 0 &&
                           Turn(P[C], P[A], P[K]) >= 0;
                }))
                continue;
            Section.CapTriangles.push_back({A, B, C});
            Ids.erase(Ids.begin() + I);
            break;
        }
        if (Ids.size() == N)
            return false;
    }
    return true;
}

// A trackbed runs from left to right on its upper side, so its outer side is on the left; a rail runs counter-clockwise.
void Layout(const Path &P, FCompiledSection &S, bool bTrackbed = false)
{
    const size_t N = P.size();
    S.Strips.resize(S.bClosed ? N : N - 1);
    std::vector<V> Directions;
    std::vector<double> Arc{0};
    for (size_t I = 0; I < S.Strips.size(); ++I)
    {
        const V D = Delta(P[(I + 1) % N], P[I]);
        Directions.push_back(Unit(D));
        Arc.push_back(Arc.back() + Length(D));
        S.Strips[I].Region = P[I].Region;
    }
    S.Perimeter = Arc.back();
    const double Sign = bTrackbed ? -1. : 1.;
    for (size_t I = 0; I < N; ++I)
    {
        const V A = P[I];
        S.MaxRadius = std::max(S.MaxRadius, std::abs(A.W) + std::abs(A.Z));
        const size_t Prev = (I + N - 1) % N;
        auto Add = [&](V D, double Along, std::uint8_t Region) {
            const auto Id = static_cast<Index>(S.Ring.size());
            S.Ring.push_back(
                {static_cast<Index>(I), A.W, A.Z, Sign * D.Z, -Sign * D.W, D.W, D.Z, Along, Region, A.Anchor});
            return Id;
        };
        if (I && I < Directions.size() && A.Edge == EProfileEdge::Soft && A.Region == P[Prev].Region)
        {
            const V D = Directions[Prev], E = Directions[I];
            S.Strips[Prev].In = S.Strips[I].Out = Add(Unit({D.W + E.W, D.Z + E.Z}), Arc[I], A.Region);
        }
        else
        {
            if (I || S.bClosed)
                S.Strips[Prev].In = Add(Directions[Prev], Arc[Prev + 1], P[Prev].Region);
            if (I < Directions.size())
                S.Strips[I].Out = Add(Directions[I], Arc[I], A.Region);
        }
    }
}

bool Valid(double X)
{
    return std::isfinite(X) && X >= 0;
}
bool RegionValid(V A, Index Count)
{
    return Count <= 256 && A.Region < Count && A.Edge <= EProfileEdge::Soft;
}
} // namespace Profile

ERenderStatus CompileTrackbed(const FTrackbedSectionDesc &Bed, double Seat, double Height, FCompiledSection &Out,
                              FRenderReport &R)
{
    using namespace Profile;
    Out = {};
    Path P = Bed.TopSurface;
    if (P.size() < 2)
        return Fail(R, Code::TooFewVertices, "TopSurface");
    if (P.size() > 32768)
        return Fail(R, Code::VertexBudgetExceeded, "TopSurface");
    const double Shift = Bed.bSleeperBottomDatum ? Seat + Height : 0;
    if (!Valid(Seat) || !Valid(Height) || !Valid(Shift) || !Valid(Bed.TileAlong) || !Valid(Bed.TileAcross) ||
        Bed.TileAlong == 0 || Bed.TileAcross == 0 || (Bed.bSleeperBottomDatum && Height == 0))
        return Fail(R, Code::InvalidSettings, "Trackbed.Datum/Tile");
    for (size_t I = 0; I < P.size(); ++I)
    {
        auto &A = P[I];
        A.Z -= Shift;
        const auto Field = "TopSurface[" + std::to_string(I) + "]";
        if (!std::isfinite(A.W) || !std::isfinite(A.Z))
            return Fail(R, Code::NonFinite, Field);
        if (!RegionValid(A, Bed.RegionCount) || A.Anchor > EAnchor::Level || (I && A.W <= P[I - 1].W))
            return Fail(R, Code::InvalidSettings, Field);
        if (I && Length(Delta(A, P[I - 1])) < 1e-6)
            return Fail(R, Code::DegenerateEdge, Field);
    }
    if (!Valid(Bed.SideDepth))
        return Fail(R, Code::InvalidSettings, "Trackbed.SideDepth");
    Out.bClosed = Bed.SideDepth > 0;
    Out.bBallast = Bed.bBallast;
    // The region of a point belongs to the edge that starts there. The last one of an open surface has no edge of its own.
    Out.EndRegion = P.back().Region;
    if (Out.bClosed)
    {
        const V Left = P.front(), Right = P.back();
        const double Bottom = Left.Z - Bed.SideDepth, Fall = (Right.Z - Left.Z) / (Right.W - Left.W);
        for (size_t I = 0; I < P.size(); ++I)
            if (!(P[I].Z - (Bottom + (P[I].W - Left.W) * Fall) > 1e-6))
                return Fail(R, Code::SelfIntersection, "TopSurface[" + std::to_string(I) + "] reaches the underside");
        P.back().Edge = EProfileEdge::Hard;
        P.push_back({Right.W, Right.Z - Bed.SideDepth, Right.Anchor, EProfileEdge::Hard, Out.EndRegion});
        P.push_back({Left.W, Bottom, Left.Anchor, EProfileEdge::Hard, Out.EndRegion});
        if (!Triangulate({P.rbegin(), P.rend()}, Out))
        {
            Out = {};
            return Fail(R, Code::InvalidSettings, "Trackbed.EndFace");
        }
        for (auto &T : Out.CapTriangles)
            for (auto &I : T)
                I = static_cast<Index>(P.size() - 1 - I);
    }
    Out.TileAlong = Bed.TileAlong;
    Out.TileAcross = Bed.TileAcross;
    Layout(P, Out, true);
    if (!std::isfinite(Out.Perimeter) || !std::isfinite(Out.MaxRadius))
    {
        Out = {};
        return Fail(R, Code::NonFinite, "TopSurface");
    }
    return ERenderStatus::Ok;
}

ERenderStatus CompileRailProfile(const FRailProfileDesc &Rail, const FRailInstallDesc &Install,
                                 const FGaugeParams &Gauge, const std::vector<double> &Tolerances, FCompiledRail &Out,
                                 FRenderReport &R)
{
    using namespace Profile;
    Out = {};
    FCompiledRail Result;
    if (Rail.Lods.empty() || Rail.Lods.size() != Rail.LodMaxDeviation.size() || Tolerances.size() < Rail.Lods.size())
        return Fail(R, Code::InvalidSettings, "Lods");
    if (!Valid(Gauge.Gauge) || Gauge.Gauge == 0 || !Valid(Gauge.MeasurementDepth) || !Valid(Gauge.CantReferenceWidth) ||
        Gauge.CantReferenceWidth == 0 || !std::isfinite(Install.Inclination) || !Valid(Install.SeatPadThickness) ||
        !Valid(Install.MaxWidthMismatch) || !Valid(Install.MaxWidthError))
        return Fail(R, Code::InvalidSettings, "Gauge/Installation");
    const double C = std::cos(Install.Inclination), S = std::sin(Install.Inclination);
    Path Base;
    for (size_t K = 0; K < Rail.Lods.size(); ++K)
    {
        const auto Field = "Lods[" + std::to_string(K) + "].Outline";
        const auto &Raw = Rail.Lods[K];
        const size_t N = Raw.size();
        if (N < 3)
            return Fail(R, Code::TooFewVertices, Field);
        if (N > 32768)
            return Fail(R, Code::VertexBudgetExceeded, Field);
        if (Raw.front().Edge != EProfileEdge::Hard)
            return Fail(R, Code::InvalidSettings, Field + "[0].Edge");
        const double Dev = Rail.LodMaxDeviation[K];
        if (!Valid(Dev) || !Valid(Tolerances[K]) || (!K && Dev != 0) || (K && Dev < Rail.LodMaxDeviation[K - 1]))
            return Fail(R, Code::InvalidSettings, Field + ".MaxDeviation");
        Path P;
        double Bottom = Raw[0].V, Left = Raw[0].U, Right = Left;
        for (const auto A : Raw)
        {
            if (!std::isfinite(A.U) || !std::isfinite(A.V))
                return Fail(R, Code::NonFinite, Field);
            P.push_back({A.U, A.V, EAnchor::Track, A.Edge, A.Region});
            if (!RegionValid(P.back(), Rail.RegionCount))
                return Fail(R, Code::InvalidSettings, Field + ".Region/Edge");
            Bottom = std::min(Bottom, A.V);
        }
        Left = INFINITY;
        Right = -INFINITY;
        for (const auto A : Raw)
        {
            if (A.V - Bottom <= 1e-4)
            {
                Left = std::min(Left, A.U);
                Right = std::max(Right, A.U);
            }
        }
        auto &Section = Result.Lods.emplace_back();
        double Origin = 1e30;
        for (size_t I = 0; I < N; ++I)
        {
            const V A = P[I], B = P[(I + 1) % N];
            if (Length(Delta(A, B)) < 1e-6)
                return Fail(R, Code::DegenerateEdge, Field);
            Section.Area += .5 * Cross2(A, B);
            Origin = std::min(Origin, Distance({}, A, B));
        }
        for (size_t I = 0; I < N; ++I)
        {
            const V A = P[I], B = P[(I + 1) % N], D = P[(I + 2) % N];
            if (Turn(A, B, D) == 0 && Dot(Delta(B, A), Delta(D, B)) < 0)
                return Fail(R, Code::SelfIntersection, Field);
            for (size_t J = I + 2; J < N; ++J)
                if ((I || J + 1 < N) && Intersects(A, B, P[J], P[(J + 1) % N]))
                    return Fail(R, Code::SelfIntersection, Field);
        }
        if (!std::isfinite(Section.Area))
            return Fail(R, Code::NonFinite, Field);
        if (Section.Area <= 0)
            return Fail(R, Code::NotCounterClockwise, Field);
        if (Origin > 1e-4)
            R.Issues.push_back({ERenderIssueSeverity::Warning, Code::OriginNotOnOutline, 0, Origin, 1e-4, Field});
        if (!K)
            Base = P;
        const double Limit = std::min(Dev, Tolerances[K]);
        if (K && (!Covered(P, Base, Limit) || !Covered(Base, P, Limit)))
            return Fail(R, Code::LodDeviationExceeded, Field);
        if (K)
        {
            // Keep the perimeter seam aligned even if an author cyclically reorders a LOD.
            auto Start = P.begin();
            for (auto It = P.begin(); It != P.end(); ++It)
                if (It->Edge == EProfileEdge::Hard &&
                    Length(Delta(*It, Base.front())) < Length(Delta(*Start, Base.front())))
                    Start = It;
            if (Length(Delta(*Start, Base.front())) > Limit)
                return Fail(R, Code::LodDeviationExceeded, Field + ".PerimeterSeam");
            std::rotate(P.begin(), Start, P.end());
        }
        if (!Triangulate(P, Section))
            return Fail(R, Code::InvalidSettings, Field + ".Caps");
        for (auto &A : P)
        {
            const V B = A;
            A.W = B.W * C - B.Z * S;
            A.Z = B.W * S + B.Z * C;
        }
        double Face = std::numeric_limits<double>::infinity();
        for (size_t I = 0; I < N; ++I)
        {
            const V A = P[I], B = P[(I + 1) % N];
            const double Z = -Gauge.MeasurementDepth;
            if (A.Z != B.Z && Z >= std::min(A.Z, B.Z) && Z <= std::max(A.Z, B.Z))
                Face = std::min(Face, A.W + (Z - A.Z) / (B.Z - A.Z) * (B.W - A.W));
        }
        if (!std::isfinite(Face))
            return Fail(R, Code::NoGaugeFaceAtMeasurementDepth, Field);
        const double W0 = Gauge.Gauge * .5 - Face;
        if (!K)
        {
            Result.OriginLateral = W0;
            Result.FootCentreLateral = W0 + .5 * (Left + Right) * C - Bottom * S;
            Result.SeatDepth =
                Install.SeatPadThickness - std::min_element(P.begin(), P.end(), [](V A, V B) { return A.Z < B.Z; })->Z;
        }
        const double ReferenceWidth = Install.bDeriveCantWidth ? 2 * Result.OriginLateral : Gauge.CantReferenceWidth;
        const double Mismatch = std::abs(2 * W0 - ReferenceWidth);
        const double Error =
            Install.MaxWidthError > 0 ? Install.MaxWidthError : std::max(.010, .01 * ReferenceWidth);
        if (Mismatch > Error || Mismatch > Install.MaxWidthMismatch)
            R.Issues.push_back({Mismatch > Error ? ERenderIssueSeverity::Error : ERenderIssueSeverity::Warning,
                                Code::RailWidthMismatch, 0, Mismatch,
                                Mismatch > Error ? Error : Install.MaxWidthMismatch, Field});
        for (auto &A : P)
            A.W += W0;
        Layout(P, Section);
    }
    Out = std::move(Result);
    return ERenderStatus::Ok;
}

FRailProfileDesc SyntheticRailA()
{
    FRailProfileDesc Rail;
    Rail.Id = "SYNTH_RailA";
    Rail.RegionCount = 2;
    Rail.Regions = {"RunningBand", "Steel"};
    Rail.bSynthetic = true;
    Rail.Source = "RailwayRendering synthetic Python reference";
    constexpr auto H = EProfileEdge::Hard, S = EProfileEdge::Soft;
    Rail.Lods = {{{.050, -.100, H, 1},
                  {.050, -.092, H, 1},
                  {.006, -.084, H, 1},
                  {.006, -.040, H, 1},
                  {.025, -.030, H, 1},
                  {.025, -.008, S, 0},
                  {.020, -.002, S, 0},
                  {.008, 0, S, 0},
                  {-.008, 0, S, 0},
                  {-.020, -.002, S, 0},
                  {-.025, -.008, S, 1},
                  {-.025, -.030, H, 1},
                  {-.006, -.040, H, 1},
                  {-.006, -.084, H, 1},
                  {-.050, -.092, H, 1},
                  {-.050, -.100, H, 1}}};
    auto Reduced = Rail.Lods.front();
    Reduced.erase(Reduced.begin() + 9);
    Reduced.erase(Reduced.begin() + 6);
    Rail.Lods.push_back(Reduced);
    Rail.LodMaxDeviation = {0, .004};
    return Rail;
}

FTrackbedSectionDesc SyntheticBedA()
{
    return {{{-2.30, -.60, EAnchor::Level},
             {-1.50, -.105},
             {-1.20, -.105},
             {1.20, -.105},
             {1.50, -.105},
             {2.30, -.60, EAnchor::Level}}};
}
} // namespace Railway::Rendering
