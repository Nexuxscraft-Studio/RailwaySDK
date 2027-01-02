#include "CrsTransformer.h"
#include "CrsCatalog.h"
#include "GeoCore/RouteFrame.h"
#include "Misc/Paths.h"
#include "Misc/FileHelper.h"
#include "HAL/FileManager.h"
#include "GeoCore/RasterView.h"
#include <memory>
#if RAILWAY_WITH_PROJ
THIRD_PARTY_INCLUDES_START
#include <proj.h>
#if PLATFORM_WINDOWS
#include "Windows/WindowsHWrapper.h"
#include <bcrypt.h>
#else
#include <openssl/sha.h>
#endif
THIRD_PARTY_INCLUDES_END
#endif

namespace Railway::Geo
{
namespace
{
using Status = EGeoImportStatus;
using OperationResult = FGeoImportResult<TUniquePtr<ICoordinateOperation>>;
class FRegistry final : public ICrsTransformer
{
public:
    FGeoImportResult<FCrsInfo> Describe(const FRailwayCrsReference& Ref) const override;
    OperationResult Create(const FRailwayCrsReference& Src, const FRailwayCrsReference& Dst,
                           const FCrsOperationPolicy& Policy) const override;
};

#if RAILWAY_WITH_PROJ
static_assert(PROJ_VERSION_MAJOR == 9 && PROJ_VERSION_MINOR == 1 && PROJ_VERSION_PATCH == 1);
struct FRelease
{
    void operator()(PJ* P) const { proj_destroy(P); }
    void operator()(PJ_CONTEXT* C) const { proj_context_destroy(C); }
    void operator()(PJ_OPERATION_FACTORY_CONTEXT* F) const { proj_operation_factory_context_destroy(F); }
    void operator()(PJ_OBJ_LIST* L) const { proj_list_destroy(L); }
};
using Object = std::unique_ptr<PJ, FRelease>;
using Context = std::unique_ptr<PJ_CONTEXT, FRelease>;

Context OpenRegistry()
{
    Context C(proj_context_create());
    if (!C) return {};
    proj_log_level(C.get(), PJ_LOG_NONE);
    proj_context_set_enable_network(C.get(), 0);
    const FString Root = FPaths::ConvertRelativePathToFull(FPaths::EnginePluginsDir() / TEXT("Runtime/GeoReferencing/Resources/PROJ"));
    FTCHARToUTF8 Path(*Root);
    const char* Dir = Path.Get();
    proj_context_set_search_paths(C.get(), 1, &Dir);
    if (!proj_context_set_database_path(C.get(), TCHAR_TO_UTF8(*(Root / TEXT("proj.db"))), nullptr, nullptr))
        return {};
    return C;
}

Object Lookup(PJ_CONTEXT* C, const FRailwayCrsReference& Ref)
{
    if (!Ref.Authority.Equals(TEXT("EPSG"), ESearchCase::IgnoreCase) || Ref.Code.Len() > 19) return {};
    TArray<FString> Parts;
    Ref.Code.ParseIntoArray(Parts, TEXT("+"), false);
    if (Parts.IsEmpty() || Parts.Num() > 2) return {};
    for (const FString& Part : Parts)
    {
        if (Part.IsEmpty() || Part.Len() > 9) return {};
        for (TCHAR Ch : Part) if (Ch < '0' || Ch > '9') return {};
    }
    Object Crs(proj_create(C, TCHAR_TO_UTF8(*(TEXT("EPSG:") + Ref.Code))));
    if (!Crs || !proj_is_crs(Crs.get())) return {};
    return Crs;
}

FString Code(const PJ* P)
{
    const char* Id = P ? proj_get_id_code(P, 0) : nullptr;
    return Id ? UTF8_TO_TCHAR(Id) : TEXT("");
}

EHeightKind Height(const FString& Id)
{
    switch (FCString::Atoi(*Id))
    {
        case 7837: case 5783: case 5785: case 5621: case 9389: return EHeightKind::Normal;
        case 5784: return EHeightKind::NormalOrthometric;
        case 5773: case 3855: case 5703: return EHeightKind::Orthometric;
        default: return EHeightKind::None;
    }
}

bool AppendAxes(PJ_CONTEXT* C, PJ* Crs, FCrsInfo& Info)
{
    Object CS(proj_crs_get_coordinate_system(C, Crs));
    if (!CS) return false;
    for (int I = 0; I < proj_cs_get_axis_count(C, CS.get()); ++I)
    {
        const char *Direction = nullptr, *Unit = nullptr;
        double Factor = 0;
        if (!proj_cs_get_axis_info(C, CS.get(), I, nullptr, nullptr, &Direction, &Factor, &Unit, nullptr, nullptr)
            || !Unit || !Direction || Factor <= 0) return false;
        if (Info.AxisToSI.IsEmpty()) Info.Descriptor.Unit = Unit;
        else Info.Descriptor.AxisOrder += ",";
        Info.Descriptor.AxisOrder += Direction;
        Info.AxisToSI.Add(Factor);
    }
    return true;
}

FGeoImportResult<FCrsInfo> FRegistry::Describe(const FRailwayCrsReference& Ref) const
{
    Context Owner = OpenRegistry();
    PJ_CONTEXT* C = Owner.get();
    if (!C) return {Status::TransformUnavailable, {}, TEXT("PROJ registry unavailable")};
    Object Crs = Lookup(C, Ref);
    if (!Crs) return {Ref.Kind == ERailwayCrsKind::Vertical ? Status::VerticalCrsUnknown : Status::CrsUnknown};
    PJ* P = Crs.get();
    FCrsInfo Info;
    Info.Name = UTF8_TO_TCHAR(proj_get_name(P));
    auto& D = Info.Descriptor;
    D.Authority = "EPSG";
    D.Code = TCHAR_TO_UTF8(*Ref.Code);
    D.Resolution = ECrsResolution::Resolved;
    if (Ref.bHasCoordinateEpoch) D.CoordinateEpochYear = Ref.CoordinateEpochYear;
    const char* Wkt = proj_as_wkt(C, P, PJ_WKT2_2019, nullptr);
    if (!Wkt) return {Status::CrsUnknown};
    D.Wkt2 = Wkt;
    FGeoBox2 Bounds;
    const char* Area = nullptr;
    if (proj_get_area_of_use(C, P, &Bounds.Min.X, &Bounds.Min.Y, &Bounds.Max.X, &Bounds.Max.Y, &Area))
    {
        Info.AreaDegrees = Bounds;
        if (Area) Info.Area = UTF8_TO_TCHAR(Area);
    }
    Object H, V;
    switch (proj_get_type(P))
    {
        case PJ_TYPE_COMPOUND_CRS:
            H.reset(proj_crs_get_sub_crs(C, P, 0));
            V.reset(proj_crs_get_sub_crs(C, P, 1));
            if (!H || !V || proj_get_type(V.get()) != PJ_TYPE_VERTICAL_CRS) return {Status::VerticalCrsUnknown};
            D.Kind = "Compound";
            break;
        case PJ_TYPE_VERTICAL_CRS: D.Kind = "Vertical"; V = std::move(Crs); break;
        case PJ_TYPE_GEOGRAPHIC_3D_CRS: D.Kind = "Geographic3D"; D.HeightKind = EHeightKind::Ellipsoidal; break;
        case PJ_TYPE_GEOGRAPHIC_2D_CRS: D.Kind = "Geographic2D"; break;
        case PJ_TYPE_PROJECTED_CRS: D.Kind = "Projected"; break;
        case PJ_TYPE_GEOCENTRIC_CRS: D.Kind = "Geocentric"; break;
        default: return {Status::CrsUnknown};
    }
    if (!H && !V) H = std::move(Crs);
    if (H)
    {
        Info.HorizontalCode = Code(H.get());
        Object Geo(proj_crs_get_geodetic_crs(C, H.get()));
        Info.GeographicCode = Code(Geo.get());
        Object E(proj_get_ellipsoid(C, H.get()));
        double A, B, InvF;
        int Computed;
        if (E && proj_ellipsoid_get_parameters(C, E.get(), &A, &B, &Computed, &InvF))
        {
            auto Shape = FEllipsoid::Create(A, InvF);
            if (Shape.IsOk()) D.Ellipsoid = Shape.Value();
        }
        if (!AppendAxes(C, H.get(), Info)) return {Status::CrsUnknown};
    }
    if (V)
    {
        Info.VerticalCode = Code(V.get());
        D.HeightKind = Height(Info.VerticalCode);
        if (!AppendAxes(C, V.get(), Info)) return {Status::VerticalCrsUnknown};
    }
    return {Status::Ok, MoveTemp(Info)};
}

class FGcgOperation final : public ICoordinateOperation
{
public:
    TArray<float> Samples;
    TOptional<FRasterView> View;
    FString Hash;
    bool bToNormal = false;
    TUniquePtr<ICoordinateOperation> Horizontal;

