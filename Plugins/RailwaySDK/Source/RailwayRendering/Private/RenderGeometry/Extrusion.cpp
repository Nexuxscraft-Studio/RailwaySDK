#include "RenderGeometry/Extrusion.h"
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

ERenderStatus BuildChunkMesh(const FTrackAlignment &A, const FCompiledTrackVisual &Visual,
							 const FChunkMeshRequest &Request, FRenderMeshBuffers &Out, FSamplingStats &Stats,
							 FRenderReport &Report, const std::atomic<bool> *Cancel)
{
	Out = {};
	Stats = {};
	const auto &Settings = Visual.Settings;
	const auto *Chunk = Request.Chunk;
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
	if (!Chunk || !Request.bRails || Request.Lod != 0 || Settings.Lods.empty() ||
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
	// Bound both the visible boxes and the selected profile until Build 004.4.
	std::vector<FCrossSectionPoint> Samples(Q.begin(), Q.end());
	if (Visual.Rail && !Visual.Rail->Lods.empty())
	{
		for (const auto& Entry : Visual.Rail->Lods.front().Ring)
		{
			Samples.push_back({Entry.W, Entry.Z, Entry.Anchor});
			Samples.push_back({-Entry.W, Entry.Z, Entry.Anchor});
		}
	}
	std::vector<FStation> Stations;
	auto Status = SampleWithBudget(A, Chunk->S0, Chunk->S1, Samples, Settings.Lods.front(), Stations, Stats, Report,
								   std::min(Settings.MaxStationsPerChunk, Settings.Chunks.MaxVerticesPerChunk / 16u));
	if (Status != ERenderStatus::Ok)
		return Status;
	if (Stations.size() * 16 > Settings.Chunks.MaxVerticesPerChunk)
		return Fail(ERenderIssueCode::VertexBudgetExceeded, "MeshBudget", Chunk->S0.Value, double(Stations.size() * 16),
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
	for (auto S : Stations)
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
	Out = std::move(Mesh);
	return ERenderStatus::Ok;
}
} // namespace Railway::Rendering
