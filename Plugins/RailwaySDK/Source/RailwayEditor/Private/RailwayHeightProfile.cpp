#include "RailwayHeightProfile.h"
#include "EditCore/ProfileFromGround.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "GeodataImport.h"
#include "RailwayDefinitions.h"
#include "RailwayEditorSubsystem.h"
#include "RailwayTerrainCorridor.h"
#include "RailwayTrackProperties.h"
#include "RailwayTrackSettings.h"
#include "TrackUnreal/RailwayTrackConversion.h"

#define LOCTEXT_NAMESPACE "RailwayEditor"

using namespace Railway::Track;
namespace Edit = Railway::Edit;

namespace
{
constexpr double LeastStretch = 0.01, MostStretch = 1000;
double Wanted() { return FMath::Clamp(URailwayTrackSettings::Get().VerticalExaggeration, 0.1, MostStretch); }
}

FRailwayHeightProfile::FRailwayHeightProfile()
{
	// A new check of the elevation data replaces or changes the manifest.
	FilesHandle = IAssetRegistry::GetChecked().OnAssetAdded().AddLambda([this](const FAssetData&) { bLookForData = true; });
}

FRailwayHeightProfile::~FRailwayHeightProfile()
{
	EndDrag(false); // the panel may be closed while a point is held
	if (auto* Registry = IAssetRegistry::Get()) Registry->OnAssetAdded().Remove(FilesHandle);
}

bool FRailwayHeightProfile::Update()
{
	auto& Editing = *URailwayTrackEditing::Get();
	const auto& Editor = *URailwayEditorSubsystem::Get();
	const auto& Draft = FRailwayTrackDraft::Get();
	const auto* Context = Editor.Context();
	const auto& Tracks = Editing.Tracks();
	if (!Context || Tracks.IsEmpty())
	{
		Id = NAME_None;
		Geometry.reset();
		Ground.Reset();
		return false;
	}
	if (!Held && (Draft.GetVersion() != DraftVersion || Editing.GetVersion() != TracksVersion || !Geometry))
	{
		// The selected track; without a selection the last one stays.
		int32 A = 0, B = 0;
		const FRailwayTrackView* View = nullptr;
		for (const auto& Item : Editor.Selection())
			if (!View && RailwayTrackSelection::IsTrackItem(Item)) View = Editing.FindOwner(Item, A, B);
		if (!View) View = Editing.Find(Id);
		if (!View) View = &Tracks[0];
		if (View->Id != Id)
		{
			Id = View->Id;
			Chosen.Reset();
			bFit = true;
		}
	}
	if (Draft.GetVersion() != DraftVersion || Editing.GetVersion() != TracksVersion || !Geometry)
	{
		DraftVersion = Draft.GetVersion();
		TracksVersion = Editing.GetVersion();
		const size_t Heights = Data.Profile.size(), Cants = Data.Cant.size();
		if (!Draft.Read(Id, Data, Geometry))
		{
			Geometry.reset();
			return false;
		}
		Edit::Tidy(Data);
		Info = Edit::Describe(Data.Profile);
		Edges = Edit::ElementBorders(Data);
		if (Points == EPoints::Heights ? Data.Profile.size() != Heights : Data.Cant.size() != Cants) Chosen.Reset(); // indices mean other points now
		const auto P = Geometry->EvaluateReferencePosition(FStation(0)).Value;
		MeasureHeights();
		if (!bFit && !Held && !Draft.IsDragging()) LimitView(); // the track may be shorter now
		Offset = Editing.ToAbsolute(FVector(P.X, P.Y, P.Z)).Get(P.Z) - P.Z;
		if (!Held)
		{
			CantScale = 0.05;
			for (const auto& C : Data.Cant) CantScale = FMath::Max(CantScale, FMath::Abs(C.Cant));
			CantScale *= 1.3;
		}
	}
	const FName Route = Context->Route.IsValid() ? Context->Route->DefinitionId : NAME_None;
	if (bLookForData || Route != DataRoute || (bTerrainData && !Manifest.IsValid()))
	{
		bLookForData = false;
		DataRoute = Route;
		const auto Found = FRailwayGeodataImport::FindManifests(Route);
		bSeveral = Found.Num() > 1;
		Manifest = Found.Num() == 1 ? Found[0] : nullptr;
	}
	bTerrainData = Manifest.IsValid() && Context->Geo.IsValid();
	const auto& S = URailwayTrackSettings::Get();
	if (!Held) // the plan does not change while a point is dragged
		Ground.Follow(Route, S.bProfileTerrain ? Manifest.Get() : nullptr, Context->Geo.Get(), Data, Geometry, S.bProfileSideTerrain ? FMath::Clamp(S.ProfileSideMeters, 0.5, 100.) : 0);
	if (bFit && !Held) Fit(); // the scale stays below the mouse while a point is dragged
	return true;
}

