#include "SRailwayHeightProfile.h"
#include "Algo/MinElement.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "RailwayEditorSubsystem.h"
#include "RailwayTrackPanels.h"
#include "RailwayTrackProperties.h"
#include "RailwayTrackRange.h"
#include "RailwayTrackSettings.h"
#include "RailwayTrackText.h"
#include "RailwayWidgets.h"
#include "RailwayWorkspace.h"
#include "Rendering/DrawElements.h"
#include "Styling/AppStyle.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SNumericEntryBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SExpandableArea.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SSplitter.h"
#include "Widgets/Layout/SWrapBox.h"
#include "Widgets/SBoxPanel.h"

#define LOCTEXT_NAMESPACE "RailwayEditor"

using namespace Railway::Track;
using RailwayTrackText::Number;
using EPoints = FRailwayHeightProfile::EPoints;

namespace
{
namespace ProfileInk // used only inside functions: these names are common in a unity build
{
const FLinearColor Paper(.012f, .014f, .018f), Grid(1, 1, 1, .07f), Ink(.75f, .78f, .82f), Faint(.45f, .48f, .52f), RailLine(.95f, .95f, 1), ChangedLine(.2f, 1, .3f), WrongLine(1, .25f, .2f),
	GroundLine(.55f, .8f, .35f), SideLine(.35f, .5f, .28f), Fill(.95f, .65f, .25f, .55f), Cut(.35f, .65f, 1, .55f), Chosen(.1f, .6f, 1), Mark(.3f, .8f, 1), Cursor(1, .75f, .1f), RangeFill(0, .9f, 1, .25f), RangeEdge(0, .9f, 1);
}

/** Next larger one of 1, 2, 5, 10, ... */
double NiceStep(double Least)
{
	const double Base = FMath::Pow(10., FMath::FloorToDouble(FMath::LogX(10., Least)));
	for (const double F : {1., 2., 5.}) if (F * Base >= Least) return F * Base;
	return 10 * Base;
}
int32 Decimals(double Step) { return FMath::Clamp(FMath::CeilToInt32(-FMath::LogX(10., Step) - 1e-9), 0, 4); }

struct FPen
{
	FSlateWindowElementList& Out;
	const FGeometry& G;
	int32 Layer;
	FSlateFontInfo Font = FAppStyle::GetFontStyle("SmallFont");
	const FSlateBrush* White = FAppStyle::GetBrush("WhiteBrush");
	TSharedRef<FSlateFontMeasure> Measure = FSlateApplication::Get().GetRenderer()->GetFontMeasureService();

	void Lines(TArray<FVector2f> P, const FLinearColor& C, float Width = 1, int32 Up = 0) const
	{
		if (P.Num() > 1) FSlateDrawElement::MakeLines(Out, Layer + Up, G.ToPaintGeometry(), MoveTemp(P), ESlateDrawEffect::None, C, true, Width);
	}
	void Line(double X0, double Y0, double X1, double Y1, const FLinearColor& C, float Width = 1, int32 Up = 0) const { Lines({FVector2f(X0, Y0), FVector2f(X1, Y1)}, C, Width, Up); }
	void Box(double X, double Y, double W, double H, const FLinearColor& C, int32 Up = 0) const
	{
		FSlateDrawElement::MakeBox(Out, Layer + Up, G.ToPaintGeometry(FVector2f(W, H), FSlateLayoutTransform(FVector2f(X, Y))), White, ESlateDrawEffect::None, C);
	}
	FVector2D SizeOf(const FString& T) const { return FVector2D(Measure->Measure(T, Font)); }
	void Text(const FString& T, double X, double Y, const FLinearColor& C, int32 Up = 0) const
	{
		FSlateDrawElement::MakeText(Out, Layer + Up, G.ToPaintGeometry(FVector2f(SizeOf(T)), FSlateLayoutTransform(FVector2f(X, Y))), T, Font, ESlateDrawEffect::None, C);
	}
	/** Only if it fits between A and B. */
	void Between(const FString& T, double A, double B, double Y, const FLinearColor& C, int32 Up = 0) const
	{
		if (const double W = SizeOf(T).X; W + 6 < B - A) Text(T, (A + B - W) / 2, Y, C, Up);
	}
};
}

void SRailwayHeightProfile::Construct(const FArguments&, const TSharedRef<FRailwayHeightProfile>& InProfile)
{
	Profile = InProfile;
	SetClipping(EWidgetClipping::ClipToBounds);
	SetToolTipText(TAttribute<FText>::CreateSPLambda(this, [this]
	{
		return bOverStations && !Ranging ? LOCTEXT("ProfileRangeTip", "Drag here to set the range for Track Construction. It catches on the borders of segments and constructions. White marks: the construction changes. (Esc while dragging: keep the old range)") : FText();
	}));
}

bool SRailwayHeightProfile::IsInStations(const FVector2D& At) const
{
	const auto Band = Profile->StationBand();
	return Profile->Alignment() && At.X >= Profile->Left() && At.X <= Profile->Right() && At.Y >= Band.Top && At.Y < Band.Bottom && !Profile->Pick(At);
}

double SRailwayHeightProfile::RangeStation(double PixelX) const
{
	const double S = Profile->StationAt(PixelX), Near = 6 / Profile->PixelsPerMeter(), Steps = Profile->PixelsPerMeter() > 2 ? 10 : 1;
	TArray<double> Borders{0, Profile->Length()};
	for (const double B : Profile->Borders()) Borders.Add(B);
	const auto* View = URailwayTrackEditing::Get()->Find(Profile->Track());
	if (const auto* Stored = View ? View->Stored() : nullptr)
		for (const auto& Change : Stored->VisualChanges) Borders.Add(FRailwayTrackDraft::Get().ToShown(Profile->Track(), Change.StationMeters));
	const double Closest = *Algo::MinElementBy(Borders, [S](double B) { return FMath::Abs(B - S); });
	return FMath::Abs(Closest - S) <= Near ? Closest : FMath::Clamp(RoundLikeTyped(S, Steps), 0., Profile->Length());
}

void SRailwayHeightProfile::SetRange()
{
	const FName Track = Profile->Track();
	auto& Range = FRailwayTrackRange::Get();
	const auto& Draft = FRailwayTrackDraft::Get();
	// A range belongs to the one selected track, and the profile may show another one of several.
	if (Range.SelectedTrack() != Track) URailwayEditorSubsystem::Get()->Select({{RailwaySelection::Track, Track.ToString()}});
	FText Error;
	if (!Range.Set(Track, Draft.ToSaved(Track, Ranging->X), Draft.ToSaved(Track, Ranging->Y), Error)) RailwayTrackSelection::Tell(Error);
}

void SRailwayHeightProfile::Tick(const FGeometry& G, const double, const float)
{
	Profile->SetSize(FVector2D(G.GetLocalSize()));
	Profile->Update();
	Profile->Tick();
}

