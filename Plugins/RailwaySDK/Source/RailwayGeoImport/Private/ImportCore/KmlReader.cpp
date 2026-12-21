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

enum class EAltitude : std::uint8_t { Clamped, Absolute, Invalid };

class FKmlReader
{
public:
    FKmlReader(const FDocument& InDoc, FGeoVectorDataset& InData) : Doc(InDoc), Data(InData) {}

    void Run()
    {
        const std::int32_t Root = Doc.Root;
        if (Doc.LocalName(Root) != "kml")
        {
            Data.AddIssue(ESeverity::Error, EGeoImportStatus::FormatError, "KML-ROOT", "The root element is not <kml>.");
            return;
        }
        const std::string Ns = Doc.NamespaceOf(Root);
        if (Ns.empty())
            Data.AddIssue(ESeverity::Warning, EGeoImportStatus::Ok, "KML-VERSION", "No KML namespace declared; read as OGC KML 2.2.");
        else if (Ns != "http://www.opengis.net/kml/2.2")
        {
            if (Ns.rfind("http://earth.google.com/kml/", 0) == 0)
                Data.AddIssue(ESeverity::Warning, EGeoImportStatus::Ok, "KML-VERSION", "Legacy KML namespace " + Ns + " read with OGC KML 2.2 rules.");
            else
            {
                Data.AddIssue(ESeverity::Error, EGeoImportStatus::Unsupported, "KML-VERSION", "Unsupported KML namespace " + Ns + ".");
                return;
            }
        }
        Container(Root, "");
        if (Links)
            Data.AddIssue(ESeverity::Warning, EGeoImportStatus::Ok, "KML-HREF",
                          std::to_string(Links) + " external link/href reference(s) were not followed (offline import).");
    }

private:
    const FDocument& Doc;
    FGeoVectorDataset& Data;
    std::size_t Placemarks = 0, Links = 0;

    void Container(std::int32_t Node, const std::string& Path)
    {
        for (std::int32_t C = Doc[Node].FirstChild; C >= 0; C = Doc[C].NextSibling)
        {
            const std::string_view Name = Doc.LocalName(C);
            if (Name == "Document" || Name == "Folder")
            {
                std::string Label = Doc.ChildText(C, "name");
                if (Label.empty()) Label = std::string(Name);
                const std::string Child = Path.empty() ? Label : Path + "/" + Label;
                if (Name == "Document" && Path.empty())
                {
                    if (!Doc.ChildText(C, "name").empty()) Data.Metadata.emplace_back("name", Doc.ChildText(C, "name"));
                    if (!Doc.ChildText(C, "description").empty()) Data.Metadata.emplace_back("description", Doc.ChildText(C, "description"));
                }
                Container(C, Child);
            }
            else if (Name == "Placemark") Placemark(C, Path);
            else if (Name == "NetworkLink")
                Data.AddIssue(ESeverity::Warning, EGeoImportStatus::Unsupported, "KML-NETWORKLINK",
                              "NetworkLink '" + Doc.ChildText(C, "name") + "' was not followed (no external loading).", Detail::LineLocation(Doc[C].Line));
            else if (Name == "GroundOverlay" || Name == "PhotoOverlay" || Name == "ScreenOverlay")
                Data.AddIssue(ESeverity::Warning, EGeoImportStatus::Unsupported, "KML-OVERLAY",
                              std::string(Name) + " is not imported; its image is not loaded.", Detail::LineLocation(Doc[C].Line));
            CountLinks(C, Name == "NetworkLink");
        }
    }

    void CountLinks(std::int32_t Node, bool bSkip)
    {
        if (bSkip) return;
        const std::string_view Name = Doc.LocalName(Node);
        if (Name == "Document" || Name == "Folder" || Name == "Placemark") return; // visited separately
        if (Name == "href" && !Xml::Trim(Doc[Node].Text).empty()) ++Links;
        for (std::int32_t C = Doc[Node].FirstChild; C >= 0; C = Doc[C].NextSibling) CountLinks(C, false);
    }