void FRailwayHeightProfile::Tick()
{
	// While something is dragged in the viewport, the plan changes in every frame.
	if (Ground.IsBusy() && !FRailwayTrackDraft::Get().IsDragging()) Ground.Step();
}

double FRailwayHeightProfile::ElevationAt(double S) const { return Geometry ? Geometry->EvaluateElevation(FStation(FMath::Clamp(S, 0., Length()))).Value : 0; }
double FRailwayHeightProfile::GradeAt(double S) const { return Geometry ? Geometry->EvaluateTrackFrame(FStation(FMath::Clamp(S, 0., Length()))).Value.Grade : 0; }

void FRailwayHeightProfile::SetSize(const FVector2D& NewSize)
{
	// A text beside the drawing may wrap while a point is held. The point stays below the mouse; the new size counts afterwards.
	if (Held || Size.Equals(NewSize, 0.01)) return;
	Size = NewSize;
	if (bFit) Fit();
	else LimitView();
}

double FRailwayHeightProfile::Y(double Z) const { return Bottom() / 2 - (Z - Middle) * PerMeter * Stretch; }
double FRailwayHeightProfile::HeightAt(double PixelY) const { return Middle + (Bottom() / 2 - PixelY) / (PerMeter * Stretch); }
double FRailwayHeightProfile::CantY(double Cant) const
{
	const auto Band = CantBand();
	return (Band.Top + Band.Bottom) / 2 - Cant / CantScale * (Band.Bottom - Band.Top) / 2;
}
double FRailwayHeightProfile::CantFromY(double PixelY) const
{
	const auto Band = CantBand();
	return ((Band.Top + Band.Bottom) / 2 - PixelY) / ((Band.Bottom - Band.Top) / 2) * CantScale;
}

void FRailwayHeightProfile::Line(double A, double B, TArray<FVector2D>& Out) const
{
	Out.Reset();
	const double From = FMath::Max(X(0), A), To = FMath::Min(X(Length()), B);
	if (!Geometry || !(From <= To)) return;
	Out.Reserve(FMath::CeilToInt32(To - From) + 3);
	const auto Add = [&](double Pixel)
	{
		const double S = FMath::Clamp(StationAt(Pixel), 0., Length());
		Out.Emplace(S, Geometry->EvaluateElevation(FStation(S)).Value);
	};
	Add(From);
	for (double P = FMath::FloorToDouble(From) + 1; P < To; ++P) Add(P);
	if (To > From) Add(To);
}

void FRailwayHeightProfile::MeasureHeights()
{
	Lowest = TNumericLimits<double>::Max();
	Highest = -Lowest;
	const auto Take = [&](double Z) { Lowest = FMath::Min(Lowest, Z); Highest = FMath::Max(Highest, Z); };
	for (int32 I = 0; I <= 500; ++I) Take(ElevationAt(Length() * I / 500));
	for (const auto& P : Data.Profile) Take(P.Elevation);
}

void FRailwayHeightProfile::Fit()
{
	if (!Geometry) return;
	bFit = true; // until the user zooms or moves
	First = 0;
	Middle = (Lowest + Highest) / 2;
	// The length always fills the width. If the heights do not fit then, they are stretched less, never the length shortened.
	PerMeter = (Right() - Left()) / FMath::Max(Length(), 0.001);
	Stretch = FMath::Clamp(FMath::Min(Wanted(), FMath::Max(Bottom() - 40, 20.) / (FMath::Max(Highest - Lowest, 0.01) * PerMeter)), LeastStretch, MostStretch);
}

