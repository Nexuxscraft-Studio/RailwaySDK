#include "ImportCore/VectorReaders.h"
#include "ImportCore/VectorGeometry.h"
#include "ImportCore/VectorBuild.h"
#include "ImportCore/JsonReader.h"

namespace Railway::Geo
{
namespace
{
using ESeverity = FGeoImportIssue::ESeverity;
using Json::EType;
using Json::FValue;

class FGeoJsonReader
{
public:
    FGeoJsonReader(FGeoVectorDataset& InData, const FGeoVectorReadOptions& InOptions) : Data(InData), Options(InOptions) {}

    void Run(const FValue& Root)
    {
        if (Root.Type != EType::Object)
        {
            Error(Root, "GEOJSON-ROOT", "The GeoJSON root must be an object.");
            return;
        }
        if (!CheckKeys(Root) || !Crs(Root)) return;
        const std::string Type = TypeOf(Root);
        if (Type == "FeatureCollection")
        {
            const FValue* Features = Root.Find("features");
            if (!Features || Features->Type != EType::Array)
            {
                Error(Root, "GEOJSON-FEATURES", "FeatureCollection requires a 'features' array.");
                return;
            }
            for (const auto& F : Features->Items)
                if (!Feature(F)) return;
        }
        else if (Type == "Feature") Feature(Root);
        else
        {
            FGeoVectorFeature F;
            F.Id = "f1";
            F.Location = Detail::LineLocation(Root.Line);
            if (Geometry(Root, F.Parts, 0)) Finish(std::move(F));
        }
    }

private:
    FGeoVectorDataset& Data;
    const FGeoVectorReadOptions& Options;
    std::size_t Ordinal = 0;
    bool bHeightConvention = true; // RFC 7946 ellipsoidal heights unless a legacy CRS was confirmed

    bool Error(const FValue& At, const char* Rule, const std::string& Message, EGeoImportStatus Code = EGeoImportStatus::FormatError)
    {
        Data.AddIssue(ESeverity::Error, Code, Rule, Message, Detail::LineLocation(At.Line));
        return false;
    }

    static std::string TypeOf(const FValue& V)
    {
        const FValue* T = V.Find("type");
        return T && T->Type == EType::String ? T->String : std::string();
    }

    bool CheckKeys(const FValue& V)
    {
        for (const char* Key : {"type", "coordinates", "geometry", "geometries", "features", "properties", "id", "crs"})
            if (V.Count(Key) > 1) return Error(V, "GEOJSON-DUPLICATE-KEY", std::string("Duplicate member '") + Key + "'.");
        return true;
    }

    bool Crs(const FValue& Root)
    {
        const FValue* Crs = Root.Find("crs");
        if (!Crs || Crs->Type == EType::Null) return true;
        std::string Name;
        if (const FValue* P = Crs->Find("properties"))
            if (const FValue* N = P->Find("name"); N && N->Type == EType::String) Name = N->String;
        if (Name == "urn:ogc:def:crs:OGC:1.3:CRS84" || Name == "urn:ogc:def:crs:OGC::CRS84")
        {
            Data.AddIssue(ESeverity::Info, EGeoImportStatus::Ok, "GEOJSON-LEGACY-CRS", "Legacy 'crs' member names CRS84, identical to RFC 7946.");
            return true;
        }
        if (!Options.bGeoJsonLegacyCrsConfirmed)
            return Error(*Crs, "GEOJSON-LEGACY-CRS",
                         "Legacy 'crs' member '" + Name + "' contradicts RFC 7946 (WGS 84 longitude/latitude). "
                         "Confirm the CRS explicitly to import this file.", EGeoImportStatus::CrsUnknown);
        std::string Code;
        for (const char* Prefix : {"urn:ogc:def:crs:EPSG::", "urn:ogc:def:crs:EPSG:", "EPSG:"})
            if (Code.empty() && Name.rfind(Prefix, 0) == 0) Code = Name.substr(std::string(Prefix).size());
        if (Code.empty() || Code.find_first_not_of("0123456789") != std::string::npos)
            return Error(*Crs, "GEOJSON-LEGACY-CRS", "Legacy 'crs' member '" + Name + "' is not an EPSG code.", EGeoImportStatus::CrsUnknown);
        const bool bGeographic = Code == "4326" || Code == "4258" || Code == "4979" || Code == "4937";
        Data.Crs = {"EPSG", Code, false, bGeographic, "legacy GeoJSON 2008 'crs' member, confirmed by the user"};
        bHeightConvention = false;
        Data.AddIssue(ESeverity::Warning, EGeoImportStatus::Ok, "GEOJSON-LEGACY-CRS",
                      "Legacy 'crs' member EPSG:" + Code + " accepted after explicit confirmation; coordinates are read as X,Y in that CRS.");
        return true;
    }

