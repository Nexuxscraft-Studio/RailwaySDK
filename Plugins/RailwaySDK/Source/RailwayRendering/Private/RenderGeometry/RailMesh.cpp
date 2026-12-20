#include "RenderGeometry/RailMesh.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <set>
#include <map>

namespace Railway::Rendering
{
using namespace Track;
using EMeshCode = ERenderIssueCode;

// A chunk can cut a supplied mesh at any longitudinal coordinate. Certify the
// entire surface for extruded strips, including LODs with fewer source rings.
// For non-prismatic art only identical triangle geometry is certified here.
static bool SameRailSurface(const FRailMeshLodDesc& Base, const FRailMeshLodDesc& Other, double LengthMeters)
{
	if (Base.Positions == Other.Positions && Base.Indices == Other.Indices) return true;
	using Point = std::array<float, 2>;
	using Edge = std::array<Point, 2>;
	using Span = std::array<float, 2>;
	using Surface = std::set<Edge>;
	auto Extract = [LengthMeters](const FRailMeshLodDesc& Level, Surface& Out)
	{
		std::map<Edge, std::map<Span, unsigned>> Strips;
		for (size_t I = 0; I < Level.Indices.size(); I += 3)
		{
			const auto Vertex = [&](size_t K) { return Level.Positions[Level.Indices[I + K]]; };
			const auto A = Vertex(0), B = Vertex(1), C = Vertex(2);
			const auto X = std::minmax({A[0], B[0], C[0]});
			const auto P = std::minmax({Point{A[1], A[2]}, Point{B[1], B[2]}, Point{C[1], C[2]}});
			if (X.first == X.second || P.first == P.second) return false;
			unsigned Corners = 0;
			for (auto V : {A,B,C})
			{
				const Point Q{V[1], V[2]};
				if ((V[0] != X.first && V[0] != X.second) || (Q != P.first && Q != P.second)) return false;
				Corners |= 1u << (2 * (V[0] == X.second) + (Q == P.second));
			}
			auto& Pair = Strips[{P.first, P.second}][{X.first, X.second}];
			Pair |= 1u << (15u ^ Corners);
		}
		for (const auto& [Side, Intervals] : Strips)
		{
			float End = 0;
			for (const auto& [Range, Mask] : Intervals)
			{
				// The two missing corners must be diagonally opposite.
				if (Range[0] != End || (Mask != 258u && Mask != 20u)) return false;
				End = Range[1];
			}
			if (End != LengthMeters) return false;
			Out.insert(Side);
		}
		return true;
	};
	Surface A, B;
	return Extract(Base, A) && Extract(Other, B) && A == B;
}

static ERenderStatus InvalidMesh(FRenderReport &Report, EMeshCode Code, double Value = 0, double Limit = 0)
{
	Report.Issues.push_back({ERenderIssueSeverity::Error, Code, 0, Value, Limit, "RailMesh"});
	return ERenderStatus::RailMeshInvalid;
}

double FRailMeshRepeatPlan::Boundary(std::int64_t K) const
{
	return bFit && K == Last + 1 ? RangeEnd : Anchor + double(K) * EffectiveLength;
}

ERenderStatus PlanRailMeshRepeat(const FCompiledRailMesh &Rail, double D0, double D1,
								 FRailMeshRepeatPlan &Out, FRenderReport &Report)
{
	Out = {};
	const auto &M = Rail.Mesh;
	const double L = M.SegmentLength;
	if (!(L >= .05 && L <= 50 && D1 > D0 && std::isfinite(D0 + D1) && D1 - D0 < 1e12 &&
		  std::abs(M.PhaseOffset) < 1e12 && M.MaxStretch >= 0 && M.MaxStretch < 1))
		return InvalidMesh(Report, EMeshCode::InvalidSettings);
	FRailMeshRepeatPlan Plan;
	Plan.Anchor = D0;
	Plan.RangeEnd = D1;
	Plan.bFit = M.Repeat == ERailMeshRepeat::StretchToFit;
	if (Plan.bFit)
	{
		const auto N = std::max(1., std::floor((D1 - D0) / L + .5));
		Plan.Last = static_cast<std::int64_t>(N) - 1;
		Plan.EffectiveLength = (D1 - D0) / N;
		Plan.Lambda = Plan.EffectiveLength / L;
		if (std::abs(Plan.Lambda - 1) > M.MaxStretch)
			return InvalidMesh(Report, EMeshCode::SegmentStretchExceeded, Plan.Lambda, M.MaxStretch);
	}
	else
	{
		Plan.Anchor += M.PhaseOffset;
		Plan.EffectiveLength = L;
		Plan.First = static_cast<std::int64_t>(std::floor(-M.PhaseOffset / L));
		Plan.Last = static_cast<std::int64_t>(std::ceil((D1 - Plan.Anchor) / L)) - 1;
	}
	Out = Plan;
	return ERenderStatus::Ok;
}

ERenderStatus CompileRailMesh(const FRailMeshDesc &M, const FRailInstallDesc &Install, const FGaugeParams &Gauge,
							  FCompiledRailMesh &Out, FRenderReport &Report)
{
	Out = {};
	auto Fail = [&](EMeshCode Code = EMeshCode::CompiledDataInvalid) { return InvalidMesh(Report, Code); };
	if (M.Lods.empty())
		return Fail(EMeshCode::RailMeshNotConverted);
	const double L = M.SegmentLength;
	if (!(L >= .05 && L <= 50))
		return Fail(EMeshCode::SegmentLengthInvalid);
	if (!(M.GaugeSlice >= 0 && M.GaugeSlice <= 1 && M.MinStretch > 0 && M.MinStretch <= 1 &&
		  M.MaxStretchRatio >= 1 && M.TrackDistanceTile > 0 && Gauge.Gauge > 0 && Gauge.MeasurementDepth >= 0 &&
		  Gauge.CantReferenceWidth > 0 && Install.SeatPadThickness >= 0 && M.MaxStretch >= 0 && M.MaxStretch < 1 &&
		  std::isfinite(M.GaugeFaceLateral + M.PhaseOffset + M.TrackDistanceTile + Install.Inclination +
						M.MaxStretchRatio + Gauge.Gauge + Gauge.MeasurementDepth + Gauge.CantReferenceWidth +
						Install.SeatPadThickness)))
		return Fail(EMeshCode::InvalidSettings);
	const double C = std::cos(Install.Inclination), S = std::sin(Install.Inclination);
	const double Inf = std::numeric_limits<double>::infinity();
	FCompiledRailMesh Result;
	Result.Inclination = Install.Inclination;
	Result.InclinedBoxMin = {Inf, Inf};
	Result.InclinedBoxMax = {-Inf, -Inf};
	double Face = Inf, Bottom = Inf, Left = Inf, Right = -Inf;
	std::vector<float> Slices;
	std::vector<std::pair<FTrackVec3, FTrackVec3>> Slice;
	using Pair = std::array<double, 2>;
	for (const auto &D : M.Lods)
	{
		const auto N = D.Positions.size();
		if (N > 65536 || double(N) > 20000 * L)
			return Fail(EMeshCode::SourceMeshTooDense);
		if (!N || D.Normals.size() != N || D.TangentsAndSigns.size() != N || D.SeamFlags.size() != N ||
			(!D.Colors.empty() && D.Colors.size() != N) || D.Uvs.empty() || D.Uvs.size() > 3 || D.Indices.empty())
			return Fail();
		for (const auto &UV : D.Uvs)
			if (UV.size() != N)
				return Fail();
		size_t End = 0;
		for (auto Section : D.Sections)
		{
			if (Section.FirstIndex != End || !Section.IndexCount || Section.IndexCount % 3)
				return Fail();
			End += Section.IndexCount;
		}
		if (End != D.Indices.size())
			return Fail();

		std::set<Pair> StartLoop, EndLoop;
		std::vector<FTrackVec3> V;
		for (size_t I = 0; I < N; ++I)
		{
			const auto P = D.Positions[I], Normal = D.Normals[I];
			const auto T = D.TangentsAndSigns[I];
			if (!std::isfinite(P[0] + P[1] + P[2] + Normal[0] + Normal[1] + Normal[2] + T[0] + T[1] + T[2] + T[3]))
				return Fail(EMeshCode::NonFinite);
			for (const auto &UV : D.Uvs)
				if (!std::isfinite(UV[I][0] + UV[I][1]))
					return Fail(EMeshCode::NonFinite);
			if (P[0] < 0 || P[0] > L || D.SeamFlags[I] != (P[0] == 0 ? 1 : P[0] == L ? 2 : 0))
				return Fail(EMeshCode::VertexOutsideSegment);
			if (P[0] == 0)
				StartLoop.insert({P[1], P[2]});
			if (P[0] == L)
				EndLoop.insert({P[1], P[2]});
			const Pair Q{P[1] * C - P[2] * S, P[1] * S + P[2] * C};
			for (int J = 0; J < 2; ++J)
			{
				Result.InclinedBoxMin[J] = std::min(Result.InclinedBoxMin[J], Q[J]);
				Result.InclinedBoxMax[J] = std::max(Result.InclinedBoxMax[J], Q[J]);
			}
			V.push_back({P[0], Q[0], Q[1]});
			if (&D == &M.Lods.front())
				Slices.push_back(P[0]);
		}
		if (StartLoop.size() < 3 || StartLoop != EndLoop)
			return Fail(EMeshCode::SeamPositionMismatch);

		const double X = M.GaugeSlice * L;
		for (size_t I = 0; I < End; I += 3)
		{
			const auto *Id = D.Indices.data() + I;
			if (std::max({Id[0], Id[1], Id[2]}) >= N)
				return Fail();
			const auto A = V[Id[0]], B = V[Id[1]], H = V[Id[2]];
			if (Length(Cross(B - A, H - A)) < 2e-12)
				return Fail(EMeshCode::DegenerateTriangle);
			if ((A.X == 0 || A.X == L) && A.X == B.X && A.X == H.X)
				return Fail(EMeshCode::FaceInSeamPlane);
			if (&D != &M.Lods.front())
				continue;
			std::array<FTrackVec3, 3> Hits;
			int Count = 0;
			for (int J = 0; J < 3; ++J)
			{
				const auto P = V[Id[J]], Q = V[Id[(J + 1) % 3]];
				if (P.X == X)
					Hits[Count++] = P;
				else if ((P.X - X) * (Q.X - X) < 0)
					Hits[Count++] = P + (Q - P) * ((X - P.X) / (Q.X - P.X));
			}
			for (int J = 0; J < Count; ++J)
			{
				const auto P = Hits[J], Q = Hits[(J + 1) % Count];
				Slice.emplace_back(P, Q);
				Bottom = std::min(Bottom, C * P.Z - S * P.Y);
				const auto Z = -Gauge.MeasurementDepth;
				if (P.Z == Z)
					Face = std::min(Face, P.Y);
				else if ((P.Z - Z) * (Q.Z - Z) < 0)
					Face = std::min(Face, std::lerp(P.Y, Q.Y, (Z - P.Z) / (Q.Z - P.Z)));
			}
		}
	}
	for (size_t K = 1; K < M.Lods.size(); ++K)
		if (!SameRailSurface(M.Lods.front(), M.Lods[K], L))
			return Fail(EMeshCode::LodDeviationExceeded);
	if (M.bGaugeExplicit)
		Face = M.GaugeFaceLateral;
	if (!std::isfinite(Face + Bottom))
		return Fail(EMeshCode::NoGaugeFaceAtMeasurementDepth);
	Result.OriginLateral = Gauge.Gauge / 2 - Face;
	Result.SeatDepth = -Result.InclinedBoxMin[1] + Install.SeatPadThickness;
	const double ReferenceWidth = Install.bDeriveCantWidth ? 2 * Result.OriginLateral : Gauge.CantReferenceWidth;
	double Head = -Inf;
	const double Target = ReferenceWidth / 2 - Result.OriginLateral;
	for (const auto &[P, Q] : Slice)
	{
		if (C * P.Z - S * P.Y <= Bottom + 1e-4)
		{
			const double U = C * P.Y + S * P.Z;
			Left = std::min(Left, U);
			Right = std::max(Right, U);
		}
		if (P.Y == Target)
			Head = std::max(Head, P.Z);
		else if ((P.Y - Target) * (Q.Y - Target) < 0)
			Head = std::max(Head, std::lerp(P.Z, Q.Z, (Target - P.Y) / (Q.Y - P.Y)));
	}
	if (std::abs(Head) > .001)
		Report.Issues.push_back({ERenderIssueSeverity::Warning, EMeshCode::RunningSurfaceMismatch, 0,
								 Head, .001, "RailMesh"});
	Result.FootCentreLateral = Result.OriginLateral + (Left + Right) / 2 * C - Bottom * S;
	const double Delta = std::abs(2 * Result.OriginLateral - ReferenceWidth);
	const double Limit = Install.MaxWidthError > 0 ? Install.MaxWidthError : std::max(.01, ReferenceWidth * .01);
	if (Delta > Limit)
		return InvalidMesh(Report, EMeshCode::RailWidthMismatch, Delta, Limit);
	if (Delta > Install.MaxWidthMismatch)
		Report.Issues.push_back({ERenderIssueSeverity::Warning, EMeshCode::RailWidthMismatch, 0, Delta,
								 Install.MaxWidthMismatch, "RailMesh"});
	Result.Mesh = M;
	std::sort(Slices.begin(), Slices.end());
	Slices.erase(std::unique(Slices.begin(), Slices.end()), Slices.end());
	Result.Mesh.SourceSlices = std::move(Slices);
	Out = std::move(Result);
	return ERenderStatus::Ok;
}
} // namespace Railway::Rendering
