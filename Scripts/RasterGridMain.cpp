#include "GeoCore/RasterGrid.h"
#include "GeoCore/RouteFrame.h"
#include <thread>
#include <cassert>
#include <chrono>
#include <cstdio>
#include <random>

using namespace Railway::Geo;
int main(int Argc,char**)
{
    FRasterGrid A;
    A.Width=A.Height=2;
    A.Column={1,0}; A.Row={0,-1};
    A.Convention=ESampleConvention::PixelIsArea;
    A.Values={0,1,2,3}; A.Valid={1,1,1,1};
    assert(A.Sample(.5,-.5).Value()==0);
    assert(A.Sample(1,-1).Value()==1.5);
    assert(A.Sample(1,-1,false).Value()==3);
    assert(A.Sample(0,0).Status()==EGeoStatus::OutsideCoverage);
    FRasterGrid Tiles[]={A,A};
    Tiles[1].Origin.X=2;
    Tiles[1].Values={2,3,4,5};
    FRasterMosaic M(Tiles);
    assert(M.Sample(2,-1).Value()==2.5);
    Tiles[1].Origin.X=1;
    assert(M.Sample(1.5,-1).Value()==2.);
    int Warnings=0;
    auto Warn=[&](const FRasterGrid& First,const FRasterGrid& Second,double Delta)
    {
        assert(&First==&Tiles[0] && &Second==&Tiles[1] && Delta==1.);
        ++Warnings;
    };
    assert(M.CheckOverlaps(Warn)==EGeoStatus::Ok && Warnings==1);
    Tiles[1].Values={1.01,3,3.01,5};
    assert(M.CheckOverlaps(Warn)==EGeoStatus::Ok && Warnings==1);
    Tiles[0].Valid[1]=0;
    assert(M.Sample(1.5,-.5).Value()==1.01);
    Tiles[0].Valid[1]=1;
    Tiles[1].Values={2,3,4,5};
    assert(M.CheckOverlaps(Warn,[]{return true;})==EGeoStatus::Cancelled);
    auto Fine=Tiles[0];
    Fine.Column.X=.5; Fine.Row.Y=-.5; Fine.Values.assign(4,100.);
    FRasterGrid Mixed[]={Tiles[0],Fine};
    assert(FRasterMosaic(Mixed).Sample(.5,-.5).Value()==0.);
    std::swap(Mixed[0],Mixed[1]);
    assert(FRasterMosaic(Mixed).Sample(.5,-.5).Value()==100.);
    Tiles[1].Origin.X=2;
    A.Valid[0]=0;
    assert(A.Sample(1,-1).Status()==EGeoStatus::NoData);
    auto XY=[](FGeoVec2 P){ return TGeoResult<FGeoVec2>::Success(P); };
    auto Z=[](FGeoVec2,double H){ return TGeoResult<double>::Success(H-1); };
    assert(ResampleRoute(A,M,XY,Z,{},[](int J){return J==1;})==EGeoStatus::Cancelled);
    assert(!A.Valid[0] && A.Values[0]==0);
    assert(ResampleRoute(A,M,XY,Z,[](FGeoVec2 P){return P.X<1;})==EGeoStatus::Ok);
    assert(A.Valid[0] && A.Values[0]==-1 && !A.Valid[1]);
    A=Tiles[0];
    A.Convention=ESampleConvention::PixelIsPoint;
    A.Row={1,0}; A.Column={0,1};
    FRouteHeightField Field(A,3);
    assert(Field.HeightAt(.25,.5).Value().ZM==1.);
    assert(Field.Covers({{0,0},{1,1}},0) && Field.SnapshotId()==3);
    FGeoVec2 Corners[]={{1,0},{3,0},{3,-2},{1,-2}};
    Tiles[1].Values[0]=10;
    assert(M.Filter({2,-1},Corners).Value()==4.5);
    if (Argc<2) return 0;
    using Clock=std::chrono::steady_clock;
    FRasterGrid Source;
    Source.Width=10001; Source.Height=501;
    Source.Row={0,1}; Source.Column={1,0};
    FRasterGrid Target=Source;
    Source.Values.resize(10001*501);
    Source.Valid.resize(Source.Values.size(),1);
    for (std::size_t I=0; I<Source.Values.size(); ++I) Source.Values[I]=double(I%251);
    const auto Start=Clock::now();
    assert(ResampleRoute(Target,FRasterMosaic({&Source,1}),XY,Z)==EGeoStatus::Ok);
    std::printf("PB05 seconds %.4f\n",std::chrono::duration<double>(Clock::now()-Start).count());
    // PB-05: synthetic 10 km by 500 m rectangle, route +X east at the
    // UTM central meridian. Eight disjoint target bands share one immutable DEM.
    constexpr double Rad=3.141592653589793/180.;
    const auto Shape=FEllipsoid::Grs80();
    const auto Frame=FRouteFrame::Create({true,Shape,51*Rad,9*Rad,0,90*Rad,1}).Value();
    const auto UTM=FTransverseMercator::Create(Shape,0,9*Rad,.9996,500000,0).Value();
    const auto Origin=UTM.Forward(51*Rad,9*Rad).Value();
    Source.Origin={Origin.X-5000,Origin.Y-250};
    const FRasterMosaic DEM({&Source,1});
    auto Project=[&](FGeoVec2 P)
    {
        const auto Point=Frame.ToGeographic({P.X,P.Y,0}).Value();
        return UTM.Forward(Point.LatRad,Point.LonRad);
    };
    const auto BeginBands=Clock::now();
    std::thread Workers[8];
    FRasterGrid Bands[8];
    for (int I=0; I<8; ++I)
    {
        auto& Band=Bands[I];
        Band.Width=10001;
        Band.Height=(I+1)*501/8-I*501/8;
        Band.Origin={-5000.,-250.+I*501/8};
        Band.Row={0,1}; Band.Column={1,0};
        Workers[I]=std::thread([&,I]{assert(ResampleRoute(Bands[I],DEM,Project,Z)==EGeoStatus::Ok);});
    }
    for (auto& Worker:Workers) Worker.join();
    const double Seconds=std::chrono::duration<double>(Clock::now()-BeginBands).count();
    for (auto& Band:Bands) assert(std::count(Band.Valid.begin(),Band.Valid.end(),1)==Band.Width*Band.Height);
    std::printf("PB05 eight workers RouteFrame to UTM seconds %.4f\n",Seconds);
    FRouteHeightField Resident(std::move(Target),1);
    std::mt19937 Gen(2026);
    for (int Random=0; Random<2; ++Random)
    {
        std::vector<FGeoVec2> Points(10000000);
        for (std::size_t I=0; I<Points.size(); ++I)
            Points[I]=Random ? FGeoVec2{(Gen()%100000)*.1,(Gen()%5000)*.1} : FGeoVec2{(I%100000)*.1,125.3};
        double Results[5];
        for (double& Time : Results)
        {
            double Total=0;
            const auto Begin=Clock::now();
            for (auto P : Points) Total+=Resident.HeightAt(P.X,P.Y).Value().ZM;
            Time=std::chrono::duration<double>(Clock::now()-Begin).count()*100.;
            std::printf("PB03 random=%d %.3f ns/query checksum %.4f\n",Random,Time,Total);
        }
        std::sort(Results,Results+5);
        std::printf("median %.3f\n",Results[2]);
    }
}
