#pragma once

// Cases for EditCore/TrackGeometryEdit without engine types. References: Simpson integration of the curvature (TrackPlacementCases),
// integration of the gradient, and linear interpolation written again here; none of them shares code with the product.

#include "EditCore/ProfileFromGround.h"
#include "EditCore/TrackGeometryEdit.h"
#include "Tests/TrackPlacementCases.inl"
#include <limits>
#include <random>

namespace Railway::Edit::Tests
{
struct FBuilt
{
	FTrackAlignmentDesc Desc;
	std::shared_ptr<const FTrackAlignment> Track;
};
inline FBuilt Built(const FTrackAlignmentDesc& D) { return {D, BuildPart(D)}; }

/** First reason of the builder. */
inline std::string Why(const FTrackAlignmentDesc& D)
{
	FTrackBuildReport Report;
	FTrackAlignmentBuilder::Build(D, {}, Report);
	for (const auto& I : Report.Issues)
		if (I.Severity == ETrackIssueSeverity::Error) return " (code " + std::to_string(int(I.Code)) + " " + I.Field + " at " + std::to_string(I.Station) + ": " + std::to_string(I.Value) + ", " + std::to_string(I.Limit) + ")";
	return {};
}

/** Height from the gradient: linear inside a vertical curve, constant outside, integrated piece by piece. */
inline double HeightReference(const std::vector<FProfilePointDesc>& P, double S)
{
	double Z = P[0].Elevation, At = 0, G = (P[1].Elevation - P[0].Elevation) / (P[1].Station - P[0].Station);
	for (std::size_t I = 1; I < P.size() && At < S; ++I)
	{
		const double B = P[I].Station - P[I].VerticalCurveLength / 2, E = P[I].Station + P[I].VerticalCurveLength / 2;
		const double To = (std::min)(S, B);
		Z += G * (To - At);
		At = To;
		if (S <= B || I + 1 == P.size()) break;
		const double G2 = (P[I + 1].Elevation - P[I].Elevation) / (P[I + 1].Station - P[I].Station), T = (std::min)(S, E);
		Z += (G + G + (G2 - G) * (T - B) / (E - B)) / 2 * (T - B);
		At = T;
		G = G2;
	}
	return Z;
}
inline double CantReference(const std::vector<FCantPointDesc>& C, double S)
{
	for (std::size_t I = 1; I < C.size(); ++I)
		if (S <= C[I].Station || I + 1 == C.size()) return C[I - 1].Cant + (C[I].Cant - C[I - 1].Cant) / (C[I].Station - C[I - 1].Station) * (S - C[I - 1].Station);
	return 0;
}

inline FHorizontalElementDesc Piece(double L, double K0, double K1)
{
	FHorizontalElementDesc E;
	E.Type = K0 != K1 ? EHorizontalElementType::Clothoid : K0 != 0 ? EHorizontalElementType::Arc : EHorizontalElementType::Straight;
	E.Length = L;
	E.StartCurvature = K0;
	E.EndCurvature = K1;
	return E;
}

/** Straights, both curves with transitions, three vertical curves and four ramps, far from the origin. */
inline FTrackAlignmentDesc Sample(double Gauge = 1.0, ECantPivot Pivot = ECantPivot::Centerline)
{
	FTrackAlignmentDesc D;
	D.Id = "Sample";
	D.GaugeParams = {Gauge, Gauge + 0.065, 0.014};
	D.CantPivot = Pivot;
	D.StartPosition = {5123.25, -3001.5};
	D.StartHeading = 1.1;
	const double A = 1. / 200, B = -1. / 150;
	D.Horizontal = {Piece(80.3, 0, 0), Piece(40, 0, A), Piece(120.7, A, A), Piece(40, A, 0), Piece(100.1, 0, 0), Piece(30, 0, B), Piece(90.9, B, B), Piece(30, B, 0), Piece(60.4, 0, 0)};
	const auto NewId = Ids();
	for (auto& E : D.Horizontal) E.Id = NewId();
	const auto At = ElementBorders(D);
	D.Profile = {{0, 231.5, 0}, {100, 233, 47}, {260, 229, 80}, {420, 234.4, 61.3}, {At.back(), 234, 0}};
	D.Cant = {{0, 0}, {At[1], 0}, {At[2], .05}, {At[3], .05}, {At[4], 0}, {At[5], 0}, {At[6], -.04}, {At[7], -.04}, {At[8], 0}, {At.back(), 0}};
	return D;
}

/** Stations of elements, heights and cant that nearly coincide would break a mesh in single precision. */
inline void Meshable(const FCheck& C, const std::string& Label, const FBuilt& T)
{
	if (!T.Track) return;
	std::vector<FStation> S;
	T.Track->SampleStations(FStation(0), FStation(T.Track->GetHorizontalLength()), 1e300, 1e300, S);
	double Least = 1;
	for (std::size_t I = 1; I < S.size(); ++I) Least = (std::min)(Least, S[I] - S[I - 1]);
	C.True(Label + ": no nearly equal stations", Least > 4e-4);
}

/** Largest differences between two tracks over 1000 stations. Map: station of B for a station of A. */
struct FDifference { double Place = 0, Height = 0, Heading = 0, Cant = 0, Rail = 0; };
inline FDifference Differ(const FTrackAlignment& A, const FTrackAlignment& B, double From, double To, const std::function<double(double)>& Map, bool bTurned = false)
{
	FDifference R;
	for (int I = 0; I <= 1000; ++I)
	{
		const double S = From + (To - From) * I / 1000, Q = std::clamp(Map(S), 0., B.GetHorizontalLength());
		const auto X = A.EvaluateTrackFrame(FStation(S), ETrackSide::Before).Value, Y = B.EvaluateTrackFrame(FStation(Q), bTurned ? ETrackSide::After : ETrackSide::Before).Value;
		R.Place = (std::max)(R.Place, std::hypot(X.ReferencePoint.X - Y.ReferencePoint.X, X.ReferencePoint.Y - Y.ReferencePoint.Y));
		R.Height = (std::max)(R.Height, std::abs(X.ReferencePoint.Z - Y.ReferencePoint.Z));
		R.Heading = (std::max)(R.Heading, std::abs(WrapAngle(X.Heading - Y.Heading - (bTurned ? K_Pi : 0))));
		R.Cant = (std::max)(R.Cant, std::abs(X.Cant.Height - (bTurned ? -1 : 1) * Y.Cant.Height));
		const auto L = A.EvaluateLeftRail(FStation(S)).Value, M = bTurned ? B.EvaluateRightRail(FStation(Q)).Value : B.EvaluateLeftRail(FStation(Q)).Value;
		R.Rail = (std::max)(R.Rail, Length(L - M));
	}
	return R;
}
inline void Same(const FCheck& C, const std::string& Label, const FDifference& D, double Tolerance = 1e-9)
{
	C.Near(Label + " place", D.Place, 0, Tolerance);
	C.Near(Label + " height", D.Height, 0, Tolerance);
	C.Near(Label + " heading", D.Heading, 0, 1e-11);
	C.Near(Label + " cant", D.Cant, 0, Tolerance);
	C.Near(Label + " rail", D.Rail, 0, Tolerance);
}
inline bool Has(const std::vector<FChangeIssue>& Issues, EChange Code) { return std::any_of(Issues.begin(), Issues.end(), [Code](const auto& I) { return I.Code == Code; }); }

/** Builds a result and compares it with the independent references. */
inline FBuilt Proven(const FCheck& C, const std::string& Label, const FTrackAlignmentDesc& D, double Tolerance = 1e-7)
{
	const FBuilt T = Built(D);
	C.True(Label + ": the builder accepts it", T.Track != nullptr);
	if (!T.Track) return T;
	Meshable(C, Label, T);
	const double L = T.Track->GetHorizontalLength();
	for (int I = 0; I <= 20; ++I)
	{
		const double S = L * I / 20;
		const auto P = Integrate({D.StartPosition.X, D.StartPosition.Y, D.StartHeading}, D.Horizontal, S);
		const auto Q = T.Track->EvaluateTrackFrame(FStation(S), ETrackSide::Before).Value;
		C.Near(Label + ": x by integration", Q.ReferencePoint.X, P.X, Tolerance);
		C.Near(Label + ": y by integration", Q.ReferencePoint.Y, P.Y, Tolerance);
		C.Near(Label + ": height by integration", Q.ReferencePoint.Z, HeightReference(D.Profile, S), 1e-9);
		C.Near(Label + ": height by the formula of the editor", ElevationAt(D.Profile, S), Q.ReferencePoint.Z, 1e-9);
		C.Near(Label + ": cant by interpolation", Q.Cant.Height, CantReference(D.Cant, S), 1e-12);
	}
	return T;
}

inline void SplitsAndJoins(const FCheck& C, const FTrackAlignmentDesc& D, const std::string& Name, const std::vector<double>& Stations)
{
	const FBuilt T = Proven(C, Name, D);
	if (!T.Track) return;
	std::uint64_t Last = 0;
	const FNewId NewId = [&Last] { return FTrackElementId{7, ++Last}; };
	for (const double S : Stations)
	{
		const std::string Label = Name + " split at " + std::to_string(S);
		const auto R = Split(D, *T.Track, S, NewId);
		C.True(Label, R.IsValid());
		if (!R.IsValid()) continue;
		const FBuilt A = Built(R.First), B = Built(R.Second);
		C.True(Label + ": both parts can be built", A.Track && B.Track);
		if (!A.Track || !B.Track) continue;
		Meshable(C, Label + " first", A);
		Meshable(C, Label + " second", B);
		Same(C, Label + " first", Differ(*T.Track, *A.Track, 0, S, [](double X) { return X; }));
		Same(C, Label + " second", Differ(*B.Track, *T.Track, 0, B.Track->GetHorizontalLength(), [&](double X) { return X + R.Station; }));
		C.Near(Label + " length", A.Track->GetHorizontalLength() + B.Track->GetHorizontalLength(), T.Track->GetHorizontalLength(), 1e-9);
		C.True(Label + " elements", R.First.Horizontal.size() + R.Second.Horizontal.size() == D.Horizontal.size() + (R.bInside ? 1 : 0));
		C.True(Label + " meets", Compare(EndOf(*A.Track), Reverse(EndOf(*B.Track, true))).IsContinuous());
		const auto J = Join(R.First, *A.Track, R.Second, *B.Track);
		C.True(Label + " and joined", J.IsValid() && J.Shift < 1e-9);
		const FBuilt Whole = Built(J.Track);
		C.True(Label + " and joined: can be built", Whole.Track != nullptr);
		if (!Whole.Track) continue;
		Meshable(C, Label + " joined", Whole);
		Same(C, Label + " joined", Differ(*T.Track, *Whole.Track, 0, T.Track->GetHorizontalLength(), [](double X) { return X; }));
		C.True(Label + " and joined: same points", J.Track.Profile.size() == D.Profile.size() && J.Track.Cant.size() <= D.Cant.size());
		C.Near(Label + " map", MapStation(J.Map, 0).value_or(-1), R.Station, 1e-9);
	}
}

inline void Splits(const FCheck& C)
{
	const auto D = Sample();
	const auto At = ElementBorders(D);
	std::vector<double> Stations{10, 100, 100.0001, 130.7, 260, 235.25, 420, 500.5, At[1], At[4], At[2] + .002, At[8] - .0011, .0011, At.back() - .002, 89, 91.3};
	for (int I = 1; I < 40; ++I) Stations.push_back(At.back() * I / 40.017);
	SplitsAndJoins(C, D, "Sample", Stations);
	SplitsAndJoins(C, Sample(.75, ECantPivot::LowRail), "750 mm", {55, 100, 150, 320});
	SplitsAndJoins(C, Sample(1.435), "1435 mm", {55, 100, 150, 320});
	SplitsAndJoins(C, Sample(1.524), "1524 mm", {55, 100, 150, 320});

	const FBuilt T = Built(D);
	const auto Try = [&](double S) { return Split(D, *T.Track, S, [] { return FTrackElementId{7, 1}; }); };
	C.True("Split beside a border", Has(Try(At[3] + .0005).Issues, EChange::NextToBorder));
	C.True("Split at the start", Has(Try(0).Issues, EChange::AtTrackEnd) && Has(Try(At.back()).Issues, EChange::AtTrackEnd));
	C.True("Split outside", Has(Try(-1).Issues, EChange::OutOfTrack) && Has(Try(1e9).Issues, EChange::OutOfTrack) && Has(Try(std::nan("")).Issues, EChange::OutOfTrack));
	C.True("Split beside the end of a vertical curve", Has(Try(100 + 23.5 + .0002).Issues, EChange::NextToPoint));
	const auto Border = Try(At[3]);
	C.True("Split between two elements cuts none", Border.IsValid() && !Border.bInside && Border.First.Horizontal.size() == 3 && Border.Second.Horizontal.front().Id == D.Horizontal[3].Id);
	const auto Inside = Try(At[3] + 5);
	C.True("A cut element keeps its ID in the first part", Inside.First.Horizontal.back().Id == D.Horizontal[3].Id && Inside.Second.Horizontal.front().Id != D.Horizontal[3].Id);

	// Large stations, and a curvature that is almost zero.
	auto Far = Sample();
	Far.Horizontal[0].Length = 60000;
	const auto Now = ElementBorders(Far);
	for (std::size_t I = 1; I < Far.Profile.size(); ++I) Far.Profile[I].Station += 60000 - 80.3;
	Far.Profile[1] = {30000, 233, 400};
	Far.Profile.back().Station = Now.back();
	for (std::size_t I = 1; I < Far.Cant.size(); ++I) Far.Cant[I].Station = Now[I];
	SplitsAndJoins(C, Far, "60 km", {30000.123, 29900, 60020, 60100, 60180});
	auto Flat = Sample();
	Flat.Horizontal[1].EndCurvature = Flat.Horizontal[2].StartCurvature = Flat.Horizontal[2].EndCurvature = Flat.Horizontal[3].StartCurvature = 1e-7;
	SplitsAndJoins(C, Flat, "Nearly straight", {100, 150, 270});
}

inline void JoinLimits(const FCheck& C)
{
	const auto D = Sample();
	const FBuilt T = Built(D);
	const auto R = Split(D, *T.Track, 180, [] { return FTrackElementId{7, 1}; });
	const FBuilt A = Built(R.First);
	const auto Try = [&](const std::function<void(FTrackAlignmentDesc&)>& Change, std::optional<double> Curve = {})
	{
		auto E = R.Second;
		Change(E);
		const FBuilt B = Built(E);
		C.True("Second track of a join is valid by itself", B.Track != nullptr);
		return Join(R.First, *A.Track, E, *B.Track, Curve);
	};
	C.True("Gap", Has(Try([](auto& E) { E.StartPosition.X += 2e-6; }).Issues, EChange::JoinPlace));
	C.True("Kink", Has(Try([](auto& E) { E.StartHeading += 2e-8; }).Issues, EChange::JoinHeading));
	C.True("Height", Has(Try([](auto& E) { for (auto& P : E.Profile) P.Elevation += .01; }).Issues, EChange::JoinHeight));
	C.True("Gauge", Has(Try([](auto& E) { E.GaugeParams.Gauge = .99; }).Issues, EChange::JoinGauge));
	C.True("Width", Has(Try([](auto& E) { E.GaugeParams.CantReferenceWidth += .01; }).Issues, EChange::JoinWidth));
	C.True("Pivot", Has(Try([](auto& E) { E.CantPivot = ECantPivot::LowRail; }).Issues, EChange::JoinPivot));
	C.True("Cant", Has(Try([](auto& E) { E.Cant[0].Cant += .002; }).Issues, EChange::JoinCant));
	const auto Small = Try([](auto& E) { E.StartPosition.X += 5e-7; for (auto& P : E.Profile) P.Elevation += 5e-7; });
	C.True("A small gap is closed and named", Small.IsValid() && Small.Shift > 6e-7 && Small.Shift < 1e-5);
	const FBuilt Closed = Built(Small.Track);
	Same(C, "Small gap: the first track stays", Differ(*T.Track, *Closed.Track, 0, 180, [](double X) { return X; }));
	const auto D2 = Differ(*T.Track, *Closed.Track, 180, 500, [](double X) { return X; });
	C.True("Small gap: everything else stays within the named movement", D2.Place <= Small.Shift + 1e-9 && D2.Height <= Small.Shift + 1e-9);
	const auto Bend = [](auto& E) { for (auto& P : E.Profile) P.Elevation += .01 * P.Station; };
	C.True("Another gradient needs a vertical curve", Has(Try(Bend).Issues, EChange::JoinGrade));
	const auto Curved = Try(Bend, 20);
	C.True("and is joined with one", Curved.IsValid());
	Proven(C, "Joined with a vertical curve", Curved.Track);
	C.True("A vertical curve without room", !Try(Bend, 500).IsValid());
	const auto Side = Try([](auto& E) { for (auto& H : E.Horizontal) if (H.StartCurvature == H.EndCurvature && H.StartCurvature > 0) { H.StartCurvature = H.EndCurvature = 1. / 400; break; } });
	C.True("A step of the curvature is noted", Side.IsValid() && Has(Side.Issues, EChange::CurvatureStep));
}

inline void Reverses(const FCheck& C)
{
	for (const auto Pivot : {ECantPivot::Centerline, ECantPivot::LowRail})
		for (const double Gauge : {.75, 1., 1.435, 1.6})
		{
			const auto D = Sample(Gauge, Pivot);
			const FBuilt T = Built(D);
			const auto R = Reverse(D, *T.Track);
			C.True("Reverse", R.IsValid());
			const FBuilt B = Proven(C, "Reversed", R.Track);
			if (!B.Track) continue;
			const double L = T.Track->GetHorizontalLength();
			Same(C, "Reversed", Differ(*T.Track, *B.Track, 0, L, [L](double S) { return L - S; }, true));
			C.True("First element was the last one", R.Track.Horizontal.front().Id == D.Horizontal.back().Id);
			C.Near("Map", MapStation(R.Map, 100).value_or(0), L - 100, 1e-9);
			const auto Back = Reverse(R.Track, *B.Track);
			const FBuilt Again = Built(Back.Track);
			Same(C, "Reversed twice", Differ(*T.Track, *Again.Track, 0, L, [](double S) { return S; }));
			bool bSame = Back.Track.Horizontal.size() == D.Horizontal.size() && Back.Track.Profile.size() == D.Profile.size() && Back.Track.Cant.size() == D.Cant.size();
			for (std::size_t I = 0; I < D.Horizontal.size() && bSame; ++I)
				bSame = D.Horizontal[I].Id == Back.Track.Horizontal[I].Id && D.Horizontal[I].Length == Back.Track.Horizontal[I].Length && D.Horizontal[I].StartCurvature == Back.Track.Horizontal[I].StartCurvature && D.Horizontal[I].EndCurvature == Back.Track.Horizontal[I].EndCurvature;
			C.True("Reversed twice: elements have the same bits", bSame);
			for (std::size_t I = 0; I < D.Profile.size() && bSame; ++I)
			{
				C.Near("Reversed twice: station", Back.Track.Profile[I].Station, D.Profile[I].Station, 1e-12);
				C.Near("Reversed twice: height", Back.Track.Profile[I].Elevation, D.Profile[I].Elevation, 1e-12);
			}
			for (std::size_t I = 0; I < D.Cant.size() && bSame; ++I) C.Near("Reversed twice: cant", Back.Track.Cant[I].Cant, D.Cant[I].Cant, 0);
		}
}

inline void Elements(const FCheck& C)
{
	const auto D = Sample();
	const FBuilt T = Built(D);
	const auto At = ElementBorders(D);
	const double L = At.back();
	const auto Pose = [&](const FTrackAlignmentDesc& E, std::size_t Elements) { return Integrate({E.StartPosition.X, E.StartPosition.Y, E.StartHeading}, {E.Horizontal.begin(), E.Horizontal.begin() + Elements}); };
	const auto SamePose = [&](const std::string& Label, FReferencePose A, FReferencePose B, double Tolerance = 1e-7)
	{
		C.Near(Label + " x", A.X, B.X, Tolerance);
		C.Near(Label + " y", A.Y, B.Y, Tolerance);
		C.Near(Label + " heading", WrapAngle(A.H - B.H), 0, 1e-10);
	};

	// Longer straight, heights stay: 10 m more behind the element, points inside keep their relative place.
	auto R = ChangeElement(D, {4, 110.1}, {});
	C.True("Longer straight", R.IsValid());
	Proven(C, "Longer straight", R.Track);
	const auto Now = ElementBorders(R.Track);
	C.Near("Total length", Now.back(), L + 10, 1e-9);
	C.Near("Point before stays", R.Track.Profile[2].Station, 260, 0);
	C.Near("Point behind moves", R.Track.Profile[3].Station, 430, 1e-9);
	C.Near("Height stays", R.Track.Profile[3].Elevation, 234.4, 0);
	C.Near("Cant goes with the border", R.Track.Cant[6].Station, Now[6], 0);
	SamePose("Before the element nothing moves", Pose(R.Track, 4), Pose(D, 4), 1e-12);
	C.Near("Map", MapStation(R.Map, 420).value_or(0), 430, 1e-9);
	C.Near("Map before", MapStation(R.Map, 20).value_or(0), 20, 1e-12);

	R = ChangeElement(D, {4, 110.1}, {EHold::Start, EHeights::KeepGrades});
	Proven(C, "Longer straight, same gradients", R.Track);
	const double G = (234.4 - 229) / 160;
	C.Near("Keep Gradients raises the points behind", R.Track.Profile[3].Elevation, 234.4 + 10 * G, 1e-9);
	C.Near("and the end", R.Track.Profile[4].Elevation, 234 + 10 * G, 1e-9);

	// A point inside the element
	auto Long = ChangeElement(D, {2, 241.4}, {});
	const auto Inside = std::find_if(D.Profile.begin(), D.Profile.end(), [&](const auto& P) { return P.Station > At[2] + 1 && P.Station < At[3] - 1; });
	const auto InsideCant = std::find_if(D.Cant.begin(), D.Cant.end(), [&](const auto& P) { return P.Station > At[2] + 1 && P.Station < At[3] - 1; });
	auto WithPoint = InsertProfilePoint(D, At[2] + 30, {}, 4);
	C.True("A point inside the arc", Inside == D.Profile.end() && InsideCant == D.Cant.end() ? WithPoint.IsValid() : true);
	const auto& Base = WithPoint.IsValid() ? WithPoint.Track : D;
	const auto LongPoint = ChangeElement(Base, {2, 2 * Base.Horizontal[2].Length}, {});
	int Followed = 0;
	for (std::size_t I = 0; I < Base.Profile.size() && LongPoint.IsValid(); ++I)
		if (const double S = Base.Profile[I].Station; S > At[2] + 1 && S < At[3] - 1)
		{
			++Followed;
			C.Near("A point inside keeps its place in the element", LongPoint.Track.Profile[I].Station - At[2], 2 * (S - At[2]), 1e-9);
		}
	C.True("There is a point inside", Followed > 0);
	Proven(C, "Longer arc", Long.Track);

	// The end stays, the start moves.
	R = ChangeElement(D, {4, 90}, {EHold::End, EHeights::KeepGrades});
	Proven(C, "Shorter straight with fixed end", R.Track);
	SamePose("End stays", Pose(R.Track, 9), Pose(D, 9));
	C.Near("Height of the end stays", R.Track.Profile.back().Elevation, 234, 1e-12);

	// Radius
	R = ChangeElement(D, {2, {}, 1. / 250}, {});
	C.True("Transitions follow", R.IsValid() && R.Track.Horizontal[1].EndCurvature == 1. / 250 && R.Track.Horizontal[3].StartCurvature == 1. / 250 && Has(R.Issues, EChange::TransitionFollows));
	C.True("No step of the curvature", Built(R.Track).Track->GetCurvatureJumps().empty());
	Proven(C, "Radius 250", R.Track);
	R = ChangeElement(D, {2, {}, 1. / 250}, {EHold::Start, EHeights::KeepHeights, false});
	C.True("Without them the step is noted", R.IsValid() && Has(R.Issues, EChange::CurvatureStep));
	R = ChangeElement(D, {2, {}, -1. / 200}, {});
	Proven(C, "Curve to the other side", R.Track);

	// Fixed ends: the plan before the first and behind the last straight stays.
	for (const std::size_t Element : {1, 2, 3, 6})
		for (const double F : {.8, .93, 1.05, 1.1})
		{
			const bool bArc = Element == 2 || Element == 6;
			std::vector<FElementChange> Changes{{Element, D.Horizontal[Element].Length * F}};
			if (bArc) Changes.push_back({Element, {}, D.Horizontal[Element].StartCurvature * F});
			for (const auto& Change : Changes)
			{
				const std::string Label = "Fixed ends, element " + std::to_string(Element) + (Change.Length ? " length" : " radius");
				R = ChangeElement(D, Change, {EHold::Both});
				C.True(Label, R.IsValid());
				if (!R.IsValid()) continue;
				Proven(C, Label, R.Track);
				SamePose(Label + " end", Pose(R.Track, 9), Pose(D, 9));
				const std::size_t Fixed = Element < 4 ? 5 : 4;
				SamePose(Label + " the other curve", Element < 4 ? Pose(R.Track, 5) : Pose(R.Track, 4), Pose(D, Fixed));
				const FBuilt Y = Built(R.Track);
				C.True(Label + ": ends fit a neighbour", Compare(EndOf(*T.Track), Reverse(EndOf(*Y.Track))).IsContinuous() && Compare(Reverse(EndOf(*T.Track, true)), EndOf(*Y.Track, true)).IsContinuous());
				C.True(Label + ": no step", Built(R.Track).Track->GetCurvatureJumps().empty());
				if (Change.Length) C.Near(Label + ": wanted value", R.Track.Horizontal[Element].Length, *Change.Length, 0);
			}
		}
	// Few points of heights: either both ends keep height and gradient, or the change is refused.
	{
		FTrackAlignmentDesc Simple = D;
		Simple.Horizontal = {Piece(100, 0, 0), Piece(140, 1. / 200, 1. / 200), Piece(100, 0, 0)};
		for (std::size_t I = 0; I < 3; ++I) Simple.Horizontal[I].Id = {7, I + 1};
		Simple.Cant = {{0, 0}, {340, 0}};
		const std::vector<std::pair<std::vector<FProfilePointDesc>, bool>> Cases = {
			{{{0, 10}, {340, 10}}, true}, {{{0, 10}, {340, 13.4}}, false}, {{{0, 10}, {170, 11.7, 20}, {340, 13.4}}, false},
			{{{0, 10}, {170, 13.4, 20}, {340, 11.7}}, true}, {{{0, 10}, {60, 10.6, 20}, {300, 15.4, 20}, {340, 15}}, true}};
		for (const auto& [Profile, bPossible] : Cases)
		{
			Simple.Profile = Profile;
			const std::string Label = "Fixed ends, heights " + std::to_string(&Profile - &Cases[0].first) + " points " + std::to_string(Profile.size());
			const auto Was = Built(Simple);
			const auto Changed = ChangeElement(Simple, {1, {}, 1. / 220}, {EHold::Both});
			C.True(Label, Was.Track && Changed.IsValid() == bPossible && (bPossible || Has(Changed.Issues, EChange::FixedGrade)));
			if (!Changed.IsValid() || !Was.Track) continue;
			const auto Is = Built(Changed.Track);
			C.True(Label + ": length differs", std::abs(Edit::LengthOf(Changed.Track) - 340) > .1);
			C.True(Label + ": both ends fit", Is.Track && Compare(EndOf(*Was.Track), Reverse(EndOf(*Is.Track))).IsContinuous() && Compare(Reverse(EndOf(*Was.Track, true)), EndOf(*Is.Track, true)).IsContinuous());
		}
		C.True("Fixed ends: length and radius at once", !ChangeElement(Simple, {1, 130., 1. / 220}, {EHold::Both}).IsValid());
	}
	const auto Fixed = [&](const FElementChange& Change, EChange Code) { const auto X = ChangeElement(D, Change, {EHold::Both}); return !X.IsValid() && Has(X.Issues, Code); };
	C.True("Fixed: a straight has no solution of its own", Fixed({4, 90}, EChange::FixedStraight));
	C.True("Fixed: too large radius", Fixed({2, {}, 1. / 2000}, EChange::FixedNoSpace));
	C.True("Fixed: too long transition", Fixed({1, 300}, EChange::FixedTransition));
	auto Bare = D;
	Bare.Horizontal.erase(Bare.Horizontal.begin());
	Bare.Profile = {{0, 0}, {Edit::LengthOf(Bare), 0}};
	Bare.Cant = {{0, 0}, {Edit::LengthOf(Bare), 0}};
	C.True("Fixed: no straight on one side", Has(ChangeElement(Bare, {1, {}, 1. / 220}, {EHold::Both}).Issues, EChange::FixedNeighbours));
	auto Shift = D;
	Shift.Horizontal = {Piece(50, 0, 0), Piece(60, 1. / 200, 1. / 200), Piece(60, -1. / 200, -1. / 200), Piece(50, 0, 0)};
	Shift.Profile = {{0, 0}, {220, 0}};
	Shift.Cant = {{0, 0}, {220, 0}};
	C.True("Fixed: parallel tangents", Has(ChangeElement(Shift, {1, {}, 1. / 220}, {EHold::Both}).Issues, EChange::FixedParallel));

	const auto Refused = [&](const FElementChange& Change, EChange Code) { const auto X = ChangeElement(D, Change, {}); return !X.IsValid() && Has(X.Issues, Code); };
	C.True("Length 0", Refused({0, 0.}, EChange::TooShort) && Refused({0, -5.}, EChange::TooShort));
	C.True("Not a number", Refused({0, std::nan("")}, EChange::NotFinite) && Refused({2, {}, std::nan("")}, EChange::NotFinite) && Refused({2, {}, INFINITY}, EChange::NotFinite));
	C.True("Radius below 1 m", Refused({2, {}, 1.2}, EChange::Radius));
	C.True("A straight stays straight", Refused({0, {}, .01}, EChange::Kind) && Refused({2, {}, 0.}, EChange::Kind));
	C.True("More than a circle", Refused({2, 1300}, EChange::FullCircle));
	C.True("A transition needs two radii", Refused({1, {}, {}, 0.}, EChange::Kind) || Refused({1, {}, {}, 0.}, EChange::SameCurvature));
	C.True("No such element", Refused({99, 5}, EChange::OutOfTrack));
	C.True("Vertical curves that would overlap", Refused({2, 20}, EChange::CurveOverlap));

	const auto M = MoveTrack(D, {100., 200., 0.5, 300.});
	C.True("Move", M.IsValid() && M.Track.StartPosition.X == 100 && M.Track.StartHeading == .5);
	C.Near("Move: shape of the heights stays", M.Track.Profile[2].Elevation - M.Track.Profile[0].Elevation, 229 - 231.5, 1e-12);
	Proven(C, "Moved", M.Track);
}

/** A grip that is dragged to a place its element can reach gets there. */
inline void Drags(const FCheck& C)
{
	const auto D = Sample();
	const auto Grip = [](const FTrackAlignmentDesc& T, std::size_t I, EGrip G)
	{
		std::vector<FHorizontalElementDesc> E(T.Horizontal.begin(), T.Horizontal.begin() + I + (G == EGrip::Start ? 0 : 1));
		if (G == EGrip::Middle) E.back().Length /= 2;
		const auto P = Integrate({T.StartPosition.X, T.StartPosition.Y, T.StartHeading}, E);
		return FTrackVec2{P.X, P.Y};
	};
	int Tried = 0;
	for (std::size_t I = 0; I < D.Horizontal.size(); ++I)
		for (const auto G : {EGrip::Start, EGrip::End, EGrip::Middle})
			for (const auto Hold : {EHold::Start, EHold::End, EHold::Both})
				for (const double Factor : {0.8, 1.15})
				{
					const auto& E = D.Horizontal[I];
					if (G == EGrip::Middle && E.Type != EHorizontalElementType::Arc) continue;
					const auto Rules = RulesOf(G, {Hold});
					FElementChange Wanted{I};
					(G == EGrip::Middle ? Wanted.StartCurvature : Wanted.Length) = Factor * (G == EGrip::Middle ? E.StartCurvature : E.Length);
					const auto Goal = ChangeElement(D, Wanted, Rules);
					if (!Goal.IsValid()) continue;
					const std::string Label = "Drag " + std::to_string(I) + "/" + std::to_string(int(G)) + "/" + std::to_string(int(Hold)) + " by " + std::to_string(Factor);
					const auto Place = Grip(Goal.Track, I, G);
					const auto Found = Drag(D, I, G, Place, {Hold});
					C.True(Label, Found.has_value());
					if (!Found) continue;
					++Tried;
					const auto Reached = ChangeElement(D, *Found, Rules);
					C.True(Label + " is possible", Reached.IsValid());
					C.Near(Label + " reaches the place", Length(Grip(Reached.Track, I, G) - Place), 0, 1e-5);
				}
	C.True("Many grips", Tried > 20);
	// Rounded values
	const auto Rounded = Drag(D, 0, EGrip::End, Grip(D, 0, EGrip::End) + FTrackVec2{0.0123, 0.04}, {}, 0.01);
	C.True("Rounded length", Rounded && Rounded->Length && std::abs(*Rounded->Length * 100 - std::round(*Rounded->Length * 100)) < 1e-9);
	C.True("A straight has no radius", !Drag(D, 0, EGrip::Middle, {5, 5}, {}));

	// Two changes in one map
	const auto A = ChangeElement(D, {1, D.Horizontal[1].Length * 1.2}, {});
	const auto B = ChangeElement(A.Track, {3, D.Horizontal[3].Length * 0.7}, {});
	const auto Both = Chain(A.Map, B.Map);
	const auto Turned = Chain(Both, std::vector<FStationPiece>{{0, Edit::LengthOf(B.Track), Edit::LengthOf(B.Track), 0}});
	for (double S = 0; S <= Edit::LengthOf(D); S += 3.7)
	{
		const auto Step = MapStation(A.Map, S);
		C.Near("Chained station", MapStation(Both, S).value_or(-1), MapStation(B.Map, *Step).value_or(-2), 1e-9);
		C.Near("Chained and turned", MapStation(Turned, S).value_or(-1), Edit::LengthOf(B.Track) - *MapStation(Both, S), 1e-9);
	}
	const auto Back = Chain(std::vector<FStationPiece>{{0, 10, 10, 0}}, std::vector<FStationPiece>{{0, 4, 0, 8}, {4, 10, 8, 14}});
	C.Near("Turned first", MapStation(Back, 8).value_or(-1), 4, 1e-12);
	C.Near("Turned first, other piece", MapStation(Back, 1).value_or(-1), 13, 1e-12);
}

inline void ProfilePoints(const FCheck& C)
{
	const auto D = Sample();
	const FBuilt T = Built(D);
	std::size_t I = 0;
	auto R = InsertProfilePoint(D, 180, {}, 20, &I);
	C.True("Insert", R.IsValid() && I == 2 && R.Track.Profile.size() == 6);
	Same(C, "Insert without height keeps the shape", Differ(*T.Track, *Built(R.Track).Track, 0, T.Track->GetHorizontalLength(), [](double S) { return S; }));
	R = InsertProfilePoint(D, 180, 230., 20);
	Proven(C, "Insert with height", R.Track);
	C.True("Insert inside a vertical curve", Has(InsertProfilePoint(D, 105, {}, 20).Issues, EChange::InsideCurve));
	C.True("Insert at the end", Has(InsertProfilePoint(D, 0, {}, 20).Issues, EChange::OutOfTrack));
	C.True("Insert without room", Has(InsertProfilePoint(D, 123.503, {}, 20).Issues, EChange::NoRoom));
	C.True("Less room makes the curve shorter", InsertProfilePoint(D, 130, {}, 20).Track.Profile[2].VerticalCurveLength < 13.1);

	R = MoveProfilePoint(D, 2, 250, 228.5);
	Proven(C, "Move", R.Track);
	C.True("Later points stay", R.Track.Profile[3].Elevation == 234.4);
	R = MoveProfilePoint(D, 2, {}, 230, EHeights::KeepGrades);
	C.Near("Keep Gradients: later points rise", R.Track.Profile[4].Elevation, 235, 1e-12);
	C.Near("Keep Gradients: gradient behind", (R.Track.Profile[3].Elevation - R.Track.Profile[2].Elevation) / 160, (234.4 - 229) / 160, 1e-15);
	C.True("Over the next point", Has(MoveProfilePoint(D, 2, 430, {}).Issues, EChange::PointOrder));
	C.True("Vertical curves meet", Has(MoveProfilePoint(D, 2, 160, {}).Issues, EChange::CurveOverlap));
	C.True("The ends have no other station", Has(MoveProfilePoint(D, 0, 5, {}).Issues, EChange::EndPoint));
	C.True("Too steep", Has(MoveProfilePoint(D, 2, {}, 400).Issues, EChange::GradeLimit));
	C.True("Not a number", Has(MoveProfilePoint(D, 2, {}, std::nan("")).Issues, EChange::NotFinite));

	const std::size_t Two[] = {1, 2};
	R = RaiseProfilePoints(D, Two, .5);
	C.True("Raise two", R.IsValid() && R.Track.Profile[1].Elevation == 233.5 && R.Track.Profile[2].Elevation == 229.5 && R.Track.Profile[3].Elevation == 234.4);
	R = DeleteProfilePoints(D, Two);
	C.True("Delete two", R.IsValid() && R.Track.Profile.size() == 3);
	const std::size_t End[] = {0};
	C.True("The ends stay", Has(DeleteProfilePoints(D, End).Issues, EChange::EndPoint));

	// Radius = L / |g2 - g1|, written out with the numbers of the sample.
	const double G1 = 1.5 / 100, G2 = -4. / 160, G3 = 5.4 / 160;
	const auto Info = Describe(D.Profile);
	C.Near("Radius", Info[1].Radius, 47 / (G1 - G2), 1e-9);
	C.True("Crest and sag", Info[1].bCrest && !Info[2].bCrest);
	for (const std::size_t P : {1, 2, 3})
	{
		// The highest or lowest place, found by search.
		double Best = 0, Z = 0;
		for (int J = 0; J <= 20000; ++J)
		{
			const double S = Info[P].Begin + (Info[P].End - Info[P].Begin) * J / 20000, H = HeightReference(D.Profile, S);
			if (J == 0 || (Info[P].bCrest ? H > Z : H < Z)) { Z = H; Best = S; }
		}
		const bool bInside = Best > Info[P].Begin + .01 && Best < Info[P].End - .01;
		C.True("Extreme inside", Info[P].Extreme.has_value() == bInside);
		if (!Info[P].Extreme) continue;
		C.Near("Extreme place", *Info[P].Extreme, Best, .005);
		C.Near("Extreme height", Info[P].ExtremeElevation, Z, 1e-7);
	}
	const std::size_t One[] = {2};
	R = SetVerticalCurves(D, One, {}, 1000.);
	C.Near("Length from the radius", R.Track.Profile[2].VerticalCurveLength, 1000 * (G3 - G2), 1e-9);
	Proven(C, "Vertical radius 1000", R.Track);
	C.True("Overlap", Has(SetVerticalCurves(D, One, 280., {}).Issues, EChange::CurveOverlap));
	C.True("Length 0 would be a kink", Has(SetVerticalCurves(D, One, 0., {}).Issues, EChange::NoRoom));

	R = SetGrade(D, 1, 3, {});
	C.True("Constant gradient between two points", R.IsValid() && R.Track.Profile.size() == 4);
	C.Near("Height in the middle", HeightReference(R.Track.Profile, 250), 233 + 1.4 * 150 / 320, 1e-9);
	R = SetGrade(D, 1, 2, -.01, EHeights::KeepGrades);
	C.Near("Gradient by number", (R.Track.Profile[2].Elevation - 233) / 160, -.01, 1e-15);
	C.Near("Later gradients stay", R.Track.Profile[3].Elevation - R.Track.Profile[2].Elevation, 5.4, 1e-12);
	Proven(C, "Gradient by number", R.Track);

	R = SetHeightAt(D, 340, 231, 10);
	C.True("Height at a station", R.IsValid() && R.Track.Profile.size() == 6);
	C.True("Height at an existing point", SetHeightAt(D, 260, 229.2, 10).Track.Profile.size() == 5);
	// The track has the wanted height, also inside of vertical curves and beside them, whatever happens to the later points.
	for (const auto Rule : {EHeights::KeepHeights, EHeights::KeepGrades})
		for (double S = 0; S <= D.Profile.back().Station; S += D.Profile.back().Station / 97)
		{
			const double Z = HeightReference(D.Profile, S) + .07;
			const auto H = SetHeightAt(D, S, Z, 10, Rule);
			C.True("Height anywhere", H.IsValid());
			if (H.IsValid()) C.Near("Height anywhere: value", HeightReference(H.Track.Profile, S), Z, 1e-6);
		}
	{ // Two points 1.1 m apart, as track laid on terrain has them: no steep step between them.
		auto Close = D;
		const auto At = Close.Profile[2];
		Close.Profile = {Close.Profile.front(), {At.Station, At.Elevation, .3}, {At.Station + 1.1, At.Elevation + .01, .4}, Close.Profile.back()};
		const auto H = SetHeightAt(Close, At.Station + .5, At.Elevation + 1.5, 30);
		C.True("Points close together", H.IsValid() && H.Track.Profile.size() == 4);
		if (H.IsValid()) C.Near("Points close together: value", HeightReference(H.Track.Profile, At.Station + .5), At.Elevation + 1.5, 1e-6);
	}
	R = SetGradeBetween(D, 310, 370, .02, 5);
	Proven(C, "Gradient between stations", R.Track);
	C.Near("Gradient between stations: value", (HeightReference(R.Track.Profile, 360) - HeightReference(R.Track.Profile, 320)) / 40, .02, 1e-12);

	// A saved point without vertical curve on a constant gradient does not block a change.
	auto Plain = Sample();
	Plain.Profile.insert(Plain.Profile.begin() + 2, {180, 231, 0});
	C.True("Superfluous point", BuildPart(Plain) && ChangeElement(Plain, {4, 111}, {}).IsValid() && ChangeElement(Plain, {4, 111}, {}).Track.Profile.size() == 5);
}

inline void CantPoints(const FCheck& C)
{
	const auto D = Sample();
	const FBuilt T = Built(D);
	const auto At = ElementBorders(D);
	std::size_t I = 0;
	auto R = InsertCantPoint(D, 180, {}, &I);
	C.True("Insert cant", R.IsValid() && I == 3);
	Same(C, "Insert cant keeps the shape", Differ(*T.Track, *Built(R.Track).Track, 0, At.back(), [](double S) { return S; }));
	R = MoveCantPoint(R.Track, I, 190., .06);
	Proven(C, "Move cant", R.Track);
	bool bSamePlan = true;
	for (std::size_t J = 0; J < D.Horizontal.size(); ++J) bSamePlan &= D.Horizontal[J].Length == R.Track.Horizontal[J].Length && D.Horizontal[J].EndCurvature == R.Track.Horizontal[J].EndCurvature;
	for (std::size_t J = 0; J < D.Profile.size(); ++J) bSamePlan &= D.Profile[J].Elevation == R.Track.Profile[J].Elevation && D.Profile[J].VerticalCurveLength == R.Track.Profile[J].VerticalCurveLength;
	C.True("Cant changes neither plan nor heights", bSamePlan);
	C.Near("A point beside a border belongs to it", MoveCantPoint(D, 2, At[2] + .0004, {}).Track.Cant[2].Station, At[2], 0);
	C.Near("Beside a vertical curve it keeps distance", std::abs(InsertCantPoint(D, 123.5002, .01).Track.Cant[3].Station - 123.5), 0, .00101);
	C.True("Order", Has(MoveCantPoint(D, 2, At[3] + 1, {}).Issues, EChange::PointOrder));
	C.True("Ends", Has(MoveCantPoint(D, 0, 3., {}).Issues, EChange::EndPoint));
	C.True("Cant beyond the rails is refused by the builder", !BuildPart(MoveCantPoint(D, 2, {}, 2.).Track));
	const std::size_t Points[] = {2, 3};
	R = SetCant(D, Points, -.03);
	C.True("Several points", R.IsValid() && R.Track.Cant[2].Cant == -.03 && R.Track.Cant[3].Cant == -.03);
	R = DeleteCantPoints(D, Points);
	C.True("Delete cant", R.IsValid() && R.Track.Cant.size() == D.Cant.size() - 2);
	Proven(C, "Delete cant", R.Track);
	FTrackValidationPolicy Policy;
	Policy.bWarnCantRampTransitionMismatch = true;
	FTrackBuildReport Report;
	FTrackAlignmentBuilder::Build(D, Policy, Report);
	C.True("Ramps on transitions give no warning", Report.Issues.empty());
	FTrackAlignmentBuilder::Build(MoveCantPoint(D, 2, At[2] - 5, {}).Track, Policy, Report);
	C.True("A ramp beside its transition is reported", std::any_of(Report.Issues.begin(), Report.Issues.end(), [](const auto& X) { return X.Code == ETrackIssueCode::CantRampTransitionMismatch; }));
}

/** Heights from the terrain: the limits hold for every place of the finished track, and what is fixed stays. */
inline void FromGround(const FCheck& C)
{
	const auto Straight = [](double L, double Z0, double Z1)
	{
		auto D = Sample();
		D.Horizontal.resize(1);
		D.Horizontal[0].Type = EHorizontalElementType::Straight;
		D.Horizontal[0].StartCurvature = D.Horizontal[0].EndCurvature = 0;
		D.Horizontal[0].Length = L;
		D.Profile = {{0, Z0, 0}, {L, Z1, 0}};
		D.Cant = {{0, 0}, {L, 0}};
		return D;
	};
	const auto Sampled = [](double L, auto&& Z, double Step = 5)
	{
		std::vector<FGroundPoint> G;
		for (double S = 0; S < L; S += Step) G.push_back({S, Z(S)});
		G.push_back({L, Z(L)});
		return G;
	};
	// Gradient from differences of the heights of the builder, curvature from second differences.
	const auto Limits = [&C](const std::string& Name, const FTrackAlignmentDesc& D, double From, double To, double Grade, double Radius)
	{
		const auto B = Built(D);
		C.True(Name + ": built" + Why(D), !!B.Track);
		if (!B.Track) return;
		double Steepest = 0, Tightest = 0;
		const double H = 2;
		for (double S = From + H; S <= To - H; S += H)
		{
			const auto Z = [&](double X) { return B.Track->EvaluateElevation(FStation(X)).Value; };
			const double A = Z(S - H), M = Z(S), E = Z(S + H);
			Steepest = (std::max)({Steepest, std::abs(M - A) / H, std::abs(E - M) / H});
			Tightest = (std::max)(Tightest, std::abs(E - 2 * M + A) / (H * H));
		}
		C.True(Name + ": gradient " + std::to_string(Steepest), Steepest <= Grade + 1e-9);
		C.True(Name + ": vertical radius " + std::to_string(1 / Tightest), Tightest <= 1.001 / Radius);
		double Worst = 0;
		for (const auto& I : Describe(D.Profile))
			if (I.Begin >= From - 1e-6 && I.End <= To + 1e-6) Worst = (std::max)({Worst, std::abs(I.GradeBefore), std::abs(I.GradeAfter)});
		C.True(Name + ": no gradient above the limit entered", Worst <= Grade + 1e-9);
		for (const auto& I : Describe(D.Profile))
			if (I.Radius > 0 && I.Begin >= From - 1e-6 && I.End <= To + 1e-6) C.True(Name + ": no radius below the one entered " + std::to_string(I.Radius), I.Radius >= Radius * (1 - 1e-9));
	};

	{ // Terrain that is itself a track: found again.
		auto D = Straight(3000, 100, 112);
		std::vector<FProfilePointDesc> Known{{0, 100, 0}, {700, 114, 60}, {1500, 106, 60}, {2400, 124, 80}, {3000, 112, 0}};
		const auto G = Sampled(3000, [&](double S) { return HeightReference(Known, S); });
		const auto R = ProfileFromGround(D, G, {0, 1, .025, 800});
		C.True("From ground, known profile", R.IsValid());
		if (R.IsValid())
		{
			double Worst = 0;
			for (double S = 0; S <= 3000; S += 7) Worst = (std::max)(Worst, std::abs(HeightReference(R.Track.Profile, S) - HeightReference(Known, S)));
			C.True("From ground, known profile: largest difference " + std::to_string(Worst), Worst < .35);
			C.True("From ground, known profile: few points", R.Track.Profile.size() <= 7);
			C.Near("From ground, start height", R.Track.Profile.front().Elevation, 100, 0);
			C.Near("From ground, end height", R.Track.Profile.back().Elevation, 112, 0);
			Limits("From ground, known profile", R.Track, 0, 3000, .025, 800);
		}
	}
	std::mt19937 Random(20);
	std::uniform_real_distribution<double> U(0, 1);
	int Found = 0;
	for (int I = 0; I < 60; ++I)
	{
		const double L = 300 + 2500 * U(Random), W1 = 150 + 900 * U(Random), W2 = 60 + 200 * U(Random), A1 = W1 * .008 * U(Random), A2 = W2 * .006 * U(Random), Grade = .008 + .05 * U(Random), Radius = 200 + 4000 * U(Random), Above = 2 * U(Random) - 1;
		const auto Hill = [=](double S) { return 200 + A1 * std::sin(S / W1 * 6.28) + A2 * std::cos(S / W2 * 6.28); };
		auto D = Straight(L, Hill(0), Hill(L));
		const auto G = Sampled(L, Hill, 1 + 4 * U(Random));
		const std::string Name = "From ground, random " + std::to_string(I);
		if (I % 3 == 1) // between two points inside: outside nothing changes
		{
			const double S1 = L * .2, S2 = L * .85;
			D.Profile = {{0, Hill(S1) - .004 * S1, 0}, {S1, Hill(S1), 4}, {S2, Hill(S2), 4}, {L, Hill(S2) + .006 * (L - S2), 0}};
			const auto R = ProfileFromGround(D, G, {1, 2, Grade, Radius, Above});
			if (!R.IsValid()) continue;
			++Found;
			Limits(Name, R.Track, S1, S2, Grade, Radius);
			const auto& P = R.Track.Profile;
			C.Near(Name + ": first height", P[1].Elevation, D.Profile[1].Elevation, 1e-6);
			C.Near(Name + ": last height", P[P.size() - 2].Elevation, D.Profile[2].Elevation, 1e-6);
			C.Near(Name + ": before", ElevationAt(P, S1 / 4), ElevationAt(D.Profile, S1 / 4), P[1].Station - P[1].VerticalCurveLength / 2 > S1 / 4 ? 1e-9 : 1);
			C.Near(Name + ": behind", P.back().Elevation, D.Profile.back().Elevation, 0);
		}
		else
		{
			const bool bKeep = I % 3 == 2;
			if (bKeep) D.Profile = {{0, Hill(0), 0}, {L * .3, Hill(0) + .003 * L * .3, 2}, {L * .7, Hill(L) - .005 * L * .3, 2}, {L, Hill(L), 0}};
			FGroundWish Wish{0, D.Profile.size() - 1, Grade, Radius, Above, bKeep, bKeep};
			const auto R = ProfileFromGround(D, G, Wish);
			if (!R.IsValid()) continue;
			++Found;
			Limits(Name, R.Track, 0, L, Grade, Radius);
			if (!bKeep) continue;
			const auto Old = Describe(D.Profile), New = Describe(R.Track.Profile);
			C.Near(Name + ": gradient at the start", New.front().GradeAfter, Old.front().GradeAfter, 1e-10);
			C.Near(Name + ": gradient at the end", New.back().GradeBefore, Old.back().GradeBefore, 1e-10);
		}
	}
	C.True("From ground: most random parts have a profile: " + std::to_string(Found), Found >= 40);

	auto D = Straight(1000, 100, 130);
	auto Flat = Sampled(1000, [](double) { return 100.; });
	auto Refused = [&](const std::string& Name, const FChanged& R, EChange Code) { C.True(Name, !R.IsValid() && R.Issues.back().Code == Code); return R.Issues.empty() ? 0. : R.Issues.back().Value; };
	C.Near("From ground: needed gradient", Refused("From ground: too steep", ProfileFromGround(D, Flat, {0, 1, .025, 500}), EChange::GroundGrade), .03, 1e-12);
	Refused("From ground: no limits", ProfileFromGround(D, Flat, {0, 1, 0, 500}), EChange::GroundLimits);
	Refused("From ground: no radius", ProfileFromGround(D, Flat, {0, 1, .04, NAN}), EChange::GroundLimits);
	Refused("From ground: no part", ProfileFromGround(D, Flat, {1, 1, .04, 500}), EChange::OutOfTrack);
	Refused("From ground: data too short", ProfileFromGround(D, std::span(Flat).first(100), {0, 1, .04, 500}), EChange::GroundGap);
	auto Dense = Sampled(1000, [](double) { return 100.; }, 1);
	for (int I = 451; I < 455; ++I) Dense[I].Height = NAN;
	Refused("From ground: gap between two compared places", ProfileFromGround(D, Dense, {0, 1, .04, 500}), EChange::GroundGap);
	Dense.erase(Dense.begin() + 100, Dense.begin() + 455);
	Refused("From ground: heights missing altogether", ProfileFromGround(D, Dense, {0, 1, .04, 500}), EChange::GroundGap);
	C.True("From ground: exactly the limit", ProfileFromGround(D, Flat, {0, 1, .03, 500}).IsValid());
	for (const double L : {333.3, 777.7, 1234.567, 3000.1, 7654.321})
		for (const double Rise : {7.7, 13.1, -19.9})
		{
			const auto R = ProfileFromGround(Straight(L, 100.1, 100.1 + Rise), Sampled(L, [](double) { return 90.; }), {0, 1, std::abs(Rise) / L, 500});
			C.True("From ground: exactly the needed gradient, " + std::to_string(L) + " m", R.IsValid());
		}
	{
		auto Q = Straight(1000, 100, 100);
		Q.Profile.insert(Q.Profile.begin() + 1, {950, 100, 0});
		auto Hole = Sampled(1000, [](double) { return 100.; }, 1);
		Hole.erase(Hole.begin() + 901, Hole.end() - 1);
		Refused("From ground: gap over the end of the part", ProfileFromGround(Q, Hole, {0, 1, .04, 500}), EChange::GroundGap);
	}
	C.True("From ground: huge radius", ProfileFromGround(D, Flat, {0, 1, .04, 1e300}).IsValid());
	C.True("Height beside the track", Has(SetHeightAt(D, -5, 100, 30, EHeights::KeepHeights).Issues, EChange::OutOfTrack) && Has(SetHeightAt(D, 1001, 100, 30, EHeights::KeepHeights).Issues, EChange::OutOfTrack));
	Flat[90].Height = NAN;
	const auto Gap = ProfileFromGround(D, Flat, {0, 1, .04, 500});
	Refused("From ground: gap", Gap, EChange::GroundGap);
	C.Near("From ground: place of the gap", Gap.Issues.back().Station, 450, 5.1);
}

/** Places that are hard to cut: beside and just inside of the ends of vertical curves, and very short elements. */
/** Every piece lies where the track was, all IDs are different, and the maps cover the track without a gap. */
inline FIntervalCut CutsInterval(const FCheck& C, const FBuilt& T, const std::string& Name, double S0, double S1, bool bExpected = true, double Tolerance = 1e-9)
{
	const std::string Label = Name + " " + std::to_string(S0) + " to " + std::to_string(S1);
	std::uint64_t Last = 0;
	const auto R = CutInterval(T.Desc, *T.Track, S0, S1, [&Last] { return FTrackElementId{9, ++Last}; });
	C.True(Label, R.IsValid() == bExpected);
	if (!R.IsValid() || !bExpected) return R;
	const double L = T.Track->GetHorizontalLength();
	std::vector<FTrackElementId> Ids;
	std::vector<FStationPiece> Maps;
	double Sum = 0;
	std::optional<FBuilt> Previous;
	const auto Piece = [&](const char* Which, const FTrackAlignmentDesc& D, const std::vector<FStationPiece>& Map, double From)
	{
		const FBuilt B = Built(D);
		C.True(Label + Which + ": can be built", B.Track != nullptr);
		if (!B.Track) return;
		Meshable(C, Label + Which, B);
		Same(C, Label + Which, Differ(*B.Track, *T.Track, 0, B.Track->GetHorizontalLength(), [From](double X) { return X + From; }), Tolerance);
		C.True(Label + Which + ": one map", Map.size() == 1);
		C.Near(Label + Which + ": map begins", Map[0].From0, From, 0);
		C.Near(Label + Which + ": map ends", Map[0].To1, B.Track->GetHorizontalLength(), 0);
		C.True(Label + Which + ": gauge and pivot stay", D.GaugeParams.Gauge == T.Desc.GaugeParams.Gauge && D.GaugeParams.CantReferenceWidth == T.Desc.GaugeParams.CantReferenceWidth && D.CantPivot == T.Desc.CantPivot);
		for (const auto& E : D.Horizontal) Ids.push_back(E.Id);
		if (Previous) C.True(Label + Which + ": meets the piece before", Compare(EndOf(*Previous->Track), Reverse(EndOf(*B.Track, true))).IsContinuous());
		Previous = B;
		Maps.insert(Maps.end(), Map.begin(), Map.end());
		Sum += B.Track->GetHorizontalLength();
	};
	if (R.Before) Piece(", before", *R.Before, R.BeforeMap, 0);
	Piece(", inside", R.Inside, R.InsideMap, R.From);
	if (R.After) Piece(", after", *R.After, R.AfterMap, R.To);
	C.Near(Label + ": lengths", Sum, L, 1e-9);
	C.True(Label + ": map without gap", Maps.front().From0 == 0 && Maps.back().From1 == L);
	for (std::size_t I = 1; I < Maps.size(); ++I) C.Near(Label + ": maps touch", Maps[I].From0, Maps[I - 1].From1, 0);
	for (std::size_t I = 0; I < Ids.size(); ++I)
		for (std::size_t J = 0; J < I; ++J) C.True(Label + ": every ID once", !(Ids[I] == Ids[J]));
	const auto& Head = R.Before ? *R.Before : R.Inside;
	C.True(Label + ": the start keeps every bit", Head.StartPosition.X == T.Desc.StartPosition.X && Head.StartPosition.Y == T.Desc.StartPosition.Y && Head.StartHeading == T.Desc.StartHeading);
	return R;
}
inline void CutIntervals(const FCheck& C)
{
	const FBuilt T = Built(Sample());
	const auto& D = T.Desc;
	const auto At = ElementBorders(D);
	const double L = At.back();
	const auto Id = [&D](std::size_t I) { return D.Horizontal[I].Id; };

	// Inside of one element: three pieces, and the first keeps the ID.
	auto R = CutsInterval(C, T, "One element", 20, 40);
	C.True("Three pieces of one element", R.Before && R.After && R.Before->Horizontal.back().Id == Id(0) && !(R.Inside.Horizontal[0].Id == Id(0)) && !(R.After->Horizontal[0].Id == Id(0)) && R.After->Horizontal[1].Id == Id(1));
	// At the start: the rest behind keeps it.
	R = CutsInterval(C, T, "Start", 0, 30);
	C.True("At the start", !R.Before && R.BeforeMap.empty() && R.After->Horizontal[0].Id == Id(0) && !(R.Inside.Horizontal[0].Id == Id(0)));
	R = CutsInterval(C, T, "End", L - 30, L);
	C.True("At the end", !R.After && R.AfterMap.empty() && R.Before->Horizontal.back().Id == Id(8) && !(R.Inside.Horizontal[0].Id == Id(8)));
	R = CutsInterval(C, T, "Whole", 0, L);
	C.True("Whole track", !R.Before && !R.After && R.Inside.Horizontal.size() == D.Horizontal.size() && R.Inside.Horizontal[0].Id == Id(0));
	R = CutsInterval(C, T, "Whole within the tolerance", 5e-7, L - 5e-7);
	C.True("The ends are meant exactly", !R.Before && !R.After && R.From == 0 && R.To == L);
	// Over several elements, with whole ones between.
	R = CutsInterval(C, T, "Several", 60, At[4] + 20);
	C.True("Whole elements keep their ID", R.Inside.Horizontal.size() == 5 && R.Inside.Horizontal[1].Id == Id(1) && R.Inside.Horizontal[3].Id == Id(3) && !(R.Inside.Horizontal[0].Id == Id(0)) && !(R.Inside.Horizontal[4].Id == Id(4)));
	C.True("Rests keep the ID", R.Before->Horizontal.back().Id == Id(0) && R.After->Horizontal[0].Id == Id(4));
	// Exactly at borders nothing is cut, also when the station is a little beside it.
	R = CutsInterval(C, T, "Borders", At[1] + 4e-7, At[3] - 4e-7);
	C.True("No element is cut", R.From == At[1] && R.To == At[3] && R.Before->Horizontal.size() == 1 && R.Inside.Horizontal.size() == 2 && R.Inside.Horizontal[0].Id == Id(1) && R.After->Horizontal[0].Id == Id(3));
	// In vertical curves and ramps, in every combination.
	for (const double A : {90., 100., 130.7, 235.25, 260., At[2] + .002, 400.})
		for (const double B : {At[2] + 30, 290., 420., 500.5, At[8] - .0011})
			if (B > A + 1) CutsInterval(C, T, "Heights and cant", A, B);
	CutsInterval(C, Built(Sample(.75, ECantPivot::LowRail)), "750 mm", 55, 320);
	CutsInterval(C, Built(Sample(1.435)), "1435 mm", 100, 150);

	// Limits: the same as for Split, at both cuts.
	const auto Refuses = [&](const char* Name, double S0, double S1, EChange Code) { C.True(Name, Has(CutsInterval(C, T, Name, S0, S1, false).Issues, Code)); };
	Refuses("Rest before too short", .0005, 30, EChange::AtTrackEnd);
	Refuses("Rest behind too short", 30, L - .0005, EChange::AtTrackEnd);
	Refuses("Beside a border", At[1] + .0005, 200, EChange::NextToBorder);
	Refuses("Beside a border at the end", 30, At[3] - .0005, EChange::NextToBorder);
	Refuses("Beside a vertical curve", 20, 100 + 23.5 + .0002, EChange::NextToPoint);
	Refuses("Too short", 30, 30.0005, EChange::TooShort);
	Refuses("Turned", 40, 30, EChange::TooShort);
	Refuses("Outside", -1, 30, EChange::OutOfTrack);
	Refuses("Outside at the end", 30, L + 1, EChange::OutOfTrack);
	Refuses("Not a number", std::nan(""), 30, EChange::OutOfTrack);
	Refuses("Not a number at the end", 30, std::nan(""), EChange::OutOfTrack);

	// Far from the origin rounding of the places is larger, but far below a micrometre.
	auto Far = Sample();
	Far.StartPosition = {3.5e6 + .1, 5.6e6 + .7};
	const FBuilt F = Built(Far);
	R = CutsInterval(C, F, "Far away", 20, 40, true, 1e-8);
	CutsInterval(C, F, "Far away, several", 60, 420, true, 1e-8);

	// Longer at both ends.
	auto Plain = Sample();
	const auto N = Lengthen(Plain, 7.5, 12.25);
	C.True("Longer", N.IsValid());
	const FBuilt Long = Proven(C, "Longer", N.Track);
	if (Long.Track)
	{
		C.Near("Longer: length", Long.Track->GetHorizontalLength(), L + 19.75, 1e-9);
		Same(C, "Longer: old part", Differ(*T.Track, *Long.Track, 0, L, [](double X) { return X + 7.5; }));
		C.Near("Longer: map", MapStation(N.Map, 100).value_or(0), 107.5, 1e-12);
		C.Near("Longer: gradient at the start", Long.Track->EvaluateGradient(FStation(1)).Value, T.Track->EvaluateGradient(FStation(1)).Value, 1e-12);
	}
	C.True("Longer: only straight on", Has(Lengthen(*CutInterval(D, *T.Track, 150, 180, [] { return FTrackElementId{9, 1}; }).After, 1, 0).Issues, EChange::Kind) && Has(Lengthen(D, -1, 0).Issues, EChange::NotFinite));

	// Two pieces of one element become one again.
	const auto Two = CutInterval(D, *T.Track, 150, L, [] { return FTrackElementId{9, 1}; });
	const FBuilt A = Built(*Two.Before), B = Built(Two.Inside);
	const auto J = Join(A.Desc, *A.Track, B.Desc, *B.Track);
	const auto M = MergeElements(J.Track, A.Desc.Horizontal.size() - 1);
	C.True("Merged", J.IsValid() && M.IsValid() && M.Track.Horizontal.size() == D.Horizontal.size() && M.Track.Horizontal[2].Id == Id(2));
	const FBuilt Whole = Proven(C, "Merged", M.Track);
	if (Whole.Track) Same(C, "Merged", Differ(*T.Track, *Whole.Track, 0, L, [](double X) { return X; }));
	C.True("Different elements are not merged", Has(MergeElements(D, 0).Issues, EChange::Kind) && Has(MergeElements(D, 8).Issues, EChange::OutOfTrack));
	FTrackAlignmentDesc Single = D, None = D;
	Single.Horizontal.resize(1);
	None.Horizontal.clear();
	for (const std::size_t Index : {D.Horizontal.size() - 1, D.Horizontal.size(), std::numeric_limits<std::size_t>::max() - 1, std::numeric_limits<std::size_t>::max()})
		C.True("No element behind this index", Has(MergeElements(D, Index).Issues, EChange::OutOfTrack) && Has(MergeElements(Single, Index).Issues, EChange::OutOfTrack) && Has(MergeElements(None, Index).Issues, EChange::OutOfTrack));
}

inline void HardCuts(const FCheck& C)
{
	const FBuilt T = Built(Sample(1));
	const auto& D = T.Desc;
	std::uint64_t Last = 0;
	const FNewId NewId = [&Last] { return FTrackElementId{8, ++Last}; };
	int Cut = 0, Refused = 0;
	for (const auto& P : D.Profile)
		for (const double Edge : {P.Station - P.VerticalCurveLength / 2, P.Station + P.VerticalCurveLength / 2})
			for (const double Off : {-.1, -.01, -.002, -.00095, -.0007, -.0004, 0., .0004, .0007, .00095, .002, .01, .1})
			{
				const double S = Edge + Off;
				if (P.VerticalCurveLength <= 0 || S < 1 || S > Edit::LengthOf(D) - 1) continue;
				const auto R = Split(D, *T.Track, S, NewId);
				if (!R.IsValid()) { ++Refused; continue; }
				++Cut;
				const std::string Label = "Cut " + std::to_string(Off) + " beside " + std::to_string(Edge);
				const FBuilt A = Built(R.First), B = Built(R.Second);
				C.True(Label, A.Track && B.Track);
				if (!A.Track || !B.Track) continue;
				Same(C, Label + ", first", Differ(*T.Track, *A.Track, 0, S - 1e-9, [](double X) { return X; }), 2e-9);
				Same(C, Label + ", second", Differ(*T.Track, *B.Track, S + 1e-9, Edit::LengthOf(D) - 1e-6, [S](double X) { return X - S; }), 2e-9);
				const auto J = Join(R.First, *A.Track, R.Second, *B.Track);
				C.True(Label + ", joined with as many points as before", J.IsValid() && J.Track.Profile.size() == D.Profile.size());
			}
	C.True("Cuts beside vertical curves: both kinds", Cut > 20 && Refused > 4);

	auto Tiny = D;
	const auto At = ElementBorders(D);
	Tiny.Horizontal.insert(Tiny.Horizontal.begin() + 1, Tiny.Horizontal[0]);
	Tiny.Horizontal[1].Id = NewId();
	Tiny.Horizontal[1].Length = .0004;
	Tiny.Horizontal[0].Length -= .0004;
	const FBuilt Y = Built(Tiny);
	if (!Y.Track) return; // then no such element can exist
	const auto R = Split(Tiny, *Y.Track, At[4] + 20, NewId);
	C.True("A very short element is not lost", R.IsValid() && R.First.Horizontal.size() + R.Second.Horizontal.size() == Tiny.Horizontal.size() + 1);
	C.Near("and the length stays", R.IsValid() ? Edit::LengthOf(R.First) + Edit::LengthOf(R.Second) : 0, Edit::LengthOf(Tiny), 1e-9);
}

/** Random changes one after another. Every accepted result has to be a track that can be built and drawn. */
inline void RandomChanges(const FCheck& C, int Chains, int* OutAccepted = nullptr, int* OutRefused = nullptr)
{
	std::mt19937_64 Random(6008);
	const auto U = [&](double A, double B) { return std::uniform_real_distribution<double>(A, B)(Random); };
	int Accepted = 0, Refused = 0;
	for (int Chain = 0; Chain < Chains; ++Chain)
	{
		const double Gauges[] = {.75, 1., 1.435, 1.1};
		FBuilt Now = Built(Sample(Gauges[Chain % 4], Chain % 3 ? ECantPivot::Centerline : ECantPivot::LowRail));
		std::uint64_t Last = 0;
		const FNewId NewId = [&Last] { return FTrackElementId{9, ++Last}; };
		for (int Step = 0; Step < 60; ++Step)
		{
			const auto& D = Now.Desc;
			const double L = Edit::LengthOf(D);
			const std::size_t E = std::size_t(U(0, double(D.Horizontal.size()) - 1e-9)), P = std::size_t(U(0, double(D.Profile.size()) - 1e-9)), Q = std::size_t(U(0, double(D.Cant.size()) - 1e-9));
			const FChangeRules Rules{EHold(int(U(0, 2.999))), U(0, 1) < .5 ? EHeights::KeepHeights : EHeights::KeepGrades};
			const std::size_t PointList[] = {P};
			FChanged R;
			const int Kind = int(U(0, 11.999));
			switch (Kind)
			{
			case 0: R = ChangeElement(D, {E, D.Horizontal[E].Length * U(.8, 1.25)}, Rules); break;
			case 1: R = ChangeElement(D, {E, {}, D.Horizontal[E].StartCurvature * U(.7, 1.3)}, Rules); break;
			case 2: R = InsertProfilePoint(D, U(0, L), {}, U(1, 40)); break;
			case 3: R = MoveProfilePoint(D, P, D.Profile[P].Station + (P && P + 1 < D.Profile.size() ? U(-10, 10) : 0), D.Profile[P].Elevation + U(-.4, .4), Rules.Heights); break;
			case 4: R = DeleteProfilePoints(D, PointList); break;
			case 5: R = SetVerticalCurves(D, PointList, U(1, 80), {}); break;
			case 6: R = InsertCantPoint(D, U(0, L), U(-.05, .05)); break;
			case 7: R = MoveCantPoint(D, Q, {}, U(-.05, .05)); break;
			case 8: R = Reverse(D, *Now.Track); break;
			case 9:
			{
				const auto S = Split(D, *Now.Track, U(0, L), NewId);
				if (!S.IsValid()) { R.Issues = S.Issues; break; }
				const FBuilt A = Built(S.First), B = Built(S.Second);
				C.True("Random split can be built", A.Track && B.Track);
				if (!A.Track || !B.Track) return;
				Meshable(C, "Random split", A);
				Meshable(C, "Random split", B);
				R = Join(S.First, *A.Track, S.Second, *B.Track);
				C.True("Random split can be joined" + (R.IsValid() ? std::string() : " " + std::to_string(int(R.Issues[0].Code)) + " " + std::to_string(R.Issues[0].Value * 1e9) + "e-9"), R.IsValid());
				if (!R.IsValid()) return;
				const FBuilt Joined = Built(R.Track);
				C.True("Random split and join can be built" + Why(R.Track), Joined.Track != nullptr);
				if (!Joined.Track) return;
				Same(C, "Random split and join", Differ(*Now.Track, *Joined.Track, 0, L, [](double X) { return X; }), 2e-9);
				break;
			}
			case 10: R = SetGradeBetween(D, U(0, L), U(0, L), U(-.03, .03), 5, Rules.Heights); break;
			default: R = SetHeightAt(D, U(0, L), ElevationAt(D.Profile, U(0, L)), 8, Rules.Heights); break;
			}
			if (!R.IsValid()) { ++Refused; continue; }
			const FBuilt Next = Built(R.Track);
			C.True("Random change " + std::to_string(Kind) + " can be built" + Why(R.Track), Next.Track != nullptr);
			if (!Next.Track) return;
			Meshable(C, "Random change " + std::to_string(Kind), Next);
			if (Rules.Hold == EHold::Both && Kind < 2) C.True("Random change with fixed ends", Compare(EndOf(*Now.Track), Reverse(EndOf(*Next.Track))).IsContinuous() && Compare(Reverse(EndOf(*Now.Track, true)), EndOf(*Next.Track, true)).IsContinuous());
			++Accepted;
			// The length stays in a range where the vertical curves keep room.
			if (Edit::LengthOf(R.Track) < 3000) Now = Next;
		}
	}
	if (OutAccepted) *OutAccepted = Accepted;
	if (OutRefused) *OutRefused = Refused;
	C.True("Random changes: enough of both kinds", Accepted > Chains * 20 && Refused > Chains);
}
}
