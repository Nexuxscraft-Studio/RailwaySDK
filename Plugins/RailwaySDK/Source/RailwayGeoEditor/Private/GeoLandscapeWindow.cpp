#include "GeoLandscapeGenerator.h"
#include "GeoUnreal/RailwayGeoSubsystem.h"
#include "GeoUnreal/RailwayRouteAnchor.h"
#include "GeoUnreal/RasterManifest.h"
#include "GeoCore/RasterGrid.h"
#include "RailwayDefinitions.h"
#include "Editor.h"
#include "Engine/Selection.h"
#include "Engine/World.h"
#include "IStructureDetailsView.h"
#include "Landscape.h"
#include "Misc/MessageDialog.h"
#include "PropertyEditorModule.h"
#include "UObject/StructOnScope.h"
#include "Framework/Application/SlateApplication.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SMultiLineEditableTextBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SWindow.h"

namespace RailwayLandscapeUi
{
static UWorld* EditorWorld()
{
	return GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
}

struct FLandscapeWindow
{
	FRailwayLandscapeRequest Request;
	TSharedPtr<FStructOnScope> Scope;
	TSharedPtr<IStructureDetailsView> Details;
	TSharedPtr<SMultiLineEditableTextBox> Output;
	FString LastMessage;

	FReply Show(const FString& Message)
	{
		LastMessage = Message;
		if (Output) Output->SetText(FText::FromString(Message));
		return FReply::Handled();
	}

	FReply UseSelection()
	{
		if (!GEditor) return Show(TEXT("No editor"));
		for (FSelectionIterator It(*GEditor->GetSelectedActors()); It; ++It)
		{
			if (auto* Anchor = Cast<ARailwayRouteAnchor>(*It))
			{
				Request.Anchor = Anchor;
				if (const auto* Route = Anchor->Route.LoadSynchronous())
				{
					if (const auto* Terrain = Route->Terrain.LoadSynchronous())
					{
						const auto& S = Terrain->LandscapeSettings;
						Request.QuadsPerSection = S.QuadsPerSection;
						Request.SectionsPerComponent = S.SectionsPerComponent;
						if (!Terrain->RuntimeData.IsNull()) Request.TerrainData = Terrain->RuntimeData;
					}
				}
				if (Details) Details->GetDetailsView()->ForceRefresh();
				return Show(FString::Printf(TEXT("Anchor %s selected."), *Anchor->GetActorNameOrLabel()));
			}
		}
		return Show(TEXT("Select a RailwayRouteAnchor in the level first."));
	}

	FReply Analyze()
	{
		FRailwayLandscapeContext Context;
		FString Report;
		FRailwayLandscapeGenerator::Analyze(Request, EditorWorld(), Context, Report);
		return Show(Report);
	}

