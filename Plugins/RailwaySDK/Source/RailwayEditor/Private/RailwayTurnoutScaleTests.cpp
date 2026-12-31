// Time of the checks of connections with growing synthetic routes. The numbers are only logged: they depend on the computer.
#include "RailwayTurnoutTestTools.h"

#if WITH_DEV_AUTOMATION_TESTS
namespace RailwayTurnoutTest
{
/** Turnouts far from each other, each with a track at every port. */
void FillRoute(FAutomationTestBase& Test, URailwayTrackGeometryDefinition& Asset, const URailwayTurnoutDefinition& Definition, int32 Turnouts)
{
	for (int32 I = 0; I < Turnouts; ++I)
	{
		auto Place = MakePlace(0);
		Place.PositionMeters = {200. * (I % 40), 200. * (I / 40)};
		AddConnectedTurnout(Test, Asset, Definition, I % 2 ? ERailwayTurnoutHand::Left : ERailwayTurnoutHand::Right, Place);
	}
	Asset.MarkChanged();
}

/** Best of three, in milliseconds. */
double Milliseconds(TFunctionRef<void()> Work)
{
	double Best = TNumericLimits<double>::Max();
	for (int32 I = 0; I < 3; ++I)
	{
		const double Start = FPlatformTime::Seconds();
		Work();
		Best = FMath::Min(Best, (FPlatformTime::Seconds() - Start) * 1000);
	}
	return Best;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayTurnoutScaleTest, "Railway.Editor.Turnouts.Scale", RailwayTrackTest::TestFlags)
bool FRailwayTurnoutScaleTest::RunTest(const FString&)
{
	using namespace RailwayTurnoutTest;
	FBench Bench(*this);
	const TStrongObjectPtr<URailwayTurnoutDefinition> D(MakeDefinition());
	for (const int32 Turnouts : {50, 200, 800})
	{
		const TStrongObjectPtr<URailwayTrackGeometryDefinition> Asset(MakeAsset(Bench.Test.Route.Get()));
		FillRoute(*this, *Asset, *D, Turnouts);
		Editing().Reread();
		TestEqual(TEXT("Tracks"), Editing().Tracks().Num(), 3 * Turnouts);
		const URailwayTrackGeometryDefinition* Assets[] = {Asset.Get()};
		const double OneAsset = Milliseconds([&] { TArray<FText> Errors; TestTrue(TEXT("Valid"), Asset->Validate(Errors)); });
		int32 Found = 0;
		const double Joints = Milliseconds([&]
		{
			Found = 0;
			for (const auto& Track : Asset->Tracks)
				for (const auto End : {ERailwayTrackEnd::Start, ERailwayTrackEnd::End}) Found += JointAt(Assets, {Track.Data.SegmentId, End}).IsSet();
		});
		TestEqual(TEXT("Joints"), Found, 3 * Turnouts);
		int32 Indexed = 0;
		const double Index = Milliseconds([&]
		{
			Indexed = 0;
			const FRailwayJointIndex All(Assets);
			for (const auto& Track : Asset->Tracks)
				for (const auto End : {ERailwayTrackEnd::Start, ERailwayTrackEnd::End}) Indexed += All.Find({Track.Data.SegmentId, End}) != nullptr;
		});
		TestEqual(TEXT("Joints of the index"), Indexed, Found);
		const double Pairs = Milliseconds([&] { Editing().OpenPairs(); });
		int32 Errors = 0;
		const double Route = Milliseconds([&]
		{
			TArray<FRailwayEditorIssue> Issues;
			Editing().Validate(Issues);
			Errors = Issues.FilterByPredicate([](const auto& I) { return I.Severity == ERailwayIssueSeverity::Error; }).Num();
		});
		TestEqual(TEXT("No errors"), Errors, 0);
		const FString Line = FString::Printf(TEXT("SCALE turnouts=%d tracks=%d joints=%d: asset %.2f ms, JointAt for all track ends %.3f ms, the same with the index %.3f ms, OpenPairs %.3f ms, whole route %.2f ms"), Turnouts, 3 * Turnouts, 3 * Turnouts, OneAsset, Joints, Index, Pairs, Route);
		AddInfo(Line);
		UE_LOG(LogTemp, Display, TEXT("%s"), *Line);
		Asset->Route.Reset();
		Editing().Reread();
	}
	return true;
}
#endif
