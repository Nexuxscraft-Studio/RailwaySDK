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

TGeoResult<double> FRasterMosaic::Sample(double X,double Y,bool Bilinear) const
{
    using namespace RasterDetail;
    if (Tiles.empty() || !Finite({X,Y})) return Result::Failure(EGeoStatus::InvalidInput);
    const auto& First=Tiles.front();
    Result Best=Result::Failure(EGeoStatus::OutsideCoverage);
    bool Conflict=false;
    double Area=std::numeric_limits<double>::infinity();
    for (const auto& G : Tiles)
    {
        if (G.HorizontalCrs!=First.HorizontalCrs || G.VerticalCrs!=First.VerticalCrs
            || G.HeightKind!=First.HeightKind || !G.IsValid())
            return Result::Failure(EGeoStatus::InvalidInput);
        const auto P=G.Index({X,Y});
        if (!Finite(P) || P.X<=-1 || P.Y<=-1 || P.X>=G.Width || P.Y>=G.Height) continue;
        auto V=G.Sample(X,Y,Bilinear);
        if (Bilinear && V.Status()==EGeoStatus::OutsideCoverage)
        {
            // Complete the stencil from aligned neighbours only.
            auto Gather=[&](int I,int J)
            {
                Result Found=Result::Failure(EGeoStatus::OutsideCoverage);
                for (const auto& H : Tiles)
                {
                    if (!Same(G.Column,H.Column) || !Same(G.Row,H.Row) || H.Convention!=G.Convention || !H.IsValid()) continue;
                    const auto Q=H.Index(G.Position(I,J));
                    if (!Finite(Q) || std::abs(Q.X-std::round(Q.X))>1.e-7 || std::abs(Q.Y-std::round(Q.Y))>1.e-7
                        || Q.X<-.5 || Q.Y<-.5 || Q.X>=H.Width-.5 || Q.Y>=H.Height-.5) continue;
                    auto S=Read(H,int(std::round(Q.X)),int(std::round(Q.Y)));
                    if (Found.IsOk() && S.IsOk() && Found.Value()!=S.Value()) return Result::Failure(EGeoStatus::InvalidInput);
                    if (!Found.IsOk()) Found=S;
                }
                return Found;
            };
            V=Interpolate(P,P.X==G.Width-1 ? G.Width-2 : int(std::floor(P.X)),
                P.Y==G.Height-1 ? G.Height-2 : int(std::floor(P.Y)),Gather);
        }
        if (V.Status()==EGeoStatus::InvalidInput) return V;
        if (V.Status()==EGeoStatus::NoData && !Best.IsOk()) Best=V;
        if (!V.IsOk()) continue;
        const double A=std::abs(Det(G));
        if (A==Area && Best.Value()!=V.Value()) Conflict=true;
        if (A<Area) { Area=A; Best=V; Conflict=false; }
    }
    return Conflict ? Result::Failure(EGeoStatus::InvalidInput) : Best;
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
    for (int J=0; J<Target.Height; ++J)
    {
        if (J && Cancel && Cancel(J)) return EGeoStatus::Cancelled;
        for (int I=0; I<Target.Width; ++I)
        {
            const auto P=Target.Position(I,J);
            if (Include && !Include(P)) continue;
            const auto Q=ToSource(P);
            if (!Q.IsOk()) return Q.Status();
            const auto Z=Mosaic.Sample(Q.Value().X,Q.Value().Y);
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
