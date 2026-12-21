#include "GeoCore/Geocentric.h"
#include "GeoCore/RouteFrame.h"
#include "GeoCore/CrsDescriptor.h"
#include "GeoCore/RasterView.h"
#include "GeoCore/TerrainTileKey.h"
#ifdef NDEBUG
#error GeoCore tests require assertions
#endif
#include <cassert>
#include <chrono>
#include <algorithm>
#include <fstream>
#include <iostream>
#include <iomanip>
#include <numbers>
#include <sstream>

using namespace Railway::Geo;
constexpr double Rad = std::numbers::pi/180;
double Distance(FGeoVec3 A, FGeoVec3 B)
{
    return std::hypot(A.X-B.X,A.Y-B.Y,A.Z-B.Z);
}

int main(int argc, char** argv)
{
    assert(argc == 3 || argc == 4);
    std::ofstream Samples;
    if (argc == 4)
    {
        Samples.open(argv[3]);
        assert(Samples.is_open());
        Samples << std::setprecision(17);
    }
    const auto E = FEllipsoid::Grs80(), W = FEllipsoid::Wgs84();
    assert(E.A()==6378137 && W.A()==6378137);
    assert(std::abs(E.E2()-0.00669438002290)<1e-14 && std::abs(W.E2()-0.00669437999014)<1e-14);
    const FGeoPoint P{(53+48./60+33.820/3600)*Rad,(2+7./60+46.380/3600)*Rad,73};
    const FGeoVec3 Published{3771793.968,140253.342,5124304.349};
    assert(Distance(GeodeticToEcef(W,P).Value(),Published)<0.0006);
    const auto Inv = EcefToGeodetic(W,Published).Value();
    assert(std::abs(Inv.LatRad-P.LatRad)<0.0005*Rad/3600 && std::abs(Inv.LonRad-P.LonRad)<0.0005*Rad/3600);
    assert(std::abs(Inv.HeightM-73)<0.001);
    assert(Distance(EcefToEnu(W,{55*Rad,5*Rad,200},Published).Value(),{-189013.869,-128642.040,-4220.171})<0.0006);
    for (double Lat : {-89.9,-60.,-33.9,0.,0.0001,45.,51.73,78.,89.99})
        for (double Lon : {-179.9,-21.9,0.,11.15,151.2,180.})
            for (double H : {-430.,0.,250.,8848.,20000.})
            {
                const auto V = GeodeticToEcef(E,{Lat*Rad,Lon*Rad,H}).Value();
                const auto Back = EcefToGeodetic(E,V).Value();
                assert(Distance(V,GeodeticToEcef(E,Back).Value())<1e-8);
                if (Samples.is_open())
                    Samples << V.X << ' ' << V.Y << ' ' << V.Z << ' '
                            << Back.LatRad << ' ' << Back.LonRad << ' ' << Back.HeightM << '\n';
            }

    for (double D : {1.,1000.,50000.,200000.})
        for (int Az=0; Az<360; Az+=45)
        {
            const FGeoPoint O{51.73*Rad,11.15*Rad,250};
            const FGeoVec3 V{D*std::sin(Az*Rad),D*std::cos(Az*Rad),37};
            assert(Distance(EcefToEnu(E,O,EnuToEcef(E,O,V).Value()).Value(),V)<1e-8);
        }
    std::ifstream Points(argv[1]), Oracle(argv[2]);
    std::string Line, Id, Expected;
    double MaxTM=0, MaxUTM=0, MaxRound=0, MaxConv=0, MaxScale=0;
    int Count = 0;
    while (std::getline(Oracle,Line))
    {
        if (Line.empty() || Line.front()=='#') continue;
        double Lat,Lon,H,Zone,A,B,C,K,U,Vn,Gamma,Scale,East,North;
        FGeoVec3 XYZ,ENU;
        std::istringstream Row(Line);
        assert(Points >> Id >> Lat >> Lon >> H >> Zone >> A >> B >> C >> K);
        assert(Row >> Expected >> XYZ.X >> XYZ.Y >> XYZ.Z >> U >> Vn >> Gamma >> Scale >> East >> North
                   >> ENU.X >> ENU.Y >> ENU.Z);
        assert(Id==Expected);
        const FGeoPoint O{A*Rad,B*Rad,C};
        const auto V = GeodeticToEcef(E,{Lat*Rad,Lon*Rad,H}).Value();
        assert(Distance(V,XYZ)<1e-8);
        const auto Local = EcefToEnu(E,O,V).Value();
        assert(Distance(Local,ENU)<1e-8 && Distance(EnuToEcef(E,O,Local).Value(),V)<1e-8);
        const auto UTM = FTransverseMercator::Create(E,0,(Zone*6-183)*Rad,.9996,500000,Lat<0?1e7:0).Value();
        const auto Grid = UTM.Forward(Lat*Rad,Lon*Rad).Value();
        MaxUTM = std::max(MaxUTM,std::hypot(Grid.X-U,Grid.Y-Vn));
        const auto Factors = UTM.Factors(Lat*Rad,Lon*Rad).Value();
        MaxConv = std::max(MaxConv,std::abs(Factors.ConvergenceRad/Rad-Gamma)*3600);
        MaxScale = std::max(MaxScale,std::abs(Factors.PointScale-Scale));
        for (double Heading : {0.,90.,-45.,137.})
        {
            const double R = Heading*Rad;
            const auto Frame = FRouteFrame::Create({true,E,O.LatRad,O.LonRad,C,R,K}).Value();
            const auto XY = Frame.FromGeographic({Lat*Rad,Lon*Rad,H}).Value();
            const FGeoVec3 Target{East*std::sin(R)+North*std::cos(R),East*std::cos(R)-North*std::sin(R),H-C};
            MaxTM = std::max(MaxTM,Distance(XY,Target));
            const auto Back = Frame.ToGeographic(XY).Value();
            MaxRound = std::max(MaxRound,Distance(XY,Frame.FromGeographic(Back).Value()));
            assert(std::abs(Frame.TrueAzimuth(XY,.1).Value()-R-.1-Frame.Distortion(XY).Value().ConvergenceRad)<1e-14);
        }
        ++Count;
    }
    assert(Count==13);
    std::cout << "max UTM, TM, round trip (m), gamma (arcsec), scale: " << MaxUTM << " " << MaxTM << " "
              << MaxRound << " " << MaxConv << " " << MaxScale << std::endl;
    assert(MaxUTM<=1e-8 && MaxTM<=1e-8 && MaxRound<=1e-8 && MaxConv<1e-5 && MaxScale<1e-10);
    // Same physical location in the overlap of two adjacent zones.
    const auto U32 = FTransverseMercator::Create(E,0,9*Rad,.9996,500000,0).Value();
    const auto U33 = FTransverseMercator::Create(E,0,15*Rad,.9996,500000,0).Value();
    const auto West = U32.Forward(52*Rad,12*Rad).Value();
    const auto EastGrid = U33.Forward(52*Rad,12*Rad).Value();
    assert(std::abs(West.X+EastGrid.X-1e6)<1e-8 && std::abs(West.Y-EastGrid.Y)<1e-8);
    const auto Geo = U32.Inverse(West.X,West.Y).Value();
    const auto Converted = U33.Forward(Geo.X,Geo.Y).Value();
    assert(std::hypot(Converted.X-EastGrid.X,Converted.Y-EastGrid.Y)<1e-8);
    const auto Ground = ComputeGroundScaleFactor(E,51.73*Rad,250).Value();
    FRouteFrameSpec Spec{true,E,51.73*Rad,179*Rad,220,.75,Ground};
    const auto Frame = FRouteFrame::Create(Spec).Value();
    assert(std::abs(Frame.Distortion({0,0,0}).Value().PointScale-Ground)<1e-15);
    assert(Frame.FromGeographic({.9,-179*Rad,200}).IsOk());
    assert(!Frame.FromGeographic({.9,165*Rad,200}).IsOk() && !Frame.ToGeographic({1e9,0,0}).IsOk());
    const FGeoVec3 FarEast{200000*std::sin(.75),200000*std::cos(.75),0};
    const auto Far = Frame.Distortion(FarEast).Value();
    const auto FarBack = Frame.FromGeographic(Frame.ToGeographic(FarEast).Value()).Value();
    assert(std::hypot(FarBack.X-FarEast.X,FarBack.Y-FarEast.Y)<1e-8);
    std::cout << "200 km grid east, k/K0-1 ppm: " << (Far.PointScale/Ground-1)*1e6 << std::endl;
    Spec.ProjectionScaleFactor = 1.001;
    assert(!FRouteFrame::Create(Spec).IsOk());
    Spec.bHasGeographicReference = false;
    assert(FRouteFrame::Create(Spec).Value().ToGeographic({0,0,0}).Status()==EGeoStatus::NoGeographicReference);
    const auto Start = std::chrono::steady_clock::now();
    double Worst = 0;
    for (int I=0; I<1000000; ++I)
    {
        const FGeoVec3 V{(I%1000-500)*250.,(I/1000-500)*250.,20};
        const auto G = Frame.ToGeographic(V);
        assert(G.IsOk());
        const auto Back = Frame.FromGeographic(G.Value());
        assert(Back.IsOk());
        Worst = std::max(Worst,Distance(V,Back.Value()));
    }
    const std::chrono::duration<double> Elapsed = std::chrono::steady_clock::now()-Start;
    std::cout << "GEO-PB-01 " << Elapsed.count() << " s, max " << Worst << " m" << std::endl;
    assert(Worst<=1e-8);
    assert(!FEllipsoid::Create(0,1).IsOk() && !FEllipsoid::Create(1,INFINITY).IsOk());
    assert(!GeodeticToEcef(E,{2,0,0}).IsOk() && !GeodeticToEcef(E,{0,NAN,0}).IsOk());
    assert(EcefToGeodetic(E,{1,2,3}).Status()==EGeoStatus::OutOfDomain);
    assert(!EnuToEcef(E,P,{0,INFINITY,0}).IsOk());
    assert(Distance(GeodeticToEcef(E,{0,360*Rad,0}).Value(),{E.A(),0,0})<1e-8);
    const float Z[] = {1,2,3,4};
    const auto View = FRasterView::Create({0,0,1,1,2,2,ESampleConvention::PixelIsArea},
        std::span<const float>(Z),std::nullopt).Value();
    assert(View.SampleBilinear(1,-1).Value()==2.5 && !View.SampleBilinear(0,0).IsOk());
    const auto OffsetGrid = FRasterView::Create({500000,6000000,.1,.1,2,2,ESampleConvention::PixelIsArea},
        std::span<const float>(Z),std::nullopt).Value();
    const auto First = OffsetGrid.SamplePosition(0,0).Value();
    assert(OffsetGrid.SampleBilinear(First.X,First.Y).IsOk());
    std::cout << "GeoCore PASS: IOGP, 270 round trips, 13 PROJ XYZ/ENU, invalid inputs, raster\n";
}
