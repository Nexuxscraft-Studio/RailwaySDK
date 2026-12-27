#include "RailwayTrackDraft.h"
#include "Algo/BinarySearch.h"
#include "Editor.h"
#include "RailwayEditorSubsystem.h"
#include "RailwayTrackProperties.h"
#include "RailwayTrackSettings.h"
#include "RailwayTrackText.h"
#include "TrackUnreal/RailwayTrackConversion.h"

#define LOCTEXT_NAMESPACE "RailwayEditor"

using namespace Railway::Track;
using RailwayTrackText::Number;

namespace
{
constexpr double SameHere = 1e-6; // m, smaller movements are rounding

FTrackValidationPolicy DraftPolicy()
{
	FTrackValidationPolicy Policy;
	Policy.bWarnCantRampTransitionMismatch = true;
	return Policy;
}

FVector ToVec(const FTrackVec3& P) { return FVector(P.X, P.Y, P.Z); }

/** Segment numbers as in the outliner, "4 to 9, 12". */
FText Numbers(const TArray<int32>& Sorted)
{
	TArray<FText> Parts;
	for (int32 I = 0; I < Sorted.Num();)
	{
		int32 J = I;
		while (J + 1 < Sorted.Num() && Sorted[J + 1] == Sorted[J] + 1) ++J;
		Parts.Add(I == J ? Number(Sorted[I] + 1, 0) : FText::Format(LOCTEXT("SegmentRange", "{0} to {1}"), Number(Sorted[I] + 1, 0), Number(Sorted[J] + 1, 0)));
		I = J + 1;
	}
	if (Parts.Num() > 6)
	{
		Parts.SetNum(6);
		Parts.Add(INVTEXT("..."));
	}
	return FText::Join(INVTEXT(", "), Parts);
}

/** Part of the new track that differs from the old one, and how many whole segments moved. */
void FindDifference(FRailwayTrackDraft::FTrack& T, const FTrackAlignmentDesc& Old)
{
	const auto& New = T.Desc;
	const auto OldAt = Railway::Edit::ElementBorders(Old), NewAt = Railway::Edit::ElementBorders(New);
	const int32 N = int32(New.Horizontal.size());
	const auto Differs = [](const FTrackAlignment& A, double SA, const FTrackAlignment& B, double SB)
	{
		return FVector::Dist(ToVec(A.EvaluateReferencePosition(FStation(SA)).Value), ToVec(B.EvaluateReferencePosition(FStation(SB)).Value)) > SameHere;
	};
	const double OldL = T.Before->GetHorizontalLength(), NewL = T.Track->GetHorizontalLength();
	T.Moved.Reset();
	double From = NewL, To = 0;
	const auto Take = [&](double A, double B) { From = FMath::Min(From, A); To = FMath::Max(To, B); };
	bool bBefore = Differs(*T.Before, 0, *T.Track, 0);
	for (int32 I = 0; I < N; ++I)
	{
		const auto &A = Old.Horizontal[I], &B = New.Horizontal[I];
		const bool bAfter = Differs(*T.Before, FMath::Min(OldAt[I + 1], OldL), *T.Track, FMath::Min(NewAt[I + 1], NewL));
		const bool bOwn = A.Length != B.Length || A.StartCurvature != B.StartCurvature || A.EndCurvature != B.EndCurvature;
		if (bBefore || bAfter || bOwn) Take(NewAt[I], NewAt[I + 1]);
		if ((bBefore || bAfter) && !bOwn) T.Moved.Add(I);
		bBefore = bAfter;
	}
	// Heights and cant between the segment borders: from the last equal point to the first equal one, counted from both ends.
	const auto Compare = [&](const auto& A, const auto& B, auto Same)
	{
		size_t First = 0, Last = 0;
		while (First < A.size() && First < B.size() && Same(A[First], B[First], 0.)) ++First;
		if (First == A.size() && First == B.size()) return;
		while (Last < A.size() && Last < B.size() && Same(A[A.size() - 1 - Last], B[B.size() - 1 - Last], NewL - OldL)) ++Last;
		Take(First > 0 ? B[FMath::Min(First - 1, B.size() - 1)].Station : 0, Last > 0 ? B[B.size() - FMath::Min(Last, B.size())].Station : NewL);
	};
	Compare(Old.Profile, New.Profile, [](const auto& A, const auto& B, double Shift) { return FMath::Abs(A.Station + Shift - B.Station) < SameHere && FMath::Abs(A.Elevation - B.Elevation) < SameHere && FMath::Abs(A.VerticalCurveLength - B.VerticalCurveLength) < SameHere; });
	Compare(Old.Cant, New.Cant, [](const auto& A, const auto& B, double Shift) { return FMath::Abs(A.Station + Shift - B.Station) < SameHere && FMath::Abs(A.Cant - B.Cant) < SameHere; });
	T.Range = From <= To ? FVector2D(FMath::Max(From, 0.), FMath::Min(To, NewL)) : FVector2D::ZeroVector;
}
}

