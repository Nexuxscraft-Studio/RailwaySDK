#include "RailwayRouteOutline.h"
#include "Algo/Count.h"
#include "AssetRegistry/ARFilter.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "Editor.h"
#include "Engine/World.h"
#include "GeoUnreal/RailwayGeoSubsystem.h"
#include "GeoUnreal/RailwayRouteAnchor.h"
#include "GeoTerrainBuild.h"
#include "Misc/PackageName.h"
#include "RailwayDefinitions.h"
#include "RailwayEditorSubsystem.h"
#include "RailwayTrackEditing.h"
#include "RailwayTrackText.h"

#define LOCTEXT_NAMESPACE "RailwayEditor"

namespace
{
FText NameOf(const URailwayDefinition& Definition)
{
	return Definition.DisplayName.IsEmptyOrWhitespace() ? FText::FromString(Definition.GetName()) : Definition.DisplayName;
}

FRailwayOutlineNodePtr Add(FRailwayOutlineNode& Parent, FName Kind, const FString& Id, const FText& Label, const FText& Status, FName Icon, UObject* Object = nullptr)
{
	auto Node = MakeShared<FRailwayOutlineNode>();
	Node->Item = {Kind, Id};
	Node->Label = Label;
	Node->Status = Status;
	Node->Icon = Icon;
	Node->Object = Object;
	Parent.Children.Add(Node);
	return Node;
}

FText Degrees(double Value, const TCHAR* Positive, const TCHAR* Negative)
{
	return FText::FromString(FString::Printf(TEXT("%.6f %s"), FMath::Abs(Value), Value < 0 ? Negative : Positive));
}

URailwayGeoSourceDefinition* FindSource(FName DefinitionId)
{
	FARFilter Filter;
	Filter.ClassPaths.Add(URailwayGeoSourceDefinition::StaticClass()->GetClassPathName());
	Filter.TagsAndValues.Add(GET_MEMBER_NAME_CHECKED(URailwayDefinition, DefinitionId), DefinitionId.ToString());
	TArray<FAssetData> Assets;
	IAssetRegistry::GetChecked().GetAssets(Filter, Assets);
	return Assets.IsEmpty() ? nullptr : Cast<URailwayGeoSourceDefinition>(Assets[0].GetAsset());
}
}

