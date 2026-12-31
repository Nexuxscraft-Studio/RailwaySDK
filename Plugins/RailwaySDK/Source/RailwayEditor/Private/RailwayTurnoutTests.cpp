#include "RailwayTurnoutTestTools.h"
#include "UObject/EditorObjectVersion.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Interfaces/IPluginManager.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/ScopeExit.h"
#include "RailwayVisualDefinitions.h"
#include "RenderGeometry/RailProfile.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"

namespace RailwayTurnoutTest
{
/** Folder that is mounted for the duration of a test. */
struct FFiles
{
	FAutomationTestBase& Test;
	FString Folder, Mount;
	TArray<TStrongObjectPtr<UPackage>> Loaded;

	explicit FFiles(FAutomationTestBase& InTest) : Test(InTest)
	{
		const FString Id = FGuid::NewGuid().ToString();
		Folder = FPaths::ConvertRelativePathToFull(FPaths::AutomationTransientDir() / TEXT("RailwayTurnoutFiles") / Id) + TEXT("/");
		Mount = TEXT("/RailwayTurnoutFiles_") + Id + TEXT("/");
		FPackageName::RegisterMountPoint(Mount, Folder);
	}
	~FFiles()
	{
		for (const auto& Package : Loaded) ResetLoaders(Package.Get());
		FPackageName::UnRegisterMountPoint(Mount, Folder);
		IFileManager::Get().DeleteDirectory(*Folder, false, true);
	}
	FString File(const TCHAR* Name) const { return Folder / Name + TEXT(".uasset"); }
	/** The only asset of a file. */
	template<class T>
	T* Load(const TCHAR* Name)
	{
		UPackage* Package = LoadPackage(nullptr, *(Mount + Name), LOAD_None);
		if (!Test.TestNotNull(FString(Name) + TEXT(" loads"), Package)) return nullptr;
		Loaded.Emplace(Package);
		T* Asset = nullptr;
		ForEachObjectWithPackage(Package, [&](UObject* Object) { Asset = Cast<T>(Object); return !Asset; }, EGetObjectsFlags::None);
		Test.TestNotNull(FString(Name) + TEXT(" has the asset"), Asset);
		return Asset;
	}
	template<class T>
	T* LoadCopy(const FString& Source, const TCHAR* Name)
	{
		return Test.TestTrue(TEXT("Copy the file (Git LFS content must be present)"), IFileManager::Get().Copy(*File(Name), *Source) == COPY_OK) ? Load<T>(Name) : nullptr;
	}
	/** Under another name, so that loading makes a new object. */
	bool Save(UObject* Asset, const TCHAR* Name)
	{
		FSavePackageArgs Args;
		Args.TopLevelFlags = RF_Public | RF_Standalone;
		return Test.TestTrue(TEXT("Save"), UPackage::SavePackage(Asset->GetPackage(), nullptr, *File(Name), Args));
	}
};

FString Fixture(const TCHAR* Name) { return IPluginManager::Get().FindPlugin(TEXT("RailwaySDK"))->GetBaseDir() / TEXT("Tests") / Name; }

FRailwayStoredTurnout Make(FAutomationTestBase& Test, const URailwayTurnoutDefinition& D, ERailwayTurnoutHand Hand, const FTurnoutPlace& Place)
{
	FRailwayStoredTurnout T;
	FRailwayFindings F;
	Test.TestTrue(TEXT("Make a turnout"), MakeStoredTurnout(D, Hand, Place, T, F));
	for (const auto& I : F.Items) Test.AddInfo(I.Message.ToString());
	return T;
}
}

