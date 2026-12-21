#pragma once
// Engine-free validation and planar helpers shared by all vector readers.
#include "ImportCore/VectorTypes.h"
#include <cstddef>
#include <vector>

namespace Railway::Geo
{
// Validates every feature (finite values, geographic ranges, vertex counts,
// closed and simple polygon rings, holes inside their shell), assigns unique
// feature ids, applies the path filter and computes SourceBounds. Errors make
// the dataset unusable unless Options.bSkipInvalidFeatures drops the feature
// (reported as a Warning). Nothing is repaired.
void ValidateVectorDataset(FGeoVectorDataset& Data, const FGeoVectorReadOptions& Options);

struct FPlanarPoint { double X = 0, Y = 0; };
struct FPlanarBox
{
    double MinX = 0, MinY = 0, MaxX = 0, MaxY = 0;
    bool bValid = false;
    void Add(double X, double Y);
    void Expand(double Margin);
};

// Signed shoelace area (positive = counter-clockwise in a right-handed X/Y plane).
double SignedRingArea(const std::vector<FPlanarPoint>& ClosedRing);
bool PointInRing(const std::vector<FPlanarPoint>& ClosedRing, FPlanarPoint P);
// True if two non-adjacent edges of a closed ring touch or cross.
bool RingSelfIntersects(const std::vector<FPlanarPoint>& ClosedRing);

// Number of equal sub-segments so that none is longer than MaxStep (>= 1; 1 when MaxStep <= 0).
std::size_t SubdivisionCount(double SegmentLength, double MaxStep);

// Corridor of constant half width around a polyline in route-frame metres
// (X forward, Y right). It is the union of capsules around the segments, so
// sharp bends never produce gaps or spikes.
class FPolylineCorridor
{
public:
    // Returns false for fewer than one vertex, non-finite input or HalfWidth <= 0.
    bool Build(const std::vector<FPlanarPoint>& Centreline, double HalfWidthM);
    double HalfWidth() const { return Half; }
    double LengthM() const { return Length; }
    const FPlanarBox& Bounds() const { return Box; }       // exact axis-aligned bounds of the capsule union
    double DistanceToCentreline(FPlanarPoint P) const;     // +inf when not built
    bool Contains(FPlanarPoint P) const;                   // distance <= half width
    bool Intersects(const FPlanarBox& Box) const;          // any part of the box inside the corridor
    // Closed outline per segment (four corners, clockwise in route X/Y), for display and tile selection.
    std::vector<std::vector<FPlanarPoint>> SegmentQuads() const;
    const std::vector<FPlanarPoint>& Centreline() const { return Line; }
private:
    std::vector<FPlanarPoint> Line;
    double Half = 0, Length = 0;
    FPlanarBox Box;
};
}
