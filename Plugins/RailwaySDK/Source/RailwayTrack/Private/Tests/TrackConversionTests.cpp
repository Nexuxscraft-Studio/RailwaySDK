#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "TrackUnreal/RailwayTrackConversion.h"
#include "RailwayDefinitions.h"
#include <cmath>
#include "Serialization/ObjectAndNameAsStringProxyArchive.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"

namespace Railway::Track::Tests
{
using namespace Railway::Track::Unreal;

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTrackPositionConversion, "Railway.Track.Unreal.Position",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTrackPositionConversion::RunTest(const FString&)
{
	const FTrackVec3 P{1.5,-2.25,3.125};
	const FVector Cm = ToUnrealPosition(P);
	TestTrue(TEXT("T-UE-1 centimetres"), Cm == FVector(150,-225,312.5));
	const auto Back = FromUnrealPosition(Cm);
	TestTrue(TEXT("Exact dyadic inverse"), Back.X == P.X && Back.Y == P.Y && Back.Z == P.Z);
	uint32 Seed = 39;
	double Worst = 0;
	for (int32 I = 0; I < 4096; ++I)
	{
		Seed = 1664525u * Seed + 1013904223u;
		const double V = 200000. * (Seed / 4294967296.) - 100000.;
		const double Rounded = FromUnrealPosition(ToUnrealPosition({V,0,0})).X;
		const double Error = FMath::Abs(Rounded - V);
		Worst = FMath::Max(Worst, Error);
		if (!TestTrue(TEXT("T-UE-1 seeded round trip"), Error <= 1e-12)) return false;
	}
	AddInfo(FString::Printf(TEXT("Maximum metre round-trip error %.17g"), Worst));
	// A separate non-grid case demonstrates the representational limit.
	const double Large = 97000.001;
	const double Residual = FMath::Abs(FromUnrealPosition(ToUnrealPosition({Large,0,0})).X - Large);
	const double Ulp = std::nextafter(Large, 100000.) - Large;
	TestTrue(TEXT("Large non-grid coordinate within one ULP"), Residual <= Ulp);
	AddInfo(FString::Printf(TEXT("Non-grid round-trip error %.17g m"), Residual));
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTrackRotationConversion, "Railway.Track.Unreal.Rotation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTrackRotationConversion::RunTest(const FString&)
{
	const auto B = MakeTrackBasis(.3, std::atan(.02), std::asin(.055/1.1));
	const auto Q = ToUnrealRotation(B);
	TestTrue(TEXT("T-UE-2 F1 tangent"), Q.GetAxisX().Equals(FVector(.955145479128870,.295461120345311,.019996001199600),1e-12));
	TestTrue(TEXT("F1 right"), Q.GetAxisY().Equals(FVector(-.294195429759677,.954437032343506,-.049990002999000),1e-12));
	TestTrue(TEXT("F1 up"), Q.GetAxisZ().Equals(FVector(-.033855026335834,.041864993199742,.998549527833340),1e-12));
	const auto Display = Q.Rotator();
	AddInfo(FString::Printf(TEXT("O-08 F1 display roll %.12f degrees"), Display.Roll));
	TestTrue(TEXT("Positive cant gives positive display roll"), FMath::Abs(Display.Roll - FMath::RadiansToDegrees(std::asin(.05))) < 1e-9);
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTrackRouteConversion, "Railway.Track.Unreal.Route",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTrackRouteConversion::RunTest(const FString&)
{
	const FTransform Route(FQuat(FVector::UpVector, UE_DOUBLE_PI/6), FVector(1e7,-5e6,2e3));
	TestTrue(TEXT("T-UE-3 rigid placement"), IsValidRouteToWorld(Route));
	const FVector Expected(1e7 + 100*std::sqrt(3.),-5e6+100,2300);
	FTrackFrame F;
	F.Origin = {2,0,3};
	F.Basis = MakeTrackBasis(.3,.02,.05);
	const FTransform Pose = ToUnrealTransform(F,Route);
	TestTrue(TEXT("World origin"), Pose.GetTranslation().Equals(Expected,1e-8));
	TestTrue(TEXT("Direction without translation"), ToUnrealDirection({1,0,0},Route).Equals(FVector(std::sqrt(3.)/2,.5,0),1e-12));
	TestTrue(TEXT("Composed rotation"), Pose.GetRotation().GetAxisY().Equals(ToUnrealDirection(F.Basis.R,Route),1e-12));
	TestTrue(TEXT("Inverse placement"), Length(FromUnrealPosition(Expected,Route) - F.Origin) < 1e-10);
	FTransform Bad = Route;
	Bad.SetScale3D(FVector(1.001,1,1));
	TestFalse(TEXT("Reject scale"), IsValidRouteToWorld(Bad));
	Bad = Route;
	Bad.SetRotation(FQuat(0,0,0,.5));
	TestFalse(TEXT("Reject non-unit quaternion"), IsValidRouteToWorld(Bad));
	Bad = Route;
	Bad.SetTranslation(FVector(std::numeric_limits<double>::infinity(),0,0));
	TestFalse(TEXT("Reject infinity"), IsValidRouteToWorld(Bad));
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTrackSchemaConversion, "Railway.Track.Unreal.Schema",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTrackSchemaConversion::RunTest(const FString&)
{
	FRailwayAlignmentData Data;
	Data.SegmentId = TEXT("Synthetic39");
	Data.GaugeMeters = 1;
	Data.CantReferenceWidthMeters = 1.1;
	Data.GaugeMeasurementDepthMeters = .014;
	auto& E = Data.HorizontalElements.AddDefaulted_GetRef();
	E.ElementId = FGuid(0xfedcba98,0x76543210,0xabcdef01,0x23456789);
	E.LengthMeters = 100;
	Data.ProfilePoints.SetNum(2);
	Data.ProfilePoints[1].StationMeters = 100;
	Data.CantPoints.SetNum(2);
	Data.CantPoints[1].StationMeters = 100;
	TArray<FText> Errors;
	FTrackAlignmentDesc D;
	if (!TestTrue(TEXT("T-UE-4 valid schema"), ToDesc(Data,D,Errors) && Errors.IsEmpty() && D.Horizontal.size() == 1)) return false;
	const auto Id = D.Horizontal[0].Id;
	TestTrue(TEXT("GUID word order"), Id.Hi == 0xfedcba9876543210ULL && Id.Lo == 0xabcdef0123456789ULL && ToGuid(Id) == E.ElementId);
	FTrackBuildReport Report;
	TestTrue(TEXT("Converted description builds"), bool(FTrackAlignmentBuilder::Build(D,{},Report)));
	// Exercise reflected data ownership across independent archive lifetimes.
	for (int32 Cycle = 0; Cycle < 64; ++Cycle)
	{
		TArray<uint8> Bytes;
		FMemoryWriter Output(Bytes, true);
		FObjectAndNameAsStringProxyArchive Writer(Output, false);
		FRailwayAlignmentData::StaticStruct()->SerializeItem(Writer, &Data, nullptr);
		if (!TestFalse(TEXT("Schema write"), Writer.IsError())) return false;
		FRailwayAlignmentData Reloaded;
		FMemoryReader Input(Bytes, true);
		FObjectAndNameAsStringProxyArchive Reader(Input, false);
		FRailwayAlignmentData::StaticStruct()->SerializeItem(Reader, &Reloaded, nullptr);
		if (!TestTrue(TEXT("Schema read"), !Reader.IsError() && Input.AtEnd()
			&& FRailwayAlignmentData::StaticStruct()->CompareScriptStruct(&Data, &Reloaded, 0))) return false;
		if (!TestTrue(TEXT("Rebuild after reload"), ToDesc(Reloaded,D,Errors)
			&& bool(FTrackAlignmentBuilder::Build(D,{},Report)))) return false;
	}
	E.ElementId.Invalidate();
	E.Type = static_cast<ERailwayHorizontalElementType>(255);
	E.StartPositionMeters.Y = std::numeric_limits<double>::quiet_NaN();
	Data.ProfilePoints[1].ElevationMeters = std::numeric_limits<double>::infinity();
	Data.CantPoints[0].RampToNext = static_cast<ERailwayCantRampShape>(99);
	Data.CantPivot = static_cast<ERailwayCantPivot>(3);
	Data.SchemaVersion = 2;
	TestFalse(TEXT("Reject malformed fields"), ToDesc(Data,D,Errors));
	TestTrue(TEXT("Failure preserves previous result"), D.Horizontal.size() == 1 && D.Horizontal[0].Id == Id);
	for (const TCHAR* Field : {TEXT("HorizontalElements[0].ElementId"), TEXT("HorizontalElements[0].Type"),
		TEXT("HorizontalElements[0].StartPositionMeters.Y"), TEXT("ProfilePoints[1].ElevationMeters"),
		TEXT("CantPoints[0].RampToNext"), TEXT("CantPivot"), TEXT("SchemaVersion")})
		TestTrue(Field, Errors.ContainsByPredicate([Field](const FText& Error){ return Error.ToString().Contains(Field); }));
	return !HasAnyErrors();
}
}
#endif