    EAltitude Altitude(std::int32_t Geometry)
    {
        std::string Mode = Doc.ChildText(Geometry, "altitudeMode"); // also matches gx:altitudeMode
        if (Mode.empty() || Mode == "clampToGround" || Mode == "relativeToGround" || Mode == "clampToSeaFloor" || Mode == "relativeToSeaFloor")
            return EAltitude::Clamped;
        if (Mode == "absolute") return EAltitude::Absolute;
        Data.AddIssue(ESeverity::Error, EGeoImportStatus::FormatError, "KML-ALTITUDE-MODE",
                      "Unknown altitudeMode '" + Mode + "'.", Detail::LineLocation(Doc[Geometry].Line));
        return EAltitude::Invalid;
    }

    bool Coordinates(std::int32_t Node, FGeoVectorRing& Ring)
    {
        const std::int32_t C = Doc.Child(Node, "coordinates");
        if (C < 0)
        {
            Data.AddIssue(ESeverity::Error, EGeoImportStatus::FormatError, "KML-COORDINATES",
                          "Missing <coordinates>.", Detail::LineLocation(Doc[Node].Line));
            return false;
        }
        const std::string& Text = Doc[C].Text;
        std::size_t P = 0;
        while (P < Text.size())
        {
            while (P < Text.size() && (Text[P] == ' ' || Text[P] == '\t' || Text[P] == '\r' || Text[P] == '\n')) ++P;
            if (P >= Text.size()) break;
            std::size_t E = P;
            while (E < Text.size() && !(Text[E] == ' ' || Text[E] == '\t' || Text[E] == '\r' || Text[E] == '\n')) ++E;
            const std::string_view Tuple(Text.data() + P, E - P);
            double V[3] = {0, 0, 0};
            std::size_t N = 0, Start = 0;
            bool Ok = true;
            for (std::size_t I = 0; I <= Tuple.size() && Ok; ++I)
            {
                if (I == Tuple.size() || Tuple[I] == ',')
                {
                    Ok = N < 3 && Detail::ParseNumber(Tuple.substr(Start, I - Start), V[N]);
                    ++N;
                    Start = I + 1;
                }
            }
            if (!Ok || N < 2)
            {
                Data.AddIssue(ESeverity::Error, EGeoImportStatus::FormatError, "KML-COORDINATES",
                              "Malformed coordinate tuple '" + std::string(Tuple.substr(0, 64)) + "' (expected lon,lat[,alt]).",
                              Detail::LineLocation(Doc[C].Line));
                return false;
            }
            FGeoVectorCoord Coord{V[0], V[1], {}};
            if (N == 3) Coord.Z = V[2];
            Ring.Coords.push_back(Coord);
            P = E;
        }
        return true;
    }

    bool Track(std::int32_t Node, FGeoVectorPart& Part)
    {
        Part.Type = EVectorPartType::LineString;
        Part.Rings.assign(1, {});
        auto& Ring = Part.Rings[0];
        const auto Whens = Doc.Children(Node, "when");
        const auto Coords = Doc.Children(Node, "coord");
        if (!Whens.empty() && Whens.size() != Coords.size())
        {
            Data.AddIssue(ESeverity::Error, EGeoImportStatus::FormatError, "KML-TRACK",
                          "gx:Track has a different number of <when> and <gx:coord> elements.", Detail::LineLocation(Doc[Node].Line));
            return false;
        }
        for (std::size_t I = 0; I < Coords.size(); ++I)
        {
            const std::string T = Xml::Trim(Doc[Coords[I]].Text);
            double V[3] = {0, 0, 0};
            std::size_t N = 0, P = 0;
            bool Ok = true;
            while (P < T.size() && Ok)
            {
                std::size_t E = T.find(' ', P);
                if (E == std::string::npos) E = T.size();
                if (E > P)
                {
                    Ok = N < 3 && Detail::ParseNumber(std::string_view(T).substr(P, E - P), V[N]);
                    ++N;
                }
                P = E + 1;
            }
            if (!Ok || N < 2)
            {
                Data.AddIssue(ESeverity::Error, EGeoImportStatus::FormatError, "KML-TRACK",
                              "Malformed gx:coord '" + T.substr(0, 64) + "'.", Detail::LineLocation(Doc[Coords[I]].Line));
                return false;
            }
            Ring.Coords.push_back({V[0], V[1], N == 3 ? std::optional<double>(V[2]) : std::nullopt});
            if (!Whens.empty())
            {
                const std::string When = Xml::Trim(Doc[Whens[I]].Text);
                if (!Detail::LooksLikeIsoTime(When))
                {
                    Data.AddIssue(ESeverity::Error, EGeoImportStatus::FormatError, "KML-TIME",
                                  "Invalid <when> value '" + When.substr(0, 40) + "'.", Detail::LineLocation(Doc[Whens[I]].Line));
                    return false;
                }
                Ring.Times.push_back(When);
            }
        }
        return true;
    }

