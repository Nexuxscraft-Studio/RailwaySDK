// Minimal vector import window (Build 005.4): a details view of FRailwayVectorImportRequest plus
// Probe, Import, Reimport and Draw actions. No new Blueprint API; not a full RailwayEditor.
#include "GeoVectorCommands.h"
#include "HAL/FileManager.h"
#include "GeoDataSettings.h"
#include "GeoVectorImportService.h"
#include "RailwayDefinitions.h"
#include "Editor.h"
#include "IStructureDetailsView.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "PropertyEditorModule.h"
#include "UObject/StructOnScope.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SMultiLineEditableTextBox.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SWindow.h"
#include "Framework/Application/SlateApplication.h"

namespace
{
struct FWindowState
{
	FRailwayVectorImportRequest Request;
	TSharedPtr<FStructOnScope> Scope;
	TSharedPtr<IStructureDetailsView> Details;
	TSharedPtr<SMultiLineEditableTextBox> Output;

	void Show(const FString& Text) { if (Output) Output->SetText(FText::FromString(Text)); }
	UWorld* World() const { return GEditor ? GEditor->GetEditorWorldContext().World() : nullptr; }

	FReply Probe()
	{
		FText Error;
		const auto* Geo = FGeoVectorImportService::ResolveGeo(Request, Error);
		FString Text = RailwayGeoVector::DescribeProbe(FGeoVectorImportService::Probe(Request));
		Text += Geo ? FString::Printf(TEXT("\nTarget route frame: %s (EPSG:%s / %s:%s, origin %.9f, %.9f, H0 %.3f m, heading %.9f rad)\n"),
			*Geo->DefinitionId.ToString(), *Geo->GeographicCrs.Code, *Geo->VerticalCrs.Authority, *Geo->VerticalCrs.Code,
			Geo->LatitudeDegrees, Geo->LongitudeDegrees, Geo->ElevationMeters, Geo->HeadingRadians) : TEXT("\n") + Error.ToString() + TEXT("\n");
		FString Absolute, Relative;
		if (!Request.DataRoot.IsNone() && !FGeoVectorImportService::ResolveInputFile(Request.DataRoot, Request.File.FilePath, Absolute, Relative, Error))
			Text += Error.ToString() + TEXT("\n");
		Show(Text);
		return FReply::Handled();
	}

	FReply MapRoot()
	{
		// Only an existing file may set the root, so a mistyped relative entry never maps the engine folder.
		const FString File = FPaths::ConvertRelativePathToFull(FGeoVectorImportService::CleanEntry(Request.File.FilePath));
		const FString Folder = IFileManager::Get().FileExists(*File) ? FPaths::GetPath(File) : FString();
		Show(URailwayGeoDataSettings::SetDataRoot(Request.DataRoot, Folder) ?
			FString::Printf(TEXT("Data root '%s' mapped to the file's folder for this user."), *Request.DataRoot.ToString()) :
			FString(TEXT("Choose an existing file with the \"...\" button and enter a data root key (letters, digits, '_' or '-').")));
		return FReply::Handled();
	}

	FReply Import()
	{
		TArray<FRailwayGeoDiagnostic> Diagnostics;
		FText Error;
		URailwayGeoSourceDefinition* Source = FGeoVectorImportService::Import(Request, Diagnostics, Error);
		FString Text = FGeoVectorImportService::FormatDiagnostics(Diagnostics);
		if (!Source)
		{
			Show(Error.ToString() + TEXT("\n") + Text);
			return FReply::Handled();
		}
		Request.ExistingSource = Source;
		FText DrawError;
		const int32 Drawn = FGeoVectorImportService::Draw(World(), *Source, 0, DrawError);
		Show(FString::Printf(TEXT("Created and saved %s.\n%s\n"), *Source->GetPathName(),
			Drawn ? *FString::Printf(TEXT("Drawn at %d route anchor(s)."), Drawn) : *DrawError.ToString()) +
			RailwayGeoVector::DescribeSource(World(), *Source));
		return FReply::Handled();
	}

