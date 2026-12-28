#pragma once
#include "RenderGeometry/CrossSection.h"
#include <bit>

namespace Railway::Rendering
{
// Only single values are hashed, never padding or addresses.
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
