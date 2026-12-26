#include "RailwayTrackLaying.h"
#include "Editor.h"
#include "RailwayEditorSubsystem.h"
#include "RailwayTrackSettings.h"
#include "RailwayVisualDefinitions.h"

#define LOCTEXT_NAMESPACE "RailwayEditor"

using namespace Railway::Track;
using namespace Railway::Edit;
using enum ERailwayIssueSeverity;

namespace
{
const URailwayTrackSettings& Set() { return URailwayTrackSettings::Get(); }
FText Number(double Value, int32 Digits) { return FText::FromString(FString::Printf(TEXT("%.*f"), Digits, Value)); }
FVector ToVector(const FEnd& E) { return FVector(E.Position.X, E.Position.Y, E.Elevation); }
FText SideWord(double Curvature) { return Curvature < 0 ? LOCTEXT("LeftWord", "left") : LOCTEXT("RightWord", "right"); }
constexpr double GaugeDepth = 0.014; // m below the top of rail, where the gauge is measured
}

FRailwayTrackLaying::FRailwayTrackLaying(URailwayTrackEditing& InEditing) : Editing(InEditing)
{
	Tracks = Editing.OnTracksChanged.AddRaw(this, &FRailwayTrackLaying::OnTracksChanged);
	auto& S = URailwayTrackSettings::Get();
	// A height of another route would put the first track far below or above the ground.
	const auto* Context = URailwayEditorSubsystem::Get()->Context();
	const FName Route = Context && Context->Route.IsValid() ? Context->Route->DefinitionId : NAME_None;
	if (const auto Height = Editing.ToAbsolute(FVector::ZeroVector); Height && S.ElevationRoute != Route)
	{
		S.ElevationMeters = *Height;
		S.ElevationRoute = Route;
		S.Changed();
	}
	Settings = S.OnChanged.AddRaw(this, &FRailwayTrackLaying::OnSettingsChanged);
}

FRailwayTrackLaying::~FRailwayTrackLaying()
{
	Editing.OnTracksChanged.Remove(Tracks);
	URailwayTrackSettings::Get().OnChanged.Remove(Settings);
}

FText FRailwayTrackLaying::NameOf(FName Track) const
{
	const auto* View = Editing.Find(Track);
	const auto* Stored = View ? View->Stored() : nullptr;
	return Stored ? Stored->DisplayName : FText::FromName(Track);
}

TArray<FName> FRailwayTrackLaying::TrackIds() const
{
	TArray<FName> Ids;
	for (const auto& Line : Lines)
		if (!Line.Track.IsNone()) Ids.Add(Line.Track);
	return Ids;
}

TArray<double> FRailwayTrackLaying::Offsets() const
{
	TArray<double> Result{0};
	if (!Set().bParallel) return Result;
	for (int32 I = 1; I <= Set().ParallelCount; ++I)
	{
		if (Set().ParallelSide != ERailwayParallelSide::Left) Result.Add(I * Set().ParallelSpacingMeters);
		if (Set().ParallelSide != ERailwayParallelSide::Right) Result.Add(-I * Set().ParallelSpacingMeters);
	}
	return Result;
}

void FRailwayTrackLaying::SetTarget(const FRay& World)
{
	// A turn of the wheel reports the same place again; its message stays until the mouse moves.
	if (!Ray || !Ray->Origin.Equals(World.Origin, 1e-3) || !Ray->Direction.Equals(World.Direction, 1e-9)) Notice = {};
	Ray = World;
	Plan.Reset();
	Refresh();
}

void FRailwayTrackLaying::SetTarget(const FVector2D& InPlan)
{
	Ray.Reset();
	Plan = InPlan;
	Notice = {};
	Refresh();
}

/** Plan position under the mouse and the track end that holds it. */
void FRailwayTrackLaying::FindTarget()
{
	Held.Reset();
	HeldOf = 0;
	if (Ray)
	{
		Plan.Reset();
		if (Set().bSnapToTerrain)
			if (const auto Hit = Editing.GroundUnder(*Ray)) Plan = FVector2D(*Hit);
		if (const auto World = Editing.RouteToWorld(); !Plan && World)
		{
			// Without terrain the mouse moves in the plane of the last height.
			const double Z = Lines.IsEmpty() ? Editing.ToLocalHeight(FVector2D::ZeroVector, Set().ElevationMeters + Set().ElevationOffsetMeters).Get(0) : Lines[0].End.Elevation;
			const FVector O = World->InverseTransformPosition(Ray->Origin) / 100, D = World->InverseTransformVectorNoScale(Ray->Direction);
			if (const double T = (Z - O.Z) / D.Z; FMath::Abs(D.Z) > 1e-6 && T > 0 && T < 2e4) Plan = FVector2D(O + D * T);
		}
	}
	if (!Set().bSnapEndpoint) return;
	TOptional<FVector2D> Own;
	if (!Lines.IsEmpty()) Own = FVector2D(Lines[0].End.Position.X, Lines[0].End.Position.Y);
	// Track above the ground: what the user points at counts, not the ground behind it.
	if (Ray)
		if (const auto Hit = Editing.Pick(*Ray, 0.02); Hit && Hit->Distance <= Set().SnapDistanceMeters)
		{
			const auto* View = Editing.Find(Hit->Track);
			const bool bEnd = Hit->Station * 2 > View->Track->GetHorizontalLength();
			if ((bEnd ? View->Track->GetHorizontalLength() - Hit->Station : Hit->Station) <= Set().SnapDistanceMeters)
			{
				const auto Place = View->EndAt(bEnd ? ERailwayTrackEnd::End : ERailwayTrackEnd::Start).Position;
				Held = Editing.NearestEnd(FVector2D(Place.X, Place.Y), 1e-3, &HeldOf, Own.GetPtrOrNull());
			}
		}
	if (!Held && Plan) Held = Editing.NearestEnd(*Plan, Set().SnapDistanceMeters, &HeldOf, Own.GetPtrOrNull());
	if (Held && !Plan)
	{
		const auto Place = Editing.Find(Held->Track)->EndAt(Held->End).Position;
		Plan = FVector2D(Place.X, Place.Y);
	}
}