int32 SRailwayHeightProfile::OnPaint(const FPaintArgs&, const FGeometry& G, const FSlateRect&, FSlateWindowElementList& Out, int32 Layer, const FWidgetStyle&, bool) const
{
	using namespace ProfileInk;
	FPen Pen{Out, G, Layer};
	const FVector2D Size(G.GetLocalSize());
	Pen.Box(0, 0, Size.X, Size.Y, Paper);
	const auto& P = *Profile;
	if (!P.Alignment()) return Layer;
	const auto& D = P.Desc();
	const auto& Info = P.Infos();
	const double L = P.Length(), Left = P.Left(), Right = P.Right(), Bottom = P.Bottom();
	const double S0 = FMath::Max(0., P.StationAt(Left)), S1 = FMath::Min(L, P.StationAt(Right));
	const auto InPlot = [&](double Y) { return Y >= -50 && Y <= Bottom; };
	const auto LimitY = [&](double Y) { return FMath::Clamp(Y, -20., Bottom); };

	// Axes
	const double StepS = NiceStep(80 / P.PixelsPerMeter());
	const double Low = P.ToShown(P.HeightAt(Bottom)), High = P.ToShown(P.HeightAt(0)), StepZ = NiceStep((High - Low) / FMath::Max(Bottom / 32, 1.));
	const auto Stations = P.StationBand();
	for (double S = FMath::CeilToDouble(P.StationAt(Left) / StepS) * StepS; S <= P.StationAt(Right); S += StepS)
	{
		const double X = P.X(S);
		Pen.Line(X, 0, X, P.CantBand().Bottom, Grid, 1, 1);
		Pen.Text(Number(S, Decimals(StepS)).ToString() + TEXT(" m"), X + 3, Stations.Top + 2, Ink, 1);
	}
	for (double Z = FMath::CeilToDouble(Low / StepZ) * StepZ; Z <= High; Z += StepZ)
	{
		const double Y = P.Y(P.ToLocal(Z));
		Pen.Line(Left, Y, Right, Y, Grid, 1, 1);
		const FString T = Number(Z, Decimals(StepZ)).ToString();
		Pen.Text(T, Left - 5 - Pen.SizeOf(T).X, Y - 7, Ink, 1);
	}
	for (const double Y : {Bottom, P.GradeBand().Top, P.PlanBand().Top, P.CantBand().Top, P.CantBand().Bottom}) Pen.Line(0, Y, Right, Y, Faint, 1, 1);
	Pen.Text(LOCTEXT("BandGrade", "Gradient").ToString(), 4, P.GradeBand().Top + 3, Faint, 1);
	Pen.Text(LOCTEXT("BandPlan", "Curves").ToString(), 4, (P.PlanBand().Top + P.PlanBand().Bottom) / 2 - 7, Faint, 1);
	Pen.Text(LOCTEXT("BandCant", "Cant mm").ToString(), 4, (P.CantBand().Top + P.CantBand().Bottom) / 2 - 7, Faint, 1);

	if (S1 > S0)
	{
		// Terrain with cut and fill. Every pixel column shows the lowest and highest sample in it, so that nothing gets lost.
		const auto& Heights = P.Terrain().Samples();
		const auto DrawGround = [&](double FRailwayProfileTerrain::FSample::* Which, const FLinearColor& C, float Width)
		{
			TArray<FVector2f> Run;
			const auto Flush = [&] { Pen.Lines(MoveTemp(Run), C, Width, 3); Run.Reset(); };
			const double Step = Heights[1].Station - Heights[0].Station;
			int32 I = FMath::Max(0, FMath::FloorToInt32(S0 / Step) - 1);
			const int32 Last = FMath::Min(Heights.Num() - 1, FMath::CeilToInt32(S1 / Step) + 1);
			const bool bDense = Step * P.PixelsPerMeter() < 0.5;
			while (I <= Last)
			{
				if (!FMath::IsFinite(Heights[I].*Which)) { Flush(); ++I; continue; }
				if (!bDense)
				{
					Run.Emplace(P.X(Heights[I].Station), P.Y(Heights[I].*Which));
					++I;
					continue;
				}
				const double Column = FMath::FloorToDouble(P.X(Heights[I].Station));
				double A = Heights[I].*Which, B = A;
				for (; I <= Last && FMath::IsFinite(Heights[I].*Which) && FMath::FloorToDouble(P.X(Heights[I].Station)) == Column; ++I)
				{
					A = FMath::Min(A, Heights[I].*Which);
					B = FMath::Max(B, Heights[I].*Which);
				}
				Run.Emplace(Column + .25, P.Y(A));
				if (B > A) Run.Emplace(Column + .75, P.Y(B));
			}
			Flush();
		};
		if (Heights.Num() > 1)
		{
			for (double X = FMath::CeilToDouble(P.X(S0) / 5) * 5; X <= P.X(S1); X += 5)
			{
				const double S = P.StationAt(X);
				const auto Z = P.Terrain().At(S);
				if (!Z) continue;
				const double T = P.ElevationAt(S), A = LimitY(P.Y(T)), B = LimitY(P.Y(*Z));
				if (FMath::Abs(A - B) > 1) Pen.Line(X, A, X, B, T > *Z ? Fill : Cut, 1, 2);
			}
			if (URailwayTrackSettings::Get().bProfileSideTerrain)
			{
				DrawGround(&FRailwayProfileTerrain::FSample::Left, SideLine, 1);
				DrawGround(&FRailwayProfileTerrain::FSample::Right, SideLine, 1);
			}
			DrawGround(&FRailwayProfileTerrain::FSample::Centre, GroundLine, 1.5f);
		}

		// Tangents, then the track itself
		const auto FirstPoint = [&](const auto& All, double S) { return size_t(std::max<ptrdiff_t>(0, std::lower_bound(All.begin(), All.end(), S, [](const auto& Q, double V) { return Q.Station < V; }) - All.begin() - 1)); };
		const bool bManyPoints = double(D.Profile.size()) * FMath::Min(1., (S1 - S0) / L) > (Right - Left) / 6;
		if (!bManyPoints)
			for (size_t I = FirstPoint(D.Profile, S0); I + 1 < D.Profile.size() && D.Profile[I].Station <= S1; ++I)
				Pen.Line(P.X(D.Profile[I].Station), P.Y(D.Profile[I].Elevation), P.X(D.Profile[I + 1].Station), P.Y(D.Profile[I + 1].Elevation), FLinearColor(.5f, .55f, .7f, .5f), 1, 4);
		TArray<FVector2D> Rail;
		P.Line(Left, Right, Rail);
		const auto& Draft = FRailwayTrackDraft::Get();
		const auto* Changed = Draft.Find(P.Track());
		TArray<FVector2f> Whole, Part;
		for (const auto& Q : Rail)
		{
			const FVector2f At(P.X(Q.X), P.Y(Q.Y));
			Whole.Add(At);
			if (Changed && Q.X >= Changed->Range.X && Q.X <= Changed->Range.Y) Part.Add(At);
		}
		const bool bWrong = Draft.IsWrong();
		if (Changed)
		{
			// What is saved, for comparison
			TArray<FVector2f> Old;
			const double OldLength = Changed->Before->GetHorizontalLength();
			for (double X = P.X(S0); X <= FMath::Min(Right, P.X(OldLength)); X += 2) Old.Emplace(X, P.Y(Changed->Before->EvaluateElevation(FStation(FMath::Clamp(P.StationAt(X), 0., OldLength))).Value));
			Pen.Lines(MoveTemp(Old), FLinearColor(1, 1, 1, .3f), 1, 4);
		}
		Pen.Lines(MoveTemp(Whole), RailLine, 2, 5);
		if (Changed) Pen.Lines(MoveTemp(Part), bWrong ? WrongLine : Draft.Has(ERailwayIssueSeverity::Warning) ? Cursor : ChangedLine, 3, 6);

		// Points of the heights with their vertical curves
		if (!bManyPoints)
			for (size_t I = FirstPoint(D.Profile, S0); I < D.Profile.size() && D.Profile[I].Station <= S1; ++I)
			{
				const double X = P.X(D.Profile[I].Station), Y = P.Y(D.Profile[I].Elevation);
				if (X < Left - 1) continue;
				if (P.IsSelected(EPoints::Heights, int32(I)) && Info[I].End > Info[I].Begin)
					for (const double S : {Info[I].Begin, Info[I].End}) Pen.Line(P.X(S), LimitY(P.Y(P.ElevationAt(S)) - 8), P.X(S), LimitY(P.Y(P.ElevationAt(S)) + 8), Chosen, 2, 7);
				if (Info[I].Extreme && *Info[I].Extreme >= S0 && *Info[I].Extreme <= S1)
				{
					const double EX = P.X(*Info[I].Extreme), EY = P.Y(Info[I].ExtremeElevation), Up = Info[I].bCrest ? -1 : 1;
					if (InPlot(EY))
					{
						Pen.Lines({FVector2f(EX, EY + Up * 3), FVector2f(EX - 4, EY + Up * 10), FVector2f(EX + 4, EY + Up * 10), FVector2f(EX, EY + Up * 3)}, Ink, 1, 6);
						if (P.PixelsPerMeter() * (Info[I].End - Info[I].Begin) > 60) Pen.Text(FText::Format(Info[I].bCrest ? LOCTEXT("HighPoint", "high {0} m") : LOCTEXT("LowPoint", "low {0} m"), Number(P.ToShown(Info[I].ExtremeElevation), 2)).ToString(), EX + 7, EY + (Up < 0 ? -18 : 6), Ink, 6);
					}
				}
				if (!InPlot(Y)) continue;
				const bool bSelected = P.IsSelected(EPoints::Heights, int32(I));
				Pen.Box(X - 5, Y - 5, 10, 10, bSelected ? Chosen : RailLine, 7);
				Pen.Box(X - 3, Y - 3, 6, 6, bSelected ? FLinearColor::White : Paper, 8);
			}

		// Gradients between the vertical curves
		const auto Grades = P.GradeBand();
		if (!bManyPoints)
			for (size_t I = FirstPoint(D.Profile, S0); I + 1 < D.Profile.size() && D.Profile[I].Station <= S1; ++I)
			{
				const double A = P.X(D.Profile[I].Station), B = P.X(D.Profile[I + 1].Station), G1 = Info[I].GradeAfter;
				Pen.Line(A, Grades.Top, A, Grades.Bottom, Faint, 1, 2);
				Pen.Between(FString::Printf(TEXT("%s %s \u2030"), G1 > 5e-6 ? TEXT("/") : G1 < -5e-6 ? TEXT("\\") : TEXT("-"), *Number(G1 * 1000, 2).ToString()), FMath::Max(A, Left), FMath::Min(B, Right), Grades.Top + 3, Ink, 2);
			}
		else Pen.Between(LOCTEXT("ZoomIn", "zoom in to see and edit the points").ToString(), Left, Right, Grades.Top + 3, Faint, 2);

		// Plan: curvature with the radius, right curves below the line
		const auto Plan = P.PlanBand();
		const double PlanMiddle = (Plan.Top + Plan.Bottom) / 2, PlanHalf = (Plan.Bottom - Plan.Top) / 2 - 4;
		Pen.Line(Left, PlanMiddle, Right, PlanMiddle, Grid, 1, 2);
		double Sharpest = 1e-9;
		for (const auto& E : D.Horizontal) Sharpest = FMath::Max3(Sharpest, FMath::Abs(E.StartCurvature), FMath::Abs(E.EndCurvature));
		TArray<FVector2f> Bend;
		const auto& Edges = P.Borders();
		const size_t E0 = size_t(FMath::Clamp<ptrdiff_t>(std::upper_bound(Edges.begin(), Edges.end(), S0) - Edges.begin() - 1, 0, ptrdiff_t(D.Horizontal.size()) - 1));
		size_t Shown = 0;
		for (size_t I = E0; I < D.Horizontal.size() && Edges[I] <= S1; ++I) ++Shown;
		const size_t Skip = 1 + Shown / 4000;
		for (size_t I = E0; I < D.Horizontal.size() && Edges[I] <= S1; I += Skip)
		{
			const auto& E = D.Horizontal[I];
			const double A = P.X(Edges[I]), B = P.X(Edges[I + 1]);
			Bend.Emplace(A, PlanMiddle + E.StartCurvature / Sharpest * PlanHalf);
			Bend.Emplace(B, PlanMiddle + E.EndCurvature / Sharpest * PlanHalf);
			if (B - A > 24)
			{
				const FString T = E.Type == EHorizontalElementType::Straight ? LOCTEXT("PlanStraight", "straight").ToString() : E.Type == EHorizontalElementType::Clothoid ? LOCTEXT("PlanTransition", "transition").ToString()
					: FText::Format(E.StartCurvature > 0 ? LOCTEXT("PlanRight", "right R {0}") : LOCTEXT("PlanLeft", "left R {0}"), Number(1 / FMath::Abs(E.StartCurvature), 1)).ToString();
				Pen.Between(T, FMath::Max(A, Left), FMath::Min(B, Right), E.StartCurvature + E.EndCurvature > 0 ? Plan.Top + 2 : Plan.Bottom - 16, Ink, 2);
				Pen.Line(A, Plan.Top, A, Plan.Bottom, Grid, 1, 2);
			}
		}
		Pen.Lines(MoveTemp(Bend), Mark, 1.5f, 3);

		// Cant
		Pen.Line(Left, P.CantY(0), Right, P.CantY(0), Grid, 1, 2);
		const double CantPerPixel = P.CantFromY(0) - P.CantFromY(1);
		TArray<FVector2f> Ramp;
		const size_t C0 = D.Cant.empty() ? 0 : FirstPoint(D.Cant, S0);
		const bool bManyCants = double(D.Cant.size()) * FMath::Min(1., (S1 - S0) / L) > (Right - Left) / 6;
		if (D.Cant.empty()) Ramp = {FVector2f(P.X(S0), P.CantY(0)), FVector2f(P.X(S1), P.CantY(0))};
		else
		{
			Ramp.Emplace(P.X(S0), P.CantY(Railway::Edit::CantAt(D.Cant, S0)));
			const size_t CSkip = bManyCants ? 1 + size_t(double(D.Cant.size()) * (S1 - S0) / L / 4000) : 1;
			for (size_t I = C0; I < D.Cant.size() && D.Cant[I].Station <= S1; I += CSkip)
				if (D.Cant[I].Station > S0) Ramp.Emplace(P.X(D.Cant[I].Station), P.CantY(D.Cant[I].Cant));
			Ramp.Emplace(P.X(S1), P.CantY(Railway::Edit::CantAt(D.Cant, S1)));
		}
		Pen.Lines(MoveTemp(Ramp), FLinearColor(.95f, .6f, 1), 1.5f, 3);
		if (!bManyCants)
			for (size_t I = C0; I < D.Cant.size() && D.Cant[I].Station <= S1; ++I)
			{
				const double X = P.X(D.Cant[I].Station), Y = P.CantY(D.Cant[I].Cant);
				if (X < Left - 1) continue;
				const bool bSelected = P.IsSelected(EPoints::Cant, int32(I));
				Pen.Box(X - 4, Y - 4, 8, 8, bSelected ? Chosen : FLinearColor(.95f, .6f, 1), 4);
				if (bSelected || (I == 0 || P.X(D.Cant[I].Station) - P.X(D.Cant[I - 1].Station) > 30)) Pen.Text(Number(D.Cant[I].Cant * 1000, 1).ToString(), X + 6, FMath::Clamp(Y - 14 * (Y > P.CantBand().Top + 14 ? 1 : 0), P.CantBand().Top, P.CantBand().Bottom - 14), Ink, 4);
			}
		(void)CantPerPixel;

		// Range and changes of the construction, in the row of stations
		if (const auto* View = URailwayTrackEditing::Get()->Find(P.Track()); const auto* Stored = View ? View->Stored() : nullptr)
			for (const auto& Change : Stored->VisualChanges)
				if (const double X = P.X(Draft.ToShown(P.Track(), Change.StationMeters)); X >= Left && X <= Right) Pen.Box(X - 1, Stations.Top, 3, Stations.Bottom - Stations.Top, RailLine, 3);
		TOptional<FVector2D> Marked = Ranging;
		if (const auto Range = FRailwayTrackRange::Get().Now(); !Marked && Range && Range->Track == P.Track()) Marked.Emplace(Draft.ToShown(P.Track(), Range->From), Draft.ToShown(P.Track(), Range->To));
		if (Marked)
		{
			const double A = P.X(FMath::Min(Marked->X, Marked->Y)), B = P.X(FMath::Max(Marked->X, Marked->Y)), VisibleA = FMath::Clamp(A, Left, Right), VisibleB = FMath::Clamp(B, Left, Right);
			if (VisibleB > VisibleA) Pen.Box(VisibleA, Stations.Top, VisibleB - VisibleA, Stations.Bottom - Stations.Top, RangeFill, 2);
			for (const double X : {A, B}) if (X >= Left && X <= Right) Pen.Line(X, 0, X, Stations.Bottom, RangeEdge, 1.5f, 7);
			Pen.Between(FText::Format(LOCTEXT("RangeShown", "range {0} to {1} m"), Number(FMath::Min(Marked->X, Marked->Y), 2), Number(FMath::Max(Marked->X, Marked->Y), 2)).ToString(), VisibleA, VisibleB, Stations.Top - 16, RangeEdge, 7);
		}

		// Places shared with the viewport
		const auto Place = [&](const TOptional<FRailwayTrackPlace>& At, const FLinearColor& C)
		{
			if (!At || At->Track != P.Track() || At->Station < S0 || At->Station > S1) return;
			Pen.Line(P.X(At->Station), 0, P.X(At->Station), P.CantBand().Bottom, C, 1, 8);
		};
		Place(Draft.Marked(), Mark);
		Place(Draft.Hover(), Cursor);
	}
	// The part left of the axis covers what was drawn beyond it only with points, so nothing else is needed here.
	return Layer + 9;
}

