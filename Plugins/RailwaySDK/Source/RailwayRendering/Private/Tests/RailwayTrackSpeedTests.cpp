#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
#include "RailwayTrackFixtures.h"

using namespace RailwayTrackFixtures;

/** Measured, not limited: the numbers depend on the computer. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayTrackUpdateSpeedTest, "Railway.Rendering.Speed.Update", TestFlags)
bool FRailwayTrackUpdateSpeedTest::RunTest(const FString&)
{
	auto* World = FAutomationEditorCommonUtils::CreateNewMap();
	auto* Visual = RailwayVisualTests::MakeVisual();
	auto* Asset = NewObject<URailwayTrackGeometryDefinition>();
	TArray<FName> Names;
	for (int32 I = 0; I < 100; ++I)
	{
		Names.Add(*FString::Printf(TEXT("T%d"), I));
		AddTrack(*Asset, Names[I], 500 * I, 500 * (I + 1), Visual);
	}
	for (int32 I = 1; I < 100; ++I) Connect(*Asset, Names[I - 1], EEnd::End, Names[I], EEnd::Start);
	TArray<ARailwayTrackActor*> Actors;
	for (const FName Name : Names) Actors.Add(Show(*World, *Asset, Name));
	const auto Measure = [&](const TCHAR* What, TFunctionRef<void(int32)> Change, TConstArrayView<ARailwayTrackActor*> Shown)
	{
		TArray<double> All;
		for (int32 I = 0; I < 60; ++I)
		{
			Change(I);
			Asset->MarkChanged();
			const double Start = FPlatformTime::Seconds();
			for (auto* Actor : Shown) Actor->Update();
			All.Add((FPlatformTime::Seconds() - Start) * 1000);
		}
		All.Sort();
		AddInfo(FString::Printf(TEXT("%s: median %.3f ms, 95%% %.3f ms"), What, All[30], All[57]));
	};
	Measure(TEXT("A revision without a change, 100 connected tracks"), [](int32) {}, Actors);
	// The free end moves, as when it is dragged.
	Measure(TEXT("One of 100 tracks gets longer"), [&](int32 I)
	{
		auto& Data = Asset->FindTrack(Names[99])->Data;
		Data.HorizontalElements[0].LengthMeters = Data.ProfilePoints[1].StationMeters = Data.CantPoints[1].StationMeters = 500.25 + I * .5;
	}, Actors);
	for (const auto* Actor : Actors)
		if (!Actor->GetProblem().IsEmpty()) AddError(Actor->GetProblem());
	return true;
}
#endif
