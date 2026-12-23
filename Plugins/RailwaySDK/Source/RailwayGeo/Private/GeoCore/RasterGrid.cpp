#include "GeoCore/RasterGrid.h"
#include <limits>

namespace Railway::Geo
{
namespace RasterDetail
{
using Result = TGeoResult<double>;
bool Finite(FGeoVec2 P) { return std::isfinite(P.X) && std::isfinite(P.Y); }
double Det(const FRasterGrid& G) { return G.Column.X*G.Row.Y-G.Row.X*G.Column.Y; }
bool Geometry(const FRasterGrid& G)
{
    return G.Width>=2 && G.Height>=2 && Finite(G.Origin) && Finite(G.Row) && Finite(G.Column)
        && std::isfinite(Det(G)) && Det(G)!=0 && G.Bounds().IsValid()
        && (G.Convention==ESampleConvention::PixelIsArea || G.Convention==ESampleConvention::PixelIsPoint);
}
bool Same(FGeoVec2 A,FGeoVec2 B) { return A.X==B.X && A.Y==B.Y; }
Result Read(const FRasterGrid& G,int I,int J)
{
    const auto K=std::size_t(J)*G.Width+I;
    return G.Valid[K] && std::isfinite(G.Values[K]) ? Result::Success(G.Values[K]) : Result::Failure(EGeoStatus::NoData);
}

template<class Reader>
Result Interpolate(FGeoVec2 P,int I,int J,Reader Get)
{
    double Z[4];
    for (int K=0; K<4; ++K)
    {
        const auto V=Get(I+K%2,J+K/2);
        if (!V.IsOk()) return V;
        Z[K]=V.Value();
    }
    return Result::Success(std::lerp(std::lerp(Z[0],Z[1],P.X-I),std::lerp(Z[2],Z[3],P.X-I),P.Y-J));
}
}

FGeoVec2 FRasterGrid::Position(double I,double J) const
{
    const double Offset=Convention==ESampleConvention::PixelIsArea ? .5 : 0.;
    return {Origin.X+(I+Offset)*Column.X+(J+Offset)*Row.X,
            Origin.Y+(I+Offset)*Column.Y+(J+Offset)*Row.Y};
}

FGeoVec2 FRasterGrid::Index(FGeoVec2 P) const
{
    const auto First=Position(0,0);
    const double X=P.X-First.X,Y=P.Y-First.Y,D=RasterDetail::Det(*this);
    return {(X*Row.Y-Y*Row.X)/D,(Y*Column.X-X*Column.Y)/D};
}

FGeoBox2 FRasterGrid::Bounds() const
{
    FGeoBox2 Box{Position(0,0),Position(0,0)};
    for (auto P : {Position(Width-1.,0),Position(0,Height-1.),Position(Width-1.,Height-1.)})
    {
        if (!RasterDetail::Finite(P)) return {P,P};
        Box.Min={std::min(Box.Min.X,P.X),std::min(Box.Min.Y,P.Y)};
        Box.Max={std::max(Box.Max.X,P.X),std::max(Box.Max.Y,P.Y)};
    }
    return Box;
}

bool FRasterGrid::IsValid() const
{
    return RasterDetail::Geometry(*this) && std::uint64_t(Width)*Height==Values.size() && Values.size()==Valid.size();
}

std::optional<std::pair<double,double>> FRasterGrid::Range() const
{
    std::optional<std::pair<double,double>> R;
    if (!IsValid()) return R;
    for (std::size_t K=0; K<Values.size(); ++K)
    {
        const double Z=Values[K];
        if (!Valid[K] || !std::isfinite(Z)) continue;
        if (!R) R.emplace(Z,Z);
        R->first=std::min(R->first,Z);
        R->second=std::max(R->second,Z);
    }
    return R;
}

TGeoResult<double> FRasterGrid::Sample(double X,double Y,bool Bilinear) const
{
    using namespace RasterDetail;
    if (!IsValid() || !Finite({X,Y})) return Result::Failure(EGeoStatus::InvalidInput);
    const auto P=Index({X,Y});
    if (!Finite(P) || P.X<0 || P.Y<0 || P.X>Width-1 || P.Y>Height-1)
        return Result::Failure(EGeoStatus::OutsideCoverage);
    if (!Bilinear) return Read(*this,int(std::round(P.X)),int(std::round(P.Y)));
    return Interpolate(P,std::min(int(P.X),Width-2),std::min(int(P.Y),Height-2),
        [this](int I,int J){ return Read(*this,I,J); });
}

EGeoStatus FRasterMosaic::CheckOverlaps(
    const std::function<void(const FRasterGrid&,const FRasterGrid&,double)>& Warn,
    const std::function<bool()>& Cancel) const
{
    using namespace RasterDetail;
    for (std::size_t N=0; N<Tiles.size(); ++N)
    {
        const auto& A=Tiles[N];
        if (!A.IsValid()) return EGeoStatus::InvalidInput;
        if (Cancel && Cancel()) return EGeoStatus::Cancelled;
        for (const auto& B:Tiles.first(N))
        {
            if (A.HorizontalCrs!=B.HorizontalCrs || A.VerticalCrs!=B.VerticalCrs || A.HeightKind!=B.HeightKind)
                return EGeoStatus::InvalidInput;
            if (!Same(A.Column,B.Column) || !Same(A.Row,B.Row)) continue;
            const auto Q=B.Index(A.Position(0,0));
            if (!Finite(Q) || Q.X<=-A.Width || Q.Y<=-A.Height || Q.X>=B.Width || Q.Y>=B.Height ||
                std::abs(Q.X-std::round(Q.X))>1.e-7 || std::abs(Q.Y-std::round(Q.Y))>1.e-7) continue;
            const int X=int(std::round(Q.X)), Y=int(std::round(Q.Y));
            double MaxDelta=0;
            const int EndX=int(std::min<long long>(A.Width,static_cast<long long>(B.Width)-X));
            const int EndY=int(std::min<long long>(A.Height,static_cast<long long>(B.Height)-Y));
            for (int J=std::max(0,-Y); J<EndY; ++J)
            {
                if (Cancel && !(J%128) && Cancel()) return EGeoStatus::Cancelled;
                for (int I=std::max(0,-X); I<EndX; ++I)
                {
                    auto U=Read(A,I,J), V=Read(B,I+X,J+Y);
                    if (U.IsOk() && V.IsOk())
                    {
                        const double Lo=std::min(U.Value(),V.Value()), Hi=std::max(U.Value(),V.Value());
                        if (Hi>Lo+0.01) MaxDelta=std::max(MaxDelta,Hi-Lo);
                    }
                }
            }
            if (MaxDelta>0 && Warn) Warn(B,A,MaxDelta);
        }
    }
    return EGeoStatus::Ok;
}

TGeoResult<double> FRasterMosaic::Sample(double X,double Y,bool Bilinear) const
{
    using namespace RasterDetail;
    if (Tiles.empty() || !Finite({X,Y})) return Result::Failure(EGeoStatus::InvalidInput);
    const auto& First=Tiles.front();
    Result Best=Result::Failure(EGeoStatus::OutsideCoverage);
    for (const auto& G : Tiles)
        if (G.HorizontalCrs!=First.HorizontalCrs || G.VerticalCrs!=First.VerticalCrs
            || G.HeightKind!=First.HeightKind || !G.IsValid())
            return Result::Failure(EGeoStatus::InvalidInput);
    for (const auto& G : Tiles)
    {
        const auto P=G.Index({X,Y});
        if (!Finite(P) || P.X<=-1 || P.Y<=-1 || P.X>=G.Width || P.Y>=G.Height) continue;
        auto V=G.Sample(X,Y,Bilinear);
        if (Bilinear && Tiles.size()>1 && (!V.IsOk() || &G!=&First))
        {
            // Complete the stencil from aligned neighbours only.
            auto Gather=[&](int I,int J)
            {
                Result Found=Result::Failure(EGeoStatus::OutsideCoverage);
                for (const auto& H : Tiles)
                {
                    if (!Same(G.Column,H.Column) || !Same(G.Row,H.Row)) continue;
                    const auto Q=H.Index(G.Position(I,J));
                    if (!Finite(Q) || std::abs(Q.X-std::round(Q.X))>1.e-7 || std::abs(Q.Y-std::round(Q.Y))>1.e-7
                        || Q.X<-.5 || Q.Y<-.5 || Q.X>=H.Width-.5 || Q.Y>=H.Height-.5) continue;
                    auto S=Read(H,int(std::round(Q.X)),int(std::round(Q.Y)));
                    if (S.IsOk()) return S;
                    Found=S;
                }
                return Found;
            };
            V=Interpolate(P,P.X==G.Width-1 ? G.Width-2 : int(std::floor(P.X)),
                P.Y==G.Height-1 ? G.Height-2 : int(std::floor(P.Y)),Gather);
        }
        if (V.Status()==EGeoStatus::InvalidInput) return V;
        if (V.Status()==EGeoStatus::NoData && !Best.IsOk()) Best=V;
        if (V.IsOk()) return V;
    }
    return Best;
}

namespace RasterDetail
{
// Sutherland-Hodgman in source index space. Translate before computing
// areas to avoid cancellation at large projected eastings.
double Overlap(const FGeoVec2 (&Quad)[4],int I,int J)
{
    FGeoVec2 Buffers[2][16];
    for (int K=0; K<4; ++K) Buffers[0][K]={Quad[K].X-I,Quad[K].Y-J};
    int N=4;
    for (int Edge=0; Edge<4 && N; ++Edge)
    {
        auto Distance=[Edge](FGeoVec2 P){ return .5+(Edge%2 ? -1. : 1.)*(Edge<2 ? P.X : P.Y); };
        auto* In=Buffers[Edge%2];
        auto* Out=Buffers[1-Edge%2];
        int Count=0;
        for (int K=0; K<N; ++K)
        {
            const auto A=In[K],B=In[(K+1)%N];
            const double D=Distance(A),E=Distance(B);
            if (D>=0) Out[Count++]=A;
            if ((D>=0)!=(E>=0))
            {
                const double T=D/(D-E);
                Out[Count++]={std::lerp(A.X,B.X,T),std::lerp(A.Y,B.Y,T)};
            }
        }
        N=Count;
    }
    double Sum=0;
    for (int K=0; K<N; ++K)
    {
        const auto A=Buffers[0][K],B=Buffers[0][(K+1)%N];
        Sum+=A.X*B.Y-A.Y*B.X;
    }
    return .5*std::abs(Sum);
}
}

TGeoResult<double> FRasterMosaic::Filter(FGeoVec2 Centre,const FGeoVec2 (&Corners)[4]) const
{
    using namespace RasterDetail;
    const FRasterGrid* Base=nullptr;
    for (const auto& G : Tiles)
    {
        if (!G.IsValid()) return Result::Failure(EGeoStatus::InvalidInput);
        const auto P=G.Index(Centre);
        if (P.X>=-.5 && P.Y>=-.5 && P.X<=G.Width-.5 && P.Y<=G.Height-.5
            && G.Sample(Centre.X,Centre.Y,false).IsOk()) { Base=&G; break; }
    }
    if (!Base) return Sample(Centre.X,Centre.Y);
    FGeoVec2 Q[4];
    double L=1.e9,T=1.e9,R=-1.e9,B=-1.e9;
    for (int K=0; K<4; ++K)
    {
        const auto P=Base->Index(Corners[K]);
        if (!Finite(P) || std::abs(P.X)>1.e9 || std::abs(P.Y)>1.e9) return Result::Failure(EGeoStatus::OutOfDomain);
        Q[K]=P;
        L=std::min(L,P.X); R=std::max(R,P.X); T=std::min(T,P.Y); B=std::max(B,P.Y);
    }
    const auto Length=[](FGeoVec2 A,FGeoVec2 C){return std::hypot(A.X-C.X,A.Y-C.Y);};
    if (std::max(Length(Q[0],Q[1]),Length(Q[0],Q[3]))<2.) return Sample(Centre.X,Centre.Y);
    if ((R-L+2)*(B-T+2)>1048576.) return Result::Failure(EGeoStatus::OutOfDomain);
    double Sum=0,Area=0;
    for (int J=int(std::floor(T+.5)); J<=int(std::ceil(B-.5)); ++J)
        for (int I=int(std::floor(L+.5)); I<=int(std::ceil(R-.5)); ++I)
        {
            const double Weight=Overlap(Q,I,J);
            if (Weight<=1.e-14) continue;
            const auto P=Base->Position(I,J);
            const auto H=Sample(P.X,P.Y,false);
            if (!H.IsOk()) return H;
            Sum+=Weight*H.Value();
            Area+=Weight;
        }
    if (!(Area>0) || !std::isfinite(Sum)) return Result::Failure(EGeoStatus::OutOfDomain);
    return Result::Success(Sum/Area);
}
EGeoStatus ResampleRoute(FRasterGrid& Target,const FRasterMosaic& Mosaic,
    const std::function<TGeoResult<FGeoVec2>(FGeoVec2)>& ToSource,
    const std::function<TGeoResult<double>(FGeoVec2,double)>& ToRouteHeight,
    const std::function<bool(FGeoVec2)>& Include,const std::function<bool(int)>& Cancel)
{
    if (!RasterDetail::Geometry(Target) || !ToSource || !ToRouteHeight) return EGeoStatus::InvalidInput;
    const auto N=std::uint64_t(Target.Width)*Target.Height;
    if (N>64ull*1024*1024) return EGeoStatus::OutOfDomain;
    if (Cancel && Cancel(0)) return EGeoStatus::Cancelled;
    std::vector<double> Values(N);
    std::vector<std::uint8_t> Mask(N);
    // Neighbouring cells share their half-cell corners: transform each corner once per call.
    // Corner index C sits at I-.5, exactly the I+.5 of the previous cell, so results are
    // bitwise identical to transforming all four corners of every cell.
    struct FCorner { FGeoVec2 P{}; bool Ready=false; };
    std::vector<FCorner> Edges[2]={std::vector<FCorner>(std::size_t(Target.Width)+1),std::vector<FCorner>(std::size_t(Target.Width)+1)};
    for (int J=0; J<Target.Height; ++J)
    {
        if (J && Cancel && Cancel(J)) return EGeoStatus::Cancelled;
        if (J)
        {
            Edges[0].swap(Edges[1]);
            for (auto& E : Edges[1]) E.Ready=false;
        }
        for (int I=0; I<Target.Width; ++I)
        {
            const auto P=Target.Position(I,J);
            if (Include && !Include(P)) continue;
            const auto Q=ToSource(P);
            if (!Q.IsOk()) return Q.Status();
            FGeoVec2 Corners[4];
            for (int K=0; K<4; ++K)
            {
                const int CI=I+(K==1 || K==2 ? 1 : 0),Lower=K>=2 ? 1 : 0;
                auto& E=Edges[Lower][std::size_t(CI)];
                if (!E.Ready)
                {
                    const auto C=ToSource(Target.Position(CI-.5,J+Lower-.5));
                    if (!C.IsOk()) return C.Status();
                    E={C.Value(),true};
                }
                Corners[K]=E.P;
            }
            const auto Z=Mosaic.Filter(Q.Value(),Corners);
            if (Z.Status()==EGeoStatus::NoData || Z.Status()==EGeoStatus::OutsideCoverage) continue;
            if (!Z.IsOk()) return Z.Status();
            const auto H=ToRouteHeight(P,Z.Value());
            if (!H.IsOk()) return H.Status();
            if (!std::isfinite(H.Value())) return EGeoStatus::OutOfDomain;
            const auto K=std::size_t(J)*Target.Width+I;
            Values[K]=H.Value();
            Mask[K]=1;
        }
    }
    Target.Values.swap(Values);
    Target.Valid.swap(Mask);
    return EGeoStatus::Ok;
}

TGeoResult<FHeightSample> FRouteHeightField::HeightAt(double XM,double YM) const
{
    // Reuse immutable geometry validation for axis-aligned route grids.
    if (Ready && Data.Row.X==0 && Data.Column.Y==0 && std::isfinite(XM) && std::isfinite(YM))
    {
        using Fast=TGeoResult<FHeightSample>;
        const double X=(XM-First.X)/Data.Column.X,Y=(YM-First.Y)/Data.Row.Y;
        if (!(X>=0 && Y>=0 && X<=Data.Width-1 && Y<=Data.Height-1)) return Fast::Failure(EGeoStatus::OutsideCoverage);
        const int I=std::min(int(X),Data.Width-2),J=std::min(int(Y),Data.Height-2);
        const auto A=std::size_t(J)*Data.Width+I,B=A+Data.Width;
        const auto* V=Data.Valid.data();
        const auto* Z=Data.Values.data();
        if (!V[A] || !V[A+1] || !V[B] || !V[B+1] || !std::isfinite(Z[A]) || !std::isfinite(Z[A+1])
            || !std::isfinite(Z[B]) || !std::isfinite(Z[B+1])) return Fast::Failure(EGeoStatus::NoData);
        const double Value=std::lerp(std::lerp(Z[A],Z[A+1],X-I),std::lerp(Z[B],Z[B+1],X-I),Y-J);
        return Fast::Success({Value,std::numeric_limits<double>::quiet_NaN(),0,0});
    }
    const auto H=Data.Sample(XM,YM);
    using R=TGeoResult<FHeightSample>;
    return H.IsOk() ? R::Success({H.Value(),std::numeric_limits<double>::quiet_NaN(),0,0}) : R::Failure(H.Status());
}

bool FRouteHeightField::Covers(const FGeoBox2& Box,std::int32_t MinLevel) const
{
    if (MinLevel>0 || !Box.IsValid() || !Data.IsValid()) return false;
    int L=Data.Width,T=Data.Height,R=0,B=0;
    for (double X : {Box.Min.X,Box.Max.X})
        for (double Y : {Box.Min.Y,Box.Max.Y})
        {
            if (!HeightAt(X,Y).IsOk()) return false;
            const auto P=Data.Index({X,Y});
            const int I=std::min(int(P.X),Data.Width-2),J=std::min(int(P.Y),Data.Height-2);
            L=std::min(L,I); T=std::min(T,J); R=std::max(R,I+1); B=std::max(B,J+1);
        }
    for (int J=T; J<=B; ++J)
        for (int I=L; I<=R; ++I)
            if (!RasterDetail::Read(Data,I,J).IsOk()) return false;
    return true;
}
}
