#include "ImportCore/VectorReaders.h"
#include "ImportCore/VectorGeometry.h"
#include "ImportCore/VectorBuild.h"
#include "ImportCore/XmlReader.h"

namespace Railway::Geo
{
namespace
{
using ESeverity = FGeoImportIssue::ESeverity;
using Xml::FDocument;

class FGpxReader
{
public:
    FGpxReader(const FDocument& InDoc, FGeoVectorDataset& InData) : Doc(InDoc), Data(InData) {}

    void Run()
    {
        const std::int32_t Root = Doc.Root;
        if (Doc.LocalName(Root) != "gpx")
        {
            Data.AddIssue(ESeverity::Error, EGeoImportStatus::FormatError, "GPX-ROOT", "The root element is not <gpx>.");
            return;
        }
        const std::string* Version = Doc.Attribute(Root, "version");
        const std::string Ns = Doc.NamespaceOf(Root);
        if (!Version || (*Version != "1.1" && *Version != "1.0"))
            Data.AddIssue(ESeverity::Warning, EGeoImportStatus::Ok, "GPX-VERSION", "GPX version is missing or not 1.0/1.1; read with GPX 1.1 rules.");
        if (!Ns.empty() && Ns != "http://www.topografix.com/GPX/1/1" && Ns != "http://www.topografix.com/GPX/1/0")
            Data.AddIssue(ESeverity::Warning, EGeoImportStatus::Ok, "GPX-VERSION", "Unexpected GPX namespace " + Ns + ".");
        if (const std::string* Creator = Doc.Attribute(Root, "creator")) Data.Metadata.emplace_back("gpx:creator", *Creator);
        const std::int32_t Meta = Doc.Child(Root, "metadata");
        const std::int32_t MetaNode = Meta >= 0 ? Meta : Root; // GPX 1.0 keeps metadata on the root
        for (const char* Key : {"name", "desc", "time", "keywords"})
            if (const std::string V = Doc.ChildText(MetaNode, Key); !V.empty()) Data.Metadata.emplace_back(std::string("gpx:") + Key, V);
        if (const std::int32_t Author = Doc.Child(MetaNode, "author"); Author >= 0)
        {
            const std::string Name = Doc.ChildText(Author, "name");
            Data.Metadata.emplace_back("gpx:author", Name.empty() ? Xml::Trim(Doc[Author].Text) : Name);
        }
        if (const std::int32_t Copy = Doc.Child(MetaNode, "copyright"); Copy >= 0)
        {
            if (const std::string* Holder = Doc.Attribute(Copy, "author")) Data.Metadata.emplace_back("gpx:copyright", *Holder);
            if (const std::string L = Doc.ChildText(Copy, "license"); !L.empty()) Data.Metadata.emplace_back("gpx:license", L);
        }
        std::size_t W = 0, R = 0, T = 0;
        for (std::int32_t C = Doc[Root].FirstChild; C >= 0; C = Doc[C].NextSibling)
        {
            const std::string_view Name = Doc.LocalName(C);
            if (Name == "wpt") Waypoint(C, ++W);
            else if (Name == "rte") Route(C, ++R);
            else if (Name == "trk") Track(C, ++T);
            else if (Name == "extensions") Data.AddIssue(ESeverity::Info, EGeoImportStatus::Ok, "GPX-EXTENSIONS", "GPX extensions are not imported.");
        }
    }

private:
    const FDocument& Doc;
    FGeoVectorDataset& Data;

    bool Point(std::int32_t P, FGeoVectorRing& Ring, bool& bBadTime)
    {
        const std::string* Lat = Doc.Attribute(P, "lat");
        const std::string* Lon = Doc.Attribute(P, "lon");
        double Y = 0, X = 0;
        if (!Lat || !Lon)
        {
            Data.AddIssue(ESeverity::Error, EGeoImportStatus::FormatError, "GPX-COORD-MISSING",
                          "Point without lat/lon attributes.", Detail::LineLocation(Doc[P].Line));
            return false;
        }
        if (!Detail::ParseNumber(Xml::Trim(*Lat), Y) || !Detail::ParseNumber(Xml::Trim(*Lon), X))
        {
            Data.AddIssue(ESeverity::Error, EGeoImportStatus::FormatError, "GPX-COORD",
                          "Invalid lat/lon value.", Detail::LineLocation(Doc[P].Line));
            return false;
        }
        FGeoVectorCoord C{X, Y, {}};
        if (const std::int32_t E = Doc.Child(P, "ele"); E >= 0)
        {
            double Z = 0;
            if (!Detail::ParseNumber(Xml::Trim(Doc[E].Text), Z))
            {
                Data.AddIssue(ESeverity::Error, EGeoImportStatus::FormatError, "GPX-ELE", "Invalid <ele> value.", Detail::LineLocation(Doc[E].Line));
                return false;
            }
            C.Z = Z;
        }
        Ring.Coords.push_back(C);
        std::string Time = Doc.ChildText(P, "time");
        if (!Time.empty() && !Detail::LooksLikeIsoTime(Time))
        {
            bBadTime = true;
            Time.clear();
        }
        Ring.Times.push_back(std::move(Time));
        return true;
    }