void FRailwayHeightProfile::LimitView()
{
	if (!Geometry) return;
	const double Wide = Right() - Left(), L = FMath::Max(Length(), 0.001);
	PerMeter = FMath::Clamp(PerMeter, Wide / (2 * L), FMath::Max(1000., Wide / L));
	const double Seen = Wide / PerMeter;
	First = Seen >= L ? FMath::Clamp(First, L - Seen, 0.) : FMath::Clamp(First, -Seen * 0.1, L - Seen * 0.9);
	const double Half = Bottom() / 2 * 0.9 / (PerMeter * Stretch);
	Middle = FMath::Clamp(Middle, Lowest - Half, Highest + Half);
}

void FRailwayHeightProfile::Zoom(double PixelX, double Factor)
{
	if (!Geometry || !(Factor > 0)) return;
	bFit = false;
	const double S = StationAt(PixelX), Wide = Right() - Left(), L = FMath::Max(Length(), 0.001);
	// The line stays at its height under the mouse.
	const double Z = ElevationAt(S), Before = Y(Z);
	PerMeter = FMath::Clamp(PerMeter * Factor, Wide / (2 * L), FMath::Max(1000., Wide / L));
	First = S - (PixelX - Left()) / PerMeter;
	Middle = Z - (Bottom() / 2 - Before) / (PerMeter * Stretch);
	LimitView();
}

void FRailwayHeightProfile::Pan(const FVector2D& Pixels)
{
	bFit = false;
	First -= Pixels.X / PerMeter;
	Middle += Pixels.Y / (PerMeter * Stretch);
	LimitView();
}

void FRailwayHeightProfile::SetExaggeration(double Value)
{
	if (!Geometry || !FMath::IsFinite(Value)) return;
	bFit = false;
	Stretch = FMath::Clamp(Value, LeastStretch, MostStretch);
	const double A = FMath::Clamp(StationAt(Left()), 0., Length()), B = FMath::Clamp(StationAt(Right()), 0., Length());
	double Low = TNumericLimits<double>::Max(), High = -Low;
	for (int32 I = 0; I <= 200; ++I)
	{
		const double Z = ElevationAt(A + (B - A) * I / 200);
		Low = FMath::Min(Low, Z);
		High = FMath::Max(High, Z);
	}
	Middle = (Low + High) / 2;
}

TOptional<FRailwayHeightProfile::FHit> FRailwayHeightProfile::Pick(const FVector2D& Pixel) const
{
	TOptional<FHit> Best;
	double Least = 9;
	const auto Try = [&](EPoints Of, int32 Index, const FVector2D& Place)
	{
		if (const double D = FVector2D::Distance(Place, Pixel); D < Least)
		{
			Least = D;
			Best = FHit{Of, Index};
		}
	};
	// Points are sorted by station.
	const auto Near = [&](const auto& All, EPoints Of, auto PlaceY)
	{
		const double From = StationAt(Pixel.X - 9), To = StationAt(Pixel.X + 9);
		for (auto It = std::lower_bound(All.begin(), All.end(), From, [](const auto& P, double S) { return P.Station < S; }); It != All.end() && It->Station <= To; ++It)
			Try(Of, int32(It - All.begin()), FVector2D(X(It->Station), PlaceY(*It)));
	};
	if (Pixel.Y < Bottom()) Near(Data.Profile, EPoints::Heights, [this](const auto& P) { return Y(P.Elevation); });
	else if (Pixel.Y > CantBand().Top - 6) Near(Data.Cant, EPoints::Cant, [this](const auto& P) { return CantY(P.Cant); });
	return Best;
}

void FRailwayHeightProfile::Select(EPoints Of, const TArray<int32>& New)
{
	Points = Of;
	Chosen.Reset();
	const int32 N = int32(Of == EPoints::Heights ? Data.Profile.size() : Data.Cant.size());
	for (const int32 I : New) if (I >= 0 && I < N) Chosen.AddUnique(I);
}

void FRailwayHeightProfile::Click(const TOptional<FHit>& Hit, bool bCtrl, bool bShift)
{
	if (!Hit)
	{
		if (!bCtrl && !bShift) Chosen.Reset();
		return;
	}
	if (Hit->Kind != Points || (!bCtrl && !bShift) || Chosen.IsEmpty()) Select(Hit->Kind, {Hit->Index});
	else if (bShift)
	{
		const int32 From = Chosen[0];
		TArray<int32> New{From};
		for (int32 I = FMath::Min(From, Hit->Index); I <= FMath::Max(From, Hit->Index); ++I) New.AddUnique(I);
		Select(Points, New);
	}
	else if (!Chosen.Remove(Hit->Index)) Chosen.Add(Hit->Index);
}

