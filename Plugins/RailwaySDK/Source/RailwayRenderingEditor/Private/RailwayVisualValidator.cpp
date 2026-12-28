#include "RailwayVisualValidator.h"
#include "RailwayVisualCompiler.h"
#include "RenderGeometry/ProfileImport.h"
#include "ContentBrowserMenuContexts.h"
#include "DesktopPlatformModule.h"
#include "IDesktopPlatform.h"
#include "Misc/FileHelper.h"
#include "Misc/MessageDialog.h"
#include "Misc/DataValidation.h"
#include "ScopedTransaction.h"
#include "ToolMenus.h"

#include "RailMeshConversion.h"
#include "RailwayVisualDefinitions.h"
#include "AssetToolsModule.h"
#include "Factories/DataAssetFactory.h"
#include "Engine/StaticMesh.h"
#include "Materials/Material.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "Editor.h"
#include "PropertyEditorModule.h"
#include "IDetailCustomization.h"
#include "DetailLayoutBuilder.h"
#include "DetailCategoryBuilder.h"
#include "DetailWidgetRow.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Text/STextBlock.h"

namespace RailwayMeshActions
{
using FAsset=URailwayRailMeshDefinition;
using FLibrary=URailwayRailMeshConversionLibrary;

class FDetails final : public IDetailCustomization
{
public:
	static TSharedRef<IDetailCustomization> Create() { return MakeShared<FDetails>(); }
	void CustomizeDetails(IDetailLayoutBuilder& Builder) override
	{
		TArray<TWeakObjectPtr<UObject>> Objects;
		Builder.GetObjectsBeingCustomized(Objects);
		if (Objects.Num()!=1) return;
		TWeakObjectPtr<FAsset> Weak=Cast<FAsset>(Objects[0].Get());
		if (!Weak.IsValid()) return;
		auto& Category=Builder.EditCategory("Conversion");
		auto State=FLibrary::GetConversionState(*Weak.Get());
		const TCHAR* States[]={TEXT("Not converted"),TEXT("Up to date"),TEXT("Out of date"),TEXT("Failed - see conversion report")};
		Category.AddCustomRow(FText::FromString(TEXT("State"))).WholeRowContent()
			[SNew(STextBlock).Text(FText::FromString(States[uint8(State)]))];
		for (bool Detect : {true,false})
		{
			auto Label=Detect?NSLOCTEXT("Railway","DetectReference","Detect reference point"):NSLOCTEXT("Railway","ConvertRail","Convert");
			Category.AddCustomRow(Label).WholeRowContent()
			[SNew(SButton).Text(Label).OnClicked_Lambda([Weak,Detect](){
				if (auto* D=Weak.Get())
				{
					if (Detect) FLibrary::DetectReferencePoint(*D);
					else FLibrary::ConvertRailMesh(*D);
				}
				return FReply::Handled();
			})];
		}
	}
};

void Run(FAssetData Asset)
{
	if (auto* D=Cast<FAsset>(Asset.GetAsset()))
	{
		FLibrary::ConvertRailMesh(*D);
		return;
	}
	auto* Mesh=Cast<UStaticMesh>(Asset.GetAsset());
	if (!Mesh) return;
	auto& Tools=FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools").Get();
	FString Package, Name;
	Tools.CreateUniqueAssetName(Asset.PackageName.ToString(),TEXT("_Rail"),Package,Name);
	auto* Factory=NewObject<UDataAssetFactory>();
	Factory->DataAssetClass=FAsset::StaticClass();
	auto* Created=Cast<FAsset>(Tools.CreateAsset(Name,Asset.PackagePath.ToString(),FAsset::StaticClass(),Factory));
	if (!Created) return;
	Created->SourceMesh=Mesh;
	Created->DefinitionId=FName(*Name);
	Created->DisplayName=FText::FromString(Name);
	if (FLibrary::DetectReferencePoint(*Created)) FLibrary::ConvertRailMesh(*Created);
	GEditor->GetEditorSubsystem<UAssetEditorSubsystem>()->OpenEditorForAsset(Created);
}
}
namespace RailwayVisualEditor
{
using namespace Railway::Rendering;

FText DescribeIssue(const FRenderIssue& Issue)
{
	const TCHAR* Reason = TEXT("Invalid setting or reference");
	switch (Issue.Code)
	{
	case ERenderIssueCode::TooFewVertices: Reason = TEXT("Too few vertices"); break;
	case ERenderIssueCode::NonFinite: Reason = TEXT("Non-finite value"); break;
	case ERenderIssueCode::DegenerateEdge: Reason = TEXT("Degenerate edge"); break;
	case ERenderIssueCode::NotCounterClockwise: Reason = TEXT("Outline must be counter-clockwise"); break;
	case ERenderIssueCode::SelfIntersection: Reason = TEXT("Self-intersection"); break;
	case ERenderIssueCode::NoGaugeFaceAtMeasurementDepth: Reason = TEXT("No gauge face at measurement depth"); break;
	case ERenderIssueCode::OriginNotOnOutline: Reason = TEXT("Origin off outline"); break;
	case ERenderIssueCode::LodDeviationExceeded: Reason = TEXT("LOD deviation exceeded"); break;
	case ERenderIssueCode::RailWidthMismatch: Reason = TEXT("Rail width mismatch"); break;
	case ERenderIssueCode::ParseError: Reason = TEXT("Parse error"); break;
	case ERenderIssueCode::UnsupportedFormatVersion: Reason = TEXT("Expected version 1"); break;
	default: break;
	}
	return FText::FromString(FString::Printf(TEXT("%s: %s (value %.9g, limit %.9g)"),
		UTF8_TO_TCHAR(Issue.Field.c_str()), Reason, Issue.Value, Issue.Limit));
}

/** Sleepers and fasteners are drawn as instances. In a packaged game a material without this flag shows the default material. */
void CheckUsage(const UStaticMesh* Mesh, TFunctionRef<const UMaterialInterface*(FName, const UMaterialInterface*)> Shown, TArray<FText>& Warnings)
{
	if (!Mesh) return;
	TSet<const UMaterialInterface*> Checked;
	for (const auto& Slot : Mesh->GetStaticMaterials())
	{
		const auto* Material = Shown(Slot.MaterialSlotName, Slot.MaterialInterface);
		bool bKnown = false;
		Checked.Add(Material, &bKnown);
		if (!Material || bKnown) continue;
		const auto Require = [&](EMaterialUsage Usage, const TCHAR* Name)
		{
			if (!Material->GetUsageByFlag(Usage))
				Warnings.Add(FText::FromString(FString::Printf(TEXT("Material %s of the mesh %s needs the usage flag \"%s\"; without it a packaged game shows the default material."),
					*Material->GetName(), *Mesh->GetName(), Name)));
		};
		Require(MATUSAGE_InstancedStaticMeshes, TEXT("Used with Instanced Static Meshes"));
		if (Mesh->IsNaniteEnabled()) Require(MATUSAGE_Nanite, TEXT("Used with Nanite"));
	}
}

void CheckUsage(const URailwaySleeperDefinition& Sleeper, TArray<FText>& Warnings)
{
	const auto* Override = Sleeper.MaterialOverride.LoadSynchronous();
	for (const auto& Mesh : Sleeper.Meshes)
		CheckUsage(Mesh.LoadSynchronous(), [Override](FName, const UMaterialInterface* Own) { return Override ? Override : Own; }, Warnings);
}

void CheckUsage(const URailwayFastenerDefinition& Fastener, TArray<FText>& Warnings)
{
	CheckUsage(Fastener.Mesh.LoadSynchronous(), [&Fastener](FName Slot, const UMaterialInterface* Own)
	{
		const auto* Override = Fastener.MaterialOverrides.Find(Slot);
		const auto* Material = Override ? Override->LoadSynchronous() : nullptr;
		return Material ? Material : Own;
	}, Warnings);
}

void ValidateDefinition(URailwayDefinition& Asset, TArray<FText>& Errors, TArray<FText>& Warnings)
{
	if (auto* D=Cast<URailwayRailMeshDefinition>(&Asset))
	{
		Asset.Validate(Errors);
		if (URailwayRailMeshConversionLibrary::GetConversionState(*D,true)!=ERailwayConversionState::UpToDate)
			Warnings.Add(FText::FromString(TEXT("RailMeshOutOfDate: inspect the conversion report and convert again.")));
		return;
	}
	if (!Asset.Validate(Errors)) return;
	FRenderReport Report;
	// Content Browser assets have no alignment. Preview repeats this with the actual track gauge.
	const FGaugeParams Gauge{1, .014, 1.05};
	bool Success = true;
	if (auto* Profile = Cast<URailwayRailProfileDefinition>(&Asset))
	{
		auto Desc = DescribeRailProfile(*Profile);
		FCompiledRail Rail;
		Success = CompileRailProfile(Desc, {0, 0, 1e9, 1e9}, Gauge, Desc.LodMaxDeviation, Rail, Report) == ERenderStatus::Ok;
	}
	else if (auto* Bed = Cast<URailwayTrackbedDefinition>(&Asset))
	{
		FCompiledSection Section;
		Success = CompileTrackbed(DescribeTrackbed(*Bed), 0, .15, Section, Report) == ERenderStatus::Ok;
	}
	else if (auto* Visual = Cast<URailwayTrackVisualDefinition>(&Asset))
	{
		if (Visual->NominalGaugeMeters > 0)
		{
			// The width for cant follows from the rails, as when laid track is shown.
			double RailCentres = 0;
			Success = FitsTrackVisual(Visual, {Visual->NominalGaugeMeters, Gauge.MeasurementDepth, 0}, RailCentres, Report);
		}
		else
		{
			FRailwayResolvedVisualAssets Assets;
			Success = !!CompileTrackVisual(Visual, Gauge, Report, Assets);
		}
		if (const auto* Sleeper = Visual->Sleeper.LoadSynchronous())
		{
			CheckUsage(*Sleeper, Warnings);
			for (const auto& Ref : Visual->Fasteners)
				if (const auto* Fastener = Sleeper->bIncludesFasteners ? nullptr : Ref.LoadSynchronous()) CheckUsage(*Fastener, Warnings);
		}
	}
	else if (const auto* Sleeper = Cast<URailwaySleeperDefinition>(&Asset)) CheckUsage(*Sleeper, Warnings);
	else if (const auto* Fastener = Cast<URailwayFastenerDefinition>(&Asset)) CheckUsage(*Fastener, Warnings);
	for (const auto& Issue : Report.Issues)
	{
		if (Issue.Severity == ERenderIssueSeverity::Error) Errors.Add(DescribeIssue(Issue));
		if (Issue.Severity == ERenderIssueSeverity::Warning) Warnings.Add(DescribeIssue(Issue));
	}
	if (!Success && Errors.IsEmpty()) Errors.Add(FText::FromString(TEXT("Visual compilation failed")));
}

bool Import(URailwayRailProfileDefinition& Target, std::string_view Bytes, bool Json, const FString& Source,
	TArray<FText>& Errors, TArray<FText>& Warnings)
{
	FRailProfileDesc Desc;
	FRenderReport Report;
	if ((Json ? ParseRailProfileJson : ParseRailProfileCsv)(Bytes, Desc, Report) != ERenderStatus::Ok)
	{
		for (const auto& Issue : Report.Issues) Errors.Add(DescribeIssue(Issue));
		return false;
	}
	auto* Draft = NewObject<URailwayRailProfileDefinition>();
	Draft->DefinitionId = Target.DefinitionId;
	Draft->DisplayName = Target.DisplayName;
	auto& Meta = Draft->Provenance;
	Meta.bSynthetic = Desc.bSynthetic;
	Meta.Source = Json ? FString(UTF8_TO_TCHAR(Desc.Source.c_str())) : Source;
	Meta.License = UTF8_TO_TCHAR(Desc.License.c_str());
	Meta.ValidityRange = UTF8_TO_TCHAR(Desc.Validity.c_str());
	Meta.Notes = UTF8_TO_TCHAR(Desc.Notes.c_str());
	for (const auto& Name : Desc.Regions) Draft->MaterialRegionNames.Emplace(UTF8_TO_TCHAR(Name.c_str()));
	for (size_t I = 0; I < Desc.Lods.size(); ++I)
	{
		auto& Lod = Draft->Lods.AddDefaulted_GetRef();
		Lod.MaxDeviationMeters = Desc.LodMaxDeviation[I];
		for (const auto& P : Desc.Lods[I])
		{
			auto& Vertex = Lod.Outline.AddDefaulted_GetRef();
			Vertex.PositionMeters = FVector2D(P.U, P.V);
			Vertex.Edge = P.Edge == EProfileEdge::Hard ? ERailwayProfileEdge::Hard : ERailwayProfileEdge::Soft;
			Vertex.MaterialRegion = P.Region;
		}
	}
	ValidateDefinition(*Draft, Errors, Warnings);
	if (!Errors.IsEmpty()) return false;
	FScopedTransaction Transaction(NSLOCTEXT("RailwayRendering", "Import", "Import rail profile"));
	Target.Modify();
	Target.PreEditChange(static_cast<FProperty*>(nullptr));
	Target.Lods = MoveTemp(Draft->Lods);
	Target.MaterialRegionNames = MoveTemp(Draft->MaterialRegionNames);
	Target.Provenance = MoveTemp(Draft->Provenance);
	Target.PostEditChange();
	return true;
}

void ChooseProfile(FAssetData Asset)
{
	auto* Target = Cast<URailwayRailProfileDefinition>(Asset.GetAsset());
	auto* Desktop = FDesktopPlatformModule::Get();
	TArray<FString> Files;
	if (!Target || !Desktop || !Desktop->OpenFileDialog(nullptr, TEXT("Replace rail outline, regions and provenance"),
		TEXT(""), TEXT(""), TEXT("Railway profile|*.csv;*.json"), 0, Files) || Files.Num() != 1) return;
	TArray<uint8> Bytes;
	TArray<FText> Errors, Warnings;
	const auto Ext = FPaths::GetExtension(Files[0]).ToLower();
	if ((Ext != TEXT("csv") && Ext != TEXT("json")) || !FFileHelper::LoadFileToArray(Bytes, *Files[0]) || Bytes.IsEmpty())
		Errors.Add(FText::FromString(TEXT("Select a readable non-empty CSV or JSON file.")));
	else
		Import(*Target, {reinterpret_cast<const char*>(Bytes.GetData()), static_cast<size_t>(Bytes.Num())},
			Ext == TEXT("json"), FPaths::GetCleanFilename(Files[0]), Errors, Warnings);
	Errors.Append(Warnings);
	if (!Errors.IsEmpty()) FMessageDialog::Open(EAppMsgType::Ok, FText::Join(FText::FromString(TEXT("\n")), Errors));
}
} // namespace RailwayVisualEditor