void FRailwayTrackLaying::Refresh()
{
	if (bBusy) return;
	Editing.Tracks(); // notices undo and other changes first, which may end the chain
	Now = {};
	FText WhyNot;
	if (!Editing.CanEdit(WhyNot)) return;
	FindTarget();
	if (!Plan) return;
	Now.bShown = Now.bValid = true;
	if (Lines.IsEmpty()) PreviewStart();
	else PreviewSegment();
	if (!Notice.IsEmpty()) Now.Say(Info, Notice);
	if (HeldOf > 1) Now.Say(Info, FText::Format(LOCTEXT("ManyEnds", "{0} track ends are close to each other. The nearest one is used; a free end wins over a connected one."), HeldOf));
}

bool FRailwayTrackLaying::HeightAt(const FVector2D& Place, double& Z, FRailwayLayPreview& Out) const
{
	// Gradient Lock sets the height of segments, not of a start.
	if (Set().bSnapToTerrain)
	{
		const auto State = Editing.Ground(Place, Z);
		if (State == ERailwayGround::NotLoaded) Out.Say(Error, LOCTEXT("GroundNotLoaded", "The terrain is not loaded here, so its height is unknown. Load the region in the World Partition window, or switch off Snap to Terrain."));
		else if (State == ERailwayGround::None) Out.Say(Error, LOCTEXT("GroundNone", "There is no terrain here. Switch off Snap to Terrain to use Elevation or Gradient."));
		Out.bHeight = State == ERailwayGround::Ok;
		Z += Set().ElevationOffsetMeters;
		return State == ERailwayGround::Ok;
	}
	const auto Height = Editing.ToLocalHeight(Place, Set().ElevationMeters + Set().ElevationOffsetMeters);
	if (Height) Z = *Height;
	else Out.bHeight = false, Out.Say(Error, LOCTEXT("NoHeight", "The height cannot be converted. Check the geo reference of the route."));
	return Height.IsSet();
}

double FRailwayTrackLaying::GaugeOfSettings() const
{
	const auto* Context = URailwayEditorSubsystem::Get()->Context();
	return !Set().bGaugeFromRoute ? Set().GaugeMillimeters / 1000 : Context && Context->Route.IsValid() ? Context->Route->DefaultGaugeMeters : 0;
}

/** Until the first segment is confirmed, direction, gauge and parallels of the start follow the settings. Its height stays. */
void FRailwayTrackLaying::OnSettingsChanged()
{
	if (bBusy) return;
	if (!Lines.IsEmpty() && StartPlan && Lines[0].Track.IsNone() && !StartedAt)
	{
		const auto Before = Lines;
		const auto GaugeBefore = Gauge;
		const TOptional<FVector2D> PlanBefore = Plan;
		const auto HeldBefore = Held;
		FRailwayLayPreview Out;
		Out.bValid = true;
		TArray<FLine> Begin;
		bool bDirection, bGrade;
		Held.Reset();
		Plan = StartPlan;
		if (StartAt(Out, Begin, bDirection, bGrade, false))
		{
			for (auto& Line : Begin) Line.End.Elevation = Before[0].End.Elevation;
			Lines = MoveTemp(Begin);
			bHasDirection = bDirection;
			bHasGrade = bGrade;
			GaugeSetting = GaugeOfSettings();
			if (Lines.Num() == 1) Group.Invalidate();
			else if (!Group.IsValid()) Group = FGuid::NewGuid();
		}
		else Gauge = GaugeBefore; // the reason is named by the preview or at the next start
		Plan = PlanBefore;
		Held = HeldBefore;
	}
	Refresh();
}

bool FRailwayTrackLaying::GaugeOf(FTrackGaugeDesc& Out, FRailwayLayPreview& Say) const
{
	const double Value = GaugeOfSettings();
	if (Value <= 0)
	{
		Say.Say(Error, LOCTEXT("NoGauge", "The route has no default gauge. Switch off Gauge of Route and enter the gauge, or set the default gauge in the route."));
		return false;
	}
	double Width;
	FText Warn;
	const FText Why = Editing.CheckVisualAgain(Set().Visual, Value, GaugeDepth, 0, Width, Warn);
	if (!Why.IsEmpty()) Say.Say(Error, Why);
	else if (!Warn.IsEmpty()) Say.Say(Warning, Warn);
	Out = {Value, Width, GaugeDepth};
	return Why.IsEmpty();
}

