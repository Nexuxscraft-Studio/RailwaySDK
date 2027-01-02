#include "RailwayTrackEditing.h"
#include "Algo/BinarySearch.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetToolsModule.h"
#include "CollisionQueryParams.h"
#include "Editor.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GeoLandscapeGenerator.h"
#include "GeoUnreal/RailwayGeoSubsystem.h"
#include "GeoUnreal/RailwayRouteAnchor.h"
#include "HAL/FileManager.h"
#include "LevelEditorViewport.h"
#include "Engine/StaticMesh.h"
#include "Landscape.h"
#include "LandscapeProxy.h"
#include "Misc/PackageName.h"
#include "ObjectTools.h"
#include "RenderGeometry/Constructions.h"
#include "RailwayContentFiles.h"
#include "RailwayEditorLog.h"
#include "RailwayEditorSubsystem.h"
#include "RailwayVisualCompiler.h"
#include "RailwayTrackEditStep.h"
#include "RailwayTrackHistory.h"
#include "RailwayTrackJointCheck.h"
#include "RailwayTrackText.h"
#include "RenderUnreal/RailwayTrackActor.h"
#include "TrackUnreal/RailwayTrackConversion.h"
#include "TrackUnreal/RailwayTrackJoints.h"
#include "TurnoutUnreal/RailwayTurnoutConversion.h"
#include "UObject/UObjectIterator.h"

#define LOCTEXT_NAMESPACE "RailwayEditor"

using namespace Railway::Track;
using Railway::Edit::FEnd;
using Railway::Edit::FFit;
using Railway::Track::Unreal::FRailwayJoint;
using Railway::Track::Unreal::FRailwayPortState;

namespace
{
constexpr double EndCell = 64; // m, cell of the search grid for track ends
constexpr double SamePlace = 1e-3; // m, ends closer than this are examined for a connection

FIntPoint CellOf(double X, double Y) { return {int32(FMath::FloorToDouble(X / EndCell)), int32(FMath::FloorToDouble(Y / EndCell))}; }
FTrackElementId NewElementId() { return Unreal::ToElementId(FGuid::NewGuid()); }
FText Metres(double Value, int32 Digits = 2) { return RailwayTrackText::Number(Value, Digits); }
/** Part of a construction that a message of the compiler is about, in the words of the user. The message itself names fields. */
FText PartOf(const FString& Field)
{
	if (Field.StartsWith(TEXT("Sleeper"))) return LOCTEXT("PartSleeper", "its sleeper");
	if (Field.StartsWith(TEXT("Fastener"))) return LOCTEXT("PartFastener", "one of its fasteners");
	if (Field.StartsWith(TEXT("Trackbed")) || Field.StartsWith(TEXT("TopSurface"))) return LOCTEXT("PartTrackbed", "its trackbed");
	if (Field.Contains(TEXT("Material"))) return LOCTEXT("PartMaterial", "one of its materials");
	if (Field.StartsWith(TEXT("Rail")) || Field.StartsWith(TEXT("Lods")) || Field.StartsWith(TEXT("Gauge"))) return LOCTEXT("PartRail", "its rail");
	return LOCTEXT("PartValue", "one of its parts");
}
}

int32 FRailwayTrackView::ElementAt(double Station) const
{
	const auto Found = Track->FindElementAtStation(FStation(FMath::Clamp(Station, 0., Track->GetHorizontalLength())));
	return Found.Status == ETrackStatus::Ok ? Found.Value.Index : 0;
}

FVector2D FRailwayTrackView::Range(int32 First, int32 Last) const
{
	const auto A = Track->GetElement(First).Value, B = Track->GetElement(Last).Value;
	return {A.StartStation.Value, FMath::Min(B.StartStation.Value + B.Length, Track->GetHorizontalLength())};
}

URailwayTrackEditing* URailwayTrackEditing::Get() { return GEditor ? GEditor->GetEditorSubsystem<URailwayTrackEditing>() : nullptr; }

void URailwayTrackEditing::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	// Route, level or assets changed. The data are read when somebody needs them.
	Collection.InitializeDependency<URailwayEditorSubsystem>()->OnChanged.AddWeakLambda(this, [this]
	{
		Reread(false);
		Update();
	});
	Collection.InitializeDependency<URailwayEditorSubsystem>()->OnSelectionChanged.AddWeakLambda(this, [this] { ++Version; });
	const auto Forget = [this](const UObject* Object)
	{
		if (Object && (Object->IsA<URailwayDefinition>() || Object->IsA<UStaticMesh>()) && !Object->IsA<URailwayTrackGeometryDefinition>()) CheckedVisuals.Reset();
	};
	PropertyHandle = FCoreUObjectDelegates::OnObjectPropertyChanged.AddWeakLambda(this, [Forget](UObject* Object, FPropertyChangedEvent&) { Forget(Object); });
	TransactionHandle = FCoreUObjectDelegates::OnObjectTransacted.AddWeakLambda(this, [Forget](UObject* Object, const FTransactionObjectEvent&) { Forget(Object); });
	FilesHandle = IAssetRegistry::GetChecked().OnFilesLoaded().AddWeakLambda(this, [] { if (auto* Editor = URailwayEditorSubsystem::Get()) Editor->RefreshSoon(); });
	History = MakeShared<FHistory>(*this);
	if (!IsRunningCommandlet()) Ticker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &URailwayTrackEditing::ShowTracks));
}

void URailwayTrackEditing::Deinitialize()
{
	FTSTicker::RemoveTicker(Ticker);
	FCoreUObjectDelegates::OnObjectPropertyChanged.Remove(PropertyHandle);
	FCoreUObjectDelegates::OnObjectTransacted.Remove(TransactionHandle);
	if (auto* Registry = IAssetRegistry::Get()) Registry->OnFilesLoaded().Remove(FilesHandle);
	if (auto* Editor = URailwayEditorSubsystem::Get())
	{
		Editor->OnChanged.RemoveAll(this);
		Editor->OnSelectionChanged.RemoveAll(this);
	}
	History.Reset();
	Views.Reset();
	TurnoutViews.Reset();
	Super::Deinitialize();
}

/** A viewport that is not real-time does not tick the level, and new track would stay invisible. */
bool URailwayTrackEditing::ShowTracks(float)
{
	if (History) History->Listen();
	SettleHistory();
	UWorld* World = GEditor && !GEditor->PlayWorld ? GEditor->GetEditorWorldContext().World() : nullptr;
	if (!World || World->bIsTearingDown) return true;
	bool bNew = false;
	for (TActorIterator<ARailwayTrackActor> It(World); It; ++It)
	{
		const auto Before = It->Render->GetState();
		if (GCurrentLevelEditingViewportClient) It->EditorView = GCurrentLevelEditingViewportClient->GetViewLocation();
		It->Advance();
		bNew |= Before != It->Render->GetState() || It->Render->GetState() == ERailwayRenderState::Building;
	}
	if (bNew) GEditor->RedrawLevelEditingViewports();
	return true;
}

void URailwayTrackEditing::SettleHistory()
{
	if (History) History->Settle();
}

const URailwayRouteDefinition* URailwayTrackEditing::Route() const
{
	const auto* Editor = URailwayEditorSubsystem::Get();
	return Editor && Editor->Context() ? Editor->Context()->Route.Get() : nullptr;
}

TArray<URailwayTrackGeometryDefinition*> URailwayTrackEditing::FindAssets(const FSoftObjectPath& Path, bool bNow, FUnreadable& OutUnreadable)
{
	TArray<URailwayTrackGeometryDefinition*> Found;
	TArray<FAssetData> Saved;
	auto& Registry = IAssetRegistry::GetChecked();
	// A file with a damaged header is not known to the asset registry at all, so nobody would miss its tracks. It may lie anywhere in the
	// project and its route cannot be told. First, because the search also finds files that are only new. A route that was never saved has none.
	const FText Header = LOCTEXT("UnreadableHeader", "The file exists, but its content cannot be read. It may contain tracks of this route.");
	const FString Home = Path.GetLongPackageName();
	if (Home != GetTransientPackage()->GetName() && FPackageName::DoesPackageExist(Home) && !Registry.IsLoadingAssets())
	{
		if (!Files) Files = MakeShared<FRailwayContentFiles>();
		for (const FString& Package : Files->Unreadable(bNow)) OutUnreadable.Emplace(Package, Header);
		for (const FString& Folder : Files->Unsearched()) OutUnreadable.Emplace(Folder, LOCTEXT("UnsearchedFolder", "The folder could not be searched completely. It may contain tracks of this route."));
	}
	Registry.GetAssetsByClass(URailwayTrackGeometryDefinition::StaticClass()->GetClassPathName(), Saved);
	for (const auto& Data : Saved)
	{
		const auto IsOfRoute = [&](const FSoftObjectPath& Of) { return Of == Path || Registry.GetRedirectedObjectPath(Of) == Path; };
		FString Value;
		const bool bKnown = Data.GetTagValue(GET_MEMBER_NAME_CHECKED(URailwayTrackGeometryDefinition, Route), Value);
		if (bKnown && !IsOfRoute(FSoftObjectPath(Value))) continue;
		auto* Asset = Cast<URailwayTrackGeometryDefinition>(Data.GetAsset());
		if (!Asset)
			OutUnreadable.Emplace(Data.PackageName.ToString(), bKnown ? LOCTEXT("UnreadableOwn", "It contains tracks of this route but could not be loaded.") : LOCTEXT("UnreadableUnknown", "It contains tracks, but it could not be loaded and its route is not known."));
		// Without the entry in the asset registry only the asset itself knows its route.
		else if (bKnown || IsOfRoute(Asset->Route.ToSoftObjectPath())) Found.AddUnique(Asset);
	}
	// The level names its assets, also those of a route that was never saved.
	const auto LookForFile = [&](const FString& Package)
	{
		TArray<FAssetData> Inside;
		FString File;
		if (Registry.GetAssetsByPackageName(FName(Package), Inside); !Inside.IsEmpty() || Registry.GetAssetPackageDataCopy(FName(Package)) || FRailwayContentFiles::IsLoaded(Package)) return;
		if (FPackageName::DoesPackageExist(Package, &File) && !OutUnreadable.ContainsByPredicate([&Package](const auto& U) { return U.Key == Package; }))
			OutUnreadable.Emplace(Package, Header);
	};
	if (const auto* World = GEditor->GetEditorWorldContext().World())
		for (TActorIterator<ARailwayTrackActor> It(World); It; ++It)
			if (!It->Geometry.IsNull() && !It->Geometry.Get()) LookForFile(It->Geometry.ToSoftObjectPath().GetLongPackageName());
	// In memory only, for example not saved yet
	for (TObjectIterator<URailwayTrackGeometryDefinition> It(RF_ClassDefaultObject | RF_ArchetypeObject, EInternalObjectFlags::Garbage); It; ++It)
		if (It->Route.ToSoftObjectPath() == Path && (!It->GetPackage()->HasAnyPackageFlags(PKG_PlayInEditor))) Found.AddUnique(*It);
	Found.Remove(nullptr);
	Found.Sort([](const auto& A, const auto& B) { return A.GetPathName() < B.GetPathName(); });
	return Found;
}

const TArray<TWeakObjectPtr<URailwayTrackGeometryDefinition>>& URailwayTrackEditing::Assets()
{
	const auto* Open = Route();
	const FSoftObjectPath Path(Open);
	if (bAssetsKnown && Path == KnownRoute) return Known;
	bSearchFiles |= Path != KnownRoute;
	KnownRoute = Path;
	bAssetsKnown = true;
	Unreadable.Reset();
	TArray<URailwayTrackGeometryDefinition*> Found;
	if (Open)
	{
		Found = FindAssets(Path, bSearchFiles, Unreadable);
		bSearchFiles = false;
	}
	Known.Reset();
	Protected.Reset();
	Blocked = {};
	if (!Unreadable.IsEmpty())
		Blocked = FText::Format(LOCTEXT("TracksUnreadable", "{0}: {1} Nothing can be changed until it can be read again, because its tracks and turnouts would be overlooked. Restore an earlier version of the file, or move it out of the project if it does not belong to it."), FText::FromString(Unreadable[0].Key), Unreadable[0].Value);
	for (auto* Asset : Found)
	{
		Known.Add(Asset);
		if (Asset->SchemaVersion > Asset->GetCurrentSchemaVersion())
			Blocked = FText::Format(LOCTEXT("TracksNewer", "{0} was saved by a newer RailwaySDK. It is shown but not changed, because newer values would be lost."), FText::FromString(Asset->GetName()));
		FString File;
		if (const FString Name = Asset->GetPackage()->GetName(); FPackageName::DoesPackageExist(Name, &File) && IFileManager::Get().IsReadOnly(*File)) Protected = Name;
	}
	return Known;
}

