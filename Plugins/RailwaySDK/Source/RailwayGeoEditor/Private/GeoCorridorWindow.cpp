#include "GeoTerrainCorridor.h"
#include "GeoDataRoots.h"
#include "SRailwayTileMap.h"
#include "GeoDataSettings.h"
#include "GeoVectorImportService.h"
#include "GeoUnreal/RailwayRouteAnchor.h"
#include "RailwayDefinitions.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "DesktopPlatformModule.h"
#include "Editor.h"
#include "Engine/Selection.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "IStructureDetailsView.h"
#include "Misc/MessageDialog.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Misc/ScopedSlowTask.h"
#include "PropertyEditorModule.h"
#include "Rendering/DrawElements.h"
#include "Styling/AppStyle.h"
#include "UObject/StructOnScope.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SMultiLineEditableTextBox.h"
#include "Widgets/Layout/SSplitter.h"
#include "Widgets/Layout/SWrapBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SLeafWidget.h"
#include "Widgets/SWindow.h"
#include "Widgets/Text/STextBlock.h"

namespace RailwayCorridorUi
{
struct FCorridorWindow
{
	FRailwayCorridorRequest Request;
	TSharedPtr<FStructOnScope> Scope;
	TSharedPtr<IStructureDetailsView> Details;
	TSharedPtr<IDetailsView> ManifestDetails;
	TSharedPtr<SMultiLineEditableTextBox> Output;
	TSharedPtr<SRailwayTileMap> Map;

	static UWorld* World() { return GEditor ? GEditor->GetEditorWorldContext().World() : nullptr; }

	FReply Show(const FString& Message)
	{
		if (Output) Output->SetText(FText::FromString(Message));
		return FReply::Handled();
	}

	void Refresh()
	{
		auto* M = Request.Manifest.LoadSynchronous();
		if (Details) Details->GetDetailsView()->ForceRefresh();
		if (ManifestDetails) ManifestDetails->SetObject(M, true);
		if (!Map) return;
		Map->Lines.Reset();
		const auto* Reference = M ? M->Corridor.Reference.LoadSynchronous() : nullptr;
		const auto* Geo = Reference ? Reference->VectorData.RouteGeo.LoadSynchronous() : nullptr;
		FString Ignored;
		if (Geo) FRailwayTerrainCorridorService::CollectLines(*M, *Geo, Map->Lines, Ignored);
		Map->Invalidate(EInvalidateWidgetReason::Paint);
	}

	template <class T> bool WithProgress(const TCHAR* Title, T&& Work)
	{
		FScopedSlowTask Task(1.f, FText::FromString(Title));
		Task.MakeDialog(true);
		double Last = 0;
		const bool bOk = Work([&](double Fraction, const FString& What)
		{
			Task.EnterProgressFrame(float(FMath::Max(0.0, Fraction - Last)), FText::FromString(What));
			Last = FMath::Max(Last, Fraction);
			return !Task.ShouldCancel();
		});
		return bOk;
	}

	FReply UseSelection()
	{
		if (!GEditor) return FReply::Handled();
		for (FSelectionIterator It(*GEditor->GetSelectedActors()); It; ++It)
		{
			auto* Anchor = Cast<ARailwayRouteAnchor>(*It);
			const auto* Route = Anchor ? Anchor->Route.LoadSynchronous() : nullptr;
			if (!Route) continue;
			Request.Anchor = Anchor;
			// Continue with the manifest of this route when there is exactly one.
			TArray<FAssetData> Assets;
			FAssetRegistryModule::GetRegistry().GetAssetsByClass(URailwayTerrainCorridorAsset::StaticClass()->GetClassPathName(), Assets);
			TArray<URailwayTerrainCorridorAsset*> Matching;
			for (const FAssetData& Asset : Assets)
				if (auto* M = Cast<URailwayTerrainCorridorAsset>(Asset.GetAsset()); M && M->RouteDefinitionId == Route->DefinitionId) Matching.Add(M);
			if (Matching.Num() == 1) Request.Manifest = Matching[0];
			Refresh();
			return Show(FString::Printf(TEXT("Anchor %s, route %s. %s"), *Anchor->GetActorNameOrLabel(), *Route->DefinitionId.ToString(),
				Matching.Num() == 1 ? TEXT("Corridor manifest found.") : TEXT("Select a corridor manifest or create one.")));
		}
		return Show(TEXT("Select a RailwayRouteAnchor with a route in the level first."));
	}

