#pragma once

// Shared by the tests of the route wizard and of the geodata import.
#if WITH_DEV_AUTOMATION_TESTS
#include "AssetRegistry/IAssetRegistry.h"
#include "CrsCatalog.h"
#include "Editor.h"
#include "Engine/Level.h"
#include "Engine/StaticMeshActor.h"
#include "EditorModeManager.h"
#include "EditorModes.h"
#include "EngineUtils.h"
#include "FileHelpers.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Docking/TabManager.h"
#include "GeoCore/RouteFrame.h"
#include "GeoUnreal/RailwayGeoSubsystem.h"
#include "GeoUnreal/RailwayRouteAnchor.h"
#include "HAL/FileManager.h"
#include "ImageCore.h"
#include "ImageUtils.h"
#include "LevelEditor.h"
#include "LevelEditorSubsystem.h"
#include "LevelEditorViewport.h"
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Misc/SecureHash.h"
#include "ObjectTools.h"
#include "RailwayDefinitions.h"
#include "RailwayEditorExtensions.h"
#include "RailwayEditorMode.h"
#include "RailwayEditorModeToolkit.h"
#include "RailwayEditorSubsystem.h"
#include "RailwayRouteCreation.h"
#include "RailwayRouteOutline.h"
#include "RailwayWorkspace.h"
#include "RHIGlobals.h"
#include "SRailwayRouteWizard.h"
#include "Tests/AutomationCommon.h"
#include "UObject/StrongObjectPtr.h"
#include "Widgets/Docking/SDockTab.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/SWindow.h"
#include "WorldPartition/WorldPartition.h"
#include "WorldPartition/WorldPartitionHandle.h"