FRailwayTrackDraft& FRailwayTrackDraft::Get()
{
	static FRailwayTrackDraft Draft;
	return Draft;
}

FRailwayTrackDraft::FRailwayTrackDraft()
{
	TracksHandle = URailwayTrackEditing::Get()->OnTracksChanged.AddRaw(this, &FRailwayTrackDraft::OnTracksChanged);
	SelectionHandle = URailwayEditorSubsystem::Get()->OnSelectionChanged.AddRaw(this, &FRailwayTrackDraft::OnSelectionChanged);
	StationsHandle = URailwayTrackEditing::Get()->OnStationsChanged.AddRaw(this, &FRailwayTrackDraft::OnStationsChanged);
}

FRailwayTrackDraft::~FRailwayTrackDraft()
{
	if (!UObjectInitialized()) return; // the editor has already gone
	if (auto* Editor = URailwayEditorSubsystem::Get()) Editor->OnSelectionChanged.Remove(SelectionHandle);
	if (auto* Editing = URailwayTrackEditing::Get())
	{
		Editing->OnTracksChanged.Remove(TracksHandle);
		Editing->OnStationsChanged.Remove(StationsHandle);
	}
}

Railway::Edit::FChangeRules FRailwayTrackDraft::Rules()
{
	const auto& S = URailwayTrackSettings::Get();
	Railway::Edit::FChangeRules R;
	R.Hold = S.Hold == ERailwayHold::Start ? Railway::Edit::EHold::Start : S.Hold == ERailwayHold::End ? Railway::Edit::EHold::End : Railway::Edit::EHold::Both;
	R.Heights = S.ChangeHeights == ERailwayChangeHeights::KeepHeights ? Railway::Edit::EHeights::KeepHeights : Railway::Edit::EHeights::KeepGrades;
	R.bTransitionsFollow = S.bTransitionsFollow;
	return R;
}

bool FRailwayTrackDraft::Read(FName Id, FTrackAlignmentDesc& OutDesc, std::shared_ptr<const FTrackAlignment>& OutTrack) const
{
	if (const auto* T = Find(Id))
	{
		OutDesc = T->Desc;
		OutTrack = T->Track;
		return true;
	}
	const auto* View = URailwayTrackEditing::Get()->Find(Id);
	TArray<FText> Errors;
	if (!View || !View->Track || !Unreal::ToDesc(View->Data, OutDesc, Errors)) return false;
	OutTrack = View->Track;
	return true;
}

bool FRailwayTrackDraft::Complete(FTrack& T, FText& Error) const
{
	FTrackBuildReport Report;
	T.Track = FTrackAlignmentBuilder::Build(T.Desc, {}, Report);
	if (!T.Track)
	{
		Error = LOCTEXT("DraftNotBuilt", "This geometry is not possible.");
		for (const auto& Issue : Report.Issues)
			if (Issue.Severity == ETrackIssueSeverity::Error)
			{
				Error = FText::Format(LOCTEXT("DraftNotBuiltAt", "This geometry is not possible: {0} at {1} m."), FText::FromString(UTF8_TO_TCHAR(Issue.Field.c_str())), Number(Issue.Station, 2));
				break;
			}
		return false;
	}
	FTrackAlignmentDesc Old;
	TArray<FText> Errors;
	if (!Unreal::ToDesc(T.Base, Old, Errors)) return false;
	FindDifference(T, Old);
	T.Data = T.Base;
	Unreal::FromDesc(T.Desc, T.Data);
	T.Centre.Reset();
	T.Left.Reset();
	T.Right.Reset();
	if (T.Range.Y > T.Range.X)
	{
		std::vector<FStation> S;
		T.Track->SampleStations(FStation(T.Range.X), FStation(T.Range.Y), 0.05, 25, S);
		for (const auto& Station : S)
		{
			T.Centre.Add(ToVec(T.Track->EvaluateReferencePosition(Station).Value));
			T.Left.Add(ToVec(T.Track->EvaluateLeftRail(Station).Value));
			T.Right.Add(ToVec(T.Track->EvaluateRightRail(Station).Value));
		}
	}
	return true;
}