/** Lines that would begin at the mouse. bAdopt: a click; the settings take over the values of the track that continues. */
bool FRailwayTrackLaying::StartAt(FRailwayLayPreview& Out, TArray<FLine>& OutLines, bool& bDirection, bool& bGrade, bool bAdopt)
{
	auto& S = URailwayTrackSettings::Get();
	const auto Distances = Offsets();
	OutLines.SetNum(Distances.Num());
	for (int32 I = 0; I < Distances.Num(); ++I) OutLines[I].Offset = Distances[I];
	bDirection = bGrade = false;
	FEnd& End = OutLines[0].End;
	if (Held)
	{
		const auto* View = Editing.Find(Held->Track);
		const auto* Stored = View->Stored();
		if (Editing.ConnectionAt(*Held) && Set().Connect != ERailwayConnectMode::None)
		{
			Out.Say(Error, FText::Format(LOCTEXT("StartUsed", "This end of '{0}' is already connected. Branches need a turnout, which is planned for Build 009."), Stored->DisplayName));
			End = View->Leaving(Held->End);
			return false;
		}
		const FEnd Leaving = View->Leaving(Held->End);
		bDirection = S.bSnapDirection;
		bGrade = bDirection && S.bSnapGradient;
		End = {Leaving.Position, 0, 0, Leaving.Elevation, 0, 0};
		if (bDirection) End = {Leaving.Position, Leaving.Heading, Leaving.Curvature, Leaving.Elevation, bGrade ? Leaving.Grade : 0, Leaving.Cant};
		Gauge = {View->Data.GaugeMeters, View->Data.CantReferenceWidthMeters, View->Data.GaugeMeasurementDepthMeters};
		const auto Continues = [&](const FRailwayTrackEnd& E) { return bDirection && bGrade && S.Connect == ERailwayConnectMode::Auto && E.End == ERailwayTrackEnd::End && !Editing.ConnectionAt(E); };
		if (Continues(*Held)) OutLines[0].Track = Held->Track;
		// Parallels that end beside it go on as well.
		for (int32 I = 1; I < OutLines.Num(); ++I)
		{
			auto& Line = OutLines[I];
			if (!bDirection) continue;
			Line.End = Beside(End, Line.Offset);
			const auto Next = Editing.NearestEnd(FVector2D(Line.End.Position.X, Line.End.Position.Y), 1e-2);
			const auto* Other = Next && Continues(*Next) ? Editing.Find(Next->Track) : nullptr;
			if (!Other || FMath::Abs(Other->Data.GaugeMeters - Gauge.Gauge) > 1e-6) continue;
			// Parallels of different length reach the same height with slightly different gradients.
			const FFit Fit = Compare(Other->Leaving(Next->End), Reverse(Line.End));
			if (Fit.Distance > 1e-3 || Fit.Height > 1e-3 || Fit.Heading > 1e-6 || Fit.Curvature > 1e-9 || Fit.Grade > 5e-3 || Fit.Cant > 1e-6) continue;
			Line.Track = Next->Track;
			Line.End = Other->Leaving(Next->End);
		}
		Out.Snaps.Add(FText::Format(LOCTEXT("SnapEnd", "Endpoint of '{0}'"), Stored->DisplayName));
		if (S.bSnapDirection) Out.Snaps.Add(LOCTEXT("SnapDirection", "Direction"));
		if (bGrade) Out.Snaps.Add(LOCTEXT("SnapGradient", "Gradient"));
		Out.Snap = Held;
		if (OutLines[0].Track.IsNone() && !bDirection) Out.Say(Info, LOCTEXT("StartFree", "Track Direction is off, so the new track will not continue in the direction of this end."));
		if (bAdopt)
		{
			S.Visual = Stored->Visual;
			if (bGrade && !S.bGradientLock) S.GradientPermille = Leaving.Grade * 1000;
		}
	}
	else
	{
		FVector2D Place = *Plan;
		if (S.bSnapGrid && S.GridMeters > 0)
		{
			Place = FVector2D(FMath::GridSnap(Place.X, S.GridMeters), FMath::GridSnap(Place.Y, S.GridMeters));
			Out.Snaps.Add(LOCTEXT("SnapGrid", "Grid"));
		}
		End.Position = {Place.X, Place.Y};
		const bool bHeight = HeightAt(Place, End.Elevation, Out);
		if (bHeight && S.bSnapToTerrain) Out.Snaps.Add(LOCTEXT("SnapTerrain", "Terrain"));
		if (!GaugeOf(Gauge, Out) || !bHeight) return false;
		if (S.bStartDirection)
		{
			const auto* Context = URailwayEditorSubsystem::Get()->Context();
			const double North = Context && Context->Geo.IsValid() ? Context->Geo->HeadingRadians : 0;
			End.Heading = WrapAngle(FMath::DegreesToRadians(S.StartDirectionDegrees) - North);
			bDirection = true;
			for (int32 I = 1; I < OutLines.Num(); ++I) OutLines[I].End = Beside(End, OutLines[I].Offset);
		}
	}
	return Out.bValid;
}

void FRailwayTrackLaying::PreviewStart()
{
	TArray<FLine> Begin;
	bool bDirection, bGrade;
	StartAt(Now, Begin, bDirection, bGrade, false);
	Now.From = Now.To = ToVector(Begin[0].End);
	if (!Held && !Now.bValid)
	{
		// The place of an invalid start is still shown, at the height of the plane.
		double Z = 0;
		if (Editing.Ground(FVector2D(Now.From), Z) != ERailwayGround::Ok) Z = Editing.ToLocalHeight(FVector2D(Now.From), Set().ElevationMeters).Get(0);
		Now.From.Z = Now.To.Z = Z;
	}
}

