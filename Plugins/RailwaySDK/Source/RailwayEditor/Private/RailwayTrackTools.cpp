#include "RailwayTrackTools.h"
#include "BaseBehaviors/ClickDragBehavior.h"
#include "BaseBehaviors/KeyInputBehavior.h"
#include "BaseBehaviors/MouseHoverBehavior.h"
#include "BaseBehaviors/MouseWheelBehavior.h"
#include "BaseBehaviors/SingleClickBehavior.h"
#include "CanvasItem.h"
#include "CanvasTypes.h"
#include "Editor.h"
#include "EditorModeManager.h"
#include "Engine/Engine.h"
#include "Engine/Font.h"
#include "Framework/Commands/UICommandInfo.h"
#include "IRailwayEditorExtensions.h"
#include "InteractiveToolManager.h"
#include "RailwayEditorMode.h"
#include "RailwayEditorSubsystem.h"
#include "RailwayTrackPanels.h"
#include "RailwayTrackProperties.h"
#include "RailwayTrackSettings.h"
#include "RailwayWorkspace.h"
#include "SceneManagement.h"
#include "SceneView.h"
#include "Styling/AppStyle.h"
#include "TimerManager.h"
#include "ToolContextInterfaces.h"

#define LOCTEXT_NAMESPACE "RailwayEditor"

namespace
{
TWeakObjectPtr<URailwayLayTrackTool> RunningLay;
constexpr int ShiftId = 1, CtrlId = 2;
constexpr double PickSlope = 0.012; // about 10 pixels at a normal field of view

template <class TBehavior>
void AddKeys(UInteractiveTool& Tool, IKeyInputBehaviorTarget* Target, const TArray<FKey>& Keys)
{
	auto* Behavior = NewObject<TBehavior>(&Tool);
	Behavior->bRequireAllKeys = false;
	Behavior->Initialize(Target, Keys);
	Behavior->ModifierCheckFunc = [](const FInputDeviceState& Input) { return !Input.bCtrlKeyDown && !Input.bAltKeyDown && !Input.bShiftKeyDown; };
	Tool.AddInputBehavior(Behavior);
}

/** Ends the tool after the current input was handled. */
void StopLater()
{
	GEditor->GetTimerManager()->SetTimerForNextTick([]
	{
		if (auto* Mode = Cast<URailwayEditorMode>(GLevelEditorModeTools().GetActiveScriptableMode(URailwayEditorMode::ModeId))) Mode->StopTool();
	});
}

struct FHudLine { FString Text; FLinearColor Color; };

/** Lines with a dark background, broken at spaces and kept inside of the view. */
void DrawLines(FCanvas& Canvas, const FSceneView& View, FVector2D Place, const TArray<FHudLine>& Input)
{
	const UFont* Font = GEngine->GetSmallFont();
	if (!Font) return;
	constexpr int32 MaxWidth = 380;
	TArray<FHudLine> Lines;
	int32 Width = 0;
	const int32 Height = Font->GetStringHeightSize(TEXT("Ag")) + 3;
	for (const auto& Line : Input)
	{
		TArray<FString> Words;
		Line.Text.ParseIntoArray(Words, TEXT(" "));
		FString Row;
		for (const FString& Word : Words)
		{
			const FString Longer = Row.IsEmpty() ? Word : Row + TEXT(" ") + Word;
			if (!Row.IsEmpty() && Font->GetStringSize(*Longer) > MaxWidth)
			{
				Lines.Add({Row, Line.Color});
				Row = TEXT("   ") + Word;
			}
			else Row = Longer;
		}
		Lines.Add({Row, Line.Color});
	}
	for (const auto& Line : Lines) Width = FMath::Max(Width, Font->GetStringSize(*Line.Text));
	const float Scale = FMath::Max(Canvas.GetDPIScale(), 0.1f);
	const FVector2D Size = FVector2D(View.UnscaledViewRect.Size()) / Scale, Box(Width + 14, Lines.Num() * Height + 8);
	Place = Place / Scale + FVector2D(22, 18);
	Place.X = FMath::Clamp(Place.X, 0., FMath::Max(Size.X - Box.X, 0.));
	Place.Y = FMath::Clamp(Place.Y, 0., FMath::Max(Size.Y - Box.Y - 40, 0.)); // the lowest lines belong to the Railway Mode
	FCanvasTileItem Back(Place, Box, FLinearColor(0, 0, 0, 0.72f));
	Back.BlendMode = SE_BLEND_Translucent;
	Canvas.DrawItem(Back);
	for (int32 I = 0; I < Lines.Num(); ++I)
	{
		FCanvasTextItem Item(Place + FVector2D(7, 4 + I * Height), FText::FromString(Lines[I].Text), Font, Lines[I].Color);
		Canvas.DrawItem(Item);
	}
}
}

