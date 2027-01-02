#pragma once

#include "RailwayTrackEditing.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "Editor.h"
#include "Editor/TransBuffer.h"
#include "Hash/CityHash.h"
#include "RailwayTrackJointCheck.h"
#include "RailwayTrackProperties.h"
#include "Serialization/ObjectWriter.h"

/**
 * Undo and redo exchange whole assets. That is right as long as every change is a step of the history. If turnouts came into the asset
 * outside of it (C++, a script, a test), an older step knows nothing of them: it would remove them silently, or tear a joint in another
 * asset. Such a step is taken back at once. The history itself is never cleared, and all other steps work as before.
 *
 * How it is noticed: for every step the content of the assets before and after it is known as a hash. A step fits if the content is
 * exactly what the step left behind. Then its result is a state that existed before. Otherwise its result is checked.
 *
 * A step cannot be taken back while the engine is still inside of it, and it may carry out more steps before the next frame. The state
 * before the first refused step is kept, every later step is only noted, and all of them are taken back in the opposite order.
 * Later steps may belong to other routes: their assets are kept from before the first step that changes them.
 * The steps of a route stay in the history when another one is opened, so its assets are protected too. Some of them may not be in memory
 * any more: they are loaded before the step, and if one cannot be read, nobody can tell what the step would damage, so it is refused.
 */
struct URailwayTrackEditing::FHistory
{
	using FAsset = URailwayTrackGeometryDefinition;
	struct FMark { FSoftObjectPath Path; uint64 Hash = 0; };
	using FState = TMap<TWeakObjectPtr<FAsset>, FMark>;
	struct FStep { FState Before, After; };
	/** Everything of one asset that a step can lose. */
	struct FCopy
	{
		TArray<FRailwayStoredTrack> Tracks;
		TArray<FRailwayTrackConnection> Connections;
		TArray<FRailwayStoredTurnout> Turnouts;
		TArray<FRailwayTurnoutConnection> TurnoutConnections;
		int32 Schema = 0;
		uint64 Hash = 0;
	};

	URailwayTrackEditing& Owner;
	TWeakObjectPtr<UTransBuffer> Buffer;
	TMap<FGuid, FStep> Steps;
	TMap<TWeakObjectPtr<FAsset>, FCopy> Saved; // before a step, and from a refusal until it is settled
	FJointCheck Before;
	struct FPending { FGuid Id; bool bUndo; };
	TArray<FPending> Pending; // the refused step, then everything that came after it
	bool bCut = false; // a new step has erased the undone ones, so they cannot be done again
	bool bSettling = false;
	FText Why;
	FText Incomplete; // why not all tracks of the routes of a step are known

	explicit FHistory(URailwayTrackEditing& InOwner) : Owner(InOwner) {}
	~FHistory()
	{
		if (!Buffer.IsValid()) return;
		Buffer->OnTransactionStateChanged().RemoveAll(this);
		Buffer->OnBeforeRedoUndo().RemoveAll(this);
		Buffer->OnUndo().RemoveAll(this);
		Buffer->OnRedo().RemoveAll(this);
	}
	/** The editor makes its history after the subsystems. */
	void Listen()
	{
		if (Buffer.IsValid() || !GEditor) return;
		Buffer = Cast<UTransBuffer>(GEditor->Trans);
		if (!Buffer.IsValid()) return;
		Buffer->OnTransactionStateChanged().AddRaw(this, &FHistory::OnState);
		Buffer->OnBeforeRedoUndo().AddRaw(this, &FHistory::OnBefore);
		Buffer->OnUndo().AddRaw(this, &FHistory::OnUndo);
		Buffer->OnRedo().AddRaw(this, &FHistory::OnRedo);
	}

