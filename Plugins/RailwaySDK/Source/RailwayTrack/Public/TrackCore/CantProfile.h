#pragma once

#include "TrackCore/TrackTypes.h"

namespace Railway::Track
{
struct FCantPointDesc
{
	double Station = 0, Cant = 0; // m, positive raises the left rail
	ECantRampShape RampToNext = ECantRampShape::Linear;
};

struct FTrackGaugeDesc
{
	double Gauge = 0, CantReferenceWidth = 0, GaugeMeasurementDepth = 0; // m
};

struct FCantInterval
{
	FStation StartStation;
	double StartHeight = 0, EndHeight = 0, Gradient = 0; // m, m, m/m
};

enum class ECantError
{
	None, MissingData, NonFinite, NonPositiveLength, NonMonotonicStations, CantCoverage,
	CantExceedsWidth, GaugeParameters, InvalidPivot, InvalidRampShape
};
}
