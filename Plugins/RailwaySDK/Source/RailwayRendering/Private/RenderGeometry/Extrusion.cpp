#include "RenderGeometry/Extrusion.h"
#include "RailMeshDeform.h"
#include "TrackCore/TrackConstants.h"
#include "RailBox.h"
#include "SamplingInternal.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

namespace Railway::Rendering
{
using namespace Track;

static void WriteVector(std::vector<float> &Buffer, FTrackVec3 V)
{
	Buffer.insert(Buffer.end(), {float(V.X), float(V.Y), float(V.Z)});
}

bool CanBlend(const FCompiledTrackVisual &Before, const FCompiledTrackVisual &After)
{
	if (!Before.Trackbed || !After.Trackbed)
		return false;
	const auto &A = *Before.Trackbed, &B = *After.Trackbed;
	return A.bBallast && B.bBallast && !A.bClosed && !B.bClosed &&
		std::equal(A.Ring.begin(), A.Ring.end(), B.Ring.begin(), B.Ring.end(), [](const auto &P, const auto &Q)
			{ return P.ProfileVertex == Q.ProfileVertex && P.Anchor == Q.Anchor; }) &&
		std::equal(A.Strips.begin(), A.Strips.end(), B.Strips.begin(), B.Strips.end(), [](const auto &P, const auto &Q)
			{ return P.Out == Q.Out && P.In == Q.In; });
}

namespace
{
// Point of a trackbed at a station, and how fast it moves sideways while the bed changes its shape.
struct FBedPoint
{
	double W = 0, Z = 0, Perimeter = 0, WPerMeter = 0, ZPerMeter = 0;
};

FBedPoint BedPointAt(const FCompiledSection &Bed, size_t I, double S, std::span<const FBedBlend> Blends)
{
	const auto &Own = Bed.Ring[I];
	for (const auto &B : Blends)
	{
		const double U = (S - B.Station) / B.Length; // -1/2 to 1/2
		if (!(std::abs(U) <= .5 + 1e-9)) continue;
		const auto &P = B.Before->Ring[I], &Q = B.After->Ring[I];
		const double T = std::clamp(U + .5, 0., 1.);
		// Both sides of a border compute the same numbers. At its ends the surface has an edge, which is shaded like a smooth one.
		const double Rate = (std::abs(U) >= .5 - 1e-9 ? .5 : 1.) / B.Length;
		return {std::lerp(P.W, Q.W, T), std::lerp(P.Z, Q.Z, T), std::lerp(P.Perimeter, Q.Perimeter, T), (Q.W - P.W) * Rate, (Q.Z - P.Z) * Rate};
	}
	return {Own.W, Own.Z, Own.Perimeter};
}
}

ERenderStatus BuildChunkMesh(const FTrackAlignment &A, const FCompiledTrackVisual &Visual,
							 const FChunkMeshRequest &Request, FRenderMeshBuffers &Out, FSamplingStats &Stats,
							 FRenderReport &Report, const std::atomic<bool> *Cancel)
{
	Out = {};
	Stats = {};
	const auto &Settings = Visual.Settings;
	const auto *Chunk = Request.Chunk;
	if (Request.DebugSamplerCuts) Request.DebugSamplerCuts->clear();
	auto Fail = [&](ERenderIssueCode Code, const char *Field, double S = 0, double Value = 0, double Limit = 0) {
		Report.Issues.push_back({ERenderIssueSeverity::Error, Code, S, Value, Limit, Field});
		if (Code == ERenderIssueCode::TrackStatus)
			return ERenderStatus::TrackQueryFailed;
		if (Code == ERenderIssueCode::VertexBudgetExceeded)
			return ERenderStatus::BudgetExceeded;
		return ERenderStatus::InvalidInput;
	};
	if (Cancel && Cancel->load())
		return ERenderStatus::Cancelled;
	if (!Chunk || (!Request.bRails && !(Request.bTrackbed && Visual.Trackbed)) || Request.Lod < 0 || size_t(Request.Lod) >= Settings.Lods.size() ||
		!std::isfinite(Settings.PositionScale) || Settings.PositionScale <= 0 || !std::isfinite(Length(Chunk->Origin)))
		return Fail(ERenderIssueCode::InvalidSettings, "MeshRequest");

	const auto Start = A.EvaluateTrackFrame(Chunk->S0);
	if (!Start.IsOk())
		return Fail(ERenderIssueCode::TrackStatus, "Start", Chunk->S0.Value, double(Start.Status));
	FGaugeParams Derived;
	if (DeriveGaugeParams(A, Derived, Chunk->S0) != ERenderStatus::Ok)
		return Fail(ERenderIssueCode::TrackStatus, "Gauge", Chunk->S0.Value, double(ETrackStatus::InvalidInput));
	const auto &Host = Visual.Gauge;
	const bool HasHost = Host.Gauge != 0 || Host.MeasurementDepth != 0 || Host.CantReferenceWidth != 0;
	const double Magnitude = std::max(1., Length(Start.Value.Origin));
	const double Epsilon = 1e-9 + 8 * (std::nextafter(Magnitude, std::numeric_limits<double>::infinity()) - Magnitude);
	const auto Gauge = HasHost ? Host : Derived;
	const auto Delta = [](double X, double Y) { return std::isfinite(X) ? std::abs(X - Y) : INFINITY; };
	const double Error =
		std::max({Delta(Gauge.Gauge, Derived.Gauge), Delta(Gauge.MeasurementDepth, Derived.MeasurementDepth),
				  Delta(Gauge.CantReferenceWidth, Derived.CantReferenceWidth)});
	if (!(Error <= Epsilon) || Gauge.Gauge <= 0 || Gauge.CantReferenceWidth <= 0)
		return Fail(ERenderIssueCode::GaugeSourceMismatch, "Gauge", Chunk->S0.Value, Error, Epsilon);

	const auto *Bed = Request.bTrackbed && Visual.Trackbed ? &*Visual.Trackbed : nullptr;
	std::vector<FCrossSectionPoint> Points;
	std::vector<FBedBlend> Blends;
	if (Bed)
	{
		if (Bed->Strips.empty() || !(Bed->Perimeter > 0) ||
			!(Bed->TileAlong > 0 && Bed->TileAcross > 0))
			return Fail(ERenderIssueCode::InvalidSettings, "Trackbed");
		for (auto Strip : Bed->Strips)
			for (auto Id : {Strip.Out, Strip.In})
			{
				if (Id >= Bed->Ring.size() || Visual.TrackbedMaterialBase + Strip.Region > 65535)
					return Fail(ERenderIssueCode::InvalidSettings, "Trackbed.Strip");
				const auto &P = Bed->Ring[Id];
				Points.push_back({P.W, P.Z, P.Anchor});
			}
		for (const auto &B : Request.Blends)
		{
			if (!B.Reaches(Chunk->S0.Value, Chunk->S1.Value)) continue;
			if (!B.Before || !B.After || !(B.Length > 0) || B.Before->Ring.size() != Bed->Ring.size() || B.After->Ring.size() != Bed->Ring.size())
				return Fail(ERenderIssueCode::InvalidSettings, "Trackbed.Blend", B.Station);
			Blends.push_back(B);
			const auto &Other = Bed == B.Before ? *B.After : *B.Before;
			for (auto Strip : Bed->Strips)
				for (auto Id : {Strip.Out, Strip.In}) Points.push_back({Other.Ring[Id].W, Other.Ring[Id].Z, Other.Ring[Id].Anchor});
		}
	}
	if (Visual.Rail && Visual.RailMesh)
		return Fail(ERenderIssueCode::InvalidSettings, "RailGeometryMode");
	const bool ProfileRails = Request.bRails && Visual.Rail.has_value();
	if (ProfileRails)
	{
		if (Visual.Rail->Lods.empty() || !(Visual.RailTileAlong > 0 && Visual.RailTileAcross > 0) ||
			!std::isfinite(Visual.RailTileAlong + Visual.RailTileAcross))
			return Fail(ERenderIssueCode::InvalidSettings, "Rail");
		const auto &Profile = Visual.Rail->Lods[std::min(size_t(Request.Lod), Visual.Rail->Lods.size() - 1)];
		const auto &Ring = Profile.Ring;
		const auto &Strips = Profile.Strips;
		if (Strips.size() < 3 || Ring.empty() || !(Profile.Perimeter > 0))
			return Fail(ERenderIssueCode::TooFewVertices, "Ring");


		for (double Sign : {1., -1.})
			for (auto Strip : Strips)
				for (auto Id : {Strip.Out, Strip.In})
				{
					if (Id >= Ring.size())
						return Fail(ERenderIssueCode::InvalidSettings, "Strip");
					const auto &P = Ring[Id];
					Points.push_back({Sign * P.W, P.Z, P.Anchor});
				}
	}

	FRenderMeshBuffers Buffer;
	Buffer.Origin = Chunk->Origin;
	std::vector<FStation> Grid;
	if (Request.bRails && Visual.RailMesh)
	{
		const auto Result = DeformRailMeshChunk(A, Visual, *Chunk, Gauge, Buffer, Stats, Report, Cancel,
												Request.DebugSamplerCuts, Grid, std::move(Points), Request.Lod);
		if (Result != ERenderStatus::Ok) return Result;
		if (!Bed)
		{
			Out = std::move(Buffer);
			return Result;
		}
	}
	else if (ProfileRails || !Request.bRails)
	{
		const auto Result = SampleWithBudget(A, Chunk->S0, Chunk->S1, Points, Settings.Lods[Request.Lod], Grid,
											 Stats, Report, Settings.MaxStationsPerChunk, true);
		if (Result != ERenderStatus::Ok)
			return Result;
	}
	else
	{
		// SYNTH_RailBox. Position the inner faces at ±G/2. Centre the tops on
		// the running references whenever e permits a positive box width.
		const double Inner = Gauge.Gauge * .5;
		const double Width = Gauge.CantReferenceWidth - Gauge.Gauge;
		const double Outer = Inner + (Width > Epsilon ? Width : .065);
		const double Depth = std::max(.15, Gauge.MeasurementDepth);
		std::array<FCrossSectionPoint, 8> Q{};
		for (int Side = 0; Side < 2; ++Side)
		{
			const double Sign = Side ? -1. : 1.;
			Q[4 * Side] = {Sign * Inner, -Depth, EAnchor::Track};
			Q[4 * Side + 1] = {Sign * Outer, -Depth, EAnchor::Track};
			Q[4 * Side + 2] = {Sign * Outer, 0, EAnchor::Track};
			Q[4 * Side + 3] = {Sign * Inner, 0, EAnchor::Track};
		}
		std::vector<FCrossSectionPoint> Samples(Q.begin(), Q.end());
		Samples.insert(Samples.end(), Points.begin(), Points.end());
		auto Status = SampleWithBudget(A, Chunk->S0, Chunk->S1, Samples, Settings.Lods[Request.Lod], Grid, Stats, Report,
									   std::min(Settings.MaxStationsPerChunk, Settings.Chunks.MaxVerticesPerChunk / 16u));
		if (Status != ERenderStatus::Ok) return Status;
		if (Grid.size() * 16 + 16 > Settings.Chunks.MaxVerticesPerChunk)
			return Fail(ERenderIssueCode::VertexBudgetExceeded, "MeshBudget", Chunk->S0.Value, double(Grid.size() * 16),
						Settings.Chunks.MaxVerticesPerChunk);

		FRenderMeshBuffers Mesh;
		Mesh.Origin = Chunk->Origin;
		auto Read = [&](std::uint32_t I) -> FTrackVec3 {
			return {Mesh.Positions[3 * I], Mesh.Positions[3 * I + 1], Mesh.Positions[3 * I + 2]};
		};
		auto Triangle = [&](std::uint32_t I, std::uint32_t J, std::uint32_t K, FTrackVec3 Normal) {
			// Check for collapse/inversion after the final float conversion.
			const auto Area = Dot(Cross(Read(K) - Read(I), Read(J) - Read(I)), Normal);
			if (!std::isfinite(Area) || Area <= 0)
				return false;
			Mesh.Indices.insert(Mesh.Indices.end(), {I, J, K});
			return true;
		};
		for (auto S : Grid)
		{
			if (Cancel && Cancel->load())
				return ERenderStatus::Cancelled;
			const auto Frame = A.EvaluateTrackFrame(S);
			if (!Frame.IsOk())
				return Fail(ERenderIssueCode::TrackStatus, "Frame", S.Value, double(Frame.Status));
			auto F = Frame.Value;
			auto& B = F.Basis;
			if (S.Value > 0 && S.Value < A.GetHorizontalLength())
			{
				const auto Before = A.EvaluateTrackFrame(S, ETrackSide::Before);
				if (!Before.IsOk())
					return Fail(ERenderIssueCode::TrackStatus, "Before", S.Value, double(Before.Status));
				const auto &Prev = Before.Value.Basis;
				if (Length(B.T - Prev.T) > 1e-6 || Length(B.U - Prev.U) > 1e-6)
				{
					// Mitre axes at a grade break, with secant correction.
					auto Bisect = [](FTrackVec3 X, FTrackVec3 Y) { return (X + Y) * (1. / (1. + Dot(X, Y))); };
					B.U = Bisect(B.U, Prev.U);
					B.R = Bisect(B.R, Prev.R);
					B.T = Normalize(B.T + Prev.T);
				}
			}
			F.Origin = F.Origin - Mesh.Origin;
			const bool Connect = Mesh.VertexCount() != 0;
			for (int Edge = 0; Edge < 8; ++Edge)
			{
				const auto P = Q[Edge];
				const auto Next = Q[(Edge / 4) * 4 + (Edge + 1) % 4];
				const double Sign = Edge < 4 ? 1. : -1.;
				const auto Normal = Normalize((B.R * (Next.Z - P.Z) - B.U * (Next.W - P.W)) * Sign);
				auto I = Mesh.VertexCount();
				for (auto V : {P, Next})
				{
					const auto Local = RailBoxPosition(F, V.W, V.Z) * Settings.PositionScale;
					if (!(Length(Local) <= std::numeric_limits<float>::max()))
						return Fail(ERenderIssueCode::NonFinite, "Position", S.Value);
					WriteVector(Mesh.Positions, Local);
					WriteVector(Mesh.Normals, Normal);
					WriteVector(Mesh.Tangents, B.T);
					Mesh.BinormalSigns.push_back(float(-Sign));
					Mesh.LocalDistance.push_back(float(F.Distance.Value - Chunk->D0.Value));
					Mesh.UV0.insert(Mesh.UV0.end(), {float(F.Distance.Value), float(V.Z)});
					Mesh.UV1.insert(Mesh.UV1.end(), {0, 0});
				}
				if (Connect)
				{
					auto J = I + 1;
					if (Edge >= 4)
						std::swap(I, J);
					if (!Triangle(I - 16, I, J, Normal) || !Triangle(I - 16, J, J - 16, Normal))
						return Fail(ERenderIssueCode::DegenerateEdge, "RailBox", S.Value);
				}
			}
		}
		for (bool bEnd : {false, true})
		{
			if (!(bEnd ? Chunk->End : Chunk->Start).bCloseRails) continue;
			const std::uint32_t Ring = bEnd ? std::uint32_t(Grid.size() - 1) * 16 : 0;
			const auto Frame = A.EvaluateTrackFrame(bEnd ? Grid.back() : Grid.front());
			if (!Frame.IsOk())
				return Fail(ERenderIssueCode::TrackStatus, "Frame", Chunk->S0.Value, double(Frame.Status));
			const auto Normal = Frame.Value.Basis.T * (bEnd ? 1. : -1.);
			for (std::uint32_t Side = 0; Side < 2; ++Side)
			{
				const auto Base = Mesh.VertexCount();
				for (std::uint32_t J = 0; J < 4; ++J)
				{
					const auto From = Ring + 8 * Side + 2 * J;
					const auto &P = Q[4 * Side + J];
					WriteVector(Mesh.Positions, Read(From));
					WriteVector(Mesh.Normals, Normal);
					WriteVector(Mesh.Tangents, Frame.Value.Basis.R);
					Mesh.BinormalSigns.push_back(bEnd ? 1.f : -1.f);
					Mesh.LocalDistance.push_back(float(Mesh.LocalDistance[From]));
					Mesh.UV0.insert(Mesh.UV0.end(), {float(P.W), float(P.Z)});
					Mesh.UV1.insert(Mesh.UV1.end(), {0, 0});
				}
				for (std::uint32_t J : {1u, 2u})
					if (!Triangle(Base, Base + J, Base + J + 1, Normal) && !Triangle(Base, Base + J + 1, Base + J, Normal))
						return Fail(ERenderIssueCode::DegenerateEdge, "RailBox", Chunk->S0.Value);
			}
		}
		const double OffsetError = std::abs(Inner + Outer - Gauge.CantReferenceWidth);
		const double ErrorLimit = Settings.RailWidthError > 0 ? Settings.RailWidthError : std::max(.010, .01 * Gauge.CantReferenceWidth);
		if (OffsetError > Settings.RailWidthWarn || OffsetError > ErrorLimit)
		{
			const bool Severe = OffsetError > ErrorLimit;
			Report.Issues.push_back({Severe ? ERenderIssueSeverity::Error : ERenderIssueSeverity::Warning,
				ERenderIssueCode::RailWidthMismatch, Chunk->S0.Value, OffsetError,
				Severe ? ErrorLimit : Settings.RailWidthWarn, "SYNTH_RailBox"});
		}
		Mesh.Sections.push_back({0, static_cast<std::uint32_t>(Mesh.Indices.size()), 0});
		Buffer = std::move(Mesh);
		if (!Bed)
		{
			Out = std::move(Buffer);
			return ERenderStatus::Ok;
		}
	}
	// Where a transition begins and ends the surface has an edge, so there must be points. A border itself is always a chunk end.
	for (const auto &B : Blends)
		for (double Side : {-.5, .5})
		{
			const FStation Edge(B.Station + Side * B.Length);
			if (!(Edge > Chunk->S0 && Edge < Chunk->S1)) continue;
			const auto At = std::lower_bound(Grid.begin(), Grid.end(), Edge);
			// Points at a smaller distance than this would only give triangles without area.
			constexpr double Same = 1e-3;
			if (At->Value - Edge.Value >= Same && Edge.Value - std::prev(At)->Value >= Same) Grid.insert(At, Edge);
		}
	// Independent horizontal and cant prefix sums can differ by a few ULPs.
	// Sample both sides before emitting one ring per coincident station.
	// Keep exact chunk endpoints and prefer a grade break inside the chunk.
	size_t Rings = 0;
	for (const auto S : Grid)
	{
		if (Rings && S.Value - Grid[Rings-1].Value <= K_StationAbsoluteTolerance &&
			!(Rings == 1 && S == Chunk->S1))
		{
			if (S == Chunk->S1 || (Rings > 1 && A.EvaluateGradient(S, ETrackSide::Before).Value != A.EvaluateGradient(S).Value))
				Grid[Rings-1] = S;
			continue;
		}
		Grid[Rings++] = S;
	}
	Grid.resize(Rings);
	std::vector<FTrackFrame> Frames(Grid.size());
	std::vector<ETrackStatus> States(Grid.size());
	if (A.EvaluateTrackFrames(Grid, {}, Frames, States) != ETrackStatus::Ok ||
		std::any_of(States.begin(), States.end(), [](auto State) { return State != ETrackStatus::Ok; }))
		return Fail(ERenderIssueCode::TrackStatus, "Frames", Chunk->S0.Value);
	for (auto &F : Frames)
	{
		if (F.Station.Value <= 0 || F.Station.Value >= A.GetHorizontalLength())
			continue;
		const auto PrevFrame = A.EvaluateTrackFrame(F.Station, ETrackSide::Before);
		if (!PrevFrame.IsOk())
			return Fail(ERenderIssueCode::TrackStatus, "Before", F.Station.Value);
		const auto &Prev = PrevFrame.Value.Basis;
		auto &B = F.Basis;
		if (Length(B.T - Prev.T) > 1e-6 || Length(B.U - Prev.U) > 1e-6)
		{
			auto Bisect = [](FTrackVec3 X, FTrackVec3 Y) { return (X + Y) * (1. / (1. + Dot(X, Y))); };
			B.U = Bisect(B.U, Prev.U);
			B.R = Bisect(B.R, Prev.R);
			B.T = Normalize(B.T + Prev.T);
		}
	}

	if (ProfileRails)
	{
		const auto &Profile = Visual.Rail->Lods[std::min(size_t(Request.Lod), Visual.Rail->Lods.size() - 1)];
		const auto &Ring = Profile.Ring;
		const auto &Strips = Profile.Strips;
		const auto& Fine = Visual.Rail->Lods.front();
		const size_t Seams = size_t(!Chunk->Start.bCloseRails) + size_t(!Chunk->End.bCloseRails);
		const size_t Count = 2 * ((Grid.size() - Seams) * Ring.size() + Seams * Fine.Ring.size() +
			(Chunk->Start.bCloseRails + Chunk->End.bCloseRails) * Strips.size());
		if (Count > Settings.Chunks.MaxVerticesPerChunk)
			return Fail(ERenderIssueCode::VertexBudgetExceeded, "Rail", Chunk->S0.Value, double(Count),
						Settings.Chunks.MaxVerticesPerChunk);

		Buffer.Positions.reserve(Count * 3);
		Buffer.Normals.reserve(Count * 3);
		Buffer.Tangents.reserve(Count * 3);
		Buffer.BinormalSigns.reserve(Count);
		Buffer.UV0.reserve(Count * 2);
		Buffer.UV1.reserve(Count * 2);
		std::array<std::vector<std::uint32_t>, 256> Groups;
		const double Lu = Visual.RailTileAlong, Lv = Visual.RailTileAcross;
		const double Offset = std::floor(Frames.front().Distance.Value / Lu) * Lu;
		auto Vertex = [&](const FTrackFrame &F, double Sign, const FRingEntry &P, int Cap, double Perimeter) {
			const auto &B = F.Basis;
			const auto Right = B.R * Sign;
			const auto X = ((F.Origin - Buffer.Origin) + Right * P.W + B.U * P.Z) * Settings.PositionScale;
			const auto N = Cap ? B.T * double(Cap) : Normalize(Right * P.NU + B.U * P.NV);
			const auto Axis = Cap ? Right : B.T;
			const auto Tx = Normalize(Axis - N * Dot(Axis, N));
			const auto V = Cap ? B.U : Right * P.DU + B.U * P.DV;
			const auto Hand = Dot(Cross(N, Tx), V);
			const double UvX = Cap ? P.W / Lv : (F.Distance.Value - Offset) / Lu;
			const double UvY = (Cap ? P.Z : P.Perimeter) / Lv;
			if (!(Length(X) <= std::numeric_limits<float>::max()) || !(std::abs(Hand) > 1e-12) ||
				!(std::abs(UvX) + std::abs(UvY) <= std::numeric_limits<float>::max()))
				return false;
			WriteVector(Buffer.Positions, X);
			WriteVector(Buffer.Normals, N);
			WriteVector(Buffer.Tangents, Tx);
			Buffer.BinormalSigns.push_back(Hand < 0 ? -1.f : 1.f);
			Buffer.LocalDistance.push_back(float(F.Distance.Value - Chunk->D0.Value));
			Buffer.UV0.insert(Buffer.UV0.end(), {float(UvX), float(UvY)});
			Buffer.UV1.insert(Buffer.UV1.end(), {Cap ? 0.f : float(P.Region), float(P.Perimeter / Perimeter)});
			return true;
		};
		auto TriangleAt = [&](std::uint8_t Slot, uint32_t I, uint32_t J, uint32_t K, bool Flip) {
			auto Position = [&](size_t Index) -> FTrackVec3 {
				const auto *P = Buffer.Positions.data() + 3 * Index;
				return {P[0], P[1], P[2]};
			};
			if (Flip)
				std::swap(J, K);
			const auto Area = Cross(Position(K) - Position(I), Position(J) - Position(I));
			if (!(Length(Area) >= 2e-12 * Settings.PositionScale * Settings.PositionScale))
				return false;
			Groups[Slot].insert(Groups[Slot].end(), {I, J, K});
			return true;
		};
		// Adjacent chunks select LODs independently. Use the same high-detail ring
		// on each internal boundary and join unequal rings by perimeter order.
		for (double Sign : {1., -1.})
		{
			const FCompiledSection* Previous = nullptr;
			uint32_t PrevBase = 0;
			for (const auto &F : Frames)
			{
				if (Cancel && Cancel->load())
					return ERenderStatus::Cancelled;
				const bool Seam = (&F == &Frames.front() && !Chunk->Start.bCloseRails) ||
					(&F == &Frames.back() && !Chunk->End.bCloseRails);
				const auto& Current = Seam ? Fine : Profile;
				const auto Base = Buffer.VertexCount();
				for (const auto &P : Current.Ring)
					if (!Vertex(F, Sign, P, 0, Current.Perimeter))
						return Fail(ERenderIssueCode::NonFinite, "RailVertex", F.Station.Value);
				if (Previous == &Current)
				{
					for (auto S : Current.Strips)
						if (!TriangleAt(S.Region, PrevBase + S.Out, Base + S.In, PrevBase + S.In, Sign < 0) ||
							!TriangleAt(S.Region, PrevBase + S.Out, Base + S.Out, Base + S.In, Sign < 0))
							return Fail(ERenderIssueCode::DegenerateEdge, "RailStrip", F.Station.Value);
				}
				else if (Previous)
				{
					const auto& Left = Previous->Strips;
					const auto& Right = Current.Strips;
					size_t I = 0, J = 0;
					while (I < Left.size() || J < Right.size())
					{
						if (I < Left.size() && J < Right.size())
						{
							const auto& P = Previous->Ring[Left[I].In];
							const auto& Q = Current.Ring[Right[J].In];
							// End matching strips together. The next Out may have a different
							// hard-edge normal, UV seam or material region at this position.
							if (P.W == Q.W && P.Z == Q.Z)
							{
								const auto LStrip = Left[I++], RStrip = Right[J++];
								if (!TriangleAt(LStrip.Region, PrevBase + LStrip.Out, Base + RStrip.In, PrevBase + LStrip.In, Sign < 0) ||
									!TriangleAt(RStrip.Region, PrevBase + LStrip.Out, Base + RStrip.Out, Base + RStrip.In, Sign < 0))
									return Fail(ERenderIssueCode::DegenerateEdge, "RailTransition", F.Station.Value);
								continue;
							}
						}
						const bool AdvanceLeft = J == Right.size() || (I < Left.size() &&
							Previous->Ring[Left[I].In].Perimeter / Previous->Perimeter <
							Current.Ring[Right[J].In].Perimeter / Current.Perimeter);
						const auto A0 = PrevBase + (I < Left.size() ? Left[I].Out : Left.back().In);
						const auto B0 = Base + (J < Right.size() ? Right[J].Out : Right.back().In);
						const auto Strip = AdvanceLeft ? Left[I++] : Right[J++];
						const auto Tip = (AdvanceLeft ? PrevBase : Base) + Strip.In;
						if (!TriangleAt(Strip.Region, A0, B0, Tip, Sign < 0))
							return Fail(ERenderIssueCode::DegenerateEdge, "RailTransition", F.Station.Value);
					}
				}
				Previous = &Current;
				PrevBase = Base;
			}
		}
		for (double Sign : {1., -1.})
			for (int Cap : {-1, 1})
			{
				if (!(Cap < 0 ? Chunk->Start : Chunk->End).bCloseRails)
					continue;
				const auto &F = Cap < 0 ? Frames.front() : Frames.back();
				const auto Base = Buffer.VertexCount();
				for (auto S : Strips)
					if (!Vertex(F, Sign, Ring[S.Out], Cap, Profile.Perimeter))
						return Fail(ERenderIssueCode::NonFinite, "RailCap", F.Station.Value);
				for (auto T : Profile.CapTriangles)
					if (std::max({T[0], T[1], T[2]}) >= Strips.size() ||
						!TriangleAt(0, Base + T[0], Base + T[1], Base + T[2], Sign * Cap > 0))
						return Fail(ERenderIssueCode::DegenerateEdge, "RailCap", F.Station.Value);
			}
		for (std::uint16_t Slot = 0; Slot < Groups.size(); ++Slot)
		{
			const auto &Indices = Groups[Slot];
			if (Indices.empty())
				continue;
			Buffer.Sections.push_back({static_cast<std::uint32_t>(Buffer.Indices.size()),
									   static_cast<std::uint32_t>(Indices.size()), Slot});
			Buffer.Indices.insert(Buffer.Indices.end(), Indices.begin(), Indices.end());
		}
	}
	if (Bed)
	{
		const auto Step = static_cast<std::uint32_t>(Bed->Ring.size());
		const auto CloseEnds = size_t(Chunk->Start.bCloseBed) + size_t(Chunk->End.bCloseBed);
		const auto Count = Buffer.VertexCount() + Frames.size() * Step + CloseEnds * (Bed->bClosed ? Bed->Strips.size() : 4 * Bed->Strips.size());
		if (Count > Settings.Chunks.MaxVerticesPerChunk)
			return Fail(ERenderIssueCode::VertexBudgetExceeded, "Trackbed", Chunk->S0.Value, double(Count),
						Settings.Chunks.MaxVerticesPerChunk);
		std::array<std::vector<std::uint32_t>, 256> Groups;
		const double Offset = std::floor(Frames.front().Distance.Value / Bed->TileAlong);
		std::vector<FTrackVec3> Positions(Step), Normals(Step), Along(Step);
		std::vector<double> Perimeters(Step);
		std::vector<std::vector<FTrackVec3>> EndRings;
		for (const auto &F : Frames)
		{
			if (Cancel && Cancel->load()) return ERenderStatus::Cancelled;
			const auto Base = Buffer.VertexCount();
			const auto Level = MakeTrackBasis(F.Heading, F.Pitch, 0);
			const auto T = F.Basis.T;
			for (size_t I = 0; I < Step; ++I)
			{
				const bool Flat = Bed->Ring[I].Anchor == EAnchor::Level;
				const auto &Axes = Flat ? Level : F.Basis;
				const auto P = BedPointAt(*Bed, I, F.Station.Value, Blends);
				Perimeters[I] = P.Perimeter;
				Along[I] = P.WPerMeter == 0 && P.ZPerMeter == 0 ? T :
					Normalize(T * std::hypot(1., F.Grade) + Axes.R * P.WPerMeter + Axes.U * P.ZPerMeter);
				Positions[I] = ((Flat ? F.ReferencePoint : F.Origin) - Buffer.Origin) + Axes.R * P.W + Axes.U * P.Z;
				Normals[I] = {};
			}
			// A soft corner shares an index, so it accumulates both placed edge normals.
			for (auto Strip : Bed->Strips)
			{
				for (auto Id : {Strip.Out, Strip.In})
				{
					const auto N = Cross(Along[Id], Positions[Strip.In] - Positions[Strip.Out]);
					if (!(Length(N) > 1e-12))
						return Fail(ERenderIssueCode::DegenerateEdge, "Trackbed.Edge", F.Station.Value);
					Normals[Id] = Normals[Id] + Normalize(N);
				}
			}
			for (size_t I = 0; I < Step; ++I)
			{
				const auto &P = Bed->Ring[I];
				const auto X = Positions[I] * Settings.PositionScale;
				const double U = F.Distance.Value / Bed->TileAlong - Offset, V = Perimeters[I] / Bed->TileAcross;
				if (!(Length(X) + std::abs(U) + std::abs(V) <= std::numeric_limits<float>::max()) ||
					!(Length(Normals[I]) > 1e-12))
					return Fail(ERenderIssueCode::NonFinite, "Trackbed.Vertex", F.Station.Value);
				WriteVector(Buffer.Positions, X);
				WriteVector(Buffer.Normals, Normalize(Normals[I]));
				WriteVector(Buffer.Tangents, Along[I]);
				Buffer.BinormalSigns.push_back(1.f);
				Buffer.LocalDistance.push_back(float(F.Distance.Value - Chunk->D0.Value));
				Buffer.UV0.insert(Buffer.UV0.end(), {float(U), float(V)});
				Buffer.UV1.insert(Buffer.UV1.end(), {float(P.Region), float(P.Perimeter / Bed->Perimeter)});
			}
			if (&F == &Frames.front() || &F == &Frames.back()) EndRings.push_back(Positions);
			if (&F == &Frames.front()) continue;
			for (auto Strip : Bed->Strips)
			{
				const auto D = Base + Strip.Out, C = Base + Strip.In;
				auto Position = [&](size_t Index) -> FTrackVec3 {
					const auto *P = Buffer.Positions.data() + 3 * Index;
					return {P[0], P[1], P[2]};
				};
				const auto Origin = Position(D-Step);
				const auto Diagonal = Position(C) - Origin;
				const double MinArea = 2e-12 * Settings.PositionScale * Settings.PositionScale;
				if (!(Length(Cross(Diagonal, Position(C-Step)-Origin)) >= MinArea &&
					  Length(Cross(Position(D)-Origin, Diagonal)) >= MinArea))
					return Fail(ERenderIssueCode::DegenerateEdge, "Trackbed.Strip", F.Station.Value);
				auto &Group = Groups[Strip.Region];
				Group.insert(Group.end(), {D-Step, C-Step, C, D-Step, C, D});
			}
		}
		for (bool bEnd : {false, true})
		{
			if (!(bEnd ? Chunk->End : Chunk->Start).bCloseBed) continue;
			const auto &F = bEnd ? Frames.back() : Frames.front();
			const auto &Ring = bEnd ? EndRings.back() : EndRings.front();
			const auto Level = MakeTrackBasis(F.Heading, F.Pitch, 0);
			const auto Middle = F.ReferencePoint - Buffer.Origin;
			const auto Normal = F.Basis.T * (bEnd ? 1. : -1.);
			auto Vertex = [&](FTrackVec3 X)
			{
				WriteVector(Buffer.Positions, X * Settings.PositionScale);
				WriteVector(Buffer.Normals, Normal);
				WriteVector(Buffer.Tangents, Level.R);
				Buffer.BinormalSigns.push_back(Dot(Cross(Normal, Level.R), Level.U) < 0 ? -1.f : 1.f);
				Buffer.LocalDistance.push_back(float(F.Distance.Value - Chunk->D0.Value));
				Buffer.UV0.insert(Buffer.UV0.end(), {float(Dot(X - Middle, Level.R) / Bed->TileAlong), float(Dot(X - Middle, Level.U) / Bed->TileAcross)});
				Buffer.UV1.insert(Buffer.UV1.end(), {float(Bed->EndRegion), 0.f});
				return Buffer.VertexCount() - 1;
			};
			auto Triangle = [&](std::uint32_t I, std::uint32_t J, std::uint32_t K)
			{
				auto At = [&](size_t V) -> FTrackVec3
				{ return {Buffer.Positions[3 * V], Buffer.Positions[3 * V + 1], Buffer.Positions[3 * V + 2]}; };
				const auto Area = Cross(At(K) - At(I), At(J) - At(I));
				if (Length(Area) < 2e-12 * Settings.PositionScale * Settings.PositionScale) return;
				if (Dot(Area, Normal) < 0) std::swap(J, K);
				auto &Group = Groups[Bed->EndRegion];
				Group.insert(Group.end(), {I, J, K});
			};
			if (Bed->bClosed)
			{
				const auto Base = Buffer.VertexCount();
				for (auto Strip : Bed->Strips) Vertex(Ring[Strip.Out]);
				for (auto T : Bed->CapTriangles) Triangle(Base + T[0], Base + T[1], Base + T[2]);
				continue;
			}
			// An open surface is closed down to the lower one of its two outer points.
			const auto Up = Level.U;
			auto Height = [&](FTrackVec3 X) { return Dot(X - Middle, Up); };
			const double Ground = std::min(Height(Ring[Bed->Strips.front().Out]), Height(Ring[Bed->Strips.back().In]));
			for (auto Strip : Bed->Strips)
			{
				auto L = Ring[Strip.Out], R = Ring[Strip.In];
				const double HL = Height(L) - Ground, HR = Height(R) - Ground;
				if (HL <= 0 && HR <= 0) continue;
				// Only the part above the ground.
				if (HL < 0) L = R + (L - R) * (HR / (HR - HL));
				if (HR < 0) R = L + (R - L) * (HL / (HL - HR));
				const auto I = Vertex(L), J = Vertex(R), K = Vertex(R - Up * std::max(HR, 0.)), M = Vertex(L - Up * std::max(HL, 0.));
				Triangle(I, J, K);
				Triangle(I, K, M);
			}
		}
		if (!Buffer.UV3.empty()) Buffer.UV3.resize(2 * size_t(Buffer.VertexCount()), 0.f);
		if (!Buffer.Colors.empty()) Buffer.Colors.resize(4 * size_t(Buffer.VertexCount()), 255);
		for (std::uint16_t Slot = 0; Slot < Groups.size(); ++Slot)
		{
			const auto &Group = Groups[Slot];
			if (Group.empty()) continue;
			Buffer.Sections.push_back({static_cast<std::uint32_t>(Buffer.Indices.size()),
									   static_cast<std::uint32_t>(Group.size()),
									   static_cast<std::uint16_t>(Visual.TrackbedMaterialBase + Slot)});
			Buffer.Indices.insert(Buffer.Indices.end(), Group.begin(), Group.end());
		}
	}
	Out = std::move(Buffer);
	return ERenderStatus::Ok;
}
} // namespace Railway::Rendering
