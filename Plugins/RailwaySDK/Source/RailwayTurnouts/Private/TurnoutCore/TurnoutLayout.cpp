#include "TurnoutCore/TurnoutLayout.h"
#include "TurnoutChecks.h"
#include "Bisection.h"
#include "TurnoutCore/BladeMotion.h"
#include "TrackCore/TrackAlignment.h"
#include "TrackCore/TrackConstants.h"
#include <algorithm>
#include <cmath>

namespace Railway::Turnouts
{
using EKind = ETurnoutIssueKind;
using ECode = ETurnoutIssueCode;
using Track::FTrackVec2;

namespace
{
constexpr std::size_t K_ThroughIndex = static_cast<std::size_t>(ETurnoutPath::Through);
constexpr std::size_t K_DivergingIndex = static_cast<std::size_t>(ETurnoutPath::Diverging);

std::size_t IndexOf(ETurnoutPath Path) { return static_cast<std::size_t>(Path); }

// Distance of the closed blade from its stock rail and its change per metre of station.
// The Diverging blade runs along its own rail beside the rail of Through, and the other way round.
struct FStockDistance { double Value = K_NaN, Slope = K_NaN; };

FStockDistance MeasureStock(const FPlanPath& Own, const FPlanPath& Stock, double GaugeOffset, double OpeningSign, double Station)
{
	const FTrackVec2 Point = Own.OffsetPoint(Station, GaugeOffset);
	if (!std::isfinite(Point.X)) return {};
	const auto Foot = Stock.Project(Point);
	if (!Foot) return {};
	const FPlanPose Pose = Own.Evaluate(Station);
	const double Turn = std::sin(Pose.Heading - Stock.Evaluate(Foot->Station).Heading);
	return {OpeningSign * (Foot->Offset - GaugeOffset), OpeningSign * (1 - Pose.Curvature * GaugeOffset) * Turn};
}

class FCompiler
{
public:
	FCompiler(const FTurnoutPlan& Plan, const FTurnoutPartValues& Parts, const FTurnoutChecks& InChecks, FTurnoutReport& InReport)
		: Checks(InChecks), Report(InReport), Layout(std::make_shared<FTurnoutLayout>())
	{
		Layout->Plan = Plan;
		Layout->Parts = Parts;
		Sigma = HandSign(Plan.Hand);
		Half = Plan.Gauge / 2;
	}

	std::shared_ptr<const FTurnoutLayout> Run()
	{
		const std::size_t Before = Report.Issues.size();
		// Both groups are reported together.
		const bool bPartsOk = CheckPartScalars(Layout->Parts, Layout->Plan.Gauge, Checks, Report);
		const bool bPathsOk = CheckPaths();
		if (!bPartsOk || !bPathsOk || !FindFrog() || !FindKnees() || !PlaceBlades() || !PlaceGuardRails() || !CheckDrops()) return nullptr;
		CheckClearances();
		ListRails();
		SetPorts();
		if (Failed(Before)) return nullptr;
		return Layout;
	}

private:
	const FTurnoutChecks& Checks;
	FTurnoutReport& Report;
	std::shared_ptr<FTurnoutLayout> Layout;
	double Sigma = 1, Half = 0;
	FPlanPath LongThrough, LongDiverging; // with straight extensions, for searching

	bool Fail(ECode Code, const char* Field, double Value = 0, double Limit = 0, EKind Kind = EKind::Invalid)
	{
		Report.Add(Kind, Code, Field, Value, Limit);
		return false;
	}

	bool Failed(std::size_t From) const
	{
		return std::any_of(Report.Issues.begin() + static_cast<std::ptrdiff_t>(From), Report.Issues.end(), [](const FTurnoutIssue& I)
			{ return I.Kind == EKind::Invalid || I.Kind == EKind::Unsupported; });
	}

