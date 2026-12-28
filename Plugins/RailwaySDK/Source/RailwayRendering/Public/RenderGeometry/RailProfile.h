#pragma once
#include "RenderGeometry/CrossSection.h"
#include <array>

namespace Railway::Rendering
{
enum class EProfileEdge : std::uint8_t
{
    Hard,
    Soft
};
struct FProfileVertex
{
    double U = 0, V = 0;
    EProfileEdge Edge = EProfileEdge::Hard;
    std::uint8_t Region = 0;
};
struct FRailProfileDesc
{
    std::string Id;
    std::vector<std::vector<FProfileVertex>> Lods;
    std::vector<double> LodMaxDeviation;
    std::uint16_t RegionCount = 1;
    std::vector<std::string> Regions;
    bool bSynthetic = false;
    std::string Source, License, Validity, Notes;
};
struct FRailInstallDesc
{
    double Inclination = 0, SeatPadThickness = 0, MaxWidthMismatch = .002, MaxWidthError = 0;
    // Synthetic previews only. Authored alignments always supply their own width.
    bool bDeriveCantWidth = false;
};
struct FSectionVertex
{
    double W = 0, Z = 0;
    EAnchor Anchor = EAnchor::Track;
    EProfileEdge Edge = EProfileEdge::Hard;
    std::uint8_t Region = 0;
};
struct FTrackbedSectionDesc
{
    std::vector<FSectionVertex> TopSurface;
    bool bSleeperBottomDatum = false;
    double TileAlong = 1, TileAcross = 1;
    std::uint16_t RegionCount = 1;
    double SideDepth = 0; // height of vertical sides below the outer points, with an underside; 0: open surface
    bool bBallast = false; // simple ballast form, which can change into another one of this form
};
struct FRingEntry
{
    std::uint16_t ProfileVertex;
    double W, Z, NU, NV, DU, DV, Perimeter;
    std::uint8_t Region;
    EAnchor Anchor;
};
struct FRingStrip
{
    std::uint16_t Out, In;
    std::uint8_t Region;
};
struct FCompiledSection
{
    std::vector<FRingEntry> Ring;
    std::vector<FRingStrip> Strips;
    std::vector<std::array<std::uint16_t, 3>> CapTriangles;
    bool bClosed = true;
    double TileAlong = 1, TileAcross = 1;
    double Perimeter = 0, MaxRadius = 0, Area = 0;
    bool bBallast = false;
    std::uint8_t EndRegion = 0; // trackbed: material region of its sides, underside and end faces
};
struct FCompiledRail
{
    std::vector<FCompiledSection> Lods;
    double OriginLateral = 0, SeatDepth = 0, FootCentreLateral = 0;
};
RAILWAYRENDERING_API ERenderStatus CompileRailProfile(const FRailProfileDesc &, const FRailInstallDesc &,
                                                      const FGaugeParams &,
                                                      const std::vector<double> &LodChordTolerance, FCompiledRail &,
                                                      FRenderReport &);
RAILWAYRENDERING_API ERenderStatus CompileTrackbed(const FTrackbedSectionDesc &, double SeatDepth, double SleeperHeight,
                                                   FCompiledSection &, FRenderReport &);
RAILWAYRENDERING_API FRailProfileDesc SyntheticRailA();
RAILWAYRENDERING_API FTrackbedSectionDesc SyntheticBedA();
} // namespace Railway::Rendering
