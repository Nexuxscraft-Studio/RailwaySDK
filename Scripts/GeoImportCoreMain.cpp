// Standalone tests for the engine-free RailwayGeoImport ImportCore (Build 005.4).
// GEO-T-KML/VEC/META (reader part) and GEO-T-SEC-01/05 (fuzz and limits).
#include "ImportCore/VectorReaders.h"
#include "ImportCore/VectorGeometry.h"
#include "ImportCore/CorridorTiles.h"
#include "GeoCore/RouteFrame.h"
#ifdef NDEBUG
#error ImportCore tests require assertions
#endif
#if RAILWAY_TEST_ZLIB
#include <zlib.h>
#endif
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <map>
#include <numbers>
#include <random>
#include <sstream>
#include <string>

using namespace Railway::Geo;
namespace
{
std::string Dir;
int Checks = 0;
#define REQUIRE(Cond) do { ++Checks; if (!(Cond)) { std::cerr << "FAIL line " << __LINE__ << ": " #Cond "\n"; std::abort(); } } while (0)

std::string Load(const std::string& Name)
{
    std::ifstream F(Dir + "/" + Name, std::ios::binary);
    REQUIRE(F.is_open());
    std::ostringstream S;
    S << F.rdbuf();
    return S.str();
}

bool InflateRaw(const unsigned char* In, std::size_t InSize, unsigned char* Out, std::size_t OutSize)
{
#if RAILWAY_TEST_ZLIB
    z_stream S{};
    if (inflateInit2(&S, -15) != Z_OK) return false;
    S.next_in = const_cast<unsigned char*>(In);
    S.avail_in = static_cast<uInt>(InSize);
    S.next_out = Out;
    S.avail_out = static_cast<uInt>(OutSize);
    const int R = inflate(&S, Z_FINISH);
    const bool Ok = R == Z_STREAM_END && S.total_out == OutSize;
    inflateEnd(&S);
    return Ok;
#else
    (void)In; (void)InSize; (void)Out; (void)OutSize;
    return false;
#endif
}

bool HasRule(const FGeoVectorDataset& D, const std::string& Rule, FGeoImportIssue::ESeverity S)
{
    for (const auto& I : D.Report.Issues) if (I.Rule == Rule && I.Severity == S) return true;
    return false;
}
bool HasError(const FGeoVectorDataset& D, const std::string& Rule) { return HasRule(D, Rule, FGeoImportIssue::ESeverity::Error); }

const FGeoVectorFeature* Find(const FGeoVectorDataset& D, const std::string& Id)
{
    for (const auto& F : D.Features) if (F.Id == Id) return &F;
    return nullptr;
}

FGeoVectorReadOptions Csv(const std::string& X, const std::string& Y, const std::string& Z, char Delim, char Dec, bool Geographic)
{
    FGeoVectorReadOptions O;
    O.Csv.XColumn = X; O.Csv.YColumn = Y; O.Csv.ZColumn = Z; O.Csv.IdColumn = "id";
    O.Csv.Delimiter = Delim; O.Csv.DecimalSeparator = Dec; O.Csv.bGeographic = Geographic; O.Csv.bHasHeight = !Z.empty();
    return O;
}

struct FExpected { double X, Y, Z; bool bZ; };
std::map<std::string, FExpected> LoadExpected()
{
    std::map<std::string, FExpected> Out;
    std::istringstream S(Load("expected_route.txt"));
    std::string Line;
    while (std::getline(S, Line))
    {
        if (Line.empty() || Line[0] == '#') continue;
        std::istringstream L(Line);
        std::string Id, Z;
        int Part, Ring, Vertex;
        double X, Y;
        L >> Id >> Part >> Ring >> Vertex >> X >> Y >> Z;
        Out[Id + "/" + std::to_string(Part) + "/" + std::to_string(Ring) + "/" + std::to_string(Vertex)] =
            {X, Y, Z == "nan" ? 0.0 : std::stod(Z), Z != "nan"};
    }
    return Out;
}

// Independent of PROJ: GeoCore route frame on the source lon/lat read as ETRS89.
double CompareRoute(const FGeoVectorDataset& D, const std::map<std::string, FExpected>& Expected, const FRouteFrame& Frame,
                    const FTransverseMercator* Utm, std::size_t& Compared)
{
    constexpr double Rad = std::numbers::pi / 180;
    double Max = 0;
    for (const auto& F : D.Features)
        for (std::size_t P = 0; P < F.Parts.size(); ++P)
            for (std::size_t R = 0; R < F.Parts[P].Rings.size(); ++R)
                for (std::size_t V = 0; V < F.Parts[P].Rings[R].Coords.size(); ++V)
                {
                    const auto It = Expected.find(F.Id + "/" + std::to_string(P) + "/" + std::to_string(R) + "/" + std::to_string(V));
                    if (It == Expected.end()) continue;
                    const auto& C = F.Parts[P].Rings[R].Coords[V];
                    double Lat = C.Y * Rad, Lon = C.X * Rad;
                    if (Utm)
                    {
                        const auto G = Utm->Inverse(C.X, C.Y);
                        REQUIRE(G.IsOk());
                        Lat = G.Value().X; Lon = G.Value().Y;
                    }
                    const auto Q = Frame.FromGeographic({Lat, Lon, C.Z ? *C.Z : 200.0});
                    REQUIRE(Q.IsOk());
                    Max = std::max(Max, std::hypot(Q.Value().X - It->second.X, Q.Value().Y - It->second.Y));
                    REQUIRE(C.Z.has_value() == It->second.bZ || D.Format == EVectorFormat::Csv);
                    if (C.Z && It->second.bZ) Max = std::max(Max, std::abs(Q.Value().Z - It->second.Z));
                    ++Compared;
                }
    return Max;
}

void Fuzz(const std::string& Name, EVectorFormat Format, const FGeoVectorReadOptions& Options, int Mutations)
{
    const std::string Base = Load(Name);
    std::mt19937_64 Rng(0x5eed5eedULL + Base.size());
    auto Probe = [&](const std::string& Bytes)
    {
        const FGeoVectorDataset D = ReadVector(Format, Bytes, Options, InflateRaw);
        if (D.HasErrors()) return;
        for (const auto& F : D.Features)
            for (const auto& P : F.Parts)
                for (const auto& R : P.Rings)
                    for (const auto& C : R.Coords)
                        REQUIRE(std::isfinite(C.X) && std::isfinite(C.Y) && (!C.Z || std::isfinite(*C.Z)));
    };
    for (std::size_t Cut = 0; Cut < Base.size(); Cut += std::max<std::size_t>(1, Base.size() / 97)) Probe(Base.substr(0, Cut));
    static const char Specials[] = "<>&\"',;{}[]:-.e0\n\x00\xff";
    for (int I = 0; I < Mutations; ++I)
    {
        std::string M = Base;
        const int Edits = 1 + static_cast<int>(Rng() % 4);
        for (int E = 0; E < Edits && !M.empty(); ++E)
        {
            const std::size_t At = Rng() % M.size();
            switch (Rng() % 4)
            {
                case 0: M[At] = static_cast<char>(Rng() & 0xFF); break;
                case 1: M[At] = Specials[Rng() % (sizeof Specials - 1)]; break;
                case 2: M.erase(At, 1 + Rng() % 8); break;
                default: M.insert(At, M.substr(Rng() % M.size(), 1 + Rng() % 16)); break;
            }
        }
        Probe(M);
    }
}
}