    bool Position(const FValue& V, FGeoVectorCoord& Out)
    {
        if (V.Type != EType::Array || V.Items.size() < 2)
            return Error(V, "GEOJSON-POSITION", "A position needs at least two numbers.");
        for (std::size_t I = 0; I < V.Items.size() && I < 3; ++I)
            if (V.Items[I].Type != EType::Number) return Error(V, "GEOJSON-POSITION", "Position elements must be numbers.");
        Out = {V.Items[0].Number, V.Items[1].Number, {}};
        if (V.Items.size() >= 3) Out.Z = V.Items[2].Number;
        if (V.Items.size() > 3 && !bExtraReported)
        {
            bExtraReported = true;
            Data.AddIssue(ESeverity::Warning, EGeoImportStatus::Ok, "GEOJSON-EXTRA-ORDINATES",
                          "Positions with more than three elements: extra elements are ignored (RFC 7946 §3.1.1).", Detail::LineLocation(V.Line));
        }
        return true;
    }
    bool bExtraReported = false;

    bool Positions(const FValue& V, FGeoVectorRing& Ring)
    {
        if (V.Type != EType::Array) return Error(V, "GEOJSON-COORDINATES", "Expected an array of positions.");
        for (const auto& P : V.Items)
        {
            FGeoVectorCoord C;
            if (!Position(P, C)) return false;
            Ring.Coords.push_back(C);
        }
        return true;
    }

    bool PolygonRings(const FValue& V, FGeoVectorPart& Part)
    {
        Part.Type = EVectorPartType::Polygon;
        if (V.Type != EType::Array) return Error(V, "GEOJSON-COORDINATES", "Polygon coordinates must be an array of rings.");
        for (const auto& R : V.Items)
        {
            Part.Rings.emplace_back();
            if (!Positions(R, Part.Rings.back())) return false;
        }
        return true;
    }

    bool Geometry(const FValue& G, std::vector<FGeoVectorPart>& Parts, int Depth)
    {
        if (G.Type != EType::Object) return Error(G, "GEOJSON-GEOMETRY", "A geometry must be an object.");
        if (!CheckKeys(G)) return false;
        const std::string Type = TypeOf(G);
        if (Type == "GeometryCollection")
        {
            const FValue* Items = G.Find("geometries");
            if (!Items || Items->Type != EType::Array) return Error(G, "GEOJSON-GEOMETRY", "GeometryCollection requires 'geometries'.");
            if (Depth > 0)
                Data.AddIssue(ESeverity::Warning, EGeoImportStatus::Ok, "GEOJSON-NESTED-COLLECTION",
                              "Nested GeometryCollection flattened (discouraged by RFC 7946 §3.1.8).", Detail::LineLocation(G.Line));
            for (const auto& Item : Items->Items)
                if (!Geometry(Item, Parts, Depth + 1)) return false;
            return true;
        }
        const FValue* C = G.Find("coordinates");
        if (!C) return Error(G, "GEOJSON-COORDINATES", "Geometry '" + Type + "' has no 'coordinates'.");
        if (Type == "Point")
        {
            FGeoVectorPart Part{EVectorPartType::Point, {FGeoVectorRing{}}};
            FGeoVectorCoord P;
            if (!Position(*C, P)) return false;
            Part.Rings[0].Coords.push_back(P);
            Parts.push_back(std::move(Part));
            return true;
        }
        if (Type == "MultiPoint" || Type == "LineString")
        {
            FGeoVectorRing Ring;
            if (!Positions(*C, Ring)) return false;
            if (Type == "LineString")
            {
                Parts.push_back({EVectorPartType::LineString, {std::move(Ring)}});
                return true;
            }
            if (Ring.Coords.empty()) return Error(G, "GEOJSON-EMPTY", "Empty MultiPoint.");
            for (const auto& P : Ring.Coords) Parts.push_back({EVectorPartType::Point, {FGeoVectorRing{{P}, {}}}});
            return true;
        }
        if (Type == "MultiLineString")
        {
            if (C->Type != EType::Array) return Error(G, "GEOJSON-COORDINATES", "MultiLineString coordinates must be an array.");
            if (C->Items.empty()) return Error(G, "GEOJSON-EMPTY", "Empty MultiLineString.");
            for (const auto& L : C->Items)
            {
                FGeoVectorRing Ring;
                if (!Positions(L, Ring)) return false;
                Parts.push_back({EVectorPartType::LineString, {std::move(Ring)}});
            }
            return true;
        }
        if (Type == "Polygon")
        {
            FGeoVectorPart Part;
            if (!PolygonRings(*C, Part)) return false;
            Parts.push_back(std::move(Part));
            return true;
        }
        if (Type == "MultiPolygon")
        {
            if (C->Type != EType::Array) return Error(G, "GEOJSON-COORDINATES", "MultiPolygon coordinates must be an array.");
            if (C->Items.empty()) return Error(G, "GEOJSON-EMPTY", "Empty MultiPolygon.");
            for (const auto& P : C->Items)
            {
                FGeoVectorPart Part;
                if (!PolygonRings(P, Part)) return false;
                Parts.push_back(std::move(Part));
            }
            return true;
        }
        return Error(G, "GEOJSON-TYPE", "Unsupported geometry type '" + Type + "'.", EGeoImportStatus::Unsupported);
    }