	bool CheckPaths()
	{
		const FTurnoutPlan& P = Layout->Plan;
		if (!std::isfinite(P.Gauge) || !std::isfinite(P.Plane.Elevation) || !std::isfinite(P.Plane.Grade)
			|| !std::isfinite(P.Plane.CantReferenceWidth)) return Fail(ECode::NonFinite, "Plan");
		if (P.Gauge <= 0) return Fail(ECode::GaugeInvalid, "Gauge", P.Gauge);
		if (P.Plane.Grade != 0 && P.Plane.CantReferenceWidth <= P.Gauge)
			return Fail(ECode::GaugeInvalid, "Plane.CantReferenceWidth", P.Plane.CantReferenceWidth, P.Gauge);
		if (P.Through.GetSegments().empty() || P.Diverging.GetSegments().empty()) return Fail(ECode::PathsInvalid, "Plan");
		for (const FPlanPath* Path : {&P.Through, &P.Diverging})
		{
			const FPlanSegment& First = Path->GetSegments().front();
			if (Length(First.Start) > Track::K_PositionGap || std::abs(First.Heading) > Track::K_HeadingKink)
				return Fail(ECode::PathsInvalid, "Start", Length(First.Start), Track::K_PositionGap);
			for (const FPlanSegment& E : Path->GetSegments())
			{
				if (E.Length < K_ShortestPathElement) return Fail(ECode::ElementTooShort, "Length", E.Length, K_ShortestPathElement);
				if (Path == &P.Through && E.Curvature != 0)
					return Fail(ECode::ThroughNotStraight, "Through", E.Curvature, 0, EKind::Unsupported);
				const double Radius = E.Curvature == 0 ? K_NaN : 1 / std::abs(E.Curvature);
				if (Radius < K_SmallestRadius * (1 - 1e-12) || Radius <= Half)
					return Fail(ECode::RadiusInvalid, "Diverging", Radius, (std::max)(K_SmallestRadius, Half));
			}
		}

		// The branch must leave to the side of the hand and never turn at right angles to the through path.
		const auto Segments = P.Diverging.GetSegments();
		const auto Arc = std::find_if(Segments.begin(), Segments.end(), [](const FPlanSegment& E) { return E.Curvature != 0; });
		if (Arc == Segments.end() || Arc->Curvature * Sigma < 0) return Fail(ECode::AngleInvalid, "Diverging");
		double Heading = 0;
		for (const FPlanSegment& E : Segments)
		{
			Heading += E.Curvature * E.Length;
			if (std::abs(Heading) >= Track::K_Pi / 2) return Fail(ECode::AngleInvalid, "Diverging", Heading, Track::K_Pi / 2);
		}
		Layout->TurnoutAngle = Sigma * P.Diverging.Evaluate(P.Diverging.GetLength()).Heading;

		// Long enough for the rails to cross behind the real ends, also at the flattest accepted angle.
		const double Extension = P.Through.GetLength() + P.Diverging.GetLength()
			+ 2 * P.Gauge / (std::max)(std::abs(std::sin(Heading)), 0.1 * K_FlattestCrossing);
		LongThrough = P.Through.Extended(Extension);
		LongDiverging = P.Diverging.Extended(Extension);
		return true;
	}

	// First crossing. Empty and reported if the search itself failed.
	FCrossingResult Search(const FPlanPath& A, double OffsetA, const FPlanPath& B, double OffsetB, const char* Field)
	{
		FCrossingResult Found = FindRailCrossings(A, OffsetA, B, OffsetB, {Checks.MaxSearchSteps});
		if (Found.Status == ECrossingStatus::Ok) return Found;
		Fail(Found.Status == ECrossingStatus::NotConverged ? ECode::NotConverged
			: Found.Status == ECrossingStatus::IrregularOffset ? ECode::RadiusInvalid : ECode::NonFinite, Field);
		Found.Crossings.clear();
		Found.Touches.clear();
		return Found;
	}

