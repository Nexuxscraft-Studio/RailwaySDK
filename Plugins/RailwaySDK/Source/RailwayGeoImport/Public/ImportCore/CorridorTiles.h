#pragma once
// Engine-free corridor to terrain tile planning (Build 005.8, TERRAIN_STREAMING §2).
// Route-frame metres (X forward, Y right). A corridor only selects data tiles; it never
// creates or changes track geometry (GEO-D11).
#include "GeoCore/TerrainTileKey.h"
#include "ImportCore/VectorGeometry.h"
#include <cstddef>
#include <string>
#include <vector>

#if defined(RAILWAYGEO_STANDALONE_TESTS)
#define RAILWAY_CORRIDOR_API
#else
#define RAILWAY_CORRIDOR_API RAILWAYGEOIMPORT_API
#endif

namespace Railway::Geo
{
// GEO-D22: level L tiles have an edge of 1020 m * 4^L and 1021 samples, anchored at route (0,0).
constexpr int TerrainTileQuads = 1020;
constexpr int MaxTerrainTileLevel = 5;
// Tiles that only touch the corridor border (within this distance) carry no corridor area.
constexpr double CorridorTouchToleranceM = 0.001;

RAILWAY_CORRIDOR_API double TerrainTileStepM(int Level); // sample spacing 4^L m
RAILWAY_CORRIDOR_API double TerrainTileEdgeM(int Level);
RAILWAY_CORRIDOR_API FPlanarBox TerrainTileBounds(const FTerrainTileKey& Key);
// Stable text id, e.g. "L0_X+0003_Y-0002".
RAILWAY_CORRIDOR_API std::string TerrainTileId(const FTerrainTileKey& Key);

struct FCorridorTilePlan
{
    std::vector<FTerrainTileKey> Tiles; // unique, sorted by (Level, Iy, Ix)
    double CentrelineLengthM = 0;       // sum over all lines
    FPlanarBox CorridorBounds;
    std::size_t Lines = 0;
};

// Selects every tile of the level whose area intersects the union of the corridors around the
// lines (branches and overlaps are deduplicated). Line ends are covered by round caps of the same
// half width. The result does not depend on line order, direction or repeated lines.
RAILWAY_CORRIDOR_API bool PlanCorridorTiles(const std::vector<std::vector<FPlanarPoint>>& Lines, double HalfWidthM,
    int Level, std::size_t MaxTiles, FCorridorTilePlan& Out, std::string& Why);

// Separating-axis test between a convex quadrilateral (either winding) and an axis-aligned box.
RAILWAY_CORRIDOR_API bool ConvexQuadIntersectsBox(const FPlanarPoint (&Quad)[4], const FPlanarBox& Box);
}