void URailwayTrackEditing::Evaluate(FRailwayTrackView& View, const FRailwayStoredTrack& Stored)
{
	View.Data = Stored.Data;
	View.Error.Reset();
	View.Points.Reset();
	View.Stations.Reset();
	View.Boxes.Reset();
	View.Bounds.Init();
	View.Track = URailwayTrackGeometryDefinition::BuildTrack(Stored.Data, View.Error);
	if (!View.Track) return;
	std::vector<FStation> S;
	View.Track->SampleStations(FStation(0), FStation(View.Track->GetHorizontalLength()), 0.05, 25, S);
	std::vector<FTrackFrame> Frames(S.size());
	std::vector<ETrackStatus> Status(S.size());
	View.Track->EvaluateTrackFrames(S, {}, Frames, Status);
	for (size_t I = 0; I < S.size(); ++I)
	{
		View.Points.Emplace(Frames[I].ReferencePoint.X, Frames[I].ReferencePoint.Y, Frames[I].ReferencePoint.Z);
		View.Stations.Add(S[I].Value);
	}
	for (int32 I = 0; I + 1 < View.Points.Num(); I += FRailwayTrackView::BoxSize)
	{
		FBox& Box = View.Boxes.Emplace_GetRef(ForceInit);
		for (int32 J = I; J <= I + FRailwayTrackView::BoxSize && J < View.Points.Num(); ++J) Box += View.Points[J];
		View.Bounds += Box;
	}
}

void URailwayTrackEditing::Update()
{
	if (bUpdating) return;
	TGuardValue Guard(bUpdating, true);
	const auto& Now = Assets();
	TArray<uint32> Next;
	for (const auto& Asset : Now) Next.Add(Asset.IsValid() ? Asset->GetRevision() ^ PointerHash(Asset.Get()) : 0);
	if (Next == Revisions) return;
	Revisions = MoveTemp(Next);
	TArray<FRailwayTrackView> Old = MoveTemp(Views);
	const auto OldIds = MoveTemp(ById);
	TArray<FRailwayTurnoutView> OldTurnouts = MoveTemp(TurnoutViews);
	const auto OldTurnoutIds = MoveTemp(TurnoutById);
	Views.Reset();
	ById.Reset();
	TurnoutViews.Reset();
	TurnoutById.Reset();
	EndGrid.Reset();
	Elements.Reset();
	DoubleIds.Reset();
	Unclear.Reset();
	Twice = {};
	++Version;
	for (const auto& Asset : Now)
	{
		if (!Asset.IsValid()) continue;
		for (const auto& Stored : Asset->Tracks)
		{
			// Only tracks that changed are evaluated again.
			const int32* Before = OldIds.Find(Stored.Data.SegmentId);
			auto& View = Views.AddDefaulted_GetRef();
			if (Before && Old[*Before].Id == Stored.Data.SegmentId && FRailwayAlignmentData::StaticStruct()->CompareScriptStruct(&Old[*Before].Data, &Stored.Data, 0))
				View = MoveTemp(Old[*Before]);
			else Evaluate(View, Stored);
			View.Asset = Asset;
			View.Id = Stored.Data.SegmentId;
			if (const int32* First = ById.Find(View.Id))
			{
				// The first asset counts, and nothing is changed until there is only one.
				const auto* Other = Views[*First].Asset.Get();
				Twice = Other == Asset.Get() ? FText::Format(LOCTEXT("TracksTwiceInside", "The asset {0} contains the same track twice, so its data are damaged. Nothing can be changed. Use an earlier version of the file."), FText::FromString(Asset->GetName())) : FText::Format(LOCTEXT("TracksTwice", "The assets {0} and {1} contain the same track, for example after copying one. Nothing can be changed until the copy is deleted."),
					FText::FromString(GetNameSafe(Other)), FText::FromString(Asset->GetName()));
				continue;
			}
			ById.Add(View.Id, Views.Num() - 1);
			for (int32 I = 0; I < Stored.Data.HorizontalElements.Num(); ++I)
				if (const FGuid& Id = Stored.Data.HorizontalElements[I].ElementId; !Elements.Contains(Id)) Elements.Add(Id, {Views.Num() - 1, I});
			if (!View.Track) continue;
			for (const auto End : {ERailwayTrackEnd::Start, ERailwayTrackEnd::End})
			{
				const auto Place = View.EndAt(End).Position;
				EndGrid.Add(CellOf(Place.X, Place.Y), {{View.Id, End}, Place});
			}
		}
	}
	// Turnouts and paths share their IDs with the tracks, so they come when all tracks are known.
	TMap<FName, const URailwayTrackGeometryDefinition*> Owners;
	for (const auto& Asset : Now)
	{
		if (!Asset.IsValid()) continue;
		for (const auto& Stored : Asset->Turnouts)
		{
			const auto Claim = [&](FName Id)
			{
				const auto* Track = ById.Find(Id);
				const auto* Other = Track ? Views[*Track].Asset.Get() : Owners.FindRef(Id);
				if (!Other) Owners.Add(Id, Asset.Get());
				else Twice = Other == Asset.Get() ? FText::Format(LOCTEXT("TurnoutsTwiceInside", "The asset {0} contains the ID {1} twice, so its data are damaged. Nothing can be changed. Use an earlier version of the file."), FText::FromString(Asset->GetName()), FText::FromName(Id))
					: FText::Format(LOCTEXT("TurnoutsTwice", "The assets {0} and {1} contain the same turnout or path, for example after copying one. Nothing can be changed until the copy is deleted."), FText::FromString(Other->GetName()), FText::FromString(Asset->GetName()));
				return !Other;
			};
			bool bFirst = Claim(Stored.TurnoutId);
			for (const auto& Path : Stored.Paths)
				bFirst &= Claim(Path.Data.SegmentId);
			const int32* Before = OldTurnoutIds.Find(Stored.TurnoutId);
			auto& View = TurnoutViews.AddDefaulted_GetRef();
			if (Before && OldTurnouts[*Before].Id == Stored.TurnoutId && FRailwayStoredTurnout::StaticStruct()->CompareScriptStruct(&OldTurnouts[*Before].Data, &Stored, 0))
				View = MoveTemp(OldTurnouts[*Before]);
			else
			{
				View.Data = Stored;
				Unreal::CheckStoredTurnout(Stored, View.Problems);
				for (const auto& Path : Stored.Paths)
					for (const FName Port : {Path.FromPort, Path.ToPort})
						if (!View.Ports.ContainsByPredicate([Port](const auto& P) { return P.Key == Port; }))
							if (auto States = Unreal::PortStates(Stored, Port); !States.IsEmpty()) View.Ports.Emplace(Port, MoveTemp(States));
			}
			View.Asset = Asset;
			View.Id = Stored.TurnoutId;
			if (!bFirst || TurnoutById.Contains(View.Id)) continue;
			TurnoutById.Add(View.Id, TurnoutViews.Num() - 1);
			for (const auto& [Port, States] : View.Ports)
			{
				const auto Place = States[0].Leaving.Position;
				EndGrid.Add(CellOf(Place.X, Place.Y), {FRailwayTurnoutPort{View.Id, Port}, Place});
			}
		}
	}
	const auto All = Loaded();
	Joints = Unreal::FRailwayJointIndex(All);
	TSet<FRailwayJointEnd> Used;
	FJointCheck::ForEachUse(All, [&](const FGuid&, const FRailwayJointEnd& End, bool bClear)
	{
		bool bUsed = false;
		Used.Add(End, &bUsed);
		if (bUsed) Unclear.Add(End, LOCTEXT("EndTwice", "'{0}' has more than one connection, so its data are damaged. Disconnect it first."));
		else if (!bClear) Unclear.Add(End, LOCTEXT("EndHalf", "'{0}' has a connection without exactly one partner, so its data are damaged. Disconnect it first."));
	});
	TSet<FGuid> Ids;
	FJointCheck::ForEachId(All, [&](const FGuid& Id)
	{
		bool bUsed = false;
		Ids.Add(Id, &bUsed);
		if (bUsed) ++DoubleIds.FindOrAdd(Id);
	});
	OnTracksChanged.Broadcast();
}

TArray<const URailwayTrackGeometryDefinition*> URailwayTrackEditing::Loaded()
{
	TArray<const URailwayTrackGeometryDefinition*> Result;
	for (const auto& Asset : Assets())
		if (Asset.IsValid()) Result.Add(Asset.Get());
	return Result;
}

const TArray<FRailwayTrackView>& URailwayTrackEditing::Tracks()
{
	Update();
	return Views;
}

const FRailwayTrackView* URailwayTrackEditing::Find(FName Track)
{
	Update();
	const int32* Index = ById.Find(Track);
	return Index ? &Views[*Index] : nullptr;
}

const TArray<FRailwayTurnoutView>& URailwayTrackEditing::Turnouts()
{
	Update();
	return TurnoutViews;
}

const FRailwayTurnoutView* URailwayTrackEditing::FindTurnout(FName Turnout)
{
	Update();
	const int32* Index = TurnoutById.Find(Turnout);
	return Index ? &TurnoutViews[*Index] : nullptr;
}

const FRailwayJoint* URailwayTrackEditing::JointAt(const FRailwayJointEnd& End)
{
	Update();
	return Joints.Find(End);
}

FText URailwayTrackEditing::WhyNotClear(const FRailwayJointEnd& End)
{
	Update();
	const auto* Why = Unclear.Find(End);
	if (!Why) return {};
	const auto Here = LookAt(End);
	return FText::Format(*Why, Here ? Here->Name : FText::FromString(End.ToString()));
}

FText URailwayTrackEditing::WhyAmbiguous(const TArray<FRailwaySelectionItem>& Items)
{
	Update();
	for (const auto& Item : Items)
		if (FGuid Id; (Item.Kind == RailwaySelection::Segment || Item.Kind == RailwaySelection::Section) && FGuid::Parse(Item.Id, Id) && DoubleIds.Contains(Id))
			return LOCTEXT("SelectedTwice", "The ID of the selected segment or section exists more than once in this route, so it is not clear which one is meant. Nothing was changed. Use an earlier version of the file, or delete one of the tracks as a whole and lay it again.");
	return {};
}

TOptional<FRailwayEndView> URailwayTrackEditing::LookAt(const FRailwayJointEnd& End)
{
	FRailwayEndView Result;
	Result.End = End;
	if (!End.IsPort())
	{
		const auto* View = Find(End.Track);
		if (!View || !View->Track) return {};
		const auto* Stored = View->Stored();
		Result.Asset = View->Asset;
		Result.Name = Stored ? Stored->DisplayName : FText::FromName(End.Track);
		Result.States.Add({View->Id, View->Leaving(End.End), View->Data.GaugeMeters, View->Data.CantReferenceWidthMeters, View->Data.CantPivot, View->Data.GaugeMeasurementDepthMeters});
		return Result;
	}
	const auto* View = FindTurnout(End.Port.Turnout);
	const auto* Port = View ? View->Ports.FindByPredicate([&End](const auto& P) { return P.Key == End.Port.Port; }) : nullptr;
	if (!Port) return {};
	Result.Asset = View->Asset;
	Result.Name = FText::Format(LOCTEXT("PortName", "{0}, port {1}"), View->Name(), FText::FromName(End.Port.Port));
	Result.States = Port->Value;
	return Result;
}

