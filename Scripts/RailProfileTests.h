#pragma once
#include "RenderGeometry/RailProfile.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>

inline void TestRailProfile()
{
    using namespace Railway::Rendering;
    using Issue = ERenderIssueCode;
    const auto Source = SyntheticRailA();
    FCompiledRail Rail;
    FRenderReport R;
    FGaugeParams Gauge{1, .014, 1.05};
    const double Beta = std::atan(.025);
    auto Compile = [&](const FRailProfileDesc &D, double Angle) {
        R = {};
        return CompileRailProfile(D, {Angle, .005}, Gauge, {.001, .004}, Rail, R);
    };
    // Full precision results from rendering_reference.incline and gauge_face_u.
    for (const auto [Angle, W] : {std::pair{Beta, .5246578112796781}, {-Beta, .5253578112796782}, {0., .525}})
    {
        REQUIRE(Compile(Source, Angle) == ERenderStatus::Ok && R.Issues.empty());
        REQUIRE(std::abs(Rail.OriginLateral - W) < 1e-12);
        REQUIRE(Rail.Lods.size() == 2 && Rail.Lods[0].Ring.size() == 28 && Rail.Lods[1].Ring.size() == 26);
        REQUIRE(std::abs(Rail.Lods[0].Area - .003512) < 1e-15);
        REQUIRE(Rail.Lods[0].CapTriangles.size() == 14 && Rail.Lods[1].CapTriangles.size() == 12);
        REQUIRE(std::abs(Rail.SeatDepth - (.005 + .1 * std::cos(Angle) + .05 * std::abs(std::sin(Angle)))) < 1e-12);
        for (const auto &Section : Rail.Lods)
        {
            double Face = 1e9;
            for (const auto Edge : Section.Strips)
            {
                const auto &A = Section.Ring.at(Edge.Out);
                const auto &B = Section.Ring.at(Edge.In);
                REQUIRE(A.Region == Edge.Region && B.Region == Edge.Region && A.Perimeter < B.Perimeter);
                REQUIRE(std::abs(std::hypot(A.NU, A.NV) - 1) < 1e-12);
                if (A.Z != B.Z && (A.Z + .014) * (B.Z + .014) <= 0)
                    Face = std::min(Face, A.W + (-.014 - A.Z) * (B.W - A.W) / (B.Z - A.Z));
            }
            REQUIRE(std::abs(Face - (-Face) - Gauge.Gauge) < 1e-12);
        }
    }
    auto Reject = [&](Issue Code, auto Change) {
        auto D = Source;
        Change(D.Lods[0]);
        REQUIRE(Compile(D, Beta) == ERenderStatus::ProfileInvalid);
        REQUIRE(R.HasErrors() && R.Issues.back().Code == Code && Rail.Lods.empty());
    };
    Reject(Issue::TooFewVertices, [](auto &P) { P.resize(2); });
    Reject(Issue::NotCounterClockwise, [](auto &P) { std::reverse(P.begin(), P.end()); });
    Reject(Issue::SelfIntersection, [](auto &P) { std::swap(P[5], P[11]); });
    Reject(Issue::DegenerateEdge, [](auto &P) { P[2] = P[1]; });
    Reject(Issue::NonFinite, [](auto &P) { P[0].V = std::numeric_limits<double>::quiet_NaN(); });
    Reject(Issue::InvalidSettings, [](auto &P) { P[0].Region = 2; });
    Reject(Issue::InvalidSettings, [](auto &P) { P[0].Edge = EProfileEdge::Soft; });
    Gauge.MeasurementDepth = .5;
    Reject(Issue::NoGaugeFaceAtMeasurementDepth, [](auto &) {});
    Gauge.MeasurementDepth = .014;
    Gauge.CantReferenceWidth = 1.054;
    REQUIRE(Compile(Source, Beta) == ERenderStatus::Ok && !R.HasErrors() &&
            R.Issues[0].Code == Issue::RailWidthMismatch);
    Gauge.CantReferenceWidth = 1.065;
    REQUIRE(Compile(Source, Beta) == ERenderStatus::Ok && R.HasErrors() && !Rail.Lods.empty());
    Gauge.CantReferenceWidth = 1.05;
    auto Reduced = Source;
    Reduced.LodMaxDeviation[1] = .001;
    REQUIRE(Compile(Reduced, Beta) == ERenderStatus::ProfileInvalid &&
            R.Issues.back().Code == Issue::LodDeviationExceeded);
    Reduced.Lods[1] = Source.Lods[0];
    Reduced.LodMaxDeviation[1] = 0;
    REQUIRE(Compile(Reduced, Beta) == ERenderStatus::Ok);
    auto& Shifted = Reduced.Lods[1];
    std::rotate(Shifted.begin(), Shifted.begin()+2, Shifted.end());
    REQUIRE(Compile(Reduced, Beta) == ERenderStatus::Ok);
    REQUIRE(Rail.Lods[0].Ring[0].W == Rail.Lods[1].Ring[0].W);
    REQUIRE(Rail.Lods[0].Ring[0].Z == Rail.Lods[1].Ring[0].Z);

    auto Bed = SyntheticBedA();
    FCompiledSection Output;
    R = {};
    Bed.bSleeperBottomDatum = true;
    REQUIRE(CompileTrackbed(Bed, .105, .15, Output, R) == ERenderStatus::Ok);
    REQUIRE(!Output.bClosed && Output.Ring.size() == 10 && Output.Strips.size() == 5 && Output.CapTriangles.empty());
    REQUIRE(Output.Ring.front().Anchor == EAnchor::Level && Output.Ring[2].Anchor == EAnchor::Track);
    REQUIRE(std::abs(Output.Ring.front().Z + .855) < 1e-12);
    Bed.TopSurface[1].W = -2.3;
    REQUIRE(CompileTrackbed(Bed, .105, .15, Output, R) == ERenderStatus::ProfileInvalid);
    Bed = SyntheticBedA();
    Bed.TopSurface.front().W = -1e308;
    Bed.TopSurface.back().W = 1e308;
    REQUIRE(CompileTrackbed(Bed, .105, .15, Output, R) == ERenderStatus::ProfileInvalid);
    auto Foot = Source;
    Foot.Lods.resize(1);
    Foot.LodMaxDeviation.resize(1);
    Foot.Lods[0].front().V += .00005;
    REQUIRE(Compile(Foot, 0) == ERenderStatus::Ok);
    REQUIRE(std::abs(Rail.FootCentreLateral - Rail.OriginLateral) < 1e-12);
    Bed = SyntheticBedA();
    Bed.TileAlong = 0;
    REQUIRE(CompileTrackbed(Bed, .105, .15, Output, R) == ERenderStatus::ProfileInvalid);
    std::puts("RR-S-PROFILE-01..06, RR-S-LOD-02, trackbed compile passed");
}
