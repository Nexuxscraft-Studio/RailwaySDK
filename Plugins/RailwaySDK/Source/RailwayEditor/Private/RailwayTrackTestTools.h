#pragma once

#if WITH_DEV_AUTOMATION_TESTS
#include "Editor/TransBuffer.h"
#include "EngineUtils.h"
#include "RailwayEditorTestTools.h"
#include "RailwayTrackConstruction.h"
#include "RailwayTrackLaying.h"
#include "RailwayTrackProperties.h"
#include "RailwayTrackSettings.h"
#include "Serialization/ObjectReader.h"
#include "RenderUnreal/RailwayTrackActor.h"
#include "Serialization/ObjectWriter.h"

namespace RailwayTrackTest
{
constexpr auto TestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter;

/** Known values for a test; the values of the user come back afterwards. */
struct FSettings
{
	TArray<uint8> Before;
	URailwayTrackSettings& S = URailwayTrackSettings::Get();
	FSettings()
	{
		Values(true);
		for (TFieldIterator<FProperty> It(S.GetClass(), EFieldIterationFlags::None); It; ++It) It->ClearValue_InContainer(&S);
		S.Geometry = ERailwayLayGeometry::Straight;
		S.Side = ERailwayLaySide::Mouse;
		S.RadiusMode = ERailwayLayRadius::Fixed;
		S.LengthMode = ERailwayLayLength::Mouse;
		S.HeightMode = ERailwayLayHeight::Gradient;
		S.ParallelSide = ERailwayParallelSide::Right;
		S.Connect = ERailwayConnectMode::Auto;
		S.SelectUnit = ERailwaySelectUnit::Segment;
		S.RadiusMeters = 300;
		S.LengthMeters = 50;
		S.ArcAngleDegrees = 30;
		S.TransitionMeters = 30;
		S.StartDirectionDegrees = 90;
		S.VerticalRadiusMeters = 1000;
		S.GaugeMillimeters = 1000;
		S.ParallelCount = 1;
		S.ParallelSpacingMeters = 4;
		S.bProfileShowSuggest = S.bProfileShowView = true;
		S.bSnapEndpoint = S.bSnapDirection = S.bSnapGradient = S.bAutoTransitions = S.bGaugeFromRoute = true;
		S.SnapDistanceMeters = 3;
		S.GridMeters = S.RadiusStep = 5;
		S.GradientStep = 1;
		S.ElevationStep = 0.1;
		S.Hold = ERailwayHold::Start;
		S.ChangeHeights = ERailwayChangeHeights::KeepHeights;
		S.bTransitionsFollow = S.bProfileTerrain = true;
		S.NewVerticalCurveMeters = 30;
		S.VerticalExaggeration = 10;
		S.ProfileSideMeters = 5;
	}
	~FSettings()
	{
		Values(false);
		S.Changed();
	}
	void Values(bool bRead)
	{
		if (bRead)
		{
			FObjectWriter Writer(Before);
			S.GetClass()->SerializeTaggedProperties(Writer, reinterpret_cast<uint8*>(&S), nullptr, nullptr);
		}
		else
		{
			FObjectReader Reader(Before);
			S.GetClass()->SerializeTaggedProperties(Reader, reinterpret_cast<uint8*>(&S), S.GetClass(), nullptr);
		}
	}
};

inline URailwayTrackEditing& Editing() { return *URailwayTrackEditing::Get(); }
inline int32 UndoSteps() { return GEditor->Trans->GetQueueLength() - CastChecked<UTransBuffer>(GEditor->Trans)->GetUndoCount(); }

/** Content of all geometry assets of the route, for comparing before and after. */
inline FString Dump()
{
	FString Text;
	for (const auto& Asset : Editing().Assets())
		for (const FName Name : {FName("Tracks"), FName("Connections")})
			if (const auto* P = Asset->GetClass()->FindPropertyByName(Name)) P->ExportText_InContainer(0, Text, Asset.Get(), Asset.Get(), Asset.Get(), PPF_None);
	// The text export of Unreal has only six decimals.
	for (const auto& Asset : Editing().Assets())
		for (const auto& Track : Asset->Tracks)
			for (TPropertyValueIterator<const FDoubleProperty> It(FRailwayStoredTrack::StaticStruct(), &Track); It; ++It)
				Text += FString::Printf(TEXT(" %.17g"), *static_cast<const double*>(It.Value()));
	return Text;
}

/** Lays like a user: aim, then click. */
struct FHand
{
	FAutomationTestBase& Test;
	FRailwayTrackLaying Lay{Editing()};
	bool Click(double X, double Y, bool bExpected = true)
	{
		FText Error;
		Lay.SetTarget(FVector2D(X, Y));
		const bool bDone = Lay.Click(Error);
		Test.TestEqual(FString::Printf(TEXT("Click at %.1f, %.1f %s"), X, Y, *Error.ToString()), bDone, bExpected);
		Test.TestTrue(TEXT("A refusal has a reason"), bDone || !Error.IsEmpty());
		return bDone;
	}
	bool Says(ERailwayIssueSeverity Severity, const TCHAR* Part) const
	{
		return Lay.Preview().Messages.ContainsByPredicate([&](const auto& M) { return M.Severity == Severity && M.Text.ToString().Contains(Part); });
	}
};

/** Route in memory, 1000 mm, origin at 200 m. */
/** Groups of Route Properties that are closed at first are open, as after a click of the user. The editor remembers that, so it comes back. */
struct FOpenGroups
{
	TArray<TPair<FString, TOptional<bool>>> Before;
	FOpenGroups()
	{
		for (const TCHAR* Group : {TEXT("Selection"), TEXT("Construction"), TEXT("Geometry"), TEXT("Height"), TEXT("Cant"), TEXT("Connections"), TEXT("Advanced")})
		{
			const FString Key = FString(TEXT("RailwayTrackProperties.")) + Group;
			bool bOpen = false;
			Before.Add({Key, GConfig->GetBool(TEXT("DetailCategories"), *Key, bOpen, GEditorPerProjectIni) ? TOptional<bool>(bOpen) : TOptional<bool>()});
			GConfig->SetBool(TEXT("DetailCategories"), *Key, true, GEditorPerProjectIni);
		}
	}
	/** Rows outside of the visible part of a list do not exist, so a low window needs the others closed. For panels that are opened after this. */
	void Only(const TCHAR* Group) const { for (const auto& One : Before) GConfig->SetBool(TEXT("DetailCategories"), *One.Key, One.Key.EndsWith(FString(TEXT(".")) + Group), GEditorPerProjectIni); }
	~FOpenGroups()
	{
		for (const auto& One : Before)
			if (One.Value) GConfig->SetBool(TEXT("DetailCategories"), *One.Key, *One.Value, GEditorPerProjectIni);
			else GConfig->RemoveKey(TEXT("DetailCategories"), *One.Key, GEditorPerProjectIni);
	}
};
struct FBench
{
	RailwayEditorTest::FTestRoute Test;
	FSettings Settings;
	URailwayTrackSettings& S = Settings.S;
	explicit FBench(FAutomationTestBase& T)
	{
		Test.Route->DefaultGaugeMeters = 1;
		Test.Place();
		FText Error;
		T.TestTrue(TEXT("Route opens"), URailwayEditorSubsystem::Get()->OpenRoute(Test.Route.Get(), Error));
		T.AddInfo(Error.ToString());
	}
	int32 Actors() const
	{
		int32 Count = 0;
		for (TActorIterator<ARailwayTrackActor> It(Test.World); It; ++It) ++Count;
		return Count;
	}
};
/** Like the field Track Construction for these selected items: both objects get the value, then each of them its event. Returns what the field shows. */
inline TArray<TStrongObjectPtr<URailwayConstructionChoice>> ChooseConstruction(const TArray<FRailwaySelectionItem>& Items, const TSoftObjectPtr<URailwayTrackVisualDefinition>& Visual)
{
	TArray<TStrongObjectPtr<URailwayConstructionChoice>> Pair;
	TArray<const UObject*> Objects;
	for (int32 I = 0; I < 2; ++I)
	{
		Pair.Emplace_GetRef(NewObject<URailwayConstructionChoice>())->Items = Items;
		Objects.Add(Pair[I].Get());
	}
	URailwayConstructionChoice::Read(Pair, RailwayTrackConstruction::Find(Items));
	auto* Property = URailwayConstructionChoice::StaticClass()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(URailwayConstructionChoice, Visual));
	for (const auto& One : Pair) One->PreEditChange(Property);
	for (const auto& One : Pair) One->Visual = Visual;
	for (const auto& One : Pair)
	{
		FPropertyChangedEvent Event(Property, EPropertyChangeType::ValueSet, Objects);
		One->PostEditChangeProperty(Event);
	}
	return Pair;
}
inline bool Undo() { return GEditor->UndoTransaction(); }
inline bool Redo() { return GEditor->RedoTransaction(); }
inline bool HasTrackIssue(FName Code)
{
	TArray<FRailwayEditorIssue> Issues;
	Editing().Validate(Issues);
	return Issues.ContainsByPredicate([Code](const auto& I) { return I.Code == Code; });
}
}
#endif
