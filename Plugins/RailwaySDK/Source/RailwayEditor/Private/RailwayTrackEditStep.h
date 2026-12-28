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
	struct FBackup { URailwayTrackGeometryDefinition* Asset; TArray<FRailwayStoredTrack> Tracks; TArray<FRailwayTrackConnection> Connections; TSet<FName> Broken; bool bDirty; };
	TArray<FBackup> Backups;
	bool bDone = false, bPlaced = false;
	TArray<FText> Notes; // what else happened, for the user

	FEdit(URailwayTrackEditing& InOwner, const FText& Name) : Owner(InOwner), Transaction(Name) { ++Owner.Changing; }
	void Touch(URailwayTrackGeometryDefinition* Asset)
	{
		if (Backups.ContainsByPredicate([Asset](const auto& B) { return B.Asset == Asset; })) return;
		TSet<FName> Broken;
		for (const auto& View : Owner.Tracks())
			if (View.Asset == Asset && !View.Track) Broken.Add(View.Id);
		const bool bDirty = Asset->GetPackage()->IsDirty();
		Asset->Modify();
		Backups.Add({Asset, Asset->Tracks, Asset->Connections, MoveTemp(Broken), bDirty});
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
		}
		Changed();
		FText Ignored;
		if (bPlaced && !Backups.IsEmpty()) Owner.PlaceActors(Ignored); // otherwise the level is as it was
		Transaction.Cancel();
		for (const auto& B : Backups)
			if (!B.bDirty) B.Asset->GetPackage()->SetDirtyFlag(false);
	}
};