UInteractiveTool* URailwayLayTrackToolBuilder::BuildTool(const FToolBuilderState& State) const { return NewObject<URailwayLayTrackTool>(State.ToolManager); }
UInteractiveTool* URailwayEditTrackToolBuilder::BuildTool(const FToolBuilderState& State) const { return NewObject<URailwayEditTrackTool>(State.ToolManager); }
UInteractiveTool* URailwaySelectTrackToolBuilder::BuildTool(const FToolBuilderState& State) const { return NewObject<URailwaySelectTrackTool>(State.ToolManager); }

URailwayLayTrackTool* URailwayLayTrackTool::Active() { return RunningLay.Get(); }

void URailwayLayTrackTool::Setup()
{
	Super::Setup();
	Session = MakeShared<FRailwayTrackLaying>(*URailwayTrackEditing::Get());
	RunningLay = this;
	SetToolDisplayName(LOCTEXT("LayName", "Lay Track"));

	auto* Click = NewObject<USingleClickInputBehavior>(this);
	Click->Initialize(this);
	Click->ModifierCheckFunc = [](const FInputDeviceState& Input) { return !Input.bCtrlKeyDown && !Input.bAltKeyDown; };
	AddInputBehavior(Click);
	auto* Hover = NewObject<UMouseHoverBehavior>(this);
	Hover->Initialize(this);
	AddInputBehavior(Hover);
	auto* Turn = NewObject<UMouseWheelInputBehavior>(this);
	Turn->Initialize(this);
	Turn->ModifierCheckFunc = [this](const FInputDeviceState& Input)
	{
		// The plain wheel moves the camera, and two modifiers at once mean something else elsewhere.
		if (int32(Input.bCtrlKeyDown) + int32(Input.bShiftKeyDown) + int32(Input.bAltKeyDown) != 1) return false;
		WheelFor = Input.bCtrlKeyDown ? EWheel::Radius : Input.bShiftKeyDown ? EWheel::Gradient : EWheel::Elevation;
		return true;
	};
	AddInputBehavior(Turn);
	AddKeys<UKeyInputBehavior>(*this, this, {EKeys::Enter, EKeys::Escape, EKeys::C});
}

void URailwayLayTrackTool::Shutdown(EToolShutdownType Type)
{
	// Also when the engine accepts tools before saving or playing: a preview is never kept.
	Session.Reset();
	URailwayTrackSettings::Get().SaveConfig();
	if (RunningLay == this) RunningLay.Reset();
	Super::Shutdown(Type);
}

void URailwayLayTrackTool::OnClicked(const FInputDeviceRay& Pos)
{
	Mouse = Pos.ScreenPosition;
	Session->SetTarget(Pos.WorldRay);
	FText Error;
	const auto Before = URailwayTrackSettings::Get().Visual;
	if (!Session->Click(Error)) RailwayTrackSelection::Tell(Error);
	else if (const auto& Visual = URailwayTrackSettings::Get().Visual; Visual != Before)
		RailwayTrackSelection::Tell(FText::Format(LOCTEXT("Adopted", "Track Construction is now {0}, as on the track that goes on."), Visual.IsNull() ? LOCTEXT("SimpleRails", "simple rails") : FText::FromString(Visual.GetAssetName())), false);
}

bool URailwayLayTrackTool::OnUpdateHover(const FInputDeviceRay& Pos)
{
	Mouse = Pos.ScreenPosition;
	Session->SetTarget(Pos.WorldRay);
	GEditor->RedrawLevelEditingViewports();
	return true;
}

void URailwayLayTrackTool::OnEndHover()
{
	// The engine also ends hovering for every turn of the wheel and for a click into a panel. The preview stays at the last place,
	// so that changed settings are visible at once.
}

