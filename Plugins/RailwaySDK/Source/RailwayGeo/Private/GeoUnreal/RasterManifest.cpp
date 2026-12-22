#include "GeoUnreal/RasterManifest.h"
#include "GeoCore/RasterGrid.h"
#include "RailwayDefinitions.h"
#if PLATFORM_WINDOWS
THIRD_PARTY_INCLUDES_START
#include "Windows/WindowsHWrapper.h"
#include <bcrypt.h>
THIRD_PARTY_INCLUDES_END
#endif
#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#endif

namespace Railway::Geo
{
namespace RasterManifest
{
// v1 inline L0 tiles, sorted (Iy,Ix). Little-endian header then row-major
// binary64 route metres and one validity byte per vertex. Invalid Z is zero.
// Neighbours repeat their common border from the same authoritative sample.
struct FHeader
{
    double X, Y, Cell;
    int32 Ix, Iy, Side, Level;
};
static_assert(sizeof(FHeader)==40);
constexpr int64 MaxPayload = 512LL*1024*1024;

int32 TileBytes(int32 Side)
{
    return int32(sizeof(FHeader)) + 9*Side*Side;
}

bool Fail(FString& Error, const TCHAR* Reason)
{
    Error = Reason;
    return false;
}

bool Digest(const uint8* Data, int32 Length, FString& Result)
{
#if PLATFORM_WINDOWS
    uint8 Hash[32];
    if (BCryptHash(BCRYPT_SHA256_ALG_HANDLE, nullptr, 0, const_cast<uint8*>(Data), Length, Hash, sizeof Hash) < 0)
        return false;
    Result = BytesToHex(Hash, sizeof Hash).ToLower();
    return true;
#else
    return false;
#endif
}

void Accumulate(FRailwayTerrainTileRecord& R, bool Valid, double Z)
{
    if (!Valid) R.Flags |= 1;
    else if (!R.bHasZRange)
    {
        R.bHasZRange = true;
        R.MinZ = R.MaxZ = Z;
    }
    else
    {
        R.MinZ = FMath::Min(R.MinZ,Z);
        R.MaxZ = FMath::Max(R.MaxZ,Z);
    }
}

bool Supported(const URailwayTerrainDataAsset& A)
{
    return A.FormatVersion == 1 && A.Format == TEXT("RailwayTerrainManifest")
        && A.HashAlgorithm == TEXT("SHA-256") && A.Units == TEXT("m");
}
}

bool PackRaster(const FRasterGrid& G, URailwayTerrainDataAsset& A, FString& Error)
{
    using namespace RasterManifest;
    Error.Reset();
    if (!Supported(A) || !G.IsValid() || G.Convention != ESampleConvention::PixelIsPoint
        || G.Column.X <= 0 || G.Column.X != G.Row.Y || G.Column.Y != 0 || G.Row.X != 0)
        return Fail(Error,TEXT("Expected a v1 manifest and positive square route point grid"));
    const int32 Edge = (G.Width-1)%1020 == 0 && (G.Height-1)%1020 == 0 ? 1020 : 256;
    if ((G.Width-1)%Edge || (G.Height-1)%Edge)
        return Fail(Error,TEXT("Both dimensions must be 1020*n+1 or 256*n+1"));
    const int32 NX = (G.Width-1)/Edge, NY = (G.Height-1)/Edge;
    const int32 Side = Edge+1, Size = TileBytes(Side);
    if (int64(NX)*NY > MaxPayload/Size)
        return Fail(Error,TEXT("Raster exceeds the 512 MiB inline manifest limit"));

    TArray<FRailwayTerrainTileRecord> Records;
    TArray<uint8> Bytes;
    Bytes.SetNumUninitialized(Size*NX*NY);
    Records.Reserve(NX*NY);
    for (int32 Y=0; Y<NY; ++Y)
    for (int32 X=0; X<NX; ++X)
    {
        const FHeader H{G.Origin.X,G.Origin.Y,G.Column.X,X,Y,Side,0};
        uint8* Data = Bytes.GetData() + Size*Records.Num();
        FMemory::Memcpy(Data,&H,sizeof H);
        uint8* Z = Data + sizeof H;
        uint8* Mask = Z + 8*Side*Side;
        auto& R = Records.AddDefaulted_GetRef();
        R.Ix = X;
        R.Iy = Y;
        for (int32 J=0; J<Side; ++J)
        for (int32 I=0; I<Side; ++I)
        {
            const int32 K = J*Side+I, P = (Y*Edge+J)*G.Width+X*Edge+I;
            Mask[K] = G.Valid[P] ? 1 : 0;
            const double Value = Mask[K] ? G.Values[P] : 0.;
            if (!std::isfinite(Value)) return Fail(Error,TEXT("Nonfinite valid raster vertex"));
            FMemory::Memcpy(Z+8*K,&Value,8);
            Accumulate(R,Mask[K]!=0,Value);
        }
        if (!Digest(Data,Size,R.ContentHash)) return Fail(Error,TEXT("Raster SHA-256 unavailable"));
    }

    A.TileOriginRouteMeters = FVector2D(G.Origin.X,G.Origin.Y);
    A.GeneratorVersion = 1;
    A.Levels.Reset();
    auto& Level = A.Levels.AddDefaulted_GetRef();
    Level.CellSizeMeters = G.Column.X;
    Level.TileSamples = Side;
    A.Records = MoveTemp(Records);
    A.TileData = MoveTemp(Bytes);
    return true;
}

bool UnpackRaster(const URailwayTerrainDataAsset& A, FRasterGrid& Out, FString& Error)
{
    using namespace RasterManifest;
    Error.Reset();
    if (!Supported(A) || A.GeneratorVersion != 1 || A.Levels.Num()!=1 || A.Records.IsEmpty())
        return Fail(Error,TEXT("Unsupported or empty raster manifest"));
    const int32 Side = A.Levels[0].TileSamples;
    const double Cell = A.Levels[0].CellSizeMeters;
    if ((Side!=257 && Side!=1021) || !std::isfinite(Cell) || Cell<=0)
        return Fail(Error,TEXT("Invalid raster level"));
    const int32 Edge = Side-1, Size = TileBytes(Side);
    const auto& Last = A.Records.Last();
    if (A.TileData.Num()>MaxPayload || int64(Size)*A.Records.Num()!=A.TileData.Num()
        || Last.Ix<0 || Last.Iy<0 || (int64(Last.Ix)+1)*(int64(Last.Iy)+1)!=A.Records.Num())
        return Fail(Error,TEXT("Incomplete or oversized raster payload"));

    FRasterGrid G;
    const int32 NX = Last.Ix+1;
    G.Width = NX*Edge+1;
    G.Height = (Last.Iy+1)*Edge+1;
    G.Origin = {A.TileOriginRouteMeters.X,A.TileOriginRouteMeters.Y};
    G.Column = {Cell,0};
    G.Row = {0,Cell};
    G.HorizontalCrs = "Route";
    G.HeightKind = EHeightKind::LocalUnspecified;
    G.Values.resize(G.Width*G.Height);
    G.Valid.resize(G.Values.size());
    if (!G.IsValid()) return Fail(Error,TEXT("Invalid route extent"));
    for (int32 N=0; N<A.Records.Num(); ++N)
    {
        const auto& R = A.Records[N];
        const FHeader H{G.Origin.X,G.Origin.Y,Cell,N%NX,N/NX,Side,0};
        const uint8* Data = A.TileData.GetData()+N*Size;
        FString Hash;
        if (R.Level!=0 || R.Ix!=H.Ix || R.Iy!=H.Iy || !R.RelativeFile.IsEmpty()
            || FMemory::Memcmp(Data,&H,sizeof H)!=0 || !Digest(Data,Size,Hash) || Hash!=R.ContentHash)
            return Fail(Error,TEXT("Invalid raster key, header or content hash"));
        const uint8* Z = Data + sizeof H;
        const uint8* Mask = Z + 8*Side*Side;
        FRailwayTerrainTileRecord Observed;
        for (int32 J=0; J<Side; ++J)
        for (int32 I=0; I<Side; ++I)
        {
            const int32 K = J*Side+I, P = (H.Iy*Edge+J)*G.Width+H.Ix*Edge+I;
            double Value;
            FMemory::Memcpy(&Value,Z+8*K,8);
            if (Mask[K]>1 || !std::isfinite(Value) || (!Mask[K] && Value!=0))
                return Fail(Error,TEXT("Invalid raster height or mask"));
            if (((I==0 && H.Ix>0) || (J==0 && H.Iy>0))
                && (G.Valid[P]!=Mask[K] || G.Values[P]!=Value))
                return Fail(Error,TEXT("Conflicting shared raster border"));
            G.Valid[P] = Mask[K];
            G.Values[P] = Value;
            Accumulate(Observed,Mask[K]!=0,Value);
        }
        if (R.bHasZRange!=Observed.bHasZRange || R.MinZ!=Observed.MinZ
            || R.MaxZ!=Observed.MaxZ || R.Flags!=Observed.Flags)
            return Fail(Error,TEXT("Inconsistent raster extrema or flags"));
    }
    Out = MoveTemp(G);
    return true;
}
}

