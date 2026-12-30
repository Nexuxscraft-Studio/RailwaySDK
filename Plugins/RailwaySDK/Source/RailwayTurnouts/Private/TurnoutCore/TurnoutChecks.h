#pragma once

#include "TurnoutCore/TurnoutLayout.h"

namespace Railway::Turnouts
{
// Values that can be judged without geometry. False if one of them is impossible.
bool CheckPartScalars(const FTurnoutPartValues& Parts, double Gauge, const FTurnoutChecks& Checks, FTurnoutReport& Report);
}
