#include "GeoVectorImport.h"
#include "CrsTransformer.h"
#include "ImportCore/VectorReaders.h"
#include "ImportCore/VectorGeometry.h"
#include "GeoUnreal/RailwayGeoSubsystem.h"
#include "RailwayDefinitions.h"
#include "HAL/FileManager.h"
#include "Misc/Compression.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

namespace Railway::Geo
{
namespace
{
using ESev = FGeoImportIssue::ESeverity;

struct FDiagnostics
{
    TArray<FRailwayGeoDiagnostic> Items;
    EGeoImportStatus Status = EGeoImportStatus::Ok;

    void Add(ERailwayGeoDiagnosticSeverity Severity, const FString& Rule, const FString& Message, EGeoImportStatus Code = EGeoImportStatus::Ok,
             const FString& Location = FString())
    {
        if (Severity == ERailwayGeoDiagnosticSeverity::Error && Status == EGeoImportStatus::Ok)
            Status = Code == EGeoImportStatus::Ok ? EGeoImportStatus::FormatError : Code;
        Items.Add({Severity, Rule, Message, Location});
    }
    void Error(const FString& Rule, const FString& Message, EGeoImportStatus Code) { Add(ERailwayGeoDiagnosticSeverity::Error, Rule, Message, Code); }
    void Warning(const FString& Rule, const FString& Message) { Add(ERailwayGeoDiagnosticSeverity::Warning, Rule, Message); }
    void Info(const FString& Rule, const FString& Message) { Add(ERailwayGeoDiagnosticSeverity::Info, Rule, Message); }
    void Merge(const FGeoImportReport& Report)
    {
        for (const auto& I : Report.Issues)
            Add(static_cast<ERailwayGeoDiagnosticSeverity>(I.Severity), UTF8_TO_TCHAR(I.Rule.c_str()), UTF8_TO_TCHAR(I.Message.c_str()), I.Code,
                UTF8_TO_TCHAR(I.Location.c_str()));
    }
};

ERailwayVectorFormat ToUe(EVectorFormat F)
{
    switch (F)
    {
        case EVectorFormat::Kml: return ERailwayVectorFormat::Kml;
        case EVectorFormat::Kmz: return ERailwayVectorFormat::Kmz;
        case EVectorFormat::GeoJson: return ERailwayVectorFormat::GeoJson;
        case EVectorFormat::Gpx: return ERailwayVectorFormat::Gpx;
        case EVectorFormat::Csv: return ERailwayVectorFormat::Csv;
        default: return ERailwayVectorFormat::Auto;
    }
}

EVectorFormat ToCore(ERailwayVectorFormat F)
{
    switch (F)
    {
        case ERailwayVectorFormat::Kml: return EVectorFormat::Kml;
        case ERailwayVectorFormat::Kmz: return EVectorFormat::Kmz;
        case ERailwayVectorFormat::GeoJson: return EVectorFormat::GeoJson;
        case ERailwayVectorFormat::Gpx: return EVectorFormat::Gpx;
        case ERailwayVectorFormat::Csv: return EVectorFormat::Csv;
        default: return EVectorFormat::Unknown;
    }
}

bool InflateWithZlib(const unsigned char* In, std::size_t InSize, unsigned char* Out, std::size_t OutSize)
{
    // Negative window bits select raw DEFLATE (zlib inflateInit2); the output size is exact.
    return FCompression::UncompressMemory(NAME_Zlib, Out, static_cast<int64>(OutSize), In, static_cast<int64>(InSize),
                                          COMPRESS_NoFlags, static_cast<uintptr_t>(static_cast<intptr_t>(-15)));
}

FRailwayCrsReference Epsg(const FString& Code, ERailwayCrsKind Kind, ERailwayHeightKind Height = ERailwayHeightKind::None)
{
    FRailwayCrsReference R;
    R.Authority = TEXT("EPSG");
    R.Code = Code;
    R.Kind = Kind;
    R.HeightKind = Height;
    R.Resolution = ERailwayCrsResolution::Resolved;
    return R;
}

bool IsSet(const FRailwayCrsReference& R) { return R.Kind != ERailwayCrsKind::None || !R.Code.IsEmpty() || !R.Authority.IsEmpty(); }
bool SameCrs(const FRailwayCrsReference& A, const FRailwayCrsReference& B)
{
    return A.Authority.Equals(B.Authority, ESearchCase::IgnoreCase) && A.Code == B.Code && !A.Code.IsEmpty();
}
bool Confirmed(const FRailwayCrsReference& R)
{
    return R.Resolution == ERailwayCrsResolution::AssignedByUser || R.Resolution == ERailwayCrsResolution::Resolved;
}

struct FLoadedFile
{
    TArray<uint8> Bytes;
    FString Sha256;
    int64 Size = 0;
};

bool LoadFile(const FString& Path, const FGeoVectorReadLimits& Limits, FLoadedFile& Out, FDiagnostics& D)
{
    const int64 Size = IFileManager::Get().FileSize(*Path);
    if (Size < 0)
    {
        D.Error(TEXT("VEC-IO"), FString::Printf(TEXT("Cannot read %s."), *FPaths::GetCleanFilename(Path)), EGeoImportStatus::IoError);
        return false;
    }
    if (static_cast<uint64>(Size) > Limits.MaxFileBytes)
    {
        D.Error(TEXT("VEC-LIMIT"), FString::Printf(TEXT("File exceeds the %llu byte limit."), Limits.MaxFileBytes), EGeoImportStatus::LimitExceeded);
        return false;
    }
    if (!FFileHelper::LoadFileToArray(Out.Bytes, *Path) || Out.Bytes.Num() != Size)
    {
        D.Error(TEXT("VEC-IO"), FString::Printf(TEXT("Cannot read %s."), *FPaths::GetCleanFilename(Path)), EGeoImportStatus::IoError);
        return false;
    }
    Out.Size = Size;
    Out.Sha256 = Sha256OfBytes(Out.Bytes);
    return true;
}

FGeoVectorReadOptions MakeOptions(const FRailwayVectorSettings& S, bool bGeographicCsv, FDiagnostics& D)
{
    FGeoVectorReadOptions O;
    O.bSkipInvalidFeatures = S.bSkipInvalidFeatures;
    O.PathFilter = TCHAR_TO_UTF8(*S.PathFilter);
    O.bGeoJsonLegacyCrsConfirmed = S.bConfirmLegacyGeoJsonCrs;
    auto Single = [&](const FString& Text, const TCHAR* Name, char Default)
    {
        if (Text.IsEmpty()) return Default;
        if (Text == TEXT("\\t") || Text == TEXT("tab")) return '\t';
        if (Text.Len() != 1 || Text[0] > 127)
        {
            D.Error(TEXT("CSV-OPTIONS"), FString::Printf(TEXT("%s must be one ASCII character."), Name), EGeoImportStatus::FormatError);
            return Default;
        }
        return static_cast<char>(Text[0]);
    };
    O.Csv.Delimiter = Single(S.CsvDelimiter, TEXT("CSV delimiter"), ',');
    O.Csv.DecimalSeparator = Single(S.CsvDecimalSeparator, TEXT("CSV decimal separator"), '.');
    O.Csv.bHasHeader = S.bCsvHasHeader;
    O.Csv.XColumn = TCHAR_TO_UTF8(*S.CsvXColumn);
    O.Csv.YColumn = TCHAR_TO_UTF8(*S.CsvYColumn);
    O.Csv.ZColumn = TCHAR_TO_UTF8(*S.CsvZColumn);
    O.Csv.IdColumn = TCHAR_TO_UTF8(*S.CsvIdColumn);
    O.Csv.NameColumn = TCHAR_TO_UTF8(*S.CsvNameColumn);
    O.Csv.bLinesById = S.bCsvLinesById;
    O.Csv.bHasHeight = !S.CsvZColumn.IsEmpty();
    O.Csv.bGeographic = bGeographicCsv;
    return O;
}

// Validates a user-assigned horizontal CRS against the registry; returns whether it is geographic.
bool DescribeHorizontal(const ICrsTransformer& Registry, const FRailwayCrsReference& Crs, bool& bGeographic, FDiagnostics& D)
{
    if (!Confirmed(Crs))
    {
        D.Error(TEXT("CRS-UNCONFIRMED"), TEXT("The assigned horizontal CRS must be AssignedByUser or Resolved."), EGeoImportStatus::CrsUnknown);
        return false;
    }
    const auto Info = Registry.Describe(Crs);
    if (Info.Status != EGeoImportStatus::Ok)
    {
        D.Error(TEXT("CRS-UNKNOWN"), FString::Printf(TEXT("%s:%s is not in the CRS registry. %s"), *Crs.Authority, *Crs.Code, *Info.Detail), Info.Status);
        return false;
    }
    const FString Kind = UTF8_TO_TCHAR(Info.Value.Descriptor.Kind.c_str());
    if (Kind != TEXT("Geographic2D") && Kind != TEXT("Projected"))
    {
        D.Error(TEXT("CRS-KIND"), FString::Printf(TEXT("%s:%s is %s; assign a 2D geographic or projected CRS and a separate vertical CRS."),
            *Crs.Authority, *Crs.Code, *Kind), EGeoImportStatus::CrsUnknown);
        return false;
    }
    const ERailwayCrsKind Expected = Kind == TEXT("Projected") ? ERailwayCrsKind::Projected : ERailwayCrsKind::Geographic2D;
    if (Crs.Kind != Expected)
    {
        D.Error(TEXT("CRS-KIND"), FString::Printf(TEXT("%s:%s is %s in the registry but was assigned as another kind."), *Crs.Authority, *Crs.Code, *Kind),
            EGeoImportStatus::CrsUnknown);
        return false;
    }
    bGeographic = Expected == ERailwayCrsKind::Geographic2D;
    return true;
}

struct FRead
{
    FGeoVectorDataset Data;
    FRailwayCrsReference Horizontal; // effective source horizontal CRS (2D)
    bool bOk = false;
};

FRead ReadAndResolve(const FLoadedFile& File, const FString& Path, const FRailwayVectorSettings& S, const ICrsTransformer& Registry,
                     ERailwayVectorFormat& OutFormat, FDiagnostics& D)
{
    FRead R;
    const std::string_view Bytes(reinterpret_cast<const char*>(File.Bytes.GetData()), File.Bytes.Num());
    const EVectorFormat Detected = DetectVectorFormat(Bytes.substr(0, 4096), TCHAR_TO_UTF8(*FPaths::GetExtension(Path, true)));
    EVectorFormat Format = Detected;
    if (S.Format != ERailwayVectorFormat::Auto)
    {
        Format = ToCore(S.Format);
        if (Detected != EVectorFormat::Unknown && Detected != Format && !(Format == EVectorFormat::Csv && Detected == EVectorFormat::Csv))
        {
            D.Error(TEXT("VEC-FORMAT-MISMATCH"), FString::Printf(TEXT("Content is %s, but %s was selected."),
                UTF8_TO_TCHAR(VectorFormatName(Detected)), UTF8_TO_TCHAR(VectorFormatName(Format))), EGeoImportStatus::FormatError);
            return R;
        }
    }
    OutFormat = ToUe(Format);
    bool bGeographicCsv = false;
    if (Format == EVectorFormat::Csv)
    {
        if (!IsSet(S.HorizontalCrs))
        {
            D.Error(TEXT("CRS-REQUIRED"), TEXT("CSV files state no CRS. Assign the horizontal CRS explicitly."), EGeoImportStatus::CrsUnknown);
            return R;
        }
        if (!DescribeHorizontal(Registry, S.HorizontalCrs, bGeographicCsv, D)) return R;
    }
    const FGeoVectorReadOptions Options = MakeOptions(S, bGeographicCsv, D);
    if (D.Status != EGeoImportStatus::Ok) return R;
    R.Data = ReadVector(Format, Bytes, Options, InflateWithZlib);
    D.Merge(R.Data.Report);
    if (R.Data.HasErrors()) return R;

    const auto& Crs = R.Data.Crs;
    if (Crs.bFixedByFormat)
    {
        R.Horizontal = Epsg(TEXT("4326"), ERailwayCrsKind::Geographic2D);
        if (IsSet(S.HorizontalCrs) && !SameCrs(S.HorizontalCrs, R.Horizontal))
        {
            D.Error(TEXT("CRS-OVERRIDE-CONFLICT"), FString::Printf(TEXT("%s defines WGS 84 longitude/latitude; a different CRS (%s:%s) cannot be assigned."),
                UTF8_TO_TCHAR(VectorFormatName(Format)), *S.HorizontalCrs.Authority, *S.HorizontalCrs.Code), EGeoImportStatus::CrsUnknown);
            return R;
        }
        D.Info(TEXT("CRS-STATED"), UTF8_TO_TCHAR(Crs.Evidence.c_str()));
    }
    else if (Format == EVectorFormat::Csv)
    {
        R.Horizontal = S.HorizontalCrs;
        D.Info(TEXT("CRS-ASSIGNED"), FString::Printf(TEXT("Horizontal CRS %s:%s assigned explicitly."), *S.HorizontalCrs.Authority, *S.HorizontalCrs.Code));
    }
    else
    {
        // Confirmed legacy GeoJSON 'crs': the file's code must be described and must match any assignment.
        FRailwayCrsReference Stated = Epsg(UTF8_TO_TCHAR(Crs.Code.c_str()), ERailwayCrsKind::None);
        const auto Info = Registry.Describe(Stated);
        if (Info.Status != EGeoImportStatus::Ok)
        {
            D.Error(TEXT("CRS-UNKNOWN"), FString::Printf(TEXT("Legacy GeoJSON CRS EPSG:%s is not in the registry."), *Stated.Code), Info.Status);
            return R;
        }
        const FString Kind = UTF8_TO_TCHAR(Info.Value.Descriptor.Kind.c_str());
        Stated.Kind = Kind == TEXT("Projected") ? ERailwayCrsKind::Projected : Kind == TEXT("Geographic2D") ? ERailwayCrsKind::Geographic2D : ERailwayCrsKind::None;
        Stated.Resolution = ERailwayCrsResolution::AssignedByUser;
        if (Stated.Kind == ERailwayCrsKind::None || (IsSet(S.HorizontalCrs) && !SameCrs(S.HorizontalCrs, Stated)))
        {
            D.Error(TEXT("CRS-OVERRIDE-CONFLICT"), TEXT("The legacy GeoJSON CRS is not 2D or differs from the assigned CRS."), EGeoImportStatus::CrsUnknown);
            return R;
        }
        R.Horizontal = Stated;
    }
    R.bOk = true;
    return R;
}

// Height plan for one EVectorHeightMode.
struct FHeightPlan
{
    bool bUse = false;
    bool bDirect = false;      // source vertical CRS equals the route vertical CRS
    bool bEllipsoidal = false; // operation consumes source lon/lat/h before the horizontal step
    TSharedPtr<ICoordinateOperation> Operation;
    FRailwayCrsReference SourceVertical;
    FString Description;
};

FString Route2DCode(const URailwayGeoDefinition& Geo)
{
    const FString& C = Geo.GeographicCrs.Code;
    return C == TEXT("4937") || C == TEXT("4258") ? TEXT("4258") : TEXT("4326");
}

FHeightPlan PlanHeights(EVectorHeightMode Mode, const FRailwayVectorSettings& S, const URailwayGeoDefinition& Geo, const ICrsTransformer& Registry,
                        const FString& GridPath, FDiagnostics& D)
{
    FHeightPlan P;
    const FRailwayCrsReference& Route = Geo.VerticalCrs;
    switch (Mode)
    {
        case EVectorHeightMode::None:
        case EVectorHeightMode::Ignored:
            return P;
        case EVectorHeightMode::Egm96:
            P.SourceVertical = Epsg(TEXT("5773"), ERailwayCrsKind::Vertical, ERailwayHeightKind::Orthometric);
            break;
        case EVectorHeightMode::LocalUnspecified:
            if (!IsSet(S.VerticalCrs))
            {
                D.Warning(TEXT("VEC-HEIGHT-UNASSIGNED"), TEXT("Heights without a stated vertical datum (GPX <ele> or legacy GeoJSON) are kept in the source "
                    "but not used. Assign a vertical CRS to use them."));
                return P;
            }
            P.SourceVertical = S.VerticalCrs;
            break;
        case EVectorHeightMode::AssignedVerticalCrs:
            if (!IsSet(S.VerticalCrs))
            {
                D.Error(TEXT("VEC-VERTICAL-REQUIRED"), TEXT("A CSV height column requires an explicitly assigned vertical CRS."), EGeoImportStatus::VerticalCrsUnknown);
                return P;
            }
            P.SourceVertical = S.VerticalCrs;
            break;
        case EVectorHeightMode::EllipsoidalWgs84:
        {
            // RFC 7946 heights are ellipsoidal on WGS 84; route heights are physical. Needs a geoid model.
            const bool bEtrs = Route2DCode(Geo) == TEXT("4258");
            FCrsOperationPolicy Policy;
            Policy.bRequireHeight = true;
            Policy.Gcg2016Path = GridPath;
            Policy.Gcg2016Sha256 = S.GeoidGridSha256;
            auto Op = Registry.Create(Epsg(bEtrs ? TEXT("4937") : TEXT("4979"), ERailwayCrsKind::Geographic3D),
                Epsg(Route2DCode(Geo) + TEXT("+") + Route.Code, ERailwayCrsKind::None), Policy);
            if (!Op.Value)
            {
                D.Warning(TEXT("VEC-HEIGHT-NOT-TRANSFORMED"), FString::Printf(TEXT("Ellipsoidal GeoJSON heights cannot be converted to %s:%s (%s). %s "
                    "They are kept in the source but not used."), *Route.Authority, *Route.Code,
                    Op.Status == EGeoImportStatus::GridUnavailable ? TEXT("geoid grid unavailable") : TEXT("no registered operation"), *Op.Detail));
                return P;
            }
            P.bUse = P.bEllipsoidal = true;
            P.Operation = MakeShareable(Op.Value.Release());
            P.Description = P.Operation->Description();
            return P;
        }
    }
    if (P.SourceVertical.Kind != ERailwayCrsKind::Vertical || !Confirmed(P.SourceVertical))
    {
        D.Error(TEXT("VEC-VERTICAL-INVALID"), TEXT("The assigned vertical CRS must have Kind Vertical and be AssignedByUser or Resolved."),
            EGeoImportStatus::VerticalCrsUnknown);
        return P;
    }
    if (SameCrs(P.SourceVertical, Route))
    {
        P.bUse = P.bDirect = true;
        P.Description = FString::Printf(TEXT("heights already in %s:%s"), *Route.Authority, *Route.Code);
        return P;
    }
    FCrsOperationPolicy Policy;
    Policy.bRequireHeight = true;
    auto Op = Registry.Create(Epsg(Route2DCode(Geo) + TEXT("+") + P.SourceVertical.Code, ERailwayCrsKind::None),
        Epsg(Route2DCode(Geo) + TEXT("+") + Route.Code, ERailwayCrsKind::None), Policy);
    if (!Op.Value)
    {
        D.Warning(TEXT("VEC-HEIGHT-NOT-TRANSFORMED"), FString::Printf(TEXT("No registered transformation from %s:%s to the route vertical CRS %s:%s "
            "(status %d). %s Heights are kept in the source but not used."), *P.SourceVertical.Authority, *P.SourceVertical.Code,
            *Route.Authority, *Route.Code, static_cast<int32>(Op.Status), *Op.Detail));
        return P;
    }
    P.bUse = true;
    P.Operation = MakeShareable(Op.Value.Release());
    P.Description = P.Operation->Description();
    return P;
}

struct FSourceVertex
{
    FVector Source;
    bool bHeight;
};

class FPipeline
{
public:
    const FRailwayGeoFrame* Frame = nullptr;
    const ICoordinateOperation* Horizontal = nullptr; // null = identity to the route geographic CRS
    double OriginHeight = 0;