    bool Load(const FCrsOperationPolicy& Policy)
    {
        constexpr int32 HeaderSize = 40;
        const int64 Size = IFileManager::Get().FileSize(*Policy.Gcg2016Path);
        if (Policy.Gcg2016Sha256.Len() != 64 || Size <= HeaderSize || Size > 128*1024*1024) return false;
        TArray<uint8> Bytes;
        if (!FFileHelper::LoadFileToArray(Bytes, *Policy.Gcg2016Path) || Bytes.Num() != Size) return false;
        uint8 Digest[32];
#if PLATFORM_WINDOWS
        if (BCryptHash(BCRYPT_SHA256_ALG_HANDLE, nullptr, 0, Bytes.GetData(), Bytes.Num(), Digest, sizeof Digest) < 0)
#else
        if (!SHA256(Bytes.GetData(), Bytes.Num(), Digest))
#endif
            return false;
        Hash = BytesToHex(Digest, sizeof Digest);
        if (!Hash.Equals(Policy.Gcg2016Sha256, ESearchCase::IgnoreCase)) return false;
        FRasterGridSpec Spec{};
        static_assert(offsetof(FRasterGridSpec, Convention) == HeaderSize);
        FMemory::Memcpy(&Spec, Bytes.GetData(), HeaderSize);
        Spec.Convention = ESampleConvention::PixelIsPoint;
        if ((Size - HeaderSize) % sizeof(float)) return false;
        Samples.SetNumUninitialized((Bytes.Num() - HeaderSize) / sizeof(float));
        FMemory::Memcpy(Samples.GetData(), Bytes.GetData() + HeaderSize, Size - HeaderSize);
        const auto Grid = FRasterView::Create<float>(Spec, {Samples.GetData(), size_t(Samples.Num())}, 999999.);
        if (!Grid.IsOk()) return false;
        View = Grid.Value();
        return true;
    }