bool URailwayVisualValidator::CanValidateAsset_Implementation(const FAssetData&, UObject* Asset, FDataValidationContext&) const
{
	return Asset && (Asset->IsA<URailwayRailMeshDefinition>() || Asset->IsA<URailwayRailProfileDefinition>() || Asset->IsA<URailwaySleeperDefinition>() ||
		Asset->IsA<URailwayFastenerDefinition>() || Asset->IsA<URailwayTrackbedDefinition>() ||
		Asset->IsA<URailwayTrackVisualDefinition>());
}

EDataValidationResult URailwayVisualValidator::ValidateLoadedAsset_Implementation(const FAssetData&, UObject* Asset, FDataValidationContext&)
{
	TArray<FText> Errors, Warnings;
	RailwayVisualEditor::ValidateDefinition(*CastChecked<URailwayDefinition>(Asset), Errors, Warnings);
	for (const auto& Warning : Warnings) AssetWarning(Asset, Warning);
	for (const auto& Error : Errors) AssetFails(Asset, Error);
	if (!Errors.IsEmpty()) return EDataValidationResult::Invalid;
	AssetPasses(Asset);
	return EDataValidationResult::Valid;
}

class FRailwayRenderingEditorModule final : public IModuleInterface
{
	void StartupModule() override
	{
		FModuleManager::LoadModuleChecked<FPropertyEditorModule>("PropertyEditor").RegisterCustomClassLayout(
			URailwayRailMeshDefinition::StaticClass()->GetFName(),FOnGetDetailCustomizationInstance::CreateStatic(&RailwayMeshActions::FDetails::Create));
		UToolMenus::RegisterStartupCallback(FSimpleMulticastDelegate::FDelegate::CreateRaw(this, &FRailwayRenderingEditorModule::RegisterMenus));
	}
	void ShutdownModule() override
	{
		if (auto* Properties=FModuleManager::GetModulePtr<FPropertyEditorModule>("PropertyEditor"))
			Properties->UnregisterCustomClassLayout(URailwayRailMeshDefinition::StaticClass()->GetFName());
		UToolMenus::UnRegisterStartupCallback(this);
		UToolMenus::UnregisterOwner(this);
	}
	void RegisterMenus()
	{
		FToolMenuOwnerScoped Owner(this);
		auto* Menu = UToolMenus::Get()->ExtendMenu("ContentBrowser.AssetContextMenu");
		Menu->AddDynamicSection("RailwayImport", FNewToolMenuDelegate::CreateLambda([](UToolMenu* InMenu)
		{
			const auto* Context = InMenu->FindContext<UContentBrowserAssetContextMenuContext>();
			if (!Context || Context->SelectedAssets.Num() != 1) return;
			const FAssetData& Asset = Context->SelectedAssets[0];
			const bool Create=Asset.AssetClassPath==UStaticMesh::StaticClass()->GetClassPathName();
			if (Create || Asset.AssetClassPath==URailwayRailMeshDefinition::StaticClass()->GetClassPathName())
			{
				InMenu->FindOrAddSection("Railway").AddMenuEntry("RailwayMeshAction",
					Create?NSLOCTEXT("Railway","CreateRail","Create Rail Mesh Definition"):NSLOCTEXT("Railway","ConvertRail","Convert"),
					FText::GetEmpty(),FSlateIcon(),FUIAction(FExecuteAction::CreateStatic(&RailwayMeshActions::Run,Asset)));
				return;
			}
			if (Asset.AssetClassPath != URailwayRailProfileDefinition::StaticClass()->GetClassPathName()) return;
			InMenu->FindOrAddSection("Railway").AddMenuEntry("RailwayImportProfile",
				NSLOCTEXT("RailwayRendering", "ImportProfile", "Import Rail Profile (CSV/JSON)"),
				NSLOCTEXT("RailwayRendering", "ReplaceProfile", "Replace outline, regions and provenance after validation."),
				FSlateIcon(), FUIAction(FExecuteAction::CreateStatic(&RailwayVisualEditor::ChooseProfile, Asset)));
		}));
	}
};
IMPLEMENT_MODULE(FRailwayRenderingEditorModule, RailwayRenderingEditor)

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayProfileImportTest, "Railway.Rendering.Editor.ProfileImport",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRailwayProfileImportTest::RunTest(const FString&)
{
	auto* Profile = NewObject<URailwayRailProfileDefinition>();
	Profile->DefinitionId = TEXT("SYNTH_Import");
	Profile->DisplayName = FText::FromString(TEXT("Synthetic import"));
	TArray<FText> Errors, Warnings;
	const char* Csv = "lod,u_m,v_m,edge,region\n0,0.03,-0.1,hard,0\n0,0.03,0,hard,0\n0,-0.03,0,hard,0\n0,-0.03,-0.1,hard,0";
	if (!TestTrue(TEXT("CSV import"), RailwayVisualEditor::Import(*Profile, Csv, false, TEXT("synthetic.csv"), Errors, Warnings)))
		return false;
	auto* Validator = NewObject<URailwayVisualValidator>();
	FDataValidationContext Context;
	FAssetData Data(Profile);
	TestTrue(TEXT("Validator accepts profile"), Validator->CanValidateAsset_Implementation(Data, Profile, Context));
	TestTrue(TEXT("Valid geometry"), Validator->ValidateLoadedAsset(Data, Profile, Context) == EDataValidationResult::Valid);
	TestFalse(TEXT("Reject empty JSON"), RailwayVisualEditor::Import(*Profile, "{}", true, TEXT("bad.json"), Errors, Warnings));
	TestEqual(TEXT("Import failure preserves geometry"), Profile->Lods[0].Outline.Num(), 4);
	Profile->Lods[0].Outline.Swap(1, 2);
	FDataValidationContext Invalid;
	TestTrue(TEXT("Reject crossing"), Validator->ValidateLoadedAsset(Data, Profile, Invalid) == EDataValidationResult::Invalid);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayConstructionValidatorTest, "Railway.Rendering.Editor.ConstructionValidator",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRailwayConstructionValidatorTest::RunTest(const FString&)
{
	const auto Prepare = [](URailwayDefinition* Asset, const TCHAR* Name)
	{
		Asset->DefinitionId = Name;
		Asset->DisplayName = FText::FromString(Name);
	};
	auto* Rail = NewObject<URailwayRailProfileDefinition>();
	Prepare(Rail, TEXT("SYNTH_Rail"));
	TArray<FText> Errors, Warnings;
	const char* Csv = "lod,u_m,v_m,edge,region\n0,0.03,-0.1,hard,0\n0,0.03,0,hard,0\n0,-0.03,0,hard,0\n0,-0.03,-0.1,hard,0";
	if (!TestTrue(TEXT("CSV import"), RailwayVisualEditor::Import(*Rail, Csv, false, TEXT("synthetic.csv"), Errors, Warnings))) return false;
	auto* Material = NewObject<UMaterial>(GetTransientPackage(), TEXT("SYNTH_Timber"));
	auto* Sleeper = NewObject<URailwaySleeperDefinition>();
	Prepare(Sleeper, TEXT("SYNTH_Sleeper"));
	Sleeper->Provenance.bSynthetic = true;
	Sleeper->Meshes.Add(TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(TEXT("/Engine/BasicShapes/Cube.Cube"))));
	Sleeper->NominalLengthMeters = 2;
	Sleeper->NominalWidthMeters = .22;
	Sleeper->NominalHeightMeters = .15;
	Sleeper->MaterialOverride = Material;
	auto* Visual = NewObject<URailwayTrackVisualDefinition>();
	Prepare(Visual, TEXT("SYNTH_Visual"));
	Visual->Provenance.bSynthetic = true;
	Visual->RailProfile = Rail;
	Visual->Sleeper = Sleeper;
	Visual->SleeperSpacingMeters = .65;
	const auto Check = [&](URailwayDefinition& Asset)
	{
		Errors.Reset();
		Warnings.Reset();
		RailwayVisualEditor::ValidateDefinition(Asset, Errors, Warnings);
		return Errors.IsEmpty();
	};
	const auto Mentions = [&](const TCHAR* Text) { return Warnings.ContainsByPredicate([Text](const FText& W) { return W.ToString().Contains(Text); }); };
	// Rails of .06 m width: at 1.435 m their centres are far from the 1.05 m that was assumed for every asset.
	Visual->NominalGaugeMeters = 1.435;
	TestTrue(TEXT("A stated gauge is used: ") + (Errors.IsEmpty() ? FString() : Errors[0].ToString()), Check(*Visual));
	TestTrue(TEXT("The missing flag is reported for the construction"), Mentions(TEXT("SYNTH_Timber")) && Mentions(TEXT("Instanced Static Meshes")));
	TestFalse(TEXT("A mesh without Nanite needs no flag for it"), Mentions(TEXT("Used with Nanite")));
	Check(*Sleeper);
	TestTrue(TEXT("The missing flag is reported for the sleeper"), Mentions(TEXT("SYNTH_Timber")));
	Material->SetUsageByFlag(MATUSAGE_InstancedStaticMeshes, true);
	Check(*Visual);
	TestFalse(TEXT("No warning with the flag"), Mentions(TEXT("SYNTH_Timber")));
	return true;
}
#endif
