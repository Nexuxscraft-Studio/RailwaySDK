#include "GeoCore/LandscapePlan.h"
#include <algorithm>
#include <deque>
#include <limits>

namespace Railway::Geo
{
namespace LandscapeDetail
{
constexpr std::int64_t MaxPlanVertices = 64LL*1024*1024;
constexpr int MaxResolution = 8192;

int FloorDiv(int A, int B) { return A >= 0 ? A/B : -((-A+B-1)/B); }

bool Fail(std::string& Why, const char* Reason)
{
    Why = Reason;
    return false;
}

bool QuadsAllowed(int Q)
{
    return Q==7 || Q==15 || Q==31 || Q==63 || Q==127 || Q==255;
}

// Estimates per vertex (TERRAIN_STREAMING §3, PERFORMANCE_STRATEGY GEO-PB-07):
// RGBA8 heightmap with mips for the final texture and three edit layers, 16-bit collision;
// peak adds double world-height arrays for write and read-back and the undo copy.
// Measured editor process growth for one 4081^2 block (Railway.Geo.Landscape.BlockPerformance,
// UE 5.9, D3D12): about 270 B retained and 310 B peak per vertex, including engine render and
// collision resources. Single measurement on one machine; an estimate, not a bound.
constexpr std::uint64_t ResidentBytesPerVertex = 272;
constexpr std::uint64_t PeakBytesPerVertex = 312;
}

bool ValidateLayout(const FLandscapeLayoutSpec& L, std::string& Why)
{
    using namespace LandscapeDetail;
    if (!QuadsAllowed(L.QuadsPerSection)) return Fail(Why,"Quads per section must be 7, 15, 31, 63, 127 or 255");
    if (L.SectionsPerComponent!=1 && L.SectionsPerComponent!=2) return Fail(Why,"Sections per component must be 1 or 2");
    if (L.ComponentsPerBlock<1 || L.ComponentsPerBlock>32) return Fail(Why,"Components per block must be 1 to 32");
    if (L.bWorldPartition && L.ComponentsPerBlock>16)
        return Fail(Why,"World Partition landscapes allow at most 16 components per axis without regions");
    if (L.WorldPartitionGridSize<1 || L.WorldPartitionGridSize>16) return Fail(Why,"World Partition grid size must be 1 to 16");
    if (std::int64_t(L.BlockQuads())+1>MaxResolution) return Fail(Why,"Block exceeds 8192 vertices per axis");
    return true;
}

bool ChooseZPolicy(double MinZ, double MaxZ, double HeadroomM, FLandscapeZPolicy& Out)
{
    if (!std::isfinite(MinZ) || !std::isfinite(MaxZ) || MinZ>MaxZ || !std::isfinite(HeadroomM) || HeadroomM<0)
        return false;
    const double Half = (MaxZ-MinZ)/2+HeadroomM;
    // 255 instead of 256 local units leaves a margin against float rounding at the range ends.
    double Scale = std::max(1., Half*100./255.);
    // Quantise Scale.Z to 1/1024 so stored settings are exact decimal-free binary fractions.
    Scale = std::ceil(Scale*1024.)/1024.;
    Out.LocationZM = (MinZ+MaxZ)/2;
    Out.ScaleZ = Scale;
    return std::isfinite(Out.LocationZM) && std::isfinite(Out.ScaleZ);
}

bool FitsZPolicy(const FLandscapeZPolicy& Z, double MinZ, double MaxZ)
{
    const double Limit = 255.*Z.ScaleZ/100.;
    return std::isfinite(MinZ) && std::isfinite(MaxZ) && MinZ>=Z.LocationZM-Limit && MaxZ<=Z.LocationZM+Limit;
}

bool EncodeLandscapeHeight(double WorldZCm, double ActorZCm, double ScaleZ, std::uint16_t& Stored)
{
    if (!std::isfinite(WorldZCm) || !std::isfinite(ActorZCm) || !(ScaleZ>0)) return false;
    const float Local = static_cast<float>((WorldZCm-ActorZCm)/ScaleZ);
    const float Value = Local*128.f+32768.f;
    if (!(Value>=0.f && Value<=65535.f)) return false;
    Stored = static_cast<std::uint16_t>(static_cast<int>(std::floor(Value+0.5f)));
    return true;
}

double DecodeLandscapeHeight(std::uint16_t Stored, double ActorZCm, double ScaleZ)
{
    const float Local = (static_cast<float>(Stored)-32768.f)*(1.f/128.f);
    return ActorZCm+double(Local)*ScaleZ;
}

std::uint16_t RecoverLandscapeStored(double WorldZCm, double ActorZCm, double ScaleZ)
{
    const double Value = (WorldZCm-ActorZCm)/ScaleZ*128.+32768.;
    return static_cast<std::uint16_t>(std::clamp(std::floor(Value+.5),0.,65535.));
}

bool PlanLandscape(const FRasterGrid& G, const FLandscapeRegion& Region, const FLandscapeLayoutSpec& Layout,
    ELandscapeNoDataPolicy Policy, double HeadroomM, FLandscapePlan& Out, std::string& Why)
{
    using namespace LandscapeDetail;
    Why.clear();
    if (!G.IsValid() || G.Convention!=ESampleConvention::PixelIsPoint || !(G.Column.X>0)
        || G.Column.X!=G.Row.Y || G.Column.Y!=0 || G.Row.X!=0)
        return Fail(Why,"Expected an axis-aligned square route point grid");
    if (!ValidateLayout(Layout,Why)) return false;
    const auto& Box = Region.RouteBox;
    if (!Box.IsValid() || Box.Min.X==Box.Max.X || Box.Min.Y==Box.Max.Y) return Fail(Why,"Invalid generation region");
    if (!std::isfinite(HeadroomM) || HeadroomM<0) return Fail(Why,"Invalid vertical headroom");

    FLandscapePlan P;
    P.Layout = Layout;
    P.CellM = G.Column.X;
    P.GridOrigin = G.Origin;
    P.Policy = Policy;
    const int CQ = Layout.ComponentQuads(), CPB = Layout.ComponentsPerBlock;
    const double Cell = P.CellM;
    // The lattice is anchored at the route origin, not at the import extent: grid vertex i is
    // route lattice vertex i+OX. Blocks of different imports or re-imports of the same route
    // therefore get the same keys and borders wherever they cover the same ground.
    const double FX = G.Origin.X/Cell, FY = G.Origin.Y/Cell;
    if (!(std::abs(FX)<1e9 && std::abs(FY)<1e9)
        || std::abs(FX-std::round(FX))>1e-6 || std::abs(FY-std::round(FY))>1e-6)
        return Fail(Why,"Height field origin is not on the route cell lattice; reimport it");
    const int OX = int(std::round(FX)), OY = int(std::round(FY));
    auto IndexRange = [&](double Lo, double Hi, int& C0, int& C1)
    {
        const double A = std::floor(Lo/Cell+1e-9), B = std::ceil(Hi/Cell-1e-9);
        if (!(std::abs(A)<1e9 && std::abs(B)<1e9)) return false;
        C0 = FloorDiv(int(A),CQ);
        C1 = std::max(C0,FloorDiv(int(B)-1,CQ));
        return true;
    };
    int CX0, CX1, CY0, CY1;
    if (!IndexRange(Box.Min.X,Box.Max.X,CX0,CX1) || !IndexRange(Box.Min.Y,Box.Max.Y,CY0,CY1))
        return Fail(Why,"Generation region too far from the route origin");
    if ((std::int64_t(CX1-CX0+1)*CQ+1)*(std::int64_t(CY1-CY0+1)*CQ+1)>MaxPlanVertices)
        return Fail(Why,"Generation region exceeds 64M vertices; choose a smaller region");

    auto Inside = [&](int I, int J) { return I>=0 && J>=0 && I<G.Width && J<G.Height; };
    auto SourceValid = [&](int I, int J)
    {
        if (!Inside(I,J)) return false;
        const std::size_t K = std::size_t(J)*G.Width+I;
        return G.Valid[K]!=0 && std::isfinite(G.Values[K]);
    };

    for (int By = FloorDiv(CY0,CPB); By<=FloorDiv(CY1,CPB); ++By)
    for (int Bx = FloorDiv(CX0,CPB); Bx<=FloorDiv(CX1,CPB); ++Bx)
    {
        FLandscapeBlockPlan B;
        B.Bx = Bx; B.By = By;
        const int C0x = std::max(CX0,Bx*CPB), C1x = std::min(CX1,Bx*CPB+CPB-1);
        const int C0y = std::max(CY0,By*CPB), C1y = std::min(CY1,By*CPB+CPB-1);
        B.ComponentsX = C1x-C0x+1; B.ComponentsY = C1y-C0y+1;
        B.I0 = C0x*CQ-OX; B.J0 = C0y*CQ-OY;
        B.VerticesX = B.ComponentsX*CQ+1; B.VerticesY = B.ComponentsY*CQ+1;
        B.MinRouteM = P.VertexRouteM(B.I0,B.J0);
        bool Included = !Region.Include;
        for (int J=0; J<B.VerticesY && !Included; ++J)
        for (int I=0; I<B.VerticesX && !Included; ++I)
            Included = Region.Include(P.VertexRouteM(B.I0+I,B.J0+J));
        B.bSkipped = !Included;
        P.Blocks.push_back(B);
    }

    // Union rectangle of all included blocks, read once so shared borders come from one sample.
    int I0 = std::numeric_limits<int>::max(), J0 = I0, I1 = std::numeric_limits<int>::min(), J1 = I1;
    for (const auto& B : P.Blocks)
    {
        if (B.bSkipped) continue;
        I0 = std::min(I0,B.I0); J0 = std::min(J0,B.J0);
        I1 = std::max(I1,B.I0+B.VerticesX-1); J1 = std::max(J1,B.J0+B.VerticesY-1);
    }
    if (I0>I1) return Fail(Why,"No landscape block intersects the selected corridor");
    P.UnionI0 = I0; P.UnionJ0 = J0; P.UnionWidth = I1-I0+1; P.UnionHeight = J1-J0+1;
    const std::size_t N = std::size_t(P.UnionWidth)*P.UnionHeight;
    P.Heights.assign(N,0.);
    P.Flags.assign(N,0);
    for (int J=J0; J<=J1; ++J)
    for (int I=I0; I<=I1; ++I)
    {
        if (!SourceValid(I,J)) continue;
        const std::size_t K = std::size_t(J-J0)*P.UnionWidth+(I-I0);
        P.Heights[K] = G.Values[std::size_t(J)*G.Width+I];
        P.Flags[K] = 1;
    }

    auto CountBlock = [&](FLandscapeBlockPlan& B)
    {
        B.Valid = B.Missing = 0;
        B.IncompleteComponents = 0;
        for (int CY=0; CY<B.ComponentsY; ++CY)
        for (int CX=0; CX<B.ComponentsX; ++CX)
        {
            bool Incomplete = false;
            for (int J=0; J<=CQ && !Incomplete; ++J)
            for (int I=0; I<=CQ && !Incomplete; ++I)
                Incomplete = P.FlagAt(B.I0+CX*CQ+I,B.J0+CY*CQ+J)==0;
            B.IncompleteComponents += Incomplete;
        }
        for (int J=0; J<B.VerticesY; ++J)
        for (int I=0; I<B.VerticesX; ++I)
            ++(P.FlagAt(B.I0+I,B.J0+J) ? B.Valid : B.Missing);
    };
    for (auto& B : P.Blocks) if (!B.bSkipped) CountBlock(B);

    // Plan totals count each grid vertex once: neighbouring blocks share their border vertices.
    auto CountUnique = [&](std::int64_t& Valid, std::int64_t& Missing, std::int64_t& Filled)
    {
        std::vector<std::uint8_t> Covered(N,0);
        for (const auto& B : P.Blocks)
        {
            if (B.bSkipped) continue;
            for (int J=0; J<B.VerticesY; ++J)
            for (int I=0; I<B.VerticesX; ++I)
                Covered[std::size_t(B.J0+J-P.UnionJ0)*P.UnionWidth+(B.I0+I-P.UnionI0)] = 1;
        }
        Valid = Missing = Filled = 0;
        for (std::size_t K=0; K<N; ++K)
        {
            if (!Covered[K]) continue;
            ++(P.Flags[K] ? Valid : Missing);
            Filled += P.Flags[K]==2;
        }
    };
    std::int64_t Missing = 0, Unused1 = 0, Unused2 = 0;
    CountUnique(Unused1,Missing,Unused2);
    const FLandscapeBlockPlan* First = nullptr;
    for (const auto& B : P.Blocks)
        if (!B.bSkipped && B.Missing && !First) First = &B;
    if (Missing && Policy==ELandscapeNoDataPolicy::Refuse)
    {
        Why = "Refused: " + std::to_string(Missing) + " landscape vertices have no height (first block "
            + std::to_string(First->Bx) + "," + std::to_string(First->By) + ", " + std::to_string(First->IncompleteComponents)
            + " incomplete components). Narrow the region, skip incomplete blocks or explicitly fill and flag them";
        return false;
    }
    // Valid samples of the planned blocks, to report what skipping or clipping leaves uncovered.
    auto CoveredMask = [&]()
    {
        std::vector<std::uint8_t> Covered(N,0);
        for (const auto& B : P.Blocks)
        {
            if (B.bSkipped) continue;
            for (int J=0; J<B.VerticesY; ++J)
            for (int I=0; I<B.VerticesX; ++I)
                Covered[std::size_t(B.J0+J-P.UnionJ0)*P.UnionWidth+(B.I0+I-P.UnionI0)] = 1;
        }
        return Covered;
    };
    const std::vector<std::uint8_t> PlannedCover = CoveredMask();
    for (auto& B : P.Blocks) { B.PlannedComponentsX = B.ComponentsX; B.PlannedComponentsY = B.ComponentsY; }
    if (Policy==ELandscapeNoDataPolicy::SkipIncompleteBlocks)
        for (auto& B : P.Blocks) if (!B.bSkipped && B.Missing) { B.bSkipped = true; ++P.SkippedIncompleteBlocks; }
    if (Policy==ELandscapeNoDataPolicy::ClipToValidData)
    {
        // Landscape actors are rectangles of components: keep the largest rectangle of complete
        // components per block (deterministic: first maximum in scan order). No height is invented.
        for (auto& B : P.Blocks)
        {
            if (B.bSkipped || !B.Missing) continue;
            const int W = B.ComponentsX, H = B.ComponentsY;
            std::vector<std::uint8_t> Complete(std::size_t(W)*H,0);
            for (int CY=0; CY<H; ++CY)
            for (int CX=0; CX<W; ++CX)
            {
                bool Ok = true;
                for (int J=0; J<=CQ && Ok; ++J)
                for (int I=0; I<=CQ && Ok; ++I)
                    Ok = P.FlagAt(B.I0+CX*CQ+I,B.J0+CY*CQ+J)!=0;
                Complete[std::size_t(CY)*W+CX] = Ok;
            }
            // Prefix sums for O(1) rectangle checks.
            std::vector<int> Sum(std::size_t(W+1)*(H+1),0);
            for (int Y=0; Y<H; ++Y)
            for (int X=0; X<W; ++X)
                Sum[std::size_t(Y+1)*(W+1)+X+1] = Complete[std::size_t(Y)*W+X]+Sum[std::size_t(Y)*(W+1)+X+1]
                    +Sum[std::size_t(Y+1)*(W+1)+X]-Sum[std::size_t(Y)*(W+1)+X];
            auto Count = [&](int X0, int Y0, int X1, int Y1)
            {
                return Sum[std::size_t(Y1)*(W+1)+X1]-Sum[std::size_t(Y0)*(W+1)+X1]-Sum[std::size_t(Y1)*(W+1)+X0]+Sum[std::size_t(Y0)*(W+1)+X0];
            };
            int Best = 0, BX0 = 0, BY0 = 0, BW = 0, BH = 0;
            for (int Y0=0; Y0<H; ++Y0)
            for (int X0=0; X0<W; ++X0)
            for (int Y1=Y0+1; Y1<=H; ++Y1)
            for (int X1=X0+1; X1<=W; ++X1)
            {
                const int Area = (X1-X0)*(Y1-Y0);
                if (Area>Best && Count(X0,Y0,X1,Y1)==Area) { Best = Area; BX0 = X0; BY0 = Y0; BW = X1-X0; BH = Y1-Y0; }
            }
            B.ClippedComponents = W*H-Best;
            P.ClippedComponents += B.ClippedComponents;
            if (!Best) { B.bSkipped = true; continue; }
            B.I0 += BX0*CQ; B.J0 += BY0*CQ;
            B.ComponentsX = BW; B.ComponentsY = BH;
            B.VerticesX = BW*CQ+1; B.VerticesY = BH*CQ+1;
            B.MinRouteM = P.VertexRouteM(B.I0,B.J0);
            CountBlock(B);
        }
    }
    if (Policy==ELandscapeNoDataPolicy::SkipIncompleteBlocks || Policy==ELandscapeNoDataPolicy::ClipToValidData)
    {
        const std::vector<std::uint8_t> Cover = CoveredMask();
        for (std::size_t K=0; K<N; ++K) P.UncoveredValid += PlannedCover[K] && !Cover[K] && P.Flags[K]==1;
    }
    if (Policy==ELandscapeNoDataPolicy::FillFlagged && Missing)
    {
        // Deterministic multi-source breadth-first nearest-valid extension in index order.
        std::deque<std::size_t> Queue;
        for (std::size_t K=0; K<N; ++K) if (P.Flags[K]==1) Queue.push_back(K);
        if (Queue.empty()) return Fail(Why,"No valid height in the selected region");
        while (!Queue.empty())
        {
            const std::size_t K = Queue.front();
            Queue.pop_front();
            const int I = int(K%P.UnionWidth), J = int(K/P.UnionWidth);
            const int Next[4][2] = {{I-1,J},{I+1,J},{I,J-1},{I,J+1}};
            for (const auto& Q : Next)
            {
                if (Q[0]<0 || Q[1]<0 || Q[0]>=P.UnionWidth || Q[1]>=P.UnionHeight) continue;
                const std::size_t M = std::size_t(Q[1])*P.UnionWidth+Q[0];
                if (P.Flags[M]) continue;
                P.Flags[M] = 2;
                P.Heights[M] = P.Heights[K];
                Queue.push_back(M);
            }
        }
    }

    for (auto& B : P.Blocks)
    {
        if (B.bSkipped) continue;
        B.Filled = 0;
        B.bHasZ = false;
        for (int J=0; J<B.VerticesY; ++J)
        for (int I=0; I<B.VerticesX; ++I)
        {
            const auto F = P.FlagAt(B.I0+I,B.J0+J);
            if (!F) continue;
            B.Filled += F==2;
            const double Z = P.HeightAt(B.I0+I,B.J0+J);
            if (!B.bHasZ) { B.MinZ = B.MaxZ = Z; B.bHasZ = true; }
            B.MinZ = std::min(B.MinZ,Z); B.MaxZ = std::max(B.MaxZ,Z);
        }
        if (!B.bHasZ) { B.bSkipped = true; continue; }
        ++P.UsedBlocks;
        P.UsedComponents += B.ComponentsX*B.ComponentsY;
        P.Vertices += std::int64_t(B.VerticesX)*B.VerticesY;
        if (!P.bHasZ) { P.MinZ = B.MinZ; P.MaxZ = B.MaxZ; P.bHasZ = true; }
        P.MinZ = std::min(P.MinZ,B.MinZ); P.MaxZ = std::max(P.MaxZ,B.MaxZ);
    }
    if (!P.UsedBlocks) return Fail(Why,"No complete landscape block remains in the selected region");
    CountUnique(P.Valid,P.Missing,P.Filled);
    // Missing counts the source gaps; after FillFlagged they carry flag 2 and count as filled.
    if (Policy==ELandscapeNoDataPolicy::FillFlagged) P.Missing = P.Filled;
    if (!ChooseZPolicy(P.MinZ,P.MaxZ,HeadroomM,P.Z)) return Fail(Why,"Cannot derive a Z scale for the height range");
    P.EstimatedResidentBytes = std::uint64_t(P.Vertices)*ResidentBytesPerVertex;
    P.EstimatedPeakBytes = std::uint64_t(P.Vertices)*PeakBytesPerVertex;
    Out = std::move(P);
    return true;
}

bool ValidateFootprint(const FTrackbedFootprint& F, const FConformanceSpec& S, std::string& Why)
{
    using namespace LandscapeDetail;
    if (F.Polyline.size()<2) return Fail(Why,"Footprint needs at least two polyline vertices");
    for (std::size_t K=0; K<F.Polyline.size(); ++K)
    {
        const auto& V = F.Polyline[K];
        if (!std::isfinite(V.X) || !std::isfinite(V.Y) || !std::isfinite(V.Z)) return Fail(Why,"Nonfinite footprint vertex");
        if (K && V.X==F.Polyline[K-1].X && V.Y==F.Polyline[K-1].Y) return Fail(Why,"Repeated footprint vertex");
    }
    if (!(F.LeftHalfWidthM>0 && F.RightHalfWidthM>0 && F.LeftHalfWidthM<100 && F.RightHalfWidthM<100))
        return Fail(Why,"Footprint half widths must be between 0 and 100 m");
    if (!(F.UndersideOffsetM>=0 && F.UndersideOffsetM<10)) return Fail(Why,"Underside offset must be 0 to 10 m");
    if (!(S.ClearanceM>=0 && S.ClearanceM<10 && S.BlendWidthM>=0 && S.BlendWidthM<200))
        return Fail(Why,"Invalid conformance clearance or blend width");
    return true;
}

double ConformanceDelta(const FTrackbedFootprint& F, const FConformanceSpec& S, FGeoVec2 P, double TerrainZ)
{
    double Delta = 0;
    const std::size_t Segments = F.Polyline.size()-1;
    for (std::size_t K=0; K<Segments; ++K)
    {
        const auto& A = F.Polyline[K];
        const auto& B = F.Polyline[K+1];
        const double DX = B.X-A.X, DY = B.Y-A.Y, L2 = DX*DX+DY*DY;
        double T = ((P.X-A.X)*DX+(P.Y-A.Y)*DY)/L2;
        if ((K==0 && T<0) || (K+1==Segments && T>1)) continue;
        T = std::clamp(T,0.,1.);
        const double QX = A.X+T*DX, QY = A.Y+T*DY;
        const double L = std::sqrt(L2);
        // Route frame: X forward, Y right. Positive lateral offset is to the right.
        const double Lateral = (DX*(P.Y-A.Y)-DY*(P.X-A.X))/L;
        const double Distance = std::hypot(P.X-QX,P.Y-QY);
        const double Half = Lateral>=0 ? F.RightHalfWidthM : F.LeftHalfWidthM;
        double W = 0;
        if (Distance<=Half) W = 1;
        else if (S.BlendWidthM>0 && Distance<Half+S.BlendWidthM) W = 1-(Distance-Half)/S.BlendWidthM;
        if (W<=0) continue;
        const double Underside = std::lerp(A.Z,B.Z,T)-F.UndersideOffsetM-S.ClearanceM;
        Delta = std::min(Delta,W*std::min(0.,Underside-TerrainZ));
    }
    return Delta;
}
}
