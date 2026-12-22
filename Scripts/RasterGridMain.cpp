#include "GeoCore/RasterGrid.h"
#include <cassert>

using namespace Railway::Geo;
int main()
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
    assert(M.Sample(1.5,-1).Status()==EGeoStatus::InvalidInput);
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
}
