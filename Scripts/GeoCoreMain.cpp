#include "GeoCore/Geocentric.h"
#include "GeoCore/RouteFrame.h"
#include "GeoCore/CrsDescriptor.h"
#include "GeoCore/RasterView.h"
#include "GeoCore/TerrainTileKey.h"
#ifdef NDEBUG
#error GeoCore tests require assertions
#endif
#include <cassert>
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
    int Count = 0;
    while (std::getline(Oracle,Line))
    {
        if (Line.empty() || Line.front()=='#') continue;
        double Lat,Lon,H,Zone,A,B,C,K,Skip;
        FGeoVec3 XYZ,ENU;
        std::istringstream Row(Line);
        assert(Points >> Id >> Lat >> Lon >> H >> Zone >> A >> B >> C >> K);
        assert(Row >> Expected >> XYZ.X >> XYZ.Y >> XYZ.Z >> Skip >> Skip >> Skip >> Skip >> Skip >> Skip
                   >> ENU.X >> ENU.Y >> ENU.Z);
        assert(Id==Expected);
        const FGeoPoint O{A*Rad,B*Rad,C};
        const auto V = GeodeticToEcef(E,{Lat*Rad,Lon*Rad,H}).Value();
        assert(Distance(V,XYZ)<1e-8);
        const auto Local = EcefToEnu(E,O,V).Value();
        assert(Distance(Local,ENU)<1e-8 && Distance(EnuToEcef(E,O,Local).Value(),V)<1e-8);
        ++Count;
    }
    assert(Count==13);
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
