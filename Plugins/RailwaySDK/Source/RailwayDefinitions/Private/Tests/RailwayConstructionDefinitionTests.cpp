#include "RailwayVisualDefinitions.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include <limits>

namespace
{
bool Reports(const URailwayDefinition& Asset, const TCHAR* Field)
{
	TArray<FText> Errors;
	Asset.Validate(Errors);
	return Errors.ContainsByPredicate([Field](const FText& E) { return E.ToString().Contains(Field); });
}

URailwayTrackbedDefinition* MakeBed(ERailwayTrackbedForm Form)
{
	auto* Bed = NewObject<URailwayTrackbedDefinition>();
	Bed->DefinitionId = TEXT("SYNTH_Bed");
	Bed->DisplayName = INVTEXT("Synthetic bed");
	Bed->MaterialRegionNames = {TEXT("Top"), TEXT("Slope")};
	Bed->Form = Form;
	Bed->TopWidthLeftMeters = 1.5;
	Bed->TopWidthRightMeters = 1.7;
	Bed->TopHeightMeters = .075;
	Bed->CrownMeters = .05;
	Bed->SideSlopeLeft = 1.6;
	Bed->SideSlopeRight = 1.5;
	Bed->DepthMeters = .5;
	return Bed;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayTrackbedFormTest, "Railway.Definitions.TrackbedForm",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRailwayTrackbedFormTest::RunTest(const FString&)
{
	TArray<FText> Errors;
	auto* Ballast = MakeBed(ERailwayTrackbedForm::Ballast);
	TestTrue(TEXT("Ballast is valid"), Ballast->Validate(Errors));
	const auto Points = Ballast->MakeTopSurface();
	if (!TestEqual(TEXT("Points of ballast"), Points.Num(), 5)) return false;
	const FVector2D Expected[] = {{-2.3, -.425}, {-1.5, .075}, {0, .125}, {1.7, .075}, {2.45, -.425}};
	const uint8 Regions[] = {1, 0, 0, 1, 1};
	for (int32 I = 0; I < 5; ++I)
	{
		TestTrue(FString::Printf(TEXT("Point %d"), I), Points[I].PositionMeters.Equals(Expected[I], 1e-12));
		TestEqual(FString::Printf(TEXT("Region %d"), I), Points[I].MaterialRegion, Regions[I]);
		TestEqual(FString::Printf(TEXT("Only the feet of the slopes stay level %d"), I), Points[I].Anchor == ERailwayCrossSectionAnchor::Level, I == 0 || I == 4);
	}
	TestEqual(TEXT("Ballast is open below"), Ballast->SideDepthMeters(), 0.);

	auto* Slab = MakeBed(ERailwayTrackbedForm::Slab);
	Slab->MaterialRegionNames = {TEXT("Top")};
	Slab->SideSlopeLeft = Slab->SideSlopeRight = 0;
	TestTrue(TEXT("A slab needs no slopes"), Slab->Validate(Errors));
	TestEqual(TEXT("Points of a slab"), Slab->MakeTopSurface().Num(), 3);
	TestEqual(TEXT("Thickness of a slab"), Slab->SideDepthMeters(), .5);

	// The defaults of the new fields must describe the bed of schema 1.
	auto* Old = NewObject<URailwayTrackbedDefinition>();
	Old->TopSurface.SetNum(2);
	Old->TopSurface[1].PositionMeters = {1, 2};
	TestTrue(TEXT("Default form"), Old->Form == ERailwayTrackbedForm::Free);
	TestEqual(TEXT("Default thickness"), Old->SideDepthMeters(), 0.);
	const auto Same = Old->MakeTopSurface();
	TestTrue(TEXT("Points by hand are used as they are"), Same.Num() == 2 && Same[1].PositionMeters == FVector2D(1, 2));

	const double Bad[] = {0, -1, std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::infinity()};
	for (const double Value : Bad)
	{
		const auto Refused = [&](const TCHAR* Field, double URailwayTrackbedDefinition::* Member)
		{
			auto* Bed = MakeBed(ERailwayTrackbedForm::Ballast);
			Bed->*Member = Value;
			TestTrue(FString::Printf(TEXT("%s = %g is reported"), Field, Value), Reports(*Bed, Field));
		};
		Refused(TEXT("TopWidthLeftMeters"), &URailwayTrackbedDefinition::TopWidthLeftMeters);
		Refused(TEXT("TopWidthRightMeters"), &URailwayTrackbedDefinition::TopWidthRightMeters);
		Refused(TEXT("SideSlopeLeft"), &URailwayTrackbedDefinition::SideSlopeLeft);
		Refused(TEXT("SideSlopeRight"), &URailwayTrackbedDefinition::SideSlopeRight);
		Refused(TEXT("DepthMeters"), &URailwayTrackbedDefinition::DepthMeters);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayConstructionGaugeTest, "Railway.Definitions.ConstructionGauge",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRailwayConstructionGaugeTest::RunTest(const FString&)
{
	auto* Visual = NewObject<URailwayTrackVisualDefinition>();
	TestTrue(TEXT("Without a stated gauge every gauge is accepted"), Visual->AcceptsGauge(1) && Visual->AcceptsGauge(1.435));
	Visual->NominalGaugeMeters = 1;
	Visual->GaugeToleranceMeters = .02;
	TestTrue(TEXT("Inside the tolerance"), Visual->AcceptsGauge(1) && Visual->AcceptsGauge(1.02) && Visual->AcceptsGauge(.98));
	TestFalse(TEXT("Too wide"), Visual->AcceptsGauge(1.0201));
	TestFalse(TEXT("Other gauge"), Visual->AcceptsGauge(1.435));
	TestFalse(TEXT("Not a number"), Visual->AcceptsGauge(std::numeric_limits<double>::quiet_NaN()));
	Visual->NominalGaugeMeters = -1;
	TestTrue(TEXT("Negative gauge is reported"), Reports(*Visual, TEXT("NominalGaugeMeters")));
	return true;
}

#if WITH_EDITOR
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayConstructionSchemaTest, "Railway.Definitions.ConstructionSchema",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRailwayConstructionSchemaTest::RunTest(const FString&)
{
	// These assets of the plugin were saved with schema 1 by Build 004.7.
	const auto* Visual = LoadObject<URailwayTrackVisualDefinition>(nullptr, TEXT("/RailwaySDK/Examples/Track/Visuals/DA_SYNTH_TrackVisual_1435_Slab.DA_SYNTH_TrackVisual_1435_Slab"));
	const auto* Bed = LoadObject<URailwayTrackbedDefinition>(nullptr, TEXT("/RailwaySDK/Examples/Track/Trackbeds/DA_SYNTH_Ballast.DA_SYNTH_Ballast"));
	if (!TestNotNull(TEXT("Old construction"), Visual) || !TestNotNull(TEXT("Old trackbed"), Bed)) return false;
	// Fails after someone saves these assets again: then keep an old copy for this test.
	const FGuid Version(0x31c7be04, 0x9a524d18, 0xa6f3075e, 0xd2089b6c);
	TestTrue(TEXT("The files are old"), Visual->GetLinkerCustomVersion(Version) < 2 && Bed->GetLinkerCustomVersion(Version) < 2);
	const auto* New = LoadObject<URailwayTrackVisualDefinition>(nullptr, TEXT("/RailwaySDK/Examples/Track/Visuals/DA_SYNTH_TrackVisual_1435_Steel.DA_SYNTH_TrackVisual_1435_Steel"));
	TestTrue(TEXT("A new file states its version and gauge"), New && New->GetLinkerCustomVersion(Version) == 2 && New->SchemaVersion == 2 && New->NominalGaugeMeters == 1.435);
	TArray<FText> Errors;
	TestTrue(TEXT("Old construction is valid"), Visual->Validate(Errors) && Visual->SchemaVersion == 2);
	TestTrue(TEXT("Old trackbed is valid"), Bed->Validate(Errors) && Bed->SchemaVersion == 2);
	for (const auto& E : Errors) AddError(E.ToString());
	TestEqual(TEXT("No gauge is guessed"), Visual->NominalGaugeMeters, 0.);
	TestTrue(TEXT("The bed keeps its points"), Bed->Form == ERailwayTrackbedForm::Free && Bed->MakeTopSurface().Num() == 4 && Bed->DepthMeters == 0);
	TestFalse(TEXT("Loading does not change the files"), Visual->GetPackage()->IsDirty() || Bed->GetPackage()->IsDirty());
	return true;
}
#endif
#endif