FReply SRailwayHeightProfile::OnMouseButtonDown(const FGeometry& G, const FPointerEvent& Event)
{
	const FVector2D At(G.AbsoluteToLocal(Event.GetScreenSpacePosition()));
	const auto Mine = SharedThis(this);
	From = At;
	bMoved = false;
	if (Event.GetEffectingButton() == EKeys::LeftMouseButton && !bPanning)
	{
		// First, because a number field that loses the focus writes its value to the points that are selected now.
		FSlateApplication::Get().SetUserFocus(Event.GetUserIndex(), Mine, EFocusCause::Mouse);
		Pressed = Profile->Pick(At);
		Ranging.Reset();
		if (IsInStations(At)) Ranging.Emplace(RangeStation(At.X), RangeStation(At.X));
		// With a modifier the click is only counted on release, and dragging does nothing.
		if (Pressed && (Event.IsControlDown() || Event.IsShiftDown()))
		{
			Profile->Click(Pressed, Event.IsControlDown(), Event.IsShiftDown());
			Pressed.Reset();
			return FReply::Handled().SetUserFocus(Mine, EFocusCause::Mouse);
		}
		return FReply::Handled().CaptureMouse(Mine).SetUserFocus(Mine, EFocusCause::Mouse);
	}
	if ((Event.GetEffectingButton() == EKeys::RightMouseButton || Event.GetEffectingButton() == EKeys::MiddleMouseButton) && !Profile->IsDragging())
	{
		bPanning = true;
		return FReply::Handled().CaptureMouse(Mine).SetUserFocus(Mine, EFocusCause::Mouse);
	}
	return FReply::Handled();
}