void FRailwayTrackLaying::PreviewSegment()
{
	const auto& S = Set();
	FPlanRequest Q;
	Q.Start = Lines[0].End;
	Q.bHasDirection = bHasDirection;
	Q.Mode = static_cast<EMode>(S.Geometry);
	Q.Target = {Plan->X, Plan->Y};
	if (S.LengthMode == ERailwayLayLength::Length) Q.Length = S.LengthMeters;
	if (S.LengthMode == ERailwayLayLength::Angle && S.Geometry == ERailwayLayGeometry::Curve) Q.Angle = FMath::DegreesToRadians(S.ArcAngleDegrees);
	Q.Radius = S.RadiusMeters;
	Q.bRadiusFromTarget = S.RadiusMode == ERailwayLayRadius::Mouse;
	Q.Side = static_cast<ESide>(S.Side);
	Q.bToStraight = S.bTransitionToStraight;
	Q.bAutoTransitions = S.bAutoTransitions;
	Q.TransitionLength = S.TransitionMeters;
	if (S.bSnapGrid) Q.LengthStep = S.GridMeters;

	TOptional<FEnd> Join;
	if (Held)
	{
		const auto* View = Editing.Find(Held->Track);
		// Into the other track: the opposite of leaving it.
		const FEnd Into = Reverse(View->Leaving(Held->End));
		Q.Target = Into.Position;
		Q.LengthStep = 0;
		const FText Name = View->Stored()->DisplayName;
		Now.Snap = Held;
		Now.Snaps.Add(FText::Format(LOCTEXT("SnapEnd", "Endpoint of '{0}'"), Name));
		if (Editing.ConnectionAt(*Held) && S.Connect != ERailwayConnectMode::None)
			Now.Say(Error, FText::Format(LOCTEXT("JoinUsed", "This end of '{0}' is already connected. Branches need a turnout, which is planned for Build 009."), Name));
		if (FMath::Abs(View->Data.GaugeMeters - Gauge.Gauge) > 1e-6)
			Now.Say(S.Connect == ERailwayConnectMode::None ? Warning : Error, FText::Format(LOCTEXT("JoinGauge", "'{0}' has a gauge of {1} mm, the new track has {2} mm."), Name, Number(View->Data.GaugeMeters * 1000, 0), Number(Gauge.Gauge * 1000, 0)));
		if (S.bSnapDirection)
		{
			Join = Into;
			Q.Join = Into;
			Now.Snaps.Add(LOCTEXT("SnapDirection", "Direction"));
			if (S.bSnapGradient) Now.Snaps.Add(LOCTEXT("SnapGradient", "Gradient"));
		}
		else Now.Say(Info, LOCTEXT("JoinFree", "Track Direction is off: only the position of the end is used, and a connection needs the same direction."));
	}
	else if (S.bSnapGrid) Now.Snaps.Add(LOCTEXT("SnapGridLength", "Grid (length)"));

	FPart Part = MakePlan(Q);
	Now.From = ToVector(Q.Start);
	Now.To = FVector(Q.Target.X, Q.Target.Y, Q.Start.Elevation);
	if (Part.IsValid())
	{
		FHeightRequest H;
		H.bHasGrade = bHasGrade;
		H.VerticalRadius = S.VerticalRadiusMeters;
		bool bHeight = true;
		if (S.bGradientLock) H.EndGrade = S.GradientPermille / 1000;
		else if (Held)
		{
			const FEnd Into = Reverse(Editing.Find(Held->Track)->Leaving(Held->End));
			H.EndElevation = Into.Elevation;
			if (Join && S.bSnapGradient) H.EndGrade = Into.Grade;
		}
		else if (S.bSnapToTerrain || S.HeightMode == ERailwayLayHeight::Elevation)
		{
			double Z = 0;
			bHeight = HeightAt({Part.End.Position.X, Part.End.Position.Y}, Z, Now);
			H.EndElevation = Z;
			if (S.bSnapToTerrain && bHeight) Now.Snaps.Add(LOCTEXT("SnapTerrain", "Terrain"));
		}
		else H.EndGrade = S.GradientPermille / 1000;
		if (S.bGradientLock)
		{
			Now.Snaps.Add(LOCTEXT("SnapLock", "Gradient Lock"));
			if (S.bSnapToTerrain) Now.Say(Info, LOCTEXT("LockWins", "Gradient Lock is on, so the terrain does not set the height."));
		}
		// Only the height at the end is given by the terrain. If every segment ended with the gradient that happens to remain, the
		// gradients would swing up from segment to segment. So it ends with the mean slope of the ground there, or with its own mean
		// slope; the remaining gradient is the last choice.
		if (bHeight && bHasGrade && H.EndElevation && !H.EndGrade && S.bSnapToTerrain && !S.bGradientLock && !Held)
		{
			TArray<double> Grades;
			const double Half = Part.Length / 2, Mean = (*H.EndElevation - Part.Start.Elevation) / Part.Length;
			const FVector2D At(Part.End.Position.X, Part.End.Position.Y), Along(FMath::Cos(Part.End.Heading), FMath::Sin(Part.End.Heading));
			if (double A, B; Editing.Ground(At - Along * Half, A) == ERailwayGround::Ok && Editing.Ground(At + Along * Half, B) == ERailwayGround::Ok)
			{
				const double Ground = (B - A) / (2 * Half);
				Grades = {Ground, (Ground + Mean) / 2};
			}
			Grades.Add(Mean);
			for (const double Grade : Grades)
			{
				FPart Try = Part;
				FHeightRequest Q2 = H;
				Q2.EndGrade = Grade;
				MakeProfile(Try, Q2);
				if (!Try.IsValid()) continue;
				H = Q2;
				break;
			}
		}
		if (bHeight) MakeProfile(Part, H);
		if (S.bGradientLock && Held && Part.IsValid())
		{
			const FEnd Into = Reverse(Editing.Find(Held->Track)->Leaving(Held->End));
			if (const double Off = Part.End.Elevation - Into.Elevation; FMath::Abs(Off) > 1e-6) Part.Issues.push_back({EIssue::LockAtJoin, true, Off, 0});
			else if (Join && S.bSnapGradient && FMath::Abs(Part.End.Grade - Into.Grade) > 1e-9) Part.Issues.push_back({EIssue::LockAtJoin, true, 0, Into.Grade - Part.End.Grade});
		}
		MakeCant(Part, S.CantMillimeters / 1000, Join ? std::optional<double>(Join->Cant) : std::nullopt);
	}
	for (const auto& Issue : Part.Issues) Explain(Issue);
	Now.Parts.Add(Part);
	const auto Parallels = Offsets();
	if (Part.IsValid() && Now.bValid)
		for (int32 I = 1; I < Lines.Num(); ++I)
		{
			// A free first straight gets its direction only now.
			const FEnd Begin = bHasDirection ? Lines[I].End : Beside(Part.Start, Lines[I].Offset);
			auto Side = MakeParallel(Part, Begin, Lines[I].Offset, bHasGrade, S.VerticalRadiusMeters, I);
			for (const auto& Issue : Side.Issues) Explain(Issue);
			Now.Parts.Add(MoveTemp(Side));
		}
	if (Parallels.Num() != Lines.Num() || [&] { for (int32 I = 0; I < Lines.Num(); ++I) if (Parallels[I] != Lines[I].Offset) return true; return false; }())
		Now.Say(Info, LOCTEXT("ParallelLater", "Changed parallel settings take effect with the next track. Finish this one first."));

	if (GaugeOfSettings() != GaugeSetting)
		Now.Say(Info, LOCTEXT("GaugeLater", "The changed gauge takes effect with the next track. Finish this one first."));
	const auto* Goes = Editing.Find(Lines[0].Track);
	if (!Goes || !Goes->Stored() || Goes->Stored()->Visual != S.Visual)
	{
		// This part begins a new track, so its construction has to fit.
		double Width;
		FText Warn;
		const FText Why = Editing.CheckVisualAgain(S.Visual, Gauge.Gauge, Gauge.GaugeMeasurementDepth, Part.Start.Cant != 0 ? Gauge.CantReferenceWidth : 0, Width, Warn);
		if (!Why.IsEmpty()) Now.Say(Error, Why);
		else if (!Warn.IsEmpty()) Now.Say(Warning, Warn);
	}

	// The same builder as for saved track, so that a green preview can always be confirmed.
	std::shared_ptr<const FTrackAlignment> Reference;
	for (int32 I = 0; I < Now.Parts.Num(); ++I)
	{
		const auto& P = Now.Parts[I];
		if (P.Elements.empty()) continue;
		FPart Drawn = P;
		if (Drawn.Profile.empty()) Drawn.Profile = {{0, Drawn.Start.Elevation}, {Drawn.Length, Drawn.Start.Elevation}};
		if (Drawn.Cant.empty() || Drawn.Cant.back().Station != Drawn.Length) Drawn.Cant = {{0, 0}, {Drawn.Length, 0}};
		int32 Id = 0;
		FTrackBuildReport Report;
		const auto Track = FTrackAlignmentBuilder::Build(ToDesc(Drawn, Gauge, ECantPivot::Centerline, [&Id] { return FTrackElementId{1, uint64(++Id)}; }), {}, Report);
		if (!Track)
		{
			if (Now.bValid)
			{
				FString Why;
				for (const auto& Issue : Report.Issues)
					if (Issue.Severity == ETrackIssueSeverity::Error) { Why = UTF8_TO_TCHAR(Issue.Field.c_str()); break; }
				Now.Say(Error, FText::Format(LOCTEXT("PartBuild", "This segment cannot be built: {0}."), FText::FromString(Why)));
			}
			continue;
		}
		if (I == 0) Reference = Track;
		std::vector<FStation> At;
		Track->SampleStations(FStation(0), FStation(Track->GetHorizontalLength()), 0.02, 10, At);
		auto& Curve = Now.Curves.AddDefaulted_GetRef();
		for (const auto Station : At)
		{
			const auto Add = [](TArray<FVector>& To, const FTrackVec3& V) { To.Emplace(V.X, V.Y, V.Z); };
			Add(Curve.Centre, Track->EvaluateReferencePosition(Station).Value);
			Add(Curve.Left, Track->EvaluateLeftRail(Station).Value);
			Add(Curve.Right, Track->EvaluateRightRail(Station).Value);
		}
		if (I > 0 && Reference && P.Bounds.size() == Now.Parts[0].Bounds.size())
			for (size_t E = 0; E < P.Bounds.size(); ++E)
			{
				const auto& Main = Now.Parts[0].Bounds;
				const double A0 = E ? Main[E - 1] : 0, B0 = E ? P.Bounds[E - 1] : 0;
				for (int32 J = 1; J < 8; ++J)
				{
					const double T = J / 8.;
					const double A = Reference->EvaluateElevation(FStation(FMath::Lerp(A0, Main[E], T))).Value, B = Track->EvaluateElevation(FStation(FMath::Lerp(B0, P.Bounds[E], T))).Value;
					Now.HeightDifference = FMath::Max(Now.HeightDifference, FMath::Abs(A - B));
				}
			}
	}
	if (Now.HeightDifference > 0.02)
		Now.Say(Warning, FText::Format(LOCTEXT("ParallelHeights", "Between the ends, the parallel tracks differ by up to {0} m in height, because their lengths differ. At the end of the segment all heights are equal."), Number(Now.HeightDifference, 2)));

	// A start or end that touches another track without fitting is no error, but the user should know.
	if (Now.bValid && Part.IsValid() && S.Connect != ERailwayConnectMode::None)
	{
		const auto Tell = [&](const FRailwayTrackEnd& Other, const FEnd& Mine)
		{
			const FFit Fit = Compare(Editing.Find(Other.Track)->Leaving(Other.End), Mine);
			if (!Fit.IsContinuous()) Now.Say(Warning, FText::Format(LOCTEXT("WillNotConnect", "The track will touch '{0}' but not be connected: direction, height, gradient or cant differ."), NameOf(Other.Track)));
			else if (Fit.HasCurvatureStep() && Part.Issues.empty()) Now.Say(Warning, FText::Format(LOCTEXT("WillStep", "The curvature changes suddenly at the connection with '{0}'."), NameOf(Other.Track)));
		};
		if (StartedAt && Lines[0].Track.IsNone() && Editing.Find(StartedAt->Track) && Editing.Find(StartedAt->Track)->Track) Tell(*StartedAt, Part.Start);
		if (Held) Tell(*Held, Reverse(Part.End));
	}
}