	FReply Generate()
	{
		// Analyse first so the dialog names exactly what a layout change replaces.
		FRailwayLandscapeContext Context;
		FString Report;
		if (!FRailwayLandscapeGenerator::Analyze(Request, EditorWorld(), Context, Report)) return Show(Report);
		FString Message = TEXT("Landscape generation is a non-undoable batch. The undo history is cleared afterwards. ");
		if (Context.Mode == ERailwayLandscapeMode::LayoutChange)
		{
			Message += Request.bConfirmLayoutChange
				? TEXT("The layout changed. These blocks are replaced; artist height layers are resampled, weightmaps, splines and foliage are lost:\n")
				: TEXT("The layout changed and Confirm Layout Change is not set, so generation will be refused:\n");
			for (const FString& Change : Context.LayoutChanges) Message += TEXT("  ") + Change + TEXT("\n");
		}
		else if (Context.Mode == ERailwayLandscapeMode::InPlace)
		{
			Message += TEXT("In-place regeneration keeps manual artist edit layers. ");
		}
		if (Context.Plan.ClippedComponents || Context.Plan.SkippedIncompleteBlocks || Context.Plan.UncoveredValid)
			Message += FString::Printf(TEXT("Data edges: %d components clipped, %d incomplete blocks skipped, %lld valid height samples will not be covered. "),
				Context.Plan.ClippedComponents, Context.Plan.SkippedIncompleteBlocks, Context.Plan.UncoveredValid);
		if (!Context.Untouched.IsEmpty())
			Message += FString::Printf(TEXT("%d block(s) of the route outside this region stay untouched. "), Context.Untouched.Num());
		Message += TEXT("Continue?");
		const bool bConfirmed = FMessageDialog::Open(EAppMsgType::OkCancel, FText::FromString(Message)) == EAppReturnType::Ok;
		const bool bConfirmLayout = Request.bConfirmLayoutChange;
		// The confirmation applies to one Generate only.
		Request.bConfirmLayoutChange = false;
		if (!bConfirmed) return Show(TEXT("Cancelled."));
		FRailwayLandscapeRequest Run = Request;
		Run.bConfirmLayoutChange = bConfirmLayout;
		FRailwayLandscapeResult Result;
		const bool bOk = FRailwayLandscapeGenerator::Generate(Run, EditorWorld(), Result, Report);
		if (bOk) Focus();
		return Show(Report);
	}

	FReply Focus()
	{
		const auto* Anchor = Request.Anchor.Get();
		const auto* Route = Anchor ? Anchor->Route.LoadSynchronous() : nullptr;
		if (!GEditor || !Route) return Show(TEXT("Select a route anchor."));
		GEditor->SelectNone(false, true);
		const auto Blocks = FRailwayLandscapeGenerator::FindBlocks(EditorWorld(), Route->DefinitionId);
		TArray<AActor*> Actors;
		for (ALandscape* L : Blocks)
		{
			GEditor->SelectActor(L, true, false);
			Actors.Add(L);
		}
		GEditor->NoteSelectionChange();
		if (!Actors.IsEmpty()) GEditor->MoveViewportCamerasToActor(Actors, false);
		return FReply::Handled();
	}

	FReply Save()
	{
		FString Report;
		FRailwayLandscapeGenerator::Save(EditorWorld(), Report);
		return Show(Report);
	}