	FReply NewManifest()
	{
		const auto* Anchor = Request.Anchor.Get();
		const auto* Route = Anchor ? Anchor->Route.LoadSynchronous() : nullptr;
		if (!Route) return Show(TEXT("Select the route anchor first."));
		FString Error;
		auto* M = FRailwayTerrainCorridorService::CreateManifest(FPackageName::GetLongPackagePath(Route->GetPackage()->GetName()),
			FName(TEXT("Corridor_") + Route->DefinitionId.ToString()), Error);
		if (!M) return Show(Error);
		Request.Manifest = M;
		Refresh();
		return Show(FString::Printf(TEXT("Created %s. Choose the vector reference and the corridor width (default 3000 m on each side)."), *M->GetPathName()));
	}

	/** Data root that contains the folder; asks before a new one is added. */
	static FName RootFor(const FString& Folder, FString& OutRelative)
	{
		FName Key;
		FText Why;
		if (FRailwayDataRoots::Find(Folder, Key, OutRelative)) return Key;
		if (!FRailwayDataRoots::CanBeRoot(Folder, Why))
		{
			FMessageDialog::Open(EAppMsgType::Ok, Why);
			return NAME_None;
		}
		if (FMessageDialog::Open(EAppMsgType::OkCancel, FText::FromString(FString::Printf(
			TEXT("This folder is not below a data root. Add it as per-user data root '%s'? Only the key is stored in assets."), *FRailwayDataRoots::SuggestKey(Folder).ToString()))) != EAppReturnType::Ok
			|| !FRailwayDataRoots::FindOrAdd(Folder, Key, OutRelative, Why)) return NAME_None;
		return Key;
	}

	FReply AddSet(FName Root, const FString& Directory, const TArray<FString>& Files)
	{
		auto* M = Request.Manifest.LoadSynchronous();
		M->Modify();
		auto& Set = M->SourceSets.AddDefaulted_GetRef();
		Set.DataRoot = Root;
		Set.Directory = Directory;
		Set.Files = Files;
		M->MarkPackageDirty();
		Refresh();
		return Show(TEXT("Source set added. Enter provider, licence and attribution. Files without embedded CRS also need the horizontal CRS and the height datum."));
	}

	FReply AddFolder()
	{
		IDesktopPlatform* Platform = FDesktopPlatformModule::Get();
		FString Folder, Relative;
		if (!Request.Manifest.LoadSynchronous()) return Show(TEXT("Create or select a corridor manifest first."));
		if (!Platform || !Platform->OpenDirectoryDialog(FSlateApplication::Get().FindBestParentWindowHandleForDialogs(nullptr),
			TEXT("Folder with elevation files"), FString(), Folder)) return FReply::Handled();
		const FName Root = RootFor(Folder, Relative);
		return Root.IsNone() ? Show(TEXT("No data root was added.")) : AddSet(Root, Relative, {});
	}

	FReply AddFiles()
	{
		IDesktopPlatform* Platform = FDesktopPlatformModule::Get();
		TArray<FString> Chosen, Files;
		if (!Request.Manifest.LoadSynchronous()) return Show(TEXT("Create or select a corridor manifest first."));
		if (!Platform || !Platform->OpenFileDialog(FSlateApplication::Get().FindBestParentWindowHandleForDialogs(nullptr), TEXT("Elevation files"),
			FString(), FString(), TEXT("Elevation grids|*.tif;*.tiff;*.asc;*.xyz"), EFileDialogFlags::Multiple, Chosen) || Chosen.IsEmpty()) return FReply::Handled();
		FString Ignored;
		const FName Root = RootFor(FPaths::GetPath(Chosen[0]), Ignored);
		if (Root.IsNone()) return Show(TEXT("No data root was added."));
		for (const FString& File : Chosen)
		{
			FString Absolute, Relative;
			FText Error;
			if (!FGeoVectorImportService::ResolveInputFile(Root, File, Absolute, Relative, Error)) return Show(Error.ToString());
			Files.Add(Relative);
		}
		return AddSet(Root, FString(), Files);
	}

	FReply Plan()
	{
		FString Report, Error;
		if (FRailwayTerrainCorridorService::Plan(Request, World(), Report) && !Save(Error)) Report += Error;
		Refresh();
		return Show(Report);
	}

	bool Save(FString& Error)
	{
		auto* M = Request.Manifest.LoadSynchronous();
		return M && FRailwayTerrainCorridorService::SaveManifest(*M, Error);
	}

	FReply Analyze()
	{
		FString Report, Error;
		WithProgress(TEXT("Analysing elevation coverage"), [&](const FRailwayCorridorProgress& Progress)
		{
			return FRailwayTerrainCorridorService::Analyze(Request, World(), Progress, Report);
		});
		if (Request.Manifest.Get() && !Save(Error)) Report += Error;
		Refresh();
		return Show(Report);
	}