FReply SRailwayHeightProfile::OnMouseMove(const FGeometry& G, const FPointerEvent& Event)
{
	const FVector2D At(G.AbsoluteToLocal(Event.GetScreenSpacePosition()));
	auto& Draft = FRailwayTrackDraft::Get();
	if (bPanning)
	{
		Profile->Pan(FVector2D(Event.GetCursorDelta()) / G.Scale);
		return FReply::Handled();
	}
	const double S = Profile->StationAt(At.X);
	Draft.SetHover(Profile->Alignment() && At.X >= Profile->Left() && S >= 0 && S <= Profile->Length() ? FRailwayTrackPlace{Profile->Track(), S} : TOptional<FRailwayTrackPlace>());
	bOverStations = IsInStations(At);
	if (HasMouseCapture() && Ranging)
	{
		bMoved |= FVector2D::Distance(From, At) > 3;
		if (bMoved) Ranging->Y = RangeStation(FMath::Clamp(At.X, Profile->Left(), Profile->Right()));
		return FReply::Handled();
	}
	if (!HasMouseCapture() || !Pressed) return FReply::Handled();
	if (!bMoved && FVector2D::Distance(From, At) <= 3) return FReply::Handled();
	if (!bMoved && !Profile->BeginDrag(*Pressed, From)) return FReply::Handled();
	bMoved = true;
	FText Shown; // the draft shows it as well
	Profile->DragTo(At, Event.IsShiftDown(), Shown);
	return FReply::Handled();
}

