#pragma once

#include "RailwayTrackEditing.h"
#include "RailwayEditorSubsystem.h"
#include "RailwayTrackProperties.h"
#include "RailwayTrackVisuals.h"
#include "ScopedTransaction.h"

/** One change: collects the assets, checks the result and puts everything back if it is not valid. */
struct URailwayTrackEditing::FEdit
{
	URailwayTrackEditing& Owner;
	FScopedTransaction Transaction;
	struct FBackup { URailwayTrackGeometryDefinition* Asset; TArray<FRailwayStoredTrack> Tracks; TArray<FRailwayTrackConnection> Connections; TArray<FRailwayStoredTurnout> Turnouts; TArray<FRailwayTurnoutConnection> TurnoutConnections; TSet<FName> Broken; bool bDirty; };
	TArray<FBackup> Backups;
	TMap<FGuid, FText> BrokenJoints; // before the change; they must not block work elsewhere
	int32 DoubledEnds = 0;
	bool bDone = false, bPlaced = false;
	TArray<FText> Notes; // what else happened, for the user

	FEdit(URailwayTrackEditing& InOwner, const FText& Name) : Owner(InOwner), Transaction(Name)
	{
		Owner.CheckJoints(BrokenJoints, DoubledEnds);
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
		const bool bDirty = Asset->GetPackage()->IsDirty();
		Asset->Modify();
		Backups.Add({Asset, Asset->Tracks, Asset->Connections, Asset->Turnouts, Asset->TurnoutConnections, MoveTemp(Broken), bDirty});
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
		checkNoEntry(); // the caller has checked that both exist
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
				const bool bA = Move(A), bB = Move(B);
				if (bA && bB && A == OldA && B == OldB) continue;
				++Count;
				Touch(Asset);
				if (bA && bB && A == OldA)
				{
					Asset->TurnoutConnections[I] = {Old.ConnectionId, A.Port, B.Track, B.IsPort() ? ERailwayTrackEnd::Start : B.End, B.Port};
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
		TMap<FGuid, FText> Now;
		int32 Doubled = 0;
		Owner.CheckJoints(Now, Doubled);
		for (const auto& [Id, Why] : Now)
			if (!BrokenJoints.Contains(Id))
			{
				Error = FText::Format(NSLOCTEXT("RailwayEditor", "EditTears", "The change is not possible: {0}"), Why);
				return false;
			}
		if (Doubled > DoubledEnds)
		{
			Error = NSLOCTEXT("RailwayEditor", "EditDoubles", "The change is not possible: an end would be connected twice.");
			return false;
		}
		if (!Owner.PlaceActors(Error, &bPlaced)) return false;
		bDone = true;
		for (const auto& Note : Notes) RailwayTrackSelection::Tell(Note, false);
		Owner.Notes = MoveTemp(Notes);
		URailwayEditorSubsystem::Get()->RefreshSoon();
		return true;
	}
	~FEdit()
	{
		if (!bDone) Restore();
		--Owner.Changing;
	}

private:
	void Restore()
	{
		for (auto& B : Backups)
		{
			B.Asset->Tracks = MoveTemp(B.Tracks);
			B.Asset->Connections = MoveTemp(B.Connections);
			B.Asset->Turnouts = MoveTemp(B.Turnouts);
			B.Asset->TurnoutConnections = MoveTemp(B.TurnoutConnections);
		}
		Changed();
		FText Ignored;
		if (bPlaced && !Backups.IsEmpty()) Owner.PlaceActors(Ignored); // otherwise the level is as it was
		Transaction.Cancel();
		for (const auto& B : Backups)
			if (!B.bDirty) B.Asset->GetPackage()->SetDirtyFlag(false);
	}
};