namespace
{
FText MetresText(double Value) { return FText::Format(INVTEXT("{0} m"), RailwayTrackText::Number(Value, 2)); }

FText SegmentName(const FRailwayHorizontalElementData& E, int32 Index)
{
	const double K = FMath::Max(FMath::Abs(E.StartCurvaturePerMeter), FMath::Abs(E.EndCurvaturePerMeter));
	const double Side = FMath::Abs(E.StartCurvaturePerMeter) > FMath::Abs(E.EndCurvaturePerMeter) ? E.StartCurvaturePerMeter : E.EndCurvaturePerMeter;
	const FText Word = Side < 0 ? LOCTEXT("LeftWord", "left") : LOCTEXT("RightWord", "right");
	const FText Radius = K > 0 ? FText::Format(INVTEXT("{0} m"), RailwayTrackText::Number(1 / K, 1)) : FText();
	const FText Number = FText::AsNumber(Index + 1, &FNumberFormattingOptions::DefaultNoGrouping());
	return E.Type == ERailwayHorizontalElementType::Straight ? FText::Format(LOCTEXT("StraightRow", "{0} Straight"), Number)
		: E.Type == ERailwayHorizontalElementType::Arc ? FText::Format(LOCTEXT("CurveRow", "{0} Curve R {1} {2}"), Number, Radius, Word)
		: FText::Format(LOCTEXT("TransitionRow", "{0} Transition to R {1} {2}"), Number, Radius, Word);
}

void AddTracks(FRailwayOutlineNode& Root)
{
	auto* Editing = URailwayTrackEditing::Get();
	double Total = 0;
	int32 Count = 0;
	bool bUnsaved = false;
	if (Editing)
	{
		for (const auto& View : Editing->Tracks())
		{
			Total += View.Track ? View.Track->GetHorizontalLength() : 0;
			++Count;
		}
		for (const auto& Asset : Editing->Assets()) bUnsaved |= Asset.IsValid() && Asset->GetPackage()->IsDirty() && Asset->GetPackage() != GetTransientPackage();
	}
	FText Status = !Count ? LOCTEXT("NoTracks", "no track yet") : FText::Format(LOCTEXT("TracksStatus", "{0} {0}|plural(one=track,other=tracks), {1}"), Count, MetresText(Total));
	if (bUnsaved) Status = FText::Format(LOCTEXT("TracksUnsaved", "{0}, not saved"), Status);
	const auto Tracks = Add(Root, RailwaySelection::Tracks, TEXT("Tracks"), LOCTEXT("TracksRow", "Tracks"), Status, TEXT("Icons.Layout"));
	if (!Editing) return;
	for (const auto& View : Editing->Tracks())
	{
		const auto* Stored = View.Stored();
		if (!Stored) continue;
		const int32 Elements = Stored->Data.HorizontalElements.Num();
		const auto Track = Add(*Tracks, RailwaySelection::Track, View.Id.ToString(), Stored->DisplayName,
			View.Track ? FText::Format(LOCTEXT("TrackStatus", "{0} {0}|plural(one=segment,other=segments), {1}"), Elements, MetresText(View.Track->GetHorizontalLength()))
				: FText::Format(LOCTEXT("TrackBroken", "not valid: {0}"), FText::FromString(View.Error)), TEXT("Icons.Layout"), View.Asset.Get());
		Track->bStartCollapsed = true;
		const auto Segment = [&](FRailwayOutlineNode& Parent, int32 I)
		{
			const auto& E = Stored->Data.HorizontalElements[I];
			Add(Parent, RailwaySelection::Segment, E.ElementId.ToString(), SegmentName(E, I), MetresText(E.LengthMeters), TEXT("Icons.Edit"));
		};
		int32 Next = 0;
		for (const auto& Section : Stored->Sections) // in the order of the track
		{
			const int32 First = Stored->FindElement(Section.FirstElement), Last = Stored->FindElement(Section.LastElement);
			if (First < Next || Last < First) continue; // reported by the validation
			for (; Next < First; ++Next) Segment(*Track, Next);
			double Length = 0;
			for (int32 I = First; I <= Last; ++I) Length += Stored->Data.HorizontalElements[I].LengthMeters;
			const auto Node = Add(*Track, RailwaySelection::Section, Section.SectionId.ToString(), Section.DisplayName,
				FText::Format(LOCTEXT("SectionStatus", "section, {0} {0}|plural(one=segment,other=segments), {1}"), Last - First + 1, MetresText(Length)), TEXT("Icons.FolderClosed"));
			for (; Next <= Last; ++Next) Segment(*Node, Next);
		}
		for (; Next < Elements; ++Next) Segment(*Track, Next);
	}
}
}