#include "ImportCore/TextGrid.h"
#include <chrono>
static void TestTextGrid()
{
    FRasterGrid G;
    FTextGridOptions O;
    std::string E;
    const std::string Header="NCOLS 2\nnrows 2\nXLLCORNER 10\nyllcorner 20\ncellsize 2\n";
    assert(ReadTextGrid(Header+"NODATA_value -9999\n0 2\n4 -9999\n",false,O,G,E));
    assert(G.Position(0,0).X==11 && G.Position(0,0).Y==23 && G.Valid[0] && !G.Valid[3]);
    assert(!ReadTextGrid(Header+"1 2\n3 nan",false,O,G,E) && !G.Valid[3]);
    assert(!ReadTextGrid("ncols 99999999999\nnrows 2\nxllcenter 1\nyllcenter 2\ncellsize 1",false,O,G,E));
    assert(ReadTextGrid("ncols 2\nnrows 2\nxllcenter 11\nyllcenter 21\ncellsize 2\n0 2\n4 6",false,O,G,E));
    assert(G.Sample(12,22).Value()==3);
    O.X=2; O.Z=0;
    const std::string Points="6 21 13\n0 23 11\n4 21 11\n";
    assert(!ReadTextGrid(Points,true,O,G,E));
    assert(!ReadTextGrid(Points+"2 23 13\n2 23 13",true,O,G,E));
    assert(!ReadTextGrid(Points+"2 23 12.5",true,O,G,E));
    assert(ReadTextGrid(Points+"2 23 13",true,O,G,E) && G.Sample(12,22).Value()==3);
    O.Cancel=[] {return true;};
    assert(!ReadTextGrid(Header,false,O,G,E) && E=="Cancelled");
    std::string Tile="ncols 1000\nnrows 1000\nxllcorner 0\nyllcorner 0\ncellsize 1\n";
    for(int R=0;R<1000;++R) {
        for(int C=0;C<1000;++C) Tile+="123.125 ";
        Tile+="\n";
    }
    auto Start=std::chrono::steady_clock::now();
    assert(ReadTextGrid(Tile,false,{},G,E) && G.Values.back()==123.125);
    std::cout<<"ASC 1M cells ms "<<std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-Start).count()
             <<" input + grid bytes "<<Tile.size()+G.Values.size()*sizeof(double)+G.Valid.size()<<"\n";
}