const FRailwayTrackView* URailwayTrackEditing::FindOwner(const FRailwaySelectionItem& Item, int32& First, int32& Last)
{
	First = Last = INDEX_NONE;
	if (Item.Kind == RailwaySelection::Track)
	{
		const auto* View = Find(FName(Item.Id));
		if (View) { First = 0; Last = View->Data.HorizontalElements.Num() - 1; }
		return View;
	}
	FGuid Id;
	if (!FGuid::Parse(Item.Id, Id)) return nullptr;
	Update();
	if (Item.Kind == RailwaySelection::Segment)
	{
		const auto* Place = Elements.Find(Id);
		if (!Place) return nullptr;
		First = Last = Place->Y;
		return &Views[Place->X];
	}
	for (const auto& View : Tracks())
	{
		const auto* Stored = View.Stored();
		if (!Stored) continue;
		if (Item.Kind == RailwaySelection::Section)
			if (const auto* Section = Stored->Sections.FindByPredicate([&Id](const auto& S) { return S.SectionId == Id; }))
			{
				First = Stored->FindElement(Section->FirstElement);
				Last = Stored->FindElement(Section->LastElement);
			}
		if (First != INDEX_NONE && Last != INDEX_NONE) return &View;
	}
	return nullptr;
}

TOptional<FTransform> URailwayTrackEditing::RouteToWorld() const
{
	const auto* Editor = URailwayEditorSubsystem::Get();
	const auto* Anchor = Editor && Editor->Context() ? Editor->Context()->Anchor() : nullptr;
	return Anchor ? Anchor->GetActorTransform() : TOptional<FTransform>();
}

TOptional<double> URailwayTrackEditing::ToAbsolute(const FVector& Local) const
{
	const auto Transform = RouteToWorld();
	const auto* Open = Route();
	if (!Transform || !Open) return {};
	const auto* Geo = UWorld::GetSubsystem<URailwayGeoSubsystem>(GEditor->GetEditorWorldContext().World());
	if (const auto Place = Geo ? Geo->WorldToGeographic(Open->DefinitionId, Transform->TransformPosition(Local * 100)) : TOptional<FRailwayWorldGeography>())
		return Place->Geographic.HeightM;
	const auto* Definition = Open->Geo.Get(); // a local route: plane, heights count from the origin
	return Local.Z + (Definition ? Definition->ElevationMeters : 0);
}

TOptional<double> URailwayTrackEditing::ToLocalHeight(const FVector2D& Plan, double Absolute) const
{
	double Z = 0;
	for (int32 I = 0; I < 4; ++I)
	{
		const auto Here = ToAbsolute(FVector(Plan, Z));
		if (!Here) return {};
		Z += Absolute - *Here;
	}
	return Z;
}

ERailwayGround URailwayTrackEditing::Ground(const FVector2D& Plan, double& Height) const
{
	const auto Transform = RouteToWorld();
	UWorld* World = GEditor->GetEditorWorldContext().World();
	if (!Transform || !World) return ERailwayGround::None;
	TArray<FHitResult> Hits;
	constexpr double Far = 2e6; // cm, more than any height difference on earth
	World->LineTraceMultiByObjectType(Hits, Transform->TransformPosition(FVector(Plan * 100, Far)), Transform->TransformPosition(FVector(Plan * 100, -Far)),
		FCollisionObjectQueryParams(FCollisionObjectQueryParams::AllObjects));
	for (const auto& Hit : Hits)
		if (Cast<ALandscapeProxy>(Hit.GetActor()))
		{
			Height = Transform->InverseTransformPosition(Hit.ImpactPoint).Z / 100;
			return ERailwayGround::Ok;
		}
	if (const auto* Open = Route())
		for (const ALandscape* Block : FRailwayLandscapeGenerator::FindBlocks(World, Open->DefinitionId))
			if (FRailwayLandscapeGenerator::BlockRouteBox(*Block).IsInsideOrOn(Plan)) return ERailwayGround::NotLoaded;
	return ERailwayGround::None;
}

TOptional<FVector> URailwayTrackEditing::GroundUnder(const FRay& Ray) const
{
	const auto Transform = RouteToWorld();
	UWorld* World = GEditor->GetEditorWorldContext().World();
	if (!Transform || !World) return {};
	TArray<FHitResult> Hits;
	World->LineTraceMultiByObjectType(Hits, Ray.Origin, Ray.PointAt(1e7), FCollisionObjectQueryParams(FCollisionObjectQueryParams::AllObjects));
	for (const auto& Hit : Hits)
		if (Cast<ALandscapeProxy>(Hit.GetActor())) return Transform->InverseTransformPosition(Hit.ImpactPoint) / 100;
	return {};
}

TOptional<FRailwayJointEnd> URailwayTrackEditing::NearestEnd(const FVector2D& Plan, double Distance, int32* Close, const FVector2D* Except)
{
	Update();
	TOptional<FRailwayJointEnd> Best;
	// Tracks before ports, then by ID.
	const auto IsBefore = [](const FRailwayJointEnd& A, const FRailwayJointEnd& B)
	{
		if (A.IsPort() != B.IsPort()) return B.IsPort();
		if (!A.IsPort()) return A.Track.LexicalLess(B.Track);
		return A.Port.Turnout == B.Port.Turnout ? A.Port.Port.LexicalLess(B.Port.Port) : A.Port.Turnout.LexicalLess(B.Port.Turnout);
	};
	double Least = Distance;
	if (Close) *Close = 0;
	const FIntPoint From = CellOf(Plan.X - Distance, Plan.Y - Distance), To = CellOf(Plan.X + Distance, Plan.Y + Distance);
	for (int32 X = From.X; X <= To.X; ++X)
		for (int32 Y = From.Y; Y <= To.Y; ++Y)
			for (auto It = EndGrid.CreateConstKeyIterator(FIntPoint(X, Y)); It; ++It)
			{
				const auto& [End, Place] = It.Value();
				if (Except && FVector2D::Distance(*Except, FVector2D(Place.X, Place.Y)) < SamePlace) continue;
				const double D = FVector2D::Distance(Plan, FVector2D(Place.X, Place.Y));
				if (D > Distance) continue;
				if (Close) ++*Close;
				// Ends in the same place: a free one wins over a connected one, then the ID decides, so that the choice is stable.
				const bool bSame = Best && FMath::Abs(D - Least) < SamePlace;
				if (bSame)
				{
					const bool bFree = !JointAt(End), bBestFree = !JointAt(*Best);
					if (bFree == bBestFree ? !IsBefore(End, *Best) : !bFree) continue;
				}
				else if (Best && D > Least) continue;
				Least = D;
				Best = End;
			}
	return Best;
}

TOptional<FRailwayTrackHit> URailwayTrackEditing::Pick(const FRay& World, double Slope)
{
	Update();
	const auto Transform = RouteToWorld();
	if (!Transform) return {};
	const FVector Origin = Transform->InverseTransformPosition(World.Origin) / 100;
	const FVector Direction = Transform->InverseTransformVectorNoScale(World.Direction).GetSafeNormal();
	const FVector Far = Origin + Direction * 1e5;
	// The tolerance grows with the distance; the farthest corner gives a safe size for a box.
	const auto Misses = [&](const FBox& Box)
	{
		const double Reach = FMath::Sqrt(FMath::Max(FVector::DistSquared(Origin, Box.GetCenter()), 0.)) + Box.GetExtent().Size();
		const FBox Wide = Box.ExpandBy(Reach * Slope);
		return !Wide.IsInsideOrOn(Origin) && !FMath::LineBoxIntersection(Wide, Origin, Far, Far - Origin);
	};
	TOptional<FRailwayTrackHit> Best;
	double Least = 1; // distance in units of the tolerance
	for (const auto& View : Views)
	{
		if (!View.Track || Misses(View.Bounds)) continue;
		for (int32 B = 0; B < View.Boxes.Num(); ++B)
		{
			if (Misses(View.Boxes[B])) continue;
			const int32 First = B * FRailwayTrackView::BoxSize, Last = FMath::Min(First + FRailwayTrackView::BoxSize, View.Points.Num() - 1);
			for (int32 I = First; I < Last; ++I)
			{
				FVector OnRay, OnTrack;
				FMath::SegmentDistToSegmentSafe(Origin, Far, View.Points[I], View.Points[I + 1], OnRay, OnTrack);
				const double Distance = FVector::Distance(OnRay, OnTrack) / FMath::Max(FVector::Distance(Origin, OnRay) * Slope, 1e-6);
				if (Distance >= Least) continue;
				Least = Distance;
				const double Part = FVector::Distance(View.Points[I], OnTrack) / FMath::Max(FVector::Distance(View.Points[I], View.Points[I + 1]), 1e-9);
				FRailwayTrackHit& Hit = Best.Emplace();
				Hit.Track = View.Id;
				Hit.Distance = FVector::Distance(OnRay, OnTrack);
				Hit.Station = FMath::Lerp(View.Stations[I], View.Stations[I + 1], FMath::Clamp(Part, 0., 1.));
			}
		}
	}
	if (Best) Best->Element = Find(Best->Track)->ElementAt(Best->Station);
	return Best;
}

const FRailwayTrackConnection* URailwayTrackEditing::ConnectionAt(const FRailwayTrackEnd& End)
{
	for (const auto& Asset : Assets())
		if (Asset.IsValid())
			if (const auto* Found = Asset->Connections.FindByPredicate([&End](const auto& C) { return C.Has(End.Track, End.End); })) return Found;
	return nullptr;
}

FText URailwayTrackEditing::WhyNotFitting(const FEnd& A, const FEnd& B, double GaugeA, double GaugeB)
{
	const FFit Fit = Compare(A, B);
	if (Fit.Distance > K_PositionGap) return FText::Format(LOCTEXT("ConnectGap2", "The ends are {0} m apart. Lay track up to the other end, with Track Endpoint switched on in Track Snapping."), Metres(Fit.Distance, 3));
	if (FMath::Abs(GaugeA - GaugeB) > 1e-6)
		return FText::Format(LOCTEXT("ConnectGauge2", "The gauges differ: {0} mm and {1} mm. Only tracks of one gauge can be connected."), Metres(GaugeA * 1000, 0), Metres(GaugeB * 1000, 0));
	if (Fit.Height > K_PositionGap) return FText::Format(LOCTEXT("ConnectHeight2", "The heights differ by {0} m. Give both ends the same height in Height Profile."), Metres(Fit.Height, 3));
	if (!Fit.IsContinuous())
	{
		if (Fit.Heading > K_HeadingKink * 10) return FText::Format(LOCTEXT("ConnectKink2", "The directions differ by {0} degrees. Change the last segment of one track until both directions are equal."), Metres(FMath::RadiansToDegrees(Fit.Heading), 3));
		if (Fit.Grade > 1e-8) return FText::Format(LOCTEXT("ConnectGrade2", "The gradients differ by {0} per mille. Give both ends the same gradient in Height Profile."), Metres(Fit.Grade * 1000, 3));
		return FText::Format(LOCTEXT("ConnectCant2", "The cant differs by {0} mm. Give both ends the same cant in Height Profile."), Metres(Fit.Cant * 1000, 1));
	}
	return {};
}

FText URailwayTrackEditing::WhyNotMeeting(const FRailwayEndView& A, const FRailwayEndView& B, bool* OutStep)
{
	bool bStep = true;
	for (const auto& X : A.States)
		for (const auto& Y : B.States)
		{
			if (const FText Why = WhyNotFitting(X.Leaving, Y.Leaving, X.GaugeMeters, Y.GaugeMeters); !Why.IsEmpty()) return Why;
			// The branch of a turnout in a gradient has a small cant. Equal numbers mean other heights if they refer to something else.
			if ((A.End.IsPort() || B.End.IsPort()) && (X.Leaving.Cant != 0 || Y.Leaving.Cant != 0) && (X.CantPivot != Y.CantPivot || FMath::Abs(X.CantReferenceWidthMeters - Y.CantReferenceWidthMeters) > 1e-6))
				return LOCTEXT("JointCantReference", "The cant does not refer to the same width and pivot, so the rails have different heights.");
			// The step of a branch that begins with its arc comes from the definition. Only a joint without any smooth way is worth a warning.
			bStep &= Compare(X.Leaving, Y.Leaving).HasCurvatureStep();
		}
	if (OutStep) *OutStep = bStep;
	return {};
}