    // Appends parts of one geometry element. Tracks the altitude interpretation.
    bool Geometry(std::int32_t G, std::vector<FGeoVectorPart>& Parts, bool& bAbsolute, bool& bClamped, bool& bAnyGeometry)
    {
        const std::string_view Name = Doc.LocalName(G);
        auto Mark = [&](EAltitude A)
        {
            if (A == EAltitude::Invalid) return false;
            (A == EAltitude::Absolute ? bAbsolute : bClamped) = true;
            return true;
        };
        if (Name == "Point" || Name == "LineString" || Name == "LinearRing")
        {
            bAnyGeometry = true;
            if (!Mark(Altitude(G))) return false;
            FGeoVectorPart Part;
            Part.Type = Name == "Point" ? EVectorPartType::Point : EVectorPartType::LineString;
            Part.Rings.assign(1, {});
            if (!Coordinates(G, Part.Rings[0])) return false;
            Parts.push_back(std::move(Part));
            return true;
        }
        if (Name == "Polygon")
        {
            bAnyGeometry = true;
            if (!Mark(Altitude(G))) return false;
            FGeoVectorPart Part;
            Part.Type = EVectorPartType::Polygon;
            const std::int32_t Outer = Doc.Child(G, "outerBoundaryIs");
            const std::int32_t OuterRing = Outer < 0 ? -1 : Doc.Child(Outer, "LinearRing");
            if (OuterRing < 0)
            {
                Data.AddIssue(ESeverity::Error, EGeoImportStatus::FormatError, "KML-POLYGON",
                              "Polygon without outerBoundaryIs/LinearRing.", Detail::LineLocation(Doc[G].Line));
                return false;
            }
            Part.Rings.emplace_back();
            if (!Coordinates(OuterRing, Part.Rings.back())) return false;
            for (std::int32_t Inner : Doc.Children(G, "innerBoundaryIs"))
                for (std::int32_t Ring : Doc.Children(Inner, "LinearRing"))
                {
                    Part.Rings.emplace_back();
                    if (!Coordinates(Ring, Part.Rings.back())) return false;
                }
            Parts.push_back(std::move(Part));
            return true;
        }
        if (Name == "MultiGeometry")
        {
            bAnyGeometry = true;
            for (std::int32_t C = Doc[G].FirstChild; C >= 0; C = Doc[C].NextSibling)
                if (!Geometry(C, Parts, bAbsolute, bClamped, bAnyGeometry)) return false;
            return true;
        }
        if (Name == "Track" || Name == "MultiTrack")
        {
            bAnyGeometry = true;
            if (!Mark(Altitude(G))) return false;
            if (Name == "MultiTrack")
            {
                for (std::int32_t T : Doc.Children(G, "Track"))
                {
                    FGeoVectorPart Part;
                    if (!Track(T, Part)) return false;
                    Parts.push_back(std::move(Part));
                }
                return true;
            }
            FGeoVectorPart Part;
            if (!Track(G, Part)) return false;
            Parts.push_back(std::move(Part));
            return true;
        }
        if (Name == "Model")
        {
            bAnyGeometry = true;
            Data.AddIssue(ESeverity::Warning, EGeoImportStatus::Unsupported, "KML-MODEL",
                          "<Model> geometry is not imported; its file is not loaded.", Detail::LineLocation(Doc[G].Line));
        }
        return true;
    }