    double AccuracyM() const override { return -1; } // Bilinear approximation, not the BKG spline.
    FString Description() const override { return TEXT("GCG2016 bilinear SHA256=") + Hash; }
    EGeoImportStatus TransformInPlace(TArrayView<FGeoVec3> Points) const override
    {
        TArray<FGeoVec3> Buffer(Points.GetData(), Points.Num());
        if (!bToNormal && Horizontal->TransformInPlace(Buffer) != Status::Ok) return Status::TransformUnavailable;
        for (auto& P : Buffer)
        {
            auto Zeta = View->SampleBilinear(P.X, P.Y);
            if (!Zeta.IsOk()) return Status::GridUnavailable;
            P.Z += bToNormal ? -Zeta.Value() : Zeta.Value();
            if (!std::isfinite(P.Z)) return Status::FormatError;
        }
        if (bToNormal && Horizontal->TransformInPlace(Buffer) != Status::Ok) return Status::TransformUnavailable;
        for (int32 I = 0; I < Points.Num(); ++I) Points[I] = Buffer[I];
        return Status::Ok;
    }
};
class FOperation final : public ICoordinateOperation
{
public:
    Context Owner;
    Object Op;
    FString Label;
    double Accuracy = -1;
    bool bSpatial = false;
    bool bAngular = false;