FText URailwayTrackEditing::WhyNotConnected(const FRailwayJointEnd& A, const FRailwayJointEnd& B, FText* Warning)
{
	const auto X = LookAt(A), Y = LookAt(B);
	if (!X || !Y) return LOCTEXT("ConnectInvalid2", "One of the tracks is not valid. Read the reason in Route Validation.");
	if (A == B) return LOCTEXT("ConnectSame2", "This is the same end. Select two tracks whose ends meet.");
	for (const auto* End : {&*X, &*Y})
	{
		if (const FText Why = WhyNotClear(End->End); !Why.IsEmpty()) return Why;
		if (const auto* Joint = JointAt(End->End))
		{
			const auto Partner = LookAt(Joint->Partner);
			return FText::Format(LOCTEXT("ConnectUsed2", "'{0}' is already connected with '{1}'. Disconnect it first, or choose an open end."), End->Name, Partner ? Partner->Name : FText::FromString(Joint->Partner.ToString()));
		}
		if (const auto* Turnout = End->End.IsPort() ? FindTurnout(End->End.Port.Turnout) : nullptr; Turnout && !Turnout->Problems.IsEmpty())
			return FText::Format(LOCTEXT("ConnectDamaged", "The saved paths of '{0}' are damaged. Repair or delete the turnout before anything is connected with it."), Turnout->Name());
	}
	bool bStep = false;
	if (const FText Why = WhyNotMeeting(*X, *Y, &bStep); !Why.IsEmpty()) return Why;
	if (Warning && bStep) *Warning = LOCTEXT("ConnectStep", "The curvature changes suddenly at the connection. A transition curve avoids this.");
	return {};
}

FRailwayJointPairs URailwayTrackEditing::OpenPairs(const TSet<FName>& Only)
{
	Update();
	FRailwayJointPairs Pairs;
	TSet<FRailwayJointEnd> Used;
	const auto Look = [&](const FRailwayJointEnd& A, const FTrackVec2& Place)
	{
		if (Used.Contains(A) || JointAt(A)) return;
		for (int32 X = CellOf(Place.X - SamePlace, 0).X; X <= CellOf(Place.X + SamePlace, 0).X; ++X)
			for (int32 Y = CellOf(0, Place.Y - SamePlace).Y; Y <= CellOf(0, Place.Y + SamePlace).Y; ++Y)
				for (auto It = EndGrid.CreateConstKeyIterator(FIntPoint(X, Y)); It; ++It)
				{
					const auto& [B, Other] = It.Value();
					if (B == A || Used.Contains(A) || Used.Contains(B)) continue;
					if (Length(Other - Place) > SamePlace || !WhyNotConnected(A, B).IsEmpty()) continue;
					Pairs.Emplace(A, B);
					Used.Append({A, B});
				}
	};
	for (const auto& View : Views)
		if (View.Track && (Only.IsEmpty() || Only.Contains(View.Id)))
			for (const auto Side : {ERailwayTrackEnd::Start, ERailwayTrackEnd::End}) Look({View.Id, Side}, View.EndAt(Side).Position);
	if (Only.IsEmpty())
		for (const auto& [Id, Index] : TurnoutById)
			for (const auto& [Port, States] : TurnoutViews[Index].Ports) Look(FRailwayTurnoutPort{Id, Port}, States[0].Leaving.Position);
	return Pairs;
}

FText URailwayTrackEditing::CheckVisual(const TSoftObjectPtr<URailwayTrackVisualDefinition>& Visual, double Gauge, double Depth, double Width, double& OutWidth, FText& OutWarning)
{
	OutWarning = {};
	OutWidth = Width > 0 ? Width : DefaultRailCentres(Gauge);
	if (Visual.IsNull()) return {};
	const auto* Definition = Visual.LoadSynchronous();
	const FText Name = FText::FromString(Visual.GetAssetName());
	if (!Definition) return FText::Format(LOCTEXT("VisualMissing", "The construction {0} could not be loaded. Choose another one."), Name);
	if (!Definition->AcceptsGauge(Gauge))
	{
		// Whole millimetres, unless that would hide the difference.
		const int32 Digits = FMath::Abs(Gauge - Definition->NominalGaugeMeters) < 1e-3 ? 2 : 0;
		return FText::Format(LOCTEXT("VisualGauge", "The construction {0} is made for a gauge of {1} mm, but the track has {2} mm. Choose another one."), Name, Metres(Definition->NominalGaugeMeters * 1000, Digits), Metres(Gauge * 1000, Digits));
	}
	Railway::Rendering::FRenderReport Report;
	double Centres = 0;
	// The rails follow the gauge. A cant refers to Width and keeps its angle, also if the rails of this construction are a few centimetres nearer.
	if (!FitsTrackVisual(Definition, {Gauge, Depth, 0}, Centres, Report))
	{
		FString Why;
		for (const auto& Issue : Report.Issues)
			if (Issue.Severity == Railway::Rendering::ERenderIssueSeverity::Error) { Why = UTF8_TO_TCHAR(Issue.Field.c_str()); break; }
		UE_LOG(LogRailwayEditor, Log, TEXT("Construction %s does not fit a gauge of %g mm: %s"), *Visual.ToString(), Gauge * 1000, *Why);
		return FText::Format(LOCTEXT("VisualUnfit", "The construction {0} cannot be used at a gauge of {1} mm: {2} is missing, has invalid values or does not fit the gauge. Correct the construction or choose another one."), Name, Metres(Gauge * 1000, 0), PartOf(Why));
	}
	if (Width <= 0) OutWidth = Centres;
	double Sleeper = 0;
	if (const auto* Tie = Definition->Sleeper.LoadSynchronous())
	{
		Sleeper = Tie->NominalLengthMeters;
		if (const auto* Mesh = Sleeper > 0 || Tie->Meshes.IsEmpty() ? nullptr : Tie->Meshes[0].LoadSynchronous())
			Sleeper = Mesh->GetBoundingBox().TransformBy(FTransform(Tie->AssetToTrackRotation)).GetSize().Y / 100;
	}
	if (Sleeper > 0)
	{
		if (Sleeper <= Centres)
			return FText::Format(LOCTEXT("SleeperShort", "The sleepers of {0} are {1} m long and do not reach both rails at a gauge of {2} mm. Choose another construction."), Name, Metres(Sleeper), Metres(Gauge * 1000, 0));
		// Without a stated gauge a very long sleeper is the only hint.
		if (Definition->NominalGaugeMeters == 0 && Sleeper > 2.3 * Gauge)
			OutWarning = FText::Format(LOCTEXT("SleeperLong", "The sleepers of {0} are {1} m long, which is unusual for a gauge of {2} mm. The construction may be made for another gauge."), Name, Metres(Sleeper), Metres(Gauge * 1000, 0));
	}
	return {};
}

FText URailwayTrackEditing::CheckVisualAgain(const TSoftObjectPtr<URailwayTrackVisualDefinition>& Visual, double Gauge, double Depth, double Width, double& OutWidth, FText& OutWarning)
{
	const FSoftObjectPath Path = Visual.ToSoftObjectPath();
	// A missing one stays missing until the next refresh, unless something else has loaded it.
	const auto IsMissing = [&Visual] { return !Visual.IsNull() && !Visual.Get(); };
	const auto* Found = CheckedVisuals.FindByPredicate([&](const auto& C) { return C.Visual == Path && C.Gauge == Gauge && C.Depth == Depth && C.Width == Width && C.bMissing == IsMissing(); });
	if (!Found)
	{
		FChecked New{Path, Gauge, Depth, Width, 0, {}, {}, false};
		New.Why = CheckVisual(Visual, Gauge, Depth, Width, New.OutWidth, New.Warning);
		New.bMissing = IsMissing();
		if (CheckedVisuals.Num() > 200) CheckedVisuals.Reset();
		Found = &CheckedVisuals.Add_GetRef(MoveTemp(New));
	}
	OutWidth = Found->OutWidth;
	OutWarning = Found->Warning;
	return Found->Why;
}

bool URailwayTrackEditing::CanShow(FText& WhyNot)
{
	if (!URailwayEditorSubsystem::Get()->CanEdit(WhyNot)) return false;
	if (IAssetRegistry::GetChecked().IsLoadingAssets())
	{
		WhyNot = LOCTEXT("TracksScanning", "The editor is still searching for assets. Wait until it has finished.");
		return false;
	}
	Update();
	if (History && History->IsWaiting())
	{
		WhyNot = LOCTEXT("TracksSettling", "An undo step that does not fit the turnouts of the route is being taken back.");
		return false;
	}
	if (WhyNot = Blocked; !WhyNot.IsEmpty()) return false;
	WhyNot = Twice;
	return WhyNot.IsEmpty();
}

bool URailwayTrackEditing::CanEdit(FText& WhyNot)
{
	if (!CanShow(WhyNot)) return false;
	if (Protected.IsEmpty()) return true;
	WhyNot = FText::Format(LOCTEXT("TracksReadOnly", "The file of the tracks is write-protected: {0}. Check it out or remove the protection."), FText::FromString(Protected));
	return false;
}

/** The engine can only cancel a step as a whole. A change that fails inside of the step of somebody else would discard that step too. */
bool URailwayTrackEditing::CanBegin(FText& WhyNot) const
{
	if (!GEditor->IsTransactionActive()) return true;
	WhyNot = LOCTEXT("TracksNested", "Tracks and turnouts cannot be changed inside of another step of the undo history. Finish that step first.");
	return false;
}

/** CanEdit runs in every frame and uses what was known at the last refresh; a change searches all files again. */
bool URailwayTrackEditing::CanChange(FText& WhyNot)
{
	Notes.Reset();
	if (!CanBegin(WhyNot)) return false;
	SettleHistory();
	Reread();
	return CanEdit(WhyNot);
}

/** The asset that receives new tracks. Creating it is not part of the undo step: after undo an empty asset stays, and nothing is saved. A refused change leaves none. */
URailwayTrackGeometryDefinition* URailwayTrackEditing::TargetAsset(FText& Error, bool& bNew)
{
	bNew = false;
	for (const auto& Asset : Assets())
		if (Asset.IsValid()) return Asset.Get();
	const auto* Open = Route();
	if (!Open) return nullptr;
	const FString Id = Open->DefinitionId.IsNone() ? Open->GetName() : Open->DefinitionId.ToString();
	UPackage* Package = GetTransientPackage();
	FString Name = Id + TEXT("_Tracks"), PackageName;
	EObjectFlags Flags = RF_Transactional | RF_Public;
	if (Open->GetPackage() != GetTransientPackage())
	{
		FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools").Get().CreateUniqueAssetName(FPackageName::GetLongPackagePath(Open->GetPackage()->GetName()) / ObjectTools::SanitizeObjectName(Name), {}, PackageName, Name);
		Package = CreatePackage(*PackageName);
		Flags |= RF_Standalone;
	}
	else Name = MakeUniqueObjectName(Package, URailwayTrackGeometryDefinition::StaticClass(), FName(Name)).ToString();
	auto* Asset = NewObject<URailwayTrackGeometryDefinition>(Package, FName(Name), Flags);
	if (!Asset)
	{
		Error = LOCTEXT("NoTrackAsset2", "The asset for the tracks could not be created. Check that the folder of the route can be written.");
		return nullptr;
	}
	Asset->DefinitionId = FName(Id + TEXT("_Tracks"));
	Asset->DisplayName = FText::Format(LOCTEXT("TracksOf", "Tracks of {0}"), Open->DisplayName.IsEmpty() ? FText::FromString(Id) : Open->DisplayName);
	Asset->Route = const_cast<URailwayRouteDefinition*>(Open);
	if (Package != GetTransientPackage()) Package->MarkPackageDirty(); // the editor is told about it when the change has succeeded
	bNew = true;
	Reread(false);
	return Asset;
}

namespace
{
bool IsPlaced(const ARailwayTrackActor& Actor, const ARailwayRouteAnchor& Anchor)
{
	return Actor.GetAttachParentActor() == &Anchor && Actor.GetRootComponent()->GetRelativeTransform().Equals(FTransform::Identity, 1e-3);
}
}