namespace RailwayWizardTest
{
constexpr auto WizardTestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter;
using enum ERailwayWizardPage;

/** Provisional test data near Gernrode (SELKETALBAHN_REFERENCE): not surveyed, height system unknown. */
inline FRailwayRouteDraft Gernrode()
{
	auto Draft = RailwayWizard::MakeDraft();
	Draft.bTerrain = Draft.bEnvironment = false; // tests of Build 006.5 turn them on
	RailwayWizard::SetName(Draft, TEXT("Wizard Test ") + FGuid::NewGuid().ToString().Right(8));
	Draft.Latitude = TEXT("51.730031");
	Draft.Longitude = TEXT("11.149353");
	Draft.Height = TEXT("204");
	Draft.Heading = TEXT("90");
	Draft.HeightSource = ERailwayDraftHeightSource::Estimate;
	Draft.Gauge = ERailwayDraftGauge::Mm1000;
	Draft.Place = TEXT("Harz");
	return Draft;
}

inline bool Has(const TArray<FRailwayWizardIssue>& Issues, FName Code, ERailwayIssueSeverity Severity = ERailwayIssueSeverity::Error)
{
	return Issues.ContainsByPredicate([&](const auto& Issue) { return Issue.Code == Code && Issue.Severity == Severity && !Issue.What.IsEmpty() && !Issue.Fix.IsEmpty(); });
}

/** All content files with their hashes: shows any side effect. */
inline TMap<FString, FString> Content()
{
	TArray<FString> Files, Folders;
	IFileManager::Get().FindFilesRecursive(Files, *FPaths::ProjectContentDir(), TEXT("*"), true, true);
	TMap<FString, FString> Result;
	for (const FString& File : Files) Result.Add(File, IFileManager::Get().DirectoryExists(*File) ? FString(TEXT("folder")) : LexToString(FMD5Hash::HashFile(*File)));
	return Result;
}

inline bool Same(FAutomationTestBase& Test, const FString& What, const TMap<FString, FString>& Before, const TMap<FString, FString>& After)
{
	bool bSame = true;
	for (const auto& File : Before)
		if (const FString* Now = After.Find(File.Key); !Now || *Now != File.Value) bSame = Test.TestTrue(What + TEXT(": lost or changed ") + File.Key, false);
	for (const auto& File : After)
		if (!Before.Contains(File.Key)) bSame = Test.TestTrue(What + TEXT(": left over ") + File.Key, false);
	return bSame;
}

/** Drafts go to a folder of their own, so that drafts of the user stay out of the test. */
struct FScope
{
	FString Drafts = FPaths::ProjectSavedDir() / TEXT("RailwayEditor/WizardTest") / FGuid::NewGuid().ToString();
	FScope()
	{
		RailwayDrafts::SetFolder(Drafts);
		UEditorLoadingAndSavingUtils::NewBlankMap(false);
	}
	~FScope()
	{
		FRailwayRouteCreation::Fault = nullptr;
		RailwayDrafts::SetFolder({});
		IFileManager::Get().DeleteDirectory(*Drafts, false, true);
		URailwayEditorSubsystem::Get()->CloseRoute();
	}
};

inline bool RunAll(FRailwayRouteCreation& Creation, FText& Error)
{
	while (!Creation.IsFinished())
		if (!Creation.Run(Error)) return false;
	return true;
}

inline bool UndoAll(FAutomationTestBase& Test, FRailwayRouteCreation& Creation)
{
	const auto Plan = Creation.PlanUndo();
	for (const auto& Item : Plan) Test.TestTrue(FString::Printf(TEXT("%s can be removed: %s"), *Item.File, *Item.Reason.ToString()), Item.bRemove);
	FText Error;
	const bool bDone = Creation.Undo(Plan, Error);
	return Test.TestTrue(TEXT("Undo: ") + Error.ToString(), bDone);
}

/** Removes the content of a route that a test changed on purpose. Its folders belong to the test: they contain a random ID. */
inline void Purge(const TMap<FString, FString>& Clean, const FRailwayRouteDraft& Draft)
{
	URailwayEditorSubsystem::Get()->CloseRoute();
	UEditorLoadingAndSavingUtils::NewBlankMap(false);
	TArray<FString> Folders = ULevel::GetExternalActorsPaths(RailwayWizard::LevelPackage(Draft));
	Folders.Append(ULevel::GetExternalObjectsPaths(RailwayWizard::LevelPackage(Draft)));
	Folders.Add(Draft.Folder);
	TArray<FString> Files;
	for (const FString& Folder : Folders)
	{
		FString Path = FPackageName::LongPackageNameToFilename(Folder);
		if (!Path.Contains(Draft.RouteId) || Clean.Contains(Path)) continue;
		IFileManager::Get().FindFilesRecursive(Files, *Path, TEXT("*"), true, false, false);
		for (const FString& File : Files) // a loaded asset keeps its file open
			if (FString Name; FPackageName::TryConvertFilenameToLongPackageName(File, Name))
				if (UPackage* Package = FindPackage(nullptr, *Name)) ResetLoaders(Package);
		IFileManager::Get().DeleteDirectory(*Path, false, true);
		while (!Clean.Contains(Path = FPaths::GetPath(Path)) && Path.Len() > FPaths::ProjectContentDir().Len())
			if (!IFileManager::Get().DeleteDirectory(*Path, false, false)) break; // only while empty
	}
	IAssetRegistry::GetChecked().ScanModifiedAssetFiles(Files);
	// Assets that are still in memory must not be written again when a later test saves everything.
	for (TObjectIterator<UPackage> It; It; ++It)
		if (It->GetName().Contains(Draft.RouteId)) It->SetDirtyFlag(false);
}

inline void CheckRoute(FAutomationTestBase& Test, const FRailwayRouteDraft& Draft)
{
	const TArray<FString> Packages = RailwayWizard::AssetPackages(Draft);
	const auto* Route = LoadObject<URailwayRouteDefinition>(nullptr, *(Packages[2] + TEXT(".") + Draft.RouteId));
	if (!Test.TestNotNull(TEXT("Route asset"), Route)) return;
	const auto* Geo = Route->Geo.LoadSynchronous();
	const auto* Terrain = Route->Terrain.LoadSynchronous();
	if (!Test.TestTrue(TEXT("Linked assets"), Geo && Terrain && Terrain->Geo == Route->Geo)) return;
	Test.TestTrue(TEXT("Place, author and default gauge"), Route->Region.ToString() == Draft.Place && Route->Author == Draft.Author && Route->DefaultGaugeMeters == RailwayWizard::GaugeMeters(Draft) && Route->DefaultGaugeMeters > 0);
	Test.TestTrue(TEXT("Origin is locked"), Geo->bOriginLocked && Geo->OriginGroupHash == Geo->ComputeOriginGroupHash());
	Test.TestTrue(TEXT("Terrain is not shown as imported"), Terrain->RuntimeData.IsNull() && Terrain->Sources.IsEmpty());
	Test.TestEqual(TEXT("Corridor"), Terrain->Corridor.HalfWidthsMeters, TArray<double>{3000});
	UWorld* World = GEditor->GetEditorWorldContext().World();
	Test.TestEqual(TEXT("Level is open"), World->GetPackage()->GetName(), RailwayWizard::LevelPackage(Draft));
	Test.TestTrue(TEXT("World Partition"), World->IsPartitionedWorld());
	Test.TestTrue(TEXT("The route knows its level"), Route->Level.ToSoftObjectPath() == FSoftObjectPath(World) && !Route->GetPackage()->IsDirty());
	TArray<ARailwayRouteAnchor*> Anchors;
	for (TActorIterator<ARailwayRouteAnchor> It(World); It; ++It)
		if (It->Route.ToSoftObjectPath() == FSoftObjectPath(Route)) Anchors.Add(*It);
	if (!Test.TestEqual(TEXT("One anchor"), Anchors.Num(), 1)) return;
	Test.TestTrue(TEXT("Anchor place"), Anchors[0]->GetActorLocation().Equals(RailwayWizard::AnchorLocation(Draft), 1.e-3) && Anchors[0]->GetActorRotation().IsZero());
	Test.TestTrue(TEXT("Nothing is left unsaved"), RailwayWizard::UnsavedLevelPackages().IsEmpty());
	if (!Draft.bGeographic) return;
	const auto* Frames = UWorld::GetSubsystem<URailwayGeoSubsystem>(World);
	const auto Origin = Frames->WorldToGeographic(Route->DefinitionId, Anchors[0]->GetActorLocation());
	if (!Test.TestTrue(TEXT("Geographic frame"), Origin.IsSet())) return;
	Test.TestEqual(TEXT("Latitude"), FMath::RadiansToDegrees(Origin->Geographic.LatRad), 51.730031, 1.e-9);
	Test.TestEqual(TEXT("Longitude"), FMath::RadiansToDegrees(Origin->Geographic.LonRad), 11.149353, 1.e-9);
	Test.TestEqual(TEXT("Height"), Origin->Geographic.HeightM, 204., 1.e-4);
	// Direction 90: route +X points east.
	const auto East = Frames->WorldToGeographic(Route->DefinitionId, Anchors[0]->GetActorLocation() + FVector(100000, 0, 0));
	Test.TestTrue(TEXT("+X is east"), East && East->Geographic.LonRad > Origin->Geographic.LonRad && FMath::Abs(East->Geographic.LatRad - Origin->Geographic.LatRad) < 1.e-6);
}
}

