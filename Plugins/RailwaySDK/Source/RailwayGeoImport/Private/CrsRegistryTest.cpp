#include "CrsTransformer.h"
#if WITH_DEV_AUTOMATION_TESTS && RAILWAY_WITH_PROJ
#include "Misc/AutomationTest.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/CommandLine.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayCrsTest, "Railway.Geo.CrsRegistry",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRailwayCrsTest::RunTest(const FString&)
{
    using namespace Railway::Geo;
    const auto Registry = ICrsTransformer::Make();
    auto Ref = [](const TCHAR* Id)
    {
        FRailwayCrsReference R;
        R.Authority = TEXT("EPSG");
        R.Code = Id;
        return R;
    };
    for (auto Id : {TEXT("4258"), TEXT("4326"), TEXT("25832"), TEXT("25833"), TEXT("31468"), TEXT("3857")})
    {
        auto Info = Registry->Describe(Ref(Id));
        TestTrue(Id, Info.Status == EGeoImportStatus::Ok && Info.Value.AreaDegrees.IsSet()
            && Info.Value.Descriptor.Ellipsoid.has_value() && !Info.Value.Descriptor.Wkt2.empty());
    }
    TestTrue(TEXT("Northing first"), Registry->Describe(Ref(TEXT("31468"))).Value.Descriptor.AxisOrder == "north,east");
    const auto Heading = HeadingFromGridBearing(Registry->Describe(Ref(TEXT("25832"))).Value,
        {FMath::DegreesToRadians(51.), FMath::DegreesToRadians(10.), 0.}, 0.);
    TestTrue(TEXT("True heading east of UTM32 meridian"), Heading.Status == EGeoImportStatus::Ok &&
        Heading.Value > 0.0135 && Heading.Value < 0.0136);
    const auto Feet = Registry->Describe(Ref(TEXT("2263")));
    TestTrue(TEXT("US survey foot"), Feet.Value.AxisToSI.Num() == 2 && FMath::Abs(Feet.Value.AxisToSI[0] - 1200./3937.) < 1e-14);
    TestTrue(TEXT("Normal"), Registry->Describe(Ref(TEXT("7837"))).Value.Descriptor.HeightKind == EHeightKind::Normal);
    TestTrue(TEXT("EGM2008"), Registry->Describe(Ref(TEXT("9518"))).Value.VerticalCode == TEXT("3855"));
    FCrsOperationPolicy Policy;
    Policy.bRequireHeight = true;
    TestTrue(TEXT("Unknown heights rejected"), Registry->Create(Ref(TEXT("4258")), Ref(TEXT("4937")), Policy).Status == EGeoImportStatus::VerticalCrsUnknown);
    TestTrue(TEXT("No ballpark DHHN2016"), Registry->Create(Ref(TEXT("4937")), Ref(TEXT("4258+7837")), Policy).Status == EGeoImportStatus::GridUnavailable);
    auto Op = Registry->Create(Ref(TEXT("4258")), Ref(TEXT("25832")));
    if (!TestTrue(TEXT("UTM operation"), Op.Status == EGeoImportStatus::Ok)) return false;
    TArray<FGeoVec3> Points;
    Points.Init(FGeoVec3{9., 51., 100.}, 1000000);
    const double Start = FPlatformTime::Seconds();
    const auto Result = Op.Value->TransformInPlace(Points);
    AddInfo(FString::Printf(TEXT("GEO-PB-02 ETRS89 to UTM32, 1M points %.6f s"), FPlatformTime::Seconds() - Start));
    TestTrue(TEXT("Central meridian"), Result == EGeoImportStatus::Ok &&
        FMath::Abs(Points[0].X - 500000) < 1e-6 && Points.Last().Z == 100.);
    auto Back = Registry->Create(Ref(TEXT("25832")), Ref(TEXT("4258")));
    TestTrue(TEXT("Inverse"), Back.Value && Back.Value->TransformInPlace(MakeArrayView(Points.GetData(), 1)) == EGeoImportStatus::Ok &&
        FMath::Abs(Points[0].Y - 51) < 1e-10);
    TestTrue(TEXT("No implicit EPSG:1149"), Registry->Create(Ref(TEXT("4326")), Ref(TEXT("25832"))).Status == EGeoImportStatus::TransformUnavailable);
    FCrsOperationPolicy Approximate;
    Approximate.AcceptedWgs84Etrs89AccuracyM = 1.;
    auto Accepted = Registry->Create(Ref(TEXT("4326")), Ref(TEXT("25832")), Approximate);
    TestTrue(TEXT("Explicit EPSG:1149"), Accepted.Value && Accepted.Value->AccuracyM() >= 1.);

    Policy.Gcg2016Path = FPaths::CreateTempFilename(*FPaths::ProjectSavedDir(), TEXT("SyntheticGrid"));
    Policy.Gcg2016Sha256 = TEXT("6f56e2f58712b3b68ce546d47c1e5d3da170ba2d21ca8dfee4a93c82322255cc");
    const double OriginStep[] = {9., 52., 1., 1.};
    const int32 Size[] = {2, 2};
    const float Grid[] = {38.f, 39.f, 39.f, 40.f};
    TArray<uint8> Binary;
    Binary.Append(reinterpret_cast<const uint8*>(OriginStep), sizeof OriginStep);
    Binary.Append(reinterpret_cast<const uint8*>(Size), sizeof Size);
    Binary.Append(reinterpret_cast<const uint8*>(Grid), sizeof Grid);
    if (!TestTrue(TEXT("Synthetic fixture"), FFileHelper::SaveArrayToFile(Binary, *Policy.Gcg2016Path))) return false;
    auto Normal = Registry->Create(Ref(TEXT("4937")), Ref(TEXT("25832+7837")), Policy);
    auto Ellipsoid = Registry->Create(Ref(TEXT("25832+7837")), Ref(TEXT("4937")), Policy);
    Policy.Gcg2016Sha256[0] = '0';
    TestTrue(TEXT("Hash rejected"), Registry->Create(Ref(TEXT("4937")), Ref(TEXT("4258+7837")), Policy).Status == EGeoImportStatus::GridUnavailable);
    IFileManager::Get().Delete(*Policy.Gcg2016Path);
    FGeoVec3 Sample[] = {{9.5, 51.5, 100.}};
    TestTrue(TEXT("GEO-M-VERT-01"), Normal.Value && Normal.Value->TransformInPlace(Sample) == EGeoImportStatus::Ok
        && FMath::Abs(Sample[0].Z - 61.) < 1e-8);
    TestTrue(TEXT("Inverse height"), Ellipsoid.Value && Ellipsoid.Value->TransformInPlace(Sample) == EGeoImportStatus::Ok
        && FMath::Abs(Sample[0].Z - 100.) < 1e-8);
    // Optional real BKG controls stay outside the repository and cooked data.
    FString Directory;
    if (FParse::Value(FCommandLine::Get(), TEXT("GeoGcgControls="), Directory))
    {
        Policy.Gcg2016Path = Directory / TEXT("grid.bin");
        Policy.Gcg2016Sha256 = TEXT("523f861e2d28aae7f4eed832f89e0340117c7bf0b865fc63a515fee560a794b9");
        auto Down = Registry->Create(Ref(TEXT("4937")), Ref(TEXT("4258+7837")), Policy);
        auto Up = Registry->Create(Ref(TEXT("4258+7837")), Ref(TEXT("4937")), Policy);
        if (!TestTrue(TEXT("Registered BKG 2023 Germany grid"), Down.Value && Up.Value)) return false;

        TArray<FString> Inputs, Oracle;
        if (!TestTrue(TEXT("BKG control files"), FFileHelper::LoadFileToStringArray(Inputs, *(Directory / TEXT("input.txt"))) &&
            FFileHelper::LoadFileToStringArray(Oracle, *(Directory / TEXT("oracle.txt"))) &&
            Inputs.Num() == 5904 && Oracle.Num() == Inputs.Num())) return false;

        TArray<FGeoVec3> Batch;
        TArray<double> Expected;
        for (int32 I = 0; I < Inputs.Num(); ++I)
        {
            TArray<FString> Point, Row;
            Inputs[I].ParseIntoArrayWS(Point);
            Oracle[I].ParseIntoArrayWS(Row);
            double Lat, Lon, BkgLat, BkgLon, Zeta;
            if (Point.Num() != 2 || Row.Num() != 3 ||
                !LexTryParseString(Lat, *Point[0]) || !LexTryParseString(Lon, *Point[1]) ||
                !LexTryParseString(BkgLat, *Row[0]) || !LexTryParseString(BkgLon, *Row[1]) ||
                !LexTryParseString(Zeta, *Row[2]) || !FMath::IsFinite(Zeta) ||
                !(FMath::Abs(Lat-BkgLat) < 1e-7 && FMath::Abs(Lon-BkgLon) < 1e-7))
            {
                AddError(FString::Printf(TEXT("Invalid or mismatched BKG control %d"), I+1));
                return false;
            }
            Batch.Add(FGeoVec3{Lon, Lat, 100.});
            Expected.Add(100. - Zeta);
        }
        if (!TestTrue(TEXT("BKG forward"), Down.Value->TransformInPlace(Batch) == EGeoImportStatus::Ok)) return false;
        double MaxError = 0., SumSquares = 0., MaxInverse = 0.;
        int32 Worst = 0;
        for (int32 I = 0; I < Batch.Num(); ++I)
        {
            const double Error = FMath::Abs(Batch[I].Z - Expected[I]);
            SumSquares += Error * Error;
            if (Error > MaxError) { MaxError = Error; Worst = I; }
        }
        if (!TestTrue(TEXT("BKG inverse"), Up.Value->TransformInPlace(Batch) == EGeoImportStatus::Ok)) return false;
        for (const auto& P : Batch) MaxInverse = FMath::Max(MaxInverse, FMath::Abs(P.Z - 100.));
        AddInfo(FString::Printf(TEXT("BKG controls %d max %.12g m at %s RMS %.12g m inverse %.12g m"),
            Batch.Num(), MaxError, *Inputs[Worst], FMath::Sqrt(SumSquares / Batch.Num()), MaxInverse));
        TestTrue(TEXT("B3 sample comparison only"), MaxError <= 0.02);
        TestTrue(TEXT("BKG height round trip"), MaxInverse < 1e-8);
    }
    return true;
}
#endif