void URailwayLayTrackTool::Wheel(double Steps)
{
	if (WheelFor == EWheel::Radius) Session->AdjustRadius(Steps);
	else if (WheelFor == EWheel::Gradient) Session->AdjustGradient(Steps);
	else Session->AdjustElevation(Steps);
	GEditor->RedrawLevelEditingViewports();
}

void URailwayLayTrackTool::OnKeyPressed(const FKey& Key)
{
	if (Key == EKeys::Enter) Finish();
	else if (Key == EKeys::Escape) Cancel();
	else if (Key == EKeys::C && !Session->Offered().IsEmpty())
	{
		FText Error;
		if (!Session->ConnectOffered(Error)) RailwayTrackSelection::Tell(Error);
	}
}

void URailwayLayTrackTool::Finish()
{
	Session->Finish();
	GEditor->RedrawLevelEditingViewports();
}

void URailwayLayTrackTool::Cancel()
{
	if (!Session->Cancel()) StopLater();
	GEditor->RedrawLevelEditingViewports();
}

void URailwayLayTrackTool::Render(IToolsContextRenderAPI* API)
{
	if (Session) RailwayTrackSelection::DrawPreview(*API->GetPrimitiveDrawInterface(), *Session);
}

void URailwayLayTrackTool::DrawHUD(FCanvas* Canvas, IToolsContextRenderAPI* API)
{
	if (!Session || !Session->Preview().bShown || !API->GetSceneView()) return;
	// Only beside the mouse. The engine remembers the view while the mouse is in a panel.
	if (!EnumHasAnyFlags(API->GetViewInteractionState(), EViewInteractionState::Hovered)) return;
	const auto& Now = Session->Preview();
	const FLinearColor Color = !Now.bValid ? FLinearColor(1, .35f, .3f) : Now.HasWarnings() ? FLinearColor(1, .85f, .2f) : FLinearColor(.4f, 1, .45f);
	TArray<FHudLine> Lines{{Session->Summary().ToString(), Color}};
	for (const auto& Row : Session->Values()) Lines.Add({FString::Printf(TEXT("%s: %s"), *Row.Key.ToString(), *Row.Value.ToString()), FLinearColor::White});
	if (!Now.Snaps.IsEmpty()) Lines.Add({FText::Format(LOCTEXT("SnapsLine", "Snaps: {0}"), FText::Join(INVTEXT(", "), Now.Snaps)).ToString(), FLinearColor(.6f, .85f, 1)});
	for (const auto& M : Now.Messages)
	{
		const bool bError = M.Severity == ERailwayIssueSeverity::Error, bWarning = M.Severity == ERailwayIssueSeverity::Warning;
		Lines.Add({FText::Format(bError ? LOCTEXT("HudError", "[X] {0}") : bWarning ? LOCTEXT("HudWarning", "[!] {0}") : LOCTEXT("HudInfo", "[i] {0}"), M.Text).ToString(),
			bError ? FLinearColor(1, .35f, .3f) : bWarning ? FLinearColor(1, .85f, .2f) : FLinearColor(.8f, .8f, .8f)});
	}
	if (!Session->Offered().IsEmpty()) Lines.Add({LOCTEXT("OfferLine", "C: connect the ends that fit").ToString(), FLinearColor(.6f, .85f, 1)});
	DrawLines(*Canvas, *API->GetSceneView(), Mouse, Lines);
}

void URailwaySelectTrackTool::Setup()
{
	Super::Setup();
	SetToolDisplayName(LOCTEXT("SelectName", "Select Track"));
	auto* Drag = NewObject<UClickDragInputBehavior>(this);
	Drag->Initialize(this);
	Drag->ModifierCheckFunc = [](const FInputDeviceState& Input) { return !Input.bAltKeyDown; };
	Drag->Modifiers.RegisterModifier(ShiftId, FInputDeviceState::IsShiftKeyDown);
	Drag->Modifiers.RegisterModifier(CtrlId, FInputDeviceState::IsCtrlKeyDown);
	AddInputBehavior(Drag);
	AddKeys<UKeyInputBehavior>(*this, this, {EKeys::Escape, EKeys::Delete});
}

void URailwaySelectTrackTool::OnClickPress(const FInputDeviceRay& Pos)
{
	bPressed = true;
	bDragging = false;
	From = To = Pos.ScreenPosition;
}