	FReply Reimport()
	{
		URailwayGeoSourceDefinition* Source = Request.ExistingSource.LoadSynchronous();
		if (!Source)
		{
			Show(TEXT("Choose an existing GeoSource."));
			return FReply::Handled();
		}
		TArray<FRailwayGeoDiagnostic> Diagnostics;
		FText Error;
		const auto Result = FGeoVectorImportService::Reimport(*Source, nullptr, false, Diagnostics, Error);
		FText SaveError;
		const bool bSaved = Result == ERailwayVectorReimport::Updated && FGeoVectorImportService::SaveSource(*Source, SaveError);
		Show((Result == ERailwayVectorReimport::Failed ? Error.ToString() : Result == ERailwayVectorReimport::Unchanged ? FString(TEXT("Unchanged.")) :
			bSaved ? FString(TEXT("Updated and saved.")) : SaveError.ToString()) + TEXT("\n") + FGeoVectorImportService::FormatDiagnostics(Diagnostics));
		return FReply::Handled();
	}

	FReply Draw()
	{
		URailwayGeoSourceDefinition* Source = Request.ExistingSource.LoadSynchronous();
		if (!Source)
		{
			Show(TEXT("Choose an existing GeoSource."));
			return FReply::Handled();
		}
		FText Error;
		const int32 Drawn = FGeoVectorImportService::Draw(World(), *Source, 0, Error);
		Show((Drawn ? FString::Printf(TEXT("Drawn at %d route anchor(s).\n"), Drawn) : Error.ToString() + TEXT("\n")) +
			RailwayGeoVector::DescribeSource(World(), *Source));
		return FReply::Handled();
	}

	FReply Clear()
	{
		FGeoVectorImportService::ClearDrawing(World());
		return FReply::Handled();
	}
};
}

void RailwayGeoVector::OpenImportWindow()
{
	if (!FSlateApplication::IsInitialized()) return;
	auto State = MakeShared<FWindowState>();
	State->Scope = MakeShared<FStructOnScope>(FRailwayVectorImportRequest::StaticStruct(), reinterpret_cast<uint8*>(&State->Request));
	FDetailsViewArgs Args;
	Args.bAllowSearch = true;
	Args.NameAreaSettings = FDetailsViewArgs::HideNameArea;
	FStructureDetailsViewArgs StructArgs;
	FPropertyEditorModule& Editor = FModuleManager::LoadModuleChecked<FPropertyEditorModule>("PropertyEditor");
	State->Details = Editor.CreateStructureDetailView(Args, StructArgs, State->Scope);
	const TWeakPtr<FWindowState> Weak = State;
	auto Button = [Weak](const TCHAR* Label, FReply (FWindowState::*Action)())
	{
		return SNew(SButton).Text(FText::FromString(Label)).OnClicked_Lambda([Weak, Action]
		{
			const TSharedPtr<FWindowState> Pinned = Weak.Pin();
			return Pinned ? ((*Pinned).*Action)() : FReply::Handled();
		});
	};
	TSharedRef<SWindow> Window = SNew(SWindow)
		.Title(NSLOCTEXT("RailwayGeo", "VectorImportTitle", "Railway Geo Vector Import (reference data, not track geometry)"))
		.ClientSize(FVector2D(760, 900))
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().FillHeight(1.f)[State->Details->GetWidget().ToSharedRef()]
			+ SVerticalBox::Slot().AutoHeight().Padding(4)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().AutoWidth().Padding(2)[Button(TEXT("Probe"), &FWindowState::Probe)]
				+ SHorizontalBox::Slot().AutoWidth().Padding(2)[Button(TEXT("Map Data Root to File Folder"), &FWindowState::MapRoot)]
				+ SHorizontalBox::Slot().AutoWidth().Padding(2)[Button(TEXT("Import"), &FWindowState::Import)]
				+ SHorizontalBox::Slot().AutoWidth().Padding(2)[Button(TEXT("Reimport Existing"), &FWindowState::Reimport)]
				+ SHorizontalBox::Slot().AutoWidth().Padding(2)[Button(TEXT("Draw Existing"), &FWindowState::Draw)]
				+ SHorizontalBox::Slot().AutoWidth().Padding(2)[Button(TEXT("Clear Drawing"), &FWindowState::Clear)]
			]
			+ SVerticalBox::Slot().FillHeight(0.6f).Padding(4)
			[
				SAssignNew(State->Output, SMultiLineEditableTextBox).IsReadOnly(true).AutoWrapText(true)
			]
		];
	// Open windows keep their state alive; closing releases it (no widget/state cycle).
	static TArray<TSharedPtr<FWindowState>> OpenWindows;
	OpenWindows.Add(State);
	Window->SetOnWindowClosed(FOnWindowClosed::CreateLambda([Weak](const TSharedRef<SWindow>&)
	{
		OpenWindows.RemoveAll([&Weak](const TSharedPtr<FWindowState>& S) { return S == Weak.Pin(); });
	}));
	FSlateApplication::Get().AddWindow(Window);
}
