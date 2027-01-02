#include "RailwayTrackRange.h"
#include "Editor.h"
#include "RailwayEditorSubsystem.h"
#include "RailwayTrackProperties.h"
#include "RailwayTrackText.h"

#define LOCTEXT_NAMESPACE "RailwayEditor"

namespace
{
constexpr double SameStation = 1e-6; // m

/** Where one end of a range went. Unlike a mark, an end at the border of two pieces belongs to the piece inside of the range. */
TOptional<double> MapEnd(const TArray<Railway::Edit::FStationPiece>& Pieces, double Station, bool bStart)
{
	for (const auto& P : Pieces)
		if (bStart ? Station >= P.From0 - SameStation && Station < P.From1 - SameStation : Station > P.From0 + SameStation && Station <= P.From1 + SameStation)
			return FMath::Lerp(P.To0, P.To1, FMath::Clamp((Station - P.From0) / (P.From1 - P.From0), 0., 1.));
	return {};
}
}

FRailwayTrackRange& FRailwayTrackRange::Get()
{
	static FRailwayTrackRange Range;
	return Range;
}

FRailwayTrackRange::FRailwayTrackRange()
{
	TracksHandle = URailwayTrackEditing::Get()->OnTracksChanged.AddRaw(this, &FRailwayTrackRange::OnTracksChanged);
	StationsHandle = URailwayTrackEditing::Get()->OnStationsChanged.AddRaw(this, &FRailwayTrackRange::OnStationsChanged);
	SelectionHandle = URailwayEditorSubsystem::Get()->OnSelectionChanged.AddRaw(this, &FRailwayTrackRange::OnSelectionChanged);
	OnSelectionChanged(); // something may be selected already
}

FRailwayTrackRange::~FRailwayTrackRange()
{
	if (!UObjectInitialized()) return; // the editor has already gone
	if (auto* Editor = URailwayEditorSubsystem::Get()) Editor->OnSelectionChanged.Remove(SelectionHandle);
	if (auto* Editing = URailwayTrackEditing::Get())
	{
		Editing->OnTracksChanged.Remove(TracksHandle);
		Editing->OnStationsChanged.Remove(StationsHandle);
	}
}

FName FRailwayTrackRange::SelectedTrack() const
{
	// Asked in every frame, and thousands of segments may be selected.
	auto& Editing = *URailwayTrackEditing::Get();
	Editing.Tracks();
	// The version alone is not enough: while a new selection is reported, some listeners ask before the version has changed.
	const auto& Selection = URailwayEditorSubsystem::Get()->Selection();
	if (SingleVersion == Editing.GetVersion() && SingleOf == Selection) return Single;
	const auto Tracks = RailwayTrackSelection::Tracks(Selection);
	SingleOf = Selection;
	SingleVersion = Editing.GetVersion();
	Single = Tracks.Num() == 1 ? Tracks[0] : NAME_None;
	return Single;
}

TOptional<FRailwayTrackPart> FRailwayTrackRange::Now() const
{
	const FName Track = SelectedTrack(); // news of an undo arrive here
	return Part && Part->Track == Track ? Part : TOptional<FRailwayTrackPart>();
}

void FRailwayTrackRange::Put(const TOptional<FRailwayTrackPart>& New, bool bNewFromSelection)
{
	bFromSelection = New.IsSet() && bNewFromSelection;
	if (New)
		if (const auto* View = URailwayTrackEditing::Get()->Find(New->Track)) Data = View->Data;
	if (Part == New) return;
	Part = New;
	++Version;
	OnChanged.Broadcast();
	if (GEditor) GEditor->RedrawLevelEditingViewports(false);
}

void FRailwayTrackRange::Clear() { Put({}, false); }

bool FRailwayTrackRange::Set(FName Track, double A, double B, FText& Error)
{
	const auto* View = URailwayTrackEditing::Get()->Find(Track);
	if (!View || !View->Track || SelectedTrack() != Track)
	{
		Error = LOCTEXT("RangeNoTrack", "Select one valid track first. A range belongs to one track.");
		return false;
	}
	const double Length = View->Track->GetHorizontalLength(), From = FMath::Min(A, B), To = FMath::Max(A, B);
	if (!FMath::IsFinite(A) || !FMath::IsFinite(B) || From < -FRailwayStoredTrack::MinVisualDistance || To > Length + FRailwayStoredTrack::MinVisualDistance)
	{
		Error = FText::Format(LOCTEXT("RangeOutside", "The track goes from 0 to {0} m. Enter stations between them."), RailwayTrackText::Number(Length, 2));
		return false;
	}
	if (To - From < FRailwayStoredTrack::MinVisualDistance)
	{
		Error = LOCTEXT("RangeNoLength", "The range has no length. Enter two different stations.");
		return false;
	}
	if (From < FRailwayStoredTrack::MinVisualDistance && To > Length - FRailwayStoredTrack::MinVisualDistance) Clear();
	else Put(FRailwayTrackPart{Track, FMath::Max(From, 0.), FMath::Min(To, Length)}, false);
	return true;
}

