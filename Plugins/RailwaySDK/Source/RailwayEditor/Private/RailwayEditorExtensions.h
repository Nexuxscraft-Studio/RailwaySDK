#pragma once

#include "IRailwayEditorExtensions.h"

class FRailwayEditorExtensions final : public IRailwayEditorExtensions
{
public:
	struct FArea { FName Id; FText Name; int32 Order; };

	virtual FRailwayExtensionHandle RegisterArea(FName Owner, FName Id, const FText& Name, int32 Order) override;
	virtual FRailwayExtensionHandle RegisterTool(FName Owner, const FRailwayToolDescriptor& Tool) override;
	virtual FRailwayExtensionHandle RegisterValidator(FName Owner, FName Id, FRailwayValidator Validator) override;
	virtual void Unregister(FRailwayExtensionHandle Handle) override;
	virtual void UnregisterOwner(FName Owner) override;

	/** Areas that contain tools, in display order. */
	TArray<FArea> VisibleAreas() const;
	TArray<FRailwayToolDescriptor> ToolsIn(FName Area) const;
	TArray<FRailwayToolDescriptor> AllTools() const;
	TOptional<FRailwayToolDescriptor> FindTool(FName Id) const;
	void Validate(const FRailwayRouteContext& Context, TArray<FRailwayEditorIssue>& Issues) const;

private:
	template <class T> struct TEntry { uint32 Handle; FName Owner; FName Id; T Value; };
	template <class T> FRailwayExtensionHandle Add(TArray<TEntry<T>>& List, FName Owner, FName Id, T Value);
	template <class Predicate> void Remove(Predicate Matches);

	TArray<TEntry<FArea>> Areas;
	TArray<TEntry<FRailwayToolDescriptor>> Tools;
	TArray<TEntry<FRailwayValidator>> Validators;
	uint32 LastHandle = 0;
};