    // Transforms vertices to route metres. bHeights: Plan applies and every vertex has a height.
    bool Run(const TArray<FSourceVertex>& In, const FHeightPlan* Plan, bool bHeights, TArray<FVector>& Out, EGeoImportStatus& Status) const
    {
        TArray<FGeoVec3> P;
        P.Reserve(In.Num());
        for (const auto& V : In) P.Add({V.Source.X, V.Source.Y, V.bHeight ? V.Source.Z : 0.0});
        TArray<double> Heights;
        if (bHeights && Plan->bEllipsoidal)
        {
            TArray<FGeoVec3> Copy = P;
            Status = Plan->Operation->TransformInPlace(Copy);
            if (Status != EGeoImportStatus::Ok) return false;
            for (const auto& C : Copy) Heights.Add(C.Z);
        }
        if (Horizontal)
        {
            Status = Horizontal->TransformInPlace(P);
            if (Status != EGeoImportStatus::Ok) return false;
        }
        if (bHeights && !Plan->bEllipsoidal)
        {
            if (Plan->bDirect) for (const auto& C : P) Heights.Add(C.Z);
            else
            {
                TArray<FGeoVec3> Copy = P;
                Status = Plan->Operation->TransformInPlace(Copy);
                if (Status != EGeoImportStatus::Ok) return false;
                for (const auto& C : Copy) Heights.Add(C.Z);
            }
        }
        Out.Reset(P.Num());
        for (int32 I = 0; I < P.Num(); ++I)
        {
            const double H = bHeights ? Heights[I] : OriginHeight;
            const auto R = Frame->Frame.FromGeographic({FMath::DegreesToRadians(P[I].Y), FMath::DegreesToRadians(P[I].X), H});
            if (!R.IsOk() || !std::isfinite(R.Value().X) || !std::isfinite(R.Value().Y) || !std::isfinite(R.Value().Z))
            {
                Status = EGeoImportStatus::TransformUnavailable;
                return false;
            }
            Out.Add(FVector(R.Value().X, R.Value().Y, bHeights ? R.Value().Z : 0.0));
        }
        Status = EGeoImportStatus::Ok;
        return true;
    }
};

void AddBounds(FBox& Box, const TArray<FVector>& Points)
{
    for (const FVector& P : Points) Box += P;
}
}

FString Sha256OfBytes(TConstArrayView<uint8> Bytes)
{
    return UTF8_TO_TCHAR(Sha256Hex(std::string_view(reinterpret_cast<const char*>(Bytes.GetData()), Bytes.Num())).c_str());
}

FString HashVectorSettings(const FRailwayVectorSettings& Settings)
{
    FString Text;
    FRailwayVectorSettings::StaticStruct()->ExportText(Text, &Settings, nullptr, nullptr, PPF_None, nullptr);
    Text += FString::Printf(TEXT("|importer=%d"), VectorImporterVersion);
    const FTCHARToUTF8 Utf8(*Text);
    return UTF8_TO_TCHAR(Sha256Hex(std::string_view(Utf8.Get(), Utf8.Length())).c_str());
}

FVectorFileProbe ProbeVectorFile(const FString& Path, const FRailwayVectorSettings& Settings)
{
    FVectorFileProbe Out;
    FDiagnostics D;
    FLoadedFile File;
    const auto Registry = ICrsTransformer::Make();
    if (LoadFile(Path, FGeoVectorReadLimits{}, File, D))
    {
        Out.Sha256 = File.Sha256;
        Out.SizeBytes = File.Size;
        FRead Read = ReadAndResolve(File, Path, Settings, *Registry, Out.Format, D);
        const auto& Crs = Read.Data.Crs;
        if (!Crs.Code.empty()) Out.StatedHorizontalCrs = Epsg(UTF8_TO_TCHAR(Crs.Code.c_str()), Crs.bGeographic ? ERailwayCrsKind::Geographic2D : ERailwayCrsKind::None);
        Out.CrsEvidence = UTF8_TO_TCHAR(Crs.Evidence.c_str());
        if (Read.bOk) Out.EffectiveHorizontalCrs = Read.Horizontal;
        for (const auto& F : Read.Data.Features)
        {
            ++Out.FeatureCount;
            Out.KindCounts.FindOrAdd(static_cast<ERailwayVectorGeometryKind>(F.Kind))++;
            Out.FeaturesWithHeights += F.HeightMode != EVectorHeightMode::None && F.HeightMode != EVectorHeightMode::Ignored;
            if (F.HeightMode == EVectorHeightMode::Egm96) Out.EffectiveVerticalCrs = Epsg(TEXT("5773"), ERailwayCrsKind::Vertical, ERailwayHeightKind::Orthometric);
            if ((F.HeightMode == EVectorHeightMode::LocalUnspecified || F.HeightMode == EVectorHeightMode::AssignedVerticalCrs) && IsSet(Settings.VerticalCrs))
                Out.EffectiveVerticalCrs = Settings.VerticalCrs;
        }
        if (Read.Data.SourceBounds.bValid)
            Out.SourceBounds = FBox2D(FVector2D(Read.Data.SourceBounds.MinX, Read.Data.SourceBounds.MinY), FVector2D(Read.Data.SourceBounds.MaxX, Read.Data.SourceBounds.MaxY));
    }
    Out.Status = D.Status;
    Out.Diagnostics = MoveTemp(D.Items);
    return Out;
}

FVectorImportOutput ImportVectorFile(const FString& Path, const FRailwayVectorSettings& Settings, const URailwayGeoDefinition& Geo,
                                     const FString& GridPath)
{
    FVectorImportOutput Out;
    FDiagnostics D;
    auto Finish = [&]() -> FVectorImportOutput&
    {
        Out.Status = D.Status;
        Out.Diagnostics = D.Items;
        if (Out.Status != EGeoImportStatus::Ok) Out.Data = {};
        else Out.Data.Diagnostics = D.Items;
        return Out;
    };
    Out.SettingsHash = HashVectorSettings(Settings);
    FText FrameError;
    const TSharedPtr<const FRailwayGeoFrame> Frame = URailwayGeoSubsystem::MakeGeoFrame(Geo, FrameError);
    if (!Frame)
    {
        D.Error(TEXT("VEC-ROUTE-NOT-GEOGRAPHIC"), FrameError.IsEmpty() ? FString(TEXT("The GeoDefinition has no supported geographic reference "
            "(EPSG 4258/4937/4326/4979).")) : FrameError.ToString(), EGeoImportStatus::TransformUnavailable);
        return Finish();
    }
    TArray<FText> GeoErrors;
    if (!Geo.Validate(GeoErrors))
    {
        D.Error(TEXT("VEC-ROUTE-INVALID"), FText::Join(FText::FromString(TEXT(" ")), GeoErrors).ToString(), EGeoImportStatus::TransformUnavailable);
        return Finish();
    }
    FLoadedFile File;
    if (!LoadFile(Path, FGeoVectorReadLimits{}, File, D)) return Finish();
    Out.Sha256 = File.Sha256;
    Out.SizeBytes = File.Size;
    const auto Registry = ICrsTransformer::Make();
    FRead Read = ReadAndResolve(File, Path, Settings, *Registry, Out.Data.Format, D);
    if (!Read.bOk || D.Status != EGeoImportStatus::Ok) return Finish();

    // Horizontal operation into the route geographic CRS (005.3 registry; never a parallel implementation).
    const FRailwayCrsReference Route2D = Epsg(Route2DCode(Geo), ERailwayCrsKind::Geographic2D);
    TUniquePtr<ICoordinateOperation> Horizontal;
    bool bApproximate = Read.Data.Crs.bFixedByFormat;
    if (SameCrs(Read.Horizontal, Route2D))
    {
        Out.Data.HorizontalTransform = FString::Printf(TEXT("identity (EPSG:%s)"), *Route2D.Code);
        Out.Data.HorizontalAccuracyMeters = 0;
    }
    else
    {
        FCrsOperationPolicy Policy;
        if (Settings.bAcceptWgs84Etrs89Approximation) Policy.AcceptedWgs84Etrs89AccuracyM = Settings.ApproximationAccuracyMeters;
        auto Op = Registry->Create(Read.Horizontal, Route2D, Policy);
        if (!Op.Value)
        {
            const bool bDatum = Op.Detail.Contains(TEXT("approximation"));
            D.Error(TEXT("VEC-TRANSFORM"), FString::Printf(TEXT("No operation %s:%s -> EPSG:%s (status %d). %s%s"), *Read.Horizontal.Authority,
                *Read.Horizontal.Code, *Route2D.Code, static_cast<int32>(Op.Status), *Op.Detail,
                bDatum ? TEXT(" Enable 'Accept WGS84/ETRS89 approximation' to use the EPSG:1149 null transformation.") : TEXT("")), Op.Status);
            return Finish();
        }
        Horizontal = MoveTemp(Op.Value);
        Out.Data.HorizontalTransform = Horizontal->Description();
        Out.Data.HorizontalAccuracyMeters = Horizontal->AccuracyM();
        bApproximate |= Out.Data.HorizontalTransform.Contains(TEXT("approximate"));
    }
    Out.Data.bApproximate = bApproximate;
    D.Info(TEXT("VEC-TRANSFORM"), FString::Printf(TEXT("Horizontal: %s, accuracy %s."), *Out.Data.HorizontalTransform,
        Out.Data.HorizontalAccuracyMeters < 0 ? TEXT("unknown") : *FString::Printf(TEXT("%.3f m"), Out.Data.HorizontalAccuracyMeters)));
    if (Read.Data.Crs.bFixedByFormat)
        D.Info(TEXT("VEC-APPROXIMATE"), TEXT("KML/KMZ/GeoJSON/GPX lines are approximate reference data, never track geometry (GEO-D11)."));

    TMap<uint8, FHeightPlan> Plans;
    FString GridFile = GridPath;
    FPipeline Pipe;
    Pipe.Frame = Frame.Get();
    Pipe.Horizontal = Horizontal.Get();
    Pipe.OriginHeight = Geo.ElevationMeters;
    TSet<FString> VerticalDescriptions;
    FRailwayCrsReference UsedVertical;
    bool bEllipsoidalSource = false;

    const FGeoVectorReadLimits Limits;
    uint64 TotalVertices = 0;
    for (const auto& F : Read.Data.Features)
    {
        FRailwayVectorFeature& U = Out.Data.Features.AddDefaulted_GetRef();
        U.FeatureId = UTF8_TO_TCHAR(F.Id.c_str());
        U.SourceId = UTF8_TO_TCHAR(F.SourceId.c_str());
        U.Name = UTF8_TO_TCHAR(F.Name.c_str());
        U.Description = UTF8_TO_TCHAR(F.Description.c_str());
        U.Path = UTF8_TO_TCHAR(F.Path.c_str());
        U.Kind = static_cast<ERailwayVectorGeometryKind>(F.Kind);
        U.HeightMode = static_cast<ERailwayVectorHeightMode>(F.HeightMode);
        U.SourceLocation = UTF8_TO_TCHAR(F.Location.c_str());
        for (const auto& A : F.Attributes) U.Attributes.Add({UTF8_TO_TCHAR(A.first.c_str()), UTF8_TO_TCHAR(A.second.c_str())});
        FHeightPlan* Plan = Plans.Find(static_cast<uint8>(F.HeightMode));
        if (!Plan)
        {
            Plan = &Plans.Add(static_cast<uint8>(F.HeightMode), PlanHeights(F.HeightMode, Settings, Geo, *Registry, GridFile, D));
            if (D.Status != EGeoImportStatus::Ok) return Finish();
            if (Plan->bUse)
            {
                VerticalDescriptions.Add(Plan->Description);
                if (!Plan->bEllipsoidal) UsedVertical = Plan->SourceVertical;
            }
        }
        bEllipsoidalSource |= F.HeightMode == EVectorHeightMode::EllipsoidalWgs84 && Plan->bUse;
        for (const auto& Part : F.Parts)
        {
            FRailwayVectorPart& UP = U.Parts.AddDefaulted_GetRef();
            UP.Type = static_cast<ERailwayVectorPartType>(Part.Type);
            bool bAllHeights = Plan->bUse;
            bool bAnyHeight = false;
            for (const auto& Ring : Part.Rings)
                for (const auto& C : Ring.Coords)
                {
                    bAllHeights &= C.Z.has_value();
                    bAnyHeight |= C.Z.has_value();
                }
            if (Plan->bUse && bAnyHeight && !bAllHeights)
                D.Warning(TEXT("VEC-HEIGHT-PARTIAL"), FString::Printf(TEXT("Part of '%s' mixes vertices with and without height; its heights are not used."), *U.FeatureId));
            UP.bHasRouteHeight = bAllHeights;
            for (const auto& Ring : Part.Rings)
            {
                FRailwayVectorRing& UR = UP.Rings.AddDefaulted_GetRef();
                TArray<FSourceVertex> Source;
                for (const auto& C : Ring.Coords) Source.Add({FVector(C.X, C.Y, C.Z.value_or(0.0)), C.Z.has_value()});
                TArray<FVector> Route;
                EGeoImportStatus Status;
                if (!Pipe.Run(Source, Plan, bAllHeights, Route, Status))
                {
                    D.Error(TEXT("VEC-TRANSFORM-POINT"), FString::Printf(TEXT("Feature '%s' could not be transformed (status %d); it may lie outside the "
                        "CRS area or the route frame domain."), *U.FeatureId, static_cast<int32>(Status)), Status);
                    return Finish();
                }
                TArray<FString> Times;
                for (const auto& T : Ring.Times) Times.Add(UTF8_TO_TCHAR(T.c_str()));
                // Densify long segments of lines and rings in the source CRS (GEO_DATA_IMPORT §4).
                if (Part.Type != EVectorPartType::Point && Settings.DensifyStepMeters > 0)
                {
                    TArray<FSourceVertex> Inserted;
                    TArray<int32> Counts;
                    for (int32 I = 1; I < Source.Num(); ++I)
                    {
                        const int32 N = static_cast<int32>(SubdivisionCount(FVector2D::Distance(FVector2D(Route[I - 1]), FVector2D(Route[I])),
                            Settings.DensifyStepMeters));
                        Counts.Add(N);
                        TotalVertices += N;
                        if (TotalVertices > Limits.MaxCoordinates)
                        {
                            D.Error(TEXT("VEC-LIMIT"), FString::Printf(TEXT("Densification of '%s' exceeds the limit of %llu vertices; increase the densify step."),
                                *U.FeatureId, Limits.MaxCoordinates), EGeoImportStatus::LimitExceeded);
                            return Finish();
                        }
                        for (int32 K = 1; K < N; ++K)
                        {
                            const double T = double(K) / N;
                            const bool bH = Source[I - 1].bHeight && Source[I].bHeight;
                            FVector P = FMath::Lerp(Source[I - 1].Source, Source[I].Source, T);
                            if (!bH) P.Z = 0;
                            Inserted.Add({P, bH});
                        }
                    }
                    if (!Inserted.IsEmpty())
                    {
                        TArray<FVector> InsertedRoute;
                        if (!Pipe.Run(Inserted, Plan, bAllHeights, InsertedRoute, Status))
                        {
                            D.Error(TEXT("VEC-TRANSFORM-POINT"), FString::Printf(TEXT("Densified vertices of '%s' could not be transformed."), *U.FeatureId), Status);
                            return Finish();
                        }
                        TArray<FSourceVertex> AllSource;
                        TArray<FVector> AllRoute;
                        TArray<FString> AllTimes;
                        TArray<uint8> Flags;
                        int32 Next = 0;
                        for (int32 I = 0; I < Source.Num(); ++I)
                        {
                            if (I > 0)
                                for (int32 K = 1; K < Counts[I - 1]; ++K, ++Next)
                                {
                                    AllSource.Add(Inserted[Next]);
                                    AllRoute.Add(InsertedRoute[Next]);
                                    Flags.Add(FRailwayVectorRing::DensifiedFlag | (Inserted[Next].bHeight ? FRailwayVectorRing::HasSourceHeightFlag : 0));
                                    if (!Times.IsEmpty()) AllTimes.Add(FString());
                                }
                            AllSource.Add(Source[I]);
                            AllRoute.Add(Route[I]);
                            Flags.Add(Source[I].bHeight ? FRailwayVectorRing::HasSourceHeightFlag : 0);
                            if (!Times.IsEmpty()) AllTimes.Add(Times[I]);
                        }
                        Source = MoveTemp(AllSource);
                        Route = MoveTemp(AllRoute);
                        Times = MoveTemp(AllTimes);
                        UR.VertexFlags = MoveTemp(Flags);
                    }
                }
                if (UR.VertexFlags.IsEmpty())
                    for (const auto& V : Source) UR.VertexFlags.Add(V.bHeight ? FRailwayVectorRing::HasSourceHeightFlag : 0);
                for (const auto& V : Source) UR.SourceCoordinates.Add(V.Source);
                UR.RouteMeters = MoveTemp(Route);
                UR.Times = MoveTemp(Times);
                AddBounds(U.RouteBoundsMeters, UR.RouteMeters);
            }
        }
        Out.Data.RouteBoundsMeters += U.RouteBoundsMeters;
    }
    for (const auto& M : Read.Data.Metadata) Out.Data.Metadata.Add({UTF8_TO_TCHAR(M.first.c_str()), UTF8_TO_TCHAR(M.second.c_str())});
    for (const auto& E : Read.Data.EmbeddedResources) Out.Data.EmbeddedResources.Add(UTF8_TO_TCHAR(E.c_str()));
    Out.Data.VerticalTransform = VerticalDescriptions.IsEmpty() ? FString(TEXT("none (2D reference)")) :
        FString::Join(VerticalDescriptions.Array(), TEXT("; "));
    Out.Data.RouteGeo = TSoftObjectPtr<URailwayGeoDefinition>(FSoftObjectPath(&Geo));
    Out.Data.OriginGroupHash = Geo.ComputeOriginGroupHash();
    Out.HorizontalCrs = Read.Data.Crs.bFixedByFormat && bEllipsoidalSource ? Epsg(TEXT("4979"), ERailwayCrsKind::Geographic3D) : Read.Horizontal;
    Out.VerticalCrs = UsedVertical;
    if (Read.Data.SourceBounds.bValid)
        Out.SourceBounds = FBox2D(FVector2D(Read.Data.SourceBounds.MinX, Read.Data.SourceBounds.MinY), FVector2D(Read.Data.SourceBounds.MaxX, Read.Data.SourceBounds.MaxY));
    D.Info(TEXT("VEC-SUMMARY"), FString::Printf(TEXT("%d feature(s) imported; vertical: %s."), Out.Data.Features.Num(), *Out.Data.VerticalTransform));
    return Finish();
}

namespace
{
FPlanarPoint ToPlanar(const FVector2D& V) { return {V.X, V.Y}; }
std::vector<FPlanarPoint> ToPlanar(const TArray<FVector2D>& Line)
{
    std::vector<FPlanarPoint> Out;
    for (const auto& P : Line) Out.push_back(ToPlanar(P));
    return Out;
}
}

bool FVectorCorridorRegion::Contains(const FVector2D& P) const
{
    for (const auto& Line : CentrelinesMeters)
    {
        FPolylineCorridor C;
        if (C.Build(ToPlanar(Line), HalfWidthMeters) && C.Contains(ToPlanar(P))) return true;
    }
    return false;
}

bool FVectorCorridorRegion::Intersects(const FBox2D& Box) const
{
    if (!Box.bIsValid) return false;
    FPlanarBox Query;
    Query.Add(Box.Min.X, Box.Min.Y);
    Query.Add(Box.Max.X, Box.Max.Y);
    for (const auto& Line : CentrelinesMeters)
    {
        FPolylineCorridor C;
        if (C.Build(ToPlanar(Line), HalfWidthMeters) && C.Intersects(Query)) return true;
    }
    return false;
}

TOptional<FVectorCorridorRegion> BuildVectorCorridor(const FRailwayVectorData& Data, const FString& FeatureId, double HalfWidth,
                                                     const URailwayGeoDefinition& Geo, FString& OutError)
{
    const FRailwayVectorFeature* F = Data.FindFeature(FeatureId);
    if (!F)
    {
        OutError = FString::Printf(TEXT("Feature '%s' not found."), *FeatureId);
        return {};
    }
    if (!(HalfWidth > 0) || !FMath::IsFinite(HalfWidth))
    {
        OutError = TEXT("Corridor half width must be a positive number of metres.");
        return {};
    }
    if (Data.RouteGeo.ToSoftObjectPath() != FSoftObjectPath(&Geo) || Data.OriginGroupHash != Geo.ComputeOriginGroupHash())
    {
        OutError = TEXT("The vector data belongs to another or a changed GeoDefinition; reimport first.");
        return {};
    }
    FText FrameError;
    const auto Frame = URailwayGeoSubsystem::MakeGeoFrame(Geo, FrameError);
    if (!Frame)
    {
        OutError = TEXT("The GeoDefinition has no supported geographic reference.");
        return {};
    }
    FVectorCorridorRegion R;
    R.FeatureId = FeatureId;
    R.HalfWidthMeters = HalfWidth;
    R.GeographicCrs = Epsg(Route2DCode(Geo), ERailwayCrsKind::Geographic2D);
    for (const auto& Part : F->Parts)
    {
        if (Part.Type != ERailwayVectorPartType::LineString) continue;
        TArray<FVector2D> Line;
        for (const FVector& P : Part.Rings[0].RouteMeters) Line.Add(FVector2D(P));
        FPolylineCorridor C;
        if (!C.Build(ToPlanar(Line), HalfWidth)) continue;
        R.CentrelineLengthMeters += C.LengthM();
        R.RouteBoundsMeters += FVector2D(C.Bounds().MinX, C.Bounds().MinY);
        R.RouteBoundsMeters += FVector2D(C.Bounds().MaxX, C.Bounds().MaxY);
        for (const auto& Q : C.SegmentQuads())
        {
            TArray<FVector2D>& Quad = R.SegmentQuadsMeters.AddDefaulted_GetRef();
            for (const auto& V : Q) Quad.Add(FVector2D(V.X, V.Y));
            const FVector2D First = Quad[0];
            Quad.Add(First);
        }
        R.CentrelinesMeters.Add(MoveTemp(Line));
    }
    if (R.CentrelinesMeters.IsEmpty())
    {
        OutError = FString::Printf(TEXT("Feature '%s' has no LineString part."), *FeatureId);
        return {};
    }
    // Geographic envelope: densified edges of the route-frame bounds (curved in lon/lat).
    const FVector2D Min = R.RouteBoundsMeters.Min, Max = R.RouteBoundsMeters.Max;
    const FVector2D Corners[5] = {Min, FVector2D(Max.X, Min.Y), Max, FVector2D(Min.X, Max.Y), Min};
    for (int32 E = 0; E < 4; ++E)
    {
        const int32 N = static_cast<int32>(SubdivisionCount(FVector2D::Distance(Corners[E], Corners[E + 1]), 100.0));
        for (int32 K = 0; K < N; ++K)
        {
            const FVector2D P = FMath::Lerp(Corners[E], Corners[E + 1], double(K) / N);
            const auto G = Frame->Frame.ToGeographic({P.X, P.Y, 0.0});
            if (!G.IsOk())
            {
                OutError = TEXT("Corridor envelope outside the route frame domain.");
                return {};
            }
            const FVector2D LonLat(FMath::RadiansToDegrees(G.Value().LonRad), FMath::RadiansToDegrees(G.Value().LatRad));
            R.GeographicEnvelopeDegrees.Add(LonLat);
            R.GeographicBoundsDegrees += LonLat;
        }
    }
    const FVector2D Closing = R.GeographicEnvelopeDegrees[0];
    R.GeographicEnvelopeDegrees.Add(Closing);
    return R;
}
}