	static uint64 HashOf(FAsset& Asset)
	{
		TArray<uint8> Bytes;
		FObjectWriter Writer(Bytes);
		Writer << Asset.SchemaVersion;
		for (const FName Name : {GET_MEMBER_NAME_CHECKED(FAsset, Tracks), GET_MEMBER_NAME_CHECKED(FAsset, Connections), GET_MEMBER_NAME_CHECKED(FAsset, Turnouts), GET_MEMBER_NAME_CHECKED(FAsset, TurnoutConnections)})
		{
			const FProperty* Property = FAsset::StaticClass()->FindPropertyByName(Name);
			Property->SerializeItem(FStructuredArchiveFromArchive(Writer).GetSlot(), Property->ContainerPtrToValuePtr<void>(&Asset));
		}
		return CityHash64(reinterpret_cast<const char*>(Bytes.GetData()), Bytes.Num());
	}
	static FState HashesOf(const TArray<FAsset*>& Assets)
	{
		FState Result;
		for (auto* Asset : Assets) Result.Add(Asset, {FSoftObjectPath(Asset), HashOf(*Asset)});
		return Result;
	}
	/** An asset that went out of memory and was loaded again is another object with the same path. */
	static bool Fits(const FState& State, const TWeakObjectPtr<FAsset>& Asset, uint64 Hash)
	{
		if (const auto* Mark = State.Find(Asset)) return Mark->Hash == Hash;
		const FSoftObjectPath Path(Asset.Get());
		for (const auto& [Old, Mark] : State)
			if (!Old.IsValid() && Mark.Path == Path) return Mark.Hash == Hash;
		return false;
	}
	/**
	 * All geometry assets of the routes that a step has changed. Steps without tracks, for example of a moved light, are none of our business.
	 * OutIncomplete: also load what is not in memory, and say why that was not possible. Otherwise only what is there.
	 */
	TArray<FAsset*> AssetsOf(const FTransactionContext& Context, FText* OutIncomplete = nullptr) const
	{
		TArray<FAsset*> Result;
		const auto* Step = Buffer->GetTransaction(Buffer->FindTransactionIndex(Context.TransactionId));
		if (!Step) return Result;
		TArray<UObject*> Objects;
		Step->GetTransactionObjects(Objects);
		TSet<FSoftObjectPath> Routes;
		for (UObject* Object : Objects)
			if (auto* Asset = Cast<FAsset>(Object); IsValid(Asset))
			{
				Result.AddUnique(Asset);
				Routes.Add(Asset->Route.ToSoftObjectPath());
			}
		if (Result.IsEmpty()) return Result;
		if (OutIncomplete) Owner.Reread();
		const auto& Open = Owner.Assets();
		if (Open.ContainsByPredicate([&Result](const auto& A) { return Result.Contains(A.Get()); }))
			for (const auto& Asset : Open)
				if (Asset.IsValid()) Result.AddUnique(Asset.Get());
		Routes.Remove(FSoftObjectPath());
		for (TObjectIterator<FAsset> It(RF_ClassDefaultObject | RF_ArchetypeObject, EInternalObjectFlags::Garbage); It; ++It)
			if (!It->GetPackage()->HasAnyPackageFlags(PKG_PlayInEditor) && Routes.Contains(It->Route.ToSoftObjectPath())) Result.AddUnique(*It);
		if (!OutIncomplete) return Result;
		FUnreadable Missing;
		for (const auto& Path : Routes)
			if (Path == Owner.KnownRoute) Missing.Append(Owner.Unreadable);
			else
				for (auto* Asset : Owner.FindAssets(Path, true, Missing)) Result.AddUnique(Asset);
		if (IAssetRegistry::GetChecked().IsLoadingAssets()) *OutIncomplete = NSLOCTEXT("RailwayEditor", "HistoryScanning", "the editor is still searching for assets, so not all tracks of the route are known");
		else if (!Missing.IsEmpty()) *OutIncomplete = FText::Format(NSLOCTEXT("RailwayEditor", "HistoryUnreadable", "not all tracks of the route are known, because {0} cannot be read"), FText::FromString(Missing[0].Key));
		return Result;
	}
	bool IsOpen(const FAsset* Asset) const { return Owner.Assets().ContainsByPredicate([Asset](const auto& A) { return A.Get() == Asset; }); }
	/** An end as it is saved, also of a route that is not open and has no views. */
	static TOptional<FRailwayEndView> LookIn(TConstArrayView<const FAsset*> Assets, const FRailwayJointEnd& End)
	{
		FRailwayEndView View;
		View.End = End;
		for (const auto* Asset : Assets)
			if (const auto* Track = End.IsPort() ? nullptr : Asset->FindTrack(End.Track))
			{
				FString Error;
				const auto Built = FAsset::BuildTrack(Track->Data, Error);
				if (!Built) return {};
				const auto Here = Railway::Track::EndOf(*Built, End.End == ERailwayTrackEnd::Start);
				View.Name = Track->DisplayName;
				View.States.Add({Track->Data.SegmentId, End.End == ERailwayTrackEnd::Start ? Railway::Track::Reverse(Here) : Here, Track->Data.GaugeMeters, Track->Data.CantReferenceWidthMeters, Track->Data.CantPivot, Track->Data.GaugeMeasurementDepthMeters});
				return View;
			}
			else if (const auto* Turnout = End.IsPort() ? Asset->FindTurnout(End.Port.Turnout) : nullptr)
			{
				View.Name = Turnout->DisplayName;
				View.States = Railway::Track::Unreal::PortStates(*Turnout, End.Port.Port);
				if (View.States.IsEmpty()) return {};
				return View;
			}
		return {};
	}
	/** Joints of the assets in Saved. */
	FJointCheck CheckJoints() const
	{
		TArray<const FAsset*> Assets;
		bool bOpen = true;
		for (const auto& [Asset, Copy] : Saved)
			if (Asset.IsValid())
			{
				Assets.Add(Asset.Get());
				bOpen &= IsOpen(Asset.Get());
			}
		return bOpen ? FJointCheck(Owner) : FJointCheck(Assets, [&Assets](const FRailwayJointEnd& End) { return LookIn(Assets, End); });
	}