FRailwayOutlineNodePtr RailwayRouteOutline::Build(const FRailwayRouteContext& Context)
{
	const auto* Route = Context.Route.Get();
	if (!Route) return nullptr;
	auto Root = MakeShared<FRailwayOutlineNode>();
	Root->Item = {RailwaySelection::Route, Route->GetPathName()};
	Root->Label = NameOf(*Route);
	Root->Icon = TEXT("LevelEditor.Tabs.Outliner");
	Root->Object = Context.Route.Get();

	const int32 Anchors = Context.Anchors.Num();
	UWorld* World = GEditor->GetEditorWorldContext().World();
	Add(*Root, RailwaySelection::Anchor, TEXT("Anchor"), LOCTEXT("AnchorRow", "Place in level"),
		Anchors == 0 ? LOCTEXT("AnchorMissing", "not in this level") : Anchors == 1 ? LOCTEXT("AnchorOk", "placed")
			: FText::Format(LOCTEXT("AnchorMany", "{0} anchors"), Anchors),
		TEXT("Icons.Transform"), Context.Anchor());

	if (auto* Geo = Context.Geo.Get())
	{
		const FText Status = Geo->bHasGeographicReference
			? FText::Format(LOCTEXT("GeoStatus", "{0}  {1}"), Degrees(Geo->LatitudeDegrees, TEXT("N"), TEXT("S")), Degrees(Geo->LongitudeDegrees, TEXT("E"), TEXT("W")))
			: LOCTEXT("GeoLocal", "local, without geographic position");
		const auto Node = Add(*Root, RailwaySelection::Geo, Geo->GetPathName(), LOCTEXT("GeoRow", "Geo reference"), Status, TEXT("Icons.World"), Geo);
		if (const auto* Terrain = Context.Terrain.Get(); Terrain && !Terrain->Corridor.CentrelineSource.IsNone())
		{
			auto* Line = FindSource(Terrain->Corridor.CentrelineSource);
			Add(*Node, RailwaySelection::Reference, Terrain->Corridor.CentrelineSource.ToString(),
				Line ? NameOf(*Line) : FText::FromName(Terrain->Corridor.CentrelineSource),
				Line ? LOCTEXT("ReferenceOk", "reference line") : LOCTEXT("ReferenceMissing", "reference line, asset not found"),
				TEXT("Icons.Layout"), Line);
		}
	}
	if (auto* Terrain = Context.Terrain.Get())
	{
		const auto* Data = Terrain->RuntimeData.LoadSynchronous();
		// Terrain is either Landscape in the level (corridor) or a data asset of the terrain definition, or both.
		FText Status = !Terrain->RuntimeData.IsNull() && !Data ? LOCTEXT("TerrainMissing", "terrain data, asset not found")
			: Data ? FText::Format(LOCTEXT("TerrainTiles", "{0} {0}|plural(one=tile,other=tiles)"), Data->Records.Num()) : FText();
		// Without the route in this level, only its assets say something about the terrain.
		const auto State = FRailwayTerrainStatus::Of(*Route, World);
		if (Status.IsEmpty()) Status = State.Text;
		else if (State.State != ERailwayTerrainState::NoGeodata) Status = FText::Format(LOCTEXT("TerrainBoth", "{0}, {1}"), Status, State.Text);
		const auto Node = Add(*Root, RailwaySelection::Terrain, Terrain->GetPathName(), LOCTEXT("TerrainRow", "Terrain"), Status, TEXT("LevelEditor.LandscapeMode"), Terrain);
		for (auto* Manifest : FRailwayGeodataImport::FindManifests(Route->DefinitionId))
		{
			const int32 Full = Algo::CountIf(Manifest->Tiles, [](const auto& Tile) { return Tile.Coverage == ERailwayTileCoverage::Full; });
			const int32 Files = Algo::CountIf(Manifest->Files, [](const auto& File) { return File.Error.IsEmpty(); });
			Add(*Node, RailwaySelection::Corridor, Manifest->GetPathName(), LOCTEXT("CorridorRow", "Elevation data"),
				Files ? FText::Format(LOCTEXT("CorridorStatus", "{0} {0}|plural(one=file,other=files), {1} of {2} tiles complete"), Files, Full, Manifest->Tiles.Num())
					: FText::Format(LOCTEXT("CorridorEmpty", "no files yet, {0} tiles needed"), Manifest->Tiles.Num()), TEXT("Icons.Import"), Manifest);
		}
		for (const auto& Use : Terrain->Sources)
		{
			auto* Source = Use.Source.LoadSynchronous();
			Add(*Node, RailwaySelection::Source, Use.Source.ToString(),
				Source ? NameOf(*Source) : FText::FromString(Use.Source.GetAssetName()),
				Source ? LOCTEXT("SourceOk", "elevation source") : LOCTEXT("SourceMissing", "elevation source, asset not found"),
				TEXT("Icons.Import"), Source);
		}
	}
	AddTracks(*Root);
	return Root;
}

FRailwayOutlineNodePtr RailwayRouteOutline::Find(const FRailwayOutlineNodePtr& Root, const FRailwaySelectionItem& Item)
{
	if (!Root || Root->Item == Item) return Root;
	for (const auto& Child : Root->Children)
		if (const auto Found = Find(Child, Item)) return Found;
	return nullptr;
}