bool FRailwayTrackDraft::Change(const TArray<TPair<FName, FChange>>& Changes, FText& Error)
{
	const auto Refuse = [&]
	{
		bRefused = true;
		Said = {bDragging ? FMessage{ERailwayIssueSeverity::Error, Error} : NotUsed(Error)};
		if (!bDragging) Said.Append(SavedSaid);
		Notify();
		return false;
	};
	// Undo may have ended the drag already without anyone having looked at the tracks since.
	const bool bWasDragging = bDragging;
	URailwayTrackEditing::Get()->Tracks();
	if (bWasDragging && !bDragging)
	{
		Error = LOCTEXT("DragEnded", "The track was changed in the meantime.");
		return false;
	}
	if (!bDragging) SavedSaid = bRefused ? SavedSaid : Said;
	if (!URailwayTrackEditing::Get()->CanEdit(Error)) return Refuse();
	TArray<FTrack> Next = bDragging ? Saved : Tracks;
	TArray<FMessage> NewNotes;
	TSet<FName> Used;
	auto NewMark = bDragging ? SavedMark : Mark;
	for (const auto& One : Changes)
	{
		auto* T = Next.FindByPredicate([&](const auto& X) { return X.Id == One.Key; });
		if (!T)
		{
			const auto* View = URailwayTrackEditing::Get()->Find(One.Key);
			FTrack New;
			TArray<FText> Errors;
			if (!View || !View->Track || !Unreal::ToDesc(View->Data, New.Desc, Errors))
			{
				Error = LOCTEXT("DraftNoTrack", "This track does not exist any more or is not valid.");
				return Refuse();
			}
			New.Id = One.Key;
			New.Base = View->Data;
			New.Before = New.Track = View->Track;
			const double L = View->Track->GetHorizontalLength();
			New.Map = {{0, L, 0, L}};
			T = &Next.Add_GetRef(MoveTemp(New));
		}
		auto Result = One.Value(T->Desc);
		if (!Result.IsValid())
		{
			Error = RailwayTrackText::Errors(Result.Issues);
			if (Changes.Num() > 1) Error = FText::Format(LOCTEXT("DraftNone", "{0} None of the selected parts was changed."), Error);
			return Refuse();
		}
		for (const auto& Issue : Result.Issues)
			if (const FText Text = RailwayTrackText::Explain(Issue); !Text.IsEmpty() && !NewNotes.ContainsByPredicate([&Text](const auto& X) { return X.Text.EqualTo(Text); }))
				NewNotes.Add({Issue.Code == Railway::Edit::EChange::CurvatureStep ? ERailwayIssueSeverity::Warning : ERailwayIssueSeverity::Info, Text});
		T->Desc = MoveTemp(Result.Track);
		T->Map = Railway::Edit::Chain(T->Map, Result.Map);
		if (NewMark && NewMark->Track == One.Key) NewMark->Station = Railway::Edit::MapStation(Result.Map, NewMark->Station).value_or(NewMark->Station);
		Used.Add(One.Key);
	}
	for (auto& T : Next)
		if (Used.Contains(T.Id) && !Complete(T, Error)) return Refuse();
	// Values that came back to what is saved are no change.
	Next.RemoveAll([](const FTrack& T) { return FRailwayAlignmentData::StaticStruct()->CompareScriptStruct(&T.Data, &T.Base, 0); });
	Tracks = MoveTemp(Next);
	Mark = NewMark;
	Notes = MoveTemp(NewNotes);
	bRefused = false;
	Judge();
	Notify();
	return true;
}

