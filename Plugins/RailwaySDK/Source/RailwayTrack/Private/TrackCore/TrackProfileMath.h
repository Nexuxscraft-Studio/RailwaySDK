#pragma once

#include "TrackCore/TrackConstants.h"
#include "TrackCore/TrackElements.h"
#include "TrackRuntimeRecords.h"

namespace Railway::Track::ProfileMath
{
// Validated element, U in horizontal metres from its start. Pitch in radians.
double Elevation(const FProfileElement& E, double U);
double Grade(const FProfileElement& E, double U);
double Curvature(const FProfileElement& E, double U);
double Pitch(const FProfileElement& E, double U);
double Distance(const FProfileElement& E, double U);

// Local 3D metres to local horizontal metres. Tests can lower the iteration cap.
TTrackResult<double> Inverse(const FProfileElement& E, double LocalDistance);
#if (defined(WITH_DEV_AUTOMATION_TESTS) && WITH_DEV_AUTOMATION_TESTS) || defined(RAILWAYTRACK_STANDALONE_TESTS)
TTrackResult<double> InverseForTest(const FProfileElement& E, double LocalDistance, int Limit);
#endif
}