bool URailwayTrackEditing::ActorsAreComplete()
{
	const auto* Context = URailwayEditorSubsystem::Get()->Context();
	const auto* Anchor = Context ? Context->Anchor() : nullptr;
	if (!Anchor) return true;
	TSet<FName> Shown;
	for (TActorIterator<ARailwayTrackActor> It(Anchor->GetWorld()); It; ++It)
	{
		if (!Assets().ContainsByPredicate([&It](const auto& A) { return It->Geometry.Get() == A.Get(); })) continue;
		bool bTwice = false;
		Shown.Add(It->TrackId, &bTwice);
		if (bTwice || !Find(It->TrackId) || !IsPlaced(**It, *Anchor)) return false;
	}
	for (const auto& View : Tracks())
		if (!Shown.Contains(View.Id)) return false;
	return true;
}

bool URailwayTrackEditing::PlaceActors(FText& Error, bool* OutStarted)
{
	const auto* Context = URailwayEditorSubsystem::Get()->Context();
	auto* Anchor = Context ? Context->Anchor() : nullptr;
	if (!Anchor)
	{
		Error = LOCTEXT("NoAnchor", "This level does not contain the open route. Open its level or place a Railway Route Anchor.");
		return false;
	}
	UWorld* World = Anchor->GetWorld();
	TMap<FName, ARailwayTrackActor*> Shown;
	TArray<ARailwayTrackActor*> Unused;
	for (TActorIterator<ARailwayTrackActor> It(World); It; ++It)
	{
		// Actors of other routes are not ours. A reference that cannot be resolved is left for the validation.
		const auto* Asset = It->Geometry.Get();
		if (!Asset || !Assets().ContainsByPredicate([Asset](const auto& A) { return A.Get() == Asset; })) continue;
		if (const auto* View = Find(It->TrackId); View && View->Asset.Get() == Asset && !Shown.Contains(It->TrackId)) Shown.Add(It->TrackId, *It);
		else Unused.Add(*It);
	}
	// A file that cannot be saved would leave the level and the tracks different on disk. So nothing is changed at all.
	const auto IsProtected = [&Error](const UPackage* Package)
	{
		FString File;
		if (!FPackageName::DoesPackageExist(Package->GetName(), &File) || !IFileManager::Get().IsReadOnly(*File)) return false;
		Error = FText::Format(LOCTEXT("LevelReadOnly", "A file of the level is write-protected: {0}. Check it out or remove the protection."), FText::FromString(Package->GetName()));
		return true;
	};
	for (const auto* Actor : Unused)
		if (IsProtected(Actor->GetPackage())) return false;
	if (!Anchor->GetLevel()->IsUsingExternalActors() && Tracks().ContainsByPredicate([&Shown](const auto& View) { return !Shown.Contains(View.Id); }) && IsProtected(Anchor->GetLevel()->GetPackage())) return false;
	for (const auto& [Id, Actor] : Shown)
		if (!IsPlaced(*Actor, *Anchor) && IsProtected(Actor->GetPackage())) return false;
	if (OutStarted) *OutStarted = true;
	const FRailwayPlainActorScope Plain;
	for (const auto& View : Tracks())
	{
		auto*& Actor = Shown.FindOrAdd(View.Id);
		if (!Actor)
		{
			FActorSpawnParameters Args;
			Args.ObjectFlags |= RF_Transactional;
			Args.OverrideLevel = Anchor->GetLevel();
			Actor = World->SpawnActor<ARailwayTrackActor>(Anchor->GetActorLocation(), Anchor->GetActorRotation(), Args);
			if (!Actor)
			{
				Error = LOCTEXT("NoTrackActor2", "The track could not be added to the level. Check that the level is open and can be written.");
				return false;
			}
			Actor->Geometry = View.Asset.Get();
			Actor->TrackId = View.Id;
			Actor->SetActorLabel(View.Stored()->DisplayName.ToString());
		}
		if (!IsPlaced(*Actor, *Anchor))
		{
			Actor->Modify();
			Actor->GetRootComponent()->Modify();
			if (!Actor->AttachToActor(Anchor, FAttachmentTransformRules::SnapToTargetIncludingScale))
			{
				Error = FText::Format(LOCTEXT("NoAttachment", "'{0}' could not be attached to the Railway Route Anchor of the level."), FText::FromString(Actor->GetActorLabel()));
				return false;
			}
		}
	}
	// Last, because a removed actor is the hardest to bring back.
	for (auto* Actor : Unused)
	{
		const FString Label = Actor->GetActorLabel();
		if (World->EditorDestroyActor(Actor, true)) continue;
		Error = FText::Format(LOCTEXT("NoRemoval", "The actor '{0}' has no track any more, but it could not be removed from the level."), FText::FromString(Label));
		return false;
	}
	return true;
}

bool URailwayTrackEditing::RestoreActors(FText& Error)
{
	if (!CanBegin(Error)) return false;
	// Only the level changes, so the asset may be write-protected.
	Reread();
	if (!CanShow(Error)) return false;
	if (!ActorsAreComplete())
	{
		FEdit Edit(*this, LOCTEXT("RestoreActorsUndo2", "Show Missing Tracks"));
		Edit.Place(Error);
	}
	URailwayEditorSubsystem::Get()->RefreshSoon();
	return Error.IsEmpty();
}

FText URailwayTrackEditing::NewName() const
{
	for (int32 N = Views.Num() + 1;; ++N)
	{
		const FText Name = FText::Format(LOCTEXT("TrackName", "Track {0}"), FText::AsNumber(N, &FNumberFormattingOptions::DefaultNoGrouping()));
		if (!Views.ContainsByPredicate([&Name](const auto& V) { const auto* S = V.Stored(); return S && S->DisplayName.EqualTo(Name); })) return Name;
	}
}

bool URailwayTrackEditing::Commit(FRailwayTrackCommit& Commit, FText& Error)
{
	if (!CanChange(Error)) return false;
	for (const auto& Line : Commit.Lines)
		if (!Line.Part.IsValid())
		{
			Error = LOCTEXT("PartInvalid2", "The preview is not valid, so nothing was changed. Read the reason in Track Placement.");
			return false;
		}
	// A branch belongs to the asset of its turnout. In different assets the sleepers are not fitted to each other.
	URailwayTrackGeometryDefinition* Target = nullptr;
	for (const auto& Line : Commit.Lines)
		if (Line.Extend.IsNone() && Line.From)
		{
			const auto From = LookAt(*Line.From);
			if (!From)
			{
				Error = LOCTEXT("FromGone", "The turnout where the track begins does not exist any more. Start again.");
				return false;
			}
			if (!Target) Target = From->Asset.Get();
		}
	bool bNew = false;
	if (!Target) Target = TargetAsset(Error, bNew);
	if (!Target) return false;
	FEdit Edit(*this, Commit.Lines.Num() > 1 ? LOCTEXT("LayParallelUndo", "Lay Parallel Tracks") : LOCTEXT("LayTrackUndo", "Lay Track"));
	if (bNew) Edit.Created = Target;
	TSet<FName> Changed;
	for (auto& Line : Commit.Lines)
	{
		if (!Line.Extend.IsNone())
		{
			const auto* View = Find(Line.Extend);
			FTrackAlignmentDesc Desc;
			TArray<FText> Errors;
			if (!View || !Unreal::ToDesc(View->Data, Desc, Errors))
			{
				Error = LOCTEXT("ExtendGone", "The track to continue does not exist any more. Start again.");
				return false;
			}
			if (JointAt({Line.Extend, ERailwayTrackEnd::End}))
			{
				Error = FText::Format(LOCTEXT("ExtendConnected", "The end of '{0}' is connected with another track. Disconnect it first."), View->Stored()->DisplayName);
				return false;
			}
			if (Error = WhyNotClear({Line.Extend, ERailwayTrackEnd::End}); !Error.IsEmpty()) return false;
			auto* Asset = View->Asset.Get();
			Edit.Touch(Asset);
			Append(Desc, Line.Part, NewElementId);
			auto* Stored = Asset->FindTrack(Line.Extend);
			Unreal::FromDesc(Desc, Stored->Data);
			if (Commit.ParallelGroup.IsValid() && !Stored->ParallelGroup.IsValid())
			{
				Stored->ParallelGroup = Commit.ParallelGroup;
				Stored->ParallelOffsetMeters = Line.Offset;
			}
			Line.Id = Line.Extend;
		}
		else
		{
			Edit.Touch(Target);
			auto& Stored = Target->Tracks.AddDefaulted_GetRef();
			Stored.DisplayName = NewName();
			Unreal::FromDesc(ToDesc(Line.Part, Commit.Gauge, ECantPivot::Centerline, NewElementId), Stored.Data);
			Stored.Data.SegmentId = Line.Id = URailwayTrackGeometryDefinition::NewTrackId();
			Stored.Visual = Commit.Visual;
			Stored.ParallelGroup = Commit.ParallelGroup;
			Stored.ParallelOffsetMeters = Line.Offset;
		}
		Edit.Changed();
		Changed.Add(Line.Id);
		// What was confirmed is what is saved.
		const auto* View = Find(Line.Id);
		if (!View || !View->Track) break; // reported by Finish
		const FEnd Built = View->EndAt(ERailwayTrackEnd::End);
		const FEnd& Wanted = Line.Part.End;
		if (Length(Built.Position - Wanted.Position) > 1e-5 || FMath::Abs(Built.Elevation - Wanted.Elevation) > 1e-5)
		{
			Error = LOCTEXT("PartMoved2", "The track would not end where the preview ends, so nothing was changed. Move the mouse a little and click again.");
			return false;
		}
		// Named by the user, so it is this port or nothing. Another end in the same place would be a connection that nobody has asked for.
		const FRailwayJointEnd Start(Line.Id, ERailwayTrackEnd::Start);
		if (!Commit.bConnect || !Line.Extend.IsNone() || !Line.From) continue;
		if (const FText Why = WhyNotConnected(*Line.From, Start); !Why.IsEmpty())
		{
			const auto From = LookAt(*Line.From);
			Error = FText::Format(LOCTEXT("FromRefused", "The track cannot begin at '{0}', so nothing was changed. {1}"), From ? From->Name : FText::FromString(Line.From->ToString()), Why);
			return false;
		}
		Edit.Join({{*Line.From, Start}});
	}
	if (Commit.bConnect) Edit.Join(OpenPairs(Changed));
	return Edit.Finish(Error);
}

bool URailwayTrackEditing::Connect(const FRailwayJointPairs& Pairs, FText& Error)
{
	if (!CanChange(Error)) return false;
	if (Pairs.IsEmpty())
	{
		Error = LOCTEXT("NothingToConnect", "There are no open ends in the same place that fit each other.");
		return false;
	}
	for (const auto& Pair : Pairs)
	{
		const FText Why = WhyNotConnected(Pair.Key, Pair.Value);
		if (Why.IsEmpty()) continue;
		const auto A = LookAt(Pair.Key), B = LookAt(Pair.Value);
		Error = A && B ? FText::Format(LOCTEXT("ConnectWhich", "'{0}' and '{1}': {2}"), A->Name, B->Name, Why) : Why;
		return false;
	}
	FEdit Edit(*this, LOCTEXT("ConnectUndo", "Connect Track Ends"));
	Edit.Join(Pairs);
	return Edit.Finish(Error);
}

bool URailwayTrackEditing::RemoveJoints(TFunctionRef<bool(const FRailwayJointEnd&)> IsAffected, const FText& Nothing, FText& Error)
{
	if (!CanChange(Error)) return false;
	FEdit Edit(*this, LOCTEXT("DisconnectUndo", "Disconnect Track Ends"));
	if (Edit.MoveEnds([&](FRailwayJointEnd& End) { return !IsAffected(End); })) return Edit.Finish(Error);
	Error = Nothing;
	return false;
}

bool URailwayTrackEditing::Disconnect(const TArray<FName>& TrackIds, FText& Error)
{
	return RemoveJoints([&](const auto& End) { return !End.IsPort() && TrackIds.Contains(End.Track); }, LOCTEXT("NoConnections", "The selected tracks have no connections."), Error);
}

bool URailwayTrackEditing::DisconnectEnds(const TArray<FRailwayJointEnd>& Ends, FText& Error)
{
	return RemoveJoints([&](const auto& End) { return Ends.Contains(End); }, LOCTEXT("NoJoints", "These ends have no connections."), Error);
}