int main(int argc, char** argv)
{
    TestTextGrid();
    assert(argc == 2);
    Dir = argv[1];
    using S = FGeoImportIssue::ESeverity;

    // SHA-256 (FIPS 180-4 examples).
    REQUIRE(Sha256Hex("") == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    REQUIRE(Sha256Hex("abc") == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    REQUIRE(Sha256Hex("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq") ==
            "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
    REQUIRE(Sha256Hex(std::string(1000000, 'a')) == "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");

    // Detection: content decides, extension only for CSV.
    REQUIRE(DetectVectorFormat(Load("reference.kml"), ".txt") == EVectorFormat::Kml);
    REQUIRE(DetectVectorFormat(Load("reference.gpx"), ".kml") == EVectorFormat::Gpx);
    REQUIRE(DetectVectorFormat(Load("reference.geojson"), "") == EVectorFormat::GeoJson);
    REQUIRE(DetectVectorFormat(Load("reference.kmz"), ".zip") == EVectorFormat::Kmz);
    REQUIRE(DetectVectorFormat(Load("points_wgs84.csv"), "csv") == EVectorFormat::Csv);
    REQUIRE(DetectVectorFormat("hello", ".dat") == EVectorFormat::Unknown);

    const FGeoVectorReadOptions Default;
    const auto Kml = ReadKml(Load("reference.kml"), Default);
    REQUIRE(!Kml.HasErrors() && Kml.Features.size() == 6 && Kml.Crs.Code == "4326" && Kml.Crs.bFixedByFormat);
    const auto* Ref = Find(Kml, "ref");
    REQUIRE(Ref && Ref->Kind == EVectorGeometryKind::LineString && Ref->Path == "Synthetic KML/Strecke");
    REQUIRE(Ref->HeightMode == EVectorHeightMode::Egm96 && Ref->Parts[0].Rings[0].Coords.size() == 5);
    REQUIRE(Ref->Description == "<b>Synthetic</b> reference line" && Ref->Attributes.size() == 1 && Ref->Attributes[0].second == "reference");
    REQUIRE(Find(Kml, "branches")->Kind == EVectorGeometryKind::MultiLineString && Find(Kml, "branches")->Parts.size() == 2);
    REQUIRE(Find(Kml, "area")->Kind == EVectorGeometryKind::Polygon && Find(Kml, "area")->Parts[0].Rings.size() == 2);
    REQUIRE(!Find(Kml, "staB")->Parts[0].Rings[0].Coords[0].Z.has_value());
    REQUIRE(Find(Kml, "staZero")->Parts[0].Rings[0].Coords[0].Z == 0.0); // zero height is not a missing height
    REQUIRE(Kml.SourceBounds.bValid && Kml.SourceBounds.MinX == 11.0 && Kml.SourceBounds.MaxY == 51.013);

    const auto Kmz = ReadKmz(Load("reference.kmz"), Default, InflateRaw);
#if RAILWAY_TEST_ZLIB
    REQUIRE(!Kmz.HasErrors() && Kmz.Features.size() == 6 && Kmz.Format == EVectorFormat::Kmz);
    REQUIRE(Kmz.EmbeddedResources.size() == 1 && HasRule(Kmz, "KMZ-RESOURCE", S::Info));
#else
    REQUIRE(HasError(Kmz, "KMZ-INFLATE"));
#endif

    const auto Json = ReadGeoJson(Load("reference.geojson"), Default);
    REQUIRE(!Json.HasErrors() && Json.Features.size() == 7);
    REQUIRE(Find(Json, "ref")->HeightMode == EVectorHeightMode::EllipsoidalWgs84);
    REQUIRE(Find(Json, "multi")->Kind == EVectorGeometryKind::GeometryCollection && Find(Json, "multi")->Parts.size() == 3);
    bool bNested = false;
    for (const auto& A : Find(Json, "area")->Attributes) bNested |= A.first == "nested" && A.second == "{\"a\":[1,2]}";
    REQUIRE(bNested);

    const auto Gpx = ReadGpx(Load("reference.gpx"), Default);
    REQUIRE(!Gpx.HasErrors() && Gpx.Features.size() == 6);
    REQUIRE(Find(Gpx, "trk1")->Parts[0].Rings[0].Times.size() == 5 && Find(Gpx, "trk2")->Kind == EVectorGeometryKind::MultiLineString);
    REQUIRE(Find(Gpx, "wpt2")->HeightMode == EVectorHeightMode::None && Find(Gpx, "wpt1")->HeightMode == EVectorHeightMode::LocalUnspecified);
    REQUIRE(Gpx.Metadata.size() >= 3);

    auto PointsOptions = Csv("lon", "lat", "h", ',', '.', true);
    PointsOptions.Csv.NameColumn = "name";
    const auto Points = ReadCsv(Load("points_wgs84.csv"), PointsOptions);
    REQUIRE(!Points.HasErrors() && Points.Features.size() == 3 && Find(Points, "staA")->Name == "Station A");
    REQUIRE(!Find(Points, "staB")->Parts[0].Rings[0].Coords[0].Z && Find(Points, "staZero")->Parts[0].Rings[0].Coords[0].Z == 0.0);
    auto LineOptions = Csv("E", "N", "H_DHHN2016", ';', ',', false);
    LineOptions.Csv.bLinesById = true;
    const auto Utm = ReadCsv(Load("line_utm32.csv"), LineOptions);
    REQUIRE(!Utm.HasErrors() && Utm.Features.size() == 1 && Utm.Features[0].Parts[0].Rings[0].Coords.size() == 5);
    REQUIRE(Utm.Crs.Code.empty() && !Utm.Crs.bFixedByFormat);

    // Cross-format: identical source coordinates of the shared reference line.
    const auto& KmlLine = Ref->Parts[0].Rings[0].Coords;
    for (const auto* D : {&Json, &Gpx})
    {
        const auto& L = Find(*D, D == &Gpx ? "trk1" : "ref")->Parts[0].Rings[0].Coords;
        for (std::size_t I = 0; I < 5; ++I) REQUIRE(L[I].X == KmlLine[I].X && L[I].Y == KmlLine[I].Y && L[I].Z == KmlLine[I].Z);
    }

    // Independent route-frame comparison against the Python reference (GRS80, 51N 11E, 0.3 rad).
    constexpr double Rad = std::numbers::pi / 180;
    const auto Frame = FRouteFrame::Create({true, FEllipsoid::Grs80(), 51 * Rad, 11 * Rad, 200, 0.3, 1});
    REQUIRE(Frame.IsOk());
    const auto Expected = LoadExpected();
    std::size_t Compared = 0;
    double Max = 0;
    for (const auto* D : {&Kml, &Json, &Points}) Max = std::max(Max, CompareRoute(*D, Expected, Frame.Value(), nullptr, Compared));
    const auto Tm = FTransverseMercator::Create(FEllipsoid::Grs80(), 0, 9 * Rad, 0.9996, 500000, 0);
    REQUIRE(Tm.IsOk());
    FGeoVectorDataset Renamed = Utm;
    Renamed.Features[0].Id = "ref";
    const double MaxUtm = CompareRoute(Renamed, Expected, Frame.Value(), &Tm.Value(), Compared);
    std::printf("route-frame vs Python: %zu vertices, max %.3e m (geographic), UTM CSV max %.3e m\n", Compared, Max, MaxUtm);
    REQUIRE(Compared >= 40 && Max < 1e-8 && MaxUtm < 1e-5); // CSV stores 1 um

    // Invalid inputs and security (GEO-T-SEC-01/05).
    REQUIRE(HasError(ReadKml(Load("Invalid/xxe.kml"), Default), "XML-DTD"));
    REQUIRE(ReadKml(Load("Invalid/xxe.kml"), Default).Report.Status == EGeoImportStatus::SecurityRejected);
    const auto Net = ReadKml(Load("Invalid/networklink.kml"), Default);
    REQUIRE(!Net.HasErrors() && HasRule(Net, "KML-NETWORKLINK", S::Warning) && Net.Features.size() == 1);
    REQUIRE(ReadKml(Load("Invalid/truncated.kml"), Default).HasErrors());
    REQUIRE(HasError(ReadGeoJson(Load("Invalid/open_ring.geojson"), Default), "VEC-RING-OPEN"));
    REQUIRE(HasError(ReadGeoJson(Load("Invalid/infinite.geojson"), Default), "VEC-COORD-NONFINITE"));
    REQUIRE(HasError(ReadGeoJson(Load("Invalid/swapped_axes.geojson"), Default), "VEC-COORD-RANGE"));
    REQUIRE(HasError(ReadGeoJson(Load("Invalid/legacy_crs.geojson"), Default), "GEOJSON-LEGACY-CRS"));
    FGeoVectorReadOptions Legacy;
    Legacy.bGeoJsonLegacyCrsConfirmed = true;
    const auto LegacyOk = ReadGeoJson(Load("Invalid/legacy_crs.geojson"), Legacy);
    REQUIRE(!LegacyOk.HasErrors() && LegacyOk.Crs.Code == "25832" && !LegacyOk.Crs.bFixedByFormat);
    const auto Dup = ReadGeoJson(Load("Invalid/duplicate_ids.geojson"), Default);
    REQUIRE(!Dup.HasErrors() && Dup.Features[1].Id == "a~2" && Dup.Features[1].SourceId == "a" && HasRule(Dup, "VEC-DUPLICATE-ID", S::Warning));
    REQUIRE(HasError(ReadGeoJson(Load("Invalid/empty.geojson"), Default), "VEC-NO-FEATURES"));
    REQUIRE(HasError(ReadGeoJson(Load("Invalid/self_intersection.geojson"), Default), "VEC-RING-SELFINTERSECTION"));
    REQUIRE(HasError(ReadCsv(Load("Invalid/bad_rows.csv"), Csv("lon", "lat", "", ',', '.', true)), "CSV-NUMBER"));
    FGeoVectorReadOptions Skip = Csv("lon", "lat", "", ',', '.', true);
    Skip.bSkipInvalidFeatures = true;
    const auto Skipped = ReadCsv(Load("Invalid/bad_rows.csv"), Skip);
    REQUIRE(!Skipped.HasErrors() && Skipped.Features.size() == 1 && HasRule(Skipped, "CSV-NUMBER-SKIPPED", S::Warning) &&
            HasRule(Skipped, "CSV-ROW-SKIPPED", S::Warning));
    REQUIRE(HasError(ReadCsv(Load("points_wgs84.csv"), Csv("lon", "lat", "", ',', ',', true)), "CSV-OPTIONS"));
    REQUIRE(HasError(ReadCsv(Load("points_wgs84.csv"), Csv("x", "lat", "", ',', '.', true)), "CSV-MAPPING"));
    REQUIRE(ReadKmz(Load("Invalid/traversal.kmz"), Default, InflateRaw).Report.Status == EGeoImportStatus::SecurityRejected);
    REQUIRE(HasError(ReadKmz(Load("Invalid/absolute.kmz"), Default, InflateRaw), "KMZ-TRAVERSAL"));
    REQUIRE(HasError(ReadKmz(Load("Invalid/bomb.kmz"), Default, InflateRaw), "KMZ-RATIO"));
    REQUIRE(HasError(ReadKmz("PK\x03\x04garbage-garbage-garbage", Default, InflateRaw), "KMZ-ZIP"));

    // Limits: nesting, entities, element counts.
    std::string Deep = "<kml>";
    for (int I = 0; I < 100; ++I) Deep += "<Folder>";
    REQUIRE(HasError(ReadKml(Deep, Default), "XML-LIMIT"));
    REQUIRE(HasError(ReadKml("<kml><Placemark><name>&lol;</name></Placemark></kml>", Default), "XML-ENTITY"));
    REQUIRE(ReadKml("<kml>&#0;</kml>", Default).HasErrors());
    std::string DeepJson(200, '[');
    REQUIRE(HasError(ReadGeoJson(DeepJson, Default), "JSON-LIMIT"));
    FGeoVectorReadOptions Small;
    Small.Limits.MaxXmlElements = 10;
    REQUIRE(HasError(ReadKml(Load("reference.kml"), Small), "XML-LIMIT"));
    Small.Limits = {};
    Small.Limits.MaxFileBytes = 100;
    REQUIRE(ReadGeoJson(Load("reference.geojson"), Small).Report.Status == EGeoImportStatus::LimitExceeded);

    // Polygon validation details.
    const std::string Hole = R"({"type":"Feature","properties":{},"geometry":{"type":"Polygon","coordinates":[[[0,0],[10,0],[10,10],[0,10],[0,0]],[[20,20],[21,20],[21,21],[20,20]]]}})";
    REQUIRE(HasError(ReadGeoJson(Hole, Default), "VEC-HOLE-OUTSIDE"));
    const std::string Flat = R"({"type":"Feature","properties":{},"geometry":{"type":"Polygon","coordinates":[[[0,0],[1,1],[2,2],[0,0]]]}})";
    REQUIRE(HasError(ReadGeoJson(Flat, Default), "VEC-RING-SELFINTERSECTION")); // collinear spike
    REQUIRE(HasError(ReadGeoJson(R"({"type":"LineString","coordinates":[[1,1],[1,1]]})", Default), "VEC-LINE-DEGENERATE"));
    // QA 005.4: a repeated consecutive vertex in a ring is reported, kept, and not a self-intersection.
    const auto Repeat = ReadGeoJson(R"({"type":"Polygon","coordinates":[[[0,0],[10,0],[10,0],[10,10],[0,10],[0,0]]]})", Default);
    REQUIRE(!Repeat.HasErrors() && HasRule(Repeat, "VEC-DUPLICATE-VERTEX", FGeoImportIssue::ESeverity::Warning) &&
            Repeat.Features.size() == 1 && Repeat.Features[0].Parts[0].Rings[0].Coords.size() == 6);
    REQUIRE(HasError(ReadGeoJson(R"({"type":"Polygon","coordinates":[[[0,0],[1,0],[1,0],[0,0]]]})", Default), "VEC-RING-DEGENERATE"));
    // QA 005.4: the path filter matches whole folders, not text prefixes.
    {
        FGeoVectorReadOptions Folder = Default;
        Folder.PathFilter = "Document/Strecke"; // an unnamed Document is labelled "Document"
        const auto Filtered = ReadKml("<kml><Document><Folder><name>Strecke</name><Placemark id=\"a\"><Point><coordinates>11,51</coordinates></Point></Placemark>"
                                      "<Folder><name>Sub</name><Placemark id=\"b\"><Point><coordinates>11,51</coordinates></Point></Placemark></Folder></Folder>"
                                      "<Folder><name>Strecke2</name><Placemark id=\"c\"><Point><coordinates>11,51</coordinates></Point></Placemark></Folder>"
                                      "</Document></kml>", Folder);
        REQUIRE(!Filtered.HasErrors() && Filtered.Features.size() == 2 && Filtered.Features[0].Id == "a" && Filtered.Features[1].Id == "b");
    }
    REQUIRE(HasError(ReadGeoJson(R"({"type":"Point","coordinates":[1]})", Default), "GEOJSON-POSITION"));
    REQUIRE(HasError(ReadGeoJson(R"({"type":"Curve","coordinates":[1,2]})", Default), "GEOJSON-TYPE"));
    REQUIRE(HasError(ReadGeoJson(R"({"type":"Point","coordinates":[1,2],"coordinates":[3,4]})", Default), "GEOJSON-DUPLICATE-KEY"));
    REQUIRE(HasError(ReadKml("<kml><Placemark><Point><coordinates>11;51</coordinates></Point></Placemark></kml>", Default), "KML-COORDINATES"));
    REQUIRE(HasError(ReadKml("<kml><Placemark><Point><altitudeMode>sideways</altitudeMode><coordinates>1,2</coordinates></Point></Placemark></kml>", Default),
                     "KML-ALTITUDE-MODE"));
    const auto Clamp = ReadKml("<kml><Placemark><Point><coordinates>1,2,30</coordinates></Point></Placemark></kml>", Default);
    REQUIRE(!Clamp.HasErrors() && Clamp.Features[0].HeightMode == EVectorHeightMode::Ignored);
    REQUIRE(HasError(ReadGpx("<gpx version=\"1.1\"><wpt lon=\"11\"/></gpx>", Default), "GPX-COORD-MISSING"));

    // Corridor.
    FPolylineCorridor Corridor;
    REQUIRE(!Corridor.Build({}, 10) && !Corridor.Build({{0, 0}, {1, 0}}, 0));
    REQUIRE(Corridor.Build({{0, 0}, {100, 0}, {100, 100}}, 10));
    REQUIRE(Corridor.LengthM() == 200 && Corridor.Bounds().MinX == -10 && Corridor.Bounds().MaxX == 110 && Corridor.Bounds().MaxY == 110);
    REQUIRE(Corridor.Contains({50, 9.9}) && !Corridor.Contains({50, 10.1}) && Corridor.Contains({107, 3}));
    REQUIRE(!Corridor.Contains({109, -9})); // outside the round outer corner of the bend
    REQUIRE(Corridor.Intersects({40, 5, 60, 50, true}) && !Corridor.Intersects({20, 20, 80, 80, true}) && Corridor.Intersects({-50, -50, 200, 200, true}));
    REQUIRE(Corridor.SegmentQuads().size() == 2);
    REQUIRE(SubdivisionCount(25, 10) == 3 && SubdivisionCount(5, 10) == 1 && SubdivisionCount(5, 0) == 1);

    // Corridor tiles (Build 005.8).
    {
        std::string Why;
        FCorridorTilePlan P;
        auto Has = [](const FCorridorTilePlan& Plan, int X, int Y)
        {
            for (const auto& T : Plan.Tiles) if (T.Ix == X && T.Iy == Y) return true;
            return false;
        };
        REQUIRE(TerrainTileEdgeM(0) == 1020 && TerrainTileEdgeM(1) == 4080 && TerrainTileStepM(2) == 16);
        REQUIRE(TerrainTileId({0, 3, -2}) == "L0_X+0003_Y-0002");
        REQUIRE(TerrainTileBounds({0, -1, 2}).MinX == -1020 && TerrainTileBounds({0, -1, 2}).MaxY == 3060);
        // Straight line along +X, 3000 m per side: X -3000..13200 -> tiles -3..12, Y -3000..3000 -> -3..2.
        REQUIRE(PlanCorridorTiles({{{0, 0}, {10200, 0}}}, 3000, 0, 100000, P, Why));
        REQUIRE(Has(P, 0, -3) && Has(P, 0, 2) && !Has(P, 0, 3) && !Has(P, 0, -4) && Has(P, -3, 0) && Has(P, 12, 0) && !Has(P, 13, 0));
        // Round route ends: the near corner of tile (-3, 2) is 2884.996 m from the line end.
        REQUIRE(Has(P, -3, 2));
        REQUIRE(PlanCorridorTiles({{{0, 0}, {10200, 0}}}, 2884, 0, 100000, P, Why) && !Has(P, -3, 2) && Has(P, -3, 0) && Has(P, 0, 2));
        // Brute-force reference: a tile is selected exactly when its nearest point is inside.
        std::mt19937_64 Rng(508);
        std::uniform_real_distribution<double> U(-9000, 9000);
        for (int Case = 0; Case < 20; ++Case)
        {
            std::vector<std::vector<FPlanarPoint>> Lines(2);
            for (auto& L : Lines) for (int K = 0; K < 5; ++K) L.push_back({U(Rng), U(Rng)});
            const double Half = 100 + std::abs(U(Rng)) / 4;
            REQUIRE(PlanCorridorTiles(Lines, Half, 0, 100000, P, Why));
            for (int Y = -15; Y <= 15; ++Y)
                for (int X = -15; X <= 15; ++X)
                {
                    auto Box = TerrainTileBounds({0, X, Y});
                    Box.Expand(-CorridorTouchToleranceM);
                    bool bTouch = false;
                    for (const auto& L : Lines) { FPolylineCorridor C; C.Build(L, Half); bTouch |= C.Intersects(Box); }
                    REQUIRE(Has(P, X, Y) == bTouch);
                }
            // Order, direction and duplicates do not matter.
            FCorridorTilePlan Q;
            auto Reversed = Lines;
            std::reverse(Reversed[0].begin(), Reversed[0].end());
            REQUIRE(PlanCorridorTiles({Lines[1], Reversed[0], Lines[1]}, Half, 0, 100000, Q, Why) && Q.Tiles == P.Tiles);
        }
        // Exact boundaries: a corridor edge exactly on a tile border selects no tile beyond it.
        REQUIRE(PlanCorridorTiles({{{510, 510}, {511, 510}}}, 510, 0, 100, P, Why));
        REQUIRE(Has(P, 0, 0) && !Has(P, 0, 1) && !Has(P, 0, -1) && Has(P, 1, 0) && P.Tiles.size() == 2);
        REQUIRE(PlanCorridorTiles({{{510, 510}, {511, 510}}}, 510.01, 0, 100, P, Why) && Has(P, 0, 1) && Has(P, 0, -1));
        // Sorted and unique; branch shares tiles with the main line; coarse level works unchanged.
        REQUIRE(PlanCorridorTiles({{{0, 0}, {20000, 0}}, {{10000, 0}, {15000, 6000}}}, 3000, 0, 100000, P, Why));
        for (std::size_t K = 1; K < P.Tiles.size(); ++K)
            REQUIRE(std::pair(P.Tiles[K - 1].Iy, P.Tiles[K - 1].Ix) < std::pair(P.Tiles[K].Iy, P.Tiles[K].Ix));
        const auto Fine = P.Tiles.size();
        REQUIRE(PlanCorridorTiles({{{0, 0}, {20000, 0}}, {{10000, 0}, {15000, 6000}}}, 3000, 1, 100000, P, Why) && P.Tiles.size() < Fine);
        REQUIRE(!PlanCorridorTiles({}, 3000, 0, 100, P, Why) && !PlanCorridorTiles({{{0, 0}, {1, 0}}}, 0, 0, 100, P, Why));
        REQUIRE(!PlanCorridorTiles({{{0, 0}, {20000, 0}}}, 3000, 0, 10, P, Why) && !PlanCorridorTiles({{{0, 0}, {std::nan(""), 0}}}, 3000, 0, 10, P, Why));
        REQUIRE(PlanCorridorTiles({{{500, 500}}}, 10, 0, 10, P, Why) && P.Tiles.size() == 1);
        const FPlanarPoint Diamond[4] = {{0, -10}, {10, 0}, {0, 10}, {-10, 0}};
        REQUIRE(ConvexQuadIntersectsBox(Diamond, {4, 4, 20, 20, true}) && !ConvexQuadIntersectsBox(Diamond, {6, 6, 20, 20, true}));
    }

    // Fuzz all readers (truncations plus seeded mutations).
    Fuzz("reference.kml", EVectorFormat::Kml, Default, 1500);
    Fuzz("reference.gpx", EVectorFormat::Gpx, Default, 1500);
    Fuzz("reference.geojson", EVectorFormat::GeoJson, Default, 1500);
    Fuzz("points_wgs84.csv", EVectorFormat::Csv, PointsOptions, 1500);
    Fuzz("line_utm32.csv", EVectorFormat::Csv, LineOptions, 1000);
    Fuzz("reference.kmz", EVectorFormat::Kmz, Default, 3000);
    Fuzz("Invalid/bomb.kmz", EVectorFormat::Kmz, Default, 300);

    std::printf("ImportCore: %d checks passed%s\n", Checks, RAILWAY_TEST_ZLIB ? "" : " (deflate NOT RUN: no zlib)");
    return 0;
}