	bool FindFrog()
	{
		const FTurnoutPlan& P = Layout->Plan;
		const double Blunt = Layout->Parts.FrogBluntWidth;
		const FCrossingResult Found = Search(LongThrough, Sigma * Half, LongDiverging, -Sigma * Half, "Frog");
		if (Found.Status != ECrossingStatus::Ok) return false;
		if (Found.Crossings.empty())
			return Fail(Found.Touches.empty() ? ECode::NoCrossing : ECode::CrossingTooFlat, "Frog", 0, K_FlattestCrossing);

		const FRailCrossing& F = Found.Crossings.front();
		if (!(std::sin(Sigma * F.Angle) >= K_FlattestCrossing))
			return Fail(ECode::CrossingTooFlat, "Frog", std::sin(Sigma * F.Angle), K_FlattestCrossing);
		const auto IsReal = [&](const FRailCrossing& C)
		{
			return C.StationA <= P.Through.GetLength() && C.StationB <= P.Diverging.GetLength();
		};
		if (std::any_of(Found.Crossings.begin() + 1, Found.Crossings.end(), IsReal)
			|| std::any_of(Found.Touches.begin(), Found.Touches.end(), IsReal))
			return Fail(ECode::FrogNotUnique, "Frog", static_cast<double>(Found.Crossings.size() + Found.Touches.size()), 1);

		FFrogLayout& Frog = Layout->Frog;
		Frog.Point = F.Point;
		Frog.Angle = Sigma * F.Angle;
		Frog.Ratio = 1 / std::tan(Frog.Angle);
		Frog.StationThrough = F.StationA;
		Frog.StationDiverging = F.StationB;
		const double BeforeFrog = (std::max)(0.0, F.StationB - Track::K_StationAbsoluteTolerance);
		Frog.Form = LongDiverging.Evaluate(BeforeFrog).Curvature != 0
			&& LongDiverging.Evaluate(F.StationB + Track::K_StationAbsoluteTolerance).Curvature != 0 ? EFrogForm::Curved : EFrogForm::Straight;

		// Real point: solved on the real path, because the arc may end between both points.
		const FTrackVec2 Along{std::cos(F.HeadingA), std::sin(F.HeadingA)};
		const auto Reach = [&](double S) { return Length(LongDiverging.OffsetPoint(S, -Sigma * Half) - F.Point); };
		const auto Excess = [&](double S)
		{
			return Length(LongDiverging.OffsetPoint(S, -Sigma * Half) - (F.Point + Along * Reach(S))) - Blunt;
		};
		double Low = F.StationB, High = F.StationB, Step = Blunt / Frog.Angle;
		do
		{
			Low = High;
			High = F.StationB + Step;
			if (High > LongDiverging.GetLength()) return Fail(ECode::FrogBluntInvalid, "FrogBluntWidth", Blunt);
			Step *= 2;
		} while (Excess(High) < 0);
		double Root = 0;
		if (!Bisect(Excess, Low, High, High, Checks.MaxSearchSteps, Root)) return Fail(ECode::NotConverged, "FrogBluntWidth");
		Frog.RealPointDistance = Reach(Root);
		Frog.RealStationDiverging = Root;
		Frog.RealPointDiverging = LongDiverging.OffsetPoint(Root, -Sigma * Half);
		Frog.RealStationThrough = Frog.StationThrough + Frog.RealPointDistance;
		Frog.RealPointThrough = F.Point + Along * Frog.RealPointDistance;

		bool bOk = true;
		const double NeededThrough = Frog.StationThrough + Frog.RealPointDistance;
		const double NeededDiverging = (std::max)(Frog.StationDiverging + Frog.RealPointDistance, Frog.RealStationDiverging);
		if (P.Through.GetLength() <= NeededThrough)
			bOk = Fail(ECode::ThroughEndsBeforeFrog, "ThroughLength", P.Through.GetLength(), NeededThrough);
		if (P.Diverging.GetLength() <= NeededDiverging)
			bOk = Fail(ECode::DivergingEndsBeforeFrog, "Diverging", P.Diverging.GetLength(), NeededDiverging);
		return bOk;
	}

	bool FindKnees()
	{
		const double Inner = Half - Layout->Parts.FrogFlangeway;
		const FCrossingResult Knees[] = {
			Search(LongThrough, Sigma * Half, LongDiverging, -Sigma * Inner, "KneeThrough"),
			Search(LongThrough, Sigma * Inner, LongDiverging, -Sigma * Half, "KneeDiverging")};
		for (const FCrossingResult& Found : Knees)
		{
			if (Found.Status != ECrossingStatus::Ok) return false;
			if (Found.Crossings.empty()) return Fail(ECode::NoCrossing, "WingKnee");
		}
		const FRailCrossing& KT = Knees[K_ThroughIndex].Crossings.front();
		const FRailCrossing& KD = Knees[K_DivergingIndex].Crossings.front();
		Layout->Knees[K_ThroughIndex] = {KT.Point, KT.StationA, KT.StationB};
		Layout->Knees[K_DivergingIndex] = {KD.Point, KD.StationB, KD.StationA};
		Layout->Gaps[K_ThroughIndex] = {KT.StationA, Layout->Frog.RealStationThrough};
		Layout->Gaps[K_DivergingIndex] = {KD.StationB, Layout->Frog.RealStationDiverging};
		Layout->CheckGauge = Layout->Plan.Gauge - Layout->Parts.CheckFlangeway;
		Layout->GuardFaceWidth = Layout->CheckGauge - Layout->Parts.FrogFlangeway;
		return true;
	}