/** Files that Build 006.10 has really saved. Every value must be there, bit by bit, and nothing may be written. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayTurnoutOldTracksTest, "Railway.Editor.Turnouts.OldTracks", RailwayTrackTest::TestFlags)
bool FRailwayTurnoutOldTracksTest::RunTest(const FString&)
{
	using namespace RailwayTurnoutTest;
	AddExpectedMessagePlain(TEXT("cannot resolve"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, -1); // the references lead nowhere on purpose
	FBench Bench(*this);
	FFiles Files(*this);
	const FString Source = Fixture(TEXT("TrackSchema/TrackSchema2.uasset"));
	auto* Asset = Files.LoadCopy<URailwayTrackGeometryDefinition>(Source, TEXT("Old"));
	if (!Asset) return false;
	const TStrongObjectPtr<URailwayTrackGeometryDefinition> Keep(Asset);

	TArray<FString> Expected;
	if (!TestTrue(TEXT("Values of the old file"), FFileHelper::LoadFileToStringArray(Expected, *Fixture(TEXT("TrackSchema/TrackSchema2.txt"))) && Expected.Num() > 500)) return false;
	Expected.RemoveAll([](const FString& Line) { return Line.IsEmpty(); });
	TArray<FString> Now = Describe(*Asset);
	TestTrue(TEXT("Old schema in the file, current one in memory"), Expected.Remove(TEXT("SchemaVersion=2")) == 1 && Now.Remove(TEXT("SchemaVersion=3")) == 1);
	TestTrue(TEXT("No turnouts"), Now.Remove(TEXT("Turnouts.Num=0")) == 1 && Now.Remove(TEXT("TurnoutConnections.Num=0")) == 1);
	TestEqual(TEXT("Number of values"), Now.Num(), Expected.Num());
	for (int32 I = 0; I < FMath::Min(Now.Num(), Expected.Num()); ++I)
		if (Now[I] != Expected[I]) AddError(FString::Printf(TEXT("Changed: %s, before %s"), *Now[I], *Expected[I]));
	TArray<FText> Errors;
	TestTrue(TEXT("Valid"), Asset->Validate(Errors));
	for (const auto& E : Errors) AddError(E.ToString());
	TestTrue(TEXT("Loading changes neither asset nor file"), !Asset->GetPackage()->IsDirty() && FMD5Hash::HashFile(*Files.File(TEXT("Old"))) == FMD5Hash::HashFile(*Source));

	// The new question gives the old answers.
	Asset->Route = Bench.Test.Route.Get();
	Asset->SetFlags(RF_Transactional);
	URailwayEditorSubsystem::Get()->Refresh();
	Editing().Reread();
	TestEqual(TEXT("The editor shows the tracks"), Editing().Tracks().Num(), 4);
	const URailwayTrackGeometryDefinition* Assets[] = {Asset};
	int32 Found = 0;
	for (const auto& Track : Asset->Tracks)
		for (const auto End : {ERailwayTrackEnd::Start, ERailwayTrackEnd::End})
		{
			const auto* Old = Editing().ConnectionAt({Track.Data.SegmentId, End});
			const auto New = JointAt(Assets, {Track.Data.SegmentId, End});
			if (!TestEqual(TEXT("JointAt and ConnectionAt agree"), New.IsSet(), Old != nullptr) || !Old) continue;
			++Found;
			TestTrue(TEXT("Same partner"), New->ConnectionId == Old->ConnectionId && !New->Partner.IsPort() && Old->Has(New->Partner.Track, New->Partner.End) && !(New->Partner == FRailwayJointEnd(Track.Data.SegmentId, End)));
		}
	TestEqual(TEXT("Two connections with two ends"), Found, 4);

	// A route without turnouts can be changed as before.
	FText Why;
	TestTrue(TEXT("Changing is allowed"), Editing().CanEdit(Why));
	const FString Before = Dump();
	TestTrue(TEXT("Split"), Editing().Split(TEXT("trk_SYNTH_D"), 20, Why));
	TestTrue(TEXT("Undo"), Undo() && Dump() == Before);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayTurnoutMigrationTest, "Railway.Editor.Turnouts.Migration", RailwayTrackTest::TestFlags)
bool FRailwayTurnoutMigrationTest::RunTest(const FString&)
{
	using namespace RailwayTurnoutTest;
	AddExpectedMessagePlain(TEXT("[AssetLog]"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, -1);
	FFiles Files(*this);
	const auto Text = [](const TCHAR* Name) { TArray<FString> Lines; FFileHelper::LoadFileToStringArray(Lines, *Fixture(Name)); return Lines; };
	const FString Source = Fixture(TEXT("TurnoutSchema/TurnoutSchema1.uasset"));
	auto* Old = Files.LoadCopy<URailwayTurnoutDefinition>(Source, TEXT("Old"));
	if (!Old) return false;
	const auto Values = Text(TEXT("TurnoutSchema/TurnoutSchema1.txt")), Now = Describe(*Old);
	for (const FString& Line : Values)
	{
		FString Name, Value;
		if (!Line.Split(TEXT("="), &Name, &Value) || Name == TEXT("SchemaVersion")) continue;
		if (Name == TEXT("LengthMeters")) Name = TEXT("LegacyLengthMeters");
		else if (Name == TEXT("TurnoutType")) Name = TEXT("LegacyTypeText");
		TestTrue(TEXT("Kept: ") + Line, Now.Contains(Name + TEXT("=") + Value));
	}
	TestEqual(TEXT("Schema"), Old->SchemaVersion, 2);
	TestTrue(TEXT("Loading changes neither asset nor file"), !Old->GetPackage()->IsDirty() && FMD5Hash::HashFile(*Files.File(TEXT("Old"))) == FMD5Hash::HashFile(*Source));

	// Nothing is invented: everything else has the value of a new asset, and the missing dimensions are named.
	const auto Migrated = [this](const URailwayTurnoutDefinition* Asset, const TSet<FName>& Known)
	{
		for (TFieldIterator<FProperty> It(URailwayTurnoutDefinition::StaticClass(), EFieldIterationFlags::None); It; ++It)
			if (!Known.Contains(It->GetFName()) && It->GetFName() != TEXT("Provenance"))
				TestTrue(TEXT("Not set: ") + It->GetName(), It->Identical_InContainer(Asset, GetDefault<URailwayTurnoutDefinition>()));
		TestFalse(TEXT("The origin is not claimed"), Asset->Provenance.bSynthetic);
		FRailwayFindings F;
		Asset->Check(F);
		for (const TCHAR* Field : {TEXT("GaugeMeters"), TEXT("LeadLengthMeters"), TEXT("ThroughLengthMeters"), TEXT("DivergingLegMeters"), TEXT("BladeLengthMeters"), TEXT("FrogFlangewayMeters")})
			TestTrue(FString(TEXT("Missing: ")) + Field, F.Has(TEXT("NotSet"), Field));
		TestTrue(TEXT("Origin is asked for"), F.Has(TEXT("NoSource"), TEXT("Provenance.Source")));
		FRailwayFindings Layout;
		CheckLayout(*Asset, Layout);
		TestTrue(TEXT("Not calculated is said"), Layout.Num(ERailwayCheckKind::NotChecked) == 1 && Layout.Items.Num() == 1);
		return F;
	};
	const auto Findings = Migrated(Old, {TEXT("RadiusMeters"), TEXT("AngleRadians"), TEXT("LegacyLengthMeters"), TEXT("LegacyTypeText")});
	TestTrue(TEXT("The old length is shown"), Findings.Has(TEXT("Legacy"), TEXT("LegacyLengthMeters")));

	auto* Empty = Files.LoadCopy<URailwayTurnoutDefinition>(Fixture(TEXT("TurnoutSchema/TurnoutSchema1Empty.uasset")), TEXT("Empty"));
	if (!Empty) return false;
	TestFalse(TEXT("No old values, no hint"), Migrated(Empty, {}).Has(TEXT("Legacy")));

	// Saved again, it is a file of schema 2 and nothing is migrated a second time.
	const auto Before = Describe(*Old);
	Old->Provenance.bSynthetic = true;
	if (!Files.Save(Old, TEXT("Again"))) return false;
	const auto* Again = Files.Load<URailwayTurnoutDefinition>(TEXT("Again"));
	if (!Again) return false;
	TestTrue(TEXT("The answer of the user stays"), Again->Provenance.bSynthetic && Again->LegacyTypeText == TEXT("SYNTH simple"));
	Old->Provenance.bSynthetic = false;
	auto After = Describe(*Again);
	for (FString& Line : After) if (Line == TEXT("Provenance.bSynthetic=True")) Line = TEXT("Provenance.bSynthetic=False");
	TestTrue(TEXT("All values"), After == Before);

	// A copy within the package of an old file that is not saved yet. If the file is old in other respects too, for example from an
	// older engine, the engine keeps its versions at the package and answers with them for the copy. The values are migrated already.
	TArray<uint8> Bytes;
	FFileHelper::LoadFileToArray(Bytes, *Source);
	const FGuid Known = FEditorObjectVersion::GUID;
	bool bOlder = false;
	for (int32 I = 0; I + int32(sizeof(FGuid) + sizeof(int32)) <= Bytes.Num() && !bOlder; ++I)
		if (FMemory::Memcmp(&Bytes[I], &Known, sizeof(FGuid)) == 0)
		{
			--Bytes[I + sizeof(FGuid)]; // the version follows its ID
			bOlder = true;
		}
	if (!TestTrue(TEXT("Older file"), bOlder && FFileHelper::SaveArrayToFile(Bytes, *Files.File(TEXT("Copied"))))) return false;
	auto* Loaded = Files.Load<URailwayTurnoutDefinition>(TEXT("Copied"));
	if (!Loaded) return false;
	Loaded->Provenance.bSynthetic = true; // answer of the user
	const TStrongObjectPtr<URailwayTurnoutDefinition> Copy(DuplicateObject(Loaded, Loaded->GetPackage()));
	Copy->ClearFlags(RF_Public | RF_Standalone);
	TestTrue(TEXT("A copy is not migrated again"), Describe(*Copy) == Describe(*Loaded) && Copy->Provenance.bSynthetic && Copy->LegacyLengthMeters != 0);
	return true;
}

/** One definition for both hands: the left turnout is the mirror image, bit by bit where nothing is turned. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayTurnoutHandsTest, "Railway.Editor.Turnouts.Hands", RailwayTrackTest::TestFlags)
bool FRailwayTurnoutHandsTest::RunTest(const FString&)
{
	using namespace RailwayTurnoutTest;
	const TStrongObjectPtr<URailwayTurnoutDefinition> D(MakeDefinition());
	const auto Before = Describe(*D);
	const FTurnoutPlace Flat{{0, 0}, 0, 0, 0, 1.065, 0.014};
	const auto Right = Make(*this, *D, ERailwayTurnoutHand::Right, Flat), Left = Make(*this, *D, ERailwayTurnoutHand::Left, Flat);
	if (!TestTrue(TEXT("Two paths each"), Right.Paths.Num() == 2 && Left.Paths.Num() == 2)) return false;
	TestTrue(TEXT("The definition is not changed"), Describe(*D) == Before && Right.Definition == Left.Definition);
	TestTrue(TEXT("Hand is saved in the turnout"), Right.Hand == ERailwayTurnoutHand::Right && Left.Hand == ERailwayTurnoutHand::Left);
	TSet<FName> Ids{Right.TurnoutId, Left.TurnoutId};
	for (const auto* T : {&Right, &Left})
		for (const auto& P : T->Paths) Ids.Add(P.Data.SegmentId);
	TestEqual(TEXT("Own IDs"), Ids.Num(), 6);
	for (const FName Port : {RailwayTurnoutNames::Toe, RailwayTurnoutNames::Through, RailwayTurnoutNames::Diverging})
	{
		const auto R = PortStates(Right, Port)[0].Leaving, L = PortStates(Left, Port)[0].Leaving;
		TestTrue(TEXT("Mirrored port ") + Port.ToString(), FMath::Abs(R.Position.X - L.Position.X) < 1e-12 && FMath::Abs(R.Position.Y + L.Position.Y) < 1e-12);
		TestTrue(TEXT("Mirrored direction ") + Port.ToString(), FMath::Abs(FMath::Sin(R.Heading) + FMath::Sin(L.Heading)) < 1e-12 && FMath::Abs(FMath::Cos(R.Heading) - FMath::Cos(L.Heading)) < 1e-12);
	}
	// Against the reference values of MATHEMATICS 11.1, + is right.
	const auto End = PortStates(Right, RailwayTurnoutNames::Diverging)[0].Leaving;
	TestTrue(TEXT("Port Diverging"), FMath::Abs(End.Position.X - 20.9136898157228660147) < 1e-11 && FMath::Abs(End.Position.Y - 1.67683407292472965493) < 1e-11);

	FRailwayFindings F;
	const auto LayoutR = CompileStoredTurnout(Right, *D, {}, false, {}, F), LayoutL = CompileStoredTurnout(Left, *D, {}, false, {}, F);
	if (!TestTrue(TEXT("Both have a layout"), LayoutR && LayoutL)) return false;
	TestTrue(TEXT("Frog"), FMath::Abs(LayoutR->Frog.Point.X - 15.3305413156399086053) < 1e-9 && FMath::Abs(LayoutR->Frog.Point.X - LayoutL->Frog.Point.X) < 1e-9 && FMath::Abs(LayoutR->Frog.Point.Y + LayoutL->Frog.Point.Y) < 1e-9);

	// The saved hand and the saved paths must agree.
	auto Wrong = Right;
	Wrong.Hand = ERailwayTurnoutHand::Left;
	FRailwayFindings Bad;
	TestTrue(TEXT("Wrong hand is found"), !ReadStoredTurnout(Wrong, Bad) && Bad.Has(TEXT("HandMismatch"), TEXT("Hand")));
	Wrong.Hand = static_cast<ERailwayTurnoutHand>(2);
	Bad = {};
	TestTrue(TEXT("Unknown hand is not supported"), !ReadStoredTurnout(Wrong, Bad) && Bad.Num(ERailwayCheckKind::Unsupported) == 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayTurnoutConversionTest, "Railway.Editor.Turnouts.Conversion", RailwayTrackTest::TestFlags)
bool FRailwayTurnoutConversionTest::RunTest(const FString&)
{
	using namespace RailwayTurnoutTest;
	using namespace Railway::Turnouts;
	const TStrongObjectPtr<URailwayTurnoutDefinition> D(MakeDefinition());
	D->BladeTopDrop = {0.01, 0.4};
	D->FrogPointDrop = {0.002, 0.3};
	D->CheckRailRaiseMeters = 0.015;
	FTurnoutPathValues V;
	FTurnoutPartValues P;
	FRailwayFindings F;
	if (!TestTrue(TEXT("Values"), ToValues(*D, 0, V, P, F))) return false;
	TestTrue(TEXT("Paths bit by bit"), V.Gauge == 1 && V.LeadLength == 1 && V.Radius == 100 && V.Angle == 0.12 && V.ThroughLength == 20 && V.DivergingLeg == 8);
	TestTrue(TEXT("Blades"), P.HeadWidth == 0.06 && P.TipThickness == 0.003 && P.BladeLength == 5 && P.Throw == 0.1 && P.Heel == EHeelType::Flexible && P.HeelLength == 1 && P.BladeFlangeway == 0.03);
	TestTrue(TEXT("Frog"), P.FrogFlangeway == 0.045 && P.CheckFlangeway == 0.04 && P.FrogBluntWidth == 0.01 && P.FlangewayDepth == 0.04);
	TestTrue(TEXT("Wing rail"), P.WingRail && P.WingRail->LengthAfter == 0.6 && P.WingRail->FlareLength == 0.2 && P.WingRail->FlareWidth == 0.03);
	TestTrue(TEXT("Check rails are not mixed up"), P.CheckRailThrough && P.CheckRailDiverging && P.CheckRailThrough->LengthBefore == 1 && P.CheckRailDiverging->LengthBefore == 1.1 && P.CheckRailThrough->LengthAfter == 0.6
		&& P.CheckRailDiverging->LengthAfter == 0.7 && P.CheckRailThrough->FlareLength == 0.3 && P.CheckRailDiverging->FlareLength == 0.4 && P.CheckRailThrough->FlareWidth == 0.03 && P.CheckRailDiverging->FlareWidth == 0.02);
	TestTrue(TEXT("Shape"), P.BladeTopDrop.Depth == 0.01 && P.BladeTopDrop.Length == 0.4 && P.FrogPointDrop.Depth == 0.002 && P.FrogPointDrop.Length == 0.3 && P.CheckRailRaise == 0.015);
	D->HeelType = ERailwayBladeHeel::Pivoted;
	D->HeadWidthMeters = 0;
	TestTrue(TEXT("A pivoted blade has no bending zone; the head comes from the rail"), ToValues(*D, 0.055, V, P, F) && P.Heel == EHeelType::Pivoted && P.HeelLength == 0 && P.HeadWidth == 0.055);

	// Refused without touching the result.
	const FTurnoutPlace Place = MakePlace();
	FRailwayStoredTurnout Kept;
	Kept.TurnoutId = TEXT("Kept");
	D->GaugeMeters = 0;
	V.Gauge = 7;
	F = {};
	TestTrue(TEXT("Missing gauge"), !ToValues(*D, 0, V, P, F) && V.Gauge == 7 && F.Has(TEXT("NotSet"), TEXT("GaugeMeters")) && !MakeStoredTurnout(*D, ERailwayTurnoutHand::Right, Place, Kept, F) && Kept.TurnoutId == TEXT("Kept"));
	D->GaugeMeters = 1;
	D->SchemaVersion = 3;
	F = {};
	TestTrue(TEXT("Definition of a newer SDK"), !ToValues(*D, 0.055, V, P, F) && F.Num(ERailwayCheckKind::Unsupported) == 1);
	D->SchemaVersion = 2;
	D->ThroughLengthMeters = 0.5;
	F = {};
	CheckLayout(*D, F);
	TestTrue(TEXT("Impossible values are found, no head width is found"), F.HasErrors() && F.Has(TEXT("NoHeadWidth")));
	D->HeadWidthMeters = 0.06;
	F = {};
	CheckLayout(*D, F);
	TestTrue(TEXT("Too short for its frog"), F.Has(TEXT("ThroughEndsBeforeFrog")) && F.HasErrors());
	D->ThroughLengthMeters = 20;

	// The same input gives the same data, apart from the IDs. In a gradient, at a place with ugly numbers.
	const auto A = Make(*this, *D, ERailwayTurnoutHand::Left, Place), B = Make(*this, *D, ERailwayTurnoutHand::Left, Place);
	if (!TestTrue(TEXT("Paths"), A.Paths.Num() == 2 && B.Paths.Num() == 2)) return false;
	for (int32 I = 0; I < 2; ++I)
	{
		auto X = A.Paths[I].Data, Y = B.Paths[I].Data;
		X.SegmentId = Y.SegmentId = NAME_None;
		for (auto* E : {&X, &Y}) for (auto& Element : E->HorizontalElements) Element.ElementId.Invalidate();
		TestTrue(TEXT("Repeatable"), FRailwayAlignmentData::StaticStruct()->CompareScriptStruct(&X, &Y, 0));
	}
	// Read back from the saved paths.
	F = {};
	const auto Plan = ReadStoredTurnout(A, F);
	if (!TestTrue(TEXT("Read back"), Plan.IsSet() && !F.HasErrors())) return false;
	TestTrue(TEXT("Place and plane"), Plan->Hand == ETurnoutHand::Left && FMath::Abs(Plan->Gauge - 1) < 1e-12 && FMath::Abs(Plan->Plane.Elevation - 12.3) < 1e-9 && FMath::Abs(Plan->Plane.Grade - 0.02) < 1e-9
		&& Plan->GaugeMeasurementDepth == 0.014 && FMath::Abs(Plan->Through.GetLength() - 20) < 1e-9 && FMath::Abs(Plan->Diverging.GetLength() - (1 + 12 + 8)) < 1e-9);
	// Optional values that are not given stay "not checked".
	F = {};
	const auto Layout = CompileStoredTurnout(A, *D, {}, false, {}, F);
	TestTrue(TEXT("Layout"), Layout && !F.HasErrors());
	TestTrue(TEXT("Wheelset is not given"), F.Num(ERailwayCheckKind::NotChecked) > 0 && F.Items.ContainsByPredicate([](const auto& I) { return I.Kind == ERailwayCheckKind::NotChecked && I.Code == TEXT("WheelsetNotGiven"); }));
	for (const auto& I : F.Items) AddInfo(FString::Printf(TEXT("%d %s %s: %s"), int32(I.Kind), *I.Code.ToString(), *I.Field, *I.Message.ToString()));
	// Every code of TurnoutCore has its own sentence.
	FTurnoutReport All;
	for (int32 I = 0; I <= int32(ETurnoutIssueCode::CheckNotMade); ++I) All.Add(ETurnoutIssueKind::Invalid, ETurnoutIssueCode(I), "Field");
	F = {};
	AddReport(All, F);
	TSet<FString> Sentences;
	for (const auto& I : F.Items) Sentences.Add(I.Message.ToString());
	TestTrue(TEXT("Sentences"), F.Items.Num() == int32(All.Issues.size()) && Sentences.Num() == F.Items.Num() && !Sentences.Contains(TEXT("Field has a problem.")));
	return true;
}

/** The saved paths decide. A changed definition is reported and never moves anything. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayTurnoutChangedDefinitionTest, "Railway.Editor.Turnouts.ChangedDefinition", RailwayTrackTest::TestFlags)
bool FRailwayTurnoutChangedDefinitionTest::RunTest(const FString&)
{
	using namespace RailwayTurnoutTest;
	const TStrongObjectPtr<URailwayTurnoutDefinition> D(MakeDefinition());
	const auto T = Make(*this, *D, ERailwayTurnoutHand::Right, MakePlace());
	FRailwayFindings F;
	const auto Same = CompareWithDefinition(T, *D, F);
	TestTrue(TEXT("Equal at first"), Same && !Same->bDiffers && Same->BranchMove < 1e-9 && Same->ThroughMove < 1e-9 && !F.Has(TEXT("DefinitionChanged")));

	const auto Changed = [&](double& Value, double New, bool bDiffers, double Branch, double Through)
	{
		const double Before = Value;
		Value = New;
		FRailwayFindings Found;
		const auto R = CompareWithDefinition(T, *D, Found);
		TestTrue(FString::Printf(TEXT("%g instead of %g"), New, Before), R && R->bDiffers == bDiffers && Found.Has(TEXT("DefinitionChanged")) == bDiffers);
		if (R && Branch >= 0) TestTrue(FString::Printf(TEXT("Moves %g and %g"), R->BranchMove, R->ThroughMove), FMath::Abs(R->BranchMove - Branch) < 1e-9 && FMath::Abs(R->ThroughMove - Through) < 1e-9);
		Value = Before;
	};
	Changed(D->DivergingLegMeters, 8.5, true, 0.5, 0);
	Changed(D->ThroughLengthMeters, 20.25, true, 0, 0.25);
	Changed(D->LeadLengthMeters, 1.1, true, 0.1, 0);
	Changed(D->RadiusMeters, 101, true, 2 * FMath::Sin(0.06), 0); // chord of the arc grows by 2 sin(angle/2)
	Changed(D->DivergingLegMeters, 8 + 1e-6, false, 1e-6, 0); // below the tolerance of 2e-6 m
	Changed(D->ThrowMeters, 0.12, false, 0, 0); // a part, not a path
	Changed(D->GaugeMeters, 1.2, true, 0, 0);
	D->GaugeMeters = 1.2;
	F = {};
	CompareWithDefinition(T, *D, F);
	TestTrue(TEXT("Another gauge is an error"), F.Has(TEXT("GaugeDiffers"), TEXT("GaugeMeters")) && F.HasErrors());
	D->GaugeMeters = 1;

	// The layout follows the paths, not the definition.
	D->RadiusMeters = 150;
	F = {};
	const auto Layout = CompileStoredTurnout(T, *D, {}, false, {}, F);
	TestTrue(TEXT("Frog stays on the saved paths"), Layout && FMath::Abs(Layout->Frog.Point.X - 15.3305413156399086053) < 1e-6);

	// New parts that do not fit the saved paths: the changed definition is named as well, because it is the cause.
	D->BladeLengthMeters = 1000;
	auto Placed = T;
	Placed.Definition = D.Get();
	F = {};
	CheckTurnout(Placed, F);
	for (const auto& I : F.Items) AddInfo(I.Message.ToString());
	TestTrue(TEXT("Cause is named although the layout fails"), F.HasErrors() && F.Has(TEXT("DefinitionChanged")));

	// Values that give no paths at all: the saved ones stay usable, but it is not hidden that nothing could be compared.
	D->BladeLengthMeters = 5;
	D->RadiusMeters = 0.4; // smaller than half the gauge
	F = {};
	CheckTurnout(Placed, F);
	for (const auto& I : F.Items) AddInfo(I.Message.ToString());
	TestTrue(TEXT("Comparison is impossible"), F.HasErrors() && F.Has(TEXT("NotCompared")) && !F.Has(TEXT("DefinitionChanged")));
	F = {};
	TestTrue(TEXT("Saved paths stay usable"), ReadStoredTurnout(T, F).IsSet() && !F.HasErrors());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayTurnoutJointsTest, "Railway.Editor.Turnouts.Joints", RailwayTrackTest::TestFlags)
bool FRailwayTurnoutJointsTest::RunTest(const FString&)
{
	using namespace RailwayTurnoutTest;
	FBench Bench(*this);
	const TStrongObjectPtr<URailwayTurnoutDefinition> D(MakeDefinition());
	const TStrongObjectPtr<URailwayTrackGeometryDefinition> Asset(MakeAsset(Bench.Test.Route.Get()));
	const FName Id = AddConnectedTurnout(*this, *Asset, *D, ERailwayTurnoutHand::Right, MakePlace());
	const URailwayTrackGeometryDefinition* Assets[] = {Asset.Get()};
	const auto Valid = [this](const URailwayTrackGeometryDefinition& A)
	{
		TArray<FText> Errors;
		TestTrue(TEXT("Valid"), A.Validate(Errors));
		for (const auto& E : Errors) AddError(E.ToString());
	};
	Valid(*Asset);
	const auto* Turnout = Asset->FindTurnout(Id);
	if (!TestTrue(TEXT("Three joints"), Turnout && Asset->TurnoutConnections.Num() == 3)) return false;
	for (const auto& C : Asset->TurnoutConnections)
	{
		const auto FromPort = JointAt(Assets, FRailwayJointEnd(C.A)), FromTrack = JointAt(Assets, {C.Track, C.End});
		TestTrue(TEXT("From the port"), FromPort && FromPort->ConnectionId == C.ConnectionId && FromPort->Partner == FRailwayJointEnd(C.Track, C.End));
		TestTrue(TEXT("From the track"), FromTrack && FromTrack->ConnectionId == C.ConnectionId && FromTrack->Partner == FRailwayJointEnd(C.A));
		TestFalse(TEXT("The other end is free"), JointAt(Assets, {C.Track, ERailwayTrackEnd::End}).IsSet());
	}
	TestTrue(TEXT("Unknown"), !JointAt(Assets, FRailwayJointEnd()) && !JointAt(Assets, FRailwayTurnoutPort{Id, TEXT("Other")}) && !JointAt(Assets, FRailwayTurnoutPort{TEXT("Other"), RailwayTurnoutNames::Toe}) && !JointAt({}, FRailwayTurnoutPort{Id, RailwayTurnoutNames::Toe}));

	// Ports are the ends of the paths. At Toe both paths agree; the straight one has no curvature.
	const auto Toe = PortStates(*Turnout, RailwayTurnoutNames::Toe);
	TestTrue(TEXT("Two paths at Toe, one at the others"), Toe.Num() == 2 && PortStates(*Turnout, RailwayTurnoutNames::Through).Num() == 1 && PortStates(*Turnout, RailwayTurnoutNames::Diverging).Num() == 1 && PortStates(*Turnout, NAME_None).IsEmpty());
	TestTrue(TEXT("Path lookup"), Asset->FindPath(Turnout->Paths[1].Data.SegmentId) == &Turnout->Paths[1] && !Asset->FindPath(Asset->Tracks[0].Data.SegmentId) && !Asset->FindTrack(Turnout->Paths[0].Data.SegmentId));

	// Toe to Toe, in two assets.
	const TStrongObjectPtr<URailwayTrackGeometryDefinition> Second(MakeAsset(Bench.Test.Route.Get()));
	const auto Plain = MakePlace(0);
	auto X = Make(*this, *D, ERailwayTurnoutHand::Right, Plain), Y = Make(*this, *D, ERailwayTurnoutHand::Left, [&] { auto P = Plain; P.HeadingRadians -= UE_DOUBLE_PI; return P; }());
	Asset->Turnouts.Add(X);
	Second->Turnouts.Add(Y);
	auto& C = Asset->TurnoutConnections.AddDefaulted_GetRef();
	C.ConnectionId = FGuid::NewGuid();
	C.A = {X.TurnoutId, RailwayTurnoutNames::Toe};
	C.B = {Y.TurnoutId, RailwayTurnoutNames::Toe};
	Valid(*Asset);
	Valid(*Second);
	const URailwayTrackGeometryDefinition* Both[] = {Second.Get(), nullptr, Asset.Get()};
	const auto Joint = JointAt(Both, C.B);
	TestTrue(TEXT("Port to port over two assets"), Joint && Joint->Partner == FRailwayJointEnd(C.A) && JointAt(Both, C.A)->Partner == FRailwayJointEnd(C.B));

	URailwayEditorSubsystem::Get()->Refresh();
	Editing().Reread();
	TArray<FRailwayEditorIssue> Issues;
	Editing().Validate(Issues);
	for (const auto& I : Issues)
	{
		if (I.Severity == ERailwayIssueSeverity::Error) AddError(I.Code.ToString() + TEXT(": ") + I.What.ToString());
		else AddInfo(I.Code.ToString() + TEXT(": ") + I.What.ToString());
	}
	TestTrue(TEXT("Two assets are mentioned"), HasTrackIssue(TEXT("Turnout.ConnectionAssets")));
	TestTrue(TEXT("Free ports are mentioned"), HasTrackIssue(TEXT("Turnout.OpenPort")));
	// Moved by a centimetre, renamed, and lost.
	Second->Turnouts[0].Paths[0].Data.StartPositionMeters.X += 0.01;
	Second->Turnouts[0].Paths[1].Data.StartPositionMeters.X += 0.01;
	TestTrue(TEXT("Does not fit any more"), HasTrackIssue(TEXT("Turnout.Connection")));
	Second->Turnouts.Reset();
	TestTrue(TEXT("Partner is missing"), HasTrackIssue(TEXT("Turnout.Connection")));
	Second->Turnouts.Add(X);
	TestTrue(TEXT("Copy in a second asset"), HasTrackIssue(TEXT("Turnout.TwoAssets")));
	Second->Turnouts.Reset();
	Second->TurnoutConnections = {Asset->TurnoutConnections[0]};
	TestTrue(TEXT("Same end in two assets"), HasTrackIssue(TEXT("Turnout.UsedTwice")));
	Second->TurnoutConnections.Reset();
	const auto Definition = Asset->Turnouts[0].Definition;
	Asset->Turnouts[0].Definition = TSoftObjectPtr<URailwayTurnoutDefinition>(FSoftObjectPath(TEXT("/Game/RailwaySchemaFixture/Nothing.Nothing")));
	TestTrue(TEXT("Definition is missing"), HasTrackIssue(TEXT("Turnout.Data")));
	Valid(*Asset); // the tracks stay usable without it
	Asset->Turnouts[0].Definition = Definition;
	return true;
}

/** Faults that no asset can see alone, in a route without turnouts too. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayTurnoutWholeRouteTest, "Railway.Editor.Turnouts.WholeRoute", RailwayTrackTest::TestFlags)
bool FRailwayTurnoutWholeRouteTest::RunTest(const FString&)
{
	using namespace RailwayTurnoutTest;
	FBench Bench(*this);
	const TStrongObjectPtr<URailwayTrackGeometryDefinition> A(MakeAsset(Bench.Test.Route.Get())), B(MakeAsset(Bench.Test.Route.Get()));
	FRailwayPortState From;
	From.GaugeMeters = 1;
	From.CantReferenceWidthMeters = 1.065;
	const FName X = AddTrackAt(*A, From);
	From.Leaving.Position.X = 30; // end of X
	const FName Y = AddTrackAt(*A, From), Z = AddTrackAt(*B, From);
	const auto Join = [X](URailwayTrackGeometryDefinition& Asset, FName Other)
	{
		auto& C = Asset.Connections.AddDefaulted_GetRef();
		C.ConnectionId = FGuid::NewGuid();
		C.TrackA = X;
		C.EndA = ERailwayTrackEnd::End;
		C.TrackB = Other;
		C.EndB = ERailwayTrackEnd::Start;
	};
	const auto Errors = [this]
	{
		TArray<FRailwayEditorIssue> Issues;
		Editing().Validate(Issues);
		TArray<FName> Codes;
		for (const auto& I : Issues)
			if (I.Severity == ERailwayIssueSeverity::Error)
			{
				Codes.Add(I.Code);
				AddInfo(I.Code.ToString() + TEXT(": ") + I.What.ToString() + TEXT(" ") + I.Fix.ToString());
			}
		return Codes;
	};
	Join(*A, Y);
	URailwayEditorSubsystem::Get()->Refresh();
	Editing().Reread();
	TestTrue(TEXT("Nothing wrong at first"), Errors().IsEmpty());
	Join(*B, Z);
	TArray<FText> Own;
	TestTrue(TEXT("Each asset alone is valid"), A->Validate(Own) && B->Validate(Own));
	TestTrue(TEXT("One end with two partners in two assets"), Errors() == TArray<FName>{TEXT("Track.ConnectedTwice")});
	FText Why;
	TestTrue(TEXT("The advice works: ") + Why.ToString(), Editing().Disconnect({X}, Why) && Errors().IsEmpty());

	// The same ID of an element, between tracks and between a track and a path.
	const FGuid Kept = B->Tracks[0].Data.HorizontalElements[0].ElementId, Shared = A->Tracks[0].Data.HorizontalElements[0].ElementId;
	B->Tracks[0].Data.HorizontalElements[0].ElementId = Shared;
	TestTrue(TEXT("Two tracks"), B->Validate(Own) && Errors() == TArray<FName>{TEXT("Track.SegmentTwice")});
	B->Tracks[0].Data.HorizontalElements[0].ElementId = Kept;
	const TStrongObjectPtr<URailwayTurnoutDefinition> D(MakeDefinition());
	auto Place = MakePlace(0);
	Place.PositionMeters = {500, 500};
	B->Turnouts.Add(Make(*this, *D, ERailwayTurnoutHand::Right, Place));
	TestTrue(TEXT("With a turnout"), Errors().IsEmpty());
	B->Turnouts[0].Paths[0].Data.HorizontalElements[0].ElementId = Shared;
	TestTrue(TEXT("Track and path"), B->Validate(Own) && Errors() == TArray<FName>{TEXT("Track.SegmentTwice")});
	return true;
}

/** Damaged data: every error of one asset has its text, and none crashes. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayTurnoutDamagedTest, "Railway.Editor.Turnouts.Damaged", RailwayTrackTest::TestFlags)
bool FRailwayTurnoutDamagedTest::RunTest(const FString&)
{
	using namespace RailwayTurnoutTest;
	FBench Bench(*this);
	const TStrongObjectPtr<URailwayTurnoutDefinition> D(MakeDefinition());
	const TStrongObjectPtr<URailwayTrackGeometryDefinition> Good(MakeAsset(Bench.Test.Route.Get()));
	AddConnectedTurnout(*this, *Good, *D, ERailwayTurnoutHand::Right, MakePlace());
	const TStrongObjectPtr<URailwayTrackGeometryDefinition> Asset(MakeAsset(Bench.Test.Route.Get()));
	const auto Damage = [&](const TCHAR* Part, TFunctionRef<void(URailwayTrackGeometryDefinition&, FRailwayStoredTurnout&)> Change)
	{
		Asset->Tracks = Good->Tracks;
		Asset->Turnouts = Good->Turnouts;
		Asset->TurnoutConnections = Good->TurnoutConnections;
		Asset->Connections = Good->Connections;
		TArray<FText> Errors;
		TestTrue(TEXT("Valid before"), Asset->Validate(Errors));
		Change(*Asset, Asset->Turnouts[0]);
		if (!TestTrue(Part, Rejects(*Asset, Part)))
		{
			Asset->Validate(Errors);
			for (const auto& E : Errors) AddInfo(E.ToString());
		}
		FRailwayFindings F;
		for (const auto& T : Asset->Turnouts) CheckTurnout(T, F); // no crash
	};
	using A = URailwayTrackGeometryDefinition;
	using T = FRailwayStoredTurnout;
	Damage(TEXT("has no ID"), [](A&, T& X) { X.TurnoutId = NAME_None; });
	Damage(TEXT("the ID is used twice"), [](A& X, T& Y) { Y.TurnoutId = X.Tracks[0].Data.SegmentId; });
	Damage(TEXT("side of the branch"), [](A&, T& X) { X.Hand = static_cast<ERailwayTurnoutHand>(9); });
	Damage(TEXT("no paths"), [](A&, T& X) { X.Paths.Reset(); });
	Damage(TEXT("a path has no ID"), [](A&, T& X) { X.Paths[0].Data.SegmentId = NAME_None; });
	Damage(TEXT("is used twice"), [](A& X, T& Y) { Y.Paths[1].Data.SegmentId = X.Tracks[1].Data.SegmentId; });
	Damage(TEXT("a segment ID is used twice"), [](A& X, T& Y) { Y.Paths[0].Data.HorizontalElements[0].ElementId = X.Tracks[1].Data.HorizontalElements[0].ElementId; });
	Damage(TEXT("two different ports"), [](A&, T& X) { X.Paths[0].ToPort = X.Paths[0].FromPort; });
	Damage(TEXT("which the turnout does not have"), [](A&, T& X) { X.Paths[0].Requires[0].Switch = TEXT("Other"); });
	Damage(TEXT("in two positions"), [](A&, T& X) { X.Paths[0].Requires.Add({RailwayTurnoutNames::Main, RailwayTurnoutNames::Diverging}); });
	Damage(TEXT("two normal positions"), [](A&, T& X) { X.NormalPositions.Add(FRailwaySwitchSetting(X.NormalPositions[0])); });
	Damage(TEXT("no switch or no position"), [](A&, T& X) { X.NormalPositions[0].Position = NAME_None; });
	Damage(TEXT("another gauge"), [](A&, T& X) { X.Paths[1].Data.GaugeMeters = 1.001; });
	Damage(TEXT("do not meet at the port Toe"), [](A&, T& X) { X.Paths[1].Data.StartPositionMeters.Y += 0.01; });
	Damage(TEXT("do not meet at the port Toe"), [](A&, T& X) { X.Paths[1].Data.StartHeadingRadians += 0.01; });
	Damage(TEXT("path "), [](A&, T& X) { X.Paths[0].Data.HorizontalElements[0].LengthMeters = std::numeric_limits<double>::quiet_NaN(); });
	Damage(TEXT("path "), [](A&, T& X) { X.Paths[0].Data.HorizontalElements.Reset(); });
	Damage(TEXT("no valid ID"), [](A& X, T&) { X.TurnoutConnections[0].ConnectionId.Invalidate(); });
	Damage(TEXT("used twice"), [](A& X, T&) { X.TurnoutConnections[0].ConnectionId = X.TurnoutConnections[1].ConnectionId; });
	Damage(TEXT("does not exist in this asset"), [](A& X, T&) { X.TurnoutConnections[0].A.Port = TEXT("Other"); });
	Damage(TEXT("does not exist in this asset"), [](A& X, T&) { X.Turnouts.Reset(); });
	Damage(TEXT("no partner"), [](A& X, T&) { X.TurnoutConnections[0].Track = NAME_None; });
	Damage(TEXT("more than one partner"), [](A& X, T&) { X.TurnoutConnections[0].B = X.TurnoutConnections[1].A; });
	Damage(TEXT("connected with itself"), [](A& X, T&) { X.TurnoutConnections[0].Track = NAME_None; X.TurnoutConnections[0].B = X.TurnoutConnections[0].A; });
	Damage(TEXT("connected twice"), [](A& X, T&) { X.TurnoutConnections[1].A = X.TurnoutConnections[0].A; });
	Damage(TEXT("connected twice"), [](A& X, T&) { X.TurnoutConnections[1].Track = X.TurnoutConnections[0].Track; });
	Damage(TEXT("connected twice"), [](A& X, T&)
	{
		auto& C = X.Connections.AddDefaulted_GetRef(); // over both arrays
		C.ConnectionId = FGuid::NewGuid();
		C.TrackA = X.Tracks[0].Data.SegmentId;
		C.EndA = ERailwayTrackEnd::Start;
		C.TrackB = X.Tracks[1].Data.SegmentId;
		C.EndB = ERailwayTrackEnd::End;
	});
	Damage(TEXT("names an end of a track"), [](A& X, T&)
	{
		auto& C = X.Connections.AddDefaulted_GetRef(); // of two tracks
		C.ConnectionId = FGuid::NewGuid();
		C.TrackA = X.Tracks[0].Data.SegmentId;
		C.EndA = ERailwayTrackEnd::End;
		C.TrackB = X.Tracks[1].Data.SegmentId;
		C.EndB = ERailwayTrackEnd(7);
	});
	// A type of a newer SDK: a third path is not damaged, but not supported.
	Asset->Turnouts = Good->Turnouts;
	auto Third = Asset->Turnouts[0].Paths[0];
	Third.ToPort = TEXT("Third");
	Asset->Turnouts[0].Paths.Add(Third);
	FRailwayFindings F;
	TestTrue(TEXT("Three paths"), !ReadStoredTurnout(Asset->Turnouts[0], F) && F.Num(ERailwayCheckKind::Unsupported) == 1 && F.Num(ERailwayCheckKind::Invalid) == 0);
	return true;
}

/** Saved, loaded, copied, undone. With -SchemaFolder the files are also written there, for the look with an older SDK (RailwaySchema.Read). */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayTurnoutFilesTest, "Railway.Editor.Turnouts.Files", RailwayTrackTest::TestFlags)
bool FRailwayTurnoutFilesTest::RunTest(const FString&)
{
	using namespace RailwayTurnoutTest;
	AddExpectedMessagePlain(TEXT("cannot resolve"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, -1);
	FBench Bench(*this);
	FFiles Files(*this);
	FString Out;
	FParse::Value(FCommandLine::Get(), TEXT("SchemaFolder="), Out);
	const auto RoundTrip = [&](URailwayDefinition* Asset, const TCHAR* Name)
	{
		const auto Before = Describe(*Asset);
		if (!Files.Save(Asset, Name)) return;
		TArray<uint8> Bytes;
		FFileHelper::LoadFileToArray(Bytes, *Files.File(Name));
		const FAnsiStringView Needle("SchemaVersion");
		bool bFound = false;
		for (int32 I = 0; I + Needle.Len() <= Bytes.Num() && !bFound; ++I) bFound = FMemory::Memcmp(Bytes.GetData() + I, Needle.GetData(), Needle.Len()) == 0;
		TestTrue(TEXT("Schema version is in the file"), bFound);
		const auto* New = Files.Load<URailwayDefinition>(Name);
		if (!New || !TestTrue(TEXT("Another object"), New != Asset && New->GetClass() == Asset->GetClass())) return;
		const auto After = Describe(*New);
		TestEqual(TEXT("Number of values"), After.Num(), Before.Num());
		for (int32 I = 0; I < FMath::Min(After.Num(), Before.Num()); ++I)
			if (After[I] != Before[I]) AddError(FString::Printf(TEXT("%s: %s, before %s"), Name, *After[I], *Before[I]));
		if (Out.IsEmpty()) return;
		IFileManager::Get().Copy(*(Out / Name + TEXT(".uasset")), *Files.File(Name));
		FFileHelper::SaveStringToFile(FString::Join(Before, TEXT("\n")) + TEXT("\n"), *(Out / Name + TEXT(".txt")), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
	};
	const auto Package = [](const TCHAR* Name) { return CreatePackage(*FString::Printf(TEXT("/Temp/RailwayTurnoutFiles/%s_%s"), *FGuid::NewGuid().ToString(), Name)); };

	const TStrongObjectPtr<URailwayTurnoutDefinition> D(MakeDefinition(Package(TEXT("Turnout")), TEXT("NewerTurnout")));
	D->RadiusMeters = 700.0 / 7 + 1e-13;
	D->Timbers.Add({1.0 / 3, -0.1, 0.02, 2.1, 0.22, 0.14});
	D->Drive.FurtherRodStationsMeters = {2.0 / 3};
	D->Meshes.AddDefaulted_GetRef().Component = TEXT("Frog");
	D->Materials.Add(TEXT("SlotB"), TSoftObjectPtr<UMaterialInterface>(FSoftObjectPath(TEXT("/Game/RailwaySchemaFixture/B.B"))));
	D->Materials.Add(TEXT("SlotA"), TSoftObjectPtr<UMaterialInterface>(FSoftObjectPath(TEXT("/Game/RailwaySchemaFixture/A.A"))));
	D->Meshes[0].Mesh = TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(TEXT("/Game/RailwaySchemaFixture/Frog.Frog")));
	RoundTrip(D.Get(), TEXT("NewerTurnout"));
	D->Meshes.Reset();
	D->Materials.Reset();

	const auto Tracks = [&](const TCHAR* Name)
	{
		auto* Asset = NewObject<URailwayTrackGeometryDefinition>(Package(Name), Name, RF_Public | RF_Standalone | RF_Transactional);
		Asset->DefinitionId = FName(FString(TEXT("SYNTH_")) + Name);
		Asset->DisplayName = INVTEXT("Synthetic tracks");
		Asset->Route = TSoftObjectPtr<URailwayRouteDefinition>(FSoftObjectPath(TEXT("/Game/RailwaySchemaFixture/Route.Route")));
		return Asset;
	};
	const TStrongObjectPtr<URailwayTrackGeometryDefinition> With(Tracks(TEXT("NewerTracks")));
	for (const auto Hand : {ERailwayTurnoutHand::Right, ERailwayTurnoutHand::Left})
	{
		auto Place = MakePlace(Hand == ERailwayTurnoutHand::Right ? 0.02 : -0.0125);
		if (Hand == ERailwayTurnoutHand::Left) Place.PositionMeters = {-5000.1, 700.7};
		AddConnectedTurnout(*this, *With, *D, Hand, Place);
	}
	for (auto& T : With->Turnouts) T.Definition = TSoftObjectPtr<URailwayTurnoutDefinition>(FSoftObjectPath(TEXT("/Game/RailwaySchemaFixture/NewerTurnout.NewerTurnout")));
	With->Turnouts[1].bDriveOnOtherSide = true;
	With->Turnouts[1].NormalPositions[0].Position = RailwayTurnoutNames::Diverging;
	TArray<FText> Errors;
	TestTrue(TEXT("Valid"), With->Validate(Errors));
	for (const auto& E : Errors) AddError(E.ToString());
	RoundTrip(With.Get(), TEXT("NewerTracks"));
	const TStrongObjectPtr<URailwayTrackGeometryDefinition> Without(Tracks(TEXT("NewerTracksPlain")));
	Without->Tracks = With->Tracks;
	RoundTrip(Without.Get(), TEXT("NewerTracksPlain"));

	// Undo, redo and copy.
	const auto Before = Describe(*With);
	const uint32 Revision = With->GetRevision();
	{
		const FScopedTransaction Transaction(INVTEXT("Test"));
		With->Modify();
		With->Turnouts.RemoveAt(0);
		With->TurnoutConnections.Reset();
	}
	const auto After = Describe(*With);
	TestTrue(TEXT("Undo"), Undo() && Describe(*With) == Before && With->GetRevision() != Revision);
	TestTrue(TEXT("Redo"), Redo() && Describe(*With) == After && Undo());
	const TStrongObjectPtr<URailwayTrackGeometryDefinition> Copy(DuplicateObject(With.Get(), GetTransientPackage()));
	TestTrue(TEXT("Copy"), Describe(*Copy) == Before);

	// A file of a still newer SDK: shown, reported, never changed and never written. This SDK cannot save one, so the number is put into the file.
	const auto MakeFuture = [&](URailwayDefinition* Asset, const TCHAR* Name, int32 Version)
	{
		const int32 Marker = -1234567;
		TGuardValue<int32> Guard(Asset->SchemaVersion, Marker);
		if (!Files.Save(Asset, Name)) return false;
		TArray<uint8> Bytes;
		FFileHelper::LoadFileToArray(Bytes, *Files.File(Name));
		int32 Found = 0;
		for (int32 I = 0; I + int32(sizeof(Marker)) <= Bytes.Num(); ++I)
			if (FMemory::Memcmp(&Bytes[I], &Marker, sizeof(Marker)) == 0)
			{
				FMemory::Memcpy(&Bytes[I], &Version, sizeof(Version));
				++Found;
			}
		return TestEqual(TEXT("One version in the file"), Found, 1) && FFileHelper::SaveArrayToFile(Bytes, *Files.File(Name));
	};
	AddExpectedMessagePlain(TEXT("was saved by a newer RailwaySDK"), ELogVerbosity::Error, EAutomationExpectedMessageFlags::Contains, -1);
	const auto NotWritten = [&](URailwayDefinition* Asset, const TCHAR* Name)
	{
		const auto Hash = FMD5Hash::HashFile(*Files.File(Name));
		Asset->DisplayName = INVTEXT("Changed");
		FSavePackageArgs Args;
		Args.TopLevelFlags = RF_Public | RF_Standalone;
		TestFalse(FString(Name) + TEXT(": saving is refused"), UPackage::SavePackage(Asset->GetPackage(), nullptr, *Files.File(Name), Args));
		TestTrue(FString(Name) + TEXT(": the file is as before"), FMD5Hash::HashFile(*Files.File(Name)) == Hash);
		// Together with another object, and as a copy
		const TStrongObjectPtr<URailwayDefinition> Second(DuplicateObject(Asset, CreatePackage(*FString::Printf(TEXT("/Temp/RailwayTurnoutFiles/%s"), *FGuid::NewGuid().ToString()))));
		auto* Other = NewObject<URailwayTurnoutDefinition>(Second->GetPackage(), TEXT("Other"), RF_Public | RF_Standalone);
		TestFalse(FString(Name) + TEXT(": saving a copy with another object is refused"), UPackage::SavePackage(Other->GetPackage(), Other, *Files.File(TEXT("Refused")), Args));
		TestFalse(TEXT("No file"), IFileManager::Get().FileExists(*Files.File(TEXT("Refused"))));
	};
	if (!MakeFuture(With.Get(), TEXT("Future"), 4)) return false;
	auto* Future = Files.Load<URailwayTrackGeometryDefinition>(TEXT("Future"));
	if (!Future) return false;
	TestTrue(TEXT("Its version stays and is not valid here"), Future->SchemaVersion == 4 && Rejects(*Future, TEXT("SchemaVersion")));
	Future->Route = Bench.Test.Route.Get();
	URailwayEditorSubsystem::Get()->Refresh();
	Editing().Reread();
	FText Why;
	TestTrue(TEXT("Shown"), Editing().Tracks().Num() == Future->Tracks.Num());
	TestTrue(TEXT("Not changed"), !Editing().CanEdit(Why) && Why.ToString().Contains(TEXT("newer")));
	Future->Route.Reset();
	NotWritten(Future, TEXT("Future"));
	if (!MakeFuture(D.Get(), TEXT("FutureTurnout"), 3)) return false;
	auto* FutureTurnout = Files.Load<URailwayTurnoutDefinition>(TEXT("FutureTurnout"));
	TestTrue(TEXT("Definition: version stays, nothing is migrated"), FutureTurnout && FutureTurnout->SchemaVersion == 3 && FutureTurnout->GaugeMeters == 1 && Rejects(*FutureTurnout, TEXT("SchemaVersion")));
	if (FutureTurnout) NotWritten(FutureTurnout, TEXT("FutureTurnout"));
	return true;
}

/** Until Build 007.4 no tool may change a route with turnouts, because the tools do not know the joints at ports. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayTurnoutGuardTest, "Railway.Editor.Turnouts.Guard", RailwayTrackTest::TestFlags)
bool FRailwayTurnoutGuardTest::RunTest(const FString&)
{
	using namespace RailwayTurnoutTest;
	FBench Bench(*this);
	const TStrongObjectPtr<URailwayTurnoutDefinition> D(MakeDefinition());
	const TStrongObjectPtr<URailwayTrackGeometryDefinition> Asset(MakeAsset(Bench.Test.Route.Get())), Plain(MakeAsset(Bench.Test.Route.Get()));
	AddConnectedTurnout(*this, *Asset, *D, ERailwayTurnoutHand::Right, MakePlace());
	auto Place = MakePlace(0);
	Place.PositionMeters = {500, 500};
	const auto Free = Make(*this, *D, ERailwayTurnoutHand::Right, Place);
	const FName Other = AddTrackAt(*Plain, PortStates(Free, RailwayTurnoutNames::Through)[0]);
	URailwayEditorSubsystem::Get()->Refresh();
	Editing().Reread();
	TestEqual(TEXT("Tracks are shown"), Editing().Tracks().Num(), 4);
	const auto Before = Describe(*Asset), PlainBefore = Describe(*Plain);
	const FName Track = Asset->Tracks[0].Data.SegmentId;
	const int32 Steps = UndoSteps();
	FText Why;
	TestTrue(TEXT("Refused with a reason"), !Editing().CanEdit(Why) && Why.ToString().Contains(TEXT("turnouts")));
	// Every function that changes tracks, also for the asset without turnouts.
	const auto Refused = [&](const TCHAR* What, TFunctionRef<bool(FText&)> Change)
	{
		FText Reason;
		TestTrue(What, !Change(Reason) && Reason.ToString().Contains(TEXT("turnouts")));
	};
	for (const FName Id : {Track, Other})
	{
		const FRailwaySelectionItem Item{RailwaySelection::Track, Id.ToString()};
		Refused(TEXT("Split"), [&](FText& E) { return Editing().Split(Id, 10, E); });
		Refused(TEXT("Delete"), [&](FText& E) { return Editing().Delete({Item}, E); });
		Refused(TEXT("Connect"), [&](FText& E) { return Editing().Connect({{FRailwayTrackEnd{Track, ERailwayTrackEnd::End}, FRailwayTrackEnd{Other, ERailwayTrackEnd::End}}}, E); });
		Refused(TEXT("Disconnect"), [&](FText& E) { return Editing().Disconnect({Id}, E); });
		Refused(TEXT("Join"), [&](FText& E) { return Editing().Join(Id, Id == Track ? Other : Track, E); });
		Refused(TEXT("Reverse"), [&](FText& E) { return Editing().Reverse({Id}, E); });
		Refused(TEXT("Create section"), [&](FText& E) { return Editing().CreateSection({Item}, INVTEXT("Section"), E); });
		Refused(TEXT("Remove sections"), [&](FText& E) { return Editing().RemoveSections({Item}, E); });
		Refused(TEXT("Name"), [&](FText& E) { return Editing().SetName(Item, INVTEXT("Name"), E); });
		Refused(TEXT("Look"), [&](FText& E) { return Editing().SetVisual({Id}, {}, E); });
		Refused(TEXT("Look of a part"), [&](FText& E) { return Editing().SetVisualRange(Id, 5, 10, {}, E); });
		Refused(TEXT("Transition"), [&](FText& E) { return Editing().SetVisualBlend(Id, 0, 1, E); });
	}
	Refused(TEXT("New geometry"), [&](FText& E) { return Editing().Apply({}, INVTEXT("Test"), E); });
	FRailwayTrackCommit Commit;
	Refused(TEXT("New track"), [&](FText& E) { return Editing().Commit(Commit, E); });
	TestTrue(TEXT("Nothing changed"), Describe(*Asset) == Before && Describe(*Plain) == PlainBefore && UndoSteps() == Steps);
	// Without turnouts it works at once.
	Asset->Turnouts.Reset();
	Asset->TurnoutConnections.Reset();
	TestTrue(TEXT("Allowed again: ") + Why.ToString(), Editing().CanEdit(Why) && Editing().Split(Other, 10, Why));
	return true;
}

/** The widths that a turnout needs agree with the rail that is drawn. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayTurnoutRailTest, "Railway.Editor.Turnouts.RailSection", RailwayTrackTest::TestFlags)
bool FRailwayTurnoutRailTest::RunTest(const FString&)
{
	using namespace RailwayTurnoutTest;
	using namespace Railway::Rendering;
	const auto Rail = SyntheticRailA();
	const TStrongObjectPtr<URailwayRailProfileDefinition> Profile(NewObject<URailwayRailProfileDefinition>());
	std::vector<Railway::Track::FTrackVec2> Outline;
	auto& Lod = Profile->Lods.AddDefaulted_GetRef();
	for (const auto& P : Rail.Lods[0])
	{
		Outline.push_back({P.U, P.V});
		Lod.Outline.AddDefaulted_GetRef().PositionMeters = {P.U, P.V};
	}
	for (const double Inclination : {0.0, 0.025, 0.05})
	{
		FRailInstallDesc Install;
		Install.Inclination = Inclination;
		FCompiledRail Compiled;
		FRenderReport Report;
		const std::vector<double> Tolerances(Rail.Lods.size(), 1.0);
		const auto Section = Railway::Turnouts::MeasureRail(Outline, Inclination, 0.014);
		if (!TestTrue(TEXT("Both understand the profile"), Section && CompileRailProfile(Rail, Install, {1, 0.014, 1.065}, Tolerances, Compiled, Report) == ERenderStatus::Ok)) return false;
		// Outermost point of the drawn ring, measured from the gauge face at half the gauge.
		double Outer = -1e9;
		for (const auto& P : Compiled.Lods[0].Ring) Outer = FMath::Max(Outer, P.W);
		AddInfo(FString::Printf(TEXT("Inclination %g: head %.9g m, foot %.9g m, drawn %.9g m, origin %.9g m"), Inclination, Section->HeadWidth, Section->FootReach, Outer, Compiled.OriginLateral));
		TestTrue(TEXT("Same reach"), FMath::Abs(Section->FootReach - (Outer - 0.5)) < 1e-9);
	}
	const TStrongObjectPtr<URailwayTurnoutDefinition> D(MakeDefinition());
	TestFalse(TEXT("No profile, no width"), LoadRailSection(*D, 0.014).IsSet());
	D->RailProfile = Profile.Get();
	const auto Loaded = LoadRailSection(*D, 0.014);
	TestTrue(TEXT("From the definition"), Loaded && Loaded->HeadWidth == Railway::Turnouts::MeasureRail(Outline, 0, 0.014)->HeadWidth);
	D->HeadWidthMeters = 0;
	FRailwayFindings F;
	CheckLayout(*D, F);
	for (const auto& I : F.Items) AddInfo(FString::Printf(TEXT("%d %s: %s"), int32(I.Kind), *I.Code.ToString(), *I.Message.ToString()));
	TestTrue(TEXT("Layout with the head of the rail"), !F.Has(TEXT("NoHeadWidth")) && F.Has(TEXT("AssumedDepth")));
	D->HeadWidthMeters = Loaded->HeadWidth + 0.001;
	F = {};
	CheckLayout(*D, F);
	TestTrue(TEXT("Two different head widths"), F.Has(TEXT("HeadWidthDiffers")));
	return true;
}
#endif