bool URailwayTrackEditing::Delete(const TArray<FRailwaySelectionItem>& Items, FText& Error)
{
	if (!CanChange(Error)) return false;
	if (Error = WhyAmbiguous(Items); !Error.IsEmpty()) return false;
	TMap<FName, TBitArray<>> Gone;
	for (const auto& Item : Items)
	{
		int32 First, Last;
		const auto* View = FindOwner(Item, First, Last);
		if (!View) continue;
		auto& Bits = Gone.FindOrAdd(View->Id, TBitArray<>(false, View->Data.HorizontalElements.Num()));
		for (int32 I = First; I <= Last; ++I) Bits[I] = true;
	}
	if (Gone.IsEmpty())
	{
		Error = LOCTEXT("NothingToDelete", "Select tracks, sections or segments first.");
		return false;
	}
	FEdit Edit(*this, LOCTEXT("DeleteTrackUndo", "Delete Track"));
	TArray<FRailwayStationChange> Moved;
	for (const auto& Entry : Gone)
	{
		const auto* View = Find(Entry.Key);
		auto* Asset = View->Asset.Get();
		Edit.Touch(Asset); // MoveEnds adds the files with connections. Any other file must not be part of the step: undo would reset it.
		const FRailwayStoredTrack Old = *Asset->FindTrack(Entry.Key);
		TArray<TPair<int32, int32>> Keep;
		for (int32 I = 0; I < Entry.Value.Num(); ++I)
			if (!Entry.Value[I])
			{
				if (Keep.IsEmpty() || Keep.Last().Value != I - 1) Keep.Emplace(I, I);
				else Keep.Last().Value = I;
			}
		TArray<FRailwayStoredTrack> Pieces;
		FTrackAlignmentDesc Desc;
		TArray<FText> Errors;
		if (!Keep.IsEmpty() && (!View->Track || !Unreal::ToDesc(Old.Data, Desc, Errors)))
		{
			Error = LOCTEXT("CutInvalid2", "The track is not valid, so only the whole track can be deleted. Select the whole track to delete it.");
			return false;
		}
		TSet<FGuid> SectionsUsed;
		for (const auto& Range : Keep)
		{
			auto& Piece = Pieces.Add_GetRef(Old);
			Unreal::FromDesc(Railway::Edit::Extract(Desc, *View->Track, Range.Key, Range.Value), Piece.Data);
			if (Pieces.Num() > 1)
			{
				Piece.Data.SegmentId = URailwayTrackGeometryDefinition::NewTrackId();
				Piece.DisplayName = FText::Format(LOCTEXT("PieceName", "{0} ({1})"), Old.DisplayName, Pieces.Num());
			}
			const FVector2D Kept = View->Range(Range.Key, Range.Value);
			Moved.Add({Entry.Key, Piece.Data.SegmentId, {{Kept.X, Kept.Y, 0, Kept.Y - Kept.X}}});
			RailwayTrackVisuals::Carry({{Old, View->Track->GetHorizontalLength(), std::span(Moved.Last().Pieces.GetData(), size_t(Moved.Last().Pieces.Num()))}}, Piece, Kept.Y - Kept.X, Edit.Notes);
			Piece.Sections.Reset();
			for (auto Section : Old.Sections)
			{
				const int32 First = FMath::Max(Old.FindElement(Section.FirstElement), Range.Key), Last = FMath::Min(Old.FindElement(Section.LastElement), Range.Value);
				if (First > Last) continue;
				Section.FirstElement = Old.Data.HorizontalElements[First].ElementId;
				Section.LastElement = Old.Data.HorizontalElements[Last].ElementId;
				// A section that is cut keeps its ID in the first piece that has a part of it.
				bool bUsed = false;
				SectionsUsed.Add(Section.SectionId, &bUsed);
				if (bUsed) Section.SectionId = FGuid::NewGuid();
				Piece.Sections.Add(Section);
			}
		}
		const FName StartNow = !Keep.IsEmpty() && Keep[0].Key == 0 ? Pieces[0].Data.SegmentId : NAME_None;
		const FName EndNow = !Keep.IsEmpty() && Keep.Last().Value == Entry.Value.Num() - 1 ? Pieces.Last().Data.SegmentId : NAME_None;
		Edit.MoveEnds([&](FRailwayJointEnd& End)
		{
			if (End.IsPort() || End.Track != Entry.Key) return true;
			End.Track = End.End == ERailwayTrackEnd::Start ? StartNow : EndNow;
			return !End.Track.IsNone();
		});
		const int32 Index = Asset->Tracks.IndexOfByPredicate([&](const auto& T) { return T.Data.SegmentId == Entry.Key; });
		Asset->Tracks.RemoveAt(Index);
		Asset->Tracks.Insert(Pieces, Index);
		if (Keep.IsEmpty()) Moved.Add({Entry.Key});
	}
	if (!Edit.Finish(Error)) return false;
	OnStationsChanged.Broadcast(Moved);
	return true;
}

bool URailwayTrackEditing::CreateSection(const TArray<FRailwaySelectionItem>& Items, const FText& Name, FText& Error, FGuid* OutId)
{
	if (!CanChange(Error)) return false;
	if (Error = WhyAmbiguous(Items); !Error.IsEmpty()) return false;
	const FRailwayTrackView* Track = nullptr;
	TBitArray<> Chosen;
	for (const auto& Item : Items)
	{
		int32 First, Last;
		const auto* View = FindOwner(Item, First, Last);
		if (!View) continue;
		if (Track && Track != View)
		{
			Error = LOCTEXT("SectionTwoTracks", "A section belongs to one track. Select segments of one track only.");
			return false;
		}
		if (!Track) Chosen.Init(false, View->Data.HorizontalElements.Num());
		Track = View;
		for (int32 I = First; I <= Last; ++I) Chosen[I] = true;
	}
	const int32 First = Chosen.Find(true), Last = Chosen.FindLast(true);
	if (!Track || First == INDEX_NONE)
	{
		Error = LOCTEXT("SectionNothing", "Select neighbouring segments of a track first.");
		return false;
	}
	if (Chosen.CountSetBits() != Last - First + 1)
	{
		Error = LOCTEXT("SectionGap", "The selected segments have gaps. A section consists of neighbouring segments.");
		return false;
	}
	const auto* Old = Track->Stored();
	for (const auto& Section : Old->Sections)
		if (Old->FindElement(Section.FirstElement) <= Last && Old->FindElement(Section.LastElement) >= First)
		{
			Error = FText::Format(LOCTEXT("SectionOverlap", "Some of the segments belong to the section '{0}'. Remove that section first."), Section.DisplayName);
			return false;
		}
	const FName Id = Track->Id;
	auto* Asset = Track->Asset.Get();
	FEdit Edit(*this, LOCTEXT("SectionUndo", "Create Track Section"));
	Edit.Touch(Asset);
	auto& Stored = *Asset->FindTrack(Id);
	FRailwayTrackSection New;
	New.SectionId = FGuid::NewGuid();
	New.DisplayName = Name.IsEmptyOrWhitespace() ? FText::Format(LOCTEXT("SectionName", "Section {0}"), Stored.Sections.Num() + 1) : Name;
	New.FirstElement = Stored.Data.HorizontalElements[First].ElementId;
	New.LastElement = Stored.Data.HorizontalElements[Last].ElementId;
	Stored.Sections.Add(New);
	Stored.Sections.Sort([&Stored](const auto& A, const auto& B) { return Stored.FindElement(A.FirstElement) < Stored.FindElement(B.FirstElement); });
	if (OutId) *OutId = New.SectionId;
	return Edit.Finish(Error);
}

bool URailwayTrackEditing::RemoveSections(const TArray<FRailwaySelectionItem>& Items, FText& Error)
{
	if (!CanChange(Error)) return false;
	if (Error = WhyAmbiguous(Items); !Error.IsEmpty()) return false;
	FEdit Edit(*this, LOCTEXT("RemoveSectionUndo", "Remove Track Section"));
	int32 Removed = 0;
	for (const auto& Item : Items)
	{
		int32 First, Last;
		FGuid Id;
		const auto* View = Item.Kind == RailwaySelection::Section ? FindOwner(Item, First, Last) : nullptr;
		if (!View || !FGuid::Parse(Item.Id, Id)) continue;
		Edit.Touch(View->Asset.Get());
		Removed += View->Asset->FindTrack(View->Id)->Sections.RemoveAll([&Id](const auto& S) { return S.SectionId == Id; });
	}
	if (Removed) return Edit.Finish(Error);
	Error = LOCTEXT("NoSection", "Select a section first.");
	return false;
}

bool URailwayTrackEditing::SetName(const FRailwaySelectionItem& Item, const FText& Name, FText& Error)
{
	if (!CanChange(Error)) return false;
	if (Error = WhyAmbiguous({Item}); !Error.IsEmpty()) return false;
	int32 First, Last;
	const auto* View = FindOwner(Item, First, Last);
	if (!View || Name.IsEmptyOrWhitespace() || Item.Kind == RailwaySelection::Segment)
	{
		Error = LOCTEXT("NoName", "Enter a name for the track or section.");
		return false;
	}
	const FName Id = View->Id;
	auto* Asset = View->Asset.Get();
	FEdit Edit(*this, LOCTEXT("RenameTrackUndo", "Rename Track"));
	Edit.Touch(Asset);
	auto& Stored = *Asset->FindTrack(Id);
	if (Item.Kind == RailwaySelection::Track) Stored.DisplayName = Name;
	else
		for (auto& Section : Stored.Sections)
			if (Section.SectionId.ToString() == Item.Id) Section.DisplayName = Name;
	return Edit.Finish(Error);
}

bool URailwayTrackEditing::SetVisual(const TArray<FName>& TrackIds, const TSoftObjectPtr<URailwayTrackVisualDefinition>& Visual, FText& Error)
{
	if (!CanChange(Error)) return false;
	TArray<FText> Warnings;
	for (const FName Id : TrackIds)
		if (const auto* View = Find(Id); View && !CanLook(*View, Visual, Warnings, Error)) return false;
	FEdit Edit(*this, LOCTEXT("VisualUndo", "Change Track Construction"));
	Edit.Notes = MoveTemp(Warnings);
	for (const FName Id : TrackIds)
		if (const auto* View = Find(Id))
		{
			Edit.Touch(View->Asset.Get());
			// Only the look: no value of the geometry changes.
			auto& Stored = *View->Asset->FindTrack(Id);
			Stored.Visual = Visual;
			Stored.VisualChanges.Reset();
		}
	return Edit.Finish(Error);
}

/** Whether a track may get this construction. A warning is added once, also for several tracks. */
bool URailwayTrackEditing::CanLook(const FRailwayTrackView& View, const TSoftObjectPtr<URailwayTrackVisualDefinition>& Visual, TArray<FText>& Warnings, FText& Error)
{
	double Width;
	FText Warning;
	Error = CheckVisual(Visual, View.Data.GaugeMeters, View.Data.GaugeMeasurementDepthMeters, View.Data.CantReferenceWidthMeters, Width, Warning);
	if (!Error.IsEmpty()) return false;
	if (!Warning.IsEmpty() && !Warnings.ContainsByPredicate([&Warning](const FText& W) { return W.EqualTo(Warning); })) Warnings.Add(Warning);
	return true;
}

