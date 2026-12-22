#include "GeoTiffReader.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "GeoCore/RasterGrid.h"
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayGernrodeTest, "Railway.Geo.Raster.Gernrode",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRailwayGernrodeTest::RunTest(const FString&)
{
    using namespace Railway::Geo;
    FString Path, Error;
    if (!FParse::Value(FCommandLine::Get(), TEXT("GernrodeTest="), Path))
    {
        AddInfo(TEXT("SKIPPED external DGM1 fixture. See Docs/RailwayGeo/GERNRODE.md"));
        return true;
    }

    FRasterGrid Grid;
    if (!ReadGeoTiff(Path, Grid, Error, [] { return false; }))
    {
        AddError(Error);
        return false;
    }
    if (!TestTrue(TEXT("Valid 256 square grid"), Grid.Width == 256 && Grid.Height == 256 && Grid.IsValid()))
        return false;
    TestTrue(TEXT("Projected CRS"), Grid.HorizontalCrs == "EPSG:25832");
    TestTrue(TEXT("Area registration"), Grid.Convention == ESampleConvention::PixelIsArea);
    const auto Range = Grid.Range();
    TestTrue(TEXT("Full decoded Float32 range"), Range && Range->first == 205.88999938964844
        && Range->second == 218.74000549316406);
    // GeoBasis-DE / LVermGeo ST dl-de/by-2-0. Independent controls in GERNRODE.md.
    auto Check = [&](const TCHAR* Label, double East, double North, double Expected)
    {
        const auto Result = Grid.Sample(East, North);
        TestTrue(Label, Result.IsOk() && Result.Value() == Expected);
    };
    Check(TEXT("NW centre"), 648304.5, 5733325.5, 217.25);
    Check(TEXT("NW bilinear"), 648305., 5733325., 217.24250030517578);
    Check(TEXT("Fourth TIFF tile"), 648432.5, 5733197.5, 210.25);
    Check(TEXT("SE centre"), 648559.5, 5733070.5, 211.);
    AddInfo(TEXT("Gernrode DGM1 decoded. Checked sample centres, bilinear interpolation and extrema."));
    return true;
}
#endif