std::vector<std::size_t> FRailwayHeightProfile::Indices() const
{
	std::vector<std::size_t> All;
	for (const int32 I : Chosen) All.push_back(size_t(I));
	std::sort(All.begin(), All.end());
	return All;
}

bool FRailwayHeightProfile::Do(FRailwayTrackDraft::FChange One, FText& Error)
{
	if (Id.IsNone() || !Geometry)
	{
		Error = LOCTEXT("ProfileNoTrack2", "There is no track. Select one in the viewport or in the Route Outliner.");
		return false;
	}
	const bool bDone = FRailwayTrackDraft::Get().Change(Id, MoveTemp(One), Error);
	Update();
	return bDone;
}

bool FRailwayHeightProfile::BeginDrag(const FHit& Hit, const FVector2D& Pixel)
{
	if (!Geometry || Held) return false;
	if (!IsSelected(Hit.Kind, Hit.Index)) Select(Hit.Kind, {Hit.Index});
	const bool bHeight = Hit.Kind == EPoints::Heights;
	const double S = bHeight ? Data.Profile[Hit.Index].Station : Data.Cant[Hit.Index].Station;
	StartValue = bHeight ? Data.Profile[Hit.Index].Elevation : Data.Cant[Hit.Index].Cant;
	Grabbed = FVector2D(S - StationAt(Pixel.X), StartValue - (bHeight ? HeightAt(Pixel.Y) : CantFromY(Pixel.Y)));
	Held = Hit;
	FRailwayTrackDraft::Get().BeginDrag();
	return true;
}

bool FRailwayHeightProfile::DragTo(const FVector2D& Pixel, bool bOnlyHeight, FText& Error)
{
	if (!Held) return false;
	URailwayTrackEditing::Get()->Tracks(); // notices undo
	if (!FRailwayTrackDraft::Get().IsDragging()) // ended from outside, for example by undo
	{
		Held.Reset();
		return false;
	}
	const size_t I = size_t(Held->Index);
	const auto Heights = FRailwayTrackDraft::Rules().Heights;
	const auto All = Indices();
	// Round values, but never finer than what the mouse can point at.
	const double Steps = PerMeter > 20 ? 100 : PerMeter > 2 ? 10 : 1;
	std::optional<double> S;
	if (Held->Kind == EPoints::Heights)
	{
		const double Z = ToLocal(RoundLikeTyped(ToShown(HeightAt(Pixel.Y) + Grabbed.Y), 100));
		if (All.size() > 1) return Do([=, By = Z - StartValue](const FTrackAlignmentDesc& D) { return Edit::RaiseProfilePoints(D, All, By); }, Error);
		const bool bEnd = I == 0 || I + 1 == Data.Profile.size();
		if (!bOnlyHeight && !bEnd) S = RoundLikeTyped(StationAt(Pixel.X) + Grabbed.X, Steps);
		return Do([=](const FTrackAlignmentDesc& D) { return Edit::MoveProfilePoint(D, I, S, Z, Heights); }, Error);
	}
	const double Cant = RoundLikeTyped(CantFromY(Pixel.Y) + Grabbed.Y, 1000);
	if (All.size() > 1) return Do([=](const FTrackAlignmentDesc& D) { return Edit::SetCant(D, All, Cant); }, Error);
	if (!bOnlyHeight && I > 0 && I + 1 < Data.Cant.size())
	{
		// A cant ramp usually belongs to a transition: its points hold on to the borders of the segments.
		S = RoundLikeTyped(StationAt(Pixel.X) + Grabbed.X, Steps);
		for (const double Edge : Edges) if (FMath::Abs(X(Edge) - X(*S)) < 6) S = Edge;
	}
	return Do([=](const FTrackAlignmentDesc& D) { return Edit::MoveCantPoint(D, I, S, Cant); }, Error);
}

