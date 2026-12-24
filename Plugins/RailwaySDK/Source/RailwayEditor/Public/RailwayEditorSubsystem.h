#pragma once

#include "EditorSubsystem.h"
#include "EditorUndoClient.h"
#include "RailwayEditorTypes.h"
#include "RailwayEditorSubsystem.generated.h"

class AActor;
class ULevel;
class UWorld;
struct FRailwayOutlineNode;
struct FPropertyChangedEvent;

/**
 * The open route, its selection and its check results. One per editor.
 * It does not change assets or level; it only registers the anchor again, so that positions use the current values. Changes in the editor are collected and read once in the next frame.
 */
UCLASS()
class RAILWAYEDITOR_API URailwayEditorSubsystem : public UEditorSubsystem, public FEditorUndoClient
{
	GENERATED_BODY()

public:
	static URailwayEditorSubsystem* Get();

	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	bool OpenRoute(URailwayRouteDefinition* Route, FText& Error);
	void CloseRoute();
	/** Null while no route is open. Valid until the next change. */
	const FRailwayRouteContext* Context() const { return Current.IsSet() ? &Current.GetValue() : nullptr; }
	/** True if route data and level may be changed now. */
	bool CanEdit(FText& WhyNot) const;

	const TArray<FRailwaySelectionItem>& Selection() const { return Selected; }
	/** Items that are not part of the open route are left out. */
	void Select(const TArray<FRailwaySelectionItem>& Items);

	const TArray<FRailwayEditorIssue>& Issues() const { return Found; }
	/** Parts of the open route, built once per change. Null while no route is open. */
	const TSharedPtr<FRailwayOutlineNode>& Outline() const { return Parts; }

	/** Reads assets and level again now. Usually called by the subsystem itself. */
	void Refresh();
	void RefreshSoon();

	/** Route, level content or check results may have changed. */
	FSimpleMulticastDelegate OnChanged;
	FSimpleMulticastDelegate OnSelectionChanged;

	virtual void PostUndo(bool bSuccess) override { RefreshSoon(); }
	virtual void PostRedo(bool bSuccess) override { RefreshSoon(); }

private:
	void OnMapChange(uint32 Flags);
	void OnActor(AActor* Actor);
	void OnObjectChanged(UObject* Object, FPropertyChangedEvent& Event);
	void OnLevel(ULevel* Level, UWorld* World);
	void OnPie(bool bSimulating) { RefreshSoon(); }
	void OnAssetsDeleted(const TArray<UClass*>& Classes) { RefreshSoon(); }
	void OpenRouteOfLevel();
	void ReadContext(URailwayRouteDefinition& Route);

	TOptional<FRailwayRouteContext> Current;
	TArray<FRailwaySelectionItem> Selected;
	TArray<FRailwayEditorIssue> Found;
	TSharedPtr<FRailwayOutlineNode> Parts;
	bool bRefreshPlanned = false;
	bool bLevelIsNew = false;
};
