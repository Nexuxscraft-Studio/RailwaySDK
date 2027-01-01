#pragma once

#include "RailwayTrackEditing.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Editor.h"
#include "Editor/TransBuffer.h"
#include "EngineUtils.h"
#include "RailwayEditorLog.h"
#include "RailwayEditorSubsystem.h"
#include "RailwayTrackJointCheck.h"
#include "RailwayTrackProperties.h"
#include "RailwayTrackVisuals.h"
#include "RenderUnreal/RailwayTrackActor.h"
#include "ScopedTransaction.h"

/** One change: collects the assets, checks the result and puts everything back if it is not valid. */
struct URailwayTrackEditing::FEdit
{
	URailwayTrackEditing& Owner;
	FScopedTransaction Transaction;
	struct FBackup { URailwayTrackGeometryDefinition* Asset; TArray<FRailwayStoredTrack> Tracks; TArray<FRailwayTrackConnection> Connections; TArray<FRailwayStoredTurnout> Turnouts; TArray<FRailwayTurnoutConnection> TurnoutConnections; TSet<FName> Broken; };
	TArray<FBackup> Backups;
	FJointCheck Joints; // before the change, as DoubleIds
	TMap<FGuid, int32> DoubleIds;
	FText Failure; // a joint that could not be saved
	TWeakObjectPtr<URailwayTrackGeometryDefinition> Created; // the target, if it did not exist before; it only stays if the change succeeds
	bool bDone = false, bPlaced = false;
	TArray<FText> Notes; // what else happened, for the user

