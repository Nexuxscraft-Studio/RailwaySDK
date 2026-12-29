#include "RailwayTrackDetails.h"
#include "RailwayTrackPanels.h"
#include "DetailCategoryBuilder.h"
#include "DetailLayoutBuilder.h"
#include "DetailWidgetRow.h"
#include "Editor.h"
#include "IDetailGroup.h"
#include "IDetailPropertyRow.h"
#include "IPropertyUtilities.h"
#include "RailwayTrackDraft.h"
#include "RailwayTrackProperties.h"
#include "RailwayTrackText.h"
#include "RailwayTrackVisuals.h"
#include "RailwayVisualDefinitions.h"
#include "RailwayWidgets.h"
#include "Widgets/Input/SNumericEntryBox.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SWrapBox.h"

#define LOCTEXT_NAMESPACE "RailwayEditor"

using RailwayTrackConstruction::FVisual;

namespace
{
const FResetToDefaultOverride& NoReset()
{
	// There is no default value of a construction, and the arrow would set 0.
	static const FResetToDefaultOverride Hidden = FResetToDefaultOverride::Hide();
	return Hidden;
}
}

FRailwayTrackDetails::~FRailwayTrackDetails()
{
	if (!UObjectInitialized()) return;
	FCoreUObjectDelegates::OnObjectPropertyChanged.RemoveAll(this);
	FCoreUObjectDelegates::OnObjectTransacted.RemoveAll(this);
}