    double AccuracyM() const override { return Accuracy; }
    FString Description() const override { return Label; }
    EGeoImportStatus TransformInPlace(TArrayView<FGeoVec3> Points) const override
    {
        TArray<FGeoVec3> Buffer;
        Buffer.Reserve(Points.Num());
        proj_errno_reset(Op.get());
        for (const auto& P : Points)
        {
            if (!std::isfinite(P.X) || !std::isfinite(P.Y) || !std::isfinite(P.Z)
                || (bAngular && std::abs(P.Y) > 90)) return Status::FormatError;
            PJ_COORD Q = proj_trans(Op.get(), PJ_FWD, proj_coord(P.X, P.Y, bSpatial ? P.Z : 0, HUGE_VAL));
            if (proj_errno(Op.get()) || !std::isfinite(Q.xyz.x) || !std::isfinite(Q.xyz.y) || !std::isfinite(Q.xyz.z))
                return Status::TransformUnavailable;
            Buffer.Add(FGeoVec3{Q.xyz.x, Q.xyz.y, bSpatial ? Q.xyz.z : P.Z});
        }
        for (int32 I = 0; I < Points.Num(); ++I) Points[I] = Buffer[I];
        return Status::Ok;
    }
};

OperationResult FRegistry::Create(const FRailwayCrsReference& Src, const FRailwayCrsReference& Dst,
                                  const FCrsOperationPolicy& Policy) const
{
    const auto A = Describe(Src);
    const auto B = Describe(Dst);
    if (A.Status != Status::Ok) return {A.Status, {}, A.Detail};
    if (B.Status != Status::Ok) return {B.Status, {}, B.Detail};
    const bool Spatial = A.Value.AxisToSI.Num() == 3;
    if (A.Value.HorizontalCode.IsEmpty() || B.Value.HorizontalCode.IsEmpty()
        || A.Value.AxisToSI.Num() != B.Value.AxisToSI.Num() || (Policy.bRequireHeight && !Spatial))
        return {Status::VerticalCrsUnknown};
    if (Src.bHasCoordinateEpoch || Dst.bHasCoordinateEpoch)
        return {Status::TransformUnavailable, {}, TEXT("Dynamic operations unsupported")};
    auto Datum = [](const FCrsInfo& Info)
    {
        const auto& Id = Info.GeographicCode;
        if (Id == TEXT("4258") || Id == TEXT("4937") || Id == TEXT("4936")) return 1;
        if (Id == TEXT("4326") || Id == TEXT("4979") || Id == TEXT("4978")) return 2;
        return 0;
    };
    const bool Approximate = Datum(A.Value) * Datum(B.Value) == 2;
    const double Accepted = Policy.AcceptedWgs84Etrs89AccuracyM.Get(-1.);
    if (Approximate && (!std::isfinite(Accepted) || Accepted <= 0))
        return {Status::TransformUnavailable, {}, TEXT("ETRS89/WGS84 approximation requires accepted accuracy")};

    const bool ToNormal = Src.Code == TEXT("4937") && B.Value.VerticalCode == TEXT("7837") && Datum(B.Value) == 1;
    const bool ToEllipsoid = Dst.Code == TEXT("4937") && A.Value.VerticalCode == TEXT("7837") && Datum(A.Value) == 1;
    if (ToNormal || ToEllipsoid)
    {
        auto Grid = MakeUnique<FGcgOperation>();
        Grid->bToNormal = ToNormal;
        if (!Grid->Load(Policy)) return {Status::GridUnavailable, {}, TEXT("GCG2016 missing, invalid or SHA256 mismatch")};
        FRailwayCrsReference Geographic, Projected;
        Geographic.Authority = Projected.Authority = TEXT("EPSG");
        Geographic.Code = TEXT("4258");
        Projected.Code = ToNormal ? B.Value.HorizontalCode : A.Value.HorizontalCode;
        FCrsOperationPolicy HorizontalPolicy;
        HorizontalPolicy.AreaDegrees = Policy.AreaDegrees;
        auto Horizontal = ToNormal ? Create(Geographic, Projected, HorizontalPolicy) : Create(Projected, Geographic, HorizontalPolicy);
        if (!Horizontal.Value) return Horizontal;
        Grid->Horizontal = MoveTemp(Horizontal.Value);
        return {Status::Ok, MoveTemp(Grid)};
    }
    auto Result = MakeUnique<FOperation>();
    Result->Owner = OpenRegistry();
    PJ_CONTEXT* C = Result->Owner.get();
    if (!C) return {Status::TransformUnavailable};
    Object From = Lookup(C, Src), To = Lookup(C, Dst);
    std::unique_ptr<PJ_OPERATION_FACTORY_CONTEXT, FRelease> Factory(proj_create_operation_factory_context(C, nullptr));
    if (!Factory || !From || !To) return {Status::TransformUnavailable};
    proj_operation_factory_context_set_allow_ballpark_transformations(C, Factory.get(), 0);
    proj_operation_factory_context_set_grid_availability_use(C, Factory.get(), PROJ_GRID_AVAILABILITY_IGNORED);
    if (Policy.AreaDegrees.IsSet())
    {
        const auto& R = Policy.AreaDegrees.GetValue();
        if (!R.IsValid() || R.Min.X < -180 || R.Max.X > 180 || R.Min.Y < -90 || R.Max.Y > 90)
            return {Status::FormatError};
        proj_operation_factory_context_set_area_of_interest(C, Factory.get(), R.Min.X, R.Min.Y, R.Max.X, R.Max.Y);
    }
    std::unique_ptr<PJ_OBJ_LIST, FRelease> Ops(proj_create_operations(C, From.get(), To.get(), Factory.get()));
    if (!Ops || !proj_list_get_count(Ops.get()))
    {
        if (A.Value.VerticalCode != B.Value.VerticalCode &&
            (A.Value.VerticalCode == TEXT("7837") || B.Value.VerticalCode == TEXT("7837")))
            return {Status::GridUnavailable, {}, TEXT("DHHN2016 requires a registered height operation (GCG2016 for ETRS89)")};
        return {Status::TransformUnavailable};
    }
    Object Best(proj_list_get(C, Ops.get(), 0));
    if (!Best) return {Status::TransformUnavailable};
    for (int I = 0; I < proj_coordoperation_get_grid_used_count(C, Best.get()); ++I)
    {
        const char* Name = nullptr;
        int Available = 0;
        if (!proj_coordoperation_get_grid_used(C, Best.get(), I, &Name, nullptr, nullptr, nullptr, nullptr, nullptr, &Available)
            || !Available) return {Status::GridUnavailable, {}, Name ? UTF8_TO_TCHAR(Name) : TEXT("Missing grid")};
    }
    Result->Op.reset(proj_normalize_for_visualization(C, Best.get()));
    if (!Result->Op) return {Status::TransformUnavailable};
    Result->Label = UTF8_TO_TCHAR(proj_get_name(Best.get()));
    Result->Accuracy = proj_coordoperation_get_accuracy(C, Best.get());
    if (Approximate)
    {
        Result->Accuracy = FMath::Max(Result->Accuracy, Accepted);
        Result->Label += FString::Printf(TEXT(" (approximate, accepted %.4f m)"), Accepted);
    }
    Result->bSpatial = Spatial;
    Result->bAngular = proj_degree_input(Result->Op.get(), PJ_FWD) != 0;
    return {Status::Ok, MoveTemp(Result)};
}
#else
FGeoImportResult<FCrsInfo> FRegistry::Describe(const FRailwayCrsReference&) const { return {Status::TransformUnavailable}; }
OperationResult FRegistry::Create(const FRailwayCrsReference&, const FRailwayCrsReference&, const FCrsOperationPolicy&) const
{
    return {Status::TransformUnavailable};
}
#endif
}
TUniquePtr<ICrsTransformer> ICrsTransformer::Make() { return MakeUnique<FRegistry>(); }

// Declared in CrsCatalog.h; it is here because it needs the registry handle.
FGeoImportResult<TArray<FCrsListEntry>> ListCrs(ERailwayCrsKind Kind, const FString& Search, int32 MaxResults)
{
#if RAILWAY_WITH_PROJ
    static TArray<FCrsListEntry> All = []
    {
        TArray<FCrsListEntry> Entries;
        Context Owner = OpenRegistry();
        int Count = 0;
        PROJ_CRS_INFO** List = Owner ? proj_get_crs_info_list_from_database(Owner.get(), "EPSG", nullptr, &Count) : nullptr;
        for (int I = 0; List && I < Count; ++I)
        {
            const PROJ_CRS_INFO& Row = *List[I];
            const ERailwayCrsKind RowKind = Row.type == PJ_TYPE_GEOGRAPHIC_2D_CRS ? ERailwayCrsKind::Geographic2D
                : Row.type == PJ_TYPE_PROJECTED_CRS ? ERailwayCrsKind::Projected
                : Row.type == PJ_TYPE_VERTICAL_CRS ? ERailwayCrsKind::Vertical : ERailwayCrsKind::None;
            if (Row.deprecated || RowKind == ERailwayCrsKind::None) continue;
            Entries.Add({UTF8_TO_TCHAR(Row.code), UTF8_TO_TCHAR(Row.name), Row.area_name ? UTF8_TO_TCHAR(Row.area_name) : TEXT(""), RowKind,
                RowKind != ERailwayCrsKind::Vertical || Height(UTF8_TO_TCHAR(Row.code)) != EHeightKind::None});
        }
        if (List) proj_crs_info_list_destroy(List);
        Entries.Sort([](const FCrsListEntry& A, const FCrsListEntry& B) { return FCString::Atoi(*A.Code) < FCString::Atoi(*B.Code); });
        return Entries;
    }();
    if (All.IsEmpty()) return {Status::TransformUnavailable, {}, TEXT("PROJ registry unavailable")};
    TArray<FCrsListEntry> Found;
    const FString Text = Search.TrimStartAndEnd();
    for (const auto& Entry : All)
    {
        if (Found.Num() >= MaxResults) break;
        if (Entry.Kind == Kind && (Text.IsEmpty() || Entry.Code == Text || Entry.Name.Contains(Text) || Entry.Area.Contains(Text))) Found.Add(Entry);
    }
    return {Status::Ok, MoveTemp(Found)};
#else
    return {Status::TransformUnavailable};
#endif
}
}