void URailwaySelectTrackTool::OnClickDrag(const FInputDeviceRay& Pos)
{
	To = Pos.ScreenPosition;
	bDragging |= FVector2D::Distance(From, To) > 5;
	GEditor->RedrawLevelEditingViewports();
}

void URailwaySelectTrackTool::OnClickRelease(const FInputDeviceRay& Pos)
{
	if (!bPressed) return;
	auto& Editor = *URailwayEditorSubsystem::Get();
	const auto Unit = URailwayTrackSettings::Get().SelectUnit;
	if (bDragging)
	{
		FBox2D Box(ForceInit);
		Box += From;
		Box += Pos.ScreenPosition;
		const auto Found = RailwayTrackSelection::InRectangle(Box, [this](const FVector& World, FVector2D& Screen) { return FSceneView::ProjectWorldToScreen(World, ViewRect, ViewProjection, Screen); }, Unit);
		TArray<FRailwaySelectionItem> Items = bCtrl || bShift ? Editor.Selection().FilterByPredicate(&RailwayTrackSelection::IsTrackItem) : TArray<FRailwaySelectionItem>();
		for (const auto& Item : Found) Items.AddUnique(Item);
		Editor.Select(Items);
	}
	else
	{
		// Selected elsewhere in the meantime: the range starts there.
		if (Editor.Selection() != Selected) Anchor = RailwayTrackSelection::AnchorOf(Editor.Selection());
		const auto Hit = URailwayTrackEditing::Get()->Pick(Pos.WorldRay, PickSlope);
		Editor.Select(RailwayTrackSelection::Click(Editor.Selection(), Hit, Unit, bCtrl, bShift, Anchor));
		auto& Draft = FRailwayTrackDraft::Get();
		if (Hit) Draft.SetMarked(FRailwayTrackPlace{Hit->Track, Draft.ToShown(Hit->Track, Hit->Station)});
		else if (!bCtrl && !bShift) Draft.SetMarked({});
	}
	Selected = Editor.Selection();
	RailwayWorkspace::ShowSelected();
	bDragging = bPressed = false;
	GEditor->RedrawLevelEditingViewports();
}

void URailwaySelectTrackTool::OnKeyPressed(const FKey& Key)
{
	auto& Editor = *URailwayEditorSubsystem::Get();
	const auto Items = Editor.Selection().FilterByPredicate(&RailwayTrackSelection::IsTrackItem);
	if (Key == EKeys::Escape)
	{
		if (Items.IsEmpty()) StopLater();
		Editor.Select({});
	}
	else if (!Items.IsEmpty())
	{
		FText Error;
		if (!URailwayTrackEditing::Get()->Delete(Items, Error)) RailwayTrackSelection::Tell(Error);
	}
	GEditor->RedrawLevelEditingViewports();
}

void URailwaySelectTrackTool::Render(IToolsContextRenderAPI* API)
{
	// The mouse reports pixels of this view.
	if (const auto* View = API->GetSceneView(); View && API->GetViewInteractionState() != EViewInteractionState::None)
	{
		ViewProjection = View->ViewMatrices.GetWorldToClip();
		ViewRect = View->UnscaledViewRect;
	}
}

void URailwaySelectTrackTool::DrawHUD(FCanvas* Canvas, IToolsContextRenderAPI* API)
{
	if (!bDragging) return;
	const float Scale = FMath::Max(Canvas->GetDPIScale(), 0.1f);
	const FVector2D A = FVector2D::Min(From, To) / Scale, B = FVector2D::Max(From, To) / Scale;
	FCanvasTileItem Area(A, B - A, FLinearColor(.1f, .4f, 1, .18f));
	Area.BlendMode = SE_BLEND_Translucent;
	Canvas->DrawItem(Area);
	FCanvasBoxItem Border(A, B - A);
	Border.SetColor(FLinearColor(.3f, .6f, 1));
	Canvas->DrawItem(Border);
}

void URailwayEditTrackTool::Setup()
{
	Super::Setup();
	SetToolDisplayName(LOCTEXT("EditName", "Edit Track"));
	auto* Hovering = NewObject<UMouseHoverBehavior>(this);
	Hovering->Initialize(this);
	AddInputBehavior(Hovering);
	AddKeys<UKeyInputBehavior>(*this, this, {EKeys::Enter, EKeys::S});
}