	FEdit(URailwayTrackEditing& InOwner, const FText& Name) : Owner(InOwner), Transaction(Name)
	{
		Joints = FJointCheck(Owner);
		DoubleIds = Owner.DoubleIds;
		// Who has a file that is not saved yet is part of the state that a refused change must leave alone.
		DirtyHandle = UPackage::PackageDirtyStateChangedEvent.AddLambda([this](UPackage* Package)
		{
			if (!WasDirty.Contains(Package)) WasDirty.Add(Package, !Package->IsDirty());
		});
		++Owner.Changing;
	}
	void Touch(URailwayTrackGeometryDefinition* Asset)
	{
		if (Backups.ContainsByPredicate([Asset](const auto& B) { return B.Asset == Asset; })) return;
		TSet<FName> Broken;
		for (const auto& View : Owner.Tracks())
			if (View.Asset == Asset && !View.Track) Broken.Add(View.Id);
		for (const auto& View : Owner.Turnouts())
			if (View.Asset == Asset && !View.Problems.IsEmpty()) Broken.Add(View.Id);
		Asset->Modify();
		Backups.Add({Asset, Asset->Tracks, Asset->Connections, Asset->Turnouts, Asset->TurnoutConnections, MoveTemp(Broken)});
	}
	/** Saves a joint in the array and asset where it belongs. Tracks and turnouts of both sides must be there already. */
	void AddJoint(const FGuid& Id, FRailwayJointEnd A, FRailwayJointEnd B)
	{
		if (!A.IsPort() && B.IsPort()) Swap(A, B);
		for (const auto& Weak : Owner.Assets())
		{
			auto* Asset = Weak.Get();
			if (!Asset || !(A.IsPort() ? Asset->FindTurnout(A.Port.Turnout) != nullptr : Asset->FindTrack(A.Track) != nullptr)) continue;
			Touch(Asset);
			if (!A.IsPort()) Asset->Connections.Add({Id, A.Track, A.End, B.Track, B.End});
			else Asset->TurnoutConnections.Add({Id, A.Port, B.Track, B.IsPort() ? ERailwayTrackEnd::Start : B.End, B.Port});
			return;
		}
		Failure = NSLOCTEXT("RailwayEditor", "EditNoEnd", "The change is not possible: a connection names an end that does not exist. Disconnect it first.");
	}
	/** New joints, without a check: for pairs from OpenPairs or after WhyNotConnected. */
	void Join(const FRailwayJointPairs& Pairs)
	{
		for (const auto& Pair : Pairs) AddJoint(FGuid::NewGuid(), Pair.Key, Pair.Value);
		Changed();
	}
	/**
	 * The only place where joints follow a change of tracks and turnouts, in both arrays. Move gives an end its new name, or returns
	 * false if it is gone, which removes the joint. A joint keeps its ID, also when an end becomes a port or the other way round.
	 * New tracks and turnouts must be there already. Returns how many joints changed.
	 */
	int32 MoveEnds(TFunctionRef<bool(FRailwayJointEnd&)> Move)
	{
		struct FMoved { FGuid Id; FRailwayJointEnd A, B; };
		TArray<FMoved> Elsewhere;
		int32 Count = 0;
		for (const auto& Weak : Owner.Assets())
		{
			auto* Asset = Weak.Get();
			if (!Asset) continue;
			for (int32 I = 0; I < Asset->Connections.Num(); ++I)
			{
				const auto Old = Asset->Connections[I];
				const FRailwayJointEnd OldA(Old.TrackA, Old.EndA), OldB(Old.TrackB, Old.EndB);
				FRailwayJointEnd A = OldA, B = OldB;
				const bool bA = Move(A), bB = Move(B);
				if (bA && bB && A == OldA && B == OldB) continue;
				++Count;
				Touch(Asset);
				if (bA && bB && !A.IsPort() && !B.IsPort())
				{
					Asset->Connections[I] = {Old.ConnectionId, A.Track, A.End, B.Track, B.End};
					continue;
				}
				if (bA && bB) Elsewhere.Add({Old.ConnectionId, A, B});
				Asset->Connections.RemoveAt(I--);
			}
			for (int32 I = 0; I < Asset->TurnoutConnections.Num(); ++I)
			{
				const auto Old = Asset->TurnoutConnections[I];
				const FRailwayJointEnd OldA(Old.A), OldB = Old.Track.IsNone() ? FRailwayJointEnd(Old.B) : FRailwayJointEnd(Old.Track, Old.End);
				FRailwayJointEnd A = OldA, B = OldB;
				bool bA = Move(A), bB = Move(B);
				// Damaged: a track and a port at the same time. The record goes if one of its ends goes, and otherwise stays as it is.
				const bool bThird = !Old.Track.IsNone() && Old.B.IsSet();
				if (FRailwayJointEnd Third(Old.B); bThird) bB &= Move(Third) && Third == FRailwayJointEnd(Old.B);
				if (bA && bB && A == OldA && B == OldB) continue;
				++Count;
				Touch(Asset);
				if (bA && bB && A == OldA)
				{
					Asset->TurnoutConnections[I] = {Old.ConnectionId, A.Port, B.Track, B.IsPort() ? ERailwayTrackEnd::Start : B.End, bThird && !B.IsPort() ? Old.B : B.Port};
					continue;
				}
				if (bA && bB) Elsewhere.Add({Old.ConnectionId, A, B});
				Asset->TurnoutConnections.RemoveAt(I--);
			}
		}
		for (const auto& M : Elsewhere) AddJoint(M.Id, M.A, M.B);
		return Count;
	}
	void Changed()
	{
		for (const auto& B : Backups) B.Asset->MarkChanged();
		Owner.Update();
	}
	bool Finish(FText& Error)
	{
		Changed();
		if (Error = Failure; !Error.IsEmpty()) return false;
		// An ID that exists twice would make the rest of the route ambiguous. Older faults must not block work elsewhere.
		bool bTwice = !Owner.Twice.IsEmpty();
		for (const auto& [Id, Count] : Owner.DoubleIds) bTwice |= Count > DoubleIds.FindRef(Id);
		if (bTwice)
		{
			Error = NSLOCTEXT("RailwayEditor", "EditTwice", "The change is not possible: a track, turnout, segment, section or connection would have an ID that is used already in this route.");
			return false;
		}
		for (const auto& B : Backups)
			for (const auto& Track : B.Asset->Tracks)
				if (const auto* View = Owner.Find(Track.Data.SegmentId); !View || !View->Track)
				{
					// Data that were broken before must not block work on other tracks.
					if (B.Broken.Contains(Track.Data.SegmentId)) continue;
					Error = FText::Format(NSLOCTEXT("RailwayEditor", "EditInvalid", "The change is not possible: {0}."), FText::FromString(View ? View->Error : FString()));
					return false;
				}
		for (const auto& B : Backups)
			for (const auto& Turnout : B.Asset->Turnouts)
				if (const auto* View = Owner.FindTurnout(Turnout.TurnoutId); !View || !View->Problems.IsEmpty())
				{
					if (B.Broken.Contains(Turnout.TurnoutId)) continue;
					Error = FText::Format(NSLOCTEXT("RailwayEditor", "EditInvalid", "The change is not possible: {0}."), FText::FromString(View ? View->Problems[0] : FString()));
					return false;
				}
		// Whatever the operation has checked itself: no joint may be torn or doubled by it.
		if (const FText Why = FJointCheck(Owner).WhyWorse(Joints); !Why.IsEmpty())
		{
			Error = FText::Format(NSLOCTEXT("RailwayEditor", "EditTears", "The change is not possible: {0}"), Why);
			return false;
		}
		if (!Place(Error)) return false;
		for (const auto& Note : Notes) RailwayTrackSelection::Tell(Note, false);
		Owner.Notes = MoveTemp(Notes);
		URailwayEditorSubsystem::Get()->RefreshSoon();
		return true;
	}
	/** The last part: the level. Nothing can fail after it. */
	bool Place(FText& Error)
	{
		Seen = LookAtActors();
		if (!Owner.PlaceActors(Error, &bPlaced)) return false;
		bDone = true;
		if (auto* Asset = Created.Get(); Asset && Asset->GetPackage() != GetTransientPackage()) FAssetRegistryModule::AssetCreated(Asset);
		return true;
	}
	~FEdit()
	{
		UPackage::PackageDirtyStateChangedEvent.Remove(DirtyHandle);
		if (!bDone) Restore();
		--Owner.Changing;
	}

private:
	TMap<TWeakObjectPtr<UPackage>, bool> WasDirty;
	FDelegateHandle DirtyHandle;
	struct FSeen
	{
		const ARailwayTrackActor* Actor;
		FName Track;
		FSoftObjectPath Geometry;
		FString Label;
		const AActor* Parent;
		FTransform Place;
		bool operator==(const FSeen& O) const { return Actor == O.Actor && Track == O.Track && Geometry == O.Geometry && Label == O.Label && Parent == O.Parent && Place.Equals(O.Place, 1e-3); }
	};
	TArray<FSeen> Seen;

