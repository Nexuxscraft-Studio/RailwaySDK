#include "ImportCore/VectorGeometry.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <map>

namespace Railway::Geo
{
namespace
{
using ESeverity = FGeoImportIssue::ESeverity;

struct FFeatureIssues
{
    std::vector<FGeoImportIssue> Items;
    bool bError = false;
    void Add(ESeverity S, EGeoImportStatus C, const char* Rule, std::string Message, const std::string& Location)
    {
        bError |= S == ESeverity::Error;
        Items.push_back({S, C, std::move(Message), Location, Rule});
    }
};

double Cross(FPlanarPoint O, FPlanarPoint A, FPlanarPoint B)
{
    return (A.X - O.X) * (B.Y - O.Y) - (A.Y - O.Y) * (B.X - O.X);
}

bool OnSegment(FPlanarPoint P, FPlanarPoint Q, FPlanarPoint R)
{
    return std::min(P.X, R.X) <= Q.X && Q.X <= std::max(P.X, R.X) && std::min(P.Y, R.Y) <= Q.Y && Q.Y <= std::max(P.Y, R.Y);
}

int Orientation(FPlanarPoint P, FPlanarPoint Q, FPlanarPoint R)
{
    const double V = Cross(P, Q, R);
    return V > 0 ? 1 : (V < 0 ? -1 : 0);
}

bool SegmentsTouch(FPlanarPoint P1, FPlanarPoint Q1, FPlanarPoint P2, FPlanarPoint Q2)
{
    const int O1 = Orientation(P1, Q1, P2), O2 = Orientation(P1, Q1, Q2);
    const int O3 = Orientation(P2, Q2, P1), O4 = Orientation(P2, Q2, Q1);
    if (O1 != O2 && O3 != O4) return true;
    return (O1 == 0 && OnSegment(P1, P2, Q1)) || (O2 == 0 && OnSegment(P1, Q2, Q1)) ||
           (O3 == 0 && OnSegment(P2, P1, Q2)) || (O4 == 0 && OnSegment(P2, Q1, Q2));
}

double PointSegmentDistance(FPlanarPoint P, FPlanarPoint A, FPlanarPoint B)
{
    const double DX = B.X - A.X, DY = B.Y - A.Y;
    const double L2 = DX * DX + DY * DY;
    double T = L2 > 0 ? ((P.X - A.X) * DX + (P.Y - A.Y) * DY) / L2 : 0;
    T = std::clamp(T, 0.0, 1.0);
    return std::hypot(P.X - (A.X + T * DX), P.Y - (A.Y + T * DY));
}

bool SegmentHitsBox(FPlanarPoint A, FPlanarPoint B, const FPlanarBox& Box)
{
    double T0 = 0, T1 = 1;
    const double DX = B.X - A.X, DY = B.Y - A.Y;
    const double P[4] = {-DX, DX, -DY, DY};
    const double Q[4] = {A.X - Box.MinX, Box.MaxX - A.X, A.Y - Box.MinY, Box.MaxY - A.Y};
    for (int I = 0; I < 4; ++I)
    {
        if (P[I] == 0)
        {
            if (Q[I] < 0) return false;
            continue;
        }
        const double R = Q[I] / P[I];
        if (P[I] < 0) T0 = std::max(T0, R);
        else T1 = std::min(T1, R);
        if (T0 > T1) return false;
    }
    return true;
}

std::vector<FPlanarPoint> Planar(const FGeoVectorRing& Ring)
{
    std::vector<FPlanarPoint> Out;
    Out.reserve(Ring.Coords.size());
    for (const auto& C : Ring.Coords) Out.push_back({C.X, C.Y});
    return Out;
}

void CheckCoords(const FGeoVectorFeature& F, const FGeoVectorRing& Ring, bool bGeographic, FFeatureIssues& Issues)
{
    for (std::size_t I = 0; I < Ring.Coords.size(); ++I)
    {
        const auto& C = Ring.Coords[I];
        if (!std::isfinite(C.X) || !std::isfinite(C.Y) || (C.Z && !std::isfinite(*C.Z)))
        {
            Issues.Add(ESeverity::Error, EGeoImportStatus::FormatError, "VEC-COORD-NONFINITE",
                       "Feature '" + F.Id + "' has a NaN or infinite coordinate at vertex " + std::to_string(I) + ".", F.Location);
            return;
        }
        if (bGeographic && (std::abs(C.Y) > 90 || std::abs(C.X) > 180))
        {
            Issues.Add(ESeverity::Error, EGeoImportStatus::FormatError, "VEC-COORD-RANGE",
                       "Feature '" + F.Id + "' has longitude/latitude outside [-180,180]/[-90,90] at vertex " +
                       std::to_string(I) + " (check axis order).", F.Location);
            return;
        }
    }
    if (!Ring.Times.empty() && Ring.Times.size() != Ring.Coords.size())
        Issues.Add(ESeverity::Error, EGeoImportStatus::FormatError, "VEC-TIME-COUNT",
                   "Feature '" + F.Id + "' has a different number of timestamps and coordinates.", F.Location);
}

void CheckRing(const FGeoVectorFeature& F, const FGeoVectorRing& Ring, bool bGeographic, const FGeoVectorReadLimits& Limits,
               FFeatureIssues& Issues)
{
    const auto& C = Ring.Coords;
    if (C.size() < 4)
    {
        Issues.Add(ESeverity::Error, EGeoImportStatus::FormatError, "VEC-RING-SHORT",
                   "Polygon ring of '" + F.Id + "' has fewer than four positions.", F.Location);
        return;
    }
    const auto& A = C.front();
    const auto& B = C.back();
    if (A.X != B.X || A.Y != B.Y || A.Z.has_value() != B.Z.has_value() || (A.Z && *A.Z != *B.Z))
    {
        Issues.Add(ESeverity::Error, EGeoImportStatus::FormatError, "VEC-RING-OPEN",
                   "Polygon ring of '" + F.Id + "' is not closed (first and last position differ); it is not closed automatically.", F.Location);
        return;
    }
    if (bGeographic)
    {
        double MinX = A.X, MaxX = A.X;
        for (const auto& P : C) { MinX = std::min(MinX, P.X); MaxX = std::max(MaxX, P.X); }
        if (MaxX - MinX > 180)
        {
            Issues.Add(ESeverity::Error, EGeoImportStatus::Unsupported, "VEC-ANTIMERIDIAN",
                       "Polygon ring of '" + F.Id + "' spans more than 180 degrees of longitude (antimeridian rings are unsupported).", F.Location);
            return;
        }
    }
    auto P = Planar(Ring);
    // Repeated consecutive positions are common in exports: reported, kept in the data, and
    // ignored only for the topology test (a zero-length edge is not a self-intersection).
    const std::size_t Before = P.size();
    P.erase(std::unique(P.begin(), P.end(), [](const FPlanarPoint& L, const FPlanarPoint& R) { return L.X == R.X && L.Y == R.Y; }), P.end());
    if (P.size() != Before)
        Issues.Add(ESeverity::Warning, EGeoImportStatus::Ok, "VEC-DUPLICATE-VERTEX",
                   "Polygon ring of '" + F.Id + "' contains consecutive duplicate positions (kept unchanged).", F.Location);
    if (P.size() < 4)
    {
        Issues.Add(ESeverity::Error, EGeoImportStatus::FormatError, "VEC-RING-DEGENERATE",
                   "Polygon ring of '" + F.Id + "' has fewer than three distinct positions.", F.Location);
        return;
    }
    if (C.size() > Limits.MaxPolygonCheckVertices)
        Issues.Add(ESeverity::Info, EGeoImportStatus::Ok, "VEC-RING-UNCHECKED",
                   "Self-intersection test skipped for a ring of '" + F.Id + "' above the vertex budget.", F.Location);
    else if (RingSelfIntersects(P))
    {
        Issues.Add(ESeverity::Error, EGeoImportStatus::FormatError, "VEC-RING-SELFINTERSECTION",
                   "Polygon ring of '" + F.Id + "' intersects itself.", F.Location);
        return;
    }
    if (SignedRingArea(P) == 0)
        Issues.Add(ESeverity::Error, EGeoImportStatus::FormatError, "VEC-RING-DEGENERATE",
                   "Polygon ring of '" + F.Id + "' has zero area.", F.Location);
}

void CheckPart(const FGeoVectorFeature& F, const FGeoVectorPart& Part, bool bGeographic, const FGeoVectorReadLimits& Limits,
               FFeatureIssues& Issues)
{
    if (Part.Rings.empty())
    {
        Issues.Add(ESeverity::Error, EGeoImportStatus::FormatError, "VEC-EMPTY", "Feature '" + F.Id + "' has an empty geometry part.", F.Location);
        return;
    }
    for (const auto& Ring : Part.Rings) CheckCoords(F, Ring, bGeographic, Issues);
    if (Issues.bError) return;
    switch (Part.Type)
    {
        case EVectorPartType::Point:
            if (Part.Rings.size() != 1 || Part.Rings[0].Coords.size() != 1)
                Issues.Add(ESeverity::Error, EGeoImportStatus::FormatError, "VEC-POINT", "Point of '" + F.Id + "' must have exactly one position.", F.Location);
            break;
        case EVectorPartType::LineString:
        {
            const auto& C = Part.Rings[0].Coords;
            if (Part.Rings.size() != 1 || C.size() < 2)
            {
                Issues.Add(ESeverity::Error, EGeoImportStatus::FormatError, "VEC-LINE-SHORT",
                           "LineString of '" + F.Id + "' needs at least two positions.", F.Location);
                break;
            }
            bool bDistinct = false, bDuplicate = false;
            for (std::size_t I = 1; I < C.size(); ++I)
            {
                const bool Same = C[I].X == C[I - 1].X && C[I].Y == C[I - 1].Y;
                bDuplicate |= Same;
                bDistinct |= C[I].X != C[0].X || C[I].Y != C[0].Y;
            }
            if (!bDistinct)
                Issues.Add(ESeverity::Error, EGeoImportStatus::FormatError, "VEC-LINE-DEGENERATE",
                           "LineString of '" + F.Id + "' has no two distinct positions.", F.Location);
            else if (bDuplicate)
                Issues.Add(ESeverity::Warning, EGeoImportStatus::Ok, "VEC-DUPLICATE-VERTEX",
                           "LineString of '" + F.Id + "' contains consecutive duplicate positions (kept unchanged).", F.Location);
            break;
        }
        case EVectorPartType::Polygon:
        {
            for (const auto& Ring : Part.Rings) CheckRing(F, Ring, bGeographic, Limits, Issues);
            if (Issues.bError) break;
            const auto Outer = Planar(Part.Rings[0]);
            for (std::size_t H = 1; H < Part.Rings.size(); ++H)
            {
                const auto Hole = Planar(Part.Rings[H]);
                bool bInside = true;
                for (std::size_t I = 0; I + 1 < Hole.size() && bInside; ++I) bInside = PointInRing(Outer, Hole[I]);
                if (!bInside)
                    Issues.Add(ESeverity::Error, EGeoImportStatus::FormatError, "VEC-HOLE-OUTSIDE",
                               "Inner ring " + std::to_string(H) + " of '" + F.Id + "' is not inside the outer ring.", F.Location);
            }
            break;
        }
    }
}
}

void FPlanarBox::Add(double X, double Y)
{
    if (!bValid) { MinX = MaxX = X; MinY = MaxY = Y; bValid = true; return; }
    MinX = std::min(MinX, X); MaxX = std::max(MaxX, X);
    MinY = std::min(MinY, Y); MaxY = std::max(MaxY, Y);
}

void FPlanarBox::Expand(double Margin)
{
    MinX -= Margin; MinY -= Margin; MaxX += Margin; MaxY += Margin;
}

double SignedRingArea(const std::vector<FPlanarPoint>& R)
{
    if (R.size() < 3) return 0;
    // Shift to the first vertex to limit cancellation for large coordinates.
    double Sum = 0;
    for (std::size_t I = 0; I + 1 < R.size(); ++I)
        Sum += (R[I].X - R[0].X) * (R[I + 1].Y - R[0].Y) - (R[I + 1].X - R[0].X) * (R[I].Y - R[0].Y);
    return Sum / 2;
}

bool PointInRing(const std::vector<FPlanarPoint>& R, FPlanarPoint P)
{
    bool bInside = false;
    for (std::size_t I = 0, J = R.size() - 1; I < R.size(); J = I++)
        if ((R[I].Y > P.Y) != (R[J].Y > P.Y) &&
            P.X < (R[J].X - R[I].X) * (P.Y - R[I].Y) / (R[J].Y - R[I].Y) + R[I].X)
            bInside = !bInside;
    return bInside;
}

bool RingSelfIntersects(const std::vector<FPlanarPoint>& R)
{
    const std::size_t N = R.size() - 1; // closed ring: last == first
    for (std::size_t I = 0; I < N; ++I)
        for (std::size_t J = I + 1; J < N; ++J)
        {
            const bool Adjacent = J == I + 1 || (I == 0 && J == N - 1);
            if (Adjacent)
            {
                // Adjacent edges may only share their common vertex; collinear overlap is a spike.
                const FPlanarPoint Shared = J == I + 1 ? R[J] : R[I];
                const FPlanarPoint U = J == I + 1 ? R[I] : R[I + 1];
                const FPlanarPoint V = J == I + 1 ? R[J + 1] : R[J];
                if (Orientation(U, Shared, V) == 0 && ((U.X - Shared.X) * (V.X - Shared.X) + (U.Y - Shared.Y) * (V.Y - Shared.Y)) > 0)
                    return true;
                continue;
            }
            if (SegmentsTouch(R[I], R[I + 1], R[J], R[J + 1])) return true;
        }
    return false;
}

std::size_t SubdivisionCount(double Length, double MaxStep)
{
    if (!(MaxStep > 0) || !std::isfinite(Length) || Length <= MaxStep) return 1;
    const double N = std::ceil(Length / MaxStep);
    return N > 1e6 ? 1000000u : static_cast<std::size_t>(N);
}

void ValidateVectorDataset(FGeoVectorDataset& Data, const FGeoVectorReadOptions& Options)
{
    const auto& Limits = Options.Limits;
    if (Data.Features.size() > Limits.MaxFeatures)
    {
        Data.AddIssue(ESeverity::Error, EGeoImportStatus::LimitExceeded, "VEC-LIMIT", "Feature count exceeds the configured limit.");
        Data.Features.clear();
        return;
    }
    std::uint64_t Coordinates = 0;
    std::vector<FGeoVectorFeature> Kept;
    Kept.reserve(Data.Features.size());
    std::size_t Filtered = 0;
    std::map<std::string, std::size_t> Seen;
    for (std::size_t Index = 0; Index < Data.Features.size(); ++Index)
    {
        auto& F = Data.Features[Index];
        if (!Options.PathFilter.empty() && (F.Path.rfind(Options.PathFilter, 0) != 0 ||
            (F.Path.size() > Options.PathFilter.size() && Options.PathFilter.back() != '/' && F.Path[Options.PathFilter.size()] != '/')))
        {
            ++Filtered;
            continue;
        }
        if (F.Id.empty()) F.Id = "f" + std::to_string(Index + 1);
        FFeatureIssues Issues;
        if (F.Parts.empty())
            Issues.Add(ESeverity::Error, EGeoImportStatus::FormatError, "VEC-EMPTY", "Feature '" + F.Id + "' has no geometry.", F.Location);
        for (const auto& Part : F.Parts)
        {
            for (const auto& Ring : Part.Rings) Coordinates += Ring.Coords.size();
            CheckPart(F, Part, Data.Crs.bGeographic, Limits, Issues);
        }
        if (Coordinates > Limits.MaxCoordinates)
        {
            Data.AddIssue(ESeverity::Error, EGeoImportStatus::LimitExceeded, "VEC-LIMIT", "Coordinate count exceeds the configured limit.");
            Data.Features.clear();
            return;
        }
        const bool bDrop = Issues.bError && Options.bSkipInvalidFeatures;
        for (auto& I : Issues.Items)
        {
            if (bDrop && I.Severity == ESeverity::Error)
            {
                I.Severity = ESeverity::Warning;
                I.Message += " Feature skipped.";
                I.Rule += "-SKIPPED";
            }
            Data.AddIssue(I.Severity, I.Code, I.Rule, I.Message, I.Location);
        }
        if (bDrop) continue;
        auto& Count = Seen[F.Id];
        if (Count++ > 0)
        {
            std::string Unique;
            do Unique = F.Id + "~" + std::to_string(Count++); while (Seen.count(Unique));
            Seen[Unique] = 1;
            Data.AddIssue(ESeverity::Warning, EGeoImportStatus::Ok, "VEC-DUPLICATE-ID",
                          "Duplicate feature id '" + F.Id + "' stored as '" + Unique + "'; the source id is kept in SourceId.", F.Location);
            F.Id = Unique;
        }
        Kept.push_back(std::move(F));
    }
    Data.Features = std::move(Kept);
    if (Filtered)
        Data.AddIssue(ESeverity::Info, EGeoImportStatus::Ok, "VEC-FILTERED",
                      std::to_string(Filtered) + " feature(s) excluded by the path filter.");
    Data.SourceBounds = {};
    for (const auto& F : Data.Features)
        for (const auto& P : F.Parts)
            for (const auto& R : P.Rings)
                for (const auto& C : R.Coords) Data.SourceBounds.Add(C.X, C.Y);
    if (Data.Features.empty() && !Data.HasErrors())
        Data.AddIssue(ESeverity::Error, EGeoImportStatus::FormatError, "VEC-NO-FEATURES", "The file contains no importable features.");
}

bool FPolylineCorridor::Build(const std::vector<FPlanarPoint>& Centreline, double HalfWidthM)
{
    Line.clear();
    Box = {};
    Length = 0;
    Half = 0;
    if (Centreline.empty() || !std::isfinite(HalfWidthM) || HalfWidthM <= 0) return false;
    for (const auto& P : Centreline)
        if (!std::isfinite(P.X) || !std::isfinite(P.Y)) return false;
    Line = Centreline;
    Half = HalfWidthM;
    for (std::size_t I = 0; I < Line.size(); ++I)
    {
        Box.Add(Line[I].X, Line[I].Y);
        if (I) Length += std::hypot(Line[I].X - Line[I - 1].X, Line[I].Y - Line[I - 1].Y);
    }
    Box.Expand(Half);
    return true;
}

double FPolylineCorridor::DistanceToCentreline(FPlanarPoint P) const
{
    if (Line.empty()) return std::numeric_limits<double>::infinity();
    if (Line.size() == 1) return std::hypot(P.X - Line[0].X, P.Y - Line[0].Y);
    double Best = std::numeric_limits<double>::infinity();
    for (std::size_t I = 1; I < Line.size(); ++I) Best = std::min(Best, PointSegmentDistance(P, Line[I - 1], Line[I]));
    return Best;
}

bool FPolylineCorridor::Contains(FPlanarPoint P) const
{
    return DistanceToCentreline(P) <= Half;
}

bool FPolylineCorridor::Intersects(const FPlanarBox& Query) const
{
    if (Line.empty() || !Query.bValid) return false;
    auto BoxDistance = [&](FPlanarPoint P)
    {
        const double DX = std::max({Query.MinX - P.X, 0.0, P.X - Query.MaxX});
        const double DY = std::max({Query.MinY - P.Y, 0.0, P.Y - Query.MaxY});
        return std::hypot(DX, DY);
    };
    const FPlanarPoint Corners[4] = {{Query.MinX, Query.MinY}, {Query.MaxX, Query.MinY}, {Query.MaxX, Query.MaxY}, {Query.MinX, Query.MaxY}};
    if (Line.size() == 1) return BoxDistance(Line[0]) <= Half;
    for (std::size_t I = 1; I < Line.size(); ++I)
    {
        const auto A = Line[I - 1], B = Line[I];
        if (SegmentHitsBox(A, B, Query)) return true;
        double D = std::min(BoxDistance(A), BoxDistance(B));
        for (const auto& C : Corners) D = std::min(D, PointSegmentDistance(C, A, B));
        if (D <= Half) return true;
    }
    return false;
}

std::vector<std::vector<FPlanarPoint>> FPolylineCorridor::SegmentQuads() const
{
    std::vector<std::vector<FPlanarPoint>> Out;
    for (std::size_t I = 1; I < Line.size(); ++I)
    {
        const auto A = Line[I - 1], B = Line[I];
        const double L = std::hypot(B.X - A.X, B.Y - A.Y);
        if (L == 0) continue;
        const double NX = -(B.Y - A.Y) / L * Half, NY = (B.X - A.X) / L * Half;
        Out.push_back({{A.X - NX, A.Y - NY}, {B.X - NX, B.Y - NY}, {B.X + NX, B.Y + NY}, {A.X + NX, A.Y + NY}});
    }
    return Out;
}
}
