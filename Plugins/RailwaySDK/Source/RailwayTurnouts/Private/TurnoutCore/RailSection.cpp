#include "TurnoutCore/RailSection.h"
#include <algorithm>
#include <cmath>
#include <vector>

namespace Railway::Turnouts
{
std::optional<FRailSection> MeasureRail(std::span<const Track::FTrackVec2> Outline, double Inclination, double Depth)
{
	if (Outline.size() < 3 || !std::isfinite(Inclination) || !std::isfinite(Depth) || Depth < 0) return {};
	const double C = std::cos(Inclination), S = std::sin(Inclination);
	std::vector<Track::FTrackVec2> Points;
	for (const Track::FTrackVec2& P : Outline)
	{
		if (!std::isfinite(P.X) || !std::isfinite(P.Y)) return {};
		Points.push_back({P.X * C - P.Y * S, P.X * S + P.Y * C});
	}
	const double Line = -Depth;
	std::vector<double> Crossings;
	double Outermost = Points[0].X;
	for (std::size_t I = 0; I < Points.size(); ++I)
	{
		const Track::FTrackVec2 A = Points[I], B = Points[(I + 1) % Points.size()];
		Outermost = (std::max)(Outermost, A.X);
		if ((A.Y > Line) != (B.Y > Line)) Crossings.push_back(A.X + (Line - A.Y) / (B.Y - A.Y) * (B.X - A.X));
	}
	if (Crossings.size() != 2) return {};
	const auto [Face, Back] = std::minmax(Crossings[0], Crossings[1]);
	if (!(Back > Face)) return {};
	return FRailSection{Back - Face, Outermost - Face};
}
}