	bool PlaceBlades()
	{
		const FTurnoutPlan& P = Layout->Plan;
		const FTurnoutPartValues& Parts = Layout->Parts;
		FBladeLayout& BT = Layout->Blades[K_ThroughIndex];
		FBladeLayout& BD = Layout->Blades[K_DivergingIndex];
		const bool bRight = P.Hand == ETurnoutHand::Right;
		BT.Path = ETurnoutPath::Through;
		BT.Side = bRight ? Track::ERailSide::Right : Track::ERailSide::Left;
		BT.GaugeOffset = Sigma * Half;
		BT.OpeningSign = -Sigma;
		BD.Path = ETurnoutPath::Diverging;
		BD.Side = bRight ? Track::ERailSide::Left : Track::ERailSide::Right;
		BD.GaugeOffset = -Sigma * Half;
		BD.OpeningSign = Sigma;

		// Where the gauge face of a blade has the distance Width from its stock rail: again a crossing of two offsets.
		const auto Reaches = [&](const FBladeLayout& Blade, double Width, const char* Field) -> std::optional<double>
		{
			const FPlanPath& Own = Blade.Path == ETurnoutPath::Through ? LongThrough : LongDiverging;
			const FPlanPath& Stock = Blade.Path == ETurnoutPath::Through ? LongDiverging : LongThrough;
			const FCrossingResult Found = Search(Stock, Blade.GaugeOffset + Blade.OpeningSign * Width, Own, Blade.GaugeOffset, Field);
			if (Found.Status != ECrossingStatus::Ok) return std::nullopt;
			if (Found.Crossings.empty())
			{
				Fail(ECode::NoCrossing, Field, Width);
				return std::nullopt;
			}
			return Found.Crossings.front().StationB;
		};

		if (Parts.TipThickness == 0)
		{
			const auto Segments = P.Diverging.GetSegments();
			BD.TipStation = std::find_if(Segments.begin(), Segments.end(), [](const FPlanSegment& E) { return E.Curvature != 0; })->Station;
		}
		else
		{
			const auto Tip = Reaches(BD, Parts.TipThickness, "BladeTip");
			if (!Tip) return false;
			BD.TipStation = *Tip;
		}
		BD.TipPoint = LongDiverging.OffsetPoint(BD.TipStation, BD.GaugeOffset);
		const auto Beside = LongThrough.Project(BD.TipPoint); // both tips lie side by side
		if (!Beside) return Fail(ECode::PathsInvalid, "BladeTip", BD.TipPoint.X);
		BT.TipStation = Beside->Station;

		bool bOk = true;
		for (FBladeLayout* Blade : {&BT, &BD})
		{
			const bool bThrough = Blade->Path == ETurnoutPath::Through;
			const FPlanPath& Own = bThrough ? LongThrough : LongDiverging;
			const FPlanPath& Stock = bThrough ? LongDiverging : LongThrough;
			const char* Field = bThrough ? "BladeThrough" : "BladeDiverging";
			const auto Full = Reaches(*Blade, Parts.HeadWidth, Field);
			if (!Full) return false;
			Blade->FullHeadStation = *Full;
			Blade->HeelStation = Blade->TipStation + Parts.BladeLength;
			const double Knee = Layout->Knees[IndexOf(Blade->Path)].Station;
			if (Blade->HeelStation >= Knee)
			{
				bOk = Fail(ECode::BladeReachesFrog, Field, Blade->HeelStation, Knee);
				continue;
			}
			const auto At = [&](double S) { return MeasureStock(Own, Stock, Blade->GaugeOffset, Blade->OpeningSign, S); };
			Blade->TipPoint = Own.OffsetPoint(Blade->TipStation, Blade->GaugeOffset);
			Blade->HeelPoint = Own.OffsetPoint(Blade->HeelStation, Blade->GaugeOffset);
			Blade->TipOffset = At(Blade->TipStation).Value;
			Blade->HeelOffset = At(Blade->HeelStation).Value;
			Blade->PivotStation = Blade->HeelStation - Layout->ZoneRatio() * Parts.BladeLength / 2;
			Blade->PivotPoint = Own.OffsetPoint(Blade->PivotStation, Blade->GaugeOffset);
			if (Blade->HeelStation < Blade->FullHeadStation)
			{
				bOk = Fail(ECode::BladeTooShort, Field, Blade->HeelOffset, Parts.HeadWidth);
				continue;
			}
			if (!FindSmallestFlangeway(*Blade, Own, At, Field)) bOk = false;
		}
		return bOk;
	}