bool FRailwayTrackRange::Type(bool bFrom, double Station, FText& Error)
{
	const auto Old = Now();
	const FName Track = SelectedTrack();
	const auto* View = URailwayTrackEditing::Get()->Find(Track);
	const double Length = View && View->Track ? View->Track->GetHorizontalLength() : 0;
	// Moving a range forwards starts with From. It passes the old end, which must neither refuse nor turn the range around.
	if (bFrom) return Set(Track, Station, Old && Old->To > Station ? Old->To : Length, Error);
	return Set(Track, Old && Old->From < Station ? Old->From : 0, Station, Error);
}

TOptional<FRailwayTrackPart> FRailwayTrackRange::OfSelection() const
{
	auto& Editing = *URailwayTrackEditing::Get();
	const FRailwayTrackView* Only = nullptr;
	TArray<FIntPoint> Parts;
	for (const auto& Item : Items)
	{
		if (Item.Kind != RailwaySelection::Segment && Item.Kind != RailwaySelection::Section) return {};
		int32 First = 0, Last = 0;
		const auto* View = Editing.FindOwner(Item, First, Last);
		if (!View || !View->Track || (Only && Only != View)) return {};
		Only = View;
		Parts.Emplace(First, Last);
	}
	if (!Only) return {};
	Parts.Sort([](const FIntPoint& A, const FIntPoint& B) { return A.X < B.X; });
	int32 End = Parts[0].Y;
	for (const FIntPoint& P : Parts)
	{
		if (P.X > End + 1) return {}; // a gap
		End = FMath::Max(End, P.Y);
	}
	const FVector2D Range = Only->Range(Parts[0].X, End);
	return FRailwayTrackPart{Only->Id, Range.X, Range.Y};
}

bool FRailwayTrackRange::SetFromSelection(FText& Error)
{
	const auto New = OfSelection();
	if (New) return Set(New->Track, New->From, New->To, Error);
	Error = LOCTEXT("RangeSelect", "Select one segment, or several neighbouring ones of the same track. Shift + click selects everything between.");
	return false;
}

void FRailwayTrackRange::OnSelectionChanged()
{
	TArray<FRailwaySelectionItem> New = URailwayEditorSubsystem::Get()->Selection().FilterByPredicate(&RailwayTrackSelection::IsTrackItem);
	if (New == Items) return; // reported again, and the user may have corrected the numbers since
	Items = MoveTemp(New);
	// One segment stands for its whole track, as everywhere in Route Properties. Two or more neighbouring ones are a range.
	const auto Selected = Items.Num() > 1 ? OfSelection() : TOptional<FRailwayTrackPart>();
	if (Selected)
	{
		FText Ignored;
		if (Set(Selected->Track, Selected->From, Selected->To, Ignored)) bFromSelection = Part.IsSet();
		else Clear();
	}
	else if (Part)
	{
		const FName Track = SelectedTrack(); // may bring news of changed tracks, and they may remove the range
		if (Part && (bFromSelection || Track != Part->Track)) Clear();
	}
}

/** A range that goes away would leave the whole track behind, so the user is told. */
void FRailwayTrackRange::Drop()
{
	Clear();
	RailwayTrackSelection::Tell(LOCTEXT("RangeDropped", "The track was changed, so the range was removed. Track Construction applies to the whole track again."), false);
}

void FRailwayTrackRange::OnTracksChanged()
{
	if (!Part) return;
	auto& Editing = *URailwayTrackEditing::Get();
	const auto* View = Editing.Find(Part->Track);
	// During our own changes the new stations are reported right after this.
	if (Editing.IsChanging())
	{
		if (View) Data = View->Data;
		return;
	}
	if (!View || !View->Track) Clear();
	else if (!FRailwayAlignmentData::StaticStruct()->CompareScriptStruct(&View->Data, &Data, 0)) Drop(); // undo does not say where stations went
}

void FRailwayTrackRange::OnStationsChanged(const TArray<FRailwayStationChange>& Changes)
{
	if (!Part) return;
	bool bFound = false;
	for (const auto& Change : Changes)
	{
		if (Change.From != Part->Track) continue;
		bFound = true;
		if (Change.To.IsNone() || !URailwayTrackEditing::Get()->Find(Change.To)) continue; // gone, or now inside a turnout
		// Both ends must be in the same track, otherwise a part of the range is somewhere else.
		const auto A = MapEnd(Change.Pieces, Part->From, true), B = MapEnd(Change.Pieces, Part->To, false);
		if (!A || !B || FMath::Abs(*B - *A) < FRailwayStoredTrack::MinVisualDistance) continue;
		Put(FRailwayTrackPart{Change.To, FMath::Min(*A, *B), FMath::Max(*A, *B)}, bFromSelection);
		return;
	}
	if (bFound) Drop();
}

#undef LOCTEXT_NAMESPACE
