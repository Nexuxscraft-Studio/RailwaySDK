#include "GeoRasterOps.h"
#include "GeoTiffReader.h"
#include "GeoVectorImportService.h"
#include "GeoUnreal/RailwayGeoSubsystem.h"
#include "ImportCore/TextGrid.h"
#include "RailwayDefinitions.h"

namespace RailwayRaster
{
using namespace Railway::Geo;

bool Decode(TConstArrayView<uint8> Bytes, const FString& Extension, const FIntVector& C, FRasterGrid& Out,
    FString& Error, TFunctionRef<bool()> Cancelled)
{
    if (Bytes.Num()>=4 && ((Bytes[0]=='I' && Bytes[1]=='I') || (Bytes[0]=='M' && Bytes[1]=='M')))
        return ReadGeoTiffBytes(Bytes,Out,Error,Cancelled);
    FTextGridOptions O{C.X,C.Y,C.Z,16000000,[&]{return Cancelled();}};
    std::string Why;
    if (ReadTextGrid({reinterpret_cast<const char*>(Bytes.GetData()),size_t(Bytes.Num())},
        Extension.Equals(TEXT("xyz"),ESearchCase::IgnoreCase),O,Out,Why)) return true;
    Error=UTF8_TO_TCHAR(Why.c_str());
    return false;
}

bool ResolveCrs(FRailwayCrsReference& Crs, const std::string& Embedded, bool bHeight)
{
    FString Id=UTF8_TO_TCHAR(Embedded.c_str());
    if (Crs.Code.IsEmpty() && Id.StartsWith(TEXT("EPSG:")))
    {
        Crs.Authority=TEXT("EPSG"); Crs.Code=Id.Mid(5);
        Crs.Resolution=ERailwayCrsResolution::Resolved;
        if (bHeight)
        {
            Crs.Kind=ERailwayCrsKind::Vertical;
            if (Crs.Code==TEXT("7837")) Crs.HeightKind=ERailwayHeightKind::Normal;
        }
        else
        {
            auto Info=ICrsTransformer::Make()->Describe(Crs);
            if (Info.Status!=EGeoImportStatus::Ok) return false;
            Crs.Kind=Info.Value.Descriptor.Kind=="Projected" ? ERailwayCrsKind::Projected : ERailwayCrsKind::Geographic2D;
        }
    }
    return Crs.Authority==TEXT("EPSG") && !Crs.Code.IsEmpty() &&
        (Id.IsEmpty() || Id==TEXT("EPSG:")+Crs.Code) &&
        (Crs.Resolution==ERailwayCrsResolution::Resolved || Crs.Resolution==ERailwayCrsResolution::AssignedByUser) &&
        (!bHeight || (Crs.Kind==ERailwayCrsKind::Vertical && Crs.HeightKind!=ERailwayHeightKind::None &&
        (Crs.Code!=TEXT("7837") || Crs.HeightKind==ERailwayHeightKind::Normal)));
}

void ApplyCrs(FRasterGrid& T, const FRailwayCrsReference& Horizontal, const FRailwayCrsReference& Vertical)
{
    T.HorizontalCrs=TCHAR_TO_UTF8(*(TEXT("EPSG:")+Horizontal.Code));
    T.VerticalCrs=TCHAR_TO_UTF8(*(TEXT("EPSG:")+Vertical.Code));
    T.HeightKind=static_cast<EHeightKind>(Vertical.HeightKind);
}

bool FOperations::Create(const FRailwayCrsReference& Horizontal, const FRailwayCrsReference& SourceVertical,
    const FRailwayRasterSettings& S, const URailwayGeoDefinition& Geo, FString& Error, const FString* GeoidGrid)
{
    FText Reason;
    Frame=URailwayGeoSubsystem::MakeGeoFrame(Geo,Reason);
    if (!Frame) { Error=Reason.ToString(); return false; }
    auto Registry=ICrsTransformer::Make();
    const auto Info=Registry->Describe(Horizontal);
    if (Info.Status!=EGeoImportStatus::Ok ||
        !((Info.Value.Descriptor.Kind=="Projected" && Horizontal.Kind==ERailwayCrsKind::Projected) ||
          (Info.Value.Descriptor.Kind=="Geographic2D" && Horizontal.Kind==ERailwayCrsKind::Geographic2D)))
    { Error=TEXT("Horizontal CRS kind does not match registry"); return false; }
    auto Ref=Geo.GeographicCrs;
    Ref.Kind=ERailwayCrsKind::Geographic2D;
    const bool Etrs=Ref.Code==TEXT("4258") || Ref.Code==TEXT("4937");
    Ref.Code=Etrs ? TEXT("4258") : TEXT("4326");
    FCrsOperationPolicy Policy;
    if (S.bAcceptWgs84Etrs89Approximation) Policy.AcceptedWgs84Etrs89AccuracyM=1.0;
    auto Op=Registry->Create(Ref,Horizontal,Policy);
    if (!Op.Value) { Error=TEXT("Horizontal transformation unavailable. ")+Op.Detail; return false; }
    XY=MoveTemp(Op.Value);
    Vertical.Reset();
    if (Geo.VerticalCrs.Code!=SourceVertical.Code || Geo.VerticalCrs.Authority!=SourceVertical.Authority ||
        Geo.VerticalCrs.HeightKind!=SourceVertical.HeightKind)
    {
        auto From=Ref, To=Ref;
        From.Kind=To.Kind=ERailwayCrsKind::None;
        if (SourceVertical.HeightKind==ERailwayHeightKind::Ellipsoidal)
        {
            From.Code=Etrs ? TEXT("4937") : TEXT("4979");
            if (SourceVertical.Code!=From.Code) { Error=TEXT("Ellipsoid datum mismatch"); return false; }
            From.Kind=ERailwayCrsKind::Geographic3D;
        }
        else From.Code+=TEXT("+")+SourceVertical.Code;
        To.Code+=TEXT("+")+Geo.VerticalCrs.Code;
        Policy.bRequireHeight=true;
        FRailwayVectorSettings Geoid;
        Geoid.GeoidGridDataRoot=S.GeoidGridDataRoot;
        Geoid.GeoidGridRelativePath=S.GeoidGridRelativePath;
        Policy.Gcg2016Path=GeoidGrid ? *GeoidGrid : FGeoVectorImportService::ResolveGeoidGrid(Geoid);
        Policy.Gcg2016Sha256=S.GeoidGridSha256;
        auto Heights=Registry->Create(From,To,Policy);
        if (!Heights.Value) { Error=TEXT("Vertical transformation unavailable. ")+Heights.Detail; return false; }
        Vertical=MoveTemp(Heights.Value);
    }
    return true;
}

TGeoResult<FGeoPoint> FOperations::Geographic(FGeoVec2 P) const { return Frame->Frame.ToGeographic({P.X,P.Y,0}); }

TGeoResult<FGeoVec2> FOperations::ToSource(FGeoVec2 P) const
{
    using Result=TGeoResult<FGeoVec2>;
    const auto G=Geographic(P);
    if (!G.IsOk()) return Result::Failure(G.Status());
    FGeoVec3 V{FMath::RadiansToDegrees(G.Value().LonRad),FMath::RadiansToDegrees(G.Value().LatRad),0};
    if (XY->TransformInPlace({&V,1})!=EGeoImportStatus::Ok) return Result::Failure(EGeoStatus::OutOfDomain);
    return Result::Success({V.X,V.Y});
}

TGeoResult<double> FOperations::ToRouteHeight(FGeoVec2 P,double Z) const
{
    using Result=TGeoResult<double>;
    const auto G=Geographic(P);
    if (!G.IsOk()) return Result::Failure(G.Status());
    FGeoVec3 V{FMath::RadiansToDegrees(G.Value().LonRad),FMath::RadiansToDegrees(G.Value().LatRad),Z};
    if (Vertical && Vertical->TransformInPlace({&V,1})!=EGeoImportStatus::Ok)
        return Result::Failure(EGeoStatus::OutOfDomain);
    return Result::Success(V.Z-G.Value().HeightM);
}
}
