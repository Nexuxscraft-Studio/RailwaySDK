#pragma once
#include "RenderGeometry/Constructions.h"
#include "RenderGeometry/Placement.h"
#include "RenderGeometry/RenderHash.h"
#include <array>
#include <map>
#include <numeric>
#include <random>
#include <set>

namespace
{
std::shared_ptr<const FTrackAlignment> StraightTrack(double Length)
{
	FTrackAlignmentDesc D;
	D.Id = "SYNTH-Straight";
	D.GaugeParams = {1, 1.05, .014};
	D.Horizontal = {{{1, 1}, EHorizontalElementType::Straight, Length, 0, 0, {}, 0}};
	D.Profile = {{0, 0, 0}, {Length, 0, 0}};
	D.Cant = {{0, 0}, {Length, 0}};
	FTrackBuildReport R;
	auto A = FTrackAlignmentBuilder::Build(D, {}, R);
	REQUIRE(A);
	return A;
}

FTrackbedSectionDesc BallastBed(double Top, double Depth, double Slope)
{
	FTrackbedSectionDesc Bed;
	Bed.RegionCount = 2;
	Bed.bBallast = true;
	Bed.TopSurface = {{-Top - Slope * Depth, -.1 - Depth, EAnchor::Level, EProfileEdge::Hard, 1}, {-Top, -.1}, {0, -.08}, {Top, -.1, EAnchor::Track, EProfileEdge::Hard, 1},
		{Top + Slope * Depth, -.1 - Depth, EAnchor::Level, EProfileEdge::Hard, 1}};
	return Bed;
}

FTrackbedSectionDesc SlabBed(double Half, double Depth)
{
	FTrackbedSectionDesc Bed;
	Bed.RegionCount = 2;
	Bed.TopSurface = {{-Half, -.1}, {0, -.09}, {Half, -.1, EAnchor::Track, EProfileEdge::Hard, 1}};
	Bed.SideDepth = Depth;
	return Bed;
}

std::shared_ptr<FCompiledTrackVisual> Construction(const FTrackbedSectionDesc *Bed, double Spacing = .65)
{
	auto V = std::make_shared<FCompiledTrackVisual>();
	FRenderReport Report;
	V->Gauge = {1, .014, 1.05};
	REQUIRE(CompileRailProfile(SyntheticRailA(), {}, V->Gauge, {.001, .004}, V->Rail.emplace(), Report) == Status::Ok);
	V->TrackbedMaterialBase = 2;
	if (Bed) REQUIRE(CompileTrackbed(*Bed, V->Rail->SeatDepth, .15, V->Trackbed.emplace(), Report) == Status::Ok);
	V->Settings.Lods = {{}, {.004, .05, 16, .01, 24}};
	auto &L = V->Sleepers.emplace();
	L.Spacing = Spacing;
	L.Width = .22;
	L.Height = .15;
	L.Variants.push_back({});
	return V;
}

struct FMeshFace
{
	FTrackVec3 P[3], N; // m, in the route
	std::uint32_t Slot = 0;
	double Area() const { return Length(Cross(P[2] - P[0], P[1] - P[0])) / 2; }
};

std::vector<FMeshFace> Faces(const FRenderMeshBuffers &M, std::uint32_t FirstSlot = 0)
{
	std::vector<FMeshFace> Out;
	for (const auto &S : M.Sections)
		for (size_t I = S.FirstIndex; S.MaterialSlot >= FirstSlot && I < size_t(S.FirstIndex) + S.IndexCount; I += 3)
		{
			auto &F = Out.emplace_back();
			F.Slot = S.MaterialSlot;
			for (size_t J = 0; J < 3; ++J)
			{
				const size_t K = 3 * size_t(M.Indices[I + J]);
				F.P[J] = M.Origin + FTrackVec3{M.Positions[K], M.Positions[K + 1], M.Positions[K + 2]};
				F.N = {M.Normals[K], M.Normals[K + 1], M.Normals[K + 2]};
			}
			REQUIRE(Dot(Cross(F.P[2] - F.P[0], F.P[1] - F.P[0]), F.N) > 0);
		}
	return Out;
}

// Every edge must be used once in each direction. Points at the same place count as one.
void CheckClosed(const std::vector<FMeshFace> &All, double ExpectedVolume)
{
	std::map<std::array<std::int64_t, 3>, std::vector<std::pair<FTrackVec3, int>>> Cells;
	int Num = 0;
	auto Id = [&](FTrackVec3 P)
	{
		constexpr double Cell = 1e-3;
		const std::array<std::int64_t, 3> C{std::int64_t(std::floor(P.X / Cell)), std::int64_t(std::floor(P.Y / Cell)), std::int64_t(std::floor(P.Z / Cell))};
		for (int I = 0; I < 27; ++I)
			if (const auto It = Cells.find({C[0] + I % 3 - 1, C[1] + I / 3 % 3 - 1, C[2] + I / 9 - 1}); It != Cells.end())
				for (const auto &[Q, Index] : It->second)
					if (Length(P - Q) < 5e-5) return Index;
		Cells[C].emplace_back(P, Num);
		return Num++;
	};
	std::map<std::pair<int, int>, int> Edges;
	double Volume = 0;
	for (const auto &F : All)
	{
		const int I[3] = {Id(F.P[0]), Id(F.P[1]), Id(F.P[2])};
		for (int J = 0; J < 3; ++J)
		{
			const int A = I[J], B = I[(J + 1) % 3];
			REQUIRE(A != B);
			Edges[std::minmax(A, B)] += A < B ? 1 : -1;
		}
		Volume += Dot(F.P[0] - All[0].P[0], Cross(F.P[2] - All[0].P[0], F.P[1] - All[0].P[0])) / 6;
	}
	for (const auto &E : Edges) REQUIRE(E.second == 0);
	REQUIRE(std::abs(Volume - ExpectedVolume) < 1e-3 * ExpectedVolume);
}

FRenderMeshBuffers BuildPlanned(const FTrackAlignment &A, const FConstructionPlan &Plan, size_t Chunk, int Lod = 0, bool Rails = false, bool Bed = true)
{
	FRenderMeshBuffers M;
	FSamplingStats Stats;
	FRenderReport Report;
	const auto &C = Plan.Chunks[Chunk];
	const auto &V = *Plan.Ranges[C.Construction].Visual;
	REQUIRE(BuildChunkMesh(A, V, {&C, Lod, Rails, Bed && V.Trackbed, nullptr, Plan.Blends}, M, Stats, Report) == Status::Ok && !Report.HasErrors());
	return M;
}

FConstructionPlan PlanOf(const FTrackAlignment &A, const std::vector<FVisualSpan> &In, FTrackSurroundings Around = {})
{
	FConstructionPlan Plan;
	FRenderReport Report;
	REQUIRE(PlanConstructions(A, In, std::move(Around), Plan, Report) == Status::Ok);
	REQUIRE(Plan.Ranges.size() == In.size());
	double S = 0;
	for (size_t I = 0; I < Plan.Chunks.size(); ++I)
	{
		const auto &C = Plan.Chunks[I];
		REQUIRE(C.Index == int(I) && C.S0.Value == S && C.S1.Value > S);
		REQUIRE(C.bFirst == (I == 0) && C.bLast == (I + 1 == Plan.Chunks.size()));
		S = C.S1.Value;
	}
	REQUIRE(S == A.GetHorizontalLength());
	return Plan;
}

// Area of the faces across the track at a station; positive: they look along the track.
double Across(const FTrackAlignment &A, const std::vector<FMeshFace> &All, double S)
{
	const auto F = A.EvaluateTrackFrame(FStation(S)).Value;
	double Sum = 0;
	for (const auto &Face : All)
	{
		bool In = true;
		for (auto P : Face.P) In &= std::abs(Dot(P - F.Origin, F.Basis.T)) < 1e-4 && Length(P - F.Origin) < 10;
		if (In) Sum += Face.Area() * (Dot(Face.N, F.Basis.T) > 0 ? 1 : -1);
	}
	return Sum;
}

void TestTrackbedEnds()
{
	const auto Ballast = BallastBed(1.5, .5, 1.5), Wide = BallastBed(1.8, .4, 1.25), Slab = SlabBed(1.4, .35);
	const auto One = Construction(&Ballast), Same = Construction(&Ballast, .8), Other = Construction(&Wide), Solid = Construction(&Slab), Bare = Construction(nullptr);
	// Slab: 2 x 1.4 m wide, .35 m thick, crown of .01 m.
	const double SlabArea = 2.8 * .35 + 1.4 * .01, BedArea = (3 + 4.5) / 2 * .5 + 1.5 * .02, WideArea = (3.6 + 4.6) / 2 * .4 + 1.8 * .02;
	{
		const auto &S = *Solid->Trackbed;
		REQUIRE(S.bClosed && S.Strips.size() == 5 && S.CapTriangles.size() == 3 && S.EndRegion == 1);
		REQUIRE(S.Strips[0].Region == 0 && S.Strips[1].Region == 0 && S.Strips[2].Region == 1 && S.Strips[4].Region == 1);
		auto Deep = Slab;
		Deep.SideDepth = 0;
		FCompiledSection Open;
		FRenderReport Report;
		REQUIRE(CompileTrackbed(Deep, .105, .15, Open, Report) == Status::Ok && !Open.bClosed && Open.CapTriangles.empty());
		// The upper surface is the same with and without sides.
		for (size_t I = 0; I < Open.Strips.size(); ++I)
			for (auto [P, Q] : {std::pair{Open.Ring[Open.Strips[I].Out], S.Ring[S.Strips[I].Out]}, std::pair{Open.Ring[Open.Strips[I].In], S.Ring[S.Strips[I].In]}})
				REQUIRE(P.W == Q.W && P.Z == Q.Z && P.NU == Q.NU && P.NV == Q.NV && P.Perimeter == Q.Perimeter && P.Region == Q.Region);
		Deep.SideDepth = .05;
		Deep.TopSurface[1].Z = -.2;
		REQUIRE(CompileTrackbed(Deep, .105, .15, Open, Report) == Status::ProfileInvalid);
		REQUIRE(Report.Issues.back().Code == ERenderIssueCode::SelfIntersection);
	}
	FTrackBuildReport R;
	for (auto Pivot : {ECantPivot::Centerline, ECantPivot::LowRail})
	{
		const auto A = FTrackAlignmentBuilder::Build(Synth(1, 0, Pivot), {}, R);
		REQUIRE(A);
		// Curves, gradient and cant; cuts at 200 m and at the borders.
		const auto Plan = PlanOf(*A, {{0, 0, One}, {60, 0, Solid}, {130, 0, Other}, {180, 0, Same}, {230, 0, One}, {260, 0, Bare}});
		REQUIRE(Plan.Blends.empty() && Plan.Chunks.size() == 6);
		for (int Lod : {0, 1})
		{
			std::vector<std::vector<FMeshFace>> Parts;
			for (size_t I = 0; I < 5; ++I) Parts.push_back(Faces(BuildPlanned(*A, Plan, I, Lod)));
			CheckClosed(Parts[1], SlabArea * (Plan.Ranges[1].D1.Value - Plan.Ranges[1].D0.Value));
			auto Is = [](double X, double Y) { return std::abs(X - Y) < .06 * std::max(1., std::abs(Y)); };
			// Level points of the ballast follow the reference line, so cant changes its section a little.
			REQUIRE(std::abs(Across(*A, Parts[0], 0) + BedArea) < 1e-4);
			REQUIRE(Is(Across(*A, Parts[0], 60), BedArea) && std::abs(Across(*A, Parts[1], 60) + SlabArea) < 1e-4);
			REQUIRE(std::abs(Across(*A, Parts[1], 130) - SlabArea) < 1e-4 && Is(Across(*A, Parts[2], 130), -WideArea));
			REQUIRE(Is(Across(*A, Parts[2], 180), WideArea) && Is(Across(*A, Parts[3], 180), -BedArea));
			// Equal beds: no face, although the sleepers change.
			REQUIRE(Across(*A, Parts[3], 230) == 0 && Across(*A, Parts[4], 230) == 0);
			REQUIRE(Is(Across(*A, Parts[4], 260), BedArea));
			for (const auto &Part : Parts) REQUIRE(Across(*A, Part, 200) == 0);
		}
	}
	// A long slab with inner cuts has faces only at its two ends.
	const auto Long = StraightTrack(900);
	const auto Plan = PlanOf(*Long, {{0, 0, Solid}});
	REQUIRE(Plan.Chunks.size() == 5);
	std::vector<FMeshFace> All;
	for (size_t I = 0; I < Plan.Chunks.size(); ++I)
	{
		const auto Part = Faces(BuildPlanned(*Long, Plan, I, int(I % 2)));
		REQUIRE(I == 0 || Across(*Long, Part, Plan.Chunks[I].S0.Value) == 0);
		REQUIRE(I == 4 || Across(*Long, Part, Plan.Chunks[I].S1.Value) == 0);
		All.insert(All.end(), Part.begin(), Part.end());
	}
	CheckClosed(All, SlabArea * 900);
	std::puts("RR-S-BED-05..08 sides, underside, end faces and closed slab passed");
}

void TestRailEnds()
{
	const auto Bed = BallastBed(1.5, .5, 1.5);
	const auto One = Construction(&Bed), Box = std::make_shared<FCompiledTrackVisual>();
	Box->Gauge = One->Gauge;
	FTrackBuildReport R;
	const auto A = FTrackAlignmentBuilder::Build(Synth(1, 0, ECantPivot::Centerline), {}, R);
	const auto Plan = PlanOf(*A, {{0, 0, One}, {100, 0, Box}, {150, 0, Box}, {220, 0, One}});
	const double Rail = 2 * One->Rail->Lods[0].Area, Simple = 2 * .05 * .15;
	const auto First = Faces(BuildPlanned(*A, Plan, 0, 0, true, false)), Second = Faces(BuildPlanned(*A, Plan, 1, 0, true, false)), Third = Faces(BuildPlanned(*A, Plan, 2, 0, true, false));
	REQUIRE(std::abs(Across(*A, First, 0) + Rail) < 1e-5 && std::abs(Across(*A, First, 100) - Rail) < 1e-5);
	REQUIRE(std::abs(Across(*A, Second, 100) + Simple) < 1e-5 && Across(*A, Second, 150) == 0 && Across(*A, Third, 150) == 0);
	// Both rails of the box together are closed bodies.
	auto Both = Second;
	Both.insert(Both.end(), Third.begin(), Third.end());
	CheckClosed(Both, Simple * (Plan.Ranges[2].D1.Value - Plan.Ranges[1].D0.Value));
	std::puts("RR-S-CONS-01 rail ends at changes of the profile passed");
}

void TestBallastBlend()
{
	const auto Narrow = BallastBed(1.4, .5, 1.5), Wide = BallastBed(2.1, .35, 1.2), Slab = SlabBed(1.4, .35);
	const auto P = Construction(&Narrow), Q = Construction(&Wide), Solid = Construction(&Slab);
	REQUIRE(CanBlend(*P, *Q) && !CanBlend(*P, *Solid) && !CanBlend(*Solid, *Solid));
	// The transition around 200 m contains a cut between two chunks at 200 m and one at the border.
	FTrackBuildReport R;
	const auto Curved = FTrackAlignmentBuilder::Build(Synth(1, 0, ECantPivot::LowRail), {}, R);
	const auto Straight = StraightTrack(290);
	for (const auto &A : {Curved, Straight})
	{
		const auto Plan = PlanOf(*A, {{0, 0, P}, {170, 80, Q}, {240, 20, P}, {270, 10, Solid}});
		REQUIRE(Plan.Blends.size() == 2 && Plan.Chunks.size() == 5);
		// Rings at both ends of every chunk.
		auto Ring = [&](size_t Chunk, int Lod, bool bEnd)
		{
			const auto M = BuildPlanned(*A, Plan, Chunk, Lod);
			const auto &C = Plan.Chunks[Chunk];
			const auto N = P->Trackbed->Ring.size(), Closed = (size_t(C.Start.bCloseBed) + size_t(C.End.bCloseBed)) * 4 * P->Trackbed->Strips.size();
			std::vector<std::array<FTrackVec3, 2>> Out;
			for (size_t I = 0; I < N; ++I)
			{
				const size_t K = 3 * ((bEnd ? M.VertexCount() - Closed - N : 0) + I);
				Out.push_back({M.Origin + FTrackVec3{M.Positions[K], M.Positions[K + 1], M.Positions[K + 2]}, FTrackVec3{M.Normals[K], M.Normals[K + 1], M.Normals[K + 2]}});
			}
			return Out;
		};
		for (int Left : {0, 1})
			for (int Right : {0, 1})
				for (size_t I = 0; I + 2 < Plan.Chunks.size(); ++I)
				{
					const auto X = Ring(I, Left, true), Y = Ring(I + 1, Right, false);
					REQUIRE(!Plan.Chunks[I].End.bCloseBed && !Plan.Chunks[I + 1].Start.bCloseBed);
					for (size_t J = 0; J < X.size(); ++J) REQUIRE(Length(X[J][0] - Y[J][0]) < 2e-5 && Length(X[J][1] - Y[J][1]) < 1e-5);
				}
		REQUIRE(Plan.Chunks[3].End.bCloseBed && Plan.Chunks[4].Start.bCloseBed);
	}
	// On straight track the surface is known: width and slope between the two forms.
	const auto Plan = PlanOf(*Straight, {{0, 0, P}, {100, 40, Q}});
	bool Edge[2] = {};
	for (size_t I = 0; I < 2; ++I)
	{
		const auto M = BuildPlanned(*Straight, Plan, I);
		const auto N = P->Trackbed->Ring.size();
		for (size_t K = 0; K + N <= M.VertexCount(); ++K)
		{
			const auto &U = P->Trackbed->Ring[K % N], &V = Q->Trackbed->Ring[K % N];
			const double X = M.Origin.X + M.Positions[3 * K], T = std::clamp((X - 80) / 40, 0., 1.);
			if (K >= M.VertexCount() - 20) break; // the free end
			Edge[0] |= std::abs(X - 80) < 1e-4;
			Edge[1] |= std::abs(X - 120) < 1e-4;
			const double W = std::lerp(U.W, V.W, T), Z = std::lerp(U.Z, V.Z, T);
			REQUIRE(std::abs(M.Origin.Y + M.Positions[3 * K + 1] - W) < 1e-4 && std::abs(M.Origin.Z + M.Positions[3 * K + 2] - Z) < 1e-4);
			if (T <= 0 || T >= 1) continue;
			// The normal is perpendicular to the line that this point follows along the track.
			const FTrackVec3 Line{1, (V.W - U.W) / 40, (V.Z - U.Z) / 40}, Normal{M.Normals[3 * K], M.Normals[3 * K + 1], M.Normals[3 * K + 2]};
			REQUIRE(std::abs(Dot(Normal, Line)) < 1e-5 && Normal.Z > 0);
		}
	}
	REQUIRE(Edge[0] && Edge[1]);
	// A transition that ends exactly where a third construction ends does not touch that one.
	const auto Third = BallastBed(1.1, .5, 1.5);
	for (const auto &First : {Solid, Construction(&Third)})
	{
		const auto Touching = PlanOf(*Straight, {{0, 0, First}, {100, 0, P}, {120, 40, Q}});
		const auto Alone = PlanOf(*Straight, {{0, 0, First}, {100, 0, P}, {120, 0, Q}});
		REQUIRE(Touching.Blends.size() == 1 && Touching.Chunks.size() == Alone.Chunks.size() && Touching.MeshHashes[0] == Alone.MeshHashes[0]);
		REQUIRE(BuildPlanned(*Straight, Touching, 0).Positions == BuildPlanned(*Straight, Alone, 0).Positions);
		for (size_t I = 1; I < Touching.Chunks.size(); ++I) REQUIRE(BuildPlanned(*Straight, Touching, I).VertexCount() > 0);
		// The same from the other side.
		const auto Behind = PlanOf(*Straight, {{0, 0, P}, {100, 40, Q}, {120, 0, First}});
		const auto Plain = PlanOf(*Straight, {{0, 0, P}, {100, 0, Q}, {120, 0, First}});
		REQUIRE(Behind.Blends.size() == 1 && BuildPlanned(*Straight, Behind, Behind.Chunks.size() - 1).Positions == BuildPlanned(*Straight, Plain, Plain.Chunks.size() - 1).Positions);
	}
	// No room, too short or not two ballast beds: a real change.
	REQUIRE(PlanOf(*Straight, {{0, 0, P}, {10, 40, Q}}).Blends.empty());
	REQUIRE(PlanOf(*Straight, {{0, 0, P}, {100, .05, Q}}).Blends.empty());
	REQUIRE(PlanOf(*Straight, {{0, 0, P}, {100, 40, Solid}}).Blends.empty());
	REQUIRE(PlanOf(*Straight, {{0, 0, P}, {100, 40, Q}, {125, 20, P}}).Blends.size() == 1);
	std::puts("RR-S-CONS-02 ballast transition, seams and normals passed");
}

// Tracks one behind the other on a line or in a circle, as seen by each of them.
struct FChain
{
	std::vector<FJoinedTrack> Tracks;
	std::vector<bool> Turned;
	std::vector<double> Start; // place of the first end on the line
	std::vector<FTrackJoint> Joints;
	double Length = 0;
	bool Loop = false;