	FReply Query()
	{
		using namespace Railway::Geo;
		UWorld* World = EditorWorld();
		const auto* Anchor = Request.Anchor.Get();
		const auto* Route = Anchor ? Anchor->Route.LoadSynchronous() : nullptr;
		const auto* Terrain = Request.TerrainData.LoadSynchronous();
		auto* Registry = World ? World->GetSubsystem<URailwayGeoSubsystem>() : nullptr;
		if (!Route || !Terrain || !Registry || !Route->Geo.LoadSynchronous()) return Show(TEXT("Select anchor and height field."));
		FRasterGrid Grid;
		FString Error;
		if (!UnpackRaster(*Terrain, Grid, Error)) return Show(Error);
		const FVector2D P = Request.QueryRouteMeters;
		const auto Source = Grid.Sample(P.X, P.Y);
		FString Text = Source.IsOk() ? FString::Printf(TEXT("Height field route Z %.4f m (%.4f m NHN)\n"), Source.Value(),
			Source.Value() + Route->Geo->ElevationMeters) : FString(TEXT("Height field: NoData or outside\n"));
		const auto Top = Registry->RouteToWorldCm(Route->DefinitionId, {P.X, P.Y, 10000.0});
		const auto Bottom = Registry->RouteToWorldCm(Route->DefinitionId, {P.X, P.Y, -10000.0});
		FHitResult Hit;
		FCollisionQueryParams Params(TEXT("RailwayLandscapeQuery"), true);
		if (Top && Bottom && World->LineTraceSingleByChannel(Hit, *Top, *Bottom, ECC_Visibility, Params) && Cast<ALandscapeProxy>(Hit.GetActor()))
		{
			const auto Route3 = Registry->WorldCmToRoute(Route->DefinitionId, Hit.ImpactPoint);
			Text += FString::Printf(TEXT("Landscape collision route Z %.4f m (%.4f m NHN) on %s\n"), Route3->Z,
				Route3->Z + Route->Geo->ElevationMeters, *Hit.GetActor()->GetActorNameOrLabel());
			if (Source.IsOk()) Text += FString::Printf(TEXT("Difference %.2f cm\n"), (Route3->Z - Source.Value()) * 100.0);
		}
		else Text += TEXT("No landscape collision at this position\n");
		return Show(Text);
	}
};

static TSharedRef<SWindow> ShowWindow(TSharedRef<FLandscapeWindow> State)
{
	State->Scope = MakeShared<FStructOnScope>(FRailwayLandscapeRequest::StaticStruct(), reinterpret_cast<uint8*>(&State->Request));
	FDetailsViewArgs Args;
	Args.bAllowSearch = true;
	Args.NameAreaSettings = FDetailsViewArgs::HideNameArea;
	FStructureDetailsViewArgs StructArgs;
	FPropertyEditorModule& Editor = FModuleManager::LoadModuleChecked<FPropertyEditorModule>("PropertyEditor");
	State->Details = Editor.CreateStructureDetailView(Args, StructArgs, State->Scope);
	const TWeakPtr<FLandscapeWindow> Weak = State;
	auto Button = [Weak](const TCHAR* Label, FReply (FLandscapeWindow::*Action)())
	{
		return SNew(SButton).Text(FText::FromString(Label)).OnClicked_Lambda([Weak, Action]
		{
			const TSharedPtr<FLandscapeWindow> Pinned = Weak.Pin();
			return Pinned ? ((*Pinned).*Action)() : FReply::Handled();
		});
	};
	TSharedRef<SWindow> Window = SNew(SWindow)
		.Title(NSLOCTEXT("RailwayGeo", "LandscapeTitle", "Railway Landscape Generation"))
		.ClientSize(FVector2D(760, 900))
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().FillHeight(1.f)[State->Details->GetWidget().ToSharedRef()]
			+ SVerticalBox::Slot().AutoHeight().Padding(4)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().Padding(2)[Button(TEXT("Use Selected Anchor"), &FLandscapeWindow::UseSelection)]
				+ SHorizontalBox::Slot().AutoWidth().Padding(2)[Button(TEXT("Analyze"), &FLandscapeWindow::Analyze)]
				+ SHorizontalBox::Slot().AutoWidth().Padding(2)[Button(TEXT("Generate"), &FLandscapeWindow::Generate)]
				+ SHorizontalBox::Slot().AutoWidth().Padding(2)[Button(TEXT("Focus"), &FLandscapeWindow::Focus)]
				+ SHorizontalBox::Slot().AutoWidth().Padding(2)[Button(TEXT("Query Z"), &FLandscapeWindow::Query)]
				+ SHorizontalBox::Slot().AutoWidth().Padding(2)[Button(TEXT("Save Level"), &FLandscapeWindow::Save)]
			]
			+ SVerticalBox::Slot().FillHeight(0.7f).Padding(4)
			[
				SAssignNew(State->Output, SMultiLineEditableTextBox).IsReadOnly(true).AutoWrapText(false)
			]
		];
	static TArray<TSharedPtr<FLandscapeWindow>> OpenWindows;
	OpenWindows.Add(State);
	Window->SetOnWindowClosed(FOnWindowClosed::CreateLambda([Weak](const TSharedRef<SWindow>&)
	{
		OpenWindows.RemoveAll([&Weak](const TSharedPtr<FLandscapeWindow>& S) { return S == Weak.Pin(); });
	}));
	FSlateApplication::Get().AddWindow(Window);
	return Window;
}
}

void OpenRailwayLandscapeWindow()
{
	if (FSlateApplication::IsInitialized()) RailwayLandscapeUi::ShowWindow(MakeShared<RailwayLandscapeUi::FLandscapeWindow>());
}