namespace
{
void ForEachRow(const FRailwayOutlineNodePtr& Root, TFunctionRef<void(const FRailwayOutlineNodePtr&)> Use)
{
	if (!Root) return;
	Use(Root);
	for (const auto& Child : Root->Children) ForEachRow(Child, Use);
}
}

TArray<FRailwaySelectionItem> RailwayRouteOutline::Items(const FRailwayOutlineNodePtr& Root)
{
	TArray<FRailwaySelectionItem> Result;
	ForEachRow(Root, [&Result](const auto& Node) { Result.Add(Node->Item); });
	return Result;
}

TArray<FRailwayOutlineNodePtr> RailwayRouteOutline::FindAll(const FRailwayOutlineNodePtr& Root, const TArray<FRailwaySelectionItem>& Wanted)
{
	TArray<FRailwayOutlineNodePtr> Result;
	if (Wanted.IsEmpty()) return Result;
	const TSet<FRailwaySelectionItem> Known(Wanted);
	ForEachRow(Root, [&](const auto& Node) { if (Known.Contains(Node->Item)) Result.Add(Node); });
	return Result;
}

FRailwayOutlineNodePtr RailwayRouteOutline::Filter(const FRailwayOutlineNodePtr& Root, const FString& Text)
{
	if (!Root || Text.TrimStartAndEnd().IsEmpty()) return Root;
	auto Copy = MakeShared<FRailwayOutlineNode>(*Root);
	Copy->Children.Reset();
	for (const auto& Child : Root->Children)
		if (const auto Kept = Filter(Child, Text)) Copy->Children.Add(Kept);
	const bool bMatches = Root->Label.ToString().Contains(Text.TrimStartAndEnd());
	return bMatches || !Copy->Children.IsEmpty() ? FRailwayOutlineNodePtr(Copy) : nullptr;
}

FText RailwayRouteOutline::DescribePosition(const FRailwayRouteContext& Context, const FVector& WorldCm)
{
	const auto* Anchor = Context.Anchor();
	const auto* Route = Context.Route.Get();
	const auto* Geo = Anchor ? UWorld::GetSubsystem<URailwayGeoSubsystem>(Anchor->GetWorld()) : nullptr;
	if (!Geo || !Route) return {};
	const auto Place = Geo->WorldToGeographic(Route->DefinitionId, WorldCm);
	if (!Place) return {};
	return FText::Format(LOCTEXT("Position", "{0}  {1}  H {2} m"),
		Degrees(FMath::RadiansToDegrees(Place->Geographic.LatRad), TEXT("N"), TEXT("S")),
		Degrees(FMath::RadiansToDegrees(Place->Geographic.LonRad), TEXT("E"), TEXT("W")),
		FText::FromString(FString::Printf(TEXT("%.2f"), Place->Geographic.HeightM)));
}