void URailwayEditTrackTool::Shutdown(EToolShutdownType Type)
{
	// The draft stays: it is also shown in the panels, and Apply or Cancel there ends it.
	OnTerminateDragSequence();
	FRailwayTrackDraft::Get().SetHover({});
	Super::Shutdown(Type);
}

TOptional<FRailwayTrackHandle> URailwayEditTrackTool::HandleAt(const FVector2D& Pixel) const
{
	const auto World = URailwayTrackEditing::Get()->RouteToWorld();
	TOptional<FRailwayTrackHandle> Best;
	double Least = 14; // pixels
	if (World)
		for (const auto& H : RailwayTrackHandles::Of(URailwayEditorSubsystem::Get()->Selection()))
		{
			FVector2D Screen;
			if (!FSceneView::ProjectWorldToScreen(World->TransformPosition(RailwayTrackHandles::ShownAt(H, FVector::Dist(Eye, H.Place)) * 100), ViewRect, ViewProjection, Screen)) continue;
			if (const double D = FVector2D::Distance(Screen, Pixel); D < Least)
			{
				Least = D;
				Best = H;
			}
		}
	return Best;
}

/** Where the mouse points: on the level of the handle, or for a height on the vertical line through it. */
TOptional<FVector> URailwayEditTrackTool::TargetOf(const FRay& World) const
{
	const auto Transform = URailwayTrackEditing::Get()->RouteToWorld();
	if (!Transform || !Held) return {};
	const FVector Origin = Transform->InverseTransformPosition(World.Origin) / 100, Direction = Transform->InverseTransformVectorNoScale(World.Direction).GetSafeNormal();
	if (Held->IsHeight())
	{
		// Place on the vertical line that is closest to the ray
		const double Slope = Direction.Z, Flat = 1 - Slope * Slope;
		if (Flat < 1e-4) return {}; // seen from straight above
		const FVector Away = Origin - Held->Place;
		return Held->Place + FVector(0, 0, (Away.Z - FVector::DotProduct(Away, Direction) * Slope) / Flat);
	}
	if (FMath::Abs(Direction.Z) < 1e-3) return {};
	const double T = (Held->Place.Z - Origin.Z) / Direction.Z;
	return T > 0 && T < 1e5 ? Origin + Direction * T : TOptional<FVector>();
}

void URailwayEditTrackTool::OnClickPress(const FInputDeviceRay& Pos)
{
	Mouse = Pos.ScreenPosition;
	Held = bShift || bCtrl ? TOptional<FRailwayTrackHandle>() : HandleAt(Pos.ScreenPosition);
	bMovedHandle = false;
	if (!Held) return Super::OnClickPress(Pos);
	From = Pos.ScreenPosition;
	if (const auto Target = TargetOf(Pos.WorldRay)) Grabbed = Held->Place - *Target;
	else Held.Reset();
}

void URailwayEditTrackTool::OnClickDrag(const FInputDeviceRay& Pos)
{
	Mouse = Pos.ScreenPosition;
	if (!Held) return Super::OnClickDrag(Pos);
	auto& Draft = FRailwayTrackDraft::Get();
	if (!bMovedHandle && FVector2D::Distance(From, Pos.ScreenPosition) <= 3) return;
	URailwayTrackEditing::Get()->Tracks(); // notices undo
	if (bMovedHandle && !Draft.IsDragging()) // ended from outside, for example by undo
	{
		Held.Reset();
		bMovedHandle = false;
		return;
	}
	if (!bMovedHandle) Draft.BeginDrag();
	bMovedHandle = true;
	FText Ignored; // shown as message of the draft
	if (const auto Target = TargetOf(Pos.WorldRay)) RailwayTrackHandles::Drag(*Held, *Target + Grabbed, Ignored);
}

void URailwayEditTrackTool::OnClickRelease(const FInputDeviceRay& Pos)
{
	Mouse = Pos.ScreenPosition;
	if (!Held) return Super::OnClickRelease(Pos);
	if (bMovedHandle) FRailwayTrackDraft::Get().EndDrag(true);
	Held.Reset();
	bMovedHandle = false;
}

