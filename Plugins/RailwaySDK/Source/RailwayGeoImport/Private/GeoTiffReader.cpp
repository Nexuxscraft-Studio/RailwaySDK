#include "GeoTiffReader.h"
#include <charconv>
#include <memory>

#if RAILWAY_WITH_PROJ
THIRD_PARTY_INCLUDES_START
#include <tiffio.h>
#include <geo_simpletags.h>
THIRD_PARTY_INCLUDES_END
#endif

namespace Railway::Geo
{
#if RAILWAY_WITH_PROJ
namespace
{
// Keep libtiff's default anonymous tag handling. No global tag extender or error hooks.
struct FRawTag
{
    uint32 Count{};
    void* Data{};
    bool Read(TIFF* File, uint32 Id, TIFFDataType Type)
    {
        const TIFFField* Field = TIFFFindField(File, Id, TIFF_ANY);
        if (!Field) return true;
        return TIFFFieldDataType(Field) == Type && TIFFFieldPassCount(Field)
            && TIFFFieldReadCount(Field) == TIFF_VARIABLE2
            && TIFFGetField(File, Id, &Count, &Data) && Data && Count && Count <= 65535;
    }
};

bool DecodeKeys(TIFF* File, FRasterGrid& Grid)
{
    FRawTag Directory;
    if (!Directory.Read(File, 34735, TIFF_SHORT)) return false;
    Grid.Convention = ESampleConvention::PixelIsArea;
    if (!Directory.Data) return true;
    const auto* Keys = static_cast<const uint16*>(Directory.Data);
    if (Directory.Count < 4 || Keys[0]!=1 || Keys[1]!=1 || Keys[2]>1 ||
        4u + 4u*Keys[3] > Directory.Count || Keys[3]>1024) return false;

    // Pass scalar GeoKeys through libgeotiff's memory interface. Citation strings
    // are never used to infer a datum or to override an EPSG identifier.
    std::vector<uint16> Scalars{1,1,Keys[2],0};
    for (unsigned I=0; I<Keys[3]; ++I)
    {
        const uint16* Entry = Keys+4+4*I;
        if (I && Entry[0]<=Entry[-4]) return false;
        switch (Entry[0])
        {
        case 1024: case 1025: case 2048: case 3072: case 4096: case 4099:
            if (Entry[1] || Entry[2]!=1 || !Entry[3] || Entry[3]>=32767) return false;
            Scalars.insert(Scalars.end(), Entry, Entry+4);
            ++Scalars[3];
            break;
        }
    }
    std::unique_ptr<ST_TIFF, decltype(&ST_Destroy)> Tags(ST_Create(), ST_Destroy);
    if (!Tags || !ST_SetKey(Tags.get(),34735,static_cast<int>(Scalars.size()),STT_SHORT,Scalars.data())) return false;
    std::unique_ptr<GTIF, decltype(&GTIFFree)> Handle(GTIFNewSimpleTags(Tags.get()),GTIFFree);
    if (!Handle) return false;
    auto Get = [&](int Id, uint16 Default=0)
    {
        uint16 Value{};
        return GTIFKeyGetSHORT(Handle.get(),static_cast<geokey_t>(Id),&Value,0,1)==1 ? Value : Default;
    };
    const auto Model=Get(1024), Raster=Get(1025,1), PCS=Get(3072), GCS=Get(2048), Vertical=Get(4096);
    if (Raster>2 || Model>2 || (Model==2 && PCS) || Get(4099,9001)!=9001) return false;
    if (Raster==2) Grid.Convention=ESampleConvention::PixelIsPoint;
    if (PCS || (GCS && Model!=1)) Grid.HorizontalCrs="EPSG:"+std::to_string(PCS ? PCS : GCS);
    if (Vertical) Grid.VerticalCrs="EPSG:"+std::to_string(Vertical);
    if (Vertical==7837) Grid.HeightKind=EHeightKind::Normal;
    return true;
}

template<class T> double ReadNumber(const uint8* P)
{
    T Value;
    std::memcpy(&Value,P,sizeof(T));
    return Value;
}
}
#endif

bool ReadGeoTiff(const FString& Path, FRasterGrid& Out, FString& Error, TFunctionRef<bool()> Cancelled)
{
    auto Fail=[&](const TCHAR* Message){ Error=Message; return false; };
#if !RAILWAY_WITH_PROJ
    return Fail(TEXT("GeoTIFF requires Win64 x64"));
#else
    if (Cancelled()) return Fail(TEXT("Cancelled"));
    std::unique_ptr<TIFF,decltype(&TIFFClose)> Handle(TIFFOpenW(*Path,"rm"), TIFFClose);
    TIFF* File=Handle.get();
    if (!File || !TIFFLastDirectory(File)) return Fail(TEXT("Unreadable or multi-image TIFF"));
    uint32 W{},H{};
    if (!TIFFGetField(File,256,&W) || !TIFFGetField(File,257,&H) || !W || !H || uint64(W)*H>64000000)
        return Fail(TEXT("Invalid TIFF dimensions or more than 64M cells"));
    auto Field=[&](uint32 Id){ uint16 Value{}; TIFFGetFieldDefaulted(File,Id,&Value); return Value; };
    if (Field(TIFFTAG_SAMPLESPERPIXEL)!=1 || Field(TIFFTAG_ORIENTATION)!=1 || Field(TIFFTAG_PHOTOMETRIC)!=1)
        return Fail(TEXT("Require single-band top-left MinIsBlack TIFF"));
    const auto Compression=Field(TIFFTAG_COMPRESSION);
    if (!(Compression==1 || Compression==5 || Compression==8 || Compression==32946 || Compression==32773)
        || !TIFFIsCODECConfigured(Compression)) return Fail(TEXT("Unsupported TIFF compression"));
    const auto Bits=Field(TIFFTAG_BITSPERSAMPLE), Format=Field(TIFFTAG_SAMPLEFORMAT);
    double (*Decode)(const uint8*)=nullptr;
    if (Format==1) Decode=Bits==8 ? ReadNumber<uint8> : Bits==16 ? ReadNumber<uint16> : Bits==32 ? ReadNumber<uint32> : nullptr;
    if (Format==2) Decode=Bits==8 ? ReadNumber<int8> : Bits==16 ? ReadNumber<int16> : Bits==32 ? ReadNumber<int32> : nullptr;
    if (Format==3) Decode=Bits==32 ? ReadNumber<float> : Bits==64 ? ReadNumber<double> : nullptr;
    if (!Decode) return Fail(TEXT("Unsupported TIFF sample type"));

    FRasterGrid Grid;
    Grid.Width=W;
    Grid.Height=H;
    if (!DecodeKeys(File,Grid)) return Fail(TEXT("Invalid GeoKeys, custom CRS or non-metre elevations"));
    FRawTag Scale,Tie,Matrix,Missing;
    if (!Scale.Read(File,33550,TIFF_DOUBLE) || !Tie.Read(File,33922,TIFF_DOUBLE)
        || !Matrix.Read(File,34264,TIFF_DOUBLE) || !Missing.Read(File,42113,TIFF_ASCII))
        return Fail(TEXT("Invalid GeoTIFF tag type or count"));
    if (Matrix.Data)
    {
        const auto* A=static_cast<double*>(Matrix.Data);
        if (Matrix.Count!=16 || A[1] || A[4] || Scale.Data || Tie.Data || A[2] || A[6] || A[8] || A[9] || A[11]
            || A[12] || A[13] || A[14] || A[15]!=1 || (A[10]!=0 && A[10]!=1))
            return Fail(TEXT("Require a single 2D affine transformation without rotation or shear"));
        Grid.Origin={A[3],A[7]};
        Grid.Column={A[0],A[4]};
        Grid.Row={A[1],A[5]};
    }
    else
    {
        const auto* S=static_cast<double*>(Scale.Data);
        const auto* T=static_cast<double*>(Tie.Data);
        if (Scale.Count!=3 || Tie.Count!=6 || !S[0] || !S[1] || (S[2]!=0 && S[2]!=1) || T[2] || T[5])
            return Fail(TEXT("Require one tiepoint and pixel scale without vertical offset"));
        Grid.Origin={T[3]-T[0]*S[0],T[4]+T[1]*S[1]};
        Grid.Column={S[0],0};
        Grid.Row={0,-S[1]};
    }
    if (Missing.Data)
    {
        const char* Start=static_cast<char*>(Missing.Data);
        const char* End=Start+Missing.Count;
        while (End>Start && !End[-1]) --End;
        double Value{};
        auto Result=std::from_chars(Start,End,Value);
        if (Result.ec!=std::errc{} || Result.ptr!=End) return Fail(TEXT("Invalid TIFF NoData"));
        Grid.NoData=Format==3 && Bits==32 ? double(float(Value)) : Value;
    }

    const bool Tiled=TIFFIsTiled(File)!=0;
    uint32 BW=W,BH{};
    if (Tiled)
    {
        TIFFGetField(File,TIFFTAG_TILEWIDTH,&BW);
        TIFFGetField(File,TIFFTAG_TILELENGTH,&BH);
    }
    else
    {
        TIFFGetFieldDefaulted(File,TIFFTAG_ROWSPERSTRIP,&BH);
        BH=std::min(BH,H);
    }
    const uint32 Bytes=Bits/8;
    if (!BW || !BH || uint64(BW)*BH>67108864u/Bytes) return Fail(TEXT("Invalid TIFF block or larger than 64 MiB"));
    std::vector<uint8> Block(BW*BH*Bytes);
    Grid.Values.resize(W*H);
    Grid.Valid.resize(W*H);
    uint32 Index=0;
    for (uint32 Y=0; Y<H; Y+=BH)
    for (uint32 X=0; X<W; X+=BW,++Index)
    {
        if (Cancelled()) return Fail(TEXT("Cancelled"));
        const uint32 Size=BW*(Tiled ? BH : std::min(H-Y,BH))*Bytes;
        const auto Read=Tiled ? TIFFReadEncodedTile(File,Index,Block.data(),Size)
                              : TIFFReadEncodedStrip(File,Index,Block.data(),Size);
        if (Read!=Size) return Fail(TEXT("Damaged TIFF block"));
        for (uint32 J=0; J<std::min(H-Y,BH); ++J)
        for (uint32 I=0; I<std::min(W-X,BW); ++I)
        {
            const double Z=Decode(Block.data()+(J*BW+I)*Bytes);
            const uint32 K=(Y+J)*W+X+I;
            if (Grid.NoData && (Z==*Grid.NoData || (std::isnan(Z) && std::isnan(*Grid.NoData)))) continue;
            if (!std::isfinite(Z)) return Fail(TEXT("Non-finite elevation without matching NoData"));
            Grid.Values[K]=Z;
            Grid.Valid[K]=1;
        }
    }
    if (!Grid.IsValid()) return Fail(TEXT("Invalid GeoTIFF grid"));
    Out=std::move(Grid);
    Error.Reset();
    return true;
#endif
}
}