namespace Railway::Geo
{
FGeoImportResult<double> HeadingFromGridBearing(const FCrsInfo& Projected, const FGeoPoint& Origin,
                                                double GridBearingRad)
{
    const auto& D = Projected.Descriptor;
    if (D.Authority != "EPSG" || D.Kind != "Projected" || !D.Ellipsoid || !std::isfinite(GridBearingRad))
        return {EGeoImportStatus::FormatError};

    const int32 Id = FCString::Atoi(*Projected.HorizontalCode);
    double CentralDeg;
    if ((Id >= 25828 && Id <= 25838) || (Id >= 32601 && Id <= 32660) || (Id >= 32701 && Id <= 32760))
        CentralDeg = 6. * (Id % 100) - 183.;
    else if (Id >= 31466 && Id <= 31469)
        CentralDeg = 3. * (Id - 31464);
    else
        return {EGeoImportStatus::TransformUnavailable};

    // Constant scale and false offsets do not change convergence.
    const auto Projection = FTransverseMercator::Create(*D.Ellipsoid, 0., FMath::DegreesToRadians(CentralDeg), 1., 0., 0.);
    if (!Projection.IsOk()) return {EGeoImportStatus::TransformUnavailable};
    const auto Factors = Projection.Value().Factors(Origin.LatRad, Origin.LonRad);
    if (!Factors.IsOk()) return {EGeoImportStatus::TransformUnavailable};
    return {EGeoImportStatus::Ok, GridBearingRad + Factors.Value().ConvergenceRad};
}
}
