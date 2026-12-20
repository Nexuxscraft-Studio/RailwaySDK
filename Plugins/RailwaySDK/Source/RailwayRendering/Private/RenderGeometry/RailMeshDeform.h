#pragma once
#include "RenderGeometry/Extrusion.h"
namespace Railway::Rendering
{
namespace RailDeform
{
// The transverse columns are orthonormal. Solve J^T n = n_source
// using the longitudinal column only after checking admissibility.
inline FTrackVec3 TransformNormal(FTrackVec3 N, FTrackVec3 T, FTrackVec3 Jx,
	FTrackVec3 Jy, FTrackVec3 Jz, ERailMeshNormals Mode)
{
	const auto Lateral = Jy * N.Y + Jz * N.Z;
	const double Along = Mode == ERailMeshNormals::FrameRotation ? N.X :
		(N.X - Dot(Lateral, Jx)) / Dot(T, Jx);
	return Normalize(Lateral + T * Along);
}

inline std::optional<ERenderIssueCode> CheckStretch(double Mu, double Minimum)
{
	if (Mu <= 0) return ERenderIssueCode::InvertedDeformation;
	if (!(Mu >= Minimum)) return ERenderIssueCode::DeformationNearSingular;
	return {};
}
}
ERenderStatus DeformRailMeshChunk(const Track::FTrackAlignment &, const FCompiledTrackVisual &, const FChunkRange &,
								  const FGaugeParams &, FRenderMeshBuffers &, FSamplingStats &, FRenderReport &,
								  const std::atomic<bool> *, std::vector<FStation>*,
                                  std::vector<FStation>& Grid, std::vector<FCrossSectionPoint> Samples, std::int32_t Lod);
}