    static std::string Text(const FValue& V)
    {
        switch (V.Type)
        {
            case EType::Null: return {};
            case EType::Bool: return V.Bool ? "true" : "false";
            case EType::Number:
            case EType::String: return V.String;
            default: return Json::Serialize(V);
        }
    }

    bool Feature(const FValue& V)
    {
        ++Ordinal;
        if (V.Type != EType::Object || TypeOf(V) != "Feature") return Error(V, "GEOJSON-FEATURE", "Expected an object of type 'Feature'.");
        if (!CheckKeys(V)) return false;
        FGeoVectorFeature F;
        F.Location = Detail::LineLocation(V.Line);
        if (const FValue* Id = V.Find("id"))
        {
            if (Id->Type != EType::String && Id->Type != EType::Number)
                return Error(*Id, "GEOJSON-ID", "Feature 'id' must be a string or number.");
            F.SourceId = Id->String;
        }
        F.Id = F.SourceId.empty() ? "f" + std::to_string(Ordinal) : F.SourceId;
        if (const FValue* Props = V.Find("properties"); Props && Props->Type != EType::Null)
        {
            if (Props->Type != EType::Object) return Error(*Props, "GEOJSON-PROPERTIES", "'properties' must be an object or null.");
            for (const auto& M : Props->Members)
            {
                F.Attributes.emplace_back(M.first, Text(M.second));
                if (M.first == "name" && M.second.Type == EType::String && F.Name.empty()) F.Name = M.second.String;
                if (M.first == "description" && M.second.Type == EType::String && F.Description.empty()) F.Description = M.second.String;
            }
        }
        const FValue* G = V.Find("geometry");
        if (!G) return Error(V, "GEOJSON-FEATURE", "Feature without a 'geometry' member.");
        if (G->Type == EType::Null)
        {
            Data.AddIssue(ESeverity::Warning, EGeoImportStatus::Ok, "GEOJSON-NULL-GEOMETRY",
                          "Feature '" + F.Id + "' has a null geometry (unlocated) and was not imported.", F.Location);
            return true;
        }
        if (!Geometry(*G, F.Parts, 0)) return false;
        Finish(std::move(F));
        return true;
    }

    void Finish(FGeoVectorFeature&& F)
    {
        F.Kind = Detail::KindOf(F.Parts);
        if (Detail::AnyHeight(F))
            F.HeightMode = bHeightConvention ? EVectorHeightMode::EllipsoidalWgs84 : EVectorHeightMode::LocalUnspecified;
        Data.Features.push_back(std::move(F));
    }
};
}

FGeoVectorDataset ReadGeoJson(std::string_view Bytes, const FGeoVectorReadOptions& Options)
{
    FGeoVectorDataset Data;
    Data.Format = EVectorFormat::GeoJson;
    Data.Crs = {"EPSG", "4326", true, true, "RFC 7946: longitude/latitude on WGS 84 (CRS84)"};
    Json::FValue Root;
    if (!Json::Parse(Bytes, Options.Limits, Root, Data)) return Data;
    FGeoJsonReader(Data, Options).Run(Root);
    if (Data.HasErrors()) return Data;
    ValidateVectorDataset(Data, Options);
    return Data;
}
}
