#include "RailwayRouteDetails.h"
#include "DetailCategoryBuilder.h"
#include "DetailLayoutBuilder.h"
#include "DetailWidgetRow.h"
#include "Misc/MessageDialog.h"
#include "RailwayDefinitions.h"
#include "RailwayEditorSubsystem.h"
#include "RailwayWorkspace.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SWrapBox.h"

#define LOCTEXT_NAMESPACE "RailwayEditor"

void FRailwayRouteDetails::CustomizeDetails(IDetailLayoutBuilder& Builder)
{
	TArray<TWeakObjectPtr<UObject>> Objects;
	Builder.GetObjectsBeingCustomized(Objects);
	const TWeakObjectPtr<URailwayRouteDefinition> Route = Objects.Num() == 1 ? Cast<URailwayRouteDefinition>(Objects[0].Get()) : nullptr;
	if (!Route.IsValid() || Route->IsTemplate()) return;

	auto& Category = Builder.EditCategory(TEXT("Route"));
	Category.AddProperty(GET_MEMBER_NAME_CHECKED(URailwayRouteDefinition, Level));
	const auto WhyNot = [Route]
	{
		FText Text;
		const auto* Editor = URailwayEditorSubsystem::Get();
		if (Editor) Editor->CanAssignOpenLevel(Route.Get(), Text);
		return Text;
	};
	Category.AddCustomRow(LOCTEXT("LevelCommands", "Level Open Route")).ValueContent().MaxDesiredWidth(400)
	[
		SNew(SWrapBox).UseAllottedSize(true).InnerSlotPadding(FVector2D(4, 4))
		+ SWrapBox::Slot()
		[
			SNew(SButton).Tag(TEXT("Route.Open")).Text(LOCTEXT("OpenRouteWithLevel", "Open Route"))
			.ToolTipText(LOCTEXT("OpenRouteWithLevelTip", "Open this route together with its level."))
			.OnClicked_Lambda([Route]
			{
				if (RailwayWorkspace::OpenRoute(Route.Get())) RailwayWorkspace::Open();
				return FReply::Handled();
			})
		]
		+ SWrapBox::Slot()
		[
			SNew(SButton).Tag(TEXT("Route.UseLevel")).Text(LOCTEXT("UseLevel", "Use Open Level"))
			.IsEnabled_Lambda([WhyNot] { return WhyNot().IsEmpty(); })
			.ToolTipText_Lambda([WhyNot]
			{
				const FText Text = WhyNot();
				return Text.IsEmpty() ? LOCTEXT("UseLevelTip", "Assign the level that is open now to this route. Save the asset afterwards.") : Text;
			})
			.OnClicked_Lambda([Route]
			{
				FText Error;
				if (!URailwayEditorSubsystem::Get()->AssignOpenLevel(Route.Get(), Error)) FMessageDialog::Open(EAppMsgType::Ok, Error);
				return FReply::Handled();
			})
		]
	];
}

#undef LOCTEXT_NAMESPACE