namespace RailwayWizardTest
{
inline TSharedPtr<SWidget> Find(const TSharedRef<SWidget>& Root, FName Tag)
{
	if (Root->GetTag() == Tag) return Root;
	if (!Root->GetVisibility().IsVisible()) return nullptr;
	FChildren* Children = Root->GetChildren();
	for (int32 I = 0; Children && I < Children->Num(); ++I)
		if (const auto Found = Find(Children->GetChildAt(I), Tag)) return Found;
	return nullptr;
}

/** Input goes through the Slate application like that of a user: mouse with rendering, keyboard without. */
struct FUser
{
	FAutomationTestBase& Test;
	/** The wizard, unless a test works with another window. */
	TFunction<TSharedPtr<SWidget>()> Root = []() -> TSharedPtr<SWidget> { return SRailwayRouteWizard::Current(); };

	TSharedPtr<SWidget> Get(FName Tag) const
	{
		const auto Wizard = Root();
		if (Wizard && GUsingNullRHI) // Slate updates the visibility of fields in the layout pass, which does not run without drawing
		{
			Wizard->MarkPrepassAsDirty();
			Wizard->SlatePrepass();
		}
		const auto Widget = Wizard ? Find(Wizard.ToSharedRef(), Tag) : nullptr;
		Test.TestTrue(TEXT("Control exists: ") + Tag.ToString(), Widget.IsValid());
		return Widget;
	}