void FRailwayTrackDraft::Judge()
{
	Said.Reset();
	Shown.Reset();
	Broken.Reset();
	if (Tracks.IsEmpty()) return;
	auto& Editing = *URailwayTrackEditing::Get();
	TMap<FName, const FTrackAlignment*> New;
	for (const auto& T : Tracks) New.Add(T.Id, T.Track.get());
	TArray<FText> Steps;
	Broken = Editing.BrokenBy(New, &Steps);
	for (const auto& Text : Broken) Said.Add({ERailwayIssueSeverity::Error, Text});
	for (const auto& Text : Steps) Said.Add({ERailwayIssueSeverity::Warning, Text});
	for (const auto& T : Tracks)
	{
		// Warnings that the saved track has as well are not news.
		FTrackAlignmentDesc Old;
		TArray<FText> Errors;
		FTrackBuildReport Was, Now;
		if (Unreal::ToDesc(T.Base, Old, Errors)) FTrackAlignmentBuilder::Build(Old, DraftPolicy(), Was);
		FTrackAlignmentBuilder::Build(T.Desc, DraftPolicy(), Now);
		TMap<int32, TArray<double>> Known; // stations by kind, sorted
		for (const auto& W : Was.Issues)
			if (const auto Place = Railway::Edit::MapStation(T.Map, W.Station)) Known.FindOrAdd(int32(W.Code)).Add(*Place);
		for (auto& Of : Known) Of.Value.Sort();
		int32 Count = 0;
		for (const auto& Issue : Now.Issues)
		{
			if (Issue.Severity != ETrackIssueSeverity::Warning) continue;
			if (const auto* Places = Known.Find(int32(Issue.Code)))
				if (const int32 K = Algo::LowerBound(*Places, Issue.Station - 0.01); K < Places->Num() && (*Places)[K] < Issue.Station + 0.01) continue;
			const FText Text = RailwayTrackText::Explain(Issue);
			if (Text.IsEmpty()) continue;
			if (++Count > 5) break;
			Said.Add({ERailwayIssueSeverity::Warning, Text});
		}
	}
	Said.Append(Notes);

	const auto Arrow = [](double A, double B, int32 Digits, const TCHAR* Unit)
	{
		const FText From = Number(A, Digits), To = Number(B, Digits);
		return From.EqualTo(To) ? FText() : FText::Format(LOCTEXT("EffectArrow", "{0} to {1} {2} ({3}{4})"), From, To, FText::FromString(Unit), FText::FromString(B > A ? TEXT("+") : TEXT("")), Number(B - A, Digits));
	};
	for (const auto& T : Tracks)
	{
		const auto* View = Editing.Find(T.Id);
		const FText Name = View && View->Stored() ? View->Stored()->DisplayName : FText::FromName(T.Id);
		const auto Row = [&](const FText& What, const FText& Value) { if (!Value.IsEmpty()) Shown.Emplace(Tracks.Num() > 1 ? FText::Format(LOCTEXT("EffectOf", "{0}, {1}"), Name, What) : What, Value); };
		Row(LOCTEXT("EffectLength", "Length"), Arrow(T.Before->GetHorizontalLength(), T.Track->GetHorizontalLength(), 3, TEXT("m")));
		for (const bool bStart : {true, false})
		{
			const auto A = Railway::Edit::EndOf(*T.Before, bStart), B = Railway::Edit::EndOf(*T.Track, bStart);
			const double Distance = Length(B.Position - A.Position), Turn = FMath::RadiansToDegrees(FMath::Abs(WrapAngle(B.Heading - A.Heading)));
			Row(bStart ? LOCTEXT("EffectStart", "Start moves") : LOCTEXT("EffectEnd", "End moves"), Distance > 5e-4 || Turn > 5e-4 ? FText::Format(LOCTEXT("EffectMove", "{0} m, turns {1} deg"), Number(Distance, 3), Number(Turn, 3)) : FText());
			const double Offset = Editing.ToAbsolute(FVector(A.Position.X, A.Position.Y, A.Elevation)).Get(A.Elevation) - A.Elevation;
			Row(bStart ? LOCTEXT("EffectStartHeight", "Start height") : LOCTEXT("EffectEndHeight", "End height"), Arrow(A.Elevation + Offset, B.Elevation + Offset, 3, TEXT("m")));
			Row(bStart ? LOCTEXT("EffectStartGrade", "Start gradient") : LOCTEXT("EffectEndGrade", "End gradient"), Arrow(A.Grade * 1000, B.Grade * 1000, 2, TEXT("per mille")));
		}
		if (!T.Moved.IsEmpty()) Row(LOCTEXT("EffectMoved", "Other segments that move"), Numbers(T.Moved));
		if (T.Range.Y > T.Range.X) Row(LOCTEXT("EffectRange", "Changed from"), FText::Format(LOCTEXT("EffectRangeValue", "{0} m to {1} m"), Number(T.Range.X, 2), Number(T.Range.Y, 2)));
	}
}