	// Free width of the fully open blade: throw * S + max(0, d - head width). In front of the full head it falls towards the
	// heel. Behind it d and S are smooth and convex between element joints and the border of the bending zone (the distance to a
	// straight or an arc that keeps turning away), so a minimum inside such a piece shows as a change of sign of the slope.
	// On a reverse arc that still turns away d is not convex; a minimum inside the bending zone could then be missed.
	template <typename DistanceType>
	bool FindSmallestFlangeway(FBladeLayout& Blade, const FPlanPath& Own, DistanceType At, const char* Field)
	{
		const FTurnoutPartValues& Parts = Layout->Parts;
		const double Zone = Layout->ZoneRatio();
		const auto Q = [&](double S) { return std::clamp((Blade.HeelStation - S) / Parts.BladeLength, 0.0, 1.0); };
		const auto Free = [&](double S) { return Parts.Throw * BladeShape(Q(S), Zone) + (std::max)(0.0, At(S).Value - Parts.HeadWidth); };
		const auto Slope = [&](double S) { return At(S).Slope - Parts.Throw / Parts.BladeLength * BladeShapeSlope(Q(S), Zone); };

		// The offset of the stock rail can put the full head of a very thin blade in front of its tip.
		const double Front = (std::max)(Blade.TipStation, Blade.FullHeadStation);
		std::vector<double> Joints, Places{Front, Blade.HeelStation};
		const auto AddPlace = [&](double S) { if (S > Front && S < Blade.HeelStation) Places.push_back(S); };
		AddPlace(Blade.HeelStation - Zone * Parts.BladeLength);
		const FPlanPath* const Both[] = {&Own, Blade.Path == ETurnoutPath::Through ? &LongDiverging : &LongThrough};
		for (const FPlanPath* Path : Both)
			for (const FPlanSegment& E : Path->GetSegments())
			{
				// Joints of the other path are moved to the station beside them; near enough to separate the pieces.
				const auto Foot = Path == &Own ? std::optional(FPlanProjection{E.Station, 0}) : Own.Project(Path->OffsetPoint(E.Station, Blade.GaugeOffset));
				if (!Foot) continue;
				AddPlace(Foot->Station);
				if (Foot->Station > Blade.TipStation + Track::K_StationAbsoluteTolerance && Foot->Station < Blade.HeelStation) Joints.push_back(Foot->Station);
			}
		// MATHEMATICS section 7: the branch turns away all along the blade. The through path is straight, so the angle between
		// both paths is monotone between two joints and has to be looked at only there. On a reverse curve the blade could come
		// back to its stock rail.
		Joints.push_back(Blade.HeelStation);
		for (double S : Joints)
			if (!(At(S).Slope > 0)) return Fail(ECode::ElementNotSupported, Field, At(S).Slope, 0, EKind::Unsupported);
		std::sort(Places.begin(), Places.end());

		std::vector<double> Candidates = Places;
		Candidates.push_back(Blade.TipStation);
		for (std::size_t I = 0; I + 1 < Places.size(); ++I)
		{
			const double Inset = (Places[I + 1] - Places[I]) * 1e-9; // the slope may jump exactly at a border
			const double Low = Places[I] + Inset, High = Places[I + 1] - Inset;
			if (!(Slope(Low) < 0 && Slope(High) > 0)) continue;
			double Root = 0;
			if (!Bisect(Slope, Low, High, High, Checks.MaxSearchSteps, Root)) return Fail(ECode::NotConverged, Field);
			Candidates.push_back(Root);
		}
		Blade.SmallestFlangewayStation = *std::min_element(Candidates.begin(), Candidates.end(),
			[&](double L, double R) { return Free(L) < Free(R); });
		Blade.SmallestFlangeway = Free(Blade.SmallestFlangewayStation);
		return true;
	}

