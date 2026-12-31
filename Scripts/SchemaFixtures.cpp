// Test files of the stored formats, and the look at newer files in an older SDK. Not part of the plugin.
//
// Copy this file to Plugins/RailwaySDK/Source/RailwayEditor/Private/ of a build of the commit that has to write or read the
// files, compile it, and run one of these tests with NullRHI and -SchemaFolder=<folder>:
//   RailwaySchema.Write   writes TrackSchema2.uasset, TurnoutSchema1.uasset, TurnoutSchema1Empty.uasset and a text with every
//                         value for each of them. Written for commit 1c00531 (Build 006.10, tracks schema 2, turnouts schema 1).
//   RailwaySchema.Read    opens Newer*.uasset of that folder and reports what this SDK sees and allows. Writes only copies.
// All dimensions are synthetic.
#include "RailwayTrackTestTools.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/ScopeExit.h"
#include "RailwayDefinitions.h"
#include "TrackUnreal/RailwayTrackConversion.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"
#include "UObject/StrongObjectPtr.h"

namespace RailwaySchemaFixture
{
using namespace Railway::Track;

// The same text is made by RailwayStoredValues.h in the tests of the SDK. Keep both equal.
void Describe(const FProperty* Property, const void* Value, const FString& Path, TArray<FString>& Out)
{
	if (const auto* Array = CastField<FArrayProperty>(Property))
	{
		FScriptArrayHelper Helper(Array, Value);
		Out.Add(FString::Printf(TEXT("%s.Num=%d"), *Path, Helper.Num()));
		for (int32 I = 0; I < Helper.Num(); ++I) Describe(Array->Inner, Helper.GetRawPtr(I), FString::Printf(TEXT("%s[%d]"), *Path, I), Out);
	}
	else if (const auto* Struct = CastField<FStructProperty>(Property); Struct && Struct->Struct != TBaseStructure<FGuid>::Get())
	{
		for (TFieldIterator<FProperty> It(Struct->Struct); It; ++It) Describe(*It, It->ContainerPtrToValuePtr<void>(Value), Path + TEXT(".") + It->GetName(), Out);
	}
	else if (const auto* Double = CastField<FDoubleProperty>(Property))
	{
		const double Number = Double->GetPropertyValue(Value);
		uint64 Bits;
		FMemory::Memcpy(&Bits, &Number, sizeof(Bits));
		Out.Add(FString::Printf(TEXT("%s=%016llx %.17g"), *Path, Bits, Number));
	}
	else if (const auto* Text = CastField<FTextProperty>(Property)) Out.Add(Path + TEXT("=") + Text->GetPropertyValue(Value).ToString());
	else
	{
		FString String;
		Property->ExportTextItem_Direct(String, Value, nullptr, nullptr, PPF_None);
		Out.Add(Path + TEXT("=") + String);
	}
}

TArray<FString> Describe(const URailwayDefinition& Asset)
{
	TArray<FString> Out;
	for (TFieldIterator<FProperty> It(Asset.GetClass()); It; ++It)
		if (!It->HasAnyPropertyFlags(CPF_Transient) && It->GetOwnerClass()->IsChildOf(URailwayDefinition::StaticClass()))
			Describe(*It, It->ContainerPtrToValuePtr<void>(&Asset), It->GetName(), Out);
	if (const auto* Tracks = Cast<URailwayTrackGeometryDefinition>(&Asset))
		for (const auto& Stored : Tracks->Tracks)
		{
			FString Error;
			const auto Track = URailwayTrackGeometryDefinition::BuildTrack(Stored.Data, Error);
			const FString Name = TEXT("Evaluated ") + Stored.Data.SegmentId.ToString();
			if (!Track) { Out.Add(Name + TEXT(": ") + Error); continue; }
			for (int32 I = 0; I <= 100; ++I)
			{
				const auto Frame = Track->EvaluateTrackFrame(FStation(Track->GetHorizontalLength() * I / 100)).Value;
				uint64 Bits[6];
				const double Values[6] = {Frame.ReferencePoint.X, Frame.ReferencePoint.Y, Frame.ReferencePoint.Z, Frame.Basis.R.X, Frame.Basis.R.Y, Frame.Basis.R.Z};
				FMemory::Memcpy(Bits, Values, sizeof(Bits));
				Out.Add(FString::Printf(TEXT("%s %d=%016llx %016llx %016llx %016llx %016llx %016llx"), *Name, I, Bits[0], Bits[1], Bits[2], Bits[3], Bits[4], Bits[5]));
			}
		}
	return Out;
}

FString Folder()
{
	FString Result;
	FParse::Value(FCommandLine::Get(), TEXT("SchemaFolder="), Result);
	return Result;
}

FGuid Id(uint32 Number) { return FGuid(0x51E70000, 0x00074003, 0, Number); }

template<class T>
T* Make(const TCHAR* Name)
{
	auto* Asset = NewObject<T>(CreatePackage(*(FString(TEXT("/Game/RailwaySchemaFixture/")) + Name)), Name, RF_Public | RF_Standalone);
	Asset->DefinitionId = FName(FString(TEXT("SYNTH_")) + Name);
	Asset->DisplayName = FText::AsCultureInvariant(FString(TEXT("Synthetic ")) + Name);
	return Asset;
}

bool Save(FAutomationTestBase& Test, URailwayDefinition* Asset)
{
	const FString File = Folder() / Asset->GetName();
	FSavePackageArgs Args;
	Args.TopLevelFlags = RF_Public | RF_Standalone;
	return Test.TestTrue(TEXT("Save"), UPackage::SavePackage(Asset->GetPackage(), Asset, *(File + TEXT(".uasset")), Args))
		&& Test.TestTrue(TEXT("Values"), FFileHelper::SaveStringToFile(FString::Join(Describe(*Asset), TEXT("\n")) + TEXT("\n"), *(File + TEXT(".txt")), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM));
}

FRailwayStoredTrack& AddTrack(URailwayTrackGeometryDefinition& Asset, const TCHAR* Name, FVector2D Start, double Heading)
{
	auto& Track = Asset.Tracks.AddDefaulted_GetRef();
	Track.DisplayName = FText::AsCultureInvariant(FString(TEXT("Track ")) + Name);
	Track.Data.SegmentId = FName(FString(TEXT("trk_SYNTH_")) + Name);
	Track.Data.GaugeMeters = 1;
	Track.Data.CantReferenceWidthMeters = 1.065;
	Track.Data.GaugeMeasurementDepthMeters = 0.014;
	Track.Data.StartPositionMeters = Start;
	Track.Data.StartHeadingRadians = Heading;
	return Track;
}

void AddElement(FRailwayStoredTrack& Track, uint32 Number, ERailwayHorizontalElementType Type, double Length, double K0, double K1)
{
	auto& E = Track.Data.HorizontalElements.AddDefaulted_GetRef();
	E.ElementId = Id(Number);
	E.Type = Type;
	E.LengthMeters = Length;
	E.StartCurvaturePerMeter = K0;
	E.EndCurvaturePerMeter = K1;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwaySchemaWrite, "RailwaySchema.Write", RailwayTrackTest::TestFlags)
bool FRailwaySchemaWrite::RunTest(const FString&)
{
	using namespace RailwaySchemaFixture;
	if (!TestFalse(TEXT("-SchemaFolder is given"), Folder().IsEmpty())) return false;
	AddExpectedMessagePlain(TEXT("cannot resolve"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, -1);
	using EType = ERailwayHorizontalElementType;
	const auto Visual = [](const TCHAR* Name) { return TSoftObjectPtr<URailwayTrackVisualDefinition>(FSoftObjectPath(FString::Printf(TEXT("/Game/RailwaySchemaFixture/%s.%s"), Name, Name))); };

	auto* Tracks = Make<URailwayTrackGeometryDefinition>(TEXT("TrackSchema2"));
	Tracks->Route = TSoftObjectPtr<URailwayRouteDefinition>(FSoftObjectPath(TEXT("/Game/RailwaySchemaFixture/Route.Route")));
	Tracks->Network = TSoftObjectPtr<URailwayTrackNetworkDefinition>(FSoftObjectPath(TEXT("/Game/RailwaySchemaFixture/Network.Network")));
	Tracks->Basis.Add({TEXT("Synthetic"), TEXT("MIT"), TEXT("Nobody"), TEXT("2026-12-30")});
	{
		// Every kind of element, a gradient with a vertical curve, cant with ramps.
		auto& A = AddTrack(*Tracks, TEXT("A"), {1000.0 / 3, -200.0 / 7}, 0.7);
		AddElement(A, 1, EType::Straight, 100.0 / 3, 0, 0);
		AddElement(A, 2, EType::Clothoid, 30, 0, 1.0 / 180);
		AddElement(A, 3, EType::Arc, 61.7, 1.0 / 180, 1.0 / 180);
		AddElement(A, 4, EType::Clothoid, 30, 1.0 / 180, 0);
		AddElement(A, 5, EType::Straight, 45.1, 0, 0);
		const double L = 100.0 / 3 + 30 + 61.7 + 30 + 45.1;
		A.Data.ProfilePoints = {{0, 12.3, 0}, {80, 13.1, 24}, {L, 13.1 + (L - 80) * 0.025, 0}};
		const double C = 100.0 / 3;
		A.Data.CantPoints = {{0, 0}, {C, 0}, {C + 30, -0.04}, {C + 91.7, -0.04}, {C + 121.7, 0}, {L, 0}};
		A.Data.Track = TSoftObjectPtr<URailwayTrackDefinition>(FSoftObjectPath(TEXT("/Game/RailwaySchemaFixture/Track.Track")));
		A.Data.Rule = TSoftObjectPtr<URailwayTrackRuleDefinition>(FSoftObjectPath(TEXT("/Game/RailwaySchemaFixture/Rule.Rule")));
		A.Visual = Visual(TEXT("Wood"));
		A.VisualChanges.SetNum(2);
		A.VisualChanges[0].StationMeters = 100.0 / 7;
		A.VisualChanges[0].Visual = Visual(TEXT("Steel"));
		A.VisualChanges[1].StationMeters = 120;
		A.VisualChanges[1].Visual = Visual(TEXT("Wood"));
		A.VisualChanges[1].BlendMeters = 7.7;
		A.Sections.SetNum(2);
		for (int32 I = 0; I < 2; ++I)
		{
			A.Sections[I].SectionId = Id(100 + I);
			A.Sections[I].DisplayName = FText::AsCultureInvariant(FString::Printf(TEXT("Section %d"), I));
			A.Sections[I].FirstElement = Id(I ? 4 : 1);
			A.Sections[I].LastElement = Id(I ? 5 : 3);
		}
		A.ParallelGroup = Id(200);
		A.ParallelOffsetMeters = -4.5;
	}
	FString Error;
	const auto BuiltA = URailwayTrackGeometryDefinition::BuildTrack(Tracks->Tracks[0].Data, Error);
	if (!TestTrue(TEXT("Track A ") + Error, bool(BuiltA))) return false;
	{
		// End to start, with the same gradient.
		const auto End = Railway::Edit::EndOf(*BuiltA, false);
		const double Z = Tracks->Tracks[0].Data.ProfilePoints.Last().ElevationMeters;
		auto& B = AddTrack(*Tracks, TEXT("B"), {End.Position.X, End.Position.Y}, End.Heading);
		AddElement(B, 6, EType::Straight, 25, 0, 0);
		B.Data.ProfilePoints = {{0, Z, 0}, {25, Z + 25 * 0.025, 0}};
		B.Data.CantPoints = {{0, 0}, {25, 0}};
		// Start to start: the other direction.
		auto& C = AddTrack(*Tracks, TEXT("C"), Tracks->Tracks[0].Data.StartPositionMeters, 0.7 - K_Pi);
		AddElement(C, 7, EType::Straight, 40, 0, 0);
		C.Data.ProfilePoints = {{0, 12.3, 0}, {40, 12.3 - 40 * 0.01, 0}};
		C.Data.CantPoints = {{0, 0}, {40, 0}};
		// Not connected; pivot at the low rail and constant cant.
		auto& D = AddTrack(*Tracks, TEXT("D"), {-100000.125, 50000.0625}, -2);
		AddElement(D, 8, EType::Arc, 50, -1.0 / 90, -1.0 / 90);
		D.Data.CantPivot = ERailwayCantPivot::LowRail;
		D.Data.ProfilePoints = {{0, -3, 0}, {50, -3, 0}};
		D.Data.CantPoints = {{0, 0.03}, {50, 0.03}};
	}
	Tracks->Connections.SetNum(2);
	auto& AB = Tracks->Connections[0];
	AB.ConnectionId = Id(300);
	AB.TrackA = TEXT("trk_SYNTH_A");
	AB.EndA = ERailwayTrackEnd::End;
	AB.TrackB = TEXT("trk_SYNTH_B");
	AB.EndB = ERailwayTrackEnd::Start;
	auto& CA = Tracks->Connections[1];
	CA.ConnectionId = Id(301);
	CA.TrackA = TEXT("trk_SYNTH_C");
	CA.EndA = ERailwayTrackEnd::Start;
	CA.TrackB = TEXT("trk_SYNTH_A");
	CA.EndB = ERailwayTrackEnd::Start;
	TArray<FText> Errors;
	TestTrue(TEXT("Tracks are valid"), Tracks->Validate(Errors));
	for (const auto& E : Errors) AddError(E.ToString());
	Save(*this, Tracks);

	auto* Turnout = Make<URailwayTurnoutDefinition>(TEXT("TurnoutSchema1"));
	const auto Set = [Turnout](const TCHAR* Name, double Value) { CastFieldChecked<FDoubleProperty>(Turnout->GetClass()->FindPropertyByName(Name))->SetPropertyValue_InContainer(Turnout, Value); };
	CastFieldChecked<FNameProperty>(Turnout->GetClass()->FindPropertyByName(TEXT("TurnoutType")))->SetPropertyValue_InContainer(Turnout, TEXT("SYNTH simple"));
	Set(TEXT("LengthMeters"), 61.0 / 3);
	Set(TEXT("RadiusMeters"), 300.0 / 7);
	Set(TEXT("AngleRadians"), 0.1 + 0.02);
	TestTrue(TEXT("Turnout is valid"), Turnout->Validate(Errors));
	Save(*this, Turnout);
	AddExpectedMessagePlain(TEXT("[AssetLog]"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, -1); // the empty one is not valid
	Save(*this, Make<URailwayTurnoutDefinition>(TEXT("TurnoutSchema1Empty")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwaySchemaRead, "RailwaySchema.Read", RailwayTrackTest::TestFlags)
bool FRailwaySchemaRead::RunTest(const FString&)
{
	using namespace RailwaySchemaFixture;
	using namespace RailwayTrackTest;
	TArray<FString> Files;
	IFileManager::Get().FindFiles(Files, *(Folder() / TEXT("Newer*.uasset")), true, false);
	if (!TestFalse(TEXT("Files in -SchemaFolder"), Files.IsEmpty())) return false;
	AddExpectedMessagePlain(TEXT("cannot resolve"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, -1);
	AddExpectedMessagePlain(TEXT("[AssetLog]"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, -1); // checks while saving
	const FString Copies = FPaths::ConvertRelativePathToFull(FPaths::AutomationTransientDir() / TEXT("RailwaySchemaRead") / FGuid::NewGuid().ToString()) + TEXT("/"), Mount = TEXT("/RailwaySchemaRead/");
	FPackageName::RegisterMountPoint(Mount, Copies);
	ON_SCOPE_EXIT { FPackageName::UnRegisterMountPoint(Mount, Copies); };
	FBench Bench(*this);
	for (const FString& File : Files)
	{
		const FString Name = FPaths::GetBaseFilename(File);
		IFileManager::Get().Copy(*(Copies / File), *(Folder() / File));
		UPackage* Package = LoadPackage(nullptr, *(Mount + Name), LOAD_None);
		if (!TestNotNull(Name + TEXT(" loads"), Package)) continue;
		URailwayDefinition* Asset = nullptr;
		ForEachObjectWithPackage(Package, [&](UObject* Object) { Asset = Cast<URailwayDefinition>(Object); return !Asset; }, EGetObjectsFlags::None);
		if (!TestNotNull(Name + TEXT(" has an asset"), Asset)) continue;
		const TStrongObjectPtr<URailwayDefinition> Keep(Asset);
		FFileHelper::SaveStringToFile(FString::Join(Describe(*Asset), TEXT("\n")) + TEXT("\n"), *(Folder() / Name + TEXT("_seen.txt")), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
		TArray<FText> Errors;
		const bool bValid = Asset->Validate(Errors);
		AddInfo(FString::Printf(TEXT("%s: SchemaVersion %d, this SDK knows %d, valid: %d"), *Name, Asset->SchemaVersion, Asset->GetCurrentSchemaVersion(), bValid));
		for (const auto& E : Errors) AddInfo(Name + TEXT(": ") + E.ToString());
		TestFalse(Name + TEXT(" is reported as not valid"), bValid);
		if (auto* Tracks = Cast<URailwayTrackGeometryDefinition>(Asset))
		{
			const auto Route = Tracks->Route;
			Tracks->Route = Bench.Test.Route.Get();
			URailwayEditorSubsystem::Get()->Refresh();
			Editing().Reread();
			FText Why;
			TestEqual(Name + TEXT(": tracks are shown"), Editing().Tracks().Num(), Tracks->Tracks.Num());
			TestFalse(Name + TEXT(": change refused"), Editing().CanEdit(Why));
			AddInfo(Name + TEXT(": ") + Why.ToString());
			Tracks->Route = Route;
			Editing().Reread();
		}
		// What is lost if somebody saves it in the asset window of this SDK all the same.
		FSavePackageArgs Args;
		Args.TopLevelFlags = RF_Public | RF_Standalone;
		ResetLoaders(Package);
		TestTrue(Name + TEXT(" can be saved by hand"), UPackage::SavePackage(Package, nullptr, *(Folder() / TEXT("Resaved_") + File), Args));
	}
	return true;
}
#endif