void FRailwayTrackDetails::CustomizeDetails(IDetailLayoutBuilder& Builder)
{
	TArray<TWeakObjectPtr<UObject>> Objects;
	Builder.GetObjectsBeingCustomized(Objects);
	for (const auto& Object : Objects)
		if (const auto* Properties = Cast<URailwayTrackProperties>(Object.Get()); Properties && !Properties->IsTemplate()) Items.Add(Properties->Item);
	if (Items.IsEmpty()) return;
	Utilities = Builder.GetPropertyUtilities();
	for (int32 I = 0; I < 2; ++I) Choice.Emplace_GetRef(NewObject<URailwayConstructionChoice>())->Items = Items;
	Values.Reset(NewObject<URailwayConstructionValues>());
	Update();
	FRailwayTrackRange::Get().OnChanged.AddSP(this, &FRailwayTrackDetails::Update);
	URailwayTrackEditing::Get()->OnTracksChanged.AddSP(this, &FRailwayTrackDetails::Update);
	FCoreUObjectDelegates::OnObjectPropertyChanged.AddSPLambda(this, [this](UObject* Object, FPropertyChangedEvent&) { OnObjectChanged(Object); });
	FCoreUObjectDelegates::OnObjectTransacted.AddSPLambda(this, [this](UObject* Object, const FTransactionObjectEvent&) { OnObjectChanged(Object); });

	// Selection and Geometry are open at first. What the user opens or closes is remembered by the editor.
	Builder.EditCategory(TEXT("Selection"));
	Builder.EditCategory(TEXT("Geometry")).AddCustomRow(LOCTEXT("RulesRow", "What Stays")).WholeRowContent().HAlign(HAlign_Fill)[SNew(SBox).Padding(FMargin(0, 4))[RailwayTrackPanels::MakeRules()]];
	Builder.EditCategory(TEXT("Height"), LOCTEXT("ElevationGroup", "Elevation")).InitiallyCollapsed(true);
	Builder.EditCategory(TEXT("Cant")).InitiallyCollapsed(true);
	auto& Category = Builder.EditCategory(TEXT("Construction")).InitiallyCollapsed(true);
	Builder.EditCategory(TEXT("Connections")).InitiallyCollapsed(true);
	Builder.EditCategory(TEXT("Advanced")).InitiallyCollapsed(true);
	Category.AddCustomRow(LOCTEXT("RangeRow", "Range")).WholeRowContent().HAlign(HAlign_Fill)[SNew(SBox).Padding(FMargin(0, 4))[RailwayTrackPanels::MakeRange()]];
	const auto MayChange = TAttribute<bool>::CreateSP(this, &FRailwayTrackDetails::CanChangeTracks);
	if (auto* Row = Category.AddExternalObjectProperty({Choice[0].Get(), Choice[1].Get()}, GET_MEMBER_NAME_CHECKED(URailwayConstructionChoice, Visual)))
		Row->IsEnabled(MayChange).OverrideResetToDefault(NoReset());
	Category.AddCustomRow(LOCTEXT("AppliesRow", "Track Construction Applies To")).NameContent()
		[SNew(STextBlock).Text(LOCTEXT("AppliesName", "Applies To")).Font(IDetailLayoutBuilder::GetDetailFont()).ToolTipText(LOCTEXT("AppliesTip", "What Track Construction changes now, and for which gauge the construction is made. The range is set above."))]
		.ValueContent().MaxDesiredWidth(500)
		[SNew(STextBlock).Tag(TEXT("Construction.AppliesTo")).AutoWrapText(true).Font(IDetailLayoutBuilder::GetDetailFont()).Text(this, &FRailwayTrackDetails::AppliesTo)];
	Category.AddProperty(GET_MEMBER_NAME_CHECKED(URailwayTrackProperties, GaugeMillimeters));

	// Only for a track that has several of them. The height is limited, so that the values below stay in reach.
	Category.AddCustomRow(LOCTEXT("PlacesRow", "Constructions of This Track")).Visibility(TAttribute<EVisibility>::CreateSPLambda(this, [this] { return Places.Num() > 1 ? EVisibility::Visible : EVisibility::Collapsed; }))
		.WholeRowContent().HAlign(HAlign_Fill)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 4, 0, 2)[SNew(STextBlock).Text(LOCTEXT("PlacesName", "Constructions of This Track")).Font(IDetailLayoutBuilder::GetDetailFont())]
			+ SVerticalBox::Slot().AutoHeight()
			[
				SNew(SBox).MaxDesiredHeight(112)
				[
					SAssignNew(List, SListView<FPlacePtr>).Tag(TEXT("Construction.Places")).ListItemsSource(&Places).SelectionMode(ESelectionMode::None)
					.OnGenerateRow(this, &FRailwayTrackDetails::MakePlace)
				]
			]
		];

	Category.AddCustomRow(LOCTEXT("BlendRow", "Transition Length")).NameContent()
		[SNew(STextBlock).Text(LOCTEXT("BlendName", "Transition Length (m)")).Font(IDetailLayoutBuilder::GetDetailFont())]
		.ValueContent()
		[
			SNew(SNumericEntryBox<double>).Tag(TEXT("Construction.Transition")).MinDesiredValueWidth(90).UndeterminedString(LOCTEXT("BlendNone", "no change here")).Font(IDetailLayoutBuilder::GetDetailFont())
			.IsEnabled(TAttribute<bool>::CreateSPLambda(this, [this] { return WhyNoBlend.IsEmpty() && CanChangeTracks(); }))
			.ToolTipText(TAttribute<FText>::CreateSPLambda(this, [this]
			{
				if (!WhyNoBlend.IsEmpty()) return WhyNoBlend;
				FText Why;
				const double Most = URailwayTrackEditing::Get()->LargestVisualBlend(Target.Tracks.IsEmpty() ? NAME_None : Target.Tracks[0], RailwayTrackConstruction::ChangeAtStart(Target), Why);
				const FText Limit = Why.IsEmpty() ? FText::Format(LOCTEXT("BlendLimit", "Largest possible length here: {0} m."), RailwayTrackText::Number(FMath::FloorToDouble(Most * 1000) / 1000, 3)) : Why;
				return FText::Format(LOCTEXT("BlendTip", "For the change of the construction at the start of the range. 0: the construction changes in one place. Larger: the ballast changes its shape over this length in metres, half before and half behind the place.\n{0}"), Limit);
			}))
			.Value(TAttribute<TOptional<double>>::CreateSPLambda(this, [this] { return WhyNoBlend.IsEmpty() ? TOptional<double>(FMath::GridSnap(Blend, 1e-6)) : TOptional<double>(); }))
			.OnValueCommitted_Lambda([Weak = AsWeak(), this](double Value, ETextCommit::Type How)
			{
				const auto Pinned = Weak.Pin();
				if (!Pinned || How == ETextCommit::OnCleared || !WhyNoBlend.IsEmpty() || FMath::Abs(Value - FMath::GridSnap(Blend, 1e-6)) < 1e-9) return; // only left the field
				FText Error;
				if (!URailwayTrackEditing::Get()->SetVisualBlend(Target.Tracks[0], RailwayTrackConstruction::ChangeAtStart(Target), Value, Error)) RailwayTrackSelection::Tell(Error);
				Update();
			})
		];

	Category.AddCustomRow(LOCTEXT("CopyRow", "Make Own Copy")).ValueContent().MaxDesiredWidth(500)
		[
			RailwayUi::Button(TEXT("Construction.Copy"), LOCTEXT("CopyButton", "Make Own Copy"), [Weak = AsWeak(), this]
			{
				const auto Pinned = Weak.Pin();
				if (!Pinned) return;
				FText Error;
				if (!RailwayTrackConstruction::MakeOwnCopy(RailwayTrackConstruction::Find(Items), Error)) RailwayTrackSelection::Tell(Error);
				Update();
			}, false, LOCTEXT("CopyTip", "Copy this construction and its trackbed into the folder of the route, save the copy, and use it in the range or in the selected tracks. You can change its values below. The original stays. Rails, sleepers, fasteners and materials are not copied.\nUndo puts the original back into the track; the copy stays in the project."),
				TAttribute<bool>::CreateSPLambda(this, [this] { return !Target.Only().IsNull() && CanChangeTracks(); }))
		];
	AddValues(Category);
}

