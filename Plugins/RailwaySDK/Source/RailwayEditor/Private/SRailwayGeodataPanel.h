#pragma once

#include "RailwayGeodataSession.h"
#include "RailwayEditorTypes.h"
#include "Widgets/SCompoundWidget.h"

class SBox;
class SVerticalBox;

namespace RailwayGeodataUi
{
	FRailwayEditorIssue ToIssue(const FRailwayGeodataProblem& Problem);
	FText StateName(ERailwayGeoFileState State);
	/** Tiles, area, resources and distance that the present files cover. */
	TArray<FText> DescribeCoverage(const FRailwayGeodataCheck& Check);
}

/** Choose, check and describe either the reference line or the elevation data. Used by the route wizard and by the later import. */
class SRailwayGeodataPanel final : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SRailwayGeodataPanel) {}
		SLATE_ARGUMENT(TSharedPtr<FRailwayGeodataSession>, Session)
		SLATE_ARGUMENT(bool, Reference)
	SLATE_END_ARGS()

	void Construct(const FArguments& Args);
	void ShowProblems();

private:
	using FBox = SVerticalBox;
	void Refresh();
	void ShowFiles();
	TSharedRef<SWidget> Sources();
	TSharedRef<SWidget> Files() const;
	TSharedRef<SWidget> Lines();
	TSharedRef<SWidget> Hint();
	TSharedRef<SWidget> Systems();
	TSharedRef<SWidget> Coverage() const;
	TSharedRef<SWidget> Provenance();
	TSharedRef<SWidget> Field(FName Id, const FText& Label, const FText& Tip, const TSharedRef<SWidget>& Input);
	TSharedRef<SWidget> TextField(FName Id, TFunction<FString&()> Value, const FText& Label, const FText& Tip, const FText& Hint = {}, bool bDate = false);
	TSharedRef<SWidget> CrsField(FName Id, TFunction<FRailwayCrsReference&()> Value, uint8 Kind, const FText& Label, const FText& Tip);
	void ChooseFiles(bool bFolder);
	/** The user knows which folder the editor remembers. */
	bool Confirm(const FString& Folder) const;
	void Tell(const FText& Error);

	TSharedPtr<FRailwayGeodataSession> Session;
	bool bReference = false;
	TSharedPtr<SBox> SourceBox, FileBox, LineBox, HintBox, CoverageBox;
	TMap<FName, TSharedPtr<SVerticalBox>> ProblemBoxes;
	TSharedPtr<SVerticalBox> OtherProblems;
	FText Refused;
};

/** Tools > Railway > Import Geodata: adds geodata to the open route. */
class SRailwayGeodataWindow final : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SRailwayGeodataWindow) {}
	SLATE_END_ARGS()

	/** Null if no route is open; the reason is shown to the user. */
	static TSharedPtr<SRailwayGeodataWindow> Open();
	static TSharedPtr<SRailwayGeodataWindow> Current();
	static void CloseNow();

	void Construct(const FArguments&, URailwayRouteDefinition* Route);
	void Import();
	const TSharedPtr<FRailwayGeodataSession>& GetSession() const { return Session; }
	const FText& Message() const { return Text; }
	bool IsImporting() const { return Update.IsValid(); }

private:
	void Show();
	void RequestClose();
	bool Step(float);
	FRailwayGeodataTarget MakeTarget() const;

	TStrongObjectPtr<URailwayRouteDefinition> Route;
	FRailwayGeodataInputs Inputs;
	FString Width;
	TSharedPtr<FRailwayGeodataSession> Session; // refers to Inputs
	TUniquePtr<FRailwayGeodataUpdate> Update;
	TSharedPtr<SRailwayGeodataPanel> Panels[2];
	TSharedPtr<SBox> Body;
	FText Text;
	bool bFailed = false, bDone = false;
};