void URailwayEditTrackTool::OnTerminateDragSequence()
{
	if (Held && bMovedHandle) FRailwayTrackDraft::Get().EndDrag(false);
	Held.Reset();
	bMovedHandle = false;
	Super::OnTerminateDragSequence();
}

bool URailwayEditTrackTool::OnUpdateHover(const FInputDeviceRay& Pos)
{
	Mouse = Pos.ScreenPosition;
	Near = HandleAt(Pos.ScreenPosition);
	auto& Draft = FRailwayTrackDraft::Get();
	const auto Hit = URailwayTrackEditing::Get()->Pick(Pos.WorldRay, PickSlope);
	Draft.SetHover(Hit ? FRailwayTrackPlace{Hit->Track, Draft.ToShown(Hit->Track, Hit->Station)} : TOptional<FRailwayTrackPlace>());
	GEditor->RedrawLevelEditingViewports(false);
	return true;
}

void URailwayEditTrackTool::OnEndHover()
{
	Near.Reset();
	FRailwayTrackDraft::Get().SetHover({});
}

void URailwayEditTrackTool::OnKeyPressed(const FKey& Key)
{
	auto& Draft = FRailwayTrackDraft::Get();
	FText Error;
	if (Key == EKeys::Enter)
	{
		if (Draft.IsActive() && !Draft.Apply(Error)) RailwayTrackSelection::Tell(Error);
	}
	else if (Key == EKeys::S) SplitHere();
	else if (Key == EKeys::Escape && Held) OnTerminateDragSequence();
	else if (Key == EKeys::Escape && Draft.Cancel()) return;
	else Super::OnKeyPressed(Key);
}

void URailwayEditTrackTool::SplitHere()
{
	const auto& Draft = FRailwayTrackDraft::Get();
	FText Error;
	if (!RailwayTrackCommands::Split(Draft.Hover() ? Draft.Hover() : RailwayTrackCommands::MarkedPlace(), Error)) RailwayTrackSelection::Tell(Error);
}

void URailwayEditTrackTool::Render(IToolsContextRenderAPI* API)
{
	Super::Render(API);
	const auto World = URailwayTrackEditing::Get()->RouteToWorld();
	if (!World || !API->GetSceneView()) return;
	Eye = World->InverseTransformPosition(API->GetSceneView()->ViewLocation) / 100;
	auto& PDI = *API->GetPrimitiveDrawInterface();
	for (const auto& H : RailwayTrackHandles::Of(URailwayEditorSubsystem::Get()->Selection()))
	{
		const bool bBright = (Held && *Held == H) || (!Held && Near && *Near == H);
		const FLinearColor Color = bBright ? FLinearColor(1, .8f, .1f) : H.IsHeight() ? FLinearColor(.2f, .9f, 1) : FLinearColor::White;
		const FVector Foot = World->TransformPosition(H.Place * 100), Top = World->TransformPosition(RailwayTrackHandles::ShownAt(H, FVector::Dist(Eye, H.Place)) * 100);
		if (H.IsHeight()) PDI.DrawLine(Foot, Top, Color, SDPG_Foreground, 2, 0, true);
		PDI.DrawPoint(Top, Color, bBright ? 20 : 15, SDPG_Foreground);
	}
}

void URailwayEditTrackTool::DrawHUD(FCanvas* Canvas, IToolsContextRenderAPI* API)
{
	Super::DrawHUD(Canvas, API);
	if (!API->GetSceneView() || !EnumHasAnyFlags(API->GetViewInteractionState(), EViewInteractionState::Hovered)) return;
	const auto& Draft = FRailwayTrackDraft::Get();
	TArray<FHudLine> Lines;
	if (!Held && Near) Lines.Add({RailwayTrackHandles::Name(Near->Kind).ToString(), FLinearColor(1, .8f, .1f)});
	if (Held || (Draft.IsActive() && Near))
	{
		if (Held)
			if (const FText Value = RailwayTrackHandles::Value(*Held); !Value.IsEmpty()) Lines.Add({Value.ToString(), FLinearColor(1, .8f, .1f)});
		for (const auto& Row : Draft.Effects()) Lines.Add({FString::Printf(TEXT("%s: %s"), *Row.Key.ToString(), *Row.Value.ToString()), FLinearColor::White});
		for (const auto& M : Draft.Messages())
		{
			const bool bError = M.Severity == ERailwayIssueSeverity::Error, bWarning = M.Severity == ERailwayIssueSeverity::Warning;
			Lines.Add({FText::Format(bError ? LOCTEXT("HudError", "[X] {0}") : bWarning ? LOCTEXT("HudWarning", "[!] {0}") : INVTEXT("{0}"), M.Text).ToString(), bError ? FLinearColor(1, .35f, .3f) : bWarning ? FLinearColor(1, .85f, .2f) : FLinearColor(.75f, .8f, .85f)});
		}
		if (!Held && Draft.IsActive()) Lines.Add({LOCTEXT("HudApply", "Enter: apply   Esc: cancel").ToString(), FLinearColor(.6f, .85f, 1)});
	}
	if (!Lines.IsEmpty()) DrawLines(*Canvas, *API->GetSceneView(), Mouse, Lines);
}