	bool PlaceGuardRails()
	{
		const FTurnoutPartValues& Parts = Layout->Parts;
		bool bOk = true;
		const auto Inside = [&](const FGuardRail& Rail, const char* Field)
		{
			const double Limit = Layout->PathOf(Rail.Path).GetLength();
			if (Rail.Start >= 0 && Rail.End <= Limit && Rail.ParallelStart <= Rail.ParallelEnd) return;
			bOk = Fail(ECode::GuardRailInvalid, Field, Rail.Start < 0 ? Rail.Start : Rail.End, Limit);
		};
		const std::optional<FCheckRailValues>* Given[] = {&Parts.CheckRailThrough, &Parts.CheckRailDiverging};
		const double FrogStations[] = {Layout->Frog.StationThrough, Layout->Frog.StationDiverging};
		for (const ETurnoutPath Path : {ETurnoutPath::Through, ETurnoutPath::Diverging})
		{
			const std::size_t I = IndexOf(Path);
			const char* Field = I == K_ThroughIndex ? "CheckRailThrough" : "CheckRailDiverging";
			// The guided rail of Through lies on the side of the hand; its check rail stands beside the other rail.
			const double OtherSide = Path == ETurnoutPath::Through ? -Sigma : Sigma;
			if (!*Given[I])
			{
				Report.Add(EKind::NotChecked, ECode::CheckNotMade, Field);
				continue;
			}
			const FCheckRailValues& V = **Given[I];
			FGuardRail Rail;
			Rail.Path = Path;
			Rail.FaceOffset = OtherSide * (Half - Parts.CheckFlangeway);
			Rail.FlareSign = -OtherSide;
			Rail.ParallelStart = FrogStations[I] - V.LengthBefore;
			Rail.ParallelEnd = FrogStations[I] + V.LengthAfter;
			Rail.Start = Rail.ParallelStart - V.FlareLength;
			Rail.End = Rail.ParallelEnd + V.FlareLength;
			Rail.FlareWidth = V.FlareWidth;
			Inside(Rail, Field);
			Layout->CheckRails[I] = Rail;
			const FGuidanceGap& Gap = Layout->Gaps[I];
			if (Rail.ParallelStart > Gap.Start) Report.Add(EKind::Warning, ECode::CheckRailTooShort, Field, Rail.ParallelStart, Gap.Start);
			if (Rail.ParallelEnd < Gap.End) Report.Add(EKind::Warning, ECode::CheckRailTooShort, Field, Rail.ParallelEnd, Gap.End);
		}
		if (!Parts.WingRail)
		{
			Report.Add(EKind::NotChecked, ECode::CheckNotMade, "WingRail");
			return bOk;
		}
		for (const ETurnoutPath Path : {ETurnoutPath::Through, ETurnoutPath::Diverging})
		{
			const std::size_t I = IndexOf(Path);
			const bool bThrough = Path == ETurnoutPath::Through;
			FGuardRail Rail;
			Rail.Path = bThrough ? ETurnoutPath::Diverging : ETurnoutPath::Through;
			const double Side = bThrough ? -Sigma : Sigma; // of the followed frog rail on its path
			Rail.FaceOffset = Side * (Half - Parts.FrogFlangeway);
			Rail.FlareSign = -Side;
			Rail.Start = Rail.ParallelStart = Layout->Knees[I].FollowStation;
			Rail.ParallelEnd = FrogStations[IndexOf(Rail.Path)] + Parts.WingRail->LengthAfter;
			Rail.End = Rail.ParallelEnd + Parts.WingRail->FlareLength;
			Rail.FlareWidth = Parts.WingRail->FlareWidth;
			Inside(Rail, "WingRail");
			Layout->WingRails[I] = Rail;
		}
		return bOk;
	}

	bool CheckDrops()
	{
		const double Room = (std::min)(Layout->Plan.Through.GetLength() - Layout->Frog.RealStationThrough,
			Layout->Plan.Diverging.GetLength() - Layout->Frog.RealStationDiverging);
		const double Needed = Layout->Parts.FrogPointDrop.Length;
		return Needed <= Room || Fail(ECode::DropInvalid, "FrogPointDrop.Length", Needed, Room);
	}