namespace
{
/** The definitions check themselves without the editor and name their fields as in C++. Here the frequent texts for the user. */
FText Readable(const FText& Message)
{
	static const TMap<FString, FText> Known = {
		{TEXT("Terrain.Geo differs from Route.Geo."), LOCTEXT("SayGeoDiffers", "The terrain and the route use different geo references. Choose the same one for both.")},
		{TEXT("Terrain out of date."), LOCTEXT("SayTerrainOld", "The terrain belongs to an earlier origin of the route. Check the elevation data again and generate the Landscape again.")},
		{TEXT("OriginGroupHash mismatch or origin unlocked."), LOCTEXT("SayOrigin", "The origin of the route is not locked or was changed after it was locked.")},
		{TEXT("HeadingRadians must be finite."), LOCTEXT("SayHeading", "The heading is not a number.")},
		{TEXT("Invalid LatitudeDegrees."), LOCTEXT("SayLatitude", "The latitude must be between -90 and 90 degrees.")},
		{TEXT("Invalid LongitudeDegrees."), LOCTEXT("SayLongitude", "The longitude must be between -180 and 180 degrees.")},
		{TEXT("Invalid ElevationMeters."), LOCTEXT("SayElevation", "The elevation of the origin is not a number.")},
		{TEXT("Assign a GeographicCrs."), LOCTEXT("SayGeographic", "The geographic coordinate system is missing.")},
		{TEXT("Assign a physical VerticalCrs."), LOCTEXT("SayVertical", "The height system is missing or is not a physical one.")},
		{TEXT("Invalid ReferenceProjectedCrs."), LOCTEXT("SayProjected", "The projected coordinate system is not valid.")},
		{TEXT("Specify OriginHeightSource."), LOCTEXT("SayHeightSource", "It is not stated where the elevation of the origin comes from.")},
		{TEXT("Invalid RouteProjectionScaleFactor or ScaleFactorSource."), LOCTEXT("SayScale", "The scale factor of the projection or its source is not valid.")},
		{TEXT("Geo is required."), LOCTEXT("SayNoGeo", "No geo reference is chosen.")},
		{TEXT("Terrain levels must be nested and increasing."), LOCTEXT("SayLevels", "Each terrain level must be wider and coarser than the one before.")},
		{TEXT("Missing terrain source."), LOCTEXT("SayNoSource", "A terrain source is missing.")}};
	const FText* Text = Known.Find(Message.ToString());
	return Text ? *Text : Message;
}
}

