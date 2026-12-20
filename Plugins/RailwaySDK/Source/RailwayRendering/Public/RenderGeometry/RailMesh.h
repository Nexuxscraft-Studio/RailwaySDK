#pragma once
#include "RenderGeometry/RailProfile.h"
namespace Railway::Rendering
{
enum class ERailMeshRepeat : std::uint8_t { ExactClip, StretchToFit };
enum class ERailMeshUv : std::uint8_t { Imported, TrackDistance };
enum class ERailMeshNormals : std::uint8_t { Jacobian, FrameRotation };
struct FRailMeshSection { std::uint32_t FirstIndex = 0, IndexCount = 0; std::uint16_t Slot = 0; };
struct FRailMeshLodDesc {                         // converted segment, (ξ, u, v) metres, right rail, proper orientation
    std::vector<std::array<float,3>> Positions, Normals;
    std::vector<std::array<float,4>> TangentsAndSigns;   // xyz tangent, w binormal sign
    std::vector<std::vector<std::array<float,2>>> Uvs;   // 1..3 channels → buffer UV0, UV1, UV3
    std::vector<std::uint8_t> SeamFlags;                 // 0 interior, 1 start loop, 2 end loop (boundary rule by flag)
    std::vector<std::array<std::uint8_t,4>> Colors;      // empty or one per vertex, linear RGBA8
    std::vector<std::uint32_t> Indices; std::vector<FRailMeshSection> Sections;
};
struct FRailMeshDesc {
    std::string Id; std::vector<FRailMeshLodDesc> Lods;
    double SegmentLength = 0;   // (double)float32(end-loop ξ), CUSTOM_RAIL_MESH_DEFORMATION §3.2
    ERailMeshRepeat Repeat = ERailMeshRepeat::ExactClip; double PhaseOffset = 0, MaxStretch = 0.05;
    ERailMeshUv UvMode = ERailMeshUv::Imported; double TrackDistanceTile = 1; std::int32_t UvSpanTiles = 1;
    ERailMeshNormals NormalMode = ERailMeshNormals::Jacobian;
    bool bGaugeExplicit = false; double GaugeSlice = 0.5, GaugeFaceLateral = 0;
    double MinStretch = 0.5, MaxStretchRatio = 1.5;
    std::vector<float> SourceSlices;                     // distinct ξ values (snapping)
    std::uint64_t SourceHash = 0;
};
struct FCompiledRailMesh {                          // immutable, shared by workers
    FRailMeshDesc Mesh;                             // validated copy, un-inclined (β is applied by the deformation map)
    double OriginLateral = 0 /*w0*/, SeatDepth = 0 /*H_seat*/, FootCentreLateral = 0;
    std::array<double,2> InclinedBoxMin{}, InclinedBoxMax{};   // (u', v') bounding box after inclination
    double Inclination = 0;
};
RAILWAYRENDERING_API ERenderStatus CompileRailMesh(const FRailMeshDesc&, const FRailInstallDesc&, const FGaugeParams&,
                              FCompiledRailMesh& Out, FRenderReport&);
// Segment grid for one visual range (d range in metres); evaluated once per range, never per chunk.
struct RAILWAYRENDERING_API FRailMeshRepeatPlan { double Anchor = 0, EffectiveLength = 0, Lambda = 1; std::int64_t First = 0, Last = 0;
                             double RangeEnd = 0; bool bFit = false; double Boundary(std::int64_t K) const; };
RAILWAYRENDERING_API ERenderStatus PlanRailMeshRepeat(const FCompiledRailMesh&, double D0, double D1, FRailMeshRepeatPlan& Out, FRenderReport&);
}