void FRailwayTrackDetails::AddValues(IDetailCategoryBuilder& Category)
{
	auto& Group = Category.AddGroup(TEXT("ConstructionValues"), LOCTEXT("ValuesGroup", "Construction Values"));
	Group.SetToolTip(LOCTEXT("ValuesTip", "Measures and parts of the construction itself. They belong to the construction, not to the track."));
	const auto Note = [&Group](FName Tag, TAttribute<FText> Text, TAttribute<EVisibility> When)
	{
		Group.AddWidgetRow().Visibility(When).WholeRowContent().HAlign(HAlign_Fill)[SNew(SBox).Padding(FMargin(0, 3))[SNew(STextBlock).Tag(Tag).AutoWrapText(true).Font(IDetailLayoutBuilder::GetDetailFont()).Text(Text)]];
	};
	const FVisual Visual = Target.Only();
	const auto* V = Visual.LoadSynchronous();
	const FText Why = Target.Visuals.Num() > 1 ? LOCTEXT("ValuesSeveral", "Several constructions are selected. Click one of them in the list, or set a range with only one.") : RailwayTrackConstruction::WhyNotEditable(Visual);
	if (!Why.IsEmpty()) Note(TEXT("Construction.WhyNot"), Why, EVisibility::Visible);
	if (!V || !Values->Read(Visual)) return;
	const auto* Bed = V->Trackbed.LoadSynchronous();
	Note(TEXT("Construction.UsedBy"), TAttribute<FText>::CreateSPLambda(this, [this] { return Used; }), EVisibility::Visible);

	const auto MayEdit = TAttribute<bool>::CreateLambda([bEditable = Why.IsEmpty()] { return bEditable && !GEditor->PlayWorld; });
	const auto Add = [&](FName Name)
	{
		Group.AddExternalObjectProperty({Values.Get()}, Name, EPropertyLocation::Default, FAddPropertyParams()).IsEnabled(MayEdit).OverrideResetToDefault(NoReset());
	};
#define VALUE(Name) GET_MEMBER_NAME_CHECKED(URailwayConstructionValues, Name)
	Add(VALUE(GaugeMillimeters));
	Add(V->RailGeometryMode == ERailwayRailGeometryMode::CustomStaticMesh ? VALUE(RailMesh) : VALUE(RailProfile));
	Add(VALUE(Sleeper));
	Add(VALUE(SleeperSpacingMeters));
	if (V->Fasteners.Num() < 2) Add(VALUE(Fastener));
	else Note(TEXT("Construction.Fasteners"), FText::Format(LOCTEXT("SeveralFasteners", "This construction has {0} different fasteners. Open the asset '{1}' to change them."), V->Fasteners.Num(), RailwayTrackVisuals::NameOf(Visual)), EVisibility::Visible);
	if (!Bed)
	{
		Note(TEXT("Construction.NoBed"), LOCTEXT("ValuesNoBed", "This construction has no trackbed."), EVisibility::Visible);
		return;
	}
	if (Bed->Form == ERailwayTrackbedForm::Free)
	{
		Note(TEXT("Construction.FreeBed"), LOCTEXT("ValuesFree", "The shape of this trackbed is given by single points, so it has no width, slope or depth to enter."), EVisibility::Visible);
		if (Why.IsEmpty())
			Group.AddWidgetRow().ValueContent().MaxDesiredWidth(500)
			[
				RailwayUi::Button(TEXT("Construction.SimpleForm"), LOCTEXT("SimpleButton", "Use Simple Ballast Form"), [Weak = AsWeak(), this]
				{
					const auto Pinned = Weak.Pin();
					if (!Pinned) return;
					FText Error;
					if (!RailwayTrackConstruction::UseSimpleForm(Target.Only(), Error)) RailwayTrackSelection::Tell(Error);
					Update();
				}, false, LOCTEXT("SimpleTip", "Describe the trackbed by width, height, slope and depth instead of single points. The values are taken from the points, and small differences of the shape are possible. The points stay in the asset. (Ctrl + Z: back to the points)"), MayEdit)
			];
	}
	else
	{
		Note(TEXT("Construction.Datum"), Bed->Datum == ERailwayTrackbedDatum::SleeperBottom ? LOCTEXT("DatumSleeper", "The height of the trackbed is measured from the underside of the sleepers; negative values are below it.") : LOCTEXT("DatumRail", "The height of the trackbed is measured from the top of the rails; negative values are below it."), EVisibility::Visible);
		for (const FName Name : {VALUE(TopWidthLeftMeters), VALUE(TopWidthRightMeters), VALUE(TopHeightMeters), VALUE(CrownMeters)}) Add(Name);
		if (Bed->Form == ERailwayTrackbedForm::Ballast)
			for (const FName Name : {VALUE(SideSlopeLeft), VALUE(SideSlopeRight)}) Add(Name);
		Add(VALUE(DepthMeters));
	}
	if (!Bed->MaterialRegionNames.IsEmpty()) Add(VALUE(TrackbedMaterials));
#undef VALUE
}