void FRailwayHeightProfile::EndDrag(bool bKeep)
{
	if (!Held) return;
	Held.Reset();
	FRailwayTrackDraft::Get().EndDrag(bKeep);
	Update();
}

bool FRailwayHeightProfile::Insert(EPoints Of, double Station, TOptional<double> Value, FText& Error)
{
	// Found again by its station, because indices may count superfluous points.
	std::optional<double> V;
	if (Value) V = Of == EPoints::Heights ? ToLocal(*Value) : *Value;
	const TSharedRef<size_t> New = MakeShared<size_t>(0);
	const double Curve = URailwayTrackSettings::Get().NewVerticalCurveMeters;
	const bool bDone = Do([=](const FTrackAlignmentDesc& D) { return Of == EPoints::Heights ? Edit::InsertProfilePoint(D, Station, V, Curve, &New.Get()) : Edit::InsertCantPoint(D, Station, V, &New.Get()); }, Error);
	if (bDone) Select(Of, {int32(*New)});
	return bDone;
}

bool FRailwayHeightProfile::DeleteSelected(FText& Error)
{
	const auto All = Indices();
	if (All.empty())
	{
		Error = LOCTEXT("ProfileSelect", "Select points in the height profile first.");
		return false;
	}
	const bool bDone = Points == EPoints::Heights ? Do([=](const FTrackAlignmentDesc& D) { return Edit::DeleteProfilePoints(D, All); }, Error) : Do([=](const FTrackAlignmentDesc& D) { return Edit::DeleteCantPoints(D, All); }, Error);
	if (bDone) Chosen.Reset();
	return bDone;
}

bool FRailwayHeightProfile::SetStation(double S, FText& Error)
{
	if (Chosen.Num() != 1) return false;
	const size_t I = size_t(Chosen[0]);
	if (Points == EPoints::Cant) return Do([=](const FTrackAlignmentDesc& D) { return Edit::MoveCantPoint(D, I, S, {}); }, Error);
	return Do([=, Heights = FRailwayTrackDraft::Rules().Heights](const FTrackAlignmentDesc& D) { return Edit::MoveProfilePoint(D, I, S, {}, Heights); }, Error);
}

bool FRailwayHeightProfile::SetValue(double Value, FText& Error)
{
	if (Chosen.IsEmpty()) return false;
	const auto All = Indices();
	if (Points == EPoints::Cant) return Do([=](const FTrackAlignmentDesc& D) { return Edit::SetCant(D, All, Value); }, Error);
	if (All.size() != 1) return false;
	return Do([=, Z = ToLocal(Value), Heights = FRailwayTrackDraft::Rules().Heights](const FTrackAlignmentDesc& D) { return Edit::MoveProfilePoint(D, All[0], {}, Z, Heights); }, Error);
}

bool FRailwayHeightProfile::Raise(double By, FText& Error)
{
	if (Chosen.IsEmpty() || Points != EPoints::Heights) return false;
	return Do([=, All = Indices()](const FTrackAlignmentDesc& D) { return Edit::RaiseProfilePoints(D, All, By); }, Error);
}

bool FRailwayHeightProfile::SetGrade(bool bBefore, double Grade, FText& Error)
{
	if (Chosen.Num() != 1 || Points != EPoints::Heights) return false;
	const int32 A = Chosen[0] - (bBefore ? 1 : 0);
	if (A < 0 || A + 1 >= int32(Data.Profile.size())) return false;
	return Do([=, Heights = FRailwayTrackDraft::Rules().Heights](const FTrackAlignmentDesc& D) { return Edit::SetGrade(D, size_t(A), size_t(A + 1), Grade, Heights); }, Error);
}

bool FRailwayHeightProfile::SetGradeBetween(TOptional<double> Grade, FText& Error)
{
	const auto All = Indices();
	if (All.size() < 2 || Points != EPoints::Heights)
	{
		Error = LOCTEXT("ProfileSelectTwo", "Select the first and the last point of the constant gradient.");
		return false;
	}
	std::optional<double> G;
	if (Grade) G = *Grade;
	const bool bDone = Do([=, Heights = FRailwayTrackDraft::Rules().Heights](const FTrackAlignmentDesc& D) { return Edit::SetGrade(D, All.front(), All.back(), G, Heights); }, Error);
	return bDone;
}

