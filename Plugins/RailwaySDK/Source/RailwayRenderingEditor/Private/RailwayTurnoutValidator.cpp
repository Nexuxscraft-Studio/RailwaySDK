#include "RailwayTurnoutValidator.h"
#include "AssetRegistry/AssetData.h"
#include "Misc/AutomationTest.h"
#include "Misc/DataValidation.h"
#include "TurnoutUnreal/RailwayTurnoutConversion.h"

bool URailwayTurnoutValidator::CanValidateAsset_Implementation(const FAssetData&, UObject* Asset, FDataValidationContext&) const
{
	const auto* Tracks = Cast<URailwayTrackGeometryDefinition>(Asset);
	return Cast<URailwayTurnoutDefinition>(Asset) || (Tracks && !Tracks->Turnouts.IsEmpty());
}

EDataValidationResult URailwayTurnoutValidator::ValidateLoadedAsset_Implementation(const FAssetData&, UObject* Asset, FDataValidationContext& Context)
{
	FRailwayFindings Findings;
	if (const auto* Definition = Cast<URailwayTurnoutDefinition>(Asset)) Railway::Turnouts::Unreal::CheckLayout(*Definition, Findings);
	else if (const auto* Tracks = Cast<URailwayTrackGeometryDefinition>(Asset))
		for (const auto& Turnout : Tracks->Turnouts)
		{
			FRailwayFindings Own;
			Railway::Turnouts::Unreal::CheckTurnout(Turnout, Own);
			for (auto& F : Own.Items)
			{
				F.Message = FText::Format(NSLOCTEXT("RailwayTurnouts", "TurnoutPrefix", "{0}: {1}"), Turnout.DisplayName.IsEmpty() ? FText::FromName(Turnout.TurnoutId) : Turnout.DisplayName, F.Message);
				Findings.Items.Add(MoveTemp(F));
			}
		}
	AddRailwayNotes(Findings, Context);
	for (const auto& F : Findings.Items)
		if (F.Kind <= ERailwayCheckKind::Unsupported) AssetFails(Asset, F.Message);
	if (Findings.HasErrors()) return EDataValidationResult::Invalid;
	if (const auto* Nothing = Findings.Items.FindByPredicate([](const auto& F) { return F.Kind == ERailwayCheckKind::NotChecked && F.Code == TEXT("Layout"); }))
	{
		// "Not validated" is no answer that the engine accepts here. A missing wheelset is another matter: then only a part is not checked.
		AssetFails(Asset, Nothing->Message);
		return EDataValidationResult::Invalid;
	}
	AssetPasses(Asset);
	return EDataValidationResult::Valid;
}

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRailwayTurnoutValidatorTest, "Railway.Rendering.Editor.TurnoutValidator",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRailwayTurnoutValidatorTest::RunTest(const FString&)
{
	auto* Validator = NewObject<URailwayTurnoutValidator>();
	auto* D = NewObject<URailwayTurnoutDefinition>();
	const auto Check = [&](UObject* Asset, FString& Messages)
	{
		FDataValidationContext Context;
		const auto Result = Validator->CanValidateAsset_Implementation({}, Asset, Context) ? Validator->ValidateLoadedAsset(FAssetData(Asset), Asset, Context) : EDataValidationResult::NotValidated;
		TArray<FText> Warnings, Errors;
		Context.SplitIssues(Warnings, Errors);
		Messages.Reset();
		for (const auto& Issue : Context.GetIssues()) Messages += (Issue.TokenizedMessage ? Issue.TokenizedMessage->ToText() : Issue.Message).ToString() + TEXT("\n");
		return Result;
	};
	FString Messages;
	// Which values are missing is said by the asset itself. A check that calculated nothing must not pass.
	TestTrue(TEXT("Empty definition does not pass"), Check(D, Messages) == EDataValidationResult::Invalid && Messages.Contains(TEXT("not calculated")));
	// Synthetic.
	D->GaugeMeters = 1;
	D->LeadLengthMeters = 1;
	D->RadiusMeters = 100;
	D->AngleRadians = 0.12;
	D->ThroughLengthMeters = 20;
	D->DivergingLegMeters = 8;
	D->BladeLengthMeters = 5;
	D->HeelType = ERailwayBladeHeel::Pivoted;
	D->TipThicknessMeters = 0.003;
	D->ThrowMeters = 0.1;
	D->BladeFlangewayMeters = 0.03;
	D->FrogBluntWidthMeters = 0.01;
	D->FrogFlangewayMeters = 0.045;
	D->CheckFlangewayMeters = 0.04;
	D->FlangewayDepthMeters = 0.04;
	D->WingRail = {0.6, 0.2, 0.03};
	D->CheckRailThrough = D->CheckRailDiverging = {1, 0.6, 0.3, 0.03};
	D->TimberOverhangMeters = 0.45;
	TestTrue(TEXT("No head width"), Check(D, Messages) == EDataValidationResult::Invalid && Messages.Contains(TEXT("rail head")));
	D->HeadWidthMeters = 0.06;
	TestTrue(TEXT("Possible. A wheelset is not given and that is said"), Check(D, Messages) == EDataValidationResult::Valid && Messages.Contains(TEXT("Not checked: A wheelset")));
	D->ThroughLengthMeters = 10;
	TestTrue(TEXT("Ends before the frog"), Check(D, Messages) == EDataValidationResult::Invalid && Messages.Contains(TEXT("before the frog")));
	D->ThroughLengthMeters = 20;

	auto* Tracks = NewObject<URailwayTrackGeometryDefinition>();
	TestTrue(TEXT("Tracks without turnouts are left to the other checks"), Check(Tracks, Messages) == EDataValidationResult::NotValidated);
	FRailwayFindings Findings;
	FRailwayStoredTurnout Turnout;
	if (!TestTrue(TEXT("Make a turnout"), Railway::Turnouts::Unreal::MakeStoredTurnout(*D, ERailwayTurnoutHand::Left, {{0, 0}, 0, 0, 0, 1.065, 0.014}, Turnout, Findings))) return false;
	Tracks->Turnouts.Add(Turnout);
	TestTrue(TEXT("Turnout with its definition"), Check(Tracks, Messages) == EDataValidationResult::Valid && Messages.Contains(TEXT("Not checked")));
	D->DivergingLegMeters = 9;
	TestTrue(TEXT("Changed definition is a warning"), Check(Tracks, Messages) == EDataValidationResult::Valid && Messages.Contains(TEXT("Nothing was moved")));
	Tracks->Turnouts[0].Definition.Reset();
	TestTrue(TEXT("Definition is missing"), Check(Tracks, Messages) == EDataValidationResult::Invalid && Messages.Contains(TEXT("no definition")));
	return true;
}
#endif