    static void DropEmptyTimes(FGeoVectorRing& Ring)
    {
        for (const auto& T : Ring.Times) if (!T.empty()) return;
        Ring.Times.clear();
    }

    void Common(std::int32_t Node, FGeoVectorFeature& F, const char* Path)
    {
        F.Name = Doc.ChildText(Node, "name");
        F.Description = Doc.ChildText(Node, "desc");
        F.Path = Path;
        F.Location = Detail::LineLocation(Doc[Node].Line);
        for (const char* Key : {"cmt", "src", "sym", "type", "number"})
            if (const std::string V = Doc.ChildText(Node, Key); !V.empty()) F.Attributes.emplace_back(std::string("gpx:") + Key, V);
    }

    void Finish(FGeoVectorFeature&& F, bool bBadTime)
    {
        if (bBadTime)
            Data.AddIssue(ESeverity::Warning, EGeoImportStatus::Ok, "GPX-TIME",
                          "Feature '" + F.Id + "' contains <time> values that are not ISO 8601 date-times; they were dropped.", F.Location);
        for (auto& P : F.Parts) for (auto& R : P.Rings) DropEmptyTimes(R);
        F.Kind = Detail::KindOf(F.Parts);
        if (Detail::AnyHeight(F)) F.HeightMode = EVectorHeightMode::LocalUnspecified;
        Data.Features.push_back(std::move(F));
    }

    void Waypoint(std::int32_t P, std::size_t Ordinal)
    {
        FGeoVectorFeature F;
        F.Id = "wpt" + std::to_string(Ordinal);
        Common(P, F, "Waypoints");
        F.Parts.push_back({EVectorPartType::Point, {FGeoVectorRing{}}});
        bool bBadTime = false;
        if (!Point(P, F.Parts[0].Rings[0], bBadTime)) return;
        Finish(std::move(F), bBadTime);
    }

    void Route(std::int32_t R, std::size_t Ordinal)
    {
        FGeoVectorFeature F;
        F.Id = "rte" + std::to_string(Ordinal);
        Common(R, F, "Routes");
        F.Parts.push_back({EVectorPartType::LineString, {FGeoVectorRing{}}});
        bool bBadTime = false;
        for (std::int32_t P : Doc.Children(R, "rtept"))
            if (!Point(P, F.Parts[0].Rings[0], bBadTime)) return;
        Finish(std::move(F), bBadTime);
    }

    void Track(std::int32_t T, std::size_t Ordinal)
    {
        FGeoVectorFeature F;
        F.Id = "trk" + std::to_string(Ordinal);
        Common(T, F, "Tracks");
        bool bBadTime = false;
        for (std::int32_t S : Doc.Children(T, "trkseg"))
        {
            F.Parts.push_back({EVectorPartType::LineString, {FGeoVectorRing{}}});
            for (std::int32_t P : Doc.Children(S, "trkpt"))
                if (!Point(P, F.Parts.back().Rings[0], bBadTime)) return;
        }
        Finish(std::move(F), bBadTime);
    }
};
}

FGeoVectorDataset ReadGpx(std::string_view Bytes, const FGeoVectorReadOptions& Options)
{
    FGeoVectorDataset Data;
    Data.Format = EVectorFormat::Gpx;
    Data.Crs = {"EPSG", "4326", true, true, "GPX 1.1: lat/lon attributes on WGS 84"};
    Xml::FDocument Doc;
    if (!Xml::Parse(Bytes, Options.Limits, Doc, Data)) return Data;
    FGpxReader(Doc, Data).Run();
    if (Data.HasErrors()) return Data;
    ValidateVectorDataset(Data, Options);
    return Data;
}
}
