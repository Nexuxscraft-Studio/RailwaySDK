#pragma once

#include "Containers/Ticker.h"
#include "RailwayRouteCreation.h"
#include "Widgets/SCompoundWidget.h"

class SBox;
class SVerticalBox;
class SWindow;

/** Window of the route wizard. Rules are in RailwayWizard, creation in FRailwayRouteCreation; this class only shows them. */
class SRailwayRouteWizard final : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SRailwayRouteWizard) {}
	SLATE_END_ARGS()

	enum class EPhase : uint8 { Start, Edit, Running, Stopped, Undo, Done };

	/** Shows the window. If it is open already, it comes to the front with its inputs. */
	static TSharedRef<SRailwayRouteWizard> Open();
	static TSharedPtr<SRailwayRouteWizard> Current();
	/** For shutdown and tests: closes without questions. The draft stays as it was saved last. */
	static void CloseNow();

	void Construct(const FArguments&);
	virtual ~SRailwayRouteWizard() override;

	void GoTo(ERailwayWizardPage Page);
	void Create();
	EPhase Phase() const { return State; }
	const FRailwayRouteDraft& Draft() const { return Inputs; }
	const TArray<FRailwayWizardIssue>& Issues() const { return Found; }
	const TSharedPtr<FRailwayGeodataSession>& GetGeodata() const { return Geodata; }
	/** A long step, geodata or terrain, is running. */
	bool IsImporting() const { return State == EPhase::Running && Creation && !Creation->Detail().IsEmpty(); }

private:
	using FRow = SVerticalBox;

	// Phases
	void Show(EPhase Phase);
	TSharedRef<SWidget> StartView();
	TSharedRef<SWidget> StoppedView();
	TSharedRef<SWidget> UndoView();
	TSharedRef<SWidget> ProgressView() const;
	TSharedRef<SWidget> DoneView();
	TSharedRef<SWidget> Footer();

	// Pages
	TSharedRef<SWidget> PageList();
	TSharedRef<SWidget> PageView();
	void General(FRow& Page);
	void Origin(FRow& Page);
	void Reference(FRow& Page);
	void Elevation(FRow& Page);
	void Level(FRow& Page);
	void Imagery(FRow& Page);
	void Summary(FRow& Page);

	// Building blocks
	void Add(FRow& Page, const TSharedRef<SWidget>& Widget, const TAttribute<EVisibility>& Visibility = EVisibility::Visible);
	void Heading(FRow& Page, const FText& Text);
	void Help(FRow& Page, const FText& Text, const TAttribute<EVisibility>& Visibility = EVisibility::Visible);
	void Field(FRow& Page, FName Id, const FText& Label, const FText& Tip, const TSharedRef<SWidget>& Input, const FText& Unit = {}, const TAttribute<EVisibility>& Visibility = EVisibility::Visible);
	void TextField(FRow& Page, FName Id, FString FRailwayRouteDraft::*Member, const FText& Label, const FText& Tip, const FText& Hint = {}, const FText& Unit = {},
		const TAttribute<EVisibility>& Visibility = EVisibility::Visible, TFunction<void(const FString&)> Set = {});
	template <class T> struct TOption { T Value; FText Label, Tip; };
	template <class T> TSharedRef<SWidget> Choice(FName Id, T FRailwayRouteDraft::*Member, const TArray<TOption<T>>& Options);
	void CrsField(FRow& Page, FName Id, FString FRailwayRouteDraft::*Member, uint8 Kind, const FText& Label, const FText& Tip);

	// Actions
	void Changed(FName Field);
	void Check();
	void ShowIssues();
	bool HasPageErrors(ERailwayWizardPage Page) const;
	bool SaveDraft(bool bTell);
	void RequestClose();
	/** One step per frame. A core ticker, because Slate timers stop while the window is not drawn. */
	bool Step(float);
	EActiveTimerReturnType Watch(double, float);
	void Finish();
	void ChooseLevel();
	void OnGeodata();

	FRailwayRouteDraft Inputs;
	TSharedPtr<FRailwayGeodataSession> Geodata; // refers to Inputs
	TSharedPtr<class SRailwayGeodataPanel> GeodataPanel;
	TSharedPtr<class SRailwayTerrainPanel> TerrainPanel;
	FRailwayTerrainPlan Terrain; // for the present files and settings; empty without them
	TArray<FRailwayWizardIssue> Found;
	TSet<FName> Edited; // on this page
	TMap<FName, TSharedPtr<SVerticalBox>> IssueBoxes;
	TSharedPtr<SVerticalBox> PageIssues;
	TSharedPtr<SBox> Body, FooterBox;
	TSharedPtr<FRailwayRouteCreation> Creation;
	TArray<FRailwayUndoItem> Plan;
	FText Message; // line in the footer
	FText Failure;
	EPhase State = EPhase::Start;
	bool bUnsaved = false;
	bool bStop = false;
	bool bWasLoading = false;
	bool bKeptFiles = false;
	bool bRemoveTerrain = false; // second question of the undo
	double StepStarted = 0;
	FDelegateHandle EditorClose;
};