double FRailwayTrackDraft::ToShown(FName Id, double Station) const
{
	const auto* T = Find(Id);
	return T ? Railway::Edit::MapStation(T->Map, Station).value_or(FMath::Min(Station, T->Track->GetHorizontalLength())) : Station;
}

double FRailwayTrackDraft::ToSaved(FName Id, double Station) const
{
	const auto* T = Find(Id);
	if (!T) return Station;
	std::vector<Railway::Edit::FStationPiece> Back;
	for (const auto& M : T->Map) Back.push_back({M.To0, M.To1, M.From0, M.From1});
	return Railway::Edit::MapStation(Back, Station).value_or(FMath::Min(Station, T->Before->GetHorizontalLength()));
}

void FRailwayTrackDraft::BeginDrag()
{
	if (bDragging) return;
	URailwayTrackEditing::Get()->Tracks(); // an undo before the drag must not end it
	Saved = Tracks;
	SavedMark = Mark;
	SavedSaid = bRefused ? TArray<FMessage>() : Said;
	bRefused = false;
	bDragging = true;
}

void FRailwayTrackDraft::EndDrag(bool bKeep)
{
	if (!bDragging) return;
	bDragging = false;
	if (!bKeep || bRefused)
	{
		Tracks = MoveTemp(Saved);
		Mark = SavedMark;
		TArray<FMessage> Reasons;
		if (bKeep)
			for (const auto& M : Said)
				if (M.Severity == ERailwayIssueSeverity::Error) Reasons.Add(NotUsed(M.Text));
		Notes.Reset();
		Judge();
		SavedSaid = Said;
		Said.Append(Reasons);
		bRefused = !Reasons.IsEmpty();
	}
	Saved.Reset();
	Notify();
}

bool FRailwayTrackDraft::CanApply(FText& WhyNot) const
{
	if (Tracks.IsEmpty()) WhyNot = LOCTEXT("DraftEmpty", "There is no change to apply.");
	else if (bDragging) WhyNot = LOCTEXT("DraftDragging", "Release the mouse first.");
	else if (!Broken.IsEmpty()) WhyNot = Broken[0];
	else return URailwayTrackEditing::Get()->CanEdit(WhyNot);
	return false;
}

bool FRailwayTrackDraft::Apply(FText& Error)
{
	if (!CanApply(Error)) return false;
	TArray<FRailwayTrackChange> Changes;
	for (const auto& T : Tracks) Changes.Add({T.Id, T.Base, T.Desc, T.Map});
	{
		TGuardValue Guard(bApplying, true);
		if (!URailwayTrackEditing::Get()->Apply(Changes, LOCTEXT("ApplyUndo", "Change Track Geometry"), Error))
		{
			Said.Insert({ERailwayIssueSeverity::Error, Error}, 0);
			Notify();
			return false;
		}
	}
	Tracks.Reset();
	Said.Reset();
	Shown.Reset();
	Broken.Reset();
	Notes.Reset();
	RememberMark();
	Notify();
	return true;
}