	void CheckClearances()
	{
		const FTurnoutPlan& P = Layout->Plan;
		const FTurnoutPartValues& Parts = Layout->Parts;
		if (!Parts.BladeFlangeway) Report.Add(EKind::NotChecked, ECode::CheckNotMade, "BladeFlangeway");
		else
			for (const FBladeLayout& Blade : Layout->Blades)
				if (Blade.SmallestFlangeway < *Parts.BladeFlangeway)
					Report.Add(EKind::Warning, ECode::BladeGapSmall, Blade.Path == ETurnoutPath::Through ? "BladeThrough" : "BladeDiverging",
						Blade.SmallestFlangeway, *Parts.BladeFlangeway);

		// Behind the frog both inner rails lie back to back. Their feet need twice the reach of one foot at each rear port.
		if (!Checks.FootReach) Report.Add(EKind::NotChecked, ECode::CheckNotMade, "FootReach");
		else
			for (const ETurnoutPath Path : {ETurnoutPath::Through, ETurnoutPath::Diverging})
			{
				const bool bThrough = Path == ETurnoutPath::Through;
				const FPlanPath& Own = Layout->PathOf(Path);
				const double Side = bThrough ? Sigma : -Sigma;
				const auto Foot = (bThrough ? LongDiverging : LongThrough).Project(Own.OffsetPoint(Own.GetLength(), Side * Half));
				const double Between = Foot ? Side * (Foot->Offset + Side * Half) : 0; // from the inner rail of the other path
				if (std::abs(Between) < 2 * *Checks.FootReach)
					Report.Add(Checks.bForDisplay ? EKind::Invalid : EKind::Warning, ECode::RailFeetAtPort,
						bThrough ? "Through" : "Diverging", std::abs(Between), 2 * *Checks.FootReach);
			}
		if (P.Plane.Grade < 0) Report.Add(EKind::Information, ECode::AdverseCrossSlope, "Plane.Grade", P.Plane.Grade);
		CheckWheelset(*Layout, Checks.Wheelset, Report);
	}

	void ListRails()
	{
		const FTurnoutPlan& P = Layout->Plan;
		const auto Add = [&](ERailPart Part, ETurnoutPath Path, double Offset, double Start, double End)
		{
			Layout->Rails.push_back({Part, Path, Offset < 0 ? Track::ERailSide::Left : Track::ERailSide::Right, Offset, Start, End});
		};
		Add(ERailPart::StockRail, ETurnoutPath::Through, -Sigma * Half, 0, P.Through.GetLength());
		Add(ERailPart::StockRail, ETurnoutPath::Diverging, Sigma * Half, 0, P.Diverging.GetLength());
		for (const FBladeLayout& Blade : Layout->Blades)
		{
			const std::size_t I = IndexOf(Blade.Path);
			const double Real = Layout->Gaps[I].End;
			Add(ERailPart::Blade, Blade.Path, Blade.GaugeOffset, Blade.TipStation, Blade.HeelStation);
			Add(ERailPart::ClosureRail, Blade.Path, Blade.GaugeOffset, Blade.HeelStation, Layout->Knees[I].Station);
			Add(ERailPart::FrogRail, Blade.Path, Blade.GaugeOffset, Real, Layout->PathOf(Blade.Path).GetLength());
		}
		// Of guard rails only the parallel part is an offset; the flares come from FGuardRail::FaceAt.
		for (const auto* Set : {&Layout->WingRails, &Layout->CheckRails})
			for (const auto& Rail : *Set)
				if (Rail) Add(Set == &Layout->WingRails ? ERailPart::WingRail : ERailPart::CheckRail, Rail->Path, Rail->FaceOffset,
					Rail->ParallelStart, Rail->ParallelEnd);
	}