	static TArray<FSeen> LookAtActors()
	{
		TArray<FSeen> Result;
		if (UWorld* World = GEditor->GetEditorWorldContext().World())
			for (TActorIterator<ARailwayTrackActor> It(World); It; ++It)
				Result.Add({*It, It->TrackId, It->Geometry.ToSoftObjectPath(), It->GetActorLabel(), It->GetAttachParentActor(), It->GetActorTransform()});
		Result.Sort([](const FSeen& A, const FSeen& B) { return A.Actor < B.Actor; });
		return Result;
	}
	/**
	 * Lets the open step put every object back that it has changed, as the engine does before it cancels a step. Only that brings back
	 * the same actors with their names and places. Not possible inside of a step of somebody else, which goes on.
	 */
	static bool TakeBack()
	{
		const auto* Buffer = Cast<UTransBuffer>(GEditor->Trans);
		if (!GUndo || GIsTransacting || !Buffer || Buffer->ActiveCount != 1) return false;
		ITransaction* Step = GUndo;
		{
			TGuardValue<ITransaction*> NoRecord(GUndo, nullptr);
			TGuardValue Transacting(GIsTransacting, true);
			Step->Apply();
		}
		GEngine->BroadcastLevelActorListChanged();
		return true;
	}
	void Restore()
	{
		const bool bBack = bPlaced && TakeBack();
		for (auto& B : Backups)
		{
			B.Asset->Tracks = MoveTemp(B.Tracks);
			B.Asset->Connections = MoveTemp(B.Connections);
			B.Asset->Turnouts = MoveTemp(B.Turnouts);
			B.Asset->TurnoutConnections = MoveTemp(B.TurnoutConnections);
		}
		Changed();
		FText Why;
		if (bPlaced && !bBack) Owner.PlaceActors(Why); // otherwise the level is as it was
		Transaction.Cancel();
		if (auto* Asset = Created.Get())
		{
			auto* Package = Asset->GetPackage();
			Asset->Route.Reset();
			Asset->ClearFlags(RF_Public | RF_Standalone | RF_Transactional);
			if (Package != GetTransientPackage())
			{
				Asset->Rename(nullptr, GetTransientPackage(), REN_DontCreateRedirectors | REN_NonTransactional | REN_DoNotDirty);
				Package->SetDirtyFlag(false);
			}
			Asset->MarkAsGarbage();
			Owner.Reread(false);
			Owner.Update();
		}
		for (const auto& [Package, bDirty] : WasDirty)
			if (Package.IsValid()) Package->SetDirtyFlag(bDirty);
		if (!bPlaced || LookAtActors() == Seen) return;
		UE_LOG(LogRailwayEditor, Error, TEXT("The track actors of the level could not be restored after a refused change. %s"), *Why.ToString());
		RailwayTrackSelection::Tell(NSLOCTEXT("RailwayEditor", "RestoreFailed", "The change was refused, and all tracks and turnouts are as before. But the level could not be restored completely. Do not save it: open it again, or choose Show Missing Tracks in the menu Route."));
	}
};