bool FRailwayTrackDraft::Cancel()
{
	const bool bAny = IsActive() || bDragging || !Said.IsEmpty();
	if (Mark) Mark->Station = ToSaved(Mark->Track, Mark->Station);
	Tracks.Reset();
	Saved.Reset();
	Said.Reset();
	SavedSaid.Reset();
	Shown.Reset();
	Broken.Reset();
	Notes.Reset();
	bDragging = bRefused = false;
	if (bAny) Notify();
	return bAny;
}

/** Undo, deletion, another route or level: a draft never lives on for other data than those it was made from. */
void FRailwayTrackDraft::OnTracksChanged()
{
	auto& Editing = *URailwayTrackEditing::Get();
	if (Under && !Editing.Find(Under->Track)) Under.Reset();
	if (bApplying) return;
	// Undo and changes on disk do not say where stations went, so the mark would be another place. Our own changes say it right after this.
	if (Mark && !Editing.IsChanging())
		if (const auto* View = Editing.Find(Mark->Track); !View || !FRailwayAlignmentData::StaticStruct()->CompareScriptStruct(&View->Data, &MarkData, 0)) Mark.Reset();
	if (const auto* View = Mark && Editing.IsChanging() ? Editing.Find(Mark->Track) : nullptr) MarkData = View->Data;
	const auto IsOld = [&Editing](const FTrack& T)
	{
		const auto* View = Editing.Find(T.Id);
		return !View || !View->Track || !FRailwayAlignmentData::StaticStruct()->CompareScriptStruct(&View->Data, &T.Base, 0);
	};
	// A drag knows its handle or point only by number, so it ends in any case, also if it has not changed anything yet.
	if (bDragging || Tracks.ContainsByPredicate(IsOld) || Saved.ContainsByPredicate(IsOld))
	{
		Cancel();
		RailwayTrackSelection::Tell(LOCTEXT("DraftDropped", "The track was changed, so the preview that was not applied has been dropped."), false);
	}
	else if (IsActive()) Judge(); // connections may be different now
	Notify();
}

void FRailwayTrackDraft::OnStationsChanged(const TArray<FRailwayStationChange>& Changes)
{
	if (!Mark || bApplying) return; // a draft already counts in the new stations
	const auto Old = *Mark;
	bool bFound = false;
	TOptional<FRailwayTrackPlace> New; // stays empty if the place is gone
	for (const auto& Change : Changes)
	{
		if (Change.From != Old.Track) continue;
		bFound = true;
		if (const auto Now = Railway::Edit::MapStation(std::span(Change.Pieces.GetData(), size_t(Change.Pieces.Num())), Old.Station); Now && !Change.To.IsNone()) New = FRailwayTrackPlace{Change.To, *Now};
	}
	if (!bFound) return;
	Mark = New;
	RememberMark();
	Notify();
}

void FRailwayTrackDraft::RememberMark()
{
	const auto* View = Mark ? URailwayTrackEditing::Get()->Find(Mark->Track) : nullptr;
	if (View) MarkData = View->Data;
	else Mark.Reset();
}

FRailwayTrackDraft::FMessage FRailwayTrackDraft::NotUsed(const FText& Why) const
{
	return {ERailwayIssueSeverity::Error, IsActive() ? FText::Format(LOCTEXT("InputNotUsed", "The last input was not used, the preview is as before. {0}"), Why) : Why};
}

/** A refused input belongs to what was selected then. */
void FRailwayTrackDraft::OnSelectionChanged()
{
	if (IsActive() || bDragging || Said.IsEmpty()) return;
	Said.Reset();
	SavedSaid.Reset();
	bRefused = false;
	Notify();
}

void FRailwayTrackDraft::SetHover(const TOptional<FRailwayTrackPlace>& Place)
{
	if (Under == Place) return;
	Under = Place;
	if (GEditor) GEditor->RedrawLevelEditingViewports(false);
}

void FRailwayTrackDraft::SetMarked(const TOptional<FRailwayTrackPlace>& Place)
{
	if (Mark == Place) return;
	Mark = Place;
	RememberMark();
	Notify();
}

void FRailwayTrackDraft::Notify()
{
	++Version;
	OnChanged.Broadcast();
	if (GEditor) GEditor->RedrawLevelEditingViewports(false);
}

#undef LOCTEXT_NAMESPACE
