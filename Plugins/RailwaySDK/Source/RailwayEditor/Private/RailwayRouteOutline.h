#pragma once

#include "RailwayEditorTypes.h"

/** One row of the route outliner, free of UI so that it can be tested. */
struct FRailwayOutlineNode
{
	FRailwaySelectionItem Item;
	FText Label;
	FText Status;
	FName Icon;
	/** Object shown in Properties; may be null. */
	TWeakObjectPtr<UObject> Object;
	TArray<TSharedPtr<FRailwayOutlineNode>> Children;
	bool bStartCollapsed = false; // has many rows below
};
using FRailwayOutlineNodePtr = TSharedPtr<FRailwayOutlineNode>;

namespace RailwayRouteOutline
{
	FRailwayOutlineNodePtr Build(const FRailwayRouteContext& Context);
	FRailwayOutlineNodePtr Find(const FRailwayOutlineNodePtr& Root, const FRailwaySelectionItem& Item);
	TArray<FRailwaySelectionItem> Items(const FRailwayOutlineNodePtr& Root);
	/** Rows of several items, in the order of the outline. */
	TArray<FRailwayOutlineNodePtr> FindAll(const FRailwayOutlineNodePtr& Root, const TArray<FRailwaySelectionItem>& Wanted);
	/** Rows whose label contains the text, together with their parents. */
	FRailwayOutlineNodePtr Filter(const FRailwayOutlineNodePtr& Root, const FString& Text);
	/** "51.700000 N 11.100000 E  H 312.40 m", or empty if the route has no geographic frame in this level. */
	FText DescribePosition(const FRailwayRouteContext& Context, const FVector& WorldCm);
	/** Checks of route, geo, terrain and anchor. */
	void Validate(const FRailwayRouteContext& Context, TArray<FRailwayEditorIssue>& Issues);
}
