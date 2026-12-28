#include "RenderGeometry/RenderHash.h"
#include "RenderGeometry/Extrusion.h"
#include "RenderDigest.h"
#include <algorithm>
#include <cmath>

namespace Railway::Rendering
{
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
	H.Add(Gauge);
	return H.Value ? H.Value : 1;
}

namespace
{
void AddSection(FChunkDigest &H, const FCompiledSection &S)
{
	H.Word(S.bClosed);
	H.Word(S.EndRegion);
	H.Add(S.TileAlong); H.Add(S.TileAcross); H.Add(S.Perimeter);
	H.Word(S.Ring.size());
	for (const auto &P : S.Ring)
	{
		H.Add(P.W); H.Add(P.Z); H.Add(P.NU); H.Add(P.NV); H.Add(P.DU); H.Add(P.DV); H.Add(P.Perimeter);
		H.Word(P.Region); H.Word(static_cast<std::uint8_t>(P.Anchor));
	}
	H.Word(S.Strips.size());
	for (const auto &E : S.Strips)
	{
		H.Word(E.Out); H.Word(E.In); H.Word(E.Region);
	}
	for (const auto &T : S.CapTriangles)
		for (auto I : T) H.Word(I);
}

void AddInstance(FChunkDigest &H, const FInstanceAssetDesc &I)
{
	H.Word(I.AssetSlot);
	for (double X : I.AnchorOffset) H.Add(X);
	for (double X : I.AssetToTrack) H.Add(X);
}
}

std::uint64_t HashVisualMesh(const FCompiledTrackVisual &V)
{
	FChunkDigest H;
	H.Add(V.Gauge); H.Add(V.RailTileAlong); H.Add(V.RailTileAcross);
	const auto &S = V.Settings;
	H.Add(S.PositionScale); H.Word(S.MaxStationsPerChunk); H.Word(S.Chunks.MaxVerticesPerChunk);
	H.Add(S.RailWidthWarn); H.Add(S.RailWidthError);
	H.Word(S.Lods.size());
	for (const auto &T : S.Lods)
	{
		H.Add(T.ChordError); H.Add(T.FrameAngle); H.Add(T.MaxSpacing); H.Add(T.MinSpacing);
		H.Word(static_cast<std::uint32_t>(T.MaxDepth));
	}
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
	}
	H.Word(V.Rail.has_value());
	if (V.Rail)
	{
		H.Word(V.Rail->Lods.size());
		for (const auto &L : V.Rail->Lods) AddSection(H, L);
	}
	H.Word(V.Trackbed.has_value());
	if (V.Trackbed)
	{
		H.Word(V.TrackbedMaterialBase);
		AddSection(H, *V.Trackbed);
	}
	return H.Value;
}

std::uint64_t HashVisualInstances(const FCompiledTrackVisual &V)
{
	FChunkDigest H;
	H.Word(V.Sleepers.has_value());
	if (!V.Sleepers) return H.Value;
	const auto &L = *V.Sleepers;
	H.Add(L.Spacing); H.Add(L.GridOffset); H.Word(L.Seed);
	H.Word(L.Variants.size());
	for (const auto &I : L.Variants) AddInstance(H, I);
	if (V.Rail || V.RailMesh)
	{
		H.Add(V.Rail ? V.Rail->SeatDepth : V.RailMesh->SeatDepth);
		H.Add(V.Rail ? V.Rail->FootCentreLateral : V.RailMesh->FootCentreLateral);
	}
	H.Word(V.Fasteners.size());
	for (const auto &F : V.Fasteners)
	{
		AddInstance(H, F.Asset);
		H.Word(F.bMirrorLeft); H.Word(F.SeatOffsets.size());
		for (const auto &P : F.SeatOffsets) { H.Add(P[0]); H.Add(P[1]); }
	}
	return H.Value;
}

static void AddRange(FChunkDigest &H, const FChunkRange &C)
{
	H.Word(C.GeometryHash);
	H.Add(C.S0.Value); H.Add(C.S1.Value); H.Add(C.D0.Value); H.Add(C.D1.Value);
	H.Word(C.bFirst); H.Word(C.bLast); H.Add(C.Origin);
}

std::uint64_t HashChunkMesh(const FChunkRange &C, const FCompiledTrackVisual &V, std::uint64_t VisualMesh, std::span<const FBedBlend> Blends)
{
	FChunkDigest H;
	AddRange(H, C);
	H.Word(VisualMesh);
	for (const auto &End : {C.Start, C.End})
	{
		H.Word(End.bCloseRails); H.Word(End.bCloseBed);
	}
	if (V.RailMesh && V.RailMesh->Mesh.Repeat == ERailMeshRepeat::StretchToFit) H.Add(C.AlignmentDistance);
	for (const auto &B : Blends)
	{
		if (!V.Trackbed || !B.Reaches(C.S0.Value, C.S1.Value)) continue;
		H.Add(B.Station); H.Add(B.Length);
		AddSection(H, *B.Before); AddSection(H, *B.After);
	}
	return H.Value;
}

std::uint64_t HashChunkInstances(const FChunkRange &C, const FCompiledTrackVisual &V, std::uint64_t VisualInstances, const FSleeperFit *Fit)
{
	FChunkDigest H;
	AddRange(H, C);
	H.Word(VisualInstances);
	H.Word(C.End.bBorder);
	if (!Fit || !V.Sleepers) return H.Value;
	// Only what lies in this chunk, so that a change at one end does not touch the others.
	auto IsHere = [&](double D) { return D >= C.D0.Value && D <= C.D1.Value; };
	for (double D : Fit->Added)
		if (IsHere(D)) H.Add(D);
	for (const auto K : Fit->Removed)
		if (IsHere(V.Sleepers->GridOffset + static_cast<double>(K) * V.Sleepers->Spacing)) H.Word(static_cast<std::uint64_t>(K));
	return H.Value;
}

std::uint64_t HashChunk(const FChunkRange &C, const FCompiledTrackVisual &V, std::int32_t Lod)
{
	FChunkDigest H;
	H.Word(HashChunkMesh(C, V, HashVisualMesh(V), {}));
	H.Word(HashChunkInstances(C, V, HashVisualInstances(V), nullptr));
	H.Word(V.ContentHash); H.Word(static_cast<std::uint32_t>(Lod));
	return H.Value;
}
}