void FRailwayTrackLaying::Explain(const FIssue& I)
{
	FText Text;
	switch (I.Code)
	{
	case EIssue::NeedsDirection: Text = LOCTEXT("IssueDirection", "A new track has no direction yet. Begin with a straight, switch on Set Start Direction, or start at the end of a track."); break;
	case EIssue::TooShort: Text = LOCTEXT("IssueShort", "The segment is too short. Move the mouse further ahead."); break;
	case EIssue::Behind: Text = LOCTEXT("IssueBehind", "The mouse is behind the end of the track. Move it ahead."); break;
	case EIssue::NoSide: Text = LOCTEXT("IssueSide", "The mouse is in line with the track. Move it to the left or right, or choose a side."); break;
	case EIssue::Radius: Text = FText::Format(LOCTEXT("IssueRadius", "A radius of {0} m is not possible. The smallest one is {1} m."), Number(I.Value, 2), Number(I.Limit, 0)); break;
	case EIssue::Transition: Text = LOCTEXT("IssueTransition", "The transition length must be greater than zero. Switch off Automatic Transition Curves to work without them."); break;
	case EIssue::SameCurvature: Text = LOCTEXT("IssueSame", "The track already has the curvature with which the transition would end. Change Radius, Side or the end of the transition."); break;
	case EIssue::Contradiction: Text = LOCTEXT("IssueContradiction", "The end of the other track sets the length. Set Length Mode to 'To Mouse' to reach it."); break;
	case EIssue::FullCircle: Text = LOCTEXT("IssueCircle", "The curve would be longer than a full circle. Use a smaller length or a larger radius."); break;
	case EIssue::NoRadius: Text = LOCTEXT("IssueNoRadius", "No curve with this start leads to the mouse. Move the mouse, shorten the transition or use a fixed radius."); break;
	case EIssue::JoinNotInLine: Text = FText::Format(LOCTEXT("IssueLine", "A straight does not reach this end: it is {0} m beside the line. Use a curve."), Number(I.Value, 3)); break;
	case EIssue::JoinOpposite: Text = LOCTEXT("IssueOpposite", "The end points the opposite way. One curve cannot reach it; lay a curve first."); break;
	case EIssue::JoinBehind: Text = LOCTEXT("IssueJoinBehind", "The end cannot be reached in the direction of travel. Lay a curve or straight first."); break;
	case EIssue::JoinNoSpace: Text = LOCTEXT("IssueSpace", "There is not enough space up to this end. Use a smaller radius, shorter transitions, or Radius 'Through Mouse' for the largest one that fits."); break;
	case EIssue::JoinTransition: Text = FText::Format(LOCTEXT("IssueJoinTransition", "The curve would be only {0} m long, which is too short for the transitions. Use a larger radius or shorter transitions."), Number(I.Limit, 1)); break;
	case EIssue::JoinShift: Text = FText::Format(LOCTEXT("IssueShift", "A sideways shift of {0} m is not possible with this radius and these transitions. Change one of them."), Number(I.Value, 3)); break;
	case EIssue::JoinMode: Text = LOCTEXT("IssueJoinMode", "A single transition cannot reach the end of another track. Use a curve; its transitions are added."); break;
	case EIssue::JoinSide: Text = I.Value < 0 ? LOCTEXT("IssueSideLeft", "This end needs a curve to the left, but Side is set to Right.") : LOCTEXT("IssueSideRight", "This end needs a curve to the right, but Side is set to Left."); break;
	case EIssue::GradeTooShort: Text = FText::Format(LOCTEXT("IssueVertical", "The vertical curve needs {0} m, but the segment is {1} m long. Use a longer segment or a smaller vertical curve radius."), Number(I.Value, 1), Number(I.Limit, 1)); break;
	case EIssue::HeightNotReachable:
		{
			const auto Absolute = [this](double Z) { return Editing.ToAbsolute(FVector(*Plan, Z)).Get(Z); };
			Text = FText::Format(LOCTEXT("IssueHeight", "The end height of {0} m cannot be reached; {1} m would be the limit here. Use a longer segment, a smaller vertical curve radius or another height."), Number(Absolute(I.Value), 2), Number(Absolute(I.Limit), 2));
			break;
		}
	case EIssue::GradeLimit: Text = FText::Format(LOCTEXT("IssueGrade", "A gradient of {0} per mille is not possible in RailwaySDK. Use another height or a longer segment."), Number(I.Value * 1000, 0)); break;
	case EIssue::CantNeedsTransition: Text = FText::Format(LOCTEXT("IssueCant", "The cant changes from {0} mm to {1} mm, which needs a transition curve. Switch on Automatic Transition Curves or keep the cant."), Number(I.Value * 1000, 0), Number(I.Limit * 1000, 0)); break;
	case EIssue::CantAtJoin: Text = FText::Format(LOCTEXT("IssueCantJoin", "The cant at the end is {0} mm, but the other track has {1} mm. Change Cant or use transitions."), Number(I.Value * 1000, 0), Number(I.Limit * 1000, 0)); break;
	case EIssue::LockAtJoin: Text = LOCTEXT("IssueLock", "With the locked gradient, the track does not meet the height or gradient of the other end. Switch off Gradient Lock or change the gradient."); break;
	case EIssue::ParallelRadius: Text = FText::Format(LOCTEXT("IssueParallel", "Parallel track {0} would get a radius of {1} m. Use a larger radius or a smaller track spacing."), I.Track, Number(I.Value, 2)); break;
	case EIssue::ParallelAccuracy: Text = FText::Format(LOCTEXT("IssueAccuracy", "The transition of parallel track {0} would leave the parallel by more than {1} mm. Use a longer radius or a shorter transition."), I.Track, Number(I.Limit * 1000, 1)); break;
	case EIssue::ParallelGrade: Text = FText::Format(LOCTEXT("IssueParallelGrade", "there is no room for its second vertical curve, so its gradient at the end differs by {0} per mille. Use a longer segment or a smaller vertical curve radius."), Number(I.Value * 1000, 2)); break;
	case EIssue::CurvatureJump: Text = LOCTEXT("IssueJump", "The curvature changes suddenly. Automatic Transition Curves avoid this."); break;
	default: Text = LOCTEXT("IssueBuild", "This segment cannot be calculated. Change the values."); break;
	}
	if (I.Track > 0 && I.Code != EIssue::ParallelRadius && I.Code != EIssue::ParallelAccuracy) Text = FText::Format(LOCTEXT("IssueOfTrack", "Parallel track {0}: {1}"), I.Track, Text);
	Now.Say(I.bError ? Error : Warning, Text);
}

