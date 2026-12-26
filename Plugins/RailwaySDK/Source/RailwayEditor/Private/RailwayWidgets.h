#pragma once

#include "RailwayEditorTypes.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Text/STextBlock.h"

enum class ERailwayCrsKind : uint8;

/** Small building blocks that the route wizard and the geodata pages share. */
namespace RailwayUi
{
	const FSlateBrush* SeverityIcon(ERailwayIssueSeverity Severity);
	TSharedRef<STextBlock> Paragraph(const FText& Text, bool bSubdued = false);
	TSharedRef<STextBlock> Title(const FText& Text);
	TSharedRef<SButton> Button(FName Id, const FText& Text, TFunction<void()> Run, bool bPrimary = false, const FText& Tip = {}, TAttribute<bool> Enabled = true);
	TAttribute<EVisibility> When(TFunction<bool()> Condition);
	/** Search in the coordinate system registry. */
	TSharedRef<SWidget> CrsPicker(ERailwayCrsKind Kind, TFunction<void(const FString&)> Picked);
	TSharedRef<SWidget> IssueLine(const FRailwayEditorIssue& Issue);
}