bool URailwayTrackEditing::SetVisualRange(FName TrackId, double From, double To, const TSoftObjectPtr<URailwayTrackVisualDefinition>& Visual, FText& Error)
{
	if (!CanChange(Error)) return false;
	const auto* View = Find(TrackId);
	if (!View || !View->Track)
	{
		Error = LOCTEXT("RangeInvalid", "Select a valid track first.");
		return false;
	}
	if (!FMath::IsFinite(From) || !FMath::IsFinite(To))
	{
		Error = LOCTEXT("RangeNumber", "Enter the start and the end of the range in metres.");
		return false;
	}
	TArray<FText> Warnings;
	if (!CanLook(*View, Visual, Warnings, Error)) return false;
	const double Length = View->Track->GetHorizontalLength();
	auto* Asset = View->Asset.Get();
	FRailwayStoredTrack New = *Asset->FindTrack(TrackId);
	FRailwayLookTable Table;
	const auto Old = Table.Read(New);
	const auto Painted = Railway::Edit::PaintLook(Old, Length, From, To, Table.Add(Visual));
	if (To - From < FRailwayStoredTrack::MinVisualDistance / 2)
	{
		Error = FText::Format(LOCTEXT("RangeShort", "The range is too short or not on the track. The track goes from 0 to {0} m."), Metres(Length));
		return false;
	}
	Table.Write(Painted.Looks, New);
	for (const auto& Lost : Painted.Lost) Warnings.Add(RailwayTrackVisuals::LostBlend(New, Lost.Station));
	// A transition at a border of the range stays only if both sides still have loose ballast.
	for (int32 I = 0; I < New.VisualChanges.Num(); ++I)
	{
		auto& Change = New.VisualChanges[I];
		if ((Change.StationMeters != From && Change.StationMeters != To) || Change.BlendMeters == 0) continue;
		const FText Why = RailwayTrackVisuals::WhyNoBlend(I ? New.VisualChanges[I - 1].Visual : New.Visual, Change.Visual);
		if (Why.IsEmpty()) continue;
		Change.BlendMeters = 0;
		Warnings.Add(FText::Format(LOCTEXT("BlendGone", "The transition at {0} m was removed. {1}"), Metres(Change.StationMeters), Why));
	}
	if (Table.Read(New) == Old)
	{
		Notes = MoveTemp(Warnings);
		for (const auto& Note : Notes) RailwayTrackSelection::Tell(Note, false);
		return true; // it looks like that already, and an empty undo step would only be in the way
	}
	FEdit Edit(*this, LOCTEXT("VisualRangeUndo", "Change Construction of a Range"));
	Edit.Notes = MoveTemp(Warnings);
	Edit.Touch(Asset);
	auto& Stored = *Asset->FindTrack(TrackId);
	Stored.Visual = New.Visual;
	Stored.VisualChanges = New.VisualChanges;
	return Edit.Finish(Error);
}

double URailwayTrackEditing::LargestVisualBlend(FName TrackId, int32 Change, FText& WhyNot)
{
	WhyNot = {};
	const auto* View = Find(TrackId);
	const auto* Stored = View ? View->Stored() : nullptr;
	if (!Stored || !View->Track || !Stored->VisualChanges.IsValidIndex(Change))
	{
		WhyNot = LOCTEXT("BlendNoChange2", "This change of the construction does not exist any more. Select the place again.");
		return 0;
	}
	WhyNot = RailwayTrackVisuals::WhyNoBlend(Change ? Stored->VisualChanges[Change - 1].Visual : Stored->Visual, Stored->VisualChanges[Change].Visual);
	if (!WhyNot.IsEmpty()) return 0;
	FRailwayLookTable Table;
	return Railway::Edit::LargestBlend(Table.Read(*Stored), size_t(Change) + 1, View->Track->GetHorizontalLength());
}

bool URailwayTrackEditing::SetVisualBlend(FName TrackId, int32 Change, double Meters, FText& Error)
{
	if (!CanChange(Error)) return false;
	const auto* View = Find(TrackId);
	const auto* Old = View ? View->Stored() : nullptr;
	const bool bExists = Old && Old->VisualChanges.IsValidIndex(Change);
	if (bExists && (!FMath::IsFinite(Meters) || Meters < 0))
	{
		Error = LOCTEXT("BlendNumber", "Enter the length of the transition in metres. 0 is a change in one place.");
		return false;
	}
	if (!bExists || Meters > 0)
	{
		const double Largest = LargestVisualBlend(TrackId, Change, Error);
		if (!Error.IsEmpty()) return false;
		// The named value is rounded down, so that it is accepted when the user types it.
		constexpr double Slack = 1e-9;
		if (Meters > Largest + Slack)
		{
			Error = FText::Format(LOCTEXT("BlendLong", "The transition is too long: half of it lies on each side of the change, and it must not reach the next change, another transition or the end of the track. The largest possible length here is {0} m."), Metres(FMath::FloorToDouble((Largest + Slack) * 1000) / 1000, 3));
			return false;
		}
		Meters = FMath::Min(Meters, Largest);
		if (Meters < Railway::Rendering::K_MinBlend)
		{
			Error = FText::Format(LOCTEXT("BlendShort", "A transition shorter than {0} m cannot be shown. Enter 0 for a change in one place."), Metres(Railway::Rendering::K_MinBlend, 1));
			return false;
		}
	}
	if (Old->VisualChanges[Change].BlendMeters == Meters) return true;
	auto* Asset = View->Asset.Get();
	FEdit Edit(*this, LOCTEXT("VisualBlendUndo", "Change Ballast Transition"));
	Edit.Touch(Asset);
	Asset->FindTrack(TrackId)->VisualChanges[Change].BlendMeters = Meters;
	return Edit.Finish(Error);
}

void URailwayTrackEditing::Validate(TArray<FRailwayEditorIssue>& Issues)
{
	using enum ERailwayIssueSeverity;
	const auto Transform = RouteToWorld();
	const auto Report = [&](ERailwayIssueSeverity Severity, FName Code, const FText& What, const FText& Fix, const UObject* Asset, const FRailwayTrackView* View = nullptr, double Station = 0)
	{
		TOptional<FVector> Place;
		if (View && Transform && !View->Points.IsEmpty())
		{
			const int32 Next = FMath::Clamp(int32(Algo::LowerBound(View->Stations, Station)), 0, View->Points.Num() - 1);
			Place = Transform->TransformPosition(View->Points[Next] * 100);
		}
		Issues.Add({Severity, Code, What, Fix, FSoftObjectPath(Asset), Place, View ? View->Id : FName()});
	};
	const FText Repair = LOCTEXT("TrackDataFix2", "Undo the last change. If an end is connected twice, select its track and use Disconnect. Otherwise delete the track and lay it again. If deleting is not possible, use an earlier version of the file.");
	TSet<FName> Ids;
	for (const auto& Asset : Assets())
	{
		if (!Asset.IsValid()) continue;
		TArray<FText> Errors;
		if (!Asset->Validate(Errors))
			for (const FText& Message : Errors) Report(Error, TEXT("Track.Data"), Message, Repair, Asset.Get());
		for (const auto& Track : Asset->Tracks)
		{
			// Twice within one asset is reported above.
			if (Ids.Contains(Track.Data.SegmentId))
				Report(Error, TEXT("Track.TwoAssets"), FText::Format(LOCTEXT("TrackTwice", "The track '{0}' exists in two assets of this route, for example after copying one."), Track.DisplayName),
					LOCTEXT("TrackTwiceFix", "Delete the copy. The tracks cannot be changed before that, so the copy contains no newer work."), Asset.Get());
		}
		for (const auto& Track : Asset->Tracks) Ids.Add(Track.Data.SegmentId);
	}
	for (const auto& [File, Why] : Unreadable)
		Issues.Add({Error, TEXT("Track.Unreadable"), FText::Format(LOCTEXT("UnreadableWhat", "{0}: {1}"), FText::FromString(File), Why),
			LOCTEXT("UnreadableFix", "Restore an earlier version of the file, or move it out of the project if it does not belong to it. Until then the tracks of the route are shown but cannot be changed."), {}});
	ValidateWholeRoute(Issues);
	ValidateTurnouts(Issues);
	for (const auto& View : Tracks())
	{
		const auto* Stored = View.Stored();
		if (!Stored || !View.Track) continue;
		// Every construction of the track once, at the first place where it is used.
		TArray<TSoftObjectPtr<URailwayTrackVisualDefinition>> Checked;
		const auto Ranges = Stored->GetVisualRanges(View.Track->GetHorizontalLength());
		for (int32 I = 0; I < Ranges.Num(); ++I)
		{
			const auto& Range = Ranges[I];
			if (Range.BlendMeters > 0)
				if (const FText Why = RailwayTrackVisuals::WhyNoBlend(Ranges[I - 1].Visual, Range.Visual); !Why.IsEmpty())
					Report(Warning, TEXT("Track.ConstructionTransition"), FText::Format(LOCTEXT("TransitionWhat", "{0}, transition at {1} m: {2}"), Stored->DisplayName, Metres(Range.FromMeters), Why),
						LOCTEXT("TransitionFix", "Set the length of the transition to 0, or give both constructions a trackbed with the form Ballast."), View.Asset.Get(), &View, Range.FromMeters);
			if (Checked.Contains(Range.Visual)) continue;
			Checked.Add(Range.Visual);
			const FText Name = Ranges.Num() > 1 ? FText::Format(LOCTEXT("TrackFrom", "{0}, from {1} m"), Stored->DisplayName, Metres(Range.FromMeters)) : Stored->DisplayName;
			double Width;
			FText Warn;
			if (const FText Why = CheckVisualAgain(Range.Visual, View.Data.GaugeMeters, View.Data.GaugeMeasurementDepthMeters, 0, Width, Warn); !Why.IsEmpty())
				Report(Error, TEXT("Track.Construction"), FText::Format(LOCTEXT("TrackSays", "{0}: {1}"), Name, Why), LOCTEXT("ConstructionFix2", "Select the track and choose another construction in Route Properties. The geometry is not affected."), View.Asset.Get(), &View, Range.FromMeters);
			else if (!Warn.IsEmpty())
				Report(Warning, TEXT("Track.ConstructionGauge"), FText::Format(LOCTEXT("TrackSays", "{0}: {1}"), Name, Warn), LOCTEXT("ConstructionGaugeFix2", "Check the construction in Route Properties."), View.Asset.Get(), &View, Range.FromMeters);
			// Rails of another construction may be a few centimetres nearer. More than that is a wrong value, and the cant gets a wrong angle.
			else if (FMath::Abs(View.Data.CantReferenceWidthMeters - Width) > .05 * View.Data.GaugeMeters)
				Report(Warning, TEXT("Track.CantReference"), FText::Format(LOCTEXT("CantReference", "{0}: the cant refers to a width of {1} mm, but the rails are {2} mm apart."), Name, Metres(View.Data.CantReferenceWidthMeters * 1000, 0), Metres(Width * 1000, 0)),
					LOCTEXT("CantReferenceFix", "The angle of the cant is probably wrong. Correct the cant reference width in the geometry asset, or lay the track again."), View.Asset.Get(), &View, Range.FromMeters);
		}
		if (!View.Track->GetCurvatureJumps().empty())
			Report(Info, TEXT("Track.CurvatureStep"), FText::Format(LOCTEXT("CurvatureStepWhat", "{0} {0}|plural(one=place,other=places) of '{1}' {0}|plural(one=has,other=have) a sudden change of curvature."), int32(View.Track->GetCurvatureJumps().size()), Stored->DisplayName),
				LOCTEXT("CurvatureStepFix", "This is allowed. Automatic Transition Curves avoid it for new track."), View.Asset.Get(), &View);
	}
	for (const auto& Asset : Assets())
	{
		if (!Asset.IsValid()) continue;
		for (const auto& C : Asset->Connections)
		{
			const auto *A = Find(C.TrackA), *B = Find(C.TrackB);
			if (A && B && A->Track && B->Track && Compare(A->Leaving(C.EndA), B->Leaving(C.EndB)).IsContinuous() && FMath::Abs(A->Data.GaugeMeters - B->Data.GaugeMeters) <= 1e-6)
			{
				if (A->Asset != B->Asset)
					Report(Info, TEXT("Track.ConnectionAssets"), FText::Format(LOCTEXT("ConnectionAssetsWhat", "'{0}' and '{1}' are connected but belong to different geometry assets, so their sleepers and trackbeds are not fitted to each other at the joint."), A->Stored()->DisplayName, B->Stored()->DisplayName),
						LOCTEXT("ConnectionAssetsFix", "The geometry is correct. If the joint looks wrong, lay both tracks in the same geometry asset."), Asset.Get(), A, C.EndA == ERailwayTrackEnd::End ? A->Track->GetHorizontalLength() : 0);
				continue;
			}
			Report(Error, TEXT("Track.Connection"), LOCTEXT("ConnectionBroken", "A connection joins track ends that do not exist or do not fit any more."),
				LOCTEXT("ConnectionBrokenFix", "Select the track, use Disconnect, and connect the ends again."), Asset.Get(), A ? A : B);
		}
	}
	if (Transform && !ActorsAreComplete())
		Report(Warning, TEXT("Track.Actors"), LOCTEXT("ActorsWhat", "The open level does not show all tracks of the route correctly."), LOCTEXT("ActorsFix2", "Choose Show Missing Tracks in the menu Route of the toolbar, then save the level."), Assets().IsEmpty() ? nullptr : Assets()[0].Get());
	if (UWorld* World = GEditor->GetEditorWorldContext().World())
		for (TActorIterator<ARailwayTrackActor> It(World); It; ++It)
			if (!It->Geometry.Get() && !It->Geometry.LoadSynchronous())
				Issues.Add({Error, TEXT("Track.AssetMissing"), FText::Format(LOCTEXT("TrackAssetGone", "The geometry of '{0}' could not be loaded: {1}."), FText::FromString(It->GetActorLabel()), FText::FromString(It->Geometry.ToString())),
					LOCTEXT("TrackAssetGoneFix", "Restore the asset, or delete the actor in the level."), {}, It->GetActorLocation()});
}