FReply SRailwayHeightProfile::OnMouseButtonUp(const FGeometry& G, const FPointerEvent& Event)
{
	const FVector2D At(G.AbsoluteToLocal(Event.GetScreenSpacePosition()));
	if (bPanning && (Event.GetEffectingButton() == EKeys::RightMouseButton || Event.GetEffectingButton() == EKeys::MiddleMouseButton))
	{
		bPanning = false;
		return FReply::Handled().ReleaseMouseCapture();
	}
	if (Event.GetEffectingButton() != EKeys::LeftMouseButton || !HasMouseCapture()) return FReply::Handled();
	if (bMoved && Ranging) SetRange();
	else if (bMoved) Profile->EndDrag(true);
	else
	{
		Profile->Click(Pressed, false, false);
		const double S = Profile->StationAt(At.X);
		if (Profile->Alignment() && S >= 0 && S <= Profile->Length()) FRailwayTrackDraft::Get().SetMarked(FRailwayTrackPlace{Profile->Track(), Profile->SelectedStation().Get(S)});
	}
	Pressed.Reset();
	Ranging.Reset();
	bMoved = false;
	return FReply::Handled().ReleaseMouseCapture();
}

FReply SRailwayHeightProfile::OnMouseButtonDoubleClick(const FGeometry& G, const FPointerEvent& Event)
{
	if (Event.GetEffectingButton() != EKeys::LeftMouseButton) return FReply::Unhandled();
	const FVector2D At(G.AbsoluteToLocal(Event.GetScreenSpacePosition()));
	const double S = Profile->StationAt(At.X), Fine = Profile->PixelsPerMeter() > 2 ? 0.1 : 1;
	if (Profile->Pick(At) || S <= 0 || S >= Profile->Length()) return FReply::Handled();
	FText Error;
	const bool bCant = At.Y >= Profile->CantBand().Top;
	if (bCant || At.Y < Profile->Bottom())
		if (!Profile->Insert(bCant ? EPoints::Cant : EPoints::Heights, FMath::GridSnap(S, Fine), {}, Error)) RailwayTrackSelection::Tell(Error);
	return FReply::Handled();
}

FReply SRailwayHeightProfile::OnMouseWheel(const FGeometry& G, const FPointerEvent& Event)
{
	if (Profile->IsDragging()) return FReply::Handled();
	Profile->Zoom(G.AbsoluteToLocal(Event.GetScreenSpacePosition()).X, FMath::Pow(1.25, double(Event.GetWheelDelta())));
	return FReply::Handled();
}

FReply SRailwayHeightProfile::OnKeyDown(const FGeometry&, const FKeyEvent& Event)
{
	auto& Draft = FRailwayTrackDraft::Get();
	FText Error;
	const FKey Key = Event.GetKey();
	if (Key == EKeys::Escape)
	{
		if (Profile->IsDragging() || (Ranging && bMoved))
		{
			Profile->EndDrag(false);
			Pressed.Reset();
			Ranging.Reset();
			bMoved = false;
			return FReply::Handled().ReleaseMouseCapture();
		}
		if (!Draft.Cancel()) Profile->Click({}, false, false);
		return FReply::Handled();
	}
	if (Key == EKeys::Enter && !Profile->IsDragging())
	{
		if (Draft.IsActive() && !Draft.Apply(Error)) RailwayTrackSelection::Tell(Error);
		return FReply::Handled();
	}
	if (Key == EKeys::Delete && !Profile->IsDragging())
	{
		// Always handled: Delete must not reach the level editor and remove an actor.
		if (!Profile->Selected().IsEmpty() && !Profile->DeleteSelected(Error)) RailwayTrackSelection::Tell(Error);
		return FReply::Handled();
	}
	if (Key == EKeys::F && !Profile->IsDragging())
	{
		Profile->Fit();
		return FReply::Handled();
	}
	return FReply::Unhandled();
}

void SRailwayHeightProfile::OnMouseLeave(const FPointerEvent& Event)
{
	SLeafWidget::OnMouseLeave(Event);
	bOverStations = false;
	if (!HasMouseCapture()) FRailwayTrackDraft::Get().SetHover({});
}

void SRailwayHeightProfile::OnMouseCaptureLost(const FCaptureLostEvent& Event)
{
	SLeafWidget::OnMouseCaptureLost(Event);
	Profile->EndDrag(false);
	Pressed.Reset();
	Ranging.Reset();
	bMoved = bPanning = false;
}

FCursorReply SRailwayHeightProfile::OnCursorQuery(const FGeometry& G, const FPointerEvent& Event) const
{
	if (bPanning) return FCursorReply::Cursor(EMouseCursor::GrabHandClosed);
	if ((Ranging && bMoved) || (!Profile->IsDragging() && IsInStations(FVector2D(G.AbsoluteToLocal(Event.GetScreenSpacePosition()))))) return FCursorReply::Cursor(EMouseCursor::ResizeLeftRight);
	return FCursorReply::Cursor(Profile->IsDragging() || Profile->Pick(FVector2D(G.AbsoluteToLocal(Event.GetScreenSpacePosition()))) ? EMouseCursor::CardinalCross : EMouseCursor::Crosshairs);
}

namespace
{
using FProfileRef = TSharedRef<FRailwayHeightProfile>;

/** A number that is empty while nothing fits. Refused values disappear again and the reason is shown. */
TSharedRef<SWidget> Entry(FName Tag, const FText& Label, const FText& Tip, TFunction<TOptional<double>()> Get, TFunction<bool(double, FText&)> Set, TFunction<bool()> Shown, int32 Digits = 3, TAttribute<bool> Enabled = true, const FText& Empty = LOCTEXT("SeveralValues", "several"))
{
	const double Step = FMath::Pow(10., -Digits);
	return SNew(SHorizontalBox).Visibility(RailwayUi::When(MoveTemp(Shown))).IsEnabled(Enabled).ToolTipText(Tip)
		+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 4, 0)[SNew(STextBlock).Text(Label)]
		+ SHorizontalBox::Slot().AutoWidth()
		[
			SNew(SNumericEntryBox<double>).Tag(Tag).MinDesiredValueWidth(64).UndeterminedString(Empty).MaxFractionalDigits(Digits)
			.Value_Lambda([Get, Step] { const auto V = Get(); return V ? TOptional<double>(FMath::GridSnap(*V, Step)) : TOptional<double>(); })
			.OnValueCommitted_Lambda([Get, Set, Step](double Value, ETextCommit::Type How)
			{
				if (How == ETextCommit::OnCleared) return;
				if (const auto V = Get(); V && FMath::Abs(FMath::GridSnap(*V, Step) - Value) < Step * 0.01) return; // only left the field
				FText Error;
				if (!Set(Value, Error) && !Error.IsEmpty()) RailwayTrackSelection::Tell(Error);
			})
		];
}

