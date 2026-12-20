#pragma once
#include "RenderGeometry/RenderTypes.h"

namespace Railway::Rendering
{
struct FMeshSection
{
	std::uint32_t FirstIndex = 0, IndexCount = 0;
	std::uint16_t MaterialSlot = 0;
};
struct FRenderMeshBuffers
{
	FTrackVec3 Origin;					  // route-local metres (double)
	std::vector<float> Positions;		  // xyz, scaled units relative to Origin, route axes
	std::vector<float> Normals, Tangents; // xyz unit vectors
	std::vector<float> BinormalSigns;	  // ±1
	std::vector<float> UV0;				  // uv, MATHEMATICS §6
	std::vector<float> UV1;				  // uv: (material region id, perimeter fraction) for single-material masking
	std::vector<float> LocalDistance; // UV2.x, metres along the track from D0
	std::vector<float> UV3; // third imported channel, UV2 reserved for highlighting
	std::vector<std::uint8_t> Colors; // optional linear RGBA8
	std::vector<std::uint32_t> Indices;	  // triangle list, Unreal winding (MATHEMATICS §5.4)
	std::vector<FMeshSection> Sections;	  // contiguous index ranges per material slot
	std::uint32_t VertexCount() const
	{
		return static_cast<std::uint32_t>(Positions.size() / 3);
	}
};
} // namespace Railway::Rendering
