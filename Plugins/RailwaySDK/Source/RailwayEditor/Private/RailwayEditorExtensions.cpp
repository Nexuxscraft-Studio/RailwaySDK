#include "RailwayEditorExtensions.h"
#include "RailwayEditorLog.h"

DEFINE_LOG_CATEGORY(LogRailwayEditor);

IRailwayEditorExtensions& IRailwayEditorExtensions::Get()
{
	static FRailwayEditorExtensions Extensions;
	return Extensions;
}

template <class T>
FRailwayExtensionHandle FRailwayEditorExtensions::Add(TArray<TEntry<T>>& List, FName Owner, FName Id, T Value)
{
	check(IsInGameThread());
	if (Owner.IsNone() || Id.IsNone() || List.ContainsByPredicate([Id](const TEntry<T>& E) { return E.Id == Id; }))
	{
		UE_LOG(LogRailwayEditor, Error, TEXT("Extension '%s' of '%s' refused: owner or ID missing, or ID already used."), *Id.ToString(), *Owner.ToString());
		return {};
	}
	List.Add({++LastHandle, Owner, Id, MoveTemp(Value)});
	const FRailwayExtensionHandle Handle{LastHandle};
	OnChanged.Broadcast();
	return Handle;
}

FRailwayExtensionHandle FRailwayEditorExtensions::RegisterArea(FName Owner, FName Id, const FText& Name, int32 Order)
{
	return Add(Areas, Owner, Id, FArea{Id, Name, Order});
}

FRailwayExtensionHandle FRailwayEditorExtensions::RegisterTool(FName Owner, const FRailwayToolDescriptor& Tool)
{
	const bool bViewportTool = Tool.Builder && Tool.Command.IsValid() && !Tool.Execute;
	const bool bAction = Tool.Execute && !Tool.Builder;
	if (Tool.Area.IsNone() || Tool.Name.IsEmpty() || !(bViewportTool || bAction))
	{
		UE_LOG(LogRailwayEditor, Error, TEXT("Tool '%s' of '%s' refused: it needs a name, an area and either Execute or Builder with Command."), *Tool.Id.ToString(), *Owner.ToString());
		return {};
	}
	return Add(Tools, Owner, Tool.Id, Tool);
}

FRailwayExtensionHandle FRailwayEditorExtensions::RegisterValidator(FName Owner, FName Id, FRailwayValidator Validator)
{
	if (!Validator)
	{
		UE_LOG(LogRailwayEditor, Error, TEXT("Validator '%s' of '%s' refused: no function."), *Id.ToString(), *Owner.ToString());
		return {};
	}
	return Add(Validators, Owner, Id, MoveTemp(Validator));
}

template <class Predicate>
void FRailwayEditorExtensions::Remove(Predicate Matches)
{
	check(IsInGameThread());
	const int32 Removed = Areas.RemoveAll(Matches) + Tools.RemoveAll(Matches) + Validators.RemoveAll(Matches);
	if (Removed > 0) OnChanged.Broadcast();
}

void FRailwayEditorExtensions::Unregister(FRailwayExtensionHandle Handle)
{
	if (Handle.IsValid()) Remove([Handle](const auto& E) { return E.Handle == Handle.Id; });
}

void FRailwayEditorExtensions::UnregisterOwner(FName Owner)
{
	Remove([Owner](const auto& E) { return E.Owner == Owner; });
}

TArray<FRailwayEditorExtensions::FArea> FRailwayEditorExtensions::VisibleAreas() const
{
	TArray<FArea> Result;
	for (const auto& Area : Areas)
		if (Tools.ContainsByPredicate([&Area](const auto& Tool) { return Tool.Value.Area == Area.Id; })) Result.Add(Area.Value);
	Result.StableSort([](const FArea& A, const FArea& B) { return A.Order < B.Order; });
	return Result;
}

TArray<FRailwayToolDescriptor> FRailwayEditorExtensions::ToolsIn(FName Area) const
{
	TArray<FRailwayToolDescriptor> Result;
	for (const auto& Tool : Tools)
		if (Tool.Value.Area == Area) Result.Add(Tool.Value);
	Result.StableSort([](const FRailwayToolDescriptor& A, const FRailwayToolDescriptor& B) { return A.Order < B.Order; });
	return Result;
}

TArray<FRailwayToolDescriptor> FRailwayEditorExtensions::AllTools() const
{
	TArray<FRailwayToolDescriptor> Result;
	for (const auto& Tool : Tools) Result.Add(Tool.Value);
	return Result;
}

TOptional<FRailwayToolDescriptor> FRailwayEditorExtensions::FindTool(FName Id) const
{
	const auto* Tool = Tools.FindByPredicate([Id](const auto& E) { return E.Id == Id; });
	return Tool ? Tool->Value : TOptional<FRailwayToolDescriptor>();
}

void FRailwayEditorExtensions::Validate(const FRailwayRouteContext& Context, TArray<FRailwayEditorIssue>& Issues) const
{
	const auto Copy = Validators; // a validator may change the registry
	for (const auto& Validator : Copy) Validator.Value(Context, Issues);
}