namespace
{
TSharedPtr<FUICommandInfo> MakeCommand(FName Id, const FText& Name)
{
	static const auto Context = MakeShared<FBindingContext>(TEXT("RailwayTracks"), LOCTEXT("TrackCommands", "Railway Tracks"), NAME_None, FAppStyle::GetAppStyleSetName());
	TSharedPtr<FUICommandInfo> Command;
	FUICommandInfo::MakeCommandInfo(Context, Command, Id, Name, Name, FSlateIcon(), EUserInterfaceActionType::ToggleButton, FInputChord());
	return Command;
}
}

void RailwayTools::Register(FName Owner)
{
	auto& Extensions = IRailwayEditorExtensions::Get();
	Extensions.RegisterArea(Owner, TEXT("Tracks"), LOCTEXT("TracksArea", "Tracks"), 100);
	const auto Icon = [](FName Name) { return FSlateIcon(FAppStyle::GetAppStyleSetName(), Name); };
	const auto CanEdit = [](const FRailwayRouteContext*, FText& WhyNot) { auto* Editing = URailwayTrackEditing::Get(); return Editing && Editing->CanEdit(WhyNot); };
	const auto WhileLaying = [](const FRailwayRouteContext*, FText& WhyNot)
	{
		auto* Tool = URailwayLayTrackTool::Active();
		if (Tool && Tool->Laying() && Tool->Laying()->IsActive()) return true;
		WhyNot = LOCTEXT("NotLaying", "No track is being laid.");
		return false;
	};
	const auto Always = [](const FRailwayRouteContext*, FText&) { return true; };

	FRailwayToolDescriptor Tool;
	Tool.Area = TEXT("Tracks");
	Tool.Id = Lay;
	Tool.Name = LOCTEXT("Lay", "Lay Track");
	Tool.Tooltip = LOCTEXT("LayTip", "Lay track with clicks: the first click sets the start, every further click confirms a segment.\n\nCtrl + wheel: radius   Shift + wheel: gradient   Alt + wheel: elevation\nEnter: finish   Esc: cancel the preview");
	Tool.Icon = Icon("Icons.Edit");
	Tool.CanRun = CanEdit;
	Tool.Command = MakeCommand(Lay, Tool.Name);
	Tool.Builder = [](UObject* Outer) -> UInteractiveToolBuilder* { return NewObject<URailwayLayTrackToolBuilder>(Outer); };
	Extensions.RegisterTool(Owner, Tool);

	Tool.Id = Select;
	Tool.Name = LOCTEXT("Select", "Select Track");
	Tool.Tooltip = LOCTEXT("SelectTip", "Select segments, sections or tracks in the viewport.\n\nCtrl + click: add or remove   Shift + click: up to here   Drag: rectangle\nDel: delete   Esc: select nothing");
	Tool.Icon = Icon("LevelEditor.SelectMode");
	Tool.Command = MakeCommand(Select, Tool.Name);
	Tool.Builder = [](UObject* Outer) -> UInteractiveToolBuilder* { return NewObject<URailwaySelectTrackToolBuilder>(Outer); };
	Tool.Order = 1;
	Extensions.RegisterTool(Owner, Tool);

	Tool.Id = Edit;
	Tool.Name = LOCTEXT("Edit", "Edit Track");
	Tool.Tooltip = LOCTEXT("EditTip", "Change track that is already laid. Select a segment and drag its handles: length, radius and height. Exact values are in Route Properties and in the Height Profile.\n\nEnter: apply   Esc: cancel   S: split the track under the mouse");
	Tool.Icon = Icon("EditorViewport.TranslateMode");
	Tool.Command = MakeCommand(Edit, Tool.Name);
	Tool.Builder = [](UObject* Outer) -> UInteractiveToolBuilder* { return NewObject<URailwayEditTrackToolBuilder>(Outer); };
	Tool.Order = 2;
	Extensions.RegisterTool(Owner, Tool);

	Tool.Builder = nullptr;
	Tool.Command = nullptr;
	Tool.Id = TEXT("Railway.FinishTrack");
	Tool.Name = LOCTEXT("Finish", "Finish Track");
	Tool.Tooltip = LOCTEXT("FinishTip", "End the track that is being laid. The next click starts another one. (Enter)");
	Tool.Icon = Icon("Icons.Check");
	Tool.CanRun = WhileLaying;
	Tool.Execute = [] { if (auto* Active = URailwayLayTrackTool::Active()) Active->Finish(); };
	Tool.Order = 3;
	Extensions.RegisterTool(Owner, Tool);

	Tool.Id = TEXT("Railway.CancelPlacement");
	Tool.Name = LOCTEXT("CancelPlacement", "Cancel Placement");
	Tool.Tooltip = LOCTEXT("CancelPlacementTip", "Drop the preview. Confirmed segments stay; use Undo to remove them. (Esc)");
	Tool.Icon = Icon("Icons.X");
	Tool.Execute = [] { if (auto* Active = URailwayLayTrackTool::Active()) Active->Cancel(); };
	Tool.Order = 4;
	Extensions.RegisterTool(Owner, Tool);

	Tool.Id = TEXT("Railway.PlacementSettings");
	Tool.Name = LOCTEXT("PlacementSettings", "Track Settings");
	Tool.Tooltip = LOCTEXT("PlacementSettingsTip", "Show Track Placement Settings: geometry, height, construction and parallel tracks.");
	Tool.Icon = Icon("Icons.Settings");
	Tool.CanRun = Always;
	Tool.Execute = [] { RailwayWorkspace::ShowPanel(RailwayWorkspace::PlacementTab); };
	Tool.Order = 5;
	Extensions.RegisterTool(Owner, Tool);

	Tool.Id = TEXT("Railway.SnappingSettings");
	Tool.Name = LOCTEXT("SnappingSettings", "Snapping");
	Tool.Tooltip = LOCTEXT("SnappingSettingsTip", "Show Snapping Settings: terrain, track ends, grid and connections.");
	Tool.Icon = Icon("EditorViewport.LocationGridSnap");
	Tool.Execute = [] { RailwayWorkspace::ShowPanel(RailwayWorkspace::SnappingTab); };
	Tool.Order = 6;
	Extensions.RegisterTool(Owner, Tool);

	Tool.Id = TEXT("Railway.ShowTracks");
	Tool.Name = LOCTEXT("ShowTracks", "Show Tracks");
	Tool.Tooltip = LOCTEXT("ShowTracksTip", "Add missing tracks of the route to the open level, for example after an actor was deleted. The geometry is not changed.");
	Tool.Icon = Icon("Icons.Visible");
	Tool.CanRun = [](const FRailwayRouteContext*, FText& WhyNot)
	{
		if (!URailwayTrackEditing::Get()->CanShow(WhyNot)) return false;
		if (!URailwayTrackEditing::Get()->ActorsAreComplete()) return true;
		WhyNot = LOCTEXT("ShowTracksAll", "All tracks of the route are in the level.");
		return false;
	};
	Tool.Execute = [] { FText Error; if (!URailwayTrackEditing::Get()->RestoreActors(Error)) RailwayTrackSelection::Tell(Error); };
	Tool.Order = 7;
	Extensions.RegisterTool(Owner, Tool);

	Extensions.RegisterValidator(Owner, TEXT("Railway.Tracks"), [](const FRailwayRouteContext&, TArray<FRailwayEditorIssue>& Issues)
	{
		if (auto* Editing = URailwayTrackEditing::Get()) Editing->Validate(Issues);
	});
}

#undef LOCTEXT_NAMESPACE