FText Reading(const FRailwayHeightProfile& P)
{
	const auto& Draft = FRailwayTrackDraft::Get();
	const auto& Place = Draft.Hover() && Draft.Hover()->Track == P.Track() ? Draft.Hover() : Draft.Marked();
	if (!P.Alignment() || !Place || Place->Track != P.Track()) return LOCTEXT("ProfileHelp", "Click: select   Drag: move   Double-click: new point   Drag in the row of stations: range   Wheel: zoom   Right mouse: pan   F: whole track");
	const double S = FMath::Clamp(Place->Station, 0., P.Length());
	const auto F = P.Alignment()->EvaluateTrackFrame(FStation(S)).Value;
	const auto Vertical = std::find_if(P.Infos().begin(), P.Infos().end(), [S](const auto& I) { return I.Radius > 0 && S >= I.Begin && S <= I.End; });
	const double K = P.Alignment()->EvaluateCurvature(FStation(S)).Value.Horizontal;
	TArray<FText> Parts{FText::Format(LOCTEXT("ReadStation", "{0} m"), Number(S, 2)), FText::Format(LOCTEXT("ReadHeight", "height {0} m"), Number(P.ToShown(F.ReferencePoint.Z), 3)), FText::Format(LOCTEXT("ReadGrade", "{0} per mille"), Number(F.Grade * 1000, 2))};
	if (Vertical != P.Infos().end()) Parts.Add(FText::Format(LOCTEXT("ReadVertical", "vertical radius {0} m"), Number(Vertical->Radius, 0)));
	if (FMath::Abs(K) > 1e-7) Parts.Add(FText::Format(K > 0 ? LOCTEXT("ReadRight", "right R {0} m") : LOCTEXT("ReadLeft", "left R {0} m"), Number(1 / FMath::Abs(K), 1)));
	Parts.Add(FText::Format(LOCTEXT("ReadCant", "cant {0} mm"), Number(F.Cant.Height * 1000, 1)));
	if (const auto Z = P.Terrain().At(S))
	{
		const double Above = F.ReferencePoint.Z - *Z;
		Parts.Add(FText::Format(Above >= 0 ? LOCTEXT("ReadFill", "terrain {0} m, {1} m below the track") : LOCTEXT("ReadCut", "terrain {0} m, {1} m above the track"), Number(P.ToShown(*Z), 2), Number(FMath::Abs(Above), 2)));
	}
	else if (!P.Terrain().Samples().IsEmpty() && !P.Terrain().IsBusy()) Parts.Add(LOCTEXT("ReadGap", "no terrain data here"));
	return FText::Join(INVTEXT("   "), Parts);
}

FText GroundState(const FRailwayHeightProfile& P)
{
	if (!P.Alignment() || !URailwayTrackSettings::Get().bProfileTerrain) return {};
	if (P.HasSeveralManifests()) return LOCTEXT("GroundSeveral", "Several sets of elevation data belong to this route. Delete the ones that are out of date.");
	if (!P.HasTerrainData()) return LOCTEXT("GroundNone", "This route has no checked elevation data. Use Import Geodata in the menu Route of the toolbar.");
	if (P.Terrain().IsBusy()) return LOCTEXT("GroundBusy", "Reading elevation data...");
	if (!P.Terrain().Problem().IsEmpty()) return FText::FromString(P.Terrain().Problem());
	const double Missing = P.Terrain().Missing();
	return Missing > 1 ? FText::Format(LOCTEXT("GroundGaps", "No elevation data along {0} m of this track."), Number(Missing, 0)) : FText();
}