	/** Scrolls a control into view, as a user does before the click. Needs a frame until the place is known. */
	void Reveal(FName Tag) const
	{
		const auto Widget = Get(Tag);
		for (auto Parent = Widget ? Widget->GetParentWidget() : nullptr; Parent; Parent = Parent->GetParentWidget())
			if (Parent->GetType() == TEXT("SScrollBox")) StaticCastSharedPtr<SScrollBox>(Parent)->ScrollDescendantIntoView(Widget, false, EDescendantScrollDestination::Center);
	}

	/** Whether a click would hit this control: it is laid out, scrolled into view and not below something else. */
	bool Reaches(FName Tag) const
	{
		const auto Panel = Root();
		const auto Widget = Panel ? Find(Panel.ToSharedRef(), Tag) : nullptr;
		if (!Widget || Widget->GetTickSpaceGeometry().GetLocalSize().X < 1) return false;
		const FGeometry& Place = Widget->GetTickSpaceGeometry(); // the same point as in Click
		const FVector2D Point = Place.LocalToAbsolute(FVector2D(FMath::Min(10., Place.GetLocalSize().X / 2), Place.GetLocalSize().Y / 2));
		auto& Slate = FSlateApplication::Get();
		const FWidgetPath Path = Slate.LocateWindowUnderMouse(Point, Slate.GetInteractiveTopLevelWindows(), true);
		return Path.IsValid() && (Path.ContainsWidget(Widget.Get()) || Path.ContainsWidget(Widget->GetParentWidget().Get()));
	}

	/** Press and release in different frames, as a real hand does it. */
	void Hold(FName Tag, bool bDown) const
	{
		const auto Widget = Get(Tag);
		if (!Widget) return;
		auto& Slate = FSlateApplication::Get();
		if (GUsingNullRHI)
		{
			const FKeyEvent Space(EKeys::SpaceBar, FModifierKeysState(), 0, false, 0, 0);
			if (bDown) { Slate.SetKeyboardFocus(Widget, EFocusCause::Navigation); Slate.ProcessKeyDownEvent(Space); }
			else Slate.ProcessKeyUpEvent(Space);
			return;
		}
		const FVector2D Point = Widget->GetTickSpaceGeometry().LocalToAbsolute(FVector2D(8, 8));
		const FPointerEvent Event(0, FSlateApplication::CursorPointerIndex, Point, Point, bDown ? TSet<FKey>{EKeys::LeftMouseButton} : TSet<FKey>{}, EKeys::LeftMouseButton, 0, FModifierKeysState());
		const auto Window = Slate.FindWidgetWindow(Widget.ToSharedRef());
		// In both cases: between the frames Slate follows the real cursor of the computer.
		Slate.ProcessMouseMoveEvent(FPointerEvent(0, FSlateApplication::CursorPointerIndex, Point, Point, bDown ? TSet<FKey>{} : TSet<FKey>{EKeys::LeftMouseButton}, EKeys::Invalid, 0, FModifierKeysState()));
		if (bDown) { Slate.ProcessMouseButtonDownEvent(Window ? Window->GetNativeWindow() : nullptr, Event); }
		else Slate.ProcessMouseButtonUpEvent(Event);
	}