bool FRailwayTrackLaying::Click(FText& Error)
{
	if (!Editing.CanEdit(Error)) return false;
	Refresh();
	if (!Now.bShown || !Now.bValid)
	{
		const auto* Why = Now.Messages.FindByPredicate([](const auto& M) { return M.Severity == ERailwayIssueSeverity::Error; });
		Error = Why ? Why->Text : LOCTEXT("NoTarget", "Move the mouse over the terrain or the track plane.");
		return false;
	}
	if (Lines.IsEmpty())
	{
		TArray<FLine> Begin;
		{
			TGuardValue Guard(bBusy, true);
			if (!StartAt(Now, Begin, bHasDirection, bHasGrade, true)) return false;
			URailwayTrackSettings::Get().Changed();
		}
		Lines = MoveTemp(Begin);
		StartedAt = Held;
		StartPlan = Plan;
		GaugeSetting = GaugeOfSettings();
		Group.Invalidate();
		if (Lines.Num() > 1)
		{
			const auto* View = Held ? Editing.Find(Held->Track) : nullptr;
			const FGuid Known = View && !Lines[0].Track.IsNone() ? View->Stored()->ParallelGroup : FGuid();
			Group = Known.IsValid() ? Known : FGuid::NewGuid();
		}
		Refresh();
		return true;
	}
	FRailwayTrackCommit Commit;
	Commit.ParallelGroup = Group;
	Commit.Gauge = Gauge;
	Commit.Visual = Set().Visual;
	Commit.bConnect = Set().Connect == ERailwayConnectMode::Auto;
	bool bNew = false;
	for (int32 I = 0; I < Lines.Num(); ++I)
	{
		FName Extend = Lines[I].Track;
		// Another construction begins a new track, which is connected with the old one.
		if (const auto* View = Editing.Find(Extend); View && View->Stored()->Visual != Set().Visual) Extend = NAME_None;
		bNew |= Extend.IsNone();
		Commit.Lines.Add({Extend, Now.Parts[I], Lines[I].Offset});
	}
	if (bNew)
	{
		double Width;
		FText Warn;
		const bool bChain = Now.Parts[0].Start.Cant != 0; // the reference width belongs to the cant that goes on
		Error = Editing.CheckVisualAgain(Set().Visual, Gauge.Gauge, Gauge.GaugeMeasurementDepth, bChain ? Gauge.CantReferenceWidth : 0, Width, Warn);
		if (!Error.IsEmpty()) return false;
		Commit.Gauge.CantReferenceWidth = Gauge.CantReferenceWidth = Width;
	}
	bool bJoined = Held.IsSet();
	{
		TGuardValue Guard(bBusy, true);
		if (!Editing.Commit(Commit, Error)) return false;
	}
	TSet<FName> Ids;
	for (int32 I = 0; I < Lines.Num(); ++I)
	{
		Lines[I].Track = Commit.Lines[I].Id;
		Lines[I].End = Editing.Find(Lines[I].Track)->EndAt(ERailwayTrackEnd::End);
		Ids.Add(Lines[I].Track);
	}
	bHasDirection = bHasGrade = true;
	StartedAt.Reset();
	Pairs = Set().Connect == ERailwayConnectMode::Manual ? Editing.OpenPairs(Ids) : TArray<TPair<FRailwayTrackEnd, FRailwayTrackEnd>>();
	AfterCommit();
	// The end of another track is the end of this one, also if it was met without the snap.
	for (const auto& Line : Lines) bJoined |= Editing.ConnectionAt({Line.Track}) != nullptr;
	if (bJoined) Lines.Reset();
	Refresh();
	return true;
}