	void OnState(const FTransactionContext& Context, ETransactionStateEventType Type)
	{
		if (Type != ETransactionStateEventType::TransactionFinalized) return;
		bCut |= !Pending.IsEmpty();
		const auto Assets = AssetsOf(Context);
		if (Assets.IsEmpty()) return;
		Steps.Add(Context.TransactionId).After = HashesOf(Assets);
		// The history forgets old steps, and all undone ones with a new step.
		if (Steps.Num() > 2 * Buffer->GetQueueLength() + 16)
			for (auto It = Steps.CreateIterator(); It; ++It)
				if (Buffer->FindTransactionIndex(It.Key()) == INDEX_NONE) It.RemoveCurrent();
	}
	void OnBefore(const FTransactionContext& Context)
	{
		if (bSettling) return;
		if (!IsWaiting()) Saved.Reset();
		// After a refusal the state before the refused step counts. A later step may change assets of other routes, and this is their last healthy state.
		FText Unknown;
		const auto Assets = AssetsOf(Context, &Unknown);
		if (!IsWaiting()) Incomplete = Unknown;
		for (auto* Asset : Assets)
			if (!Saved.Contains(Asset)) Saved.Add(Asset, {Asset->Tracks, Asset->Connections, Asset->Turnouts, Asset->TurnoutConnections, Asset->SchemaVersion, HashOf(*Asset)});
		if (!Saved.IsEmpty() && !IsWaiting()) Before = CheckJoints();
	}
	void OnUndo(const FTransactionContext& Context, bool bDone) { OnAfter(Context, bDone, true); }
	void OnRedo(const FTransactionContext& Context, bool bDone) { OnAfter(Context, bDone, false); }

	static bool SameTurnouts(const FCopy& Old, const FAsset& Asset)
	{
		const auto Same = [](const auto& A, const auto& B)
		{
			using T = typename std::decay_t<decltype(A)>::ElementType;
			if (A.Num() != B.Num()) return false;
			for (int32 I = 0; I < A.Num(); ++I)
				if (!T::StaticStruct()->CompareScriptStruct(&A[I], &B[I], 0)) return false;
			return true;
		};
		return Same(Old.Turnouts, Asset.Turnouts) && Same(Old.TurnoutConnections, Asset.TurnoutConnections);
	}
	void OnAfter(const FTransactionContext& Context, bool bDone, bool bUndo)
	{
		// Going back after a refusal proves nothing: the other side of the step still lacks the turnouts.
		if (!bDone || bSettling) return;
		if (IsWaiting())
		{
			Pending.Add({Context.TransactionId, bUndo});
			return;
		}
		if (Saved.IsEmpty()) return;
		auto& Step = Steps.FindOrAdd(Context.TransactionId);
		const FState& Expected = bUndo ? Step.After : Step.Before;
		bool bKnown = Incomplete.IsEmpty() && Expected.Num() == Saved.Num();
		for (const auto& [Asset, Copy] : Saved) bKnown &= Fits(Expected, Asset, Copy.Hash);
		if (!bKnown)
			if (Why = WhyNot(); !Why.IsEmpty())
			{
				Pending = {{Context.TransactionId, bUndo}};
				bCut = false;
				return; // Saved stays until Settle
			}
		TArray<FAsset*> Assets;
		for (const auto& [Asset, Copy] : Saved)
			if (Asset.IsValid()) Assets.Add(Asset.Get());
		(bUndo ? Step.Before : Step.After) = HashesOf(Assets);
		Saved.Reset();
	}
	/** What a step has damaged that did not fit to the present data. */
	FText WhyNot()
	{
		if (!Incomplete.IsEmpty()) return Incomplete;
		bool bTurnouts = false;
		for (const auto& [Asset, Copy] : Saved)
		{
			if (!Asset.IsValid()) continue;
			if (Asset->SchemaVersion != Copy.Schema) return NSLOCTEXT("RailwayEditor", "HistorySchema", "it comes from another version of the file");
			if (!SameTurnouts(Copy, *Asset)) return NSLOCTEXT("RailwayEditor", "HistoryTurnouts", "turnouts were changed after it without a step of their own, and it would discard them");
			bTurnouts |= !Asset->Turnouts.IsEmpty() || !Asset->TurnoutConnections.IsEmpty();
		}
		const auto Now = CheckJoints();
		if (Now.HasNewDoubles(Before)) return NSLOCTEXT("RailwayEditor", "HistoryTwice", "it would bring back an ID that something else in the route uses now");
		return bTurnouts ? Now.WhyWorse(Before) : FText();
	}

