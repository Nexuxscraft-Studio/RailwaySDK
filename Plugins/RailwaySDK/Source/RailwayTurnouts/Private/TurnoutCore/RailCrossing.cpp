#include "TurnoutCore/RailCrossing.h"
#include "Bisection.h"
#include "TrackCore/TrackAlignment.h"
#include "TrackCore/TrackConstants.h"
#include <algorithm>
#include <cmath>
#include <limits>

namespace Railway::Turnouts
{
using Track::FTrackVec2;

namespace
{
FTrackVec2 Beside(const FPlanPose& Pose, double Offset)
{
	return Pose.Position + FTrackVec2{-std::sin(Pose.Heading), std::cos(Pose.Heading)} * Offset;
}

// Place on the rail of B seen from A, for one pair of elements.
struct FSample
{
	FPlanPose PoseB;
	FTrackVec2 Point;
	FPlanProjection Foot; // on the endless element of A
	double Phi = 0;       // lateral distance from the rail of A
	double Turn = 0;      // sin(heading of B - heading of A); d Phi / ds has its sign
};

struct FPair
{
	const FPlanSegment& A;
	const FPlanSegment& B;
	double OffsetA, OffsetB;

	FSample At(double U) const
	{
		FSample S;
		S.PoseB = EvaluateSegment(B, U);
		S.Point = Beside(S.PoseB, OffsetB);
		S.Foot = ProjectOnSegment(A, S.Point);
		S.Phi = S.Foot.Offset - OffsetA;
		S.Turn = std::sin(S.PoseB.Heading - (A.Heading + A.Curvature * S.Foot.Station));
		return S;
	}
};

void SortAndMerge(std::vector<FRailCrossing>& Items)
{
	std::sort(Items.begin(), Items.end(), [](const FRailCrossing& L, const FRailCrossing& R)
	{
		return L.StationB == R.StationB ? L.StationA < R.StationA : L.StationB < R.StationB;
	});
	const auto Same = [](const FRailCrossing& L, const FRailCrossing& R)
	{
		return Length(L.Point - R.Point) <= K_SameCrossing && std::abs(L.StationB - R.StationB) <= K_SameCrossing
			&& std::abs(L.StationA - R.StationA) <= K_SameCrossing;
	};
	Items.erase(std::unique(Items.begin(), Items.end(), Same), Items.end());
}

bool IsRegular(const FPlanPath& Path, double Offset)
{
	return std::all_of(Path.GetSegments().begin(), Path.GetSegments().end(),
		[Offset](const FPlanSegment& E) { return 1 - E.Curvature * Offset >= K_SmallestRailRatio; });
}
}

FCrossingResult FindRailCrossings(const FPlanPath& A, double OffsetA, const FPlanPath& B, double OffsetB,
	const FCrossingOptions& Options)
{
	FCrossingResult Result;
	if (A.GetSegments().empty() || B.GetSegments().empty() || !std::isfinite(OffsetA) || !std::isfinite(OffsetB)) return Result;
	if (!IsRegular(A, OffsetA) || !IsRegular(B, OffsetB))
	{
		Result.Status = ECrossingStatus::IrregularOffset;
		return Result;
	}

	// Rounding of a lateral distance. Closer than this the sign of Phi means nothing.
	const double Scale = A.GetLength() + B.GetLength() + std::abs(OffsetA) + std::abs(OffsetB);
	const double Zero = 1e-12 + 16 * std::numeric_limits<double>::epsilon() * Scale;
	const double Margin = Track::K_StationAbsoluteTolerance + Track::K_StationRelativeTolerance * Scale;
	std::vector<std::pair<double, double>> Common; // stations on B

	Result.Status = ECrossingStatus::Ok;
	for (const FPlanSegment& ElementA : A.GetSegments())
	{
		for (const FPlanSegment& ElementB : B.GetSegments())
		{
			const FPair Pair{ElementA, ElementB, OffsetA, OffsetB};
			const auto IsInside = [&](const FSample& S)
			{
				return S.Foot.Station >= -Margin && S.Foot.Station <= ElementA.Length + Margin;
			};
			const auto Describe = [&](const FSample& S, double U)
			{
				const double HeadingA = Track::WrapAngle(ElementA.Heading + ElementA.Curvature * S.Foot.Station);
				return FRailCrossing{S.Point, ElementA.Station + S.Foot.Station, ElementB.Station + U,
					HeadingA, S.PoseB.Heading, Track::WrapAngle(S.PoseB.Heading - HeadingA)};
			};

			// Both elements have constant curvature. Their directions agree at most twice in one turn of B, half a turn apart,
			// so a cell of 0.25 rad holds at most one such place, and Phi is monotone on either side of it. The cells reach a
			// little beyond the element: a root exactly on a joint then has a change of sign in both neighbours.
			const int Cells = (std::max)(1, static_cast<int>(std::ceil(std::abs(ElementB.Curvature) * ElementB.Length / K_CellHeading)));
			for (int Cell = 0; Cell < Cells; ++Cell)
			{
				const double Low = Cell ? ElementB.Length * Cell / Cells : -Margin;
				const double High = Cell + 1 < Cells ? ElementB.Length * (Cell + 1) / Cells : ElementB.Length + Margin;
				const FSample First = Pair.At(Low), Last = Pair.At(High), Centre = Pair.At(0.5 * (Low + High));
				if (std::abs(First.Phi) <= Zero && std::abs(Last.Phi) <= Zero && std::abs(Centre.Phi) <= Zero)
				{
					// Only the part beside element A. The foot moves evenly along the cell. On an arc its station can start again
					// after a full circle, so all three are counted in the turn of the centre.
					const double Circle = ElementA.Curvature == 0 ? 0 : 2 * Track::K_Pi / std::abs(ElementA.Curvature);
					const auto NearCentre = [&](double Station)
						{ return Circle == 0 ? Station : Station - Circle * std::round((Station - Centre.Foot.Station) / Circle); };
					const double Start = NearCentre(First.Foot.Station), Change = NearCentre(Last.Foot.Station) - Start;
					// A rail hardly longer than the path margin is no common rail. If its path is longer, the rail has shrunk to
					// nearly a point beside the centre of an arc: the search below then decides between crossing and touch.
					const bool bLongEnough = std::abs(Change) > 4 * Margin;
					for (const double Shift : {0.0, Circle, -Circle})
					{
						if (!bLongEnough) break;
						const double AtStart = (Shift - Start) / Change, AtEnd = (Shift + ElementA.Length - Start) / Change;
						const double From = (std::max)(0.0, (std::min)(AtStart, AtEnd)), To = (std::min)(1.0, (std::max)(AtStart, AtEnd));
						if ((To - From) * (High - Low) > 4 * Margin)
						{
							Result.bCommonRail = true;
							Common.emplace_back(ElementB.Station + Low + From * (High - Low), ElementB.Station + Low + To * (High - Low));
						}
						if (Circle == 0) break;
					}
					if (bLongEnough || High - Low <= 4 * Margin) continue;
				}

				const auto Solve = [&](double From, double To)
				{
					if ((Pair.At(From).Phi < 0) == (Pair.At(To).Phi < 0)) return;
					double Root = 0;
					const bool bFound = Bisect([&](double U) { return Pair.At(U).Phi; }, From, To,
						ElementB.Station + ElementB.Length, Options.MaxSteps, Root);
					const FSample S = Pair.At(Root);
					if (!IsInside(S)) return;
					const FTrackVec2 OnA = Beside(EvaluateSegment(ElementA, S.Foot.Station), OffsetA);
					if (!bFound || !(Length(OnA - S.Point) <= K_CrossingResidual)) Result.Status = ECrossingStatus::NotConverged;
					Result.Crossings.push_back(Describe(S, Root));
				};
				if ((First.Turn < 0) == (Last.Turn < 0))
				{
					Solve(Low, High);
					continue;
				}
				double Parallel = 0;
				if (!Bisect([&](double U) { return Pair.At(U).Turn; }, Low, High, ElementB.Station + ElementB.Length,
					Options.MaxSteps, Parallel)) Result.Status = ECrossingStatus::NotConverged;
				const FSample S = Pair.At(Parallel);
				if (std::abs(S.Phi) <= Zero)
				{
					// Phi has its extremum here, so there is no further root on either side.
					if (IsInside(S)) Result.Touches.push_back(Describe(S, Parallel));
					continue;
				}
				Solve(Low, Parallel);
				Solve(Parallel, High);
			}
		}
	}
	SortAndMerge(Result.Crossings);
	SortAndMerge(Result.Touches);
	// The place where a common rail begins or ends is not a contact of its own.
	std::erase_if(Result.Touches, [&](const FRailCrossing& T)
	{
		return std::any_of(Common.begin(), Common.end(), [&](const auto& Range)
			{ return T.StationB >= Range.first - K_SameCrossing && T.StationB <= Range.second + K_SameCrossing; });
	});
	return Result;
}
}