FString FRailwayTrackDetails::Layout() const
{
	const FVisual Visual = Target.Only();
	const auto* V = Visual.LoadSynchronous();
	const auto* Bed = V ? V->Trackbed.LoadSynchronous() : nullptr;
	FString Text = FString::Printf(TEXT("%d|%s|%s|"), FMath::Min(Target.Visuals.Num(), 2), *Visual.ToString(), *RailwayTrackConstruction::WhyNotEditable(Visual).ToString());
	if (V) Text += FString::Printf(TEXT("%d|%d|%s|"), int32(V->RailGeometryMode), FMath::Max(V->Fasteners.Num(), 1), *V->Trackbed.ToString());
	if (Bed)
	{
		Text += FString::Printf(TEXT("%d|%d|"), int32(Bed->Form), int32(Bed->Datum));
		for (const FName Name : Bed->MaterialRegionNames) Text += Name.ToString() + TEXT(",");
	}
	return Text;
}

void FRailwayTrackDetails::Update()
{
	if (bUpdating) return; // reading tracks may report news
	TGuardValue Guard(bUpdating, true);
	Target = RailwayTrackConstruction::Find(Items);
	URailwayConstructionChoice::Read(Choice, Target);
	if (!Target.Only().IsNull()) Values->Read(Target.Only());
	Info = Target.Visuals.Num() == 1 ? RailwayTrackConstruction::Describe(Target.Visuals[0]) : FText::Format(LOCTEXT("InfoSeveral", "{0} different constructions"), Target.Visuals.Num());
	const int32 Users = RailwayTrackConstruction::UsedBy(Target.Only()).Num();
	Used = FText::Format(LOCTEXT("UsedBy", "Used by {0} {0}|plural(one=track,other=tracks). A change is shown on {0}|plural(one=it,other=all of them)."), Users);
	WhyNoBlend = {};
	const int32 Change = RailwayTrackConstruction::ChangeAtStart(Target, &WhyNoBlend);
	if (Change != INDEX_NONE) Blend = URailwayTrackEditing::Get()->Find(Target.Tracks[0])->Stored()->VisualChanges[Change].BlendMeters;
	Places.Reset();
	if (Target.Tracks.Num() == 1)
		for (const auto& Place : RailwayTrackConstruction::PlacesOf(Target.Tracks[0])) Places.Add(MakeShared<RailwayTrackConstruction::FPlace>(Place));
	if (List) List->RequestListRefresh();
	const FString Now = Layout();
	if (!Shown.IsEmpty() && Now != Shown)
		if (const auto Pinned = Utilities.Pin()) Pinned->RequestForceRefresh(); // in the next frame, because a field may be reporting its value right now
	Shown = Now;
}