	FReply Estimate()
	{
		FRailwayCorridorEstimate Cost;
		FString Report;
		FRailwayTerrainCorridorService::Estimate(Request, World(), Cost, Report);
		return Show(Report);
	}

	FReply Generate()
	{
		FRailwayCorridorEstimate Cost;
		FString Report;
		if (!FRailwayTerrainCorridorService::Estimate(Request, World(), Cost, Report)) return Show(Report);
		FString Message = Report + TEXT("\nFinished blocks are saved to the level's external actor packages after every batch. ")
			TEXT("Generation cannot be undone and clears the undo history. Manual artist layers are kept. ");
		if (Request.Options.NoData != ERailwayLandscapeNoData::Refuse && Cost.TilesPartial + Cost.TilesMissing)
			Message += FString::Printf(TEXT("%d partial and %d missing tiles leave gaps in the Landscape. "), Cost.TilesPartial, Cost.TilesMissing);
		if (Request.Options.bConfirmLayoutChange) Message += TEXT("Blocks of another layout are REPLACED; weightmaps, splines and foliage on them are lost. ");
		Message += TEXT("Continue?");
		FRailwayCorridorRequest Run = Request;
		// The confirmation applies to one run only.
		Request.Options.bConfirmLayoutChange = false;
		if (FMessageDialog::Open(EAppMsgType::OkCancel, FText::FromString(Message)) != EAppReturnType::Ok) return Show(TEXT("Cancelled."));
		WithProgress(TEXT("Generating corridor Landscape"), [&](const FRailwayCorridorProgress& Progress)
		{
			return FRailwayTerrainCorridorService::Generate(Run, World(), Progress, Report);
		});
		Refresh();
		return Show(Report);
	}

	FReply Draw()
	{
		FString Report;
		FRailwayTerrainCorridorService::Draw(Request, World(), 60.f, Report);
		return Show(Report);
	}