/** Values that did not set the height follow the track, so that switching between them never causes a jump. */
void FRailwayTrackLaying::AfterCommit()
{
	auto& S = URailwayTrackSettings::Get();
	const FEnd& End = Lines[0].End;
	TGuardValue Guard(bBusy, true);
	const bool bElevation = !S.bGradientLock && !S.bSnapToTerrain && S.HeightMode == ERailwayLayHeight::Elevation;
	const bool bGradient = S.bGradientLock || (!S.bSnapToTerrain && S.HeightMode == ERailwayLayHeight::Gradient);
	if (!bGradient) S.GradientPermille = End.Grade * 1000;
	if (const auto Height = Editing.ToAbsolute(ToVector(End)); Height && !bElevation) S.ElevationMeters = *Height - S.ElevationOffsetMeters;
	S.Changed();
}

bool FRailwayTrackLaying::Cancel()
{
	const bool bHad = IsActive();
	Lines.Reset();
	StartedAt.Reset();
	Notice = {};
	Refresh();
	return bHad;
}

bool FRailwayTrackLaying::Finish()
{
	const auto Ids = TrackIds();
	const bool bHad = Cancel();
	TArray<FRailwaySelectionItem> Items;
	for (const FName Id : Ids) Items.Add({RailwaySelection::Track, Id.ToString()});
	if (!Items.IsEmpty())
	{
		URailwayEditorSubsystem::Get()->Refresh(); // the outline does not know the new tracks yet
		URailwayEditorSubsystem::Get()->Select(Items);
	}
	return bHad;
}

/** Undo, redo or a change elsewhere: go on from where the tracks end now. */
void FRailwayTrackLaying::OnTracksChanged()
{
	if (bBusy) return;
	const auto Exists = [this](const FRailwayTrackEnd& E) { return Editing.Find(E.Track) && Editing.Find(E.Track)->Track; };
	Pairs.RemoveAll([&](const auto& P) { return !Exists(P.Key) || !Exists(P.Value) || Editing.ConnectionAt(P.Key) || Editing.ConnectionAt(P.Value); });
	bool bGone = StartedAt && !Exists(*StartedAt);
	for (auto& Line : Lines)
		if (!Line.Track.IsNone())
		{
			bGone |= !Exists({Line.Track});
			if (!bGone) Line.End = Editing.Find(Line.Track)->EndAt(ERailwayTrackEnd::End);
		}
	// The parallels of a chain end beside each other. If only one of them was changed, they do not belong together any more.
	if (!bGone && !TrackIds().IsEmpty())
		for (int32 I = 1; I < Lines.Num(); ++I)
			if (Length(Lines[I].End.Position - Beside(Lines[0].End, Lines[I].Offset).Position) > 1e-3) bGone = true;
	for (const FName Id : TrackIds()) bGone |= Editing.ConnectionAt({Id}) != nullptr;
	if (bGone)
	{
		Lines.Reset();
		StartedAt.Reset();
	}
	Refresh();
}

bool FRailwayTrackLaying::ConnectOffered(FText& Error)
{
	const auto Now2 = Pairs;
	if (!Editing.Connect(Now2, Error)) return false;
	Pairs.Reset();
	return true;
}

