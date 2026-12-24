#pragma once

#include "RailwayEditorTypes.h"
#include "Textures/SlateIcon.h"

class FUICommandInfo;
class UInteractiveToolBuilder;

/** A button of the Railway toolbar. It either starts a viewport tool (Builder and Command) or runs once (Execute). */
struct FRailwayToolDescriptor
{
	FName Id;
	FText Name;
	FText Tooltip;
	FSlateIcon Icon;
	FName Area;
	int32 Order = 0;
	TFunction<UInteractiveToolBuilder*(UObject* Outer)> Builder;
	TSharedPtr<FUICommandInfo> Command;
	TFunction<void()> Execute;
	/** The context is null while no route is open. If unset, the tool needs a route that can be edited. */
	TFunction<bool(const FRailwayRouteContext* Context, FText& WhyNot)> CanRun;
};

/** Must be cheap: it runs after every change of the route or level. */
using FRailwayValidator = TFunction<void(const FRailwayRouteContext& Context, TArray<FRailwayEditorIssue>& Issues)>;

struct FRailwayExtensionHandle
{
	uint32 Id = 0;
	bool IsValid() const { return Id != 0; }
};

/**
 * Extension points of the workspace. Game thread only.
 * A module calls UnregisterOwner in ShutdownModule. Its running tool is cancelled before that call returns.
 * A refused registration is logged and returns an invalid handle.
 */
class RAILWAYEDITOR_API IRailwayEditorExtensions
{
public:
	virtual ~IRailwayEditorExtensions() = default;
	static IRailwayEditorExtensions& Get();

	virtual FRailwayExtensionHandle RegisterArea(FName Owner, FName Id, const FText& Name, int32 Order) = 0;
	/** The area may be registered later. An area without tools is not shown. */
	virtual FRailwayExtensionHandle RegisterTool(FName Owner, const FRailwayToolDescriptor& Tool) = 0;
	virtual FRailwayExtensionHandle RegisterValidator(FName Owner, FName Id, FRailwayValidator Validator) = 0;
	virtual void Unregister(FRailwayExtensionHandle Handle) = 0;
	virtual void UnregisterOwner(FName Owner) = 0;

	FSimpleMulticastDelegate OnChanged;
};