/** What must be unique over all assets of the route, with and without turnouts. Faults within one asset are reported by its Validate. */
void URailwayTrackEditing::ValidateWholeRoute(TArray<FRailwayEditorIssue>& Issues)
{
	using namespace Railway::Track::Unreal;
	struct FUse { const URailwayTrackGeometryDefinition* First = nullptr; int32 Count = 0; bool bSeveral = false; };
	TMap<FRailwayJointEnd, FUse> Uses;
	struct FOwner { const URailwayTrackGeometryDefinition* Asset = nullptr; FName Id; };
	TMap<FGuid, FOwner> OwnerOf;
	bool bTurnouts = false;
	for (const auto& Weak : Assets())
	{
		const auto* Asset = Weak.Get();
		if (!Asset) continue;
		bTurnouts |= !Asset->Turnouts.IsEmpty() || !Asset->TurnoutConnections.IsEmpty();
		const auto Use = [&](const FRailwayJointEnd& End)
		{
			auto& U = Uses.FindOrAdd(End);
			if (!U.First) U.First = Asset;
			++U.Count;
			U.bSeveral |= U.First != Asset;
		};
		for (const auto& C : Asset->Connections)
		{
			Use({C.TrackA, C.EndA});
			Use({C.TrackB, C.EndB});
		}
		for (const auto& C : Asset->TurnoutConnections)
		{
			Use(C.A);
			if (!C.Track.IsNone()) Use({C.Track, C.End});
			else if (C.B.IsSet()) Use(C.B);
		}

		const auto Own = [&](const FRailwayAlignmentData& Data)
		{
			TSet<FName> Told; // once for each pair of tracks
			for (const auto& Element : Data.HorizontalElements)
			{
				const auto* Other = OwnerOf.Find(Element.ElementId);
				if (!Other)
				{
					OwnerOf.Add(Element.ElementId, {Asset, Data.SegmentId});
					continue;
				}
				// A copy of the whole track or path is reported by its own ID.
				if (Other->Asset == Asset || Other->Id == Data.SegmentId || Told.Contains(Other->Id)) continue;
				Told.Add(Other->Id);
				Issues.Add({ERailwayIssueSeverity::Error, TEXT("Track.SegmentTwice"), FText::Format(LOCTEXT("SegmentTwice", "'{0}' in {1} and '{2}' in {3} contain a segment with the same ID, so it is not clear which one is meant."),
					FText::FromName(Other->Id), FText::FromString(Other->Asset->GetName()), FText::FromName(Data.SegmentId), FText::FromString(Asset->GetName())),
					LOCTEXT("SegmentTwiceFix", "Use an earlier version of the file, or delete one of the two tracks and lay it again."), FSoftObjectPath(Asset)});
			}
		};
		for (const auto& Track : Asset->Tracks) Own(Track.Data);
		for (const auto& Turnout : Asset->Turnouts)
			for (const auto& Path : Turnout.Paths) Own(Path.Data);
	}
	for (const auto& [End, U] : Uses)
		if (U.bSeveral)
			Issues.Add({ERailwayIssueSeverity::Error, End.IsPort() ? FName(TEXT("Turnout.UsedTwice")) : FName(TEXT("Track.ConnectedTwice")),
				FText::Format(LOCTEXT("JointTwice2", "{0} is connected {1} times, in different geometry assets."), FText::FromString(End.ToString()), U.Count),
				bTurnouts ? LOCTEXT("JointTwiceFile", "Use an earlier version of the file. The track around is not affected.") : LOCTEXT("JointTwiceFix", "Select the track, use Disconnect, and connect the ends again."), FSoftObjectPath(U.First)});
}

/** Turnouts of all assets of the route together: IDs, definitions and joints. One asset alone is checked by its Validate. */
void URailwayTrackEditing::ValidateTurnouts(TArray<FRailwayEditorIssue>& Issues)
{
	using namespace Railway::Track::Unreal;
	TArray<const URailwayTrackGeometryDefinition*> All;
	bool bAny = false;
	for (const auto& Asset : Assets())
		if (Asset.IsValid())
		{
			All.Add(Asset.Get());
			bAny |= !Asset->Turnouts.IsEmpty() || !Asset->TurnoutConnections.IsEmpty();
		}
	if (!bAny) return;

	const auto Transform = RouteToWorld();
	const auto Report = [&](ERailwayIssueSeverity Severity, FName Code, const FText& What, const FText& Fix, const UObject* Asset, const FTrackVec3* At = nullptr)
	{
		Issues.Add({Severity, Code, What, Fix, FSoftObjectPath(Asset), At && Transform ? TOptional<FVector>(Transform->TransformPosition(FVector(At->X, At->Y, At->Z) * 100)) : TOptional<FVector>()});
	};
	const auto NameOf = [](const FRailwayStoredTurnout& T) { return T.DisplayName.IsEmpty() ? FText::FromName(T.TurnoutId) : T.DisplayName; };
	const FText Restore = LOCTEXT("TurnoutDataFix", "Use an earlier version of the file. The track around is not affected.");

	TMap<FName, const URailwayTrackGeometryDefinition*> Ids;
	for (const auto* Asset : All)
	{
		TArray<FName> Own;
		for (const auto& T : Asset->Tracks) Own.Add(T.Data.SegmentId);
		const int32 Tracks = Own.Num();
		for (const auto& T : Asset->Turnouts)
		{
			Own.Add(T.TurnoutId);
			for (const auto& P : T.Paths) Own.Add(P.Data.SegmentId);
		}
		for (int32 I = 0; I < Own.Num(); ++I)
		{
			const auto* const* Other = Ids.Find(Own[I]);
			if (!Other) Ids.Add(Own[I], Asset);
			else if (*Other != Asset && (I >= Tracks || !(*Other)->FindTrack(Own[I]))) // two tracks are reported with the tracks
				Report(ERailwayIssueSeverity::Error, TEXT("Turnout.TwoAssets"), FText::Format(LOCTEXT("TurnoutTwice", "The assets {0} and {1} contain the same turnout or path ({2}), for example after copying one."), FText::FromString((*Other)->GetName()), FText::FromString(Asset->GetName()), FText::FromName(Own[I])),
					LOCTEXT("TurnoutTwiceFix", "Delete the copy."), Asset);
		}
	}

	// From the data themselves, not from the views: the validation must not depend on whether a change was announced.
	const FRailwayJointIndex Partners(All);
	struct FPlaced { URailwayTrackGeometryDefinition* Asset; const FRailwayStoredTurnout* Turnout; };
	TMap<FName, FPlaced> Placed;
	for (const auto& Asset : Assets())
		if (Asset.IsValid())
			for (const auto& T : Asset->Turnouts)
				if (!Placed.Contains(T.TurnoutId)) Placed.Add(T.TurnoutId, {Asset.Get(), &T});
	const auto Look = [&](const FRailwayJointEnd& End) -> TOptional<FRailwayEndView>
	{
		if (!End.IsPort()) return LookAt(End);
		const auto* Found = Placed.Find(End.Port.Turnout);
		if (!Found) return {};
		FRailwayEndView Place{End, Found->Asset, FText::Format(LOCTEXT("PortName", "{0}, port {1}"), NameOf(*Found->Turnout), FText::FromName(End.Port.Port)), PortStates(*Found->Turnout, End.Port.Port)};
		return Place.States.IsEmpty() ? TOptional<FRailwayEndView>() : Place;
	};

	for (const auto* Asset : All)
	{
		for (const auto& Turnout : Asset->Turnouts)
		{
			const auto Toe = Turnout.Paths.IsEmpty() ? TArray<FRailwayPortState>() : PortStates(Turnout, Turnout.Paths[0].FromPort);
			const FTrackVec3 At = Toe.IsEmpty() ? FTrackVec3{} : FTrackVec3{Toe[0].Leaving.Position.X, Toe[0].Leaving.Position.Y, Toe[0].Leaving.Elevation};
			FRailwayFindings Findings;
			Railway::Turnouts::Unreal::CheckTurnout(Turnout, Findings);
			for (const auto& F : Findings.Items)
			{
				const bool bError = F.Kind <= ERailwayCheckKind::Unsupported;
				const FText What = FText::Format(F.Kind == ERailwayCheckKind::NotChecked ? LOCTEXT("TurnoutNotChecked", "{0}: not checked. {1}") : LOCTEXT("TurnoutSays", "{0}: {1}"), NameOf(Turnout), F.Message);
				Report(bError ? ERailwayIssueSeverity::Error : F.Kind == ERailwayCheckKind::Warning ? ERailwayIssueSeverity::Warning : ERailwayIssueSeverity::Info, bError ? TEXT("Turnout.Data") : FName(TEXT("Turnout.Check")), What,
					LOCTEXT("TurnoutCheckFix", "Check the values of the turnout definition. The saved paths and the track around stay as they are."), Asset, Toe.IsEmpty() ? nullptr : &At);
			}
			TArray<FName> Ports;
			for (const auto& P : Turnout.Paths) { Ports.AddUnique(P.FromPort); Ports.AddUnique(P.ToPort); }
			for (const FName Port : Ports)
				if (!Port.IsNone() && !Partners.Find(FRailwayTurnoutPort{Turnout.TurnoutId, Port}))
					Report(ERailwayIssueSeverity::Info, TEXT("Turnout.OpenPort"), FText::Format(LOCTEXT("OpenPort", "{0}: no track is connected at the port {1}."), NameOf(Turnout), FText::FromName(Port)),
						LOCTEXT("OpenPortFix", "This is allowed, like an open end of a track."), Asset, Toe.IsEmpty() ? nullptr : &At);
		}
		for (const auto& C : Asset->TurnoutConnections)
		{
			if (C.Track.IsNone() == !C.B.IsSet()) continue; // reported by the asset
			const auto A = Look(C.A), B = Look(C.Track.IsNone() ? FRailwayJointEnd(C.B) : FRailwayJointEnd(C.Track, C.End));
			bool bStep = false;
			const FText Why = A && B ? WhyNotMeeting(*A, *B, &bStep) : LOCTEXT("JointMissing", "One of them does not exist or is not valid.");
			const FTrackVec3 At = A ? FTrackVec3{A->Leaving().Position.X, A->Leaving().Position.Y, A->Leaving().Elevation} : FTrackVec3{};
			const auto* Place = A ? &At : nullptr;
			if (!Why.IsEmpty())
				Report(ERailwayIssueSeverity::Error, TEXT("Turnout.Connection"), FText::Format(LOCTEXT("JointBroken", "The connection at the port {0} of the turnout {1} is not valid. {2}"), FText::FromName(C.A.Port), FText::FromName(C.A.Turnout), Why), Restore, Asset, Place);
			else
			{
				if (bStep) Report(ERailwayIssueSeverity::Warning, TEXT("Turnout.CurvatureStep"), FText::Format(LOCTEXT("JointStep", "The curvature changes suddenly between '{0}' and '{1}'."), A->Name, B->Name), LOCTEXT("JointStepFix", "A transition curve in the track avoids this."), Asset, Place);
				if (A->Asset != B->Asset) Report(ERailwayIssueSeverity::Info, TEXT("Turnout.ConnectionAssets"), FText::Format(LOCTEXT("JointAssets", "'{0}' and '{1}' are connected but belong to different geometry assets."), A->Name, B->Name), LOCTEXT("JointAssetsFix", "The geometry is correct."), Asset, Place);
			}
		}
	}
}

#undef LOCTEXT_NAMESPACE
