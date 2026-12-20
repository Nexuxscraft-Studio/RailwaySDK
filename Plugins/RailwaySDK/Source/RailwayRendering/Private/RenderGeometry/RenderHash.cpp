#include "RenderGeometry/RenderHash.h"
#include "RenderGeometry/Extrusion.h"
#include <bit>

namespace Railway::Rendering
{
namespace
{
struct FChunkDigest
{
	std::uint64_t Value = 14695981039346656037ull;
	void Word(std::uint64_t Bits)
	{
		for (int I = 0; I < 8; ++I, Bits >>= 8)
			Value = (Value ^ (Bits & 255)) * 1099511628211ull;
	}
	void Add(double D) { Word(std::bit_cast<std::uint64_t>(D)); }
	void Add(FTrackVec3 V) { Add(V.X); Add(V.Y); Add(V.Z); }
	void Add(FGaugeParams G) { Add(G.Gauge); Add(G.MeasurementDepth); Add(G.CantReferenceWidth); }
};
}

std::uint64_t HashAlignmentRange(const Track::FTrackAlignment &A, FStation S0, FStation S1)
{
	std::vector<FStation> Stations;
	if (A.SampleStations(S0, S1, 1e300, 1e300, Stations) != Track::ETrackStatus::Ok)
		return 0;
	FChunkDigest H;
	H.Word(Stations.size());
	for (auto S : Stations)
		H.Add(S.Value);
	for (auto S : Stations)
	{
		for (auto Side : {Track::ETrackSide::Before, Track::ETrackSide::After})
		{
			// Mitres consume both frame limits, including at a shared boundary.
			const auto Result = A.EvaluateTrackFrame(S, Side);
			if (!Result.IsOk())
				return 0;
			const auto &F = Result.Value;
			H.Add(F.Station.Value);
			// Origin relative to ReferencePoint captures the effective cant pivot.
			H.Add(F.Origin); H.Add(F.ReferencePoint);
			H.Add(F.Basis.T); H.Add(F.Basis.R); H.Add(F.Basis.U);
			H.Add(F.Heading); H.Add(F.Grade);
			H.Add(F.Curvature.Horizontal); H.Add(F.Curvature.HorizontalRate); H.Add(F.Curvature.Vertical);
			H.Add(F.Cant.Height); H.Add(F.Cant.Angle); H.Add(F.Cant.Gradient);
			H.Add(F.Distance.Value);
		}
	}
	FGaugeParams Gauge;
	if (DeriveGaugeParams(A, Gauge, S0) != ERenderStatus::Ok)
		return 0;
	H.Add(A.GetHorizontalLength());
	H.Add(Gauge);
	return H.Value ? H.Value : 1;
}

std::uint64_t HashChunk(const FChunkRange &C, const FCompiledTrackVisual &V, std::int32_t Lod)
{
	FChunkDigest H;
	H.Word(C.GeometryHash); H.Word(V.ContentHash); H.Word(static_cast<std::uint32_t>(Lod));
	H.Add(C.S0.Value); H.Add(C.S1.Value); H.Add(C.D0.Value); H.Add(C.D1.Value);
	H.Word(C.bFirst); H.Word(C.bLast); H.Add(C.Origin);
	H.Word(V.RailMesh.has_value());
	if (V.RailMesh)
	{
		const auto &M = V.RailMesh->Mesh;
		H.Word(M.SourceHash);
		H.Add(V.RailMesh->Inclination); H.Add(V.RailMesh->OriginLateral);
		H.Add(M.TrackDistanceTile); H.Word(static_cast<std::uint32_t>(M.UvSpanTiles));
		H.Word(static_cast<std::uint8_t>(M.UvMode));
		H.Word(static_cast<std::uint8_t>(M.NormalMode));
		H.Word(M.bGaugeExplicit); H.Add(M.GaugeSlice); H.Add(M.GaugeFaceLateral);
		H.Add(M.MinStretch); H.Add(M.MaxStretchRatio);
		H.Add(M.SegmentLength); H.Add(M.PhaseOffset); H.Add(M.MaxStretch);
		H.Word(static_cast<std::uint8_t>(M.Repeat));
		if (M.Repeat == ERailMeshRepeat::StretchToFit)
			H.Add(C.AlignmentDistance);
	}
	if (V.Trackbed)
	{
		H.Word(V.TrackbedMaterialBase);
		H.Add(V.Trackbed->TileAlong); H.Add(V.Trackbed->TileAcross);
		H.Word(V.Trackbed->Ring.size());
		for (const auto &P : V.Trackbed->Ring)
		{
			H.Add(P.W); H.Add(P.Z); H.Word(static_cast<std::uint8_t>(P.Anchor));
			H.Word(P.Region); H.Add(P.Perimeter);
		}
		for (const auto &S : V.Trackbed->Strips)
		{
			H.Word(S.Out); H.Word(S.In); H.Word(S.Region);
		}
	}
	H.Add(V.Gauge); H.Add(V.RailTileAlong); H.Add(V.RailTileAcross);
	H.Add(V.Settings.PositionScale); H.Word(V.Settings.MaxStationsPerChunk);
	if (Lod >= 0 && static_cast<std::size_t>(Lod) < V.Settings.Lods.size())
	{
		const auto &T = V.Settings.Lods[Lod];
		H.Add(T.ChordError); H.Add(T.FrameAngle); H.Add(T.MaxSpacing); H.Add(T.MinSpacing);
		H.Word(static_cast<std::uint32_t>(T.MaxDepth));
	}
	return H.Value;
}
}
