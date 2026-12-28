#include "RailMeshDeform.h"
#include "SamplingInternal.h"
#include <algorithm>
#include <cmath>
#include <map>
#include <tuple>

namespace Railway::Rendering
{
using namespace Track;
namespace RailDeform
{
using Id = std::uint32_t;
using Vec = FTrackVec3;
using Code = ERenderIssueCode;
using SlotGroups = std::map<std::uint16_t, std::vector<Id>>;
using Key = std::tuple<Id, Id, double>;
struct Cut
{
	Id A, B;
	double T;
	Vec P;
	Key Identity() const { return {A, B, P.X}; }
};
struct Basis
{
	FTrackFrame F;
	Vec D, DR, DU, Right, Up;
	double Speed = 1, Rate = 0;
};

template<size_t N>
Vec Interpolate(const std::vector<std::array<float, N>> &Values, const Cut &Q)
{
	auto At = [&](size_t I) { return std::lerp(double(Values[Q.A][I]), double(Values[Q.B][I]), Q.T); };
	return {At(0), At(1), At(2)};
}

static void Append(std::vector<float> &Buffer, Vec P)
{
	Buffer.insert(Buffer.end(), {float(P.X), float(P.Y), float(P.Z)});
}

// Intersect the original edges only. Geometric ordering also agrees across duplicate wedges.
static std::vector<Cut> Slab(const FRailMeshLodDesc &D, const Id *Tri, double Lo, double Hi)
{
	std::vector<Cut> Polygon;
	for (int J = 0; J < 3; ++J)
	{
		auto I = Tri[J], K = Tri[(J + 1) % 3];
		const auto &P = D.Positions[I], &Q = D.Positions[K];
		if (P[0] >= Lo && P[0] <= Hi)
			Polygon.push_back({I, I, 0, {P[0], P[1], P[2]}});
		if (Q < P)
			std::swap(I, K);
		const auto &A = D.Positions[I], &B = D.Positions[K];
		for (double X : {P < Q ? Lo : Hi, P < Q ? Hi : Lo})
			if (X > A[0] && X < B[0])
			{
				const double T = (X - A[0]) / (double(B[0]) - A[0]);
				Polygon.push_back({I, K, T, {X, std::lerp(double(A[1]), double(B[1]), T),
												std::lerp(double(A[2]), double(B[2]), T)}});
			}
	}
	auto Less = [](const Cut &A, const Cut &B) {
		return std::tie(A.P.X, A.P.Y, A.P.Z, A.A, A.B) < std::tie(B.P.X, B.P.Y, B.P.Z, B.A, B.B);
	};
	std::rotate(Polygon.begin(), std::min_element(Polygon.begin(), Polygon.end(), Less), Polygon.end());
	return Polygon;
}
} // namespace RailDeform

ERenderStatus DeformRailMeshChunk(const FTrackAlignment &A, const FCompiledTrackVisual &Visual, const FChunkRange &Chunk,
								  const FGaugeParams &Gauge, FRenderMeshBuffers &Out, FSamplingStats &Stats,
								  FRenderReport &Report, const std::atomic<bool> *Cancel, std::vector<FStation>* DebugCuts,
                                  std::vector<FStation>& Grid, std::vector<FCrossSectionPoint> Samples, std::int32_t Lod)
{
	using namespace RailDeform;
	const auto &Rail = *Visual.RailMesh;
	const auto &M = Rail.Mesh;
	const auto &Settings = Visual.Settings;
	auto Issue = [&](Code Why, double Station, double Value = 0, bool Warning = false) {
		Report.Issues.push_back({Warning ? ERenderIssueSeverity::Warning : ERenderIssueSeverity::Error,
								 Why, Station, Value, 0, "RailMesh"});
		if (Why == Code::VertexBudgetExceeded)
			return ERenderStatus::BudgetExceeded;
		return Why == Code::TrackStatus ? ERenderStatus::TrackQueryFailed : ERenderStatus::RailMeshInvalid;
	};
	if (M.Lods.empty() || !(Chunk.D0.Value >= 0 && Chunk.D1.Value > Chunk.D0.Value &&
							Chunk.D1.Value <= A.GetLength3D().Value))
		return Issue(Code::InvalidSettings, Chunk.S0.Value);
	const auto &D = M.Lods[std::min(size_t(Lod), M.Lods.size() - 1)];
	FRailMeshRepeatPlan Plan;
	auto Result = PlanRailMeshRepeat(Rail, 0, A.GetLength3D().Value, Plan, Report);
	if (Result != ERenderStatus::Ok)
		return Result;
	const auto First = std::max(Plan.First, static_cast<int64_t>(std::floor((Chunk.D0.Value - Plan.Anchor) / Plan.EffectiveLength)));
	const auto Last = std::min(Plan.Last, static_cast<int64_t>(std::ceil((Chunk.D1.Value - Plan.Anchor) / Plan.EffectiveLength)) - 1);
	if (Last - First >= 20000)
		return Issue(Code::VertexBudgetExceeded, Chunk.S0.Value, double(Last - First + 1));

	std::vector<FCrossSectionPoint> Corners;
	for (double Side : {1., -1.})
		for (double Y : {Rail.InclinedBoxMin[0], Rail.InclinedBoxMax[0]})
			for (double Z : {Rail.InclinedBoxMin[1], Rail.InclinedBoxMax[1]})
				Corners.push_back({Side * (Rail.OriginLateral + Y), Z, EAnchor::Track});
	const bool WithBed = !Samples.empty();
	// Only the bed has real strips. Duplicate each mesh bound as a zero-width pair.
	for (const auto &Corner : Corners)
		Samples.insert(Samples.end(), WithBed ? 2 : 1, Corner);
	auto Tol = Settings.Lods[Lod];
	Tol.ChordError *= .9;
	Result = SampleWithBudget(A, Chunk.S0, Chunk.S1, Samples, Tol, Grid, Stats, Report, Settings.MaxStationsPerChunk, WithBed);
	if (Result != ERenderStatus::Ok)
		return Result;
	std::map<double, double> Stations;
	for (auto S : Grid)
	{
		auto Distance = A.StationToDistance(S);
		if (!Distance.IsOk())
			return Issue(Code::TrackStatus, S.Value);
		Stations.emplace(Distance.Value.Value, S.Value);
	}

	std::vector<FStation> Knots;
	if (A.SampleStations(FStation(0), FStation(A.GetHorizontalLength()), 1e300, 1e300, Knots) != ETrackStatus::Ok)
		return Issue(Code::TrackStatus, 0);
	bool Low = false;
	double Maximum = 1e-9;
	for (auto S : Knots)
	{
		const auto F = A.EvaluateTrackFrame(S);
		if (!F.IsOk())
			return Issue(Code::TrackStatus, S.Value);
		if (std::abs(F.Value.Cant.Angle) > Maximum)
		{
			Maximum = std::abs(F.Value.Cant.Angle);
			Low = Length(F.Value.Origin - F.Value.ReferencePoint) > 1e-9 + 5e-7 * Gauge.CantReferenceWidth * std::sin(Maximum);
		}
	}

	const double C = std::cos(Rail.Inclination), Sn = std::sin(Rail.Inclination);
	bool Warned = false;
	std::map<double, Basis> Cache;
	auto Evaluate = [&](double S, Basis &B) -> ERenderStatus {
		const auto Station = FStation(S);
		auto F = A.EvaluateTrackFrame(Station);
		auto Rates = A.EvaluateFrameRates(Station);
		if (!F.IsOk() || !Rates.IsOk())
			return Issue(Code::TrackStatus, S);
		B.F = F.Value;
		const auto &Frame = B.F;
		const auto &R = Rates.Value;
		const auto &Axes = Frame.Basis;
		B.Speed = std::hypot(1., Frame.Grade);
		B.D = Axes.T * B.Speed;
		B.Rate = Length(R.AngularVelocity);
		B.DR = Cross(R.AngularVelocity, Axes.R);
		B.DU = Cross(R.AngularVelocity, Axes.U);
		if (Low)
		{
			const auto Level = MakeTrackBasis(Frame.Heading, Frame.Pitch, 0);
			const auto Omega = Vec{0, 0, R.HeadingRate} - Level.R * R.PitchRate;
			const double Phi = Frame.Cant.Angle;
			const double Delta = Gauge.CantReferenceWidth * .5 * std::abs(std::sin(Phi));
			const double Rate = Gauge.CantReferenceWidth * .5 * std::cos(Phi) * R.CantRate *
								std::copysign(1., Phi == 0 ? R.CantRate : Phi);
			B.D = B.D + Level.U * Rate + Cross(Omega, Level.U) * Delta;
		}
		B.Right = Axes.R;
		B.Up = Axes.U;
		if (S > 0 && S < A.GetHorizontalLength())
		{
			const auto Before = A.EvaluateTrackFrame(Station, ETrackSide::Before);
			if (!Before.IsOk())
				return Issue(Code::TrackStatus, S);
			const auto &Prev = Before.Value.Basis;
			if (Length(Prev.T - Axes.T) > 1e-6)
			{
				B.Right = (Prev.R + Axes.R) * (1 / (1 + Dot(Prev.R, Axes.R)));
				B.Up = (Prev.U + Axes.U) * (1 / (1 + Dot(Prev.U, Axes.U)));
			}
		}
		for (auto Q : Corners)
		{
			const double Mu = Dot(B.D + B.DR * Q.W + B.DU * Q.Z, Axes.T) / B.Speed;
			if (auto Error = CheckStretch(Mu, M.MinStretch))
				return Issue(*Error, S, Mu);
			if (Mu > M.MaxStretchRatio && !Warned)
			{
				Warned = true;
				Issue(Code::ExcessiveLongitudinalStretch, S, Mu, true);
			}
		}
		return ERenderStatus::Ok;
	};

	FRenderMeshBuffers Mesh;
	Mesh.Origin = Chunk.Origin;
	SlotGroups Groups;
	// Accumulate the largest transverse change over each station interval,
	// including fan diagonals. Quarter-point checks are shared between wedges.
	struct Extent { double S, W, Z; };
	std::vector<Extent> Coordinates;
	std::map<std::pair<double, double>, double> Slopes;
	const double L = M.SegmentLength;
	for (double Side : {1., -1.})
	for (auto K = First; K <= Last; ++K)
	{
		if (Cancel && Cancel->load())
			return ERenderStatus::Cancelled;
		const double Start = Plan.Boundary(K), End = Plan.Boundary(K + 1);
		const double Lo = std::max(Chunk.D0.Value, Start), Hi = std::min(Chunk.D1.Value, End);
		if (Hi - Lo <= 1e-9)
			continue;
		std::map<double, double> Overrides;
		auto Plane = [&](double Distance, double S) {
			if (Distance - Start <= 1e-9)
				return 0.;
			if (End - Distance <= 1e-9)
				return L;
			const double X = (Distance - Start) / Plan.Lambda;
			auto It = std::lower_bound(M.SourceSlices.begin(), M.SourceSlices.end(), X);
			if (It != M.SourceSlices.end() && *It - X <= 1e-7)
				return double(*It);
			if (It != M.SourceSlices.begin() && X - *std::prev(It) <= 1e-7)
				return double(*std::prev(It));
			Overrides.emplace(X, S);
			return X;
		};
		const double Lower = Plane(Lo, Chunk.S0.Value), Upper = Plane(Hi, Chunk.S1.Value);
		if (Lower >= Upper)
			continue;
		std::vector<double> Planes{Lower};
		const size_t Budget = std::max<size_t>(64, size_t(std::ceil(16 * L)));
		auto Begin = Stations.upper_bound(Lo), Stop = Stations.lower_bound(Hi);
		const size_t Count = std::distance(Begin, Stop);
		if (Count > Budget)
		{
			Issue(Code::ToleranceNotMet, Chunk.S0.Value, double(Count - Budget), true);
			++Stats.ToleranceNotMet;
		}
		size_t IPlane = 0, Kept = 0;
		for (auto It = Begin; It != Stop; ++It, ++IPlane)
		{
			if (Count > Budget && IPlane != Kept * Count / Budget)
				continue;
			++Kept;
			// Redundant cuts very near a segment end can turn a diagonal into a
			// sub-ULP sliver in the chunk buffer. Never remove a mandatory kink.
			const double Gap = std::min(It->first - Lo, Hi - It->first);
			if (Gap < .05 * Tol.MinSpacing)
			{
				const auto S = FStation(It->second);
				const auto Before = A.EvaluateGradient(S, ETrackSide::Before);
				const auto After = A.EvaluateGradient(S);
				if (Before.IsOk() && After.IsOk() && Before.Value == After.Value)
					continue;
			}
			double X = Plane(It->first, It->second);
			if (X > Planes.back() && X < Upper)
			{
				Planes.push_back(X);
				if (DebugCuts && Side > 0)
				{
					const auto CutStation = A.DistanceToStation(FTrackDistance(Start + Plan.Lambda * X));
					if (CutStation.IsOk()) DebugCuts->push_back(CutStation.Value);
				}
			}
		}
		Planes.push_back(Upper);
		std::map<Key, Id> Ids;
		auto Emit = [&](const Cut &Q, Id &Index, int Cap = 0) -> ERenderStatus {
			if (!Cap)
			{
				auto [It, Fresh] = Ids.emplace(Q.Identity(), Mesh.VertexCount());
				Index = It->second;
				if (!Fresh)
					return ERenderStatus::Ok;
			}
			else
				Index = Mesh.VertexCount();
			if (Index >= Settings.Chunks.MaxVerticesPerChunk)
				return Issue(Code::VertexBudgetExceeded, Chunk.S0.Value);
			const auto P = Q.P;
			const int Flag = Q.A == Q.B ? D.SeamFlags[Q.A] : 0;
			const double Distance = Flag == 1 ? Start : Flag == 2 ? End : Start + Plan.Lambda * P.X;
			double S;
			if (auto It = Overrides.find(P.X); It != Overrides.end())
				S = It->second;
			else
			{
				const auto Station = A.DistanceToStation(FTrackDistance(Distance));
				if (!Station.IsOk())
					return Issue(Code::TrackStatus, Chunk.S0.Value, Distance);
				S = Station.Value.Value;
			}
			auto [Entry, Fresh] = Cache.try_emplace(S);
			auto &B = Entry->second;
			if (Fresh)
			{
				const auto Status = Evaluate(S, B);
				if (Status != ERenderStatus::Ok)
					return Status;
			}
			const double W = Side * (Rail.OriginLateral + C * P.Y - Sn * P.Z), Z = Sn * P.Y + C * P.Z;
			const auto Position = (B.F.Origin - Mesh.Origin + B.Right * W + B.Up * Z) * Settings.PositionScale;
			const auto &Axes = B.F.Basis;
			const auto Jx = (B.D + B.DR * W + B.DU * Z) * (Plan.Lambda / B.Speed);
			const auto Jy = Axes.R * (Side * C) + Axes.U * Sn;
			const auto Jz = Axes.R * (-Side * Sn) + Axes.U * C;
			auto Push = [&](Vec V) { return Jx * V.X + Jy * V.Y + Jz * V.Z; };
			const auto N0 = Cap ? Vec{double(Cap), 0, 0} : Normalize(Interpolate(D.Normals, Q));
			const auto T0 = Cap ? Vec{0, 1, 0} : Normalize(Interpolate(D.TangentsAndSigns, Q));
			const double Hand = Cap ? double(Cap) : (std::lerp(double(D.TangentsAndSigns[Q.A][3]),
									double(D.TangentsAndSigns[Q.B][3]), Q.T) < 0 ? -1. : 1.);
			const auto N = TransformNormal(N0, Axes.T, Jx, Jy, Jz, M.NormalMode);
			const auto Tx = Normalize(Push(T0) - N * Dot(N, Push(T0)));
			const double Sign = Dot(Cross(N, Tx), Push(Cross(N0, T0) * Hand));
			if (!(Length(Position) < std::numeric_limits<float>::max() && std::abs(Sign) > 1e-14))
				return Issue(Code::CompiledDataInvalid, S);
			Coordinates.push_back({S, W, Z});
			Mesh.LocalDistance.push_back(float(Distance - Chunk.D0.Value));
			Append(Mesh.Positions, Position);
			Append(Mesh.Normals, N);
			Append(Mesh.Tangents, Tx);
			Mesh.BinormalSigns.push_back(Sign < 0 ? -1.f : 1.f);
			for (size_t Channel = 0; Channel < std::max<size_t>(2, D.Uvs.size()); ++Channel)
			{
				auto &Buffer = Channel == 0 ? Mesh.UV0 : Channel == 1 ? Mesh.UV1 : Mesh.UV3;
				double U = 0, V = 0;
				if (Channel < D.Uvs.size())
				{
					const auto &UV = D.Uvs[Channel];
					U = std::lerp(double(UV[Q.A][0]), double(UV[Q.B][0]), Q.T);
					V = std::lerp(double(UV[Q.A][1]), double(UV[Q.B][1]), Q.T);
				}
				if (!Channel)
				{
					U = M.UvMode == ERailMeshUv::Imported ? U + double(K - First) * M.UvSpanTiles :
						Distance / M.TrackDistanceTile - std::floor(Chunk.D0.Value / M.TrackDistanceTile);
					if (Cap)
					{
						U = P.Y;
						V = P.Z;
					}
				}
				Buffer.insert(Buffer.end(), {float(U), float(V)});
			}
			if (!D.Colors.empty())
				for (int J = 0; J < 4; ++J)
					Mesh.Colors.push_back(static_cast<std::uint8_t>(std::lround(std::lerp(
						double(D.Colors[Q.A][J]), double(D.Colors[Q.B][J]), Q.T))));
			return ERenderStatus::Ok;
		};
		using Point = std::array<double, 2>;
		std::map<Point, Cut> Ends[2];
		std::map<Point, Point> Next[2];
		for (auto Section : D.Sections)
		{
			auto &Group = Groups[Section.Slot];
			for (size_t I = Section.FirstIndex; I < size_t(Section.FirstIndex) + Section.IndexCount; I += 3)
			{
				const auto *Tri = D.Indices.data() + I;
				auto [Min, Max] = std::minmax({double(D.Positions[Tri[0]][0]), double(D.Positions[Tri[1]][0]),
											   double(D.Positions[Tri[2]][0])});
				if (Max < Lower || Min >= Upper)
					continue;
				auto It = std::upper_bound(Planes.begin(), Planes.end(), Min);
				if (It != Planes.begin())
					--It;
				for (; It + 1 != Planes.end() && (*It < Max || Min == Max); ++It)
				{
					const auto Polygon = Slab(D, Tri, *It, It[1]);
					if (Polygon.size() < 3)
						continue;
					for (size_t J = 0; J < Polygon.size(); ++J)
					{
						const auto &P = Polygon[J], &Q = Polygon[(J + 1) % Polygon.size()];
						if (P.P.X != Q.P.X)
							continue;
						const int Cap = P.P.X == Lower && Lo - Chunk.D0.Value <= 1e-7 * Plan.Lambda && Chunk.Start.bCloseRails ? 0 :
										P.P.X == Upper && Chunk.D1.Value - Hi <= 1e-7 * Plan.Lambda && Chunk.End.bCloseRails ? 1 : -1;
						if (Cap >= 0)
						{
							Point A0{P.P.Y, P.P.Z}, A1{Q.P.Y, Q.P.Z};
							Ends[Cap][A0] = P;
							Ends[Cap][A1] = Q;
							Next[Cap][A1] = A0;
						}
					}
					for (size_t J = 2; J < Polygon.size(); ++J)
					{
						const auto &P = Polygon[0], &Q = Polygon[J - 1], &R = Polygon[J];
						if (Length(Cross(Q.P - P.P, R.P - P.P)) < 1e-18)
							continue;
						Id X, Y, Z;
						for (auto Pair : {std::pair{&P, &X}, std::pair{&Q, &Y}, std::pair{&R, &Z}})
						{
							Result = Emit(*Pair.first, *Pair.second);
							if (Result != ERenderStatus::Ok)
								return Result;
						}
						if (Side < 0)
							std::swap(Y, Z);
						Group.insert(Group.end(), {X, Y, Z});
						for (auto Edge : {std::pair{X,Y}, std::pair{Y,Z}, std::pair{Z,X}})
						{
							const auto &U = Coordinates[Edge.first], &V = Coordinates[Edge.second];
							if (U.S == V.S)
								continue;
							auto &Span = Slopes[std::minmax(U.S, V.S)];
							Span = std::max(Span, std::abs(U.W - V.W) + std::abs(U.Z - V.Z));
						}
					}
					if (Min == Max)
						break;
				}
			}
		}

		// Follow the reverse boundary edges and ear-clip without dropping collinear cuts.
		for (int EndIndex = 0; EndIndex < 2; ++EndIndex)
		{
			auto &Edges = Next[EndIndex];
			if (Edges.empty())
				continue;
			std::vector<Point> Loop;
			auto Cursor = Edges.begin()->first;
			while (Edges.contains(Cursor))
			{
				Loop.push_back(Cursor);
				Cursor = Edges.extract(Cursor).mapped();
			}
			const auto Cap = EndIndex ? 1 : -1;
			auto Oriented = [&](Point P, Point Q, Point R) {
				return -Cap * ((Q[0] - P[0]) * (R[1] - P[1]) - (R[0] - P[0]) * (Q[1] - P[1]));
			};
			std::vector<std::array<Point, 3>> Ears;
			if (Edges.empty() && Cursor == Loop.front())
			{
				while (Loop.size() >= 3)
				{
					size_t I = 0;
					for (; I < Loop.size(); ++I)
					{
						auto P = Loop[(I + Loop.size() - 1) % Loop.size()], Q = Loop[I], R = Loop[(I + 1) % Loop.size()];
						if (Oriented(P, Q, R) <= 1e-18)
							continue;
						if (std::any_of(Loop.begin(), Loop.end(), [&](Point V) {
							return V != P && V != Q && V != R && Oriented(P, Q, V) >= -1e-18 &&
								   Oriented(Q, R, V) >= -1e-18 && Oriented(R, P, V) >= -1e-18;
						}))
							continue;
						Ears.push_back({P, Q, R});
						break;
					}
					if (I == Loop.size())
						break;
					Loop.erase(Loop.begin() + I);
				}
			}
			if (Ears.empty() || Loop.size() != 2)
			{
				Issue(Code::CapUnavailable, EndIndex ? Chunk.S1.Value : Chunk.S0.Value, 0, true);
				continue;
			}
			std::map<Point, Id> CapIds;
			for (auto Ear : Ears)
			{
				if (Side < 0)
					std::swap(Ear[1], Ear[2]);
				for (auto P : Ear)
				{
					auto [It, Fresh] = CapIds.try_emplace(P);
					if (Fresh)
					{
						Result = Emit(Ends[EndIndex].at(P), It->second, Cap);
						if (Result != ERenderStatus::Ok)
							return Result;
					}
					Groups[0].push_back(It->second);
				}
			}
		}
	}
	double Worst = 0, AtStation = 0;
	for (const auto &[Interval, Span] : Slopes)
	{
		const auto &From = Cache.at(Interval.first), &To = Cache.at(Interval.second);
		const double DS = Interval.second - Interval.first;
		auto At = [](const FTrackFrame &F, FCrossSectionPoint P) {
			return F.Origin + F.Basis.R * P.W + F.Basis.U * P.Z;
		};
		double Error = 0;
		const auto Before = A.EvaluateTrackFrame(FStation(Interval.second), ETrackSide::Before);
		if (!Before.IsOk())
			return Issue(Code::TrackStatus, Interval.second);
		for (double T : {.25, .5, .75})
		{
			const auto F = A.EvaluateTrackFrame(FStation(Interval.first + T * DS));
			if (!F.IsOk())
				return Issue(Code::TrackStatus, Interval.first);
			for (auto P : Corners)
				Error = std::max(Error, Length(At(F.Value, P) -
					(At(From.F, P) * (1 - T) + At(Before.Value, P) * T)));
		}
		const double Bound = Error + Span * std::max(From.Rate, To.Rate) * DS * .25;
		if (Bound > Worst)
		{
			Worst = Bound;
			AtStation = Interval.first;
		}
	}
	if (Worst > Settings.Lods[Lod].ChordError)
	{
		++Stats.ToleranceNotMet;
		Report.Issues.push_back({ERenderIssueSeverity::Warning, Code::ToleranceNotMet, AtStation,
								 Worst, Settings.Lods[Lod].ChordError, "RailMeshDiagonal"});
	}
	for (const auto &[Slot, Group] : Groups)
		if (!Group.empty())
		{
			Mesh.Sections.push_back({Id(Mesh.Indices.size()), Id(Group.size()), Slot});
			Mesh.Indices.insert(Mesh.Indices.end(), Group.begin(), Group.end());
		}
	if (Mesh.Indices.empty())
		return Issue(Code::CompiledDataInvalid, Chunk.S0.Value);
	Out = std::move(Mesh);
	return ERenderStatus::Ok;
}
} // namespace Railway::Rendering