	FTrackSurroundings SeenBy(size_t Viewer, std::mt19937 &Rng) const
	{
		std::vector<int> Order(Tracks.size()), Place(Tracks.size());
		std::iota(Order.begin(), Order.end(), 0);
		std::swap(Order[0], Order[Viewer]);
		std::shuffle(Order.begin() + 1, Order.end(), Rng);
		FTrackSurroundings S;
		for (size_t I = 0; I < Order.size(); ++I)
		{
			Place[Order[I]] = int(I);
			S.Tracks.push_back(Tracks[Order[I]]);
		}
		for (auto J : Joints) S.Joints.push_back({Place[J.First], Place[J.Second], J.bFirstAtEnd, J.bSecondAtEnd});
		std::shuffle(S.Joints.begin(), S.Joints.end(), Rng);
		return S;
	}
};

void CheckChain(const FChain &C, std::mt19937 &Rng)
{
	struct FSleeper { double X; const FSleeperGrid *Grid; bool bAdded = false; };
	std::vector<FSleeper> All;
	std::vector<std::vector<FSleeperFit>> Fits;
	for (size_t T = 0; T < C.Tracks.size(); ++T) Fits.push_back(FitSleepers(C.SeenBy(T, Rng)));
	for (size_t Viewer = 0; Viewer < C.Tracks.size(); ++Viewer)
	{
		const auto S = C.SeenBy(Viewer, Rng);
		for (size_t T = 0; T < C.Tracks.size(); ++T)
			for (size_t I = 0; I < S.Tracks.size(); ++I)
				if (S.Tracks[I].Key == C.Tracks[T].Key) REQUIRE(FitSleepers(S, int(I)) == Fits[T]); // exactly the same numbers
	}
	struct FSpan { double From, To, Spacing; };
	std::vector<FSpan> Spans;
	for (size_t T = 0; T < C.Tracks.size(); ++T)
	{
		const auto &Track = C.Tracks[T];
		const double End = Track.Parts.back().D1;
		auto X = [&](double D) { return C.Start[T] + (C.Turned[T] ? End - D : D); };
		for (size_t I = 0; I < Track.Parts.size(); ++I)
		{
			const auto &P = Track.Parts[I];
			const auto &Fit = Fits[T][I];
			Spans.push_back({std::min(X(P.D0), X(P.D1)), std::max(X(P.D0), X(P.D1)), P.Sleepers.Spacing});
			if (!(P.Sleepers.Spacing > 0))
			{
				REQUIRE(Fit == FSleeperFit{});
				continue;
			}
			const bool Last = I + 1 == Track.Parts.size();
			std::vector<std::int64_t> Ids;
			for (auto K = P.Sleepers.FirstAtOrAfter(P.D0); P.Sleepers.Distance(K) < P.D1 || (Last && P.Sleepers.Distance(K) == P.D1); ++K) Ids.push_back(K);
			for (auto K : Fit.Removed) REQUIRE(std::count(Ids.begin(), Ids.end(), K) == 1);
			// Only the sleepers next to a border may go (owner decision E3).
			if (Ids.size() >= 3)
				for (auto K : Fit.Removed) REQUIRE(K == Ids.front() || K == Ids.back());
			for (auto K : Ids)
				if (!std::binary_search(Fit.Removed.begin(), Fit.Removed.end(), K)) All.push_back({X(P.Sleepers.Distance(K)), &P.Sleepers});
			for (double D : Fit.Added)
			{
				REQUIRE(D >= P.D0 && D <= P.D1);
				All.push_back({X(D), &P.Sleepers, true});
			}
		}
	}
	std::sort(All.begin(), All.end(), [](auto A, auto B) { return A.X < B.X; });
	for (size_t I = 0; I < All.size() && All.size() > 1; ++I)
	{
		if (I + 1 == All.size() && !C.Loop) break;
		const auto &A = All[I], &B = All[(I + 1) % All.size()];
		const double To = I + 1 == All.size() ? B.X + C.Length : B.X, Gap = To - A.X;
		REQUIRE(Gap >= std::min(A.Grid->Spacing, B.Grid->Spacing) / 2 - 2e-6);
		REQUIRE(Gap >= MinSleeperDistance(*A.Grid, *B.Grid) - 2e-6 || Gap >= (A.Grid->Width + B.Grid->Width) / 2);
		double Largest = std::max(A.Grid->Spacing, B.Grid->Spacing), From = A.X, Until = To;
		bool Empty = false;
		// An additional sleeper divides the gap between its neighbours; all of that gap counts.
		for (size_t J = I; All[J].bAdded && J-- > 0;) From = All[J].X;
		for (size_t J = I + 1; J < All.size() && All[J].bAdded && ++J < All.size();) Until = All[J].X;
		for (const auto &S : Spans)
			for (double Shift : {0., C.Loop ? C.Length : 0.})
				if (S.From + Shift < Until - 1e-9 && S.To + Shift > From + 1e-9)
				{
					Empty |= !(S.Spacing > 0);
					Largest = std::max(Largest, S.Spacing);
				}
		if (!Empty) REQUIRE(Gap <= K_MaxSleeperGap * Largest + 2e-6);
	}
}

void TestSleeperJoints()
{
	std::mt19937 Rng(6091);
	auto Random = [&](double A, double B) { return std::uniform_real_distribution<double>(A, B)(Rng); };
	auto Pick = [&](int N) { return int(Rng() % unsigned(N)); };
	size_t Joints = 0, Loops = 0, Short = 0;
	for (int Case = 0; Case < 100000; ++Case)
	{
		FChain C;
		C.Loop = Case % 4 == 3;
		const int N = 1 + Pick(6);
		for (int T = 0; T < N; ++T)
		{
			auto &Track = C.Tracks.emplace_back();
			Track.Key = Rng() * 0x100000001ull + unsigned(T);
			const int Parts = 1 + (Pick(3) == 0) + (Pick(6) == 0);
			double D = 0;
			for (int I = 0; I < Parts; ++I)
			{
				auto &P = Track.Parts.emplace_back();
				P.D0 = D;
				P.D1 = D += Pick(3) ? Random(.05, 2.5) : Pick(4) ? Random(2, 12) : .65 * (1 + Pick(20));
				Short += P.D1 - P.D0 < .4;
				if (Pick(12) == 0) continue;
				P.Sleepers.Spacing = Pick(3) ? .65 : Random(.4, 1.8);
				P.Sleepers.Width = Random(.1, .4) * std::min(1., P.Sleepers.Spacing);
				P.Sleepers.GridOffset = Pick(3) ? 0 : Random(-1, 1);
			}
			C.Turned.push_back(Pick(2) == 0);
			C.Start.push_back(C.Length);
			C.Length += D;
		}
		for (int T = 0; T < (C.Loop ? N : N - 1); ++T)
		{
			const int U = (T + 1) % N;
			FTrackJoint J{T, U, !C.Turned[T], bool(C.Turned[U])};
			if (Pick(2)) J = {J.Second, J.First, J.bSecondAtEnd, J.bFirstAtEnd};
			C.Joints.push_back(J);
			++Joints;
		}
		Loops += C.Loop;
		CheckChain(C, Rng);
	}
	std::printf("RR-S-JOINT-01 %zu joints, %zu closed loops, %zu parts below one spacing passed\n", Joints, Loops, Short);

	// A track alone keeps every sleeper, and a grid that simply continues has no transition.
	FTrackSurroundings Alone;
	auto &Own = Alone.Tracks.emplace_back();
	Own.Parts = {{0, 13, {.65, 0, .22}}, {13, 40.1, {.65, 0, .22}}, {40.1, 77, {.65, 0, .3}}};
	for (const auto &Fit : FitSleepers(Alone)) REQUIRE(Fit == FSleeperFit{});
	// The first side keeps its sleeper, inside a track the one with the lower station.
	Own.Parts = {{0, 13.1, {.65, 0, .22}}, {13.1, 40, {.6, 0, .22}}}; // 13.0 and 13.2
	auto Fits = FitSleepers(Alone);
	REQUIRE(Fits[0] == FSleeperFit{} && Fits[1].Removed == std::vector<std::int64_t>{22} && Fits[1].Added.empty());
	Own.Parts = {{0, 13}};
	Own.Parts[0].Sleepers = {.65, 0, .22};
	auto Other = Own;
	Other.Key = 1;
	Alone.Tracks.push_back(Other);
	for (bool First : {true, false})
	{
		Alone.Joints = {First ? FTrackJoint{0, 1, true, false} : FTrackJoint{1, 0, false, true}};
		REQUIRE(FitSleepers(Alone)[0].Removed.size() == size_t(!First) && FitSleepers(Alone, 1)[0].Removed.size() == size_t(First));
	}
	std::puts("RR-S-JOINT-02 responsible side and unchanged tracks passed");
}

void TestJointFaces()
{
	auto Bed = BallastBed(1.5, .5, 1.5);
	const auto Even = Construction(&Bed);
	Bed.TopSurface.front().W = -3;
	const auto Uneven = Construction(&Bed);
	const auto A = StraightTrack(50);
	auto Describe = [&](const FCompiledTrackVisualPtr &V, std::uint64_t Key)
	{
		const FVisualSpan C{0, 0, V};
		return DescribeTrack(*A, {&C, 1}, Key);
	};
	for (bool EndA : {false, true})
		for (bool EndB : {false, true})
		{
			FTrackSurroundings S;
			S.Tracks = {Describe(Even, 1), Describe(Even, 2)};
			S.Joints = {{0, 1, EndA, EndB}};
			auto Closed = [&](bool Rails, bool BedClosed)
			{
				for (int T : {0, 1})
				{
					const auto Fit = FitJoints(S, T);
					const bool End = T ? EndB : EndA;
					REQUIRE(Fit.bCloseRails[End] == Rails && Fit.bCloseBed[End] == BedClosed && Fit.bCloseRails[!End] && Fit.bCloseBed[!End]);
				}
			};
			Closed(false, false);
			// Not the same on both sides: equal only if both tracks run in the same direction.
			S.Tracks = {Describe(Uneven, 1), Describe(Uneven, 2)};
			Closed(false, EndA == EndB);
			S.Tracks[1] = Describe(Even, 2);
			Closed(false, true);
			S.Tracks[1] = Describe(Construction(nullptr), 2);
			Closed(false, true);
			auto Box = std::make_shared<FCompiledTrackVisual>();
			Box->Gauge = Even->Gauge;
			S.Tracks[1] = Describe(Box, 2);
			Closed(true, true);
			// One track lies higher because of another pivot of the cant.
			S.Tracks = {Describe(Even, 1), Describe(Even, 2)};
			(EndB ? S.Tracks[1].PivotEnd : S.Tracks[1].PivotStart) = .05;
			Closed(true, true);
		}
	std::puts("RR-S-JOINT-03 closed ends for all four combinations passed");
}

void TestConstructionPlan()
{
	const auto Narrow = BallastBed(1.4, .5, 1.5), Slab = SlabBed(1.4, .35);
	const auto P = Construction(&Narrow), Q = Construction(&Slab), Dense = Construction(&Slab, .55);
	const auto A = StraightTrack(5000);
	using Hashes = std::vector<std::uint64_t>;
	auto Changed = [](Hashes Before, Hashes After)
	{
		// Chunks are recognised by their content, not by their number.
		std::sort(Before.begin(), Before.end());
		std::sort(After.begin(), After.end());
		Hashes New;
		std::set_difference(After.begin(), After.end(), Before.begin(), Before.end(), std::back_inserter(New));
		return New.size();
	};
	auto Make = [&](double S, FCompiledTrackVisualPtr Middle) { return PlanOf(*A, {{0, 0, P}, {S, 0, Middle}, {3000, 0, P}}); };
	const auto Base = Make(1090, Q);
	REQUIRE(Base.Chunks.size() == 26);
	REQUIRE(std::set<std::uint64_t>(Base.MeshHashes.begin(), Base.MeshHashes.end()).size() == 26);
	for (double S : {1070., 1091., 1130., 1195., 1210., 1250.})
	{
		const auto Moved = Make(S, Q);
		REQUIRE(Changed(Base.MeshHashes, Moved.MeshHashes) >= 2 && Changed(Base.MeshHashes, Moved.MeshHashes) <= 4);
	}
	const auto Spaced = Make(1090, Dense);
	REQUIRE(Changed(Base.MeshHashes, Spaced.MeshHashes) == 0); // rails and trackbed stay
	REQUIRE(Changed(Base.InstanceHashes, Spaced.InstanceHashes) >= 9 && Changed(Base.InstanceHashes, Spaced.InstanceHashes) <= 12);
	// Another construction touches its own range and the faces beside it.
	auto Look = std::make_shared<FCompiledTrackVisual>(*Q);
	Look->Trackbed = P->Trackbed;
	const auto Other = Make(1090, Look);
	REQUIRE(Changed(Base.MeshHashes, Other.MeshHashes) <= 12);
	// A longer track: only its last chunk.
	const auto Longer = StraightTrack(5010);
	const auto Grown = PlanOf(*Longer, {{0, 0, P}, {1090, 0, Q}, {3000, 0, P}});
	REQUIRE(Changed(Base.MeshHashes, Grown.MeshHashes) <= 2 && Changed(Base.InstanceHashes, Grown.InstanceHashes) <= 2);

	// Sleepers of the whole plan: complete, once each, and the same as without borders if the grid is the same.
	FRenderReport Report;
	auto Place = [&](const FConstructionPlan &Plan)
	{
		std::vector<double> D;
		for (const auto &C : Plan.Chunks)
		{
			std::vector<FRenderInstance> Out;
			REQUIRE(PlaceSleepers(*A, *Plan.Ranges[C.Construction].Visual, C, Out, Report, &Plan.Ranges[C.Construction].Sleepers) == Status::Ok);
			for (const auto &I : Out)
			{
				REQUIRE(I.Distance >= C.D0.Value && I.Distance <= C.D1.Value && std::abs(I.Position.X - I.Distance) < 1e-6);
				D.push_back(I.Distance);
			}
		}
		REQUIRE(std::is_sorted(D.begin(), D.end()) && std::adjacent_find(D.begin(), D.end()) == D.end());
		return D;
	};
	REQUIRE(Place(Base) == Place(PlanOf(*A, {{0, 0, P}})));
	REQUIRE(Place(PlanOf(*A, {{0, 0, P}, {1300, 0, Q}})) == Place(Base)); // the border lies on a sleeper
	const auto Mixed = Place(Spaced);
	for (size_t I = 1; I < Mixed.size(); ++I) REQUIRE(Mixed[I] - Mixed[I - 1] > .32 && Mixed[I] - Mixed[I - 1] < .976);

	// One construction gives the same chunks as before.
	std::vector<FChunkRange> Single;
	REQUIRE(PartitionVisualAlignment(*A, *P, Single, Report) == Status::Ok);
	const auto Alone = PlanOf(*A, {{0, 0, P}});
	REQUIRE(Alone.Chunks.size() == Single.size());
	for (size_t I = 0; I < Single.size(); ++I)
		REQUIRE(Alone.Chunks[I].S0 == Single[I].S0 && Alone.Chunks[I].S1 == Single[I].S1 && Alone.Chunks[I].D0 == Single[I].D0 && Alone.Chunks[I].D1 == Single[I].D1 &&
			Alone.Chunks[I].GeometryHash == Single[I].GeometryHash && Alone.Chunks[I].Start.bCloseBed == Single[I].Start.bCloseBed);
	FConstructionPlan Plan;
	for (const std::vector<FVisualSpan> &Bad : {std::vector<FVisualSpan>{}, {{1, 0, P}}, {{0, 0, P}, {5000, 0, Q}}, {{0, 0, P}, {20, 0, Q}, {20, 0, P}}, {{0, 0, nullptr}}})
		REQUIRE(PlanConstructions(*A, Bad, {}, Plan, Report) == Status::InvalidInput);
	std::puts("RR-S-CONS-03 local hashes, chunk borders and one grid for the whole track passed");
}

void TestConstructions()
{
	TestTrackbedEnds();
	TestRailEnds();
	TestBallastBlend();
	TestSleeperJoints();
	TestJointFaces();
	TestConstructionPlan();
}
}
