#pragma once
#include "GeoCore/RasterGrid.h"
#include <functional>
#include <string>
#include <vector>

// Build 005.7 Landscape planning (TERRAIN_GENERATION §6, EDITOR_INTEGRATION §5).
// Engine-free: route metres, double precision. Conversion to Unreal centimetres
// and engine calls live in RailwayGeoEditor.
namespace Railway::Geo
{
enum class ELandscapeNoDataPolicy : std::uint8_t
{
    Refuse,               // default: any missing vertex in a used block fails the plan
    SkipIncompleteBlocks, // blocks with a missing vertex are not generated
    FillFlagged,          // explicit nearest-valid fill, counted and reported per block
    ClipToValidData       // shrink each block to its largest rectangle of complete components; losses reported
};

struct FLandscapeLayoutSpec
{
    int QuadsPerSection = 63;      // 7, 15, 31, 63, 127 or 255
    int SectionsPerComponent = 1;  // 1 or 2
    int ComponentsPerBlock = 16;   // per axis; at most 16 in World Partition worlds
    int WorldPartitionGridSize = 2;
    bool bWorldPartition = false;
    int ComponentQuads() const { return QuadsPerSection*SectionsPerComponent; }
    int BlockQuads() const { return ComponentQuads()*ComponentsPerBlock; }
};

RAILWAYGEO_API bool ValidateLayout(const FLandscapeLayoutSpec&, std::string& Why);

struct FLandscapeBlockPlan
{
    int Bx = 0, By = 0;          // block key on the route-origin anchored block lattice
    int I0 = 0, J0 = 0;          // grid vertex of the block min corner
    int ComponentsX = 0, ComponentsY = 0;
    int VerticesX = 0, VerticesY = 0;
    std::int64_t Valid = 0, Missing = 0, Filled = 0;
    int IncompleteComponents = 0;
    bool bHasZ = false;
    double MinZ = 0, MaxZ = 0;   // over written (valid or filled) vertices
    bool bSkipped = false;
    FGeoVec2 MinRouteM{};
    // ClipToValidData: components removed from the planned block (0 when unclipped).
    int ClippedComponents = 0;
    int PlannedComponentsX = 0, PlannedComponentsY = 0;
};

struct FLandscapeZPolicy
{
    double LocationZM = 0;  // seam-group height relative to the route origin
    double ScaleZ = 1;      // Unreal actor Scale.Z (cm per local unit)
    double StepCm() const { return ScaleZ/128.; }
    double HalfRangeM() const { return 256.*ScaleZ/100.; }
};

struct FLandscapePlan
{
    FLandscapeLayoutSpec Layout;
    double CellM = 1;
    FGeoVec2 GridOrigin{};
    ELandscapeNoDataPolicy Policy = ELandscapeNoDataPolicy::Refuse;
    std::vector<FLandscapeBlockPlan> Blocks; // sorted by (By, Bx)
    int UsedBlocks = 0, UsedComponents = 0;
    std::int64_t Vertices = 0, Valid = 0, Missing = 0, Filled = 0;
    // Valid source samples inside the planned blocks that no generated block covers
    // (skipped or clipped away). Reported as a warning, never dropped silently.
    std::int64_t UncoveredValid = 0;
    int ClippedComponents = 0, SkippedIncompleteBlocks = 0;
    bool bHasZ = false;
    double MinZ = 0, MaxZ = 0;
    // Union vertex rectangle of all used blocks; Heights/Flags hold the values written.
    int UnionI0 = 0, UnionJ0 = 0, UnionWidth = 0, UnionHeight = 0;
    std::vector<double> Heights;
    std::vector<std::uint8_t> Flags; // 0 missing, 1 source sample, 2 filled
    FLandscapeZPolicy Z;
    std::uint64_t EstimatedResidentBytes = 0, EstimatedPeakBytes = 0;

    double HeightAt(int I, int J) const { return Heights[std::size_t(J-UnionJ0)*UnionWidth+(I-UnionI0)]; }
    std::uint8_t FlagAt(int I, int J) const { return Flags[std::size_t(J-UnionJ0)*UnionWidth+(I-UnionI0)]; }
    FGeoVec2 VertexRouteM(int I, int J) const { return {GridOrigin.X+I*CellM, GridOrigin.Y+J*CellM}; }
};

struct FLandscapeRegion
{
    FGeoBox2 RouteBox;                      // inclusive route metres
    std::function<bool(FGeoVec2)> Include;  // optional corridor: keeps blocks with an included vertex
};

// Requires an axis-aligned square PixelIsPoint route grid as produced by UnpackRaster.
// The block lattice is anchored at the route origin (block key 0,0 starts at route 0,0), so
// keys and borders do not depend on the import extent. The grid origin must lie on the route
// cell lattice, as 005.5 imports guarantee. It is not the L0 tile lattice. Edge blocks shrink to the components overlapping
// the region. Vertices outside the grid count as missing. Never invents heights unless
// Policy == FillFlagged.
RAILWAYGEO_API bool PlanLandscape(const FRasterGrid& Grid, const FLandscapeRegion& Region,
    const FLandscapeLayoutSpec& Layout, ELandscapeNoDataPolicy Policy, double HeadroomM,
    FLandscapePlan& Out, std::string& Why);

// One Location.Z / Scale.Z for all blocks of a generation (seam group). Headroom keeps
// room for additive artist layers; the representable range is LocationZ +- HalfRange.
RAILWAYGEO_API bool ChooseZPolicy(double MinZ, double MaxZ, double HeadroomM, FLandscapeZPolicy& Out);
RAILWAYGEO_API bool FitsZPolicy(const FLandscapeZPolicy&, double MinZ, double MaxZ);

// Mirrors LandscapeDataAccess::GetTexHeight/GetLocalHeight (float arithmetic, UE 5.9) for
// SetHeightmapData world heights. Returns false when the engine would clamp.
RAILWAYGEO_API bool EncodeLandscapeHeight(double WorldZCm, double ActorZCm, double ScaleZ, std::uint16_t& Stored);
RAILWAYGEO_API double DecodeLandscapeHeight(std::uint16_t Stored, double ActorZCm, double ScaleZ);
// Recovers the stored value from a GetHeightmapData world height.
RAILWAYGEO_API std::uint16_t RecoverLandscapeStored(double WorldZCm, double ActorZCm, double ScaleZ);

// EDITOR_INTEGRATION §9 trackbed footprint, route frame metres. Z of each polyline vertex is
// the profile reference line P(s); the underside lies UndersideOffsetM below it.
struct FTrackbedFootprint
{
    std::vector<FGeoVec3> Polyline;
    double LeftHalfWidthM = 0, RightHalfWidthM = 0, UndersideOffsetM = 0;
    std::string SourceHash;
};
struct FConformanceSpec { double ClearanceM = 0.05, BlendWidthM = 5; };

RAILWAYGEO_API bool ValidateFootprint(const FTrackbedFootprint&, const FConformanceSpec&, std::string& Why);
// Additive, never positive. Full lowering to underside - clearance inside the half width,
// linear blend to zero across BlendWidthM. Outside the polyline ends there is no effect.
RAILWAYGEO_API double ConformanceDelta(const FTrackbedFootprint&, const FConformanceSpec&, FGeoVec2 P, double TerrainZ);
}
