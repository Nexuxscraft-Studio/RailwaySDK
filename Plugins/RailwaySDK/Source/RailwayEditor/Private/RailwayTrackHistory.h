#pragma once

#include "RailwayTrackEditing.h"
#include "Editor.h"
#include "Editor/TransBuffer.h"
#include "Hash/CityHash.h"
#include "RailwayTrackProperties.h"
#include "Serialization/ObjectWriter.h"

/**
 * Undo and redo exchange whole assets. That is right as long as every change is a step of the history. If turnouts came into the asset
 * outside of it (C++, a script, a test), an older step knows nothing of them: it would remove them silently, or tear a joint in another
 * asset. Such a step is taken back at once. The history itself is never cleared, and all other steps work as before.
 *
 * How it is noticed: for every step the content of the assets before and after it is known as a hash. A step fits if the content is
 * exactly what the step left behind. Then its result is a state that existed before. Otherwise its result is checked.
 */
struct URailwayTrackEditing::FHistory
{
	using FAsset = URailwayTrackGeometryDefinition;
	using FState = TMap<TWeakObjectPtr<FAsset>, uint64>;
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
	TMap<TWeakObjectPtr<FAsset>, FCopy> Saved; // during a step
	TMap<FGuid, FText> Broken;
	int32 Doubled = 0;
	FGuid Refused; // waits to be taken back, which is not possible inside of the step
	bool bRefusedUndo = false, bSettling = false;
	FText Why;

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
	FState Now()
	{
		FState Result;
		for (const auto& Asset : Owner.Assets())
			if (Asset.IsValid()) Result.Add(Asset, HashOf(*Asset));
		return Result;
	}
	/** Steps without tracks, for example of a moved light, are none of our business. */
	bool IsOurs(const FTransactionContext& Context) const
	{
		const auto* Step = Buffer->GetTransaction(Buffer->FindTransactionIndex(Context.TransactionId));
		return Step && Owner.Assets().ContainsByPredicate([Step](const auto& Asset) { return Asset.IsValid() && Step->ContainsObject(Asset.Get()); });
	}

	void OnState(const FTransactionContext& Context, ETransactionStateEventType Type)
	{
		if (Type != ETransactionStateEventType::TransactionFinalized || !IsOurs(Context)) return;
		Steps.Add(Context.TransactionId).After = Now();
		// The history forgets old steps, and all undone ones with a new step.
		if (Steps.Num() > 2 * Buffer->GetQueueLength() + 16)
			for (auto It = Steps.CreateIterator(); It; ++It)
				if (Buffer->FindTransactionIndex(It.Key()) == INDEX_NONE) It.RemoveCurrent();
	}
	void OnBefore(const FTransactionContext& Context)
	{
		Saved.Reset();
		if (!IsOurs(Context)) return;
		for (const auto& Asset : Owner.Assets())
			if (Asset.IsValid()) Saved.Add(Asset, {Asset->Tracks, Asset->Connections, Asset->Turnouts, Asset->TurnoutConnections, Asset->SchemaVersion, HashOf(*Asset)});
		if (!bSettling) Owner.CheckJoints(Broken, Doubled);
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
		if (!bDone || Saved.IsEmpty()) return;
		auto& Step = Steps.FindOrAdd(Context.TransactionId);
		const FState& Expected = bUndo ? Step.After : Step.Before;
		bool bKnown = Expected.Num() == Saved.Num();
		for (const auto& [Asset, Copy] : Saved)
		{
			const auto* Hash = Expected.Find(Asset);
			bKnown &= Hash && *Hash == Copy.Hash;
		}
		if (!bSettling && !bKnown)
			if (Why = WhyNot(); !Why.IsEmpty())
			{
				Refused = Context.TransactionId;
				bRefusedUndo = bUndo;
				return; // Saved stays until Settle
			}
		// Going back after a refusal proves nothing: the other side of the step still lacks the turnouts.
		if (!bSettling) (bUndo ? Step.Before : Step.After) = Now();
		Saved.Reset();
	}
	/** What a step has damaged that did not fit to the present data. */
	FText WhyNot()
	{
		bool bTurnouts = false;
		for (const auto& [Asset, Copy] : Saved)
		{
			if (!Asset.IsValid()) continue;
			if (Asset->SchemaVersion != Copy.Schema) return NSLOCTEXT("RailwayEditor", "HistorySchema", "it comes from another version of the file");
			if (!SameTurnouts(Copy, *Asset)) return NSLOCTEXT("RailwayEditor", "HistoryTurnouts", "turnouts were changed after it without a step of their own, and it would discard them");
			bTurnouts |= !Asset->Turnouts.IsEmpty() || !Asset->TurnoutConnections.IsEmpty();
		}
		if (!bTurnouts) return {};
		TMap<FGuid, FText> NowBroken;
		int32 NowDoubled = 0;
		Owner.CheckJoints(NowBroken, NowDoubled);
		for (const auto& [Id, Text] : NowBroken)
			if (!Broken.Contains(Id)) return Text;
		return NowDoubled > Doubled ? NSLOCTEXT("RailwayEditor", "HistoryDoubled", "an end would be connected twice") : FText();
	}

	/** Takes a refused step back: the other direction of the same step brings back every object exactly as it was. */
	void Settle()
	{
		if (!Refused.IsValid() || bSettling || GIsTransacting || !Buffer.IsValid() || Buffer->IsActive()) return;
		TGuardValue Guard(bSettling, true);
		const auto Data = MoveTemp(Saved);
		const FGuid Id = Refused;
		Refused.Invalidate();
		const bool bPossible = (bRefusedUndo ? Buffer->GetRedoContext() : Buffer->GetUndoContext()).TransactionId == Id;
		if (bPossible) bRefusedUndo ? Buffer->Redo() : Buffer->Undo();
		// An undo without redo leaves nothing to go back to.
		bool bCopied = false;
		for (const auto& [Asset, Copy] : Data)
		{
			if (!Asset.IsValid() || HashOf(*Asset) == Copy.Hash) continue;
			Asset->Tracks = Copy.Tracks;
			Asset->Connections = Copy.Connections;
			Asset->Turnouts = Copy.Turnouts;
			Asset->TurnoutConnections = Copy.TurnoutConnections;
			Asset->SchemaVersion = Copy.Schema;
			Asset->MarkChanged();
			bCopied = true;
		}
		if (bCopied)
			if (FText Error; !Owner.PlaceActors(Error)) UE_LOG(LogTemp, Warning, TEXT("Railway: %s"), *Error.ToString());
		RailwayTrackSelection::Tell(FText::Format(bRefusedUndo ? NSLOCTEXT("RailwayEditor", "UndoRefused", "This step cannot be undone: {0}. Nothing was changed.") : NSLOCTEXT("RailwayEditor", "RedoRefused", "This step cannot be done again: {0}. Nothing was changed."), Why));
		URailwayEditorSubsystem::Get()->RefreshSoon();
	}
};