bool FRailwayHeightProfile::SetCurves(TOptional<double> Length, TOptional<double> Radius, FText& Error)
{
	if (Chosen.IsEmpty() || Points != EPoints::Heights) return false;
	std::optional<double> L, R;
	if (Length) L = *Length;
	if (Radius) R = *Radius;
	return Do([=, All = Indices()](const FTrackAlignmentDesc& D) { return Edit::SetVerticalCurves(D, All, L, R); }, Error);
}

bool FRailwayHeightProfile::Suggest(FText& Error)
{
	const auto& S = URailwayTrackSettings::Get();
	if (!Geometry || Ground.Samples().IsEmpty() || Ground.IsBusy())
	{
		Error = !S.bProfileTerrain ? LOCTEXT("SuggestOff", "Switch on Terrain in the group View first.") : Geometry && Ground.IsBusy() ? LOCTEXT("SuggestBusy", "The elevation data are still being read. Try again in a moment.") : LOCTEXT("SuggestNoData", "There are no checked elevation data below this track. Add them with Import Geodata in the menu Route.");
		return false;
	}
	std::vector<Edit::FGroundPoint> Heights;
	Heights.reserve(size_t(Ground.Samples().Num()));
	for (const auto& Sample : Ground.Samples()) Heights.push_back({Sample.Station, Sample.Centre});
	Edit::FGroundWish Wish{0, Data.Profile.size() - 1, S.SuggestGradePerMille / 1000, S.SuggestRadiusMeters, S.SuggestAboveMeters};
	if (const auto All = Indices(); Points == EPoints::Heights && All.size() >= 2)
	{
		Wish.First = All.front();
		Wish.Last = All.back();
	}
	// A connected track must still fit in height and gradient.
	auto& Editing = *URailwayTrackEditing::Get();
	Wish.bKeepStartGrade = Editing.ConnectionAt({Id, ERailwayTrackEnd::Start}) != nullptr;
	Wish.bKeepEndGrade = Editing.ConnectionAt({Id, ERailwayTrackEnd::End}) != nullptr;
	Chosen.Reset(); // the points get other numbers
	return Do([Wish, Heights = MoveTemp(Heights)](const FTrackAlignmentDesc& D) { return Edit::ProfileFromGround(D, Heights, Wish); }, Error);
}

TOptional<double> FRailwayHeightProfile::SelectedStation() const
{
	if (Chosen.Num() != 1) return {};
	return Points == EPoints::Heights ? Data.Profile[Chosen[0]].Station : Data.Cant[Chosen[0]].Station;
}

TOptional<double> FRailwayHeightProfile::SelectedValue() const
{
	TOptional<double> Same;
	for (const int32 I : Chosen)
	{
		const double V = Points == EPoints::Heights ? ToShown(Data.Profile[I].Elevation) : Data.Cant[I].Cant;
		if (Same && FMath::Abs(*Same - V) > 1e-9) return {};
		Same = V;
	}
	return Same;
}

TOptional<double> FRailwayHeightProfile::SelectedGrade(bool bBefore) const
{
	if (Chosen.Num() != 1 || Points != EPoints::Heights) return {};
	const int32 I = Chosen[0];
	if (bBefore ? I == 0 : I + 1 == int32(Data.Profile.size())) return {};
	return bBefore ? Info[I].GradeBefore : Info[I].GradeAfter;
}

TOptional<double> FRailwayHeightProfile::GradeBetween() const
{
	const auto All = Indices();
	if (All.size() < 2 || Points != EPoints::Heights) return {};
	const auto &A = Data.Profile[All.front()], &B = Data.Profile[All.back()];
	return (B.Elevation - A.Elevation) / (B.Station - A.Station);
}

TOptional<double> FRailwayHeightProfile::SelectedCurve(bool bRadius) const
{
	TOptional<double> Same;
	if (Points != EPoints::Heights) return Same;
	for (const int32 I : Chosen)
	{
		if (I == 0 || I + 1 == int32(Data.Profile.size())) return {};
		const double V = bRadius ? Info[I].Radius : Data.Profile[I].VerticalCurveLength;
		if (Same && FMath::Abs(*Same - V) > 1e-6 * FMath::Max(1., V)) return {};
		Same = V;
	}
	return Same;
}

#undef LOCTEXT_NAMESPACE