void FRailwayTrackLaying::AdjustRadius(double Steps)
{
	auto& S = URailwayTrackSettings::Get();
	if (S.RadiusMode == ERailwayLayRadius::Mouse && !Now.Parts.IsEmpty())
		for (const auto& E : Now.Parts[0].Elements)
			if (E.Type == EHorizontalElementType::Arc) S.RadiusMeters = 1 / FMath::Abs(E.StartCurvature);
	S.RadiusMode = ERailwayLayRadius::Fixed;
	S.RadiusMeters = FMath::Clamp(S.RadiusMeters + Steps * S.RadiusStep, 1., 1e5);
	Notice = {};
	S.Changed();
}

void FRailwayTrackLaying::AdjustGradient(double Steps)
{
	auto& S = URailwayTrackSettings::Get();
	S.GradientPermille = FMath::Clamp(S.GradientPermille + Steps * S.GradientStep, -499., 499.);
	Notice = {};
	if (!S.bGradientLock && S.bSnapToTerrain) Notice = LOCTEXT("WheelTerrain", "The terrain sets the height. Switch off Snap to Terrain or use Gradient Lock to lay with a gradient.");
	else if (!S.bGradientLock && S.HeightMode == ERailwayLayHeight::Elevation)
	{
		S.HeightMode = ERailwayLayHeight::Gradient;
		Notice = LOCTEXT("WheelToGradient", "Height From is now Gradient.");
	}
	S.Changed();
}

void FRailwayTrackLaying::AdjustElevation(double Steps)
{
	auto& S = URailwayTrackSettings::Get();
	Notice = {};
	if (S.bGradientLock && IsActive()) Notice = LOCTEXT("WheelLock", "Gradient Lock is on. Switch it off to set a height.");
	else if (S.bSnapToTerrain && !S.bGradientLock) S.ElevationOffsetMeters += Steps * S.ElevationStep;
	else
	{
		if (IsActive() && S.HeightMode == ERailwayLayHeight::Gradient)
		{
			// Go on from the height that the preview has now.
			if (!Now.Parts.IsEmpty() && Now.Parts[0].IsValid())
				if (const auto Height = Editing.ToAbsolute(ToVector(Now.Parts[0].End))) S.ElevationMeters = *Height - S.ElevationOffsetMeters;
			S.HeightMode = ERailwayLayHeight::Elevation;
			Notice = LOCTEXT("WheelToElevation", "Height From is now Elevation.");
		}
		S.ElevationMeters += Steps * S.ElevationStep;
	}
	S.Changed();
}

FText FRailwayTrackLaying::Summary() const
{
	if (!Now.bShown) return IsActive() ? LOCTEXT("StateMove", "Move the mouse over the level.") : LOCTEXT("StateStart", "Click to set the start of a track.");
	if (!Now.bValid) return LOCTEXT("StateInvalid", "INVALID - a click does nothing");
	if (!IsActive()) return LOCTEXT("StateStartOk", "Click to start here");
	return Now.HasWarnings() ? LOCTEXT("StateWarning", "OK with warnings - click to confirm") : LOCTEXT("StateOk", "OK - click to confirm");
}

TArray<TPair<FText, FText>> FRailwayTrackLaying::Values() const
{
	TArray<TPair<FText, FText>> Rows;
	const auto Add = [&Rows](const FText& Name, const FText& Value) { Rows.Emplace(Name, Value); };
	const auto Height = [this](const FVector& Local) { const auto H = Editing.ToAbsolute(Local); return H ? Number(*H, 2) : LOCTEXT("Unknown", "unknown"); };
	if (!Now.bShown) return Rows;
	if (!IsActive() || Now.Parts.IsEmpty() || Now.Parts[0].Elements.empty())
	{
		Add(LOCTEXT("ValueStart", "Start elevation"), FText::Format(LOCTEXT("ValueMetres", "{0} m"), Now.bHeight ? Height(Now.From) : LOCTEXT("Unknown", "unknown")));
		return Rows;
	}
	const auto& P = Now.Parts[0];
	Add(LOCTEXT("ValueLength", "Length"), FText::Format(LOCTEXT("ValueMetres", "{0} m"), Number(P.Length, 2)));
	double Transition = 0;
	for (const auto& E : P.Elements)
	{
		if (E.Type == EHorizontalElementType::Clothoid) Transition += E.Length;
		if (E.Type == EHorizontalElementType::Arc)
			Add(LOCTEXT("ValueRadius", "Radius"), FText::Format(LOCTEXT("ValueRadiusText", "{0} m {1}, {2} deg"), Number(1 / FMath::Abs(E.StartCurvature), 1), SideWord(E.StartCurvature), Number(FMath::RadiansToDegrees(E.Length * FMath::Abs(E.StartCurvature)), 1)));
	}
	if (Transition > 0) Add(LOCTEXT("ValueTransition", "Transitions"), FText::Format(LOCTEXT("ValueMetres", "{0} m"), Number(Transition, 2)));
	const auto* Context = URailwayEditorSubsystem::Get()->Context();
	const double North = Context && Context->Geo.IsValid() ? Context->Geo->HeadingRadians : 0;
	Add(LOCTEXT("ValueDirection", "End direction"), FText::Format(LOCTEXT("ValueDegrees", "{0} deg"), Number(FMath::Fmod(FMath::RadiansToDegrees(P.End.Heading + North) + 720, 360), 1)));
	if (!P.Profile.empty())
	{
		Add(LOCTEXT("ValueElevation", "End elevation"), FText::Format(LOCTEXT("ValueMetres", "{0} m"), Height(ToVector(P.End))));
		Add(LOCTEXT("ValueGradient", "End gradient"), FText::Format(LOCTEXT("ValuePermille", "{0} per mille"), Number(P.End.Grade * 1000, 2)));
	}
	if (!P.Cant.empty()) Add(LOCTEXT("ValueCant", "End cant"), FText::Format(LOCTEXT("ValueMillimetres", "{0} mm"), Number(FMath::Abs(P.End.Cant) * 1000, 0)));
	if (Lines.Num() > 1) Add(LOCTEXT("ValueParallel", "Parallel tracks"), FText::AsNumber(Lines.Num() - 1));
	return Rows;
}

#undef LOCTEXT_NAMESPACE
