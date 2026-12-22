#if WITH_DEV_AUTOMATION_TESTS && PLATFORM_WINDOWS
#include "GeoTiffReader.h"
#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGeoTiffReaderTest, "Railway.Geo.Raster.GeoTIFF",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGeoTiffReaderTest::RunTest(const FString&)
{
    using namespace Railway::Geo;
    const FString Path = FPaths::CreateTempFilename(*FPaths::ProjectSavedDir(), TEXT("Raster"), TEXT(".tif"));
    ON_SCOPE_EXIT { IFileManager::Get().Delete(*Path); };

    // Independent classic little-endian fixture. Fourteen directory entries end
    // at byte 182. Scale, tie point, key directory and NoData precede the strip.
    auto Make = [](uint16 RasterType, uint32 Width, uint32 KeyType)
    {
        TArray<uint8> Data;
        auto Put = [&](auto Value) { Data.Append(reinterpret_cast<const uint8*>(&Value), sizeof(Value)); };
        auto Tag = [&](uint16 Id, uint16 Type, uint32 Count, uint32 Value)
        {
            Put(Id); Put(Type); Put(Count); Put(Value);
        };
        Put(uint16(0x4949)); Put(uint16(42)); Put(uint32(8)); Put(uint16(14));
        Tag(256,4,1,Width); Tag(257,4,1,2); Tag(258,3,1,16); Tag(259,3,1,1);
        Tag(262,3,1,1); Tag(273,4,1,292); Tag(277,3,1,1); Tag(278,4,1,2);
        Tag(279,4,1,8); Tag(339,3,1,2); Tag(33550,12,3,182); Tag(33922,12,6,206);
        Tag(34735,uint16(KeyType),16,254); Tag(42113,2,6,286); Put(uint32(0));
        for (double D : {2.,3.,0., 2.,1.,0.,100.,200.,0.}) Put(D);
        const uint16 Keys[] = {1,1,0,3, 1024,0,1,1, 1025,0,1,RasterType, 3072,0,1,25832};
        for (uint16 Key : Keys) Put(Key);
        Data.Append(reinterpret_cast<const uint8*>("-9999"),6);
        for (int Z : {-9999,0,3,-4}) Put(int16(Z));
        return Data;
    };
    FRasterGrid Grid;
    FString Error;
    auto Load = [&](const TArray<uint8>& Bytes)
    {
        if (!FFileHelper::SaveArrayToFile(Bytes,*Path))
        {
            AddError(TEXT("Cannot write TIFF fixture"));
            return false;
        }
        return ReadGeoTiff(Path,Grid,Error,[]{ return false; });
    };
    if (!Load(Make(2,2,3))) { AddError(Error); return false; }
    TestTrue(TEXT("Projected GeoKey"), Grid.HorizontalCrs=="EPSG:25832");
    TestTrue(TEXT("Point tie offset"), Grid.Position(0,0).X==96 && Grid.Position(0,0).Y==203);
    TestTrue(TEXT("Point axes"), Grid.Position(1,1).X==98 && Grid.Position(1,1).Y==200);
    TestTrue(TEXT("NoData distinct from sea level"), !Grid.Valid[0] && Grid.Valid[1] && Grid.Values[1]==0);
    TestEqual(TEXT("Signed sample"), Grid.Values[3], -4.);
    if (!Load(Make(1,2,3))) { AddError(Error); return false; }
    TestTrue(TEXT("Area half-cell"), Grid.Position(0,0).X==97 && Grid.Position(0,0).Y==201.5);
    TestFalse(TEXT("Cancelled"), ReadGeoTiff(Path,Grid,Error,[]{ return true; }));
    TestFalse(TEXT("Dimensions"), Load(Make(1,100000000,3)));
    TestFalse(TEXT("Invalid raster key"), Load(Make(3,2,3)));
    TestFalse(TEXT("Wrong GeoKey tag type"), Load(Make(1,2,1)));
    auto Huge=Make(1,2,3);
    FMemory::Memset(Huge.GetData()+10+12*10+4,0xff,4);
    TestFalse(TEXT("Reject oversized IFD value before decode"),Load(Huge));
    Huge=Make(1,2,3);
    FMemory::Memset(Huge.GetData()+10+12*8+8,0xff,4);
    TestFalse(TEXT("Reject oversized compressed strip"),Load(Huge));
    auto Short = Make(1,2,3);
    Short.SetNum(294);
    TestFalse(TEXT("Truncated strip"), Load(Short));
    TestTrue(TEXT("Failure preserves last good grid"), Grid.Valid.size()==4 && Grid.Values[3]==-4.);
    return true;
}
#endif