#if WITH_DEV_AUTOMATION_TESTS && PLATFORM_WINDOWS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayRasterManifestTest, "Railway.Geo.Raster.Manifest",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRailwayRasterManifestTest::RunTest(const FString&)
{
    using namespace Railway::Geo;
    FRasterGrid G, Loaded;
    G.Width = 513;
    G.Height = 257;
    G.Origin = {-256,-128};
    G.Column = {1,0};
    G.Row = {0,1};
    G.Values.resize(G.Width*G.Height);
    G.Valid.resize(G.Values.size(),1);
    G.Valid[0] = 0;
    G.Values[256] = -12.5;
    G.Values.back() = 32.25;
    auto* A = NewObject<URailwayTerrainDataAsset>();
    FString Error;
    if (!PackRaster(G,*A,Error) || !UnpackRaster(*A,Loaded,Error))
    {
        AddError(Error);
        return false;
    }
    TestTrue(TEXT("Seam, valid zero and NoData"), A->Records.Num()==2
        && G.Valid==Loaded.Valid && G.Values==Loaded.Values && Loaded.Origin.Y==-128);
    A->TileData.Last() ^= 1;
    TestFalse(TEXT("Reject modified mask"), UnpackRaster(*A,Loaded,Error));
    TestTrue(TEXT("Preserve previous grid"), G.Valid==Loaded.Valid);
    A->TileData.Last() ^= 1;
    A->Records.Last().Ix = MAX_int32;
    TestFalse(TEXT("Reject oversized key"), UnpackRaster(*A,Loaded,Error));
    return true;
}
#endif