void RailwayRouteOutline::Validate(const FRailwayRouteContext& Context, TArray<FRailwayEditorIssue>& Issues)
{
	const auto* Route = Context.Route.Get();
	if (!Route) return;
	auto Report = [&Issues](ERailwayIssueSeverity Severity, FName Code, const FText& What, const FText& Fix, const UObject* Asset, TOptional<FVector> World = {})
	{
		Issues.Add({Severity, Code, What, Fix, FSoftObjectPath(Asset), World});
	};
	using enum ERailwayIssueSeverity;

	bool bAssetsValid = true;
	const TArray<TPair<const URailwayDefinition*, FText>> Definitions = {
		{Route, LOCTEXT("RouteKind", "Route")}, {Context.Geo.Get(), LOCTEXT("GeoKind", "Geo reference")}, {Context.Terrain.Get(), LOCTEXT("TerrainKind", "Terrain")}};
	for (const auto& Entry : Definitions)
	{
		TArray<FText> Errors;
		if (!Entry.Key || Entry.Key->Validate(Errors)) continue;
		bAssetsValid = false;
		for (const FText& Message : Errors)
			Report(Error, TEXT("Definition.Field"), FText::Format(LOCTEXT("FieldWhat", "{0}: {1}"), Entry.Value, Readable(Message)),
				LOCTEXT("FieldFix2", "Select the entry and correct the value in Route Properties."), Entry.Key);
	}
	if (!Route->Geo.IsNull() && !Context.Geo.IsValid())
	{
		bAssetsValid = false;
		Report(Error, TEXT("Route.GeoMissing"), LOCTEXT("GeoGone", "The geo reference of the route could not be loaded."),
			LOCTEXT("GeoGoneFix", "Restore the asset or choose another one in the route."), Route);
	}
	if (!Route->Terrain.IsNull() && !Context.Terrain.IsValid())
	{
		bAssetsValid = false;
		Report(Error, TEXT("Route.TerrainMissing"), LOCTEXT("TerrainGone", "The terrain definition of the route could not be loaded."),
			LOCTEXT("TerrainGoneFix", "Restore the asset or choose another one in the route."), Route);
	}

	if (const auto* Terrain = Context.Terrain.Get())
	{
		const FText Fix = LOCTEXT("PartGoneFix", "Restore the asset or choose another one in the terrain definition.");
		if (!Terrain->RuntimeData.IsNull() && !Terrain->RuntimeData.LoadSynchronous())
		{
			bAssetsValid = false;
			Report(Error, TEXT("Terrain.DataMissing"), LOCTEXT("DataGone", "The terrain data could not be loaded."), LOCTEXT("DataGoneFix", "Restore the asset or generate the terrain again."), Terrain);
		}
		for (const auto& Use : Terrain->Sources)
			if (!Use.Source.IsNull() && !Use.Source.LoadSynchronous())
				Report(Warning, TEXT("Terrain.SourceMissing"), FText::Format(LOCTEXT("SourceGone", "The elevation source '{0}' could not be loaded."), FText::FromString(Use.Source.GetAssetName())), Fix, Terrain);
		const FName Line = Terrain->Corridor.CentrelineSource;
		if (!Line.IsNone() && !FindSource(Line))
			Report(Warning, TEXT("Terrain.ReferenceMissing"), FText::Format(LOCTEXT("ReferenceGone", "The reference line '{0}' was not found."), FText::FromName(Line)), Fix, Terrain);
	}

	const auto Manifests = FRailwayGeodataImport::FindManifests(Route->DefinitionId);
	if (Manifests.Num() > 1)
		Report(Error, TEXT("Geodata.TwoManifests"), LOCTEXT("ManifestsWhat", "The route has more than one corridor manifest, so it is not clear which elevation data it uses."),
			LOCTEXT("ManifestsFix", "Delete the manifests that are not needed."), Manifests[1]);
	else if (Manifests.Num() == 1 && Context.Geo.IsValid())
	{
		const auto* Manifest = Manifests[0];
		const int32 Tiles = Manifest->Tiles.Num(), Full = Algo::CountIf(Manifest->Tiles, [](const auto& Tile) { return Tile.Coverage == ERailwayTileCoverage::Full; });
		if (!Manifest->Corridor.Reference.IsNull() && !Manifest->Corridor.Reference.LoadSynchronous())
			Report(Error, TEXT("Geodata.LineMissing"), LOCTEXT("LineGone", "The reference line of the corridor could not be loaded."), LOCTEXT("LineGoneFix", "Restore the asset or import the line again with Import Geodata."), Manifest);
		else if (!FRailwayTerrainCorridorService::IsCurrent(*Manifest, *Context.Geo))
			Report(Warning, TEXT("Geodata.OutOfDate"), LOCTEXT("OldWhat", "The geodata was changed after its last check."), LOCTEXT("OldFix", "Open Import Geodata, check the files and import them again."), Manifest);
		else if (FText Why; !FRailwayGeodataImport::IsConsistent(*Route, *Manifest, Why))
			Report(Error, Manifest->Corridor.Reference->DefinitionId != Context.Terrain->Corridor.CentrelineSource ? TEXT("Geodata.LineMismatch") : TEXT("Geodata.WidthMismatch"), Why,
				LOCTEXT("MismatchFix", "Open Generate Landscape and take over the values of the elevation data, or import the geodata once more. No terrain is generated until then."), Manifest);
		else if (!Manifest->SourceSets.IsEmpty() && Full < Tiles)
			Report(Info, TEXT("Geodata.Gaps"), FText::Format(LOCTEXT("GapsWhat", "The elevation data covers {0} of {1} tiles completely."), Full, Tiles), LOCTEXT("GapsFix", "Add files for the missing area with Import Geodata, or use a narrower corridor."), Manifest);
	}

	const FString Level = URailwayEditorSubsystem::LevelOf(*Route), OpenLevel = GetNameSafe(GEditor->GetEditorWorldContext().World() ? GEditor->GetEditorWorldContext().World()->GetPackage() : nullptr);
	if (Level.IsEmpty())
		Report(Warning, TEXT("Route.NoLevel"), LOCTEXT("NoLevelWhat", "The route has no level, so Open Route cannot open it."),
			LOCTEXT("NoLevelFix", "Open the level that contains the route, select the route and press 'Use Open Level' in its properties. Then save the route."), Route);
	else if (!FPackageName::DoesPackageExist(Level))
		Report(Error, TEXT("Route.LevelMissing"), FText::Format(LOCTEXT("LevelGoneWhat", "The level of the route was not found: {0}."), FText::FromString(Level)),
			LOCTEXT("LevelGoneFix", "Restore the level, or open the right one and press 'Use Open Level' in the properties of the route."), Route);
	else if (!Context.Anchors.IsEmpty() && Level != OpenLevel)
		Report(Warning, TEXT("Route.OtherLevel"), FText::Format(LOCTEXT("OtherLevelWhat", "This level contains the route, but another level is assigned to it: {0}."), FText::FromString(Level)),
			LOCTEXT("OtherLevelFix", "Open the assigned level with Open Route, or press 'Use Open Level' in the properties of the route."), Route);
	if (Context.Anchors.IsEmpty())
		Report(Warning, TEXT("Level.NoAnchor"), LOCTEXT("NoAnchorWhat", "This level does not contain the route."),
			Route->Level.IsNull() || Level == OpenLevel ? LOCTEXT("NoAnchorFix", "Open the level of the route, or place a Railway Route Anchor and choose this route in it.")
				: LOCTEXT("OpenLevelFix", "Use Open Route to open the level of the route."), Route);
	for (const auto& Weak : Context.Anchors)
	{
		const auto* Anchor = Weak.Get();
		if (!Anchor) continue;
		if (Context.Anchors.Num() > 1)
			Report(Error, TEXT("Level.TwoAnchors"), LOCTEXT("TwoAnchorsWhat", "This level contains the route more than once."),
				LOCTEXT("TwoAnchorsFix", "Delete all but one Railway Route Anchor."), nullptr, Anchor->GetActorLocation());
		bool bLandscape = false;
		FText Why;
		// Field errors are already listed above.
		if (!bAssetsValid) continue;
		if (URailwayGeoSubsystem::ValidateRoute(Route, Anchor->GetActorTransform(), bLandscape, Why)) URailwayGeoSubsystem::MakeGeoFrame(*Context.Geo, Why);
		if (!Why.IsEmpty())
			Report(Error, TEXT("Level.AnchorInvalid"), Why, LOCTEXT("AnchorInvalidFix", "Correct the Railway Route Anchor or the assets of the route."),
				nullptr, Anchor->GetActorLocation());
	}

	const auto State = FRailwayTerrainStatus::Of(*Route, GEditor->GetEditorWorldContext().World());
	const UObject* Shown = Manifests.IsEmpty() ? static_cast<const UObject*>(Context.Terrain.Get()) : Manifests[0];
	const FText What = FText::Format(LOCTEXT("StateWhat", "Terrain: {0}."), State.Text);
	const bool bMismatch = Issues.ContainsByPredicate([](const auto& Issue) { return Issue.Code.ToString().StartsWith(TEXT("Geodata.")) && Issue.Severity != Info; });
	if (State.State == ERailwayTerrainState::Error && !bMismatch)
		Report(Error, TEXT("Terrain.Failed"), What, LOCTEXT("FailedFix", "Open Generate Landscape and run it again. Finished tiles stay."), Shown);
	else if (State.State == ERailwayTerrainState::OutOfDate && !bMismatch)
		Report(Warning, TEXT("Terrain.OutOfDate"), What, LOCTEXT("OutOfDateFix", "Open Generate Landscape to update it."), Shown);
	else if (State.State == ERailwayTerrainState::Partial && !Context.Anchors.IsEmpty())
		Report(Info, TEXT("Terrain.Partial"), What, LOCTEXT("PartialFix", "Generate Landscape continues with the open tiles. Tiles without elevation data need more files."), Shown);

	if (const auto* Terrain = Context.Terrain.Get())
	{
		if (Terrain->RuntimeData.IsNull() && Context.TerrainBlocks == 0)
			Report(Info, TEXT("Terrain.Empty"), LOCTEXT("TerrainEmptyWhat", "The route has no terrain in this level yet."),
				Manifests.IsEmpty() ? LOCTEXT("GeodataFix", "Add elevation data with Import Geodata first.") : LOCTEXT("TerrainEmptyFix", "Use Generate Landscape."), Terrain);
	}
	else if (Route->Terrain.IsNull())
		Report(Info, TEXT("Route.NoTerrain"), LOCTEXT("NoTerrainWhat", "The route has no terrain definition."),
			LOCTEXT("NoTerrainFix", "Terrain is optional. Choose a terrain definition in the route if you need it."), Route);
}

#undef LOCTEXT_NAMESPACE