void FRailwayTrackDetails::OnObjectChanged(UObject* Object)
{
	const auto* V = Target.Only().Get();
	if (Object && V && (Object == V || Object == V->Trackbed.Get())) Update();
}

FText FRailwayTrackDetails::Stations(const FRailwayTrackPart& Part)
{
	const auto& Draft = FRailwayTrackDraft::Get();
	return FText::Format(LOCTEXT("PartStations", "{0} to {1} m"), RailwayTrackText::Number(Draft.ToShown(Part.Track, Part.From), 2), RailwayTrackText::Number(Draft.ToShown(Part.Track, Part.To), 2));
}

FText FRailwayTrackDetails::AppliesTo() const
{
	const FText To = Target.Range ? FText::Format(LOCTEXT("AppliesRange", "range {0}"), Stations(*Target.Range)) : Target.Tracks.Num() == 1 ? LOCTEXT("AppliesWhole", "whole track") : FText::Format(LOCTEXT("AppliesSeveral", "{0} whole tracks"), Target.Tracks.Num());
	return FText::Format(LOCTEXT("AppliesText", "{0}   ({1})"), To, Info);
}

bool FRailwayTrackDetails::CanChangeTracks() const
{
	FText Why;
	return !GEditor->PlayWorld && URailwayTrackEditing::Get()->CanEdit(Why);
}

TSharedRef<ITableRow> FRailwayTrackDetails::MakePlace(FPlacePtr Place, const TSharedRef<STableViewBase>& Owner) const
{
	const FText Name = RailwayTrackVisuals::NameOf(Place->Visual);
	return SNew(STableRow<FPlacePtr>, Owner).Padding(FMargin(0, 1))
	[
		SNew(SButton).Tag(TEXT("Construction.Place")).ButtonStyle(FAppStyle::Get(), "SimpleButton").ContentPadding(FMargin(2, 1)).HAlign(HAlign_Left)
		.ToolTipText(FText::Format(LOCTEXT("PlaceTip2", "{0} ({1})\nClick: take these stations as range. The field Transition Length then belongs to the start of this construction."), Name, RailwayTrackConstruction::Describe(Place->Visual)))
		.OnClicked_Lambda([Place]
		{
			FText Error;
			if (!FRailwayTrackRange::Get().Set(Place->Part.Track, Place->Part.From, Place->Part.To, Error)) RailwayTrackSelection::Tell(Error);
			return FReply::Handled();
		})
		[
			SNew(STextBlock).Font(IDetailLayoutBuilder::GetDetailFont())
			.Text_Lambda([Place, Name, About = RailwayTrackConstruction::Describe(Place->Visual)] { return FText::Format(LOCTEXT("PlaceText", "{0}   {1}   ({2})"), Stations(Place->Part), Name, About); })
		]
	];
}

#undef LOCTEXT_NAMESPACE