	void Click(FName Tag) const
	{
		const auto Widget = Get(Tag);
		if (!Widget) return;
		auto& Slate = FSlateApplication::Get();
		if (!Test.TestTrue(TEXT("Control is enabled: ") + Tag.ToString(), Widget->IsEnabled())) return;
		const FGeometry& Place = Widget->GetTickSpaceGeometry();
		if (GUsingNullRHI || Place.GetLocalSize().X < 1)
		{
			Slate.SetKeyboardFocus(Widget, EFocusCause::Navigation);
			const FKeyEvent Space(EKeys::SpaceBar, FModifierKeysState(), 0, false, 0, 0);
			Slate.ProcessKeyDownEvent(Space);
			Slate.ProcessKeyUpEvent(Space);
			return;
		}
		// Left part: long radio labels do not fill the row.
		const FVector2D Point = Place.LocalToAbsolute(FVector2D(FMath::Min(10., Place.GetLocalSize().X / 2), Place.GetLocalSize().Y / 2));
		const auto Window = Slate.FindWidgetWindow(Widget.ToSharedRef());
		const auto Event = [&Point](const TSet<FKey>& Pressed) { return FPointerEvent(0, FSlateApplication::CursorPointerIndex, Point, Point, Pressed, EKeys::LeftMouseButton, 0, FModifierKeysState()); };
		Slate.ProcessMouseMoveEvent(Event({}));
		Slate.ProcessMouseButtonDownEvent(Window ? Window->GetNativeWindow() : nullptr, Event({EKeys::LeftMouseButton}));
		Slate.ProcessMouseButtonUpEvent(Event({}));
	}

	void Type(FName Tag, const FString& Text) const
	{
		const auto Widget = Get(Tag);
		if (!Widget) return;
		auto& Slate = FSlateApplication::Get();
		Slate.SetKeyboardFocus(Widget, EFocusCause::Navigation);
		const FModifierKeysState Control(false, false, true, false, false, false, false, false, false);
		Slate.ProcessKeyDownEvent(FKeyEvent(EKeys::A, Control, 0, false, 'A', 'A'));
		Slate.ProcessKeyUpEvent(FKeyEvent(EKeys::A, Control, 0, false, 'A', 'A'));
		if (Text.IsEmpty()) Slate.ProcessKeyCharEvent(FCharacterEvent(TCHAR(8), FModifierKeysState(), 0, false)); // backspace
		for (const TCHAR C : Text) Slate.ProcessKeyCharEvent(FCharacterEvent(C, FModifierKeysState(), 0, false));
	}

	/** Only with -RailwayWizardScreenshots=<folder>. */
	void Shot(const FString& Name, bool bMainWindow = false) const
	{
		FString Folder;
		if (!FParse::Value(FCommandLine::Get(), TEXT("RailwayWizardScreenshots="), Folder) || GUsingNullRHI) return;
		const auto Wizard = Root();
		const auto Window = bMainWindow ? FGlobalTabmanager::Get()->GetRootWindow() : Wizard ? FSlateApplication::Get().FindWidgetWindow(Wizard.ToSharedRef()) : nullptr;
		TArray<FColor> Pixels;
		FIntVector Size(0);
		if (!Test.TestTrue(TEXT("Screenshot ") + Name, Window && FSlateApplication::Get().TakeScreenshot(Window.ToSharedRef(), Pixels, Size))) return;
		for (FColor& Pixel : Pixels) Pixel.A = 255;
		Test.TestTrue(TEXT("Screenshot saved ") + Name, FImageUtils::SaveImageByExtension(*(Folder / Name + TEXT(".png")), FImageView(Pixels.GetData(), Size.X, Size.Y)));
	}
};

struct FWindowRun
{
	FScope Scope;
	TMap<FString, FString> Clean = Content();
	FRailwayRouteDraft Made;
	double Started = 0;
	~FWindowRun()
	{
		SRailwayRouteWizard::CloseNow();
		const auto Tabs = FModuleManager::GetModuleChecked<FLevelEditorModule>("LevelEditor").GetLevelEditorTabManager();
		for (const FName Id : {RailwayWorkspace::OutlinerTab, RailwayWorkspace::PropertiesTab, RailwayWorkspace::HeightProfileTab, RailwayWorkspace::ValidationTab, RailwayWorkspace::PlacementTab, RailwayWorkspace::SnappingTab})
			if (const auto Tab = Tabs->FindExistingLiveTab(Id)) Tab->RequestCloseTab();
		GLevelEditorModeTools().ActivateMode(FBuiltinEditorModes::EM_Default);
	}
};
}
#endif
