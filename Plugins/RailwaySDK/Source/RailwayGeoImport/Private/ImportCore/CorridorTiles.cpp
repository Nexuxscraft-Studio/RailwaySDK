#include "ImportCore/CorridorTiles.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <set>
#include <utility>

namespace Railway::Geo
{
double TerrainTileStepM(int Level) { return std::ldexp(1.0, 2 * Level); }
double TerrainTileEdgeM(int Level) { return TerrainTileQuads * TerrainTileStepM(Level); }

FPlanarBox TerrainTileBounds(const FTerrainTileKey& Key)
{
    const double Edge = TerrainTileEdgeM(Key.Level);
    return {Key.Ix * Edge, Key.Iy * Edge, (Key.Ix + 1.0) * Edge, (Key.Iy + 1.0) * Edge, true};
}

std::string TerrainTileId(const FTerrainTileKey& Key)
{
    char Text[64];
    std::snprintf(Text, sizeof Text, "L%d_X%+05d_Y%+05d", int(Key.Level), int(Key.Ix), int(Key.Iy));
    return Text;
}

bool PlanCorridorTiles(const std::vector<std::vector<FPlanarPoint>>& Lines, double HalfWidthM, int Level,
                       std::size_t MaxTiles, FCorridorTilePlan& Out, std::string& Why)
{
    auto Fail = [&](const char* Reason) { Why = Reason; return false; };
    Why.clear();
    if (Level < 0 || Level > MaxTerrainTileLevel) return Fail("Unsupported terrain tile level");
    if (!std::isfinite(HalfWidthM) || HalfWidthM <= CorridorTouchToleranceM)
        return Fail("Corridor width must be a positive number of metres");
    if (Lines.empty()) return Fail("The reference contains no line");
    const double Edge = TerrainTileEdgeM(Level);
    FCorridorTilePlan Plan;
    std::set<std::pair<int, int>> Selected; // (Iy, Ix)
    for (const auto& Line : Lines)
    {
        FPolylineCorridor Whole;
        if (!Whole.Build(Line, HalfWidthM)) return Fail("A reference line is empty or not finite");
        ++Plan.Lines;
        Plan.CentrelineLengthM += Whole.LengthM();
        const auto& Bounds = Whole.Bounds();
        if (std::max({std::abs(Bounds.MinX), std::abs(Bounds.MinY), std::abs(Bounds.MaxX), std::abs(Bounds.MaxY)}) > 1e6)
            return Fail("The corridor leaves the 1000 km route frame domain");
        Plan.CorridorBounds.Add(Bounds.MinX, Bounds.MinY);
        Plan.CorridorBounds.Add(Bounds.MaxX, Bounds.MaxY);
        for (std::size_t I = 0; I == 0 || I + 1 < Line.size(); ++I)
        {
            const auto A = Line[I], B = Line[std::min(I + 1, Line.size() - 1)];
            // Bound the candidate rectangle of long diagonal segments.
            const std::size_t Pieces = SubdivisionCount(std::hypot(B.X - A.X, B.Y - A.Y), 4 * Edge + HalfWidthM);
            for (std::size_t K = 0; K < Pieces; ++K)
            {
                const double T0 = double(K) / double(Pieces), T1 = double(K + 1) / double(Pieces);
                FPolylineCorridor Piece;
                Piece.Build({{std::lerp(A.X, B.X, T0), std::lerp(A.Y, B.Y, T0)}, {std::lerp(A.X, B.X, T1), std::lerp(A.Y, B.Y, T1)}}, HalfWidthM);
                const auto& Box = Piece.Bounds();
                const int X0 = int(std::floor(Box.MinX / Edge)), X1 = int(std::floor(Box.MaxX / Edge));
                const int Y0 = int(std::floor(Box.MinY / Edge)), Y1 = int(std::floor(Box.MaxY / Edge));
                for (int Y = Y0; Y <= Y1; ++Y)
                    for (int X = X0; X <= X1; ++X)
                    {
                        if (Selected.count({Y, X})) continue;
                        auto Tile = TerrainTileBounds({Level, X, Y});
                        Tile.Expand(-CorridorTouchToleranceM);
                        if (!Piece.Intersects(Tile)) continue;
                        Selected.insert({Y, X});
                        if (Selected.size() > MaxTiles) return Fail("The corridor needs more tiles than the configured limit");
                    }
            }
        }
    }
    Plan.Tiles.reserve(Selected.size());
    for (const auto& Key : Selected) Plan.Tiles.push_back({Level, Key.second, Key.first});
    Out = std::move(Plan);
    return true;
}

bool ConvexQuadIntersectsBox(const FPlanarPoint (&Quad)[4], const FPlanarBox& Box)
{
    if (!Box.bValid) return false;
    const FPlanarPoint Corners[4] = {{Box.MinX, Box.MinY}, {Box.MaxX, Box.MinY}, {Box.MaxX, Box.MaxY}, {Box.MinX, Box.MaxY}};
    auto Separated = [&](double NX, double NY)
    {
        // Relative to one quad corner to keep precision at large projected coordinates.
        double QMin = 0, QMax = 0, BMin = 0, BMax = 0;
        for (int K = 0; K < 4; ++K)
        {
            const double Q = (Quad[K].X - Quad[0].X) * NX + (Quad[K].Y - Quad[0].Y) * NY;
            const double B = (Corners[K].X - Quad[0].X) * NX + (Corners[K].Y - Quad[0].Y) * NY;
            QMin = K ? std::min(QMin, Q) : Q; QMax = K ? std::max(QMax, Q) : Q;
            BMin = K ? std::min(BMin, B) : B; BMax = K ? std::max(BMax, B) : B;
        }
        return QMax < BMin || BMax < QMin;
    };
    if (Separated(1, 0) || Separated(0, 1)) return false;
    for (int K = 0; K < 4; ++K)
    {
        const auto A = Quad[K], B = Quad[(K + 1) % 4];
        if ((A.X != B.X || A.Y != B.Y) && Separated(A.Y - B.Y, B.X - A.X)) return false;
    }
    return true;
}
}