	bool IsWaiting() const { return !Pending.IsEmpty(); }
	/** The step that undo or redo would carry out now. Expired ones are passed over by the engine. */
	FGuid Next(bool bRedo) const
	{
		const int32 Count = Buffer->UndoBuffer.Num(), Done = Count - Buffer->UndoCount;
		for (int32 I = bRedo ? Done : Done - 1; I >= 0 && I < Count; I += bRedo ? 1 : -1)
			if (!Buffer->UndoBuffer[I]->HasExpired()) return Buffer->UndoBuffer[I]->GetId();
		return {};
	}
	/** Takes a refused step and everything after it back: the other direction of the same steps brings back every object exactly as it was. */
	void Settle()
	{
		if (!IsWaiting() || bSettling || GIsTransacting || !Buffer.IsValid() || Buffer->IsActive()) return;
		TGuardValue Guard(bSettling, true);
		const auto Data = MoveTemp(Saved);
		const auto Back = MoveTemp(Pending);
		Saved.Reset();
		Pending.Reset();
		// All or nothing: an undo without redo, or a new step, leaves nothing to go back to.
		bool bBack = !bCut;
		for (const auto& Step : Back) bBack &= Buffer->FindTransactionIndex(Step.Id) != INDEX_NONE;
		for (int32 I = Back.Num() - 1; bBack && I >= 0; --I) bBack = Next(Back[I].bUndo) == Back[I].Id && (Back[I].bUndo ? Buffer->Redo() : Buffer->Undo());
		bCut = false;
		bool bShow = false;
		for (const auto& [Asset, Copy] : Data)
		{
			if (!Asset.IsValid() || HashOf(*Asset) == Copy.Hash) continue;
			Asset->Tracks = Copy.Tracks;
			Asset->Connections = Copy.Connections;
			Asset->Turnouts = Copy.Turnouts;
			Asset->TurnoutConnections = Copy.TurnoutConnections;
			Asset->SchemaVersion = Copy.Schema;
			Asset->MarkChanged();
			bBack = false;
			bShow |= IsOpen(Asset.Get());
		}
		const FText Result = bBack ? NSLOCTEXT("RailwayEditor", "SettledAll", "Nothing was changed.")
			: NSLOCTEXT("RailwayEditor", "SettledTracks", "All tracks and turnouts are as before, but the step could not be taken back as a whole: other objects that belong to it may have changed, and the undo history may be shorter.");
		RailwayTrackSelection::Tell(FText::Format(Back[0].bUndo ? NSLOCTEXT("RailwayEditor", "UndoRefused2", "This step cannot be undone: {0}. {1}") : NSLOCTEXT("RailwayEditor", "RedoRefused2", "This step cannot be done again: {0}. {1}"), Why, Result));
		if (FText Error; bShow && !Owner.PlaceActors(Error))
			RailwayTrackSelection::Tell(FText::Format(NSLOCTEXT("RailwayEditor", "SettledLevel", "The level does not show all tracks: {0} Choose Show Missing Tracks in the menu Route."), Error));
		URailwayEditorSubsystem::Get()->RefreshSoon();
	}
};