	void SetPorts()
	{
		const FTurnoutPlan& P = Layout->Plan;
		const auto Pose = [&](ETurnoutPort Port, const FPlanPath& Path, double Station)
		{
			const FPlanPose Plan = Path.Evaluate(Station);
			const FInclinedPlane& Plane = P.Plane;
			Layout->Ports[static_cast<std::size_t>(Port)] = {Port, {Plan.Position.X, Plan.Position.Y, Plane.HeightAt(Plan.Position.X)},
				Plan.Heading, Plane.GradeAt(Plan.Heading), Plane.CantAngleAt(Plan.Heading), Plane.CantHeightAt(Plan.Heading)};
		};
		Pose(ETurnoutPort::Toe, P.Through, 0);
		Pose(ETurnoutPort::Through, P.Through, P.Through.GetLength());
		Pose(ETurnoutPort::Diverging, P.Diverging, P.Diverging.GetLength());
	}
};
}

std::shared_ptr<const FTurnoutLayout> CompileTurnout(const FTurnoutPlan& Plan, const FTurnoutPartValues& Parts,
	const FTurnoutChecks& Checks, FTurnoutReport& Report)
{
	return FCompiler(Plan, Parts, Checks, Report).Run();
}

double FGuardRail::FaceAt(double Station) const
{
	if (!(Station >= Start && Station <= End)) return K_NaN;
	double Share = 0;
	if (Station < ParallelStart) Share = (ParallelStart - Station) / (ParallelStart - Start);
	else if (Station > ParallelEnd) Share = (Station - ParallelEnd) / (End - ParallelEnd);
	return FaceOffset + FlareSign * FlareWidth * Share;
}

const FPlanPath& FTurnoutLayout::PathOf(ETurnoutPath Path) const
{
	return Path == ETurnoutPath::Through ? Plan.Through : Plan.Diverging;
}

double FTurnoutLayout::StockRailDistance(ETurnoutPath Blade, double Station) const
{
	const FBladeLayout& B = Blades[IndexOf(Blade)];
	const ETurnoutPath Other = Blade == ETurnoutPath::Through ? ETurnoutPath::Diverging : ETurnoutPath::Through;
	return MeasureStock(PathOf(Blade), PathOf(Other), B.GaugeOffset, B.OpeningSign, Station).Value;
}

double FTurnoutLayout::BladeWidth(ETurnoutPath Blade, double Station) const
{
	const double Distance = StockRailDistance(Blade, Station);
	return std::isnan(Distance) ? K_NaN : (std::min)(Distance, Parts.HeadWidth);
}

double FTurnoutLayout::BladeOpening(ETurnoutPath Blade, double Station, double Position) const
{
	const FBladeLayout& B = Blades[IndexOf(Blade)];
	if (!(Position >= 0 && Position <= 1)) return K_NaN;
	if (!(Station >= B.TipStation && Station <= B.HeelStation)) return K_NaN;
	const double Q = std::clamp((B.HeelStation - Station) / Parts.BladeLength, 0.0, 1.0);
	return Parts.Throw * (Blade == ETurnoutPath::Through ? Position : 1 - Position) * BladeShape(Q, ZoneRatio());
}

double FTurnoutLayout::BladeFreeWidth(ETurnoutPath Blade, double Station, double Position) const
{
	const double Opening = BladeOpening(Blade, Station, Position);
	const double Distance = StockRailDistance(Blade, Station);
	return std::isnan(Opening) || std::isnan(Distance) ? K_NaN : Opening + (std::max)(0.0, Distance - Parts.HeadWidth);
}

FTrackVec2 FTurnoutLayout::BladePoint(ETurnoutPath Blade, double Station, double Position) const
{
	const FBladeLayout& B = Blades[IndexOf(Blade)];
	return PathOf(Blade).OffsetPoint(Station, B.GaugeOffset + B.OpeningSign * BladeOpening(Blade, Station, Position));
}

FBladeRotation FTurnoutLayout::BladeRotationOf(ETurnoutPath Blade, double Position) const
{
	const FBladeLayout& B = Blades[IndexOf(Blade)];
	const double Opening = BladeOpening(Blade, B.TipStation, Position);
	// The tip lies in front of the pivot, so it moves to the right with a negative angle.
	// The arm is measured at the gauge face: that of a curved blade is longer than the blade length along its path.
	return {B.PivotPoint, -B.OpeningSign * BladeRotationAngle(Opening, Length(B.TipPoint - B.PivotPoint))};
}

double FTurnoutLayout::BladeTop(ETurnoutPath Blade, double Station) const
{
	const FBladeLayout& B = Blades[IndexOf(Blade)];
	if (!(Station >= B.TipStation && Station <= B.HeelStation)) return K_NaN;
	return LoweredTop(Parts.BladeTopDrop.Depth, Parts.BladeTopDrop.Length, Station - B.TipStation);
}

double FTurnoutLayout::FrogTop(ETurnoutPath Path, double Station) const
{
	const double Real = Gaps[IndexOf(Path)].End;
	if (!(Station >= Real && Station <= PathOf(Path).GetLength())) return K_NaN;
	return LoweredTop(Parts.FrogPointDrop.Depth, Parts.FrogPointDrop.Length, Station - Real);
}
}