TSharedRef<SWidget> Check(FName Tag, const FText& Text, const FText& Tip, bool URailwayTrackSettings::* Which)
{
	return SNew(SCheckBox).Tag(Tag).ToolTipText(Tip)
		.IsChecked_Lambda([Which] { return URailwayTrackSettings::Get().*Which ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
		.OnCheckStateChanged_Lambda([Which](ECheckBoxState State)
		{
			URailwayTrackSettings::Get().*Which = State == ECheckBoxState::Checked;
			URailwayTrackSettings::Get().SaveConfig();
			URailwayTrackSettings::Get().Changed();
		})
		[SNew(STextBlock).Text(Text)];
}
}

TSharedRef<SWidget> RailwayTrackPanels::MakeHeightProfile()
{
	const FProfileRef P = MakeShared<FRailwayHeightProfile>();
	const auto Only = [P](EPoints Kind, int32 Least, int32 Most) { return [=] { return P->Kind() == Kind && P->Selected().Num() >= Least && P->Selected().Num() <= Most; }; };
	const auto Slot = []
	{
		auto New = SWrapBox::Slot();
		New.VAlign(VAlign_Center);
		return New;
	};
	const auto Run = [](TFunction<bool(FText&)> What)
	{
		return [What = MoveTemp(What)]
		{
			FText Error;
			if (!What(Error)) RailwayTrackSelection::Tell(Error);
		};
	};
	const auto Marked = [P]() -> TOptional<double>
	{
		const auto& M = FRailwayTrackDraft::Get().Marked();
		return M && M->Track == P->Track() ? M->Station : TOptional<double>();
	};
	const TAttribute<bool> HasMark = TAttribute<bool>::CreateLambda([Marked] { return Marked().IsSet(); });
	const auto Chosen = SNew(STextBlock).Tag(TEXT("Profile.Selected")).AutoWrapText(true).Text_Lambda([P]
		{
			const int32 N = P->Selected().Num();
			if (N == 0) return LOCTEXT("NoPoint2", "No point selected. Click a point in the profile to change its height, or double-click for a new one.");
			return P->Kind() == EPoints::Heights ? FText::Format(LOCTEXT("HeightPoints", "{0} height {0}|plural(one=point,other=points)"), N) : FText::Format(LOCTEXT("CantPoints", "{0} cant {0}|plural(one=point,other=points)"), N);
		});
	const TSharedRef<SWrapBox> Numbers = SNew(SWrapBox).UseAllottedSize(true).InnerSlotPadding(FVector2D(10, 4))
		+ Slot()[Entry(TEXT("Profile.Station"), LOCTEXT("PointStation", "Station (m)"), LOCTEXT("PointStationTip", "From the start of the track."), [P] { return P->SelectedStation(); }, [P](double V, FText& E) { return P->SetStation(V, E); }, [P] { return P->Selected().Num() == 1; }, 4)]
		+ Slot()[Entry(TEXT("Profile.Height"), LOCTEXT("PointHeight", "Height (m)"), LOCTEXT("PointHeightTip", "Height of the point where the two gradients meet. A vertical curve lies below or above it."), [P] { return P->SelectedValue(); }, [P](double V, FText& E) { return P->SetValue(V, E); }, [P] { return P->Selected().IsEmpty() || (P->Kind() == EPoints::Heights && P->Selected().Num() == 1); }, 4, TAttribute<bool>::CreateLambda([P] { return !P->Selected().IsEmpty(); }), LOCTEXT("NoValue", "select a point"))]
		+ Slot()[Entry(TEXT("Profile.GradeBefore"), LOCTEXT("PointBefore", "Before (per mille)"), LOCTEXT("PointBeforeTip", "Gradient from the point before. A new value changes the height of this point."), [P] { const auto G = P->SelectedGrade(true); return G ? TOptional<double>(*G * 1000) : G; }, [P](double V, FText& E) { return P->SetGrade(true, V / 1000, E); }, [P] { return P->SelectedGrade(true).IsSet(); }, 4)]
		+ Slot()[Entry(TEXT("Profile.GradeAfter"), LOCTEXT("PointAfter", "After (per mille)"), LOCTEXT("PointAfterTip", "Gradient to the next point. A new value changes the height of the next point."), [P] { const auto G = P->SelectedGrade(false); return G ? TOptional<double>(*G * 1000) : G; }, [P](double V, FText& E) { return P->SetGrade(false, V / 1000, E); }, [P] { return P->SelectedGrade(false).IsSet(); }, 4)]
		+ Slot()[Entry(TEXT("Profile.Between"), LOCTEXT("PointBetween", "Gradient Between (per mille)"), LOCTEXT("PointBetweenTip", "From the first to the last selected point. A new value makes this gradient constant; points in between are removed."), [P] { const auto G = P->GradeBetween(); return G ? TOptional<double>(*G * 1000) : G; }, [P](double V, FText& E) { return P->SetGradeBetween(V / 1000, E); }, Only(EPoints::Heights, 2, MAX_int32), 4)]
		+ Slot()[RailwayUi::Button(TEXT("Profile.Constant"), LOCTEXT("Constant", "Constant Gradient"), Run([P](FText& E) { return P->SetGradeBetween({}, E); }), false, LOCTEXT("ConstantTip", "One gradient from the first to the last selected point. Both keep their height."), TAttribute<bool>::CreateLambda(Only(EPoints::Heights, 2, MAX_int32)))]
		+ Slot()[Entry(TEXT("Profile.Raise"), LOCTEXT("PointRaise", "Raise By (m)"), LOCTEXT("PointRaiseTip", "Moves all selected points up, or down with a negative value."), [] { return TOptional<double>(0); }, [P](double V, FText& E) { return P->Raise(V, E); }, Only(EPoints::Heights, 2, MAX_int32))]
		+ Slot()[Entry(TEXT("Profile.Curve"), LOCTEXT("PointCurve", "Vertical Curve (m)"), LOCTEXT("PointCurveTip", "Length of the vertical curve, along the station."), [P] { return P->SelectedCurve(false); }, [P](double V, FText& E) { return P->SetCurves(V, {}, E); }, Only(EPoints::Heights, 1, MAX_int32))]
		+ Slot()[Entry(TEXT("Profile.Radius"), LOCTEXT("PointRadius", "Vertical Curve Radius (m)"), LOCTEXT("PointRadiusTip", "Radius of the parabola at its vertex: length divided by the change of gradient."), [P] { return P->SelectedCurve(true); }, [P](double V, FText& E) { return P->SetCurves({}, V, E); }, Only(EPoints::Heights, 1, MAX_int32), 2)]
		+ Slot()[Entry(TEXT("Profile.Cant"), LOCTEXT("PointCant", "Cant (mm)"), LOCTEXT("PointCantTip", "Positive raises the left rail, negative the right one. Linear between the points."), [P] { const auto C = P->SelectedValue(); return C ? TOptional<double>(*C * 1000) : C; }, [P](double V, FText& E) { return P->SetValue(V / 1000, E); }, Only(EPoints::Cant, 1, MAX_int32))]
		+ Slot()[RailwayUi::Button(TEXT("Profile.Delete"), LOCTEXT("PointDelete", "Delete Points"), Run([P](FText& E) { return P->DeleteSelected(E); }), false, LOCTEXT("PointDeleteTip2", "Remove the selected points. The ends of the track stay. (Del)"), TAttribute<bool>::CreateLambda([P] { return !P->Selected().IsEmpty(); }))]
		+ Slot()[RailwayUi::Button(TEXT("Profile.AddHeight"), LOCTEXT("AddHeight", "Add Height Point"), Run([P, Marked](FText& E) { return P->Insert(EPoints::Heights, Marked().Get(0), {}, E); }), false, LOCTEXT("AddHeightTip", "At the marked place. The profile keeps its shape until the point is moved. (Double-click in the profile)"), HasMark)]
		+ Slot()[RailwayUi::Button(TEXT("Profile.AddCant"), LOCTEXT("AddCant", "Add Cant Point"), Run([P, Marked](FText& E) { return P->Insert(EPoints::Cant, Marked().Get(0), {}, E); }), false, LOCTEXT("AddCantTip", "At the marked place. (Double-click in the cant band)"), HasMark)]
		+ Slot()[Entry(TEXT("Profile.NewCurve"), LOCTEXT("ProfileNewCurve", "New Curves (m)"), LOCTEXT("ProfileNewCurveTip", "Length of the vertical curve at new points. It becomes shorter where there is less room."), [] { return TOptional<double>(URailwayTrackSettings::Get().NewVerticalCurveMeters); }, [](double V, FText& E)
		{
			if (!(V >= 0.01) || !FMath::IsFinite(V)) { E = LOCTEXT("NewCurveRange", "New Curves: enter a length of at least 0.01 m."); return false; }
			URailwayTrackSettings::Get().NewVerticalCurveMeters = V;
			URailwayTrackSettings::Get().SaveConfig();
			return true;
		}, [] { return true; }, 2)];

	const auto Group = [](FName Tag, const FText& Title, bool URailwayTrackSettings::* Open, const TSharedRef<SWidget>& Content)
	{
		return SNew(SExpandableArea).Tag(Tag).InitiallyCollapsed(!(URailwayTrackSettings::Get().*Open)).Padding(FMargin(6, 4))
			.OnAreaExpansionChanged_Lambda([Open](bool bOpen) { URailwayTrackSettings::Get().*Open = bOpen; URailwayTrackSettings::Get().SaveConfig(); })
			.HeaderContent()[SNew(STextBlock).Text(Title).Font(FAppStyle::GetFontStyle("BoldFont"))]
			.BodyContent()[Content];
	};
	// Wide and low, as docked below the viewport: the controls are beside the drawing, so that it gets the whole height.
	const auto Controls = SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().Padding(6, 4)
		[
			SNew(STextBlock).Tag(TEXT("Profile.Track")).AutoWrapText(true).Font(FAppStyle::GetFontStyle("BoldFont")).Text_Lambda([P]
			{
				const auto* View = URailwayTrackEditing::Get()->Find(P->Track());
				return View && View->Stored() ? FText::Format(LOCTEXT("ProfileOf", "{0}: Selected Point"), View->Stored()->DisplayName) : LOCTEXT("ProfilePoint", "Selected Point");
			})
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(6, 0, 6, 4)[Chosen]
		+ SVerticalBox::Slot().AutoHeight().Padding(6, 0, 6, 6)[Numbers];
	const TSharedRef<SWidget> View = SNew(SWrapBox).UseAllottedSize(true).InnerSlotPadding(FVector2D(10, 4))
		+ Slot()[RailwayUi::Button(TEXT("Profile.Fit"), LOCTEXT("ProfileFit", "Whole Track"), [P] { P->Fit(); }, false, LOCTEXT("ProfileFitTip2", "Show the track from start to end with all heights. (F in the profile)"))]
		+ Slot()[Entry(TEXT("Profile.Exaggeration"), LOCTEXT("ProfileScale2", "Vertical Exaggeration (x)"), LOCTEXT("ProfileScaleTip2", "How much heights are stretched against lengths in the drawing. 1 is true to scale. Whole Track uses less if the heights would not fit.\nOnly the drawing changes, not the track."), [P] { return TOptional<double>(P->Exaggeration()); }, [P](double V, FText& E)
		{
			if (!(V >= 0.1 && V <= 1000)) { E = LOCTEXT("ExaggerationRange", "Vertical Exaggeration: enter a value from 0.1 to 1000."); return false; }
			URailwayTrackSettings::Get().VerticalExaggeration = V;
			URailwayTrackSettings::Get().SaveConfig();
			P->SetExaggeration(URailwayTrackSettings::Get().VerticalExaggeration);
			return true;
		}, [] { return true; }, 2)]
		+ Slot()[Check(TEXT("Profile.Terrain"), LOCTEXT("ProfileTerrain", "Terrain"), LOCTEXT("ProfileTerrainTip", "Checked elevation data of this route below the track, with cut and fill. For information only; the Landscape is not changed."), &URailwayTrackSettings::bProfileTerrain)]
		+ Slot()[Check(TEXT("Profile.Sides"), LOCTEXT("ProfileSides", "Beside the Track"), LOCTEXT("ProfileSidesTip", "Terrain on both sides as thin lines."), &URailwayTrackSettings::bProfileSideTerrain)]
		+ Slot()[Entry(TEXT("Profile.SideDistance"), LOCTEXT("ProfileSide", "Distance (m)"), LOCTEXT("ProfileSideTip", "From the centre of the track to each side."), [] { return TOptional<double>(URailwayTrackSettings::Get().ProfileSideMeters); }, [](double V, FText& E)
		{
			if (!(V >= 0.5 && V <= 100)) { E = LOCTEXT("SideRange", "Distance beside the track: enter a value from 0.5 to 100 m."); return false; }
			URailwayTrackSettings::Get().ProfileSideMeters = V;
			URailwayTrackSettings::Get().SaveConfig();
			return true;
		}, [] { return URailwayTrackSettings::Get().bProfileSideTerrain; }, 1)];
	const auto Limit = [](FName Tag, const FText& Label, const FText& Tip, double URailwayTrackSettings::* Which, double Least)
	{
		return Entry(Tag, Label, Tip, [Which, Least] { const double V = URailwayTrackSettings::Get().*Which; return V > Least ? TOptional<double>(V) : TOptional<double>(); }, [Which, Least, Label](double V, FText& E)
		{
			if (!FMath::IsFinite(V) || !(V > Least)) { E = FText::Format(LOCTEXT("LimitRange", "{0}: enter a value larger than {1}."), Label, Number(Least, 0)); return false; }
			URailwayTrackSettings::Get().*Which = V;
			URailwayTrackSettings::Get().SaveConfig();
			return true;
		}, [] { return true; }, 2);
	};
	const TSharedRef<SWidget> Suggest = SNew(SWrapBox).UseAllottedSize(true).InnerSlotPadding(FVector2D(10, 4))
		+ Slot()[Limit(TEXT("Profile.SuggestGrade"), LOCTEXT("SuggestGrade2", "Maximum Gradient (per mille)"), LOCTEXT("SuggestGradeTip", "No suggested gradient is steeper. Use the limit of your railway; there is no default."), &URailwayTrackSettings::SuggestGradePerMille, 0)]
		+ Slot()[Limit(TEXT("Profile.SuggestRadius"), LOCTEXT("SuggestRadius2", "Vertical Curve Radius (m)"), LOCTEXT("SuggestRadiusTip", "Of all suggested vertical curves. There is no default."), &URailwayTrackSettings::SuggestRadiusMeters, 0)]
		+ Slot()[Limit(TEXT("Profile.SuggestAbove"), LOCTEXT("SuggestAbove2", "Distance to Terrain (m)"), LOCTEXT("SuggestAboveTip", "Wanted height of the top of rail above the terrain. May be negative."), &URailwayTrackSettings::SuggestAboveMeters, -1e6)]
		+ Slot()[RailwayUi::Button(TEXT("Profile.Suggest"), LOCTEXT("Suggest", "Suggest"), Run([P](FText& E) { return P->Suggest(E); }), false, LOCTEXT("SuggestTip2", "Fits the track to the terrain; the Landscape is not changed. Shows a preview between the first and the last selected height point, or for the whole track. Both ends keep their height. Nothing changes before Apply."),
			TAttribute<bool>::CreateLambda([P] { return P->Alignment() != nullptr; }))]; // what is missing is said on a click
	Controls->AddSlot().AutoHeight().Padding(2)[Group(TEXT("Profile.GroupSuggest"), LOCTEXT("SuggestTitle", "Heights from Terrain"), &URailwayTrackSettings::bProfileShowSuggest, Suggest)];
	Controls->AddSlot().AutoHeight().Padding(2)[Group(TEXT("Profile.GroupView"), LOCTEXT("ViewTitle", "View"), &URailwayTrackSettings::bProfileShowView, View)];
	return RailwayUi::KeepDelete(SNew(SSplitter)
		+ SSplitter::Slot().Value(.26f)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight().Padding(2)[MakeDraft(true)] // does not scroll away
			+ SVerticalBox::Slot().FillHeight(1)[SNew(SScrollBox).Tag(TEXT("Profile.Controls")) + SScrollBox::Slot()[Controls]]
		]
		+ SSplitter::Slot().Value(.74f)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().FillHeight(1).Padding(2)
			[RailwayUi::AtLeast(TEXT("Profile.Scroll"), SNew(SRailwayHeightProfile, P).Tag(TEXT("Profile.View")), [] { return SRailwayHeightProfile::LeastHeight; })]
			+ SVerticalBox::Slot().AutoHeight().Padding(4, 1)
			[
				SNew(SWrapBox).UseAllottedSize(true).InnerSlotPadding(FVector2D(16, 0))
				+ Slot()[SNew(STextBlock).Tag(TEXT("Profile.Reading")).WrapTextAt_Lambda([P] { return float(P->Right()); }).Text_Lambda([P] { return Reading(*P); })]
				+ Slot()[SNew(STextBlock).Tag(TEXT("Profile.Ground")).ColorAndOpacity(FSlateColor::UseSubduedForeground()).Text_Lambda([P] { return GroundState(*P); })]
			]
		], Run([P](FText& E) { return P->IsDragging() || P->Selected().IsEmpty() || P->DeleteSelected(E); }));
}

#undef LOCTEXT_NAMESPACE
