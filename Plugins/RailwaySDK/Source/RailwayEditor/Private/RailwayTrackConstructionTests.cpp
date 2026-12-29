#if WITH_DEV_AUTOMATION_TESTS
// Build 006.9: range, construction of a range, transition, own copies and their values in Route Properties. Synthetic values.
#include "Framework/Application/SlateApplication.h"
#include "HAL/FileManager.h"
#include "IDetailsView.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Misc/SecureHash.h"
#include "Modules/ModuleManager.h"
#include "PropertyEditorModule.h"
#include "RailwayHeightProfile.h"
#include "RailwayTrackDraft.h"
#include "RailwayTrackPanels.h"
#include "RailwayTrackTestTools.h"
#include "RailwayTrackText.h"
#include "RailwayVisualDefinitions.h"
#include "RailwayWizardTestTools.h"
#include "SRailwayHeightProfile.h"
#include "TimerManager.h"
#include "Widgets/SWindow.h"

namespace RailwayConstructionTest
{
using namespace RailwayTrackTest;
using RailwayTrackConstruction::FVisual;

FVisual Example(const TCHAR* Name) { return FVisual(FSoftObjectPath(FString::Printf(TEXT("/RailwaySDK/Examples/Track/Visuals/%s.%s"), Name, Name))); }
FVisual Steel() { return Example(TEXT("DA_SYNTH_TrackVisual_1000_Steel")); }
FVisual Timber() { return Example(TEXT("DA_SYNTH_TrackVisual_1000_Timber")); }
FVisual Free() { return Example(TEXT("DA_SYNTH_TrackVisual_1000_Ballast_Wood")); }
FRailwayTrackRange& Range() { return FRailwayTrackRange::Get(); }
FRailwaySelectionItem WholeOf(FName Track) { return {RailwaySelection::Track, Track.ToString()}; }
FRailwaySelectionItem PieceOf(FName Track, int32 I) { return {RailwaySelection::Segment, Editing().Find(Track)->Data.HorizontalElements[I].ElementId.ToString()}; }
void Select(const TArray<FRailwaySelectionItem>& Items) { URailwayEditorSubsystem::Get()->Select(Items); }
double Length(FName Track) { return Editing().Find(Track)->Track->GetHorizontalLength(); }
RailwayTrackConstruction::FTarget Target() { return RailwayTrackConstruction::Find(URailwayEditorSubsystem::Get()->Selection()); }
FString Geometry(FName Track)
{
	FString Text;
	const auto& Data = Editing().Find(Track)->Stored()->Data;
	FRailwayAlignmentData::StaticStruct()->ExportText(Text, &Data, &Data, nullptr, PPF_None, nullptr);
	return Text;
}

/** Four straights of 25 m. */
FName Lay(FHand& Hand, URailwayTrackSettings& S, double Y = 0)
{
	S.bSnapToTerrain = false;
	S.Geometry = ERailwayLayGeometry::Straight;
	S.LengthMode = ERailwayLayLength::Length;
	S.LengthMeters = 25;
	for (int32 I = 0; I < 5; ++I) Hand.Click(25 * I, Y);
	Hand.Lay.Finish();
	return Editing().Tracks().IsEmpty() ? NAME_None : Editing().Tracks().Last().Id;
}

template<class T> void Set(URailwayConstructionValues& Values, FName Name, const T& Value)
{
	auto* Property = URailwayConstructionValues::StaticClass()->FindPropertyByName(Name);
	*Property->ContainerPtrToValuePtr<T>(&Values) = Value;
	FPropertyChangedEvent Event(Property, EPropertyChangeType::ValueSet);
	Values.PostEditChangeProperty(Event);
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayTracksRangeTest, "Railway.Editor.Tracks.Range", RailwayTrackTest::TestFlags)
bool FRailwayTracksRangeTest::RunTest(const FString&)
{
	using namespace RailwayConstructionTest;
	FBench Bench(*this);
	FHand Hand{*this};
	FRailwayTrackDraft::Get().Cancel();
	const FName A = Lay(Hand, Bench.S), B = Lay(Hand, Bench.S, 50);
	if (!TestTrue(TEXT("Four segments of 25 m"), Editing().Tracks().Num() == 2 && Editing().Find(A)->Data.HorizontalElements.Num() == 4 && FMath::IsNearlyEqual(Length(A), 100., 1e-6))) return false;
	FText Error;
	const auto Is = [this](const TCHAR* What, TOptional<FVector2D> Expected)
	{
		const auto Now = Range().Now();
		TestTrue(FString::Printf(TEXT("%s: %s"), What, Now ? *FString::Printf(TEXT("%g to %g"), Now->From, Now->To) : TEXT("whole track")), Now.IsSet() == Expected.IsSet() && (!Now || FVector2D(Now->From, Now->To).Equals(*Expected, 1e-6)));
	};

	// Selection
	Select({PieceOf(A, 1)});
	Is(TEXT("One segment stands for its track"), {});
	Select({PieceOf(A, 2), PieceOf(A, 1)});
	Is(TEXT("Neighbouring segments"), FVector2D(25, 75));
	Select({PieceOf(A, 0), PieceOf(A, 2)});
	Is(TEXT("A gap"), {});
	Select({PieceOf(A, 1), PieceOf(B, 2)});
	Is(TEXT("Two tracks"), {});
	TestFalse(TEXT("Button with two tracks"), Range().SetFromSelection(Error));
	Select({PieceOf(A, 0), PieceOf(A, 1), PieceOf(A, 2), PieceOf(A, 3)});
	Is(TEXT("All segments are the whole track"), {});
	Select({PieceOf(A, 1), PieceOf(A, 2)});
	Select({PieceOf(A, 3)});
	Is(TEXT("Taken from the selection, gone with it"), {});
	TestTrue(TEXT("Button with one segment"), Range().SetFromSelection(Error));
	Is(TEXT("One segment by the button"), FVector2D(75, 100));

	// Numbers
	Select({WholeOf(A)});
	Is(TEXT("Stays while the same track is selected"), FVector2D(75, 100));
	TestTrue(TEXT("From"), Range().Type(true, 40, Error));
	Is(TEXT("From"), FVector2D(40, 100));
	TestTrue(TEXT("To"), Range().Type(false, 60, Error));
	Is(TEXT("To"), FVector2D(40, 60));
	TestTrue(TEXT("From behind To"), Range().Type(true, 80, Error));
	Is(TEXT("From behind To"), FVector2D(80, 100));
	TestTrue(TEXT("To before From"), Range().Type(false, 10, Error));
	Is(TEXT("To before From"), FVector2D(0, 10));
	TestTrue(TEXT("Outside"), !Range().Type(false, 100.5, Error) && Error.ToString().Contains(TEXT("100")));
	TestTrue(TEXT("Not a number"), !Range().Type(false, NAN, Error) && !Range().Type(true, -1, Error));
	Is(TEXT("Refused values change nothing"), FVector2D(0, 10));
	TestFalse(TEXT("No length"), Range().Set(A, 5, 5, Error));
	TestTrue(TEXT("End to end"), Range().Set(A, 100, 0, Error));
	Is(TEXT("End to end is no range"), {});
	TestFalse(TEXT("Not the selected track"), Range().Set(B, 5, 10, Error));

	// Another track never takes the range over, and it does not come back.
	Range().Set(A, 20, 30, Error);
	Select({WholeOf(B)});
	Is(TEXT("Another track"), {});
	Select({WholeOf(A)});
	Is(TEXT("Back again"), {});
	Range().Set(A, 20, 30, Error);
	Select({WholeOf(A), WholeOf(B)});
	Is(TEXT("Several tracks"), {});

	// Stations change
	Select({WholeOf(A)});
	Range().Set(A, 20, 30, Error);
	TestTrue(TEXT("Reverse"), Editing().Reverse({A}, Error));
	Is(TEXT("Reversed track"), FVector2D(70, 80));
	TestTrue(TEXT("Undo"), Undo());
	Is(TEXT("Undo of a change of the stations"), {});
	Range().Set(A, 50, 80, Error);
	TestTrue(TEXT("The first segment becomes longer"), FRailwayTrackDraft::Get().Change(A, [](const Railway::Track::FTrackAlignmentDesc& D) { Railway::Edit::FElementChange C{0}; C.Length = 35; return Railway::Edit::ChangeElement(D, C, FRailwayTrackDraft::Rules()); }, Error));
	Is(TEXT("Preview"), FVector2D(50, 80));
	TestEqual(TEXT("Shown as in the preview"), FRailwayTrackDraft::Get().ToShown(A, 50), 60., 1e-6);
	TestTrue(TEXT("Apply"), FRailwayTrackDraft::Get().Apply(Error));
	Is(TEXT("Carried along"), FVector2D(60, 90));
	TestTrue(TEXT("Undo"), Undo());
	Range().Set(A, 25, 50, Error);
	TestTrue(TEXT("Construction"), RailwayTrackConstruction::Assign(Target(), Steel(), Error));
	Is(TEXT("A construction keeps the range"), FVector2D(25, 50));
	TestTrue(TEXT("Undo"), Undo());
	Is(TEXT("also its undo"), FVector2D(25, 50));
	TestTrue(TEXT("Split at its end"), Editing().Split(A, 50, Error));
	Is(TEXT("Split at its end"), FVector2D(25, 50));
	Select({WholeOf(A)});
	Is(TEXT("Same track again"), FVector2D(25, 50));
	TestTrue(TEXT("Split inside"), Editing().Split(A, 30, Error));
	Is(TEXT("Split inside: one part is in another track"), {});
	Undo();
	Undo();

	// The row of the panel
	const auto Panel = RailwayTrackPanels::MakeRange();
	const auto Window = SNew(SWindow).ClientSize(FVector2D(400, 200)).CreateTitleBar(false)[Panel];
	const RailwayWizardTest::FUser User{*this, [Panel]() -> TSharedPtr<SWidget> { return Panel; }};
	Select({WholeOf(A)});
	for (const TCHAR* Tag : {TEXT("Range.From"), TEXT("Range.To"), TEXT("Range.Whole"), TEXT("Range.Selected")}) TestTrue(FString(TEXT("Control ")) + Tag, User.Get(Tag).IsValid());
	return true;
}

/** Dragging in the row of stations. The mouse works on the widget itself, so no graphics are needed. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayTracksRangeDragTest, "Railway.Editor.Tracks.RangeDrag", RailwayTrackTest::TestFlags)
bool FRailwayTracksRangeDragTest::RunTest(const FString&)
{
	using namespace RailwayConstructionTest;
	FBench Bench(*this);
	FHand Hand{*this};
	auto& Draft = FRailwayTrackDraft::Get();
	Draft.Cancel();
	const FName A = Lay(Hand, Bench.S), B = Lay(Hand, Bench.S, 50);
	FText Error;
	Select({WholeOf(A)});
	Editing().SetVisualRange(A, 61.3, 100, Steel(), Error);
	const FVector2D Size(900, 400);
	const auto P = MakeShared<FRailwayHeightProfile>();
	const auto Widget = SNew(SRailwayHeightProfile, P);
	const auto Window = SNew(SWindow).ClientSize(Size).CreateTitleBar(false)[Widget];
	const FGeometry G = FGeometry::MakeRoot(FVector2f(Size), FSlateLayoutTransform());
	Widget->Tick(G, 0, 0);
	auto& Slate = FSlateApplication::Get();
	const auto Mouse = Slate.GetCursorUser();
	const auto Event = [](const FVector2D& At, FKey Key) { return FPointerEvent(0, FSlateApplication::CursorPointerIndex, At, At, TSet<FKey>{EKeys::LeftMouseButton}, Key, 0, FModifierKeysState()); };
	const auto Press = [&](const FVector2D& At)
	{
		Widget->OnMouseButtonDown(G, Event(At, EKeys::LeftMouseButton));
		FWidgetPath Path(Window, FArrangedChildren(EVisibility::Visible));
		Path.Widgets.AddWidget(FArrangedWidget(Window, G));
		Path.Widgets.AddWidget(FArrangedWidget(Widget, G));
		Mouse->SetCursorCaptor(Widget, Path);
		return TestTrue(TEXT("The mouse is captured"), Widget->HasMouseCapture());
	};
	const auto Move = [&](const FVector2D& At) { Widget->OnMouseMove(G, Event(At, EKeys::Invalid)); };
	const auto Release = [&](const FVector2D& At) { Widget->OnMouseButtonUp(G, Event(At, EKeys::LeftMouseButton)); Mouse->ReleaseCursorCapture(); };
	const auto Drag = [&](double From, double To, double Y)
	{
		if (!Press(FVector2D(P->X(From), Y))) return;
		Move(FVector2D(P->X((From + To) / 2), Y));
		Move(FVector2D(P->X(To), Y));
		Release(FVector2D(P->X(To), Y));
	};
	const double Band = P->StationBand().Top + 8, Pixel = 1 / P->PixelsPerMeter();
	const FString Before = Dump();
	Drag(10.02, 40.03, Band);
	TestTrue(TEXT("Round stations"), Range().Now() && FMath::IsNearlyEqual(Range().Now()->From, 10, 1e-9) && FMath::IsNearlyEqual(Range().Now()->To, 40, 1e-9));
	Drag(61.3 + 3 * Pixel, 25 - 3 * Pixel, Band);
	TestTrue(TEXT("Backwards, caught by a construction and a segment"), Range().Now() && Range().Now()->From == Editing().Find(A)->Range(1, 1).X && Range().Now()->To == 61.3);
	const auto Kept = Range().Now();

	// A click marks a place as before. Escape keeps the old range. Points above the row are still dragged.
	Press(FVector2D(P->X(33), Band));
	Release(FVector2D(P->X(33), Band));
	TestTrue(TEXT("Click"), Draft.Marked() && FMath::IsNearlyEqual(Draft.Marked()->Station, 33, 1e-6) && Range().Now() == Kept);
	Press(FVector2D(P->X(70), Band));
	Move(FVector2D(P->X(90), Band));
	Widget->OnKeyDown(G, FKeyEvent(EKeys::Escape, FModifierKeysState(), 0, false, 0, 0));
	Release(FVector2D(P->X(90), Band));
	TestTrue(TEXT("Escape"), Range().Now() == Kept);
	Press(FVector2D(P->X(70), Band));
	Move(FVector2D(P->X(90), Band));
	Mouse->ReleaseCursorCapture();
	Widget->OnMouseCaptureLost(FCaptureLostEvent(0, 0));
	Release(FVector2D(P->X(90), Band));
	TestTrue(TEXT("The mouse went to another window"), Range().Now() == Kept);
	TestTrue(TEXT("Nothing was changed"), Dump() == Before && !Draft.IsActive());
	const FVector2D Point(P->X(0), P->Y(P->ElevationAt(0)));
	Press(Point);
	Move(Point + FVector2D(0, -20));
	Release(Point + FVector2D(0, -20));
	TestTrue(TEXT("A height point"), Draft.IsActive() && Range().Now() == Kept);
	Draft.Cancel();
	Drag(5, 200, Band);
	TestTrue(TEXT("Beyond the end"), Range().Now() && Range().Now()->From == 5 && FMath::IsNearlyEqual(Range().Now()->To, Length(A), 1e-9));

	// Several tracks are selected and the profile shows one of them: it becomes the selected one.
	Select({WholeOf(A), WholeOf(B)});
	Widget->Tick(G, 0, 0);
	Drag(10, 20, Band);
	TestTrue(TEXT("The track of the profile is selected"), Range().Now() && Range().Now()->Track == P->Track() && URailwayEditorSubsystem::Get()->Selection().Num() == 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayTracksRangeConstructionTest, "Railway.Editor.Tracks.RangeConstruction", RailwayTrackTest::TestFlags)
bool FRailwayTracksRangeConstructionTest::RunTest(const FString&)
{
	using namespace RailwayConstructionTest;
	FBench Bench(*this);
	FHand Hand{*this};
	FRailwayTrackDraft::Get().Cancel();
	const FName A = Lay(Hand, Bench.S), B = Lay(Hand, Bench.S, 50);
	FText Error;
	for (const FVisual& V : {Steel(), Timber()}) if (!TestNotNull(TEXT("Example construction"), V.LoadSynchronous())) return false;
	const FString Laid = Dump(), Shape = Geometry(A);
	const auto Looks = [](FName Track) { return RailwayTrackConstruction::PlacesOf(Track); };

	// Range, one undo step
	Select({PieceOf(A, 1), PieceOf(A, 2)});
	int32 Steps = UndoSteps();
	auto Field = ChooseConstruction(URailwayEditorSubsystem::Get()->Selection(), Steel());
	TestTrue(TEXT("Only the range"), Looks(A).Num() == 3 && Looks(A)[1].Visual == Steel() && Looks(A)[1].Part == FRailwayTrackPart{A, 25, 75} && Looks(A)[0].Visual.IsNull() && Looks(A)[2].Visual.IsNull());
	TestTrue(TEXT("One undo step, same geometry, other track untouched"), UndoSteps() == Steps + 1 && Geometry(A) == Shape && Looks(B).Num() == 1);
	TestTrue(TEXT("The field shows it"), Field[0]->Visual == Steel() && Field[1]->Visual == Steel());
	ChooseConstruction(URailwayEditorSubsystem::Get()->Selection(), Steel());
	TestEqual(TEXT("The same again is no step"), UndoSteps(), Steps + 1);

	// Different values in the target
	Select({WholeOf(A)});
	Range().Set(A, 50, 90, Error);
	const auto Shown = [](const RailwayTrackConstruction::FTarget& T)
	{
		TArray<TStrongObjectPtr<URailwayConstructionChoice>> Pair;
		for (int32 I = 0; I < 2; ++I) Pair.Emplace(NewObject<URailwayConstructionChoice>());
		URailwayConstructionChoice::Read(Pair, T);
		return Pair[0]->Visual != Pair[1]->Visual;
	};
	TestTrue(TEXT("Two constructions in the range"), Target().Visuals.Num() == 2 && Shown(Target()));
	Range().Set(A, 80, 90, Error);
	TestTrue(TEXT("One construction in the range"), Target().Visuals.Num() == 1 && !Shown(Target()));
	Range().Set(A, 25, 75, Error);
	TestTrue(TEXT("Borders do not count"), Target().Visuals.Num() == 1 && Target().Only() == Steel());

	// The first construction of the track for the whole track, although it has it already at its start
	Range().Clear();
	TestTrue(TEXT("Different values on the whole track"), Shown(Target()));
	Steps = UndoSteps();
	ChooseConstruction({WholeOf(A)}, {});
	TestTrue(TEXT("Whole track with its first construction"), Looks(A).Num() == 1 && Dump() == Laid && UndoSteps() == Steps + 1);
	Undo();
	TestEqual(TEXT("Undo"), Looks(A).Num(), 3);
	ChooseConstruction({WholeOf(A), WholeOf(B)}, Timber());
	TestTrue(TEXT("Several tracks"), Looks(A).Num() == 1 && Looks(B).Num() == 1 && Looks(A)[0].Visual == Timber() && Looks(B)[0].Visual == Timber());

	// A gauge that does not fit is refused, and the field shows the old construction.
	Select({WholeOf(A)});
	Range().Set(A, 20, 60, Error);
	const FString Before = Dump();
	Steps = UndoSteps();
	Field = ChooseConstruction({WholeOf(A)}, Example(TEXT("DA_SYNTH_TrackVisual_1435_Steel")));
	TestTrue(TEXT("Another gauge"), Dump() == Before && UndoSteps() == Steps && Field[0]->Visual == Timber() && Field[1]->Visual == Timber());
	TestTrue(TEXT("Gauge and example in words"), RailwayTrackConstruction::Describe(Steel()).ToString().Contains(TEXT("synthetic example")) && RailwayTrackConstruction::Describe(Steel()).ToString().Contains(RailwayTrackText::Number(1000, 1).ToString()));

	// Transition at the start of the range
	FText Why;
	TestTrue(TEXT("No change on this track"), RailwayTrackConstruction::ChangeAtStart(Target(), &Why) == INDEX_NONE && !Why.IsEmpty());
	ChooseConstruction({WholeOf(A)}, Steel());
	int32 Change = RailwayTrackConstruction::ChangeAtStart(Target(), &Why);
	TestEqual(TEXT("Change at the start"), Change, 0);
	if (Editing().LargestVisualBlend(A, Change, Why) > 4)
	{
		TestTrue(TEXT("Transition"), Editing().SetVisualBlend(A, Change, 4, Error) && Looks(A)[1].BlendMeters == 4);
		TestTrue(TEXT("Too long"), !Editing().SetVisualBlend(A, Change, 1000, Error) && !Error.IsEmpty() && Looks(A)[1].BlendMeters == 4);
	}
	else AddError(TEXT("The two examples allow no transition: ") + Why.ToString());
	Range().Set(A, 60, 100, Error);
	TestEqual(TEXT("The other change"), RailwayTrackConstruction::ChangeAtStart(Target(), &Why), 1);
	Range().Set(A, 30, 100, Error);
	TestTrue(TEXT("No change here"), RailwayTrackConstruction::ChangeAtStart(Target(), &Why) == INDEX_NONE && !Why.IsEmpty());
	Range().Clear();
	TestTrue(TEXT("No range"), RailwayTrackConstruction::ChangeAtStart(Target(), &Why) == INDEX_NONE && !Why.IsEmpty());
	TestEqual(TEXT("Geometry"), Geometry(A), Shape);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayTracksOwnCopyTest, "Railway.Editor.Tracks.OwnCopy", RailwayTrackTest::TestFlags)
bool FRailwayTracksOwnCopyTest::RunTest(const FString&)
{
	using namespace RailwayConstructionTest;
	namespace Construction = RailwayTrackConstruction;
	// The assets of the route lie in a folder of their own, so that the project is not touched.
	const FString Id = FGuid::NewGuid().ToString().Left(8), Folder = FPaths::ConvertRelativePathToFull(FPaths::AutomationTransientDir() / TEXT("RailwayOwnCopy") / Id) + TEXT("/"), Mount = TEXT("/RailwayOwnCopyTest_") + Id + TEXT("/");
	IFileManager::Get().MakeDirectory(*Folder, true);
	FPackageName::RegisterMountPoint(Mount, Folder);
	ON_SCOPE_EXIT
	{
		for (TObjectIterator<UPackage> It; It; ++It)
			if (It->GetName().StartsWith(Mount))
			{
				ResetLoaders(*It);
				It->SetDirtyFlag(false);
				ForEachObjectWithPackage(*It, [](UObject* Object) { Object->ClearFlags(RF_Standalone); return true; }, EGetObjectsFlags::None);
			}
		FPackageName::UnRegisterMountPoint(Mount, Folder);
		IFileManager::Get().DeleteDirectory(*Folder, false, true);
	};
	FBench Bench(*this);
	auto* Route = Bench.Test.Route.Get();
	Route->DefinitionId = FName(TEXT("Own") + Id);
	Route->Rename(TEXT("Own"), CreatePackage(*(Mount + TEXT("Own"))), REN_DontCreateRedirectors | REN_NonTransactional);
	FText Error;
	URailwayEditorSubsystem::Get()->CloseRoute();
	for (TActorIterator<ARailwayRouteAnchor> It(Bench.Test.World); It; ++It)
	{
		It->Route = Route;
		TestTrue(TEXT("Anchor"), It->RegisterRoute(Error));
	}
	if (!TestTrue(TEXT("Route with a folder: ") + Error.ToString(), URailwayEditorSubsystem::Get()->OpenRoute(Route, Error))) return false;
	FHand Hand{*this};
	FRailwayTrackDraft::Get().Cancel();
	const FName A = Lay(Hand, Bench.S), B = Lay(Hand, Bench.S, 50);
	if (!TestTrue(TEXT("Tracks beside the route"), Editing().Tracks().Num() == 2 && Editing().Assets()[0]->GetPackage()->GetName().StartsWith(Mount))) return false;
	const auto* Original = Steel().LoadSynchronous();
	const auto* OriginalBed = Original ? Original->Trackbed.LoadSynchronous() : nullptr;
	if (!TestNotNull(TEXT("Example with a trackbed"), OriginalBed)) return false;
	const auto HashOf = [](const UObject* Asset) { FString File; return FPackageName::DoesPackageExist(Asset->GetPackage()->GetName(), &File) ? LexToString(FMD5Hash::HashFile(*File)) : FString(); };
	const FString VisualFile = HashOf(Original), BedFile = HashOf(OriginalBed);
	const auto Files = [&Folder] { TArray<FString> Found; IFileManager::Get().FindFiles(Found, *(Folder / TEXT("*")), true, false); Found.Sort(); return FString::Join(Found, TEXT(" ")); };

	Select({WholeOf(A)});
	TestFalse(TEXT("Simple rails cannot be copied"), Construction::MakeOwnCopy(Target(), Error));
	Range().Set(A, 20, 60, Error);
	TestTrue(TEXT("Steel in a range"), Construction::Assign(Target(), Steel(), Error));
	TestTrue(TEXT("Values of the plugin"), Construction::WhyNotEditable(Steel()).ToString().Contains(TEXT("Press Make Own Copy")));
	TestTrue(TEXT("Values of the plugin cannot be changed"), !Construction::Change(Steel(), [](auto& V, auto*, FText&) { V.SleeperSpacingMeters = 1; return true; }, INVTEXT("Test"), Error) && Original->SleeperSpacingMeters != 1);

	// Failures leave nothing behind.
	const FString Before = Dump(), Empty = Files();
	int32 Steps = UndoSteps();
	TestTrue(TEXT("Not saved"), !Construction::MakeOwnCopy(Target(), Error, [](const TArray<UPackage*>&) { return false; }) && Error.ToString().Contains(TEXT("not changed")));
	TestTrue(TEXT("Only one of two saved"), !Construction::MakeOwnCopy(Target(), Error, [](const TArray<UPackage*>& Packages) { return UEditorLoadingAndSavingUtils::SavePackages({Packages[0]}, false); }));
	TestTrue(TEXT("No file, no step, same track"), Files() == Empty && UndoSteps() == Steps && Dump() == Before);

	// The copy
	TestTrue(TEXT("Copy: ") + Error.ToString(), Construction::MakeOwnCopy(Target(), Error));
	const FVisual Own = Target().Only();
	const auto* Copy = Own.LoadSynchronous();
	const auto* Bed = Copy ? Copy->Trackbed.LoadSynchronous() : nullptr;
	if (!TestTrue(TEXT("The range uses the copy"), Bed && Copy != Original && Bed != OriginalBed)) return false;
	AddInfo(FString::Printf(TEXT("Copies: %s, %s"), *Copy->GetPathName(), *Bed->GetPathName()));
	TestTrue(TEXT("Beside the route, saved"), Copy->GetPathName().StartsWith(Mount) && Bed->GetPathName().StartsWith(Mount) && !Copy->GetPackage()->IsDirty() && !Bed->GetPackage()->IsDirty() && !HashOf(Copy).IsEmpty() && !HashOf(Bed).IsEmpty());
	TestTrue(TEXT("Own IDs"), Copy->DefinitionId != Original->DefinitionId && Bed->DefinitionId != OriginalBed->DefinitionId && Copy->DefinitionId == Copy->GetFName());
	TestTrue(TEXT("Parts are shared"), Copy->Sleeper == Original->Sleeper && Copy->Fasteners == Original->Fasteners && Copy->RailProfile == Original->RailProfile && Copy->RailMesh == Original->RailMesh && Bed->Materials == OriginalBed->Materials);
	TestTrue(TEXT("Still an example with its source"), Copy->Provenance.bSynthetic == Original->Provenance.bSynthetic && Copy->Provenance.Source == Original->Provenance.Source);
	TestTrue(TEXT("The original is unchanged"), HashOf(Original) == VisualFile && HashOf(OriginalBed) == BedFile && !Original->GetPackage()->IsDirty());
	TestFalse(TEXT("The failed copies have not used up a name"), Copy->GetName().EndsWith(TEXT("_2")) || Copy->GetName().EndsWith(TEXT("_3")));
	TestEqual(TEXT("One undo step"), UndoSteps(), Steps + 1);
	TestTrue(TEXT("Undo: the original is back, the copy stays"), Undo() && Dump() == Before && !HashOf(Copy).IsEmpty());
	const FString Saved = HashOf(Copy);
	TestTrue(TEXT("A second copy"), Construction::MakeOwnCopy(Target(), Error));
	const FVisual Second = Target().Only();
	TestTrue(TEXT("Another name and ID, the first is not overwritten"), Second != Own && Second.LoadSynchronous()->DefinitionId != Copy->DefinitionId && Second->Trackbed != Copy->Trackbed && HashOf(Copy) == Saved);
	TestTrue(TEXT("Copy of a copy"), Construction::MakeOwnCopy(Target(), Error) && !Target().Only().GetAssetName().Contains(TEXT("_Own") + Id));
	Undo();

	// A folder that cannot be written: a file has its name.
	{
		FFileHelper::SaveStringToFile(TEXT("no folder"), *(Folder / TEXT("Blocked")));
		const FString Now = Dump(), Known = Files();
		Steps = UndoSteps();
		FPackageName::UnRegisterMountPoint(Mount, Folder);
		FPackageName::RegisterMountPoint(Mount, Folder / TEXT("Blocked/"));
		const bool bCopied = Construction::MakeOwnCopy(Target(), Error);
		FPackageName::UnRegisterMountPoint(Mount, Folder / TEXT("Blocked/"));
		FPackageName::RegisterMountPoint(Mount, Folder);
		TestTrue(TEXT("Folder that cannot be written: ") + Error.ToString(), !bCopied && Error.ToString().Contains(TEXT("cannot be written")));
		TestTrue(TEXT("Nothing happened"), Dump() == Now && Files() == Known && UndoSteps() == Steps);
	}

	// Values of the copy
	const TStrongObjectPtr<URailwayConstructionValues> Values(NewObject<URailwayConstructionValues>());
	TestTrue(TEXT("Values can be read and changed"), Values->Read(Second) && Construction::WhyNotEditable(Second).IsEmpty());
	auto* V = Second.Get();
	auto* VB = V->Trackbed.Get();
	int32 Rebuilt = 0;
	const auto Handle = FCoreUObjectDelegates::OnObjectPropertyChanged.AddLambda([&](UObject* Object, FPropertyChangedEvent&) { Rebuilt += Object == V || Object == VB; });
	Steps = UndoSteps();
	const double Spacing = V->SleeperSpacingMeters;
	Set(*Values, TEXT("SleeperSpacingMeters"), .8);
	TestTrue(TEXT("Sleeper spacing, one step, one message to the renderer"), V->SleeperSpacingMeters == .8 && UndoSteps() == Steps + 1 && Rebuilt == 1);
	Set(*Values, TEXT("SleeperSpacingMeters"), .8);
	TestEqual(TEXT("Leaving the field is no step"), UndoSteps(), Steps + 1);
	TestTrue(TEXT("Undo of a value"), Undo() && V->SleeperSpacingMeters == Spacing);
	Values->Read(Second);
	Steps = UndoSteps();
	const auto Refused = [&](const TCHAR* What, FName Name, double Value)
	{
		const double Old = *URailwayConstructionValues::StaticClass()->FindPropertyByName(Name)->ContainerPtrToValuePtr<double>(Values.Get());
		Set(*Values, Name, Value);
		TestTrue(FString(TEXT("Refused: ")) + What, UndoSteps() == Steps && *URailwayConstructionValues::StaticClass()->FindPropertyByName(Name)->ContainerPtrToValuePtr<double>(Values.Get()) == Old);
	};
	Refused(TEXT("no spacing"), TEXT("SleeperSpacingMeters"), 0);
	Refused(TEXT("sleepers inside each other"), TEXT("SleeperSpacingMeters"), .01);
	Refused(TEXT("negative gauge"), TEXT("GaugeMillimeters"), -5);
	Refused(TEXT("gauge that the track does not have"), TEXT("GaugeMillimeters"), 1435);
	Refused(TEXT("no width"), TEXT("TopWidthLeftMeters"), 0);
	Refused(TEXT("no depth"), TEXT("DepthMeters"), -1);
	Refused(TEXT("not a number"), TEXT("TopHeightMeters"), NAN);
	if (VB->Form == ERailwayTrackbedForm::Ballast) Refused(TEXT("no slope"), TEXT("SideSlopeRight"), 0);
	Set(*Values, TEXT("RailProfile"), TSoftObjectPtr<URailwayRailProfileDefinition>());
	Set(*Values, TEXT("Sleeper"), TSoftObjectPtr<URailwaySleeperDefinition>());
	if (V->RailGeometryMode == ERailwayRailGeometryMode::ProceduralProfile) TestTrue(TEXT("A rail is needed"), !V->RailProfile.IsNull());
	if (!V->Fasteners.IsEmpty()) TestTrue(TEXT("Fasteners need sleepers"), !V->Sleeper.IsNull());
	Set(*Values, TEXT("Sleeper"), Timber().LoadSynchronous()->Sleeper);
	TestTrue(TEXT("Another sleeper"), V->Sleeper == Timber()->Sleeper);
	Set(*Values, TEXT("DepthMeters"), .45);
	Set(*Values, TEXT("TopWidthRightMeters"), 1.9);
	TestTrue(TEXT("Trackbed"), VB->DepthMeters == .45 && VB->TopWidthRightMeters == 1.9 && OriginalBed->DepthMeters != .45);
	TArray<FText> Problems;
	TestTrue(TEXT("Always valid"), V->Validate(Problems) && VB->Validate(Problems));
	if (!VB->MaterialRegionNames.IsEmpty())
	{
		auto Materials = Values->TrackbedMaterials;
		Materials.Add(VB->MaterialRegionNames[0], nullptr);
		Set(*Values, TEXT("TrackbedMaterials"), Materials);
		TestTrue(TEXT("Material"), VB->Materials.Num() == VB->MaterialRegionNames.Num() && VB->Materials[0].IsNull());
	}
	FCoreUObjectDelegates::OnObjectPropertyChanged.Remove(Handle);

	// Who uses it
	TestEqual(TEXT("Used by one track"), Construction::UsedBy(Second).Num(), 1);
	Select({WholeOf(B)});
	TestTrue(TEXT("Also in the other track"), Construction::Assign(Target(), Second, Error));
	TestEqual(TEXT("Used by two tracks"), Construction::UsedBy(Second).Num(), 2);
	Copy = Own.LoadSynchronous();
	const_cast<URailwayTrackVisualDefinition*>(Copy)->Trackbed = VB;
	TestEqual(TEXT("A shared trackbed counts"), Construction::UsedBy(Own).Num(), 2);

	// A bed of single points gets its simple form only when it is asked for.
	Select({WholeOf(A)});
	Range().Clear();
	TestTrue(TEXT("Construction with a free bed"), Construction::Assign(Target(), Free(), Error) && Construction::MakeOwnCopy(Target(), Error));
	auto* FreeBed = Target().Only().LoadSynchronous()->Trackbed.LoadSynchronous();
	const auto Points = FreeBed->MakeTopSurface();
	TestTrue(TEXT("Free as before"), FreeBed->Form == ERailwayTrackbedForm::Free);
	Steps = UndoSteps();
	TestTrue(TEXT("Simple form: ") + Error.ToString(), Construction::UseSimpleForm(Target().Only(), Error) && FreeBed->Form == ERailwayTrackbedForm::Ballast && UndoSteps() == Steps + 1);
	const auto Simple = FreeBed->MakeTopSurface();
	TestTrue(TEXT("Same outline"), Simple[0].PositionMeters.Equals(Points[0].PositionMeters, 2e-3) && Simple.Last().PositionMeters.Equals(Points.Last().PositionMeters, 2e-3));
	AddInfo(FString::Printf(TEXT("Simple form: top %g / %g m, height %g m, crown %g m, slopes %g / %g, depth %g m"), FreeBed->TopWidthLeftMeters, FreeBed->TopWidthRightMeters, FreeBed->TopHeightMeters, FreeBed->CrownMeters, FreeBed->SideSlopeLeft, FreeBed->SideSlopeRight, FreeBed->DepthMeters));
	TestTrue(TEXT("Undo: the points again"), Undo() && FreeBed->Form == ERailwayTrackbedForm::Free);
	return true;
}

/** The category in the real panel. Its rows appear without graphics when the window is painted by hand. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayTracksConstructionPanelTest, "Railway.Editor.Tracks.ConstructionPanel", RailwayTrackTest::TestFlags)
bool FRailwayTracksConstructionPanelTest::RunTest(const FString&)
{
	using namespace RailwayConstructionTest;
	FBench Bench(*this);
	FHand Hand{*this};
	FRailwayTrackDraft::Get().Cancel();
	const FName A = Lay(Hand, Bench.S), B = Lay(Hand, Bench.S, 50);
	FText Error;
	Editing().SetVisualRange(A, 25, 75, Steel(), Error);
	Select({WholeOf(A)});
	const RailwayTrackTest::FOpenGroups Groups;
	const auto Panel = RailwayWorkspace::MakeProperties();
	const auto Window = SNew(SWindow).ClientSize(FVector2D(420, 1600)).CreateTitleBar(false)[Panel];
	FSlateApplication::Get().AddWindow(Window, false);
	ON_SCOPE_EXIT { Window->DestroyWindowImmediately(); };
	const auto Paint = [&]
	{
		++GFrameCounter; // new rows are made by a timer of the editor, once per frame
		GEditor->GetTimerManager()->Tick(.016f);
		for (int32 I = 0; I < 4; ++I)
		{
			FSlateApplication::Get().Tick();
			Window->MarkPrepassAsDirty();
			Window->SlatePrepass(1);
			FSlateWindowElementList Elements(Window);
			Window->PaintWindow(FSlateApplication::Get().GetCurrentTime() + I, .016f, Elements, FWidgetStyle(), true);
		}
	};
	const auto TextOf = [&](const TCHAR* Tag) { const auto W = RailwayWizardTest::Find(Panel, Tag); return W ? StaticCastSharedPtr<STextBlock>(W)->GetText().ToString() : FString(); };
	const auto Has = [&](const TCHAR* Tag) { return RailwayWizardTest::Find(Panel, Tag).IsValid(); };
	Paint();
	if (!Has(TEXT("Construction.AppliesTo")))
	{
		AddInfo(TEXT("NOT RUN: the rows of the details view do not appear without a renderer"));
		return true;
	}
	TestTrue(TEXT("Whole track: ") + TextOf(TEXT("Construction.AppliesTo")), TextOf(TEXT("Construction.AppliesTo")).Contains(TEXT("whole track")));
	TestTrue(TEXT("Rows"), Has(TEXT("Construction.Copy")) && Has(TEXT("Construction.Transition")) && Has(TEXT("Construction.Places")));
	TestFalse(TEXT("The values start collapsed"), Has(TEXT("Construction.UsedBy")));
	TestTrue(TEXT("Several constructions: no copy, no transition"), !RailwayWizardTest::Find(Panel, TEXT("Construction.Copy"))->IsEnabled() && !RailwayWizardTest::Find(Panel, TEXT("Construction.Transition"))->IsEnabled());
	Range().Set(A, 25, 75, Error);
	Paint();
	TestTrue(TEXT("Range: ") + TextOf(TEXT("Construction.AppliesTo")), TextOf(TEXT("Construction.AppliesTo")).Contains(TEXT("range")) && TextOf(TEXT("Construction.AppliesTo")).Contains(TEXT("synthetic example")));
	TestTrue(TEXT("Copy and transition"), RailwayWizardTest::Find(Panel, TEXT("Construction.Copy"))->IsEnabled() && RailwayWizardTest::Find(Panel, TEXT("Construction.Transition"))->IsEnabled());
	Select({WholeOf(A), WholeOf(B)});
	Paint();
	TestTrue(TEXT("Several tracks: ") + TextOf(TEXT("Construction.AppliesTo")), TextOf(TEXT("Construction.AppliesTo")).Contains(TEXT("2 whole tracks")) && !Has(TEXT("Construction.Places")));
	const auto Row = RailwayWizardTest::Find(Panel, TEXT("Range.Selected"));
	TestTrue(TEXT("No range for several tracks"), Row && !Row->IsEnabled());

	// A click in the panel: the range that a user has typed gets the copy.
	Select({WholeOf(A)});
	Paint();
	const RailwayWizardTest::FUser User{*this, [Panel]() -> TSharedPtr<SWidget> { return Panel; }};
	TestTrue(TEXT("Range for one track"), RailwayWizardTest::Find(Panel, TEXT("Range.Selected"))->IsEnabled());
	// By keyboard: this window is painted by hand, so with a renderer the mouse does not find its parts. Change.Tour uses the mouse.
	const auto Press = [&](const TCHAR* Tag)
	{
		const auto Button = User.Get(Tag);
		if (!Button || !TestTrue(FString(TEXT("Enabled: ")) + Tag, Button->IsEnabled())) return;
		const FKeyEvent Space(EKeys::SpaceBar, FModifierKeysState(), 0, false, 0, 0);
		FSlateApplication::Get().SetKeyboardFocus(Button, EFocusCause::Navigation);
		FSlateApplication::Get().ProcessKeyDownEvent(Space);
		FSlateApplication::Get().ProcessKeyUpEvent(Space);
	};
	const auto Type = [&](const TCHAR* Tag, const TCHAR* Text)
	{
		User.Type(Tag, Text);
		const FKeyEvent Enter(EKeys::Enter, FModifierKeysState(), 0, false, 13, 13);
		FSlateApplication::Get().ProcessKeyDownEvent(Enter);
		FSlateApplication::Get().ProcessKeyUpEvent(Enter);
		Paint();
	};
	Type(TEXT("Range.From"), TEXT("30"));
	Type(TEXT("Range.To"), TEXT("60"));
	TestTrue(TEXT("Typed range"), Range().Now() == FRailwayTrackPart{A, 30, 60});
	const int32 Steps = UndoSteps();
	Press(TEXT("Construction.Copy"));
	Paint();
	TestTrue(TEXT("Own copy by the button, one step"), UndoSteps() == Steps + 1 && Target().Visuals.Num() == 1 && Target().Only() != Steel() && RailwayTrackConstruction::WhyNotEditable(Target().Only()).IsEmpty());
	Range().Set(A, 25, 30, Error);
	Paint();
	Type(TEXT("Construction.Transition"), TEXT("0"));
	TestTrue(TEXT("Leaving the transition changes nothing"), UndoSteps() == Steps + 1);
	// The group with the values, opened as a user does it. The editor remembers that, so the setting comes back.
	{
		const TCHAR *Section = TEXT("DetailPropertyExpansion"), *Key = TEXT("RailwayTrackProperties");
		FString Remembered;
		const bool bRemembered = GConfig->GetString(Section, Key, Remembered, GEditorPerProjectIni);
		FDetailsViewArgs Args;
		Args.NameAreaSettings = FDetailsViewArgs::HideNameArea;
		const auto Details = FModuleManager::LoadModuleChecked<FPropertyEditorModule>("PropertyEditor").CreateDetailView(Args);
		Window->SetContent(Details);
		const TStrongObjectPtr<URailwayTrackProperties> Properties(NewObject<URailwayTrackProperties>());
		Properties->Read(WholeOf(A));
		const auto Seen = [&](const TCHAR* Tag) { return RailwayWizardTest::Find(Details, Tag); };
		const auto Says = [&](const TCHAR* Tag) { const auto W = Seen(Tag); return W ? StaticCastSharedPtr<STextBlock>(W)->GetText().ToString() : FString(); };
		const auto Open = [&](double From, double To)
		{
			Range().Set(A, From, To, Error);
			Details->SetObject(Properties.Get(), true);
			Paint();
			Details->SetRootExpansionStates(true, true);
			Paint();
		};
		Open(65, 70);
		TestTrue(TEXT("Values of the plugin are read-only: ") + Says(TEXT("Construction.WhyNot")), Says(TEXT("Construction.WhyNot")).Contains(TEXT("belongs to the plugin. Press Make Own Copy.")));
		TestTrue(TEXT("Used by: ") + Says(TEXT("Construction.UsedBy")), Says(TEXT("Construction.UsedBy")).StartsWith(TEXT("Used by 1 track. ")));
		Open(35, 55);
		TestTrue(TEXT("Values of the copy can be changed"), !Seen(TEXT("Construction.WhyNot")) && Seen(TEXT("Construction.UsedBy")) && Seen(TEXT("Construction.Datum")));
		Open(20, 70);
		TestTrue(TEXT("Several constructions: ") + Says(TEXT("Construction.WhyNot")), !Says(TEXT("Construction.WhyNot")).IsEmpty() && !Seen(TEXT("Construction.UsedBy")));
		// The rows follow when only the construction changes, not the selection.
		Open(35, 55);
		TestTrue(TEXT("Free bed"), RailwayTrackConstruction::Assign(Target(), Free(), Error) && RailwayTrackConstruction::MakeOwnCopy(Target(), Error));
		Paint();
		Details->SetRootExpansionStates(true, true);
		Paint();
		TestTrue(TEXT("Simple form is offered"), Seen(TEXT("Construction.SimpleForm")) && !Seen(TEXT("Construction.Datum")));
		TestTrue(TEXT("Simple form"), RailwayTrackConstruction::UseSimpleForm(Target().Only(), Error));
		Paint();
		TestTrue(TEXT("Its values are shown"), !Seen(TEXT("Construction.SimpleForm")) && Seen(TEXT("Construction.Datum")));
		Details->SetObject(nullptr);
		Window->SetContent(Panel);
		if (bRemembered) GConfig->SetString(Section, Key, *Remembered, GEditorPerProjectIni);
		else GConfig->RemoveKey(Section, Key, GEditorPerProjectIni);
		Paint();
	}
	Press(TEXT("Range.Whole"));
	TestFalse(TEXT("Whole Track"), Range().Now().IsSet());

	// A low panel with a preview: everything can be reached by scrolling, and the range does not push Apply and Cancel down.
	{
		TestTrue(TEXT("Preview"), FRailwayTrackDraft::Get().Change(A, [](const Railway::Track::FTrackAlignmentDesc& D) { Railway::Edit::FElementChange C{0}; C.Length = 35; return Railway::Edit::ChangeElement(D, C, FRailwayTrackDraft::Rules()); }, Error));
		const auto Low = SNew(SWindow).ClientSize(FVector2D(260, 300)).CreateTitleBar(false)[RailwayWorkspace::MakeProperties()];
		FSlateApplication::Get().AddWindow(Low, false);
		const auto PaintLow = [&]
		{
			for (int32 I = 0; I < 4; ++I)
			{
				Low->MarkPrepassAsDirty();
				Low->SlatePrepass(1);
				FSlateWindowElementList Elements(Low);
				Low->PaintWindow(FSlateApplication::Get().GetCurrentTime() + I, .016f, Elements, FWidgetStyle(), true);
			}
		};
		PaintLow();
		const auto Place = [&](const TCHAR* Tag)
		{
			const auto W = RailwayWizardTest::Find(Low, Tag);
			return TestTrue(FString(TEXT("In the low panel: ")) + Tag, W.IsValid()) ? W->GetTickSpaceGeometry() : FGeometry();
		};
		// Apply, Cancel and what is selected are in the window all the time, whatever is scrolled below them.
		const auto Pinned = [&](const TCHAR* When)
		{
			for (const TCHAR* Tag : {TEXT("Properties.Title"), TEXT("Properties.Scope"), TEXT("Change.Apply"), TEXT("Change.Cancel")})
			{
				const FGeometry G = Place(Tag);
				const double Top = G.GetAbsolutePosition().Y - Low->GetTickSpaceGeometry().GetAbsolutePosition().Y;
				TestTrue(FString::Printf(TEXT("%s, %s: from %.0f to %.0f of 300"), When, Tag, Top, Top + G.GetLocalSize().Y), G.GetLocalSize().Y > 4 && Top >= 0 && Top + G.GetLocalSize().Y <= 300);
			}
		};
		Pinned(TEXT("At the top"));
		StaticCastSharedPtr<SScrollBox>(RailwayWizardTest::Find(Low, TEXT("Properties.Scroll")))->ScrollToEnd(); // parts outside of the window have no place
		PaintLow();
		Pinned(TEXT("Scrolled to the end"));
		TestTrue(TEXT("The values keep their height"), Place(TEXT("Properties.Values")).GetLocalSize().Y >= 299);
		Low->DestroyWindowImmediately();
		FRailwayTrackDraft::Get().Cancel();
	}
	Select({});
	Paint();
	return true;
}
#endif