    void Placemark(std::int32_t P, const std::string& Path)
    {
        ++Placemarks;
        FGeoVectorFeature F;
        if (const std::string* Id = Doc.Attribute(P, "id")) F.SourceId = *Id;
        F.Id = F.SourceId.empty() ? "pm" + std::to_string(Placemarks) : F.SourceId;
        F.Name = Doc.ChildText(P, "name");
        F.Description = Doc.ChildText(P, "description");
        F.Path = Path;
        F.Location = Detail::LineLocation(Doc[P].Line);
        if (const std::int32_t E = Doc.Child(P, "ExtendedData"); E >= 0)
        {
            for (std::int32_t D : Doc.Children(E, "Data"))
                if (const std::string* Key = Doc.Attribute(D, "name")) F.Attributes.emplace_back(*Key, Doc.ChildText(D, "value"));
            for (std::int32_t S : Doc.Children(E, "SchemaData"))
                for (std::int32_t D : Doc.Children(S, "SimpleData"))
                    if (const std::string* Key = Doc.Attribute(D, "name")) F.Attributes.emplace_back(*Key, Xml::Trim(Doc[D].Text));
        }
        if (const std::int32_t T = Doc.Child(P, "TimeStamp"); T >= 0) F.Attributes.emplace_back("kml:TimeStamp", Doc.ChildText(T, "when"));
        if (const std::int32_t T = Doc.Child(P, "TimeSpan"); T >= 0)
        {
            F.Attributes.emplace_back("kml:TimeSpanBegin", Doc.ChildText(T, "begin"));
            F.Attributes.emplace_back("kml:TimeSpanEnd", Doc.ChildText(T, "end"));
        }
        bool bAbsolute = false, bClamped = false, bAnyGeometry = false;
        for (std::int32_t C = Doc[P].FirstChild; C >= 0; C = Doc[C].NextSibling)
            if (!Geometry(C, F.Parts, bAbsolute, bClamped, bAnyGeometry)) return;
        CountLinks(P, false);
        for (std::int32_t C = Doc[P].FirstChild; C >= 0; C = Doc[C].NextSibling) CountLinks(C, false);
        if (!bAnyGeometry)
        {
            Data.AddIssue(ESeverity::Warning, EGeoImportStatus::Ok, "KML-NO-GEOMETRY",
                          "Placemark '" + F.Name + "' has no geometry and was not imported.", F.Location);
            return;
        }
        if (F.Parts.empty()) return; // only unsupported geometry, already reported
        F.Kind = Detail::KindOf(F.Parts);
        const bool bHeights = Detail::AnyHeight(F);
        if (!bHeights) F.HeightMode = EVectorHeightMode::None;
        else if (bAbsolute && !bClamped) F.HeightMode = EVectorHeightMode::Egm96;
        else
        {
            F.HeightMode = EVectorHeightMode::Ignored;
            Data.AddIssue(bAbsolute ? ESeverity::Warning : ESeverity::Info, EGeoImportStatus::Ok, "KML-ALTITUDE-IGNORED",
                          "Altitudes of '" + F.Id + "' are relative to or clamped to an unknown surface and are not used.", F.Location);
        }
        Data.Features.push_back(std::move(F));
    }
};
}

FGeoVectorDataset ReadKml(std::string_view Bytes, const FGeoVectorReadOptions& Options)
{
    FGeoVectorDataset Data;
    Data.Format = EVectorFormat::Kml;
    Data.Crs = {"EPSG", "4326", true, true, "OGC KML 2.2: longitude/latitude on WGS 84"};
    Xml::FDocument Doc;
    if (!Xml::Parse(Bytes, Options.Limits, Doc, Data)) return Data;
    FKmlReader(Doc, Data).Run();
    if (Data.HasErrors()) return Data;
    ValidateVectorDataset(Data, Options);
    return Data;
}
}
