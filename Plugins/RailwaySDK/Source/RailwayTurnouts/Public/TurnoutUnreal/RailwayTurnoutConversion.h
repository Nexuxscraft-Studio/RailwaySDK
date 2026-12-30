#pragma once

#include "RailwayTurnoutDefinition.h"
#include "TrackUnreal/RailwayTrackGeometryDefinition.h"
#include "TurnoutCore/RailSection.h"
#include "TurnoutCore/TurnoutLayout.h"
#include "TurnoutCore/TurnoutPaths.h"

// Between the assets and TurnoutCore. Nothing is calculated here: every dimension comes from the definition, the saved paths or
// TurnoutCore. Metres and radians on both sides, numbers are copied bit by bit. Nothing here changes a track or an asset.
//
// For a placed turnout the saved paths decide gauge, radius, angle and lengths, the definition only gives the parts. Otherwise a
// changed definition would describe rails that do not lie on the paths.
namespace Railway::Turnouts::Unreal
{
RAILWAYTURNOUTS_API ETurnoutHand ToHand(ERailwayTurnoutHand Hand);
RAILWAYTURNOUTS_API ERailwayTurnoutHand FromHand(ETurnoutHand Hand);

/** Findings of TurnoutCore with a sentence for each. The kinds stay as they are, so "not checked" never becomes "passed". */
RAILWAYTURNOUTS_API void AddReport(const FTurnoutReport& Report, FRailwayFindings& Findings);

/**
 * Values of a definition. HeadWidth: used if the definition does not state one. False with the errors of the definition if it is
 * incomplete; then the results are unchanged. Optional values that are not set stay empty and are reported as not checked later.
 */
RAILWAYTURNOUTS_API bool ToValues(const URailwayTurnoutDefinition& Definition, double HeadWidth, FTurnoutPathValues& OutPaths,
	FTurnoutPartValues& OutParts, FRailwayFindings& Findings);

/** Rail of a turnout: profile of the definition, else of its construction. Loads them. Empty if there is none or it has no usable head. */
RAILWAYTURNOUTS_API TOptional<FRailSection> LoadRailSection(const URailwayTurnoutDefinition& Definition, double GaugeMeasurementDepth);

/** Place of a turnout and the values that it takes from the track around. */
struct FTurnoutPlace
{
	FVector2D PositionMeters = FVector2D::ZeroVector; // Toe
	double HeadingRadians = 0; // from Toe into the turnout
	double ElevationMeters = 0, Grade = 0; // running plane at Toe, rise per metre along the through path
	double CantReferenceWidthMeters = 0;
	double GaugeMeasurementDepthMeters = 0;
};

/**
 * Paths, ports and switch of a turnout at this place, with new IDs. It is only made, not added to any asset and not connected.
 * Out is unchanged after an error.
 */
RAILWAYTURNOUTS_API bool MakeStoredTurnout(const URailwayTurnoutDefinition& Definition, ERailwayTurnoutHand Hand, const FTurnoutPlace& Place,
	FRailwayStoredTurnout& Out, FRailwayFindings& Findings);

/** The saved paths as a plan in the turnout frame, after checking ports, switch, hand and geometry. Works without the definition. */
RAILWAYTURNOUTS_API TOptional<FTurnoutPlan> ReadStoredTurnout(const FRailwayStoredTurnout& Turnout, FRailwayFindings& Findings);

/** Layout of a placed turnout. Null after an error. A wheelset is only for this check and never saved. */
RAILWAYTURNOUTS_API std::shared_ptr<const FTurnoutLayout> CompileStoredTurnout(const FRailwayStoredTurnout& Turnout, const URailwayTurnoutDefinition& Definition,
	const TOptional<FRailSection>& Rail, bool bForDisplay, const std::optional<FWheelsetValues>& Wheelset, FRailwayFindings& Findings);

/** What would happen if the paths were calculated again from the definition. */
struct FTurnoutDifference
{
	bool bDiffers = false;
	double ThroughMove = 0, BranchMove = 0; // m, displacement of the ports Through and Diverging with Toe kept
};
/** Compares the saved paths with the definition. Adds a warning if they differ. Empty if one of them is not valid. */
RAILWAYTURNOUTS_API TOptional<FTurnoutDifference> CompareWithDefinition(const FRailwayStoredTurnout& Turnout, const URailwayTurnoutDefinition& Definition, FRailwayFindings& Findings);

/**
 * Whether the values of a definition are possible together, in addition to URailwayTurnoutDefinition::Check. Loads the construction.
 * The depth where the gauge is measured belongs to the track; for a definition alone the usual one of new tracks is assumed.
 */
inline constexpr double K_AssumedGaugeDepth = 0.014;
RAILWAYTURNOUTS_API void CheckLayout(const URailwayTurnoutDefinition& Definition, FRailwayFindings& Findings, double GaugeMeasurementDepth = K_AssumedGaugeDepth);

/** A placed turnout together with its definition, which is loaded. The checks of the asset alone are in URailwayTrackGeometryDefinition. */
RAILWAYTURNOUTS_API void CheckTurnout(const FRailwayStoredTurnout& Turnout, FRailwayFindings& Findings);
}