	FReply SaveClicked()
	{
		FString Error;
		return Show(Save(Error) ? FString(TEXT("Manifest saved.")) : Error);
	}
};

static TSharedRef<SWindow> ShowWindow(TSharedRef<FCorridorWindow> State, const FString& Message)
{
	State->Scope = MakeShared<FStructOnScope>(FRailwayCorridorRequest::StaticStruct(), reinterpret_cast<uint8*>(&State->Request));
	FDetailsViewArgs Args;
	Args.bAllowSearch = false;
	Args.NameAreaSettings = FDetailsViewArgs::HideNameArea;
	auto& Editor = FModuleManager::LoadModuleChecked<FPropertyEditorModule>("PropertyEditor");
	State->Details = Editor.CreateStructureDetailView(Args, FStructureDetailsViewArgs(), State->Scope);
	State->ManifestDetails = Editor.CreateDetailView(Args);
	const TWeakPtr<FCorridorWindow> Weak = State;
	State->Details->GetOnFinishedChangingPropertiesDelegate().AddLambda([Weak](const FPropertyChangedEvent& Event)
	{
		if (const auto Pinned = Weak.Pin(); Pinned && Event.GetMemberPropertyName() == GET_MEMBER_NAME_CHECKED(FRailwayCorridorRequest, Manifest)) Pinned->Refresh();
	});
	auto Button = [Weak](const TCHAR* Label, const TCHAR* Tip, FReply (FCorridorWindow::*Action)())
	{
		return SNew(SButton).Text(FText::FromString(Label)).ToolTipText(FText::FromString(Tip)).OnClicked_Lambda([Weak, Action]
		{
			const TSharedPtr<FCorridorWindow> Pinned = Weak.Pin();
			return Pinned ? ((*Pinned).*Action)() : FReply::Handled();
		});
	};
	using W = FCorridorWindow;
	TSharedRef<SWindow> Window = SNew(SWindow)
		.Title(NSLOCTEXT("RailwayGeo", "CorridorTitle", "Railway Terrain Corridor"))
		.ClientSize(FVector2D(1240, 920))
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().FillHeight(1.f)
			[
				SNew(SSplitter)
				+ SSplitter::Slot().Value(0.5f)
				[
					SNew(SSplitter).Orientation(Orient_Vertical)
					+ SSplitter::Slot().Value(0.45f)[State->Details->GetWidget().ToSharedRef()]
					+ SSplitter::Slot().Value(0.55f)[State->ManifestDetails.ToSharedRef()]
				]
				+ SSplitter::Slot().Value(0.5f)
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot().FillHeight(1.f).Padding(4)
					[
						SAssignNew(State->Map, SRailwayTileMap)
						.Manifest_Lambda([Weak]() -> const URailwayTerrainCorridorAsset*
						{
							const auto Pinned = Weak.Pin();
							return Pinned ? Pinned->Request.Manifest.Get() : nullptr;
						})
						.OnTile_Lambda([Weak](int32 Index)
						{
							const auto Pinned = Weak.Pin();
							const auto* M = Pinned ? Pinned->Request.Manifest.Get() : nullptr;
							if (M && M->Tiles.IsValidIndex(Index)) Pinned->Show(FRailwayTerrainCorridorService::DescribeTile(*M, M->Tiles[Index]));
						})
					]
					+ SVerticalBox::Slot().AutoHeight().Padding(4)
					[
						SNew(STextBlock).AutoWrapText(true).Text(FText::FromString(
							TEXT("Fill: green full, amber partial, red missing, grey not analysed. Frame: blue generated, orange out of date or failed. ")
							TEXT("White: reference line. Seen from above, +X right, +Y down. Click a tile for details.")))
					]
				]
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(4)
			[
				SNew(SWrapBox).UseAllottedSize(true).InnerSlotPadding(FVector2D(4, 4))
				+ SWrapBox::Slot()[Button(TEXT("Use Selected Anchor"), TEXT("Takes the route of the selected RailwayRouteAnchor."), &W::UseSelection)]
				+ SWrapBox::Slot()[Button(TEXT("New Manifest"), TEXT("Creates the corridor manifest next to the route asset."), &W::NewManifest)]
				+ SWrapBox::Slot()[Button(TEXT("Add DGM Files..."), TEXT("Adds local GeoTIFF, ASC or XYZ files as a source set."), &W::AddFiles)]
				+ SWrapBox::Slot()[Button(TEXT("Add DGM Folder..."), TEXT("Adds a local folder with elevation files as a source set."), &W::AddFolder)]
				+ SWrapBox::Slot()[Button(TEXT("Plan Tiles"), TEXT("Selects all terrain tiles that touch the corridor."), &W::Plan)]
				+ SWrapBox::Slot()[Button(TEXT("Analyse Coverage"), TEXT("Assigns the files by georeferencing and shows missing data."), &W::Analyze)]
				+ SWrapBox::Slot()[Button(TEXT("Estimate"), TEXT("Memory, batches and time."), &W::Estimate)]
				+ SWrapBox::Slot()[Button(TEXT("Draw in Level"), TEXT("Draws the tile outlines for one minute."), &W::Draw)]
				+ SWrapBox::Slot()[Button(TEXT("Generate and Save..."), TEXT("Generates pending tiles in batches and saves them. Can be cancelled and continued."), &W::Generate)]
				+ SWrapBox::Slot()[Button(TEXT("Save Manifest"), TEXT("Saves the corridor settings."), &W::SaveClicked)]
			]
			+ SVerticalBox::Slot().FillHeight(0.35f).Padding(4)
			[
				SAssignNew(State->Output, SMultiLineEditableTextBox).IsReadOnly(true).AutoWrapText(false)
			]
		];
	static TArray<TSharedPtr<FCorridorWindow>> OpenWindows;
	OpenWindows.Add(State);
	Window->SetOnWindowClosed(FOnWindowClosed::CreateLambda([Weak](const TSharedRef<SWindow>&)
	{
		OpenWindows.RemoveAll([&Weak](const TSharedPtr<FCorridorWindow>& S) { return S == Weak.Pin(); });
	}));
	State->Refresh();
	State->Show(Message);
	FSlateApplication::Get().AddWindow(Window);
	return Window;
}
}

TSharedPtr<SWindow> OpenRailwayCorridorWindow(const FRailwayCorridorRequest* Initial, const FString& Message)
{
	if (!FSlateApplication::IsInitialized()) return nullptr;
	auto State = MakeShared<RailwayCorridorUi::FCorridorWindow>();
	if (Initial) State->Request = *Initial;
	return RailwayCorridorUi::ShowWindow(State, Message.IsEmpty() ? FString(TEXT(
		"1. Select the route anchor and press Use Selected Anchor.\n2. Create or select the corridor manifest and choose the imported KML reference.\n"
		"3. Check the corridor width (3000 m on each side by default).\n4. Plan Tiles.\n5. Add DGM files or a folder with licence data.\n6. Analyse Coverage.\n"
		"7. Check the tile map for missing data.\n8. Estimate.\n9. Generate and Save.\nThe reference selects terrain only. It never creates or changes track.")) : Message);
}
